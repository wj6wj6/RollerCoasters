/************************************************************************
     File:        LandIsles.cpp

     Comment:     Builds the large islands of Light the Archipelago (Isles.h):
                  the ground of each, what stands at its named places, and its
                  woods. No OpenGL here. See LandBuild.h.

*************************************************************************/

#include <cmath>
#include <stdlib.h>
#include <vector>

#include "Isles.h"
#include "LandBuild.h"
#include "LandGrid.h"
#include "Mobs.h"
#include "PixelArt.h"

namespace Land
{

using PixelArt::hash;

namespace
{
// A place's middle column.
int siteBX(int which)
{
    return blockOf(Isles::siteX(which));
}
int siteBZ(int which)
{
    return blockOf(Isles::siteZ(which));
}

bool within(int dx, int dz, float radius)
{
    return static_cast<float>(dx * dx + dz * dz) <= radius * radius;
}

float awayFrom(int which, float x, float z)
{
    return std::hypot(x - Isles::siteX(which), z - Isles::siteZ(which));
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
                for (int j = floor - 1; j >= kMinY && g.get(x + dx, j, z + dz) == AIR; --j)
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
    return blockOf(Isles::site(which).level + Isles::site(which).top) - 1;
}

// A round lake, flush with the level ground round it: `skin` its surface.
void lake(Grid &g, int which, float radius, int skin, int bank)
{
    const float x = Isles::siteX(which), z = Isles::siteZ(which);
    const int level = g.top(blockOf(x), blockOf(z));
    for (int bx = blockOf(x - radius - 20.0f); bx <= blockOf(x + radius + 20.0f); ++bx)
        for (int bz = blockOf(z - radius - 20.0f); bz <= blockOf(z + radius + 20.0f); ++bz)
        {
            const float cx = centerOf(bx), cz = centerOf(bz);
            const float d = std::hypot(cx - x, cz - z) +
                            16.0f * (valueNoise(cx * 0.045f, cz * 0.045f, 1101u) - 0.5f);
            if (d > radius + 4.0f || g.top(bx, bz) < level - 1)
                continue;
            g.clearAbove(bx, level, bz);
            if (d > radius)
            {
                g.put(bx, level, bz, bank);
                continue;
            }
            g.put(bx, level, bz, skin);
            for (int j = level - 1; j > level - 4; --j)
                g.put(bx, j, bz, d < radius - 8.0f && j > level - 3 ? WATER : CLAY);
        }
}

// Is it level enough round (bx, bz) for something of this half width?
bool levelRound(const Grid &g, int bx, int bz, int half, int most)
{
    const int top = g.top(bx, bz);
    for (int dx = -half; dx <= half; dx += half)
        for (int dz = -half; dz <= half; dz += half)
            if (abs(g.top(bx + dx, bz + dz) - top) > most)
                return false;
    return true;
}

float steepness(int isle, float x, float z, float y)
{
    float steep = 0.0f;
    for (const auto &way : kFacing)
        steep = fmaxf(steep, y - Isles::ground(isle, x + static_cast<float>(way[0]) * kBlock,
                                               z + static_cast<float>(way[1]) * kBlock));
    return steep / kBlock;
}

int frostBlock(int j, int top, float steep, float y, unsigned int h)
{
    const bool bare = steep > 2.6f && h % 7u != 0u;
    if (bare)
        return h % 9u == 0u ? COBBLE : STONE;
    if (j < top - 2)
        return STONE;
    if (y > 58.0f + static_cast<float>(h % 9u))
        return SNOW;
    return j == top ? SNOWY_DIRT : DIRT;
}

int emberBlock(int j, int top, float steep, float r, float beach, unsigned int h)
{
    // green on the far slopes, black towards the fire
    const float burnt = ramp(285.0f, 215.0f, r + static_cast<float>(h % 24u));
    if (beach < 10.0f && steep < 2.5f)
        return j > top - 3 ? (h % 5u == 0u ? GRAVEL : BASALT) : STONE;
    if (burnt > 0.5f || steep > 2.4f)
        return j > top - 4 ? (h % 11u == 0u ? COBBLE : (h % 41u == 0u ? MAGMA : BASALT)) : STONE;
    if (j < top - 2)
        return STONE;
    if (burnt > 0.12f)
        return h % 3u == 0u ? GRAVEL : COARSE_DIRT;
    return j == top ? GRASS : DIRT;
}

void terrain(int isle, Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const float d = Isles::inland(isle, x, z);
            if (d <= 0.0f)
                continue;
            const float u = x - Isles::kMiddleX, v = z - Isles::kMiddleZ;
            const float y = Isles::ground(isle, x, z);
            const int top = blockOf(y);
            const float steep = steepness(isle, x, z, y);
            const bool beach = d < 11.0f + 7.0f * valueNoise(x * 0.06f, z * 0.06f, 1105u);
            float surface = 0.0f;
            const bool lava = isle == Isles::EMBER &&
                              std::hypot(u, v) > Isles::kCraterRadius - 14 &&
                              Isles::lavaAway(u, v, surface) < 6.5f;
            for (int j = kMinY; j <= top; ++j)
            {
                int b = STONE;
                const unsigned int each = hash(bx * 5 + j, bz, 1107u);
                switch (isle)
                {
                case Isles::FROST:
                    b = beach && steep < 2.0f ? (j > top - 3 ? GRAVEL : STONE)
                                              : frostBlock(j, top, steep, y, each);
                    break;
                case Isles::EMBER:
                    b = lava && j == top ? LAVA
                                         : emberBlock(j, top, steep, std::hypot(u, v), d, each);
                    break;
                case Isles::CANYON:
                    if (beach && steep < 2.0f)
                        b = j > top - 3 ? RED_SAND : CLAY_ORANGE;
                    else if (j == top && steep < 1.6f && each % 13u != 0u)
                        b = Isles::canyonAway(u, v) > 30.0f && y > 50.0f &&
                                    valueNoise(x * 0.02f, z * 0.02f, 1109u) > 0.62f
                                ? COARSE_DIRT
                                : RED_SAND;
                    else
                        b = clayBand(j);
                    break;
                default:
                    if (steep > 2.4f)
                        b = each % 4u == 0u ? MOSSY : STONE;
                    else if (beach)
                        b = j > top - 3 ? SAND : STONE;
                    else
                        b = j == top ? GRASS : (j > top - 3 ? DIRT : STONE);
                }
                g.put(bx, j, bz, b);
            }
            int biome = MEADOW;
            if (isle == Isles::FROST)
                biome = ALPINE;
            else if (isle == Isles::EMBER)
                biome = std::hypot(u, v) < 265.0f ? VOLCANO : MEADOW;
            else if (isle == Isles::CANYON)
                biome = MESA;
            g.biome[Grid::column(bx, bz)] = static_cast<unsigned char>(biome);
        }
}

//************************************************************************
//
// * Storm Highland
//========================================================================
void hamlet(Grid &g, const Clearance &clear)
{
    const int x = siteBX(Isles::HAMLET), z = siteBZ(Isles::HAMLET);
    const int floor = g.top(x, z) + 1;
    constexpr int kHouses[7][4] = {{-15, -12, 6, 4}, {-3, -15, 6, 4}, {9, -11, 4, 6}, {11, 3, 4, 6},
                                   {-1, 10, 6, 4},   {-14, 8, 6, 4},  {-18, -2, 4, 6}};
    for (const auto &h : kHouses)
    {
        // a way of its own to the well
        const float hx = static_cast<float>(h[0]) + 3.0f, hz = static_cast<float>(h[1]) + 2.0f;
        const float length = std::hypot(hx, hz);
        for (float at = 3.0f; at < length; at += 0.5f)
            for (int side = 0; side < 2; ++side)
            {
                const int bx = x + static_cast<int>(lroundf(hx * at / length)) + side;
                const int bz = z + static_cast<int>(lroundf(hz * at / length));
                putPath(g, clear, bx, g.top(bx, bz), bz, false);
            }
    }
    for (const auto &h : kHouses)
        buildHouse(g, x + h[0], z + h[1], x + h[0] + h[2], z + h[1] + h[3], floor, h[2] < h[3]);
    // the well
    disc(g, x, floor - 1, z, 3.2f, COBBLE);
    disc(g, x, floor, z, 1.5f, COBBLE);
    g.put(x, floor, z, WATER);
    g.put(x, floor - 1, z, WATER);
    for (int side = -1; side <= 1; side += 2)
        for (int k = 1; k <= 3; ++k)
            putFence(g, x + side, floor + k, z);
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            g.put(x + dx, floor + 4, z + dz, ROOF);
    for (const auto &post : {std::pair<int, int>{-6, -5}, {6, -4}, {5, 6}, {-7, 5}})
        buildLampPost(g, x + post.first, z + post.second,
                      g.top(x + post.first, z + post.second) + 1);
    for (const auto &hay : {std::pair<int, int>{16, -4}, {17, -4}, {16, -3}, {-9, 14}, {-8, 14}})
        g.put(x + hay.first, g.top(x + hay.first, z + hay.second) + 1, z + hay.second, HAY);
}

void stoneCircle(Grid &g)
{
    const int x = siteBX(Isles::STONE_CIRCLE), z = siteBZ(Isles::STONE_CIRCLE);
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
    const int x = siteBX(Isles::KEEP), z = siteBZ(Isles::KEEP);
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

//************************************************************************
//
// * Frost Isle
//========================================================================
void frostSpire(Grid &g)
{
    const int x = siteBX(Isles::FROST_SPIRE), z = siteBZ(Isles::FROST_SPIRE);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(Isles::FROST_SPIRE);
    foot(g, x, z, floor, 7.5f, COBBLE);
    disc(g, x, floor, z, 7.0f, STONE_BRICKS);
    disc(g, x, floor + 1, z, 6.0f, STONE_BRICKS);
    for (int j = floor + 2; j < lamp - 1; ++j)
    {
        const float up = static_cast<float>(j - floor) / static_cast<float>(lamp - floor);
        disc(g, x, j, z, 5.0f - 2.4f * up, (j - floor) % 7 == 0 ? DIAMOND_BLOCK : ICE);
    }
    // shards of ice standing round it, leaning in
    for (int i = 0; i < 7; ++i)
    {
        const float a = 0.8976f * static_cast<float>(i) + 0.3f;
        const int tall = 9 + static_cast<int>(hash(i, 1, 1121u) % 8u);
        for (int k = -2; k < tall; ++k)
        {
            const float out = 8.4f - 2.6f * static_cast<float>(k) / static_cast<float>(tall);
            const int bx = x + static_cast<int>(lroundf(out * cosf(a)));
            const int bz = z + static_cast<int>(lroundf(out * sinf(a)));
            g.put(bx, floor + k, bz, ICE);
            if (k < tall * 2 / 3)
            {
                g.put(bx + 1, floor + k, bz, ICE);
                g.put(bx, floor + k, bz + 1, ICE);
            }
        }
    }
    lampRoom(g, x, lamp, z, STONE_BRICKS, DIAMOND_BLOCK);
}

// Teeth of ice as high as a house, thick at the foot.
void iceTeeth(Grid &g)
{
    const int x = siteBX(Isles::ICE_SPIKES), z = siteBZ(Isles::ICE_SPIKES);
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
    const int x = siteBX(Isles::WOODCUTTERS), z = siteBZ(Isles::WOODCUTTERS);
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

void summit(Grid &g)
{
    const int x = siteBX(Isles::SUMMIT), z = siteBZ(Isles::SUMMIT);
    const int top = g.top(x, z);
    for (int k = 1; k <= 4; ++k)
        disc(g, x, top + k, z, 2.4f - 0.5f * static_cast<float>(k), COBBLE);
}

//************************************************************************
//
// * Ember Isle
//========================================================================
void crater(Grid &g)
{
    const int x = blockOf(Isles::kMiddleX), z = blockOf(Isles::kMiddleZ);
    const int surface = blockOf(Isles::kLavaLake) - 1;
    const int reach = static_cast<int>(Isles::kCraterRadius / kBlock) + 1;
    for (int bx = x - reach; bx <= x + reach; ++bx)
        for (int bz = z - reach; bz <= z + reach; ++bz)
            if (std::hypot(centerOf(bx) - Isles::kMiddleX, centerOf(bz) - Isles::kMiddleZ) <
                Isles::kCraterRadius)
                for (int j = surface; j > surface - 8 && g.get(bx, j, bz) == AIR; --j)
                    g.put(bx, j, bz, LAVA);
}

void forge(Grid &g)
{
    const int x = siteBX(Isles::FORGE), z = siteBZ(Isles::FORGE);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(Isles::FORGE);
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
    const float x = Isles::siteX(Isles::HOT_SPRINGS), z = Isles::siteZ(Isles::HOT_SPRINGS);
    constexpr float kPools[6][3] = {{0.0f, 0.0f, 19.0f},    {38.0f, -14.0f, 10.0f},
                                    {-32.0f, 24.0f, 11.0f}, {16.0f, 36.0f, 9.0f},
                                    {-24.0f, -34.0f, 9.0f}, {-52.0f, -8.0f, 6.0f}};
    for (const auto &pool : kPools)
        buildSpringPool(g, x + pool[0], z + pool[1], pool[2]);
}

void ashenWood(Grid &g)
{
    for (int bx = kMinBX + 3; bx < kMaxBX - 3; ++bx)
        for (int bz = kMinBZ + 3; bz < kMaxBZ - 3; ++bz)
        {
            const float d = awayFrom(Isles::ASH_WOOD, centerOf(bx), centerOf(bz));
            const unsigned int h = hash(bx, bz, 1131u);
            const int top = g.top(bx, bz), under = g.get(bx, top, bz);
            if (d > 78.0f || h % 19u != 0u || under == LAVA || under == AIR ||
                crowded(g, bx, top + 1, bz, 2))
                continue;
            const int tall = 5 + static_cast<int>((h >> 5) % 6u);
            for (int k = 1; k <= tall; ++k)
                g.put(bx, top + k, bz, DARK_OAK_LOG);
            for (int k = 0; k < 3; ++k) // bare boughs
            {
                const auto &way = kFacing[(h >> (8 + 2 * k)) % 4u];
                const int from = top + tall - 1 - k;
                g.put(bx + way[0], from, bz + way[1], DARK_OAK_LOG);
                if (k == 0)
                    g.put(bx + 2 * way[0], from + 1, bz + 2 * way[1], DARK_OAK_LOG);
            }
        }
}

//************************************************************************
//
// * Red Canyon
//========================================================================
void sunTower(Grid &g)
{
    const int x = siteBX(Isles::SUN_TOWER), z = siteBZ(Isles::SUN_TOWER);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(Isles::SUN_TOWER);
    foot(g, x, z, floor, 9.5f, CLAY_ORANGE);
    for (int k = 0; k < 3; ++k) // steps all round
        for (int dx = -9 + k; dx <= 9 - k; ++dx)
            for (int dz = -9 + k; dz <= 9 - k; ++dz)
                g.put(x + dx, floor + k, z + dz, k == 1 ? CLAY_YELLOW : CLAY_WHITE);
    for (int j = floor + 3; j < lamp - 1; ++j)
    {
        const int level = (j - floor - 3) % 8;
        const int half = j > lamp - 9 ? 3 : 4;
        for (int dx = -half; dx <= half; ++dx)
            for (int dz = -half; dz <= half; ++dz)
            {
                const bool edge = abs(dx) == half || abs(dz) == half;
                const bool window = edge && level >= 2 && level <= 5 && (dx == 0 || dz == 0);
                if (window)
                    g.put(x + dx, j, z + dz, AIR);
                else
                    g.put(x + dx, j, z + dz,
                          level == 0 ? GOLD_BLOCK : (level == 7 ? CLAY_WHITE : CLAY_RED));
            }
    }
    // four lesser ones at the corners
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2)
        {
            for (int k = 0; k < 12; ++k)
                for (int t = 0; t < 4; ++t)
                    g.put(x + sx * 7 + t % 2, floor + k, z + sz * 7 + t / 2,
                          k == 11 ? GOLD_BLOCK : CLAY_ORANGE);
        }
    lampRoom(g, x, lamp, z, CLAY_WHITE, GOLD_BLOCK);
}

// The rock the river has left standing over itself.
void greatArch(Grid &g)
{
    const float mid = Isles::site(Isles::GREAT_ARCH).u;
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float u = centerOf(bx) - Isles::kMiddleX, v = centerOf(bz) - Isles::kMiddleZ;
            const float in = Isles::canyonAway(u, v);
            const float wide =
                9.0f + 0.10f * in + 3.0f * (valueNoise(v * 0.09f, 3.0f, 1141u) - 0.5f);
            if (fabsf(u - mid) > wide || in > 74.0f)
                continue;
            const float roof = 58.0f + 5.0f * (valueNoise(u * 0.1f, v * 0.1f, 1143u) - 0.5f);
            const float under = 46.0f - 0.026f * in * in;
            for (int j = blockOf(fmaxf(under, 2.0f)); centerOf(j) < roof; ++j)
                if (g.get(bx, j, bz) == AIR)
                    g.put(bx, j, bz, clayBand(j));
        }
}

void stream(Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float u = centerOf(bx) - Isles::kMiddleX, v = centerOf(bz) - Isles::kMiddleZ;
            const float in = Isles::canyonAway(u, v - 8.0f * sinf(u * 0.06f));
            if (in > 9.0f || Isles::inland(Isles::CANYON, centerOf(bx), centerOf(bz)) <= 0.0f)
                continue;
            const int top = g.top(bx, bz);
            if (top > 3)
                continue;
            for (int j = top; j > 0; --j)
                g.put(bx, j, bz, AIR);
            g.put(bx, 0, bz, in < 6.0f ? WATER : RED_SAND);
            if (in < 6.0f)
                g.put(bx, -1, bz, CLAY);
        }
}

void stoneCrowd(Grid &g)
{
    const int x = siteBX(Isles::HOODOOS), z = siteBZ(Isles::HOODOOS);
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
    const int x = siteBX(Isles::OLD_MINE), z = siteBZ(Isles::OLD_MINE);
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
    const Isles::Site &at = Isles::site(Isles::CANYON_CAMP);
    const float line = Isles::canyonLine(at.u);
    const int x = siteBX(Isles::CANYON_CAMP);
    for (int side = -1; side <= 1; side += 2)
    {
        const int z = blockOf(line + 16.0f * static_cast<float>(side) + Isles::kMiddleZ);
        const int floor = g.top(x, z) + 1;
        buildCabin(g, x - 2, side > 0 ? z : z - 4, 4, 4, floor, side > 0);
        buildLampPost(g, x + 5, z, g.top(x + 5, z) + 1);
    }
}

void cactuses(Grid &g)
{
    for (int bx = kMinBX + 2; bx < kMaxBX - 2; ++bx)
        for (int bz = kMinBZ + 2; bz < kMaxBZ - 2; ++bz)
        {
            const unsigned int h = hash(bx, bz, 1149u);
            const int top = g.top(bx, bz);
            if (h % 210u != 0u || g.get(bx, top, bz) != RED_SAND || !levelRound(g, bx, bz, 1, 0) ||
                keptOpen(Isles::CANYON, centerOf(bx), centerOf(bz)))
                continue;
            const int tall = 2 + static_cast<int>((h >> 9) % 4u);
            for (int k = 1; k <= tall; ++k)
                g.put(bx, top + k, bz, CACTUS);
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
    const int x = siteBX(Isles::ELDER_TREE), z = siteBZ(Isles::ELDER_TREE);
    const int floor = g.top(x, z) + 1, lamp = lampLayer(Isles::ELDER_TREE);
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
    lampRoom(g, x, lamp, z, DARK_OAK_LOG, GOLD_BLOCK);
}

void mushrooms(Grid &g)
{
    const int x = siteBX(Isles::MUSHROOMS), z = siteBZ(Isles::MUSHROOMS);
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
    const int x = siteBX(Isles::LOST_TEMPLE), z = siteBZ(Isles::LOST_TEMPLE);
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

void flowerFields(Grid &g)
{
    const int x = siteBX(Isles::FLOWER_FIELDS), z = siteBZ(Isles::FLOWER_FIELDS);
    buildHouse(g, x + 6, z + 5, x + 12, z + 9, g.top(x + 9, z + 7) + 1, false);
    buildPond(g, Isles::siteX(Isles::FLOWER_FIELDS) - 22.0f,
              Isles::siteZ(Isles::FLOWER_FIELDS) - 10.0f, 11.0f);
    for (const auto &hay : {std::pair<int, int>{2, 9}, {3, 9}, {2, 10}, {-4, 14}, {16, -3}})
        g.put(x + hay.first, g.top(x + hay.first, z + hay.second) + 1, z + hay.second, HAY);
}

//************************************************************************
//
// * Out in the sea, in the corners of the islands' grids
//========================================================================
void shipwreck(Grid &g)
{
    const int x = siteBX(Isles::SHIPWRECK), z = siteBZ(Isles::SHIPWRECK);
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
    const int x = siteBX(Isles::WHALE_BONES), z = siteBZ(Isles::WHALE_BONES);
    for (int i = -12; i <= 12; ++i)
    {
        g.put(x + i, -1, z, CLAY_WHITE); // the spine
        if (i % 3 != 0 || i > 9)
            continue;
        const float size = 6.5f * sqrtf(1.0f - static_cast<float>(i * i) / 230.0f);
        for (float a = 0.0f; a < 1.25f; a += 0.07f)
            for (int side = -1; side <= 1; side += 2)
                g.put(x + i, -1 + static_cast<int>(lroundf(size * 1.25f * sinf(a * 1.2f))),
                      z + side * static_cast<int>(lroundf(size * sinf(a * 2.1f + 0.25f))),
                      CLAY_WHITE);
    }
    disc(g, x + 14, -1, z, 3.4f, CLAY_WHITE);
    disc(g, x + 15, 0, z, 3.0f, CLAY_WHITE);
    disc(g, x + 15, 1, z, 2.2f, CLAY_WHITE);
    g.put(x + 16, 0, z + 2, AIR);
    g.put(x + 16, 0, z - 2, AIR);
}

void seaGate(Grid &g)
{
    const int x = siteBX(Isles::SEA_ARCH), z = siteBZ(Isles::SEA_ARCH);
    for (int dx = -15; dx <= 15; ++dx)
        for (int dz = -5; dz <= 5; ++dz)
            for (int j = kMinY; j <= 13; ++j)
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
    const int x = siteBX(Isles::LONE_ISLET), z = siteBZ(Isles::LONE_ISLET);
    for (int dx = -14; dx <= 14; ++dx)
        for (int dz = -14; dz <= 14; ++dz)
        {
            const int top = g.top(x + dx, z + dz);
            if (top >= kMinY)
                g.put(x + dx, top, z + dz, within(dx, dz, 7.0f) ? GRASS : SAND);
        }
    std::vector<Placed> tree;
    cherryTree(tree, x, g.top(x, z) + 1, z, 77u);
    commit(g, clear, tree);
    buildLampPost(g, x + 4, z + 3, g.top(x + 4, z + 3) + 1);
}

void drownedGate(Grid &g)
{
    const int x = siteBX(Isles::SUNKEN_GATE), z = siteBZ(Isles::SUNKEN_GATE);
    const auto old = [&](int bx, int j, int bz) {
        g.put(bx, j, bz, hash(bx * 3 + j, bz, 1175u) % 3u != 0u ? MOSSY_BRICKS : STONE_BRICKS);
    };
    for (int side = -1; side <= 1; side += 2)
        for (int j = kMinY; j <= 9; ++j)
            for (int dx = 0; dx < 3; ++dx)
                for (int dz = -1; dz <= 1; ++dz)
                    old(x + side * (5 + dx), j, z + dz);
    for (int dx = -8; dx <= 8; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            for (int j = 8; j <= 10; ++j)
                if (dx < 3 || j < 10 || dx > 5)
                    old(x + dx, j, z + dz);
    for (int i = 0; i < 9; ++i) // the pillars of the hall it led to
        for (int s = -1; s <= 1; s += 2)
        {
            const int tall = 1 + static_cast<int>(hash(i, s, 1177u) % 6u);
            for (int j = kMinY; j <= tall; ++j)
                for (int t = 0; t < 4; ++t)
                    old(x + s * 6 + t % 2, j, z + 5 + i * 3 + t / 2 - 2);
        }
    g.put(x, 11, z, CRYSTAL);
}

//************************************************************************
//
// * Woods, boulders, animals
//========================================================================
void woods(int isle, Grid &g, const Clearance &clear)
{
    std::vector<Placed> tree;
    for (int bx = kMinBX + 5; bx < kMaxBX - 5; ++bx)
        for (int bz = kMinBZ + 5; bz < kMaxBZ - 5; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const unsigned int h = hash(bx, bz, 1181u);
            const bool cherries = isle == Isles::ELDER &&
                                  awayFrom(Isles::CHERRY_VALLEY, x, z) < 92.0f &&
                                  awayFrom(Isles::CHERRY_VALLEY, x, z) > 34.0f;
            const unsigned int rare = isle == Isles::ELDER ? (cherries ? 23u : 24u) : 30u;
            if (h % rare != 0u || Isles::inland(isle, x, z) < 15.0f ||
                (!cherries && keptOpen(isle, x, z)))
                continue;
            const float wood = valueNoise(x * 0.018f, z * 0.018f, 1183u);
            const int top = g.top(bx, bz), under = g.get(bx, top, bz);
            const bool soil =
                under == GRASS || under == SNOWY_DIRT || under == PODZOL || under == COARSE_DIRT;
            if (!soil || (!cherries && wood < 0.36f) || crowded(g, bx, top + 1, bz, 2))
                continue;
            const unsigned int kind = (h >> 7) % 12u;
            const int tall = static_cast<int>((h >> 12) % 4u);
            tree.clear();
            if (isle == Isles::FROST)
            {
                if (kind == 0u && wood > 0.6f)
                    megaSpruce(tree, bx, top + 1, bz, 18 + tall * 2);
                else
                    spruce(tree, bx, top + 1, bz, 6 + tall, 1);
            }
            else if (isle == Isles::CANYON)
                roundTree(tree, bx, top + 1, bz, OAK_LOG, LEAVES_AUTUMN, 4 + tall % 2, false);
            else if (cherries)
                cherryTree(tree, bx, top + 1, bz, h >> 4);
            else if (isle == Isles::EMBER)
                roundTree(tree, bx, top + 1, bz, OAK_LOG, kind < 4u ? LEAVES_AUTUMN : LEAVES_OAK,
                          5 + tall % 2, kind < 3u);
            else if (kind < 3u && wood > 0.5f)
                bigOak(tree, bx, top + 1, bz, h >> 4);
            else if (kind < 5u)
                roundTree(tree, bx, top + 1, bz, BIRCH_LOG, LEAVES_BIRCH, 5 + tall % 3, false);
            else
                roundTree(tree, bx, top + 1, bz, OAK_LOG, LEAVES_OAK, 5 + tall % 3, kind > 8u);
            commit(g, clear, tree);
        }
}

void herds(int isle, const Grid &g, Extras &extras)
{
    constexpr int kKinds[Isles::COUNT][3] = {
        {Mobs::SHEEP, Mobs::SHEEP, Mobs::SHEEP}, {Mobs::SHEEP, Mobs::GOAT, Mobs::SHEEP},
        {Mobs::GOAT, Mobs::GOAT, Mobs::SHEEP},   {Mobs::PIG, Mobs::CHICKEN, Mobs::PIG},
        {Mobs::GOAT, Mobs::CHICKEN, Mobs::GOAT}, {Mobs::COW, Mobs::SHEEP, Mobs::PIG}};
    for (unsigned int n = 0; n < 400u && extras.animals.size() < 34u; ++n)
    {
        const float turn = 2.39996f * static_cast<float>(n);
        const float out = 15.6f * sqrtf(static_cast<float>(n));
        Animal a;
        a.x = Isles::kMiddleX + out * cosf(turn);
        a.z = Isles::kMiddleZ + out * sinf(turn);
        if (Isles::inland(isle, a.x, a.z) < 18.0f)
            continue;
        const int bx = blockOf(a.x), bz = blockOf(a.z), top = g.top(bx, bz);
        bool level = true;
        for (int dx = -2; dx <= 2 && level; ++dx)
            for (int dz = -2; dz <= 2 && level; ++dz)
            {
                const int there = g.top(bx + dx, bz + dz), on = g.get(bx + dx, there, bz + dz);
                level = abs(there - top) <= 1 &&
                        (on == GRASS || on == SNOWY_DIRT || on == RED_SAND || on == SNOW);
            }
        if (!level)
            continue;
        a.kind = kKinds[isle][n % 3u];
        a.phase = turn;
        extras.animals.push_back(a);
    }
}
} // namespace

bool keptOpen(int isle, float x, float z)
{
    for (int i = 0; i < Isles::SITES; ++i)
        if (Isles::site(i).isle == isle && i != Isles::ASH_WOOD &&
            awayFrom(i, x, z) < fmaxf(Isles::site(i).flat + 5.0f, 14.0f))
            return true;
    return false;
}

void buildStormSites(Grid &g, const Clearance &clear, Extras &extras)
{
    lake(g, Isles::LOCH, 54.0f, WATER, GRAVEL);
    const int x = siteBX(Isles::LOCH), z = siteBZ(Isles::LOCH), top = g.top(x, z);
    for (int k = -3; k <= 1; ++k) // an islet with a tree
        disc(g, x, top + k, z, 5.4f - static_cast<float>(k), k == 1 ? GRASS : DIRT);
    std::vector<Placed> tree;
    bigOak(tree, x, top + 2, z, 1201u);
    commit(g, clear, tree);
    hamlet(g, clear);
    stoneCircle(g);
    ruinedKeep(g);
    shipwreck(g);
    for (const char *name : {"loch", "hamlet", "stone circle", "keep", "shipwreck"})
        extras.landmarks.push_back(name);
}

void buildIsle(int isle, Grid &g, Extras &extras, const BuildProgress &progress)
{
    const Clearance clear; // (no ride is laid here yet)
    terrain(isle, g);
    if (!progress.at(0.35f))
        return;
    switch (isle)
    {
    case Isles::FROST:
        frostSpire(g);
        lake(g, Isles::FROZEN_LAKE, 56.0f, ICE, SNOWY_DIRT);
        iceTeeth(g);
        woodcutters(g);
        summit(g);
        whaleBones(g);
        break;
    case Isles::EMBER:
        crater(g);
        forge(g);
        springs(g);
        ashenWood(g);
        loneTree(g, clear);
        break;
    case Isles::CANYON:
        stream(g);
        greatArch(g);
        sunTower(g);
        stoneCrowd(g);
        oldMine(g);
        canyonCamp(g);
        cactuses(g);
        seaGate(g);
        break;
    default:
        lake(g, Isles::CHERRY_VALLEY, 28.0f, WATER, SAND);
        elderTree(g);
        mushrooms(g);
        temple(g);
        flowerFields(g);
        drownedGate(g);
        extras.grove[0] = Isles::siteX(Isles::CHERRY_VALLEY);
        extras.grove[1] = Isles::site(Isles::CHERRY_VALLEY).level;
        extras.grove[2] = Isles::siteZ(Isles::CHERRY_VALLEY);
        extras.hasGrove = true;
        extras.meadow[0] = Isles::siteX(Isles::FLOWER_FIELDS);
        extras.meadow[1] = Isles::siteZ(Isles::FLOWER_FIELDS);
        extras.hasMeadow = true;
    }
    woods(isle, g, clear);
    scatterBoulders(g, clear);
    if (!progress.at(0.55f))
        return;
    spreadSky(g);
    plantFlowers(g, clear, extras);
    spreadGlow(g);
    herds(isle, g, extras);
    progress.at(1.0f);
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *islesStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
