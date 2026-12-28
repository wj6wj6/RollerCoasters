/************************************************************************
     File:        QuestSound.cpp

     Comment:     See QuestSound.h.

*************************************************************************/

#include "QuestSound.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

#include "TourAudio.h"

namespace
{
using Event = QuestGame::Event;

constexpr double kTurn = 6.283185307179586;
// The player works out what is heard so much later (TourAudio.cpp): a sound
// that began now would be cut.
constexpr double kLater = 0.15;

// A tune: four bars of chords, each with its bass, and a phrase of two bars
// of eighths over them (steps above the chord's first note, 0 rests).
struct Tune
{
    double beat; // seconds
    int chords[4][3];
    int bass[4];
    int phrase[16];
    double bright; // how much of the higher tones
    double drums;  // 0 to 1
};
constexpr Tune kTunes[] = {
    // Windmill Bay: a sunny morning
    {0.44,
     {{60, 64, 67}, {57, 60, 64}, {65, 69, 72}, {67, 71, 74}},
     {36, 33, 41, 43},
     {12, 0, 16, 0, 19, 16, 0, 12, 14, 0, 12, 0, 7, 0, 12, 0},
     0.5,
     0.7},
    // Red Canyon: at a gallop
    {0.4,
     {{57, 60, 64}, {55, 59, 62}, {53, 57, 60}, {52, 56, 59}},
     {33, 31, 29, 28},
     {12, 12, 0, 15, 12, 0, 19, 0, 17, 15, 0, 12, 15, 0, 12, 0},
     0.6,
     0.8},
    // The Deep: slow, far away
    {0.62,
     {{57, 60, 64}, {53, 57, 60}, {60, 64, 67}, {55, 59, 62}},
     {33, 29, 36, 31},
     {12, 0, 0, 19, 0, 0, 16, 0, 0, 14, 0, 0, 12, 0, 0, 0},
     0.15,
     0.25},
    // Snow and Fire: up, and down
    {0.39,
     {{62, 65, 69}, {58, 62, 65}, {60, 64, 67}, {57, 61, 64}},
     {38, 34, 36, 33},
     {12, 0, 12, 15, 0, 19, 0, 15, 17, 0, 15, 0, 12, 0, 19, 0},
     0.6,
     0.9},
    // Last Light: the dragon
    {0.36,
     {{52, 55, 59}, {53, 57, 60}, {52, 55, 59}, {50, 54, 57}},
     {28, 29, 28, 26},
     {12, 12, 13, 12, 0, 19, 0, 18, 12, 12, 15, 0, 13, 0, 12, 0},
     0.8,
     1.0},
    // the map, and the way home
    {0.55,
     {{60, 64, 67}, {65, 69, 72}, {57, 60, 64}, {67, 71, 74}},
     {36, 41, 33, 43},
     {12, 0, 0, 16, 0, 19, 0, 0, 24, 0, 19, 0, 16, 0, 14, 0},
     0.3,
     0.2}};
constexpr int kTuneCount = static_cast<int>(sizeof(kTunes) / sizeof(kTunes[0]));

struct Sound
{
    std::atomic<double> from{-100.0};
    std::atomic<int> event{0}, step{0};
};
std::array<Sound, 24> gSounds;
std::atomic<unsigned int> gNext{0};
std::atomic<int> gTune{QuestSound::kMap};
std::atomic<float> gSpeed{0.0f};
std::atomic<bool> gChain{false}, gLoud{false};

double hertz(double pitch)
{
    return 440.0 * std::pow(2.0, (pitch - 69.0) / 12.0);
}

double wave(double cycles)
{
    return std::sin(kTurn * cycles);
}

// -1 to 1, another one each whole number
double chance(double n)
{
    auto v = static_cast<std::uint32_t>(static_cast<std::int64_t>(n));
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return v / 2147483648.0 - 1.0;
}

// Noise without what is higher than so many hertz
double noise(double t, double most)
{
    const double at = t * most, whole = std::floor(at), part = at - whole;
    const double soft = part * part * (3.0 - 2.0 * part);
    return chance(whole) + (chance(whole + 1.0) - chance(whole)) * soft;
}

double struck(double age, double attack, double decay)
{
    return age < 0.0 || age > decay * 7.0
               ? 0.0
               : (1.0 - std::exp(-age / attack)) * std::exp(-age / decay);
}

// A bell: a pitch and what rings above it
double bell(double age, double pitch, double decay)
{
    const double f = hertz(pitch);
    return struck(age, 0.002, decay) *
           (wave(f * age) + 0.4 * wave(2.0 * f * age) + 0.15 * wave(4.0 * f * age));
}

double music(double t, const Tune &tune, bool loud)
{
    const double bar = 4.0 * tune.beat, half = 0.5 * tune.beat;
    const auto which = static_cast<size_t>(std::fmod(std::floor(t / bar), 4.0));
    const double age = std::fmod(t, bar), into = std::fmod(t, half);
    double out = 0.0;
    const double held = std::min(1.0, age * 10.0) * std::min(1.0, (bar - age) * 10.0);
    for (const int pitch : tune.chords[which])
        out += 0.032 * held * (wave(hertz(pitch) * t) + 0.5 * wave(hertz(pitch) * 1.004 * t));
    const double root = hertz(tune.bass[which] + (std::fmod(t, tune.beat) < half ? 0 : 12));
    out += 0.14 * struck(into, 0.006, 0.5 * half) *
           (wave(root * into) + 0.5 * wave(2.0 * root * into) + 0.2 * wave(3.0 * root * into));
    const double over = std::fmod(t, 4.0 * bar);
    const auto eighth = static_cast<size_t>(std::fmod(std::floor(t / half), 16.0));
    // the phrase, then two bars without it, unless it is loud
    if (tune.phrase[eighth] > 0 && (loud || over < 2.0 * bar))
        out +=
            (loud ? 0.12 : 0.09) *
            (bell(into, tune.chords[which][0] + tune.phrase[eighth], 0.2) +
             tune.bright * 0.3 * bell(into, tune.chords[which][0] + tune.phrase[eighth] + 12, 0.1));
    const double drums = loud ? 1.0 : tune.drums, beat = std::fmod(t, tune.beat);
    const bool back = std::fmod(std::floor(t / tune.beat), 2.0) >= 1.0;
    if (!back || loud)
        out += 0.42 * drums * struck(beat, 0.002, 0.1) *
               wave(46.0 * beat + 3.0 * (1.0 - std::exp(-34.0 * beat)));
    if (back)
        out += 0.15 * drums * struck(beat, 0.001, 0.06) * noise(t, 9000.0);
    out += 0.045 * drums * struck(into, 0.0005, 0.02) * noise(t, 12000.0);
    return out;
}

double effect(Event event, int step, double age)
{
    // a scale every step of which goes well with the last
    static constexpr int kScale[] = {0, 2, 4, 7, 9};
    switch (event)
    {
    case Event::Shot:
        return 0.28 * struck(age, 0.003, 0.04) * noise(age, 5200.0) +
               0.14 * struck(age, 0.001, 0.05) * wave(210.0 * age);
    case Event::Hit:
        return 0.2 * bell(age, 72 + kScale[step % 5] + 12 * std::min(2, step / 5), 0.13) +
               0.12 * struck(age, 0.001, 0.03) * noise(age, 2600.0);
    case Event::Boom:
        return 0.55 * struck(age, 0.004, 0.3) *
                   wave(38.0 * age + 5.0 * (1.0 - std::exp(-9.0 * age))) +
               0.4 * struck(age, 0.002, 0.22) * noise(age, 1700.0);
    case Event::Boost:
        return struck(age, 0.03, 0.35) * (0.16 * wave(220.0 * age + 420.0 * age * age) +
                                          0.1 * wave(330.0 * age + 640.0 * age * age) +
                                          0.16 * noise(age, 1200.0 + 2000.0 * age));
    case Event::Picture:
        return 0.3 * (struck(age, 0.0005, 0.012) + struck(age - 0.075, 0.0005, 0.02)) *
                   noise(age, 7000.0) +
               0.1 * bell(age - 0.1, 84, 0.18);
    case Event::Steer:
        return 0.26 * struck(age, 0.001, 0.04) * (wave(150.0 * age) + 0.6 * noise(age, 2400.0)) +
               0.2 * struck(age - 0.07, 0.001, 0.05) * wave(230.0 * age);
    case Event::RightWay:
        return 0.17 * (bell(age, 76, 0.16) + bell(age - 0.11, 83, 0.3));
    case Event::Crash:
        return 0.5 * struck(age, 0.002, 0.2) * noise(age, 2200.0) +
               0.4 * struck(age, 0.002, 0.16) * wave(62.0 * age);
    case Event::Burn:
        return 0.4 * struck(age, 0.01, 0.28) * noise(age, 1300.0) +
               0.2 * struck(age, 0.004, 0.2) * wave(180.0 * age - 90.0 * age * age);
    case Event::Roar: {
        const double f = 74.0 * age - 12.0 * age * age + 0.5 * wave(7.0 * age);
        double voice = 0.0;
        for (int k = 1; k < 7; ++k)
            voice += wave(k * f) / k;
        return 0.3 * struck(age, 0.12, 0.42) * voice * (1.0 + 0.6 * noise(age, 60.0)) +
               0.2 * struck(age, 0.12, 0.35) * noise(age, 900.0);
    }
    case Event::Drop: {
        // everybody on the train
        double out = 0.0;
        for (int k = 0; k < 4; ++k)
        {
            const double f = 520.0 + 90.0 * k;
            out += wave(f * age + 70.0 * std::sin(1.7 * age) + 0.8 * wave((5.0 + k) * age));
        }
        return 0.06 * struck(age, 0.18, 0.6) * out;
    }
    case Event::Beaten:
    case Event::Arrived: {
        static constexpr int kNotes[] = {60, 64, 67, 72, 67, 72, 76, 79};
        const int count = event == Event::Beaten ? 8 : 5;
        double out = 0.0;
        for (int k = 0; k < count; ++k)
            out += bell(age - 0.13 * k, kNotes[k] + 12, k + 1 == count ? 0.5 : 0.16);
        return 0.18 * out;
    }
    }
    return 0.0;
}
} // namespace

void QuestSound::mood(const Mood &mood)
{
    gTune = std::max(0, std::min(kTuneCount - 1, mood.tune));
    gSpeed = mood.speed;
    gChain = mood.chain;
    gLoud = mood.loud;
}

void QuestSound::play(QuestGame::Event event, double now, int step)
{
    Sound &sound = gSounds[gNext++ % gSounds.size()];
    sound.from = -100.0; // (not half the one and half the other)
    sound.event = static_cast<int>(event);
    sound.step = step;
    sound.from = now + kLater;
}

void QuestSound::hush()
{
    for (Sound &sound : gSounds)
        sound.from = -100.0;
}

void QuestSound::render(double seconds, std::int16_t *output)
{
    const Tune &tune = kTunes[gTune];
    const bool loud = gLoud, chain = gChain;
    const double speed = static_cast<double>(gSpeed.load());
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        const double t = seconds + static_cast<double>(i) / TourAudio::rate;
        double out = t < 0.0 ? 0.0 : 0.8 * music(t, tune, loud);
        const double wind = speed * speed;
        const double left = 0.2 * wind * noise(t, 500.0 + 1500.0 * speed);
        const double right = 0.2 * wind * noise(t + 9.0, 500.0 + 1500.0 * speed);
        out += 0.09 * speed * noise(t, 90.0);
        if (chain)
            out += 0.12 * struck(std::fmod(t, 0.11), 0.0008, 0.012) * noise(t, 3800.0);
        for (const Sound &sound : gSounds)
        {
            const double age = t - sound.from;
            if (age >= 0.0 && age < 4.0)
                out += effect(static_cast<Event>(sound.event.load()), sound.step, age);
        }
        output[2 * i] = static_cast<std::int16_t>(26000.0 * std::tanh(out + left));
        output[2 * i + 1] = static_cast<std::int16_t>(26000.0 * std::tanh(out + right));
    }
}
