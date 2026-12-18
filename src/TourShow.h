#pragma once
#include <cmath>

// A single clock for the train, the lights and the two renderers. U is
// unwrapped through the last control point, so the dive has no seam.
namespace TourShow
{
constexpr float duration = 120.0f;
struct Cue
{
    float seconds, u;
};
inline float position(float t)
{
    constexpr Cue keys[] = {{0, 22.7f},   {5, 24},   {12, 28},  {18, 31.5f}, {20, 32},
                            {21, 32.16f}, {23, 34},  {25, 37},  {28, 39.5f}, {32, 41.5f},
                            {35, 43.5f},  {41, 48},  {48, 53},  {54, 58},    {58, 61},
                            {61, 63.5f},  {64, 67},  {72, 71},  {80, 74},    {89, 78},
                            {96, 80},     {102, 82}, {105, 83}, {112, 84},   {120, 84.7f}};
    constexpr int count = static_cast<int>(sizeof(keys) / sizeof(keys[0]));
    if (t <= 0 || t >= duration)
        return keys[0].u;
    const auto slope = [&](int i) {
        return (keys[i + 1].u - keys[i].u) / (keys[i + 1].seconds - keys[i].seconds);
    };
    // Harmonic mean tangents keep the climb, crest and braking monotone.
    const auto tangent = [&](int i) {
        if (i == 0 || i == count - 1)
            return 0.0f;
        return 2.0f / (1.0f / slope(i - 1) + 1.0f / slope(i));
    };
    int i = 0;
    while (i < count - 2 && keys[i + 1].seconds < t)
        ++i;
    float h = keys[i + 1].seconds - keys[i].seconds;
    float x = (t - keys[i].seconds) / h;
    float y = 1 - x;
    float u = keys[i].u + (keys[i + 1].u - keys[i].u) * x * x * (3 - 2 * x) +
              h * x * y * (y * tangent(i) - x * tangent(i + 1));
    return u >= 62 ? u - 62 : u;
}
inline float fade(float t, float a, float b)
{
    if (t <= a)
        return 0;
    if (t >= b)
        return 1;
    float x = (t - a) / (b - a);
    return x * x * (3 - 2 * x);
}
// Zero rides at the front, one follows the last car. Ease only in open sky.
inline float chaseWeight(float t)
{
    return fade(t, 39.3f, 40.9f) - fade(t, 42.55f, 44.25f) + fade(t, 109, 114);
}
inline float hour(float t)
{
    // Daylight on the reef. The sun sets while the rider is in the tunnel.
    return 12.5f + 3.3f * fade(t, 0, 54) + 2.65f * fade(t, 90, 105);
}
inline float fov(float t)
{
    return 70 + 9 * (fade(t, 21, 23.5f) - fade(t, 24, 27)) +
           6 * (fade(t, 59, 62) - fade(t, 63, 67));
}
} // namespace TourShow
