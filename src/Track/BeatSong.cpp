/************************************************************************
     File:        BeatSong.cpp

     Comment:     See BeatSong.h.

*************************************************************************/

#include "BeatSong.h"

#include <algorithm>
#include <cmath>

#include "TourAudio.h"

namespace
{
// A part of the song: its bars, eight half beats each (0 rests), and the
// chord under each.
using Bar = int[8];
constexpr int kAm = 0, kF = 1, kC = 2, kG = 3;
constexpr int kChords[4][3] = {{57, 60, 64}, {53, 57, 60}, {55, 60, 64}, {55, 59, 62}};
constexpr int kRoots[4] = {45, 41, 48, 43};

constexpr Bar kQuiet[4] = {{76, 0, 0, 0, 72, 0, 0, 0},
                           {69, 0, 0, 0, 72, 0, 0, 0},
                           {76, 0, 0, 0, 79, 0, 0, 0},
                           {74, 0, 0, 0, 71, 0, 0, 0}};
constexpr Bar kVerse[8] = {{76, 0, 72, 0, 74, 0, 72, 0}, {69, 0, 72, 0, 77, 0, 76, 0},
                           {76, 0, 74, 0, 72, 0, 67, 0}, {71, 0, 74, 0, 74, 0, 0, 0},
                           {76, 0, 72, 0, 74, 0, 76, 0}, {77, 0, 76, 0, 72, 0, 69, 0},
                           {72, 0, 74, 0, 76, 0, 79, 0}, {79, 0, 77, 0, 74, 0, 0, 0}};
constexpr Bar kBuild[4] = {{72, 0, 74, 0, 76, 0, 72, 0},
                           {74, 0, 76, 0, 77, 0, 74, 0},
                           {76, 0, 77, 0, 79, 0, 76, 0},
                           {79, 0, 79, 0, 81, 0, 83, 0}};
constexpr Bar kChorus[8] = {{81, 0, 79, 0, 77, 0, 76, 77}, {79, 0, 77, 0, 74, 0, 0, 0},
                            {76, 0, 72, 0, 76, 0, 79, 76}, {76, 0, 74, 0, 72, 0, 0, 0},
                            {81, 0, 79, 0, 77, 0, 76, 77}, {79, 0, 81, 0, 83, 0, 79, 0},
                            {84, 0, 81, 0, 79, 0, 76, 79}, {76, 0, 74, 0, 72, 0, 0, 0}};
constexpr int kVerseChords[4] = {kAm, kF, kC, kG}, kChorusChords[4] = {kF, kG, kAm, kC};

struct Part
{
    int from; // its first bar
    const Bar *bars;
    int count;
    const int *chords;
    float loud;
};
constexpr Part kParts[] = {
    {1, kQuiet, 4, kVerseChords, 0.2f},   {5, kVerse, 8, kVerseChords, 0.45f},
    {13, kBuild, 4, kChorusChords, 0.7f}, {17, kChorus, 8, kChorusChords, 1.0f},
    {25, kQuiet, 4, kVerseChords, 0.25f}, {29, kChorus, 8, kChorusChords, 1.0f},
    {37, kQuiet, 0, kVerseChords, 0.15f}};
constexpr double kBeatLength = 0.5, kBarLength = 2.0; // as kBeat and kBar
constexpr double kTurn = 6.283185307179586;

const Part *partOf(int bar)
{
    const Part *found = nullptr;
    for (const Part &part : kParts)
        if (bar >= part.from)
            found = &part;
    return found;
}

double hertz(int pitch)
{
    return 440.0 * std::pow(2.0, (pitch - 69) / 12.0);
}

double wave(double cycles)
{
    return std::sin(kTurn * cycles);
}

double noise(double t)
{
    auto n = static_cast<std::uint32_t>(t * TourAudio::rate);
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    n ^= n >> 16;
    return n / 2147483648.0 - 1.0;
}

double struck(double age, double attack, double decay)
{
    return age < 0.0 || age > decay * 7.0
               ? 0.0
               : (1.0 - std::exp(-age / attack)) * std::exp(-age / decay);
}

double drums(double t, float strength)
{
    double out = 0.0;
    const double beat = std::floor(t / kBeatLength);
    const double age = t - beat * kBeatLength;
    const int which = static_cast<int>(beat) % 4;
    if (t < kBarLength) // the count
        return 0.3 * struck(age, 0.001, 0.03) * wave((which == 0 ? 1320.0 : 880.0) * age);
    if (strength > 0.6f || (strength > 0.3f && which % 2 == 0))
        out += 0.62 * struck(age, 0.002, 0.11) *
               wave(48.0 * age + 3.2 * (1.0 - std::exp(-34.0 * age)));
    if (strength > 0.4f && which % 2 == 1)
        out += 0.2 * struck(age, 0.001, 0.06) * noise(t);
    if (strength > 0.3f)
    {
        const double half = std::fmod(t + 0.5 * kBeatLength, kBeatLength);
        out += (strength > 0.6f ? 0.1 : 0.05) * struck(half, 0.0005, 0.022) *
               (noise(t) - noise(t - 1.0 / TourAudio::rate));
    }
    return out;
}

double chords(double t, float strength)
{
    const int bar = static_cast<int>(t / kBarLength);
    const Part *const part = partOf(bar);
    if (!part)
        return 0.0;
    const int chord = part->chords[(bar - part->from) % 4];
    const double age = t - bar * kBarLength;
    double out = 0.0;
    const double held = std::min(1.0, age * 8.0) * std::min(1.0, (kBarLength - age) * 8.0);
    for (const int pitch : kChords[chord])
        out += 0.035 * held * (wave(hertz(pitch) * t) + 0.5 * wave(hertz(pitch) * 1.004 * t));
    // the bass on every half beat when it is loud, else once a half bar
    const double every = strength > 0.6f ? 0.25 : 1.0;
    const double since = std::fmod(age, every), root = hertz(kRoots[chord]);
    out += (strength > 0.6f ? 0.17 : 0.13) * struck(since, 0.006, every * 0.55) *
           (wave(root * since) + 0.45 * wave(2.0 * root * since) + 0.2 * wave(3.0 * root * since));
    return out;
}

double tune(double t, float strength)
{
    const std::vector<BeatSong::Note> &all = BeatSong::notes();
    auto next = std::upper_bound(all.begin(), all.end(), t, [](double at, const BeatSong::Note &n) {
        return at < static_cast<double>(n.at);
    });
    double out = 0.0;
    for (int back = 0; back < 6 && next != all.begin(); ++back)
    {
        --next;
        const double age = t - static_cast<double>(next->at), pitch = hertz(next->pitch);
        out += struck(age, 0.004, 0.24) *
               (wave(pitch * age) + 0.34 * wave(2.0 * pitch * age) + 0.2 * wave(3.0 * pitch * age));
        // an echo of it, half a beat and a half later
        out += 0.25 * struck(age - 0.375, 0.004, 0.2) * wave(pitch * (age - 0.375));
    }
    return out * (0.15 + 0.05 * static_cast<double>(strength));
}
} // namespace

const std::vector<BeatSong::Note> &BeatSong::notes()
{
    static const std::vector<Note> all = [] {
        std::vector<Note> out;
        int last = 0, key = 1, same = 0;
        for (const Part &part : kParts)
            for (int bar = 0; bar < part.count; ++bar)
                for (int i = 0; i < 8; ++i)
                {
                    Note note;
                    note.pitch = part.bars[bar][i];
                    if (note.pitch == 0)
                        continue;
                    note.at = static_cast<float>(part.from + bar) * kBar +
                              static_cast<float>(i) * 0.5f * kBeat;
                    // up is right and down is left, but never one key for long
                    int wanted = note.pitch > last ? 1 : (note.pitch < last ? 0 : key);
                    same = wanted == key ? same + 1 : 1;
                    if (same > 3)
                    {
                        wanted = 1 - key;
                        same = 1;
                    }
                    note.key = key = wanted;
                    last = note.pitch;
                    out.push_back(note);
                }
        return out;
    }();
    return all;
}

float BeatSong::loud(float seconds)
{
    const auto of = [](float at) {
        const Part *const part = partOf(static_cast<int>((std::max)(0.0f, at) / kBar));
        return part ? part->loud : 0.1f;
    };
    const float into =
        std::fmod((std::max)(0.0f, seconds), kBar) / kBar; // eased over the bar's end
    const float eased = into < 0.6f ? 0.0f : (into - 0.6f) / 0.4f;
    return of(seconds) + (of(seconds + kBar) - of(seconds)) * eased * eased * (3.0f - 2.0f * eased);
}

void BeatSong::render(double seconds, std::int16_t *output)
{
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        const double t = seconds + static_cast<double>(i) / TourAudio::rate;
        double centre = 0.0, side = 0.0;
        if (t >= 0.0 && t < static_cast<double>(kLength))
        {
            const Part *const part = partOf(static_cast<int>(t / kBarLength));
            const float strength = part ? part->loud : 0.1f;
            const double melody = tune(t, strength);
            centre = melody + drums(t, strength) + chords(t, strength);
            side = 0.12 * melody * wave(0.4 * t);
            const double left = static_cast<double>(kLength) - t;
            centre *= std::min(1.0, left);
            side *= std::min(1.0, left);
        }
        output[2 * i] = static_cast<std::int16_t>(26000.0 * std::tanh(centre - side));
        output[2 * i + 1] = static_cast<std::int16_t>(26000.0 * std::tanh(centre + side));
    }
}
