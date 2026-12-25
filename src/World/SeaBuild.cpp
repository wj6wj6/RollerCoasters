/************************************************************************
     File:        SeaBuild.cpp

     Comment:     Builds the whole sea floor, step by step: carves the ride through
                  it, plants what grows, and bakes the light. No OpenGL here, so
                  tests can use it. See SeaBuild.h.

*************************************************************************/

#include <algorithm>
#include <math.h>
#include <string>
#include <vector>

#include "SeaBuild.h"
#include "CellQueue.h"
#include "GrandTour.h"
#include "PixelArt.h"
#include "SeaGrid.h"
#include "WorldShape.h"

namespace Sea
{

using GrandTour::kDiveGates;
using GrandTour::kExitGates;
using GrandTour::kPortalGate;
using GrandTour::sampleRide;
using PixelArt::hash;

namespace
{
// Removes every block the train could touch, for all three spline types:
// this is what makes the tunnel, the arches and the gaps in the gates.
void carveRide(Grid &g, const std::vector<float> &ride)
{
    for (size_t i = 0; i + 2 < ride.size(); i += 3)
    {
        const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
        const int jLow = blockOf(y - kCarveBelow);
        const int jHigh = blockOf(y + kCarveAbove);
        for (int bx = blockOf(x - kCarveRadius); bx <= blockOf(x + kCarveRadius); ++bx)
            for (int bz = blockOf(z - kCarveRadius); bz <= blockOf(z + kCarveRadius); ++bz)
            {
                const float dx = centerOf(bx) - x;
                const float dz = centerOf(bz) - z;
                if (dx * dx + dz * dz > kCarveRadius * kCarveRadius)
                    continue;
                for (int j = jLow; j <= jHigh; ++j)
                {
                    const float cy = centerOf(j);
                    if (cy > y - kCarveBelow && cy <= y + kCarveAbove && g.get(bx, j, bz) != ISLAND)
                        g.put(bx, j, bz, AIR);
                }
                // Coral the cut went through goes down to its foot, so beside
                // the rails there is sand, not a mound sliced off into a
                // flat floor of coral.
                int j = jHigh;
                while (j >= kMinY && g.get(bx, j, bz) == AIR)
                    --j;
                for (; j >= kMinY && isCoral(g.get(bx, j, bz)); --j)
                    g.put(bx, j, bz, AIR);
            }
    }
}

// Everything that grows: on every surface under water, picked by what it
// stands on and how much light gets there, and never where the ride runs.
void decorate(Grid &g, const Clearance &clear)
{
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx);
            const float cz = centerOf(bz);
            if (WorldShape::inland(cx, cz) > 0.0f)
                continue;
            const float fx = cx / kScale, fz = cz / kScale; // the first layout's units
            const bool kelpForest = fx > 135.0f && fx < 265.0f && fz > 40.0f && fz < 185.0f;
            const bool reef = inReef(cx, cz);
            float meadow = (valueNoise(cx * 0.03f, cz * 0.03f, 27u) - 0.5f) / 0.3f;
            meadow = fmaxf(0.0f, fminf(1.0f, meadow));

            for (int j = kMinY; j <= -3; ++j)
            {
                const int ground = g.get(bx, j, bz);
                const int above = j + 1;
                if (ground == AIR || ground == ISLAND || ground == LOG || ground == LANTERN ||
                    ground == GOLD || ground == CRYSTAL || ground == PRISMARINE ||
                    ground == DARK_PRISMARINE)
                    continue;
                if (g.solid(bx, above, bz) || clear.blocks(bx, above, bz))
                    continue;
                const size_t at = Grid::index(bx, above, bz);
                if (g.plant[at] != NO_PLANT)
                    continue;
                const unsigned int h = hash(bx * 131 + j * 17, bz, 305u);
                const float r = static_cast<float>(h % 1000u) / 1000.0f;
                const bool rock = ground == STONE || ground == CAVE_ROCK;

                int plant = NO_PLANT;
                if (g.sky[at] < 9)
                {
                    // Caves and deep overhangs: only things that glow.
                    if (rock)
                        plant = r < 0.05f ? CRYSTAL_SPIKE : (r < 0.12f ? GLOW_BUD : NO_PLANT);
                }
                else if (isCoral(ground))
                    plant = r < 0.15f   ? FAN_CORAL
                            : r < 0.29f ? FAN_CORAL_GOLD
                            : r < 0.42f ? FAN_CORAL_VIOLET
                            : r < 0.54f ? TUBE_CORAL
                            : r < 0.66f ? ANEMONE
                            : r < 0.71f ? GLOW_BUD // (their light shows the reef at night)
                                        : NO_PLANT;
                else if (kelpForest && (rock || ground == SAND) && r < 0.42f &&
                         kSceneryTop - above >= 2)
                    plant = KELP; // (not where only a block or two is left
                                  // under the limit: the tops there all ended
                                  // on it in one flat plane; sea grass grows
                                  // on the shallows instead)
                else if (ground == SAND)
                {
                    const float grass = 0.04f + 0.42f * meadow;
                    plant = r < grass            ? SEAGRASS
                            : r < grass + 0.030f ? TUBE_CORAL
                            : r < grass + 0.044f ? GLOW_BUD
                                                 : NO_PLANT;
                    if (plant == NO_PLANT && reef && r < grass + 0.16f)
                        plant = (h >> 12) % 3u == 0   ? FAN_CORAL
                                : (h >> 12) % 3u == 1 ? FAN_CORAL_GOLD
                                                      : ANEMONE;
                    else if (plant == NO_PLANT && reef && r < grass + 0.19f)
                        plant = GLOW_BUD;
                }
                else if (rock)
                {
                    const float scale = reef ? 2.0f : 1.0f;
                    plant = r < 0.05f * scale   ? FAN_CORAL_VIOLET
                            : r < 0.10f * scale ? ANEMONE
                            : r < 0.15f * scale ? TUBE_CORAL
                            : r < 0.19f * scale ? FAN_CORAL_GOLD
                            : r < 0.44f         ? (r < 0.40f ? NO_PLANT : GLOW_BUD)
                            : r < 0.52f         ? SEAGRASS
                                                : NO_PLANT;
                }
                else if (ground == BRICK || ground == PILLAR)
                    plant = r < 0.07f   ? SEAGRASS
                            : r < 0.11f ? GLOW_BUD
                            : r < 0.14f ? CRYSTAL_SPIKE
                            : r < 0.17f ? ANEMONE
                                        : NO_PLANT;
                else if (ground == PLANKS)
                    plant = r < 0.06f ? SEAGRASS
                                      : (r < 0.10f ? ANEMONE : (r < 0.13f ? GLOW_BUD : NO_PLANT));

                if (plant == KELP)
                {
                    // As tall as a stalk grows, somewhere in the water over
                    // it: groves of tall stalks, most of them reaching up
                    // near the scenery limit, between meadows of short
                    // young ones a block or two high (a slow field picks
                    // which), each stalk its own height in them. (A height
                    // of 3 to 7 blocks was cut off there for most stalks,
                    // and the forest's top was one flat plane; a share
                    // mixed evenly from the field and the stalk then left
                    // most of them middling, still much alike.)
                    const int room = kSceneryTop - above + 1;
                    const float tall = valueNoise(cx * 0.05f, cz * 0.05f, 53u);
                    const float grove = fmaxf(0.0f, fminf(1.0f, (tall - 0.35f) / 0.3f));
                    const float own = static_cast<float>((h >> 10) % 1000u) / 1000.0f;
                    const float share =
                        fmaxf(0.1f, powf(own, 2.6f - 2.2f * grove * grove * (3.0f - 2.0f * grove)));
                    const int height =
                        (std::max)(1, static_cast<int>(share * static_cast<float>(room) + 0.5f));
                    for (int k = 0; k < height; ++k)
                    {
                        const int cell = above + k;
                        if (cell > kSceneryTop || g.solid(bx, cell, bz) ||
                            clear.blocks(bx, cell, bz))
                            break;
                        g.plant[Grid::index(bx, cell, bz)] = KELP;
                    }
                }
                else if (plant != NO_PLANT)
                    g.plant[at] = static_cast<unsigned char>(plant);
            }
        }
}

// Minecraft-style light, part 1: sky light pours straight down open columns
// and spreads sideways losing one level per block.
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
            if (!Grid::inside(x, j, z) || g.solid(x, j, z))
                continue;
            unsigned char &s = light[Grid::index(x, j, z)];
            if (s < level)
            {
                s = static_cast<unsigned char>(level);
                queue.push_back(Cell{x, j, z});
            }
        }
    }
}

void spreadSky(Grid &g)
{
    CellQueue<Cell> queue;
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
            for (int j = kMaxY; j >= kMinY && !g.solid(bx, j, bz); --j)
            {
                g.sky[Grid::index(bx, j, bz)] = 15;
                queue.push_back(Cell{bx, j, bz});
            }
    flood(g, g.sky, queue);
}

// Part 2: crystals, lamps and glowing plants light their surroundings the
// same way: crystals and lamps in the cool layer (glow), the sea pickles in
// a layer of their own (warm), which the lighting shader colours as their
// cool white-to-teal light, so it shows as the pickles' own light at night.
void spreadGlow(Grid &g)
{
    CellQueue<Cell> queue;
    CellQueue<Cell> warmQueue;
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
            for (int j = kMinY; j <= kMaxY; ++j)
            {
                const size_t i = Grid::index(bx, j, bz);
                const int block = g.block[i];
                if (block == CRYSTAL || block == LANTERN)
                {
                    const unsigned char level = block == LANTERN ? 14 : 13;
                    for (const int *d : kDirs)
                    {
                        const int x = bx + d[0], y = j + d[1], z = bz + d[2];
                        if (Grid::inside(x, y, z) && !g.solid(x, y, z) &&
                            g.glow[Grid::index(x, y, z)] < level)
                        {
                            g.glow[Grid::index(x, y, z)] = level;
                            queue.push_back(Cell{x, y, z});
                        }
                    }
                }
                else if (block == AIR)
                {
                    const int plant = g.plant[i];
                    if (plant == CRYSTAL_SPIKE && g.glow[i] < 11)
                    {
                        g.glow[i] = 11;
                        queue.push_back(Cell{bx, j, bz});
                    }
                    else if (plant == GLOW_BUD)
                    {
                        // more pickles, more light, but not in proportion:
                        // one or two 12, three or four 13 (twice as bright,
                        // about as the square root of how many, and reaching
                        // only a block further; in the block game's steps,
                        // 6 to 15, four pickles burnt the sand white near by
                        // and lit it far off); as many as addSeaPickle() draws
                        static const unsigned char kPickleLight[4] = {12, 12, 13, 13};
                        const unsigned char level = kPickleLight[hash(bx, bz * 13 + j, 433u) % 4u];
                        if (g.warm[i] < level)
                        {
                            g.warm[i] = level;
                            warmQueue.push_back(Cell{bx, j, bz});
                        }
                    }
                }
            }
    flood(g, g.glow, queue);
    flood(g, g.warm, warmQueue);
}
} // namespace

void buildSeaBed(Grid &g, const std::vector<float> &ride)
{
    buildTerrain(g);
    buildRocks(g);
    buildReefs(g);
    crustReefRocks(g);
    buildShallowReef(g);
    buildCoralHeads(g);
    buildRuins(g);
    buildWreck(g);
    for (float u : kDiveGates)
        buildGate(g, u, false);
    for (float u : kExitGates)
        buildGate(g, u, false);
    buildGate(g, kPortalGate, true);
    buildSunkenHall(g);
    carveRide(g, ride);
}

void buildWorld(Grid &g)
{
    const std::vector<float> ride = sampleRide();
    Clearance clear;
    clear.add(ride);

    buildSeaBed(g, ride);
    embedCrystals(g);
    spreadSky(g);
    decorate(g, clear);
    spreadGlow(g);
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}

std::string buildStamps()
{
    std::string all = GrandTour::buildStamp();
    for (const char *stamp : {gridStamp(), terrainStamp(), ruinsStamp(), buildStamp()})
        all += " | " + std::string(stamp);
    return all;
}

} // namespace Sea
