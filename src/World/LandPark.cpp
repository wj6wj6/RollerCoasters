/************************************************************************
     File:        LandPark.cpp

     Comment:     Builds the park island, where My Theme Park is played: the
                  scenery island's coast round a level meadow wide enough for
                  the largest coaster (its grass at y = 0, as on the flat
                  island), with low wooded hills about it, a gravel way from
                  the gate at the shore to the station, and snowy mountains
                  on the far land behind.

*************************************************************************/

#include <math.h>

#include "LandBuild.h"

namespace Land
{
namespace
{

using PixelArt::hash;

constexpr float kMeadow = 146.0f; // its radius
constexpr float kGateX = 24.0f;   // the way to the gate, toward +z

float rise(float from, float to, float v)
{
    const float t = fminf(1.0f, fmaxf(0.0f, (v - from) / (to - from)));
    return t * t * (3.0f - 2.0f * t);
}

float wander(float x, float z, unsigned int seed)
{
    return 0.65f * valueNoise(x * 0.018f, z * 0.018f, seed) +
           0.35f * valueNoise(x * 0.055f, z * 0.055f, seed + 1u);
}

// The highest layer of the ground; under the lowest where it is sea.
int groundTop(float x, float z)
{
    const float home = WorldShape::inlandMain(x, z), there = WorldShape::inlandNorthEast(x, z);
    const float coast = fmaxf(home, there);
    if (coast <= 0.0f)
        return kMinY - 1;
    if (there > home)
    {
        // two peaks one behind the other
        const float a = hypotf(x - 330.0f, z + 330.0f), b = hypotf(x - 405.0f, z + 395.0f);
        const float rough = 0.75f + 0.5f * wander(x, z, 911u);
        const float high = fmaxf(44.0f * rise(105.0f, 0.0f, a), 60.0f * rise(120.0f, 0.0f, b));
        return -1 + static_cast<int>(high * rough * rise(4.0f, 50.0f, coast));
    }
    const float r = hypotf(x, z);
    // higher at the back; left open toward the gate
    const float back = 6.0f + 9.0f * rise(60.0f, -200.0f, z);
    const float open = z > 0.0f ? rise(26.0f, 80.0f, fabsf(x - kGateX)) : 1.0f;
    const float hill = back * rise(kMeadow, kMeadow + 62.0f, r) * wander(x, z, 907u) * 1.5f;
    return -1 + static_cast<int>(hill * open * rise(6.0f, 40.0f, coast));
}

void buildGround(Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const int top = groundTop(x, z);
            if (top < kMinY)
                continue;
            const bool beach = WorldShape::inland(x, z) < 9.0f;
            const bool way = z > 104.0f && fabsf(x - kGateX) < 7.0f && !beach;
            const float ragged = static_cast<float>(top) + 7.0f * wander(x, z, 913u);
            for (int j = kMinY; j <= top; ++j)
            {
                int block = j < top - 2 ? STONE : DIRT;
                if (beach)
                    block = SAND;
                else if (top > 14) // the mountains
                    block = j == top && ragged > 27.0f ? int(SNOW) : int(STONE);
                else if (j == top)
                    block = way ? (hash(bx, bz, 919u) % 4u == 0 ? COARSE_DIRT : GRAVEL) : GRASS;
                g.put(bx, j, bz, block);
            }
        }
}

// Woods on the hills, thick and thin; a cherry grove on the left.
void plantWoods(Grid &g)
{
    const Clearance clear;
    std::vector<Placed> blocks;
    for (int bx = kMinBX + 5; bx < kMaxBX - 5; ++bx)
        for (int bz = kMinBZ + 5; bz < kMaxBZ - 5; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const int top = groundTop(x, z);
            const bool away = WorldShape::inlandNorthEast(x, z) > 0.0f;
            if (top < -1 || top > 24 || WorldShape::inland(x, z) < 14.0f ||
                (!away && hypotf(x, z) < kMeadow + 8.0f) ||
                (z > 90.0f && fabsf(x - kGateX) < 24.0f))
                continue;
            const unsigned int h = hash(bx, bz, 923u);
            const float thick = valueNoise(x * 0.03f, z * 0.03f, 929u);
            if (h % 1000u >= static_cast<unsigned int>(6.0f + 62.0f * thick * thick) ||
                crowded(g, bx, top + 1, bz, 3))
                continue;
            blocks.clear();
            const unsigned int pick = (h >> 12) % 10u;
            if (away || (z < -120.0f && pick < 7u))
                spruce(blocks, bx, top + 1, bz, 7 + static_cast<int>(pick % 4u), 1);
            else if (x < -120.0f && z > -90.0f && z < 110.0f)
                cherryTree(blocks, bx, top + 1, bz, h);
            else if (pick == 0)
                bigOak(blocks, bx, top + 1, bz, h);
            else if (pick < 4)
                roundTree(blocks, bx, top + 1, bz, BIRCH_LOG, LEAVES_BIRCH, 6, false);
            else
                roundTree(blocks, bx, top + 1, bz, OAK_LOG, LEAVES_OAK, 5, false);
            commit(g, clear, blocks);
        }
}

// Grass and flowers, in drifts; needs the sky light.
void plantMeadow(Grid &g)
{
    const int kinds[] = {POPPY, DANDELION, CORNFLOWER, OXEYE, TULIP, ALLIUM};
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const int top = groundTop(x, z);
            if (top < kMinY || g.get(bx, top, bz) != GRASS || g.get(bx, top + 1, bz) != AIR)
                continue;
            const unsigned int h = hash(bx, bz, 937u);
            const float drift = valueNoise(x * 0.05f, z * 0.05f, 941u);
            const size_t above = Grid::index(bx, top + 1, bz);
            if (drift > 0.6f && h % 5u == 0)
                g.plant[above] = static_cast<unsigned char>(
                    kinds[static_cast<size_t>(drift * 40.0f) % (sizeof(kinds) / sizeof(kinds[0]))]);
            else if (h % 6u == 1)
                g.plant[above] = TALL_GRASS;
        }
}

} // namespace

void buildPark(Grid &g)
{
    buildGround(g);
    plantWoods(g);
    for (const int side : {-1, 1}) // lamps along the way to the gate
        for (int k = 0; k < 6; ++k)
        {
            const int bx = blockOf(kGateX + static_cast<float>(side) * 10.0f);
            const int bz = blockOf(112.0f + 20.0f * static_cast<float>(k));
            const int top = groundTop(centerOf(bx), centerOf(bz));
            if (top >= -1 && WorldShape::inland(centerOf(bx), centerOf(bz)) > 9.0f)
                buildLampPost(g, bx, bz, top + 1);
        }
    spreadSky(g);
    plantMeadow(g);
    spreadGlow(g);
    fillShoreGaps(g);
}

// When this file was compiled (buildStamps()).
const char *parkStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
