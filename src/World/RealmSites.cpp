/************************************************************************
     File:        RealmSites.cpp

     Comment:     What people left on the map of Light the Archipelago: the
                  towns, the great lamps' towers, the old stations and every
                  other place with a name (Realm::Site). Each is built into a
                  small grid of the bare ground there, and only what it changed
                  is kept (Stamp), for RealmLand to put into its chunks.

                  No OpenGL here. See LandBuild.h for the builders shared with
                  the Grand Tour's island.

*************************************************************************/
#include <algorithm>
#include <cmath>
#include <stdlib.h>
#include <thread>
#include <vector>

#include "LandBuild.h"
#include "PixelArt.h"
#include "RealmLand.h"
#include "RealmRails.h"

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
void leafBall(Grid &g, float x, float y, float z, float radius)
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
                    g.put(cx + dx, cy + dy, cz + dz, LEAVES_OAK);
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
constexpr Style kGlimmer = {CLAY_WHITE, DARK_OAK_LOG, PLANKS, PLANKS, CLAY_RED, false, 3, 0};
constexpr Style kPort = {SPRUCE_PLANKS, DARK_OAK_LOG, PLANKS, SPRUCE_PLANKS, ROOF, false, 2, 0};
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
    town(g, taken, x, z, 16, 46, 46, kGlimmer, STONE_BRICKS, 11u);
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
    town(g, taken, x, z, 9, 36, 30, kPort, COBBLE, 23u);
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
    dwelling(g, x - 7, z - 5, x + 7, z + 3, floor, 4, kSprings, 1);
    taken.take(x - 9, z - 7, x + 9, z + 6);
    hotPool(g, taken, x - 4, z + 12, 3.6f);
    hotPool(g, taken, x + 6, z + 13, 4.4f);
    hotPool(g, taken, x + 17, z + 2, 3.2f);
    hotPool(g, taken, x - 17, z - 1, 3.8f);
    hotPool(g, taken, x - 15, z + 20, 3.0f);
    town(g, taken, x, z, 11, 34, 28, kSprings, COBBLE, 31u);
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
    town(g, taken, x, z, 8, 28, 20, kMine, GRAVEL, 41u);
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
    town(g, taken, x, z, 10, 25, 17, kTea, PATH, 53u);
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

template <class Build> Stamp stampOf(float x, float z, int half, int up, const Build &builder)
{
    Extent extent;
    extent.x0 = blockOf(x) - half;
    extent.x1 = blockOf(x) + half + 1;
    extent.z0 = blockOf(z) - half;
    extent.z1 = blockOf(z) + half + 1;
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
    return difference(bare, g);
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

std::vector<Stamp> buildSites(const std::atomic<bool> &cancel)
{
    const std::vector<RealmRails::Station> &stations = RealmRails::stations();
    const int count = SITES + static_cast<int>(stations.size());
    std::vector<Stamp> stamps(static_cast<size_t>(count));
    std::atomic<int> next{0};
    const auto work = [&] {
        for (int i = next++; i < count && !cancel; i = next++)
        {
            Stamp &stamp = stamps[static_cast<size_t>(i)];
            if (i < SITES)
            {
                const Room room = roomOf(i);
                if (room.half > 0)
                    stamp = stampOf(site(i).x, site(i).z, room.half, room.up,
                                    [&](Grid &g) { build(i, g); });
                continue;
            }
            const RealmRails::Station &station = stations[static_cast<size_t>(i - SITES)];
            const RealmRails::Point p = RealmRails::at(
                RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
            stamp = stampOf(p.x, p.z, 22, 26, [&](Grid &g) { oldStation(g, station); });
        }
    };
    site(0); // (its table is made once, before the threads)
    const unsigned int cores = (std::max)(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> threads;
    for (unsigned int i = 1; i < (std::min)(cores, 8u); ++i)
        threads.emplace_back(work);
    work();
    for (std::thread &thread : threads)
        thread.join();
    return stamps;
}

float platformOver(float y)
{
    return static_cast<float>(deckAt(y) + 2) * kBlock;
}

// When this file was compiled, for the key of the saved far land.
const char *sitesStamp()
{
    return __DATE__ " " __TIME__;
}
} // namespace Realm
