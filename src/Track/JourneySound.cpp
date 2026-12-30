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
std::atomic<float> gDistance{0.0f}, gPan{0.0f}, gRain{0.0f};
std::atomic<bool> gLit{false}, gRiding{true}, gInside{false};
std::array<std::atomic<int>, kBells> gRung = {};
std::atomic<int> gStarts{0}; // journeys begun
// Where a layer goes, and how fast: one word, so both are read together.
struct Fade
{
    float weight = 0.0f, seconds = 0.0f; // (for all the way from 0 to 1)
};
static_assert(std::atomic<Fade>::is_always_lock_free, "the player never waits");
std::array<std::atomic<Fade>, JourneySound::STEMS> gFades = {};
std::array<std::atomic<float>, JourneySound::STEMS> gStems = {}; // as played
std::atomic<bool> gLayered{false};

// the sound's own: how loud each part is now, and where its waves are
struct Voice
{
    double speed = 0.0, light = 0.0, whole = 0.0, rush = 0.0, wind = 0.0, joint = 0.0;
    double steam = 0.0, chuff = 0.0, breath = 0.0, grinds = 0.0, squeal = 0.0;
    double rumble = 0.0, fire = 0.0, clack = 0.0; // noise with less and less of its hiss
    // the train as it is heard from where one is: Heard, and its two low passes
    double loud = 0.0, whistle = 0.0, dull = 0.0, pan = 0.0, rides = 0.0, inside = 0.0;
    double train = 0.0, blown = 0.0;
    double song = 0.0;                                  // seconds into the tune
    double layered = 0.0;                               // 0 the tune, 1 the layers
    std::array<double, JourneySound::STEMS> stems = {}; // how loud each is
    // the rain: how hard it falls, its hiss without the sharp and the deep of
    // it, and the drops that swell in that and are gone again
    double rain = 0.0, drizzle = 0.0, below = 0.0, drops = 0.0, patter = 0.0;
    double near = 0.0; // the fire: 1 right beside it, 0 from kFireHeard on
    int starts = -1;   // (none yet: the first block makes all silent)
    double at = 0.0;   // where the last block ended
    std::array<int, kBells> heard = {};
    std::array<double, kBells> since = {}; // struck so long ago; negative: silent
    std::uint32_t noise = 4711u;
};
Voice gVoice;

// What is left of the train that far off: how loud it is, and how much of its
// hiss still comes through (the step of a one-pole low pass).
struct Heard
{
    double loud, whistle, dull;
};
Heard heardFrom(double distance, bool inside)
{
    constexpr double kHalf = 28.0, kWhistleHalf = 60.0; // units: a quarter of the power is left
    constexpr double kFades = 140.0, kGone = 320.0;     // from there on it dies away altogether
    constexpr double kOpen = 3800.0, kCabin = 2300.0, kFar = 260.0; // Hz
    const double away = std::max(0.0, distance);
    const auto falls = [away](double half) { return 1.0 / (1.0 + away * away / (half * half)); };
    const double t = std::clamp((away - kFades) / (kGone - kFades), 0.0, 1.0);
    const double left = 1.0 - t * t * (3.0 - 2.0 * t);
    const double cutoff = kFar + (inside ? kCabin : kOpen) * falls(45.0);
    return {left * falls(kHalf), left * falls(kWhistleHalf),
            1.0 - std::exp(-kTurn * cutoff * kEach)};
}

// The rain that is heard: none at all until it falls.
double fallsAs(float rain)
{
    return rain > JourneySound::kDry ? std::min(1.0, static_cast<double>(rain)) : 0.0;
}

// How much of the engine's fire is heard from there.
double besideFire(double distance)
{
    const double t = std::clamp(1.0 - distance / JourneySound::kFireHeard, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// The bells that are the train's own: they come from where it is.
bool byTrain(JourneySound::Bell which)
{
    return which == JourneySound::Bell::Rush || which == JourneySound::Bell::Whistle;
}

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

// The same eight bars for the layers, each with a sound of its own.
double swellOf(double in, double attack, double release) // 0 to 1 and back in a bar
{
    return std::clamp(std::min(in / attack, (1.0 - in) / release), 0.0, 1.0);
}

double layers(double t, const std::array<double, JourneySound::STEMS> &loud, double breath)
{
    using namespace JourneySound;
    double out = 0.0, others = 0.0;
    for (size_t i = GUITAR; i < STEMS; ++i)
        others += loud[i] / (STEMS - 1);
    const double bars = t / (4.0 * kBeat), in = bars - std::floor(bars);
    const int bar = static_cast<int>(bars) % 8;
    // the note of the melody that sounds now, and for how long it has
    const Note *now = nullptr;
    double age = 0.0, length = 0.0;
    for (size_t i = 0; i < std::size(kTune); ++i)
        if (const double from = kTune[i].beat * kBeat; from <= t)
        {
            now = &kTune[i];
            age = t - from;
            length = (i + 1 < std::size(kTune) ? kTune[i + 1].beat * kBeat : kSong) - from;
        }
    // the piano: single notes, the rest of them with whoever is there
    if (loud[PIANO] > 0.0)
        for (const Note &note : kTune)
        {
            double since = t - note.beat * kBeat;
            since += since < 0.0 ? kSong : 0.0;
            const double much = note.dark ? 1.0 : others;
            if (since > 5.0 || much <= 0.0)
                continue;
            const double at = hertz(note.pitch - 12) * since;
            out += 0.15 * loud[PIANO] * much * struck(since, 0.9) *
                   (wave(at) + 0.35 * std::exp(-since / 0.5) * wave(2.0 * at) +
                    0.16 * std::exp(-since / 0.2) * wave(3.0 * at));
        }
    // the guitar: eighths, up and down the chord
    if (loud[GUITAR] > 0.0)
    {
        constexpr int kFigure[8] = {0, 1, 2, 3, 2, 1, 3, 2};
        const double eighth = t / (kBeat * 0.5);
        // (each string rings on into the next two)
        for (int back = 0; back < 3; ++back)
        {
            const int step = static_cast<int>(eighth) - back;
            if (step < 0)
                break;
            const double since =
                (eighth - std::floor(eighth) + static_cast<double>(back)) * kBeat * 0.5;
            const double at = hertz(kChords[step / 8 % 8][kFigure[step % 8]] + 12) * since;
            out += 0.075 * loud[GUITAR] * struck(since, 0.28) *
                   (wave(at) + 0.5 * std::exp(-since / 0.15) * wave(2.0 * at) +
                    0.3 * std::exp(-since / 0.08) * wave(3.0 * at));
        }
    }
    // the flute: the melody, held
    if (loud[FLUTE] > 0.0 && now)
    {
        const double at = hertz(now->pitch) * age + 0.02 * wave(5.2 * age) * std::min(1.0, age);
        const double held = std::min(1.0, age / 0.08) * std::clamp((length - age) / 0.12, 0.0, 1.0);
        out += loud[FLUTE] * held * (0.055 * (wave(at) + 0.12 * wave(2.0 * at)) + 0.015 * breath);
    }
    // the cello: the ground of each chord, and the fifth over it
    if (loud[CELLO] > 0.0)
        for (const double pitch : {hertz(kChords[bar][0]), hertz(kChords[bar][1] - 12)})
        {
            const double at = pitch * t;
            out +=
                0.055 * loud[CELLO] * swellOf(in, 0.15, 0.08) *
                (wave(at) + 0.45 * wave(2.0 * at) + 0.25 * wave(3.0 * at) + 0.12 * wave(4.0 * at));
        }
    // the brass: the chord, swelling to the middle of each bar
    if (loud[BRASS] > 0.0)
        for (int i = 1; i < 4; ++i)
        {
            const double at = hertz(kChords[bar][i]) * t, swell = swellOf(in, 0.45, 0.35);
            out += 0.026 * loud[BRASS] * swell *
                   (wave(at) + 0.6 * swell * wave(2.0 * at) + 0.35 * swell * wave(3.0 * at));
        }
    // everybody: voices over the chord, and the melody high up in the strings
    if (loud[ENSEMBLE] > 0.0)
    {
        for (int i = 1; i < 4; ++i)
        {
            const double at = hertz(kChords[bar][i] + 12) * t;
            out += 0.018 * loud[ENSEMBLE] * swellOf(in, 0.2, 0.12) *
                   (wave(at) + wave(1.004 * at) + 0.5 * wave(2.0 * at));
        }
        if (now)
        {
            const double at = hertz(now->pitch + 12) * age;
            out += 0.03 * loud[ENSEMBLE] * std::min(1.0, age / 0.05) *
                   std::clamp((length - age) / 0.1, 0.0, 1.0) * (wave(at) + 0.4 * wave(1.003 * at));
        }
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
        return 0.07 * out + 0.16 * struck(age, 0.25) * wave(52.0 * age);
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
        return 0.040 * (twice(age) + 0.28 * twice(age - 0.55) + 0.12 * twice(age - 1.15));
    }
    case JourneySound::Bell::Echo: {
        // the tune's first two bars, and themselves again off the hills
        constexpr int kStep[] = {78, 81, 86, 85, 81, 76};
        constexpr double kWhen[] = {0.0, 0.45, 0.90, 1.70, 2.10, 2.50};
        for (int i = 0; i < 6; ++i)
            for (int again = 0; again < 3; ++again)
                out += std::pow(0.45, again) *
                       chime(kStep[i] - 12, age - kWhen[i] - 0.38 * again, 0.9);
        return 0.075 * out;
    }
    case JourneySound::Bell::Ticket: // a punch through card, and a small bell
        return 0.16 * (struck(age, 0.010) * wave(520.0 * age) +
                       struck(age - 0.06, 0.014) * wave(340.0 * age)) +
               0.10 * (chime(83, age - 0.12, 0.3) + chime(90, age - 0.20, 0.5));
    case JourneySound::Bell::Clock: { // (a bell's own notes do not fit a scale)
        constexpr double kParts[] = {0.5, 1.0, 1.19, 1.5, 2.0, 2.74};
        constexpr double kLoud[] = {0.5, 1.0, 0.5, 0.3, 0.35, 0.15};
        for (int i = 0; i < 6; ++i)
            out += kLoud[i] * struck(age, 2.4 / (1.0 + 0.6 * i)) * wave(196.0 * kParts[i] * age);
        return 0.14 * out;
    }
    case JourneySound::Bell::Clank:
        return 0.26 * (struck(age, 0.018) * wave(190.0 * age) +
                       struck(age - 0.012, 0.05) * wave(610.0 * age) * 0.5) +
               0.05 * struck(age, 0.16) * wave(1370.0 * age);
    case JourneySound::Bell::Gate: {
        // it grinds, uneven, and drops into its place
        const double grinds = struck(age, 0.5) * (age < 0.7 ? 1.0 : 0.0);
        out = grinds * (0.6 + 0.4 * wave(13.0 * age)) *
              (wave(58.0 * age + 0.4 * wave(31.0 * age)) + 0.4 * wave(171.0 * age));
        return 0.16 * out + 0.42 * struck(age - 0.7, 0.10) * wave(48.0 * age) +
               0.10 * struck(age - 0.7, 0.25) * wave(420.0 * age);
    }
    case JourneySound::Bell::Couple: {
        // buffers, the hook that falls in, and the slack running out
        out = 0.5 * struck(age, 0.07) * wave(62.0 * age) +
              0.22 * struck(age, 0.09) * wave(480.0 * age) +
              0.3 * struck(age - 0.16, 0.05) * wave(240.0 * age) +
              0.12 * struck(age - 0.16, 0.2) * wave(890.0 * age);
        for (int i = 0; i < 4; ++i)
            out += 0.10 * struck(age - 0.34 - 0.07 * i, 0.03) * wave((330.0 + 60.0 * i) * age);
        return out;
    }
    case JourneySound::Bell::Blaze: {
        const double swells = age < 0.0 ? 0.0 : std::min(1.0, age / 0.12) * std::exp(-age / 0.45);
        return 0.20 * swells *
               (wave(71.0 * age + 0.9 * wave(23.0 * age)) +
                0.5 * wave(143.0 * age + wave(37.0 * age)));
    }
    case JourneySound::Bell::Toll: { // (deep, and long in the air)
        constexpr double kParts[] = {0.5, 1.0, 1.2, 1.5, 2.0, 2.5, 3.01};
        constexpr double kLoud[] = {0.7, 1.0, 0.55, 0.35, 0.45, 0.2, 0.15};
        for (int i = 0; i < 7; ++i)
            out += kLoud[i] * struck(age, 4.5 / (1.0 + 0.55 * i)) * wave(131.0 * kParts[i] * age);
        return 0.20 * out + 0.12 * struck(age, 0.03) * wave(700.0 * age);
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
    gDistance = state.distance;
    gPan = state.pan;
    gRiding = state.riding;
    gInside = state.inside;
    gRain = state.rain;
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
    endLayers();
    ++gStarts;
}

void JourneySound::setStem(Stem stem, float weight, float seconds)
{
    if (stem < PIANO || stem >= STEMS)
        return;
    gFades[stem] = Fade{std::clamp(weight, 0.0f, 1.0f), std::max(0.0f, seconds)};
    gLayered = true;
}

void JourneySound::setAboard(unsigned int travelers, float seconds)
{
    setStem(PIANO, 1.0f, seconds);
    for (int i = GUITAR; i < STEMS; ++i)
        setStem(static_cast<Stem>(i), (travelers >> (i - 1) & 1u) != 0 ? 1.0f : 0.0f, seconds);
}

void JourneySound::endLayers()
{
    gLayered = false;
    for (std::atomic<Fade> &fade : gFades)
        fade = Fade();
}

std::array<float, JourneySound::STEMS> JourneySound::stems()
{
    std::array<float, STEMS> now = {};
    for (size_t i = 0; i < now.size(); ++i)
        now[i] = gStems[i];
    return now;
}

void JourneySound::render(double seconds, std::int16_t *output)
{
    Voice &v = gVoice;
    const bool inside = gInside;
    const Heard heard = heardFrom(static_cast<double>(gDistance), inside);
    const double rides = gRiding ? 1.0 : 0.0, cabin = inside ? 1.0 : 0.0;
    const double pan = std::clamp(static_cast<double>(gPan), -1.0, 1.0);
    if (const int starts = gStarts; starts != v.starts)
    {
        v = Voice();
        v.starts = starts;
        v.since.fill(-1.0);
        v.at = seconds;
        // (from where it is at once: it does not come from right here first)
        v.loud = heard.loud;
        v.whistle = heard.whistle;
        v.dull = heard.dull;
        v.pan = pan;
        v.rides = rides;
        v.inside = cabin;
        v.near = besideFire(static_cast<double>(gDistance));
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
    const bool lit = gLit, layered = gLayered;
    if (lit && v.whole < 0.001 && !layered)
        v.song = kSong - 1.6; // (from its beginning, after the bells)
    std::array<double, STEMS> aims = {}, steps = {};
    for (size_t i = 0; i < aims.size(); ++i)
    {
        const Fade fade = gFades[i];
        aims[i] = static_cast<double>(fade.weight);
        // (what it missed of a fade while it was muted is over as well)
        steps[i] = missed ? 1.0 : kEach / std::max(0.02, static_cast<double>(fade.seconds));
    }
    const double speed = static_cast<double>(gSpeed), light = static_cast<double>(gLight);
    const double steam = static_cast<double>(gSteam), grinds = static_cast<double>(gGrinds);
    const double rain = fallsAs(gRain), near = besideFire(static_cast<double>(gDistance));
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        v.speed += (speed - v.speed) * 6.0 * kEach;
        v.light += (light - v.light) * 3.0 * kEach;
        // (the next lamp is a dark one: what was whole fades, it does not stop)
        v.whole = std::clamp(v.whole + (lit ? 0.25 : -0.25) * kEach, 0.0, 1.0);
        v.layered = std::clamp(v.layered + (layered ? kEach : -kEach), 0.0, 1.0);
        for (size_t s = 0; s < STEMS; ++s)
            v.stems[s] += std::clamp(aims[s] - v.stems[s], -steps[s], steps[s]);
        v.noise = v.noise * 1664525u + 1013904223u;
        const double hiss = static_cast<double>(v.noise) / 2147483648.0 - 1.0;
        const auto eases = [](double &now, double to, double rate) {
            now += (to - now) * rate * kEach;
        };
        eases(v.loud, heard.loud, 8.0);
        eases(v.whistle, heard.whistle, 8.0);
        eases(v.dull, heard.dull, 8.0);
        eases(v.pan, pan, 5.0);
        eases(v.rides, rides, 4.0);
        eases(v.inside, cabin, 4.0);
        // the sea's wind: wherever one is, and no more than a breath
        v.wind += (hiss - v.wind) * 0.015;
        double out = 0.11 * v.wind;
        // The rain, while it falls: a soft wash, and drops that swell in it (no
        // clicks: a drop is as round as what it falls into)
        if (rain < v.rain) // (over, or the camera under the sea: gone in 240 ms)
            v.rain = std::max(rain, v.rain - kEach / 0.24);
        else
            eases(v.rain, rain, 0.8);
        v.drizzle += (hiss - v.drizzle) * 0.16;
        v.below += (v.drizzle - v.below) * 0.03;
        v.drops = std::max(v.drops * (1.0 - 55.0 * kEach), std::fabs(hiss) > 0.9993 ? 1.0 : 0.0);
        v.patter += (v.drops - v.patter) * 0.012;
        out +=
            v.rain * (1.0 - 0.45 * v.inside) * (0.030 + 0.045 * v.patter) * (v.drizzle - v.below);
        // The train, all of it: the air it rushes through, for whoever rides
        v.rush += (hiss - v.rush) * (0.02 + 0.0009 * std::clamp(v.speed, 0.0, 80.0));
        v.rumble += (v.wind - v.rumble) * 0.03;
        const double fast = std::clamp(v.speed / 60.0, 0.0, 1.0);
        double train = 0.11 * v.rides * (1.0 - 0.4 * v.inside) * fast * fast * v.rush;
        // its weight on the rails, warmer from within
        train += (0.5 + 0.25 * v.inside) * std::clamp(v.speed / 50.0, 0.0, 1.0) * v.rumble;
        // the wheels over the rails' joints, in pairs
        v.joint += v.speed * kEach / 12.0;
        v.joint -= std::floor(v.joint);
        const double pace = std::max(4.0, v.speed) / 12.0;
        const double first = v.joint / pace, second = (v.joint - 0.22) / pace;
        v.clack += (hiss - v.clack) * 0.25;
        train += std::min(1.0, v.speed / 12.0) * 0.045 *
                 (struck(first, 0.018) + 0.8 * struck(second, 0.018)) *
                 (v.clack * 0.6 + wave(150.0 * (first > 0.0 ? first : 0.0)));
        // the engine: puffs, closer together the faster it goes, until they
        // run into one; standing still only its fire murmurs
        v.steam += (steam - v.steam) * 5.0 * kEach;
        v.breath += (hiss - v.breath) * 0.12;
        v.chuff += std::min(11.0, 1.2 + v.speed / 11.0) * kEach;
        v.chuff -= std::floor(v.chuff);
        const double puff = std::exp(-5.0 * v.chuff) * std::min(1.0, 40.0 * v.chuff);
        const double works = v.steam * std::clamp(v.speed / 8.0, 0.0, 1.0);
        train += works * v.breath * (0.21 * puff + 0.07 * v.steam * v.steam);
        v.fire += (v.breath - v.fire) * 0.04;
        eases(v.near, near, 8.0);
        if (near <= 0.0 && v.near < 1.0e-3)
            v.near = 0.0;
        train += 0.012 * v.near * (1.0 - 0.5 * fast) * (1.0 + 0.35 * wave(0.21 * v.song)) * v.fire;
        // iron on iron
        v.grinds += (grinds - v.grinds) * 12.0 * kEach;
        v.squeal += (1050.0 + 180.0 * wave(3.1 * v.song) + 300.0 * v.breath) * kEach;
        v.squeal -= std::floor(v.squeal);
        train += v.grinds * (0.014 * wave(v.squeal) + 0.05 * v.breath);
        v.song += kEach;
        if (v.song >= kSong)
            v.song -= kSong;
        if (v.layered < 1.0)
            out += (1.0 - v.layered) * tune(v.song, v.light, v.whole);
        if (v.layered > 0.0)
        {
            out += v.layered * layers(v.song, v.stems, v.breath);
            out += 0.06 * v.layered * v.stems[FLUTE] * v.wind; // the sea's breeze
        }
        double blown = 0.0;
        for (size_t b = 0; b < v.since.size(); ++b)
            if (v.since[b] >= 0.0)
            {
                (byTrain(static_cast<Bell>(b)) ? blown : out) +=
                    bell(static_cast<Bell>(b), v.since[b]);
                v.since[b] += kEach;
                if (v.since[b] > kLongest)
                    v.since[b] = -1.0;
            }
        // the further off the train, the softer and the duller; and a little to
        // the side where it is
        v.train += (train - v.train) * v.dull;
        v.blown += (blown - v.blown) * v.dull;
        const double far = v.loud * v.train + v.whistle * v.blown;
        for (int side = 0; side < 2; ++side)
        {
            const double turned = side == 0 ? v.pan : -v.pan; // (away from this ear)
            const double level =
                std::tanh(0.85 * (out + far * (1.0 - 0.55 * std::max(0.0, turned))));
            output[2 * i + side] = static_cast<std::int16_t>(std::lround(level * 32000.0));
        }
    }
    for (size_t s = 0; s < STEMS; ++s)
        gStems[s] = static_cast<float>(v.stems[s]);
}
