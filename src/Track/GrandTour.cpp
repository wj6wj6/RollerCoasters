/************************************************************************
     File:        GrandTour.cpp

     Comment:     The demo ride's control points and the curves through them. See
                  GrandTour.h.

*************************************************************************/

#include <math.h>
#include <vector>

#include "GrandTour.h"
#include "WorldShape.h"

namespace GrandTour
{

float trackPoint(int i, int k)
{
    const float v = kDemoTrack[((i % kDemoCount) + kDemoCount) % kDemoCount][k];
    return k == 1 ? WorldShape::lifted(v) : WorldShape::scaled(v);
}

namespace
{
// Same curves as CTrack (Track.cpp): 1 linear, 2 cardinal, 3 B-spline.
float splineComponent(float p0, float p1, float p2, float p3, float t, int type)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    if (type == 1)
        return p1 + (p2 - p1) * t;
    if (type == 2)
        return 0.5f * (2.0f * p1 + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                       (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
    return ((1.0f - 3.0f * t + 3.0f * t2 - t3) * p0 + (4.0f - 6.0f * t2 + 3.0f * t3) * p1 +
            (1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3) * p2 + t3 * p3) /
           6.0f;
}
} // namespace

void ridePoint(float u, int type, float out[3])
{
    const float whole = floorf(u);
    const int seg = static_cast<int>(whole);
    const float t = u - whole;
    for (int k = 0; k < 3; ++k)
        out[k] = splineComponent(trackPoint(seg - 1, k), trackPoint(seg, k), trackPoint(seg + 1, k),
                                 trackPoint(seg + 2, k), t, type);
}

std::vector<float> sampleRide()
{
    const int steps = 160;
    std::vector<float> xyz;
    xyz.reserve(static_cast<size_t>(3 * kDemoCount * steps * 3));
    for (int type = 1; type <= 3; ++type)
        for (int i = 0; i < kDemoCount * steps; ++i)
        {
            float q[3];
            ridePoint(static_cast<float>(i) / static_cast<float>(steps), type, q);
            xyz.push_back(q[0]);
            xyz.push_back(q[1]);
            xyz.push_back(q[2]);
        }
    return xyz;
}

void rideFrame(float u, float forward[3], float left[3])
{
    float a[3], b[3];
    ridePoint(u - 0.05f, 2, a);
    ridePoint(u + 0.05f, 2, b);
    float length = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        forward[k] = b[k] - a[k];
        length += forward[k] * forward[k];
    }
    length = sqrtf(length);
    for (int k = 0; k < 3; ++k)
        forward[k] /= length;
    const float flat = sqrtf(forward[0] * forward[0] + forward[2] * forward[2]);
    left[0] = forward[2] / flat;
    left[1] = 0.0f;
    left[2] = -forward[0] / flat;
}

const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace GrandTour
