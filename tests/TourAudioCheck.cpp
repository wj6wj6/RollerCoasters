#include "TourAudio.h"
#include "TourShow.h"
#include "TourStory.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace
{
// Mean square of the sound between two ride times, or how much of a pitch there
// is in it (Goertzel's sum) when hertz is given.
double level(double from, double to, double hertz = 0)
{
    std::array<std::int16_t, TourAudio::frames * 2> block{};
    double sum = 0, re = 0, im = 0;
    int count = 0;
    for (double t = from; t < to; t += static_cast<double>(TourAudio::frames) / TourAudio::rate)
    {
        TourAudio::render(t, block.data());
        for (int i = 0; i < TourAudio::frames; ++i, ++count)
        {
            const double mono = (block[2 * i] + block[2 * i + 1]) / 2.0;
            const double phase = 6.283185307179586 * hertz * count / TourAudio::rate;
            sum += mono * mono;
            re += mono * std::cos(phase);
            im += mono * std::sin(phase);
        }
    }
    return hertz > 0 ? std::hypot(re, im) / count : std::sqrt(sum / count);
}

// The original score restarted every 24 seconds. Compare two stretches
// of the same ride without large impacts, leaving room for a shared motif.
bool variedScore()
{
    using Block = std::array<std::int16_t, TourAudio::frames * 2>;
    Block a{}, b{};
    double aa = 0, bb = 0, ab = 0;
    for (int i = 0; i < 60; ++i)
    {
        const double t = 8 + 0.1 * i;
        TourAudio::render(t, a.data());
        TourAudio::render(t + 24, b.data());
        for (size_t j = 0; j < a.size(); ++j)
        {
            const double x = a[j], y = b[j];
            aa += x * x;
            bb += y * y;
            ab += x * y;
        }
    }
    return aa > 0 && bb > 0 && std::abs(ab) < 0.5 * std::sqrt(aa * bb);
}

// The music softens without disappearing in the dark. The last gift's note is
// heard with it and again as the light rises, and not before.
bool story()
{
    const auto at = [](double cue) { return TourShow::elapsedAt(cue); };
    const double out = at(TourShow::lightOut), back = at(TourShow::lightBack);
    const double dark = level(out + 0.6, back - 0.2), after = level(back + 0.1, back + 1.5);
    // Check the bell in the middle of the blackout, not just the bass rumble.
    const double bell = level(out + 1.1, out + 1.5, 293.66);
    std::printf("Tunnel bell %.0f\n", bell);
    const double last = 1174.66; // the fifth note
    const double gem = at(TourShow::gifts[TourShow::giftCount - 1].cue) + 0.6;
    const double rise = at(TourShow::lightRises) + 2.0;
    const double before = level(back + 0.1, gem - 0.1, last), given = level(gem, gem + 0.4, last),
                 waiting = level(rise - 0.4, rise, last), risen = level(rise, rise + 0.4, last);
    std::printf("dark %.0f after %.0f, last note %.0f -> %.0f, %.0f -> %.0f\n", dark, after, before,
                given, waiting, risen);
    return bell > 140 && dark < 0.6 * after && given > 4 * before && risen > 4 * waiting;
}
// Compare the old double-click slots with the gaps on a quiet stretch.
// Second differences emphasize sharp attacks over the sustained score.
bool smoothRoll()
{
    const auto energy = [](double t) {
        std::array<std::int16_t, TourAudio::frames * 2> samples{};
        TourAudio::render(t, samples.data());
        double sum = 0;
        for (size_t i = 4; i < samples.size(); ++i)
        {
            const double edge = samples[i] - 2 * samples[i - 2] + samples[i - 4];
            sum += edge * edge;
        }
        return sum;
    };
    double first = 0, second = 0, gap = 0;
    for (int n = 16; n < 36; ++n)
    {
        const double t = n * 0.49;
        first += energy(t);
        second += energy(t + 0.105);
        gap += energy(t + 0.30);
    }
    std::printf("Wheel attack energy vs gap %.2f %.2f\n", first / gap, second / gap);
    return first < 1.5 * gap && second < 1.5 * gap;
}

// The hard transient is easier to locate than the lingering bass and music.
// Measure channel energy in first differences over the first 20 ms.
double burstBalance(int index)
{
    std::array<std::int16_t, TourAudio::frames * 2> samples{};
    TourAudio::render(TourShow::elapsedAt(TourShow::tourShell(index).time) + 0.08, samples.data());
    double left = 0, right = 0;
    for (size_t i = 2; i < samples.size(); i += 2)
    {
        const double l = samples[i] - samples[i - 2];
        const double r = samples[i + 1] - samples[i - 1];
        left += l * l;
        right += r * r;
    }
    return (right - left) / (right + left + 1);
}

bool fireworks()
{
    const double end = TourShow::elapsedAt(TourShow::duration);
    const double tail = level(end - 4, end - 3.5);
    const double quiet = level(end - 0.25, end);
    std::printf("Firework tail RMS %.1f -> %.1f\n", tail, quiet);
    if (tail < 100 || quiet > tail * 0.25)
        return false;
    const double first = burstBalance(0), left = burstBalance(15), right = burstBalance(16);
    const double gold = burstBalance(17), star = burstBalance(18);
    std::printf("Fireworks first %.3f, pair %.3f %.3f, gold/star %.3f %.3f\n", first, left, right,
                gold, star);
    // The right burst overlaps the left tail by design. Check direction, not equal levels.
    return first > 0.1 && left < -0.05 && right > 0.05 && std::abs(gold) < 0.1 &&
           std::abs(star) < 0.1;
}
} // namespace

int main()
{
    const double entry = TourShow::elapsedAt(61.45);
    const double approach = level(entry - 0.5, entry);
    const double crossing = level(entry, entry + 0.5);
    std::printf("Dive RMS %.0f -> %.0f\n", approach, crossing);
    if (crossing < 100 || crossing > 2 * approach)
        return 1;
    if (!variedScore())
    {
        std::puts("Missing music or repeated 24-second score");
        return 1;
    }
    if (!story() || !fireworks() || !smoothRoll())
        return 1;
    using Block = std::array<std::int16_t, TourAudio::frames * 2>;
    Block a{}, b{};
    for (double cue : {12.0, 36.12, 41.1, 61.45, 81.2, 93.68, 117.12, 119.0})
    {
        const double t = TourShow::elapsedAt(cue);
        TourAudio::render(t, a.data());
        const double later = TourShow::advance(cue, 5);
        const double back = TourShow::advance(later, -5);
        const double target = TourShow::elapsedAt(later);
        if (std::abs(target - t - 5) > 1e-7 || std::abs(back - cue) > 1e-7)
            return 1;
        TourAudio::render(target, b.data());
        TourAudio::render(TourShow::elapsedAt(back), b.data());
        if (a != b || std::all_of(a.begin(), a.end(), [](int x) { return std::abs(x) < 100; }))
            return 1;
    }
    TourAudio::render(TourShow::elapsedAt(36.12) + 0.05, a.data());
    double left = 0, right = 0;
    for (int i = 0; i < TourAudio::frames; ++i)
    {
        left += std::abs(a[2 * i]);
        right += std::abs(a[2 * i + 1]);
    }
    if (left <= right)
        return 1;
    for (double t : {-1.0, TourShow::elapsedAt(TourShow::duration)})
    {
        TourAudio::render(t, a.data());
        if (a != Block{})
            return 1;
    }
    std::puts("Stereo, replay and tour boundaries passed");
    return 0;
}
