#include "TourAudio.h"
#include "TourShow.h"
#include "TourStory.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace
{
double wave(double cycles)
{
    return std::sin(6.283185307179586 * cycles);
}

double envelope(double age, double attack, double decay)
{
    if (age < 0 || age > decay * 8)
        return 0;
    return (1 - std::exp(-age / attack)) * std::exp(-age / decay);
}

// Interpolated noise. Seeking never depends on an RNG state.
double noise(double phase)
{
    const auto value = [](std::uint32_t n) {
        n ^= n >> 16;
        n *= 0x7feb352du;
        n ^= n >> 15;
        n *= 0x846ca68bu;
        n ^= n >> 16;
        return n / 2147483648.0 - 1;
    };
    const auto i = static_cast<std::uint32_t>(phase);
    const double f = phase - i;
    return value(i) * (1 - f) + value(i + 1) * f;
}

// Stereo placement at burst time, measured in the 16:9 Auto Ride shot
// (project the shell centre onto the horizontal screen axis, positive right).
// Keep the mix stable across manual cuts and the original 0.44 pan limit.
// The final gold sphere and white star share the centre of the frame.
constexpr double burstPan[] = {0.44,  0.35, 0.20, 0.25,  0.15, 0.39,  0.11, 0.02, 0.21, -0.02,
                               -0.21, 0.31, 0.06, -0.26, 0.34, -0.23, 0.28, 0.0,  0.0};
static_assert(std::size(burstPan) == TourShow::shellCount);

struct Timeline
{
    double descent = TourShow::elapsedAt(22), bamboo = TourShow::elapsedAt(46),
           mine = TourShow::elapsedAt(36.12), arch = TourShow::elapsedAt(41.1),
           splash = TourShow::elapsedAt(61.45), whale = TourShow::elapsedAt(81.2),
           squid = TourShow::elapsedAt(93.68), surface = TourShow::elapsedAt(104),
           lightOut = TourShow::elapsedAt(TourShow::lightOut),
           lightBack = TourShow::elapsedAt(TourShow::lightBack),
           rising = TourShow::elapsedAt(TourShow::lightRises),
           end = TourShow::elapsedAt(TourShow::duration);
    std::array<double, TourShow::giftCount> gifts{};
    std::array<double, TourShow::shellCount> bursts{};
    Timeline()
    {
        for (size_t i = 0; i < gifts.size(); ++i)
            gifts[i] = TourShow::elapsedAt(TourShow::gifts[i].cue);
        for (int i = 0; i < TourShow::shellCount; ++i)
            bursts[static_cast<size_t>(i)] = TourShow::elapsedAt(TourShow::tourShell(i).time);
    }
};

// A four-chord bell motif. The longer notes underwater leave space for the whale.
double music(double t, double water, double lift)
{
    constexpr double chords[][4] = {{146.83, 220, 293.66, 369.99},
                                    {110, 164.81, 277.18, 329.63},
                                    {123.47, 185, 293.66, 369.99},
                                    {98, 146.83, 246.94, 293.66}};
    constexpr int melody[] = {1, 2, 3, 2, 1, 3, 2, 3};
    const int beat = static_cast<int>(t / 0.75);
    double out = 0;
    for (int i = beat; i >= 0 && i >= beat - 6; --i)
    {
        const auto &chord = chords[(i / 8) % 4];
        const double age = t - 0.75 * i;
        const double tail = std::clamp((5.25 - age) * 2, 0.0, 1.0);
        if (i % 8 == 0 || i % 8 == 4)
            out += 0.085 * tail * envelope(age, 0.32, 1.85) *
                   (wave(age * chord[0]) + 0.48 * wave(age * chord[1]));
        const double phase = age * chord[melody[i % 8]] * 2;
        const double gain = i % 2 == 0 ? 0.072 : 0.026 * (1 - water + lift);
        out += gain * tail * envelope(age, 0.012, 0.67) *
               (wave(phase) + 0.32 * wave(phase * 1.002) + 0.14 * wave(phase * 2.01));
    }
    return out;
}

// The light's tune (TourStory.h): the first `count` of its five notes, one more
// at every gift, and all of them as it rises to become the last star.
double lightTune(double age, size_t count, double spacing)
{
    constexpr double notes[TourShow::giftCount] = {587.33, 659.26, 739.99, 880, 1174.66};
    double out = 0;
    for (size_t i = 0; i < count; ++i)
    {
        const double since = age - spacing * static_cast<double>(i);
        if (since >= 0 && since < 4)
            out += envelope(since, 0.006, 0.55) *
                   (wave(since * notes[i]) + 0.35 * wave(since * notes[i] * 2.005) +
                    0.12 * wave(since * notes[i] * 3.01));
    }
    return out;
}
} // namespace

void TourAudio::render(double seconds, std::int16_t *output)
{
    static const Timeline cues;
    for (int i = 0; i < frames; ++i)
    {
        const double t = seconds + static_cast<double>(i) / rate;
        if (t < 0 || t >= cues.end)
        {
            output[2 * i] = output[2 * i + 1] = 0;
            continue;
        }
        const auto ramp = [](double x) { return std::clamp(x, 0.0, 1.0); };
        const double water = ramp((t - cues.splash) * 0.8) * ramp((cues.surface - t) * 0.5);
        const double lift = ramp((t - cues.surface) / 8);
        const double air = noise(t * 1150), deep = noise(t * 140), grit = noise(t * 8700);
        // A quiet, continuous rumble with slow variation. Sample by ride time
        // so seeking or resuming never restarts a wheel attack.
        const double wheels = (0.012 + 0.003 * noise(t * 0.7 + 31)) * noise(t * 230 + 97);
        // Keep the melody audible over the underwater rumble. Ease back to
        // full volume as the guide relights, without a sudden change in gain.
        const double dark =
            ramp((t - cues.lightOut + 0.7) / 0.9) * ramp((cues.lightBack - t) / 0.65);
        const double musicGain = 1 - 0.30 * dark * dark * (3 - 2 * dark);
        double centre = music(t, water, lift) * (1 + 0.40 * lift) * musicGain + 0.04 * deep +
                        (1 - 0.9 * water) * (wheels + 0.018 * air);
        double side = 0.011 * noise(t * 280 + 75);
        const auto pan = [&](double sample, double balance) {
            centre += sample;
            side += sample * balance;
        };
        for (size_t k = 0; k < cues.gifts.size(); ++k)
            if (t >= cues.gifts[k] && t < cues.gifts[k] + 5)
                centre += 0.085 * lightTune(t - cues.gifts[k], k + 1, 0.15);
        if (t >= cues.rising)
            centre += 0.12 * lightTune(t - cues.rising, cues.gifts.size(), 0.5);
        const double drop = t - cues.descent;
        centre += (air * 0.057 + deep * 0.052) * std::exp(-drop * drop / 18);
        for (double start : {3.2, 3.45, 6.1, cues.bamboo - 1.1, cues.bamboo, cues.bamboo + 0.23})
        {
            const double age = t - start;
            if (age >= 0 && age < 0.35)
                pan(0.048 * envelope(age, 0.018, 0.072) *
                        wave((1360 + 160 * wave(start)) * age + 840 * age * age +
                             2 * wave(9 * age)),
                    0.65 * wave(start));
        }
        const auto impact = [&](double age) {
            if (age < 0 || age > 3)
                return 0.0;
            return envelope(age, 0.006, 0.47) *
                       (0.37 * deep + 0.18 * wave(46 * age + 3.7 * (1 - std::exp(-24 * age)))) +
                   envelope(age, 0.001, 0.10) * (0.31 * air + 0.13 * grit);
        };
        const double mine = t - cues.mine;
        pan(impact(mine) + 0.07 * grit * ramp(mine + 2.4) * ramp(-mine * 10), -0.54);
        const double dragon = t - cues.arch;
        centre += impact(dragon);
        const double sweep = std::exp(-2.4 * (dragon - 1.15) * (dragon - 1.15));
        pan(sweep * (0.27 * deep + 0.11 * air + 0.075 * wave(69 * t + 0.7 * wave(t * 6))),
            0.8 * std::tanh(3 * (1.15 - dragon)));
        centre += envelope(t - cues.splash, 0.018, 0.54) * (0.4 * air + 0.20 * grit);
        const double call = t - cues.whale + 2.6;
        if (call > 0 && call < 5)
        {
            const double phase = 175 * call + 11 * wave(call * 0.19);
            pan(0.14 * std::pow(wave(call * 0.1), 2) * (wave(phase) + 0.26 * wave(phase * 2.01)),
                0.45 - 0.18 * call);
        }
        centre += envelope(t - cues.squid + 0.22, 0.10, 0.61) * (0.13 * wave(53 * t) + 0.16 * deep);
        if (t >= cues.bursts.front())
            for (size_t k = 0; k < cues.bursts.size(); ++k)
            {
                const double age = t - cues.bursts[k] - 0.08;
                if (age >= 0 && age < 1.5)
                    pan(0.55 * impact(age) + 0.075 * grit * envelope(age, 0.18, 0.31), burstPan[k]);
            }
        const double gain = 26000 * ramp(t * 2) * ramp((cues.end - t) * 2);
        output[2 * i] = static_cast<std::int16_t>(gain * std::tanh(centre - side));
        output[2 * i + 1] = static_cast<std::int16_t>(gain * std::tanh(centre + side));
    }
}
