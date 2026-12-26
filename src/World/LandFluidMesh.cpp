/************************************************************************
     File:        LandFluidMesh.cpp

     Comment:     The faces of the island's water and lava, whose surfaces slope and
                  move. See LandMesh.h.

*************************************************************************/

#include <algorithm>
#include <math.h>
#include <vector>

#include "LandMesh.h"
#include "LandGrid.h"
#include "LandTextures.h"
#include "PixelArt.h"
#include "WaterFlow.h"

namespace Land
{

using PixelArt::hash;

namespace
{
// The surface of the lava in the column (cx, cz) nearest the height
// around (in blocks), within three layers of it, and the layer of its top
// cell; false if there is none.
// (not "near": windows.h defines it as nothing)
bool lavaSurface(const Grid &g, int cx, int cz, float around, float &surface, int &layer)
{
    const int base = static_cast<int>(floorf(around));
    bool found = false;
    for (int l = base - 3; l <= base + 3; ++l)
        if (g.get(cx, l, cz) == LAVA && g.get(cx, l + 1, cz) != LAVA)
        {
            const float s = static_cast<float>(l) + lavaHeight(g, cx, l, cz);
            if (!found || fabsf(s - around) < fabsf(surface - around))
            {
                surface = s;
                layer = l;
            }
            found = true;
        }
    return found;
}
} // namespace

float lavaCorner(const Grid &g, int gx, int gz, float own)
{
    float s[4];
    int layers[4];
    int n = 0;
    int empty[4][2];
    int holes = 0;
    for (int dx = -1; dx <= 0; ++dx)
        for (int dz = -1; dz <= 0; ++dz)
        {
            float v = 0.0f;
            int l = 0;
            if (lavaSurface(g, gx + dx, gz + dz, own, v, l))
            {
                // in order of height (insertion: at most four)
                int i = n++;
                for (; i > 0 && s[i - 1] > v; --i)
                {
                    s[i] = s[i - 1];
                    layers[i] = layers[i - 1];
                }
                s[i] = v;
                layers[i] = l;
            }
            else
            {
                empty[holes][0] = gx + dx;
                empty[holes++][1] = gz + dz;
            }
        }
    if (n == 0)
        return own;
    int at = 0;
    for (int i = 1; i < n; ++i)
        if (fabsf(s[i] - own) < fabsf(s[at] - own))
            at = i;
    int lo = at, hi = at;
    while (lo > 0 && s[lo] - s[lo - 1] <= 2.5f)
        --lo;
    while (hi + 1 < n && s[hi + 1] - s[hi] <= 2.5f)
        ++hi;
    float sum = 0.0f;
    int lowest = layers[lo], highest = layers[lo];
    for (int i = lo; i <= hi; ++i)
    {
        sum += s[i];
        lowest = layers[i] < lowest ? layers[i] : lowest;
        highest = layers[i] > highest ? layers[i] : highest;
    }
    bool edge = lo > 0; // lava much lower beside it
    const int layer = static_cast<int>(floorf(s[lo] - 0.01f));
    for (int i = 0; i < holes; ++i)
        edge = edge || !g.opaque(empty[i][0], layer, empty[i][1]);
    const float h = sum / static_cast<float>(hi - lo + 1) - (edge ? 0.3f : 0.0f);
    const float deepest = static_cast<float>(highest) - 1.98f;
    const float tallest = static_cast<float>(lowest) + 2.0f;
    return h < deepest ? deepest : (h > tallest ? tallest : h);
}

float lavaFill(const Grid &g, int bx, int j, int bz, int gx, int gz)
{
    int top = j;
    while (top < j + 4 && g.get(bx, top + 1, bz) == LAVA)
        ++top;
    if (g.get(bx, top + 1, bz) != AIR)
        return static_cast<float>(top + 1);
    return lavaCorner(g, gx, gz, static_cast<float>(top) + lavaHeight(g, bx, top, bz));
}

namespace
{
// How far up the layer m of the column (cx, cz) is filled at the grid
// point (gx, gz), as seen from the side: by its lava, by a block (all of
// it), or by lava rising into it from below; the bottom of the layer if
// nothing.
float filledTo(const Grid &g, int cx, int m, int cz, int gx, int gz)
{
    const int b = g.get(cx, m, cz);
    const float bottom = static_cast<float>(m);
    if (b == LAVA)
        return lavaFill(g, cx, m, cz, gx, gz);
    if (g.opaque(cx, m, cz))
        return bottom + 1.0f;
    if (g.get(cx, m - 1, cz) == LAVA)
    {
        const float y = lavaFill(g, cx, m - 1, cz, gx, gz);
        return y > bottom ? y : bottom;
    }
    return bottom;
}

// a + (b - a) * t, giving a and b themselves (to the last bit) at t 0 and
// 1, and a when both are the same
float between(float a, float b, float t)
{
    return a == b ? a : (1.0f - t) * a + t * b;
}

// A point on a side face, from its four corners as kFaces orders them
// (bottom and top at t 0: 0 and 3; at t 1: 1 and 2): t of the way across
// and at the height y from the bottom of the world (in blocks; its cell's
// floor at floorY). Everything else is taken between the corners, the
// picture no further than the top of the cell.
Vertex sidePoint(const Vertex corners[4], float t, float y, float floorY)
{
    float up = y - floorY;
    up = up < 0.0f ? 0.0f : (up > 1.0f ? 1.0f : up);
    Vertex v = corners[0];
    auto mix = [&](const float *b0, const float *b1, const float *t1, const float *t0, float *out,
                   int n) {
        for (int k = 0; k < n; ++k)
            out[k] = between(between(b0[k], b1[k], t), between(t0[k], t1[k], t), up);
    };
    mix(corners[0].pos, corners[1].pos, corners[2].pos, corners[3].pos, v.pos, 3);
    mix(corners[0].normal, corners[1].normal, corners[2].normal, corners[3].normal, v.normal, 3);
    mix(corners[0].uv, corners[1].uv, corners[2].uv, corners[3].uv, v.uv, 2);
    mix(corners[0].color, corners[1].color, corners[2].color, corners[3].color, v.color, 3);
    mix(corners[0].extra, corners[1].extra, corners[2].extra, corners[3].extra, v.extra, 4);
    v.pos[1] = y * kBlock;
    return v;
}
} // namespace

void addSidePart(const Vertex corners[4], float floorY, float ceilY, const float low[2],
                 const float high[2], std::vector<Vertex> &out)
{
    float cuts[8] = {0.0f, 1.0f};
    int n = 2;
    auto cross = [&](float a0, float a1, float level) {
        if ((a0 - level) * (a1 - level) < 0.0f)
            cuts[n++] = (level - a0) / (a1 - a0);
    };
    cross(low[0], low[1], floorY);
    cross(low[0], low[1], ceilY);
    cross(high[0], high[1], floorY);
    cross(high[0], high[1], ceilY);
    const float d0 = high[0] - low[0], d1 = high[1] - low[1];
    if (d0 * d1 < 0.0f)
        cuts[n++] = d0 / (d0 - d1);
    std::sort(cuts, cuts + n);
    auto clampY = [&](float y) { return y < floorY ? floorY : (y > ceilY ? ceilY : y); };
    for (int i = 0; i + 1 < n; ++i)
    {
        const float ta = cuts[i], tb = cuts[i + 1];
        if (tb - ta < 1e-5f)
            continue;
        const float tm = 0.5f * (ta + tb);
        if (clampY(between(high[0], high[1], tm)) - clampY(between(low[0], low[1], tm)) < 1e-4f)
            continue; // nothing between them here
        const float ts[2] = {ta, tb};
        float lo[2], hi[2];
        for (int e = 0; e < 2; ++e)
        {
            lo[e] = clampY(between(low[0], low[1], ts[e]));
            hi[e] = clampY(between(high[0], high[1], ts[e]));
            hi[e] = hi[e] < lo[e] ? lo[e] : hi[e];
        }
        out.push_back(sidePoint(corners, ta, lo[0], floorY));
        out.push_back(sidePoint(corners, tb, lo[1], floorY));
        out.push_back(sidePoint(corners, tb, hi[1], floorY));
        out.push_back(sidePoint(corners, ta, hi[0], floorY));
    }
}

namespace
{
// How high the water in a cell stands, in blocks: full when water is above
// it or it is falling, otherwise as in a block game: a source 8/9 of the
// block, flowing water an ninth less for every block it has flowed.
float waterHeight(const Grid &g, int bx, int j, int bz)
{
    if (g.get(bx, j, bz) != WATER)
        return 0.0f;
    const int level = g.level[Grid::index(bx, j, bz)];
    if (level == WaterFlow::FALLING || g.get(bx, j + 1, bz) == WATER)
        return 1.0f;
    // water pouring over an edge runs at the height of the water feeding
    // it (one level before it), so the stream reaches the edge level and
    // goes straight down the face of the fall (a ninth lower, a step down
    // at the edge of every fall)
    if (level > 0 && g.get(bx, j - 1, bz) == WATER &&
        g.level[Grid::index(bx, j - 1, bz)] == WaterFlow::FALLING)
        return static_cast<float>(9 - level) / 9.0f;
    return static_cast<float>(8 - level) / 9.0f;
}

// The first extra value of a water vertex (otherwise how much it glows) is
// negative, which marks it as water for the shaders, and says how the
// corner moves: -(0.5 + 1 if it bobs with the open surface + 2 if it sways
// on a fall + how stirred up the surface is there, 0 to 0.4). The shaders
// ripple the surface and move the corners a little, as the sea's waves do
// (AdvancedLighting, PostEffects); a corner's movement depends only on
// where it is, so the faces that share it stay joined.
float waterMark(bool bob, bool sway, float stirred)
{
    return -(0.5f + (bob ? 1.0f : 0.0f) + (sway ? 2.0f : 0.0f) + stirred);
}

// Can a fall's corner at the grid point (gx, gz) sway? Not where it
// touches anything but water and air: in the four cells round its upright
// edge, in the layer it is in, or both layers when it is on the line
// between them (corners there are shared by the faces above and below).
bool swayFree(const Grid &g, int gx, int gz, int layer, bool onLine)
{
    for (int l = onLine ? layer - 1 : layer; l <= layer; ++l)
        for (int dx = -1; dx <= 0; ++dx)
            for (int dz = -1; dz <= 0; ++dz)
            {
                const int b = g.get(gx + dx, l, gz + dz);
                if (b != AIR && b != WATER)
                    return false;
            }
    return true;
}

// How far the open surface at the grid point (gx, gz) of layer j bends
// down, in blocks, where the water pours over an edge: the stream runs
// level up to the edge of a cell whose water falls on below it, and its
// outer edge, where no water feeds it from behind, rounds over into the
// face of the fall, which runs up to the surface. (Bent down half a block
// at both sides, the cell stood as a flat lid on top of the falling
// column, a step below the stream.) Every face with a corner there bends
// it the same, so they stay joined.
float lipDrop(const Grid &g, int gx, int gz, int j)
{
    bool pours = false, open = false, fed = false;
    for (int dx = -1; dx <= 0; ++dx)
        for (int dz = -1; dz <= 0; ++dz)
        {
            const int cx = gx + dx, cz = gz + dz;
            if (g.get(cx, j, cz) != WATER)
            {
                open = open || g.get(cx, j, cz) == AIR;
                continue;
            }
            if (g.get(cx, j - 1, cz) == WATER &&
                g.level[Grid::index(cx, j - 1, cz)] == WaterFlow::FALLING)
                pours = true;
            else
                fed = true;
        }
    if (!pours)
        return 0.0f;
    return open && !fed ? 0.35f : 0.08f;
}

// Which way the water pours over the edge at the grid point (gx, gz) of
// layer j: towards the open cells round it (x, z); false if none is open.
bool lipOutward(const Grid &g, int gx, int gz, int j, float out[2])
{
    out[0] = out[1] = 0.0f;
    for (int dx = -1; dx <= 0; ++dx)
        for (int dz = -1; dz <= 0; ++dz)
            if (g.get(gx + dx, j, gz + dz) == AIR)
            {
                out[0] += static_cast<float>(dx) + 0.5f;
                out[1] += static_cast<float>(dz) + 0.5f;
            }
    const float length = sqrtf(out[0] * out[0] + out[1] * out[1]);
    if (length < 0.01f)
        return false;
    out[0] /= length;
    out[1] /= length;
    return true;
}

// How stirred up the surface is at the grid point (gx, gz) of layer j:
// most right beside falling water landing there, nothing three and a
// half blocks away.
float stirredAt(const Grid &g, int gx, int gz, int j)
{
    float nearest = 1.0e9f;
    for (int cx = gx - 4; cx < gx + 4; ++cx)
        for (int cz = gz - 4; cz < gz + 4; ++cz)
            for (int l = j; l <= j + 1; ++l)
                if (g.get(cx, l, cz) == WATER &&
                    g.level[Grid::index(cx, l, cz)] == WaterFlow::FALLING)
                {
                    const float dx = static_cast<float>(cx) + 0.5f - static_cast<float>(gx);
                    const float dz = static_cast<float>(cz) + 0.5f - static_cast<float>(gz);
                    const float d = sqrtf(dx * dx + dz * dz);
                    nearest = d < nearest ? d : nearest;
                }
    // (not "near": windows.h defines it as nothing)
    const float closeness = 1.0f - nearest / 3.5f;
    return 0.4f * (closeness < 0.0f ? 0.0f : closeness);
}
} // namespace

void addWaterFaces(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const float top = waterHeight(g, bx, j, bz);
    const bool open = g.get(bx, j + 1, bz) != WATER; // its top is the surface
    // Where it meets the sea it takes the sea's colour; everywhere else,
    // falling or still, it is the same water.
    const int texture = j <= kSeaLayer ? LandTextures::SEA_WATER : LandTextures::WATER;
    std::vector<Vertex> &out = batches[static_cast<size_t>(texture)];
    for (const Face &f : kFaces)
    {
        const int ox = bx + f.normal[0], oy = j + f.normal[1], oz = bz + f.normal[2];
        const int beside = g.get(ox, oy, oz);
        if (oy < kMinY)
            continue;
        float bottom = 0.0f; // the part of a side face that shows, in blocks
        if (f.normal[1] > 0)
        {
            if (beside == WATER)
                continue;
        }
        else if (f.normal[1] < 0)
        {
            if (beside != AIR)
                continue;
        }
        else if (beside == WATER)
        {
            bottom = waterHeight(g, ox, oy, oz);
            if (bottom >= top)
                continue;
        }
        else if (beside != AIR)
            continue;

        const int lx = beside == AIR ? ox : bx, ly = beside == AIR ? oy : j,
                  lz = beside == AIR ? oz : bz;
        Vertex v;
        for (int k = 0; k < 3; ++k)
        {
            v.normal[k] = static_cast<float>(f.normal[k]);
            v.color[k] = 1.0f;
        }
        v.extra[1] = -glowFactor(static_cast<float>(g.warmAt(lx, ly, lz)));
        v.extra[2] = glowFactor(static_cast<float>(g.coolAt(lx, ly, lz)));
        v.extra[3] = skyFactor(static_cast<float>(g.skyAt(lx, ly, lz)));
        for (int c = 0; c < 4; ++c)
        {
            const float y = f.normal[1] > 0
                                ? top
                                : (f.normal[1] < 0 ? 0.0f : (f.corner[c][1] == 1 ? top : bottom));
            // The corners at the open surface bob, and so do those of a
            // side where it meets the open surface of lower water beside
            // it; the others sway, where they touch nothing but water and
            // air (waterMark): by where the corner is alone, not by its
            // face, or a crack opens between two that share it (it did
            // under a fall, over the short part of its side that stands on
            // the pond).
            const int gx = bx + f.corner[c][0], gz = bz + f.corner[c][2];
            const bool meetsLower =
                f.normal[1] == 0 && y == bottom && bottom > 0.0f && g.get(ox, oy + 1, oz) != WATER;
            const bool bob = (open && y == top) || meetsLower;
            const bool sway =
                !bob && swayFree(g, gx, gz, j + (y >= 1.0f ? 1 : 0), y == 0.0f || y >= 1.0f);
            v.extra[0] = waterMark(bob, sway, bob ? stirredAt(g, gx, gz, j) : 0.0f);
            // the surface bends down where it pours over an edge (lipDrop)
            const float drop = bob ? lipDrop(g, gx, gz, j) : 0.0f;
            // Over the edge itself its normal is halfway between up and out,
            // on the surface and on the face it pours down, so the light and
            // the ripples go smoothly round the bend.
            for (int k = 0; k < 3; ++k)
                v.normal[k] = static_cast<float>(f.normal[k]);
            float outward[2];
            if (drop > 0.3f && lipOutward(g, gx, gz, j, outward) &&
                (f.normal[1] > 0 || static_cast<float>(f.normal[0]) * outward[0] +
                                            static_cast<float>(f.normal[2]) * outward[1] >
                                        0.5f))
            {
                const float s = 1.0f / sqrtf(2.0f);
                v.normal[0] = outward[0] * s;
                v.normal[1] = s;
                v.normal[2] = outward[1] * s;
            }
            v.pos[0] = static_cast<float>(bx + f.corner[c][0]) * kBlock;
            v.pos[1] = (static_cast<float>(j) + y - drop) * kBlock;
            v.pos[2] = static_cast<float>(bz + f.corner[c][2]) * kBlock;
            v.uv[0] = f.uv[c][0];
            // side faces show as much of the texture as they are tall
            v.uv[1] = f.normal[1] != 0 ? f.uv[c][1] : 1.0f - y;
            out.push_back(v);
        }
    }
}

void addLavaFaces(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const bool open = g.get(bx, j + 1, bz) == AIR; // its top is the surface
    float fill[2][2];                              // the column's lava at the corners (x, z)
    for (int cx = 0; cx < 2; ++cx)
        for (int cz = 0; cz < 2; ++cz)
            fill[cx][cz] = lavaFill(g, bx, j, bz, bx + cx, bz + cz);
    // the layers its sides take up: its own, and the next where the
    // surface rises into it
    int layers = 1;
    for (int cx = 0; cx < 2; ++cx)
        for (int cz = 0; cz < 2; ++cz)
            layers = open && fill[cx][cz] > static_cast<float>(j + 1) ? 2 : layers;
    const float tint = 0.9f + 0.1f * static_cast<float>(hash(bx * 7 + j, bz, 401u) % 100u) / 100.0f;
    int above = j + 1; // the cell over the column's surface
    while (above < j + 4 && g.get(bx, above, bz) == LAVA)
        ++above;
    Vertex v;
    v.color[0] = v.color[1] = v.color[2] = tint;
    v.extra[0] = blockGlow(LAVA);
    v.extra[1] = 0.0f;
    v.extra[2] = glowFactor(static_cast<float>(g.coolAt(bx, above, bz)));
    v.extra[3] = skyFactor(static_cast<float>(g.skyAt(bx, above, bz)));
    v.foliage = 0.0f;
    for (const Face &f : kFaces)
    {
        const int ox = bx + f.normal[0], oy = j + f.normal[1], oz = bz + f.normal[2];
        const int beside = g.get(ox, oy, oz);
        const int texture = textureOf(LAVA, f.normal[1] > 0 ? 0 : (f.normal[1] < 0 ? 1 : 2));
        std::vector<Vertex> &out = batches[static_cast<size_t>(texture)];
        if (f.normal[1] != 0)
        {
            if (oy < kMinY || beside == LAVA || (g.opaque(ox, oy, oz) && !isLeafBlock(beside)))
                continue;
            for (int k = 0; k < 3; ++k)
                v.normal[k] = static_cast<float>(f.normal[k]);
            if (f.normal[1] > 0 && open)
            {
                // the sloping surface's own normal
                const float slopeX = 0.5f * (fill[1][0] + fill[1][1] - fill[0][0] - fill[0][1]);
                const float slopeZ = 0.5f * (fill[0][1] + fill[1][1] - fill[0][0] - fill[1][0]);
                const float length = sqrtf(slopeX * slopeX + 1.0f + slopeZ * slopeZ);
                v.normal[0] = -slopeX / length;
                v.normal[1] = 1.0f / length;
                v.normal[2] = -slopeZ / length;
            }
            for (int c = 0; c < 4; ++c)
            {
                const float y = f.normal[1] < 0 ? static_cast<float>(j)
                                                : (open ? fill[f.corner[c][0]][f.corner[c][2]]
                                                        : static_cast<float>(j + 1));
                v.pos[0] = static_cast<float>(bx + f.corner[c][0]) * kBlock;
                v.pos[1] = y * kBlock;
                v.pos[2] = static_cast<float>(bz + f.corner[c][2]) * kBlock;
                v.uv[0] = f.uv[c][0];
                v.uv[1] = f.uv[c][1];
                out.push_back(v);
            }
            continue;
        }
        for (int k = 0; k < 3; ++k)
            v.normal[k] = static_cast<float>(f.normal[k]);
        for (int m = j; m < j + layers; ++m)
        {
            const float floorY = static_cast<float>(m);
            // the top cell reaches as high as its surface
            const float ceilY = open && m == j + layers - 1 ? 1e9f : floorY + 1.0f;
            Vertex corners[4];
            for (int c = 0; c < 4; ++c)
            {
                corners[c] = v;
                corners[c].pos[0] = static_cast<float>(bx + f.corner[c][0]) * kBlock;
                corners[c].pos[1] = static_cast<float>(m + f.corner[c][1]) * kBlock;
                corners[c].pos[2] = static_cast<float>(bz + f.corner[c][2]) * kBlock;
                corners[c].uv[0] = f.uv[c][0];
                corners[c].uv[1] = f.uv[c][1];
            }
            // at the upright edges of corners 0 and 1: up to the lava here,
            // from what fills the columns beside the edge (the one this side
            // faces and the one next to it)
            float low[2], high[2];
            bool shows = false;
            for (int e = 0; e < 2; ++e)
            {
                const int gx = bx + f.corner[e][0], gz = bz + f.corner[e][2];
                const int ax = f.normal[0] != 0 ? ox : gx - 1, az = f.normal[0] != 0 ? gz - 1 : oz;
                const int cx = f.normal[0] != 0 ? ox : gx, cz = f.normal[0] != 0 ? gz : oz;
                const float a = filledTo(g, ax, m, az, gx, gz);
                const float b = filledTo(g, cx, m, cz, gx, gz);
                low[e] = a < b ? a : b;
                high[e] = fill[f.corner[e][0]][f.corner[e][2]];
                const float lo = low[e] < floorY ? floorY : (low[e] > ceilY ? ceilY : low[e]);
                const float hi = high[e] < floorY ? floorY : (high[e] > ceilY ? ceilY : high[e]);
                shows = shows || hi - lo > 1e-3f;
            }
            if (!shows)
                continue;
            // (a little under what is beside it, which hides the seam)
            for (float &y : low)
                y -= kLavaSkirt;
            addSidePart(corners, floorY, ceilY, low, high, out);
        }
    }
}

} // namespace Land
