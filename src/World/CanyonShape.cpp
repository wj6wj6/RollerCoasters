/************************************************************************
     File:        CanyonShape.cpp

     Comment:     See CanyonShape.h.

*************************************************************************/

#include "CanyonShape.h"

#include <math.h>

#include "LandGrid.h"
#include "WorldShape.h"

using namespace Land;

namespace
{

const float kPi = 3.14159265f;

// A wall across the ring, or a part of one. It stands `fraction` of the way
// along its section, `half` thick to either side at the top and wider at the
// foot, from r0 to r1 from the middle of the island, and from y0 to y1.
// Rock is left out of the hole (r and y), when it has one.
struct Ridge
{
    int section;
    float fraction, half;
    float r0, r1, y0, y1;
    float holeR0, holeR1, holeY0, holeY1;
};

const float kIn = 92.0f, kOut = 236.0f; // from inside the mesa's foot to the rim

const Ridge kRidges[] = {
    // First Drop: a butte on the straight way down
    {0, 0.50f, 13.0f, 146.0f, 184.0f, 0.0f, 62.5f, 0, 0, 0, 0},
    // Over the Wall: no way round, only over
    {1, 0.50f, 4.0f, kIn, kOut, 0.0f, 42.5f, 0, 0, 0, 0},
    // Switchback: one spur from the mesa, one from the rim
    {2, 0.34f, 5.0f, kIn, 174.0f, 0.0f, 70.0f, 0, 0, 0, 0},
    {2, 0.68f, 5.0f, 156.0f, kOut, 0.0f, 77.5f, 0, 0, 0, 0},
    // Mouse Hole: a high wall with a gap at its foot
    {3, 0.52f, 6.0f, kIn, kOut, 0.0f, 65.0f, 150.0f, 180.0f, 0.0f, 17.5f},
    // Thread the Needle: up through a window, then under a bridge of rock
    {4, 0.36f, 4.0f, kIn, kOut, 0.0f, 70.0f, 150.0f, 182.0f, 40.0f, 60.0f},
    {4, 0.72f, 4.0f, kIn, kOut, 37.5f, 70.0f, 0, 0, 0, 0},
    // Long Way Home: over a ridge on the rim's side, then back round a butte
    {5, 0.30f, 4.0f, kIn, kOut, 0.0f, 47.5f, 0, 0, 0, 0},
    {5, 0.62f, 9.0f, 150.0f, kOut, 0.0f, 80.0f, 0, 0, 0, 0},
};

bool inRidge(const Ridge &ridge, float x, float y, float z, float r, float angle)
{
    // the edges wander by up to a block, but not round the hole or at the top
    const float rough = (valueNoise(x * 0.09f + y * 0.05f, z * 0.09f, 811u) - 0.5f) * 5.0f;
    if (y >= ridge.y1 || y < ridge.y0)
        return false;
    if (r < ridge.r0 + rough || r > ridge.r1 + rough)
        return false;
    float off = angle - CanyonShape::angleAlong(ridge.section, ridge.fraction);
    off -= 2.0f * kPi * floorf(off / (2.0f * kPi) + 0.5f);
    const float foot = ridge.y0 > 0.0f ? 0.0f : 1.0f - y / ridge.y1;
    const float half = ridge.half * (1.0f + 0.7f * foot * foot) + rough * 0.4f;
    if (fabsf(off) * r > half)
        return false;
    return !(ridge.holeR1 > 0.0f && r > ridge.holeR0 && r < ridge.holeR1 && y > ridge.holeY0 &&
             y < ridge.holeY1);
}

} // namespace

namespace CanyonShape
{

float stationAngle(int section)
{
    return static_cast<float>(section) * (2.0f * kPi / static_cast<float>(kSections));
}

float angleAlong(int section, float fraction)
{
    return stationAngle(section) + fraction * (2.0f * kPi / static_cast<float>(kSections));
}

float stationHeight(int section)
{
    const float heights[kSections] = {52.5f, 15.0f, 20.0f, 45.0f, 30.0f, 37.5f};
    const int s = section % kSections;
    return heights[s < 0 ? s + kSections : s];
}

int groundTop(int bx, int bz)
{
    const float x = centerOf(bx), z = centerOf(bz);
    const float home = WorldShape::inlandMain(x, z), ne = WorldShape::inlandNorthEast(x, z);
    const float coast = home > ne ? home : ne;
    if (coast <= 0.0f)
        return kMinY - 1;
    if (coast < 5.0f)
        return -1; // the beach
    if (coast < 13.0f)
        return 0;
    const float r = sqrtf(x * x + z * z);
    const float wander = (fbm(x * 0.012f, z * 0.012f, 821u) - 0.5f) * 40.0f;
    const float low = valueNoise(x * 0.02f, z * 0.02f, 823u);
    const int floorTop = low > 0.62f ? 2 : 1;
    if (ne > home)
    {
        // the far land: dunes and one stepped butte
        const float step = ramp(35.0f, 95.0f, ne + wander) * 13.0f;
        return floorTop + static_cast<int>(step / 3.0f) * 3;
    }
    if (r < kInnerRadius)
    {
        // the mesa, in steps three to five blocks high
        const float in = kInnerRadius - r + wander * ramp(kInnerRadius, 60.0f, r);
        int top = floorTop;
        const float edges[4] = {6.0f, 22.0f, 40.0f, 62.0f};
        const int rises[4] = {4, 5, 5, 4};
        for (int k = 0; k < 4; ++k)
            if (in > edges[k])
                top += rises[k];
        return top;
    }
    if (r > kOuterRadius)
    {
        // the rim: a low broken shelf before the beach
        const float shelf = fbm(x * 0.03f, z * 0.03f, 827u);
        return floorTop + (coast > 17.0f && shelf > 0.5f ? 3 : 0);
    }
    return floorTop;
}

bool ridgeAt(int bx, int j, int bz)
{
    const float x = centerOf(bx), z = centerOf(bz);
    const float y = centerOf(j);
    const float r = sqrtf(x * x + z * z);
    if (r < kIn - 5.0f || r > kOut + 5.0f || y < 0.0f || WorldShape::inlandMain(x, z) <= 3.0f)
        return false;
    const float angle = atan2f(z, x);
    for (const Ridge &ridge : kRidges)
        if (inRidge(ridge, x, y, z, r, angle))
            return true;
    return false;
}

bool rockAt(float x, float y, float z)
{
    const int bx = blockOf(x), j = blockOf(y), bz = blockOf(z);
    return j <= groundTop(bx, bz) || ridgeAt(bx, j, bz);
}

const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace CanyonShape
