#include "TourAudio.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#elif defined(ROLLERCOASTERS_PULSE)
#include <pulse/simple.h>
#endif

namespace
{
using Buffer = std::array<std::int16_t, TourAudio::frames * 2>;

#ifdef _WIN32
class Output
{
    HWAVEOUT device = nullptr;
    struct Block
    {
        WAVEHDR header{};
        Buffer samples{};
    };
    // Keep enough PCM queued to cover waveOut's delayed completion notifications.
    std::array<Block, 8> queue{};
    size_t next = 0;

  public:
    bool open()
    {
        constexpr DWORD hz = TourAudio::rate;
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, hz, hz * 4, 4, 16, 0};
        if (waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
            return false;
        for (auto &block : queue)
        {
            block.header.lpData = reinterpret_cast<char *>(block.samples.data());
            block.header.dwBufferLength = static_cast<DWORD>(sizeof(Buffer));
            if (waveOutPrepareHeader(device, &block.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
                return false;
        }
        return true;
    }
    bool ready() const
    {
        return (queue[next].header.dwFlags & WHDR_INQUEUE) == 0;
    }
    bool write(double seconds, TourAudio::Player::Render sound)
    {
        auto &block = queue[next];
        sound(seconds, block.samples.data());
        next = (next + 1) % queue.size();
        return waveOutWrite(device, &block.header, sizeof(WAVEHDR)) == MMSYSERR_NOERROR;
    }
    void flush()
    {
        waveOutReset(device);
    }
    ~Output()
    {
        if (!device)
            return;
        flush();
        for (auto &block : queue)
            if (block.header.dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(device, &block.header, sizeof(WAVEHDR));
        waveOutClose(device);
    }
};
#elif defined(ROLLERCOASTERS_PULSE)
class Output
{
    pa_simple *stream = nullptr;

  public:
    bool open()
    {
        constexpr pa_sample_spec spec{PA_SAMPLE_S16NE, TourAudio::rate, 2};
        constexpr pa_buffer_attr attr{UINT32_MAX, 3 * sizeof(Buffer), UINT32_MAX, sizeof(Buffer),
                                      UINT32_MAX};
        stream = pa_simple_new(nullptr, "RollerCoasters", PA_STREAM_PLAYBACK, nullptr, "Auto Ride",
                               &spec, nullptr, &attr, nullptr);
        return stream != nullptr;
    }
    bool ready() const
    {
        return true;
    }
    bool write(double seconds, TourAudio::Player::Render sound)
    {
        Buffer block{};
        sound(seconds, block.data());
        return pa_simple_write(stream, block.data(), sizeof(block), nullptr) == 0;
    }
    void flush()
    {
        pa_simple_flush(stream, nullptr);
    }
    ~Output()
    {
        if (stream)
            pa_simple_free(stream);
    }
};
#else
// A Linux build without the optional PulseAudio SDK stays silent.
class Output
{
  public:
    bool open() const
    {
        return false;
    }
    bool ready() const
    {
        return false;
    }
    bool write(double, TourAudio::Player::Render) const
    {
        return false;
    }
    void flush()
    {
    }
};
#endif
} // namespace

struct TourAudio::Player::Worker
{
    std::atomic<double> playhead{-1};
    std::atomic<bool> restart{false};
    std::atomic<bool> exiting{false};
    std::thread thread;
    explicit Worker(Render sound) : thread([this, sound] { run(sound); })
    {
    }
    ~Worker()
    {
        exiting = true;
        thread.join();
    }
    void run(Render sound)
    {
        Output output;
        if (!output.open())
            return;
        double cursor = -1;
        constexpr double block = static_cast<double>(frames) / rate;
        // Limit how far ahead the worker can render. Muting and pausing still
        // reset the device immediately. Only seek on a true discontinuity.
        constexpr double ahead = 7 * block;
        while (!exiting)
        {
            // A jump clamped to the start can be shorter than the drift tolerance.
            const bool jumped = restart.exchange(false);
            const double now = playhead.load();
            if (jumped || now < 0 || cursor < now - 0.10 || cursor > now + ahead + 0.08)
            {
                if (cursor >= 0)
                    output.flush();
                cursor = now;
            }
            if (now < 0 || cursor > now + ahead || !output.ready())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(now < 0 ? 15 : 3));
                continue;
            }
            if (cursor < 0)
                cursor = now;
            if (!output.write(cursor, sound))
                return;
            cursor += block;
        }
    }
};

TourAudio::Player::Player(Render render) : sound(render)
{
}
TourAudio::Player::~Player() = default;

void TourAudio::Player::update(double seconds, bool restart)
{
    if (!worker && seconds >= 0 && !unavailable)
    {
        try
        {
            worker = std::make_unique<Worker>(sound);
        }
        catch (const std::system_error &)
        {
            unavailable = true;
        }
    }
    if (worker)
    {
        worker->playhead = seconds;
        if (restart)
            worker->restart = true;
    }
}
