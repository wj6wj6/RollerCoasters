/************************************************************************
     File:        LandBuildings.cpp

     Comment:     The buildings outside the village: the castle, the lighthouse,
                  the bridge, the camp in the spruce forest, the farms and the
                  jungle temple. See LandBuild.h.

*************************************************************************/

#include <math.h>
#include <stdlib.h>

#include "LandBuild.h"
#include "LandGrid.h"
#include "LandShape.h"
#include "PixelArt.h"
#include "WorldShape.h"

namespace Land
{

using PixelArt::hash;

namespace
{
// A tower: a square shaft of stone bricks on a cobble foot, mossy here and
// there, with narrow windows, a band of upside-down steps standing out
// under the eaves, a hipped roof of dark oak steps overhanging it by a
// block and a lantern on top. x0, z0: its corner; size: its width.
void buildTower(Grid &g, int x0, int z0, int size, int floor, int height)
{
    const int x1 = x0 + size - 1, z1 = z0 + size - 1;
    for (int bx = x0; bx <= x1; ++bx)
        for (int bz = z0; bz <= z1; ++bz)
            for (int j = floor; j < floor + height; ++j)
                g.put(bx, j, bz,
                      j < floor + 2
                          ? COBBLE
                          : (hash(bx * 5 + j, bz, 467u) % 7u == 0 ? MOSSY_BRICKS : STONE_BRICKS));
    // windows in the middle of each face: one where the face is odd, a
    // pair where it is even (halved rounding down, as the castle stands at
    // negative x, where / rounds towards zero and put them a block off)
    for (int j = floor + 3; j < floor + height - 1; j += 3)
        for (int m = floorHalf(x0 + x1); m <= floorHalf(x0 + x1 + 1); ++m)
        {
            const int n = z0 + (m - x0); // the same place along the z faces
            g.put(m, j, z0, WINDOW);
            g.put(m, j, z1, WINDOW);
            g.put(x0, j, n, WINDOW);
            g.put(x1, j, n, WINDOW);
        }
    // a corbel of upside-down steps round the top, the roof on it
    const int top = floor + height;
    for (int bx = x0 - 1; bx <= x1 + 1; ++bx)
        for (int bz = z0 - 1; bz <= z1 + 1; ++bz)
        {
            const bool ring = bx == x0 - 1 || bx == x1 + 1 || bz == z0 - 1 || bz == z1 + 1;
            const bool corner = (bx == x0 - 1 || bx == x1 + 1) && (bz == z0 - 1 || bz == z1 + 1);
            if (!ring || corner)
                continue;
            const int rises = bx == x0 - 1 ? 0 : (bx == x1 + 1 ? 2 : (bz == z0 - 1 ? 1 : 3));
            putStairs(g, bx, top - 1, bz, rises, STONE_BRICKS, true);
        }
    buildHipRoof(g, x0 - 1, x1 + 1, z0 - 1, z1 + 1, top, ROOF, STONE_BRICKS);
    if (size % 2 == 1)
    {
        // an odd tower has a middle: a block at the point, a lantern on it
        const int peak = top + (size + 1) / 2, mx = (x0 + x1) / 2, mz = (z0 + z1) / 2;
        g.put(mx, peak, mz, ROOF);
        g.plant[Grid::index(mx, peak, mz)] = NO_PLANT;
        putLamp(g, mx, peak + 1, mz);
    }
    else
        // an even one comes to a point of four corner steps: a lantern
        // hangs under each corner of the eaves instead
        for (int c = 0; c < 4; ++c)
            putLamp(g, c % 2 == 0 ? x0 - 1 : x1 + 1, top - 1, c < 2 ? z0 - 1 : z1 + 1);
}
} // namespace

bool buildCastle(Grid &g, const Clearance &clear, int at[2])
{
    const int width = 15, depth = 13; // x and z, in blocks
    const int cx = (kFallX0 + kFallX1) / 2;
    const int lip = g.top(cx, kFallLipZ); // the stream at the top of the fall
    int bestX = 0, bestZ = 0, bestFloor = 0, bestScore = 1 << 30;
    for (int x0 = cx - 60; x0 <= cx + 40; x0 += 2)
        for (int z0 = kFallLipZ - 50; z0 <= kFallLipZ + 24; z0 += 2)
        {
            const int x1 = x0 + width - 1, z1 = z0 + depth - 1;
            // not in the gorge or on the fall's cliff
            if (x1 >= cx - 18 && x0 <= cx + 18 && z1 >= kFallLipZ - 8)
                continue;
            int high = kMinY - 1, low = kMaxY + 1;
            bool land = true;
            for (int bx = x0; bx <= x1 && land; ++bx)
                for (int bz = z0; bz <= z1; ++bz)
                {
                    if (!onIsland(bx, bz))
                    {
                        land = false;
                        break;
                    }
                    const int top = g.top(bx, bz);
                    const int b = g.get(bx, top, bz);
                    if (b == WATER || b == LAVA)
                        land = false;
                    high = top > high ? top : high;
                    low = top < low ? top : low;
                }
            const int floor = high + 1;
            if (!land || high - low > 9 || floor <= 2 || floor > kMaxY - 28)
                continue;
            const int away = abs(x0 + width / 2 - cx) + abs(z0 + depth / 2 - kFallLipZ);
            const int score = (high - low) * 6 + abs(floor - lip) + away;
            if (score >= bestScore)
                continue;
            if (!roomForBuilding(clear, x0 - 1, x1 + 1, low, floor + 26, z0 - 1, z1 + 1))
                continue;
            bestScore = score;
            bestX = x0;
            bestZ = z0;
            bestFloor = floor;
        }
    if (bestScore == 1 << 30)
        return false;

    const int x0 = bestX, z0 = bestZ, x1 = x0 + width - 1, z1 = z0 + depth - 1;
    at[0] = x0 + width / 2;
    at[1] = z0 + depth / 2;
    const int floor = bestFloor;
    // the gate faces the fall
    const bool gateNorth = z0 + depth / 2 < kFallLipZ;
    footing(g, x0, x1, z0, z1, floor);
    for (int bx = x0; bx <= x1; ++bx)
        for (int bz = z0; bz <= z1; ++bz)
            g.put(bx, floor - 1, bz, hash(bx, bz, 461u) % 4u == 0 ? COBBLE : GRAVEL); // the court

    // the curtain wall, five high, with battlements
    const int wallTop = floor + 4;
    for (int bx = x0; bx <= x1; ++bx)
        for (int bz = z0; bz <= z1; ++bz)
        {
            const bool edge = bx == x0 || bx == x1 || bz == z0 || bz == z1;
            if (!edge)
                continue;
            for (int j = floor; j <= wallTop; ++j)
                g.put(bx, j, bz,
                      j == floor
                          ? COBBLE
                          : (hash(bx * 3 + j, bz, 463u) % 6u == 0 ? MOSSY_BRICKS : STONE_BRICKS));
            if ((bx + bz) % 2 == 0)
                g.put(bx, wallTop + 1, bz, STONE_BRICKS);
        }
    // the gate: an opening three wide and three high, lanterns either side
    const int gx = (x0 + x1) / 2, gz = gateNorth ? z1 : z0;
    fill(g, gx - 1, gx + 1, floor, floor + 2, gz, gz, AIR);
    fill(g, gx - 1, gx + 1, floor + 3, floor + 3, gz, gz, DARK_OAK_LOG);
    const int out = gateNorth ? 1 : -1;
    // a lantern on a post either side of the gate
    for (int side = -2; side <= 2; side += 4)
    {
        putFence(g, gx + side, floor, gz + out);
        putFence(g, gx + side, floor + 1, gz + out);
        putLamp(g, gx + side, floor + 2, gz + out);
    }
    // a road three wide out of the gate, following the ground until it
    // falls away, lamp posts in pairs either side of it
    for (int d = 2; d <= 14; ++d)
    {
        const int bz = gz + out * d;
        const int top = Grid::insideColumn(gx, bz) ? g.top(gx, bz) : kMinY - 1;
        if (top < floor - 5 || top > floor)
            break;
        for (int w = -1; w <= 1; ++w)
        {
            // gravel where it crosses the sand, a trodden path elsewhere
            const int t = g.top(gx + w, bz);
            if (g.get(gx + w, t, bz) == SAND && !clear.blocks(gx + w, t, bz) &&
                g.get(gx + w, t + 1, bz) == AIR)
                g.put(gx + w, t, bz, GRAVEL);
            else
                putPath(g, clear, gx + w, t, bz, w != 0);
        }
        if (d % 6 == 0)
            for (int side = -2; side <= 2; side += 4)
            {
                const int lx = gx + side, lt = g.top(lx, bz);
                if (lt == top && g.opaque(lx, lt, bz) &&
                    roomForBuilding(clear, lx, lx, lt + 1, lt + 4, bz, bz) &&
                    g.get(lx, lt + 1, bz) == AIR)
                    buildLampPost(g, lx, bz, lt + 1);
            }
    }

    // corner towers, four wide, rising well above the wall
    buildTower(g, x0 - 1, z0 - 1, 4, floor, 10);
    buildTower(g, x1 - 2, z0 - 1, 4, floor, 10);
    buildTower(g, x0 - 1, z1 - 2, 4, floor, 10);
    buildTower(g, x1 - 2, z1 - 2, 4, floor, 10);

    // the keep at the back of the court, away from the gate: two floors of
    // stone, three of timber between log posts, rows of lit windows
    const int kx0 = x0 + 3, kx1 = x1 - 3;
    const int kz0 = gateNorth ? z0 + 2 : z1 - 7, kz1 = kz0 + 5;
    fill(g, kx0, kx1, floor, floor, kz0, kz1, COBBLE);
    fill(g, kx0, kx1, floor + 1, floor + 2, kz0, kz1, STONE_BRICKS);
    fill(g, kx0, kx1, floor + 3, floor + 8, kz0, kz1, PLANKS);
    // the timber floors jut out over the stone on a row of upside-down steps
    for (int bx = kx0; bx <= kx1; ++bx)
    {
        putStairs(g, bx, floor + 2, kz0 - 1, 1, STONE_BRICKS, true);
        putStairs(g, bx, floor + 2, kz1 + 1, 3, STONE_BRICKS, true);
    }
    // log posts at the ends, a quarter and the middle (the keep is nine
    // long), windows between them, so the front mirrors itself
    const int keepPosts[5] = {0, 2, 4, 6, 8};
    for (int j = floor + 3; j <= floor + 8; ++j)
        for (int p : keepPosts)
        {
            g.put(kx0 + p, j, kz0, OAK_LOG);
            g.put(kx0 + p, j, kz1, OAK_LOG);
        }
    for (int j = floor + 1; j <= floor + 7; j += 3)
    {
        for (int bx = kx0 + 1; bx < kx1; bx += 2)
        {
            g.put(bx, j, kz0, WINDOW);
            g.put(bx, j, kz1, WINDOW);
        }
        // the ends are six deep: a pair of windows in the middle
        for (int m = floorHalf(kz0 + kz1); m <= floorHalf(kz0 + kz1 + 1); ++m)
        {
            g.put(kx0, j, m, WINDOW);
            g.put(kx1, j, m, WINDOW);
        }
    }
    g.put((kx0 + kx1) / 2, floor, gateNorth ? kz1 : kz0, DOOR);
    g.put((kx0 + kx1) / 2, floor + 1, gateNorth ? kz1 : kz0, DOOR);
    // its roof: a gable of dark oak steps along x, the gables of planks
    buildGableRoof(g, kx0 - 1, kx1 + 1, kz0 - 1, kz1 + 1, floor + 9, true, ROOF, PLANKS);

    // the main tower rising out of the keep: five wide, in the middle of
    // it, against its back wall
    const int tx = (kx0 + kx1) / 2 - 2;
    buildTower(g, tx, gateNorth ? kz0 : kz1 - 4, 5, floor, 20);

    // lamp posts in the court
    buildLampPost(g, x0 + 3, gateNorth ? z1 - 3 : z0 + 3, floor);
    buildLampPost(g, x1 - 3, gateNorth ? z1 - 3 : z0 + 3, floor);
    return true;
}

bool buildLighthouse(Grid &g, const Clearance &clear, const int away[2])
{
    int bestX = 0, bestZ = 0, bestTop = 0;
    float bestReach = -1.0e9f;
    for (int step = 0; step < 120; ++step)
    {
        const float a = static_cast<float>(step) * 3.0f * 3.14159265f / 180.0f;
        const float dx = cosf(a), dz = sinf(a);
        // the rounded square's edge in this direction, and the shore
        const float ex = fabsf(dx), ez = fabsf(dz);
        const float edge =
            WorldShape::kIslandHalf / sqrtf(sqrtf(ex * ex * ex * ex + ez * ez * ez * ez));
        float r = edge - 40.0f;
        while (r < edge + 40.0f && WorldShape::inland(dx * r, dz * r) > 7.0f)
            r += kBlock;
        const int bx = blockOf(dx * r), bz = blockOf(dz * r);
        if (!Grid::insideColumn(bx, bz) || r - edge <= bestReach ||
            (bx - away[0]) * (bx - away[0]) + (bz - away[1]) * (bz - away[1]) < 60 * 60)
            continue;
        const int top = g.top(bx, bz);
        const int b = g.get(bx, top, bz);
        if (top < 0 || top > 6 || (b != GRASS && b != SAND && b != STONE && b != GRAVEL) ||
            g.biome[Grid::column(bx, bz)] != MEADOW)
            continue;
        // on a green headland, well away from the lava rivers
        bool lava = false;
        for (int lx = bx - 12; lx <= bx + 12 && !lava; ++lx)
            for (int lz = bz - 12; lz <= bz + 12; ++lz)
                if (Grid::insideColumn(lx, lz) && g.get(lx, g.top(lx, lz), lz) == LAVA)
                {
                    lava = true;
                    break;
                }
        if (lava)
            continue;
        if (!roomForBuilding(clear, bx - 6, bx + 6, top, top + 22, bz - 6, bz + 6))
            continue;
        bestReach = r - edge;
        bestX = bx;
        bestZ = bz;
        bestTop = top;
    }
    if (bestReach < -1.0e8f)
        return false;

    const int x = bestX, z = bestZ, floor = bestTop + 1;
    footing(g, x - 2, x + 2, z - 2, z + 2, floor);
    fill(g, x - 2, x + 2, floor, floor, z - 2, z + 2, STONE_BRICKS);
    // the base's edge: a ring of stone brick steps up to it
    for (int bx = x - 3; bx <= x + 3; ++bx)
        for (int bz = z - 3; bz <= z + 3; ++bz)
            if ((abs(bx - x) == 3) != (abs(bz - z) == 3) && g.get(bx, floor - 1, bz) != AIR)
                putStairs(g, bx, floor, bz,
                          bx == x - 3 ? 0 : (bx == x + 3 ? 2 : (bz == z - 3 ? 1 : 3)),
                          STONE_BRICKS);
    // the banded tower
    for (int j = floor + 1; j <= floor + 13; ++j)
    {
        const int band = ((j - floor - 1) / 2) % 2 == 0 ? CLAY_WHITE : CLAY_RED;
        fill(g, x - 1, x + 1, j, j, z - 1, z + 1, band);
    }
    g.put(x, floor + 1, z + 1, DOOR);
    g.put(x, floor + 2, z + 1, DOOR);
    // windows in the middle of every face, at two heights
    for (int j = floor + 6; j <= floor + 10; j += 4)
    {
        g.put(x, j, z - 1, WINDOW);
        g.put(x, j, z + 1, WINDOW);
        g.put(x - 1, j, z, WINDOW);
        g.put(x + 1, j, z, WINDOW);
    }
    // the gallery on a ring of upside-down steps, with a fence for a rail,
    // the lamp room and the cap
    for (int bx = x - 2; bx <= x + 2; ++bx)
        for (int bz = z - 2; bz <= z + 2; ++bz)
            if ((abs(bx - x) == 2) != (abs(bz - z) == 2))
                putStairs(g, bx, floor + 13, bz,
                          bx == x - 2 ? 0 : (bx == x + 2 ? 2 : (bz == z - 2 ? 1 : 3)), STONE_BRICKS,
                          true);
    fill(g, x - 2, x + 2, floor + 14, floor + 14, z - 2, z + 2, STONE_BRICKS);
    for (int bx = x - 2; bx <= x + 2; ++bx)
        for (int bz = z - 2; bz <= z + 2; ++bz)
            if (abs(bx - x) == 2 || abs(bz - z) == 2)
                putFence(g, bx, floor + 15, bz);
    // the lamp room: glass all round, lanterns inside, one standing and
    // one hanging above it
    fill(g, x - 1, x + 1, floor + 15, floor + 16, z - 1, z + 1, WINDOW);
    g.put(x, floor + 15, z, AIR);
    g.put(x, floor + 16, z, AIR);
    putLamp(g, x, floor + 15, z);
    putLamp(g, x, floor + 16, z);
    buildHipRoof(g, x - 2, x + 2, z - 2, z + 2, floor + 17, ROOF, ROOF);
    // the keeper's cottage on the landward side
    const float len = sqrtf(static_cast<float>(x * x + z * z));
    const int hx = x - static_cast<int>(floorf(static_cast<float>(x) / len * 7.0f + 0.5f)) - 2;
    const int hz = z - static_cast<int>(floorf(static_cast<float>(z) / len * 7.0f + 0.5f)) - 2;
    const int hfloor = g.top(hx + 2, hz + 2) + 1;
    if (hfloor >= 1 &&
        roomForBuilding(clear, hx - 1, hx + 5, hfloor - 1, hfloor + 8, hz - 1, hz + 5))
    {
        buildHouse(g, hx, hz, hx + 4, hz + 3, hfloor, false);
        // a path from the cottage's door to the tower's
        int bx = hx + 2, bz = hz + 4;
        for (int step = 0; step < 40; ++step)
        {
            if (Grid::insideColumn(bx, bz))
                putPath(g, clear, bx, g.top(bx, bz), bz, false);
            if (bx == x && bz == z + 4)
                break;
            if (bz != z + 4)
                bz += bz < z + 4 ? 1 : -1;
            else
                bx += bx < x ? 1 : -1;
        }
    }
    return true;
}

void buildBridge(Grid &g, const Clearance &clear)
{
    const int cx = (kFallX0 + kFallX1) / 2;
    const int pool = g.top(cx, kFallLipZ + 6); // the pool's water
    const int deck = pool + 4;
    const int z0 = kFallLipZ + 4, z1 = z0 + 1;
    int x0 = cx, x1 = cx;
    while (x0 > cx - 20 && g.get(x0 - 1, deck, z0) == AIR && g.get(x0 - 1, deck, z1) == AIR)
        --x0;
    while (x1 < cx + 20 && g.get(x1 + 1, deck, z0) == AIR && g.get(x1 + 1, deck, z1) == AIR)
        ++x1;
    --x0;
    ++x1;
    if (g.get(x0, deck, z0) == AIR || g.get(x1, deck, z0) == AIR)
        return; // no rock to rest on at one end
    if (!roomForBuilding(clear, x0, x1, deck, deck + 3, z0 - 1, z1 + 1))
        return;
    for (int bx = x0; bx <= x1; ++bx)
    {
        for (int bz = z0; bz <= z1; ++bz)
            if (g.get(bx, deck, bz) == AIR || bx == x0 || bx == x1)
                g.put(bx, deck, bz, PLANKS);
        // the beams either side, a rail on them over the open span
        for (int bz = z0 - 1; bz <= z1 + 1; bz += z1 + 2 - z0)
            if (g.get(bx, deck, bz) == AIR)
            {
                g.put(bx, deck, bz, DARK_OAK_LOG);
                putFence(g, bx, deck + 1, bz);
            }
    }
    // a lantern on the rail at each of the four corners of the span
    for (int bx = x0; bx <= x1; ++bx)
        if (bx == x0 + 1 || bx == x1 - 1)
            for (int bz = z0 - 1; bz <= z1 + 1; bz += z1 + 2 - z0)
                if (Grid::inside(bx, deck + 1, bz) &&
                    g.plant[Grid::index(bx, deck + 1, bz)] == FENCE)
                    putLamp(g, bx, deck + 2, bz);
}

namespace
{
// A log cabin: spruce log walls on a cobble footing course, a door in the
// middle of the front (the z1 side, or z0 if frontZ0) under a step, a
// lantern under the eaves at each front corner (not in the doorway), a
// window on a trapdoor sill either side of the door and
// two at the back, a gable roof of dark oak steps with spruce plank gables,
// overhanging by a block, and a cobble chimney. Spruce, dark oak and
// cobble. w should be even, so the door has a middle.
void buildCabin(Grid &g, int x0, int z0, int w, int d, int floor, bool frontZ0)
{
    const int x1 = x0 + w, z1 = z0 + d, wallTop = floor + 2;
    footing(g, x0, x1, z0, z1, floor);
    fill(g, x0, x1, floor, floor, z0, z1, COBBLE);
    fill(g, x0, x1, floor + 1, wallTop, z0, z1, SPRUCE_LOG);
    fill(g, x0 + 1, x1 - 1, floor, wallTop, z0 + 1, z1 - 1, AIR);
    fill(g, x0 + 1, x1 - 1, floor - 1, floor - 1, z0 + 1, z1 - 1, SPRUCE_PLANKS);
    const int mx = (x0 + x1) / 2;
    for (int side = -1; side <= 1; side += 2)
    {
        g.put(mx + side, floor + 1, z0, WINDOW);
        g.put(mx + side, floor + 1, z1, WINDOW);
    }
    const int fz = frontZ0 ? z0 : z1, out = frontZ0 ? -1 : 1;
    g.put(mx, floor, fz, DOOR);
    g.put(mx, floor + 1, fz, DOOR);
    putStairs(g, mx, floor + 2, fz + out, frontZ0 ? 1 : 3, ROOF);
    putLamp(g, x0, wallTop, fz + out);
    putLamp(g, x1, wallTop, fz + out);
    dressWindows(g, x0, z0, x1, z0, floor + 1, 3);
    dressWindows(g, x0, z1, x1, z1, floor + 1, 1);
    buildGableRoof(g, x0 - 1, x1 + 1, z0 - 1, z1 + 1, wallTop + 1, true, ROOF, SPRUCE_PLANKS);
    for (int j = wallTop + 1; j <= wallTop + 5; ++j) // the chimney
    {
        g.put(x0 + 1, j, z0 + 1, COBBLE);
        g.plant[Grid::index(x0 + 1, j, z0 + 1)] = NO_PLANT;
    }
}

// A camp in the spruce forest at the foot of the snow mountain, where the
// train passes in sight of it: log cabins round a campfire, lanterns on
// posts and by the doors, warm against the blue of dusk.
// The camp's cabins round its middle: x, z of a corner, and width.
// They mirror each other across the fire, their doors facing it.
const int kCabins[4][3] = {{-8, -8, 4}, {4, -8, 4}, {-8, 4, 4}, {4, 4, 4}};
} // namespace

bool buildTaigaCamp(Grid &g, const Clearance &clear)
{
    const int radius = 10;
    int bestX = 0, bestZ = 0, bestFloor = 0, bestScore = 1 << 30;
    for (int bx = kMinBX + radius + 2; bx < kMaxBX - radius - 2; bx += 2)
        for (int bz = kMinBZ + radius + 2; bz < kMaxBZ - radius - 2; bz += 2)
        {
            // at the snow mountain's foot, in the first layout's units
            const float mx = centerOf(bx) / kScale - kAlpineX;
            const float mz = centerOf(bz) / kScale - kAlpineZ;
            const float fromPeak = sqrtf(mx * mx + mz * mz) / kAlpineRadius;
            if (fromPeak > 1.25f)
                continue;
            int low, high;
            if (!openGround(g, bx, bz, radius, -1, low, high) || high - low > 6 ||
                static_cast<float>(high) * kBlock > 52.0f * kLift)
                continue;
            const int score = (high - low) * 10 + static_cast<int>(fromPeak * 40.0f);
            if (score >= bestScore || !seenFromRide(clear, bx, bz, radius, radius + 18))
                continue;
            // the square and the fire, and at least three of the cabins
            if (!roomForRound(clear, bx, bz, 6, low, high + 6))
                continue;
            int cabins = 0;
            for (const int *c : kCabins)
                if (roomForBuilding(clear, bx + c[0] - 1, bx + c[0] + c[2] + 1, low, high + 12,
                                    bz + c[1] - 1, bz + c[1] + 5 + 1))
                    ++cabins;
            if (cabins < 3)
                continue;
            bestScore = score;
            bestX = bx;
            bestZ = bz;
            bestFloor = high + 1;
        }
    if (bestScore == 1 << 30)
        return false;

    const int x = bestX, z = bestZ, floor = bestFloor;
    // level the camp ground and lay a gravel square in the middle
    for (int bx = x - radius; bx <= x + radius; ++bx)
        for (int bz = z - radius; bz <= z + radius; ++bz)
        {
            bool free = true;
            for (int j = floor - 4; j <= floor + 6 && free; ++j)
                free = !clear.blocks(bx, j, bz);
            if (!free)
                continue; // the ride passes this corner
            g.clearAbove(bx, floor - 1, bz);
            for (int j = floor - 4; j < floor; ++j)
                if (g.get(bx, j, bz) == AIR)
                    g.put(bx, j, bz, DIRT);
            const bool square = abs(bx - x) <= 3 && abs(bz - z) <= 3;
            g.put(bx, floor - 1, bz, square ? GRAVEL : SNOWY_DIRT);
        }
    // the campfire: logs round a glowing heart, in a ring of stones
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            g.put(x + dx, floor - 1, z + dz, (dx == 0 && dz == 0) ? MAGMA : COBBLE); // embers
    g.put(x - 1, floor, z, SPRUCE_LOG);
    g.put(x + 1, floor, z, SPRUCE_LOG);
    // the cabins round the fire, each where it is clear of the train
    for (const int *c : kCabins)
        if (roomForBuilding(clear, x + c[0] - 1, x + c[0] + c[2] + 1, floor - 1, floor + 12,
                            z + c[1] - 1, z + c[1] + 5 + 1))
            buildCabin(g, x + c[0], z + c[1], c[2], 4, floor, c[1] > 0);
    const int posts[4][2] = {{x - 4, z}, {x + 4, z}, {x, z - 5}, {x, z + 5}};
    for (const int *post : posts)
        buildLampPost(g, post[0], post[1], floor);
    // firewood stacked by the fire
    g.put(x + 3, floor, z + 2, SPRUCE_LOG);
    g.put(x + 3, floor, z + 3, SPRUCE_LOG);
    g.put(x + 3, floor + 1, z + 2, SPRUCE_LOG);
    return true;
}

void buildFarms(Grid &g, const Clearance &clear)
{
    const int vx = blockOf(kVillageX), vz = blockOf(kVillageZ);
    int fields = 0;
    for (int k = 0; k < 16 && fields < 4; ++k)
    {
        const float a = static_cast<float>(k) * 0.3927f;
        const int x0 = vx + static_cast<int>(cosf(a) * 32.0f) - 5;
        const int z0 = vz + static_cast<int>(sinf(a) * 32.0f) - 4;
        const int x1 = x0 + 11, z1 = z0 + 9;
        int low, high;
        if (!openMeadow(g, (x0 + x1) / 2, (z0 + z1) / 2, 7, low, high) || high - low > 2)
            continue;
        if (!roomForBuilding(clear, x0 - 1, x1 + 1, low, high + 3, z0 - 1, z1 + 1))
            continue;
        const int level = low;
        for (int x = x0 - 1; x <= x1 + 1; ++x)
            for (int z = z0 - 1; z <= z1 + 1; ++z)
            {
                g.clearAbove(x, level, z);
                for (int j = level - 2; j < level; ++j)
                    if (g.get(x, j, z) == AIR)
                        g.put(x, j, z, DIRT);
                const bool lane = x == x0 - 1 || x == x1 + 1 || z == z0 - 1 || z == z1 + 1;
                if (lane)
                    g.put(x, level, z, GRAVEL);
                else if ((z - z0) % 4 == 2)
                    g.put(x, level, z, WATER); // the ditch
                else
                {
                    g.put(x, level, z, FARMLAND);
                    g.plant[Grid::index(x, level + 1, z)] = WHEAT;
                }
            }
        g.put(x1 + 2, level + 1, z0, HAY);
        g.put(x1 + 2, level + 1, z0 + 1, HAY);
        g.put(x1 + 2, level + 2, z0, HAY);
        ++fields;
    }
}

void buildJungleTemple(Grid &g, const Clearance &clear, Extras &extras)
{
    const int base = 7;   // the lowest tier's half width
    const int tiers = 4;  // each 3 high, 2 narrower than the one below
    const int stair = 10; // how far south of the middle the stair starts
    int bestX = 0, bestZ = 0, bestFloor = 0, bestScore = 1 << 30;
    for (int bx = kMinBX + 12; bx < kMaxBX - 12; bx += 2)
        for (int bz = kMinBZ + 12; bz < kMaxBZ - 12; bz += 2)
        {
            if (g.biome[Grid::column(bx, bz)] != BAMBOO_JUNGLE)
                continue;
            int low, high;
            if (!openGround(g, bx, bz, base + 1, BAMBOO_JUNGLE, low, high) || high - low > 5)
                continue;
            const int score = (high - low) * 10;
            if (score >= bestScore || !seenFromRide(clear, bx, bz, 12, 42) ||
                !roomForBuilding(clear, bx - base - 1, bx + base + 1, low, high + tiers * 3 + 6,
                                 bz - base - 1, bz + stair + 1))
                continue;
            bestScore = score;
            bestX = bx;
            bestZ = bz;
            bestFloor = low + 1;
        }
    if (bestScore == 1 << 30)
        return;

    const int x = bestX, z = bestZ, floor = bestFloor;
    extras.temple[0] = x;
    extras.temple[1] = z;
    extras.hasTemple = true;
    auto stone = [&](int bx, int j, int bz) {
        const unsigned int h = hash(bx * 5 + j, bz, 761u) % 10u;
        g.put(bx, j, bz, h < 5u ? MOSSY : (h < 9u ? COBBLE : STONE));
    };
    // the tiers, on a cobble footing down to the ground
    for (int dx = -base; dx <= base; ++dx)
        for (int dz = -base; dz <= base; ++dz)
        {
            g.clearAbove(x + dx, floor - 1, z + dz);
            for (int j = floor - 1; j >= floor - 8 && g.get(x + dx, j, z + dz) == AIR; --j)
                g.put(x + dx, j, z + dz, COBBLE);
            const int reach = abs(dx) > abs(dz) ? abs(dx) : abs(dz);
            for (int t = 0; t < tiers && reach <= base - 2 * t; ++t)
                for (int k = 0; k < 3; ++k)
                    stone(x + dx, floor + t * 3 + k, z + dz);
        }
    // the stair: three wide, rising one block for every block south, from
    // the ground to the top tier
    const int top = floor + tiers * 3; // the top tier's floor
    for (int i = 0; i < tiers * 3; ++i)
    {
        const int edge = stair - (i * (stair - 1)) / (tiers * 3 - 1);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dz = 0; dz <= edge; ++dz)
                if (g.get(x + dx, floor + i, z + dz) == AIR)
                    g.put(x + dx, floor + i, z + dz, dx == 0 ? COBBLE : STONE);
    }
    // nothing on the steps that stand out in front of the pyramid
    for (int dz = base + 1; dz <= stair; ++dz)
    {
        int step = 0;
        while (step + 1 < tiers * 3 && stair - ((step + 1) * (stair - 1)) / (tiers * 3 - 1) >= dz)
            ++step;
        for (int dx = -1; dx <= 1; ++dx)
            g.clearAbove(x + dx, floor + step, z + dz);
    }
    // the stair's nosing: where a step stands out in front of the tier and
    // nothing is on it, the block becomes a step rising to the temple
    for (int i = 0; i < tiers * 3; ++i)
    {
        const int edge = stair - (i * (stair - 1)) / (tiers * 3 - 1);
        if (edge <= base - 2 * (i / 3))
            continue; // inside the tier
        for (int dx = -1; dx <= 1; ++dx)
            if (g.get(x + dx, floor + i, z + edge) != AIR &&
                g.get(x + dx, floor + i + 1, z + edge) == AIR)
            {
                g.put(x + dx, floor + i, z + edge, AIR);
                putStairs(g, x + dx, floor + i, z + edge, 3, dx == 0 ? COBBLE : STONE);
            }
    }
    // the shrine: four pillars under a cobble roof, a crystal in the middle
    // and a lantern on each corner of the top tier
    const int topHalf = base - 2 * (tiers - 1);
    for (int dx = -1; dx <= 1; dx += 2)
        for (int dz = -1; dz <= 1; dz += 2)
        {
            for (int k = 0; k < 3; ++k)
                g.put(x + dx, top + k, z + dz, MOSSY);
            putLamp(g, x + dx * topHalf, top, z + dz * topHalf);
        }
    for (int dx = -2; dx <= 2; ++dx)
        for (int dz = -2; dz <= 2; ++dz)
            if (abs(dx) + abs(dz) < 4)
                g.put(x + dx, top + 3, z + dz, COBBLE);
    g.put(x, top + 4, z, MOSSY);
    g.put(x, top, z, CRYSTAL);
    // vines hanging down the tiers' faces
    for (int t = 0; t < tiers; ++t)
    {
        const int half = base - 2 * t, edgeY = floor + t * 3 + 2;
        for (int a = -half; a <= half; ++a)
            for (int side = 0; side < 4; ++side)
            {
                const int dx = side == 0 ? half + 1 : (side == 1 ? -half - 1 : a);
                const int dz = side == 2 ? half + 1 : (side == 3 ? -half - 1 : a);
                if (hash(x + dx, z + dz * 3 + t, 763u) % 3u != 0)
                    continue;
                const int length = 1 + static_cast<int>(hash(x + dx, z + dz, 765u) % 3u);
                for (int k = 0; k < length; ++k)
                {
                    const int j = edgeY - k;
                    const size_t cell = Grid::index(x + dx, j, z + dz);
                    if (!Grid::inside(x + dx, j, z + dz) || g.block[cell] != AIR ||
                        clear.blocks(x + dx, j, z + dz))
                        break;
                    g.plant[cell] = VINES;
                }
            }
    }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *buildingsStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
