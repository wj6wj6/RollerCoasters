/************************************************************************
     File:        SeaRuins.cpp

     Comment:     What was built down there: the ring gates and portals, the sunken
                  colonnade and temple, the wreck, and the flooded hall and
                  crystals in the tunnel. See SeaBuild.h.

*************************************************************************/

#include <algorithm>
#include <math.h>
#include <stdlib.h>

#include "SeaBuild.h"
#include "GrandTour.h"
#include "PixelArt.h"
#include "SeaGrid.h"

namespace Sea
{

using GrandTour::rideFrame;
using GrandTour::ridePoint;
using PixelArt::hash;

// The surface break needs a clear skyline. Keep the two sides of each
// gate on the seabed even where the track climbs above the water.
void buildExitLights(Grid &g, float u)
{
    float point[3], forward[3], left[3];
    ridePoint(u, 3, point);
    rideFrame(u, forward, left);
    const int cap = blockOf(fminf(point[1] + 6, 0));
    for (float side : {-23.f, 23.f})
    {
        const int x = blockOf(point[0] + side * left[0]);
        const int z = blockOf(point[2] + side * left[2]);
        const int floor = g.top(x, z);
        if (floor < kMinY || floor >= cap)
            continue;
        for (int j = floor + 1; j < cap; ++j)
            g.put(x, j, z, j == cap - 1 || j == floor + 1 ? DARK_PRISMARINE : PRISMARINE);
        g.put(x, cap, z, LANTERN);
    }
}

void buildGate(Grid &g, float u, bool portal)
{
    float c[3], forward[3], left[3];
    ridePoint(u, 2, c);
    rideFrame(u, forward, left);
    const bool acrossZ = fabsf(forward[0]) > fabsf(forward[2]); // the ring spans y and z
    const int plane = blockOf(acrossZ ? c[0] : c[2]);
    const float inner = 11.0f;
    const float outer = 17.0f;
    const int reach = static_cast<int>(outer / kBlock) + 1;
    const int centre = blockOf(acrossZ ? c[2] : c[0]);
    for (int a = centre - reach; a <= centre + reach; ++a)
        for (int j = blockOf(c[1]) - reach; j <= blockOf(c[1]) + reach; ++j)
        {
            const int bx = acrossZ ? plane : a;
            const int bz = acrossZ ? a : plane;
            if (!Grid::inside(bx, j, bz) || g.get(bx, j, bz) == ISLAND)
                continue;
            const float s = centerOf(a) - (acrossZ ? c[2] : c[0]);
            const float v = centerOf(j) - c[1];
            if (portal)
            {
                const float m = fmaxf(fabsf(s), fabsf(v));
                if (m < inner || m >= outer)
                    continue;
                const bool corner = fabsf(s) >= inner && fabsf(v) >= inner;
                g.put(bx, j, bz,
                      corner ? (v > 0.0f ? LANTERN : BRICK)
                             : (fabsf(s) > fabsf(v) ? PILLAR : BRICK));
            }
            else
            {
                const float radius = sqrtf(s * s + v * v);
                if (radius < inner || radius >= outer)
                    continue;
                const float turn = (atan2f(v, s) + 3.14159265f) / 6.2831853f;
                g.put(bx, j, bz,
                      static_cast<int>(turn * 12.0f) % 2 == 0 ? PRISMARINE : DARK_PRISMARINE);
            }
        }
}

namespace
{
// A column standing on whatever is there, at most up to the scenery limit.
void buildColumn(Grid &g, int bx, int bz, int height, int block, int cap)
{
    const int base = g.top(bx, bz);
    for (int k = 1; k <= height; ++k)
    {
        const int j = base + k;
        if (j > kSceneryTop)
            break;
        g.put(bx, j, bz, (k == height && cap != AIR) ? cap : block);
    }
}

// A sunken colonnade the ride runs through, with a lamp-lit gate at each
// end and a stepped temple behind it.
// The first layout's block x scaled out (blocks of the ruins along the ride).
int scaledColumn(int b)
{
    return static_cast<int>(floorf((static_cast<float>(b) + 0.5f) * kScale - 0.5f + 0.5f));
}

// The ride runs west through the ruins along z = 470 (block 94); the first
// layout had it at block 37, so the ruins move out by this many blocks.
const int kRuinsShift = 57;
} // namespace

void buildRuins(Grid &g)
{
    const int z = kRuinsShift;
    // Paved floor with some slabs missing.
    for (int bx = scaledColumn(-10); bx <= scaledColumn(18); ++bx)
        for (int bz = 32 + z; bz <= 42 + z; ++bz)
            if (hash(bx, bz, 201u) % 7u != 0)
                g.put(bx, g.top(bx, bz), bz, BRICK);

    // Gates: two tall pillars and a lintel across the ride, lamps at its ends.
    const int gates[3] = {scaledColumn(17), scaledColumn(4), scaledColumn(-9)};
    for (int gate = 0; gate < 3; ++gate)
    {
        const int bx = gates[gate];
        buildColumn(g, bx, 34 + z, 4, PILLAR, AIR);
        buildColumn(g, bx, 40 + z, 4, PILLAR, AIR);
        const int lintel = kDeepestTop + 5;
        for (int bz = 33 + z; bz <= 41 + z; ++bz)
            g.put(bx, lintel, bz, (bz == 33 + z || bz == 41 + z) ? LANTERN : BRICK);
    }

    // Two rows of columns, some broken off with their drums lying nearby,
    // the whole ones carrying a lamp.
    for (int bx = scaledColumn(13); bx >= scaledColumn(-5); bx -= 4)
        for (int side = 0; side < 2; ++side)
        {
            if (bx == gates[1] || bx == gates[1] + 1 || bx == gates[1] - 1)
                continue;
            const int bz = (side == 0 ? 33 : 41) + z;
            const unsigned int h = hash(bx, side, 202u);
            const int height = 2 + static_cast<int>(h % 4u);
            buildColumn(g, bx, bz, height, PILLAR, (height == 5 && h % 3u != 0) ? LANTERN : AIR);
            if (height < 4)
            {
                const int fx = bx + (hash(bx, side, 203u) % 2u == 0 ? 1 : -1);
                const int fz = bz + (side == 0 ? -1 : 1);
                buildColumn(g, fx, fz, 1, PILLAR, AIR);
                buildColumn(g, fx + 1, fz, 1, PILLAR, AIR);
            }
        }

    // A low broken wall behind the south row.
    for (int bx = scaledColumn(-7); bx <= scaledColumn(15); ++bx)
        buildColumn(g, bx, 43 + z, 1 + static_cast<int>(hash(bx, 0, 204u) % 3u), BRICK, AIR);

    // The stepped temple, a lamp and gold on top: larger now.
    const int cx = scaledColumn(4), cz = 52 + z;
    for (int tier = 0; tier < 5; ++tier)
    {
        const int half = 6 - tier;
        for (int bx = cx - half; bx <= cx + half; ++bx)
            for (int bz = cz - half; bz <= cz + half; ++bz)
            {
                const bool corner = abs(bx - cx) == half && abs(bz - cz) == half;
                g.put(bx, kDeepestTop + 1 + tier, bz, corner ? PILLAR : BRICK);
            }
    }
    g.put(cx, kDeepestTop + 6, cz, LANTERN);
    g.put(cx + 1, kDeepestTop + 5, cz + 1, GOLD);
    g.put(cx - 1, kDeepestTop + 5, cz - 1, GOLD);
}

void buildWreck(Grid &g)
{
    const int x0 = scaledColumn(-21) - 6, x1 = x0 + 13; // bow to stern
    const int z0 = 43 + kRuinsShift, zc = z0 + 3;       // the ship's middle line
    const int keel = kDeepestTop + 1;
    for (int bx = x0; bx <= x1; ++bx)
    {
        const int fromBow = bx - x0, fromStern = x1 - bx;
        // half the width at the gunwale: to a point at the bow, a little
        // narrower at the stern
        const int half = fromBow == 0     ? 0
                         : fromBow == 1   ? 1
                         : fromBow == 2   ? 2
                         : fromStern == 0 ? 2
                                          : 3;
        const bool castle = fromStern <= 3, bow = fromBow <= 1;
        // where the side ends: level with the castle's deck, rotted lower
        // here and there amidships (the castle's railing reaches
        // kSceneryTop)
        int top = keel + 3;
        if (!castle && !bow && hash(bx, z0, 211u) % 3u == 0)
            --top;
        for (int dz = -half; dz <= half; ++dz)
        {
            const int bz = zc + dz;
            const int reach = dz < 0 ? -dz : dz;
            // the bottom, a block narrower: the sides flare out above it
            if (reach < half || half == 0)
                g.put(bx, keel, bz, PLANKS);
            const bool side = reach == half || fromStern == 0;
            const bool breach = dz == -half && (fromBow == 6 || fromBow == 7);
            if (side && !breach)
                for (int j = keel + 1; j <= top; ++j)
                    if (j > keel + 1 || reach < half || half == 0)
                        g.put(bx, j, bz, PLANKS);
            if (side && reach == half && half > 0)
                g.put(bx, keel + 1, bz, PLANKS); // the turn of the bilge
            if (side)
                continue;
            // the decks: the main deck, broken open over the hold; the
            // stern castle's raised deck, with its railing of posts
            const bool hole = fromBow >= 5 && fromBow <= 8 && reach <= 1;
            if (castle)
            {
                g.put(bx, keel + 3, bz, PLANKS);
                if (fromStern == 3 && dz != 0)
                    for (int j = keel + 1; j <= keel + 2; ++j)
                        g.put(bx, j, bz, PLANKS); // the castle's front wall, a door in it
            }
            else if (!hole && fromBow >= 2)
                g.put(bx, keel + 2, bz, PLANKS);
        }
        if (castle)
            for (int dz = -half; dz <= half; dz += half > 0 ? half * 2 : 1)
                if ((bx + dz) % 2 == 0)
                    g.put(bx, keel + 4, zc + dz, PLANKS); // railing posts
    }
    // sand drifted against the side away from the breach, and into the hold
    for (int bx = x0 + 2; bx <= x1 - 1; ++bx)
    {
        if (hash(bx, z0, 223u) % 4u != 0)
            g.put(bx, keel + 1, zc + 4, SAND);
        g.put(bx, keel, zc + 4, SAND);
    }
    for (int bx = x0 + 5; bx <= x0 + 8; ++bx)
        if (hash(bx, z0, 227u) % 2u == 0)
            g.put(bx, keel + 1, zc + 1, SAND);
    // the hold, seen through the breach and the broken deck
    g.put(x0 + 6, keel + 1, zc - 2, GOLD);
    g.put(x0 + 7, keel + 1, zc - 2, GOLD);
    g.put(x0 + 7, keel + 2, zc - 2, GOLD);
    g.put(x0 + 6, keel + 1, zc - 1, LANTERN);
    // the main mast, snapped off above the deck, and a piece of it on the
    // sea bed beside the ship
    for (int j = keel + 1; j <= keel + 4; ++j)
        g.put(x0 + 4, j, zc, LOG);
    g.put(x0 + 3, keel, zc - 5, LOG);
    g.put(x0 + 2, keel, zc - 5, LOG);
}

void buildSunkenHall(Grid &g)
{
    for (int x = -14; x <= 14; ++x)
        for (int z = -26; z <= 17; ++z)
        {
            const int bx = blockOf(hallX) + x, bz = blockOf(hallZ) + z;
            const int ceiling = -3;
            for (int y = -8; y <= ceiling; ++y)
            {
                const int block = g.get(bx, y, bz);
                if (block == CAVE_ROCK || block == STONE || (block == SAND && y < g.top(bx, bz)))
                    g.put(bx, y, bz, AIR);
            }
            if (std::abs(x) != 10 || z < -14 || (z + (x > 0 ? 2 : 0)) % 6 != 0)
                continue;
            const int height =
                (std::min)(ceiling + 8, 2 + static_cast<int>(hash(bx, bz, 391u) % 4u));
            for (int j = 0; j < height; ++j)
                g.put(bx, -8 + j, bz, j == 0 ? DARK_PRISMARINE : PILLAR);
            g.put(bx, -8 + height, bz, height == 5 ? LANTERN : BRICK);
            if (height <= 3)
                g.put(bx, -8, bz + 1, BRICK);
        }
}

void embedCrystals(Grid &g)
{
    for (int bx = scaledColumn(-52); bx <= scaledColumn(-28); ++bx)
        for (int bz = scaledColumn(-24); bz <= scaledColumn(30); ++bz)
            for (int j = -8; j <= -2; ++j)
            {
                if (g.get(bx, j, bz) != CAVE_ROCK)
                    continue;
                const bool open = !g.solid(bx + 1, j, bz) || !g.solid(bx - 1, j, bz) ||
                                  !g.solid(bx, j, bz + 1) || !g.solid(bx, j, bz - 1) ||
                                  !g.solid(bx, j - 1, bz);
                if (open && hash(bx * 31 + j, bz, 311u) % 26u == 0)
                    g.put(bx, j, bz, CRYSTAL);
            }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *ruinsStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Sea
