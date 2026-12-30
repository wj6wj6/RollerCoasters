/************************************************************************
     File:        RealmLand.cpp

     Comment:     See RealmLand.h.

*************************************************************************/
#include "RealmLand.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "LandBuild.h"
#include "LandMesh.h"
#include "LandTextures.h"
#include "PixelArt.h"
#include "RealmRails.h"
#include "WaterFlow.h"

namespace Realm
{
using namespace Land;
using PixelArt::hash;

namespace
{
constexpr int kMostKept = 420; // chunks; some 50 to 100 MB
constexpr int kCrown = 8;      // how far a tree reaches from its trunk, in blocks
constexpr int kTallest = 34;   // and up
constexpr int kLight = 15;     // how far light goes

// The block of a column's layer `j`, `under` layers under its top.
int groundBlock(const Column &c, int bx, int j, int bz, int under, float steep)
{
    const unsigned int each = hash(bx * 5 + j, bz, 1107u);
    const auto rock = [&] {
        const unsigned int h = each % 97u;
        return h == 0u ? ORE_COAL : (h == 1u ? ORE_IRON : (h < 8u ? COBBLE : STONE));
    };
    const float y = c.height;
    switch (c.kind)
    {
    case Ground::Seabed:
        if (y < -120.0f || steep > 3.0f)
            return under > 1 || each % 5u != 0u ? STONE : GRAVEL;
        return under > 2 ? STONE : (each % 13u == 0u ? GRAVEL : SAND);
    case Ground::Reef:
        return under > 2 ? STONE : (each % 6u == 0u ? MOSSY : SAND);
    case Ground::Beach:
        if (c.region == CANYON)
            return under > 2 ? clayBand(j) : RED_SAND;
        return under > 3 ? STONE : SAND;
    case Ground::Pebbles:
        return under > 2 ? rock() : (each % 4u == 0u ? STONE : GRAVEL);
    case Ground::Mesa:
        if (under == 0 && steep < 1.6f && each % 13u != 0u)
            return valueNoise(centerOf(bx) * 0.02f, centerOf(bz) * 0.02f, 1109u) > 0.64f
                       ? COARSE_DIRT
                       : RED_SAND;
        return clayBand(j);
    case Ground::Ash:
        if (under > 3)
            return STONE;
        return each % 11u == 0u ? COBBLE : (each % 43u == 0u ? MAGMA : BASALT);
    case Ground::Lava:
        return under == 0 ? LAVA : (under < 4 ? BASALT : STONE);
    case Ground::Highland:
    case Ground::Scree: {
        const float snow = 176.0f +
                           26.0f * valueNoise(centerOf(bx) * 0.03f, centerOf(bz) * 0.03f, 1115u) +
                           static_cast<float>(each % 11u);
        // (in streaks down the steep sides, where the snow does not hold)
        const float streak = valueNoise(centerOf(bx) * 0.085f, centerOf(bz) * 0.085f, 1119u);
        const bool bare = steep > 2.6f && each % 7u != 0u && (y < snow || streak < 0.44f);
        if (bare)
            return rock();
        if (under > (y > snow && steep > 2.6f ? 5 : 2))
            return STONE;
        if (y > snow)
            return SNOW;
        if (y > snow - 34.0f)
            return under == 0 ? SNOWY_DIRT : DIRT;
        // moss and needles on the lower slopes
        if (under == 0)
            return valueNoise(centerOf(bx) * 0.05f, centerOf(bz) * 0.05f, 1117u) > 0.62f ? PODZOL
                                                                                         : GRASS;
        return DIRT;
    }
    case Ground::Wheat:
        if (under == 0)
            return bx % 9 == 0 ? CLAY : (bz % 23 == 0 ? PATH : FARMLAND);
        break;
    case Ground::Paddy:
        if (under < 2 && steep < 0.5f)
            return MUD;
        return under == 0 ? GRASS : (steep > 0.5f && under < 3 ? COBBLE : DIRT);
    case Ground::Terrace:
        if (steep > 0.5f && under > 0 && under < 3)
            return each % 3u == 0u ? MOSSY : COBBLE; // the walls of the steps
        break;
    case Ground::Bank:
        return under > 2 ? STONE
                         : (c.water > Column::kNoWater ? CLAY : (each % 3u == 0u ? GRAVEL : SAND));
    default:
        break;
    }
    if (steep > 2.6f)
        return each % 4u == 0u ? MOSSY : rock();
    return under == 0 ? GRASS : (under < 3 ? DIRT : rock());
}

int biomeOf(const Column &c)
{
    switch (c.kind)
    {
    case Ground::Highland:
    case Ground::Scree:
    case Ground::Pebbles:
        return ALPINE;
    case Ground::Mesa:
        return Land::MESA;
    case Ground::Ash:
    case Ground::Lava:
        return VOLCANO;
    case Ground::Bamboo:
        return BAMBOO_JUNGLE;
    default:
        return c.region == CANYON ? Land::MESA : Land::MEADOW;
    }
}
} // namespace

Plot::Plot(const Extent &extent, int margin) : Extent(extent)
{
    x0 -= margin;
    x1 += margin;
    z0 -= margin;
    z1 += margin;
    const float side = kBlock * static_cast<float>((std::max)(wide(), deep()));
    RealmRails::samplesNear(static_cast<float>(x0) * kBlock, static_cast<float>(z0) * kBlock, side,
                            rails);
    columns_.resize(columns());
    const std::vector<RealmRails::Sample> &allRails = RealmRails::samples();
    std::vector<int> rowRails;
    rowRails.reserve(rails.size());
    for (int bx = x0; bx < x1; ++bx)
    {
        const float cx = centerOf(bx);
        rowRails.clear();
        for (int idx : rails)
            if (fabsf(allRails[static_cast<size_t>(idx)].x - cx) <= RealmRails::kNear)
                rowRails.push_back(idx);
        for (int bz = z0; bz < z1; ++bz)
            columns_[column(bx, bz)] = shape(cx, centerOf(bz), rowRails);
    }
}

float Plot::steep(int bx, int bz) const
{
    float lowest = 1.0e9f;
    for (const auto &way : kFacing)
        if (insideColumn(bx + way[0], bz + way[1]))
            lowest = fminf(lowest, at(bx + way[0], bz + way[1]).height);
    return (at(bx, bz).height - lowest) / kBlock;
}

void fillGround(Grid &g, const Plot &plot, WorldEra era)
{
    const bool wild = era == WorldEra::Ruined;
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            Column c = plot.at(bx, bz);
            if (wild && c.kind == Ground::Wheat)
                c.kind = Ground::Meadow;
            const int top = plot.top(bx, bz);
            const float steep = plot.steep(bx, bz);
            for (int j = g.y0; j <= (std::min)(top, g.y1); ++j)
                g.put(bx, j, bz, groundBlock(c, bx, j, bz, top - j, steep));
            g.biome[g.column(bx, bz)] = static_cast<unsigned char>(biomeOf(c));
            if (c.kind == Ground::Paddy && steep < 0.5f && top + 1 <= g.y1)
            {
                // water between banks of grass, the outer one along the step
                bool rim = (bx % 13 + 13) % 13 == 0 || (bz % 17 + 17) % 17 == 0;
                for (int dx = -1; dx <= 1; ++dx)
                    for (int dz = -1; dz <= 1; ++dz)
                        if (plot.insideColumn(bx + dx, bz + dz))
                        {
                            const Column &by = plot.at(bx + dx, bz + dz);
                            rim = rim || plot.top(bx + dx, bz + dz) != top ||
                                  by.kind != Ground::Paddy;
                        }
                g.put(bx, top, bz, rim ? GRASS : WATER);
                if (!rim && hash(bx, bz, 1121u) % 3u != 0u)
                    g.plant[g.index(bx, top + 1, bz)] = SUGAR_CANE;
            }
            if (c.kind == Ground::Wheat && top + 1 <= g.y1)
            {
                if (bx % 9 == 0)
                    g.put(bx, top, bz, bz % 23 == 0 ? PLANKS : WATER);
                else if (bz % 23 != 0)
                    g.plant[g.index(bx, top + 1, bz)] = Land::WHEAT;
            }
            if (c.water > Column::kNoWater)
            {
                const int surface = blockOf(c.water - 0.1f);
                for (int j = top + 1; j <= (std::min)(surface, g.y1); ++j)
                    g.put(bx, j, bz, WATER);
                // under a fall: the water coming down over the lip beside it
                int over = surface;
                for (const auto &way : kFacing)
                    if (plot.insideColumn(bx + way[0], bz + way[1]))
                    {
                        const Column &by = plot.at(bx + way[0], bz + way[1]);
                        if (by.water > Column::kNoWater)
                            over = (std::max)(over, blockOf(by.water - 0.1f));
                    }
                for (int j = surface + 1; j <= (std::min)(over, g.y1); ++j)
                    if (j >= g.y0)
                    {
                        g.put(bx, j, bz, WATER);
                        g.level[g.index(bx, j, bz)] = WaterFlow::FALLING;
                    }
            }
            if (c.kind == Ground::Reef && c.height < -9.0f && top >= g.y0)
            {
                const unsigned int h = hash(bx, bz, 1123u);
                const int kinds[5] = {CLAY_RED, CLAY_ORANGE, MUSHROOM_CAP, CLAY_YELLOW, CLAY_WHITE};
                const int kind = kinds[static_cast<int>(
                    valueNoise(centerOf(bx) * 0.06f, centerOf(bz) * 0.06f, 1125u) * 4.99f)];
                if (h % 14u == 0u)
                    for (int k = 1; k <= 1 + static_cast<int>((h >> 5) % 3u) && top + k <= g.y1;
                         ++k)
                        g.put(bx, top + k, bz, kind);
                else if (h % 7u == 1u)
                    for (int k = 1; k <= 2 + static_cast<int>((h >> 5) % 6u) && top + k <= g.y1;
                         ++k)
                        g.plant[g.index(bx, top + k, bz)] = SUGAR_CANE;
            }
        }
}

//************************************************************************
//
// * The old railway's bridges and tunnels
//========================================================================
namespace
{
struct OnRails
{
    float side = 1.0e9f, along = 0.0f, y = 0.0f;
    int carrier = 0, sample = -1;
};

OnRails railsBy(const std::vector<int> &rails, float x, float z)
{
    OnRails out;
    const std::vector<RealmRails::Sample> &all = RealmRails::samples();
    float best = 1.0e9f;
    for (int i : rails)
    {
        const RealmRails::Sample &s = all[static_cast<size_t>(i)];
        const float dx = x - s.x, dz = z - s.z, d = dx * dx + dz * dz;
        if (d < best)
        {
            best = d;
            out.side = dx * -s.wayZ + dz * s.wayX;
            out.along = s.along + dx * s.wayX + dz * s.wayZ;
            out.y = s.y;
            out.carrier = s.carrier;
            out.sample = i;
        }
    }
    if (best < 1.0e8f)
        out.side = copysignf(sqrtf(best), out.side);
    return out;
}

struct OnRailsTable
{
    const Plot *plot = nullptr;
    const OnRails *cells = nullptr;

    explicit OnRailsTable(const Plot &p) : plot(&p)
    {
        if (p.rails.empty())
            return;
        thread_local std::vector<OnRails> scratch;
        thread_local std::vector<int> rowRails;
        scratch.resize(p.columns());
        const std::vector<RealmRails::Sample> &allRails = RealmRails::samples();
        rowRails.reserve(p.rails.size());
        for (int bx = p.x0; bx < p.x1; ++bx)
        {
            const float cx = centerOf(bx);
            rowRails.clear();
            for (int idx : p.rails)
                if (fabsf(allRails[static_cast<size_t>(idx)].x - cx) <= RealmRails::kNear)
                    rowRails.push_back(idx);
            for (int bz = p.z0; bz < p.z1; ++bz)
                scratch[p.column(bx, bz)] =
                    rowRails.empty() ? OnRails{} : railsBy(rowRails, cx, centerOf(bz));
        }
        cells = scratch.data();
    }

    OnRails at(int bx, int bz) const
    {
        return cells ? cells[plot->column(bx, bz)] : OnRails{};
    }
};

int deckLayer(float y)
{
    return static_cast<int>(floorf((y - kCarveBelow) / kBlock - 0.5f));
}

// Stone piers and round arches.
int stoneBridge(const OnRails &on, float side, int j, int deck, int bx, int bz, bool old)
{
    const float y = centerOf(j), top = centerOf(deck);
    if (side > 5.9f)
        return AIR;
    const unsigned int h = hash(bx * 7 + j, bz, 1131u) % 11u;
    const int stone = old ? (h < 2u ? STONE_BRICKS : (h < 7u ? MOSSY_BRICKS : MOSSY))
                          : (h < 9u ? STONE_BRICKS : (h < 10u ? MOSSY_BRICKS : COBBLE));
    if (j == deck)
        return side < 3.6f ? GRAVEL : stone;
    if (j == deck - 1)
        return stone;
    constexpr float kSpan = 52.0f, kHalfPier = 5.6f, kOpen = kSpan * 0.5f - kHalfPier;
    const float p = fabsf(on.along - kSpan * floorf(on.along / kSpan) - kSpan * 0.5f);
    const float wide = 4.7f + fmaxf(0.0f, top - y - 40.0f) * 0.02f;
    if (side > wide)
        return AIR;
    if (p > kOpen - fmaxf(0.0f, top - y - 60.0f) * 0.02f)
        return stone;
    const float under = top - 5.5f - (kOpen - sqrtf(fmaxf(0.0f, kOpen * kOpen - p * p)));
    if (y > under)
        return stone;
    // tall ones are tied across, an arch on an arch
    const float down = top - y;
    if (down > 62.0f)
    {
        const float tier = fmodf(down - 62.0f, 62.0f);
        const float hang = (kOpen - sqrtf(fmaxf(0.0f, kOpen * kOpen - p * p))) * 0.8f;
        if (tier < 3.0f + hang)
            return stone;
    }
    return AIR;
}

// Posts of dark timber in rows, tied by beams.
int timberBridge(const OnRails &on, float side, int j, int deck)
{
    const float y = centerOf(j), down = centerOf(deck) - y;
    if (side > 6.0f + down * 0.055f)
        return AIR;
    if (j == deck)
        return side < 5.9f ? SPRUCE_PLANKS : AIR;
    constexpr float kRow = 17.5f;
    const float p = on.along - kRow * floorf(on.along / kRow);
    const bool row = p < 2.6f;
    if (j == deck - 1)
        return row || (side > 2.6f && side < 5.2f) ? DARK_OAK_LOG : AIR;
    const float lean = 4.0f + down * 0.05f;
    if (row && fabsf(side - lean) < 1.3f)
        return DARK_OAK_LOG;
    const float beam = fmodf(down, 22.5f);
    if (beam < 2.5f && (row ? side < lean : fabsf(side - lean) < 1.3f))
        return row ? SPRUCE_PLANKS : SPRUCE_LOG;
    // braces from beam to beam along the rows
    if (row && down > 5.0f && fabsf(side - lean * fabsf(1.0f - beam / 11.25f)) < 0.9f)
        return SPRUCE_LOG;
    return AIR;
}

// At either lip keep a short, ragged footing. The old landing points in
// the strait and harbour still stand as isolated piers for new track.
void remnant(Grid &g, const OnRails &on, int gap, int bx, int bz, int deck, int top)
{
    if (gap >= RealmRails::CROSSINGS || fabsf(on.side) > 5.9f)
        return;
    const auto &span = RealmRails::crossings()[static_cast<size_t>(gap)];
    const float edge = fminf(on.along - span.begins, span.ends - on.along);
    const bool lip = edge <= 4.0f + static_cast<float>(hash(bx, bz, 951u) % 4);
    if (!lip)
    {
        const auto &line = RealmRails::lines()[static_cast<size_t>(span.line)];
        bool pier = false;
        for (int i : span.piers)
        {
            const auto p = RealmRails::at(line, i);
            if (std::hypot(centerOf(bx) - p.x, centerOf(bz) - p.z) < 5.5f)
                pier = true;
        }
        if (!pier)
            return;
    }
    for (int j = (std::max)(g.y0, top + 1); j <= deck && j <= g.y1; ++j)
    {
        if (j < deck - 1 && fabsf(on.side) > 4.4f)
            continue;
        const bool wood = on.carrier == RealmRails::TIMBER;
        const int stone = hash(bx + j, bz, 841u) % 3 == 0 ? COBBLE : MOSSY_BRICKS;
        g.put(bx, j, bz, wood ? (j == deck ? SPRUCE_PLANKS : DARK_OAK_LOG) : stone);
        g.plant[g.index(bx, j, bz)] = NO_PLANT;
    }
}

// Centuries on a bridge or a bank: grass in the ballast, holes in the parapet,
// vines over its side. (After the train's room is cleared: they are in no
// one's way.)
void overgrow(Grid &g, const OnRails &on, float side, int bx, int bz, int deck, int ground)
{
    const unsigned int h = hash(bx, bz, 1191u);
    if (side > 2.4f && side < 6.2f && g.inside(bx, deck + 1, bz) &&
        g.get(bx, deck + 1, bz) == AIR && !isFixture(g.plant[g.index(bx, deck + 1, bz)]))
    {
        const int under = g.get(bx, deck, bz);
        const float patch = valueNoise(on.along * 0.07f, on.side * 0.2f, 1193u);
        if (under != AIR && under != WATER && under != SPRUCE_PLANKS && patch > 0.3f)
        {
            g.put(bx, deck, bz, h % 5u == 0u ? MOSSY : GRASS);
            if (h % 5u > 1u)
                g.plant[g.index(bx, deck + 1, bz)] = static_cast<unsigned char>(
                    h % 7u == 0u ? OXEYE : (h % 3u != 0u ? TALL_GRASS : FERN));
        }
        else if (under == SPRUCE_PLANKS && side > 3.6f && h % 5u == 0u)
            g.put(bx, deck, bz, AIR); // (a board has fallen)
    }
    // hanging from the edge, beside what carries it
    if (deck - ground > 3 && side > 5.9f && side < 8.6f && g.inside(bx, deck, bz) &&
        g.get(bx, deck, bz) == AIR &&
        valueNoise(on.along * 0.11f, 7.0f * copysignf(1.0f, on.side), 1195u) > 0.42f)
        for (int j = deck; j > deck - 3 - static_cast<int>(h % 7u) && j > ground; --j)
            if (g.inside(bx, j, bz) && g.get(bx, j, bz) == AIR)
                g.plant[g.index(bx, j, bz)] = VINES;
}

void oldRailway(Grid &g, const Plot &plot, const OnRailsTable &onRails, uint32_t mask, bool old)
{
    if (plot.rails.empty())
        return;
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const OnRails on = onRails.at(bx, bz);
            const float side = fabsf(on.side);
            if (side > 22.0f)
                continue;
            const int deck = deckLayer(on.y), top = plot.top(bx, bz);
            if (mask && side <= 10.0f)
            {
                const int gap =
                    RealmRails::gapAt(RealmRails::samples()[static_cast<size_t>(on.sample)]);
                if (mask & Land3D::gapBit(gap))
                {
                    remnant(g, on, gap, bx, bz, deck, top);
                    continue;
                }
            }
            const bool land = plot.at(bx, bz).region != 255;
            if (on.carrier == RealmRails::GLASS && !(land && on.y > 6.0f))
            {
                // a tube of glass between ribs of iron
                const float ring = on.along - 20.0f * floorf(on.along / 20.0f);
                // (wide enough that no corner of its blocks is in the grand train's room)
                for (int j = deck - 3; j <= deck + 7; ++j)
                {
                    const float r = std::hypot(side, centerOf(j) - on.y - RealmRails::kTubeOver);
                    if (r > RealmRails::kTubeOuter || !g.inside(bx, j, bz))
                        continue;
                    int b = AIR;
                    if (j <= deck)
                        b = j == deck ? (side < 3.6f ? GRAVEL : STONE_BRICKS) : STONE_BRICKS;
                    else if (r > RealmRails::kTubeInner)
                        b = ring < 2.6f ? IRON_BLOCK : (g.get(bx, j, bz) == AIR ? WINDOW : STONE);
                    g.put(bx, j, bz, b);
                    g.plant[g.index(bx, j, bz)] = NO_PLANT;
                }
                if (ring >= 2.6f && ring < 5.2f && side > 4.8f && side < 7.0f)
                    putLamp(g, bx, deck + 1, bz);
                continue;
            }
            // what carries it
            const int ground = (std::max)(top, plot.at(bx, bz).water > Column::kNoWater
                                                   ? blockOf(plot.at(bx, bz).water - 0.1f)
                                                   : top);
            const bool wet = ground != top;
            if (side < 8.0f && deck - ground > 2)
            {
                for (int j = (std::max)(g.y0, top + 1); j <= deck; ++j)
                {
                    const int b = on.carrier == RealmRails::TIMBER
                                      ? timberBridge(on, side, j, deck)
                                      : stoneBridge(on, side, j, deck, bx, bz, old);
                    if (b != AIR && g.inside(bx, j, bz))
                    {
                        g.put(bx, j, bz, b);
                        g.plant[g.index(bx, j, bz)] = NO_PLANT;
                    }
                }
            }
            else if (side < 5.4f && !wet)
                for (int j = (std::max)(g.y0, top - 1); j <= deck; ++j)
                    g.put(bx, j, bz, j == deck || j == top ? GRAVEL : COBBLE);
            if (side > 22.0f || deck > g.y1)
                continue;
            // the train's room
            const bool within = side <= kCarveRadius;
            const float roof = kCarveAbove - 0.09f * side * side;
            if (within)
                for (int j = deck + 1; j <= g.y1 && centerOf(j) < on.y + roof; ++j)
                    if (g.inside(bx, j, bz))
                    {
                        g.put(bx, j, bz, AIR);
                        g.plant[g.index(bx, j, bz)] = NO_PLANT;
                        g.carved[g.index(bx, j, bz)] = 1;
                    }
            // a rail along the bridge, and a lantern here and there
            const float lamps = on.along - 104.0f * floorf(on.along / 104.0f);
            if (old)
                overgrow(g, on, side, bx, bz, deck, ground);
            const bool holds = !old || hash(bx, bz, 1197u) % 3u == 0u;
            if (holds && deck - ground > 2 && side > 4.6f && side < 6.0f &&
                g.get(bx, deck, bz) != AIR && g.get(bx, deck + 1, bz) == AIR)
            {
                putFence(g, bx, deck + 1, bz);
                if (lamps < 2.5f && on.side > 0.0f && !old)
                {
                    putFence(g, bx, deck + 2, bz);
                    putLamp(g, bx, deck + 3, bz);
                }
            }
            // under a mountain: lanterns under the roof, and stone where the
            // rock would hang open
            if (within && side < 1.3f && top > deck + 5 &&
                fmodf(on.along, old ? 90.0f : 30.0f) < 2.5f)
            {
                int j = deck + 1;
                while (j < g.y1 && g.get(bx, j, bz) == AIR)
                    ++j;
                if (j < top && centerOf(j - 1) > on.y + 6.0f)
                    putLamp(g, bx, j - 1, bz);
            }
        }
    // Where two lines part or cross, neither stands in the other's room; and
    // the last corner of a block is out of it everywhere.
    const float kWide = kCarveRadius + 0.5f, kHigh = kCarveAbove + 0.9f;
    const std::vector<RealmRails::Sample> &all = RealmRails::samples();
    for (int i : plot.rails)
    {
        const RealmRails::Sample &at = all[static_cast<size_t>(i)];
        if (mask && (mask & Land3D::gapBit(RealmRails::gapAt(at))))
            continue;
        for (int bx = blockOf(at.x - kWide); bx <= blockOf(at.x + kWide); ++bx)
            for (int bz = blockOf(at.z - kWide); bz <= blockOf(at.z + kWide); ++bz)
            {
                const float off = std::hypot(centerOf(bx) - at.x, centerOf(bz) - at.z);
                if (!g.insideColumn(bx, bz) || off > kWide)
                    continue;
                // (and no block whose underside the train's roof would meet, on
                // a slope a little higher)
                const float dx = (std::max)(0.0f, fabsf(centerOf(bx) - at.x) - 0.5f * kBlock);
                const float dz = (std::max)(0.0f, fabsf(centerOf(bz) - at.z) - 0.5f * kBlock);
                const bool over = std::hypot(dx, dz) < kTrainReach;
                const float roof =
                    (std::max)(at.y + kHigh - 0.08f * off * off,
                               over ? at.y + kTrainAbove + 0.6f + 0.5f * kBlock : at.y);
                for (int j = blockOf(at.y + 1.0f); centerOf(j) < roof; ++j)
                    if (centerOf(j) > at.y + 1.0f && g.inside(bx, j, bz))
                    {
                        if (g.get(bx, j, bz) == WINDOW) // (its tube's glass)
                            continue;
                        g.carved[g.index(bx, j, bz)] = 1; // (no tree's branch either)
                        if (g.get(bx, j, bz) != AIR)
                            g.put(bx, j, bz, AIR);
                    }
            }
    }
}

//************************************************************************
//
// * Woods
//========================================================================
struct Seed
{
    int bx, bz;
    unsigned int h;
};

// Is this column where a tree of a wood stands, `rare` columns to one?
bool trunkAt(int bx, int bz, unsigned int rare, unsigned int &h)
{
    h = hash(bx, bz, 1181u);
    if (h % rare != 0u)
        return false;
    // (of two too near each other only one grows, whichever is asked first)
    for (int dx = -2; dx <= 2; ++dx)
        for (int dz = -2; dz <= 2; ++dz)
            if ((dx || dz) && hash(bx + dx, bz + dz, 1181u) % rare == 0u &&
                (hash(bx + dx, bz + dz, 1181u) > h ||
                 (hash(bx + dx, bz + dz, 1181u) == h && (dx > 0 || (dx == 0 && dz > 0)))))
                return false;
    return true;
}

void putTree(Grid &g, const std::vector<Placed> &tree)
{
    for (const Placed &p : tree)
        if (g.inside(p.bx, p.j, p.bz) && g.block[g.index(p.bx, p.j, p.bz)] == AIR &&
            !isFixture(g.plant[g.index(p.bx, p.j, p.bz)]) && !g.carved[g.index(p.bx, p.j, p.bz)])
        {
            g.block[g.index(p.bx, p.j, p.bz)] = static_cast<unsigned char>(p.block);
            g.plant[g.index(p.bx, p.j, p.bz)] = NO_PLANT;
        }
}

// In the Ruined world (`mask`: what of the rails is gone) a wood has closed in
// on the old railway: it stands thick as far as kThicket from it, up to the
// train's room, and where the rails are gone on the bed itself.
constexpr float kThicket = 36.0f;

template <class InTheWay>
void plantWoods(Grid &g, const Plot &plot, const OnRailsTable &onRails, const InTheWay &inTheWay,
                WorldEra era, uint32_t mask)
{
    const bool wild = era == WorldEra::Ruined;
    // the sites whose trees stay away
    std::vector<int> sites;
    for (int i = 0; i < SITES; ++i)
    {
        const Site &s = site(i);
        if (wild && i == WHEAT_FIELDS)
            continue;
        if (s.keep > 0.0f && s.x + s.keep > static_cast<float>(plot.x0) * kBlock &&
            s.x - s.keep < static_cast<float>(plot.x1) * kBlock &&
            s.z + s.keep > static_cast<float>(plot.z0) * kBlock &&
            s.z - s.keep < static_cast<float>(plot.z1) * kBlock)
            sites.push_back(i);
    }
    const auto open = [&](float x, float z) {
        for (int i : sites)
            if (std::hypot(x - site(i).x, z - site(i).z) < site(i).keep)
                return false;
        return true;
    };
    std::vector<Placed> tree;
    for (int bx = plot.x0 + 1; bx < plot.x1 - 1; ++bx)
        for (int bz = plot.z0 + 1; bz < plot.z1 - 1; ++bz)
        {
            const Column &c = plot.at(bx, bz);
            if (c.region == 255 || c.water > Column::kNoWater)
                continue;
            const float x = centerOf(bx), z = centerOf(bz);
            const int top = plot.top(bx, bz);
            unsigned int h = hash(bx, bz, 1181u);
            if (c.kind == Ground::Bamboo)
            {
                // thickets of canes with clearings between them
                const float thicket = valueNoise(x * 0.028f, z * 0.028f, 743u);
                if (thicket > 0.42f && h % 5u < 2u && plot.steep(bx, bz) < 2.0f && open(x, z) &&
                    fabsf(onRails.at(bx, bz).side) > 9.0f && !inTheWay(x, centerOf(top), z))
                {
                    const int tall = 7 + static_cast<int>((h >> 8) % 8u);
                    if (g.insideColumn(bx, bz) && g.get(bx, top, bz) == GRASS &&
                        g.get(bx, top + 1, bz) == AIR)
                        for (int k = 1; k <= tall && top + k <= g.y1; ++k)
                            if (g.get(bx, top + k, bz) == AIR && top + k >= g.y0)
                                g.plant[g.index(bx, top + k, bz)] = k == tall ? BAMBOO_TOP : BAMBOO;
                    tree.clear();
                    for (const auto &way : kFacing)
                        if ((h >> (way[0] + 2 * way[1] + 12)) % 3u != 0u)
                            tree.push_back({bx + way[0], top + tall, bz + way[1], LEAVES_BAMBOO});
                    tree.push_back({bx, top + tall + 1, bz, LEAVES_BAMBOO});
                    putTree(g, tree);
                }
                else if (thicket > 0.36f || h % 60u != 0u)
                    continue;
            }
            unsigned int rare = 0;
            const float wood = valueNoise(x * 0.016f, z * 0.016f, 1183u);
            switch (c.kind)
            {
            case Ground::Wood:
                rare = 21u;
                break;
            case Ground::Meadow:
            case Ground::Terrace:
                rare = 260u;
                break;
            case Ground::Bamboo:
                rare = 60u;
                break;
            case Ground::Cherry:
                rare = 38u;
                break;
            case Ground::Flowers:
                rare = 420u;
                break;
            case Ground::Highland:
                rare = c.height > 215.0f ? 0u : (wood > 0.38f ? 21u : 130u);
                break;
            case Ground::Mesa:
                rare = wood > 0.66f ? 60u : 420u;
                break;
            case Ground::Ash:
                rare = c.height < 170.0f ? 60u : 0u;
                break;
            default:
                break;
            }
            float keeps = c.kind == Ground::Cherry ? 13.0f : 16.0f;
            if (wild && c.kind == Ground::Wheat)
                rare = 70u;
            const OnRails by = onRails.at(bx, bz);
            if (wild && rare != 0u && fabsf(by.side) < kThicket)
            {
                rare =
                    (std::min)(rare, c.kind == Ground::Mesa || c.kind == Ground::Ash ? 90u : 21u);
                keeps = 9.5f;
                if (mask & Land3D::gapBit(RealmRails::gapAt(
                               RealmRails::samples()[static_cast<size_t>(by.sample)])))
                    keeps = 0.0f;
            }
            if (rare == 0u || !trunkAt(bx, bz, rare, h) || plot.steep(bx, bz) > 2.2f || !open(x, z))
                continue;
            if (fabsf(by.side) < keeps || inTheWay(x, centerOf(top), z))
                continue;
            if (c.bank < 9.0f) // (the water stays in sight)
                continue;
            const unsigned int kind = (h >> 7) % 12u;
            const int tall = static_cast<int>((h >> 12) % 4u);
            tree.clear();
            if (c.kind == Ground::Highland)
            {
                if (kind == 0u && wood > 0.55f)
                    megaSpruce(tree, bx, top + 1, bz, 18 + tall * 2);
                else
                    spruce(tree, bx, top + 1, bz, 6 + tall, 1);
            }
            else if (c.kind == Ground::Cherry)
                cherryTree(tree, bx, top + 1, bz, h >> 4);
            else if (c.kind == Ground::Mesa)
            {
                if (kind < 8u)
                    for (int k = 1; k <= 2 + tall; ++k)
                        tree.push_back({bx, top + k, bz, CACTUS});
                else
                    roundTree(tree, bx, top + 1, bz, OAK_LOG, LEAVES_AUTUMN, 4 + tall % 2, false);
            }
            else if (c.kind == Ground::Ash)
            {
                for (int k = 1; k <= 5 + tall; ++k)
                    tree.push_back({bx, top + k, bz, DARK_OAK_LOG});
                for (int k = 0; k < 3; ++k)
                {
                    const auto &way = kFacing[(h >> (8 + 2 * k)) % 4u];
                    tree.push_back({bx + way[0], top + 4 + tall - k, bz + way[1], DARK_OAK_LOG});
                }
            }
            else if (c.region == TEA && kind < 4u)
                cherryTree(tree, bx, top + 1, bz, h >> 4);
            else if (kind < 3u && (wood > 0.5f || c.kind != Ground::Wood))
                bigOak(tree, bx, top + 1, bz, h >> 4);
            else if (kind < 5u)
                roundTree(tree, bx, top + 1, bz, BIRCH_LOG, LEAVES_BIRCH, 5 + tall % 3, false);
            else
                roundTree(tree, bx, top + 1, bz, OAK_LOG, kind == 11u ? LEAVES_AUTUMN : LEAVES_OAK,
                          5 + tall % 3, kind > 8u);
            putTree(g, tree);
        }
    // rows of tea, and stones here and there
    for (int bx = g.x0; bx < g.x1; ++bx)
        for (int bz = g.z0; bz < g.z1; ++bz)
        {
            const Column &c = plot.at(bx, bz);
            const int top = plot.top(bx, bz);
            if (c.region == 255 || top + 1 > g.y1 || top < g.y0 || g.get(bx, top + 1, bz) != AIR ||
                g.carved[g.index(bx, top + 1, bz)] || g.plant[g.index(bx, top + 1, bz)] != NO_PLANT)
                continue;
            const unsigned int h = hash(bx, bz, 1187u);
            if (c.kind == Ground::Terrace && g.get(bx, top, bz) == GRASS)
            {
                if ((bz % 3 + 3) % 3 == 0 && h % 9u != 0u && open(centerOf(bx), centerOf(bz)) &&
                    fabsf(onRails.at(bx, bz).side) > 8.0f)
                    g.put(bx, top + 1, bz, LEAVES_OAK);
            }
            else if (h % 900u == 0u && (c.kind == Ground::Meadow || c.kind == Ground::Highland ||
                                        c.kind == Ground::Pebbles))
                g.put(bx, top + 1, bz, h % 5u < 3u ? MOSSY : COBBLE);
        }
}

// Flowers and grass on the open ground of the middle of a lit grid.
void growFlowers(Grid &g, const std::vector<Ground> &kinds, int lo[2])
{
    for (int bx = g.x0 + 1; bx < g.x1 - 1; ++bx)
        for (int bz = g.z0 + 1; bz < g.z1 - 1; ++bz)
            for (int j = g.y1 - 1; j >= g.y0; --j)
            {
                const int ground = g.get(bx, j, bz);
                if (ground == AIR || isLeafBlock(ground))
                    continue;
                const size_t above = g.index(bx, j + 1, bz);
                if ((ground != GRASS && ground != RED_SAND && ground != SNOWY_DIRT &&
                     ground != PODZOL) ||
                    g.block[above] != AIR || g.plant[above] != NO_PLANT || g.carved[above] ||
                    g.sky[above] < 13)
                    break;
                const float cx = centerOf(bx), cz = centerOf(bz);
                const unsigned int h = hash(bx * 3 + j, bz, 89u);
                const Ground kind =
                    kinds[static_cast<size_t>(bx - lo[0]) * static_cast<size_t>(g.deep()) +
                          static_cast<size_t>(bz - lo[1])];
                constexpr int kAll[7] = {POPPY, DANDELION, CORNFLOWER,  TULIP,
                                         OXEYE, ALLIUM,    TULIP_ORANGE};
                int plant = NO_PLANT;
                if (ground == RED_SAND)
                    plant = h % 11u == 0u ? DEAD_BUSH : NO_PLANT;
                else if (ground == SNOWY_DIRT)
                    plant = h % 7u == 0u ? FERN : NO_PLANT;
                else if (ground == PODZOL)
                    plant = h % 4u == 0u ? FERN : NO_PLANT;
                else if (kind == Ground::Cherry)
                    plant = h % 5u < 3u ? PETALS : (h % 5u == 3u ? TALL_GRASS : NO_PLANT);
                else if (kind == Ground::Flowers)
                {
                    const int one =
                        kAll[static_cast<int>(valueNoise(cx * 0.045f, cz * 0.045f, 103u) * 6.99f)];
                    plant = h % 5u < 3u ? one : (h % 5u == 3u ? kAll[(h >> 8) % 7u] : TALL_GRASS);
                }
                else
                {
                    const int one =
                        kAll[static_cast<int>(valueNoise(cx * 0.02f, cz * 0.02f, 101u) * 6.99f)];
                    if (valueNoise(cx * 0.05f, cz * 0.05f, 97u) > 0.66f && h % 3u == 0u)
                        plant = one;
                    else if (h % 37u == 0u)
                        plant = kAll[(h >> 8) % 7u];
                    else if (h % 4u == 1u)
                        plant = kind == Ground::Highland && h % 8u == 1u ? FERN : TALL_GRASS;
                }
                g.plant[above] = static_cast<unsigned char>(plant);
                break;
            }
}
} // namespace

//************************************************************************
//
// * Chunks
//========================================================================
uint32_t Land3D::bridgeMask(int cx, int cz, bool light)
{
    const Coverage &at = coverageOf(number(cx, cz));
    return light ? at.light : at.blocks;
}

const Land3D::Coverage &Land3D::coverageOf(int which)
{
    static const auto coverage = [] {
        std::vector<Coverage> out(kChunksAcross * kChunksAcross);
        for (const auto &s : RealmRails::samples())
        {
            const uint32_t bit = gapBit(RealmRails::gapAt(s));
            if (!bit)
                continue;
            // Glass tube, lamps, and the clearance at a junction.
            const float reach = 10.0f, halo = reach + kLight * kBlock;
            for (int x = chunkOf(s.x - halo); x <= chunkOf(s.x + halo); ++x)
                for (int z = chunkOf(s.z - halo); z <= chunkOf(s.z + halo); ++z)
                    if (onMap(x, z))
                    {
                        auto &at = out[static_cast<size_t>(number(x, z))];
                        at.light |= bit;
                        if (x >= chunkOf(s.x - reach) && x <= chunkOf(s.x + reach) &&
                            z >= chunkOf(s.z - reach) && z <= chunkOf(s.z + reach))
                            at.blocks |= bit;
                    }
        }
        // All else the years changed: beside the rails as far as a tree of the
        // thicket reaches, and where people built (and planted). A chunk has
        // one bit at most: at a crossing it is that one's.
        std::vector<char> aged(out.size(), 0);
        const auto age = [&aged](float x0, float z0, float x1, float z1) {
            for (int x = chunkOf(x0); x <= chunkOf(x1); ++x)
                for (int z = chunkOf(z0); z <= chunkOf(z1); ++z)
                    if (onMap(x, z))
                        aged[static_cast<size_t>(number(x, z))] = 1;
        };
        const float reach = kThicket + kCrown * kBlock + kBlock;
        for (const auto &s : RealmRails::samples())
            age(s.x - reach, s.z - reach, s.x + reach, s.z + reach);
        for (const Quarter &q : quarters())
            age(static_cast<float>(q.x0 - kCrown) * kBlock,
                static_cast<float>(q.z0 - kCrown) * kBlock,
                static_cast<float>(q.x1 + kCrown) * kBlock,
                static_cast<float>(q.z1 + kCrown) * kBlock);
        for (size_t i = 0; i < out.size(); ++i)
            if (aged[i] && !out[i].blocks)
                out[i].blocks = kOvergrown;
        // (and what light and corners take from it)
        for (int x = kFirstChunk; x < kFirstChunk + kChunksAcross; ++x)
            for (int z = kFirstChunk; z < kFirstChunk + kChunksAcross; ++z)
                for (int dx = -1; dx <= 1; ++dx)
                    for (int dz = -1; dz <= 1; ++dz)
                        if (onMap(x + dx, z + dz))
                            out[static_cast<size_t>(number(x, z))].mesh |=
                                out[static_cast<size_t>(number(x + dx, z + dz))].blocks;
        return out;
    }();
    return coverage[static_cast<size_t>(which)];
}

void Land3D::setBridgeBreaks(uint32_t mask, std::vector<int> &changed)
{
    changed.clear();
    std::lock_guard<std::mutex> hold(m_lock);
    const uint32_t delta = m_broken ^ (mask & kWeathered);
    if (!delta)
        return;
    m_broken = mask & kWeathered;
    for (int x = kFirstChunk; x < kFirstChunk + kChunksAcross; ++x)
        for (int z = kFirstChunk; z < kFirstChunk + kChunksAcross; ++z)
            if (coverageOf(number(x, z)).mesh & delta)
            {
                changed.push_back(number(x, z));
                if (bridgeMask(x, z) & delta)
                    m_kept.erase(number(x, z));
            }
}

void Land3D::setWorldEra(WorldEra era, std::vector<int> &changed)
{
    const uint32_t broken = m_broken;
    setBridgeBreaks(era == WorldEra::Past ? 0 : (broken ? broken | kOvergrown : kWeathered),
                    changed);
}

const std::vector<std::shared_ptr<const Stamp>> &Land3D::stampsAt(int bx, int bz) const
{
    const int cx = chunkOf(centerOf(bx)), cz = chunkOf(centerOf(bz));
    return m_built.of(onMap(cx, cz) ? eraOf(cx, cz, m_broken) : worldEra());
}

bool Land3D::prepare(const std::atomic<bool> &cancel)
{
    if (m_built.past.empty())
    {
        m_built = buildSites(cancel);
        if (cancel)
        {
            m_built = Built();
            return false;
        }
        // (the mills stand in both ages, and their sails)
        for (int site : {MILL_HILL, WHEAT_FIELDS})
        {
            const Stamp &stamp = *m_built.past[static_cast<size_t>(site)];
            const auto log = [&](int x, int y, int z) {
                if (!stamp.over(x, z))
                    return false;
                const size_t c = stamp.column(x, z);
                for (auto i = stamp.first[c]; i < stamp.first[c + 1]; ++i)
                    if (stamp.cells[i].j == y)
                        return stamp.cells[i].block == DARK_OAK_LOG;
                return false;
            };
            // A shaft from the north and four diagonal oak arms.
            for (int x = stamp.x0; x < stamp.x0 + stamp.wide; ++x)
                for (int z = stamp.z0; z < stamp.z0 + stamp.deep; ++z)
                {
                    const size_t c = stamp.column(x, z);
                    for (auto i = stamp.first[c]; i < stamp.first[c + 1]; ++i)
                    {
                        const int y = stamp.cells[i].j;
                        if (stamp.cells[i].block == DARK_OAK_LOG && log(x, y, z - 1) &&
                            log(x - 2, y - 2, z) && log(x + 2, y - 2, z) && log(x - 2, y + 2, z) &&
                            log(x + 2, y + 2, z))
                            m_mills.push_back({x, y, z});
                    }
                }
        }
    }
    return !cancel;
}

void Land3D::tagSails(BlockMesh::PackedChunk &chunk) const
{
    for (size_t i = 0; i < m_mills.size() && i < 4; ++i)
    {
        const auto &hub = m_mills[i];
        if (centerOf(hub.z) < chunk.lo[2] || centerOf(hub.z) > chunk.hi[2] ||
            centerOf(hub.x + 9) < chunk.lo[0] || centerOf(hub.x - 9) > chunk.hi[0])
            continue;
        for (size_t f = 0; f + 3 < chunk.solid.memory.size(); f += 4)
        {
            auto *v = chunk.solid.memory.data() + f;
            const auto block = [&](int axis) {
                return blockOf((v[0].pos[axis] + v[2].pos[axis]) * 0.5f -
                               static_cast<float>(v->normal[axis]) * (kBlock * 0.5f / 127.0f));
            };
            if (block(2) != hub.z)
                continue;
            const int dx = std::abs(block(0) - hub.x), dy = std::abs(block(1) - hub.y);
            if (dx >= 1 && dx <= 9 && (dy == dx || (dx > 2 && dy == dx - 1)))
                for (int k = 0; k < 4; ++k)
                    v[k].normal[3] = static_cast<signed char>(8 + i);
        }
    }
}

std::shared_ptr<const Chunk> Land3D::held(int cx, int cz) const
{
    std::lock_guard<std::mutex> hold(m_lock);
    const auto it = m_kept.find(number(cx, cz));
    if (it == m_kept.end())
        return nullptr;
    it->second.used = ++m_clock;
    return it->second.chunk;
}

std::shared_ptr<const Chunk> Land3D::chunk(int cx, int cz) const
{
    if (std::shared_ptr<const Chunk> there = held(cx, cz))
        return there;
    const size_t stripe = static_cast<size_t>(number(cx, cz)) % m_buildLocks.size();
    std::lock_guard<std::mutex> builder(m_buildLocks[stripe]);
    if (std::shared_ptr<const Chunk> there = held(cx, cz))
        return there;
    int version;
    std::shared_ptr<const Chunk> made;
    for (;;)
    {
        {
            std::lock_guard<std::mutex> hold(m_lock);
            version = m_version;
        }
        const uint32_t mask = m_broken & bridgeMask(cx, cz);
        made = make(cx, cz, mask);
        std::lock_guard<std::mutex> hold(m_lock);
        if (version != m_version || mask != (m_broken & bridgeMask(cx, cz)))
            continue; // (rails were laid meanwhile, here perhaps)
        m_kept[number(cx, cz)] = {made, ++m_clock};
        if (m_kept.size() > static_cast<size_t>(kMostKept))
        {
            // the ones not asked for the longest
            std::vector<std::uint64_t> ages;
            for (const auto &each : m_kept)
                ages.push_back(each.second.used);
            const auto cutoff = ages.begin() + kMostKept / 5;
            std::nth_element(ages.begin(), cutoff, ages.end());
            const std::uint64_t oldest = *cutoff;
            for (auto it = m_kept.begin(); it != m_kept.end();)
                it = it->second.used < oldest ? m_kept.erase(it) : std::next(it);
        }
        return made;
    }
}

std::shared_ptr<const Chunk> Land3D::make(int cx, int cz, uint32_t mask) const
{
    const WorldEra era = eraOf(cx, cz, mask);
    Extent extent;
    extent.x0 = cx * kChunkBlocks;
    extent.x1 = extent.x0 + kChunkBlocks;
    extent.z0 = cz * kChunkBlocks;
    extent.z1 = extent.z0 + kChunkBlocks;
    const Plot plot(extent, kCrown + 1);
    int low = 1 << 20, high = -(1 << 20), beside = 1 << 20;
    bool trees = false;
    for (int bx = extent.x0 - 1; bx <= extent.x1; ++bx)
        for (int bz = extent.z0 - 1; bz <= extent.z1; ++bz)
        {
            low = (std::min)(low, plot.top(bx, bz));
            high = (std::max)(high, plot.top(bx, bz));
            if (bx < extent.x0 || bz < extent.z0 || bx == extent.x1 || bz == extent.z1)
                beside = (std::min)(beside, plot.top(bx, bz));
            trees = trees || plot.at(bx, bz).region != 255;
            if (plot.at(bx, bz).water > Column::kNoWater)
                high = (std::max)(high, blockOf(plot.at(bx, bz).water));
        }
    low -= 3;
    bool built = false; // (then the ground is not all there is to see beside it)
    high += trees ? kTallest : 9;
    // what the train goes through may be deeper, what it goes over higher
    const std::vector<RealmRails::Sample> &samples = RealmRails::samples();
    const float left = static_cast<float>(extent.x0) * kBlock - 24.0f,
                back = static_cast<float>(extent.z0) * kBlock - 24.0f;
    for (int i : plot.rails)
    {
        const RealmRails::Sample &s = samples[static_cast<size_t>(i)];
        if (s.x < left || s.z < back || s.x > left + kChunkSize + 48.0f ||
            s.z > back + kChunkSize + 48.0f)
            continue;
        built = true;
        low = (std::min)(low, deckLayer(s.y) - 4);
        high = (std::max)(high, deckLayer(s.y) + 8);
    }
    std::vector<const Stamp *> stamps, streets; // (these: no tree in them)
    for (const std::shared_ptr<const Stamp> &each : m_built.of(era))
        if (const Stamp &stamp = *each; stamp.open && stamp.wide > 0 && stamp.x0 < plot.x1 &&
                                        stamp.x0 + stamp.wide > plot.x0 && stamp.z0 < plot.z1 &&
                                        stamp.z0 + stamp.deep > plot.z0)
            streets.push_back(&stamp);
    for (const std::shared_ptr<const Stamp> &each : m_built.of(era))
        if (const Stamp &stamp = *each; stamp.wide > 0 && stamp.x0 < extent.x1 &&
                                        stamp.x0 + stamp.wide > extent.x0 && stamp.z0 < extent.z1 &&
                                        stamp.z0 + stamp.deep > extent.z0)
        {
            stamps.push_back(&stamp);
            built = true;
            low = (std::min)(low, stamp.low - 1);
            high = (std::max)(high, stamp.high + 1);
        }
    std::vector<std::shared_ptr<const Cut>> cuts;
    {
        std::lock_guard<std::mutex> hold(m_lock);
        for (const auto &each : m_cuts)
            if (each.second->lo[0] < static_cast<float>(extent.x1) * kBlock + 30.0f &&
                each.second->hi[0] > static_cast<float>(extent.x0) * kBlock - 30.0f &&
                each.second->lo[1] < static_cast<float>(extent.z1) * kBlock + 30.0f &&
                each.second->hi[1] > static_cast<float>(extent.z0) * kBlock - 30.0f)
                cuts.push_back(each.second);
    }
    // (only the parts of them near by)
    std::vector<float> room;
    for (const std::shared_ptr<const Cut> &cut : cuts)
        for (size_t i = 0; i + 2 < cut->path.size(); i += 3)
        {
            const float x = cut->path[i], y = cut->path[i + 1], z = cut->path[i + 2];
            if (x < left - 6.0f || z < back - 6.0f || x > left + kChunkSize + 54.0f ||
                z > back + kChunkSize + 54.0f)
                continue;
            room.insert(room.end(), {x, y, z});
            low = (std::min)(low, blockOf(y) - 3);
        }
    extent.y0 = low;
    extent.y1 = high;
    Grid g(extent);
    fillGround(g, plot, era);
    for (const Stamp *stamp : stamps)
        for (int bx = (std::max)(extent.x0, stamp->x0);
             bx < (std::min)(extent.x1, stamp->x0 + stamp->wide); ++bx)
            for (int bz = (std::max)(extent.z0, stamp->z0);
                 bz < (std::min)(extent.z1, stamp->z0 + stamp->deep); ++bz)
            {
                const size_t column = stamp->column(bx, bz);
                for (std::uint32_t k = stamp->first[column]; k < stamp->first[column + 1]; ++k)
                {
                    const Stamp::Cell &cell = stamp->cells[k];
                    if (!g.inside(bx, cell.j, bz))
                        continue;
                    const size_t at = g.index(bx, cell.j, bz);
                    g.block[at] = cell.block;
                    g.plant[at] = cell.plant;
                    g.level[at] = cell.level;
                }
            }
    const OnRailsTable onRails(plot);
    oldRailway(g, plot, onRails, mask, era == WorldEra::Ruined);
    // the room of the player's own rails, before anything grows
    for (size_t i = 0; i + 2 < room.size(); i += 3)
    {
        const float x = room[i], y = room[i + 1], z = room[i + 2];
        for (int bx = blockOf(x - kCarveRadius); bx <= blockOf(x + kCarveRadius); ++bx)
            for (int bz = blockOf(z - kCarveRadius); bz <= blockOf(z + kCarveRadius); ++bz)
            {
                if (!g.insideColumn(bx, bz))
                    continue;
                const float out = std::hypot(centerOf(bx) - x, centerOf(bz) - z);
                if (out > kCarveRadius)
                    continue;
                // rounded; and the grand train's own room, as for the old rails
                const float dx = (std::max)(0.0f, fabsf(centerOf(bx) - x) - 0.5f * kBlock),
                            dz = (std::max)(0.0f, fabsf(centerOf(bz) - z) - 0.5f * kBlock);
                const float roof =
                    (std::max)(kCarveAbove - 0.09f * out * out,
                               std::hypot(dx, dz) < kTrainReach ? kTrainAbove + 0.6f + 0.5f * kBlock
                                                                : 0.0f);
                for (int j = blockOf(y - kCarveBelow + kBlock * 0.5f); centerOf(j) < y + roof; ++j)
                    if (g.inside(bx, j, bz) && centerOf(j) > y - kCarveBelow &&
                        g.block[g.index(bx, j, bz)] != WATER)
                    {
                        g.put(bx, j, bz, AIR);
                        g.plant[g.index(bx, j, bz)] = NO_PLANT;
                        g.carved[g.index(bx, j, bz)] = 1;
                    }
            }
    }
    const auto inTheWay = [&](float x, float y, float z) {
        for (size_t i = 0; i + 2 < room.size(); i += 9)
        {
            const float dx = room[i] - x, dz = room[i + 2] - z;
            if (dx * dx + dz * dz < 13.0f * 13.0f && room[i + 1] < y + 46.0f &&
                room[i + 1] > y - 8.0f)
                return true;
        }
        const int bx = blockOf(x), bz = blockOf(z);
        for (const Stamp *street : streets)
            for (int k = 0; k < 9; ++k)
                if (const int ax = bx + 2 * (k / 3 - 1), az = bz + 2 * (k % 3 - 1);
                    street->over(ax, az) && street->first[street->column(ax, az)] !=
                                                street->first[street->column(ax, az) + 1])
                    return true;
        return false;
    };
    if (trees)
        plantWoods(g, plot, onRails, inTheWay, era, mask);

    // only the layers with anything in them are kept
    auto chunk = std::make_shared<Chunk>();
    chunk->cx = cx;
    chunk->cz = cz;
    int least = extent.y1, most = extent.y0;
    for (int bx = extent.x0; bx < extent.x1; ++bx)
        for (int bz = extent.z0; bz < extent.z1; ++bz)
        {
            int j = extent.y1;
            while (j > extent.y0 && g.block[g.index(bx, j, bz)] == AIR &&
                   g.plant[g.index(bx, j, bz)] == NO_PLANT)
                --j;
            most = (std::max)(most, j);
            // the lowest that anything open touches
            j = extent.y0;
            while (j < extent.y1 && g.opaque(bx, j, bz))
                ++j;
            least = (std::min)(least, j);
        }
    // (the side of a cliff at its edge goes down to the ground beside it)
    least = built || !room.empty() ? extent.y0 : (std::min)(least - 2, beside);
    chunk->low = (std::max)(extent.y0, least);
    chunk->tall = most - chunk->low + 1;
    const size_t cells = static_cast<size_t>(chunk->tall) * kChunkBlocks * kChunkBlocks;
    chunk->block.resize(cells);
    chunk->plant.resize(cells);
    chunk->level.resize(cells);
    chunk->kind.resize(static_cast<size_t>(kChunkBlocks) * kChunkBlocks);
    for (int x = 0; x < kChunkBlocks; ++x)
    {
        for (int z = 0; z < kChunkBlocks; ++z)
        {
            const Ground kind = plot.at(extent.x0 + x, extent.z0 + z).kind;
            chunk->kind[Chunk::column(x, z)] =
                era == WorldEra::Ruined && kind == Ground::Wheat ? Ground::Meadow : kind;
        }
        const size_t from = g.index(extent.x0 + x, chunk->low, extent.z0);
        const size_t count = static_cast<size_t>(chunk->tall) * kChunkBlocks;
        const size_t to = chunk->cell(x, chunk->low, 0);
        const auto copy = [&](const std::vector<unsigned char> &in,
                              std::vector<unsigned char> &out) {
            std::copy_n(in.begin() + static_cast<std::ptrdiff_t>(from), count,
                        out.begin() + static_cast<std::ptrdiff_t>(to));
        };
        copy(g.block, chunk->block);
        copy(g.plant, chunk->plant);
        copy(g.level, chunk->level);
    }
    return chunk;
}

BlockMesh::PackedChunk Land3D::mesh(int cx, int cz) const
{
    // its blocks and those round it that its light and its corners need
    std::shared_ptr<const Chunk> round[3][3];
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            if (onMap(cx + dx, cz + dz))
                round[dx + 1][dz + 1] = chunk(cx + dx, cz + dz);
    const Chunk &middle = *round[1][1];
    Extent extent;
    extent.x0 = cx * kChunkBlocks - kLight;
    extent.x1 = (cx + 1) * kChunkBlocks + kLight;
    extent.z0 = cz * kChunkBlocks - kLight;
    extent.z1 = (cz + 1) * kChunkBlocks + kLight;
    extent.y0 = middle.low;
    extent.y1 = middle.low + middle.tall + 1;
    Grid g(extent);
    std::vector<Ground> kinds(g.columns(), Ground::Seabed);
    int lo[2] = {extent.x0, extent.z0};
    const int xStarts[4] = {extent.x0, cx * kChunkBlocks, (cx + 1) * kChunkBlocks, extent.x1};
    const int zStarts[4] = {extent.z0, cz * kChunkBlocks, (cz + 1) * kChunkBlocks, extent.z1};
    for (int ax = 0; ax < 3; ++ax)
        for (int az = 0; az < 3; ++az)
        {
            const std::shared_ptr<const Chunk> &from = round[ax][az];
            if (!from)
                continue;
            const int bz0 = zStarts[az], zCount = zStarts[az + 1] - bz0;
            const int fromZ0 = bz0 - from->cz * kChunkBlocks;
            const size_t bytes = static_cast<size_t>(zCount);
            const int stoneEnd = (std::min)(extent.y1 + 1, from->low);
            const int copyStart = (std::max)(extent.y0, from->low);
            const int copyEnd = (std::min)(extent.y1 + 1, from->low + from->tall);
            for (int bx = xStarts[ax]; bx < xStarts[ax + 1]; ++bx)
            {
                const int x = bx - from->cx * kChunkBlocks;
                std::copy_n(&from->kind[Chunk::column(x, fromZ0)], bytes,
                            &kinds[static_cast<size_t>(bx - lo[0]) * static_cast<size_t>(g.deep()) +
                                   static_cast<size_t>(bz0 - lo[1])]);
                for (int j = extent.y0; j < stoneEnd; ++j)
                    std::memset(&g.block[g.index(bx, j, bz0)], STONE, bytes);
                for (int j = copyStart; j < copyEnd; ++j)
                {
                    const size_t cell = from->cell(x, j, fromZ0), to = g.index(bx, j, bz0);
                    std::memcpy(&g.block[to], &from->block[cell], bytes);
                    std::memcpy(&g.plant[to], &from->plant[cell], bytes);
                    std::memcpy(&g.level[to], &from->level[cell], bytes);
                }
            }
        }
    spreadSky(g);
    growFlowers(g, kinds, lo);
    spreadGlow(g);

    thread_local Batches solids(LandTextures::TEXTURE_COUNT), plants(LandTextures::TEXTURE_COUNT),
        water(LandTextures::TEXTURE_COUNT), glass(LandTextures::TEXTURE_COUNT);
    for (Batches *batch : {&solids, &plants, &water, &glass})
        for (std::vector<Vertex> &v : *batch)
            v.clear();
    int low = extent.y1 + 1, high = extent.y0 - 1;
    for (int bx = cx * kChunkBlocks; bx < (cx + 1) * kChunkBlocks; ++bx)
        for (int bz = cz * kChunkBlocks; bz < (cz + 1) * kChunkBlocks; ++bz)
            for (int j = extent.y0; j <= extent.y1; ++j)
            {
                const size_t cell = g.index(bx, j, bz);
                const int b = g.block[cell], plant = g.plant[cell];
                if (b == AIR && plant == NO_PLANT)
                    continue;
                low = (std::min)(low, j);
                high = (std::max)(high, b == LAVA ? j + 1 : j);
                if (b == WATER)
                {
                    addWaterFaces(g, bx, j, bz, water);
                    if (plant == LILY_PAD)
                        addLilyPad(g, bx, j, bz, plants);
                }
                else if (b == WINDOW)
                {
                    // (blended, it would hide the water behind it: SEA_GLASS)
                    if (centerOf(j) < 0.0f)
                        addGlassFaces(g, bx, j, bz, plants, LandTextures::SEA_GLASS);
                    else
                        addGlassFaces(g, bx, j, bz, glass);
                }
                else if (b == LAVA)
                    addLavaFaces(g, bx, j, bz, solids);
                else if (b == DOOR)
                    addDoor(g, bx, j, bz, solids);
                else if (b != AIR)
                    addBlockFaces(g, bx, j, bz, solids);
                else if (plant == SNOW_LAYER)
                    addSnowLayer(g, bx, j, bz, solids);
                else if (plant == FENCE)
                    addFence(g, bx, j, bz, solids);
                else if (plant == LAMP)
                    addLantern(g, bx, j, bz, solids);
                else if (plant >= STAIRS && plant <= POT)
                    addShape(g, bx, j, bz, solids);
                else
                    addPlant(g, bx, j, bz, plants);
            }
    BlockMesh::PackedChunk out;
    if (high < low)
        return out;
    static const std::vector<unsigned int> numbers = [] {
        std::vector<unsigned int> all(LandTextures::TEXTURE_COUNT);
        for (size_t t = 0; t < all.size(); ++t)
            all[t] = static_cast<unsigned int>(t);
        return all;
    }();
    out.solid = BlockMesh::pack(solids, numbers, landMaterials());
    out.plant = BlockMesh::pack(plants, numbers, landMaterials());
    out.water = BlockMesh::pack(water, numbers, landMaterials());
    out.glass = BlockMesh::pack(glass, numbers, landMaterials());
    out.lo[0] = static_cast<float>(cx) * kChunkSize;
    out.lo[1] = static_cast<float>(low) * kBlock;
    out.lo[2] = static_cast<float>(cz) * kChunkSize;
    out.hi[0] = out.lo[0] + kChunkSize;
    out.hi[1] = static_cast<float>(high + 1) * kBlock + 1.0f; // plants sway a little
    out.hi[2] = out.lo[2] + kChunkSize;
    return out;
}

//************************************************************************
//
// * Asking after the blocks
//========================================================================
int Land3D::blockAt(float x, float y, float z) const
{
    const int cx = chunkOf(x), cz = chunkOf(z), j = blockOf(y);
    if (!onMap(cx, cz))
        return AIR;
    const int bx = blockOf(x), bz = blockOf(z);
    if (const std::shared_ptr<const Chunk> there = held(cx, cz))
        return there->get(bx - cx * kChunkBlocks, j, bz - cz * kChunkBlocks);
    // (the last of them that has something there, as make() puts them)
    const auto &stamps = stampsAt(bx, bz);
    for (size_t i = stamps.size(); i-- > 0;)
        if (const Stamp &stamp = *stamps[i]; stamp.over(bx, bz))
        {
            const size_t column = stamp.column(bx, bz);
            for (std::uint32_t k = stamp.first[column]; k < stamp.first[column + 1]; ++k)
                if (stamp.cells[k].j == j)
                    return stamp.cells[k].block;
        }
    std::vector<int> rails;
    RealmRails::samplesNear(x, z, 0.1f, rails);
    return y < shape(centerOf(bx), centerOf(bz), rails).height ? STONE : AIR;
}

float Land3D::ground(float x, float z) const
{
    const int bx = blockOf(x), bz = blockOf(z);
    thread_local std::vector<int> rails;
    RealmRails::samplesNear(x, z, 0.1f, rails);
    const Column c = shape(centerOf(bx), centerOf(bz), rails);
    float top = floorf(c.height / kBlock + 1.0f) * kBlock;
    if (c.water > Column::kNoWater)
        top = fmaxf(top, c.water);
    for (const std::shared_ptr<const Stamp> &each : stampsAt(bx, bz))
        if (const Stamp &stamp = *each; stamp.over(bx, bz))
        {
            const size_t column = stamp.column(bx, bz);
            for (std::uint32_t k = stamp.first[column + 1]; k > stamp.first[column]; --k)
            {
                const Stamp::Cell &cell = stamp.cells[k - 1];
                if (cell.block == AIR || isGrowth(cell.block) || cell.j > stamp.walk)
                    continue;
                top = fmaxf(top, static_cast<float>(cell.j + 1) * kBlock);
                break;
            }
        }
    return top;
}

float Land3D::footing(float x, float z, float from) const
{
    const int bx = blockOf(x), bz = blockOf(z), cx = chunkOf(x), cz = chunkOf(z);
    if (onMap(cx, cz))
        if (const std::shared_ptr<const Chunk> there = held(cx, cz))
        {
            for (int j = blockOf(from); j >= there->low; --j)
            {
                const int b = there->get(bx - cx * kChunkBlocks, j, bz - cz * kChunkBlocks);
                if (b != AIR && b != WATER && !isGrowth(b))
                    return static_cast<float>(j + 1) * kBlock;
            }
            return static_cast<float>(there->low) * kBlock;
        }
    thread_local std::vector<int> rails;
    RealmRails::samplesNear(x, z, 0.1f, rails);
    return fminf(from,
                 floorf(shape(centerOf(bx), centerOf(bz), rails).height / kBlock + 1.0f) * kBlock);
}

int Land3D::biomeAt(float x, float z)
{
    thread_local std::vector<int> rails;
    RealmRails::samplesNear(x, z, 0.1f, rails);
    const Column c = shape(x, z, rails);
    return c.height > 0.0f ? biomeOf(c) : -1;
}

bool Land3D::building(float x, float y, float z) const
{
    const int bx = blockOf(x), j = blockOf(y), bz = blockOf(z);
    for (const std::shared_ptr<const Stamp> &each : stampsAt(bx, bz))
        if (const Stamp &stamp = *each;
            stamp.landmark && stamp.over(bx, bz) && j >= stamp.low && j <= stamp.high)
        {
            const size_t column = stamp.column(bx, bz);
            for (std::uint32_t k = stamp.first[column]; k < stamp.first[column + 1]; ++k)
            {
                const Stamp::Cell &cell = stamp.cells[k];
                if (cell.j != j || cell.block == AIR)
                    continue;
                switch (cell.block)
                {
                case GRASS:
                case DIRT:
                case SAND:
                case GRAVEL:
                case PATH:
                case WATER:
                case RED_SAND:
                case PODZOL:
                case CLAY:
                    break;
                default:
                    if (!isGrowth(cell.block))
                        return true;
                }
            }
        }
    return false;
}

//************************************************************************
//
// * The player's rails
//========================================================================
void Land3D::touched(const Cut &cut, std::vector<int> &changed) const
{
    // (a tree cut stands up to a crown's reach away, and its light further)
    constexpr float kReach = 34.0f;
    for (size_t i = 0; i + 2 < cut.path.size(); i += 15)
        for (int cx = chunkOf(cut.path[i] - kReach); cx <= chunkOf(cut.path[i] + kReach); ++cx)
            for (int cz = chunkOf(cut.path[i + 2] - kReach);
                 cz <= chunkOf(cut.path[i + 2] + kReach); ++cz)
                if (onMap(cx, cz))
                    changed.push_back(number(cx, cz));
    std::sort(changed.begin(), changed.end());
    changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
}

int Land3D::cut(std::vector<float> path, std::vector<int> &changed)
{
    changed.clear();
    auto cut = std::make_shared<Cut>();
    cut->lo[0] = cut->lo[1] = 1.0e9f;
    cut->hi[0] = cut->hi[1] = -1.0e9f;
    bool close = false;
    for (size_t i = 0; i + 2 < path.size(); i += 3)
    {
        cut->lo[0] = fminf(cut->lo[0], path[i]);
        cut->hi[0] = fmaxf(cut->hi[0], path[i]);
        cut->lo[1] = fminf(cut->lo[1], path[i + 2]);
        cut->hi[1] = fmaxf(cut->hi[1], path[i + 2]);
        // (trees are up to 85 units high)
        if (i % 24 == 0 && !close)
        {
            const float ground = this->ground(path[i], path[i + 2]);
            close = ground > 0.0f && path[i + 1] < ground + 85.0f;
        }
    }
    if (!close)
        return -1;
    cut->path = std::move(path);
    touched(*cut, changed);
    std::lock_guard<std::mutex> hold(m_lock);
    for (int each : changed)
        m_kept.erase(each);
    ++m_version;
    m_cuts[++m_nextCut] = cut;
    return m_nextCut;
}

void Land3D::restore(int cut, std::vector<int> &changed)
{
    changed.clear();
    std::lock_guard<std::mutex> hold(m_lock);
    const auto it = m_cuts.find(cut);
    if (it == m_cuts.end())
        return;
    touched(*it->second, changed);
    for (int each : changed)
        m_kept.erase(each);
    ++m_version;
    m_cuts.erase(it);
}

// When this file was compiled, for the key of the saved far land.
const char *landStamp()
{
    return __DATE__ " " __TIME__;
}
} // namespace Realm
