/************************************************************************
     File:        LandVillage.cpp

     Comment:     The village: its houses, church, windmill, paths and lamps, and
                  the parts (roofs, fences, steps, lanterns) every building on the
                  island is put together from. See LandBuild.h.

*************************************************************************/

#include <math.h>
#include <stdlib.h>

#include "LandBuild.h"
#include "LandGrid.h"
#include "LandShape.h"
#include "PixelArt.h"

namespace Land
{

using PixelArt::hash;

void fill(Grid &g, int x0, int x1, int j0, int j1, int z0, int z1, int block)
{
    for (int bx = x0; bx <= x1; ++bx)
        for (int j = j0; j <= j1; ++j)
            for (int bz = z0; bz <= z1; ++bz)
                g.put(bx, j, bz, block);
}

void footing(Grid &g, int x0, int x1, int z0, int z1, int floor)
{
    for (int bx = x0; bx <= x1; ++bx)
        for (int bz = z0; bz <= z1; ++bz)
        {
            g.clearAbove(bx, floor - 1, bz);
            for (int j = floor - 1; j >= kMinY && (j == floor - 1 || g.get(bx, j, bz) == AIR); --j)
                g.put(bx, j, bz, COBBLE);
        }
}

int floorHalf(int a)
{
    return a >= 0 ? a / 2 : -((1 - a) / 2);
}

bool freeCell(const Grid &g, int bx, int j, int bz)
{
    return Grid::inside(bx, j, bz) && g.get(bx, j, bz) == AIR &&
           !isFixture(g.plant[Grid::index(bx, j, bz)]);
}

namespace
{
// A part of a building in a cell, if it is free.
void putFixture(Grid &g, int bx, int j, int bz, int plant, unsigned char level)
{
    if (!freeCell(g, bx, j, bz))
        return;
    const size_t i = Grid::index(bx, j, bz);
    g.plant[i] = static_cast<unsigned char>(plant);
    g.level[i] = level;
}
} // namespace

void putFence(Grid &g, int bx, int j, int bz)
{
    putFixture(g, bx, j, bz, FENCE, 0);
}

void putLamp(Grid &g, int bx, int j, int bz, bool dim)
{
    putFixture(g, bx, j, bz, LAMP, dim ? 1 : 0);
}

void putStairs(Grid &g, int bx, int j, int bz, int rises, int block, bool high, bool corner)
{
    putFixture(g, bx, j, bz, STAIRS, shapeLevel(rises, high, corner, block));
}

namespace
{
// A slab of `block`, in the lower or upper half of the cell.
void putSlab(Grid &g, int bx, int j, int bz, int block, bool high = false)
{
    putFixture(g, bx, j, bz, SLAB, shapeLevel(0, high, false, block));
}

// A spruce trapdoor: closed, at the top of the cell (a window sill), or
// open against the wall towards kFacing[wall] (a shutter).
void putTrapdoor(Grid &g, int bx, int j, int bz, int wall, bool closed)
{
    putFixture(g, bx, j, bz, TRAPDOOR, shapeLevel(wall, closed, false, PLANKS));
}

// A flower pot with a flower (a Plant) in it.
void putPot(Grid &g, int bx, int j, int bz, int flower)
{
    putFixture(g, bx, j, bz, POT, static_cast<unsigned char>(flower));
}
} // namespace

void buildGableRoof(Grid &g, int b0, int b1, int a0, int a1, int base, bool alongX, int roof,
                    int gable)
{
    auto at = [&](int a, int b, int j, int what, int rises) {
        const int bx = alongX ? b : a, bz = alongX ? a : b;
        if (what == STAIRS)
            putStairs(g, bx, j, bz, rises, roof);
        else if (what == SLAB)
            putSlab(g, bx, j, bz, roof);
        else if (g.get(bx, j, bz) == AIR)
        {
            g.put(bx, j, bz, gable);
            g.plant[Grid::index(bx, j, bz)] = NO_PLANT;
        }
    };
    const int up = alongX ? 1 : 0, down = alongX ? 3 : 2; // rising towards +a, -a
    for (int k = 0; a0 + k <= a1 - k; ++k)
    {
        const int lo = a0 + k, hi = a1 - k, j = base + k;
        for (int b = b0; b <= b1; ++b)
        {
            if (lo == hi)
            {
                at(lo, b, j, SLAB, 0);
                continue;
            }
            at(lo, b, j, STAIRS, up);
            at(hi, b, j, STAIRS, down);
            if (b > b0 && b < b1)
                for (int a = lo + 1; a < hi; ++a)
                    at(a, b, j, AIR, 0);
        }
    }
}

void buildHipRoof(Grid &g, int x0, int x1, int z0, int z1, int base, int roof, int fill)
{
    for (int k = 0; x0 + k <= x1 - k && z0 + k <= z1 - k; ++k)
    {
        const int lx = x0 + k, hx = x1 - k, lz = z0 + k, hz = z1 - k, j = base + k;
        for (int bx = lx; bx <= hx; ++bx)
            for (int bz = lz; bz <= hz; ++bz)
            {
                const bool edgeX = bx == lx || bx == hx, edgeZ = bz == lz || bz == hz;
                if (lx == hx || lz == hz)
                    putSlab(g, bx, j, bz, roof); // the top: a row or one block
                else if (edgeX && edgeZ)
                {
                    const int corner = bx == lx ? (bz == lz ? 0 : 3) : (bz == lz ? 1 : 2);
                    putStairs(g, bx, j, bz, corner, roof, false, true);
                }
                else if (edgeZ)
                    putStairs(g, bx, j, bz, bz == lz ? 1 : 3, roof);
                else if (edgeX)
                    putStairs(g, bx, j, bz, bx == lx ? 0 : 2, roof);
                else if (g.get(bx, j, bz) == AIR)
                {
                    g.put(bx, j, bz, fill);
                    g.plant[Grid::index(bx, j, bz)] = NO_PLANT;
                }
            }
    }
}

namespace
{
// The flowers that grow in beds and pots.
const int kBedFlowers[5] = {POPPY, DANDELION, OXEYE, ALLIUM, CORNFLOWER};
} // namespace

void dressWindows(Grid &g, int x0, int z0, int x1, int z1, int paneLayer, int out)
{
    const int ox = kFacing[out][0], oz = kFacing[out][1];
    const int sx = x1 > x0 ? 1 : (x1 < x0 ? -1 : 0), sz = z1 > z0 ? 1 : (z1 < z0 ? -1 : 0);
    const int length = abs(x1 - x0) + abs(z1 - z0);
    for (int k = 0, bx = x0, bz = z0; k <= length; ++k, bx += sx, bz += sz)
    {
        if (g.get(bx, paneLayer, bz) != WINDOW || g.get(bx, paneLayer - 1, bz) == WINDOW)
            continue;
        const int fromMiddle = abs(2 * k - length);
        const unsigned int h = hash(fromMiddle, paneLayer, 811u);
        if (h % 3u != 0u)
            continue;
        putTrapdoor(g, bx + ox, paneLayer - 1, bz + oz, (out + 2) % 4, true);
        putPot(g, bx + ox, paneLayer, bz + oz, kBedFlowers[(h >> 4) % 5u]);
    }
}

namespace
{
// Flowers along the foot of a building's walls, outside x0..x1, z0..z1,
// here and there, leaving the door's side (doorSide: kFacing, or -1) bare
// so the path reaches it. Chosen by the distance from the building's middle
// lines, so the beds mirror each other.
void flowerBeds(Grid &g, int x0, int z0, int x1, int z1, int floor, int doorSide)
{
    for (int bx = x0 - 1; bx <= x1 + 1; ++bx)
        for (int bz = z0 - 1; bz <= z1 + 1; ++bz)
        {
            const bool ring = bx == x0 - 1 || bx == x1 + 1 || bz == z0 - 1 || bz == z1 + 1;
            const bool corner = (bx == x0 - 1 || bx == x1 + 1) && (bz == z0 - 1 || bz == z1 + 1);
            if (!ring || corner)
                continue;
            const int side = bx == x1 + 1 ? 0 : (bz == z1 + 1 ? 1 : (bx == x0 - 1 ? 2 : 3));
            const unsigned int h = hash(abs(2 * bx - x0 - x1), abs(2 * bz - z0 - z1), 813u);
            if (side == doorSide || h % 5u > 1u || !Grid::inside(bx, floor, bz) ||
                g.get(bx, floor - 1, bz) != GRASS || g.get(bx, floor, bz) != AIR ||
                g.plant[Grid::index(bx, floor, bz)] != NO_PLANT)
                continue;
            g.plant[Grid::index(bx, floor, bz)] =
                static_cast<unsigned char>(kBedFlowers[(h >> 4) % 5u]);
        }
}
} // namespace

void buildHouse(Grid &g, int x0, int z0, int x1, int z1, int floor, bool doorOnX)
{
    const int wallTop = floor + 3;
    footing(g, x0, x1, z0, z1, floor);
    fill(g, x0, x1, floor, floor, z0, z1, COBBLE);
    fill(g, x0, x1, floor + 1, wallTop - 1, z0, z1, DARK_OAK_LOG); // the posts
    fill(g, x0, x1, wallTop, wallTop, z0, z1, PLANKS);             // a band under the eaves
    // a room inside, with a plank floor, seen through the glass
    fill(g, x0 + 1, x1 - 1, floor, wallTop, z0 + 1, z1 - 1, AIR);
    fill(g, x0 + 1, x1 - 1, floor - 1, floor - 1, z0 + 1, z1 - 1, PLANKS);
    // posts at the corners and the middle of each wall, glass filling the
    // bays between them, two blocks high
    const int along[2] = {x1 - x0, z1 - z0};
    for (int side = 0; side < 2; ++side)
    {
        const int length = along[side];
        for (int k = 1; k < length; ++k)
        {
            if (k * 2 == length)
                continue; // the middle post
            for (int wall = 0; wall < 2; ++wall)
            {
                const int bx = side == 0 ? x0 + k : (wall == 0 ? x0 : x1);
                const int bz = side == 0 ? (wall == 0 ? z0 : z1) : z0 + k;
                g.put(bx, floor + 1, bz, WINDOW);
                g.put(bx, floor + 2, bz, WINDOW);
            }
        }
    }
    // the door, two blocks high, in the middle of the front wall in place
    // of its middle post, so the front is symmetrical, under a step for a
    // little roof; a lantern hangs under the eaves at each front corner,
    // high over the corner posts, out of the way of the door
    const int dx = doorOnX ? x1 : x0 + along[0] / 2;
    const int dz = doorOnX ? z0 + along[1] / 2 : z1;
    const int out = doorOnX ? 0 : 1; // the front faces +x or +z
    const int ox = kFacing[out][0], oz = kFacing[out][1];
    g.put(dx, floor, dz, DOOR);
    g.put(dx, floor + 1, dz, DOOR);
    g.put(dx, floor + 2, dz, DARK_OAK_LOG);
    putStairs(g, dx + ox, floor + 2, dz + oz, (out + 2) % 4, ROOF);
    for (int side = 0; side < 2; ++side)
    {
        if (doorOnX)
            putLamp(g, x1 + 1, wallTop, side == 0 ? z0 : z1);
        else
            putLamp(g, side == 0 ? x0 : x1, wallTop, z1 + 1);
    }
    // sills and pots under the windows of all four walls
    dressWindows(g, x0, z0, x1, z0, floor + 1, 3);
    dressWindows(g, x0, z1, x1, z1, floor + 1, 1);
    dressWindows(g, x0, z0, x0, z1, floor + 1, 2);
    dressWindows(g, x1, z0, x1, z1, floor + 1, 0);
    flowerBeds(g, x0, z0, x1, z1, floor, out);
    // the roof, along the longer side, a block of eaves all round
    const bool ridgeAlongX = along[0] >= along[1];
    if (ridgeAlongX)
        buildGableRoof(g, x0 - 1, x1 + 1, z0 - 1, z1 + 1, wallTop + 1, true, ROOF, PLANKS);
    else
        buildGableRoof(g, z0 - 1, z1 + 1, x0 - 1, x1 + 1, wallTop + 1, false, ROOF, PLANKS);
    // the chimney, up through the roof at the back, a block above it
    const int cx = ridgeAlongX ? x0 + 1 : (x0 + x1) / 2, cz = ridgeAlongX ? (z0 + z1) / 2 : z0 + 1;
    const int roofRise = ((ridgeAlongX ? along[1] : along[0]) + 2) / 2;
    for (int j = wallTop + 1; j <= wallTop + roofRise + 2; ++j)
    {
        g.put(cx, j, cz, COBBLE);
        g.plant[Grid::index(cx, j, cz)] = NO_PLANT;
    }
}

void buildLampPost(Grid &g, int bx, int bz, int floor)
{
    g.put(bx, floor, bz, COBBLE);
    putFence(g, bx, floor + 1, bz);
    putFence(g, bx, floor + 2, bz);
    putLamp(g, bx, floor + 3, bz);
}

void putPath(Grid &g, const Clearance &clear, int bx, int top, int bz, bool edge)
{
    if (!Grid::insideColumn(bx, bz) || clear.blocks(bx, top, bz) || g.get(bx, top + 1, bz) != AIR ||
        isFixture(g.plant[Grid::index(bx, top + 1, bz)]))
        return;
    const int ground = g.get(bx, top, bz);
    if (ground != GRASS && ground != DIRT && ground != GRAVEL && ground != PATH)
        return;
    const unsigned int h = hash(bx, bz, 787u) % 10u;
    g.put(bx, top, bz, (edge && h < 4u) || h == 0u ? GRAVEL : PATH);
    g.plant[Grid::index(bx, top + 1, bz)] = NO_PLANT;
}

bool roomForBuilding(const Clearance &clear, int x0, int x1, int j0, int j1, int z0, int z1)
{
    for (int bx = x0; bx <= x1; ++bx)
        for (int bz = z0; bz <= z1; ++bz)
        {
            if (!Grid::insideColumn(bx, bz))
                return false;
            for (int j = j0; j <= j1; ++j)
                if (clear.blocks(bx, j, bz))
                    return false;
        }
    return true;
}

void buildVillage(Grid &g, Extras &extras, const Clearance &clear)
{
    // level the green, blending into the meadow around it
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const float dx = centerOf(bx) - kVillageX, dz = centerOf(bz) - kVillageZ;
            const float d = sqrtf(dx * dx + dz * dz);
            if (d > kVillageRadius)
                continue;
            const int top = g.top(bx, bz);
            if (top < 0 && d > kVillageRadius - 12.0f)
                continue; // leave the beach alone
            int target = kVillageTop;
            if (d > kVillageRadius - 10.0f)
                target = top > kVillageTop ? top - 1 : (top < kVillageTop ? top + 1 : top);
            if (g.biome[Grid::column(bx, bz)] != MEADOW)
                continue;
            g.clearAbove(bx, target, bz);
            for (int j = kMinY; j <= target; ++j)
                g.put(bx, j, bz, j == target ? GRASS : (j > target - 3 ? DIRT : STONE));
        }

    // the first layout's blocks round its centre (-28, -29), moved out
    const int cx = blockOf(kVillageX), cz = blockOf(kVillageZ);
    auto vx = [&](int b) {
        return cx + static_cast<int>(floorf(static_cast<float>(b + 28) * 1.6f + 0.5f));
    };
    auto vz = [&](int b) {
        return cz + static_cast<int>(floorf(static_cast<float>(b + 29) * 1.6f + 0.5f));
    };
    const int floor = kVillageTop + 1;
    // the lanes: three wide, crossing at the well, out to the edge of the
    // green; the houses' doors are joined to them by paths
    const int laneX = vx(-27), laneZ = vz(-30);
    for (int bx = vx(-37) - 6; bx <= vx(-19) + 6; ++bx)
        for (int w = -1; w <= 1; ++w)
            putPath(g, clear, bx, kVillageTop, laneZ + w, w != 0);
    for (int bz = vz(-37) - 6; bz <= vz(-20) + 6; ++bz)
        for (int w = -1; w <= 1; ++w)
            putPath(g, clear, laneX + w, kVillageTop, bz, w != 0);
    // a path from a door out to the nearer lane: a step out, then straight
    // along whichever way meets a lane sooner, then along it
    auto pathFromDoor = [&](int bx, int bz, int ox, int oz) {
        bx += ox;
        bz += oz;
        for (int step = 0; step < 40; ++step)
        {
            putPath(g, clear, bx, kVillageTop, bz, false);
            if (bx == laneX || bz == laneZ)
                break;
            if (abs(bx - laneX) <= abs(bz - laneZ))
                bx += bx < laneX ? 1 : -1;
            else
                bz += bz < laneZ ? 1 : -1;
        }
    };
    // the windmill (built later) turns its sails in front of its tower, a
    // thin wheel in block row millZ + 3 (the hub 0.8 into it, the sails
    // 0.35 deep), their tips about 4.6 blocks from the hub: a house whose
    // eaves reach into that row within the tips' sweep steps back out of
    // it, a block or so to the side of the row it stands on (along the
    // row it would take ground the camp in the forest needs, and the camp
    // was not built at all)
    const int millX = vx(-22), millZ = vz(-20);
    auto house = [&](int x0, int z0, int w, int d, bool doorOnX) {
        // (the eaves overhang the walls by a block)
        const int sails = millZ + 3;
        if (z0 - 1 <= sails && sails <= z0 + d + 1 && x0 - 1 <= millX + 5 &&
            millX - 5 <= x0 + w + 1)
            z0 = z0 + d / 2 < sails ? sails - 2 - d : sails + 2;
        if (!roomForBuilding(clear, x0 - 2, x0 + w + 2, floor - 1, floor + 9, z0 - 2, z0 + d + 2))
            return;
        extras.landmarks.push_back("house");
        buildHouse(g, x0, z0, x0 + w, z0 + d, floor, doorOnX);
        if (doorOnX)
            pathFromDoor(x0 + w, z0 + d / 2, 1, 0);
        else
            pathFromDoor(x0 + w / 2, z0 + d, 0, 1);
    };

    house(vx(-35), vz(-37), 4, 4, false);
    house(vx(-24), vz(-36), 4, 4, false);
    house(vx(-36), vz(-26), 6, 4, true);
    // the newer cottages further out
    house(cx - 22, cz + 6, 4, 6, true);
    house(cx + 8, cz - 22, 6, 4, false);
    house(cx + 14, cz + 12, 4, 4, false);
    house(cx - 8, cz + 16, 6, 4, false);
    house(cx - 24, cz - 8, 4, 4, true);

    // the church: a cobble nave with oak log posts, tall glass windows and a
    // steep oak roof, and a bell tower at its west end with a lantern for a
    // bell; on the free plot of the green nearest its middle, clear of the
    // train
    // the field, the well and the windmill come later: the church keeps off
    // them (and the windmill's sails), and off the houses already built
    const int fieldX = vx(-25), fieldZ = vz(-27);
    auto overlaps = [](int a0, int a1, int b0, int b1) { return a0 <= b1 && b0 <= a1; };
    auto plotFree = [&](int x0, int x1, int z0, int z1) {
        if ((overlaps(x0, x1, fieldX - 2, fieldX + 10) &&
             overlaps(z0, z1, fieldZ - 2, fieldZ + 9)) ||
            (overlaps(x0, x1, laneX - 2, laneX + 2) && overlaps(z0, z1, laneZ - 2, laneZ + 2)) ||
            (overlaps(x0, x1, millX - 6, millX + 6) && overlaps(z0, z1, millZ - 3, millZ + 8)))
            return false;
        for (int bx = x0; bx <= x1; ++bx)
            for (int bz = z0; bz <= z1; ++bz)
                if (g.top(bx, bz) > kVillageTop)
                    return false;
        return true;
    };
    // the free plot on the green nearest its middle
    const int greenReach = static_cast<int>((kVillageRadius - 8.0f) / kBlock);
    int churchX = 0, churchZ = 0, churchD = 1 << 30;
    for (int x0 = cx - greenReach; x0 + 9 <= cx + greenReach; ++x0)
        for (int z0 = cz - greenReach; z0 + 6 <= cz + greenReach; ++z0)
        {
            const int x1 = x0 + 9, z1 = z0 + 6;
            const int mx = (x0 + x1) / 2 - cx, mz = (z0 + z1) / 2 - cz;
            const int d = mx * mx + mz * mz;
            // the plot's corner furthest out, squared, in each direction
            auto outmost = [](int lo, int hi) { return lo * lo > hi * hi ? lo * lo : hi * hi; };
            const int reach = outmost(x0 - 3 - cx, x1 + 2 - cx) + outmost(z0 - 2 - cz, z1 + 2 - cz);
            if (d >= churchD || reach > greenReach * greenReach ||
                !roomForBuilding(clear, x0 - 3, x1 + 2, floor - 1, floor + 16, z0 - 1, z1 + 1) ||
                !plotFree(x0 - 3, x1 + 2, z0 - 2, z1 + 2))
                continue;
            churchD = d;
            churchX = x0;
            churchZ = z0;
        }
    if (churchD < (1 << 30))
    {
        // stone bricks on a cobble footing course, dark oak posts, tall
        // windows two wide on sills, a steep roof of dark oak steps, and at
        // the west end a bell tower with a hipped cap; symmetrical: ten
        // long with posts every three, seven wide so the door, the windows
        // over it and the tower stand in the middle of the ends
        const int x0 = churchX, z0 = churchZ, x1 = x0 + 9, z1 = z0 + 6;
        extras.landmarks.push_back("church");
        footing(g, x0 - 1, x1, z0, z1, floor);
        fill(g, x0, x1, floor, floor, z0, z1, COBBLE);
        fill(g, x0, x1, floor + 1, floor + 4, z0, z1, STONE_BRICKS);
        fill(g, x0 + 1, x1 - 1, floor, floor + 4, z0 + 1, z1 - 1, AIR); // the inside
        fill(g, x0 + 1, x1 - 1, floor - 1, floor - 1, z0 + 1, z1 - 1, PLANKS);
        for (int bx = x0; bx <= x1; bx += 3)
            for (int j = floor + 1; j <= floor + 4; ++j)
            {
                g.put(bx, j, z0, DARK_OAK_LOG);
                g.put(bx, j, z1, DARK_OAK_LOG);
            }
        for (int bx = x0 + 1; bx < x1; ++bx)
            if ((bx - x0) % 3 != 0)
            {
                g.put(bx, floor + 2, z0, WINDOW);
                g.put(bx, floor + 3, z0, WINDOW);
                g.put(bx, floor + 2, z1, WINDOW);
                g.put(bx, floor + 3, z1, WINDOW);
            }
        dressWindows(g, x0, z0, x1, z0, floor + 2, 3);
        dressWindows(g, x0, z1, x1, z1, floor + 2, 1);
        // the door in the middle of the east end, under a step, a window
        // above it, a lantern on a post either side
        const int mz = (z0 + z1) / 2;
        g.put(x1, floor, mz, DOOR);
        g.put(x1, floor + 1, mz, DOOR);
        g.put(x1, floor + 3, mz, WINDOW);
        putStairs(g, x1 + 1, floor + 2, mz, 2, ROOF);
        for (int side = -1; side <= 1; side += 2)
        {
            putFence(g, x1 + 1, floor, mz + side);
            putLamp(g, x1 + 1, floor + 1, mz + side);
        }
        pathFromDoor(x1, mz, 1, 0);
        flowerBeds(g, x0, z0, x1, z1, floor, 0);
        // the bell tower: stone bricks with dark oak corners, open round the
        // bell (a hung lantern), under a hipped cap
        const int tz = mz - 1;
        fill(g, x0 - 2, x0, floor, floor, tz, tz + 2, COBBLE);
        fill(g, x0 - 2, x0, floor + 1, floor + 10, tz, tz + 2, STONE_BRICKS);
        for (int j = floor + 1; j <= floor + 10; ++j)
            for (int c = 0; c < 4; ++c)
                g.put(c % 2 == 0 ? x0 - 2 : x0, j, c < 2 ? tz : tz + 2, DARK_OAK_LOG);
        // open on all four sides round the bell (a hung lantern), a window
        // in the middle of each outer face below
        g.put(x0 - 1, floor + 9, tz, AIR);
        g.put(x0 - 1, floor + 9, tz + 2, AIR);
        g.put(x0 - 2, floor + 9, tz + 1, AIR);
        g.put(x0, floor + 9, tz + 1, AIR);
        g.put(x0 - 1, floor + 9, tz + 1, AIR);
        putLamp(g, x0 - 1, floor + 9, tz + 1);
        g.put(x0 - 1, floor + 6, tz, WINDOW);
        g.put(x0 - 1, floor + 6, tz + 2, WINDOW);
        g.put(x0 - 2, floor + 6, tz + 1, WINDOW);
        buildHipRoof(g, x0 - 3, x0 + 1, tz - 1, tz + 3, floor + 11, ROOF, STONE_BRICKS);
        // the nave's roof, after the tower, so it stops against it, a
        // window in the middle of the east gable
        buildGableRoof(g, x0 - 1, x1 + 1, z0 - 1, z1 + 1, floor + 5, true, ROOF, STONE_BRICKS);
        g.put(x1, floor + 6, mz, WINDOW);
    }

    // the well at the crossing
    const int wx = vx(-27), wz = vz(-30);
    if (roomForBuilding(clear, wx - 1, wx + 1, floor, floor + 3, wz - 1, wz + 1))
    {
        // a ring of cobble round the water, fence posts at the corners and
        // a little hipped roof of dark oak steps, as in a block game's
        // village well
        fill(g, wx - 1, wx + 1, floor, floor, wz - 1, wz + 1, COBBLE);
        g.put(wx, floor, wz, WATER);
        for (int dx = -1; dx <= 1; dx += 2)
            for (int dz = -1; dz <= 1; dz += 2)
            {
                putFence(g, wx + dx, floor + 1, wz + dz);
                putFence(g, wx + dx, floor + 2, wz + dz);
            }
        buildHipRoof(g, wx - 1, wx + 1, wz - 1, wz + 1, floor + 3, ROOF, ROOF);
    }

    // the wheat field, with a ditch down the middle and hay bales beside it
    const int fx = fieldX, fz = fieldZ;
    for (int bx = fx; bx <= fx + 8; ++bx)
        for (int bz = fz; bz <= fz + 7; ++bz)
        {
            // never under a building
            if (clear.blocks(bx, floor, bz) || g.top(bx, bz) > kVillageTop)
                continue;
            g.put(bx, kVillageTop, bz, bx == fx + 4 ? WATER : FARMLAND);
            if (bx != fx + 4)
                g.plant[Grid::index(bx, floor, bz)] = WHEAT;
        }
    // bordered with oak logs at ground level, as a village farm is
    for (int bx = fx - 1; bx <= fx + 9; ++bx)
        for (int bz = fz - 1; bz <= fz + 8; ++bz)
            if ((bx == fx - 1 || bx == fx + 9 || bz == fz - 1 || bz == fz + 8) &&
                !clear.blocks(bx, kVillageTop, bz) && g.get(bx, floor, bz) == AIR)
            {
                g.put(bx, kVillageTop, bz, OAK_LOG);
                g.plant[Grid::index(bx, floor, bz)] = NO_PLANT;
            }
    g.put(fx - 1, floor, fz + 3, HAY);
    g.put(fx - 1, floor, fz + 4, HAY);
    g.put(fx - 1, floor + 1, fz + 4, HAY);

    // the windmill: a stone tower with a timber top, the sails facing south
    const int mx = millX, mz = millZ;
    if (roomForBuilding(clear, mx - 2, mx + 2, floor, floor + 12, mz - 2, mz + 7))
    {
        footing(g, mx - 1, mx + 1, mz - 1, mz + 1, floor);
        fill(g, mx - 1, mx + 1, floor, floor + 3, mz - 1, mz + 1, COBBLE);
        fill(g, mx - 1, mx + 1, floor + 4, floor + 6, mz - 1, mz + 1, PLANKS);
        for (int j = floor + 4; j <= floor + 6; ++j)
        {
            g.put(mx - 1, j, mz - 1, OAK_LOG);
            g.put(mx + 1, j, mz - 1, OAK_LOG);
            g.put(mx - 1, j, mz + 1, OAK_LOG);
            g.put(mx + 1, j, mz + 1, OAK_LOG);
        }
        // a hipped cap of dark oak steps over the timber top
        buildHipRoof(g, mx - 2, mx + 2, mz - 2, mz + 2, floor + 7, ROOF, PLANKS);
        g.put(mx, floor, mz + 1, DOOR);
        g.put(mx, floor + 1, mz + 1, DOOR);
        g.put(mx, floor + 5, mz + 1, WINDOW);
        extras.mill[0] = centerOf(mx);
        extras.mill[1] = static_cast<float>(floor + 6) * kBlock;
        // the hub stands clear of the roof's overhang, so the sails turn in
        // front of it
        extras.mill[2] = static_cast<float>(mz + 3) * kBlock + 0.8f;
        extras.hasMill = true;
        extras.landmarks.push_back("windmill");
    }

    const int lamps[][2] = {{vx(-29), vz(-32)}, {vx(-25), vz(-28)}, {vx(-29), vz(-21)},
                            {vx(-19), vz(-30)}, {cx - 12, cz + 12}, {cx + 12, cz - 12}};
    for (const int *lamp : lamps)
        if (roomForBuilding(clear, lamp[0], lamp[0], floor, floor + 3, lamp[1], lamp[1]))
            buildLampPost(g, lamp[0], lamp[1], floor);
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *villageStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
