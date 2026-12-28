/************************************************************************
     File:        LandStorm.cpp

     Comment:     Builds the lighthouse island (StormIsle.h) of Light the
                  Archipelago: meadows and wind-bent spruces round a rocky crag
                  with the lighthouse on it, the keeper's cottage and the old
                  station below, and what is left of the pier the line once
                  came in by. No OpenGL here. See LandBuild.h.

*************************************************************************/

#include <cmath>
#include <stdlib.h>
#include <vector>

#include "LandBuild.h"
#include "LandGrid.h"
#include "Mobs.h"
#include "PixelArt.h"
#include "StormIsle.h"

namespace Land
{

using PixelArt::hash;

namespace
{
void stormTerrain(Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const float d = StormIsle::inland(x, z);
            if (d <= 0.0f)
                continue;
            const int top = blockOf(StormIsle::ground(x, z));
            const float rock = StormIsle::rock(x, z);
            float steep = 0.0f; // the most it falls to a column beside it
            for (const auto &way : kFacing)
                steep =
                    fmaxf(steep, static_cast<float>(top) -
                                     StormIsle::ground(x + static_cast<float>(way[0]) * kBlock,
                                                       z + static_cast<float>(way[1]) * kBlock) /
                                         kBlock);
            const unsigned int h = hash(bx, bz, 821u);
            const bool beach = d < 11.0f + 5.0f * valueNoise(x * 0.06f, z * 0.06f, 823u);
            const bool bare = steep > 2.2f || (rock > 0.5f && steep > 1.4f) ||
                              rock * 10.0f > 6.0f + static_cast<float>(h % 5u);
            for (int j = kMinY; j <= top; ++j)
            {
                int b = STONE;
                const unsigned int r = hash(bx * 5 + j, bz, 825u) % 12u;
                if (bare)
                    b = r < 2u ? COBBLE : (r == 2u ? MOSSY : (r == 3u ? GRAVEL : STONE));
                else if (beach)
                    b = j > top - 3 ? (h % 17u == 0u ? GRAVEL : SAND) : STONE;
                else if (j == top)
                    b = GRASS;
                else if (j > top - 3)
                    b = DIRT;
                g.put(bx, j, bz, b);
            }
            g.biome[Grid::column(bx, bz)] = static_cast<unsigned char>(bare ? CRAG : MEADOW);
        }
}

// Is the column within `radius` blocks of the middle, as a round tower has it?
bool within(int dx, int dz, float radius)
{
    return static_cast<float>(dx * dx + dz * dz) <= radius * radius;
}

// The lighthouse: a round tower four times as high as it is wide, white with
// bands of the island's sea blue, on a foot of dressed stone; a gallery, a
// lamp room of glass and a pointed cap.
void stormLighthouse(Grid &g)
{
    const int x = blockOf(StormIsle::kTowerX), z = blockOf(StormIsle::kTowerZ);
    const int floor = g.top(x, z) + 1;
    const int lamp = blockOf(StormIsle::kLampY) - 1; // the lamp room's lowest layer
    const auto disc = [&](int j, float radius, int block, float hole = -1.0f) {
        const int reach = static_cast<int>(radius) + 1;
        for (int dx = -reach; dx <= reach; ++dx)
            for (int dz = -reach; dz <= reach; ++dz)
                if (within(dx, dz, radius) && !(hole >= 0.0f && within(dx, dz, hole)))
                    g.put(x + dx, j, z + dz, block);
    };
    for (int dx = -7; dx <= 7; ++dx) // the foot goes down to the rock
        for (int dz = -7; dz <= 7; ++dz)
            if (within(dx, dz, 6.5f))
            {
                g.clearAbove(x + dx, floor - 1, z + dz);
                for (int j = floor - 1; j >= kMinY && g.get(x + dx, j, z + dz) == AIR; --j)
                    g.put(x + dx, j, z + dz, COBBLE);
            }
    disc(floor, 6.5f, STONE_BRICKS);
    disc(floor + 1, 5.5f, STONE_BRICKS);
    disc(floor + 2, 5.5f, MOSSY_BRICKS);
    const int shaft = floor + 3;
    for (int j = shaft; j < lamp - 1; ++j)
    {
        const float up = static_cast<float>(j - shaft) / static_cast<float>(lamp - 1 - shaft);
        const int band = (j - shaft) % 9;
        disc(j, 4.6f - 1.5f * up, band >= 5 && band <= 7 ? DIAMOND_BLOCK : CLAY_WHITE);
    }
    // the door looks to the station, a window over it every third band
    const int faceX = x + 3, faceZ = z - 3;
    for (int j = floor + 1; j <= floor + 5; ++j)
        for (int k = 0; k < 4; ++k)
            if (within(faceX + k - x, faceZ - k - z, 5.6f) && k > 0)
                g.put(faceX + k, j, faceZ - k, j <= floor + 3 ? AIR : STONE_BRICKS);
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
    disc(lamp - 2, 4.3f, STONE_BRICKS);
    disc(lamp - 1, 5.3f, STONE_BRICKS);
    for (int dx = -5; dx <= 5; ++dx)
        for (int dz = -5; dz <= 5; ++dz)
            if (within(dx, dz, 5.3f) && !within(dx, dz, 4.3f))
                putFence(g, x + dx, lamp, z + dz);
    for (int j = lamp; j <= lamp + 3; ++j)
        disc(j, 2.9f, WINDOW, 2.1f);
    for (int j = lamp; j <= lamp + 3; ++j)
        for (const auto &way : kFacing) // four posts between the panes
            g.put(x + way[0] * 2 + way[1] * 2, j, z + way[1] * 2 - way[0] * 2, STONE_BRICKS);
    g.put(x, lamp, z, STONE_BRICKS);
    disc(lamp + 4, 3.9f, DARK_OAK_LOG);
    disc(lamp + 5, 3.1f, DIAMOND_BLOCK);
    disc(lamp + 6, 2.3f, DIAMOND_BLOCK);
    disc(lamp + 7, 1.2f, DIAMOND_BLOCK);
    g.put(x, lamp + 8, z, DIAMOND_BLOCK);
    g.put(x, lamp + 9, z, IRON_BLOCK);
}

// A trodden way over the ground between two places.
void stormPath(Grid &g, const Clearance &clear, float x0, float z0, float x1, float z1)
{
    const float length = std::hypot(x1 - x0, z1 - z0);
    for (float at = 0.0f; at <= length; at += kBlock * 0.5f)
    {
        const float t = at / length;
        const float bend = 9.0f * sinf(t * 6.2832f) * (1.0f - t) * t * 4.0f;
        const float x = x0 + (x1 - x0) * t - (z1 - z0) / length * bend;
        const float z = z0 + (z1 - z0) * t + (x1 - x0) / length * bend;
        for (int side = 0; side < 2; ++side)
        {
            const int bx = blockOf(x) + side, bz = blockOf(z);
            if (Grid::insideColumn(bx, bz) && g.get(bx, g.top(bx, bz), bz) == GRASS)
                putPath(g, clear, bx, g.top(bx, bz), bz, false);
        }
    }
}

// What the sea has left of the old pier: pairs of posts going out from the
// beach below the station, fewer of them and lower the further out, a few
// planks still on the first.
void brokenPier(Grid &g)
{
    const float length = std::hypot(StormIsle::kStationX + 100.0f, StormIsle::kStationZ - 100.0f);
    const float wayX = 0.7071f, wayZ = -0.7071f;
    float shore = 0.0f;
    while (shore < length + 200.0f && StormIsle::inland(StormIsle::kStationX + wayX * shore,
                                                        StormIsle::kStationZ + wayZ * shore) > 0.0f)
        shore += kBlock;
    const float side = 9.0f; // beside where the new line comes in
    for (int span = 0; span < 7; ++span)
    {
        const float along = shore - 4.0f + 11.0f * static_cast<float>(span);
        for (int post = 0; post < 2; ++post)
        {
            const float across = side + 5.0f * static_cast<float>(post);
            const int bx = blockOf(StormIsle::kStationX + wayX * along - wayZ * across);
            const int bz = blockOf(StormIsle::kStationZ + wayZ * along + wayX * across);
            const unsigned int h = hash(span, post, 827u);
            if (!Grid::insideColumn(bx, bz) || (span > 1 && h % 4u == 0u))
                continue;
            const int top = 2 - span / 3 - static_cast<int>(h >> 8) % 2;
            for (int j = kMinY; j <= top; ++j)
                if (g.get(bx, j, bz) == AIR)
                    g.put(bx, j, bz, DARK_OAK_LOG);
            if (span < 3 && top >= 1)
                for (int k = 0; k < 3; ++k)
                    g.put(bx + k * (post == 0 ? 1 : -1), top + 1, bz, SPRUCE_PLANKS);
        }
    }
}

void stormTrees(Grid &g, const Clearance &clear)
{
    std::vector<Placed> blocks;
    for (int bx = kMinBX + 4; bx < kMaxBX - 4; ++bx)
        for (int bz = kMinBZ + 4; bz < kMaxBZ - 4; ++bz)
        {
            const float x = centerOf(bx), z = centerOf(bz);
            const float d = StormIsle::inland(x, z);
            const unsigned int h = hash(bx, bz, 829u);
            const float wood = valueNoise(x * 0.022f, z * 0.022f, 831u);
            if (d < 16.0f || h % 26u != 0u || wood < 0.42f)
                continue;
            const float toStation = std::hypot(x - StormIsle::kStationX, z - StormIsle::kStationZ);
            const float toTower = std::hypot(x - StormIsle::kTowerX, z - StormIsle::kTowerZ);
            // the way in from the sea stays open, so the tower shows over it
            const float in =
                (x - StormIsle::kStationX) * 0.7071f - (z - StormIsle::kStationZ) * 0.7071f;
            const float beside =
                fabsf((x - StormIsle::kStationX) * 0.7071f + (z - StormIsle::kStationZ) * 0.7071f);
            const int top = g.top(bx, bz);
            if (toStation < 32.0f || toTower < 24.0f || (in > 0.0f && beside < 24.0f) ||
                g.get(bx, top, bz) != GRASS || crowded(g, bx, top + 1, bz, 2))
                continue;
            blocks.clear();
            if ((h >> 6) % 5u < 3u)
                spruce(blocks, bx, top + 1, bz, 6 + static_cast<int>((h >> 10) % 4u), 1);
            else
                roundTree(blocks, bx, top + 1, bz, BIRCH_LOG, LEAVES_BIRCH,
                          5 + static_cast<int>((h >> 10) % 2u), false);
            commit(g, clear, blocks);
        }
}

// Sheep and goats on the meadows, more round the station.
void stormAnimals(const Grid &g, Extras &extras)
{
    for (unsigned int n = 0; n < 60u && extras.animals.size() < 14u; ++n)
    {
        const float turn = 2.39996f * static_cast<float>(n);
        const float out = 24.0f + 1.5f * static_cast<float>(n);
        Animal a;
        a.x = StormIsle::kStationX + out * cosf(turn);
        a.z = StormIsle::kStationZ + out * sinf(turn);
        const int bx = blockOf(a.x), bz = blockOf(a.z), top = g.top(bx, bz);
        bool level = StormIsle::inland(a.x, a.z) > 18.0f;
        for (int dx = -3; dx <= 3 && level; ++dx)
            for (int dz = -3; dz <= 3 && level; ++dz)
                level = abs(g.top(bx + dx, bz + dz) - top) <= 1 &&
                        g.get(bx + dx, g.top(bx + dx, bz + dz), bz + dz) == GRASS;
        if (!level)
            continue;
        const int kinds[] = {Mobs::SHEEP, Mobs::GOAT, Mobs::SHEEP, Mobs::CHICKEN};
        a.kind = kinds[extras.animals.size() % 4u];
        a.phase = turn;
        extras.animals.push_back(a);
    }
}
} // namespace

void buildStorm(Grid &g, Extras &extras, const BuildProgress &progress)
{
    const Clearance clear; // (no ride is laid here yet)
    stormTerrain(g);
    if (!progress.at(0.2f))
        return;
    stormLighthouse(g);
    // the keeper's cottage, beside the way up to the tower
    const int hx = blockOf(-20.0f), hz = blockOf(-14.0f);
    buildHouse(g, hx, hz, hx + 6, hz + 4, g.top(hx + 3, hz + 2) + 1, true);
    stormPath(g, clear, StormIsle::kStationX, StormIsle::kStationZ, StormIsle::kTowerX + 14.0f,
              StormIsle::kTowerZ - 14.0f);
    stormPath(g, clear, StormIsle::kStationX, StormIsle::kStationZ, StormIsle::kStationX + 70.0f,
              StormIsle::kStationZ - 70.0f);
    brokenPier(g);
    for (const auto &post : {std::pair<float, float>{12.0f, -30.0f}, {30.0f, -10.0f}, {4.0f, 4.0f}})
    {
        const int bx = blockOf(post.first), bz = blockOf(post.second);
        buildLampPost(g, bx, bz, g.top(bx, bz) + 1);
    }
    stormTrees(g, clear);
    if (!progress.at(0.5f))
        return;
    spreadSky(g);
    plantFlowers(g, clear, extras);
    spreadGlow(g);
    stormAnimals(g, extras);
    extras.landmarks.push_back("storm lighthouse");
    progress.at(1.0f);
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *stormStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
