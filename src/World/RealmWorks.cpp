/************************************************************************
     File:        RealmWorks.cpp

     Comment:     The blocks of what one works by hand on the old railway
                  (WorkPlaces.h): the signal cabin by the brook, the pier of the
                  swing bridge with its steps out of the water, the valve house
                  on the bed of the bay, the harbour's signal box with the stairs
                  up to it, and the crag that carries a fire. Whatever of them
                  moves is no block: MachineShapes.

*************************************************************************/
#include <algorithm>
#include <cmath>
#include <stdlib.h>
#include <utility>

#include "LandBuild.h"
#include "LandGrid.h"
#include "PixelArt.h"
#include "WorkPlaces.h"

namespace WorkPlaces
{
namespace
{
using namespace Land;

unsigned int hashOf(int x, int z, unsigned int seed)
{
    return PixelArt::hash(x, z, seed);
}

// Stone as it was laid, or what the rain has made of it.
int stone(int x, int j, int z, bool old)
{
    const unsigned int h = hashOf(x * 5 + j, z, 1501u) % 8u;
    return !old || h < 3u ? STONE_BRICKS : (h < 6u ? MOSSY_BRICKS : MOSSY);
}

void clear(Grid &g, int x0, int x1, int j0, int j1, int z0, int z1)
{
    for (int x = x0; x <= x1; ++x)
        for (int z = z0; z <= z1; ++z)
            for (int j = j0; j <= j1; ++j)
                if (g.inside(x, j, z))
                {
                    g.put(x, j, z, AIR);
                    g.plant[g.index(x, j, z)] = NO_PLANT;
                }
}

// Down to whatever ground there is, or the bed of the sea.
void stand(Grid &g, int x, int j, int z, bool old)
{
    for (; j >= g.y0 && g.get(x, j, z) == AIR; --j)
        g.put(x, j, z, stone(x, j, z, old));
}

void vine(Grid &g, int x, int j, int z, int long_)
{
    for (int k = 0; k < long_; ++k)
        if (g.inside(x, j - k, z) && g.get(x, j - k, z) == AIR &&
            g.plant[g.index(x, j - k, z)] == NO_PLANT)
            g.plant[g.index(x, j - k, z)] = VINES;
}

// On a stone foot one storey high a room of timber, open towards the line, with
// steps up to it that begin where a train stops.
void signalCabin(Grid &g, bool old)
{
    const Extent e = extentOf(BROOK_SIGNAL);
    const int x = blockOf(e.x), z = blockOf(e.z), ground = g.top(x, z);
    const int floor = ground + 3; // its boards
    clear(g, x - 4, x + 5, ground + 1, floor + 8, z - 4, z + 6);
    for (int dx = -2; dx <= 2; ++dx)
        for (int dz = -2; dz <= 2; ++dz)
        {
            const bool corner = abs(dx) == 2 && abs(dz) == 2;
            for (int j = ground + 1; j < floor; ++j)
                g.put(x + dx, j, z + dz, stone(x + dx, j, z + dz, old));
            stand(g, x + dx, ground, z + dz, old);
            g.put(x + dx, floor, z + dz, SPRUCE_PLANKS);
            const bool door = dx == 2 && dz == 0;
            for (int k = 1; k <= 4; ++k)
            {
                int b = AIR;
                if (corner)
                    b = DARK_OAK_LOG;
                else if (k == 4 && (abs(dx) == 2 || abs(dz) == 2))
                    b = SPRUCE_PLANKS;
                else if ((dz == -2 || abs(dx) == 2) && !door)
                    b = k == 2 || k == 3 ? (old && (dx + dz + k) % 3 == 0 ? AIR : WINDOW) : PLANKS;
                g.put(x + dx, floor + k, z + dz, b);
            }
            if (dz == 2 && !corner)
                putFence(g, x + dx, floor + 1, z + dz);
        }
    // its roof, wider than the walls
    for (int k = 0; k < 3; ++k)
        for (int dx = -3 + k; dx <= 3 - k; ++dx)
            for (int dz = -3 + k; dz <= 3 - k; ++dz)
                if (!(old && k > 0 && dx < 0 && dz < 1 && hashOf(dx, dz, 1503u) % 3u != 0u))
                    g.put(x + dx, floor + 5 + k, z + dz, k == 0 ? DARK_OAK_LOG : CLAY_RED);
    putLamp(g, x - 1, floor + 4, z);
    // the steps, beside the wall
    for (int k = 1; k <= 3; ++k)
    {
        const int sz = z + 3 - k;
        for (int j = ground + 1; j <= ground + k; ++j)
            g.put(x + 3, j, sz, stone(x + 3, j, sz, old));
        stand(g, x + 3, ground, sz, old);
    }
    if (old)
    {
        vine(g, x - 3, floor + 4, z - 1, 5);
        vine(g, x - 3, floor + 4, z, 3);
        vine(g, x, floor + 4, z - 3, 6);
        vine(g, x + 1, floor + 4, z - 3, 4);
    }
}

// Old and overgrown, but no tree nearer than a crown is wide.
void brookLane(Grid &g, bool old)
{
    if (!old)
        return;
    const Extent lane = extentOf(BROOK_LANE), cabin = extentOf(BROOK_SIGNAL);
    const RealmRails::Line &ring = RealmRails::lines()[RealmRails::RING];
    const int last = obstacle(BROOK_SIGNAL).point;
    for (int x = blockOf(lane.x) - lane.half; x <= blockOf(lane.x) + lane.half; ++x)
        for (int z = blockOf(lane.z) - lane.half; z <= blockOf(lane.z) + lane.half; ++z)
        {
            const int top = g.top(x, z) + 1;
            if ((abs(x - blockOf(cabin.x)) <= cabin.half + 1 &&
                 abs(z - blockOf(cabin.z)) <= cabin.half + 1) ||
                !g.inside(x, top, z) || g.get(x, top, z) != AIR || g.get(x, top - 1, z) != GRASS)
                continue;
            float off = 1.0e9f;
            for (int point = last - 14; point < last; ++point)
            {
                const Point a = RealmRails::at(ring, point), b = RealmRails::at(ring, point + 1);
                const float dx = b.x - a.x, dz = b.z - a.z;
                const float t =
                    (std::min)(1.0f, (std::max)(0.0f, ((centerOf(x) - a.x) * dx +
                                                       (centerOf(z) - a.z) * dz) /
                                                          (std::max)(0.01f, dx * dx + dz * dz)));
                off = (std::min)(off, std::hypot(a.x + dx * t - centerOf(x),
                                                 a.z + dz * t - centerOf(z)));
            }
            const unsigned int h = hashOf(x, z, 1507u) % 23u;
            if (off > 5.0f && off < 21.0f)
                g.plant[g.index(x, top, z)] =
                    h == 0u ? OXEYE : (h == 1u ? CORNFLOWER : (h < 6u ? FERN : TALL_GRASS));
        }
}

// Eight-sided, up to a little over the water; on three sides steps down into it.
void swingPier(Grid &g, bool old)
{
    const Extent e = extentOf(SWING_BRIDGE);
    const int x = blockOf(e.x), z = blockOf(e.z);
    const int top = static_cast<int>(lroundf(kPierTop / kBlock)) - 1;
    for (int dx = -7; dx <= 7; ++dx)
        for (int dz = -7; dz <= 7; ++dz)
        {
            const int ax = abs(dx), az = abs(dz);
            int high = -1000;
            if (ax <= 4 && az <= 4 && ax + az <= 6)
                high = top;
            else if ((az <= 1 && ax > 4) || (ax <= 1 && dz > 4))
                high = top - ((std::max)(ax, az) - 4);
            // a foot spread out on the bed
            else if (ax + az <= 9)
                high = -8;
            if (high < -999)
                continue;
            for (int j = high; j >= g.y0 && g.get(x + dx, j, z + dz) == AIR; --j)
                g.put(x + dx, j, z + dz,
                      j == top && ax + az > 4 && ax <= 4 && az <= 4
                          ? CLAY_GREY
                          : stone(x + dx, j, z + dz, old));
            if (high == top && ax <= 1 && az <= 1)
                g.put(x + dx, top, z + dz, IRON_BLOCK);
        }
    if (old)
        for (const auto &[dx, dz] : {std::pair<int, int>{-5, 3}, {-5, 2}, {2, -5}, {3, -5}})
            vine(g, x + dx, top, z + dz, 3);
}

// A house of stone on the sea bed: a door towards the open bay, a hole in its
// roof, and at one corner an iron pipe that comes out of the water.
void valveHouse(Grid &g, bool old)
{
    const Extent e = extentOf(SEA_GATE);
    const int x = blockOf(e.x), z = blockOf(e.z), floor = g.top(x, z) + 1;
    clear(g, x - 3, x + 3, floor, floor + 7, z - 3, z + 3);
    for (int dx = -3; dx <= 3; ++dx)
        for (int dz = -3; dz <= 3; ++dz)
        {
            const int ax = abs(dx), az = abs(dz);
            const bool wall = ax == 3 || az == 3, corner = ax == 3 && az == 3;
            stand(g, x + dx, floor - 1, z + dz, old);
            g.put(x + dx, floor, z + dz, (dx + dz) % 2 == 0 ? STONE_BRICKS : CLAY_GREY);
            for (int k = 1; k <= 5; ++k)
            {
                const bool door = dz == 3 && ax <= 1 && k <= 3;
                const bool window =
                    (ax == 3 && az <= 1 && (k == 2 || k == 3)) || (dz == -3 && ax <= 1 && k == 4);
                if (wall && !door && !window)
                    g.put(x + dx, floor + k, z + dz,
                          corner ? CLAY_GREY : stone(x + dx, floor + k, z + dz, old));
            }
            // the roof, and what has fallen of it
            if (!(ax <= 1 && dz >= 0 && dz <= 2))
                g.put(x + dx, floor + 6, z + dz, wall ? CLAY_GREY : stone(dx, 6, dz, old));
        }
    if (old)
        for (const auto &[dx, dz] : {std::pair<int, int>{5, 4}, {-4, 5}, {-5, -2}})
        {
            g.put(x + dx, g.top(x + dx, z + dz) + 1, z + dz, MOSSY_BRICKS);
            g.put(x + dx + 1, g.top(x + dx + 1, z + dz) + 1, z + dz, MOSSY);
        }
    for (int j = floor + 1; j <= 1; ++j)
        g.put(x + 3, j, z - 3, j >= -2 || (j - floor) % 4 == 0 ? IRON_BLOCK : CLAY_GREY);
}

// Stairs round the inside of a tower on the platform's end, a gallery from
// there over the tracks and the box in the middle of it, over the main line.
void signalBox(Grid &g, bool old)
{
    const Box &box = harbourBox();
    const int floor = box.floor, z = box.z, tx = box.towerX;
    // the tower: walls of seven blocks, five within
    for (int dx = -3; dx <= 3; ++dx)
        for (int dz = -3; dz <= 3; ++dz)
        {
            const int bx = tx + dx, bz = z + dz;
            const bool wall = abs(dx) == 3 || abs(dz) == 3, corner = abs(dx) == 3 && abs(dz) == 3;
            clear(g, bx, bx, box.ground, floor + 12, bz, bz);
            stand(g, bx, box.ground - 1, bz, old);
            g.put(bx, box.ground - 1, bz, STONE_BRICKS);
            if (!wall)
                continue;
            const int broken =
                old ? static_cast<int>(hashOf(bx * 3, bz * 3, 1505u) % 3u) - (dx < 0 ? 0 : 1) : 0;
            const int high = floor + 4 + (corner ? 1 : 0) + broken;
            for (int j = box.ground; j <= high; ++j)
            {
                const bool door = dx == 3 && (dz == 1 || dz == 2) && j < box.ground + 3;
                const bool out = dx == 3 && dz == 0 && j >= floor && j < floor + 3;
                const bool slit =
                    !corner && (dx == 0 || dz == 0) && (j - box.ground) % 4 == 2 && j < floor;
                if (door || out)
                    continue;
                g.put(bx, j, bz,
                      slit ? (old ? AIR : WINDOW)
                           : (corner || j == floor + 4 ? CLAY_WHITE : stone(bx, j, bz, old)));
            }
        }
    constexpr int kSteps[9][2] = {{-2, 0}, {-2, -1}, {-2, -2}, {-1, -2}, {0, -2},
                                  {1, -2}, {2, -2},  {2, -1},  {2, 0}};
    for (int k = 0; k < 9; ++k)
        for (int j = box.ground; j <= box.ground + k; ++j)
            g.put(tx + kSteps[k][0], j, z + kSteps[k][1],
                  j == box.ground + k ? STONE_BRICKS
                                      : stone(tx + kSteps[k][0], j, z + kSteps[k][1], old));
    if (!old)
    {
        for (int k = 0; k < 4; ++k)
            fill(g, tx - 4 + k, tx + 4 - k, floor + 5 + k, floor + 5 + k, z - 4 + k, z + 4 - k,
                 DIAMOND_BLOCK);
        putLamp(g, tx, floor + 4, z);
    }

    // the gallery
    clear(g, tx + 4, box.x + 6, floor - 2, floor + 7, z - 3, z + 3);
    for (int x = tx + 3; x < box.x - 3; ++x)
    {
        const int off = box.x - x;
        const bool gone = old && (off == 8 || off == 9); // (one jumps)
        for (int dz = -2; dz <= 2; ++dz)
        {
            if (abs(dz) == 2)
            {
                g.put(x, floor - 1, z + dz,
                      old && hashOf(x, dz, 1507u) % 4u == 0u ? CLAY_BROWN : IRON_BLOCK);
                if (off % 2 == 0)
                    g.put(x, floor - 2, z + dz, CLAY_GREY);
                if (!(old && hashOf(x, dz, 1509u) % 3u == 0u))
                    putFence(g, x, floor, z + dz);
            }
            else if (!gone)
                g.put(x, floor - 1, z + dz, SPRUCE_PLANKS);
        }
    }
    // what carries it: between the tracks
    for (const int off : {-15, -4, 4})
        for (int dz = -1; dz <= 1; dz += 2)
        {
            clear(g, box.x + off, box.x + off, box.ground, floor - 2, z + dz, z + dz);
            for (int j = box.ground; j < floor; ++j)
                g.put(box.x + off, j, z + dz,
                      j == box.ground || j == floor - 1 ? CLAY_WHITE : IRON_BLOCK);
        }
    // the box
    for (int dx = -4; dx <= 4; ++dx)
        for (int dz = -3; dz <= 3; ++dz)
        {
            const int x = box.x + dx, bz = z + dz;
            const bool rim = abs(dx) == 4 || abs(dz) == 3, corner = abs(dx) == 4 && abs(dz) == 3;
            g.put(x, floor - 1, bz, rim ? CLAY_WHITE : SPRUCE_PLANKS);
            if (rim && !corner)
                g.put(x, floor - 2, bz, CLAY_GREY);
            for (int k = 0; k < 4; ++k)
            {
                if (!rim)
                    continue;
                const bool door = dx == -4 && abs(dz) <= 1 && k < 3;
                // (over the levers it is open: that way are the gates)
                const bool sees = dz == -3 && abs(dx) <= 2 && (k == 1 || k == 2);
                int b = corner ? DARK_OAK_LOG : k == 0 || k == 3 ? CLAY_WHITE : WINDOW;
                if (old && b == WINDOW && hashOf(x * 3 + k, bz, 1511u) % 3u != 0u)
                    b = AIR;
                g.put(x, floor + k, bz, door || sees ? AIR : b);
            }
        }
    for (int k = 0; k < 3; ++k)
        for (int dx = -5 + k; dx <= 5 - k; ++dx)
            for (int dz = -4 + k; dz <= 4 - k; ++dz)
                if (!(old && dx > 1 && dz > -1 && hashOf(dx, dz + 7 * k, 1513u) % 3u != 0u))
                    g.put(box.x + dx, floor + 4 + k, z + dz, k == 0 ? DARK_OAK_LOG : DIAMOND_BLOCK);
    putLamp(g, box.x + 2, floor + 3, z);
    if (old)
        for (int i = 0; i < 9; ++i)
        {
            const int x = tx + 5 + 3 * i;
            if (x < box.x - 5)
                vine(g, x, floor - 2, z + (i % 2 == 0 ? 3 : -3),
                     2 + static_cast<int>(hashOf(i, 3, 1515u) % 4u));
        }
}

// A needle of rock with room on its top for one who comes down out of the air,
// and stone posts for the fires between it and the line.
void beaconCrag(Grid &g, bool old)
{
    const Crag &at = crag();
    for (int j = at.foot - 4; j < at.floor; ++j)
    {
        const float up = static_cast<float>(j - at.foot) / static_cast<float>(at.floor - at.foot);
        // (thinner in the middle: nobody climbs over the lip)
        const float wide = 8.6f - 8.0f * up + 4.6f * up * up;
        for (int dx = -10; dx <= 10; ++dx)
            for (int dz = -10; dz <= 10; ++dz)
            {
                const float rough = 0.7f * valueNoise(static_cast<float>(at.x + dx) * 0.3f +
                                                          static_cast<float>(j) * 0.11f,
                                                      static_cast<float>(at.z + dz) * 0.3f, 1517u);
                const float r = std::hypot(static_cast<float>(dx), static_cast<float>(dz));
                const float edge = j >= at.floor - 2 ? 5.7f : wide + rough;
                if (r > edge)
                    continue;
                const unsigned int h = hashOf((at.x + dx) * 3 + j / 3, at.z + dz, 1519u) % 9u;
                const bool top = j == at.floor - 1;
                g.put(at.x + dx, j, at.z + dz,
                      top ? (r < 3.6f ? stone(dx, j, dz, old) : (h < 5u ? GRASS : MOSSY))
                          : (h < 6u ? STONE : (h < 8u ? COBBLE : MOSSY)));
            }
    }
    // a wall round part of the top, and what hangs from its lip
    for (int i = 0; i < 12; ++i)
    {
        const float a = 0.5236f * static_cast<float>(i);
        const int bx = at.x + static_cast<int>(lroundf(5.0f * cosf(a))),
                  bz = at.z + static_cast<int>(lroundf(5.0f * sinf(a)));
        if (i % 3 == 0 && g.get(bx, at.floor - 1, bz) != AIR)
            g.put(bx, at.floor, bz, stone(bx, at.floor, bz, old));
        const int hx = at.x + static_cast<int>(lroundf(6.4f * cosf(a))),
                  hz = at.z + static_cast<int>(lroundf(6.4f * sinf(a)));
        vine(g, hx, at.floor - 1, hz, 3 + static_cast<int>(hashOf(i, 1, 1521u) % 7u));
    }
    for (const Point &post : beacons())
    {
        const int bx = blockOf(post.x), bz = blockOf(post.z);
        const int ground = static_cast<int>(lroundf(post.y / kBlock)) - 1;
        clear(g, bx - 1, bx + 1, ground + 1, ground + 10, bz - 1, bz + 1);
        for (int j = ground + 1; j <= ground + 3; ++j)
            g.put(bx, j, bz, stone(bx, j, bz, old));
        stand(g, bx, ground, bz, old);
    }
}

//************************************************************************
//
// * Boards to stand on at a yard's points, on posts where the ground falls away
//========================================================================
void pointsBoards(Grid &g, int yard, bool old)
{
    const Control &lever = pointsLever(yard);
    const int j = static_cast<int>(lroundf(lever.at.y / kBlock)) - 1;
    // round where one stands, but not on the bed of the rails
    const float cx = lever.at.x - 1.4f * cosf(lever.way), cz = lever.at.z - 1.4f * sinf(lever.way);
    const int bx = blockOf(cx), bz = blockOf(cz);
    for (int x = bx - 2; x <= bx + 2; ++x)
        for (int z = bz - 2; z <= bz + 2; ++z)
        {
            const float dx = centerOf(x) - lever.at.x, dz = centerOf(z) - lever.at.z;
            const float ahead = dx * cosf(lever.way) + dz * sinf(lever.way),
                        aside = fabsf(dz * cosf(lever.way) - dx * sinf(lever.way));
            if (ahead > 1.3f || ahead < -5.0f || aside > 4.2f)
                continue;
            clear(g, x, x, j + 1, j + 4, z, z);
            const bool rim = ahead < -3.2f || aside > 2.6f;
            stand(g, x, j - 1, z, old);
            g.put(x, j, z, rim && old && hashOf(x, z, 1531u) % 3u == 0u ? MOSSY : SPRUCE_PLANKS);
        }
}
} // namespace

void build(Land::Grid &g, int work, bool old)
{
    switch (work)
    {
    case BROOK_SIGNAL:
        signalCabin(g, old);
        break;
    case BROOK_LANE:
        brookLane(g, old);
        break;
    case SWING_BRIDGE:
        swingPier(g, old);
        break;
    case SEA_GATE:
        valveHouse(g, old);
        break;
    case HARBOUR_BOX:
        signalBox(g, old);
        break;
    case BEACON_GATE:
        beaconCrag(g, old);
        break;
    case GLIMMER_CAR:
    case HARBOUR_CAR:
    case SPRINGS_CAR:
        pointsBoards(g, work - GLIMMER_CAR, old);
        break;
    default:
        break;
    }
}

const char *blocksStamp()
{
    return __DATE__ " " __TIME__;
}
} // namespace WorkPlaces
