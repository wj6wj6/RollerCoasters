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
        const int level = light[g.index(c.bx, c.j, c.bz)] - 1;
        if (level <= 0)
            continue;
        for (const int *d : kDirs)
        {
            const int x = c.bx + d[0], j = c.j + d[1], z = c.bz + d[2];
            if (!g.inside(x, j, z))
                continue;
            // leaves let light through, dimmed a level more (their faces
            // inside a crown show through the gaps and are lit from it)
            const bool leaf = isLeafBlock(g.get(x, j, z));
            if (g.opaque(x, j, z) && !leaf)
                continue;
            const int here = leaf ? level - 1 : level;
            if (here <= 0)
                continue;
            unsigned char &s = light[g.index(x, j, z)];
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
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
            for (int j = g.y1; j >= g.y0 && !g.opaque(bx, j, bz); --j)
            {
                g.sky[g.index(bx, j, bz)] = 15;
                queue.push_back(Cell{bx, j, bz});
            }
    // light also comes in from the open sides of the island
    auto edge = [&](int bx, int j, int bz) {
        if (!g.opaque(bx, j, bz) && g.sky[g.index(bx, j, bz)] < 14)
        {
            g.sky[g.index(bx, j, bz)] = 14;
            queue.push_back(Cell{bx, j, bz});
        }
    };
    for (int j = g.y0; j <= g.y1; ++j)
    {
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            edge(g.x0, j, bz);
            edge(g.x1 - 1, j, bz);
        }
        for (int bx = g.x0; bx < g.x1; ++bx)
        {
            edge(bx, j, g.z0);
            edge(bx, j, g.z1 - 1);
        }
    }
    flood(g, g.sky, queue);
}

void hangForestLanterns(Grid &g, const Clearance &clear)
{
    const int patch = 9;
    std::vector<int> hungAt; // x, z of each, kept 7 blocks apart
    for (int px = g.x0; px < g.x1; px += patch)
        for (int pz = g.z0; pz < g.z1; pz += patch)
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
                if (!g.insideColumn(bx, bz))
                    continue;
                const size_t c = g.column(bx, bz);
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
                for (int j = ground + 4; j < g.y1; ++j)
                {
                    if (!isLeafBlock(g.get(bx, j, bz)))
                        continue;
                    const int at = j - 1;
                    const float y = static_cast<float>(at) * kBlock;
                    if (freeCell(g, bx, at, bz) && freeCell(g, bx, at - 1, bz) &&
                        g.plant[g.index(bx, at, bz)] == NO_PLANT &&
                        g.plant[g.index(bx, at - 1, bz)] == NO_PLANT && !clear.blocks(bx, at, bz) &&
                        !clear.blocks(bx, at - 1, bz) && y > clear.nearLow[c] - 6.0f &&
                        y < clear.nearHigh[c] + 16.0f)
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
    for (int px = g.x0; px < g.x1; px += patch)
        for (int pz = g.z0; pz < g.z1; pz += patch)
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
                if (!g.insideColumn(bx, bz))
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
                        shore = g.insideColumn(bx + dx, bz + dz) &&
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
                    g.plant[g.index(bx, post, bz)] != NO_PLANT ||
                    g.plant[g.index(bx, lamp, bz)] != NO_PLANT || clear.blocks(bx, post, bz) ||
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
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
            for (int j = g.y0; j <= g.y1; ++j)
            {
                const int block = g.block[g.index(bx, j, bz)];
                // as bright as in a block game, its 15 being 14 here: a
                // lantern and lava 15, a campfire's embers (magma) less
                int level = 0;
                bool isCool = false;
                if (g.plant[g.index(bx, j, bz)] == LAMP)
                {
                    // the lantern's own cell is lit too (a dim one, on the
                    // shore, less: a soft pool round it, not a lamp's glare)
                    const unsigned char lampLevel = g.level[g.index(bx, j, bz)] == 1 ? 11 : 14;
                    unsigned char &own = g.warm[g.index(bx, j, bz)];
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
                    if (!g.inside(x, y, z) || (g.opaque(x, y, z) && !isLeafBlock(g.get(x, y, z))))
                        continue;
                    unsigned char &s = (isCool ? g.cool : g.warm)[g.index(x, y, z)];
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
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const int top = g.top(bx, bz);
            if (top < g.y0)
                continue;
            const int b = g.get(bx, top, bz);
            if (b != BASALT && b != GRAVEL && b != STONE)
                continue;
            int nearest = 3; // in blocks, counting both ways
            for (int dx = -2; dx <= 2; ++dx)
                for (int dz = -2; dz <= 2; ++dz)
                {
                    const int d = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);
                    if (d == 0 || d >= nearest || !g.insideColumn(bx + dx, bz + dz))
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
