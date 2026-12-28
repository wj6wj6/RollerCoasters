/************************************************************************
     File:        StormIsle.cpp

     Comment:     See StormIsle.h.

*************************************************************************/
#include "StormIsle.h"

#include <cmath>

#include "Isles.h"
#include "LandGrid.h"

namespace
{
constexpr float kRadius = 330.0f;
constexpr float kCragHeight = 27.0f;

float distanceTo(float x, float z, float cx, float cz)
{
    return sqrtf((x - cx) * (x - cx) + (z - cz) * (z - cz));
}
} // namespace

namespace StormIsle
{

float inland(float x, float z)
{
    const float u = x - Isles::kMiddleX, v = z - Isles::kMiddleZ;
    float d = kRadius - sqrtf(u * u + v * v);
    d += (Land::valueNoise(x * 0.0075f, z * 0.0075f, 811u) - 0.5f) * 2.0f * 42.0f;
    d += (Land::valueNoise(x * 0.03f, z * 0.03f, 813u) - 0.5f) * 2.0f * 11.0f;
    // (never to the grid's edge)
    return fminf(d, 392.0f - fmaxf(fabsf(u), fabsf(v)));
}

float rock(float x, float z)
{
    const float r = distanceTo(x, z, kTowerX, kTowerZ);
    const float rough = (Land::valueNoise(x * 0.05f, z * 0.05f, 815u) - 0.5f) * 22.0f;
    return Land::ramp(62.0f, 40.0f, r + rough);
}

float ground(float x, float z)
{
    const float d = inland(x, z);
    if (d <= 0.0f)
        return -1.0f;
    const float u = x - Isles::kMiddleX, v = z - Isles::kMiddleZ;
    // a beach, then meadows rising gently inland with low hills on them
    float y = 2.4f + 0.14f * fminf(d, 70.0f);
    y += Land::ramp(18.0f, 60.0f, d) * 11.0f * (Land::fbm(x * 0.016f, z * 0.016f, 817u) - 0.35f);
    // high moors on both sides of the glen the line comes in through
    const float glen = fabsf(u + v) * 0.7071f;
    const float moor = Land::valueNoise(x * 0.012f, z * 0.012f, 833u);
    const float fold = 1.0f - fabsf(2.0f * Land::valueNoise(x * 0.024f, z * 0.024f, 835u) - 1.0f);
    y += Land::ramp(42.0f, 120.0f, glen) * Land::ramp(12.0f, 95.0f, d) *
         (62.0f * moor * moor + 24.0f * fold * moor + 10.0f);
    // the crag: steep towards the sea, in ledges
    const float r = distanceTo(x, z, kTowerX, kTowerZ);
    const float ledge = 5.0f * (Land::valueNoise(x * 0.07f, z * 0.07f, 819u) - 0.5f);
    y += kCragHeight * Land::ramp(56.0f, 21.0f, r + ledge) * Land::ramp(0.0f, 14.0f, d);
    // level ground for the tower and for the station
    const float top = 12.5f + kCragHeight;
    y += (top - y) * Land::ramp(26.0f, 19.0f, r);
    const float s = distanceTo(x, z, kStationX, kStationZ);
    y += (kStationY - 0.5f - y) * Land::ramp(kStationFlat + 16.0f, kStationFlat, s);
    for (int i = Isles::HAMLET; i <= Isles::KEEP; ++i)
    {
        const Isles::Site &at = Isles::site(i);
        const float r2 = distanceTo(u, v, at.u, at.v);
        y += (at.level - 0.5f - y) * Land::ramp(at.flat * 1.25f + 26.0f, at.flat, r2);
    }
    return fmaxf(y, 1.0f);
}

const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace StormIsle
