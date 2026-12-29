/************************************************************************
     File:        LandPlants.cpp

     Comment:     What grows and lives where: the forests, the flowers, the cherry
                  lake, the ice spikes, the hoodoos, the swamp, and the animals.
                  See LandBuild.h.

*************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <vector>

#include "LandBuild.h"
#include "LandGrid.h"
#include "LandShape.h"
#include "Mobs.h"
#include "OceanWorld.h"
#include "PixelArt.h"
#include "WorldShape.h"

namespace Land
{

using PixelArt::hash;

bool openGround(const Grid &g, int bx, int bz, int radius, int biome, int &low, int &high)
{
    low = kMaxY + 1;
    high = kMinY - 1;
    for (int x = bx - radius; x <= bx + radius; ++x)
        for (int z = bz - radius; z <= bz + radius; ++z)
        {
            if (!Grid::insideColumn(x, z) || !onIsland(x, z))
                return false;
            const int here = g.biome[Grid::column(x, z)];
            if (biome >= 0 ? here != biome : (here != ALPINE && here != MEADOW))
                return false;
            const int top = g.top(x, z);
            const int b = g.get(x, top, z);
            if (b != GRASS && b != DIRT && b != SNOWY_DIRT)
                return false;
            low = top < low ? top : low;
            high = top > high ? top : high;
        }
    return true;
}

bool roomForRound(const Clearance &clear, int bx, int bz, int radius, int j0, int j1)
{
    for (int x = bx - radius; x <= bx + radius; ++x)
        for (int z = bz - radius; z <= bz + radius; ++z)
            if ((x - bx) * (x - bx) + (z - bz) * (z - bz) <= radius * radius)
                for (int j = j0; j <= j1; ++j)
                    if (clear.blocks(x, j, z))
                        return false;
    return true;
}

bool openMeadow(const Grid &g, int bx, int bz, int radius, int &low, int &high)
{
    return openGround(g, bx, bz, radius, MEADOW, low, high);
}

bool seenFromRide(const Clearance &clear, int bx, int bz, int from, int to)
{
    for (int r = from; r <= to; r += 3)
        for (int k = 0; k < 16; ++k)
        {
            const float a = static_cast<float>(k) * 0.3927f;
            const int x = bx + static_cast<int>(cosf(a) * static_cast<float>(r));
            const int z = bz + static_cast<int>(sinf(a) * static_cast<float>(r));
            if (Grid::insideColumn(x, z) && clear.nearHigh[Grid::column(x, z)] > -1.0e8f)
                return true;
        }
    return false;
}

void buildLake(Grid &g, const Clearance &clear, Extras &extras)
{
    const int radius = 10;
    int bestX = 0, bestZ = 0, bestLevel = 0, bestScore = 1 << 30;
    for (int bx = kMinBX + radius + 4; bx < kMaxBX - radius - 4; bx += 4)
        for (int bz = kMinBZ + radius + 4; bz < kMaxBZ - radius - 4; bz += 4)
        {
            const float vx = centerOf(bx) - kVillageX, vz = centerOf(bz) - kVillageZ;
            if (vx * vx + vz * vz < (kVillageRadius + 40.0f) * (kVillageRadius + 40.0f))
                continue;
            int low, high;
            if (!openMeadow(g, bx, bz, radius + 3, low, high) || high - low > 8 || low < 0)
                continue;
            const int score = (high - low) * 10;
            if (score >= bestScore || !seenFromRide(clear, bx, bz, radius + 8, radius + 22))
                continue;
            // the lake and its banks, and three blocks more (water keeps six
            // units from the track), clear of the train: a round area
            if (!roomForRound(clear, bx, bz, radius + 5, low - 3, high + 6))
                continue;
            bestScore = score;
            bestX = bx;
            bestZ = bz;
            bestLevel = low; // every column round it reaches this layer: no spilling
        }
    if (bestScore == 1 << 30)
        return;

    const int level = bestLevel;
    extras.grove[0] = centerOf(bestX);
    extras.grove[1] = static_cast<float>(level + 1) * kBlock;
    extras.grove[2] = centerOf(bestZ);
    extras.hasGrove = true;
    for (int x = bestX - radius - 2; x <= bestX + radius + 2; ++x)
        for (int z = bestZ - radius - 2; z <= bestZ + radius + 2; ++z)
        {
            const float dx = static_cast<float>(x - bestX), dz = static_cast<float>(z - bestZ);
            // a round lake whose shore wanders a little
            const float d = sqrtf(dx * dx + dz * dz) + (lattice(x, z, 471u) - 0.5f) * 2.0f;
            if (d > static_cast<float>(radius) + 2.0f)
                continue;
            if (d > static_cast<float>(radius))
            {
                // the sandy bank, a block above the water
                g.clearAbove(x, level + 1, z);
                g.put(x, level + 1, z, SAND);
                continue;
            }
            const int deep = d < static_cast<float>(radius) * 0.5f ? 2 : 1;
            g.clearAbove(x, level, z);
            for (int k = 0; k < deep; ++k)
                g.put(x, level - k, z, WATER);
            g.put(x, level - deep, z, hash(x, z, 473u) % 3u == 0 ? GRAVEL : SAND);
        }
    // the island and its tree
    for (int x = bestX - 2; x <= bestX + 2; ++x)
        for (int z = bestZ - 2; z <= bestZ + 2; ++z)
            if (abs(x - bestX) + abs(z - bestZ) <= 3)
                g.put(x, level + 1, z, abs(x - bestX) + abs(z - bestZ) <= 1 ? GRASS : SAND);
    std::vector<Placed> tree;
    cherryTree(tree, bestX, level + 2, bestZ, 5u);
    commit(g, clear, tree);
    // the jetty from the south bank
    for (int z = bestZ + radius + 1; z >= bestZ + radius - 5; --z)
    {
        g.put(bestX + 6, level + 1, z, PLANKS);
        if (z % 2 == 0)
            g.put(bestX + 6, level, z, OAK_LOG);
    }
    putLamp(g, bestX + 6, level + 2, bestZ + radius - 5);
}

void buildIceSpikes(Grid &g, const Clearance &clear)
{
    std::vector<Placed> spike;
    for (int bx = kMinBX + 2; bx < kMaxBX - 2; ++bx)
        for (int bz = kMinBZ + 2; bz < kMaxBZ - 2; ++bz)
        {
            // few of them, and only on level snow: on the slopes they stood
            // out like rows of glass pillars
            if (g.biome[Grid::column(bx, bz)] != ALPINE || hash(bx, bz, 481u) % 240u != 0)
                continue;
            const int top = g.top(bx, bz);
            if (g.get(bx, top, bz) != SNOW || top + 16 > kMaxY)
                continue;
            bool level = true;
            for (int k = 0; k < 4 && level; ++k)
                level = abs(g.top(bx + (k == 0 ? 2 : (k == 1 ? -2 : 0)),
                                  bz + (k == 2 ? 2 : (k == 3 ? -2 : 0))) -
                            top) <= 1;
            if (!level)
                continue;
            const int height = 5 + static_cast<int>(hash(bx, bz, 483u) % 10u);
            const bool thick = height > 9;
            spike.clear();
            for (int k = 1; k <= height; ++k)
            {
                spike.push_back(Placed{bx, top + k, bz, ICE});
                if (thick && k <= height / 2)
                {
                    spike.push_back(Placed{bx + 1, top + k, bz, ICE});
                    spike.push_back(Placed{bx, top + k, bz + 1, ICE});
                    spike.push_back(Placed{bx + 1, top + k, bz + 1, ICE});
                }
                else if (k <= height * 3 / 4 && k % 2 == 0)
                    spike.push_back(Placed{bx + 1, top + k, bz, ICE});
            }
            commit(g, clear, spike);
        }
}

void buildHoodoos(Grid &g, const Clearance &clear)
{
    std::vector<Placed> pillar;
    for (int bx = kMinBX + 2; bx < kMaxBX - 2; ++bx)
        for (int bz = kMinBZ + 2; bz < kMaxBZ - 2; ++bz)
        {
            if (g.biome[Grid::column(bx, bz)] != MESA || hash(bx, bz, 491u) % 90u != 0)
                continue;
            const int top = g.top(bx, bz);
            const int b = g.get(bx, top, bz);
            if (top < 4 || top + 16 > kMaxY ||
                (b != RED_SAND && b != CLAY_RED && b != CLAY_ORANGE && b != CLAY_YELLOW &&
                 b != CLAY_WHITE && b != CLAY_BROWN && b != CLAY_GREY))
                continue;
            const int height = 7 + static_cast<int>(hash(bx, bz, 493u) % 9u);
            pillar.clear();
            for (int k = 1; k <= height; ++k)
            {
                // three wide at the foot, two up the middle, one at the top
                const int band = clayBand(top + k);
                const int half = k <= height * 2 / 5 ? 1 : 0;
                const int extra = k <= height * 3 / 4 ? 1 : 0;
                for (int dx = -half; dx <= half + (half == 0 ? extra : 0); ++dx)
                    for (int dz = -half; dz <= half + (half == 0 ? extra : 0); ++dz)
                        pillar.push_back(Placed{bx + dx, top + k, bz + dz, band});
            }
            // the harder cap, a little wider than the neck
            for (int dx = 0; dx <= 1; ++dx)
                for (int dz = 0; dz <= 1; ++dz)
                    pillar.push_back(Placed{bx + dx, top + height + 1, bz + dz, CLAY_BROWN});
            commit(g, clear, pillar);
        }
}

void buildSwampWater(Grid &g, const std::vector<unsigned char> &zone)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            if (g.biome[Grid::column(bx, bz)] != MANGROVE)
                continue;
            const float cx = centerOf(bx), cz = centerOf(bz);
            const int top = g.top(bx, bz);
            if (g.get(bx, top, bz) != MUD)
                continue;
            const bool pool = WorldShape::inlandNorthEast(cx, cz) >= 4.0f &&
                              valueNoise(cx * 0.06f, cz * 0.06f, 721u) >= 0.48f && top <= 1 &&
                              !zone[Grid::index(bx, 0, bz)] && !zone[Grid::index(bx, -1, bz)];
            if (!pool)
            {
                // the mud round the pools comes up to their surface, so the
                // still water has nowhere to run
                for (int j = top + 1; j <= 0; ++j)
                    if (!g.carved[Grid::index(bx, j, bz)])
                        g.put(bx, j, bz, MUD);
                continue;
            }
            g.clearAbove(bx, -1, bz);
            g.put(bx, -1, bz, MUD);
            g.put(bx, 0, bz, WATER);
        }
}

namespace
{
// The north-east land's growth: mangroves standing in the swamp, and on
// the hills a bamboo jungle, dense in thickets, with a few tall broadleaf
// trees hung with vines.
// How far round the temple's middle the jungle is cleared, in blocks.
const int kTempleClearing = 17;
} // namespace

void plantNorthEast(Grid &g, const Clearance &clear, const Extras &extras)
{
    // the canes' tops, for their leaves once every cane has grown
    std::vector<Placed> caneTops;
    for (int bx = kMinBX + 5; bx < kMaxBX - 5; ++bx)
        for (int bz = kMinBZ + 5; bz < kMaxBZ - 5; ++bz)
        {
            const int biome = g.biome[Grid::column(bx, bz)];
            if (biome != MANGROVE && biome != BAMBOO_JUNGLE)
                continue;
            const int top = g.top(bx, bz);
            const int ground = g.get(bx, top, bz);
            const unsigned int h = hash(bx, bz, 741u);
            const float cx = centerOf(bx), cz = centerOf(bz);
            if (biome == MANGROVE)
            {
                if ((ground == MUD || ground == WATER) && h % 34u == 0 && top + 18 < kMaxY &&
                    !crowded(g, bx, top + 1, bz, 9))
                    mangrove(g, clear, bx, top + 1, bz, h >> 4);
                continue;
            }
            if (ground != GRASS || top + 20 > kMaxY)
                continue;
            // a clearing round the temple, its edge ragged
            if (extras.hasTemple)
            {
                const int tx = bx - extras.temple[0], tz = bz - extras.temple[1];
                const int ragged = kTempleClearing + static_cast<int>(h % 4u);
                if (tx * tx + tz * tz < ragged * ragged)
                    continue;
            }
            // thickets of bamboo with grassy clearings between them, where
            // the big trees stand, so from afar the jungle is not one green
            // roof
            const float thicket = valueNoise(cx * 0.04f, cz * 0.04f, 743u);
            if (thicket > 0.44f && h % 4u != 0)
            {
                const int height = 8 + static_cast<int>((h >> 8) % 9u);
                if (bambooCane(g, clear, bx, top + 1, bz, height))
                    caneTops.push_back(Placed{bx, top + height, bz, LEAVES_BAMBOO});
            }
            else if (h % 41u == 0 && !crowded(g, bx, top + 1, bz, 4))
            {
                std::vector<Placed> tree;
                roundTree(tree, bx, top + 1, bz, OAK_LOG, LEAVES_OAK, 9, true);
                if (commit(g, clear, tree))
                    for (int dx = -3; dx <= 3; ++dx)
                        for (int dz = -3; dz <= 3; ++dz)
                            for (int k = 1; k <= 4; ++k)
                            {
                                const int j = top + 8 - k;
                                const size_t cell = Grid::index(bx + dx, j, bz + dz);
                                if (abs(dx) + abs(dz) < 3 || hash(bx + dx, bz + dz, 745u) % 3u ||
                                    !Grid::inside(bx + dx, j, bz + dz) || g.block[cell] != AIR ||
                                    clear.blocks(bx + dx, j, bz + dz))
                                    break;
                                g.plant[cell] = VINES;
                            }
            }
        }
    for (const Placed &cane : caneTops)
        bambooCanopy(g, clear, cane.bx, cane.j, cane.bz);
}

void plantTrees(Grid &g, const Clearance &clear, const Extras &extras)
{
    // the windmill's hub, or nowhere when there is none
    const float millHub[2] = {extras.hasMill ? extras.mill[0] : 1.0e6f, extras.mill[2]};
    std::vector<Placed> blocks;
    // the giant spruces first, here and there in the spruce forest on level
    // ground (the four trunk columns on the same ground), so the smaller
    // spruces grow round them rather than leaving them no room
    for (int bx = kMinBX + 4; bx < kMaxBX - 5; ++bx)
        for (int bz = kMinBZ + 4; bz < kMaxBZ - 5; ++bz)
        {
            const unsigned int h = hash(bx, bz, 911u);
            if (h % 53u != 0u || g.biome[Grid::column(bx, bz)] != ALPINE)
                continue;
            const int top = g.top(bx, bz);
            const int ground = g.get(bx, top, bz);
            if ((ground != GRASS && ground != SNOWY_DIRT) || g.top(bx + 1, bz) != top ||
                g.top(bx, bz + 1) != top || g.top(bx + 1, bz + 1) != top ||
                !clear.roomForTree(bx, top, bz) || crowded(g, bx, top + 1, bz, 5))
                continue;
            blocks.clear();
            megaSpruce(blocks, bx, top + 1, bz, 14 + static_cast<int>((h >> 8) % 8u));
            commit(g, clear, blocks);
        }
    for (int bx = kMinBX + 1; bx < kMaxBX - 1; ++bx)
        for (int bz = kMinBZ + 1; bz < kMaxBZ - 1; ++bz)
        {
            const int top = g.top(bx, bz);
            if (top < kMinY || top + 12 > kMaxY)
                continue;
            const int ground = g.get(bx, top, bz);
            const int base = top + 1;
            if (g.get(bx, base, bz) != AIR || g.carved[Grid::index(bx, base, bz)])
                continue;
            const float cx = centerOf(bx), cz = centerOf(bz);
            const int biome = g.biome[Grid::column(bx, bz)];
            const unsigned int h = hash(bx, bz, 79u);
            const float wood = valueNoise(cx * 0.045f, cz * 0.045f, 83u);
            blocks.clear();

            if (ground == RED_SAND)
            {
                // cacti on the badlands
                if (h % 23u == 0 && !crowded(g, bx, base, bz, 1))
                    for (int k = 0; k < 2 + static_cast<int>((h >> 8) % 2u); ++k)
                        blocks.push_back(Placed{bx, base + k, bz, CACTUS});
            }
            else if (biome == BAMBOO_JUNGLE || biome == MANGROVE)
                continue; // plantNorthEast()
            else if (ground == GRASS || ground == SNOWY_DIRT)
            {
                if (!clear.roomForTree(bx, top, bz))
                    continue;
                // nothing tall where the windmill's sails turn (their tips
                // 11.4 from the hub, and a crown two blocks round its trunk)
                const float millX = cx - millHub[0], millZ = cz - millHub[1];
                if (millX * millX + millZ * millZ < 20.0f * 20.0f)
                    continue;
                const float gx = cx - extras.grove[0], gz = cz - extras.grove[2];
                const bool grove =
                    extras.hasGrove && gx * gx + gz * gz < kGroveRadius * kGroveRadius;
                const float mx = cx - extras.meadow[0], mz = cz - extras.meadow[1];
                const bool flowerMeadow =
                    extras.hasMeadow && mx * mx + mz * mz < kMeadowRadius * kMeadowRadius;
                if (grove && biome == MEADOW)
                {
                    // the cherry grove: blossom trees close together
                    if (h % 9u == 0 && !crowded(g, bx, base, bz, 3))
                    {
                        cherryTree(blocks, bx, base, bz, h >> 6);
                        commit(g, clear, blocks);
                    }
                    continue;
                }
                if (flowerMeadow && biome == MEADOW && h % 7u != 0)
                    continue; // the flower meadow stays open
                const float villageX = cx - kVillageX, villageZ = cz - kVillageZ;
                const bool village =
                    villageX * villageX + villageZ * villageZ < kVillageRadius * kVillageRadius;
                if (biome == ALPINE || ground == SNOWY_DIRT)
                {
                    // the spruces' height follows slow stands, old growth
                    // tall and young growth short, a block or two either
                    // way from tree to tree, and shorter again in the snow
                    // near the tree line; one random height everywhere made
                    // the forest rows of the same cone
                    if (h % 5u == 0 && !crowded(g, bx, base, bz, 1))
                    {
                        const float stand = valueNoise(cx * 0.03f, cz * 0.03f, 87u);
                        const int trunk = 5 + static_cast<int>(stand * 4.99f) +
                                          static_cast<int>((h >> 8) % 3u) -
                                          (ground == SNOWY_DIRT ? 1 : 0);
                        spruce(blocks, bx, base, bz, trunk, 1 + static_cast<int>((h >> 12) % 2u));
                    }
                }
                else if (biome == CRAG || biome == VOLCANO)
                {
                    if (h % 9u == 0 && !crowded(g, bx, base, bz, 2))
                        roundTree(blocks, bx, base, bz, biome == CRAG ? OAK_LOG : BIRCH_LOG,
                                  LEAVES_AUTUMN, 4 + static_cast<int>((h >> 8) % 2u), false);
                }
                else if (cz < -76.0f * kScale && cx > 4.0f * kScale && cx < 44.0f * kScale)
                {
                    // the mushroom shore
                    if (h % 11u == 0 && !crowded(g, bx, base, bz, 2))
                        giantMushroom(blocks, bx, base, bz, 3 + static_cast<int>((h >> 8) % 3u));
                }
                else
                {
                    // woods in patches, single trees between them; cherry
                    // blossom in the middle of the island
                    const float dx = cx - 22.0f * kScale, dz = cz + 22.0f * kScale;
                    const bool blossom = dx * dx + dz * dz < 34.0f * 34.0f * kScale * kScale;
                    const unsigned int rarity = village ? 60u : (wood > 0.56f ? 6u : 34u);
                    if (h % rarity == 0 && !crowded(g, bx, base, bz, 2))
                    {
                        const unsigned int kind = (h >> 8) % 10u;
                        // deep in a wood the trees reach a block or two
                        // higher for the light than those at its edge or
                        // standing alone, so a wood rises to its middle
                        const int deep = wood > 0.56f ? static_cast<int>((wood - 0.56f) * 6.0f) : 0;
                        const int trunk = 4 + static_cast<int>((h >> 12) % 3u) + deep;
                        if (blossom && kind < 6u)
                            cherryTree(blocks, bx, base, bz, h >> 6);
                        else if (kind < 4u)
                            roundTree(blocks, bx, base, bz, BIRCH_LOG, LEAVES_BIRCH, trunk + 1,
                                      false);
                        else if (kind == 9u && wood > 0.56f)
                            bigOak(blocks, bx, base, bz, h >> 6);
                        else
                            roundTree(blocks, bx, base, bz, OAK_LOG, LEAVES_OAK, trunk, kind == 9u);
                    }
                }
            }
            if (!blocks.empty())
                commit(g, clear, blocks);
        }

    // one cherry tree on the floating island
    blocks.clear();
    cherryTree(blocks, kFloatX - 1, kFloatTop + 1, kFloatZ + 1, 2u);
    commit(g, clear, blocks);
}

void plantFlowers(Grid &g, const Clearance &clear, const Extras &extras)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            for (int j = kMinY; j < kMaxY; ++j)
            {
                const int ground = g.get(bx, j, bz);
                if (ground != GRASS && ground != RED_SAND && ground != SNOWY_DIRT)
                    continue;
                const size_t above = Grid::index(bx, j + 1, bz);
                if (g.block[above] != AIR || g.plant[above] != NO_PLANT || g.carved[above] ||
                    g.sky[above] < 13 || clear.blocks(bx, j + 1, bz))
                    continue;
                const float cx = centerOf(bx), cz = centerOf(bz);
                const unsigned int h = hash(bx * 3 + j, bz, 89u);
                int plant = NO_PLANT;
                if (ground == RED_SAND)
                    plant = h % 9u == 0 ? DEAD_BUSH : NO_PLANT;
                else if (ground == SNOWY_DIRT)
                    plant = h % 6u == 0 ? FERN : NO_PLANT;
                else if (extras.hasGrove &&
                         (cx - extras.grove[0]) * (cx - extras.grove[0]) +
                                 (cz - extras.grove[2]) * (cz - extras.grove[2]) <
                             kGroveRadius * kGroveRadius)
                    // fallen blossom under the cherry trees, with grass
                    plant = h % 5u < 3u ? PETALS : (h % 5u == 3u ? TALL_GRASS : NO_PLANT);
                else if (extras.hasMeadow &&
                         (cx - extras.meadow[0]) * (cx - extras.meadow[0]) +
                                 (cz - extras.meadow[1]) * (cz - extras.meadow[1]) <
                             kMeadowRadius * kMeadowRadius)
                {
                    // the flower meadow: a sea of flowers in drifts of colour
                    const int kinds[7] = {POPPY, DANDELION, CORNFLOWER,  TULIP,
                                          OXEYE, ALLIUM,    TULIP_ORANGE};
                    const int kind =
                        kinds[static_cast<int>(valueNoise(cx * 0.045f, cz * 0.045f, 103u) * 6.99f)];
                    plant = h % 5u < 3u ? kind : (h % 5u == 3u ? kinds[(h >> 8) % 7u] : TALL_GRASS);
                }
                else
                {
                    // flowers grow in drifts of one kind
                    const float drift = valueNoise(cx * 0.07f, cz * 0.07f, 97u);
                    const int kinds[4] = {POPPY, DANDELION, CORNFLOWER, TULIP};
                    const int kind =
                        kinds[static_cast<int>(valueNoise(cx * 0.03f, cz * 0.03f, 101u) * 3.99f) &
                              3];
                    if (drift > 0.6f && h % 3u == 0)
                        plant = kind;
                    else if (h % 19u == 0)
                        plant = kinds[(h >> 8) % 4u];
                    else if (h % 3u == 1)
                        plant = g.biome[Grid::column(bx, bz)] == ALPINE && h % 2u == 0 ? FERN
                                                                                       : TALL_GRASS;
                }
                g.plant[above] = static_cast<unsigned char>(plant);
            }
}

void placeAnimals(const Grid &g, const Clearance &clear, Extras &extras)
{
    // the first layout's spots, scaled
    const float firstSpots[][2] = {
        {-58.0f, -86.0f}, {-84.0f, -62.0f}, {-46.0f, -58.0f}, {-80.0f, -90.0f}, {-62.0f, -50.0f},
        {6.0f, -24.0f},   {34.0f, -44.0f},  {-4.0f, -6.0f},   {58.0f, -22.0f},  {44.0f, 4.0f},
        {18.0f, 6.0f},    {70.0f, -24.0f},  {-30.0f, -74.0f}, {0.0f, -84.0f}};
    std::vector<std::vector<float>> spots;
    for (const float *spot : firstSpots)
        spots.push_back({spot[0] * kScale, spot[1] * kScale});
    int count = 0;
    for (const std::vector<float> &spot : spots)
    {
        const int bx = blockOf(spot[0]), bz = blockOf(spot[1]);
        const int top = g.top(bx, bz);
        bool fine = g.get(bx, top, bz) == GRASS;
        for (int dx = -3; dx <= 3 && fine; ++dx)
            for (int dz = -3; dz <= 3 && fine; ++dz)
            {
                const int there = g.top(bx + dx, bz + dz);
                const size_t c = Grid::column(bx + dx, bz + dz);
                if (there > top + 1 || there < top - 1 || clear.nearHigh[c] > -1.0e8f)
                    fine = false;
            }
        if (!fine)
            continue;
        Animal a;
        a.x = spot[0];
        a.z = spot[1];
        a.kind = count % 3;
        a.phase = static_cast<float>(count) * 2.3f;
        extras.animals.push_back(a);
        // a companion
        a.kind = (count + 1) % 3;
        a.phase += 1.7f;
        extras.animals.push_back(a);
        ++count;
    }
}

void placeForagers(const Grid &g, std::vector<Forager> &foragers)
{
    foragers.clear();
    // The carved mask only marks terrain cuts, not open bridges. Check the
    // original ride in plan view too, allowing room for the moving head.
    const auto route = OceanWorld::rideSamples();
    auto nearRail = [&](int kind, float x, float z) {
        const float radius = kind == Mobs::PANDA ? 5.9f : kind == Mobs::STRIDER ? 6.f : 5.f;
        for (size_t k = 0; k + 2 < route.size(); k += 3)
        {
            const float dx = route[k] - x, dz = route[k + 2] - z;
            if (dx * dx + dz * dz < radius * radius)
                return true;
        }
        return false;
    };
    // Choose solid footing once, including when the world came from the disk cache.
    // Frogs also need level, unobstructed landing sites beside their home.
    auto forage = [&](int kind, float x, float z) {
        int bx = blockOf(x), bz = blockOf(z);
        for (int radius = 0; radius <= 3; ++radius)
            for (int i = bx - radius; i <= bx + radius; ++i)
                for (int j = bz - radius; j <= bz + radius; ++j)
                {
                    if (!Grid::insideColumn(i, j))
                        continue;
                    const int top = g.top(i, j);
                    const int floor = g.get(i, top, j);
                    const bool suitable =
                        kind == Mobs::STRIDER ? floor == LAVA
                        : kind == Mobs::FROG  ? floor == MUD
                        : kind == Mobs::GOAT  ? (floor == SNOW || floor == SNOWY_DIRT)
                        : kind == Mobs::PANDA
                            ? floor == GRASS
                            : (floor == GRASS || floor == SNOW || floor == SNOWY_DIRT);
                    if (!suitable)
                        continue;
                    // top() skips tree growth. Reserve both body and head space,
                    // including the separate decoration grid (bamboo, fences, snow).
                    if (kind == Mobs::STRIDER &&
                        (!Grid::inside(i, top + 3, j) || g.solid(i, top + 3, j) ||
                         g.plant[Grid::index(i, top + 3, j)] != NO_PLANT))
                        continue;
                    if (!Grid::inside(i, top + 2, j) || g.solid(i, top + 1, j) ||
                        g.solid(i, top + 2, j) || g.plant[Grid::index(i, top + 1, j)] != NO_PLANT ||
                        g.plant[Grid::index(i, top + 2, j)] != NO_PLANT)
                        continue;
                    if (kind >= Mobs::PANDA && nearRail(kind, centerOf(i), centerOf(j)))
                        continue;
                    bool taken = false;
                    for (const auto &a : foragers)
                        if (fabsf(a.x - centerOf(i)) < 4 && fabsf(a.z - centerOf(j)) < 4)
                            taken = true;
                    if (taken)
                        continue;
                    const float surface =
                        static_cast<float>(top) + (floor == LAVA ? lavaHeight(g, i, top, j) : 1.f);
                    Forager animal{centerOf(i), surface * kBlock, centerOf(j),
                                   static_cast<float>(foragers.size()) * 2.4f, kind};
                    if (kind == Mobs::FROG)
                    {
                        constexpr int dx[] = {0, 1, 0, -1}, dz[] = {1, 0, -1, 0};
                        for (int d = 0; d < 4; ++d)
                            for (int step = 1; step <= 2; ++step)
                            {
                                const int x1 = i + step * dx[d], z1 = j + step * dz[d];
                                if (!Grid::inside(x1, top + 2, z1) || g.top(x1, z1) != top ||
                                    g.get(x1, top, z1) != MUD || g.get(x1, top + 1, z1) != AIR ||
                                    g.get(x1, top + 2, z1) != AIR ||
                                    g.plant[Grid::index(x1, top + 1, z1)] != NO_PLANT ||
                                    g.plant[Grid::index(x1, top + 2, z1)] != NO_PLANT ||
                                    nearRail(kind, centerOf(x1), centerOf(z1)))
                                    break;
                                animal.reach[d] = static_cast<float>(step) * kBlock;
                            }
                    }
                    foragers.push_back(animal);
                    return;
                }
    };
    // Keep the narrow bridge clear in the rider's view, with one on each bank.
    forage(Mobs::STRIDER, 158.75f, 136.25f);
    forage(Mobs::STRIDER, 153.75f, 161.25f);
    // Stagger the two pairs along the mangrove channel.
    forage(Mobs::FROG, 397, -269);
    forage(Mobs::FROG, 372, -272);
    forage(Mobs::FROG, 357, -253);
    forage(Mobs::FROG, 332, -267);
    for (int i = 0; i < 5; ++i)
    {
        const float offset = static_cast<float>(i) * 5;
        forage(Mobs::PANDA, 342 + offset * 1.45f, -470 + offset * 0.08f);
        forage(Mobs::CHICKEN, -73 + offset * 0.6f, -208 + offset);
        forage(i % 2 != 0 ? Mobs::PIG : Mobs::COW, -34, -162 + offset);
        forage(i % 2 == 0 ? Mobs::GOAT : Mobs::SHEEP, -141 + offset, 123 - offset * 0.3f);
        forage(Mobs::CHICKEN, 345 + offset, i % 2 != 0 ? -451.0f : -455.0f);
        forage(i % 2 != 0 ? Mobs::COW : Mobs::SHEEP, 90 + offset, 237);
    }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *plantsStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
