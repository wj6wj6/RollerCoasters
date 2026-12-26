/************************************************************************
     File:        LandTerrain.cpp

     Comment:     The island's ground: its hills and cliffs, the lava, the rivers,
                  falls and ponds, the floating island, and the ride cut through
                  it all. See LandBuild.h.

*************************************************************************/

#include <math.h>
#include <stdlib.h>
#include <vector>

#include "LandBuild.h"
#include "LandGrid.h"
#include "LandMesh.h"
#include "LandShape.h"
#include "PixelArt.h"
#include "WaterFlow.h"
#include "WorldShape.h"

namespace Land
{

using PixelArt::hash;

int clayBand(int j)
{
    const int bands[6] = {CLAY_RED, CLAY_ORANGE, CLAY_YELLOW, CLAY_WHITE, CLAY_BROWN, CLAY_GREY};
    // bands one or two layers thick, the same all over the badlands
    return bands[hash(j / 2 + (j % 5 == 0 ? 1 : 0), 0, 43u) % 6u];
}

namespace
{
int stoneOrOre(int bx, int j, int bz, bool rich)
{
    const unsigned int h = hash(bx * 31 + j, bz * 17 + j * 7, 47u);
    if (h % 37u == 0)
        return ORE_COAL;
    if (h % 83u == 1)
        return ORE_IRON;
    if (h % 149u == 2)
        return ORE_GOLD;
    if (rich && h % 97u == 3)
        return ORE_DIAMOND;
    return STONE;
}
} // namespace

void buildTerrain(Grid &g)
{
    std::vector<int> tops(static_cast<size_t>(kSizeX) * kSizeZ, 0);
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const Site site = siteAt(centerOf(bx), centerOf(bz));
            int top = static_cast<int>(floorf(site.height / kBlock + 0.5f)) - 1;
            top = top < kMinY ? kMinY : (top > kMaxY - 1 ? kMaxY - 1 : top);
            tops[Grid::column(bx, bz)] = top;
            g.biome[Grid::column(bx, bz)] = static_cast<unsigned char>(site.biome);
        }

    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            if (!onIsland(bx, bz))
                continue; // the ring over the sea stays open
            const float cx = centerOf(bx), cz = centerOf(bz);
            const int top = tops[Grid::column(bx, bz)];
            const int biome = g.biome[Grid::column(bx, bz)];
            const float topY = static_cast<float>(top + 1) * kBlock;
            const float coast = WorldShape::inland(cx, cz);

            // how much higher or lower the neighbours are: cliffs are bare rock
            int steep = 0;
            for (int k = 0; k < 4; ++k)
            {
                const int nx = bx + (k == 0 ? 1 : (k == 1 ? -1 : 0));
                const int nz = bz + (k == 2 ? 1 : (k == 3 ? -1 : 0));
                if (!Grid::insideColumn(nx, nz) || !onIsland(nx, nz))
                    continue;
                const int d = top - tops[Grid::column(nx, nz)];
                steep = d > steep ? d : (-d > steep ? -d : steep);
            }
            const float patch = valueNoise(cx * 0.13f, cz * 0.13f, 53u);

            for (int j = kMinY; j <= top; ++j)
            {
                const int depth = top - j;
                int b = STONE;
                switch (biome)
                {
                case ALPINE: {
                    // Above the snow line the ground is snow two blocks deep,
                    // so the sides of the small steps are white too and the
                    // slopes read as one field of snow; where they drop
                    // further the rock shows under it in grey bands, and the
                    // sheer cliffs (six blocks or more) are bare. Below it,
                    // grassy slopes, snowy near the line, with rock where
                    // they are steep.
                    const float snowLine = (44.0f + patch * 6.0f) * kLift;
                    if (topY > snowLine)
                        b = (depth < 2 && steep < 6) ? SNOW : stoneOrOre(bx, j, bz, false);
                    else if (topY > 34.0f * kLift || steep >= 3)
                    {
                        if (steep >= 3)
                            b = stoneOrOre(bx, j, bz, false);
                        else if (depth == 0)
                            b = topY > 40.0f * kLift ? SNOWY_DIRT : GRASS;
                        else
                            b = depth < 3 ? DIRT : stoneOrOre(bx, j, bz, false);
                    }
                    else
                        b = depth == 0 ? (topY > 26.0f * kLift && patch > 0.4f ? SNOWY_DIRT : GRASS)
                                       : (depth < 3 ? DIRT : stoneOrOre(bx, j, bz, false));
                    break;
                }
                case VOLCANO:
                    if (topY < 9.0f * kLift && patch > 0.45f)
                        b = depth == 0 ? GRASS : (depth < 2 ? DIRT : BASALT);
                    else if (depth == 0 && patch > 0.7f)
                        b = GRAVEL; // ash
                    else
                        b = BASALT;
                    break;
                case MESA:
                    if (topY <= 0.0f)
                        b = depth == 0 ? (patch > 0.5f ? GRAVEL : SAND) : STONE; // the canyon bed
                    else if (depth == 0 && steep < 2 && topY > 12.0f * kLift)
                        b = RED_SAND;
                    else
                        b = clayBand(j);
                    break;
                case CRAG:
                    // the high crags' tops are bare rock under a layer of
                    // snow (snowfall()), not blocks of it
                    if (steep < 2 && topY < 26.0f * kLift)
                        b = depth == 0 ? GRASS : (depth < 2 ? DIRT : stoneOrOre(bx, j, bz, true));
                    else if (depth == 0 && patch > 0.62f && topY <= 44.0f * kLift)
                        b = MOSSY;
                    else
                        b = stoneOrOre(bx, j, bz, true);
                    break;
                case MANGROVE:
                    b = depth < 3 ? MUD : (depth < 5 ? DIRT : STONE);
                    break;
                case BAMBOO_JUNGLE:
                    if (steep >= 4 && depth == 0)
                        b = MOSSY;
                    else
                        b = depth == 0 ? GRASS : (depth < 3 ? DIRT : stoneOrOre(bx, j, bz, false));
                    break;
                default: {
                    float rocky, dunes;
                    shoreKind(cx / kScale, cz / kScale, rocky, dunes);
                    if (coast < 18.0f && rocky > 0.5f && (steep >= 2 || topY <= 5.0f))
                    {
                        // the headlands' sea cliffs: rock in layers of stone
                        // and cobble, moss on the tops and gravel at the
                        // water's edge, not one grey wall
                        const unsigned int r = hash(bx * 7 + j, bz * 3 - j, 99u) % 10u;
                        if (depth == 0 && topY <= 2.5f)
                            b = patch > 0.45f ? GRAVEL : STONE;
                        else if (depth == 0 && patch > 0.58f)
                            b = MOSSY;
                        else
                            b = (j + static_cast<int>(patch * 3.0f)) % 4 == 0 || r < 2u
                                    ? COBBLE
                                    : stoneOrOre(bx, j, bz, false);
                    }
                    else if ((topY <= 2.5f && coast < 14.0f) ||
                             (dunes > 0.5f && coast < 40.0f && topY <= 8.0f))
                        b = depth < 3 ? SAND : STONE; // the beach, and its dunes
                    else
                        b = depth == 0 ? GRASS : (depth < 3 ? DIRT : stoneOrOre(bx, j, bz, false));
                    break;
                }
                }
                g.put(bx, j, bz, b);
            }
        }
}

namespace
{
const float kLakeLava = 0.9f; // the still lake, like a block game's source

void setLavaHeight(Grid &g, int bx, int j, int bz, float height)
{
    const float h = height < 0.12f ? 0.12f : (height > 1.0f ? 1.0f : height);
    g.level[Grid::index(bx, j, bz)] = static_cast<unsigned char>(lroundf(h * kLavaLevels));
}

bool inCrater(int bx, int bz)
{
    const float dx = centerOf(bx) / kScale - kVolcanoX;
    const float dz = centerOf(bz) / kScale - kVolcanoZ;
    return dx * dx + dz * dz <= kCraterRadius * kCraterRadius;
}
} // namespace

void buildLavaLake(Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            if (!inCrater(bx, bz))
                continue;
            for (int j = g.top(bx, bz) + 1; j <= kLavaLakeTop; ++j)
                g.put(bx, j, bz, LAVA);
            if (g.get(bx, kLavaLakeTop, bz) == LAVA)
                setLavaHeight(g, bx, kLavaLakeTop, bz, kLakeLava);
        }
}

namespace
{
// How high the lava stands along a river (its cells, as traceLava() keeps
// them): the cells in the crater are the lake's; below it the river runs
// on as a slope instead of a flight of full steps. Each run of cells in
// one layer slopes evenly from the top of its layer down to where the next
// run, a layer lower, starts, so the surface goes on without a step; the
// first run, in the notch through the rim, stays level with the lake until
// its last two cells, so the lava pours over the rim instead of coming out
// from under it; above a deeper drop (where it reaches the sea) it bends
// down over the edge.
void slopeLava(Grid &g, const std::vector<int> &cells)
{
    const size_t n = cells.size() / 3;
    size_t a = 0;
    for (; a < n && inCrater(cells[3 * a], cells[3 * a + 1]); ++a)
        setLavaHeight(g, cells[3 * a], cells[3 * a + 2], cells[3 * a + 1], kLakeLava);
    bool first = true;
    while (a < n)
    {
        const int layer = cells[3 * a + 2];
        size_t b = a;
        while (b < n && cells[3 * b + 2] == layer)
            ++b;
        const float base = static_cast<float>(layer);
        const float top = base + (first && layer == kLavaLakeTop ? kLakeLava : 1.0f);
        const float bottom =
            b == n ? base + 0.6f : (cells[3 * b + 2] == layer - 1 ? base : base + 0.25f);
        const size_t count = b - a;
        const size_t level = first && count > 2 ? count - 2 : 0; // cells as high as the lake
        for (size_t k = a; k < b; ++k)
        {
            const size_t i = k - a;
            const float t = i < level ? 0.0f
                                      : (static_cast<float>(i - level) + 0.5f) /
                                            static_cast<float>(count - level);
            setLavaHeight(g, cells[3 * k], layer, cells[3 * k + 1],
                          top + (bottom - top) * t - base);
        }
        first = false;
        a = b;
    }
}
} // namespace

void traceLava(Grid &g, const float *points, int count, bool wide)
{
    int level = kLavaLakeTop; // from the lake: the first cells cut a notch in the rim
    int lastX = 0, lastZ = 0;
    bool started = false;
    std::vector<int> cells; // bx, bz, level of every cell of the channel

    auto visit = [&](int bx, int bz) {
        if (started && bx == lastX && bz == lastZ)
            return;
        if (!Grid::insideColumn(bx, bz))
        {
            started = false;
            return;
        }
        const int top = g.top(bx, bz);
        const int here = top < level ? top : level;
        g.clearAbove(bx, here, bz);
        g.put(bx, here, bz, LAVA);
        if (here - 1 >= kMinY && g.get(bx, here - 1, bz) == AIR)
            g.put(bx, here - 1, bz, STONE);
        cells.push_back(bx);
        cells.push_back(bz);
        cells.push_back(here);
        level = here;
        lastX = bx;
        lastZ = bz;
        started = true;
    };

    for (int i = 0; i + 1 < count; ++i)
    {
        const float ax = points[2 * i], az = points[2 * i + 1];
        const float ex = points[2 * i + 2] - ax, ez = points[2 * i + 3] - az;
        const int steps = static_cast<int>(sqrtf(ex * ex + ez * ez) * 2.0f) + 1;
        for (int s = 0; s <= steps; ++s)
        {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            const int bx = blockOf(ax + ex * t), bz = blockOf(az + ez * t);
            // move one side at a time so the channel has no diagonal gaps
            if (started && bx != lastX && bz != lastZ)
                visit(bx, lastZ);
            visit(bx, bz);
        }
    }

    slopeLava(g, cells);
    std::vector<int> river(cells); // and the cells beside them
    for (size_t i = 0; wide && i + 2 < cells.size(); i += 3)
        for (int k = 0; k < 4; ++k)
        {
            const int bx = cells[i] + (k == 0 ? 1 : (k == 1 ? -1 : 0));
            const int bz = cells[i + 1] + (k == 2 ? 1 : (k == 3 ? -1 : 0));
            const int here = cells[i + 2];
            if (!Grid::insideColumn(bx, bz) || g.top(bx, bz) < here || g.get(bx, here, bz) == LAVA)
                continue;
            g.clearAbove(bx, here, bz);
            g.put(bx, here, bz, LAVA);
            // as high as the lava beside it
            g.level[Grid::index(bx, here, bz)] = g.level[Grid::index(cells[i], here, cells[i + 1])];
            river.push_back(bx);
            river.push_back(bz);
            river.push_back(here);
        }
    // Lava under the river, not rock, where its surface dips below the
    // floor of a cell (where the river steps down, the sloping surface runs
    // below the floor of the cell above the step, and the rock there showed
    // through it as dark wedges): one or two cells, with rock under them.
    for (size_t i = 0; i + 2 < river.size(); i += 3)
    {
        const int bx = river[i], bz = river[i + 1], layer = river[i + 2];
        if (inCrater(bx, bz) || g.get(bx, layer, bz) != LAVA || g.get(bx, layer + 1, bz) != AIR)
            continue;
        const float own = static_cast<float>(layer) + lavaHeight(g, bx, layer, bz);
        float lowest = own;
        for (int c = 0; c < 4; ++c)
        {
            const float y = lavaCorner(g, bx + (c & 1), bz + (c >> 1), own);
            lowest = y < lowest ? y : lowest;
        }
        // (with room for an edge to bend down more once the world is done)
        for (int d = 1; d <= 2 && lowest < static_cast<float>(layer - d + 1) + 0.35f; ++d)
        {
            g.put(bx, layer - d, bz, LAVA);
            if (g.get(bx, layer - d - 1, bz) == AIR)
                g.put(bx, layer - d - 1, bz, STONE);
        }
    }
}

namespace
{
// A river of still water (sources) one block deep in a trench along a line
// of points, starting at `level` and never climbing: where the ground drops
// the river steps down with it. width: blocks across.
void buildRiver(Grid &g, const float *points, int count, int level, int width)
{
    int lastX = 1 << 20, lastZ = 1 << 20;
    auto visit = [&](int bx, int bz) {
        if (bx == lastX && bz == lastZ)
            return;
        lastX = bx;
        lastZ = bz;
        for (int w = 0; w < width; ++w)
        {
            const int x = bx + w;
            if (!Grid::insideColumn(x, bz) || !onIsland(x, bz))
                continue;
            const int top = g.top(x, bz);
            level = top < level ? top : level;
            g.clearAbove(x, level, bz);
            g.put(x, level, bz, WATER);
            if (g.get(x, level - 1, bz) == AIR)
                g.put(x, level - 1, bz, GRAVEL);
        }
    };
    for (int i = 0; i + 1 < count; ++i)
    {
        const float ax = points[2 * i], az = points[2 * i + 1];
        const float ex = points[2 * i + 2] - ax, ez = points[2 * i + 3] - az;
        const int steps = static_cast<int>(sqrtf(ex * ex + ez * ez) * 2.0f) + 1;
        for (int s = 0; s <= steps; ++s)
        {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            const int bx = blockOf(ax + ex * t), bz = blockOf(az + ez * t);
            if (bx != lastX && bz != lastZ && lastX != (1 << 20))
                visit(bx, lastZ); // no diagonal gaps
            visit(bx, bz);
        }
    }
}
} // namespace

void buildWaterfall(Grid &g)
{
    const int cx = (kFallX0 + kFallX1) / 2;
    const int lip = g.top(cx, kFallLipZ);
    const int pool = lip - kFallDrop;
    const int width = (kFallX1 - kFallX0) / 2; // half the fall's width

    // The gorge: open down to the pool from the cliff out to the north, wider
    // further out, its walls bare stone with the grass left on top.
    for (int bz = kFallLipZ + 1; bz <= kFallLipZ + 22; ++bz)
    {
        const int half = width + 3 + (bz - kFallLipZ) / 3;
        for (int bx = cx - half - 3; bx <= cx + half + 3; ++bx)
        {
            if (!Grid::insideColumn(bx, bz))
                continue;
            const int top = g.top(bx, bz);
            if (bx >= cx - half && bx <= cx + half)
            {
                g.clearAbove(bx, pool, bz);
                for (int j = kMinY; j <= pool; ++j)
                    if (g.get(bx, j, bz) == AIR)
                        g.put(bx, j, bz, STONE);
                g.put(bx, pool, bz, hash(bx, bz, 451u) % 3u == 0 ? GRAVEL : STONE);
            }
            else
                for (int j = pool; j < top; ++j) // the walls
                    g.put(bx, j, bz, hash(bx * 3 + j, bz, 453u) % 4u == 0 ? MOSSY : STONE);
        }
    }
    // The cliff behind the fall, sheer stone up to the lip, and stone round it.
    for (int bx = cx - width - 6; bx <= cx + width + 6; ++bx)
        for (int bz = kFallLipZ - 5; bz <= kFallLipZ; ++bz)
        {
            const int top = g.top(bx, bz);
            for (int j = pool; j <= (top > lip ? top : lip); ++j)
                g.put(bx, j, bz, hash(bx * 5 + j, bz, 455u) % 5u == 0 ? MOSSY : STONE);
        }
    // The stream: sources in a channel cut into the rock above the lip.
    for (int bx = kFallX0; bx <= kFallX1; ++bx)
        for (int bz = kFallLipZ - 4; bz <= kFallLipZ; ++bz)
        {
            g.clearAbove(bx, lip, bz);
            g.put(bx, lip, bz, WATER);
        }
    // The pool, round and a block deep, under the fall.
    const float poolRadius = static_cast<float>(width + 4);
    for (int bx = cx - width - 5; bx <= cx + width + 5; ++bx)
        for (int bz = kFallLipZ + 1; bz <= kFallLipZ + 14; ++bz)
        {
            const float dx = static_cast<float>(bx - cx),
                        dz = static_cast<float>(bz - kFallLipZ - 6) * 0.8f;
            if (dx * dx + dz * dz > poolRadius * poolRadius)
                continue;
            g.put(bx, pool, bz, WATER);
            g.put(bx, pool - 1, bz, GRAVEL);
        }
    // And the river from the pool to the sea.
    const std::vector<float> river =
        scaledLine(kRiver, static_cast<int>(sizeof(kRiver) / sizeof(kRiver[0]) / 2));
    const float start[] = {centerOf(cx), centerOf(kFallLipZ + 12), river[0], river[1]};
    buildRiver(g, start, 2, pool, 3);
    buildRiver(g, river.data(), static_cast<int>(river.size() / 2), pool, 3);
}

namespace
{
// The room that must stay free of water round the ride: within kWaterReach
// sideways of the centre line (the rails reach 1.6, the train 3), from
// kWaterBelow under the rails to kWaterAbove over them, so no water runs
// beside, under or over the track. Nothing holds the water back from it: the
// springs are placed where the water runs down clear of it by itself, and
// LandRideClearanceCheck checks that (LandWorld::waterNearRide()).
const float kWaterReach = 6.0f;
const float kWaterBelow = 6.0f;
const float kWaterAbove = 10.0f;
} // namespace

std::vector<unsigned char> waterZone(const std::vector<float> &ride)
{
    const float reach = kWaterReach;
    std::vector<unsigned char> zone(static_cast<size_t>(kSizeX) * kSizeY * kSizeZ, 0);
    for (size_t i = 0; i + 2 < ride.size(); i += 3)
    {
        const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
        for (int bx = blockOf(x - reach); bx <= blockOf(x + reach); ++bx)
            for (int bz = blockOf(z - reach); bz <= blockOf(z + reach); ++bz)
            {
                if (!Grid::insideColumn(bx, bz))
                    continue;
                const float x0 = static_cast<float>(bx) * kBlock;
                const float z0 = static_cast<float>(bz) * kBlock;
                const float nx = fmaxf(x0, fminf(x, x0 + kBlock));
                const float nz = fmaxf(z0, fminf(z, z0 + kBlock));
                if ((x - nx) * (x - nx) + (z - nz) * (z - nz) >= reach * reach)
                    continue;
                for (int j = blockOf(y - kWaterBelow); j <= blockOf(y + kWaterAbove); ++j)
                    if (Grid::inside(bx, j, bz))
                        zone[Grid::index(bx, j, bz)] = 1;
            }
    }
    return zone;
}

void spreadWater(Grid &g)
{
    WaterFlow::Field field(kSizeX, kSizeY, kSizeZ);
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            for (int j = kMinY; j <= kMaxY; ++j)
            {
                const size_t i = Grid::index(bx, j, bz);
                const int x = bx - kMinBX, y = j - kMinY, z = bz - kMinBZ;
                const int b = g.block[i];
                if (b == WATER)
                    field.addSource(x, y, z);
                else if (b != AIR || g.carved[i])
                    field.setCell(x, y, z, WaterFlow::SOLID);
                else if (j <= -1)
                    field.setCell(x, y, z, WaterFlow::SINK);
            }
    field.spread();
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            for (int j = kMinY; j <= kMaxY; ++j)
            {
                const int x = bx - kMinBX, y = j - kMinY, z = bz - kMinBZ;
                if (field.cell(x, y, z) != WaterFlow::WATER)
                    continue;
                const size_t i = Grid::index(bx, j, bz);
                g.block[i] = WATER;
                g.level[i] = static_cast<unsigned char>(field.level(x, y, z));
                // water falling into the sea reaches down to its surface
                if (j == 0 && g.get(bx, -1, bz) == AIR && !g.carved[Grid::index(bx, -1, bz)])
                {
                    g.put(bx, -1, bz, WATER);
                    g.level[Grid::index(bx, -1, bz)] = WaterFlow::FALLING;
                }
            }
}

void buildSpringPool(Grid &g, float x, float z, float radius)
{
    const int level = g.top(blockOf(x), blockOf(z));
    const int rings[3] = {CLAY_YELLOW, CLAY_ORANGE, CLAY_RED};
    for (int bx = blockOf(x - radius - 8.0f); bx <= blockOf(x + radius + 8.0f); ++bx)
        for (int bz = blockOf(z - radius - 8.0f); bz <= blockOf(z + radius + 8.0f); ++bz)
        {
            if (!Grid::insideColumn(bx, bz))
                continue;
            const float dx = centerOf(bx) - x, dz = centerOf(bz) - z;
            const float d = sqrtf(dx * dx + dz * dz) + (lattice(bx, bz, 497u) - 0.5f) * 1.5f;
            if (d > radius + 7.5f)
                continue;
            g.clearAbove(bx, level, bz);
            for (int j = kMinY; j <= level; ++j)
                if (g.get(bx, j, bz) == AIR)
                    g.put(bx, j, bz, CLAY_ORANGE);
            if (d <= radius)
            {
                g.put(bx, level, bz, WATER);
                g.put(bx, level - 1, bz, d < radius * 0.6f ? WATER : CLAY_WHITE);
                g.put(bx, level - 2, bz, CLAY_WHITE);
            }
            else
                g.put(bx, level, bz,
                      d < radius + 7.0f ? rings[static_cast<int>((d - radius) / 2.5f)] : RED_SAND);
        }
}

void buildPond(Grid &g, float x, float z, float radius)
{
    const int level = g.top(blockOf(x), blockOf(z));
    for (int bx = blockOf(x - radius - 4.0f); bx <= blockOf(x + radius + 4.0f); ++bx)
        for (int bz = blockOf(z - radius - 4.0f); bz <= blockOf(z + radius + 4.0f); ++bz)
        {
            if (!Grid::insideColumn(bx, bz))
                continue;
            const float dx = centerOf(bx) - x, dz = centerOf(bz) - z;
            const float d = sqrtf(dx * dx + dz * dz);
            if (d > radius + 3.0f)
                continue;
            g.clearAbove(bx, level, bz);
            for (int j = kMinY; j <= level; ++j)
                if (g.get(bx, j, bz) == AIR)
                    g.put(bx, j, bz, DIRT);
            if (d <= radius)
            {
                g.put(bx, level, bz, WATER);
                g.put(bx, level - 1, bz, SAND);
            }
            else
                g.put(bx, level, bz, d < radius + 1.4f ? SAND : GRASS);
        }
}

void buildFloatingIsland(Grid &g)
{
    const float radius = 7.5f; // in blocks
    for (int dx = -9; dx <= 9; ++dx)
        for (int dz = -9; dz <= 9; ++dz)
        {
            const float d =
                sqrtf(static_cast<float>(dx * dx + dz * dz)) + (lattice(dx, dz, 67u) - 0.5f) * 1.4f;
            if (d > radius)
                continue;
            const int depth = 1 + static_cast<int>((1.0f - (d / radius) * (d / radius)) * 10.0f);
            for (int k = 0; k < depth; ++k)
                g.put(kFloatX + dx, kFloatTop - k, kFloatZ + dz,
                      k == 0 ? GRASS
                             : (k < 2 ? DIRT : (oneIn(dx + k, dz, 69u, 9) ? ORE_GOLD : STONE)));
        }
    // the spring: sources in a channel to the east edge; the water runs over
    // the edge and falls (spreadWater)
    for (int k = 3; k <= 7; ++k)
        g.put(kFloatX + k, kFloatTop, kFloatZ, WATER);
    g.put(kFloatX + 7, kFloatTop - 1, kFloatZ, STONE);
}

void carveRide(Grid &g, const std::vector<float> &ride)
{
    for (size_t i = 0; i + 2 < ride.size(); i += 3)
    {
        const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
        if (x < kGridLo[0] - kCarveRadius || x > kGridHi[0] + kCarveRadius ||
            z < kGridLo[1] - kCarveRadius || z > kGridHi[1] + kCarveRadius)
            continue;
        const int jLow = blockOf(y - kCarveBelow);
        const int jHigh = blockOf(y + kCarveAbove);
        for (int bx = blockOf(x - kCarveRadius); bx <= blockOf(x + kCarveRadius); ++bx)
            for (int bz = blockOf(z - kCarveRadius); bz <= blockOf(z + kCarveRadius); ++bz)
            {
                if (!Grid::insideColumn(bx, bz))
                    continue;
                const float dx = centerOf(bx) - x;
                const float dz = centerOf(bz) - z;
                if (dx * dx + dz * dz > kCarveRadius * kCarveRadius)
                    continue;
                for (int j = jLow; j <= jHigh; ++j)
                {
                    const float cy = centerOf(j);
                    if (cy > y - kCarveBelow && cy <= y + kCarveAbove && Grid::inside(bx, j, bz))
                    {
                        g.put(bx, j, bz, AIR);
                        g.plant[Grid::index(bx, j, bz)] = NO_PLANT;
                        g.carved[Grid::index(bx, j, bz)] = 1;
                    }
                }
            }
    }
    // A thin roof left over a cutting would hang in the air: take it off.
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            for (int j = kMinY; j < kMaxY; ++j)
            {
                if (!g.carved[Grid::index(bx, j, bz)] || g.get(bx, j + 1, bz) == AIR)
                    continue;
                int thick = 0;
                while (j + 1 + thick <= kMaxY && g.get(bx, j + 1 + thick, bz) != AIR)
                    ++thick;
                if (thick > 4)
                    continue;
                for (int k = 1; k <= thick; ++k)
                    if (g.get(bx, j + k, bz) != LAVA && g.get(bx, j + k, bz) != WATER)
                        g.put(bx, j + k, bz, AIR);
            }

    // the bed: whatever ground is left right under the rails
    for (size_t i = 0; i + 2 < ride.size(); i += 3)
    {
        const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
        for (int bx = blockOf(x - 2.4f); bx <= blockOf(x + 2.4f); ++bx)
            for (int bz = blockOf(z - 2.4f); bz <= blockOf(z + 2.4f); ++bz)
            {
                const int j = blockOf(y - kCarveBelow - 0.01f);
                if (!Grid::inside(bx, j, bz) || g.carved[Grid::index(bx, j, bz)])
                    continue;
                const int b = g.get(bx, j, bz);
                if (b != AIR && b != LAVA && b != WATER && !isGrowth(b))
                    g.put(bx, j, bz, GRAVEL);
            }
    }
}

void scatterBoulders(Grid &g, const Clearance &clear)
{
    for (int bx = kMinBX + 3; bx < kMaxBX - 3; ++bx)
        for (int bz = kMinBZ + 3; bz < kMaxBZ - 3; ++bz)
        {
            const int biome = g.biome[Grid::column(bx, bz)];
            const unsigned int h = hash(bx, bz, 817u);
            // on the beaches too, a few more than on the meadows, the sand
            // between them left open
            const int ground = g.get(bx, g.top(bx, bz), bz);
            const bool beach = biome == MEADOW && (ground == SAND || ground == GRAVEL);
            const unsigned int every = beach                    ? 90u
                                       : biome == ALPINE        ? 60u
                                       : biome == BAMBOO_JUNGLE ? 110u
                                       : biome == CRAG          ? 80u
                                       : biome == MEADOW        ? 150u
                                                                : 0u;
            if (every == 0u || h % every != 0u)
                continue;
            const float vx = centerOf(bx) - kVillageX, vz = centerOf(bz) - kVillageZ;
            if (vx * vx + vz * vz < (kVillageRadius + 10.0f) * (kVillageRadius + 10.0f))
                continue;
            const int top = g.top(bx, bz);
            bool fits = beach ? top >= kSeaLayer : top > kSeaLayer;
            for (int dx = -1; dx <= 1 && fits; ++dx)
                for (int dz = -1; dz <= 1 && fits; ++dz)
                {
                    const int t = g.top(bx + dx, bz + dz), b = g.get(bx + dx, t, bz + dz);
                    fits =
                        (b == GRASS || b == PODZOL || b == STONE || b == DIRT || b == SNOWY_DIRT ||
                         b == SNOW || b == COARSE_DIRT || b == SAND || b == GRAVEL) &&
                        abs(t - top) <= 1;
                    for (int j = t + 1; j <= t + 3 && fits; ++j)
                        fits = g.get(bx + dx, j, bz + dz) == AIR &&
                               !isFixture(g.plant[Grid::index(bx + dx, j, bz + dz)]) &&
                               !clear.blocks(bx + dx, j, bz + dz);
                }
            if (!fits)
                continue;
            auto rock = [&](int x, int j, int z) {
                const unsigned int r = hash(x * 3 + j, z, 819u) % 10u;
                int b = STONE;
                if (biome == ALPINE || biome == BAMBOO_JUNGLE)
                    b = r < 6u ? MOSSY : COBBLE;
                else if (biome == MEADOW)
                    b = r < 4u ? STONE : (r < 7u ? COBBLE : MOSSY);
                else
                    b = r < 6u ? STONE : COBBLE;
                g.put(x, j, z, b);
                g.plant[Grid::index(x, j, z)] = NO_PLANT;
            };
            // the middle, sunk a block, one or two high above the ground
            rock(bx, top, bz);
            const int height = 1 + static_cast<int>((h >> 8) % 2u);
            for (int j = 1; j <= height; ++j)
                rock(bx, top + j, bz);
            // some of the four beside it, a block high
            for (int k = 0; k < 4; ++k)
                if ((h >> (12 + k)) & 1u)
                {
                    const int x = bx + kFacing[k][0], z = bz + kFacing[k][1];
                    rock(x, g.top(x, z) + 1, z);
                }
        }
}

void lightTunnels(Grid &g, const std::vector<float> &along, const Clearance &clear)
{
    float travelled = 0.0f;
    float next = 0.0f;
    int side = 1;
    for (size_t i = 3; i + 2 < along.size(); i += 3)
    {
        const float x = along[i], y = along[i + 1], z = along[i + 2];
        const float dx = x - along[i - 3], dz = z - along[i - 1];
        const float step = sqrtf(dx * dx + dz * dz);
        travelled += step;
        if (travelled < next || step < 1.0e-4f)
            continue;
        if (!g.solid(blockOf(x), blockOf(y + kCarveAbove + 1.5f), blockOf(z)))
            continue; // open sky above
        next = travelled + 11.0f;
        side = -side;
        // a little way into the wall, at head height
        const float s = static_cast<float>(side);
        const float lx = x + dz / step * s * (kCarveRadius + 1.6f);
        const float lz = z - dx / step * s * (kCarveRadius + 1.6f);
        const int bx = blockOf(lx), bz = blockOf(lz), j = blockOf(y + 4.0f);
        if (!Grid::inside(bx, j, bz) || clear.blocks(bx, j, bz))
            continue;
        const int here = g.get(bx, j, bz);
        if (here == AIR || here == LAVA || here == WATER)
            continue;
        // now and then a crystal grown in the rock; otherwise a lantern in
        // a niche cut a block into the wall, opening on the tunnel, standing
        // on its sill under a roof of rock (a glowing block set in the wall
        // would look like a lamp left on all day)
        const float in = kCarveRadius + 1.6f - kBlock; // the cell in front of it
        const int fx = blockOf(x + dz / step * s * in), fz = blockOf(z - dx / step * s * in);
        const bool opens = g.get(fx, j, fz) == AIR;
        if (hash(bx, bz, 71u) % 3u == 0 || !opens || !g.solid(bx, j - 1, bz) ||
            !g.solid(bx, j + 1, bz))
        {
            g.put(bx, j, bz, CRYSTAL);
            continue;
        }
        g.put(bx, j, bz, AIR);
        putLamp(g, bx, j, bz);
    }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *terrainStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
