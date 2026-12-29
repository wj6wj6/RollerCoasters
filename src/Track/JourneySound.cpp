/************************************************************************
     File:        JourneySound.cpp

     Comment:     See JourneySound.h.

*************************************************************************/

#include "JourneySound.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

#include "TourAudio.h"

namespace
{
constexpr double kTurn = 6.283185307179586, kEach = 1.0 / TourAudio::rate;
constexpr double kLongest = 12.0; // seconds the longest bell can be heard
constexpr int kBells = static_cast<int>(JourneySound::Bell::Kinds);

// said by the game, read by the sound's thread
std::atomic<float> gSpeed{0.0f}, gLight{0.0f}, gSteam{0.0f}, gGrinds{0.0f};
std::atomic<bool> gLit{false};
std::array<std::atomic<int>, kBells> gRung = {};
std::atomic<int> gStarts{0}; // journeys begun

// the sound's own: how loud each part is now, and where its waves are
struct Voice
{
    double speed = 0.0, light = 0.0, whole = 0.0, rush = 0.0, wind = 0.0, joint = 0.0;
    double steam = 0.0, chuff = 0.0, breath = 0.0, grinds = 0.0, squeal = 0.0;
    double song = 0.0; // seconds into the tune
    int starts = -1;   // (none yet: the first block makes all silent)
    double at = 0.0;   // where the last block ended
    std::array<int, kBells> heard = {};
    std::array<double, kBells> since = {}; // struck so long ago; negative: silent
    std::uint32_t noise = 4711u;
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
    return age < 0.0 || age > decay * 6.0 ? 0.0
                                          : (1.0 - std::exp(-age / 0.004)) * std::exp(-age / decay);
}

// a small bell
double chime(int pitch, double age, double decay)
{
    const double loud = struck(age, decay);
    if (loud <= 0.0)
        return 0.0; // (most of them, most of the time)
    const double at = hertz(pitch) * age;
    return loud * (wave(at) + 0.22 * std::exp(-age / 0.12) * wave(3.0 * at) +
                   0.10 * std::exp(-age / 0.3) * wave(2.0 * at));
}

// The tune: eight bars of four, 76 beats a minute.
struct Note
{
    float beat;
    int pitch;
    bool dark; // one of those left when all is dark
};
constexpr Note kTune[] = {
    {0.0f, 78, true},   {1.0f, 81, false},  {2.0f, 86, true},   {4.0f, 85, false},
    {5.0f, 81, false},  {6.0f, 76, true},   {8.0f, 74, false},  {9.0f, 78, false},
    {10.0f, 83, true},  {12.0f, 81, false}, {13.5f, 79, false}, {14.0f, 78, true},
    {16.0f, 78, false}, {17.0f, 81, false}, {18.0f, 88, true},  {20.0f, 86, false},
    {21.0f, 85, false}, {22.0f, 81, true},  {24.0f, 83, false}, {25.0f, 79, false},
    {26.0f, 76, false}, {27.0f, 78, false}, {28.0f, 76, true}};
constexpr int kChords[8][4] = {{38, 57, 62, 66}, {37, 57, 61, 64}, {35, 54, 59, 62},
                               {43, 55, 59, 62}, {38, 57, 62, 66}, {45, 57, 61, 64},
                               {43, 55, 59, 62}, {45, 57, 61, 64}};
constexpr double kBeat = 60.0 / 76.0, kSong = 32.0 * kBeat;

double tune(double t, double light, double whole)
{
    double out = 0.0;
    const double bright = std::max(whole, std::clamp(light * 1.6 - 0.2, 0.0, 1.0));
    for (const Note &note : kTune)
    {
        double age = t - note.beat * kBeat;
        if (age < 0.0)
            age += kSong; // (the last ones still ring in the next round)
        if (age > 4.0)
            continue;
        const double loud = note.dark ? 0.35 + 0.65 * bright : bright;
        out += 0.13 * loud * chime(note.pitch, age, 0.75);
        if (whole > 0.0)
            out += 0.05 * whole * chime(note.pitch - 12, age, 1.1);
    }
    // the chords under it, swelling
    const double swell = std::max(whole, 0.35 * light);
    if (swell > 0.01)
    {
        const double bars = t / (4.0 * kBeat);
        const int bar = static_cast<int>(bars) % 8;
        const double in = bars - std::floor(bars);
        const double shape = std::sin(3.14159265 * std::min(1.0, in * 1.02));
        for (int i = 0; i < 4; ++i)
        {
            const double at = hertz(kChords[bar][i]) * t;
            out += (i == 0 ? 0.075 : 0.034) * swell * shape *
                   (wave(at) + 0.4 * wave(at * 1.003) + 0.12 * wave(2.0 * at));
        }
        // and running notes once all of it is back
        const double eighth = t / (kBeat * 0.5);
        const int step = static_cast<int>(eighth) % 8;
        constexpr int kFigure[8] = {1, 2, 3, 2, 1, 3, 2, 3};
        out += 0.045 * whole *
               chime(kChords[bar][kFigure[step]] + 12, (eighth - std::floor(eighth)) * kBeat * 0.5,
                     0.25);
    }
    return out;
}

double bell(JourneySound::Bell which, double age)
{
    double out = 0.0;
    switch (which)
    {
    case JourneySound::Bell::Laid:
        return 0.16 * (chime(74, age, 0.12) + chime(81, age - 0.07, 0.18));
    case JourneySound::Bell::TakenAway:
        return 0.13 * (chime(78, age, 0.10) + chime(71, age - 0.07, 0.14));
    case JourneySound::Bell::Refused:
        return 0.22 * (chime(50, age, 0.09) + chime(49, age - 0.09, 0.12));
    case JourneySound::Bell::SeaLamp: {
        constexpr int kSteps[] = {69, 74, 76, 78, 81, 83, 86};
        const int pitch = kSteps[(std::max)(0, gVoice.heard[static_cast<size_t>(which)] - 1) % 7];
        return 0.17 * (chime(pitch, age, 0.5) + 0.6 * chime(pitch + 12, age - 0.09, 0.7));
    }
    case JourneySound::Bell::Poured:
        for (int i = 0; i < 6; ++i)
            out += chime(74 + i * 2 + (i > 2 ? 1 : 0), age - 0.11 * i, 0.3);
        return 0.08 * out;
    case JourneySound::Bell::Lit: {
        constexpr int kUp[] = {50, 57, 62, 66, 69, 74, 78, 81, 86, 90};
        for (int i = 0; i < 10; ++i)
            out += chime(kUp[i], age - 0.13 * i, 1.4);
        return 0.13 * out + 0.4 * struck(age, 0.7) * wave(46.0 * age);
    }
    case JourneySound::Bell::Joined: {
        constexpr int kUp[] = {62, 69, 74, 78, 81};
        for (int i = 0; i < 5; ++i)
            out += chime(kUp[i], age - 0.10 * i, 0.9);
        return 0.13 * out + 0.25 * struck(age, 0.4) * wave(62.0 * age);
    }
    case JourneySound::Bell::Points: // iron on iron, twice
        return 0.30 * (struck(age, 0.03) * wave(310.0 * age) +
                       struck(age - 0.11, 0.05) * wave(230.0 * age)) +
               0.09 * chime(81, age - 0.11, 0.15);
    case JourneySound::Bell::Aboard: {
        constexpr int kStep[] = {66, 69, 74, 73, 74, 78};
        constexpr double kWhen[] = {0.0, 0.22, 0.44, 0.80, 0.96, 1.12};
        for (int i = 0; i < 6; ++i)
            out += chime(kStep[i], age - kWhen[i], 0.7);
        return 0.13 * out;
    }
    case JourneySound::Bell::Found: {
        constexpr int kStep[] = {74, 78, 81, 86};
        for (int i = 0; i < 4; ++i)
            out += chime(kStep[i], age - 0.10 * i, i == 3 ? 1.0 : 0.4);
        return 0.13 * out;
    }
    case JourneySound::Bell::Isle: {
        constexpr int kStep[] = {50, 62, 69, 74, 76};
        constexpr double kWhen[] = {0.0, 0.0, 0.35, 0.70, 1.05};
        for (int i = 0; i < 5; ++i)
            out += chime(kStep[i], age - kWhen[i], 1.8);
        return 0.12 * out;
    }
    case JourneySound::Bell::Lever: // a latch
        return 0.20 * (struck(age, 0.012) * wave(420.0 * age) +
                       struck(age - 0.045, 0.02) * wave(260.0 * age));
    case JourneySound::Bell::Rush: // (its hiss is the engine's)
        for (int i = 0; i < 4; ++i)
            out += chime(50 + 12 * (i / 2) + 7 * (i % 2), age - 0.05 * i, 0.5);
        return 0.13 * out + 0.35 * struck(age, 0.25) * wave(52.0 * age);
    case JourneySound::Bell::Whistle: {
        // three pipes, short and then long, a little lower as they start
        const auto blow = [](double t, double length) {
            if (t < 0.0 || t > length + 0.5)
                return 0.0;
            const double loud =
                std::min(1.0, t / 0.06) * (t > length ? std::exp(-(t - length) / 0.12) : 1.0);
            const double bend = t + 0.02 * std::exp(-t / 0.08);
            double all = 0.0;
            for (const double pipe : {440.0, 554.4, 659.3})
                all += wave(pipe * bend) + 0.35 * wave(2.0 * pipe * bend) +
                       0.12 * wave(3.0 * pipe * bend);
            return loud * all * (1.0 + 0.08 * wave(5.5 * t));
        };
        const auto twice = [&blow](double t) { return blow(t, 0.16) + blow(t - 0.30, 0.75); };
        return 0.085 * (twice(age) + 0.28 * twice(age - 0.55) + 0.12 * twice(age - 1.15));
    }
    default:
        return 0.0;
    }
}
} // namespace

void JourneySound::set(const State &state)
{
    gSpeed = state.speed;
    gLight = state.light;
    gLit = state.lit;
    gSteam = state.steam;
    gGrinds = state.grinds;
}

void JourneySound::ring(Bell which)
{
    ++gRung[static_cast<size_t>(which)];
}

void JourneySound::start()
{
    for (std::atomic<int> &rung : gRung)
        rung = 0;
    set(State());
    ++gStarts;
}

void JourneySound::render(double seconds, std::int16_t *output)
{
    Voice &v = gVoice;
    if (const int starts = gStarts; starts != v.starts)
    {
        v = Voice();
        v.starts = starts;
        v.since.fill(-1.0);
        v.at = seconds;
    }
    // (it was muted meanwhile: what rang then is over)
    const bool missed = std::fabs(seconds - v.at) > 0.5;
    v.at = seconds + TourAudio::frames * kEach;
    for (size_t i = 0; i < gRung.size(); ++i)
    {
        const int rung = gRung[i];
        if (rung > v.heard[i] && !missed)
            v.since[i] = 0.0;
        v.heard[i] = rung;
    }
    const bool lit = gLit;
    if (lit && v.whole < 0.001)
        v.song = kSong - 1.6; // (from its beginning, after the bells)
    const double speed = static_cast<double>(gSpeed), light = static_cast<double>(gLight);
    const double steam = static_cast<double>(gSteam), grinds = static_cast<double>(gGrinds);
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        v.speed += (speed - v.speed) * 6.0 * kEach;
        v.light += (light - v.light) * 3.0 * kEach;
        v.whole = lit ? std::min(1.0, v.whole + 0.25 * kEach) : 0.0;
        v.noise = v.noise * 1664525u + 1013904223u;
        const double hiss = static_cast<double>(v.noise) / 2147483648.0 - 1.0;
        // the sea's wind, and the air rushing by
        v.wind += (hiss - v.wind) * 0.015;
        v.rush += (hiss - v.rush) * (0.03 + 0.004 * std::clamp(v.speed, 0.0, 80.0));
        const double fast = std::clamp(v.speed / 45.0, 0.0, 1.0);
        double out = 0.35 * v.wind + 0.30 * fast * fast * v.rush;
        // the wheels over the rails' joints, in pairs
        v.joint += v.speed * kEach / 12.0;
        v.joint -= std::floor(v.joint);
        const double pace = std::max(4.0, v.speed) / 12.0;
        const double first = v.joint / pace, second = (v.joint - 0.22) / pace;
        out += std::min(1.0, v.speed / 12.0) * 0.10 *
               (struck(first, 0.018) + 0.8 * struck(second, 0.018)) *
               (hiss * 0.5 + wave(190.0 * (first > 0.0 ? first : 0.0)));
        // the engine: puffs, closer together the faster it goes, until they
        // run into one
        v.steam += (steam - v.steam) * 5.0 * kEach;
        v.breath += (hiss - v.breath) * 0.12;
        v.chuff += std::min(11.0, 1.2 + v.speed / 11.0) * kEach;
        v.chuff -= std::floor(v.chuff);
        const double puff = std::exp(-5.0 * v.chuff) * std::min(1.0, 40.0 * v.chuff);
        out += v.steam * v.breath * (0.42 * puff + 0.20 * v.steam * v.steam);
        // iron on iron
        v.grinds += (grinds - v.grinds) * 12.0 * kEach;
        v.squeal += (1450.0 + 260.0 * wave(3.1 * v.song) + 500.0 * v.breath) * kEach;
        v.squeal -= std::floor(v.squeal);
        out += v.grinds * (0.045 * wave(v.squeal) + 0.10 * v.breath);
        v.song += kEach;
        if (v.song >= kSong)
            v.song -= kSong;
        out += tune(v.song, v.light, v.whole);
        for (size_t b = 0; b < v.since.size(); ++b)
            if (v.since[b] >= 0.0)
            {
                out += bell(static_cast<Bell>(b), v.since[b]);
                v.since[b] += kEach;
                if (v.since[b] > kLongest)
                    v.since[b] = -1.0;
            }
        const double level = std::tanh(0.85 * out);
        output[2 * i] = output[2 * i + 1] = static_cast<std::int16_t>(std::lround(level * 32000.0));
    }
}
