/************************************************************************
     File:        RaceSound.cpp

     Comment:     See RaceSound.h.

*************************************************************************/

#include "RaceSound.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

#include "TourAudio.h"

namespace
{
constexpr double kTurn = 6.283185307179586, kEach = 1.0 / TourAudio::rate;
constexpr int kBells = static_cast<int>(RaceSound::Bell::Kinds);

// said by the game, read by the sound's thread
std::atomic<float> gSpeed{0.0f}, gSlope{0.0f}, gStrain{0.0f}, gCharge{0.0f}, gTurbo{0.0f};
std::atomic<bool> gRiding{false};
std::array<std::atomic<int>, kBells> gRung = {};

// the sound's own: where its waves are
struct Voice
{
    double speed = 0.0, clack = 0.0, chain = 0.0, hum = 0.0, screech = 0.0, rise = 0.0;
    double wind = 0.0, rush = 0.0, loud = 0.0, turbo = 0.0, screeching = 0.0, climbing = 0.0;
    std::array<int, kBells> heard = {};
    std::array<double, kBells> since = {};
    std::uint32_t noise = 77777u;
};
Voice gVoice;

double wave(double turns)
{
    return std::sin(kTurn * turns);
}

double hertz(int pitch)
{
    return 440.0 * std::pow(2.0, (pitch - 69) / 12.0);
}

double struck(double age, double decay)
{
    return age < 0.0 || age > decay * 7.0 ? 0.0
                                          : (1.0 - std::exp(-age / 0.003)) * std::exp(-age / decay);
}

double note(int pitch, double age, double decay)
{
    const double at = hertz(pitch) * age;
    return struck(age, decay) * (wave(at) + 0.35 * wave(2.0 * at) + 0.15 * wave(3.0 * at));
}

double tune(const int *pitches, int count, double every, double age, double decay)
{
    double out = 0.0;
    for (int i = 0; i < count; ++i)
        out += note(pitches[i], age - every * i, decay);
    return out;
}

double bell(RaceSound::Bell which, double age, double noise)
{
    constexpr int kPerfect[] = {76, 81, 88}, kGood[] = {72, 76}, kLost[] = {67, 64, 60};
    constexpr int kWon[] = {72, 72, 72, 76, 79, 76, 79, 84};
    switch (which)
    {
    case RaceSound::Bell::Count:
        return 0.30 * note(69, age, 0.10);
    case RaceSound::Bell::Go:
        return 0.34 * note(81, age, 0.28);
    case RaceSound::Bell::Perfect:
        return 0.20 * tune(kPerfect, 3, 0.06, age, 0.16);
    case RaceSound::Bell::Good:
        return 0.16 * tune(kGood, 2, 0.07, age, 0.12);
    case RaceSound::Bell::Crash:
        return 0.6 * struck(age, 0.22) * noise + 0.5 * struck(age, 0.16) * wave(70.0 * age);
    case RaceSound::Bell::Won:
        return 0.22 * tune(kWon, 8, 0.13, age, 0.24);
    case RaceSound::Bell::Lost:
        return 0.18 * tune(kLost, 3, 0.22, age, 0.3);
    default:
        return 0.0;
    }
}

// Eight bars that go round, 138 beats a minute: a bass, broken chords, a drum.
double music(double t, double noise)
{
    constexpr int kRoots[8] = {45, 45, 41, 41, 48, 48, 43, 43};
    constexpr int kChords[8][3] = {{57, 60, 64}, {57, 60, 64}, {53, 57, 60}, {53, 57, 60},
                                   {55, 60, 64}, {55, 60, 64}, {55, 59, 62}, {55, 59, 62}};
    constexpr int kFigure[8] = {0, 1, 2, 1, 0, 2, 1, 2};
    constexpr double kHalf = 30.0 / 138.0;
    const double at = t / kHalf;
    const long long step = static_cast<long long>(at);
    const double age = (at - static_cast<double>(step)) * kHalf;
    const size_t bar = static_cast<size_t>(step / 8 % 8);
    const int in = static_cast<int>(step % 8);
    double out = 0.5 * note(kRoots[bar], age, 0.12);
    out += 0.22 * note(kChords[bar][kFigure[in]] + (in % 4 == 3 ? 12 : 0), age, 0.1);
    if (in % 4 == 0)
        out += 0.8 * struck(age, 0.09) * wave(50.0 * age + 2.6 * (1.0 - std::exp(-38.0 * age)));
    if (in % 4 == 2)
        out += 0.22 * struck(age, 0.05) * noise;
    return out;
}
} // namespace

void RaceSound::set(const State &state)
{
    gSpeed = state.speed;
    gSlope = state.slope;
    gStrain = state.strain;
    gCharge = state.charge;
    gTurbo = state.turbo;
    gRiding = state.riding;
}

void RaceSound::ring(Bell which)
{
    ++gRung[static_cast<size_t>(which)];
}

void RaceSound::render(double seconds, std::int16_t *output)
{
    Voice &v = gVoice;
    for (size_t i = 0; i < gRung.size(); ++i)
    {
        const int rung = gRung[i];
        if (rung != v.heard[i])
            v.since[i] = 0.0;
        else if (v.since[i] >= 0.0 && rung == 0)
            v.since[i] = -1.0; // (never yet)
        v.heard[i] = rung;
    }
    const bool riding = gRiding;
    const double speed = riding ? static_cast<double>(gSpeed) : 0.0;
    const double climbing = riding && gSlope > 0.22f && speed < 55.0 ? 1.0 : 0.0;
    const double screeching =
        riding ? std::clamp(static_cast<double>(gStrain) - 1.0, 0.0, 0.6) : 0.0;
    const double charge = riding ? static_cast<double>(gCharge) : 0.0;
    const double turbo = riding && gTurbo > 0.0f ? 1.0 : 0.0;
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        const double t = seconds + i * kEach;
        // eased, so nothing clicks
        const auto ease = [](double &value, double to, double rate) {
            value += (to - value) * rate * kEach;
        };
        ease(v.speed, speed, 12.0);
        ease(v.climbing, climbing, 9.0);
        ease(v.screeching, screeching, 14.0);
        ease(v.turbo, turbo, 9.0);
        ease(v.loud, charge, 16.0);
        v.noise ^= v.noise << 13;
        v.noise ^= v.noise >> 17;
        v.noise ^= v.noise << 5;
        const double noise = v.noise / 2147483648.0 - 1.0;
        const double fast = std::min(1.2, v.speed / 80.0);
        // the wind, brighter as it gets faster
        v.wind += (noise - v.wind) * (0.02 + 0.16 * fast);
        v.rush += (noise - v.rush) * (0.25 + 0.2 * v.turbo);
        double out = 0.55 * fast * fast * v.wind;
        // two knocks for each piece of rail
        v.clack += v.speed / 13.0 * kEach;
        const double in = v.clack - std::floor(v.clack);
        const double age = in / std::max(0.4, v.speed / 13.0);
        const double knock = struck(age, 0.012) + 0.7 * struck(age - 0.045, 0.012);
        out += 0.30 * std::min(1.0, fast * 2.0) * knock * (0.6 * v.wind * 3.0 + wave(118.0 * age));
        v.hum += (38.0 + 0.9 * v.speed) * kEach;
        out += 0.10 * fast * (wave(v.hum) + 0.5 * wave(2.02 * v.hum));
        // the chain on the way up
        v.chain += (6.0 + 0.16 * v.speed) * kEach;
        const double link = (v.chain - std::floor(v.chain)) / 12.0;
        out += 0.22 * v.climbing * struck(link, 0.007) * (wave(860.0 * link) + 0.8 * noise);
        // the turbo: a rising whine while it gathers, a rush when it goes
        v.rise += (220.0 + 620.0 * v.loud) * kEach;
        out += 0.075 * v.loud * (wave(v.rise) + 0.4 * wave(1.5 * v.rise));
        out += v.turbo * (0.30 * v.rush + 0.08 * wave(1.9 * v.hum));
        v.screech += (1450.0 + 130.0 * wave(23.0 * t)) * kEach;
        out += 0.22 * v.screeching * (wave(v.screech) + 0.5 * v.rush);
        out += 0.10 * music(t, noise);
        for (int k = 0; k < kBells; ++k)
        {
            double &since = v.since[static_cast<size_t>(k)];
            if (since < 0.0 || since > 4.0)
                continue;
            out += bell(static_cast<Bell>(k), since, noise);
            since += kEach;
        }
        const auto sample = static_cast<std::int16_t>(std::tanh(out * 0.95) * 27000.0);
        output[2 * i] = output[2 * i + 1] = sample;
    }
}
