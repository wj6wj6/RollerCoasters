/************************************************************************
     File:        LandMesh.cpp

     Comment:     The faces of the island's blocks, plants, fences, steps, lanterns
                  and snow. See LandMesh.h.

*************************************************************************/

#include <math.h>
#include <vector>

#include "LandMesh.h"
#include "LandGrid.h"
#include "LandTextures.h"
#include "Materials.h"
#include "PixelArt.h"

namespace Land
{

using PixelArt::hash;

const std::vector<float> &landMaterials()
{
    static const std::vector<float> tags = [] {
        using namespace Materials;
        std::vector<float> t(LandTextures::TEXTURE_COUNT, 0.0f);
        t[LandTextures::ORE_IRON] = tag(Iron, Mask::Colourful);
        t[LandTextures::ORE_GOLD] = tag(Gold, Mask::Colourful);
        t[LandTextures::ORE_DIAMOND] = tag(Gem, Mask::Colourful);
        t[LandTextures::CRYSTAL] = tag(Gem);
        t[LandTextures::WINDOW] = tag(Glass);
        t[LandTextures::ICE] = tag(Ice);
        t[LandTextures::SNOW] = tag(Snow);
        t[LandTextures::SNOW_SIDE] = tag(Snow, Mask::Bright);
        t[LandTextures::LAVA] = tag(Lava);
        t[LandTextures::MAGMA] = tag(Lava);
        t[LandTextures::LANTERN_SMALL] = tag(Iron, Mask::Dull); // the frame, not the glass
        t[LandTextures::CHAIN] = tag(Iron);
        t[LandTextures::GOLD_BLOCK] = tag(Gold);
        t[LandTextures::IRON_BLOCK] = tag(Iron);
        t[LandTextures::DIAMOND_BLOCK] = tag(Gem);
        return t;
    }();
    return tags;
}

float skyFactor(float level)
{
    return powf(0.8f, 15.0f - level);
}

float glowFactor(float level)
{
    return level <= 0.0f ? 0.0f : powf(0.7f, 14.0f - level);
}

void addBlockFaces(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const int b = g.get(bx, j, bz);
    const float tint = 0.9f + 0.1f * static_cast<float>(hash(bx * 7 + j, bz, 401u) % 100u) / 100.0f;
    for (const Face &f : kFaces)
    {
        const int ox = bx + f.normal[0], oy = j + f.normal[1], oz = bz + f.normal[2];
        // Water and glass are see-through, and leaves have holes: a block
        // shows its face behind them.
        const int beside = g.get(ox, oy, oz);
        // lava whose surface runs below the top of the cell beside it shows
        // the side of the block there above it: from its surface (a little
        // under it, where the lava hides the seam) up, cut at exactly the
        // line the lava's faces meet it along
        bool lowLava = false;
        float lavaLine[2] = {0.0f, 0.0f}; // at corners 0 and 1's upright edges
        if (beside == LAVA && f.normal[1] == 0)
        {
            for (int e = 0; e < 2; ++e)
                lavaLine[e] = lavaFill(g, ox, oy, oz, bx + f.corner[e][0], bz + f.corner[e][2]);
            const float top = static_cast<float>(j + 1);
            if (lavaLine[0] >= top && lavaLine[1] >= top)
                continue; // all under the lava
            lowLava = true;
            for (float &y : lavaLine)
                y -= kLavaSkirt;
        }
        if (g.opaque(ox, oy, oz) && !isLeafBlock(beside) && !lowLava)
            continue;
        // between two leaf blocks one face does for both sides (faces are
        // not culled), so they do not flicker over each other
        if (isLeafBlock(b) && isLeafBlock(beside) && f.normal[0] + f.normal[1] + f.normal[2] < 0)
            continue;
        if (oy < kMinY)
            continue; // the underside of the island
        int axisA = 0, axisB = 0;
        if (f.normal[0] != 0)
        {
            axisA = 1;
            axisB = 2;
        }
        else if (f.normal[1] != 0)
        {
            axisA = 0;
            axisB = 2;
        }
        else
        {
            axisA = 0;
            axisB = 1;
        }
        const int texture = textureOf(b, f.normal[1] > 0 ? 0 : (f.normal[1] < 0 ? 1 : 2));
        Vertex corners[4];
        for (int c = 0; c < 4; ++c)
        {
            int da[3] = {0, 0, 0};
            int db[3] = {0, 0, 0};
            da[axisA] = f.corner[c][axisA] == 1 ? 1 : -1;
            db[axisB] = f.corner[c][axisB] == 1 ? 1 : -1;
            const bool sideA = g.opaque(ox + da[0], oy + da[1], oz + da[2]);
            const bool sideB = g.opaque(ox + db[0], oy + db[1], oz + db[2]);
            const bool corner =
                g.opaque(ox + da[0] + db[0], oy + da[1] + db[1], oz + da[2] + db[2]);
            const int open =
                (sideA && sideB) ? 0 : 3 - (sideA ? 1 : 0) - (sideB ? 1 : 0) - (corner ? 1 : 0);
            const float ao[4] = {0.5f, 0.66f, 0.82f, 1.0f};

            // Smooth light: average the open cells around this corner.
            float sky = static_cast<float>(g.skyAt(ox, oy, oz));
            float warm = static_cast<float>(g.warmAt(ox, oy, oz));
            float cool = static_cast<float>(g.coolAt(ox, oy, oz));
            float count = 1.0f;
            const int samples[3][3] = {
                {ox + da[0], oy + da[1], oz + da[2]},
                {ox + db[0], oy + db[1], oz + db[2]},
                {ox + da[0] + db[0], oy + da[1] + db[1], oz + da[2] + db[2]}};
            const bool blocked[3] = {sideA, sideB, corner || (sideA && sideB)};
            for (int s = 0; s < 3; ++s)
                if (!blocked[s])
                {
                    sky += static_cast<float>(g.skyAt(samples[s][0], samples[s][1], samples[s][2]));
                    warm +=
                        static_cast<float>(g.warmAt(samples[s][0], samples[s][1], samples[s][2]));
                    cool +=
                        static_cast<float>(g.coolAt(samples[s][0], samples[s][1], samples[s][2]));
                    count += 1.0f;
                }
            // Lava and lantern light, warm: the shader casts it, strongly
            // where it is dark and hardly at all in the sun (as minus the
            // second extra, which a block never uses to sway).
            const float heat = glowFactor(warm / count);

            Vertex &v = corners[c];
            v.pos[0] = static_cast<float>(bx + f.corner[c][0]) * kBlock;
            v.pos[1] = static_cast<float>(j + f.corner[c][1]) * kBlock;
            v.pos[2] = static_cast<float>(bz + f.corner[c][2]) * kBlock;
            for (int k = 0; k < 3; ++k)
                v.normal[k] = static_cast<float>(f.normal[k]);
            const float self = blockGlow(b);
            v.color[0] = v.color[1] = v.color[2] = tint;
            v.uv[0] = f.uv[c][0];
            v.uv[1] = f.uv[c][1];
            v.extra[0] = self;
            v.extra[1] = self > 0.0f ? 0.0f : -heat;
            v.extra[2] = glowFactor(cool / count);
            v.extra[3] = skyFactor(sky / count) * ao[open];
            v.foliage = isLeafBlock(b) ? 1.0f : 0.0f;
        }
        std::vector<Vertex> &out = batches[static_cast<size_t>(texture)];
        if (lowLava)
        {
            const float top[2] = {static_cast<float>(j + 1), static_cast<float>(j + 1)};
            addSidePart(corners, static_cast<float>(j), static_cast<float>(j + 1), lavaLine, top,
                        out);
        }
        else
            out.insert(out.end(), corners, corners + 4);
    }
}

namespace
{
// A bamboo cane's stalk is a thin square post, not just the crossed
// pictures, so it stays solid from any side and far away; its faces show
// the stalk's strip of the picture.
// The leafy top adds a wider spray of leaves square to the crossed one.
void addBambooStalk(bool top, bool leafy, float cx, float y0, float cz, unsigned int h, Vertex v,
                    std::vector<Vertex> &out)
{
    const float half = 0.26f + 0.08f * static_cast<float>((h >> 4) % 4u) / 3.0f;
    const float u0 = 13.2f / 32.0f, u1 = 18.8f / 32.0f;
    // each side faces its own way, lit by the shader from its normal (no
    // shade baked in as well)
    const float normals[4][2] = {{0.0f, -1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}};
    const float corners[5][2] = {
        {-half, -half}, {half, -half}, {half, half}, {-half, half}, {-half, -half}};
    // the stalk's picture starts at the top's leaves halfway up the cell
    const float vTop = top ? 0.5f : 0.0f;
    const float y1 = top ? y0 + kBlock * 0.5f : y0 + kBlock;
    for (int f = 0; f < 4; ++f)
    {
        v.normal[0] = normals[f][0];
        v.normal[1] = 0.0f;
        v.normal[2] = normals[f][1];
        const float quad[4][4] = {{corners[f][0], y0, corners[f][1], 1.0f},
                                  {corners[f + 1][0], y0, corners[f + 1][1], 1.0f},
                                  {corners[f + 1][0], y1, corners[f + 1][1], vTop},
                                  {corners[f][0], y1, corners[f][1], vTop}};
        for (int c = 0; c < 4; ++c)
        {
            v.pos[0] = cx + quad[c][0];
            v.pos[1] = quad[c][1];
            v.pos[2] = cz + quad[c][2];
            v.uv[0] = (c == 0 || c == 3) ? u0 : u1;
            v.uv[1] = quad[c][3];
            out.push_back(v);
        }
    }
    if (!top && !leafy)
        return;
    // the leaves are crossed pictures, lit as facing the sky like the plants
    v.normal[0] = 0.0f;
    v.normal[1] = 1.0f;
    v.normal[2] = 0.0f;
    // only the picture's upper half, which holds the leaves and no stalk;
    // the top's spray is the widest, the ones below it smaller and turned
    const float spread = kBlock * (top ? 1.15f : 0.8f);
    const float low = y0 + kBlock * (top ? 0.35f : 0.2f), high = low + kBlock * (top ? 1.3f : 0.9f);
    // the top's two sprays face along x and z, the lower ones diagonally
    const float axes[2][2][2] = {{{1.0f, 0.0f}, {0.0f, 1.0f}},
                                 {{0.7071f, 0.7071f}, {-0.7071f, 0.7071f}}};
    for (int q = 0; q < 2; ++q)
    {
        const float ax = axes[top ? 0 : 1][q][0] * spread;
        const float az = axes[top ? 0 : 1][q][1] * spread;
        const float quad[4][4] = {{cx - ax, low, cz - az, 0.5f},
                                  {cx + ax, low, cz + az, 0.5f},
                                  {cx + ax, high, cz + az, 0.0f},
                                  {cx - ax, high, cz - az, 0.0f}};
        for (int c = 0; c < 4; ++c)
        {
            v.pos[0] = quad[c][0];
            v.pos[1] = quad[c][1];
            v.pos[2] = quad[c][2];
            v.uv[0] = (c == 0 || c == 3) ? 0.0f : 1.0f;
            v.uv[1] = quad[c][3];
            out.push_back(v);
        }
    }
}
} // namespace

void addGlassFaces(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    std::vector<Vertex> &out = batches[static_cast<size_t>(LandTextures::WINDOW)];
    for (const Face &f : kFaces)
    {
        const int ox = bx + f.normal[0], oy = j + f.normal[1], oz = bz + f.normal[2];
        const int beside = g.get(ox, oy, oz);
        if (beside == WINDOW || (g.opaque(ox, oy, oz) && !isLeafBlock(beside)))
            continue;
        const float sky = skyFactor(static_cast<float>(g.skyAt(ox, oy, oz)));
        // no shading baked in by which way the face looks: the lighting
        // shader does that from the normal, as for every block (baked in as
        // well, it darkened thin parts twice, and more so in linear light)
        const float shade = 0.95f;
        for (int c = 0; c < 4; ++c)
        {
            Vertex v;
            v.pos[0] = static_cast<float>(bx + f.corner[c][0]) * kBlock;
            v.pos[1] = static_cast<float>(j + f.corner[c][1]) * kBlock;
            v.pos[2] = static_cast<float>(bz + f.corner[c][2]) * kBlock;
            for (int k = 0; k < 3; ++k)
                v.normal[k] = static_cast<float>(f.normal[k]);
            v.uv[0] = f.uv[c][0];
            v.uv[1] = f.uv[c][1];
            v.color[0] = v.color[1] = v.color[2] = shade;
            v.extra[0] = 0.0f;
            v.extra[1] = -glowFactor(static_cast<float>(g.warmAt(ox, oy, oz)));
            v.extra[2] = glowFactor(static_cast<float>(g.coolAt(ox, oy, oz)));
            v.extra[3] = sky;
            out.push_back(v);
        }
    }
}

namespace
{
// How deep the snow in a cell lies, in blocks; 0 when there is none.
float snowDepth(const Grid &g, int bx, int j, int bz)
{
    if (!Grid::inside(bx, j, bz))
        return 0.0f;
    const size_t i = Grid::index(bx, j, bz);
    return g.plant[i] == SNOW_LAYER ? static_cast<float>(g.level[i]) / 8.0f : 0.0f;
}
} // namespace

void addSnowLayer(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const size_t i = Grid::index(bx, j, bz);
    const float depth = snowDepth(g, bx, j, bz);
    std::vector<Vertex> &out = batches[static_cast<size_t>(LandTextures::SNOW)];
    const float x0 = static_cast<float>(bx) * kBlock, x1 = x0 + kBlock;
    const float z0 = static_cast<float>(bz) * kBlock, z1 = z0 + kBlock;
    const float y0 = static_cast<float>(j) * kBlock, top = y0 + depth * kBlock;
    const float tint =
        0.95f + 0.05f * static_cast<float>(hash(bx * 7 + j, bz, 401u) % 100u) / 100.0f;
    Vertex v;
    v.extra[0] = 0.0f;
    v.extra[1] = -glowFactor(static_cast<float>(g.warm[i]));
    v.extra[2] = glowFactor(static_cast<float>(g.cool[i]));
    const float sky = skyFactor(static_cast<float>(g.sky[i]));
    auto corner = [&](float x, float y, float z, float u, float w) {
        v.pos[0] = x;
        v.pos[1] = y;
        v.pos[2] = z;
        v.uv[0] = u;
        v.uv[1] = w;
        out.push_back(v);
    };

    v.normal[0] = 0.0f;
    v.normal[1] = 1.0f;
    v.normal[2] = 0.0f;
    v.color[0] = v.color[1] = v.color[2] = tint;
    v.extra[3] = sky;
    corner(x0, top, z0, 0.0f, 0.0f);
    corner(x0, top, z1, 0.0f, 1.0f);
    corner(x1, top, z1, 1.0f, 1.0f);
    corner(x1, top, z0, 1.0f, 0.0f);

    // the sides, a little darker, wound like the blocks' faces
    for (const Face &f : kFaces)
    {
        if (f.normal[1] != 0)
            continue;
        const int ox = bx + f.normal[0], oz = bz + f.normal[2];
        if (g.opaque(ox, j, oz))
            continue;
        const float low = y0 + snowDepth(g, ox, j, oz) * kBlock;
        if (low >= top)
            continue;
        for (int k = 0; k < 3; ++k)
            v.normal[k] = static_cast<float>(f.normal[k]);
        v.extra[3] = sky;
        // the strip of the texture as tall as the side
        const float vLow = 1.0f - (low - y0) / kBlock, vTop = 1.0f - depth;
        for (int c = 0; c < 4; ++c)
        {
            const bool up = f.corner[c][1] == 1;
            corner(f.corner[c][0] == 1 ? x1 : x0, up ? top : low, f.corner[c][2] == 1 ? z1 : z0,
                   f.uv[c][0], up ? vTop : vLow);
        }
    }
}

namespace
{
// A box inside a cell, with the planks' picture at the scale of a block,
// lit by the cell's sky.
void addBox(const Grid &g, int bx, int j, int bz, const float lo[3], const float hi[3],
            Batches &batches, int texture)
{
    const size_t i = Grid::index(bx, j, bz);
    const float sky = skyFactor(static_cast<float>(g.sky[i]));
    const float base[3] = {static_cast<float>(bx) * kBlock, static_cast<float>(j) * kBlock,
                           static_cast<float>(bz) * kBlock};
    std::vector<Vertex> &out = batches[static_cast<size_t>(texture)];
    for (const Face &f : kFaces)
    {
        // no shading baked in by which way the face looks: the lighting
        // shader does that from the normal, as for every block (baked in as
        // well, it darkened thin parts twice, and more so in linear light)
        const float shade = 0.95f;
        for (int c = 0; c < 4; ++c)
        {
            Vertex v;
            float p[3];
            for (int k = 0; k < 3; ++k)
            {
                p[k] = f.corner[c][k] == 1 ? hi[k] : lo[k];
                v.pos[k] = base[k] + p[k];
                v.normal[k] = static_cast<float>(f.normal[k]);
            }
            // the picture in block units across the face, so it is not
            // stretched on a thin post or rail
            const int a = f.normal[0] != 0 ? 2 : 0, b = f.normal[1] != 0 ? 2 : 1;
            v.uv[0] = p[a] / kBlock;
            v.uv[1] = 1.0f - p[b] / kBlock;
            v.color[0] = v.color[1] = v.color[2] = shade;
            v.extra[0] = 0.0f;
            v.extra[1] = -glowFactor(static_cast<float>(g.warm[i]));
            v.extra[2] = glowFactor(static_cast<float>(g.cool[i]));
            v.extra[3] = sky;
            out.push_back(v);
        }
    }
}

// Does a fence reach towards this cell: another fence, or a solid block?
bool fenceJoins(const Grid &g, int bx, int j, int bz)
{
    if (!Grid::inside(bx, j, bz))
        return false;
    return g.plant[Grid::index(bx, j, bz)] == FENCE || g.opaque(bx, j, bz);
}
} // namespace

void addFence(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const float h = kBlock, mid = kBlock * 0.5f;
    const float post = kBlock * 0.125f, rail = kBlock * 0.0625f;
    const float postLo[3] = {mid - post, 0.0f, mid - post};
    const float postHi[3] = {mid + post, h, mid + post};
    addBox(g, bx, j, bz, postLo, postHi, batches, LandTextures::PLANKS);
    const int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    const float heights[2] = {h * 0.375f, h * 0.75f};
    for (const auto &d : sides)
    {
        if (!fenceJoins(g, bx + d[0], j, bz + d[1]))
            continue;
        for (float y : heights)
        {
            float lo[3] = {mid - rail, y - h * 0.09f, mid - rail};
            float hi[3] = {mid + rail, y + h * 0.09f, mid + rail};
            const int axis = d[0] != 0 ? 0 : 2;
            if ((d[0] != 0 ? d[0] : d[1]) > 0)
                hi[axis] = h;
            else
                lo[axis] = 0.0f;
            addBox(g, bx, j, bz, lo, hi, batches, LandTextures::PLANKS);
        }
    }
}

namespace
{
// A box in a cell, each face's picture taken from part of a texture: for
// each face (kFaces order) the left edge's u, the bottom edge's v, the
// right edge's u and the top edge's v, in sixteenths, v down the picture.
void addPart(const Grid &g, int bx, int j, int bz, const float lo[3], const float hi[3],
             const float uv[6][4], float glow, Batches &batches, int texture)
{
    const size_t i = Grid::index(bx, j, bz);
    const float sky = skyFactor(static_cast<float>(g.sky[i]));
    const float base[3] = {static_cast<float>(bx) * kBlock, static_cast<float>(j) * kBlock,
                           static_cast<float>(bz) * kBlock};
    std::vector<Vertex> &out = batches[static_cast<size_t>(texture)];
    for (int k = 0; k < 6; ++k)
    {
        const Face &f = kFaces[k];
        // no shading baked in by which way the face looks: the lighting
        // shader does that from the normal, as for every block (baked in as
        // well, it darkened thin parts twice, and more so in linear light)
        const float shade = 0.95f;
        for (int c = 0; c < 4; ++c)
        {
            Vertex v;
            for (int a = 0; a < 3; ++a)
            {
                v.pos[a] = base[a] + (f.corner[c][a] == 1 ? hi[a] : lo[a]);
                v.normal[a] = static_cast<float>(f.normal[a]);
            }
            v.uv[0] = (f.uv[c][0] > 0.5f ? uv[k][2] : uv[k][0]) / 16.0f;
            // uv[k]: across from, the bottom's v, across to, the top's v
            v.uv[1] = (f.uv[c][1] > 0.5f ? uv[k][1] : uv[k][3]) / 16.0f;
            v.color[0] = v.color[1] = v.color[2] = shade;
            v.extra[0] = glow;
            v.extra[1] = -glowFactor(static_cast<float>(g.warm[i]));
            v.extra[2] = glowFactor(static_cast<float>(g.cool[i]));
            v.extra[3] = sky;
            out.push_back(v);
        }
    }
}
} // namespace

void addLantern(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const bool standing = g.opaque(bx, j - 1, bz) || (Grid::inside(bx, j - 1, bz) &&
                                                      g.plant[Grid::index(bx, j - 1, bz)] == FENCE);
    const float u = kBlock / 16.0f;
    const float lift = standing ? 0.0f : 1.0f;
    // faces in kFaces order: +x, -x, +y, -y, +z, -z
    const float body[6][4] = {{0, 9, 6, 2},  {0, 9, 6, 2}, {0, 9, 6, 15},
                              {0, 9, 6, 15}, {0, 9, 6, 2}, {0, 9, 6, 2}};
    const float bodyLo[3] = {5 * u, lift * u, 5 * u}, bodyHi[3] = {11 * u, (7 + lift) * u, 11 * u};
    addPart(g, bx, j, bz, bodyLo, bodyHi, body, 1.0f, batches, LandTextures::LANTERN_SMALL);
    const float cap[6][4] = {{1, 2, 5, 0},   {1, 2, 5, 0}, {1, 10, 5, 14},
                             {1, 10, 5, 14}, {1, 2, 5, 0}, {1, 2, 5, 0}};
    const float capLo[3] = {6 * u, (7 + lift) * u, 6 * u},
                capHi[3] = {10 * u, (9 + lift) * u, 10 * u};
    addPart(g, bx, j, bz, capLo, capHi, cap, 0.3f, batches, LandTextures::LANTERN_SMALL);
    if (standing)
        return;
    // the chain, from the cap up to the block above
    const float chain[6][4] = {{0, 16, 3, 0}, {0, 16, 3, 0}, {0, 0, 3, 3},
                               {0, 0, 3, 3},  {0, 16, 3, 0}, {0, 16, 3, 0}};
    const float chainLo[3] = {7.0f * u, (9 + lift) * u, 7.0f * u};
    const float chainHi[3] = {9.0f * u, kBlock, 9.0f * u};
    addPart(g, bx, j, bz, chainLo, chainHi, chain, 0.0f, batches, LandTextures::CHAIN);
}

void addLilyPad(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const size_t i = Grid::index(bx, j, bz);
    const unsigned int h = hash(bx, bz, 671u);
    std::vector<Vertex> &out = batches[static_cast<size_t>(LandTextures::LILY_PAD)];
    Vertex v;
    v.normal[0] = 0.0f;
    v.normal[1] = 1.0f;
    v.normal[2] = 0.0f;
    v.color[0] = v.color[1] = v.color[2] = 0.9f + 0.1f * static_cast<float>(h % 10u) / 10.0f;
    v.extra[0] = 0.0f;
    v.extra[1] = -glowFactor(static_cast<float>(g.warm[i]));
    v.extra[2] = glowFactor(static_cast<float>(g.cool[i]));
    v.extra[3] = skyFactor(static_cast<float>(g.skyAt(bx, j + 1, bz)));
    const float cx = (static_cast<float>(bx) + 0.5f) * kBlock;
    const float cz = (static_cast<float>(bz) + 0.5f) * kBlock;
    const float y = (static_cast<float>(j) + 8.0f / 9.0f) * kBlock + 0.03f;
    const float a = static_cast<float>(h % 360u) * 3.14159265f / 180.0f;
    const float r = kBlock * 0.62f;
    const float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    for (int c = 0; c < 4; ++c)
    {
        const float ca = a + 0.785398f + 1.570796f * static_cast<float>(c);
        v.pos[0] = cx + cosf(ca) * r;
        v.pos[1] = y;
        v.pos[2] = cz - sinf(ca) * r;
        v.uv[0] = uv[c][0];
        v.uv[1] = uv[c][1];
        out.push_back(v);
    }
}

namespace
{
// A box inside a cell (in block units, 0..1) with the picture at the scale
// of a block, as addBox(), leaving out a face that lies on the cell's side
// against a solid block (nothing sees it).
void addShapeBox(const Grid &g, int bx, int j, int bz, const float lo[3], const float hi[3],
                 Batches &batches, int texture)
{
    const size_t i = Grid::index(bx, j, bz);
    const float sky = skyFactor(static_cast<float>(g.sky[i]));
    std::vector<Vertex> &out = batches[static_cast<size_t>(texture)];
    for (const Face &f : kFaces)
    {
        int axis = 0;
        while (f.normal[axis] == 0)
            ++axis;
        const bool outward = f.normal[axis] > 0 ? hi[axis] >= 1.0f : lo[axis] <= 0.0f;
        if (outward && g.opaque(bx + f.normal[0], j + f.normal[1], bz + f.normal[2]))
            continue;
        for (int c = 0; c < 4; ++c)
        {
            Vertex v;
            float p[3];
            for (int k = 0; k < 3; ++k)
            {
                p[k] = f.corner[c][k] == 1 ? hi[k] : lo[k];
                v.normal[k] = static_cast<float>(f.normal[k]);
            }
            v.pos[0] = (static_cast<float>(bx) + p[0]) * kBlock;
            v.pos[1] = (static_cast<float>(j) + p[1]) * kBlock;
            v.pos[2] = (static_cast<float>(bz) + p[2]) * kBlock;
            const int a = f.normal[0] != 0 ? 2 : 0, b = f.normal[1] != 0 ? 2 : 1;
            v.uv[0] = p[a];
            v.uv[1] = 1.0f - p[b];
            v.color[0] = v.color[1] = v.color[2] = 0.95f;
            v.extra[0] = 0.0f;
            v.extra[1] = -glowFactor(static_cast<float>(g.warm[i]));
            v.extra[2] = glowFactor(static_cast<float>(g.cool[i]));
            v.extra[3] = sky;
            out.push_back(v);
        }
    }
}
} // namespace

void addShape(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const size_t i = Grid::index(bx, j, bz);
    const int plant = g.plant[i], level = g.level[i];
    const int facing = level & 3;
    const bool high = (level & 4) != 0, corner = (level & 8) != 0;
    const int texture = textureOf(kShapeBlocks[(level >> 4) & 7], 2);
    const float y0 = high ? 0.5f : 0.0f;
    if (plant == SLAB || plant == STAIRS)
    {
        const float lo[3] = {0.0f, y0, 0.0f}, hi[3] = {1.0f, y0 + 0.5f, 1.0f};
        addShapeBox(g, bx, j, bz, lo, hi, batches, texture);
    }
    if (plant == STAIRS)
    {
        // the upper (or, upside down, the lower) half on the side it rises
        // to, or on a corner just the quarter between that way and the next
        float lo[3] = {0.0f, high ? 0.0f : 0.5f, 0.0f}, hi[3] = {1.0f, high ? 0.5f : 1.0f, 1.0f};
        const int ways = corner ? 2 : 1;
        for (int w = 0; w < ways; ++w)
        {
            const int *d = kFacing[(facing + w) % 4];
            if (d[0] > 0)
                lo[0] = 0.5f;
            if (d[0] < 0)
                hi[0] = 0.5f;
            if (d[1] > 0)
                lo[2] = 0.5f;
            if (d[1] < 0)
                hi[2] = 0.5f;
        }
        addShapeBox(g, bx, j, bz, lo, hi, batches, texture);
    }
    else if (plant == TRAPDOOR)
    {
        const float t = 3.0f / 16.0f;
        float lo[3] = {0.0f, 0.0f, 0.0f}, hi[3] = {1.0f, 1.0f, 1.0f};
        if (high)
            lo[1] = 1.0f - t; // closed, at the top of the cell
        else
        {
            const int *d = kFacing[facing]; // open, against that wall
            if (d[0] > 0)
                lo[0] = 1.0f - t;
            if (d[0] < 0)
                hi[0] = t;
            if (d[1] > 0)
                lo[2] = 1.0f - t;
            if (d[1] < 0)
                hi[2] = t;
        }
        addShapeBox(g, bx, j, bz, lo, hi, batches, LandTextures::TRAPDOOR);
    }
    else if (plant == POT)
    {
        // the pot, six sixteenths across and high, and the flower crossed
        // above its earth
        const float lo[3] = {5.0f / 16.0f, 0.0f, 5.0f / 16.0f};
        const float hi[3] = {11.0f / 16.0f, 6.0f / 16.0f, 11.0f / 16.0f};
        addShapeBox(g, bx, j, bz, lo, hi, batches, LandTextures::FLOWER_POT);
        std::vector<Vertex> &out = batches[static_cast<size_t>(plantTexture(level))];
        Vertex v;
        v.normal[0] = 0.0f;
        v.normal[1] = 1.0f;
        v.normal[2] = 0.0f;
        v.color[0] = v.color[1] = v.color[2] = 0.95f;
        v.extra[0] = 0.0f;
        v.extra[1] = -glowFactor(static_cast<float>(g.warm[i]));
        v.extra[2] = glowFactor(static_cast<float>(g.cool[i]));
        v.extra[3] = skyFactor(static_cast<float>(g.sky[i]));
        const float cx = (static_cast<float>(bx) + 0.5f) * kBlock;
        const float cz = (static_cast<float>(bz) + 0.5f) * kBlock;
        const float y = (static_cast<float>(j) + 4.0f / 16.0f) * kBlock, r = 0.3f * kBlock;
        const float size = 0.75f * kBlock;
        for (int q = 0; q < 2; ++q)
        {
            const float sx = q == 0 ? r : -r, sz = r;
            const float pts[4][3] = {{cx - sx, y, cz - sz},
                                     {cx + sx, y, cz + sz},
                                     {cx + sx, y + size, cz + sz},
                                     {cx - sx, y + size, cz - sz}};
            const float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
            for (int c = 0; c < 4; ++c)
            {
                for (int k = 0; k < 3; ++k)
                    v.pos[k] = pts[c][k];
                v.uv[0] = uv[c][0];
                v.uv[1] = uv[c][1];
                out.push_back(v);
            }
        }
    }
}

void addDoor(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const bool wallAlongX = g.get(bx - 1, j, bz) != AIR || g.get(bx + 1, j, bz) != AIR;
    const int ax = wallAlongX ? 0 : 1, az = wallAlongX ? 1 : 0; // across the wall
    const int skyPlus = g.skyAt(bx + ax, j, bz + az), skyMinus = g.skyAt(bx - ax, j, bz - az);
    const bool insidePlus = skyPlus < skyMinus;
    const float t = 3.0f / 16.0f;
    float lo[3] = {0.0f, 0.0f, 0.0f}, hi[3] = {1.0f, 1.0f, 1.0f};
    const int axis = wallAlongX ? 2 : 0;
    if (insidePlus)
        lo[axis] = 1.0f - t;
    else
        hi[axis] = t;
    const bool top = g.get(bx, j - 1, bz) == DOOR;
    addShapeBox(g, bx, j, bz, lo, hi, batches, top ? LandTextures::DOOR_TOP : LandTextures::DOOR);
}

void addPlant(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const size_t i = Grid::index(bx, j, bz);
    const int plant = g.plant[i];
    // bamboo and vines stack into columns: a whole cell tall, in the same
    // place in every cell of the column and still, so they join up
    const bool stacked =
        plant == BAMBOO || plant == BAMBOO_TOP || plant == VINES || plant == SUGAR_CANE;
    const unsigned int h = stacked ? hash(bx, bz * 13, 411u) : hash(bx, bz * 13 + j, 411u);
    const float tint = 0.86f + 0.14f * static_cast<float>(h % 100u) / 100.0f;
    std::vector<Vertex> &out = batches[static_cast<size_t>(plantTexture(plant))];

    Vertex v;
    v.normal[0] = 0.0f;
    v.normal[1] = 1.0f;
    v.normal[2] = 0.0f;
    v.color[0] = v.color[1] = v.color[2] = tint;
    v.extra[0] = 0.0f;
    v.extra[2] = glowFactor(static_cast<float>(g.cool[i]));
    v.extra[3] = skyFactor(static_cast<float>(g.sky[i]));
    // (not a dead bush, nor the woody canes of bamboo and sugar cane)
    v.foliage = plant == DEAD_BUSH || stacked ? 0.0f : 1.0f;
    // the warm light, where the plant does not sway (its foot, or all of a
    // plant that never sways)
    const float heat = glowFactor(static_cast<float>(g.warm[i]));

    const bool crop = plant == WHEAT;
    const float size =
        stacked ? kBlock : (crop ? 2.3f : (plant == TALL_GRASS || plant == FERN ? 1.9f : 1.6f));
    const float half = size * 0.5f;
    const float cx = static_cast<float>(bx) * kBlock + 1.25f +
                     (crop ? 0.0f : (static_cast<float>((h >> 8) % 100u) / 100.0f - 0.5f) * 0.9f);
    const float cz = static_cast<float>(bz) * kBlock + 1.25f +
                     (crop ? 0.0f : (static_cast<float>((h >> 16) % 100u) / 100.0f - 0.5f) * 0.9f);
    const float y0 = static_cast<float>(j) * kBlock;
    const float sway = plant == DEAD_BUSH || stacked ? 0.0f : 0.09f;
    for (int q = 0; q < 2; ++q)
    {
        const float sx = q == 0 ? half : -half;
        const float corners[4][4] = {{cx - half, y0, cz - sx, 1.0f},
                                     {cx + half, y0, cz + sx, 1.0f},
                                     {cx + half, y0 + size, cz + sx, 0.0f},
                                     {cx - half, y0 + size, cz - sx, 0.0f}};
        for (int c = 0; c < 4; ++c)
        {
            v.pos[0] = corners[c][0];
            v.pos[1] = corners[c][1];
            v.pos[2] = corners[c][2];
            v.uv[0] = (c == 0 || c == 3) ? 0.0f : 1.0f;
            v.uv[1] = corners[c][3];
            v.extra[1] = corners[c][3] > 0.5f || sway <= 0.0f ? -heat : sway;
            out.push_back(v);
        }
    }
    if (plant == BAMBOO || plant == BAMBOO_TOP)
    {
        // leaves spray out of the cane's upper cells too, so a thicket's
        // crowns join into a green canopy
        bool leafy = false;
        for (int k = 1; k <= 3 && Grid::inside(bx, j + k, bz); ++k)
            if (g.plant[Grid::index(bx, j + k, bz)] == BAMBOO_TOP)
                leafy = k < 3 || (h >> 12) % 2u == 0;
        addBambooStalk(plant == BAMBOO_TOP, leafy, cx, y0, cz, h, v, out);
    }
}

} // namespace Land
