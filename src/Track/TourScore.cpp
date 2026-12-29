#include "TourAudio.h"
#include "TourShow.h"
#include "TourStory.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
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

// One second of rocket flight, then a short report and scattered embers.
// Absolute shell age keeps every pop in place after pausing or seeking.
double firework(double age, size_t shell)
{
    const double seed = 4096.0 * static_cast<double>(shell + 1);
    const double pitch = 1.0 + 0.16 * noise(seed);
    if (age < 0)
    {
        const double u = age + 1;
        const double trail = envelope(u, 0.055, 0.75) * std::min(1.0, -age * 5);
        return trail * (0.055 * noise(seed + u * 4600) + 0.017 * wave(pitch * u * (590 + 360 * u)));
    }

    const double a = pitch * age;
    const double snap = envelope(a, 0.0018, 0.057) *
                        (0.33 * noise(seed + a * 1800) + 0.14 * noise(seed + a * 8500));
    const double bloom =
        envelope(a, 0.007, 0.21) *
        (0.25 * noise(seed + a * 275) + 0.11 * wave(78 * a + 1.8 * (1 - std::exp(-48 * a))));
    // Jitter both the spacing and the brightness of the little trailing pops.
    const double tick = a * 14;
    const double n = std::floor(tick);
    const double jitter = noise(seed + 37 * n);
    const double since = (tick - n - 0.24 - 0.2 * jitter) / 14;
    const double sparks = envelope(a, 0.27, 0.62) * envelope(since, 0.0006, 0.008) *
                          (0.34 + 0.22 * jitter) * noise(seed + a * 9600);
    return (snap + bloom + sparks) * std::min(1.0, (2.1 - age) * 4);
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
           reef = TourShow::elapsedAt(61.45), dive = TourShow::elapsedAt(61.82),
           whale = TourShow::elapsedAt(81.2), squid = TourShow::elapsedAt(93.68),
           surface = TourShow::elapsedAt(104), lightOut = TourShow::elapsedAt(TourShow::lightOut),
           lightBack = TourShow::elapsedAt(TourShow::lightBack),
           rising = TourShow::elapsedAt(TourShow::lightRises),
           arrival = TourShow::elapsedAt(TourShow::arrival),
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

// Each phrase spans two landmarks on the ride. Pitch numbers are MIDI
// semitones, zero is a rest. Let the rail timing stretch the space between
// notes, never their pitch. The five gift bells keep their own register.
struct Phrase
{
    double cue;
    int bass;
    int harmony[3];
    int keys[8];
    double touch = 1.0;
};

constexpr Phrase score[] = {
    // Dawn: a question in the upper voice, answered from below.
    {0, 38, {57, 61, 66}, {57, 69, 0, 64, 66, 0, 0, 61}, 0.85},
    {4, 42, {54, 59, 64}, {62, 0, 0, 0, 57, 59}},
    {7.5, 43, {54, 59, 62}, {0, 66, 0, 69, 71, 0, 0, 62}},
    {11, 40, {55, 59, 66}, {64, 0, 59, 0, 0, 62, 0, 66}},
    {14, 45, {55, 61, 64}, {69, 0, 0, 0, 0, 64}},
    // Crest and descent: widen the voicings, then shorten each reply.
    {18, 47, {54, 62, 69}, {0, 73, 74, 0, 69, 0, 66}},
    {21, 43, {59, 62, 69}, {71, 0, 66, 62, 0, 57, 0, 59}},
    {24, 38, {57, 64, 66}, {57, 62, 0, 66, 64, 0, 0, 54}},
    {27, 37, {57, 61, 64}, {52, 0, 57, 0, 61, 64, 0, 69}},
    // Lava and the arch: low paired strikes. Leave the impacts exposed.
    {30, 35, {54, 57, 62}, {59, 54, 0, 0, 62, 59, 0, 54}},
    {33, 31, {50, 57, 59}, {0, 0, 55, 50, 0, 54, 55}},
    {35.6, 30, {49, 55, 59}, {0, 0, 0, 0, 54, 0, 49}},
    {38.5, 35, {54, 61, 62}, {47, 54, 0, 61, 62}, 1.15},
    {41, 28, {47, 54, 59}, {0, 0, 0, 0, 0, 59}},
    // Under the leaves: the opening intervals in a different order.
    {44.5, 43, {54, 59, 62}, {0, 62, 66, 0, 0, 59, 0, 57}},
    {48, 45, {52, 59, 62}, {64, 0, 0, 69, 0, 71, 69}},
    {51, 42, {57, 61, 64}, {66, 0, 61, 0, 57, 0, 61, 64}},
    {54, 43, {55, 62, 66}, {0, 71, 0, 69, 0, 66, 62}},
    {57, 40, {55, 59, 62}, {64, 0, 0, 0, 0, 69, 71, 74}},
    {60, 45, {52, 57, 62}, {73, 0, 69}},
    // Reef: long, overlapping swells with isolated glass notes.
    {61.45, 38, {54, 61, 64}, {0, 0, 66, 0, 0, 61, 0, 64}},
    {65, 37, {52, 59, 64}, {0, 71, 0, 0, 68, 0, 64}},
    {68, 35, {54, 61, 66}, {62, 0, 0, 0, 0, 69, 0, 66}},
    {71, 40, {55, 59, 66}, {0, 64, 0, 0, 71, 0, 74}},
    {74, 43, {57, 62, 66}, {69, 0, 0, 66, 0, 0, 59}},
    {77, 42, {52, 57, 61}, {0, 61, 0, 64, 66, 0, 0, 57}},
    {80, 35, {54, 62, 69}, {59}, 0.75},
    {82.5, 38, {57, 61, 66}, {0, 0, 64, 66, 0, 0, 73}},
    {85, 40, {55, 62, 66}, {71, 0, 0, 0, 66, 0, 62, 64}},
    {88, 37, {52, 57, 59}, {61, 0, 59, 0, 0, 52}},
    // In the dark, keep one clear bell below the returning gift tones.
    {91, 35, {50, 54, 61}, {54, 0, 0, 61}},
    {93.5, 31, {50, 57, 59}, {0, 0, 0, 0, 62}, 0.74},
    {TourShow::lightBack, 38, {54, 57, 64}, {69, 0, 0, 0, 66, 0, 64, 62}, 1.12},
    // Surface and home: let the question resolve over the last star.
    {99, 43, {54, 59, 62}, {59, 62, 0, 66, 0, 69, 0, 71}},
    {102, 45, {55, 59, 64}, {0, 73, 0, 69, 0, 64, 66}},
    {105, 47, {54, 62, 69}, {69, 0, 64, 66, 0, 61, 62}},
    {109, 43, {59, 62, 69}, {66, 0, 71, 0, 74, 0, 69, 66}},
    {112.5, 45, {52, 59, 61}, {64, 0, 61, 0, 57, 0, 64}},
    {116, 38, {54, 61, 69}, {62, 0, 0, 0, 0, 0, 0, 0}},
    {TourShow::arrival, 0, {}, {}}};

struct Note
{
    double start, hz, gain, pan, length;
    bool bowed;
};

struct Arrangement
{
    std::array<Note, std::size(score) * 24> notes{};
    size_t count = 0;
    Arrangement()
    {
        for (size_t i = 0; i + 1 < std::size(score); ++i)
        {
            const Phrase &p = score[i];
            const double start = TourShow::elapsedAt(p.cue);
            const double length = TourShow::elapsedAt(score[i + 1].cue) - start;
            const size_t first = count;
            const auto add = [&](int pitch, double offset, double gain, double pan, double sustain,
                                 bool bowed = false) {
                if (pitch != 0)
                    notes[count++] = {start + offset, 440 * std::exp2((pitch - 69) / 12.0),
                                      gain,           pan,
                                      sustain,        bowed};
            };
            const bool lava = p.cue >= 30 && p.cue < 41;
            const bool reef = p.cue >= 61.45 && p.cue < 90;
            const bool home = p.cue >= 99;
            const double bed = p.cue < 7                    ? 0.38
                               : p.cue == 41 || p.cue == 80 ? 0.42
                               : lava                       ? 0.64
                               : reef                       ? 0.78
                               : home                       ? 1.04
                                                            : 0.86;
            add(p.bass, 0, 0.055 * bed, 0, length);
            for (int j = 0; j < 3; ++j)
                add(p.harmony[j], 0, 0.024 * bed, (j - 1) * 0.32, length);
            // Let the top chord tone bloom an octave higher on the ridge,
            // then bring the strings back across the bay.
            if ((p.cue >= 14 && p.cue < 27) || p.cue >= 99)
                add(p.harmony[2] + 12, 0, p.cue >= 99 ? 0.025 : 0.017, 0.0, length, true);
            // Rolling piano chords on departure, then a sparser answer in the trees.
            if (p.cue < 14 || (p.cue >= 44 && p.cue < 58) || home)
            {
                add(p.bass + 12, 0.014, 0.056, -0.26, 0);
                add(p.harmony[0], 0.055, 0.036, -0.14, 0);
                add(p.harmony[1], length * 0.35, 0.029, 0.19, 0);
            }
            if (lava || (p.cue >= 102 && p.cue < 116))
            {
                for (int k = 0; k < 8; ++k)
                    if (k != 3 && k != 6)
                        add(p.harmony[(static_cast<size_t>(k) + i) % 3] - (lava ? 12 : 0),
                            length * (k + 0.5) / 8, (k % 3 == 0 ? 0.058 : 0.033),
                            k % 2 != 0 ? -0.30 : 0.3, 0);
            }
            if (reef && p.cue != 80)
                add(p.harmony[1] + 12, length * 0.68, 0.034, 0.42, 0);
            for (int j = 0; j < 8; ++j)
                add(p.keys[j], length * j / 8, p.touch * (j % 4 == 0 ? 0.092 : 0.074),
                    (p.keys[j] - 62) * 0.018, 0);
            // Keep equal starts in mix order without allocating on the audio thread.
            for (size_t n = first + 1; n < count; ++n)
                for (size_t j = n; j > first && notes[j].start < notes[j - 1].start; --j)
                    std::swap(notes[j], notes[j - 1]);
        }
    }
};

// A slow detuned bed, felt keys above water and longer, glassier tones below.
// Mix only notes touching this block. All envelopes use absolute
// ride time so a seek, pause or replay does not need any synthesizer state.
struct MusicBlock
{
    double mid[TourAudio::frames]{}, side[TourAudio::frames]{};
    MusicBlock(double seconds, const Timeline &cues)
    {
        static const Arrangement song;
        for (size_t n = 0; n < song.count; ++n)
        {
            const Note &note = song.notes[n];
            const double age = seconds - note.start;
            if (age < -static_cast<double>(TourAudio::frames) / TourAudio::rate)
                break;
            const bool pad = note.length > 0;
            const double end = pad ? note.length + 1.6 : 5.5;
            if (age >= end)
                continue;
            const bool glass = note.start >= cues.reef && note.start < cues.surface;
            for (int i = 0; i < TourAudio::frames; ++i)
            {
                const double a = age + static_cast<double>(i) / TourAudio::rate;
                if (a < 0 || a >= end)
                    continue;
                const double phase = note.hz * a;
                double sample;
                double space = 0;
                if (pad)
                {
                    const double swell = std::min({1.0, a / 1.6, (end - a) / 1.6});
                    const double shape = swell * swell * (3 - 2 * swell);
                    if (note.bowed)
                    {
                        const double bow = phase + 0.036 * wave(4.7 * a);
                        const double other = wave(phase * 0.996 + 0.03 * wave(5.1 * a));
                        sample = shape * (0.64 * wave(bow) + 0.36 * other + 0.23 * wave(2 * bow) +
                                          0.12 * wave(3 * bow));
                        space = shape * 0.26 * (other - wave(bow));
                    }
                    else
                        sample = shape * (0.72 * wave(phase) + 0.28 * wave(phase * 1.003) +
                                          0.18 * wave(phase * 2));
                }
                else
                {
                    const double body =
                        wave(phase) + 0.24 * wave(phase * 1.002) +
                        (glass ? 0.11 * wave(phase * 2.001 + 0.08 * wave(a * 2.6))
                               : 0.28 * wave(phase * 2.0007) + 0.115 * wave(phase * 3.004));
                    const double tine =
                        glass ? 0.41 * wave(phase * 2.71)
                              : 0.055 * wave(phase * 4.012) + 0.022 * wave(phase * 5.023);
                    // Soft reflections from opposite sides. Reconstruct the
                    // ringing strings directly, with no delay buffer to reset.
                    const double early = a - 0.087;
                    const double late = a - (glass ? 0.61 : 0.34);
                    const double l =
                        0.23 * envelope(early, 0.07, 1.45) * wave(early * note.hz * 0.997);
                    const double r =
                        0.16 * envelope(late, 0.12, 1.68) * wave(late * note.hz * 1.004);
                    const double tail = std::min(1.0, (end - a) * 2);
                    space = tail * (r - l) * 0.7;
                    sample =
                        tail * (envelope(a, glass ? 0.045 : 0.009, glass ? 1.35 : 0.92) * body +
                                envelope(a, 0.006, 0.31) * tine + l + r);
                }
                const double value = note.gain * sample;
                mid[i] += value;
                side[i] += value * note.pan + note.gain * space;
            }
        }
    }
};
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
    const MusicBlock music(seconds, cues);
    for (int i = 0; i < frames; ++i)
    {
        const double t = seconds + static_cast<double>(i) / rate;
        if (t < 0 || t >= cues.end)
        {
            output[2 * i] = output[2 * i + 1] = 0;
            continue;
        }
        const auto ramp = [](double x) { return std::clamp(x, 0.0, 1.0); };
        // The camera crosses after the first cart. Crossfade the existing
        // wind and wheel noise into filtered currents without a splash attack.
        const double crossing = ramp((t - cues.dive + 0.65) / 1.3);
        const double water =
            crossing * crossing * (3 - 2 * crossing) * ramp((cues.surface - t) * 0.5);
        const double lift = ramp((t - cues.surface) / 8);
        const double air = noise(t * 1150), deep = noise(t * 140), grit = noise(t * 8700);
        // A quiet, continuous rumble with slow variation. Sample by ride time
        // so seeking or resuming never restarts a wheel attack.
        // Only the bay, score and shells continue once the train stops.
        const double coast = ramp((cues.arrival - t) / 0.8);
        const double wheels = (0.012 + 0.003 * noise(t * 0.7 + 31)) * noise(t * 230 + 97);
        // Keep the melody audible over the underwater rumble. Ease back to
        // full volume as the guide relights, without a sudden change in gain.
        const double dark =
            ramp((t - cues.lightOut + 0.7) / 0.9) * ramp((cues.lightBack - t) / 0.65);
        const double musicGain = 1 - 0.30 * dark * dark * (3 - 2 * dark);
        const double scoreGain = (1 + 0.22 * lift) * musicGain;
        double centre = music.mid[i] * scoreGain + 0.04 * deep +
                        (1 - 0.9 * water) * coast * (wheels + 0.018 * air);
        double side = music.side[i] * scoreGain + 0.011 * noise(t * 280 + 75);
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
        if (water > 0)
        {
            const double current = water * (0.012 + 0.006 * noise(0.42 * t + 19));
            centre += current * noise(88 * t + 23);
            side += current * 0.55 * noise(112 * t + 41);
        }
        const double call = t - cues.whale + 2.6;
        if (call > 0 && call < 5)
        {
            const double phase = 175 * call + 11 * wave(call * 0.19);
            pan(0.14 * std::pow(wave(call * 0.1), 2) * (wave(phase) + 0.26 * wave(phase * 2.01)),
                0.45 - 0.18 * call);
        }
        centre += envelope(t - cues.squid + 0.22, 0.10, 0.61) * (0.13 * wave(53 * t) + 0.16 * deep);
        if (t >= cues.bursts.front() - 1)
            for (size_t k = 0; k < cues.bursts.size(); ++k)
            {
                const double age = t - cues.bursts[k] - 0.08;
                if (age >= -1 && age < 2.1)
                    // Reflections diffuse the late crackles across the bay.
                    pan(firework(age, k), burstPan[k] * (1 - 0.72 * ramp((age - 0.15) / 0.55)));
            }
        const double gain = 26000 * ramp(t * 2) * ramp((cues.end - t) / 2.9);
        output[2 * i] = static_cast<std::int16_t>(gain * std::tanh(centre - side));
        output[2 * i + 1] = static_cast<std::int16_t>(gain * std::tanh(centre + side));
    }
}
