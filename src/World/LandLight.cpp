/************************************************************************
     File:        LandLight.cpp

     Comment:     The island's baked light, as the sea floor's (SeaBuild.cpp): sky
                  light that fades in tunnels and the glow of lava, lanterns and
                  crystals, and the lanterns hung where it would be dark. See
                  LandBuild.h.

*************************************************************************/

#include <vector>

#include "LandBuild.h"
#include "CellQueue.h"
#include "LandGrid.h"
#include "OceanWorld.h"
#include "PixelArt.h"

namespace Land
{

using PixelArt::hash;

namespace
{
struct Cell
{
    int bx, j, bz;
};

const int kDirs[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

void flood(const Grid &g, std::vector<unsigned char> &light, CellQueue<Cell> &queue)
{
    while (!queue.empty())
    {
        const Cell c = queue.pop_front();
        const int level = light[Grid::index(c.bx, c.j, c.bz)] - 1;
        if (level <= 0)
            continue;
        for (const int *d : kDirs)
        {
            const int x = c.bx + d[0], j = c.j + d[1], z = c.bz + d[2];
            if (!Grid::inside(x, j, z))
                continue;
            // leaves let light through, dimmed a level more (their faces
            // inside a crown show through the gaps and are lit from it)
            const bool leaf = isLeafBlock(g.get(x, j, z));
            if (g.opaque(x, j, z) && !leaf)
                continue;
            const int here = leaf ? level - 1 : level;
            if (here <= 0)
                continue;
            unsigned char &s = light[Grid::index(x, j, z)];
            if (s < here)
            {
                s = static_cast<unsigned char>(here);
                queue.push_back(Cell{x, j, z});
            }
        }
    }
}
} // namespace

void spreadSky(Grid &g)
{
    CellQueue<Cell> queue;
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            for (int j = kMaxY; j >= kMinY && !g.opaque(bx, j, bz); --j)
            {
                g.sky[Grid::index(bx, j, bz)] = 15;
                queue.push_back(Cell{bx, j, bz});
            }
    // light also comes in from the open sides of the island
    auto edge = [&](int bx, int j, int bz) {
        if (!g.opaque(bx, j, bz) && g.sky[Grid::index(bx, j, bz)] < 14)
        {
            g.sky[Grid::index(bx, j, bz)] = 14;
            queue.push_back(Cell{bx, j, bz});
        }
    };
    for (int j = kMinY; j <= kMaxY; ++j)
    {
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            edge(kMinBX, j, bz);
            edge(kMaxBX - 1, j, bz);
        }
        for (int bx = kMinBX; bx < kMaxBX; ++bx)
        {
            edge(bx, j, kMinBZ);
            edge(bx, j, kMaxBZ - 1);
        }
    }
    flood(g, g.sky, queue);
}

void hangForestLanterns(Grid &g, const Clearance &clear)
{
    const int patch = 9;
    std::vector<int> hungAt; // x, z of each, kept 7 blocks apart
    for (int px = kMinBX; px < kMaxBX; px += patch)
        for (int pz = kMinBZ; pz < kMaxBZ; pz += patch)
        {
            const float gx = centerOf(px + patch / 2), gz = centerOf(pz + patch / 2);
            if (valueNoise(gx * 0.02f, gz * 0.02f, 761u) < 0.42f)
                continue;
            const unsigned int start = hash(px, pz, 765u);
            bool hung = false;
            for (int k = 0; k < patch * patch && !hung; ++k)
            {
                const int m = static_cast<int>((start + static_cast<unsigned int>(k) * 37u) %
                                               static_cast<unsigned int>(patch * patch));
                const int bx = px + m % patch, bz = pz + m / patch;
                if (!Grid::insideColumn(bx, bz))
                    continue;
                const size_t c = Grid::column(bx, bz);
                const int biome = g.biome[c];
                if ((biome != MANGROVE && biome != BAMBOO_JUNGLE && biome != MEADOW &&
                     biome != ALPINE) ||
                    clear.nearHigh[c] < -1.0e8f)
                    continue;
                bool crowded = false;
                for (size_t h = 0; h + 1 < hungAt.size(); h += 2)
                {
                    const int dx = hungAt[h] - bx, dz = hungAt[h + 1] - bz;
                    crowded = crowded || dx * dx + dz * dz < 49;
                }
                if (crowded)
                    continue;
                // the underside of the lowest crown over this column
                const int ground = g.top(bx, bz);
                for (int j = ground + 4; j < kMaxY; ++j)
                {
                    if (!isLeafBlock(g.get(bx, j, bz)))
                        continue;
                    const int at = j - 1;
                    const float y = static_cast<float>(at) * kBlock;
                    if (freeCell(g, bx, at, bz) && freeCell(g, bx, at - 1, bz) &&
                        g.plant[Grid::index(bx, at, bz)] == NO_PLANT &&
                        g.plant[Grid::index(bx, at - 1, bz)] == NO_PLANT &&
                        !clear.blocks(bx, at, bz) && !clear.blocks(bx, at - 1, bz) &&
                        y > clear.nearLow[c] - 6.0f && y < clear.nearHigh[c] + 16.0f)
                    {
                        putLamp(g, bx, at, bz);
                        hungAt.push_back(bx);
                        hungAt.push_back(bz);
                        hung = true;
                    }
                    break;
                }
            }
        }
}

void hangShoreLanterns(Grid &g, const Clearance &clear)
{
    const int patch = 12;
    const float sea = OceanWorld::waterLevel();
    std::vector<int> stood; // x, z of each, kept 11 blocks apart
    for (int px = kMinBX; px < kMaxBX; px += patch)
        for (int pz = kMinBZ; pz < kMaxBZ; pz += patch)
        {
            const float gx = centerOf(px + patch / 2), gz = centerOf(pz + patch / 2);
            if (valueNoise(gx * 0.015f, gz * 0.015f, 1931u) < 0.45f)
                continue;
            const unsigned int start = hash(px, pz, 1933u);
            bool placed = false;
            for (int k = 0; k < patch * patch && !placed; ++k)
            {
                const int m = static_cast<int>((start + static_cast<unsigned int>(k) * 37u) %
                                               static_cast<unsigned int>(patch * patch));
                const int bx = px + m % patch, bz = pz + m / patch;
                if (!Grid::insideColumn(bx, bz))
                    continue;
                const int ground = g.top(bx, bz);
                const float groundTop = static_cast<float>(ground + 1) * kBlock;
                // dry sand a little above the sea ...
                if (g.get(bx, ground, bz) != SAND || groundTop < sea + 0.5f ||
                    groundTop > sea + 3.0f * kBlock)
                    continue;
                // ... with the sea two or three blocks away
                bool shore = false;
                for (int dx = -3; dx <= 3 && !shore; ++dx)
                    for (int dz = -3; dz <= 3 && !shore; ++dz)
                        shore = Grid::insideColumn(bx + dx, bz + dz) &&
                                static_cast<float>(g.top(bx + dx, bz + dz) + 1) * kBlock < sea;
                if (!shore)
                    continue;
                bool crowded = false;
                for (size_t h = 0; h + 1 < stood.size(); h += 2)
                {
                    const int dx = stood[h] - bx, dz = stood[h + 1] - bz;
                    crowded = crowded || dx * dx + dz * dz < 121;
                }
                const int post = ground + 1, lamp = ground + 2;
                if (crowded || !freeCell(g, bx, post, bz) || !freeCell(g, bx, lamp, bz) ||
                    g.plant[Grid::index(bx, post, bz)] != NO_PLANT ||
                    g.plant[Grid::index(bx, lamp, bz)] != NO_PLANT || clear.blocks(bx, post, bz) ||
                    clear.blocks(bx, lamp, bz) || clear.blocks(bx, lamp + 1, bz))
                    continue;
                putFence(g, bx, post, bz);
                putLamp(g, bx, lamp, bz, true);
                stood.push_back(bx);
                stood.push_back(bz);
                placed = true;
            }
        }
}

void spreadGlow(Grid &g)
{
    CellQueue<Cell> warm, cool;
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            for (int j = kMinY; j <= kMaxY; ++j)
            {
                const int block = g.block[Grid::index(bx, j, bz)];
                // as bright as in a block game, its 15 being 14 here: a
                // lantern and lava 15, a campfire's embers (magma) less
                int level = 0;
                bool isCool = false;
                if (g.plant[Grid::index(bx, j, bz)] == LAMP)
                {
                    // the lantern's own cell is lit too (a dim one, on the
                    // shore, less: a soft pool round it, not a lamp's glare)
                    const unsigned char lampLevel = g.level[Grid::index(bx, j, bz)] == 1 ? 11 : 14;
                    unsigned char &own = g.warm[Grid::index(bx, j, bz)];
                    if (own < lampLevel)
                    {
                        own = lampLevel;
                        warm.push_back(Cell{bx, j, bz});
                    }
                    continue;
                }
                if (block == LAVA)
                    level = 14;
                else if (block == MAGMA)
                    level = 6;
                else if (block == CRYSTAL)
                {
                    level = 12;
                    isCool = true;
                }
                if (level == 0)
                    continue;
                for (const int *d : kDirs)
                {
                    const int x = bx + d[0], y = j + d[1], z = bz + d[2];
                    if (!Grid::inside(x, y, z) ||
                        (g.opaque(x, y, z) && !isLeafBlock(g.get(x, y, z))))
                        continue;
                    unsigned char &s = (isCool ? g.cool : g.warm)[Grid::index(x, y, z)];
                    if (s < level)
                    {
                        s = static_cast<unsigned char>(level);
                        (isCool ? cool : warm).push_back(Cell{x, y, z});
                    }
                }
            }
    flood(g, g.warm, warm);
    flood(g, g.cool, cool);
}

void crustLava(Grid &g)
{
    std::vector<int> crust;
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const int top = g.top(bx, bz);
            if (top < kMinY)
                continue;
            const int b = g.get(bx, top, bz);
            if (b != BASALT && b != GRAVEL && b != STONE)
                continue;
            int nearest = 3; // in blocks, counting both ways
            for (int dx = -2; dx <= 2; ++dx)
                for (int dz = -2; dz <= 2; ++dz)
                {
                    const int d = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);
                    if (d == 0 || d >= nearest || !Grid::insideColumn(bx + dx, bz + dz))
                        continue;
                    for (int j = top - 1; j <= top + 1; ++j)
                        if (g.get(bx + dx, j, bz + dz) == LAVA)
                            nearest = d;
                }
            const unsigned int roll = hash(bx, bz, 57u) % 10u;
            if ((nearest == 1 && roll < 7u) || (nearest == 2 && roll < 3u))
            {
                crust.push_back(bx);
                crust.push_back(top);
                crust.push_back(bz);
            }
        }
    for (size_t i = 0; i + 2 < crust.size(); i += 3)
        g.put(crust[i], crust[i + 1], crust[i + 2], MAGMA);
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *lightStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
