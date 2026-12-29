/************************************************************************
     File:        RealmSites.cpp

     Comment:     What people built on the map of Light the Archipelago: the
                  towns, the great lamps' towers, the stations and every other
                  place with a name (Realm::Site). Each is built into a small
                  grid of the bare ground there, and only what it changed is
                  kept (Stamp), for RealmLand to put into its chunks.

                  Twice (WorldEra): as it was in the Past, and what is left of
                  that very building in the Ruined world (ruin()): broken off,
                  mossy, grown through. The grand stations (Yard) lose their
                  roofs rib by rib and get a wood of their own instead.

                  No OpenGL here. See LandBuild.h for the builders shared with
                  the Grand Tour's island.

*************************************************************************/
#include <algorithm>
#include <cmath>
#include <stdlib.h>
#include <string>
#include <thread>
#include <vector>

#include "LandBuild.h"
#include "PixelArt.h"
#include "RealmLand.h"
#include "RealmRails.h"
#include "WorkPlaces.h"

namespace Realm
{
using namespace Land;
using PixelArt::hash;

namespace
{
float siteX(int which)
{
    return site(which).x;
}
float siteZ(int which)
{
    return site(which).z;
}
// A place's middle column.
int siteBX(int which)
{
    return blockOf(siteX(which));
}
int siteBZ(int which)
{
    return blockOf(siteZ(which));
}

// How far from the nearest of the old rails.
float railsAway(float x, float z)
{
    thread_local std::vector<int> close;
    RealmRails::samplesNear(x, z, 0.1f, close);
    float best = 1.0e9f;
    for (int i : close)
    {
        const RealmRails::Sample &s = RealmRails::samples()[static_cast<size_t>(i)];
        best = fminf(best, std::hypot(x - s.x, z - s.z));
    }
    return best;
}

bool within(int dx, int dz, float radius)
{
    return static_cast<float>(dx * dx + dz * dz) <= radius * radius;
}

// A round layer of a tower, hollow when `hole` is given.
void disc(Grid &g, int x, int j, int z, float radius, int block, float hole = -1.0f)
{
    const int reach = static_cast<int>(radius) + 1;
    for (int dx = -reach; dx <= reach; ++dx)
        for (int dz = -reach; dz <= reach; ++dz)
            if (within(dx, dz, radius) && !(hole >= 0.0f && within(dx, dz, hole)))
                g.put(x + dx, j, z + dz, block);
}

// Solid ground under a round foot, and nothing over it.
void foot(Grid &g, int x, int z, int floor, float radius, int block)
{
    const int reach = static_cast<int>(radius) + 1;
    for (int dx = -reach; dx <= reach; ++dx)
        for (int dz = -reach; dz <= reach; ++dz)
            if (within(dx, dz, radius))
            {
                g.clearAbove(x + dx, floor - 1, z + dz);
                for (int j = floor - 1; j >= g.y0 && g.get(x + dx, j, z + dz) == AIR; --j)
                    g.put(x + dx, j, z + dz, block);
            }
}

// The dead lamp on top of each island's tower: a gallery, four posts round
// panes of glass and a cap. `lamp`: its lowest layer.
void lampRoom(Grid &g, int x, int lamp, int z, int stone, int cap)
{
    disc(g, x, lamp - 2, z, 3.6f, stone);
    disc(g, x, lamp - 1, z, 4.6f, stone);
    for (int dx = -4; dx <= 4; ++dx)
        for (int dz = -4; dz <= 4; ++dz)
            if (within(dx, dz, 4.6f) && !within(dx, dz, 3.6f))
                putFence(g, x + dx, lamp, z + dz);
    for (int j = lamp; j <= lamp + 3; ++j)
    {
        disc(g, x, j, z, 2.9f, WINDOW, 2.1f);
        for (const auto &way : kFacing)
            g.put(x + way[0] * 2 + way[1] * 2, j, z + way[1] * 2 - way[0] * 2, stone);
    }
    g.put(x, lamp, z, stone);
    disc(g, x, lamp + 4, z, 3.9f, stone);
    disc(g, x, lamp + 5, z, 3.0f, cap);
    disc(g, x, lamp + 6, z, 2.1f, cap);
    disc(g, x, lamp + 7, z, 1.1f, cap);
    g.put(x, lamp + 8, z, cap);
}

int lampLayer(int which)
{
    return blockOf(site(which).level + site(which).top) - 1;
}

void stoneCircle(Grid &g)
{
    const int x = siteBX(STONE_CIRCLE), z = siteBZ(STONE_CIRCLE);
    const int floor = g.top(x, z) + 1;
    for (int i = 0; i < 12; ++i)
    {
        const float a = 0.5236f * static_cast<float>(i);
        const int bx = x + static_cast<int>(lroundf(8.0f * cosf(a)));
        const int bz = z + static_cast<int>(lroundf(8.0f * sinf(a)));
        const unsigned int h = hash(i, 3, 1111u);
        const int tall = i == 4 ? 1 : (h % 5u == 0u ? 3 : 6);
        for (int k = 0; k < tall; ++k)
        {
            g.put(bx, floor + k, bz, h % 3u == 0u ? STONE : MOSSY);
            g.put(bx, floor + k, bz + 1, (h >> 4) % 3u == 0u ? MOSSY : STONE);
        }
        // a few still carry their lintel
        if (tall == 6 && i % 3 == 0)
            for (int k = 0; k <= 4; ++k)
            {
                const float b = a + 0.5236f * static_cast<float>(k) / 4.0f;
                g.put(x + static_cast<int>(lroundf(8.0f * cosf(b))), floor + 6,
                      z + static_cast<int>(lroundf(8.0f * sinf(b))), STONE);
            }
    }
    disc(g, x, floor, z, 2.3f, STONE);
    disc(g, x, floor + 1, z, 1.1f, MOSSY);
    g.put(x, floor + 2, z, CRYSTAL);
}

// What is left of a castle: a round tower open to the sky, and broken walls.
void ruinedKeep(Grid &g)
{
    const int x = siteBX(BROKEN_KEEP), z = siteBZ(BROKEN_KEEP);
    const int floor = g.top(x, z) + 1;
    const auto old = [&](int bx, int j, int bz) {
        const unsigned int h = hash(bx * 7 + j, bz, 1113u) % 9u;
        g.put(bx, j, bz, h < 4u ? MOSSY_BRICKS : (h < 8u ? STONE_BRICKS : COBBLE));
    };
    foot(g, x, z, floor, 10.5f, COBBLE);
    for (int dx = -10; dx <= 10; ++dx)
        for (int dz = -10; dz <= 10; ++dz)
        {
            // the wall round the yard, and the tower in its corner
            const bool wall = abs(dx) == 10 || abs(dz) == 10;
            const float left = valueNoise(static_cast<float>(x + dx) * 0.21f,
                                          static_cast<float>(z + dz) * 0.21f, 1115u);
            const int high = wall && !(dz == 10 && abs(dx) < 3) ? static_cast<int>(left * 9.0f) : 0;
            for (int k = 0; k < high; ++k)
                old(x + dx, floor + k, z + dz);
            if (within(dx + 5, dz + 5, 5.4f) && !within(dx + 5, dz + 5, 4.0f))
                for (int k = 0; k < 11 + static_cast<int>(left * 10.0f); ++k)
                    if (k % 6 != 3 || (dx + dz) % 4 != 0)
                        old(x + dx, floor + k, z + dz);
        }
}

// Teeth of ice as high as a house, thick at the foot.
void iceTeeth(Grid &g)
{
    const int x = siteBX(ICE_TEETH), z = siteBZ(ICE_TEETH);
    for (int i = 0; i < 34; ++i)
    {
        const float a = 2.39996f * static_cast<float>(i);
        const float out = 4.2f * sqrtf(static_cast<float>(i) + 0.6f);
        const int bx = x + static_cast<int>(out * cosf(a)),
                  bz = z + static_cast<int>(out * sinf(a));
        const int floor = g.top(bx, bz);
        const unsigned int h = hash(i, 5, 1123u);
        const int tall = 7 + static_cast<int>(h % 13u);
        const float wide = 1.2f + static_cast<float>(tall) * 0.09f;
        const float leanX = (static_cast<float>((h >> 5) % 9u) - 4.0f) * 0.05f;
        const float leanZ = (static_cast<float>((h >> 9) % 9u) - 4.0f) * 0.05f;
        for (int k = -1; k < tall; ++k)
        {
            const float up = static_cast<float>(k) / static_cast<float>(tall);
            disc(g, bx + static_cast<int>(lroundf(leanX * static_cast<float>(k))), floor + 1 + k,
                 bz + static_cast<int>(lroundf(leanZ * static_cast<float>(k))),
                 fmaxf(0.4f, wide * (1.0f - up)), ICE);
        }
    }
}

void woodcutters(Grid &g)
{
    const int x = siteBX(WOODCUTTERS), z = siteBZ(WOODCUTTERS);
    const int floor = g.top(x, z) + 1;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            g.put(x + dx, floor - 1, z + dz, dx == 0 && dz == 0 ? MAGMA : COBBLE);
    g.put(x - 1, floor, z, SPRUCE_LOG);
    g.put(x + 1, floor, z, SPRUCE_LOG);
    constexpr int kCabins[5][3] = {{-10, -10, 6}, {3, -11, 6}, {-11, 5, 4}, {-2, 7, 6}, {8, 4, 4}};
    for (const auto &c : kCabins)
        buildCabin(g, x + c[0], z + c[1], c[2], 4, floor, c[1] > 0);
    for (const auto &post : {std::pair<int, int>{-5, 0}, {6, 0}, {0, -6}})
        buildLampPost(g, x + post.first, z + post.second,
                      g.top(x + post.first, z + post.second) + 1);
    for (int pile = 0; pile < 3; ++pile) // timber, stacked
        for (int row = 0; row < 3; ++row)
            for (int k = 0; k < 3 - row; ++k)
                g.put(x + 12 + k, g.top(x + 13, z - 4 + pile) + 1, z - 4 + pile, SPRUCE_LOG);
}

void forge(Grid &g)
{
    const int x = siteBX(FORGE), z = siteBZ(FORGE);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(FORGE);
    foot(g, x, z, floor, 9.0f, BASALT);
    for (int j = floor; j < lamp - 1; ++j)
    {
        const float up = static_cast<float>(j - floor) / static_cast<float>(lamp - floor);
        const int half = static_cast<int>(lroundf(6.0f - 3.4f * powf(up, 0.6f)));
        for (int dx = -half; dx <= half; ++dx)
            for (int dz = -half; dz <= half; ++dz)
            {
                // black stone, its seams still glowing
                const bool corner = abs(dx) == half && abs(dz) == half;
                const bool seam = !corner && (dx == 0 || dz == 0) && (j - floor) % 8 > 1;
                g.put(x + dx, j, z + dz, corner ? IRON_BLOCK : (seam ? MAGMA : BASALT));
            }
    }
    // the hearth's mouth, and two halls beside it
    for (int k = 0; k < 4; ++k)
        for (int dx = -2; dx <= 2; ++dx)
            if (k < 3 || abs(dx) < 2)
                for (int out = 4; out <= 6; ++out)
                    g.put(x + dx, floor + k, z + out, out == 4 ? LAVA : AIR);
    for (int side = -1; side <= 1; side += 2)
    {
        const int x0 = side > 0 ? x + 7 : x - 13;
        buildCabin(g, x0, z - 2, 6, 4, g.top(x0 + 3, z) + 1, false);
    }
    lampRoom(g, x, lamp, z, STONE_BRICKS, GOLD_BLOCK);
}

void springs(Grid &g)
{
    const float x = siteX(PAINTED_SPRINGS), z = siteZ(PAINTED_SPRINGS);
    constexpr float kPools[6][3] = {{0.0f, 0.0f, 19.0f},    {38.0f, -14.0f, 10.0f},
                                    {-32.0f, 24.0f, 11.0f}, {16.0f, 36.0f, 9.0f},
                                    {-24.0f, -34.0f, 9.0f}, {-52.0f, -8.0f, 6.0f}};
    for (const auto &pool : kPools)
        buildSpringPool(g, x + pool[0], z + pool[1], pool[2]);
}

void stoneCrowd(Grid &g)
{
    const int x = siteBX(STONE_CROWD), z = siteBZ(STONE_CROWD);
    for (int i = 0; i < 46; ++i)
    {
        const float a = 2.39996f * static_cast<float>(i);
        const float out = 3.9f * sqrtf(static_cast<float>(i) + 1.0f);
        const int bx = x + static_cast<int>(out * cosf(a)),
                  bz = z + static_cast<int>(out * sinf(a));
        const int floor = g.top(bx, bz);
        const unsigned int h = hash(i, 7, 1145u);
        const int tall = 6 + static_cast<int>(h % 11u);
        for (int k = 1; k <= tall; ++k)
            disc(g, bx, floor + k, bz,
                 k < 3 ? 1.6f
                       : (k > tall - 3 ? 1.5f
                                       : ((k + static_cast<int>(h >> 5)) % 4 != 0 ? 1.0f : 1.45f)),
                 clayBand(floor + k));
        disc(g, bx, floor + tall + 1, bz, 2.1f, CLAY_BROWN);
    }
}

void oldMine(Grid &g)
{
    const int x = siteBX(OLD_MINE), z = siteBZ(OLD_MINE);
    const int floor = g.top(x, z) + 1;
    // the shaft and the timber over it
    disc(g, x, floor - 1, z, 3.2f, COBBLE);
    for (int j = floor - 1; j > floor - 9; --j)
        disc(g, x, j, z, 2.2f, AIR);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2)
            for (int k = 0; k < 10; ++k)
                g.put(x + sx * (3 - k / 4), floor + k, z + sz * (3 - k / 4), DARK_OAK_LOG);
    for (int k = 3; k <= 9; k += 3)
        for (int d = -2; d <= 2; ++d)
            for (int side = -1; side <= 1; side += 2)
            {
                g.put(x + d, floor + k, z + side * (3 - k / 4), SPRUCE_PLANKS);
                g.put(x + side * (3 - k / 4), floor + k, z + d, SPRUCE_PLANKS);
            }
    disc(g, x, floor + 10, z, 1.5f, IRON_BLOCK);
    buildCabin(g, x - 12, z - 6, 6, 4, g.top(x - 9, z - 4) + 1, false);
    buildCabin(g, x + 6, z + 4, 4, 4, g.top(x + 8, z + 6) + 1, true);
    // what they were digging for, in heaps
    constexpr int kHeaps[4][3] = {
        {8, -6, ORE_GOLD}, {-6, 7, ORE_IRON}, {10, -1, ORE_COAL}, {-9, 3, ORE_DIAMOND}};
    for (const auto &heap : kHeaps)
        for (int k = 0; k < 3; ++k)
            disc(g, x + heap[0], g.top(x + heap[0], z + heap[1]) + 1, z + heap[1],
                 2.0f - 0.7f * static_cast<float>(k),
                 hash(k, heap[0], 1147u) % 3u != 0u ? heap[2] : COBBLE);
    buildLampPost(g, x - 5, z - 6, g.top(x - 5, z - 6) + 1);
}

void canyonCamp(Grid &g)
{
    const float line = canyonLine(siteX(CANYON_CAMP));
    const int x = siteBX(CANYON_CAMP);
    for (int side = -1; side <= 1; side += 2)
    {
        const int z = blockOf(line + 22.0f * static_cast<float>(side));
        const int floor = g.top(x, z) + 1;
        buildCabin(g, x - 2, side > 0 ? z : z - 4, 4, 4, floor, side > 0);
        buildLampPost(g, x + 5, z, g.top(x + 5, z) + 1);
    }
}

//************************************************************************
//
// * Elder Wood
//========================================================================
void leafBall(Grid &g, float x, float y, float z, float radius, int block = LEAVES_OAK)
{
    const int reach = static_cast<int>(radius) + 1;
    const int cx = static_cast<int>(x), cy = static_cast<int>(y), cz = static_cast<int>(z);
    for (int dx = -reach; dx <= reach; ++dx)
        for (int dy = -reach; dy <= reach; ++dy)
            for (int dz = -reach; dz <= reach; ++dz)
            {
                const float d = sqrtf(static_cast<float>(dx * dx + dz * dz) +
                                      2.2f * static_cast<float>(dy * dy)) +
                                1.6f * (lattice(cx + dx * 5 + dy, cz + dz * 7, 1161u) - 0.5f);
                // (a shell: nobody sees inside)
                if (d <= radius && d > radius - 3.4f && g.get(cx + dx, cy + dy, cz + dz) == AIR)
                    g.put(cx + dx, cy + dy, cz + dz, block);
            }
}

// One oak as high as a hill, its boughs reaching over the whole clearing.
void elderTree(Grid &g)
{
    const int x = siteBX(ELDER_TREE), z = siteBZ(ELDER_TREE);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(ELDER_TREE);
    const float fx = static_cast<float>(x), fz = static_cast<float>(z);
    for (int j = floor - 1; j < lamp - 1; ++j)
    {
        const float up = static_cast<float>(j - floor) / static_cast<float>(lamp - floor);
        const float wide = 6.4f - 3.6f * up + 3.0f * fmaxf(0.0f, 1.0f - up * 9.0f);
        disc(g, x, j, z, wide, OAK_LOG);
    }
    for (int i = 0; i < 9; ++i) // roots
    {
        const float a = 0.698f * static_cast<float>(i) + 0.2f;
        for (float out = 6.0f; out < 13.0f; out += 0.5f)
        {
            const int bx = x + static_cast<int>(lroundf(out * cosf(a + 0.03f * out)));
            const int bz = z + static_cast<int>(lroundf(out * sinf(a + 0.03f * out)));
            const int top = g.top(bx, bz);
            for (int k = 0; k <= static_cast<int>((13.0f - out) * 0.5f); ++k)
                g.put(bx, top + 1 + k, bz, OAK_LOG);
        }
    }
    for (int i = 0; i < 13; ++i) // boughs, each with its cloud of leaves
    {
        const float a = 2.39996f * static_cast<float>(i);
        const float from = 0.42f + 0.042f * static_cast<float>(i);
        const float length = 15.0f - 0.7f * static_cast<float>(i);
        const float y0 = static_cast<float>(floor) + from * static_cast<float>(lamp - floor);
        for (float out = 2.0f; out <= length; out += 0.5f)
            disc(g, static_cast<int>(lroundf(fx + out * cosf(a))),
                 static_cast<int>(lroundf(y0 + 0.35f * out)),
                 static_cast<int>(lroundf(fz + out * sinf(a))), out < length * 0.5f ? 1.5f : 0.9f,
                 OAK_LOG);
        leafBall(g, fx + length * cosf(a), y0 + 0.35f * length + 1.0f, fz + length * sinf(a),
                 8.2f - 0.22f * static_cast<float>(i));
        leafBall(g, fx + 0.55f * length * cosf(a + 0.5f), y0 + 0.3f * length + 3.0f,
                 fz + 0.55f * length * sinf(a + 0.5f), 6.4f);
    }
    // lanterns the wood people hung under the lowest boughs
    for (int i = 0; i < 10; ++i)
    {
        const float a = 0.628f * static_cast<float>(i);
        const int bx = x + static_cast<int>(lroundf(10.0f * cosf(a)));
        const int bz = z + static_cast<int>(lroundf(10.0f * sinf(a)));
        buildLampPost(g, bx, bz, g.top(bx, bz) + 1);
    }
}

void mushrooms(Grid &g)
{
    const int x = siteBX(MUSHROOMS), z = siteBZ(MUSHROOMS);
    for (int dx = -30; dx <= 30; ++dx)
        for (int dz = -30; dz <= 30; ++dz)
            if (within(dx, dz, 24.0f + static_cast<float>(hash(x + dx, z + dz, 1163u) % 5u)))
            {
                const int top = g.top(x + dx, z + dz);
                if (g.get(x + dx, top, z + dz) == GRASS)
                    g.put(x + dx, top, z + dz, PODZOL);
            }
    for (int i = 0; i < 30; ++i)
    {
        const float a = 2.39996f * static_cast<float>(i);
        const float out = 4.6f * sqrtf(static_cast<float>(i) + 0.8f);
        const int bx = x + static_cast<int>(out * cosf(a)),
                  bz = z + static_cast<int>(out * sinf(a));
        const int floor = g.top(bx, bz) + 1;
        const unsigned int h = hash(i, 9, 1165u);
        const int stem = 4 + static_cast<int>(h % 9u);
        const float cap = 2.2f + static_cast<float>(stem) * 0.36f;
        for (int k = 0; k < stem; ++k)
            disc(g, bx, floor + k, bz, stem > 8 ? 1.0f : 0.4f, MUSHROOM_STEM);
        disc(g, bx, floor + stem - 1, bz, cap, MUSHROOM_CAP, cap - 1.3f);
        disc(g, bx, floor + stem, bz, cap - 0.4f, MUSHROOM_CAP);
        disc(g, bx, floor + stem + 1, bz, cap - 1.6f, MUSHROOM_CAP);
        if (h % 4u == 0u) // some shine in the dark
            g.put(bx, floor + stem - 1, bz + 1, CRYSTAL);
    }
}

// Five tiers of mossy stone with a stair up each side and a shrine on top.
void temple(Grid &g)
{
    const int x = siteBX(LOST_TEMPLE), z = siteBZ(LOST_TEMPLE);
    const int floor = g.top(x, z) + 1;
    const auto stone = [&](int bx, int j, int bz) {
        const unsigned int h = hash(bx * 5 + j, bz, 1167u) % 10u;
        g.put(bx, j, bz, h < 5u ? MOSSY : (h < 9u ? COBBLE : STONE));
    };
    constexpr int kTiers = 5, kHalf = 12;
    for (int dx = -kHalf; dx <= kHalf; ++dx)
        for (int dz = -kHalf; dz <= kHalf; ++dz)
        {
            const int reach = (std::max)(abs(dx), abs(dz));
            for (int j = floor - 1; j > floor - 7 && g.get(x + dx, j, z + dz) == AIR; --j)
                g.put(x + dx, j, z + dz, COBBLE);
            for (int t = 0; t < kTiers && reach <= kHalf - 2 * t; ++t)
                for (int k = 0; k < 3; ++k)
                    stone(x + dx, floor + 3 * t + k, z + dz);
        }
    const int top = floor + 3 * kTiers;
    for (const auto &way : kFacing)
        for (int k = 0; k < 3 * kTiers; ++k)
            for (int side = -1; side <= 1; ++side)
            {
                const int out = kHalf + 2 - k * 10 / (3 * kTiers - 1);
                for (int in = 3; in <= out; ++in)
                    g.put(x + way[0] * in + way[1] * side, floor + k,
                          z + way[1] * in + way[0] * side, side == 0 ? STONE_BRICKS : MOSSY_BRICKS);
            }
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2)
        {
            for (int k = 0; k < 4; ++k)
                g.put(x + 2 * sx, top + k, z + 2 * sz, MOSSY_BRICKS);
            putLamp(g, x + 4 * sx, top, z + 4 * sz);
        }
    for (int k = 0; k < 3; ++k)
        for (int dx = -3 + k; dx <= 3 - k; ++dx)
            for (int dz = -3 + k; dz <= 3 - k; ++dz)
                g.put(x + dx, top + 4 + k, z + dz, k == 2 ? GOLD_BLOCK : MOSSY_BRICKS);
    g.put(x, top, z, CRYSTAL);
    g.put(x, top + 1, z, CRYSTAL);
}

//************************************************************************
//
// * Out in the sea, in the corners of the islands' grids
//========================================================================
void shipwreck(Grid &g)
{
    const int x = siteBX(SHIPWRECK), z = siteBZ(SHIPWRECK);
    // a glade in the weed under her, where what she lost lies (Expedition::HELMET)
    for (int dx = -8; dx <= 5; ++dx)
        for (int dz = -8; dz <= 2; ++dz)
            if (within(dx + (dx < 0 ? 2 : 0), dz + 3, 5.4f))
                for (int j = g.y0; j < -3; ++j)
                    if (const int b = g.get(x + dx, j, z + dz); g.inside(x + dx, j, z + dz))
                    {
                        g.plant[g.index(x + dx, j, z + dz)] = NO_PLANT;
                        if (b == CLAY_RED || b == CLAY_ORANGE || b == MUSHROOM_CAP ||
                            b == CLAY_YELLOW || b == CLAY_WHITE)
                            g.put(x + dx, j, z + dz, AIR);
                    }
    for (int dx = -14; dx <= 14; ++dx)
    {
        // her back broken in the middle, her bow still up
        const float along = static_cast<float>(dx) / 14.0f;
        const int keel = dx > 3 ? -2 + (dx - 3) / 3 : (dx < -1 ? -2 : -3);
        const int beam = static_cast<int>(
            lroundf(4.6f * sqrtf(fmaxf(0.0f, 1.0f - along * along * along * along))));
        for (int dz = -beam; dz <= beam; ++dz)
            for (int k = 0; k <= 5; ++k)
            {
                const bool side = abs(dz) >= beam - (k == 0 ? 2 : (k == 1 ? 1 : 0));
                const bool gone = hash(dx * 3 + k, dz, 1171u) % 5u == 0u && k > 1;
                if ((side || k == 0) && !gone && abs(dx) != 1)
                    g.put(x + dx, keel + k, z + dz, k == 4 ? DARK_OAK_LOG : SPRUCE_PLANKS);
                else if (k == 3 && dx > 3 && !gone)
                    g.put(x + dx, keel + k, z + dz, PLANKS); // what is left of her deck
            }
    }
    for (int k = 0; k < 13; ++k)
        g.put(x + 7 + k / 4, k, z, DARK_OAK_LOG); // the mast leans
    for (int d = -4; d <= 4; ++d)
        g.put(x + 9, 9, z + d, DARK_OAK_LOG);
    for (int k = 0; k < 5; ++k)
        g.put(x - 8 - k, -1 + k / 2, z + 2, DARK_OAK_LOG);
}

void whaleBones(Grid &g)
{
    const int x = siteBX(WHALE_BONES), z = siteBZ(WHALE_BONES);
    const int base = g.top(x, z);
    for (int i = -12; i <= 12; ++i)
    {
        g.put(x + i, base, z, CLAY_WHITE); // the spine
        if (i % 3 != 0 || i > 9)
            continue;
        const float size = 6.5f * sqrtf(1.0f - static_cast<float>(i * i) / 230.0f);
        for (float a = 0.0f; a < 1.25f; a += 0.07f)
            for (int side = -1; side <= 1; side += 2)
                g.put(x + i, base + static_cast<int>(lroundf(size * 1.25f * sinf(a * 1.2f))),
                      z + side * static_cast<int>(lroundf(size * sinf(a * 2.1f + 0.25f))),
                      CLAY_WHITE);
    }
    disc(g, x + 14, base, z, 3.4f, CLAY_WHITE);
    disc(g, x + 15, base + 1, z, 3.0f, CLAY_WHITE);
    disc(g, x + 15, base + 2, z, 2.2f, CLAY_WHITE);
    g.put(x + 16, base + 1, z + 2, AIR);
    g.put(x + 16, base + 1, z - 2, AIR);
}

void seaGate(Grid &g)
{
    const int x = siteBX(SEA_ARCH), z = siteBZ(SEA_ARCH);
    for (int dx = -15; dx <= 15; ++dx)
        for (int dz = -5; dz <= 5; ++dz)
            for (int j = g.y0; j <= 13; ++j)
            {
                const float rough = 2.4f * (valueNoise(static_cast<float>(dx + j) * 0.3f,
                                                       static_cast<float>(dz + j) * 0.3f, 1173u) -
                                            0.5f);
                const float out =
                    std::hypot(static_cast<float>(dx) / 1.15f, static_cast<float>(j) + 1.0f);
                const float thick = 4.6f - 0.12f * static_cast<float>(j);
                if (out + rough < 12.8f && out - rough * 0.5f > 7.6f &&
                    fabsf(static_cast<float>(dz)) + rough < thick)
                    g.put(x + dx, j, z + dz, clayBand(j));
            }
}

void loneTree(Grid &g, const Clearance &clear)
{
    const int x = siteBX(LONE_TREE), z = siteBZ(LONE_TREE);
    for (int dx = -14; dx <= 14; ++dx)
        for (int dz = -14; dz <= 14; ++dz)
        {
            const int top = g.top(x + dx, z + dz);
            if (top >= g.y0)
                g.put(x + dx, top, z + dz, within(dx, dz, 7.0f) ? GRASS : SAND);
        }
    std::vector<Placed> tree;
    cherryTree(tree, x, g.top(x, z) + 1, z, 77u);
    commit(g, clear, tree);
    buildLampPost(g, x + 4, z + 3, g.top(x + 4, z + 3) + 1);
}

void drownedGate(Grid &g)
{
    const int x = siteBX(DROWNED_GATE), z = siteBZ(DROWNED_GATE);
    const int base = g.top(x, z) + 1;
    const auto old = [&](int bx, int j, int bz) {
        g.put(bx, j, bz, hash(bx * 3 + j, bz, 1175u) % 3u != 0u ? MOSSY_BRICKS : STONE_BRICKS);
    };
    for (int side = -1; side <= 1; side += 2)
        for (int j = g.y0; j <= base + 9; ++j)
            for (int dx = 0; dx < 3; ++dx)
                for (int dz = -1; dz <= 1; ++dz)
                    old(x + side * (5 + dx), j, z + dz);
    for (int dx = -8; dx <= 8; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            for (int j = base + 8; j <= base + 10; ++j)
                if (dx < 3 || j < base + 10 || dx > 5)
                    old(x + dx, j, z + dz);
    for (int i = 0; i < 9; ++i) // the pillars of the hall it led to
        for (int s = -1; s <= 1; s += 2)
        {
            const int tall = base + 1 + static_cast<int>(hash(i, s, 1177u) % 6u);
            for (int j = g.y0; j <= tall; ++j)
                for (int t = 0; t < 4; ++t)
                    old(x + s * 6 + t % 2, j, z + 5 + i * 3 + t / 2 - 2);
        }
    g.put(x, base + 11, z, CRYSTAL);
}

// The lighthouse: a round tower four times as high as it is wide, white with
// bands of the island's sea blue, on a foot of dressed stone; a gallery, a
// lamp room of glass and a pointed cap.
void lighthouse(Grid &g, int which, int band, int cap)
{
    const int x = siteBX(which), z = siteBZ(which);
    const int floor = g.top(x, z) + 1;
    const int lamp = lampLayer(which); // the lamp room's lowest layer
    const auto ring = [&](int j, float radius, int block, float hole = -1.0f) {
        disc(g, x, j, z, radius, block, hole);
    };
    for (int dx = -7; dx <= 7; ++dx) // the foot goes down to the rock
        for (int dz = -7; dz <= 7; ++dz)
            if (within(dx, dz, 6.5f))
            {
                g.clearAbove(x + dx, floor - 1, z + dz);
                for (int j = floor - 1; j >= g.y0 && g.get(x + dx, j, z + dz) == AIR; --j)
                    g.put(x + dx, j, z + dz, COBBLE);
            }
    ring(floor, 6.5f, STONE_BRICKS);
    ring(floor + 1, 5.5f, STONE_BRICKS);
    ring(floor + 2, 5.5f, MOSSY_BRICKS);
    const int shaft = floor + 3;
    for (int j = shaft; j < lamp - 1; ++j)
    {
        const float up = static_cast<float>(j - shaft) / static_cast<float>(lamp - 1 - shaft);
        const int at = (j - shaft) % 9;
        ring(j, 4.6f - 1.5f * up, at >= 5 && at <= 7 ? band : CLAY_WHITE);
    }
    // a window each way in every band
    for (int j = shaft + 7; j < lamp - 4; j += 9)
        for (const auto &way : kFacing)
            for (int k = 5; k >= 2; --k)
                if (g.get(x + way[0] * k, j, z + way[1] * k) != AIR)
                {
                    g.put(x + way[0] * k, j, z + way[1] * k, WINDOW);
                    g.put(x + way[0] * k, j + 1, z + way[1] * k, WINDOW);
                    break;
                }
    // the gallery, with a rail, round the lamp room
    ring(lamp - 2, 4.3f, STONE_BRICKS);
    ring(lamp - 1, 5.3f, STONE_BRICKS);
    for (int dx = -5; dx <= 5; ++dx)
        for (int dz = -5; dz <= 5; ++dz)
            if (within(dx, dz, 5.3f) && !within(dx, dz, 4.3f))
                putFence(g, x + dx, lamp, z + dz);
    for (int j = lamp; j <= lamp + 3; ++j)
        ring(j, 2.9f, WINDOW, 2.1f);
    for (int j = lamp; j <= lamp + 3; ++j)
        for (const auto &way : kFacing) // four posts between the panes
            g.put(x + way[0] * 2 + way[1] * 2, j, z + way[1] * 2 - way[0] * 2, STONE_BRICKS);
    g.put(x, lamp, z, STONE_BRICKS);
    ring(lamp + 4, 3.9f, DARK_OAK_LOG);
    ring(lamp + 5, 3.1f, cap);
    ring(lamp + 6, 2.3f, cap);
    ring(lamp + 7, 1.2f, cap);
    g.put(x, lamp + 8, z, cap);
    g.put(x, lamp + 9, z, IRON_BLOCK);
}
//************************************************************************
//
// * Houses
//========================================================================
struct Style
{
    int wall, post, band, gable;
    int tiles; // the roof: ROOF is of steps, a clay of whole blocks
    bool hip;
    int storeys; // at most
    int stilts;  // layers over the ground
};
constexpr Style kGlimmer = {CLAY_WHITE, DARK_OAK_LOG, PLANKS, PLANKS, CLAY_RED, false, 4, 0};
constexpr Style kPort = {SPRUCE_PLANKS, DARK_OAK_LOG, PLANKS, SPRUCE_PLANKS, ROOF, false, 3, 0};
constexpr Style kSprings = {CLAY_WHITE, DARK_OAK_LOG, DARK_OAK_LOG, SPRUCE_PLANKS, ROOF, true, 4,
                            0};
constexpr Style kMine = {COBBLE, SPRUCE_LOG, SPRUCE_PLANKS, SPRUCE_PLANKS, ROOF, false, 2, 0};
constexpr Style kTea = {PLANKS, DARK_OAK_LOG, SPRUCE_PLANKS, PLANKS, ROOF, true, 2, 2};
constexpr Style kSnow = {SPRUCE_LOG, STONE_BRICKS, SPRUCE_PLANKS, SPRUCE_PLANKS, ROOF, false, 1, 0};
constexpr const Style *kStyles[REGIONS] = {&kGlimmer, &kPort,    &kSprings, &kMine,
                                           &kTea,     &kGlimmer, &kSnow};

// A gable roof of whole blocks, a row a layer.
void tileRoof(Grid &g, int b0, int b1, int a0, int a1, int base, bool alongX, int tiles, int gable)
{
    for (int k = 0; a0 + k <= a1 - k; ++k)
        for (int b = b0; b <= b1; ++b)
            for (int a = a0 + k; a <= a1 - k; ++a)
            {
                const int bx = alongX ? b : a, bz = alongX ? a : b;
                const bool edge = a == a0 + k || a == a1 - k;
                if (edge)
                    g.put(bx, base + k, bz, tiles);
                else if (b > b0 && b < b1)
                    g.put(bx, base + k, bz, b == b0 + 1 || b == b1 - 1 ? gable : AIR);
            }
}

// A house of so many storeys over x0..x1, z0..z1 (walls), its door on the
// side kFacing[door].
void dwelling(Grid &g, int x0, int z0, int x1, int z1, int ground, int storeys, const Style &style,
              int door)
{
    footing(g, x0, x1, z0, z1, ground);
    const int floor = ground + style.stilts;
    if (style.stilts > 0)
    {
        fill(g, x0 - 1, x1 + 1, floor - 1, floor - 1, z0 - 1, z1 + 1, SPRUCE_PLANKS);
        for (int bx = x0; bx <= x1; ++bx)
            for (int bz = z0; bz <= z1; ++bz)
                if ((bx - x0) % 3 == 0 && (bz - z0) % 3 == 0)
                    fill(g, bx, bx, ground, floor - 2, bz, bz, DARK_OAK_LOG);
    }
    else
        fill(g, x0, x1, floor, floor, z0, z1, COBBLE);
    for (int s = 0; s < storeys; ++s)
    {
        const int j0 = floor + 4 * s;
        for (int bx = x0; bx <= x1; ++bx)
            for (int bz = z0; bz <= z1; ++bz)
            {
                const bool wallX = bx == x0 || bx == x1, wallZ = bz == z0 || bz == z1;
                if (!wallX && !wallZ)
                {
                    fill(g, bx, bx, j0, j0 + 2, bz, bz, AIR);
                    g.put(bx, j0 + 3, bz, SPRUCE_PLANKS);
                    if (s == 0)
                        g.put(bx, j0 - 1, bz, SPRUCE_PLANKS);
                    continue;
                }
                const int along = wallZ ? bx - x0 : bz - z0;
                const int length = wallZ ? x1 - x0 : z1 - z0;
                const bool post = wallX && wallZ;
                for (int k = s == 0 && style.stilts == 0 ? 1 : 0; k < 3; ++k)
                {
                    const bool pane = !post && k >= 1 && along % 2 == 1 && along < length;
                    g.put(bx, j0 + k, bz, post ? style.post : (pane ? WINDOW : style.wall));
                }
                g.put(bx, j0 + 3, bz, post ? style.post : style.band);
            }
    }
    // the door, a step over it, and a lantern
    const auto &way = kFacing[door];
    const int dx = way[0] > 0 ? x1 : (way[0] < 0 ? x0 : (x0 + x1) / 2);
    const int dz = way[1] > 0 ? z1 : (way[1] < 0 ? z0 : (z0 + z1) / 2);
    g.put(dx, floor, dz, DOOR);
    g.put(dx, floor + 1, dz, DOOR);
    g.put(dx, floor + 2, dz, style.post);
    putStairs(g, dx + way[0], floor + 2, dz + way[1], (door + 2) % 4, ROOF);
    putLamp(g, dx + way[0] + way[1], floor + 1, dz + way[1] + way[0], true);
    for (int k = 0; k < style.stilts; ++k) // down to the ground
        putStairs(g, dx + way[0] * (2 + k), floor - 1 - k, dz + way[1] * (2 + k), (door + 2) % 4,
                  SPRUCE_PLANKS);
    const int eaves = floor + 4 * storeys;
    const bool alongX = x1 - x0 >= z1 - z0;
    if (style.hip)
        buildHipRoof(g, x0 - 1, x1 + 1, z0 - 1, z1 + 1, eaves, ROOF, style.gable);
    else if (style.tiles != ROOF)
    {
        if (alongX)
            tileRoof(g, x0 - 1, x1 + 1, z0 - 1, z1 + 1, eaves, true, style.tiles, style.gable);
        else
            tileRoof(g, z0 - 1, z1 + 1, x0 - 1, x1 + 1, eaves, false, style.tiles, style.gable);
    }
    else if (alongX)
        buildGableRoof(g, x0 - 1, x1 + 1, z0 - 1, z1 + 1, eaves, true, ROOF, style.gable);
    else
        buildGableRoof(g, z0 - 1, z1 + 1, x0 - 1, x1 + 1, eaves, false, ROOF, style.gable);
    // storeys marked by a little roof of their own
    if (style.hip)
        for (int s = 1; s < storeys; ++s)
            for (int bx = x0 - 1; bx <= x1 + 1; ++bx)
                for (int bz = z0 - 1; bz <= z1 + 1; ++bz)
                {
                    const int rises = bz == z0 - 1   ? 1
                                      : bz == z1 + 1 ? 3
                                      : bx == x0 - 1 ? 0
                                      : bx == x1 + 1 ? 2
                                                     : -1;
                    if (rises >= 0)
                        putStairs(g, bx, floor + 4 * s - 1, bz, rises, ROOF);
                }
    const int cx = x0 + 1, cz = z0 + 1; // the chimney
    fill(g, cx, cx, eaves, eaves + ((std::min)(x1 - x0, z1 - z0) + 2) / 2 + 2, cz, cz, COBBLE);
}

// Which columns of a town are taken.
struct Taken
{
    const Grid &g;
    std::vector<unsigned char> cells;
    explicit Taken(const Grid &grid) : g(grid), cells(grid.columns(), 0)
    {
        // (a grand station's, its hall's and the square's before it)
        const auto &stations = RealmRails::stations();
        for (size_t i = 0; i < stations.size(); ++i)
        {
            const RealmRails::Station &s = stations[i];
            const RealmRails::Point p = RealmRails::placeBeside(static_cast<int>(i), 0.0f, 0.0f);
            const int reach = 60;
            if (s.tracks < 2 || blockOf(p.x) + reach < g.x0 || blockOf(p.x) - reach > g.x1 ||
                blockOf(p.z) + reach < g.z0 || blockOf(p.z) - reach > g.z1)
                continue;
            for (int bx = g.x0; bx < g.x1; ++bx)
                for (int bz = g.z0; bz < g.z1; ++bz)
                {
                    const float x = centerOf(bx), z = centerOf(bz);
                    RealmRails::Beside b;
                    if (std::hypot(x - p.x, z - p.z) > 130.0f ||
                        !RealmRails::besideStation(static_cast<int>(i), x, z, b))
                        continue;
                    const bool townward = b.side * static_cast<float>(s.town) > 0.0f;
                    if (fabsf(b.along) < RealmRails::halfLength(s) + 3.0f &&
                        fabsf(b.side) <
                            RealmRails::halfWidth(s, b.side) + (townward ? 36.0f : 4.0f))
                        cells[g.column(bx, bz)] = 1;
                }
        }
    }
    bool free(int x0, int z0, int x1, int z1) const
    {
        for (int bx = x0; bx <= x1; ++bx)
            for (int bz = z0; bz <= z1; ++bz)
                if (!g.insideColumn(bx, bz) || cells[g.column(bx, bz)])
                    return false;
        return true;
    }
    void take(int x0, int z0, int x1, int z1)
    {
        for (int bx = x0; bx <= x1; ++bx)
            for (int bz = z0; bz <= z1; ++bz)
                if (g.insideColumn(bx, bz))
                    cells[g.column(bx, bz)] = 1;
    }
};

// A street block at ground level, where there is ground to walk on.
void street(Grid &g, Taken &taken, int bx, int bz, int paving)
{
    if (!g.insideColumn(bx, bz) || railsAway(centerOf(bx), centerOf(bz)) < 6.0f)
        return;
    const int top = g.top(bx, bz);
    const int on = g.get(bx, top, bz);
    if (on == WATER || on == LAVA || on == PLANKS || on == WINDOW || top < 0 ||
        taken.cells[g.column(bx, bz)] == 1)
        return;
    const unsigned int h = hash(bx, bz, 1301u) % 7u;
    g.put(bx, top, bz, paving == PATH ? (h == 0u ? GRAVEL : PATH) : (h < 2u ? COBBLE : paving));
    taken.cells[g.column(bx, bz)] = 2;
}

// Houses round (x, z) as far as `radius` blocks, their doors to the middle:
// the nearer the taller, none on the rails, in water or on another. Streets
// run from the middle to every one of them.
void town(Grid &g, Taken &taken, int x, int z, int inner, int radius, int most, const Style &style,
          int paving, unsigned int seed)
{
    int built = 0;
    for (int n = 0; n < 420 && built < most; ++n)
    {
        const float turn = 2.39996f * static_cast<float>(n) + static_cast<float>(seed % 17u);
        const float out = static_cast<float>(inner) + static_cast<float>(radius - inner) *
                                                          sqrtf(static_cast<float>(n) / 420.0f);
        const int hx = x + static_cast<int>(lroundf(out * cosf(turn)));
        const int hz = z + static_cast<int>(lroundf(out * sinf(turn)));
        const unsigned int h = hash(n, static_cast<int>(seed), 1303u);
        const bool wide = fabsf(cosf(turn)) < fabsf(sinf(turn));
        const int longer = 6 + 2 * static_cast<int>(h % 3u),
                  shorter = 4 + 2 * static_cast<int>((h >> 4) % 2u);
        const int halfX = (wide ? longer : shorter) / 2, halfZ = (wide ? shorter : longer) / 2;
        const int x0 = hx - halfX, x1 = hx + halfX, z0 = hz - halfZ, z1 = hz + halfZ;
        if (!taken.free(x0 - 2, z0 - 2, x1 + 2, z1 + 2))
            continue;
        int low = 1 << 20, high = -(1 << 20);
        bool dry = true;
        for (int bx = x0 - 1; bx <= x1 + 1 && dry; ++bx)
            for (int bz = z0 - 1; bz <= z1 + 1 && dry; ++bz)
            {
                const int top = g.top(bx, bz);
                low = (std::min)(low, top);
                high = (std::max)(high, top);
                dry = g.get(bx, top, bz) != WATER && top >= 0 &&
                      railsAway(centerOf(bx), centerOf(bz)) > 13.0f;
            }
        if (!dry || high - low > 3)
            continue;
        const int door = wide ? (hz > z ? 3 : 1) : (hx > x ? 2 : 0);
        const float in = 1.0f - out / static_cast<float>(radius);
        const int storeys =
            (std::min)(style.storeys,
                       1 + static_cast<int>(in * 2.0f * static_cast<float>(style.storeys - 1) +
                                            static_cast<float>((h >> 8) % 100u) * 0.01f));
        dwelling(g, x0, z0, x1, z1, high + 1, (std::max)(1, storeys), style, door);
        taken.take(x0 - 1, z0 - 1, x1 + 1, z1 + 1);
        ++built;
        // its way to the middle
        const auto &way = kFacing[door];
        float px = static_cast<float>(way[0] > 0 ? x1 + 2 : (way[0] < 0 ? x0 - 2 : hx));
        float pz = static_cast<float>(way[1] > 0 ? z1 + 2 : (way[1] < 0 ? z0 - 2 : hz));
        for (int step = 0; step < 90; ++step)
        {
            const float tx = static_cast<float>(x) - px, tz = static_cast<float>(z) - pz;
            const float left = std::hypot(tx, tz);
            if (left < static_cast<float>(inner) - 1.0f)
                break;
            for (int side = 0; side < 4; ++side)
                street(g, taken, static_cast<int>(lroundf(px)) + side % 2,
                       static_cast<int>(lroundf(pz)) + side / 2, paving);
            px += tx / left;
            pz += tz / left;
        }
        if (built % 4 == 0)
        {
            const int lx = way[0] != 0 ? (way[0] > 0 ? x1 + 2 : x0 - 2) : x1 + 1;
            const int lz = way[0] != 0 ? z1 + 1 : (way[1] > 0 ? z1 + 2 : z0 - 2);
            if (taken.free(lx, lz, lx, lz))
                buildLampPost(g, lx, lz, g.top(lx, lz) + 1);
        }
    }
}

// A tower of square storeys, each with its own roof, smaller and smaller.
void pagoda(Grid &g, int which, int wall)
{
    const int x = siteBX(which), z = siteBZ(which);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(which);
    foot(g, x, z, floor, 10.5f, COBBLE);
    for (int k = 0; k < 2; ++k)
        fill(g, x - 8 + k, x + 8 - k, floor + k, floor + k, z - 8 + k, z + 8 - k,
             k == 0 ? STONE_BRICKS : COBBLE);
    const int base = floor + 2, tiers = (lamp - 1 - base) / 5;
    for (int t = 0; t <= tiers; ++t)
    {
        const int half = (std::max)(3, 5 - t / 2), j0 = base + 5 * t;
        for (int dx = -half; dx <= half; ++dx)
            for (int dz = -half; dz <= half; ++dz)
            {
                const bool edgeX = abs(dx) == half, edgeZ = abs(dz) == half;
                const bool post = (edgeX && edgeZ) || (edgeX && dz == 0) || (edgeZ && dx == 0);
                for (int k = 0; k < 5 && j0 + k < lamp - 1; ++k)
                    if (edgeX || edgeZ)
                        g.put(x + dx, j0 + k, z + dz,
                              post ? DARK_OAK_LOG : ((k == 1 || k == 2) ? WINDOW : wall));
                    else if (k == 4)
                        g.put(x + dx, j0 + k, z + dz, SPRUCE_PLANKS);
            }
        if (j0 + 4 >= lamp - 1)
            break;
        for (int k = 0; k < 2; ++k)
        {
            const int out = half + 2 - k;
            for (int dx = -out; dx <= out; ++dx)
                for (int dz = -out; dz <= out; ++dz)
                {
                    const bool edgeX = abs(dx) == out, edgeZ = abs(dz) == out;
                    if (!edgeX && !edgeZ)
                        continue;
                    if (edgeX && edgeZ)
                        putStairs(g, x + dx, j0 + 3 + k, z + dz,
                                  dx < 0 ? (dz < 0 ? 0 : 3) : (dz < 0 ? 1 : 2), ROOF, false, true);
                    else
                        putStairs(g, x + dx, j0 + 3 + k, z + dz,
                                  edgeZ ? (dz < 0 ? 1 : 3) : (dx < 0 ? 0 : 2), ROOF);
                }
        }
        for (int s = 0; s < 4; ++s) // a lantern under each corner
            putLamp(g, x + (s % 2 == 1 ? half + 1 : -half - 1), j0 + 2,
                    z + (s >= 2 ? half + 1 : -half - 1), true);
    }
    fill(g, x, x, base, base + 1, z + 5, z + 5, DOOR);
    lampRoom(g, x, lamp, z, STONE_BRICKS, wall);
}

//************************************************************************
//
// * Glimmer Town
//========================================================================
void clockTower(Grid &g)
{
    const int x = siteBX(CLOCK_TOWER), z = siteBZ(CLOCK_TOWER);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(CLOCK_TOWER);
    for (int dx = -15; dx <= 15; ++dx) // the market square
        for (int dz = -15; dz <= 15; ++dz)
            if (within(dx, dz, 14.6f))
            {
                const float r = std::hypot(static_cast<float>(dx), static_cast<float>(dz));
                g.put(x + dx, g.top(x + dx, z + dz), z + dz,
                      static_cast<int>(r) % 5 == 4
                          ? CLAY_WHITE
                          : (hash(x + dx, z + dz, 1311u) % 4u == 0u ? COBBLE : STONE_BRICKS));
            }
    fill(g, x - 5, x + 5, floor, floor, z - 5, z + 5, STONE_BRICKS);
    for (int j = floor + 1; j < lamp - 1; ++j)
    {
        const int up = j - floor;
        const int half = up < 9 ? 4 : 3;
        for (int dx = -half; dx <= half; ++dx)
            for (int dz = -half; dz <= half; ++dz)
            {
                const bool edgeX = abs(dx) == half, edgeZ = abs(dz) == half;
                if (!edgeX && !edgeZ)
                {
                    if (up % 6 == 0)
                        g.put(x + dx, j, z + dz, SPRUCE_PLANKS);
                    continue;
                }
                const bool corner = edgeX && edgeZ;
                const int off = edgeX ? dz : dx;
                int b = corner ? STONE_BRICKS : CLAY_WHITE;
                if (up < 5 && abs(off) < 2)
                    b = AIR; // open to the square on all sides
                else if (up == 8 || up == 9 || up == lamp - floor - 2)
                    b = STONE_BRICKS;
                else if (off == 0 && up > 9 && up < lamp - floor - 9 && up % 5 < 3)
                    b = WINDOW;
                g.put(x + dx, j, z + dz, b);
            }
    }
    // a clock each way, stopped at the same hour
    const int face = lamp - 5;
    for (const auto &way : kFacing)
        for (int a = -2; a <= 2; ++a)
            for (int k = -2; k <= 2; ++k)
            {
                if (abs(a) == 2 && abs(k) == 2)
                    continue;
                const bool rim = abs(a) == 2 || abs(k) == 2;
                const bool hand = (a == 0 && k >= 0) || (k == 0 && a >= 0);
                g.put(x + way[0] * 4 + way[1] * a, face + k, z + way[1] * 4 + way[0] * a,
                      rim ? GOLD_BLOCK : (hand ? DARK_OAK_LOG : CLAY_WHITE));
            }
    lampRoom(g, x, lamp, z, STONE_BRICKS, CLAY_RED);
    // stalls round it, their awnings still up
    constexpr int kStalls[6][3] = {{-10, -7, CLAY_RED},    {-11, 3, CLAY_YELLOW},
                                   {9, -8, CLAY_ORANGE},   {10, 3, CLAY_WHITE},
                                   {-3, -12, CLAY_YELLOW}, {4, 10, CLAY_RED}};
    for (const auto &stall : kStalls)
    {
        const int sx = x + stall[0], sz = z + stall[1];
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 2; ++k)
                putFence(g, sx + (c % 2) * 2, floor + k, sz + (c / 2) * 2);
        for (int dx = -1; dx <= 3; ++dx)
            for (int dz = 0; dz <= 2; ++dz)
                g.put(sx + dx, floor + 2, sz + dz, (dx + 1) % 2 == 0 ? stall[2] : CLAY_WHITE);
        g.put(sx + 1, floor, sz + 1, hash(sx, sz, 1313u) % 2u == 0u ? HAY : SPRUCE_PLANKS);
    }
}

void glimmerTown(Grid &g)
{
    const int x = siteBX(CLOCK_TOWER), z = siteBZ(CLOCK_TOWER);
    Taken taken(g);
    clockTower(g);
    taken.take(x - 14, z - 14, x + 14, z + 14);
    // the wide street down to the station
    for (int dz = 15; dz < 40; ++dz)
        for (int dx = -2; dx <= 2; ++dx)
            street(g, taken, x + dx, z + dz, STONE_BRICKS);
    for (int dz = 18; dz < 38; dz += 6)
        for (int side = -1; side <= 1; side += 2)
            buildLampPost(g, x + side * 4, z + dz, g.top(x + side * 4, z + dz) + 1);
    // a church with a pointed tower
    const int cx = x - 27, cz = z - 8, floor = g.top(cx, cz) + 1;
    if (taken.free(cx - 6, cz - 12, cx + 6, cz + 12))
    {
        Style church = kGlimmer;
        church.wall = STONE_BRICKS;
        church.storeys = 2;
        dwelling(g, cx - 3, cz - 8, cx + 3, cz + 5, floor, 2, church, 1);
        for (int j = floor; j < floor + 17; ++j)
            for (int dx = -2; dx <= 2; ++dx)
                for (int dz = 6; dz <= 10; ++dz)
                    if (abs(dx) == 2 || dz == 6 || dz == 10)
                        g.put(cx + dx, j, cz + dz,
                              (j - floor) % 6 == 4 && (dx == 0 || dz == 8) ? WINDOW : STONE_BRICKS);
        for (int k = 0; k < 8; ++k)
            disc(g, cx, floor + 17 + k, cz + 8, 3.2f - 0.4f * static_cast<float>(k), CLAY_RED);
        fill(g, cx, cx, floor, floor + 1, cz + 10, cz + 10, DOOR);
        taken.take(cx - 5, cz - 10, cx + 5, cz + 12);
    }
    town(g, taken, x, z, 16, 50, 76, kGlimmer, STONE_BRICKS, 11u);
}

// A windmill, its sails stopped. They face the south.
void windmill(Grid &g, int x, int z)
{
    const int floor = g.top(x, z) + 1;
    foot(g, x, z, floor, 4.6f, COBBLE);
    for (int k = 0; k < 13; ++k)
        disc(g, x, floor + k, z, 4.2f - 0.13f * static_cast<float>(k), k < 2 ? COBBLE : CLAY_WHITE,
             k > 0 && k % 5 != 0 ? 3.0f - 0.13f * static_cast<float>(k) : -1.0f);
    fill(g, x, x, floor, floor + 1, z + 4, z + 4, DOOR);
    for (int k = 0; k < 4; ++k)
        disc(g, x, floor + 13 + k, z, 3.4f - 0.9f * static_cast<float>(k), ROOF);
    const int hub = floor + 12, front = z + 5;
    fill(g, x, x, hub, hub, z + 3, front, DARK_OAK_LOG);
    for (int arm = 0; arm < 4; ++arm)
        for (int k = 1; k <= 9; ++k)
        {
            const int sx = arm % 2 == 0 ? 1 : -1, sy = arm < 2 ? 1 : -1;
            g.put(x + sx * k, hub + sy * k, front, DARK_OAK_LOG);
            if (k > 2)
                g.put(x + sx * k, hub + sy * (k - 1), front,
                      k % 3 == 0 ? SPRUCE_PLANKS : CLAY_WHITE);
        }
}

void millHill(Grid &g)
{
    const int x = siteBX(MILL_HILL), z = siteBZ(MILL_HILL);
    windmill(g, x - 9, z - 4);
    windmill(g, x + 10, z + 1);
    windmill(g, x + 1, z + 12);
    Taken taken(g);
    taken.take(x - 15, z - 9, x + 17, z + 18);
    town(g, taken, x, z, 14, 24, 4, kGlimmer, PATH, 5u);
    for (int i = 0; i < 9; ++i)
    {
        const int bx = x + 3 + i % 3 + 4 * (i / 5), bz = z - 12 + i / 3;
        g.put(bx, g.top(bx, bz) + 1, bz, HAY);
    }
}

void wheatFields(Grid &g)
{
    const int x = siteBX(WHEAT_FIELDS), z = siteBZ(WHEAT_FIELDS);
    for (int dx = -9; dx <= 9; ++dx)
        for (int dz = -8; dz <= 8; ++dz)
        {
            const int top = g.top(x + dx, z + dz);
            g.put(x + dx, top, z + dz, GRASS);
            g.plant[g.index(x + dx, top + 1, z + dz)] = NO_PLANT;
        }
    const int floor = g.top(x, z) + 1;
    Style barn = kGlimmer;
    barn.wall = CLAY_RED;
    barn.tiles = ROOF;
    dwelling(g, x - 7, z - 5, x + 1, z + 1, floor, 2, barn, 1);
    dwelling(g, x + 4, z - 3, x + 8, z + 3, floor, 1, kGlimmer, 2);
    for (int i = 0; i < 7; ++i)
        g.put(x - 7 + 2 * i, floor, z + 5 + i % 2, HAY);
    windmill(g, x + 22, z - 20);
}

// A wheel in the nearest water, as large as a house, and its mill.
void waterMill(Grid &g, int which, float radius, const Style &style)
{
    const int x = siteBX(which), z = siteBZ(which);
    int wx = 0, wz = 0, best = 1 << 20;
    for (int bx = g.x0 + 1; bx < g.x1 - 1; ++bx)
        for (int bz = g.z0 + 1; bz < g.z1 - 1; ++bz)
            if (g.get(bx, g.top(bx, bz), bz) == WATER)
            {
                const int away = (bx - x) * (bx - x) + (bz - z) * (bz - z);
                if (away < best)
                {
                    best = away;
                    wx = bx;
                    wz = bz;
                }
            }
    const int floor = g.top(x, z) + 1;
    if (best == 1 << 20)
    {
        dwelling(g, x - 4, z - 3, x + 4, z + 3, floor, 2, style, 1);
        return;
    }
    const bool alongX = abs(wx - x) < abs(wz - z); // the wheel's plane holds x
    const int in = alongX ? (wz > z ? -1 : 1) : (wx > x ? -1 : 1);
    const int hx = alongX ? wx : wx + in * 6, hz = alongX ? wz + in * 6 : wz;
    dwelling(g, hx - (alongX ? 4 : 3), hz - (alongX ? 3 : 4), hx + (alongX ? 4 : 3),
             hz + (alongX ? 3 : 4), (std::max)(floor, g.top(wx, wz) + 2), 2, style,
             alongX ? (in > 0 ? 1 : 3) : (in > 0 ? 0 : 2));
    const int hub = g.top(wx, wz) + static_cast<int>(radius) - 1;
    const int reach = static_cast<int>(radius) + 1;
    for (int a = -reach; a <= reach; ++a)
        for (int k = -reach; k <= reach; ++k)
        {
            const float r = std::hypot(static_cast<float>(a), static_cast<float>(k));
            const bool rim = r <= radius + 0.4f && r > radius - 0.9f;
            const bool spoke = r <= radius && (a == 0 || k == 0 || abs(a) == abs(k));
            if (!rim && !spoke)
                continue;
            for (int t = 0; t < 2; ++t)
            {
                const int bx = alongX ? wx + a : wx - in * t, bz = alongX ? wz - in * t : wz + a;
                g.put(bx, hub + k, bz, rim ? SPRUCE_PLANKS : DARK_OAK_LOG);
            }
        }
    for (int t = -1; t <= 4; ++t)
        g.put(alongX ? wx : wx + in * t, hub, alongX ? wz + in * t : wz, DARK_OAK_LOG);
}

void lookout(Grid &g)
{
    const int x = siteBX(BEACON_HILL), z = siteBZ(BEACON_HILL), floor = g.top(x, z) + 1;
    foot(g, x, z, floor, 5.0f, COBBLE);
    for (int k = 0; k < 9; ++k)
        disc(g, x, floor + k, z, 3.4f, hash(k, 0, 1317u) % 3u == 0u ? MOSSY_BRICKS : STONE_BRICKS,
             2.2f);
    fill(g, x, x, floor, floor + 1, z + 3, z + 3, AIR);
    disc(g, x, floor + 9, z, 4.3f, STONE_BRICKS);
    for (int dx = -4; dx <= 4; ++dx)
        for (int dz = -4; dz <= 4; ++dz)
            if (within(dx, dz, 4.3f) && !within(dx, dz, 3.4f) && (dx + dz) % 2 != 0)
                g.put(x + dx, floor + 10, z + dz, STONE_BRICKS);
    putLamp(g, x, floor + 10, z);
}

//************************************************************************
//
// * Tide Harbour
//========================================================================
// A boat on the sea at (x, z), `length` blocks long along x or z.
void boat(Grid &g, int x, int z, int length, bool alongX, int sail)
{
    for (int a = 0; a < length; ++a)
    {
        const int beam = a == 0 || a == length - 1 ? 0 : (length > 8 ? 2 : 1);
        for (int b = -beam; b <= beam; ++b)
        {
            const int bx = x + (alongX ? a : b), bz = z + (alongX ? b : a);
            if (g.get(bx, 0, bz) != AIR)
                return;
            g.put(bx, -1, bz, DARK_OAK_LOG);
            if (abs(b) == beam)
                g.put(bx, 0, bz, SPRUCE_PLANKS);
        }
    }
    const int mx = x + (alongX ? length / 2 : 0), mz = z + (alongX ? 0 : length / 2);
    const int tall = length > 8 ? 9 : 5;
    fill(g, mx, mx, 0, tall, mz, mz, DARK_OAK_LOG);
    if (sail != AIR)
        for (int k = 2; k < tall; ++k)
            for (int a = 1; a <= (tall - k) / 2 + 1; ++a)
                g.put(mx - (alongX ? a : 0), k, mz - (alongX ? 0 : a), sail);
}

// Boards on posts from (x, z) out over the water.
void pier(Grid &g, int x, int z, int dx, int dz, int length, int half)
{
    for (int k = 0; k < length; ++k)
        for (int s = -half; s <= half; ++s)
        {
            const int bx = x + dx * k + dz * s, bz = z + dz * k + dx * s;
            if (!g.insideColumn(bx, bz) || g.get(bx, 1, bz) != AIR)
                continue;
            g.put(bx, 1, bz, SPRUCE_PLANKS);
            if (k % 5 == 2 && abs(s) == half)
            {
                for (int j = 0; j >= g.y0 && g.get(bx, j, bz) == AIR; --j)
                    g.put(bx, j, bz, DARK_OAK_LOG);
                putFence(g, bx, 2, bz);
                if (k % 10 == 2)
                    putLamp(g, bx, 3, bz, true);
            }
        }
}

// A wooden crane: a mast, an arm and what hangs from it.
void crane(Grid &g, int x, int z, int dx, int dz, int tall)
{
    const int floor = g.top(x, z) + 1;
    fill(g, x - 1, x + 1, floor, floor, z - 1, z + 1, SPRUCE_PLANKS);
    fill(g, x, x, floor, floor + tall, z, z, DARK_OAK_LOG);
    for (int k = -3; k <= 8; ++k)
        g.put(x + dx * k, floor + tall, z + dz * k, SPRUCE_LOG);
    for (int k = 1; k <= 3; ++k)
        g.put(x + dx * k, floor + tall - 4 + k, z + dz * k, SPRUCE_LOG);
    fill(g, x - dx * 3, x - dx * 3, floor + tall - 1, floor + tall - 1, z - dz * 3, z - dz * 3,
         IRON_BLOCK);
    for (int k = 1; k < tall - 3; ++k)
        putFence(g, x + dx * 8, floor + tall - k, z + dz * 8);
    g.put(x + dx * 8, floor + 3, z + dz * 8, HAY);
}

void fishPiers(Grid &g)
{
    const int z = siteBZ(FISH_PIERS);
    Taken taken(g);
    int number = 0;
    for (int dz : {-34, -20, -6, 9, 24})
    {
        // from the last dry column before the water, to the east
        int bx = g.x0 + 4;
        int shore = g.x0;
        for (; bx < g.x1 - 30; ++bx)
            if (g.top(bx, z + dz) >= 0)
                shore = bx;
        if (shore <= g.x0 + 4)
            continue;
        const int length = 20 + 3 * (number % 3);
        pier(g, shore - 2, z + dz, 1, 0, length, 1);
        pier(g, shore + length - 4, z + dz - 4, 0, 1, 9, 1);
        boat(g, shore + 6, z + dz + 4, 7, true, number % 2 == 0 ? CLAY_WHITE : AIR);
        boat(g, shore + 13, z + dz - 5, number == 2 ? 11 : 7, true, number == 2 ? CLAY_WHITE : AIR);
        boat(g, shore + 16, z + dz + 4, 7, true, number % 2 == 0 ? AIR : CLAY_YELLOW);
        const int inland = shore - 8;
        if (number % 2 == 0)
            crane(g, shore - 3, z + dz + 3, 1, 0, 9);
        if (taken.free(inland - 6, z + dz - 5, inland + 1, z + dz + 1) &&
            railsAway(centerOf(inland - 3), centerOf(z + dz)) > 26.0f)
        {
            dwelling(g, inland - 6, z + dz - 4, inland, z + dz, g.top(inland - 3, z + dz) + 1, 1,
                     kPort, 0);
            taken.take(inland - 7, z + dz - 5, inland + 1, z + dz + 1);
        }
        for (int k = 0; k < 4; ++k) // barrels and crates
        {
            const int cx = shore - 4 - k % 2, cz = z + dz - 3 + k / 2;
            g.put(cx, g.top(cx, cz) + 1, cz, k == 3 ? HAY : SPRUCE_LOG);
        }
        ++number;
    }
}

void tideTown(Grid &g)
{
    const int x = siteBX(TIDE_TOWN), z = siteBZ(TIDE_TOWN);
    Taken taken(g);
    for (int dx = -7; dx <= 7; ++dx)
        for (int dz = -7; dz <= 7; ++dz)
            if (within(dx, dz, 7.2f))
                street(g, taken, x + dx, z + dz, COBBLE);
    const int floor = g.top(x, z) + 1;
    disc(g, x, floor - 1, z, 3.2f, COBBLE); // the well
    disc(g, x, floor, z, 1.5f, COBBLE);
    g.put(x, floor, z, WATER);
    taken.take(x - 8, z - 8, x + 8, z + 8);
    town(g, taken, x, z, 9, 40, 48, kPort, COBBLE, 23u);
}

void seaPlatform(Grid &g)
{
    const int x = siteBX(SEA_PLATFORM), z = siteBZ(SEA_PLATFORM);
    Taken taken(g);
    town(g, taken, x, z + 9, 5, 14, 3, kPort, COBBLE, 3u);
    for (int side = -1; side <= 1; side += 2)
    {
        int bz = z;
        while (abs(bz - z) < 34 && g.top(x + 4 * side, bz) >= 0)
            bz += side;
        pier(g, x + 4 * side, bz - 2 * side, 0, side, 16, 1);
        boat(g, x + 4 * side + 4, side > 0 ? bz + 4 : bz - 12, 7, false, CLAY_WHITE);
    }
}

//************************************************************************
//
// * Misty Ridge
//========================================================================
// A pool of hot water between stones.
void hotPool(Grid &g, Taken &taken, int x, int z, float radius)
{
    const int reach = static_cast<int>(radius) + 3;
    if (!taken.free(x - reach, z - reach, x + reach, z + reach))
        return;
    int level = 1 << 20;
    for (int dx = -reach; dx <= reach; ++dx)
        for (int dz = -reach; dz <= reach; ++dz)
            level = (std::min)(level, g.top(x + dx, z + dz));
    for (int dx = -reach; dx <= reach; ++dx)
        for (int dz = -reach; dz <= reach; ++dz)
        {
            const float r = std::hypot(static_cast<float>(dx), static_cast<float>(dz)) +
                            (lattice(x + dx, z + dz, 1331u) - 0.5f);
            if (r > radius + 2.0f)
                continue;
            g.clearAbove(x + dx, level, z + dz);
            if (r <= radius)
            {
                g.put(x + dx, level, z + dz, WATER);
                g.put(x + dx, level - 1, z + dz, r < radius - 1.5f ? WATER : CLAY_WHITE);
                g.put(x + dx, level - 2, z + dz, CLAY_WHITE);
            }
            else
                g.put(x + dx, level + (r < radius + 1.0f ? 1 : 0), z + dz,
                      hash(dx, dz, 1333u) % 3u == 0u ? MOSSY : STONE);
        }
    taken.take(x - reach, z - reach, x + reach, z + reach);
}

void springsTown(Grid &g)
{
    const int x = siteBX(SPRINGS_TOWN), z = siteBZ(SPRINGS_TOWN);
    Taken taken(g);
    // the great bath house in the middle, four storeys high
    const int floor = g.top(x, z) + 1;
    dwelling(g, x - 7, z - 3, x + 7, z + 5, floor, 5, kSprings, 1);
    taken.take(x - 9, z - 5, x + 9, z + 8);
    hotPool(g, taken, x - 4, z + 12, 3.6f);
    hotPool(g, taken, x + 6, z + 13, 4.4f);
    hotPool(g, taken, x + 17, z + 2, 3.2f);
    hotPool(g, taken, x - 17, z - 1, 3.8f);
    hotPool(g, taken, x - 15, z + 20, 3.0f);
    town(g, taken, x, z, 11, 36, 40, kSprings, COBBLE, 31u);
}

void frozenLake(Grid &g)
{
    const int x = siteBX(FROZEN_LAKE), z = siteBZ(FROZEN_LAKE), level = g.top(x, z);
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const float cx = centerOf(bx), cz = centerOf(bz);
            const float d = std::hypot(cx - siteX(FROZEN_LAKE), cz - siteZ(FROZEN_LAKE)) +
                            16.0f * (valueNoise(cx * 0.045f, cz * 0.045f, 1101u) - 0.5f);
            if (d > 54.0f || abs(g.top(bx, bz) - level) > 1)
                continue;
            g.clearAbove(bx, level, bz);
            g.put(bx, level, bz, hash(bx, bz, 1335u) % 23u == 0u ? SNOW : ICE);
        }
}

//************************************************************************
//
// * The Red Canyon
//========================================================================
void mineTown(Grid &g)
{
    const int x = siteBX(MINE_TOWN), z = siteBZ(MINE_TOWN);
    Taken taken(g);
    for (int dx = -5; dx <= 5; ++dx)
        for (int dz = -5; dz <= 5; ++dz)
            street(g, taken, x + dx, z + dz, GRAVEL);
    crane(g, x + 3, z + 2, 1, 0, 11);
    taken.take(x - 6, z - 6, x + 12, z + 6);
    town(g, taken, x, z, 8, 32, 32, kMine, GRAVEL, 41u);
}

// The great shed where the trains were mended: a round roof of iron and
// glass, three gates, chimneys, and what lies about it.
void railWorks(Grid &g)
{
    const int x = siteBX(RAIL_WORKS), z = siteBZ(RAIL_WORKS), floor = g.top(x, z) + 1;
    constexpr int kLong = 13, kWide = 9;
    footing(g, x - kLong, x + kLong, z - kWide, z + kWide, floor);
    fill(g, x - kLong, x + kLong, floor - 1, floor - 1, z - kWide, z + kWide, STONE_BRICKS);
    for (int dx = -kLong; dx <= kLong; ++dx)
        for (int dz = -kWide; dz <= kWide; ++dz)
        {
            const bool end = abs(dx) == kLong, wall = abs(dz) == kWide;
            const bool rib = (dx + kLong) % 5 == 0 || dx == kLong;
            const int roof =
                5 + static_cast<int>(lroundf(
                        6.0f * sqrtf(1.0f - static_cast<float>(dz * dz) /
                                                static_cast<float>((kWide + 1) * (kWide + 1)))));
            for (int k = 0; k <= roof; ++k)
            {
                int b = AIR;
                if (wall && k <= 5)
                    b = rib ? DARK_OAK_LOG : (k == 2 || k == 3 ? WINDOW : CLAY_RED);
                else if (k >= roof - (abs(dz) > 6 ? 2 : 0))
                    b = rib ? IRON_BLOCK : (abs(dz) < 3 ? WINDOW : SPRUCE_PLANKS);
                else if (end)
                    b = abs(dz) % 6 < 2 && k < 5 ? AIR : (k > 6 ? WINDOW : CLAY_RED);
                if (b != AIR)
                    g.put(x + dx, floor + k, z + dz, b);
            }
            if (abs(dz) % 6 == 1 && !end && !wall) // pits and sidings
                g.put(x + dx, floor - 1, z + dz, dx % 2 == 0 ? DARK_OAK_LOG : IRON_BLOCK);
        }
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < 17; ++k)
            disc(g, x - 8 + 16 * c, floor + k, z - kWide - 3, 1.5f,
                 k % 6 == 5 ? IRON_BLOCK : CLAY_BROWN);
    crane(g, x + 2, z + kWide + 5, 1, 0, 10);
    crane(g, x - 12, z + kWide + 5, 0, 1, 8);
    for (int i = 0; i < 14; ++i)
    {
        const int bx = x - 10 + i * 2,
                  bz = z + kWide + 3 + static_cast<int>(hash(i, 3, 1341u) % 5u);
        if (g.get(bx, g.top(bx, bz) + 1, bz) == AIR)
            g.put(bx, g.top(bx, bz) + 1, bz,
                  i % 3 == 0 ? IRON_BLOCK : (i % 3 == 1 ? DARK_OAK_LOG : ORE_COAL));
    }
}

// The rock the river has left standing over itself.
void greatArch(Grid &g)
{
    const float mid = siteX(GREAT_ARCH);
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const float in = fabsf(z - canyonLine(x));
            const float wide =
                13.0f + 0.10f * in + 4.0f * (valueNoise(z * 0.07f, 3.0f, 1141u) - 0.5f);
            if (fabsf(x - mid) > wide || in > 138.0f)
                continue;
            const float roof = 86.0f + 5.0f * (valueNoise(x * 0.07f, z * 0.07f, 1143u) - 0.5f);
            const float under = 71.0f - 0.0058f * in * in;
            for (int j = blockOf(fmaxf(under, 2.0f)); centerOf(j) < roof; ++j)
                if (g.get(bx, j, bz) == AIR)
                    g.put(bx, j, bz, clayBand(j));
        }
}

//************************************************************************
//
// * The Tea Coast
//========================================================================
void teaTown(Grid &g)
{
    const int x = siteBX(TEA_TOWN), z = siteBZ(TEA_TOWN);
    Taken taken(g);
    const int floor = g.top(x, z) + 1;
    dwelling(g, x - 5, z - 3, x + 5, z + 3, floor, 2, kTea, 1);
    taken.take(x - 8, z - 6, x + 8, z + 8);
    town(g, taken, x, z, 10, 28, 28, kTea, PATH, 53u);
}

void bambooHouses(Grid &g)
{
    const int x = siteBX(BAMBOO_HOUSES), z = siteBZ(BAMBOO_HOUSES);
    Taken taken(g);
    hotPool(g, taken, x, z, 4.0f);
    town(g, taken, x, z, 8, 20, 9, kTea, PATH, 59u);
}

void balloon(Grid &g, int x, int z, int up, float radius, int one, int other)
{
    const int floor = g.top(x, z) + 1, middle = floor + up;
    const int reach = static_cast<int>(radius) + 1;
    for (int dx = -reach; dx <= reach; ++dx)
        for (int dz = -reach; dz <= reach; ++dz)
            for (int dy = -reach - 2; dy <= reach; ++dy)
            {
                // round above, narrower towards the basket
                const float flat = std::hypot(static_cast<float>(dx), static_cast<float>(dz));
                const float r = dy >= 0 ? std::hypot(flat, static_cast<float>(dy))
                                        : std::hypot(flat * (1.0f - 0.09f * static_cast<float>(dy)),
                                                     static_cast<float>(dy) * 0.86f);
                if (r > radius || r < radius - 1.3f)
                    continue;
                const float turn = atan2f(static_cast<float>(dz), static_cast<float>(dx)) + 3.1416f;
                g.put(x + dx, middle + dy, z + dz,
                      static_cast<int>(turn * 8.0f / 6.2832f) % 2 == 0 ? one : other);
            }
    const int basket = middle - reach - 5;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
        {
            g.put(x + dx, basket, z + dz, SPRUCE_PLANKS);
            if (dx != 0 && dz != 0)
                for (int k = 1; k <= 4; ++k)
                    putFence(g, x + dx, basket + k, z + dz);
        }
    for (int j = floor; j < basket; ++j) // moored
        putFence(g, x, j, z);
}

void balloonValley(Grid &g)
{
    const int x = siteBX(BALLOON_VALLEY), z = siteBZ(BALLOON_VALLEY);
    balloon(g, x - 14, z - 9, 21, 5.4f, CLAY_RED, CLAY_WHITE);
    balloon(g, x + 9, z - 14, 30, 6.0f, CLAY_YELLOW, CLAY_ORANGE);
    balloon(g, x + 18, z + 8, 18, 5.0f, DIAMOND_BLOCK, CLAY_WHITE);
    balloon(g, x - 6, z + 14, 26, 5.6f, CLAY_ORANGE, CLAY_WHITE);
    balloon(g, x - 25, z + 9, 13, 4.6f, CLAY_YELLOW, CLAY_RED);
    Taken taken(g);
    town(g, taken, x, z, 6, 16, 3, kTea, PATH, 61u);
    for (int i = 0; i < 8; ++i)
        g.put(x + 4 + i % 3, g.top(x + 4 + i % 3, z + i / 3) + 1, z + i / 3, HAY);
}

//************************************************************************
//
// * Cloud Peak
//========================================================================
// A round house of white stone under a dome with a slit in it, a telescope
// looking out to the south, and the lamp over it.
// (as large as it is so that its dome shows from the town, 2,700 units off)
void observatory(Grid &g)
{
    const int x = siteBX(OBSERVATORY), z = siteBZ(OBSERVATORY);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(OBSERVATORY);
    constexpr float kFoot = 26.5f, kRound = 18.4f;
    constexpr int kHigh = 18;
    foot(g, x, z, floor, kFoot, STONE_BRICKS);
    disc(g, x, floor - 1, z, kFoot - 0.5f, STONE_BRICKS);
    for (int dx = -27; dx <= 27; ++dx)
        for (int dz = -27; dz <= 27; ++dz)
            if (within(dx, dz, kFoot - 0.5f) && !within(dx, dz, kFoot - 1.5f) &&
                !(abs(dx) < 4 && dz > 0))
                putFence(g, x + dx, floor, z + dz);
    const int wall = lamp - 2 - kHigh - floor;
    for (int k = 0; k < wall; ++k)
    {
        disc(g, x, floor + k, z, kRound + (k == 0 || k == wall - 1 ? 1.0f : 0.0f),
             k == 0 || k == wall - 1 ? STONE_BRICKS : CLAY_WHITE, kRound - 1.3f);
        if (k > 1 && k < wall - 2)
            for (int i = 0; i < 24; ++i)
            {
                const float a = 0.2618f * static_cast<float>(i);
                g.put(x + static_cast<int>(lroundf(18.0f * cosf(a))), floor + k,
                      z + static_cast<int>(lroundf(18.0f * sinf(a))),
                      i % 3 == 0 ? DARK_OAK_LOG : WINDOW);
            }
    }
    fill(g, x - 2, x + 2, floor, floor + 4, z + 16, z + 20, AIR);
    disc(g, x, floor - 1, z, kRound - 1.3f, SPRUCE_PLANKS);
    for (int dx = -19; dx <= 19; ++dx) // the dome
        for (int dz = -19; dz <= 19; ++dz)
            for (int k = 0; k <= 19; ++k)
            {
                const float r = sqrtf(static_cast<float>(dx * dx + dz * dz + k * k));
                if (r > kRound || r < kRound - 1.35f)
                    continue;
                if (abs(dx) <= 2 && dz > 0 && k < 17) // its slit
                    continue;
                const bool rib = dx == 0 || dz == 0 || abs(dx) == abs(dz);
                g.put(x + dx, floor + wall + k, z + dz, rib && k > 0 ? GOLD_BLOCK : DIAMOND_BLOCK);
            }
    for (int k = -5; k <= 23; ++k) // the telescope
        disc(g, x, floor + wall - 1 + k * 2 / 3, z + k, k > 17 ? 3.1f : (k > 6 ? 2.5f : 2.0f),
             k % 6 == 0 || k == 23 ? GOLD_BLOCK : IRON_BLOCK);
    fill(g, x - 1, x + 1, floor, floor + wall - 2, z - 1, z + 1, DARK_OAK_LOG);
    lampRoom(g, x, lamp, z, STONE_BRICKS, GOLD_BLOCK);
    // the keepers' house, and stones to look at the stars by
    buildCabin(g, x - 26, z + 14, 6, 4, g.top(x - 23, z + 16) + 1, true);
    for (int i = 0; i < 7; ++i)
    {
        const float a = 0.5f + 0.32f * static_cast<float>(i);
        const int bx = x + static_cast<int>(lroundf(24.0f * cosf(a)));
        const int bz = z + static_cast<int>(lroundf(24.0f * sinf(a)));
        const int top = g.top(bx, bz);
        fill(g, bx, bx, top + 1, top + 2 + i % 3, bz, bz, MOSSY);
    }
}

void footHuts(Grid &g)
{
    const int x = siteBX(FOOT_HUTS), z = siteBZ(FOOT_HUTS);
    Taken taken(g);
    const int floor = g.top(x, z) + 1;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            g.put(x + dx, floor - 1, z + dz, dx == 0 && dz == 0 ? MAGMA : COBBLE);
    taken.take(x - 3, z - 3, x + 3, z + 3);
    town(g, taken, x, z, 6, 20, 9, kSnow, GRAVEL, 71u);
}

void cloudCamp(Grid &g)
{
    const int x = siteBX(CLOUD_CAMP), z = siteBZ(CLOUD_CAMP);
    const int floor = g.top(x, z) + 1;
    if (railsAway(centerOf(x), centerOf(z)) > 20.0f)
        buildCabin(g, x - 3, z - 2, 6, 4, floor, false);
}

//************************************************************************
//
// * The old stations
//========================================================================
int deckAt(float y)
{
    return static_cast<int>(floorf((y - kCarveBelow) / kBlock - 0.5f));
}

// Platforms on both sides of the rails, following them, a roof over each, a
// house, and a tank of water for the engine.
void oldStation(Grid &g, const RealmRails::Station &station)
{
    const RealmRails::Point p =
        RealmRails::at(RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
    const bool sea = station.region == SUNKEN;
    const Style &style = *kStyles[station.region];
    const int top = deckAt(p.y) + 1; // of the platforms
    constexpr float kHalfLong = 47.0f;
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const float along = station.alongX ? x - p.x : z - p.z;
            if (fabsf(along) > kHalfLong)
                continue;
            const float side = railsAway(x, z);
            const int a = station.alongX ? bx : bz;
            if (sea)
            {
                // a hall of glass on the sea bed round all of it
                const float up = 24.0f * 24.0f - side * side;
                if (up <= 0.0f)
                    continue;
                const bool end = fabsf(along) > kHalfLong - 2.6f;
                const int roof = top + static_cast<int>(sqrtf(up) / kBlock);
                const int inner =
                    22.0f * 22.0f > side * side
                        ? top +
                              static_cast<int>(
                                  sqrtf(21.6f * 21.6f - fminf(side * side, 21.6f * 21.6f)) / kBlock)
                        : top;
                for (int j = top; j <= roof; ++j)
                {
                    const bool shell = j >= inner || end;
                    const bool door = end && side < 7.0f && j < top + 5;
                    g.put(bx, j, bz,
                          shell && !door ? ((a % 6 + 6) % 6 == 0 ? IRON_BLOCK : WINDOW) : AIR);
                }
                for (int j = top - 1; j > top - 4; --j)
                    g.put(bx, j, bz, STONE_BRICKS);
            }
            if (side < 6.1f || side > 14.8f)
                continue;
            for (int j = top; j >= g.y0 && (j == top || g.get(bx, j, bz) == AIR || j > top - 2);
                 --j)
                g.put(bx, j, bz, side < 8.4f || j < top ? STONE_BRICKS : style.band);
            for (int j = top + 1; j <= top + (sea ? 1 : 7) && j <= g.y1; ++j)
                g.put(bx, j, bz, AIR);
            // the roof on its posts
            if (!sea && fabsf(along) < 32.0f)
            {
                if (side > 7.4f)
                    g.put(bx, top + 5, bz, side > 12.4f || side < 9.9f ? ROOF : style.band);
                if (side > 11.2f && side < 13.7f && (a % 6 + 6) % 6 == 0)
                    fill(g, bx, bx, top + 1, top + 4, bz, bz, style.post);
            }
            const int spot = (a % 12 + 12) % 12;
            if (side > 10.0f && side < 12.4f && spot == 3 && g.get(bx, top + 1, bz) == AIR)
                putLamp(g, bx, top + 1, bz);
            if (side > 11.2f && side < 13.7f && spot >= 7 && spot <= 8)
                g.put(bx, top + 1, bz, SPRUCE_PLANKS); // benches
        }
    if (sea)
        return;
    // the house behind the one platform, the tank behind the other: on the
    // side where the ground is
    const auto put = [&](int across, int along, int &bx, int &bz) {
        bx = blockOf(p.x) + (station.alongX ? along : across);
        bz = blockOf(p.z) + (station.alongX ? across : along);
    };
    int house = 0;
    float best = 1.0e9f;
    for (int side = -1; side <= 1; side += 2)
    {
        int bx, bz;
        put(side * 11, 0, bx, bz);
        const float off = fabsf(static_cast<float>(g.top(bx, bz) - top));
        const float rails = railsAway(centerOf(bx), centerOf(bz));
        const float worth = off + (rails < 22.0f ? 50.0f : 0.0f);
        if (worth < best)
        {
            best = worth;
            house = side;
        }
    }
    if (best < 14.0f)
    {
        int bx, bz;
        put(house * 10, 0, bx, bz);
        const int across = 3, along = station.line == RealmRails::RING ? 7 : 4;
        const int hx = station.alongX ? along : across, hz = station.alongX ? across : along;
        const int storeys = station.region == GLIMMER ? 3 : 2;
        Style own = style;
        own.stilts = 0;
        dwelling(g, bx - hx, bz - hz, bx + hx, bz + hz, top + 1, storeys, own,
                 station.alongX ? (house > 0 ? 3 : 1) : (house > 0 ? 2 : 0));
        // the station's clock, over its roof towards the rails
        const int wx = station.alongX ? 0 : -house, wz = station.alongX ? -house : 0;
        const int cx = bx + wx * (hx + 0), cz = bz + wz * (hz + 0);
        const int eaves = top + 1 + 4 * storeys;
        for (int a = -2; a <= 2; ++a)
            for (int k = 0; k <= 5; ++k)
            {
                if (abs(a) == 2 && k == 5)
                    continue;
                const bool face = abs(a) <= 1 && k >= 1 && k <= 3;
                const int b = face ? (k == 2 && a == 0 ? DARK_OAK_LOG : CLAY_WHITE) : style.post;
                g.put(cx + (wx == 0 ? a : 0), eaves + k, cz + (wx == 0 ? 0 : a), b);
            }
    }
    int tx, tz;
    put(-house * 8, 15, tx, tz);
    const int ground = g.top(tx, tz);
    if (railsAway(centerOf(tx), centerOf(tz)) > 13.0f && abs(ground - top) < 14)
    {
        for (int c = 0; c < 4; ++c)
        {
            const int lx = tx + (c % 2 == 1 ? 1 : -1), lz = tz + (c >= 2 ? 1 : -1);
            for (int j = top + 4; j >= g.y0 && g.get(lx, j, lz) == AIR; --j)
                g.put(lx, j, lz, DARK_OAK_LOG);
        }
        for (int k = 0; k < 4; ++k)
            disc(g, tx, top + 5 + k, tz, 2.4f, k == 1 ? IRON_BLOCK : SPRUCE_PLANKS);
        disc(g, tx, top + 9, tz, 1.6f, ROOF);
    }
}

//************************************************************************
//
// * What the years do
//========================================================================
bool stands(const Grid &g, size_t i)
{
    return (g.block[i] != AIR && g.block[i] != WATER) || isFixture(g.plant[i]);
}

void empty(Grid &g, int bx, int j, int bz)
{
    if (!g.inside(bx, j, bz))
        return;
    g.put(bx, j, bz, AIR);
    g.plant[g.index(bx, j, bz)] = NO_PLANT;
}

// What a block has become after centuries of rain.
int aged(int block, unsigned int h)
{
    switch (block)
    {
    case STONE_BRICKS:
        return h % 8u < 5u ? MOSSY_BRICKS : (h % 8u == 5u ? MOSSY : STONE_BRICKS);
    case COBBLE:
        return h % 3u == 0u ? COBBLE : MOSSY;
    case CLAY_WHITE:
        return h % 9u < 4u ? CLAY_WHITE : (h % 9u < 6u ? MOSSY_BRICKS : STONE_BRICKS);
    case CLAY_RED:
    case CLAY_YELLOW:
    case CLAY_ORANGE:
        return h % 5u < 2u ? CLAY_BROWN : (h % 5u == 2u ? MOSSY : block);
    case IRON_BLOCK: // rust
    case DIAMOND_BLOCK:
    case GOLD_BLOCK:
        return h % 5u < 3u ? CLAY_BROWN : (h % 5u == 3u ? CLAY_ORANGE : CLAY_RED);
    case CLAY_GREY:
        return h % 3u == 0u ? MOSSY : CLAY_GREY;
    case PLANKS:
        return h % 3u == 0u ? PLANKS : SPRUCE_PLANKS;
    case PATH:
    case FARMLAND:
        return GRASS;
    case GRAVEL:
        return h % 3u == 0u ? GRAVEL : (h % 3u == 1u ? COARSE_DIRT : GRASS);
    case HAY:
        return AIR;
    default:
        return block;
    }
}

// What lies on the ground round a wall that fell.
int debris(unsigned int h)
{
    constexpr int kOf[6] = {MOSSY, COBBLE, MOSSY_BRICKS, STONE_BRICKS, MOSSY, DARK_OAK_LOG};
    return kOf[h % 6u];
}

// Whatever hangs in the air now falls: all that no longer stands on the ground,
// by way of its own neighbours.
void settle(Grid &g, const Grid &bare)
{
    std::vector<unsigned char> held(g.block.size(), 0);
    std::vector<int> next; // x, j, z
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int j = g.y0; j <= g.y1; ++j)
            for (int bz = g.z0; bz < g.z1; ++bz)
                if (const size_t i = g.index(bx, j, bz);
                    bare.block[i] != AIR && bare.block[i] != WATER && stands(g, i))
                {
                    held[i] = 1;
                    // (only its surface has to spread)
                    if (g.get(bx, j + 1, bz) != bare.get(bx, j + 1, bz) || j == bare.top(bx, bz))
                        next.insert(next.end(), {bx, j, bz});
                }
    while (!next.empty())
    {
        const int bz = next.back(), j = next[next.size() - 2], bx = next[next.size() - 3];
        next.resize(next.size() - 3);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dj = -1; dj <= 1; ++dj)
                for (int dz = -1; dz <= 1; ++dz)
                {
                    if (!g.inside(bx + dx, j + dj, bz + dz))
                        continue;
                    const size_t i = g.index(bx + dx, j + dj, bz + dz);
                    if (held[i] || !stands(g, i))
                        continue;
                    held[i] = 1;
                    next.insert(next.end(), {bx + dx, j + dj, bz + dz});
                }
    }
    for (size_t i = 0; i < held.size(); ++i)
        if (!held[i] && stands(g, i))
        {
            g.block[i] = AIR;
            g.plant[i] = NO_PLANT;
        }
    // (and the vines that hung from it)
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
            for (int j = g.y1; j >= g.y0; --j)
            {
                const size_t i = g.index(bx, j, bz);
                if (g.plant[i] != VINES)
                    continue;
                bool on = g.get(bx, j + 1, bz) != AIR ||
                          (j < g.y1 && g.plant[g.index(bx, j + 1, bz)] == VINES);
                for (const auto &way : kFacing)
                    on = on || g.get(bx + way[0], j, bz + way[1]) != AIR;
                if (!on)
                    g.plant[i] = NO_PLANT;
            }
}

// Is there a step or a post in a cell with nothing to hold it?
void sweepFixtures(Grid &g)
{
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
            for (int j = g.y0; j <= g.y1; ++j)
            {
                const size_t i = g.index(bx, j, bz);
                if (!isFixture(g.plant[i]))
                    continue;
                bool on = false;
                for (int k = 0; k < 6 && !on; ++k)
                {
                    const int ax = bx + (k < 4 ? kFacing[k][0] : 0),
                              az = bz + (k < 4 ? kFacing[k][1] : 0), aj = j + (k == 4) - (k == 5);
                    on = g.inside(ax, aj, az) && stands(g, g.index(ax, aj, az));
                }
                if (!on)
                    g.plant[i] = NO_PLANT;
            }
}

enum class Fate : unsigned char
{
    Falls, // as the rest
    Stays, // only its stone ages
    Kept,  // not a block of it changes
    Clear  // it falls, but nothing lies or grows in the way of who waits there
};

// Centuries on all that was built on the bare ground: walls broken off at an
// uneven height and what they carried gone with them, stone under moss, iron
// rusted, rubble, and green over all of it. `strength`: 0 to 1.
template <class FateOf>
void ruin(Grid &g, const Grid &bare, float strength, unsigned int seed, const FateOf &fateOf)
{
    const int salt = static_cast<int>(seed);
    std::vector<unsigned char> fell(g.columns(), 0), built(g.columns(), 0);
    std::vector<Fate> fates(g.columns(), Fate::Falls);
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const size_t c = g.column(bx, bz);
            const Fate fate = fates[c] = fateOf(bx, bz);
            const int ground = bare.top(bx, bz);
            int high = ground;
            for (int j = g.y0; j <= g.y1; ++j)
                if (const size_t i = g.index(bx, j, bz);
                    g.block[i] != bare.block[i] || isFixture(g.plant[i]))
                {
                    built[c] = 1;
                    if (stands(g, i) && !isGrowth(g.block[i]) && j > ground)
                        high = j;
                }
            if (!built[c] || fate == Fate::Kept)
                continue;
            // how much of its height is left: a few whole, most broken off
            const float fx = static_cast<float>(bx + salt), fz = static_cast<float>(bz - salt);
            const float mass = valueNoise(fx * 0.055f, fz * 0.055f, 1401u);
            const float edge = valueNoise(fx * 0.31f, fz * 0.31f, 1403u);
            float left = 1.0f;
            if (fate != Fate::Stays && high > ground + 2)
                left = 1.0f - strength * fmaxf(0.0f, 1.18f - 1.25f * mass - 0.35f * edge);
            const int cut = ground + 1 + static_cast<int>(left * static_cast<float>(high - ground));
            for (int j = g.y0; j <= g.y1; ++j)
            {
                const size_t i = g.index(bx, j, bz);
                if (g.block[i] == bare.block[i] && !isFixture(g.plant[i]))
                    continue;
                const unsigned int h = hash(bx * 31 + j, bz, 1405u + seed);
                if (j > cut && j > ground)
                {
                    fell[c] = static_cast<unsigned char>(
                        (std::min)(250, fell[c] + (stands(g, i) ? 1 : 0)));
                    empty(g, bx, j, bz);
                    continue;
                }
                const int b = g.block[i];
                const auto gone = [&](unsigned int percent) {
                    return static_cast<float>(h % 100u) < static_cast<float>(percent) * strength;
                };
                if (isFixture(g.plant[i]))
                {
                    const int p = g.plant[i];
                    if (p == LAMP || p == POT || p == TRAPDOOR || gone(p == FENCE ? 60u : 34u))
                        g.plant[i] = NO_PLANT;
                    continue;
                }
                if (b == DOOR ||
                    (b == WINDOW && hash(floorHalf(bx), floorHalf(bz), 1407u + seed) % 100u <
                                        static_cast<unsigned int>(80.0f * strength)))
                {
                    if (j > ground)
                        g.block[i] = AIR;
                    continue;
                }
                // (a floor of boards has holes)
                if (j > ground + 1 && (b == SPRUCE_PLANKS || b == PLANKS) && fate != Fate::Stays &&
                    valueNoise(fx * 0.22f, fz * 0.22f, 1409u + static_cast<unsigned int>(j + 200)) <
                        0.52f * strength)
                {
                    g.block[i] = AIR;
                    continue;
                }
                g.block[i] = static_cast<unsigned char>(aged(b, h >> 8));
            }
        }
    settle(g, bare);
    sweepFixtures(g);
    // rubble and green
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const size_t c = g.column(bx, bz);
            if (!built[c] || fates[c] == Fate::Kept)
                continue;
            const unsigned int h = hash(bx, bz, 1411u + seed);
            const int top = g.top(bx, bz);
            if (top < g.y0 || top >= g.y1 || g.get(bx, top, bz) == WATER ||
                g.block[g.index(bx, top + 1, bz)] != AIR ||
                isFixture(g.plant[g.index(bx, top + 1, bz)]))
                continue;
            const float patch = valueNoise(static_cast<float>(bx + salt) * 0.16f,
                                           static_cast<float>(bz) * 0.16f, 1413u);
            const bool low = top <= bare.top(bx, bz) + 3;
            if (fates[c] != Fate::Clear && low && fell[c] > 2 && h % 5u < 3u)
            {
                const int heap = 1 + (fell[c] > 9 && h % 7u < 3u) + (fell[c] > 16 && h % 11u < 3u);
                for (int k = 1; k <= heap; ++k)
                    g.put(bx, top + k, bz, debris((h >> (3 * k)) ^ 5u));
                continue;
            }
            if (patch > 0.42f && g.get(bx, top, bz) != IRON_BLOCK)
            {
                g.put(bx, top, bz, h % 4u == 0u ? MOSSY : GRASS);
                if (h % 4u != 0u && fates[c] != Fate::Clear)
                    g.plant[g.index(bx, top + 1, bz)] = static_cast<unsigned char>(
                        h % 13u == 0u
                            ? OXEYE
                            : (h % 13u == 1u ? CORNFLOWER : (h % 3u == 0u ? FERN : TALL_GRASS)));
                if (!low && h % 6u == 0u)
                    g.put(bx, top + 1, bz, LEAVES_OAK);
            }
        }
    // vines down the walls
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            if (valueNoise(static_cast<float>(bx - salt) * 0.13f, static_cast<float>(bz) * 0.13f,
                           1415u) < 0.46f)
                continue;
            for (int k = 0; k < 4; ++k)
            {
                const int ax = bx + kFacing[k][0], az = bz + kFacing[k][1];
                if (!g.insideColumn(ax, az) || !built[g.column(ax, az)] ||
                    fates[g.column(ax, az)] == Fate::Kept)
                    continue;
                const int ground = g.top(bx, bz), high = g.top(ax, az);
                const int from = high - static_cast<int>(hash(bx, bz, 1417u) % 4u);
                const int to =
                    (std::max)(ground + 1, from - 3 - static_cast<int>(hash(bx, bz, 1419u) % 9u));
                for (int j = from; j >= to; --j)
                {
                    const size_t i = g.index(bx, j, bz);
                    if (g.block[i] == AIR && g.plant[i] == NO_PLANT && g.get(ax, j, az) != AIR)
                        g.plant[i] = VINES;
                }
                break;
            }
        }
}

template <class FateOf>
void ruin(Grid &g, const Grid &bare, float strength, int which, const FateOf &fateOf)
{
    ruin(g, bare, strength, static_cast<unsigned int>(which) * 37u, fateOf);
}

// A tree that has had centuries: its trunk three blocks thick, its roots over
// whatever was in their way, its boughs through the roof. It leaves alone what
// is there already.
void ancientTree(Grid &g, int x, int z, int floor, int region, float size, unsigned int seed)
{
    const int leaves = region == RIDGE || region == PEAK ? LEAVES_SPRUCE
                       : region == CANYON                ? LEAVES_AUTUMN
                       : region == TEA                   ? LEAVES_CHERRY
                                                         : LEAVES_OAK;
    const int log = leaves == LEAVES_SPRUCE   ? SPRUCE_LOG
                    : leaves == LEAVES_CHERRY ? DARK_OAK_LOG
                                              : OAK_LOG;
    const auto wood = [&](int bx, int j, int bz) {
        const int was = g.get(bx, j, bz);
        if (g.inside(bx, j, bz) && (was == AIR || was == WINDOW || isLeafBlock(was)))
        {
            g.put(bx, j, bz, log);
            g.plant[g.index(bx, j, bz)] = NO_PLANT;
        }
    };
    const int tall = static_cast<int>(size * (leaves == LEAVES_SPRUCE ? 20.0f : 13.0f)) +
                     static_cast<int>(seed % 3u);
    if (leaves == LEAVES_SPRUCE)
    {
        std::vector<Placed> tree;
        megaSpruce(tree, x, floor, z, tall);
        for (const Placed &p : tree)
            if (g.inside(p.bx, p.j, p.bz) && g.get(p.bx, p.j, p.bz) == AIR)
                g.put(p.bx, p.j, p.bz, p.block);
    }
    else
        for (int k = -1; k < tall; ++k)
        {
            const float wide = size * (k < 2 ? 2.1f : 1.5f);
            const int lean = k * static_cast<int>(seed % 3u) / 9;
            for (int dx = -2; dx <= 2; ++dx)
                for (int dz = -2; dz <= 2; ++dz)
                    if (within(dx, dz, wide))
                        wood(x + dx + lean, floor + k, z + dz);
        }
    for (int i = 0; i < 7; ++i) // roots, over steps and into the ground
    {
        const float a = 0.9f * static_cast<float>(i) + static_cast<float>(seed % 7u);
        for (float out = 1.5f; out < 6.5f * size; out += 0.5f)
        {
            const int bx = x + static_cast<int>(lroundf(out * cosf(a + 0.05f * out)));
            const int bz = z + static_cast<int>(lroundf(out * sinf(a + 0.05f * out)));
            if (!g.insideColumn(bx, bz))
                break;
            int j = floor + 1;
            while (j > floor - 6 && g.get(bx, j, bz) == AIR)
                --j;
            wood(bx, j + 1, bz);
            if (out < 2.6f)
                wood(bx, j + 2, bz);
        }
    }
    if (leaves == LEAVES_SPRUCE)
        return;
    const auto cloud = [&](float cx, float cy, float cz, float radius) {
        const int reach = static_cast<int>(radius) + 1;
        const int mx = static_cast<int>(lroundf(cx)), mj = static_cast<int>(lroundf(cy)),
                  mz = static_cast<int>(lroundf(cz));
        for (int dx = -reach; dx <= reach; ++dx)
            for (int dy = -reach; dy <= reach; ++dy)
                for (int dz = -reach; dz <= reach; ++dz)
                {
                    const float d = sqrtf(static_cast<float>(dx * dx + dz * dz) +
                                          2.4f * static_cast<float>(dy * dy)) +
                                    1.8f * (lattice(mx + dx * 5 + dy, mz + dz * 7, 1421u) - 0.5f);
                    if (d <= radius && d > radius - 3.0f && g.inside(mx + dx, mj + dy, mz + dz) &&
                        g.get(mx + dx, mj + dy, mz + dz) == AIR)
                        g.put(mx + dx, mj + dy, mz + dz, leaves);
                    // (and what hangs from it)
                    else if (dy < 0 && d > radius && d < radius + 1.2f &&
                             hash(mx + dx, mz + dz, 1423u) % 5u == 0u &&
                             g.get(mx + dx, mj + dy + 1, mz + dz) == leaves)
                        for (int k = 0; k < 4; ++k)
                            if (g.inside(mx + dx, mj + dy - k, mz + dz) &&
                                g.get(mx + dx, mj + dy - k, mz + dz) == AIR)
                                g.plant[g.index(mx + dx, mj + dy - k, mz + dz)] = VINES;
                }
    };
    const float fx = static_cast<float>(x), fz = static_cast<float>(z);
    const int boughs = leaves == LEAVES_AUTUMN ? 4 : 6;
    for (int i = 0; i < boughs; ++i)
    {
        const float a = 2.39996f * static_cast<float>(i) + static_cast<float>(seed % 11u);
        const float length = size * (7.0f - 0.55f * static_cast<float>(i));
        const float y0 = static_cast<float>(floor) +
                         static_cast<float>(tall) * (0.55f + 0.08f * static_cast<float>(i));
        for (float out = 1.0f; out <= length; out += 0.5f)
            for (int k = 0; k < (out < length * 0.5f ? 2 : 1); ++k)
                wood(static_cast<int>(lroundf(fx + out * cosf(a))),
                     static_cast<int>(lroundf(y0 + 0.4f * out)) + k,
                     static_cast<int>(lroundf(fz + out * sinf(a))));
        cloud(fx + length * cosf(a), y0 + 0.4f * length + 1.0f, fz + length * sinf(a),
              size * (leaves == LEAVES_AUTUMN ? 2.9f : 4.4f));
    }
    cloud(fx, static_cast<float>(floor + tall) + 1.0f, fz,
          size * (leaves == LEAVES_AUTUMN ? 3.2f : 5.2f));
}

//************************************************************************
//
// * The grand stations
//========================================================================
// The outline of all of them is one: under a round roof of iron and glass the
// main line between two islands, a siding or two beyond each and a platform
// along the wall; on the town's side the hall with its clock tower. The stone
// and the colours are each region's own.
struct Grand
{
    int wall, trim, tiles, flag, other;
    int storeys, tower; // of the hall; layers of its tower over the platforms
};
const Grand &grandOf(int region)
{
    static const Grand kOf[REGIONS] = {
        {CLAY_WHITE, STONE_BRICKS, CLAY_RED, CLAY_RED, CLAY_YELLOW, 3, 32},
        {STONE_BRICKS, CLAY_WHITE, DIAMOND_BLOCK, CLAY_WHITE, DIAMOND_BLOCK, 3, 27},
        {CLAY_WHITE, DARK_OAK_LOG, CLAY_GREY, CLAY_RED, CLAY_WHITE, 3, 27},
        {CLAY_RED, STONE_BRICKS, CLAY_BROWN, CLAY_ORANGE, CLAY_YELLOW, 3, 28},
        {PLANKS, DARK_OAK_LOG, CLAY_RED, CLAY_YELLOW, CLAY_RED, 2, 24},
        {CLAY_WHITE, STONE_BRICKS, CLAY_RED, CLAY_RED, CLAY_YELLOW, 2, 24},
        {COBBLE, STONE_BRICKS, CLAY_BROWN, CLAY_WHITE, CLAY_RED, 2, 24}};
    return kOf[region];
}

constexpr float kShed = 57.6f;      // half its roof's length
constexpr int kWallTall = 8;        // layers of its walls
constexpr int kSpan = 6;            // from one rib to the next, in blocks
constexpr int kHallHalf = 16;       // of the hall along the line, in blocks
constexpr int kHallDeep = 8;        // and across it
constexpr float kWaits = 9.0f;      // no pile or tree so near the platforms' middle ...
constexpr float kWaitsWide = 15.0f; // ... nor on the island there: people wait

struct Yard
{
    Grid &g;
    int number;
    const RealmRails::Station &station;
    const Grand &look;
    int top;                            // of the platforms
    std::vector<RealmRails::Beside> at; // of each column; `known`: by the line at all
    std::vector<unsigned char> known;

    Yard(Grid &grid, int which)
        : g(grid), number(which), station(RealmRails::stations()[static_cast<size_t>(which)]),
          look(grandOf(station.region)), top(0), at(grid.columns()), known(grid.columns(), 0)
    {
        top = deckAt(RealmRails::at(RealmRails::lines()[static_cast<size_t>(station.line)],
                                    station.point)
                         .y) +
              1;
        for (int bx = g.x0; bx < g.x1; ++bx)
            for (int bz = g.z0; bz < g.z1; ++bz)
                known[g.column(bx, bz)] = RealmRails::besideStation(
                    number, centerOf(bx), centerOf(bz), at[g.column(bx, bz)]);
    }
    float wall(float side) const
    {
        return RealmRails::halfWidth(station, side);
    }
    // The roof's layer over the platforms there.
    float roof(float side) const
    {
        const float t = side / wall(side);
        const float rise = 0.26f * (wall(1.0f) + wall(-1.0f)) / kBlock; // (the same on both sides)
        return static_cast<float>(kWallTall) + rise * sqrtf(fmaxf(0.0f, 1.0f - t * t));
    }
    bool hall(const RealmRails::Beside &b) const
    {
        return fabsf(b.along) <= RealmRails::halfLength(station) &&
               fabsf(b.side) <= wall(b.side) + 1.25f;
    }
    // The siding that lies there, its middle so far to the side (else null).
    const RealmRails::Siding *track(const RealmRails::Beside &b, float &off) const
    {
        for (const RealmRails::Siding &s : RealmRails::sidings())
            if (float side = 0.0f; s.station == number && RealmRails::sidingAt(s, b.along, side) &&
                                   fabsf(b.side - side) < 5.1f)
            {
                off = b.side - side;
                return &s;
            }
        return nullptr;
    }
    template <class Each> void columns(const Each &each)
    {
        for (int bx = g.x0; bx < g.x1; ++bx)
            for (int bz = g.z0; bz < g.z1; ++bz)
                if (const size_t c = g.column(bx, bz); known[c])
                    each(bx, bz, at[c]);
    }
    // A column by its place beside the line.
    void place(float along, float side, int &bx, int &bz) const
    {
        const RealmRails::Point p = RealmRails::placeBeside(number, along, side);
        bx = blockOf(p.x);
        bz = blockOf(p.z);
    }
    // The way (kFacing) along the line, and to its right.
    int ahead() const
    {
        const RealmRails::Point a = RealmRails::placeBeside(number, -5.0f, 0.0f),
                                b = RealmRails::placeBeside(number, 5.0f, 0.0f);
        return station.alongX ? (b.x > a.x ? 0 : 2) : (b.z > a.z ? 1 : 3);
    }
    int right() const
    {
        return (ahead() + 1) % 4;
    }
};

int blocksAlong(float along)
{
    return static_cast<int>(floorf(along / kBlock));
}
int modulo(int a, int b)
{
    return (a % b + b) % b;
}

// Its tracks, and the platforms between them.
void yardFloor(Yard &yard)
{
    Grid &g = yard.g;
    const int top = yard.top;
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        const float m = fabsf(b.side);
        if (m < 6.1f)
            return;
        float off = 0.0f;
        const RealmRails::Siding *track = yard.track(b, off);
        const int i = blocksAlong(b.along), ground = g.top(bx, bz);
        const bool hall = yard.hall(b);
        if (track)
        {
            // rails of a block each on dark sleepers, on a bank or, where the
            // ground is far below, on posts
            const int deck = hall ? (std::min)(top - 1, deckAt(b.y)) : deckAt(b.y);
            for (int j = deck + 1; j <= deck + 6; ++j)
                empty(g, bx, j, bz);
            const float d = fabsf(off);
            g.put(bx, deck, bz,
                  d < 1.25f   ? (modulo(i, 2) == 0 ? DARK_OAK_LOG : GRAVEL)
                  : d < 3.75f ? IRON_BLOCK
                              : (hall ? STONE_BRICKS : GRAVEL));
            const bool pier = modulo(i, 6) < 2;
            const bool high = deck - ground > 6;
            for (int j = deck - 1;
                 j >= g.y0 && (g.get(bx, j, bz) == AIR || g.get(bx, j, bz) == WATER); --j)
                if (!high || hall || pier || j >= deck - 1 - (modulo(i, 6) % 4 == 2 ? 1 : 0))
                    g.put(bx, j, bz, STONE_BRICKS);
            // buffers where a stub ends
            if (!track->loop && fabsf(b.along) > track->half - 2.6f && d < 3.75f)
                for (int k = 1; k <= 2; ++k)
                    g.put(bx, deck + k, bz, k == 1 ? DARK_OAK_LOG : CLAY_RED);
            return;
        }
        if (!hall)
            return;
        for (int j = top + 1; j <= top + 22; ++j)
            empty(g, bx, j, bz);
        const bool edge = m < 8.4f || [&] {
            float near = 0.0f;
            RealmRails::Beside next = b;
            for (int s = -1; s <= 1; s += 2)
            {
                next.side = b.side + 2.5f * static_cast<float>(s);
                if (yard.track(next, near))
                    return true;
            }
            return false;
        }();
        const bool tile = (modulo(bx, 4) < 2) == (modulo(bz, 4) < 2);
        for (int j = top;
             j >= g.y0 && (j >= top - 1 || g.get(bx, j, bz) == AIR || g.get(bx, j, bz) == WATER);
             --j)
            g.put(bx, j, bz,
                  j < top ? STONE_BRICKS : (edge ? CLAY_WHITE : (tile ? STONE_BRICKS : CLAY_GREY)));
    });
}

// The walls, and between their piers the round roof: ribs of iron with glass
// between, a screen of glass over the trains at each end.
void yardShed(Yard &yard)
{
    Grid &g = yard.g;
    const int top = yard.top;
    const Grand &look = yard.look;
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        const float m = fabsf(b.side), wide = yard.wall(b.side), a = fabsf(b.along);
        if (a > kShed || m > wide + 1.25f)
            return;
        const int i = blocksAlong(b.along), over = modulo(i, kSpan);
        const bool rib = over == 0;
        const int high = top + 1 + static_cast<int>(yard.roof(b.side));
        const int low = top + 1 + static_cast<int>(yard.roof(copysignf(m + 2.5f, b.side)));
        if (m > wide - 1.25f)
        {
            const bool toTown = b.side * static_cast<float>(yard.station.town) > 0.0f;
            const bool open = over >= 2 && over <= 4 && (toTown ? a < 42.0f : modulo(i, 18) < 6);
            for (int k = 1; k <= kWallTall; ++k)
                g.put(bx, top + k, bz,
                      rib                                ? look.trim
                      : k == kWallTall                   ? look.trim
                      : open && k <= 4                   ? AIR
                      : k >= 2 && over != 1 && over != 5 ? WINDOW
                                                         : look.wall);
            for (int j = top + kWallTall + 1; j <= high; ++j)
                g.put(bx, j, bz, rib ? IRON_BLOCK : WINDOW);
            return;
        }
        const bool purlin = m < 1.3f || fabsf(m - 0.55f * wide) < 1.25f;
        for (int j = (std::min)(low + 1, high); j <= high; ++j)
            g.put(bx, j, bz, rib || purlin ? IRON_BLOCK : WINDOW);
        if (m < 6.2f) // the lantern along its ridge
            g.put(bx, high + 1, bz, m > 3.8f || rib ? IRON_BLOCK : WINDOW);
        if (a > kShed - 2.5f)
        {
            const int s = blocksAlong(b.side);
            for (int j = top + 10; j < high; ++j)
                g.put(bx, j, bz,
                      j == top + 10 || modulo(s, 5) == 0 || j == top + 15 ? IRON_BLOCK : WINDOW);
            // a clock in the middle of it
            for (int j = top + 11; j <= top + 17; ++j)
            {
                const int up = j - (top + 14);
                if (s * s + up * up > 11)
                    continue;
                g.put(bx, j, bz,
                      s * s + up * up > 6                          ? GOLD_BLOCK
                      : (s == 0 && up >= 0) || (up == 0 && s >= 0) ? DARK_OAK_LOG
                                                                   : CLAY_WHITE);
            }
        }
        else if (rib && (fabsf(m - 11.0f) < 1.25f || fabsf(m - 26.0f) < 1.25f))
            putLamp(g, bx, (std::min)(low, high - 1), bz);
    });
}

// What makes it a place full of people: posts of light, benches, flower
// boxes, stalls, luggage, bunting from wall to wall, the board of departures
// and a bridge over all of the tracks.
void yardLife(Yard &yard)
{
    Grid &g = yard.g;
    const int top = yard.top;
    const Grand &look = yard.look;
    const auto free = [&](int bx, int j, int bz) {
        return g.get(bx, j, bz) == AIR && !isFixture(g.plant[g.index(bx, j, bz)]);
    };
    const int ahead = yard.ahead();
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        if (!yard.hall(b))
            return;
        const float m = fabsf(b.side), wide = yard.wall(b.side);
        const int i = blocksAlong(b.along);
        float off = 0.0f;
        const bool track = yard.track(b, off) != nullptr;
        const bool island = m > 6.1f && !track, middle = fabsf(m - 11.6f) < 1.25f;
        const bool outer = fabsf(m - (wide - 5.0f)) < 1.25f;
        // the bridge, its floor clear of any funnel
        if (i >= 15 && i <= 17 && m <= wide)
        {
            const int floor = top + 8;
            g.put(bx, floor, bz, i == 16 ? SPRUCE_PLANKS : look.trim);
            if (i != 16)
                putFence(g, bx, floor + 1, bz);
            if (i != 16 && modulo(blocksAlong(b.side), 6) == 0)
                putLamp(g, bx, floor + 2, bz);
            if (island && (middle || outer) && i != 16)
                fill(g, bx, bx, top + 1, floor - 1, bz, bz, look.trim);
            return;
        }
        if (island && i > 17 && i < 25 && fabsf(m - 11.0f) < 2.5f) // and its stairs
        {
            const int step = top + 8 - (i - 17);
            for (int j = top + 1; j < step; ++j)
                if (i < 19)
                    g.put(bx, j, bz, look.trim);
            g.put(bx, step, bz, look.trim);
            putStairs(g, bx, step + 1, bz, (ahead + 2) % 4, STONE_BRICKS);
            return;
        }
        // the board
        if (i == -18 && m < 13.0f)
        {
            const int k0 = top + 7;
            for (int k = 0; k < 5; ++k)
            {
                const unsigned int h = hash(blocksAlong(b.side), k, 1431u);
                g.put(bx, k0 + k, bz,
                      k == 0 || k == 4 || m > 10.5f ? look.trim
                      : k == 3                      ? (h % 2u == 0u ? CLAY_YELLOW : BASALT)
                                                    : (h % 5u < 2u ? CLAY_WHITE : BASALT));
            }
            if (m > 10.5f)
                fill(g, bx, bx, top + 1, k0 - 1, bz, bz, look.trim);
            return;
        }
        // bunting, and banners between it
        if (fabsf(b.along) < kShed - 3.0f && modulo(i, 12) == 6)
        {
            const float t = fmodf(m, 15.0f) / 15.0f;
            const int j = top + kWallTall + 3 - static_cast<int>(lroundf(8.0f * t * (1.0f - t)));
            if (free(bx, j, bz))
            {
                const int s = modulo(blocksAlong(b.side), 4);
                if (s % 2 == 0)
                    g.put(bx, j, bz, s == 0 ? look.flag : look.other);
                else
                    putFence(g, bx, j, bz);
            }
        }
        if (fabsf(b.along) < kShed - 3.0f && modulo(i, kSpan) == 0 &&
            fabsf(m - 0.72f * wide) < 1.25f)
        {
            const int from = top + 1 + static_cast<int>(yard.roof(b.side)) - 2;
            for (int k = 0; k < 5; ++k)
                if (from - k > top + 7 && free(bx, from - k, bz))
                    g.put(bx, from - k, bz, k % 2 == 0 ? look.flag : look.other);
        }
        if (!island || !free(bx, top + 1, bz))
            return;
        const int spot = modulo(i, 12);
        if (middle && spot == 0)
        {
            g.put(bx, top + 1, bz, look.trim);
            putFence(g, bx, top + 2, bz);
            putFence(g, bx, top + 3, bz);
            putLamp(g, bx, top + 4, bz);
        }
        else if (middle && (spot == 5 || spot == 6 || spot == 7) && abs(i) > 4)
            putStairs(g, bx, top + 1, bz, b.side > 0.0f ? yard.right() : (yard.right() + 2) % 4,
                      SPRUCE_PLANKS);
        else if (outer && m > 18.0f)
        {
            // along the wall: stalls, trunks and sacks, boxes of flowers
            const int c = modulo(i, 24);
            if (c >= 8 && c <= 11)
            {
                if (c == 8 || c == 11)
                    fill(g, bx, bx, top + 1, top + 2, bz, bz, DARK_OAK_LOG);
                else
                    g.put(bx, top + 1, bz, PLANKS);
                g.put(bx, top + 3, bz, c % 2 == 0 ? look.flag : CLAY_WHITE);
            }
            else if (c >= 14 && c <= 17 && hash(i, 1, 1433u) % 4u != 0u)
                fill(g, bx, bx, top + 1, top + 1 + static_cast<int>(hash(i, 2, 1433u) % 2u), bz, bz,
                     c % 3 == 0 ? HAY : (c % 3 == 1 ? SPRUCE_PLANKS : PLANKS));
            else if (c == 2 || c == 3)
            {
                g.put(bx, top + 1, bz, GRASS);
                g.plant[g.index(bx, top + 2, bz)] =
                    static_cast<unsigned char>(c == 2 ? TULIP : POPPY);
            }
        }
        else if (m > 18.0f && fabsf(m - (wide - 2.5f)) < 1.25f && modulo(i, 24) >= 8 &&
                 modulo(i, 24) <= 11)
            g.put(bx, top + 3, bz, modulo(i, 2) == 0 ? look.flag : CLAY_WHITE);
    });
}

// A clock on a wall: five blocks across, in front of it.
void clockFace(Grid &g, int x, int j, int z, int way, bool broken, unsigned int seed)
{
    const int ax = abs(kFacing[way][1]), az = abs(kFacing[way][0]);
    for (int a = -2; a <= 2; ++a)
        for (int k = -2; k <= 2; ++k)
        {
            if (abs(a) == 2 && abs(k) == 2)
                continue;
            const bool rim = abs(a) == 2 || abs(k) == 2;
            const bool hand = (a == 0 && k >= 0) || (k == 0 && a >= 0);
            const unsigned int h = hash(a + 7 * k, static_cast<int>(seed) + way, 1437u);
            // (a piece out of its corner, and one of its hands)
            if (broken && (a + k > 2 - static_cast<int>(seed % 2u) || h % 4u == 0u))
            {
                empty(g, x + ax * a, j + k, z + az * a);
                continue;
            }
            g.put(x + ax * a, j + k, z + az * a,
                  rim    ? (broken ? CLAY_BROWN : GOLD_BLOCK)
                  : hand ? DARK_OAK_LOG
                         : CLAY_WHITE);
        }
}

struct Tower
{
    int x = 0, z = 0, floor = 0, tall = 0;
};

// The clock tower at one end of the hall: square, a clock each way, an open
// room with a lantern over them and a pointed roof.
void stationTower(Yard &yard, const Tower &t)
{
    Grid &g = yard.g;
    const Grand &look = yard.look;
    footing(g, t.x - 3, t.x + 3, t.z - 3, t.z + 3, t.floor);
    for (int k = 0; k < t.tall; ++k)
        for (int dx = -3; dx <= 3; ++dx)
            for (int dz = -3; dz <= 3; ++dz)
            {
                const int ax = abs(dx), az = abs(dz);
                const bool corner = ax == 3 && az == 3, wall = ax == 3 || az == 3;
                const int off = ax == 3 ? az : ax;
                const bool belfry = k >= t.tall - 5 && k < t.tall - 1;
                int b = AIR;
                if (corner)
                    b = look.trim;
                else if (wall)
                    b = belfry                                     ? (off == 2 ? look.trim : AIR)
                        : k % 7 == 6 || k == t.tall - 1            ? look.trim
                        : off == 0 && k % 7 > 1 && k < t.tall - 13 ? WINDOW
                                                                   : look.wall;
                else if (k == t.tall - 6 || k % 7 == 6)
                    b = SPRUCE_PLANKS;
                g.put(t.x + dx, t.floor + k, t.z + dz, b);
            }
    for (int way = 0; way < 4; ++way)
        clockFace(g, t.x + kFacing[way][0] * 4, t.floor + t.tall - 9, t.z + kFacing[way][1] * 4,
                  way, false, 0u);
    putLamp(g, t.x, t.floor + t.tall - 5, t.z);
    const int eaves = t.floor + t.tall;
    fill(g, t.x - 4, t.x + 4, eaves, eaves, t.z - 4, t.z + 4, look.trim);
    for (int k = 0; k < 9; ++k)
    {
        const int half = 3 - k / 3;
        fill(g, t.x - half, t.x + half, eaves + 1 + k, eaves + 1 + k, t.z - half, t.z + half,
             k % 3 == 2 && half > 1 ? look.trim : look.tiles);
    }
    fill(g, t.x, t.x, eaves + 10, eaves + 11, t.z, t.z, GOLD_BLOCK);
}

// The hall towards the town: a high gate in its middle under a round window,
// tall windows between piers on both sides of it, a steep roof with a rail
// along its flat top. Everything else about it is inside: the counters where
// tickets were sold, lamps, a floor of tiles.
void stationHall(Yard &yard, const Tower &tower)
{
    Grid &g = yard.g;
    const Grand &look = yard.look;
    const int out = yard.station.town > 0 ? yard.right() : (yard.right() + 2) % 4;
    const float town = static_cast<float>(yard.station.town);
    int mx, mz;
    yard.place(0.0f, town * (yard.wall(town) + 1.25f + 1.25f * static_cast<float>(kHallDeep)), mx,
               mz);
    const int floor = yard.top + 1, tall = 5 * yard.look.storeys;
    const int ox = kFacing[out][0], oz = kFacing[out][1], lx = abs(oz), lz = abs(ox);
    const int half = kHallDeep / 2;
    // (l: along its front; d: out of it, from a few blocks inside the shed's
    // wall, which may run aslant)
    for (int l = -kHallHalf; l <= kHallHalf; ++l)
        for (int d = -half - 6; d <= half + 1; ++d)
        {
            const int bx = mx + lx * l + ox * d, bz = mz + lz * l + oz * d;
            if (!g.insideColumn(bx, bz) || !yard.known[g.column(bx, bz)])
                continue;
            const RealmRails::Beside &b = yard.at[g.column(bx, bz)];
            if (town * b.side < yard.wall(town) + 1.25f)
                continue;
            const int al = abs(l);
            const bool gate = al <= 5; // the middle stands out a block, and higher
            if (d > half && !gate)
                continue;
            const int face = gate ? half + 1 : half;
            const bool front = d == face, end = al == kHallHalf;
            // (over the shed's roof there is a wall towards the trains too)
            const int inside = static_cast<int>((town * b.side - yard.wall(town) - 1.25f) / kBlock);
            const bool back = inside == 0;
            const bool pier = al % 4 == 1 || end;
            const int high = tall + (gate ? 4 : 0);
            for (int j = floor - 1; j >= g.y0 && (j == floor - 1 || g.get(bx, j, bz) == AIR ||
                                                  g.get(bx, j, bz) == WATER);
                 --j)
                g.put(bx, j, bz,
                      j == floor - 1 ? ((l + d) % 2 == 0 ? STONE_BRICKS : CLAY_WHITE)
                                     : STONE_BRICKS);
            for (int k = 0; k <= high; ++k)
            {
                const int k5 = k % 5;
                int w = AIR;
                if (front || end)
                {
                    w = pier || k5 == 4 || k == 0 ? look.trim : (k5 > 0 ? WINDOW : look.wall);
                    if (!pier && al % 4 != 3 && k5 != 4 && !(al % 4 == 0 && k5 > 0))
                        w = k5 == 3 ? look.wall : w; // (its windows narrow at the top)
                    if (gate && front)
                    {
                        const int up = k - 11;
                        w = al == 5 || k == high || k == 8 ? look.trim : look.wall;
                        if (al <= 3 && k < 7 - (al == 3 ? 1 : 0))
                            w = AIR; // the gate
                        else if (al * al + up * up <= 10)
                            w = al * al + up * up > 5 || al == 0 || up == 0 ? look.trim : WINDOW;
                    }
                }
                else if (k > kWallTall && (back || (gate && al == 5)))
                    w = k5 == 4 || pier                 ? look.trim
                        : back && k5 > 1 && al % 4 == 3 ? WINDOW
                                                        : look.wall;
                else if (k5 == 4 && k > 5 && !gate)
                    w = SPRUCE_PLANKS; // (the ground floor is two storeys high)
                g.put(bx, floor + k, bz, w);
                g.plant[g.index(bx, floor + k, bz)] = NO_PLANT;
            }
            // its roof
            const int in = (std::min)((std::min)((gate ? 5 : kHallHalf) - al, face - d), inside);
            for (int k = 0; k <= 4; ++k)
                if (const int j = floor + high + 1 + k; in >= k / 2)
                    g.put(bx, j, bz, k == 0 ? look.trim : look.tiles);
            if (in == 2 && l % 2 == 0)
                g.put(bx, floor + high + 6, bz, look.trim);
            else if (in == 2)
                putFence(g, bx, floor + high + 6, bz);
            // inside
            if (!front && !end && al % 6 == 2 && d == 0)
                putLamp(g, bx, floor + 8, bz);
            if (d == -1 && al >= 7 && al <= 13)
                fill(g, bx, bx, floor, floor + (al % 3 == 1 ? 2 : 0), bz, bz,
                     al % 3 == 1 ? DARK_OAK_LOG : PLANKS);
        }
    // chimneys at its ends, and flags over the gate
    for (int side = -1; side <= 1; side += 2)
    {
        const int l = side * (kHallHalf - 3);
        fill(g, mx + lx * l, mx + lx * l, floor + tall, floor + tall + 9, mz + lz * l, mz + lz * l,
             look.trim);
        const int fx = mx + lx * side * 4 + ox * (half + 1),
                  fz = mz + lz * side * 4 + oz * (half + 1);
        for (int k = 0; k < 6; ++k)
            putFence(g, fx, floor + tall + 9 + k, fz);
        for (int k = 0; k < 6; ++k)
            g.put(fx + lx * (1 + k / 2) * side, floor + tall + 13 + k % 2,
                  fz + lz * (1 + k / 2) * side, k / 2 % 2 == 0 ? look.flag : look.other);
    }
    stationTower(yard, tower);
    // before it a square, with lamps, and trees in boxes
    for (int l = -kHallHalf - 8; l <= kHallHalf + 8; ++l)
        for (int d = half + 1; d <= half + 9; ++d)
        {
            const int bx = mx + lx * l + ox * d, bz = mz + lz * l + oz * d;
            if (!g.insideColumn(bx, bz))
                continue;
            const int ground = g.top(bx, bz), on = g.get(bx, ground, bz);
            if (on == WATER || ground < 0 || abs(ground - yard.top) > 3 || on == look.trim ||
                on == look.wall || !yard.known[g.column(bx, bz)] ||
                railsAway(centerOf(bx), centerOf(bz)) < 20.0f)
                continue;
            g.put(bx, ground, bz, (l + 40) % 8 == 0 || d % 8 == 1 ? CLAY_WHITE : STONE_BRICKS);
            if (d == half + 5 && (l + 40) % 8 == 4)
                buildLampPost(g, bx, bz, ground + 1);
            else if (d == half + 5 && (l + 40) % 8 == 0 && abs(l) > 5)
            {
                std::vector<Placed> tree;
                g.put(bx, ground + 1, bz, GRASS);
                roundTree(tree, bx, ground + 2, bz, OAK_LOG,
                          yard.station.region == TEA ? LEAVES_CHERRY : LEAVES_OAK, 3, false);
                for (const Placed &p : tree)
                    if (g.inside(p.bx, p.j, p.bz) && g.get(p.bx, p.j, p.bz) == AIR)
                        g.put(p.bx, p.j, p.bz, p.block);
            }
        }
    // steps from the gate down to it
    for (int l = -3; l <= 3; ++l)
        for (int d = half + 2; d <= half + 5; ++d)
        {
            const int bx = mx + lx * l + ox * d, bz = mz + lz * l + oz * d,
                      j = floor - (d - half - 1);
            if (g.insideColumn(bx, bz) && g.top(bx, bz) < j && j > yard.top - 4)
            {
                putStairs(g, bx, j, bz, (out + 2) % 4, STONE_BRICKS);
                for (int k = j - 1; k >= g.y0 && g.get(bx, k, bz) == AIR; --k)
                    g.put(bx, k, bz, STONE_BRICKS);
            }
        }
}

// The trains that stand on the sidings: `from` along it, an engine and
// carriages or trucks of eight blocks each. `wrecked`: what is left of them,
// off the rails and half in the ground.
enum class Load
{
    People,
    Goods
};
void parked(Yard &yard, const RealmRails::Siding &siding, float from, int cars, Load load,
            bool wrecked)
{
    Grid &g = yard.g;
    const Grand &look = yard.look;
    const int first = blocksAlong(from);
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        float middle = 0.0f;
        if (!RealmRails::sidingAt(siding, b.along, middle))
            return;
        const int i = blocksAlong(b.along) - first;
        if (i < 0 || i >= cars * 9)
            return;
        const int car = i / 9, r = i % 9;
        const unsigned int seed = hash(car, static_cast<int>(siding.side) + yard.number * 9, 1441u);
        float d = b.side - middle;
        const int bed = (std::min)(yard.top - 1, deckAt(b.y));
        const int down = wrecked ? 1 : 0;
        if (wrecked)
        {
            if (seed % 5u == 4u)
                return; // (rusted away)
            d += (static_cast<float>(seed % 7u) - 3.0f) * 0.24f * (static_cast<float>(r) - 3.5f);
        }
        const float lean = wrecked ? (static_cast<float>((seed >> 4) % 5u) - 2.0f) * 0.5f : 0.0f;
        for (int k = 1; k <= 7; ++k)
        {
            const int lane =
                static_cast<int>(floorf((d + lean * static_cast<float>(k)) / kBlock + 0.5f));
            const int al = abs(lane);
            if (al > 1)
                continue;
            int w = AIR;
            if (r == 8)
                w = k == 1 && al == 0 ? IRON_BLOCK : AIR;
            else if (car == 0)
            {
                // the engine: wheels, a long boiler with its bands, a dome and
                // a funnel, and the cab behind
                if (k == 1)
                    w = al == 1 ? (r % 2 == 1 ? CLAY_RED : BASALT) : BASALT;
                else if (r >= 6)
                    w = k == 6 ? CLAY_RED
                               : (k == 7 ? AIR : (k == 4 && al == 1 ? WINDOW : CLAY_GREY));
                else if (k <= 3 || (k == 4 && al == 0))
                    w = r == 0 && al == 0 && k == 3 ? GOLD_BLOCK : r % 3 == 2 ? IRON_BLOCK : BASALT;
                else if (al == 0 && r == 1)
                    w = BASALT;
                else if (al == 0 && r == 3 && k == 5)
                    w = GOLD_BLOCK;
            }
            else if (load == Load::People)
            {
                const int body = car % 2 == 0 ? look.flag : CLAY_RED;
                if (k == 1)
                    w = r % 5 == 1 || r % 5 == 2 ? IRON_BLOCK : BASALT;
                else if (k == 2)
                    w = body;
                else if (k == 3)
                    w = al == 0 && r > 0 && r < 7 ? AIR : (r % 2 == 1 && al == 1 ? WINDOW : body);
                else if (k == 4)
                    w = al == 0 && r > 0 && r < 7 ? AIR : CLAY_WHITE;
                else if (k == 5)
                    w = CLAY_GREY;
            }
            else
            {
                if (k == 1)
                    w = r % 5 == 1 || r % 5 == 2 ? IRON_BLOCK : BASALT;
                else if (k == 2)
                    w = SPRUCE_PLANKS;
                else if (k == 3 || (k == 4 && al == 0 && r > 1 && r < 6))
                    w = car % 3 == 0 ? HAY : (car % 3 == 1 ? ORE_COAL : SPRUCE_LOG);
            }
            if (wrecked && w != AIR)
            {
                const unsigned int h = hash(bx * 13 + k, bz, 1443u);
                if (w == WINDOW || w == HAY || (k >= 4 && h % 5u < 2u) || h % 9u == 0u)
                    continue;
                w = w == SPRUCE_PLANKS || w == SPRUCE_LOG || w == ORE_COAL || w == GOLD_BLOCK
                        ? (h % 3u == 0u ? MOSSY : w)
                        : aged(IRON_BLOCK, h);
            }
            const int j = bed + k - down;
            if (w != AIR && g.inside(bx, j, bz) && (!wrecked || k > 1 || g.get(bx, j, bz) == AIR))
            {
                g.put(bx, j, bz, w);
                g.plant[g.index(bx, j, bz)] = NO_PLANT;
            }
        }
        // grass on what is left of its roof
        if (wrecked && d * d < 16.0f)
            if (const int high = g.top(bx, bz);
                high > bed + 1 && high < g.y1 && hash(bx, bz, 1445u) % 3u == 0u)
                g.plant[g.index(bx, high + 1, bz)] = TALL_GRASS;
    });
}

void parkedAll(Yard &yard, bool wrecked)
{
    int k = 0;
    for (const RealmRails::Siding &s : RealmRails::sidings())
    {
        if (s.station != yard.number)
            continue;
        const bool goods = yard.station.region == CANYON ? k != 1 : k == 2;
        if (k == 0 && wrecked && WorkPlaces::spurOf(yard.number) >= 0)
        {
            // (a car waits there: ExpeditionTrain)
        }
        else if (k == 0)
            parked(yard, s, -62.0f, 5, goods ? Load::Goods : Load::People, wrecked);
        else if (k == 1)
            parked(yard, s, 6.0f, 3, Load::People, wrecked);
        else
            parked(yard, s, k == 2 ? -40.0f : -58.0f, 4, goods ? Load::Goods : Load::People,
                   wrecked);
        ++k;
    }
}

// What is left of the round roof: here a rib right across, there only the
// stumps of one, a few panes between those that still have a neighbour.
void brokenShed(Yard &yard)
{
    Grid &g = yard.g;
    const int top = yard.top;
    // from the wall (1) up to where each side of a rib has broken off
    const auto reaches = [&](int rib, float side) {
        const unsigned int h = hash(rib + 40 * yard.number, side > 0.0f ? 1 : 2, 1451u);
        const bool whole = hash(rib, yard.number, 1453u) % 4u == 0u;
        return whole ? 0.0f : 0.25f + 0.65f * static_cast<float>(h % 100u) * 0.01f;
    };
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        const float m = fabsf(b.side), wide = yard.wall(b.side), a = fabsf(b.along);
        if (a > kShed || m > wide + 1.25f)
            return;
        const int i = blocksAlong(b.along), over = modulo(i, kSpan);
        const int rib = (i - over) / kSpan;
        const bool on = over == 0;
        const int high = top + 1 + static_cast<int>(yard.roof(b.side));
        const int low = top + 1 + static_cast<int>(yard.roof(copysignf(m + 2.5f, b.side)));
        const float q = m / wide;
        const unsigned int h = hash(bx, bz, 1455u);
        if (on && m > wide - 1.25f) // its pier
            for (int j = top + 1; j <= high; ++j)
                g.put(bx, j, bz,
                      j > top + kWallTall ? aged(IRON_BLOCK, h + static_cast<unsigned int>(j))
                                          : aged(STONE_BRICKS, h + static_cast<unsigned int>(j)));
        const float mine = reaches(rib, b.side), next = reaches(rib + 1, b.side);
        const bool stays = on ? q > mine
                              : q > fmaxf(mine, next) + 0.06f &&
                                    (fabsf(q - 0.55f) * wide < 1.25f || q > 0.93f ||
                                     valueNoise(static_cast<float>(bx) * 0.3f,
                                                static_cast<float>(bz) * 0.3f, 1457u) > 0.66f);
        if (!stays)
            return;
        for (int j = (std::min)(low + 1, high); j <= high; ++j)
            g.put(bx, j, bz, on || fabsf(q - 0.55f) * wide < 1.25f ? aged(IRON_BLOCK, h) : WINDOW);
        // it hangs full of green
        if (h % 3u == 0u && q < 0.97f)
            for (int k = 1; k <= 2 + static_cast<int>((h >> 4) % 7u); ++k)
                if (const int j = (std::min)(low, high - 1) - k + 1;
                    j > top + 5 && g.inside(bx, j, bz) && g.get(bx, j, bz) == AIR)
                    g.plant[g.index(bx, j, bz)] = VINES;
        if (h % 11u == 0u && high < g.y1)
            g.put(bx, high + 1, bz, LEAVES_OAK);
    });
}

// Tall grass between the rails of the sidings, young trees among them, and
// water where the platforms have sunk.
void yardWild(Yard &yard, const Grid &bare)
{
    Grid &g = yard.g;
    const int top = yard.top;
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        const float m = fabsf(b.side);
        if (m < 7.0f)
            return;
        const unsigned int h = hash(bx, bz, 1461u);
        float off = 0.0f;
        if (yard.track(b, off))
        {
            const int deck = g.top(bx, bz);
            if (deck > deckAt(b.y) + 1 || deck < deckAt(b.y) - 2)
                return;
            const float d = fabsf(off);
            const float buried = valueNoise(b.along * 0.05f, b.side * 0.1f, 1463u);
            if (d < 1.25f || d > 3.75f || buried > 0.55f)
                g.put(bx, deck, bz, h % 5u == 0u ? MOSSY : GRASS);
            if (h % 5u > 0u && (d < 1.25f || d > 3.75f || buried > 0.55f))
                g.plant[g.index(bx, deck + 1, bz)] = static_cast<unsigned char>(
                    h % 17u == 1u ? ALLIUM : (h % 3u == 0u ? FERN : TALL_GRASS));
            else if (d < 1.25f && h % 29u == 0u)
                fill(g, bx, bx, deck + 1, deck + 2, bz, bz, LEAVES_OAK);
            return;
        }
        if (!yard.hall(b) || (fabsf(b.along) < kWaits + 3.0f && m < kWaitsWide) || m < 9.0f)
            return;
        // a pool where rain stands on the sunken stones
        const float low = valueNoise(static_cast<float>(bx) * 0.12f + 9.0f,
                                     static_cast<float>(bz) * 0.12f, 1465u);
        if (low > 0.76f && g.top(bx, bz) == top && g.get(bx, top + 1, bz) == AIR)
        {
            bool closed = g.get(bx, top - 1, bz) != AIR && g.get(bx, top - 1, bz) != WATER;
            for (const auto &way : kFacing)
                closed = closed && g.get(bx + way[0], top, bz + way[1]) != AIR;
            if (closed)
            {
                g.put(bx, top, bz, WATER);
                g.plant[g.index(bx, top + 1, bz)] = NO_PLANT;
                if (h % 7u == 0u)
                    g.plant[g.index(bx, top, bz)] = LILY_PAD;
            }
        }
    });
    // the great trees
    const int region = yard.station.region;
    constexpr float kTrees[4][3] = {{-34.0f, 21.0f, 0.75f},
                                    {27.0f, -25.0f, 0.9f},
                                    {56.0f, 17.0f, 0.6f},
                                    {-62.0f, -21.0f, 0.6f}};
    int number = 0;
    for (const auto &tree : kTrees)
    {
        int bx, bz;
        const float side = tree[1];
        yard.place(tree[0], side, bx, bz);
        ++number;
        if (!g.insideColumn(bx, bz) || fabsf(side) > yard.wall(side) - 4.0f)
            continue;
        // (none on rails that still carry, nor through the signal box)
        if (float off = 0.0f;
            (WorkPlaces::besideSpur(yard.number, tree[0], side, off) && fabsf(off) < 9.0f) ||
            (yard.station.region == HARBOUR && tree[0] > 40.0f))
            continue;
        const int ground = (std::max)((std::min)(g.top(bx, bz), top), bare.top(bx, bz));
        if (abs(ground - top) > 4 || ground < 1)
            continue;
        ancientTree(g, bx, bz, ground + 1, region, tree[2], hash(number, yard.number, 1467u));
    }
    // one more right through the hall
    int bx, bz;
    const float town = static_cast<float>(yard.station.town);
    yard.place(-14.0f, town * (yard.wall(town) + 11.0f), bx, bz);
    ancientTree(g, bx, bz, top + 1, region, 0.8f, hash(7, yard.number, 1467u));
}

// Where goods are taken off trains: cranes at both ends of the platforms on the
// side away from the town, and crates in heaps under them.
void yardGoods(Yard &yard)
{
    Grid &g = yard.g;
    const float away = -static_cast<float>(yard.station.town);
    const float side = away * (yard.wall(away) - 4.0f);
    const int ahead = yard.ahead(), out = away > 0.0f ? yard.right() : (yard.right() + 2) % 4;
    for (int end = -1; end <= 1; end += 2)
    {
        int bx, bz;
        const float along = 82.0f * static_cast<float>(end);
        yard.place(along, side, bx, bz);
        if (!g.insideColumn(bx, bz) || g.top(bx, bz) < 1 || abs(g.top(bx, bz) - yard.top) > 4)
            continue;
        crane(g, bx, bz, kFacing[out][0], kFacing[out][1], 13);
        for (int n = 0; n < 9; ++n)
        {
            const unsigned int h = hash(n, yard.number * 2 + end, 1435u);
            const int a = (2 + static_cast<int>(h % 9u)) * end, c = n % 3 * 2 + 1;
            const int x = bx + kFacing[ahead][0] * a + kFacing[out][0] * c,
                      z = bz + kFacing[ahead][1] * a + kFacing[out][1] * c;
            if (!g.insideColumn(x, z) || g.top(x, z) < 1 || abs(g.top(x, z) - yard.top) > 4)
                continue;
            constexpr int kCrates[4] = {PLANKS, SPRUCE_PLANKS, HAY, SPRUCE_LOG};
            const int floor = g.top(x, z) + 1;
            for (int k = 0; k <= static_cast<int>((h >> 5) % 3u); ++k)
                g.put(x, floor + k, z, kCrates[(h >> (7 + 2 * k)) % 4u]);
        }
    }
}

// The siding a car still waits on: its rails are the net's (JourneyMap), so the
// blocks are only their bed, and nothing lies or grows where the train goes.
void spurRoom(Yard &yard)
{
    if (WorkPlaces::spurOf(yard.number) < 0)
        return;
    Grid &g = yard.g;
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        float off = 0.0f;
        if (!WorkPlaces::besideSpur(yard.number, b.along, b.side, off) || fabsf(off) > 5.1f)
            return;
        const int deck = deckAt(b.y);
        const float d = fabsf(off);
        if (fabsf(b.side) > 6.1f)
            g.put(bx, deck, bz,
                  d < 3.75f ? (hash(bx, bz, 1471u) % 4u == 0u ? COARSE_DIRT : GRAVEL)
                            : (hash(bx, bz, 1473u) % 3u == 0u ? MOSSY : GRASS));
        for (int j = deck + 1; j <= deck + 7; ++j)
            if (d < 4.4f || j < deck + 4)
                empty(g, bx, j, bz);
        if (d > 3.9f && fabsf(b.side) > 8.0f && hash(bx, bz, 1475u) % 3u != 0u)
            g.plant[g.index(bx, deck + 1, bz)] = TALL_GRASS;
    });
}

void grandStation(Grid &g, const Grid &bare, int number, WorldEra era)
{
    Yard yard(g, number);
    const float town = static_cast<float>(yard.station.town);
    Tower tower;
    yard.place(50.0f, town * (yard.wall(town) + 12.0f), tower.x, tower.z);
    tower.floor = yard.top + 1;
    tower.tall = yard.look.tower;
    yardFloor(yard);
    stationHall(yard, tower);
    if (yard.station.region == CANYON || yard.station.region == HARBOUR)
        yardGoods(yard);
    if (era == WorldEra::Past)
    {
        yardShed(yard);
        yardLife(yard);
        parkedAll(yard, false);
        if (yard.station.region == HARBOUR)
            WorkPlaces::build(g, WorkPlaces::HARBOUR_BOX, false);
        return;
    }
    yardLife(yard);
    // (the shed's walls between their piers)
    yard.columns([&](int bx, int bz, const RealmRails::Beside &b) {
        if (fabsf(b.along) < kShed && fabsf(fabsf(b.side) - yard.wall(b.side)) < 1.25f)
            fill(g, bx, bx, yard.top + 1, yard.top + kWallTall, bz, bz,
                 modulo(blocksAlong(b.along), kSpan) % 5 < 2 ? yard.look.wall : WINDOW);
    });
    ruin(g, bare, 1.0f, 90 + number, [&](int bx, int bz) {
        const RealmRails::Beside &b = yard.at[g.column(bx, bz)];
        if (abs(bx - tower.x) < 5 && abs(bz - tower.z) < 5)
            return Fate::Stays;
        if (!yard.known[g.column(bx, bz)])
            return Fate::Falls;
        return fabsf(b.along) < kWaits && fabsf(b.side) < kWaitsWide ? Fate::Clear : Fate::Falls;
    });
    // the tower's spire has come down on one side; its clock has stopped, and
    // lost its hands
    for (int dx = -4; dx <= 4; ++dx)
        for (int dz = -4; dz <= 4; ++dz)
            for (int k = tower.tall - 8; k < tower.tall + 14; ++k)
                if (dx - dz + (number % 2 == 0 ? k : k + 2) >
                    tower.tall - 1 + static_cast<int>(hash(dx, dz, 1469u) % 3u))
                    empty(g, tower.x + dx, tower.floor + k, tower.z + dz);
    settle(g, bare);
    const int face = tower.floor + tower.tall - 9;
    for (int way = 0; way < 4; ++way)
    {
        const int x = tower.x + kFacing[way][0] * 4, z = tower.z + kFacing[way][1] * 4;
        if (g.get(x - kFacing[way][0], face, z - kFacing[way][1]) != AIR)
            clockFace(g, x, face, z, way, true, static_cast<unsigned int>(way + number));
    }
    brokenShed(yard);
    parkedAll(yard, true);
    settle(g, bare);
    yardWild(yard, bare);
    spurRoom(yard);
    if (const int spur = WorkPlaces::spurOf(yard.number); spur >= 0)
        WorkPlaces::build(g, WorkPlaces::GLIMMER_CAR + spur, true);
    if (yard.station.region == HARBOUR)
        WorkPlaces::build(g, WorkPlaces::HARBOUR_BOX, true);
}

//************************************************************************
//
// * The towns' streets along the line
//========================================================================
// From a grand station both ways along the railway: rows of tall houses, their
// backs or their doors to the trains, an avenue with lamps and stalls between
// them, one great chimney or spire. None where a place with a name has its own.
constexpr int kSmoke = SNOW; // of its chimneys, in blocks as everything is
constexpr float kStreetFrom = 82.0f, kStreetMiddle = 172.0f;
constexpr int kStreetHalf = 44; // of its square, in blocks

void district(Grid &g, int number, int sign)
{
    const RealmRails::Station &station = RealmRails::stations()[static_cast<size_t>(number)];
    const Grand &look = grandOf(station.region);
    Taken taken(g);
    for (int k = 0; k < SITES; ++k)
        if (const Site &s = site(k); s.flat > 0.0f || s.keep > 0.0f)
        {
            const float reach = fmaxf(s.flat, s.keep) + 6.0f;
            for (int bx = blockOf(s.x - reach); bx <= blockOf(s.x + reach); ++bx)
                for (int bz = blockOf(s.z - reach); bz <= blockOf(s.z + reach); ++bz)
                    if (std::hypot(centerOf(bx) - s.x, centerOf(bz) - s.z) < reach)
                        taken.take(bx, bz, bx, bz);
        }
    const int paving = station.region == CANYON ? GRAVEL : STONE_BRICKS;
    // the avenue on each side, its lamps, and what is sold there
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            RealmRails::Beside b;
            if (!RealmRails::besideStation(number, centerOf(bx), centerOf(bz), b) ||
                b.along * static_cast<float>(sign) < kStreetFrom)
                continue;
            const float m = fabsf(b.side);
            const int i = blocksAlong(b.along);
            const bool cross = modulo(i, 26) < 3 && m > 24.0f && m < 100.0f;
            if ((fabsf(m - 51.0f) > 5.0f && !cross) || g.top(bx, bz) < 0 ||
                fabsf(static_cast<float>(g.top(bx, bz)) * kBlock - b.y) > 24.0f)
                continue;
            street(g, taken, bx, bz, paving);
            if (cross || taken.cells[g.column(bx, bz)] != 2)
                continue;
            const int floor = g.top(bx, bz) + 1;
            if (fabsf(m - 51.0f) < 1.25f && modulo(i, 8) == 4)
                buildLampPost(g, bx, bz, floor);
            else if (fabsf(m - 51.0f) < 2.5f && modulo(i, 16) >= 8 && modulo(i, 16) <= 10)
            {
                if (m > 51.0f)
                    g.put(bx, floor, bz, modulo(i, 16) == 9 ? HAY : SPRUCE_PLANKS);
                else if (modulo(i, 16) != 9)
                    fill(g, bx, bx, floor, floor + 1, bz, bz, DARK_OAK_LOG);
                g.put(bx, floor + 2, bz, modulo(i, 2) == 0 ? look.flag : CLAY_WHITE);
            }
        }
    const auto lot = [&](float along, float side, int halfAlong, int halfAcross, int rise, int &x,
                         int &z, int &high) {
        const RealmRails::Point p = RealmRails::placeBeside(number, along, side);
        x = blockOf(p.x);
        z = blockOf(p.z);
        const int hx = station.alongX ? halfAlong : halfAcross,
                  hz = station.alongX ? halfAcross : halfAlong;
        if (!taken.free(x - hx - 1, z - hz - 1, x + hx + 1, z + hz + 1))
            return false;
        int low = 1 << 20;
        high = -low;
        for (int bx = x - hx; bx <= x + hx; ++bx)
            for (int bz = z - hz; bz <= z + hz; ++bz)
            {
                const int top = g.top(bx, bz);
                if (top < 0 || g.get(bx, top, bz) == WATER ||
                    railsAway(centerOf(bx), centerOf(bz)) < 17.0f)
                    return false;
                low = (std::min)(low, top);
                high = (std::max)(high, top);
            }
        return high - low <= rise && fabsf(static_cast<float>(high) * kBlock - p.y) < 30.0f;
    };
    // the great chimney, or the spire
    bool mark = false;
    for (float along = 100.0f; along < 230.0f && !mark; along += 14.0f)
        for (int side = -1; side <= 1 && !mark; side += 2)
        {
            int x, z, high;
            if (!lot(along * static_cast<float>(sign), 70.0f * static_cast<float>(side), 3, 3, 4, x,
                     z, high))
                continue;
            mark = true;
            taken.take(x - 4, z - 4, x + 4, z + 4);
            const bool chimney = station.region == CANYON || station.region == HARBOUR;
            footing(g, x - 3, x + 3, z - 3, z + 3, high + 1);
            for (int k = 0; k < (chimney ? 27 : 20); ++k)
                if (chimney)
                    disc(g, x, high + 1 + k, z, 3.3f - 0.055f * static_cast<float>(k),
                         k % 8 == 7 || k == 26 ? IRON_BLOCK : CLAY_RED, k > 1 ? 1.1f : -1.0f);
                else
                    for (int dx = -2; dx <= 2; ++dx)
                        for (int dz = -2; dz <= 2; ++dz)
                            if (abs(dx) == 2 || abs(dz) == 2)
                                g.put(x + dx, high + 1 + k, z + dz,
                                      abs(dx) == 2 && abs(dz) == 2        ? look.trim
                                      : (dx == 0 || dz == 0) && k % 6 > 2 ? WINDOW
                                                                          : look.wall);
            if (chimney) // (its smoke, that the wind takes along)
                for (int k = 0; k < 5; ++k)
                    leafBall(g, static_cast<float>(x + k * k / 2 + k),
                             static_cast<float>(high + 31 + 2 * k), static_cast<float>(z + k),
                             1.4f + 0.45f * static_cast<float>(k), kSmoke);
            else
                for (int k = 0; k < 10; ++k)
                    disc(g, x, high + 21 + k, z, 3.6f - 0.34f * static_cast<float>(k), look.tiles);
        }
    // the houses
    const Style &own = *kStyles[station.region];
    constexpr int kPlaster[4] = {CLAY_WHITE, CLAY_YELLOW, PLANKS, CLAY_ORANGE};
    constexpr float kRows[4] = {32.0f, 70.0f, 84.0f, 104.0f};
    for (int row = 0; row < 4; ++row)
        for (int side = -1; side <= 1; side += 2)
            for (float along = kStreetFrom + 12.0f;
                 along < kStreetMiddle + static_cast<float>(kStreetHalf) * kBlock - 10.0f;)
            {
                const unsigned int h =
                    hash(static_cast<int>(along) * sign, row * 2 + side + 10 * number, 1471u);
                const int halfAlong = 3 + static_cast<int>(h % 2u);
                int x, z, high;
                if (!lot(along * static_cast<float>(sign), kRows[row] * static_cast<float>(side),
                         halfAlong, 3, 3, x, z, high))
                {
                    along += 5.0f;
                    continue;
                }
                Style style = own;
                if (own.wall == CLAY_WHITE)
                    style.wall = kPlaster[(h >> 3) % 4u];
                else if (own.wall == COBBLE)
                    style.wall = h % 3u == 0u ? CLAY_RED : COBBLE;
                if (!own.hip && (h >> 5) % 3u == 0u)
                    style.tiles = CLAY_GREY;
                style.stilts = 0;
                const int hx = station.alongX ? halfAlong : 3, hz = station.alongX ? 3 : halfAlong;
                // (its door to the avenue)
                const RealmRails::Point p = RealmRails::placeBeside(
                    number, along * static_cast<float>(sign), 51.0f * static_cast<float>(side));
                const int door =
                    station.alongX ? (p.z > centerOf(z) ? 1 : 3) : (p.x > centerOf(x) ? 0 : 2);
                const int storeys =
                    (std::max)(2, 5 - static_cast<int>((along - kStreetFrom) / 55.0f) -
                                      static_cast<int>(h >> 9 & 1u) - (row > 1 ? 1 : 0));
                dwelling(g, x - hx, z - hz, x + hx, z + hz, high + 1, storeys, style, door);
                taken.take(x - hx - 1, z - hz - 1, x + hx + 1, z + hz + 1);
                along += static_cast<float>(2 * halfAlong + 3) * kBlock;
            }
}

bool isGrand(const RealmRails::Station &station)
{
    return station.tracks > 1;
}

// Half a grand station's grid, along the line and across it: its loops to
// where they join the main line, its hall and the square before it.
constexpr int kGrandLong = 56, kGrandWide = 42;

//************************************************************************
//
// * All of them
//========================================================================
void build(int which, Grid &g)
{
    const Clearance clear(g); // (its rails' room is cleared afterwards)
    switch (which)
    {
    case CLOCK_TOWER:
        glimmerTown(g);
        break;
    case MILL_HILL:
        millHill(g);
        break;
    case WHEAT_FIELDS:
        wheatFields(g);
        break;
    case RIVER_MILL:
        waterMill(g, RIVER_MILL, 4.2f, kGlimmer);
        break;
    case BEACON_HILL:
        lookout(g);
        break;
    case BROKEN_KEEP:
        ruinedKeep(g);
        break;
    case HARBOUR_LIGHT:
        lighthouse(g, HARBOUR_LIGHT, DIAMOND_BLOCK, DIAMOND_BLOCK);
        break;
    case TIDE_TOWN:
        tideTown(g);
        break;
    case FISH_PIERS:
        fishPiers(g);
        break;
    case SEA_PLATFORM:
        seaPlatform(g);
        break;
    case SHIPWRECK:
        shipwreck(g);
        break;
    case WHALE_BONES:
        whaleBones(g);
        break;
    case SEA_ARCH:
        seaGate(g);
        break;
    case LONE_TREE:
        loneTree(g, clear);
        break;
    case FIRE_PAGODA:
        pagoda(g, FIRE_PAGODA, CLAY_RED);
        break;
    case SPRINGS_TOWN:
        springsTown(g);
        break;
    case WOODCUTTERS:
        woodcutters(g);
        break;
    case WATER_WHEEL:
        waterMill(g, WATER_WHEEL, 6.2f, kSprings);
        break;
    case FROZEN_LAKE:
        frozenLake(g);
        break;
    case STONE_CIRCLE:
        stoneCircle(g);
        break;
    case FORGE:
        forge(g);
        break;
    case MINE_TOWN:
        mineTown(g);
        break;
    case RAIL_WORKS:
        railWorks(g);
        break;
    case GREAT_ARCH:
        greatArch(g);
        break;
    case STONE_CROWD:
        stoneCrowd(g);
        break;
    case OLD_MINE:
        oldMine(g);
        break;
    case CANYON_CAMP:
        canyonCamp(g);
        break;
    case PAINTED_SPRINGS:
        springs(g);
        break;
    case TEA_PAGODA:
        pagoda(g, TEA_PAGODA, CLAY_WHITE);
        break;
    case TEA_TOWN:
        teaTown(g);
        break;
    case BAMBOO_HOUSES:
        bambooHouses(g);
        break;
    case BALLOON_VALLEY:
        balloonValley(g);
        break;
    case LOST_TEMPLE:
        temple(g);
        break;
    case MUSHROOMS:
        mushrooms(g);
        break;
    case ELDER_TREE:
        elderTree(g);
        break;
    case DROWNED_LIGHT:
        lighthouse(g, DROWNED_LIGHT, CLAY_RED, CLAY_RED);
        break;
    case DROWNED_GATE:
        drownedGate(g);
        break;
    case OBSERVATORY:
        observatory(g);
        break;
    case FOOT_HUTS:
        footHuts(g);
        break;
    case CLOUD_CAMP:
        cloudCamp(g);
        break;
    case ICE_TEETH:
        iceTeeth(g);
        break;
    default:
        break;
    }
}

// What a builder changed of the ground it was given.
Stamp difference(const Grid &before, const Grid &after)
{
    Stamp stamp;
    stamp.x0 = after.x0;
    stamp.z0 = after.z0;
    stamp.wide = after.wide();
    stamp.deep = after.deep();
    stamp.low = after.y1;
    stamp.high = after.y0;
    for (int bx = after.x0; bx < after.x1; ++bx)
        for (int bz = after.z0; bz < after.z1; ++bz)
        {
            stamp.first.push_back(static_cast<std::uint32_t>(stamp.cells.size()));
            for (int j = after.y0; j <= after.y1; ++j)
            {
                const size_t i = after.index(bx, j, bz);
                if (after.block[i] == before.block[i] && after.plant[i] == before.plant[i] &&
                    after.level[i] == before.level[i])
                    continue;
                stamp.cells.push_back(
                    {static_cast<std::int16_t>(j), after.block[i], after.plant[i], after.level[i]});
                stamp.low = (std::min)(stamp.low, j);
                stamp.high = (std::max)(stamp.high, j);
            }
        }
    stamp.first.push_back(static_cast<std::uint32_t>(stamp.cells.size()));
    if (stamp.cells.empty())
        stamp.wide = stamp.deep = 0;
    return stamp;
}

// What is there in each age. `builder` builds the Past's into the bare ground;
// `later` makes the Ruined world's of a grid with that in it, or says that
// nothing has changed (false).
struct Both
{
    std::shared_ptr<const Stamp> past, ruined;
};
template <class Build, class Later>
Both stampsOf(float x, float z, int wide, int deep, int up, const Build &builder,
              const Later &later)
{
    Extent extent;
    extent.x0 = blockOf(x) - wide;
    extent.x1 = blockOf(x) + wide + 1;
    extent.z0 = blockOf(z) - deep;
    extent.z1 = blockOf(z) + deep + 1;
    const Plot plot(extent, 1);
    int low = 1 << 20, high = -(1 << 20);
    for (int bx = extent.x0; bx < extent.x1; ++bx)
        for (int bz = extent.z0; bz < extent.z1; ++bz)
        {
            low = (std::min)(low, plot.top(bx, bz));
            high = (std::max)(high, plot.top(bx, bz));
        }
    extent.y0 = (std::max)(low - 12, -92);
    extent.y1 = (std::max)(high, 0) + up;
    Grid bare(extent);
    fillGround(bare, plot);
    Grid g = bare;
    builder(g);
    Both both;
    both.past = both.ruined = std::make_shared<const Stamp>(difference(bare, g));
    if (later(g, bare))
        both.ruined = std::make_shared<const Stamp>(difference(bare, g));
    return both;
}

// How hard the years were on a place: 0, not at all (it was a ruin already,
// or nature's own).
float yearsOn(int which)
{
    switch (which)
    {
    case CLOCK_TOWER:
    case WHEAT_FIELDS:
    case RIVER_MILL:
    case TIDE_TOWN:
    case FISH_PIERS:
    case SEA_PLATFORM:
    case SPRINGS_TOWN:
    case WOODCUTTERS:
    case WATER_WHEEL:
    case MINE_TOWN:
    case RAIL_WORKS:
    case TEA_TOWN:
    case BAMBOO_HOUSES:
    case BALLOON_VALLEY:
    case CANYON_CAMP:
        return 1.0f;
    case MILL_HILL:
    case BEACON_HILL:
    case FOOT_HUTS:
    case CLOUD_CAMP:
        return 0.75f;
    // (a great lamp's tower stands, or there would be nothing to light)
    case HARBOUR_LIGHT:
    case FIRE_PAGODA:
    case TEA_PAGODA:
        return 0.35f;
    default:
        return 0.0f;
    }
}

bool ruinSite(int which, Grid &g, const Grid &bare)
{
    const float years = yearsOn(which);
    if (years <= 0.0f)
        return false;
    const Grid whole = site(which).beacon ? g : Grid(Extent{0, 1, 0, 1, 0, 0});
    const int x = siteBX(which), z = siteBZ(which);
    if (which == BALLOON_VALLEY) // (they flew away)
        for (int bx = g.x0; bx < g.x1; ++bx)
            for (int bz = g.z0; bz < g.z1; ++bz)
                for (int j = bare.top(bx, bz) + 9; j <= g.y1; ++j)
                    empty(g, bx, j, bz);
    // (the windmills: their sails move, and Land3D::mills() is of both ages)
    std::vector<std::pair<int, int>> mills;
    if (which == MILL_HILL)
        mills = {{x - 9, z - 4}, {x + 10, z + 1}, {x + 1, z + 12}};
    else if (which == WHEAT_FIELDS)
        mills = {{x + 22, z - 20}};
    ruin(g, bare, years, which, [&](int bx, int bz) {
        for (const auto &mill : mills)
            if (abs(bx - mill.first) < 12 && abs(bz - mill.second) < 8)
                return Fate::Kept;
        return site(which).beacon && within(bx - x, bz - z, 10.6f) ? Fate::Stays : Fate::Falls;
    });
    if (site(which).beacon)
    {
        // its lamp room is as it was
        for (int bx = x - 5; bx <= x + 5; ++bx)
            for (int bz = z - 5; bz <= z + 5; ++bz)
                for (int j = lampLayer(which) - 2; j <= g.y1; ++j)
                {
                    const size_t i = g.index(bx, j, bz);
                    g.block[i] = whole.block[i];
                    g.plant[i] = whole.plant[i];
                    g.level[i] = whole.level[i];
                }
        if (which == CLOCK_TOWER)
            for (int way = 0; way < 4; ++way)
                clockFace(g, x + kFacing[way][0] * 4, lampLayer(which) - 5, z + kFacing[way][1] * 4,
                          way, true, static_cast<unsigned int>(way));
    }
    // trees among the houses that fell
    const Site &s = site(which);
    const int trees = s.flat > 80.0f ? 9 : (s.flat > 50.0f ? 6 : (s.flat > 35.0f ? 3 : 0));
    for (int n = 0; n < trees; ++n)
    {
        const float a = 2.39996f * static_cast<float>(n) + static_cast<float>(which);
        const float out =
            s.flat / kBlock * (0.3f + 0.55f * static_cast<float>(n) / static_cast<float>(trees));
        const int bx = x + static_cast<int>(lroundf(out * cosf(a)));
        const int bz = z + static_cast<int>(lroundf(out * sinf(a)));
        const int ground = bare.insideColumn(bx, bz) ? bare.top(bx, bz) : -1;
        if (ground < 1 || bare.get(bx, ground, bz) == WATER ||
            railsAway(centerOf(bx), centerOf(bz)) < 14.0f)
            continue;
        ancientTree(g, bx, bz, ground + 1, s.region, 0.7f + 0.1f * static_cast<float>(n % 5),
                    hash(n, which, 1481u));
    }
    return true;
}

// The two streets of each grand station, as grids.
struct Street
{
    int station, sign;
    RealmRails::Point middle;
};
const std::vector<Street> &streets()
{
    static const std::vector<Street> all = [] {
        std::vector<Street> out;
        const auto &stations = RealmRails::stations();
        for (int i = 0; i < static_cast<int>(stations.size()); ++i)
            for (int sign = -1; sign <= 1; sign += 2)
                if (isGrand(stations[static_cast<size_t>(i)]))
                    out.push_back({i, sign,
                                   RealmRails::placeBeside(
                                       i, kStreetMiddle * static_cast<float>(sign), 0.0f)});
        return out;
    }();
    return all;
}
} // namespace

Room roomOf(int which)
{
    const Site &s = site(which);
    switch (which)
    {
    case GREAT_ARCH:
        return {58, 6};
    case FISH_PIERS:
        return {58, 24};
    case CLOCK_TOWER:
        return {54, 48};
    case SEA_PLATFORM:
        return {36, 24};
    case SPRINGS_TOWN:
        return {42, 36};
    case WHEAT_FIELDS:
        return {40, 36};
    case PAINTED_SPRINGS:
        return {34, 12};
    case SHIPWRECK:
    case WHALE_BONES:
    case SEA_ARCH:
        return {20, 26};
    case CHERRY_CANAL:
    case GREAT_FALL:
    case FIRE_MOUNTAIN:
    case PADDY_FIELDS:
        return {0, 0};
    case OLD_MINE:
        return {18, 24};
    case RIVER_MILL:
    case WATER_WHEEL:
        return {20, 30};
    default:
        break;
    }
    const int up = static_cast<int>(s.top / kBlock) + 18;
    return {static_cast<int>(s.flat * 1.2f / kBlock) + 6, up};
}

Built buildSites(const std::atomic<bool> &cancel)
{
    const std::vector<RealmRails::Station> &stations = RealmRails::stations();
    const int first = SITES + static_cast<int>(stations.size());
    const int works = first + static_cast<int>(streets().size());
    // (the harbour's box is its station's)
    constexpr int kWorks[] = {WorkPlaces::BROOK_SIGNAL, WorkPlaces::SWING_BRIDGE,
                              WorkPlaces::SEA_GATE, WorkPlaces::BEACON_GATE,
                              WorkPlaces::BROOK_LANE};
    const int count = works + static_cast<int>(std::size(kWorks));
    std::vector<Both> stamps(static_cast<size_t>(count));
    std::atomic<int> next{0};
    // (flags are for who asks after a stamp's blocks)
    const auto flagged = [](const std::shared_ptr<const Stamp> &from, int walk, bool landmark) {
        auto stamp = std::make_shared<Stamp>(*from);
        stamp->walk = walk;
        stamp->landmark = landmark;
        stamp->open = true;
        return std::shared_ptr<const Stamp>(stamp);
    };
    const auto make = [&](int i) -> Both {
        if (i < SITES)
        {
            const Room room = roomOf(i);
            if (room.half <= 0)
            {
                const auto none = std::make_shared<const Stamp>();
                return {none, none};
            }
            return stampsOf(
                site(i).x, site(i).z, room.half, room.half, room.up, [&](Grid &g) { build(i, g); },
                [&](Grid &g, const Grid &bare) { return ruinSite(i, g, bare); });
        }
        if (i >= works)
        {
            const int work = kWorks[i - works];
            const WorkPlaces::Extent room = WorkPlaces::extentOf(work);
            Both both = stampsOf(
                room.x, room.z, room.half, room.half, room.up,
                [&](Grid &g) { WorkPlaces::build(g, work, false); },
                [&](Grid &g, const Grid &bare) {
                    g = bare;
                    WorkPlaces::build(g, work, true);
                    return true;
                });
            both.past = flagged(both.past, 1 << 20, false);
            both.ruined = flagged(both.ruined, 1 << 20, false);
            return both;
        }
        if (i >= first)
        {
            const Street &street = streets()[static_cast<size_t>(i - first)];
            Both both = stampsOf(
                street.middle.x, street.middle.z, kStreetHalf, kStreetHalf, 48,
                [&](Grid &g) { district(g, street.station, street.sign); },
                [&](Grid &g, const Grid &bare) {
                    for (size_t k = 0; k < g.block.size(); ++k)
                        if (g.block[k] == kSmoke) // (long gone out)
                            g.block[k] = bare.block[k];
                    ruin(g, bare, 1.0f, i, [](int, int) { return Fate::Falls; });
                    return true;
                });
            both.past = flagged(both.past, 1 << 20, false);
            both.ruined = flagged(both.ruined, 1 << 20, false);
            return both;
        }
        const int number = i - SITES;
        const RealmRails::Station &station = stations[static_cast<size_t>(number)];
        const RealmRails::Point p =
            RealmRails::at(RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
        if (isGrand(station))
        {
            Both both = stampsOf(
                p.x, p.z, station.alongX ? kGrandLong : kGrandWide,
                station.alongX ? kGrandWide : kGrandLong, 52,
                [&](Grid &g) { grandStation(g, g, number, WorldEra::Past); },
                [&](Grid &g, const Grid &bare) {
                    g = bare;
                    grandStation(g, bare, number, WorldEra::Ruined);
                    return true;
                });
            const int walk = deckAt(p.y) + 1;
            both.past = flagged(both.past, walk, false);
            both.ruined = flagged(both.ruined, walk, false);
            return both;
        }
        Both both = stampsOf(
            p.x, p.z, 22, 22, 26, [&](Grid &g) { oldStation(g, station); },
            [&](Grid &g, const Grid &bare) {
                if (station.region == SUNKEN)
                    return false; // (its glass still keeps the sea out)
                ruin(g, bare, 0.7f, 90 + number, [&](int bx, int bz) {
                    const float x = centerOf(bx), z = centerOf(bz);
                    return std::hypot(x - p.x, z - p.z) < kWaitsWide + 3.0f ? Fate::Clear
                                                                            : Fate::Falls;
                });
                return true;
            });
        if (station.region != SUNKEN)
        {
            both.past = flagged(both.past, deckAt(p.y) + 1, true);
            both.ruined = flagged(both.ruined, deckAt(p.y) + 1, true);
        }
        return both;
    };
    const auto work = [&] {
        for (int i = next++; i < count && !cancel; i = next++)
            // (the largest first)
            stamps[static_cast<size_t>(count - 1 - i)] = make(count - 1 - i);
    };
    site(0); // (its table is made once, before the threads)
    const unsigned int cores = (std::max)(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> threads;
    for (unsigned int i = 1; i < (std::min)(cores, 12u); ++i)
        threads.emplace_back(work);
    work();
    for (std::thread &thread : threads)
        thread.join();
    Built built;
    if (cancel)
        return built;
    for (const Both &both : stamps)
    {
        built.past.push_back(both.past);
        built.ruined.push_back(both.ruined);
    }
    return built;
}

const std::vector<Quarter> &quarters()
{
    static const std::vector<Quarter> all = [] {
        std::vector<Quarter> out;
        const auto add = [&out](float x, float z, int wide, int deep) {
            out.push_back({blockOf(x) - wide, blockOf(z) - deep, blockOf(x) + wide + 1,
                           blockOf(z) + deep + 1});
        };
        for (int i = 0; i < SITES; ++i)
            if (yearsOn(i) > 0.0f)
                add(site(i).x, site(i).z, roomOf(i).half, roomOf(i).half);
        for (const RealmRails::Station &station : RealmRails::stations())
        {
            const RealmRails::Point p = RealmRails::at(
                RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
            const bool grand = isGrand(station);
            const int along = grand ? kGrandLong : 22, across = grand ? kGrandWide : 22;
            add(p.x, p.z, station.alongX ? along : across, station.alongX ? across : along);
        }
        for (const Street &street : streets())
            add(street.middle.x, street.middle.z, kStreetHalf, kStreetHalf);
        for (int work = 0; work <= WorkPlaces::BROOK_LANE; ++work)
            if (const WorkPlaces::Extent room = WorkPlaces::extentOf(work); room.half > 0)
                add(room.x, room.z, room.half, room.half);
        return out;
    }();
    return all;
}

float platformOver(float y)
{
    return static_cast<float>(deckAt(y) + 2) * kBlock;
}

// When this file and those of the works by hand were compiled, for the key of
// the saved far land.
const char *sitesStamp()
{
    static const std::string kStamp = std::string(__DATE__ " " __TIME__ " ") +
                                      WorkPlaces::placesStamp() + " " + WorkPlaces::blocksStamp();
    return kStamp.c_str();
}
} // namespace Realm
