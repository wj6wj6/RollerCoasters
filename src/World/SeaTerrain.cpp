/************************************************************************
     File:        SeaTerrain.cpp

     Comment:     The sea bed: its terraces, rocks and arches, the islet, and the
                  coral reefs. See SeaBuild.h.

*************************************************************************/

#include <algorithm>
#include <math.h>
#include <stdlib.h>

#include "SeaBuild.h"
#include "GrandTour.h"
#include "PixelArt.h"
#include "SeaGrid.h"
#include "WorldShape.h"

namespace Sea
{

using GrandTour::kArchPoint;
using GrandTour::kReefArchPoint;
using GrandTour::rideFrame;
using GrandTour::ridePoint;
using GrandTour::trackPoint;
using PixelArt::hash;

void buildTerrain(Grid &g)
{
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx);
            const float cz = centerOf(bz);
            const float edge = -WorldShape::inland(cx, cz);
            if (edge < 0.0f)
            {
                for (int j = kMinY; j <= -2; ++j)
                    g.put(bx, j, bz, SAND);
                g.put(bx, -1, bz, ISLAND);
                continue;
            }
            int top = seaBedTop(cx, cz, edge);

            // The islet: a rough dome west of the island that breaks the surface.
            const float ex = (cx / kScale + 205.0f) / 58.0f;
            const float ez = (cz / kScale - 25.0f) / 118.0f;
            const float e2 = ex * ex + ez * ez;
            bool islet = false;
            if (e2 < 1.0f)
            {
                // a dome with hills and hollows on it, not a flat table
                const float hills = valueNoise(cx * 0.012f, cz * 0.012f, 12u) * 0.65f +
                                    valueNoise(cx * 0.03f, cz * 0.03f, 14u) * 0.35f;
                const float h = WorldShape::lifted(
                    -40.0f + (1.0f - e2) * 50.0f +
                    (valueNoise(cx * 0.06f / kScale, cz * 0.06f / kScale, 9u) - 0.5f) * 14.0f +
                    (hills - 0.45f) * (16.0f + 22.0f * (1.0f - e2)) +
                    (valueNoise(cx * 0.08f, cz * 0.08f, 10u) - 0.5f) * 4.0f);
                const int hillTop = blockOf(h);
                if (hillTop > top)
                {
                    top = hillTop > kMaxY ? kMaxY : hillTop;
                    islet = true;
                }
            }

            // On the reefs the bed is sand down through the terraces'
            // steps, with no grey gravel, so the coral grows out of sand as
            // on a block game's warm ocean floor, not out of grey stone (the
            // steps' sides were dark rock under two blocks of sand)
            const bool reef = inReef(cx, cz);
            const bool gravel = !reef && valueNoise(cx * 0.04f, cz * 0.04f, 13u) > 0.64f;
            for (int j = kMinY; j <= top; ++j)
            {
                int b = CAVE_ROCK;
                if (islet)
                {
                    // mostly sand: all of it near and above the sea, with
                    // grass on the higher tops (all of them: one top in
                    // seven left as sand speckled the grass); rock only
                    // deep under water, so no dark stone shows at or above
                    // the waterline
                    b = (j >= -3) ? SAND : CAVE_ROCK;
                    if (j == top && top >= 2)
                        b = GRASS;
                }
                else if (j == top)
                    b = gravel ? STONE : SAND;
                else if (j == top - 1 || (reef && j >= top - 5))
                    b = SAND;
                g.put(bx, j, bz, b);
            }
            if (islet)
                continue;

            // Outcrops and low mesas: something to see in the distance and
            // for the ride to cut through.
            const float rock = valueNoise(cx * 0.021f / kScale, cz * 0.021f / kScale, 23u) * 0.7f +
                               valueNoise(cx * 0.07f / kScale, cz * 0.07f / kScale, 29u) * 0.3f;
            if (edge > 50.0f * kScale && rock > 0.62f && !keptFlat(cx, cz))
            {
                int extra = 1 + static_cast<int>((rock - 0.62f) * 30.0f);
                // Under the limit, lower in places (underLimit()), so a tall
                // outcrop is not cut off into a flat table at one height.
                const int cap = kSceneryTop - 1 - underLimit(bx, bz, 26u);
                if (top + extra > cap)
                    extra = cap - top;
                for (int k = 1; k <= extra; ++k)
                    g.put(bx, top + k, bz,
                          (k == extra || hash(bx + k, bz, 24u) % 3u == 0) ? STONE : CAVE_ROCK);
            }
            else if (hash(bx, bz, 15u) % 53u == 0 && top < -3)
                // a lone boulder; on the reefs a lone coral block instead
                g.put(bx, top + 1, bz,
                      reef ? CORAL_PINK + static_cast<int>(hash(bx, bz, 16u) % 5u) : STONE);
        }
}

namespace
{
// A rough rock rising from the sea bed to about topY, radiusA long in the
// direction of angle and radiusB across it.
void rockBlob(Grid &g, float cx, float cz, float radiusA, float radiusB, float angle, float topY,
              unsigned int seed)
{
    const float ca = cosf(angle);
    const float sa = sinf(angle);
    const float reach = (radiusA > radiusB ? radiusA : radiusB) + kBlock;
    for (int bx = blockOf(cx - reach); bx <= blockOf(cx + reach); ++bx)
        for (int bz = blockOf(cz - reach); bz <= blockOf(cz + reach); ++bz)
        {
            const float dx = centerOf(bx) - cx;
            const float dz = centerOf(bz) - cz;
            const float a = (dx * ca + dz * sa) / radiusA;
            const float b = (dz * ca - dx * sa) / radiusB;
            const float d2 = a * a + b * b;
            if (d2 >= 1.0f)
                continue;
            const int base = g.top(bx, bz);
            if (base < kMinY || g.get(bx, base, bz) == ISLAND)
                continue;
            const float baseY = static_cast<float>(base + 1) * kBlock;
            const float n = valueNoise(centerOf(bx) * 0.11f, centerOf(bz) * 0.11f, seed);
            const float height = (topY - baseY) * powf(1.0f - d2, 0.4f) + (n - 0.5f) * 7.0f;
            int top = base + static_cast<int>(floorf(height / kBlock + 0.5f));
            // (rolling under the limit, as the outcrops)
            const int cap = kSceneryTop - underLimit(bx, bz, seed + 7u);
            if (top > cap)
                top = cap;
            for (int j = base + 1; j <= top; ++j)
                g.put(bx, j, bz,
                      (j == top || hash(bx * 5 + j, bz, seed) % 3u != 0) ? STONE : CAVE_ROCK);
        }
}
} // namespace

void buildRocks(Grid &g)
{
    const int arches[2] = {kReefArchPoint, kArchPoint};
    for (int k = 0; k < 2; ++k)
    {
        float forward[3], left[3];
        rideFrame(static_cast<float>(arches[k]), forward, left);
        const float c[3] = {trackPoint(arches[k], 0), trackPoint(arches[k], 1),
                            trackPoint(arches[k], 2)};
        rockBlob(g, c[0], c[2], 13.0f, 44.0f, atan2f(forward[2], forward[0]), -16.0f,
                 static_cast<unsigned int>(61 + k));
    }

    struct Spire
    {
        float u, side, radius, topY;
    };
    const Spire spires[] = {
        {4.4f, 21.0f, 8.0f, -20.0f},  {5.6f, -22.0f, 9.0f, -18.0f},  {6.5f, 24.0f, 10.0f, -17.0f},
        {7.5f, -24.0f, 8.0f, -22.0f}, {8.4f, 22.0f, 7.0f, -24.0f},   {9.6f, -30.0f, 10.0f, -18.0f},
        {10.4f, 23.0f, 9.0f, -17.0f}, {14.5f, -24.0f, 9.0f, -18.0f}, {15.1f, 24.0f, 10.0f, -17.0f},
        {19.4f, 21.0f, 8.0f, -22.0f}, {19.8f, -22.0f, 9.0f, -20.0f}, {20.3f, 23.0f, 7.0f, -24.0f}};
    unsigned int seed = 71u;
    for (const Spire &s : spires)
    {
        float c[3], forward[3], left[3];
        ridePoint(s.u, 2, c);
        rideFrame(s.u, forward, left);
        rockBlob(g, c[0] + left[0] * s.side, c[2] + left[2] * s.side, s.radius, s.radius * 0.8f,
                 atan2f(forward[2], forward[0]), s.topY, seed++);
    }
}

namespace
{
void putCoral(Grid &g, int bx, int j, int bz, int coral)
{
    if (j <= kSceneryTop - 1 && Grid::inside(bx, j, bz) && g.get(bx, j, bz) == AIR)
        g.put(bx, j, bz, coral);
}

// The colour of the reef's coral at a column: mostly one colour to a mound,
// from a slowly changing field, with patches of a second colour in it (a
// finer field) and a block of another kind now and then, so the reef is
// colourful but not a chequered carpet (a colour picked afresh for every
// block made it one). h: the column's hash.
int reefColour(int bx, int bz, unsigned int h)
{
    const float cx = centerOf(bx), cz = centerOf(bz);
    const float pick = valueNoise(cx * 0.05f, cz * 0.05f, 19u);
    int coral = CORAL_PINK + static_cast<int>(pick * 5.0f) % 5;
    if (valueNoise(cx * 0.16f, cz * 0.16f, 23u) > 0.64f)
        coral = CORAL_PINK + (coral - CORAL_PINK + 2) % 5;
    if (h % 9u == 0)
        coral = CORAL_PINK + (coral - CORAL_PINK + 1 + static_cast<int>((h >> 4) % 4u)) % 5;
    return coral;
}
} // namespace

void crustReefRocks(Grid &g)
{
    // (straight into the grid: a crusted block is no longer stone, but no
    // block's test looks for stone round it, only for open water)
    for (int bx = -kHalf + 1; bx < kHalf - 1; ++bx)
        for (int bz = -kHalf + 1; bz < kHalf - 1; ++bz)
        {
            if (!inReef(centerOf(bx), centerOf(bz)))
                continue;
            for (int j = kMinY; j <= kSceneryTop; ++j)
            {
                const int b = g.get(bx, j, bz);
                if (b != STONE && b != CAVE_ROCK)
                    continue;
                const bool top = g.get(bx, j + 1, bz) == AIR;
                const bool side = g.get(bx + 1, j, bz) == AIR || g.get(bx - 1, j, bz) == AIR ||
                                  g.get(bx, j, bz + 1) == AIR || g.get(bx, j, bz - 1) == AIR;
                const unsigned int h = hash(bx * 3 + j, bz, 311u);
                if (top || (side && h % 4u != 0))
                    g.put(bx, j, bz, reefColour(bx, bz, hash(bx, bz, 301u)));
            }
        }
}

void buildReefs(Grid &g)
{
    const int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx);
            const float cz = centerOf(bz);
            if (!inReef(cx, cz))
                continue;
            const int top = g.top(bx, bz);
            if (top < kMinY || top > -3 || g.get(bx, top, bz) == ISLAND ||
                isCoral(g.get(bx, top, bz)))
                continue;
            const unsigned int h = hash(bx, bz, 301u);
            const int coral = reefColour(bx, bz, h);

            const float mound = valueNoise(cx * 0.08f, cz * 0.08f, 17u);
            // the room up to the limit coral keeps under (putCoral()); a
            // block less now and then (underLimit() would take a block or
            // two off most of it, and the reef was half the coral it had)
            const int room = kSceneryTop - 1 - top - (underLimit(bx, bz, 61u) == 2 ? 1 : 0);
            if (mound > 0.54f)
            {
                // how tall the heads grow about here: low mounds in some
                // places, heads up to the scenery limit in others
                const float grow = valueNoise(cx * 0.025f, cz * 0.025f, 57u);
                // Mounds rise steeply towards their middles, so they read as
                // heads of coral and not as a flat floor of it; round their
                // feet only every other block or so, the sand showing
                // between. Each head as tall as the reef grows there (a
                // share of the room over it), a block more or less on each
                // column, so the heads' tops are not one plane (most were
                // one or two blocks high, or cut off at the limit).
                const float peak = fmaxf(2.0f, (0.6f + 0.6f * grow) * static_cast<float>(room));
                const float rise = fminf((mound - 0.54f) / 0.12f, 1.0f);
                int height = 1 + static_cast<int>(rise * (peak - 1.0f) + 0.5f) +
                             static_cast<int>(h % 3u) - 1;
                height = (std::min)((std::max)(height, 1), room);
                if (height == 1 && rise < 0.25f && h % 3u == 0)
                    continue;
                for (int k = 1; k <= height; ++k)
                    putCoral(g, bx, top + k, bz, coral);
            }
            else if (h % 31u == 0)
            {
                // A tree: a trunk with short arms, some of them turning up.
                const int trunk = (std::min)(2 + static_cast<int>((h >> 8) % 5u), room - 1);
                for (int k = 1; k <= trunk; ++k)
                {
                    putCoral(g, bx, top + k, bz, coral);
                    if (k < 2)
                        continue;
                    for (int d = 0; d < 4; ++d)
                    {
                        const unsigned int arm = hash(bx * 7 + d, bz * 3 + k, 303u);
                        if (arm % 3u != 0)
                            continue;
                        putCoral(g, bx + dirs[d][0], top + k, bz + dirs[d][1], coral);
                        if (arm % 2u == 0)
                            putCoral(g, bx + dirs[d][0], top + k + 1, bz + dirs[d][1], coral);
                    }
                }
            }
        }
}

void buildShallowReef(Grid &g)
{
    // no yellow here: under the night's blue light it turns lime green
    const int warm[5] = {CORAL_PINK, CORAL_RED, CORAL_ORANGE, CORAL_VIOLET, CORAL_RED};
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx), cz = centerOf(bz);
            if (!onShelf(cx, cz) || g.get(bx, -3, bz) == AIR || g.get(bx, -2, bz) != AIR)
                continue;
            // Patches of coral with plenty of sand between and inside them,
            // their edges broken up, so from the ride, close to it, the reef
            // is not one chequered carpet.
            const float patch = valueNoise(cx * 0.09f, cz * 0.09f, 43u) +
                                (valueNoise(cx * 0.31f, cz * 0.31f, 45u) - 0.5f) * 0.25f;
            const unsigned int h = hash(bx, bz, 307u);
            if (patch < 0.46f || h % 4u == 0)
                continue; // sand between the patches
            const float colour = valueNoise(cx * 0.04f, cz * 0.04f, 47u);
            // the warm colours twice as often as violet and yellow
            const int pick = colour < 0.28f   ? 0
                             : colour < 0.5f  ? 1
                             : colour < 0.68f ? 2
                             : colour < 0.84f ? 3
                                              : 4;
            g.put(bx, -2, bz, warm[(pick + static_cast<int>(h % 23u == 0)) % 5]);
            if (g.get(bx, -3, bz) == SAND && h % 4u == 0)
                g.put(bx, -3, bz, STONE); // rock under the coral here and there
        }
}

namespace
{
// A coral head by the ride: a mound of coral blocks of two kinds, a few
// fans growing on it and sea pickles glowing on top (as a block game's
// reefs have them), so the ride passes small lit spots.
void buildCoralHead(Grid &g, int bx, int bz, int hx, int hz)
{
    const int base = g.top(bx, bz);
    if (base < kMinY || base > kSceneryTop - 4 || g.get(bx, base, bz) == ISLAND)
        return;
    const unsigned int h = hash(bx, bz, 241u);
    const int kinds[5] = {CORAL_PINK, CORAL_ORANGE, CORAL_VIOLET, CORAL_YELLOW, CORAL_RED};
    const int a = kinds[h % 5u], b = kinds[(h / 5u + 1u + h % 5u) % 5u];
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
        {
            if (abs(dx) + abs(dz) == 2 && hash(bx + dx, bz + dz, 243u) % 2u == 0)
                continue; // a ragged edge
            g.put(bx + dx, base + 1, bz + dz, (dx + dz + 2) % 2 == 0 ? a : b);
        }
    // a higher crown, leaning away from the ride
    g.put(bx, base + 2, bz, a);
    g.put(bx - hx, base + 2, bz - hz, b);
    const size_t top = Grid::index(bx, base + 3, bz);
    if (Grid::inside(bx, base + 3, bz) && g.get(bx, base + 3, bz) == AIR)
        g.plant[top] = GLOW_BUD;
}
} // namespace

void buildCoralHeads(Grid &g)
{
    struct Spot
    {
        float u, side;
    };
    const Spot spots[] = {{3.7f, -19.0f}, {4.8f, 19.0f},  {5.3f, -30.0f},
                          {6.2f, -20.0f}, {19.6f, 34.0f}, {20.1f, -19.0f}};
    for (const Spot &s : spots)
    {
        float c[3], forward[3], left[3];
        ridePoint(s.u, 2, c);
        rideFrame(s.u, forward, left);
        // Open towards the ride.
        const int toRide = s.side > 0.0f ? -1 : 1;
        const bool alongX = fabsf(left[0]) > fabsf(left[2]);
        const int hx = alongX ? (left[0] * static_cast<float>(toRide) > 0.0f ? -1 : 1) : 0;
        const int hz = alongX ? 0 : (left[2] * static_cast<float>(toRide) > 0.0f ? -1 : 1);
        buildCoralHead(g, blockOf(c[0] + left[0] * s.side), blockOf(c[2] + left[2] * s.side), hx,
                       hz);
    }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *terrainStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Sea
