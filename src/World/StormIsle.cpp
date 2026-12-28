/************************************************************************
     File:        StormIsle.cpp

     Comment:     See StormIsle.h.

*************************************************************************/
#include "StormIsle.h"

#include <cmath>

#include "LandGrid.h"
#include "SeaGrid.h"

namespace
{
constexpr float kRadius = 136.0f;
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
    float d = kRadius - sqrtf(x * x + z * z * 1.12f);
    d += (Land::valueNoise(x * 0.0105f, z * 0.0105f, 811u) - 0.5f) * 2.0f * 24.0f;
    d += (Land::valueNoise(x * 0.04f, z * 0.04f, 813u) - 0.5f) * 2.0f * 7.0f;
    return d;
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
    // a beach, then meadows rising gently inland with low hills on them
    float y = 2.4f + 0.14f * fminf(d, 70.0f);
    y += Land::ramp(18.0f, 60.0f, d) * 11.0f * (Land::fbm(x * 0.016f, z * 0.016f, 817u) - 0.35f);
    // the crag: steep towards the sea, in ledges
    const float r = distanceTo(x, z, kTowerX, kTowerZ);
    const float ledge = 5.0f * (Land::valueNoise(x * 0.07f, z * 0.07f, 819u) - 0.5f);
    y += kCragHeight * Land::ramp(56.0f, 21.0f, r + ledge) * Land::ramp(0.0f, 14.0f, d);
    // level ground for the tower and for the station
    const float top = 12.5f + kCragHeight;
    y += (top - y) * Land::ramp(26.0f, 19.0f, r);
    const float s = distanceTo(x, z, kStationX, kStationZ);
    y += (kStationY - 0.5f - y) * Land::ramp(kStationFlat + 16.0f, kStationFlat, s);
    return fmaxf(y, 1.0f);
}

float bed(float x, float z)
{
    const float cx = Sea::centerOf(Sea::blockOf(x)), cz = Sea::centerOf(Sea::blockOf(z));
    const float edge = -inland(cx, cz);
    if (edge < 0.0f)
        return 0.0f;
    return static_cast<float>(Sea::seaBedTop(cx, cz, edge) + 1) * Sea::kBlock;
}

const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace StormIsle
