/************************************************************************
     File:        LandSupports.cpp

     Comment:     The wooden trestles the track stands on, planned from the ground
                  under it and dressed for where they stand. See LandWorld.h.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <math.h>
#include <memory>
#include <utility>
#include <vector>

#include "LandScene.h"
#include "BlockMesh.h"
#include "LandGrid.h"
#include "LandMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "OceanWorld.h"
#include "PixelArt.h"

using namespace Land;
using PixelArt::hash;

// Where a post of a trestle stands: the ground under (x, z) below `from`
// height. Water is gone through to its bed and lava stood in; off the island
// the post goes down to the sea bed.
float LandWorld::postGround(float x, float z, float from) const
{
    if (m_footing.top)
        return m_footing.top(x, z, from);
    const int bx = blockOf(x), bz = blockOf(z);
    if (WorldShape::inland(centerOf(bx), centerOf(bz)) <= 0.0f || !m_scenery ||
        !m_scenery->gridReady || !m_scenery->grid.insideColumn(bx, bz))
        return OceanWorld::seaFloor(x, z);
    const Grid &g = m_scenery->grid;
    int j = blockOf(from);
    j = j > g.y1 ? g.y1 : j;
    for (; j >= g.y0; --j)
    {
        const int b = g.get(bx, j, bz);
        if (b != AIR && b != WATER && !isGrowth(b))
            return static_cast<float>(j + 1) * kBlock;
    }
    return OceanWorld::seaFloor(x, z);
}

// The biome at (x, z), or -1 out at sea.
int LandWorld::biomeAt(float x, float z) const
{
    if (m_footing.biome)
        return m_footing.biome(x, z);
    const int bx = blockOf(x), bz = blockOf(z);
    const Grid &g = m_scenery->grid;
    return g.insideColumn(bx, bz) && WorldShape::inland(centerOf(bx), centerOf(bz)) > 0.0f
               ? g.biome[g.column(bx, bz)]
               : -1;
}

// Works out the trestles for a track: one every 13 to 19 units along it,
// wherever it is above the water and well above the ground. Each of the
// two posts finds its own ground, so on a slope neither hangs in the air,
// and a post that would pass through the room of another stretch of track
// below is left out (the other one still stands); so are the cross beams.
void LandWorld::planSupports(const std::vector<float> &path)
{
    m_trestles.clear();
    m_supportPath = path; // (first: a path too short for trestles is kept too)
    const size_t count = path.size() / 3;
    if (count < 4)
        return;
    const float spacing = 16.0f; // along the track, between trestles, on average
    const float lean = 2.0f;     // how far out a tall post's foot may go
    // Is the stretch of track far from sample n (along it) in the way of a
    // vertical post at (x, z) from y0 up to y1?
    auto blocked = [&](size_t n, float x, float z, float y0, float y1) {
        for (size_t k = 0; k < count; ++k)
        {
            const size_t along = k > n ? k - n : n - k;
            if (along < 14 || count - along < 14)
                continue; // this stretch of track itself
            const float dx = path[3 * k] - x, dz = path[3 * k + 2] - z;
            if (dx * dx + dz * dz > 3.4f * 3.4f)
                continue;
            const float ty = path[3 * k + 1];
            if (ty + kTrainAbove > y0 && ty - 0.6f < y1) // the train's room there
                return true;
        }
        for (size_t k = 0; k + 2 < m_supportOthers.size(); k += 3)
        {
            const float dx = m_supportOthers[k] - x, dz = m_supportOthers[k + 2] - z;
            const float ty = m_supportOthers[k + 1];
            if (dx * dx + dz * dz < 3.4f * 3.4f && ty + kTrainAbove > y0 && ty - 0.6f < y1)
                return true;
        }
        return false;
    };
    // not quite evenly: each gap 13 to 19 units, from where it starts
    float travelled = spacing, gap = spacing;
    for (size_t n = 0; n < count; ++n)
    {
        const size_t next = (n + 1) % count;
        float ax = path[3 * next] - path[3 * n], az = path[3 * next + 2] - path[3 * n + 2];
        const float length = sqrtf(ax * ax + az * az);
        if (length > 4.0f)
            continue; // the end of an open line: the next point is its start
        travelled += length;
        if (travelled < gap || length < 1.0e-4f)
            continue;
        const float x = path[3 * n], y = path[3 * n + 1], z = path[3 * n + 2];
        if (y < OceanWorld::waterLevel() + 0.5f)
            continue; // under water the track needs no posts
        travelled = 0.0f;
        gap = spacing - 3.0f + static_cast<float>(hash(blockOf(x), blockOf(z), 690u) % 7u);
        ax /= length;
        az /= length;
        Trestle t;
        t.x = x;
        t.z = z;
        t.yaw = atan2f(ax, az) * 57.29578f;
        t.top = y - 0.2f; // up to the bottom of the sleepers
        bool any = false;
        for (int side = 0; side < 2; ++side)
        {
            const float s = side == 0 ? -1.0f : 1.0f;
            const float centre = postGround(x, z, t.top);
            const float foot = s * (1.5f + fminf((t.top - centre) * 0.06f, lean));
            // local x is (az, -ax) in the world
            const float fx = x + foot * az, fz = z - foot * ax;
            t.foot[side] = foot;
            t.ground[side] = postGround(fx, fz, t.top);
            t.post[side] = t.top - t.ground[side] > 1.2f &&
                           !blocked(n, fx, fz, t.ground[side], t.top) &&
                           !blocked(n, x + 1.3f * s * az, z - 1.3f * s * ax, t.ground[side], t.top);
            any = any || t.post[side];
        }
        if (any)
            m_trestles.push_back(t);
    }
}

namespace
{
// A trestle's own frame: x across the track (to its right), y up (the
// world's height), z along it; (cx, cz) the centre under the track, (c, s)
// the cosine and sine of its yaw, as glRotatef() about +y turned it.
struct TrestleFrame
{
    float cx, cz, c, s;
    float shade; // how light the part being added is: each post and pier its own
    // and its colour on top of that (wet wood with algae on it is greener)
    float tint[3] = {1.0f, 1.0f, 1.0f};
    // the trestle's own lanterns, in its frame: their light falls on the
    // wood round them at night as a lantern's does in the world
    int lamps = 0;
    float lamp[2][3] = {};
    // n: the face's normal, in the frame: a face turned away from a lantern
    // takes none of its light (all faces took it alike, and the far side of
    // a post, out over the sea, glowed with no lantern to be seen)
    float warmAt(const float l[3], const float n[3]) const
    {
        float heat = 0.0f;
        for (int k = 0; k < lamps; ++k)
        {
            const float dx = lamp[k][0] - l[0], dy = lamp[k][1] - l[1], dz = lamp[k][2] - l[2];
            const float d = sqrtf(dx * dx + dy * dy + dz * dz);
            const float facing = d > 1e-3f ? (n[0] * dx + n[1] * dy + n[2] * dz) / d : 1.0f;
            // (falling off fast: the light reached down a whole post and
            // lit it far past where a lantern's light would reach)
            heat += glowFactor(13.0f - 1.4f * d / kBlock) *
                    fminf(fmaxf(facing * 1.5f + 0.2f, 0.0f), 1.0f);
        }
        // (softer than a block's light: a post's long faces have their
        // corners far apart, and the light spread up and down them evenly
        // made a whole post glow like a neon tube)
        return 0.45f * fminf(heat, 1.0f) * fminf(heat, 1.0f);
    }
    void place(const float l[3], float out[3]) const
    {
        out[0] = cx + l[0] * c + l[2] * s;
        out[1] = l[1];
        out[2] = cz - l[0] * s + l[2] * c;
    }
    void turn(const float l[3], float out[3]) const
    {
        out[0] = l[0] * c + l[2] * s;
        out[1] = l[1];
        out[2] = -l[0] * s + l[2] * c;
    }
};

// One quad of a trestle, its corners in the trestle's frame and their
// picture coordinates; lit as the open air (full sky light), and by the
// trestle's own lanterns if it has any (not a plant, whose second extra is
// its sway).
void addTrestleQuad(Batches &batches, int texture, const TrestleFrame &f, const float corner[4][3],
                    const float uv[4][2], const float normal[3], float glow, const float sway[4])
{
    std::vector<Vertex> &out = batches[static_cast<size_t>(texture)];
    float n[3];
    f.turn(normal, n);
    for (int k = 0; k < 4; ++k)
    {
        Vertex v;
        f.place(corner[k], v.pos);
        v.normal[0] = n[0];
        v.normal[1] = n[1];
        v.normal[2] = n[2];
        v.uv[0] = uv[k][0];
        v.uv[1] = uv[k][1];
        v.color[0] = f.shade * f.tint[0];
        v.color[1] = f.shade * f.tint[1];
        v.color[2] = f.shade * f.tint[2];
        v.extra[0] = glow;
        v.extra[1] = sway ? sway[k] : -f.warmAt(corner[k], normal);
        v.foliage = sway ? 1.0f : 0.0f;
        v.extra[2] = 0.0f;
        v.extra[3] = 1.0f;
        out.push_back(v);
    }
}

// A box from lo to hi in the trestle's frame. pictures: for each face (+x,
// -x, +y, -y, +z, -z) the left edge's u, the bottom edge's v, the right
// edge's u and the top edge's v in sixteenths, as addPart() takes them; null
// for the picture at a block's scale, as on the blocks.
void addTrestleBox(Batches &batches, int texture, const TrestleFrame &f, const float lo[3],
                   const float hi[3], float glow, const float (*pictures)[4] = nullptr)
{
    // Most of the island's side pictures do not repeat upwards (their top
    // row has to stay on top), so a box taller than a block is made of
    // boxes a block high at most, each showing its picture whole; drawn as
    // one, the picture's last row was stretched down the rest of it.
    if (!pictures && hi[1] - lo[1] > kBlock + 1e-3f)
    {
        for (float y = hi[1]; y > lo[1] + 1e-3f; y -= kBlock)
        {
            const float pieceLo[3] = {lo[0], fmaxf(lo[1], y - kBlock), lo[2]};
            const float pieceHi[3] = {hi[0], y, hi[2]};
            addTrestleBox(batches, texture, f, pieceLo, pieceHi, glow);
        }
        return;
    }
    const float x0 = lo[0], y0 = lo[1], z0 = lo[2], x1 = hi[0], y1 = hi[1], z1 = hi[2];
    // corners going round each face as seen from outside it, from its
    // bottom left
    const float corners[6][4][3] = {
        {{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}}, // +x
        {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}}, // -x
        {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}}, // +y
        {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}}, // -y
        {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}, // +z
        {{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}}, // -z
    };
    const float normals[6][3] = {{1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                 {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
    const float k = 1.0f / kBlock;
    // the face's width and height, for the picture at a block's scale
    const float sizes[6][2] = {{z1 - z0, y1 - y0}, {z1 - z0, y1 - y0}, {x1 - x0, z1 - z0},
                               {x1 - x0, z1 - z0}, {x1 - x0, y1 - y0}, {x1 - x0, y1 - y0}};
    for (int face = 0; face < 6; ++face)
    {
        float u0, v0, u1, v1; // left, bottom, right, top
        if (pictures)
        {
            u0 = pictures[face][0] / 16.0f;
            v0 = pictures[face][1] / 16.0f;
            u1 = pictures[face][2] / 16.0f;
            v1 = pictures[face][3] / 16.0f;
        }
        else
        {
            u0 = 0.0f;
            u1 = sizes[face][0] * k;
            v0 = sizes[face][1] * k;
            v1 = 0.0f;
        }
        const float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
        addTrestleQuad(batches, texture, f, corners[face], uv, normals[face], glow, nullptr);
    }
}

// A beam of square-ish section from a to b in the trestle's frame, `half`
// across and `deep` front to back, the picture at a block's scale along it:
// the posts, which lean, and the braces, which run aslant.
void addTrestleBeam(Batches &batches, int texture, const TrestleFrame &f, const float a[3],
                    const float b[3], float half, float deep)
{
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const float length = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (length < 1e-4f)
        return;
    // pieces a block long at most, each with its picture whole (as boxes)
    if (length > kBlock + 1e-3f)
    {
        const int pieces = static_cast<int>(ceilf(length / kBlock));
        for (int i = 0; i < pieces; ++i)
        {
            const float t0 = static_cast<float>(i) / static_cast<float>(pieces);
            const float t1 = static_cast<float>(i + 1) / static_cast<float>(pieces);
            const float p0[3] = {a[0] + d[0] * t0, a[1] + d[1] * t0, a[2] + d[2] * t0};
            const float p1[3] = {a[0] + d[0] * t1, a[1] + d[1] * t1, a[2] + d[2] * t1};
            addTrestleBeam(batches, texture, f, p0, p1, half, deep);
        }
        return;
    }
    for (float &x : d)
        x /= length;
    // across: level and square to the beam (x for an upright post);
    // deep: square to both
    float across[3] = {d[2], 0.0f, -d[0]};
    float level = sqrtf(across[0] * across[0] + across[2] * across[2]);
    if (level < 1e-3f)
    {
        across[0] = 1.0f;
        across[2] = 0.0f;
        level = 1.0f;
    }
    across[0] /= level;
    across[2] /= level;
    const float depth[3] = {d[1] * across[2] - d[2] * across[1],
                            d[2] * across[0] - d[0] * across[2],
                            d[0] * across[1] - d[1] * across[0]};
    auto at = [&](const float from[3], float sa, float sd, float out[3]) {
        for (int i = 0; i < 3; ++i)
            out[i] = from[i] + across[i] * half * sa + depth[i] * deep * sd;
    };
    const float k = 1.0f / kBlock;
    const float sides[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}}; // going round
    for (int i = 0; i < 4; ++i)
    {
        const float *p = sides[i], *q = sides[(i + 1) % 4];
        float corner[4][3];
        at(a, p[0], p[1], corner[0]);
        at(a, q[0], q[1], corner[1]);
        at(b, q[0], q[1], corner[2]);
        at(b, p[0], p[1], corner[3]);
        const float width = (i % 2 == 0 ? 2.0f * half : 2.0f * deep) * k;
        const float uv[4][2] = {{0, length * k}, {width, length * k}, {width, 0}, {0, 0}};
        float normal[3];
        for (int c = 0; c < 3; ++c)
            normal[c] = across[c] * (p[0] + q[0]) * 0.5f + depth[c] * (p[1] + q[1]) * 0.5f;
        const float nl =
            sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
        for (float &x : normal)
            x /= nl;
        addTrestleQuad(batches, texture, f, corner, uv, normal, 0.0f, nullptr);
    }
    // the ends
    for (int e = 0; e < 2; ++e)
    {
        const float *end = e == 0 ? a : b;
        float corner[4][3];
        at(end, 1, 1, corner[0]);
        at(end, -1, 1, corner[1]);
        at(end, -1, -1, corner[2]);
        at(end, 1, -1, corner[3]);
        const float uv[4][2] = {
            {0, 0}, {2 * half * k, 0}, {2 * half * k, 2 * deep * k}, {0, 2 * deep * k}};
        float normal[3] = {d[0], d[1], d[2]};
        if (e == 0)
            for (float &x : normal)
                x = -x;
        addTrestleQuad(batches, texture, f, corner, uv, normal, 0.0f, nullptr);
    }
}

// How much of the vine picture goes across one strand (its first two
// strands of leaves), and so how much longer than wide a piece showing the
// picture's whole height is.
const float kVineSlice = 0.25f;
const float kVinePieces = 1.0f / kVineSlice;

// A strand of vines hanging from y down to y - drop at (x, z), about `width`
// across at the top and narrower towards its end. It is two strips of the
// vine picture crossed at right angles, so it shows from every side, and it
// wanders a little from side to side and to and fro on its way down instead
// of hanging as a flat, straight ribbon; the lower it hangs, the more it
// sways, and a long strand swings further. seed: where it hangs, so it looks
// the same every time.
void addTrestleVines(Batches &batches, const TrestleFrame &frame, float x, float y, float z,
                     float drop, float width, unsigned int seed)
{
    // a little darker than the wood beside them, as leaves in the shade of
    // the trestle (lit as brightly they stood out, almost glowing green)
    TrestleFrame f = frame;
    f.shade = frame.shade * 0.72f;
    // The picture's first two strands (a quarter of it across, where the
    // whole picture's thin strands vanished on a narrow strand) across it,
    // in pieces down it with the texels square (the picture does not repeat
    // upwards).
    // (a sway of a tenth of a unit or so: more swung them through the
    // beams and posts beside them)
    const float swing = fminf(0.1f, 0.03f + 0.012f * drop);
    float ox = 0.0f, oz = 0.0f; // where the last piece ended, off (x, z)
    int n = 0;
    for (float top = 0.0f; top < drop - 1e-3f; ++n)
    {
        auto dice = [&](unsigned int k) {
            return static_cast<float>(hash(n, static_cast<int>(k), seed) % 1000u) / 1000.0f;
        };
        const float w = width * (1.0f - 0.45f * top / drop);
        const float piece = kVinePieces * w;
        const float bottom = fminf(drop, top + piece);
        const float v = (bottom - top) / piece;
        float nx = ox + (dice(1) - 0.5f) * 0.35f * w, nz = oz + (dice(2) - 0.5f) * 0.25f * w;
        nx = fmaxf(-0.6f, fminf(0.6f, nx));
        nz = fmaxf(-0.12f, fminf(0.12f, nz));
        const float swayTop = swing * top / drop, swayBottom = swing * bottom / drop;
        const float sway[4] = {swayBottom, swayBottom, swayTop, swayTop}; // bottom corners first
        const float h = 0.5f * w;
        for (int plane = 0; plane < 2; ++plane)
            for (int side = 0; side < 2; ++side)
            {
                const float e = side == 0 ? h : -h;
                // plane 0 faces along z, plane 1 along x
                const float ex = plane == 0 ? e : 0.0f, ez = plane == 1 ? e : 0.0f;
                const float corner[4][3] = {{x + nx - ex, y - bottom, z + nz - ez},
                                            {x + nx + ex, y - bottom, z + nz + ez},
                                            {x + ox + ex, y - top, z + oz + ez},
                                            {x + ox - ex, y - top, z + oz - ez}};
                const float uv[4][2] = {{0, v}, {kVineSlice, v}, {kVineSlice, 0}, {0, 0}};
                const float facing = side == 0 ? 1.0f : -1.0f;
                const float normal[3] = {plane == 1 ? -facing : 0.0f, 0.0f,
                                         plane == 0 ? facing : 0.0f};
                addTrestleQuad(batches, LandTextures::VINES, f, corner, uv, normal, 0.0f, sway);
            }
        ox = nx;
        oz = nz;
        top = bottom;
    }
}

// A clump of leaves over (lo, hi): three to five small blocks of leaves of
// different sizes scattered through it, some hanging lower than others, not
// one box, and as dark as the island's trees in the shade of their own
// leaves. seed: where it is.
void addLeafClump(Batches &batches, int texture, const TrestleFrame &frame, const float lo[3],
                  const float hi[3], unsigned int seed)
{
    TrestleFrame f = frame;
    f.shade = 0.68f;
    const int parts = 3 + static_cast<int>(hash(0, 1, seed) % 3u);
    for (int i = 0; i < parts; ++i)
    {
        float a[3], b[3];
        for (int k = 0; k < 3; ++k)
        {
            const float size = hi[k] - lo[k];
            const float r0 = static_cast<float>(hash(i, 10 + k, seed) % 1000u) / 1000.0f;
            const float r1 = static_cast<float>(hash(i, 20 + k, seed) % 1000u) / 1000.0f;
            // each block takes 30-60 % of the clump each way, somewhere in it
            const float part = size * (0.3f + 0.3f * r0);
            a[k] = lo[k] + (size - part) * r1;
            b[k] = a[k] + part;
        }
        addTrestleBox(batches, texture, f, a, b, 0.0f);
    }
}

// The leaves the vines grow from, by the land round about (-1: out at sea).
int trestleLeavesIn(int biome)
{
    switch (biome)
    {
    case MANGROVE:
        return LandTextures::LEAVES_MANGROVE;
    case ALPINE:
        return LandTextures::LEAVES_SPRUCE;
    case VOLCANO:
    case MESA:
        return LandTextures::LEAVES_AUTUMN;
    default:
        return LandTextures::LEAVES_OAK;
    }
}

// A small plant standing on (x, y, z): its picture twice, crossed, as the
// island draws its plants, `size` high and turned by `turn` (radians); its
// top sways a little in the wind (which also marks it as a plant to the
// lighting, so the sheen of water leaves it alone).
void addTrestlePlant(Batches &batches, int texture, const TrestleFrame &f, float x, float y,
                     float z, float size, float turn)
{
    const float half = 0.5f * size;
    const float sway[4] = {0.0f, 0.0f, 0.03f, 0.03f}; // bottom corners first
    for (int plane = 0; plane < 2; ++plane)
    {
        const float a = turn + 1.5708f * static_cast<float>(plane);
        const float cx = cosf(a), cz = sinf(a);
        for (int side = 0; side < 2; ++side)
        {
            const float e = side == 0 ? half : -half;
            const float corner[4][3] = {{x - cx * e, y, z - cz * e},
                                        {x + cx * e, y, z + cz * e},
                                        {x + cx * e, y + size, z + cz * e},
                                        {x - cx * e, y + size, z - cz * e}};
            const float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
            const float facing = side == 0 ? 1.0f : -1.0f;
            const float normal[3] = {-cz * facing, 0.0f, cx * facing};
            addTrestleQuad(batches, texture, f, corner, uv, normal, 0.0f, sway);
        }
    }
}

// A vine climbing a post from (x0, y0) up to (x1, y1) (the post leans),
// the post `half` across each way from its middle: it winds round it,
// each piece on the next of its four faces, so it climbs in a spiral
// instead of sticking to one face; each piece a little to one side of the
// face, its own width (about `width`), and here and there one left out.
// seed: where the post is, so it looks the same every time.
void addTrestleClimber(Batches &batches, const TrestleFrame &frame, float x0, float y0, float x1,
                       float y1, float half, float width, unsigned int seed)
{
    TrestleFrame f = frame; // darker, as the hanging vines
    f.shade = frame.shade * 0.72f;
    // the picture's first two strands across it, as hanging vines take them
    const float piece = kVinePieces * width * 0.6f;
    const float out = half + 0.02f; // just off the post's faces
    const int start = static_cast<int>(hash(0, 9, seed) % 4u);
    int n = 0;
    for (float a = y0; a < y1 - 1e-3f; a += piece, ++n)
    {
        auto dice = [&](unsigned int k) {
            return static_cast<float>(hash(n, static_cast<int>(k), seed) % 1000u) / 1000.0f;
        };
        if (n > 0 && dice(1) < 0.15f)
            continue;
        // a little overlap with the next piece, round the corner
        const float b = fminf(y1, a + piece * 1.15f);
        const float xa = x0 + (x1 - x0) * (a - y0) / (y1 - y0);
        const float xb = x0 + (x1 - x0) * (b - y0) / (y1 - y0);
        const float h = fminf(0.5f * width * (0.65f + 0.5f * dice(3)), out);
        const float shift = (dice(2) - 0.5f) * 2.0f * fmaxf(out - h, 0.0f);
        const float v = (b - a) / (kVinePieces * 2.0f * h);
        // on this face and round the corner onto the next, so it wraps
        for (int wrap = 0; wrap < 2; ++wrap)
        {
            const int face = (start + n + wrap) % 4; // +z, +x, -z, -x
            const float sign = face < 2 ? 1.0f : -1.0f;
            const bool alongX = face % 2 == 0; // the piece lies along x on a z face
            for (int side = 0; side < 2; ++side)
            {
                const float w = side == 0 ? h : -h;
                float corner[4][3];
                if (alongX)
                {
                    const float z = sign * out;
                    const float c[4][3] = {{xa + shift - w, a, z},
                                           {xa + shift + w, a, z},
                                           {xb + shift + w, b, z},
                                           {xb + shift - w, b, z}};
                    for (int i = 0; i < 4; ++i)
                        for (int k = 0; k < 3; ++k)
                            corner[i][k] = c[i][k];
                }
                else
                {
                    const float c[4][3] = {{xa + sign * out, a, shift - w},
                                           {xa + sign * out, a, shift + w},
                                           {xb + sign * out, b, shift + w},
                                           {xb + sign * out, b, shift - w}};
                    for (int i = 0; i < 4; ++i)
                        for (int k = 0; k < 3; ++k)
                            corner[i][k] = c[i][k];
                }
                const float uv[4][2] = {{0, v}, {kVineSlice, v}, {kVineSlice, 0}, {0, 0}};
                const float facing = side == 0 ? sign : -sign;
                const float normal[3] = {alongX ? 0.0f : facing, 0.0f, alongX ? facing : 0.0f};
                // (a sway too small to see: it marks the leaves as a plant, so the
                // water's sheen and the rain's film leave them alone)
                const float still[4] = {1e-4f, 1e-4f, 1e-4f, 1e-4f};
                addTrestleQuad(batches, LandTextures::VINES, f, corner, uv, normal, 0.0f, still);
            }
        }
    }
}

// A lantern hung on a chain chainLength long under (x, y, z), as
// addLantern() draws one in a block: a glowing body six sixteenths across
// and seven high, a narrower cap.
void addTrestleLantern(Batches &batches, const TrestleFrame &f, float x, float y, float z,
                       float chainLength)
{
    // a third bigger than a lantern in a block: the trestles' lanterns are
    // seen from the train and from across the sea, where one a block's size
    // was a speck at night (the chain stays as thin)
    const float c = kBlock / 16.0f;
    const float u = c * 1.35f;
    const float chain[6][4] = {{0, 16, 3, 0}, {0, 16, 3, 0}, {0, 0, 3, 3},
                               {0, 0, 3, 3},  {0, 16, 3, 0}, {0, 16, 3, 0}};
    const float chainLo[3] = {x - c, y - chainLength, z - c};
    const float chainHi[3] = {x + c, y, z + c};
    addTrestleBox(batches, LandTextures::CHAIN, f, chainLo, chainHi, 0.0f, chain);
    const float capTop = y - chainLength;
    const float cap[6][4] = {{1, 2, 5, 0},   {1, 2, 5, 0}, {1, 10, 5, 14},
                             {1, 10, 5, 14}, {1, 2, 5, 0}, {1, 2, 5, 0}};
    const float capLo[3] = {x - 2 * u, capTop - 2 * u, z - 2 * u};
    const float capHi[3] = {x + 2 * u, capTop, z + 2 * u};
    addTrestleBox(batches, LandTextures::LANTERN_SMALL, f, capLo, capHi, 0.3f, cap);
    const float body[6][4] = {{0, 9, 6, 2},  {0, 9, 6, 2}, {0, 9, 6, 15},
                              {0, 9, 6, 15}, {0, 9, 6, 2}, {0, 9, 6, 2}};
    const float bodyLo[3] = {x - 3 * u, capTop - 9 * u, z - 3 * u};
    const float bodyHi[3] = {x + 3 * u, capTop - 2 * u, z + 3 * u};
    addTrestleBox(batches, LandTextures::LANTERN_SMALL, f, bodyLo, bodyHi, 1.0f, body);
}

// Where the land's own dressing grows: in clusters along the track with bare
// stretches between them (a smooth noise over the trestles, about half of
// them), so it thickens and thins as plants do and leaves room, instead of a
// little on every one.
bool clustered(size_t n)
{
    const float at = static_cast<float>(n) / 3.0f;
    const int i = static_cast<int>(floorf(at));
    const float k = at - static_cast<float>(i);
    const float a = static_cast<float>(hash(i, 0, 731u) % 1000u) / 1000.0f;
    const float b = static_cast<float>(hash(i + 1, 0, 731u) % 1000u) / 1000.0f;
    return a + (b - a) * k * k * (3.0f - 2.0f * k) > 0.5f;
}

// A number from 0 to 1 that is always the same for this place and seed.
float dice(int px, int pz, int seed)
{
    return static_cast<float>(hash(px, pz, static_cast<unsigned int>(seed)) % 1000u) / 1000.0f;
}

// Where the jungle and the swamp grow over everything.
bool isOvergrown(int biome)
{
    return biome == MANGROVE || biome == BAMBOO_JUNGLE;
}

// The wood of the posts and the planks of the beams.
struct Timber
{
    int wood, planks;
};

Timber timberIn(int biome)
{
    namespace T = LandTextures;
    switch (biome)
    {
    case ALPINE:
        return {T::SPRUCE_SIDE, T::SPRUCE_PLANKS};
    case MANGROVE:
        return {T::MANGROVE_SIDE, T::SPRUCE_PLANKS};
    case BAMBOO_JUNGLE:
    case VOLCANO:
    case MESA:
        return {T::DARK_OAK_SIDE, T::SPRUCE_PLANKS};
    default:
        return {T::OAK_SIDE, T::PLANKS};
    }
}
} // namespace

// The trestles in runs: a run is a stretch of track up in the air, the
// trestles along it no more than 25 apart. Its two ends, where the track
// leaves the ground and comes back to it, are the bridgeheads.
struct LandWorld::TrestleRuns
{
    const std::vector<Trestle> &all;
    float water;
    std::vector<int> runIndex, runLength;
    int sinceLit = 1000; // trestles since the last lit one
    bool turn = false;   // which side the next single lantern hangs on

    TrestleRuns(const std::vector<Trestle> &trestles, float waterLevel);
    bool overSea(size_t n) const
    {
        return fmaxf(all[n].ground[0], all[n].ground[1]) < water;
    }
    bool bridgehead(size_t n) const;
    void wantLanterns(size_t n, bool lit[2]);
};

LandWorld::TrestleRuns::TrestleRuns(const std::vector<Trestle> &trestles, float waterLevel)
    : all(trestles), water(waterLevel), runIndex(trestles.size(), 0), runLength(trestles.size(), 1)
{
    for (size_t n = 0; n < all.size();)
    {
        size_t end = n + 1;
        while (end < all.size())
        {
            const float dx = all[end].x - all[end - 1].x;
            const float dz = all[end].z - all[end - 1].z;
            if (dx * dx + dz * dz > 25.0f * 25.0f)
                break;
            ++end;
        }
        for (size_t k = n; k < end; ++k)
        {
            runIndex[k] = static_cast<int>(k - n);
            runLength[k] = static_cast<int>(end - n);
        }
        n = end;
    }
}

// The two ends of a run, and where it goes out over the sea or comes back
// over land: where the bridge meets the shore.
bool LandWorld::TrestleRuns::bridgehead(size_t n) const
{
    if (runLength[n] < 3)
        return false;
    if (runIndex[n] == 0 || runIndex[n] == runLength[n] - 1)
        return true;
    return overSea(n) != overSea(n - 1) || overSea(n) != overSea(n + 1);
}

// Which sides of a trestle want a lantern: where they have a reason to be, a
// pair where the track leaves the ground or comes back to it, one where the
// bridge meets the shore, and along a long span one every seventh trestle,
// on the two sides in turn, so the lights mark the way across at night with
// dark between them. Never two lit trestles within five of each other but at
// the ends of a run (a coast the track runs along goes in and out under it,
// and each crossing was a bridgehead: a lantern on every trestle there).
// None on a short run, nor where a post is too short for one to hang clear
// of the ground.
void LandWorld::TrestleRuns::wantLanterns(size_t n, bool lit[2])
{
    lit[0] = lit[1] = false;
    const int ri = runIndex[n], rl = runLength[n];
    if (ri == 0)
        sinceLit = 1000;
    if (rl >= 3 && (ri == 0 || ri == rl - 1))
        lit[0] = lit[1] = true;
    else if ((bridgehead(n) && sinceLit >= 5) || (rl >= 8 && sinceLit >= 7))
    {
        lit[turn ? 1 : 0] = true;
        turn = !turn;
    }
}

// One trestle being dressed: what it is like where it stands, and the parts
// of it, each adding its boxes to `batches`.
struct LandWorld::DressedTrestle
{
    const LandWorld &land;
    BlockMesh::Batches &batches;
    const Trestle &t;
    size_t n; // which trestle it is
    float water;
    int px, pz; // where its dice are thrown from
    int biome;  // -1 out at sea
    int wood, planks;
    bool overgrown, snowy;
    bool both;  // it has both posts
    float post; // half as thick as a post is
    TrestleFrame f;
    float footY[2], baseY[2];
    bool lit[2] = {false, false};
    float chainOf[2] = {0.0f, 0.0f};
    std::vector<float> levels; // the cap's and the cross beams' heights

    DressedTrestle(const LandWorld &world, BlockMesh::Batches &out, size_t which, float waterLevel);
    float roll(int k) const
    {
        return dice(px, pz, 700 + k);
    }
    // where the middle of a post is, across the track, at height h
    float postX(int side, float h) const
    {
        const float topX = side == 0 ? -1.3f : 1.3f;
        const float ground = t.ground[side];
        return t.foot[side] + (topX - t.foot[side]) * (h - ground) / (t.top - ground);
    }
    void hangLanterns(TrestleRuns &runs);
    void addPosts();
    void addSoakedPost(int side, const float top[3], float dry);
    void addCap();
    void addBeams();
    void addKneeBraces();
    void addVines(Batches &plants);
    void addClimbers(Batches &plants);
    void addPlants(Batches &plants);
};

LandWorld::DressedTrestle::DressedTrestle(const LandWorld &world, BlockMesh::Batches &out,
                                          size_t which, float waterLevel)
    : land(world), batches(out), t(world.m_trestles[which]), n(which), water(waterLevel),
      px(static_cast<int>(floorf(t.x * 2.0f))), pz(static_cast<int>(floorf(t.z * 2.0f))),
      biome(world.biomeAt(t.x, t.z)), wood(timberIn(biome).wood), planks(timberIn(biome).planks),
      overgrown(isOvergrown(biome)), snowy(biome == ALPINE), both(t.post[0] && t.post[1]),
      post(0.25f + 0.07f * roll(1)),
      f{t.x, t.z, cosf(t.yaw / 57.29578f), sinf(t.yaw / 57.29578f), 0.95f}
{
    // Where each post goes into the ground or the sea bed (a little below
    // it, so no gap shows on a slope), and the ground or the water at its
    // foot: what a lantern hangs clear of, what the beams stop above and
    // where a climbing vine starts. No stone round the posts: footings
    // turned to the track in a world of blocks looked put on.
    for (int side = 0; side < 2; ++side)
    {
        footY[side] = t.ground[side] - 0.6f;
        baseY[side] = fmaxf(t.ground[side], water);
    }
}

// Hangs the lanterns that `runs` wants here and there is room for.
void LandWorld::DressedTrestle::hangLanterns(TrestleRuns &runs)
{
    runs.wantLanterns(n, lit);
    for (int side = 0; side < 2; ++side)
    {
        // (room under the cap for the lantern, 1.9 tall, on its shortest
        // chain, and half a unit clear of the ground or the water)
        lit[side] = lit[side] && t.post[side] && t.top - 0.5f - baseY[side] > 2.7f;
        if (!lit[side])
            continue;
        chainOf[side] = fminf(0.3f + 0.9f * roll(44 + side), t.top - 0.5f - baseY[side] - 2.4f);
        const float at[3] = {side == 0 ? -2.3f : 2.3f, t.top - 0.5f - chainOf[side] - 1.0f, 0.0f};
        for (int k = 0; k < 3; ++k)
            f.lamp[f.lamps][k] = at[k];
        ++f.lamps;
    }
    runs.sinceLit = lit[0] || lit[1] ? 0 : runs.sinceLit + 1;
}

// The posts, leaning in from the ground to the cap.
void LandWorld::DressedTrestle::addPosts()
{
    for (int side = 0; side < 2; ++side)
    {
        if (!t.post[side])
            continue;
        const float dry = 0.84f + 0.14f * roll(30 + side);
        const float a[3] = {postX(side, footY[side]), footY[side], 0.0f};
        const float b[3] = {side == 0 ? -1.3f : 1.3f, t.top - 0.45f, 0.0f};
        if (t.ground[side] < water)
        {
            addSoakedPost(side, b, dry);
            continue;
        }
        f.shade = dry;
        addTrestleBeam(batches, wood, f, a, b, post, post);
    }
}

// Standing in the water, the post is soaked: dark and green with algae under
// the surface and a little above it where the waves wash over it, drying in
// a band above that and dry further up.
void LandWorld::DressedTrestle::addSoakedPost(int side, const float top[3], float dry)
{
    const float wet = water + 0.5f + 0.4f * roll(34 + side);
    const float damp = wet + 0.45f + 0.25f * roll(36 + side);
    // In bands up the post, all of them the post itself (nothing
    // stands proud of it): soaked under the water, a dark line of
    // scum and weed at the surface, soaked again up to where the
    // waves reach, a thin pale tide mark there, then drying in three
    // steps and dry.
    struct Band
    {
        float top, shade, r, g, b;
    };
    const float dryHeight = damp - wet;
    const Band bands[] = {
        {water - 0.05f, 0.45f, 0.84f, 0.98f, 0.82f},
        {water + 0.1f, 0.33f, 0.8f, 1.0f, 0.7f},
        {wet - 0.03f, 0.45f, 0.84f, 0.98f, 0.82f},
        {wet + 0.03f, 0.8f, 1.0f, 0.97f, 0.88f},
        {wet + 0.03f + dryHeight / 3.0f, 0.6f, 0.9f, 0.99f, 0.87f},
        {wet + 0.03f + dryHeight * 2.0f / 3.0f, 0.76f, 0.95f, 0.99f, 0.92f},
        {damp, 0.92f, 0.98f, 1.0f, 0.97f},
    };
    float from = footY[side];
    for (const Band &band : bands)
    {
        if (band.top <= from + 1e-3f)
            continue;
        const float lo[3] = {postX(side, from), from, 0.0f};
        const float hi[3] = {postX(side, band.top), band.top, 0.0f};
        f.shade = dry * band.shade;
        f.tint[0] = band.r;
        f.tint[1] = band.g;
        f.tint[2] = band.b;
        addTrestleBeam(batches, wood, f, lo, hi, post, post);
        from = band.top;
    }
    f.shade = dry;
    f.tint[0] = f.tint[1] = f.tint[2] = 1.0f;
    const float d[3] = {postX(side, from), from, 0.0f};
    addTrestleBeam(batches, wood, f, d, top, post, post);
}

// The cap under the sleepers, reaching out over a lantern, and the lanterns.
void LandWorld::DressedTrestle::addCap()
{
    f.shade = 0.88f + 0.1f * roll(43);
    {
        const float lo[3] = {lit[0] ? -2.65f : -1.9f, t.top - 0.5f, -0.32f};
        const float hi[3] = {lit[1] ? 2.65f : 1.9f, t.top, 0.32f};
        addTrestleBox(batches, planks, f, lo, hi, 0.0f);
    }
    f.shade = 0.95f;
    {
        // (the lantern lights what is round it, not itself)
        TrestleFrame own = f;
        own.lamps = 0;
        for (int side = 0; side < 2; ++side)
            if (lit[side])
                addTrestleLantern(batches, own, side == 0 ? -2.3f : 2.3f, t.top - 0.5f, 0.0f,
                                  chainOf[side]);
    }
}

// Cross beams down to above the higher ground or the water, and between each
// two a single brace, turning each way in turn (a zigzag up the trestle)
void LandWorld::DressedTrestle::addBeams()
{
    f.shade = 0.86f + 0.1f * roll(50);
    levels = {t.top - 0.5f};
    if (both)
    {
        const float low = fmaxf(baseY[0], baseY[1]) + 1.0f;
        const float step = 5.0f + 1.5f * roll(51);
        for (float h = t.top - 0.5f - step; h > low; h -= step)
            levels.push_back(h);
        for (size_t i = 1; i < levels.size(); ++i)
        {
            const float h = levels[i];
            const float lo[3] = {postX(0, h) - post, h - 0.4f, -0.2f};
            const float hi[3] = {postX(1, h) + post, h, 0.2f};
            addTrestleBox(batches, planks, f, lo, hi, 0.0f);
            if (snowy)
            {
                const float snowLo[3] = {lo[0], h, -0.22f};
                const float snowHi[3] = {hi[0], h + 0.08f, 0.22f};
                addTrestleBox(batches, LandTextures::SNOW, f, snowLo, snowHi, 0.0f);
            }
        }
        // ... and the last one from the lowest beam (or the cap, on a
        // low trestle) down to just above the ground or the water, so no
        // trestle stands on two bare legs
        const float bottom = low - 0.4f;
        for (size_t i = 0; i < levels.size(); ++i)
        {
            const float up = levels[i] - 0.2f;
            const float down = i + 1 < levels.size() ? levels[i + 1] - 0.2f : bottom;
            if (up - down < 1.8f)
                continue;
            // in the posts' own plane and narrower than them, its ends
            // inside them, so it does not stand out from the posts' faces
            // seen from the side (in front of them it stuck out)
            const int k = static_cast<int>(i % 2);
            const float a[3] = {postX(k, up), up, 0.0f};
            const float b[3] = {postX(1 - k, down), down, 0.0f};
            addTrestleBeam(batches, planks, f, a, b, 0.6f * post, 0.07f);
        }
    }
}

// Knee braces from the post up to the cap where there is only one.
void LandWorld::DressedTrestle::addKneeBraces()
{
    if (both)
        return;
    for (int side = 0; side < 2; ++side)
    {
        if (!t.post[side] || t.top - baseY[side] < 3.0f)
            continue;
        const float in = side == 0 ? 1.0f : -1.0f;
        const float h = t.top - 0.5f;
        const float a[3] = {postX(side, h - 1.8f), h - 1.8f, 0.0f};
        const float b[3] = {postX(side, h) + in * 1.2f, h - 0.1f, 0.0f};
        addTrestleBeam(batches, planks, f, a, b, 0.55f * post, 0.07f);
    }
}

// Vines, here and there, where the jungle and the swamp grow over
// everything: hanging from the cap and the cross beams, mostly short, now
// and then climbing a post from the ground or the water. None reaches the
// ground, the water or a stretch of track below. Only there: elsewhere each
// land dresses its trestles its own way (addPlants()).
void LandWorld::DressedTrestle::addVines(Batches &plants)
{
    const int leafTexture = trestleLeavesIn(biome);
    const int strands = 1 + static_cast<int>(roll(61) * 3.0f);
    for (int k = 0; k < strands; ++k)
    {
        // between the posts (they lean out below, so it stays clear of
        // them), on the face of the beams away from the braces, so a
        // strand swaying in the wind goes through neither
        const float x = -0.7f + 1.4f * roll(62 + k);
        const size_t at = static_cast<size_t>(roll(72 + k) * static_cast<float>(levels.size()));
        // (no std::min here: <windows.h> makes min a macro in this file)
        const float level = levels[at < levels.size() ? at : levels.size() - 1];
        const float y = level - 0.45f;
        const float z = -0.5f;
        // the leaves grown over the beam that the strands hang from
        // (only where the jungle and the swamp grow over everything:
        // elsewhere a clump on a bare beam looked stuck on)
        if (roll(242 + k) < 0.85f)
        {
            const float hx = 0.5f + 0.7f * roll(252 + k);
            // (over the face the strands hang from)
            const float lo[3] = {x - hx, level - 0.62f - 0.2f * roll(262 + k), -0.66f};
            const float hi[3] = {x + hx, fminf(level + 0.16f, t.top - 0.36f), 0.3f};
            addLeafClump(batches, leafTexture, f, lo, hi, hash(px * 3 + k, pz, 790u));
        }
        // a bunch: one, two or three strands side by side, each its
        // own length and width
        const int bunch = roll(92 + k) < 0.2f ? 2 : 1;
        for (int b = 0; b < bunch; ++b)
        {
            const float r = roll(102 + 10 * k + b);
            const float drop = 0.6f + 3.4f * r * r;
            const float width = 0.3f + 0.5f * roll(152 + 10 * k + b);
            const float sx = fmaxf(-0.85f, fminf(0.85f, x + (static_cast<float>(b) -
                                                             0.5f * static_cast<float>(bunch - 1)) *
                                                                (0.25f + 0.25f * roll(202 + k))));
            const float from[3] = {sx, y, z};
            float hung[3];
            f.place(from, hung);
            const float most = land.vineRoom(hung);
            if (most >= 0.4f)
                addTrestleVines(plants, f, sx, y, z, fminf(drop, most), width,
                                hash(px * 13 + k, pz * 7 + b, 780u));
        }
    }
}

// Vines climbing the posts from the ground or the water, part of the way up
// or nearly to the cap; in the jungle up both.
void LandWorld::DressedTrestle::addClimbers(Batches &plants)
{
    for (int side = 0; side < 2; ++side)
    {
        if (!t.post[side] || roll(232 + side) >= 0.3f)
            continue;
        const float y0 = baseY[side];
        const float tall = t.top - 0.6f - y0;
        const float y1 = y0 + tall * (0.2f + 0.35f * roll(234 + side));
        if (y1 > y0 + 0.5f)
        {
            addTrestleClimber(plants, f, postX(side, y0), y0, postX(side, y1), y1, post,
                              post * (1.0f + 0.5f * roll(238 + side)),
                              hash(px, pz, 760u + static_cast<unsigned int>(side)));
        }
    }
}

// Elsewhere each land dresses its trestles its own way: grass and flowers
// round the posts' feet in the meadows, ferns on the crags, dead bushes in
// the badlands and by the volcano; in the snow, the snow on the beams is
// enough (icicles were too small to be seen from the train). Out at sea the
// posts are soaked (above).
void LandWorld::DressedTrestle::addPlants(Batches &plants)
{
    namespace T = LandTextures;
    f.shade = 0.92f;
    if ((biome == MEADOW || biome == CRAG || biome == MESA || biome == VOLCANO) && clustered(n))
    {
        const float chance = biome == MEADOW ? 0.85f : 0.7f;
        for (int side = 0; side < 2; ++side)
        {
            if (!t.post[side] || t.ground[side] < water + 0.2f || roll(340 + side) >= chance)
                continue;
            const float ground = t.ground[side];
            const float foot = postX(side, ground);
            const int count = biome == MEADOW ? 2 + static_cast<int>(roll(342 + side) * 3.0f)
                                              : 1 + (roll(342 + side) < 0.4f ? 1 : 0);
            for (int k = 0; k < count; ++k)
            {
                const int c = 350 + 20 * side + k;
                float dx = (roll(c) - 0.5f) * 1.6f, dz = (roll(c + 5) - 0.5f) * 1.6f;
                // not inside the post
                if (fabsf(dx) < post + 0.15f && fabsf(dz) < post + 0.15f)
                    dx = (dx < 0.0f ? -1.0f : 1.0f) * (post + 0.15f + 0.2f * roll(c + 9));
                int texture = T::TALL_GRASS;
                float size = 1.2f + 0.6f * roll(c + 11);
                if (biome == MEADOW)
                {
                    const float pick = roll(c + 13);
                    if (pick > 0.5f)
                    {
                        static const int kFlowers[5] = {T::POPPY, T::DANDELION, T::CORNFLOWER,
                                                        T::OXEYE, T::ALLIUM};
                        texture = kFlowers[static_cast<int>(roll(c + 15) * 4.99f)];
                        size = 1.0f + 0.4f * roll(c + 11);
                    }
                }
                else if (biome == CRAG)
                    texture = T::FERN;
                else
                {
                    texture = T::DEAD_BUSH;
                    size = 1.0f + 0.5f * roll(c + 11);
                }
                addTrestlePlant(plants, texture, f, foot + dx, ground, dz, size,
                                3.1416f * roll(c + 17));
            }
        }
    }
}

// Where the track is up in the air, vines hanging from the ends of the
// sleepers here and there, long and short, more where more grows round
// about; none reaching the ground, the water or the track below. (Leaves
// grown over the sleepers' ends stood out beside the track.) None along a
// path too short to stand trestles on, as in planSupports().
void LandWorld::addSleeperVines(BlockMesh::Batches &batches) const
{
    const size_t points = m_supportPath.size() / 3 >= 4 ? m_supportPath.size() / 3 : 0;
    for (size_t n = 0; n + 1 < points; n += 2)
    {
        const float x = m_supportPath[3 * n], y = m_supportPath[3 * n + 1],
                    z = m_supportPath[3 * n + 2];
        const int px = static_cast<int>(floorf(x * 2.0f)), pz = static_cast<int>(floorf(z * 2.0f));
        auto roll = [&](int k) { return dice(px, pz, 900 + k); };
        const bool overgrown = isOvergrown(biomeAt(x, z));
        if (!overgrown || roll(0) >= 0.12f) // only where the jungle and the swamp grow
            continue;
        const float dx = m_supportPath[3 * (n + 1)] - x, dz = m_supportPath[3 * (n + 1) + 2] - z;
        const float along = sqrtf(dx * dx + dz * dz);
        if (along < 1e-4f)
            continue;
        // a frame with x along the track and z across it, so the strands
        // hang off one end of a sleeper
        const float c = dz / along, s = dx / along; // across is (c, -s) in the world
        const TrestleFrame f = {x, z, s, -c, 0.95f};
        const float out = roll(2) < 0.5f ? 1.0f : -1.0f;
        const float under = y - 0.18f; // the sleepers' underside
        const int strands = 1;
        for (int k = 0; k < strands; ++k)
        {
            const float r = roll(10 + k);
            const float drop = 0.5f + 3.0f * r * r;
            const float sx = (roll(20 + k) - 0.5f) * 0.8f;
            const float across = out * (1.8f + 0.1f * roll(30 + k));
            const float from[3] = {sx, under, across};
            float hung[3];
            f.place(from, hung);
            const float most = vineRoom(hung);
            if (most >= 0.4f)
                addTrestleVines(batches, f, sx, under, across, fminf(drop, most),
                                0.3f + 0.5f * roll(40 + k), hash(px + k, pz, 910u));
        }
    }
}

// How far a vine hanging from `at` may reach down: to a little above the
// ground or the water, and nowhere near a stretch of track further down (a
// train goes over it, about six high).
float LandWorld::vineRoom(const float at[3]) const
{
    const float y = at[1];
    float most = y - (fmaxf(postGround(at[0], at[2], y), OceanWorld::waterLevel()) + 0.6f);
    for (size_t i = 0; i + 2 < m_supportPath.size(); i += 3)
    {
        const float px = m_supportPath[i], py = m_supportPath[i + 1], pz = m_supportPath[i + 2];
        if (py < y - 1.0f && fabsf(px - at[0]) < 3.0f && fabsf(pz - at[2]) < 3.0f)
            most = fminf(most, y - (py + 6.0f));
    }
    return most;
}

// The trestles' mesh, made from m_trestles. Each is dressed for where it
// stands, and no two alike: the posts are of the wood that grows round it
// (spruce in the snow, mangrove in the swamp, dark timber by the volcano, in
// the badlands and the bamboo hills, oak elsewhere), each a shade lighter or
// darker, under a cap of planks; cross beams with a single brace between
// each two, turning each way in turn (knee braces where there is only one
// post); the posts going straight into the ground or the sea bed, and snow
// on the beams in the mountains; lanterns on chains of different lengths
// here and there (never two trestles running, sometimes one on each side);
// vines grown over most of them as over a jungle tree, hanging from the
// beams in threads and curtains of all lengths and climbing the posts, a lot
// in the swamp and the bamboo hills; and vines hanging off the ends of the
// sleepers here and there where the track is up in the air. The dice are
// thrown from where each trestle or stretch of track is, so it looks the
// same every time, and editing the track elsewhere does not change it.
BlockMesh::Batches LandWorld::supportBatches(BlockMesh::Batches *plants) const
{
    Batches batches(LandTextures::TEXTURE_COUNT);
    // Vulkan bends these for rays and motion vectors. OpenGL draws one mesh.
    auto &swaying = plants ? *plants : batches;
    const float water = OceanWorld::waterLevel();
    TrestleRuns runs(m_trestles, water);
    for (size_t n = 0; n < m_trestles.size(); ++n)
    {
        DressedTrestle trestle(*this, batches, n, water);
        trestle.hangLanterns(runs);
        trestle.addPosts();
        trestle.addCap();
        trestle.addBeams();
        trestle.addKneeBraces();
        if (trestle.overgrown && clustered(n) && trestle.roll(60) < 0.8f)
        {
            trestle.addVines(swaying);
            trestle.addClimbers(swaying);
        }
        trestle.addPlants(swaying);
    }
    addSleeperVines(swaying);
    return batches;
}

bool LandWorld::supportsPacked(const std::vector<float> &path, PackedChunk &out,
                               const std::vector<float> &others)
{
    if (!m_footing.top && (!m_scenery || !m_scenery->gridReady))
        return false;
    m_supportOthers = others;
    planSupports(path);
    m_supportOthers.clear();
    if (m_supports)
        m_supports->built = false; // drawSupports() builds its own again
    std::vector<unsigned int> numbers(LandTextures::TEXTURE_COUNT);
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        numbers[static_cast<size_t>(t)] = static_cast<unsigned int>(t);
    PackedChunk packed;
    Batches plants(LandTextures::TEXTURE_COUNT);
    packed.solid = BlockMesh::pack(supportBatches(&plants), numbers, landMaterials());
    packed.plant = BlockMesh::pack(plants, numbers, landMaterials());
    // A low stretch can have vines hanging from the sleepers but no posts.
    const auto &first = packed.solid.memory.empty() ? packed.plant.memory : packed.solid.memory;
    if (first.empty())
        return false;
    // the box round them, for culling
    for (int k = 0; k < 3; ++k)
        packed.lo[k] = packed.hi[k] = first.front().pos[k];
    for (const auto *mesh : {&packed.solid, &packed.plant})
        for (const BlockMesh::PackedVertex &v : mesh->memory)
            for (int k = 0; k < 3; ++k)
            {
                packed.lo[k] = fminf(packed.lo[k], v.pos[k]);
                packed.hi[k] = fmaxf(packed.hi[k], v.pos[k]);
            }
    out = std::move(packed);
    return true;
}

void LandWorld::drawSupports(const std::vector<float> &path, bool shadowPass)
{
    if (!m_scenery || !m_scenery->built || m_textures.empty())
        return;
    if (!m_supports)
        m_supports = std::make_unique<Supports>();
    if (path != m_supportPath)
    {
        planSupports(path);
        m_supports->built = false;
    }
    if (!m_supports->built)
    {
        m_supports->arena.release();
        m_supports->mesh = m_supports->arena.compile(supportBatches(), m_textures, landMaterials());
        m_supports->built = true;
    }

    // drawn alike into the shadow maps: the vines' cut-out needs the texture
    // there too
    (void)shadowPass;
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    // the vines are cut out: by the fixed pipeline here, by the shader itself
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program == 0)
    {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f);
    }
    m_supports->arena.draw({&m_supports->mesh});
    setGlow(0.0f);
    glPopAttrib();
}
