/************************************************************************
     File:        LandScenery.cpp

     Comment:     Builds the two islands, step by step, and dresses the edges
                  where one kind of ground meets another. No OpenGL here, so tests
                  can use it. See LandBuild.h.

*************************************************************************/

#include <stdlib.h>
#include <string>
#include <vector>

#include "CanyonShape.h"
#include "LandBuild.h"
#include "LandGrid.h"
#include "LandShape.h"
#include "OceanWorld.h"
#include "PixelArt.h"

namespace Land
{

using PixelArt::hash;

namespace
{
// The edges of things, as a block game's world has them: lily pads on the
// still water of the lakes and ponds, sugar cane on the banks beside it
// and clay on their beds; podzol on the spruce forest's floor; and coarse
// dirt and gravel where the meadow meets the badlands and the volcano. All
// of it clear of the train.
void dressEdges(Grid &g, const Clearance &clear)
{
    const int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int bx = kMinBX + 1; bx < kMaxBX - 1; ++bx)
        for (int bz = kMinBZ + 1; bz < kMaxBZ - 1; ++bz)
        {
            const unsigned int h = hash(bx, bz, 673u);
            const int top = g.top(bx, bz);
            if (top < kMinY || top >= kMaxY - 3)
                continue;
            const int ground = g.get(bx, top, bz);
            const int biome = g.biome[Grid::column(bx, bz)];
            const float cx = centerOf(bx), cz = centerOf(bz);

            // still water above the sea: a pad now and then, clay below
            // (top() counts the water as the top: its bed is under it)
            if (ground == WATER)
            {
                const int surface = top;
                int bed = top;
                while (bed > kMinY && g.get(bx, bed, bz) == WATER)
                    --bed;
                const int floorBlock = g.get(bx, bed, bz);
                if (surface <= kSeaLayer || g.get(bx, surface + 1, bz) != AIR)
                    continue;
                if ((floorBlock == SAND || floorBlock == DIRT || floorBlock == GRAVEL ||
                     floorBlock == GRASS) &&
                    valueNoise(cx * 0.12f, cz * 0.12f, 679u) > 0.5f)
                    g.put(bx, bed, bz, CLAY); // in patches, as a lake bed has it
                const size_t cell = Grid::index(bx, surface, bz);
                // only out on open water (not in a well or a ditch), and not
                // on the hot spring
                int open = 0;
                for (const auto &d : sides)
                    open += g.get(bx + d[0], surface, bz + d[1]) == WATER ? 1 : 0;
                if (g.level[cell] == 0 && open >= 3 && biome != MESA && h % 9u == 0u &&
                    !clear.blocks(bx, surface + 1, bz))
                    g.plant[cell] = LILY_PAD;
                continue;
            }

            // a bank beside still water: sugar cane, one to three high
            const size_t above = Grid::index(bx, top + 1, bz);
            if ((ground == GRASS || ground == SAND) && g.get(bx, top + 1, bz) == AIR &&
                g.plant[above] == NO_PLANT && biome != ALPINE)
            {
                bool shore = false;
                for (const auto &d : sides)
                {
                    const int x = bx + d[0], z = bz + d[1];
                    if (g.get(x, top, z) == WATER && g.get(x, top + 1, z) == AIR &&
                        top > kSeaLayer && g.level[Grid::index(x, top, z)] == 0)
                        shore = true;
                }
                if (shore && h % 4u == 0u)
                {
                    const int height = 1 + static_cast<int>((h >> 8) % 3u);
                    for (int k = 1; k <= height; ++k)
                    {
                        const size_t c = Grid::index(bx, top + k, bz);
                        if (g.get(bx, top + k, bz) != AIR || g.plant[c] != NO_PLANT ||
                            clear.blocks(bx, top + k, bz))
                            break;
                        g.plant[c] = SUGAR_CANE;
                    }
                    continue;
                }
            }

            // the spruce forest's floor
            if (biome == ALPINE && ground == GRASS &&
                valueNoise(cx * 0.06f, cz * 0.06f, 675u) > 0.42f)
            {
                g.put(bx, top, bz, PODZOL);
                continue;
            }

            // the meadow turning to the badlands' or the volcano's ground
            if (ground == GRASS && (biome == MEADOW || biome == ALPINE))
            {
                int closest = 99;
                for (int dx = -4; dx <= 4; ++dx)
                    for (int dz = -4; dz <= 4; ++dz)
                    {
                        if (!Grid::insideColumn(bx + dx, bz + dz))
                            continue;
                        const int other = g.biome[Grid::column(bx + dx, bz + dz)];
                        if (other == MESA || other == VOLCANO)
                        {
                            const int d = abs(dx) > abs(dz) ? abs(dx) : abs(dz);
                            closest = d < closest ? d : closest;
                        }
                    }
                if (closest <= 4 &&
                    valueNoise(cx * 0.2f, cz * 0.2f, 677u) * 5.0f > static_cast<float>(closest))
                    g.put(bx, top, bz, h % 5u == 0u ? GRAVEL : COARSE_DIRT);
            }
        }
}

// Where snow lies, per column, from the bare terrain: 2 on snowy ground
// and high up on the mountains and crags, where it settles on whatever is
// there, the rock ledges too; 1 lower on the
// alpine slopes, where the sunny grass is bare but the trees hold snow;
// 0 elsewhere.
std::vector<unsigned char> snowCover(const Grid &g)
{
    std::vector<unsigned char> cover(static_cast<size_t>(kSizeX) * kSizeZ, 0);
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const int top = g.top(bx, bz);
            const int ground = g.get(bx, top, bz);
            const int biome = g.biome[Grid::column(bx, bz)];
            const float topY = static_cast<float>(top + 1) * kBlock;
            unsigned char c = 0;
            if (ground == SNOW || ground == SNOWY_DIRT ||
                ((biome == CRAG || biome == ALPINE) && topY > 44.0f * kLift))
                c = 2;
            else if (biome == ALPINE && topY > 30.0f * kLift)
                c = 1;
            cover[Grid::column(bx, bz)] = c;
        }
    return cover;
}

// Snow settles as a thin layer, as it does in a block game: on the ground
// a few eighths of a block deep, drifting deeper and shallower (one to three eighths); on leaves,
// roofs and rock only an eighth or two. Never on water, lava, ice or a
// light, and never in the train's way.
void snowfall(Grid &g, const Clearance &clear, const std::vector<unsigned char> &cover)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const int c = cover[Grid::column(bx, bz)];
            if (c == 0)
                continue;
            int j = kMaxY;
            while (j >= kMinY && g.get(bx, j, bz) == AIR)
                --j;
            if (j < kMinY || j >= kMaxY)
                continue;
            const int b = g.get(bx, j, bz);
            if (b == WATER || b == LAVA || b == ICE || b == SNOW || blockGlow(b) > 0.0f ||
                (c == 1 && !isGrowth(b)))
                continue;
            const size_t cell = Grid::index(bx, j + 1, bz);
            if (g.plant[cell] != NO_PLANT || g.carved[cell] || clear.blocks(bx, j + 1, bz))
                continue;
            int depth = 1 + static_cast<int>(hash(bx, bz, 753u) % 2u);
            if (b == SNOWY_DIRT || b == STONE || b == GRAVEL)
            {
                const float drift = valueNoise(centerOf(bx) * 0.09f, centerOf(bz) * 0.09f, 751u);
                depth = 1 + static_cast<int>(drift * 2.99f);
            }
            g.plant[cell] = SNOW_LAYER;
            g.level[cell] = static_cast<unsigned char>(depth);
        }
}
} // namespace

// Sand under the shallow water at the shore where neither world would
// draw a sea bed: the sea leaves its blocks whose middle is on the island
// to the island, but its blocks are twice the size, so at the inner
// corners of the coast part of such a block is not on the island, and
// there the water looked down into a deep blue hole. The sand stands a
// block under the island's lowest layer of land, well under the sea's
// surface, and goes in last so nothing is set on it.
void fillShoreGaps(Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            if (onIsland(bx, bz) || !OceanWorld::leftToIsland(centerOf(bx), centerOf(bz)))
                continue;
            for (int j = kMinY; j <= kSeaLayer - 2; ++j)
                if (g.get(bx, j, bz) == AIR && !g.carved[Grid::index(bx, j, bz)])
                    g.put(bx, j, bz, SAND);
        }
}

void buildScenery(Grid &g, Extras &extras, const BuildProgress &progress)
{
    const std::vector<float> ride = OceanWorld::rideSamples();
    Clearance clear;
    clear.add(ride);

    // the steps in order, with roughly how long each takes (in tenths of a
    // percent of the whole build), so the loading bar moves evenly
    const float total = 1000.0f;
    float done = 0.0f;
    auto step = [&](float share) {
        done += share;
        return progress.at(done / total);
    };

    buildTerrain(g);
    const std::vector<unsigned char> cover = snowCover(g); // before anything is built on it
    if (!step(150))
        return;
    buildLavaLake(g);
    traceLava(g, scaledLine(kLavaSouth, kLavaPoints).data(), kLavaPoints, true);
    traceLava(g, scaledLine(kLavaEast, kLavaPoints).data(), kLavaPoints, true);
    crustLava(g);
    buildVillage(g, extras, clear);
    buildPond(g, kPondX, kPondZ, kPondRadius);
    buildSpringPool(g, 12.5f, 102.5f, 9.0f); // a hot spring on the badlands
    buildWaterfall(g);
    buildFloatingIsland(g);
    if (!step(100))
        return;

    carveRide(g, ride);
    const std::vector<float> along(ride.begin() + static_cast<long>(ride.size() / 3 * 2),
                                   ride.end());
    lightTunnels(g, along, clear);
    if (!step(100))
        return;
    int castle[2] = {1 << 20, 1 << 20};
    if (buildCastle(g, clear, castle))
        extras.landmarks.push_back("castle");
    buildBridge(g, clear);
    if (buildLighthouse(g, clear, castle))
        extras.landmarks.push_back("lighthouse");
    buildLake(g, clear, extras);
    buildFarms(g, clear);
    buildGiantTree(g, clear, extras);
    if (buildTaigaCamp(g, clear))
        extras.landmarks.push_back("camp");
    buildIceSpikes(g, clear);
    buildHoodoos(g, clear);
    buildJungleTemple(g, clear, extras);
    if (!step(100))
        return;
    buildSwampWater(g, waterZone(ride));
    // after the carving, so the water flows round the ride's room
    spreadWater(g);
    if (!step(100))
        return;

    scatterBoulders(g, clear);
    plantTrees(g, clear, extras);
    plantNorthEast(g, clear, extras);
    if (!step(50))
        return;
    spreadSky(g);
    if (!step(200))
        return;
    plantFlowers(g, clear, extras);
    dressEdges(g, clear);
    snowfall(g, clear, cover);
    hangForestLanterns(g, clear);
    hangShoreLanterns(g, clear);
    if (!step(50))
        return;
    spreadGlow(g);
    placeAnimals(g, clear, extras);
    fillShoreGaps(g);
    step(150);
}

namespace
{
// The editor's island: level grass with a few trees and flowers around
// the edge, clear of the default track in the middle.
// The row the editor island's display of materials stands in.
const int kShowcaseZ = -30;
} // namespace

void buildFlat(Grid &g)
{
    const Clearance clear;
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            if (onFlatIsland(bx, bz))
            {
                g.put(bx, -2, bz, DIRT);
                g.put(bx, -1, bz, GRASS);
            }
    const int trees[][3] = {{-33, -27, 0}, {-31, 28, 1}, {33, -28, 1}, {31, 27, 0},  {0, 35, 2},
                            {-36, 2, 0},   {36, 0, 2},   {2, -36, 0},  {-20, 36, 1}, {22, -35, 2}};
    std::vector<Placed> blocks;
    for (const int *tree : trees)
    {
        blocks.clear();
        if (tree[2] == 0)
            roundTree(blocks, tree[0], 0, tree[1], OAK_LOG, LEAVES_OAK, 5, false);
        else if (tree[2] == 1)
            roundTree(blocks, tree[0], 0, tree[1], BIRCH_LOG, LEAVES_BIRCH, 6, false);
        else
            cherryTree(blocks, tree[0], 0, tree[1], 7u);
        commit(g, clear, blocks);
    }
    // A display of the special materials (Materials.h) at the north edge of
    // the editing ground, facing it: each on a stone brick stand, as a block
    // game's players show their blocks off.
    const int shown[] = {GOLD_BLOCK, IRON_BLOCK, DIAMOND_BLOCK, CRYSTAL, WINDOW, ICE, SNOW, MAGMA};
    for (int i = 0; i < 8; ++i)
    {
        const int bx = -11 + 3 * i;
        g.put(bx, 0, kShowcaseZ, STONE_BRICKS);
        g.put(bx, 1, kShowcaseZ, shown[i]);
    }
    // ... on a floor of polished ice, which mirrors them (and the sky)
    for (int bx = -13; bx <= 12; ++bx)
        for (int bz = kShowcaseZ - 1; bz <= kShowcaseZ + 3; ++bz)
            g.put(bx, -1, bz, ICE);
    spreadSky(g);
    // grass and flowers outside the middle, where the track is edited
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float cx = centerOf(bx), cz = centerOf(bz);
            if (!onFlatIsland(bx, bz) || cx * cx + cz * cz < 68.0f * 68.0f ||
                g.get(bx, 0, bz) != AIR || g.get(bx, -1, bz) != GRASS)
                continue;
            const unsigned int h = hash(bx, bz, 89u);
            const int kinds[4] = {POPPY, DANDELION, CORNFLOWER, TULIP};
            if (h % 17u == 0)
                g.plant[Grid::index(bx, 0, bz)] = static_cast<unsigned char>(kinds[(h >> 8) % 4u]);
            else if (h % 4u == 0)
                g.plant[Grid::index(bx, 0, bz)] = TALL_GRASS;
        }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *sceneryStamp()
{
    return __DATE__ " " __TIME__;
}

std::string buildStamps()
{
    std::string all;
    for (const char *stamp :
         {gridStamp(), shapeStamp(), terrainStamp(), villageStamp(), buildingsStamp(), treesStamp(),
          plantsStamp(), lightStamp(), sceneryStamp(), canyonStamp(), CanyonShape::buildStamp(),
          parkStamp()})
        all += (all.empty() ? "" : " | ") + std::string(stamp);
    return all;
}

} // namespace Land
