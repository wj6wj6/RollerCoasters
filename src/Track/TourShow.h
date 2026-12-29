#pragma once
#include <cmath>

// A single clock for the train, the lights and the two renderers. U is
// unwrapped through the last control point, so the dive has no seam.
namespace TourShow
{
// Authored cue coordinates, also used by --tour-at. Playback follows
// elapsed rail time, without fitting the lap to a fixed duration.
constexpr float arrival = 120.0f;
constexpr float duration = arrival + 4.0f; // let the last shells fall after the train stops
double elapsedAt(double cue);
double advance(double cue, double seconds);
struct Cue
{
    float seconds, u;
};
float position(float t);
void railPoint(float t, float xyz[3]);
inline float fade(float t, float a, float b)
{
    if (t <= a)
        return 0;
    if (t >= b)
        return 1;
    float x = (t - a) / (b - a);
    return x * x * (3 - 2 * x);
}
// The opening wakes up as the train crosses the first causeway.
inline float awakening(float show)
{
    return show < 0 ? 1.f : fade(show, 0.f, 5.5f);
}
// Zero rides at the front, one follows the last car. Ease only in open sky.
inline float chaseWeight(float t)
{
    return fade(t, 39.3f, 40.9f) - fade(t, 42.55f, 44.25f) + fade(t, 109, 114);
}
// Offsets in the final camera plane, in units of viewing distance.
// Apply once after the rider/chase blend so pull-back cannot change the pan.
struct Framing
{
    float right, up;
};
inline Framing framing(float t)
{
    // Let the reef fill the upper frame, then settle before the whale glance.
    const float reef = fade(t, 61.6f, 63.8f) - fade(t, 69.5f, 74.8f);
    // Follow the first shells across the bay. Return to centre as the track
    // turns toward the last star, preserving the reflection below the train.
    const float bay = fade(t, 104.5f, 107.5f) - fade(t, 107.5f, 117.3f);
    return {0.43f * bay, 0.20f * reef + 0.055f * bay};
}

inline float hour(float t)
{
    // Daylight on the reef. The sun sets while the rider is in the tunnel.
    return 12.5f + 3.3f * fade(t, 0, 54) + 2.65f * fade(t, 90, 105);
}
inline float fov(float t)
{
    return 70 + 5 * (fade(t, 19, 22.7f) - fade(t, 23, 27)) +
           3 * (fade(t, 58, 61.5f) - fade(t, 62, 66));
}
} // namespace TourShow
