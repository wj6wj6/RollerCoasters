/************************************************************************
     File:        TourShow.cpp

     Comment:     Where the train is at each moment of the show, and how long the
                  ride takes it to get there. See TourShow.h.

*************************************************************************/

#include <algorithm>
#include <cmath>
#include <math.h>
#include <stdlib.h>
#include <vector>

#include "TourShow.h"
#include "GrandTour.h"

using namespace TourShow;
using GrandTour::ridePoint;

namespace
{
// Integrate travel time along the actual B-spline once. Speed relaxes over
// distance so momentum carries out of dips even when seeking backwards.
constexpr int paceHz = 60;
constexpr int lastTick = static_cast<int>(TourShow::arrival) * paceHz;

std::vector<float> ridePace()
{
    using TourShow::Cue;
    using TourShow::fade;
    constexpr Cue cues[] = {{0, 22.7f},  {5, 24},      {12, 28},        {25, 37},
                            {32, 41.5f}, {41, 48},     {48, 53},        {58, 61},
                            {61, 63.5f}, {64, 66.55f}, {66.5f, 67.65f}, {73, 70.6f},
                            {80, 74},    {84, 75.4f},  {89, 78},        {96, 80},
                            {102, 82},   {105, 83},    {112, 84},       {TourShow::arrival, 84.7f}};

    constexpr int count = static_cast<int>(sizeof(cues) / sizeof(cues[0]));
    constexpr int resolution = 100;
    std::vector<float> cost(85 * resolution + 1), arc(cost.size());
    float prev[3];
    ridePoint(0, 3, prev);
    float speed = 1;
    for (int j = 1; j <= 85 * resolution; ++j)
    {
        float p[3];
        float u = static_cast<float>(j) / resolution;
        ridePoint(u, 3, p);
        float ds = std::hypot(p[0] - prev[0], p[1] - prev[1], p[2] - prev[2]);
        float grade = (p[1] - prev[1]) / fmaxf(ds, 0.001f);
        float drag = fade(u, 63.8f, 65.7f) * (1 - fade(u, 67.5f, 69.5f));
        float target = expf(-1.15f * grade) * (1 - 0.32f * drag);
        speed += (target - speed) * (1 - expf(-ds / 27));
        cost[j] = cost[j - 1] + ds / speed;
        arc[j] = arc[j - 1] + ds;
        for (int axis = 0; axis < 3; ++axis)
            prev[axis] = p[axis];
    }

    Cue keys[count];
    for (int j = 0; j < count; ++j)
        keys[j] = {cues[j].seconds, cost[static_cast<size_t>(lroundf(cues[j].u * resolution))]};
    const auto slope = [&](int i) {
        return (keys[i + 1].u - keys[i].u) / (keys[i + 1].seconds - keys[i].seconds);
    };
    // Harmonic mean tangents keep the climb, crest and braking monotone.
    const auto tangent = [&](int i) {
        if (i == 0 || i == count - 1)
            return 0.0f;
        return 2.0f / (1.0f / slope(i - 1) + 1.0f / slope(i));
    };
    // Filter physical distance, not the spline parameter: adjacent control
    // points are very unevenly spaced. Interpolate the same table on seeks.
    std::vector<float> distance(lastTick + 1);
    int i = 0;
    for (int frame = 0; frame <= lastTick; ++frame)
    {
        float t = static_cast<float>(frame) / paceHz;
        while (i < count - 2 && keys[i + 1].seconds < t)
            ++i;
        float h = keys[i + 1].seconds - keys[i].seconds;
        float x = (t - keys[i].seconds) / h;
        float y = 1 - x;
        float travel = keys[i].u + (keys[i + 1].u - keys[i].u) * x * x * (3 - 2 * x) +
                       h * x * y * (y * tangent(i) - x * tangent(i + 1));
        auto hi = std::lower_bound(cost.begin(), cost.end(), travel);
        size_t j = static_cast<size_t>(hi - cost.begin());
        float fraction = (travel - cost[j - 1]) / (cost[j] - cost[j - 1]);
        distance[frame] = arc[j - 1] + fraction * (arc[j] - arc[j - 1]);
    }

    // Symmetric Hann window avoids delaying the impact and splash. Narrow
    // it at both ends to preserve the stopped station and the full lap.
    constexpr int radius = 192;
    double weights[radius + 1];
    for (int k = 0; k <= radius; ++k)
        weights[k] = 1 + std::cos(3.141592653589793 * k / radius);
    std::vector<float> result(lastTick + 1);
    for (int frame = 0; frame <= lastTick; ++frame)
    {
        double sum = distance[frame] * weights[0], total = weights[0];
        int width = (std::min)(radius, (std::min)(frame, lastTick - frame));
        for (int k = 1; k <= width; ++k)
        {
            double w = weights[k * radius / width];
            sum += w * (static_cast<double>(distance[frame - k]) + distance[frame + k]);
            total += 2 * w;
        }
        double d = sum / total;
        auto hi = std::lower_bound(arc.begin(), arc.end(), d);
        size_t j = static_cast<size_t>(hi - arc.begin());
        result[frame] = static_cast<float>(
            (static_cast<double>(j - 1) + (d - arc[j - 1]) / (arc[j] - arc[j - 1])) / resolution);
    }
    // Find isolated sharp bends from horizontal chords on the paced route.
    // Stretch time around each apex and recover it locally, without moving
    // the apex itself or shifting any later show cues.
    constexpr int step = paceHz / 5;
    constexpr int span = 2 * paceHz;
    std::vector<float> bend(lastTick + 1);
    for (int f = step; f <= lastTick - step; ++f)
    {
        float a[3], b[3], c[3];
        ridePoint(result[f - step], 3, a);
        ridePoint(result[f], 3, b);
        ridePoint(result[f + step], 3, c);
        float x = b[0] - a[0], z = b[2] - a[2], dx = c[0] - b[0], dz = c[2] - b[2];
        bend[f] = atan2f(fabsf(x * dz - z * dx), x * dx + z * dz);
    }
    const auto original = result;
    for (int f = span; f <= lastTick - span; ++f)
    {
        const float brake = 0.21f * fade(bend[f], 0.22f, 0.49f);
        if (brake <= 0 || bend[f] < bend[f - 1] || bend[f] <= bend[f + 1])
            continue;
        for (int k = 1 - span; k < span; ++k)
        {
            const float x = static_cast<float>(k) / span;
            const float w = 1 - x * x;
            const float index =
                static_cast<float>(f + k) - brake * static_cast<float>(k) * w * w * w;
            const int j = static_cast<int>(index);
            result[f + k] =
                original[j] + (index - static_cast<float>(j)) * (original[j + 1] - original[j]);
        }
        f += 2 * span - 1;
    }
    return result;
}

// Integrate kinetic energy over distance, independently of the cue spacing.
// The return value maps authored scene ticks to real seconds for the whole lap.
std::vector<double> railTime()
{
    using TourShow::fade;
    std::vector<double> distance(lastTick + 1), speed(lastTick + 1), clock(lastTick + 1);
    float prev[3];
    TourShow::railPoint(0, prev);
    // A gentler pull out of bends leaves time to look around between the drops.
    constexpr double gravity = 15, relaxation = 110;
    static constexpr double topSpeed = 48;
    double energy = 0;
    for (int i = 1; i <= lastTick; ++i)
    {
        const float cue = static_cast<float>(i) / paceHz;
        float p[3];
        TourShow::railPoint(cue, p);
        const double ds = std::hypot(p[0] - prev[0], p[1] - prev[1], p[2] - prev[2]);
        distance[i] = ds;
        // On level track, drag and traction relax v^2 towards cruise.
        const float water = fade(cue, 61, 65) - fade(cue, 98, 105);
        const double cruise = 40 - 7 * water;
        energy += (cruise * cruise - energy) * (1 - std::exp(-ds / relaxation)) -
                  2 * gravity * (p[1] - prev[1]);
        energy = std::clamp(energy, 20.0 * 20, topSpeed * topSpeed);
        const auto zone = [cue](float start, float end, double cap) {
            const float weight = fade(cue, start - 1.6f, start) - fade(cue, end, end + 1.6f);
            return topSpeed - (topSpeed - cap) * weight;
        };
        // Anticipate wildlife and the dive. These are speed limits, not deadlines.
        const double limit =
            (std::min)({zone(4, 5, 29), zone(13.7f, 15.3f, 22), zone(31.6f, 32.5f, 25),
                        zone(45.8f, 47, 28), zone(50.7f, 51.7f, 28), zone(57.3f, 58.1f, 28),
                        zone(64.4f, 66.3f, 27), zone(78, 84, 24)});
        energy = (std::min)(energy, limit * limit);
        speed[i] = std::sqrt(energy);
        std::copy_n(p, 3, prev);
    }
    // Lateral acceleration limit from a horizontal chord on either side.
    constexpr int span = paceHz / 4;
    for (int i = span; i <= lastTick - span; ++i)
    {
        float a[3], b[3], c[3];
        TourShow::railPoint(static_cast<float>(i - span) / paceHz, a);
        TourShow::railPoint(static_cast<float>(i) / paceHz, b);
        TourShow::railPoint(static_cast<float>(i + span) / paceHz, c);
        const double x = b[0] - a[0], z = b[2] - a[2], dx = c[0] - b[0], dz = c[2] - b[2];
        const double angle = std::atan2(std::abs(x * dz - z * dx), x * dx + z * dz);
        const double length = (std::hypot(x, z) + std::hypot(dx, dz)) / 2;
        if (angle > 0.01)
            speed[i] = (std::min)(speed[i], (std::max)(22.0, std::sqrt(23 * length / angle)));
    }
    // Bound braking before each cap and acceleration after it. Feeding the
    // constrained speed forward prevents an immediate jump back to cruise.
    for (int i = lastTick - 1; i > 0; --i)
        speed[i] =
            (std::min)(speed[i], std::sqrt(speed[i + 1] * speed[i + 1] + 2 * 7 * distance[i + 1]));
    for (int i = 1; i <= lastTick; ++i)
    {
        speed[i] =
            (std::min)(speed[i], std::sqrt(speed[i - 1] * speed[i - 1] + 2 * 7 * distance[i]));
    }
    // Round the transitions between braking, coasting and traction.
    const auto raw = speed;
    constexpr int radius = 3 * paceHz / 4;
    for (int i = radius; i <= lastTick - radius; ++i)
    {
        double sum = 0;
        for (int k = 1 - radius; k < radius; ++k)
            sum += raw[i + k] * (radius - std::abs(k));
        speed[i] = sum / (radius * radius);
    }
    for (int i = 1; i <= lastTick; ++i)
    {
        const float cue = static_cast<float>(i) / paceHz;
        // Preserve the fireworks and the final coast to rest at the station.
        const double coast = fade(cue, 100, 106);
        const double dt = 2 * distance[i] / (std::max)(0.01, speed[i] + speed[i - 1]);
        clock[i] = clock[i - 1] + coast / paceHz + (1 - coast) * (std::max)(dt, 0.0001);
    }
    // No additional rail samples or changes to the speed profile during the curtain.
    const double arrivalTime = clock.back();
    for (int i = 1; i <= static_cast<int>(TourShow::duration - TourShow::arrival) * paceHz; ++i)
        clock.push_back(arrivalTime + static_cast<double>(i) / paceHz);
    return clock;
}

const std::vector<double> &timeline()
{
    static const auto times = railTime();
    return times;
}
} // namespace

double TourShow::elapsedAt(double cue)
{
    const auto &times = timeline();
    if (!(cue > 0))
        return 0;
    if (cue >= duration)
        return times.back();
    const double index = cue * paceHz;
    const auto i = static_cast<size_t>(index);
    return times[i] + (times[i + 1] - times[i]) * (index - static_cast<double>(i));
}

double TourShow::advance(double cue, double seconds)
{
    const auto &times = timeline();
    const double target = elapsedAt(cue) + seconds;
    if (!(target > 0))
        return 0;
    if (target >= times.back())
        return duration;
    const auto i =
        static_cast<size_t>(std::lower_bound(times.begin(), times.end(), target) - times.begin());
    const double fraction = (target - times[i - 1]) / (times[i] - times[i - 1]);
    return (static_cast<double>(i - 1) + fraction) / paceHz;
}

void TourShow::railPoint(float t, float xyz[3])
{
    ridePoint(position(t), 3, xyz);
}

float TourShow::position(float t)
{
    static const auto pace = ridePace();
    if (!(t > 0 && t < arrival))
        return pace.front();
    float index = t * paceHz;
    int i = static_cast<int>(index);
    if (i >= lastTick)
        return pace.front();
    float u = pace[i] + (index - static_cast<float>(i)) * (pace[i + 1] - pace[i]);
    return u >= 62 ? u - 62 : u;
}
