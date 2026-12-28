/************************************************************************
     File:        ParkSound.cpp

     Comment:     See ParkSound.h.

*************************************************************************/

#include "ParkSound.h"

#include <math.h>

#include <algorithm>
#include <atomic>

#include "TourAudio.h"

namespace
{
constexpr float kTurn = 6.2831853f;
constexpr int kVoices = 8;

std::atomic<float> gSpeed{0.0f}, gLoud{0.0f};
std::atomic<bool> gChain{false};
// The last sounds asked for: each a number that grows, and which it is. The
// thread that plays starts what it has not seen yet.
struct Asked
{
    std::atomic<int> number{0};
    std::atomic<int> sound{0};
};
Asked gAsked[kVoices];
std::atomic<int> gCount{0};

struct Voice // only the playing thread's
{
    int number = 0;
    ParkSound::Sound sound = ParkSound::Sound::None;
    float age = 0.0f;
};

float noise(unsigned int &state)
{
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state >> 16) / 32768.0f - 1.0f;
}

float tone(float hertz, float t)
{
    const float a = kTurn * hertz * t;
    return sinf(a) + 0.3f * sinf(2.0f * a) + 0.12f * sinf(3.0f * a);
}

// Notes one after the other, each dying away.
float notes(const float *hertz, int count, float every, float fall, float t)
{
    float all = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        const float on = t - every * static_cast<float>(i);
        if (on > 0.0f)
            all += tone(hertz[i], on) * expf(-on * fall) * (std::min)(1.0f, on * 200.0f);
    }
    return all;
}

float voice(ParkSound::Sound sound, float t, float hiss)
{
    using ParkSound::Sound;
    static const float up[] = {523.0f, 659.0f, 784.0f, 1047.0f};
    static const float fanfare[] = {523.0f, 523.0f, 659.0f, 784.0f, 659.0f, 784.0f, 1047.0f};
    static const float coins[] = {988.0f, 1319.0f};
    switch (sound)
    {
    case Sound::Click:
        return t < 0.08f ? 0.18f * tone(700.0f, t) * expf(-60.0f * t) : 0.0f;
    case Sound::Build:
        return t < 0.5f
                   ? 0.45f * (sinf(kTurn * (95.0f - 60.0f * t) * t) + 0.35f * hiss) *
                             expf(-13.0f * t) +
                         (t > 0.1f ? 0.12f * tone(1480.0f, t) * expf(-22.0f * (t - 0.1f)) : 0.0f)
                   : 0.0f;
    case Sound::Coins:
        return t < 0.6f ? 0.11f * notes(coins, 2, 0.08f, 9.0f, t) : 0.0f;
    case Sound::Pop:
        return t < 0.4f ? 0.5f * hiss * expf(-55.0f * t) +
                              0.2f * tone(620.0f + 900.0f * t, t) * expf(-12.0f * t)
                        : 0.0f;
    case Sound::Cry: {
        // three of them, "wheee"
        if (t > 1.5f)
            return 0.0f;
        const float shape = (std::min)(1.0f, 7.0f * t) * (std::max)(0.0f, 1.0f - t / 1.5f);
        float all = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            const float n = static_cast<float>(i);
            const float base = 540.0f + 130.0f * n;
            // its pitch rises and falls; integrated, so that it does not jump
            const float turns = base * t + 0.5f * base * (t * t / 1.5f - t * t * t / 3.4f) +
                                1.6f * sinf(kTurn * (5.6f + 0.5f * n) * t);
            all += sinf(kTurn * turns) + 0.5f * sinf(2.0f * kTurn * turns);
        }
        return 0.045f * shape * all;
    }
    case Sound::Job:
        return t < 1.0f ? 0.1f * notes(up, 4, 0.07f, 7.0f, t) : 0.0f;
    case Sound::Star:
        return t < 2.4f ? 0.13f * notes(fanfare, 7, 0.14f, 3.2f, t) : 0.0f;
    case Sound::None:
        break;
    }
    return 0.0f;
}
} // namespace

void ParkSound::set(float speed, float loud, bool chain)
{
    gSpeed = speed;
    gLoud = loud;
    gChain = chain;
}

void ParkSound::play(Sound sound)
{
    const int number = ++gCount;
    Asked &asked = gAsked[number % kVoices];
    asked.sound = static_cast<int>(sound);
    asked.number = number;
}

void ParkSound::render(double seconds, std::int16_t *output)
{
    static Voice voices[kVoices];
    static unsigned int state = 7u;
    static float low = 0.0f, lower = 0.0f, speed = 0.0f, loud = 0.0f;
    for (int i = 0; i < kVoices; ++i)
    {
        const int number = gAsked[i].number;
        if (number == voices[i].number)
            continue;
        voices[i].number = number;
        voices[i].sound = static_cast<Sound>(gAsked[i].sound.load());
        voices[i].age = 0.0f;
    }
    const bool chain = gChain;
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        // (eased, so that nothing clicks from one block to the next)
        speed += 0.0006f * (gSpeed - speed);
        loud += 0.0006f * (gLoud - loud);
        const float hiss = noise(state);
        const float t = static_cast<float>(
            fmod(seconds + static_cast<double>(i) / static_cast<double>(TourAudio::rate), 64.0));
        // the wheels: a rumble, and air that grows with the speed
        const float part = (std::min)(1.0f, speed / 42.0f);
        low += (0.02f + 0.1f * part) * (hiss - low);
        lower += 0.05f * (low - lower);
        float all = loud * (2.2f * part * lower + 0.55f * part * part * low);
        // the wheels' beat on the joints
        all += loud * 0.16f * part * lower * sinf(kTurn * 7.0f * t);
        if (chain)
        {
            const float tick = fmodf(t * 8.0f, 1.0f) / 8.0f;
            all +=
                loud * 0.16f * (0.6f * hiss + sinf(kTurn * 1150.0f * tick)) * expf(-90.0f * tick);
        }
        for (Voice &v : voices)
            if (v.sound != Sound::None)
            {
                all += voice(v.sound, v.age, hiss);
                v.age += 1.0f / static_cast<float>(TourAudio::rate);
            }
        const float soft = tanhf(all);
        const auto sample = static_cast<std::int16_t>(26000.0f * soft);
        output[2 * i] = output[2 * i + 1] = sample;
    }
}
