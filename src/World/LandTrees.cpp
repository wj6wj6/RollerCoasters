/************************************************************************
     File:        LandTrees.cpp

     Comment:     The trees one at a time: oak, birch, cherry, spruce, mangrove,
                  bamboo, giant mushrooms and the giant oak. LandPlants.cpp says
                  where they stand. See LandBuild.h.

*************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <vector>

#include "LandBuild.h"
#include "LandGrid.h"
#include "LandShape.h"
#include "PixelArt.h"

namespace Land
{

using PixelArt::hash;

bool commit(Grid &g, const Clearance &clear, const std::vector<Placed> &blocks)
{
    for (const Placed &p : blocks)
        if (!Grid::inside(p.bx, p.j, p.bz) || clear.blocks(p.bx, p.j, p.bz) ||
            (g.get(p.bx, p.j, p.bz) != AIR && !isGrowth(g.get(p.bx, p.j, p.bz))) ||
            isFixture(g.plant[Grid::index(p.bx, p.j, p.bz)]))
            return false;
    for (const Placed &p : blocks)
        if (g.get(p.bx, p.j, p.bz) == AIR)
        {
            g.put(p.bx, p.j, p.bz, p.block);
            g.plant[Grid::index(p.bx, p.j, p.bz)] = NO_PLANT;
        }
    return true;
}

void roundTree(std::vector<Placed> &out, int bx, int base, int bz, int log, int leaves, int trunk,
               bool wide)
{
    for (int k = 0; k < trunk; ++k)
        out.push_back(Placed{bx, base + k, bz, log});
    const unsigned int seed = hash(bx, bz, 71u);
    const int layers = 4 + static_cast<int>(seed % 2u);
    const int crown = base + trunk - 2 - (layers - 4);
    for (int layer = 0; layer < layers; ++layer)
    {
        const int fromTop = layers - 1 - layer;
        const int radius = fromTop >= 2 ? (wide ? 3 : 2) : (fromTop == 1 ? (wide ? 2 : 1) : 1);
        for (int dx = -radius; dx <= radius; ++dx)
            for (int dz = -radius; dz <= radius; ++dz)
            {
                if (dx == 0 && dz == 0 && fromTop >= 2)
                    continue; // the trunk
                const bool edge = dx == radius || dx == -radius || dz == radius || dz == -radius;
                const bool corner =
                    (dx == radius || dx == -radius) && (dz == radius || dz == -radius);
                const unsigned int r = hash(bx * 3 + dx, bz * 5 + dz + layer * 17, 73u) % 8u;
                if (corner && (fromTop == 0 || r < 5u))
                    continue;
                if (edge && !corner && radius >= 2 && r < (fromTop == 0 ? 4u : 2u))
                    continue;
                out.push_back(Placed{bx + dx, crown + layer, bz + dz, leaves});
            }
    }
    // a leaf sticking out from the widest layer
    if (seed % 3u == 0u)
    {
        const int r = wide ? 4 : 3;
        const int side = static_cast<int>((seed >> 4) % 4u);
        const int ox = side == 0 ? r : (side == 1 ? -r : 0),
                  oz = side == 2 ? r : (side == 3 ? -r : 0);
        out.push_back(Placed{bx + ox, crown + 1, bz + oz, leaves});
    }
}

void cherryTree(std::vector<Placed> &out, int bx, int base, int bz, unsigned int h)
{
    const int trunk = 3 + static_cast<int>(h % 2u);
    for (int k = 0; k < trunk; ++k)
        out.push_back(Placed{bx, base + k, bz, DARK_OAK_LOG});
    const int branches = 2 + static_cast<int>((h >> 3) % 2u);
    const float start = static_cast<float>((h >> 5) % 360u) * 0.0174533f;
    for (int b = 0; b < branches; ++b)
    {
        const float a = start + 6.2831853f * static_cast<float>(b) / static_cast<float>(branches) +
                        (static_cast<float>((h >> (8 + b * 3)) % 7u) - 3.0f) * 0.12f;
        const float ux = cosf(a), uz = sinf(a);
        const int length = 2 + static_cast<int>((h >> (12 + b * 2)) % 2u);
        int ex = bx, ey = base + trunk - 1, ez = bz;
        for (int k = 1; k <= length; ++k)
        {
            ex = bx + static_cast<int>(lroundf(ux * static_cast<float>(k) * 1.2f));
            ez = bz + static_cast<int>(lroundf(uz * static_cast<float>(k) * 1.2f));
            ey = base + trunk - 1 + k;
            out.push_back(Placed{ex, ey, ez, DARK_OAK_LOG});
        }
        // the crown at the branch's end: a flat dome, widest a block above it
        for (int dy = -1; dy <= 2; ++dy)
        {
            const float radius = dy == -1 ? 2.6f : (dy == 0 ? 3.6f : (dy == 1 ? 3.1f : 1.9f));
            for (int dx = -4; dx <= 4; ++dx)
                for (int dz = -4; dz <= 4; ++dz)
                {
                    const float d = sqrtf(static_cast<float>(dx * dx + dz * dz)) +
                                    (lattice(ex + dx * 7, ez + dz * 3 + dy, 79u) - 0.5f) * 0.9f;
                    if (d > radius || (dx == 0 && dz == 0 && dy < 1))
                        continue;
                    out.push_back(Placed{ex + dx, ey + dy, ez + dz, LEAVES_CHERRY});
                    // blossom hanging from the underside
                    if (dy == -1 && hash(ex + dx, ez + dz, 81u) % 4u == 0u)
                        out.push_back(Placed{ex + dx, ey - 2, ez + dz, LEAVES_CHERRY});
                }
        }
    }
}

void bigOak(std::vector<Placed> &out, int bx, int base, int bz, unsigned int h)
{
    const int trunk = 7 + static_cast<int>(h % 3u);
    for (int k = 0; k < trunk; ++k)
        out.push_back(Placed{bx, base + k, bz, OAK_LOG});
    auto ball = [&](int cx, int cy, int cz, float radius) {
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -3; dx <= 3; ++dx)
                for (int dz = -3; dz <= 3; ++dz)
                {
                    const float d = sqrtf(static_cast<float>(dx * dx + dz * dz) +
                                          1.8f * static_cast<float>(dy * dy)) +
                                    (lattice(cx + dx * 5, cz + dz * 7 + dy, 83u) - 0.5f) * 0.8f;
                    if (d <= radius)
                        out.push_back(Placed{cx + dx, cy + dy, cz + dz, LEAVES_OAK});
                }
    };
    const int branches = 3 + static_cast<int>((h >> 3) % 2u);
    for (int b = 0; b < branches; ++b)
    {
        const float a = static_cast<float>((h >> 5) % 360u) * 0.0174533f +
                        6.2831853f * static_cast<float>(b) / static_cast<float>(branches);
        const int from = base + trunk - 4 + b % 3;
        const int length = 2 + static_cast<int>((h >> (9 + b)) % 2u);
        int ex = bx, ey = from, ez = bz;
        for (int k = 1; k <= length; ++k)
        {
            ex = bx + static_cast<int>(lroundf(cosf(a) * static_cast<float>(k)));
            ez = bz + static_cast<int>(lroundf(sinf(a) * static_cast<float>(k)));
            ey = from + k / 2;
            out.push_back(Placed{ex, ey, ez, OAK_LOG});
        }
        ball(ex, ey + 1, ez, 2.4f);
    }
    ball(bx, base + trunk, bz, 2.9f);
}

void spruce(std::vector<Placed> &out, int bx, int base, int bz, int trunk, int bare)
{
    for (int k = 0; k < trunk; ++k)
        out.push_back(Placed{bx, base + k, bz, SPRUCE_LOG});
    out.push_back(Placed{bx, base + trunk, bz, LEAVES_SPRUCE}); // the tip
    const int lowest = base + bare;
    for (int j = base + trunk - 1, layer = 0; j >= lowest; --j, ++layer)
    {
        int radius = layer % 2 == 0 ? 1 : 2;
        if (j == lowest && trunk >= 8)
            radius = 3; // a wider skirt at the foot of a tall one
        for (int dx = -radius; dx <= radius; ++dx)
            for (int dz = -radius; dz <= radius; ++dz)
            {
                const bool corner = abs(dx) == radius && abs(dz) == radius;
                if ((dx == 0 && dz == 0) || corner ||
                    (radius == 3 && abs(dx) + abs(dz) > 4)) // round off the skirt
                    continue;
                out.push_back(Placed{bx + dx, j, bz + dz, LEAVES_SPRUCE});
            }
    }
}

void megaSpruce(std::vector<Placed> &out, int bx, int base, int bz, int height)
{
    for (int k = 0; k < height; ++k)
        for (int t = 0; t < 4; ++t)
            out.push_back(Placed{bx + t % 2, base + k, bz + t / 2, SPRUCE_LOG});
    const int crown = height * 2 / 5 + 2; // layers of needles from the top down
    for (int layer = 0; layer <= crown; ++layer)
    {
        const int j = base + height - layer; // the cap sits on the trunk
        const int radius = layer == 0 ? 0 : (layer + 1) / 2;
        for (int dx = -radius; dx <= 1 + radius; ++dx)
            for (int dz = -radius; dz <= 1 + radius; ++dz)
            {
                const bool trunk = dx >= 0 && dx <= 1 && dz >= 0 && dz <= 1 && layer > 0;
                // distance out from the trunk's edge, for a round layer
                const int ox = dx < 0 ? -dx : (dx > 1 ? dx - 1 : 0);
                const int oz = dz < 0 ? -dz : (dz > 1 ? dz - 1 : 0);
                if (trunk || (radius >= 2 && ox * ox + oz * oz > radius * radius + 1))
                    continue;
                out.push_back(Placed{bx + dx, j, bz + dz, LEAVES_SPRUCE});
            }
    }
}

void giantMushroom(std::vector<Placed> &out, int bx, int base, int bz, int stem)
{
    for (int k = 0; k < stem; ++k)
        out.push_back(Placed{bx, base + k, bz, MUSHROOM_STEM});
    for (int dx = -2; dx <= 2; ++dx)
        for (int dz = -2; dz <= 2; ++dz)
        {
            const bool corner = (dx == 2 || dx == -2) && (dz == 2 || dz == -2);
            if (corner)
                continue;
            const bool rim = dx == 2 || dx == -2 || dz == 2 || dz == -2;
            out.push_back(Placed{bx + dx, base + stem - (rim ? 1 : 0), bz + dz, MUSHROOM_CAP});
        }
}

bool crowded(const Grid &g, int bx, int j, int bz, int reach)
{
    for (int dx = -reach; dx <= reach; ++dx)
        for (int dz = -reach; dz <= reach; ++dz)
        {
            const int b = g.get(bx + dx, j, bz + dz);
            const int above = g.get(bx + dx, j + 1, bz + dz);
            if ((b >= OAK_LOG && b <= SPRUCE_LOG) || (above >= OAK_LOG && above <= SPRUCE_LOG) ||
                b == MUSHROOM_STEM || b == CACTUS || (b >= PLANKS && b <= DOOR) || b == COBBLE)
                return true;
        }
    return false;
}

void buildGiantTree(Grid &g, const Clearance &clear, Extras &extras)
{
    int bestX = 0, bestZ = 0, bestTop = 0, bestScore = 1 << 30;
    for (int bx = kMinBX + 12; bx < kMaxBX - 12; bx += 3)
        for (int bz = kMinBZ + 12; bz < kMaxBZ - 12; bz += 3)
        {
            const float vx = centerOf(bx) - kVillageX, vz = centerOf(bz) - kVillageZ;
            if (vx * vx + vz * vz < (kVillageRadius + 20.0f) * (kVillageRadius + 20.0f))
                continue;
            int low, high;
            if (!openMeadow(g, bx, bz, 4, low, high) || high - low > 1)
                continue;
            const int score = abs(bx - 20) + abs(bz + 40); // the open meadow in the south
            if (score >= bestScore || !seenFromRide(clear, bx, bz, 12, 24))
                continue;
            if (!roomForBuilding(clear, bx - 10, bx + 10, low, low + 30, bz - 10, bz + 10))
                continue;
            bestScore = score;
            bestX = bx;
            bestZ = bz;
            bestTop = high;
        }
    if (bestScore == 1 << 30)
        return;

    extras.meadow[0] = centerOf(bestX);
    extras.meadow[1] = centerOf(bestZ);
    extras.hasMeadow = true;
    std::vector<Placed> tree;
    const int base = bestTop + 1, trunk = 16;
    for (int k = 0; k < trunk; ++k)
        for (int dx = -1; dx <= 1; ++dx)
            for (int dz = -1; dz <= 1; ++dz)
                if (k < trunk - 3 || (dx == 0 && dz == 0))
                    tree.push_back(Placed{bestX + dx, base + k, bestZ + dz, OAK_LOG});
    // roots spreading over the ground
    const int roots[4][2] = {{2, 0}, {-2, 0}, {0, 2}, {0, -2}};
    for (const int *r : roots)
    {
        tree.push_back(Placed{bestX + r[0], base, bestZ + r[1], OAK_LOG});
        tree.push_back(Placed{bestX + r[0] * 3 / 2, base, bestZ + r[1] * 3 / 2, OAK_LOG});
    }
    // boughs reaching out, and the crown: a flattened ball of leaves
    for (const int *r : roots)
        for (int k = 1; k <= 4; ++k)
            tree.push_back(
                Placed{bestX + r[0] / 2 * k, base + 10 + k / 2, bestZ + r[1] / 2 * k, OAK_LOG});
    const int crown = base + trunk - 2;
    for (int dx = -9; dx <= 9; ++dx)
        for (int dz = -9; dz <= 9; ++dz)
            for (int dy = -4; dy <= 5; ++dy)
            {
                const float d = sqrtf(static_cast<float>(dx * dx + dz * dz) +
                                      static_cast<float>(dy * dy) * 2.6f);
                if (d > 8.5f + (lattice(bestX + dx * 7 + dy, bestZ + dz, 477u) - 0.5f) * 2.0f)
                    continue;
                tree.push_back(Placed{bestX + dx, crown + dy, bestZ + dz, LEAVES_OAK});
            }
    commit(g, clear, tree);
}

void mangrove(Grid &g, const Clearance &clear, int bx, int base, int bz, unsigned int h)
{
    std::vector<Placed> tree;
    // trunks of different heights, so the crowns stand at different levels
    // and the swamp is not one flat green roof
    const int lift = 3, trunk = 4 + static_cast<int>(h % 6u);
    const int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const int *d : dirs)
    {
        // a root from the mud two blocks out, arching up into the trunk
        tree.push_back(Placed{bx + d[0] * 2, base, bz + d[1] * 2, MANGROVE_LOG});
        tree.push_back(Placed{bx + d[0] * 2, base + 1, bz + d[1] * 2, MANGROVE_LOG});
        tree.push_back(Placed{bx + d[0], base + 2, bz + d[1], MANGROVE_LOG});
    }
    for (int k = lift; k < lift + trunk; ++k)
        tree.push_back(Placed{bx, base + k, bz, MANGROVE_LOG});
    const int crown = base + lift + trunk - 2;
    for (int dx = -4; dx <= 4; ++dx)
        for (int dz = -4; dz <= 4; ++dz)
            for (int dy = 0; dy <= 3; ++dy)
            {
                const float r =
                    sqrtf(static_cast<float>(dx * dx + dz * dz)) + static_cast<float>(dy) * 0.9f;
                if (r > 3.7f + (lattice(bx + dx * 5 + dy, bz + dz, 731u) - 0.5f) * 1.5f)
                    continue;
                if (dx == 0 && dz == 0 && dy < 2)
                    continue;
                tree.push_back(Placed{bx + dx, crown + dy, bz + dz, LEAVES_MANGROVE});
            }
    if (!commit(g, clear, tree))
        return;
    // vines hanging down from the crown's underside
    for (int dx = -4; dx <= 4; ++dx)
        for (int dz = -4; dz <= 4; ++dz)
        {
            if (g.get(bx + dx, crown, bz + dz) != LEAVES_MANGROVE ||
                hash(bx + dx, bz + dz, 733u) % 3u != 0)
                continue;
            const int length = 2 + static_cast<int>(hash(bx + dx, bz + dz, 735u) % 5u);
            for (int k = 1; k <= length; ++k)
            {
                const int j = crown - k;
                const size_t cell = Grid::index(bx + dx, j, bz + dz);
                if (!Grid::inside(bx + dx, j, bz + dz) || g.block[cell] != AIR || g.carved[cell] ||
                    clear.blocks(bx + dx, j, bz + dz))
                    break;
                g.plant[cell] = VINES;
            }
        }
}

bool bambooCane(Grid &g, const Clearance &clear, int bx, int base, int bz, int height)
{
    for (int k = 0; k < height; ++k)
    {
        const size_t cell = Grid::index(bx, base + k, bz);
        if (!Grid::inside(bx, base + k, bz) || g.block[cell] != AIR || g.carved[cell] ||
            g.plant[cell] != NO_PLANT || clear.blocks(bx, base + k, bz))
            return false;
    }
    for (int k = 0; k < height; ++k)
        g.plant[Grid::index(bx, base + k, bz)] = k == height - 1 ? BAMBOO_TOP : BAMBOO;
    return true;
}

void bambooCanopy(Grid &g, const Clearance &clear, int bx, int top, int bz)
{
    for (int dy = -2; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            for (int dz = -1; dz <= 1; ++dz)
            {
                const int reach = abs(dx) + abs(dz);
                if (dy == 1 ? reach != 0 : (reach == 0 || (dy == -2 && reach > 1)))
                    continue;
                // the corners and the lowest ring only now and then
                const unsigned int h = hash(bx + dx, bz + dz * 7 + dy * 31, 747u);
                if ((reach == 2 || dy == -2) && h % 3u != 0)
                    continue;
                const int x = bx + dx, y = top + dy, z = bz + dz;
                const size_t cell = Grid::index(x, y, z);
                if (!Grid::inside(x, y, z) || g.block[cell] != AIR || g.carved[cell] ||
                    g.plant[cell] != NO_PLANT || clear.blocks(x, y, z))
                    continue;
                g.block[cell] = LEAVES_BAMBOO;
            }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *treesStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
