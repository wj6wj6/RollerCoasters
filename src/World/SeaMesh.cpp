/************************************************************************
     File:        SeaMesh.cpp

     Comment:     The faces of the sea floor's blocks and plants. See SeaMesh.h.

*************************************************************************/

#include <math.h>
#include <vector>

#include "SeaMesh.h"
#include "BlockMesh.h"
#include "PixelArt.h"
#include "SeaGrid.h"

namespace Sea
{

using PixelArt::hash;

namespace
{
float skyFactor(float level)
{
    return powf(0.8f, 15.0f - level);
}

float glowFactor(float level)
{
    return level <= 0.0f ? 0.0f : powf(0.62f, 13.0f - level);
}

// The block light of a plant (one value for all its corners): the cool
// light, or the warm light where that is the stronger, as a negative
// (AdvancedLighting reads the sign).
float blockLight(float cool, float warm)
{
    const float c = glowFactor(cool), w = glowFactor(warm);
    return w > c ? -w : c;
}

typedef BlockMesh::Vertex Vertex; // glow, sway, crystal light, sky light in extra

// Six faces: normal axis, sign, and the corners as unit cube offsets.
struct Face
{
    int normal[3];
    int corner[4][3];
    float uv[4][2];
};

const Face kFaces[6] = {
    {{1, 0, 0}, {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{-1, 0, 0}, {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 1, 0}, {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, -1, 0}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 0, 1}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 0, -1}, {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}}};
} // namespace

void addBlockFaces(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const int b = g.get(bx, j, bz);
    const float tint = 0.9f + 0.1f * static_cast<float>(hash(bx * 7 + j, bz, 401u) % 100u) / 100.0f;
    for (const Face &f : kFaces)
    {
        const int ox = bx + f.normal[0], oy = j + f.normal[1], oz = bz + f.normal[2];
        if (g.solid(ox, oy, oz))
            continue;
        // The two axes in the plane of the face.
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
        // The face's four corners, and their cool and warm block light: the
        // whole face takes the one that is stronger over it, as a corner
        // keeps only one (the sign of extra[2]), and corners of both signs
        // would pass through no light at all across the middle of the face.
        Vertex quad[4];
        float cool[4], warmth[4], coolSum = 0.0f, warmSum = 0.0f;
        for (int c = 0; c < 4; ++c)
        {
            int da[3] = {0, 0, 0};
            int db[3] = {0, 0, 0};
            da[axisA] = f.corner[c][axisA] == 1 ? 1 : -1;
            db[axisB] = f.corner[c][axisB] == 1 ? 1 : -1;
            const bool sideA = g.solid(ox + da[0], oy + da[1], oz + da[2]);
            const bool sideB = g.solid(ox + db[0], oy + db[1], oz + db[2]);
            const bool corner = g.solid(ox + da[0] + db[0], oy + da[1] + db[1], oz + da[2] + db[2]);
            const int open =
                (sideA && sideB) ? 0 : 3 - (sideA ? 1 : 0) - (sideB ? 1 : 0) - (corner ? 1 : 0);
            const float ao[4] = {0.45f, 0.62f, 0.8f, 1.0f};

            // Smooth light: average the open cells around this corner.
            float sky = static_cast<float>(g.skyAt(ox, oy, oz));
            float glow = static_cast<float>(g.glowAt(ox, oy, oz));
            float warm = static_cast<float>(g.warmAt(ox, oy, oz));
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
                    glow +=
                        static_cast<float>(g.glowAt(samples[s][0], samples[s][1], samples[s][2]));
                    warm +=
                        static_cast<float>(g.warmAt(samples[s][0], samples[s][1], samples[s][2]));
                    count += 1.0f;
                }

            Vertex &v = quad[c]; // (written in place: extra[2] is set below)
            v.pos[0] = static_cast<float>(bx + f.corner[c][0]) * kBlock;
            v.pos[1] = static_cast<float>(j + f.corner[c][1]) * kBlock;
            v.pos[2] = static_cast<float>(bz + f.corner[c][2]) * kBlock;
            for (int k = 0; k < 3; ++k)
            {
                v.normal[k] = static_cast<float>(f.normal[k]);
                v.color[k] = tint;
            }
            v.uv[0] = f.uv[c][0];
            v.uv[1] = f.uv[c][1];
            // (only about one coral in five glows at night: all of them
            // together drew a dense field of bright blue specks that took
            // the eye from the lit shore; lamps, crystals and gold all shine)
            const bool dimCoral = isCoral(b) && hash(bx, bz, 1907u) % 5u != 0;
            v.extra[0] = blockGlow(b) * (dimCoral ? 0.05f : 1.0f);
            v.extra[1] = 0.0f;
            v.extra[3] = skyFactor(sky / count) * ao[open];
            cool[c] = glowFactor(glow / count);
            warmth[c] = glowFactor(warm / count);
            coolSum += cool[c];
            warmSum += warmth[c];
        }
        const int texture = (b == GRASS && f.normal[1] == 1) ? GRASS_TOP : b;
        for (int c = 0; c < 4; ++c)
        {
            quad[c].extra[2] = warmSum > coolSum ? -warmth[c] : cool[c];
            batches[static_cast<size_t>(texture)].push_back(quad[c]);
        }
    }
}

void addPlant(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const size_t i = Grid::index(bx, j, bz);
    const int plant = g.plant[i];
    const float sky = skyFactor(static_cast<float>(g.sky[i]));
    const float glow = blockLight(static_cast<float>(g.glow[i]), static_cast<float>(g.warm[i]));
    const unsigned int h = hash(bx, bz * 13 + j, 411u);
    const float tint = 0.85f + 0.15f * static_cast<float>(h % 100u) / 100.0f;
    std::vector<Vertex> &out = batches[static_cast<size_t>(plantTexture(plant))];

    Vertex v;
    v.normal[0] = 0.0f;
    v.normal[1] = 1.0f;
    v.normal[2] = 0.0f;
    v.color[0] = v.color[1] = v.color[2] = tint;
    // (as the corals in addBlockFaces(): one in five; crystal spikes all shine)
    const bool dimCoral = plant != CRYSTAL_SPIKE && h % 5u != 0;
    v.extra[0] = plantGlow(plant) * (dimCoral ? 0.05f : 1.0f);
    v.extra[2] = glow;
    v.extra[3] = sky;

    const float x0 = static_cast<float>(bx) * kBlock;
    const float y0 = static_cast<float>(j) * kBlock;
    const float z0 = static_cast<float>(bz) * kBlock;

    // How far up a kelp stalk this cell is, for the sway.
    float swayBottom = 0.0f, swayTop = 0.0f;
    if (plant == KELP)
    {
        int level = 0;
        while (g.get(bx, j - 1 - level, bz) == AIR && Grid::inside(bx, j - 1 - level, bz) &&
               g.plant[Grid::index(bx, j - 1 - level, bz)] == KELP)
            ++level;
        swayBottom = 0.22f * static_cast<float>(level);
        swayTop = 0.22f * static_cast<float>(level + 1);
    }
    else if (plant == SEAGRASS)
        swayTop = 0.18f;
    else if (plant == ANEMONE)
        swayTop = 0.08f;
    else if (plant == FAN_CORAL || plant == FAN_CORAL_GOLD || plant == FAN_CORAL_VIOLET)
        swayTop = 0.04f;

    // Two quads crossing diagonally through the cell.
    const float inset = 0.6f;
    const float diag[2][4] = {{x0 + inset, z0 + inset, x0 + kBlock - inset, z0 + kBlock - inset},
                              {x0 + inset, z0 + kBlock - inset, x0 + kBlock - inset, z0 + inset}};
    for (int q = 0; q < 2; ++q)
    {
        const float corners[4][4] = {{diag[q][0], y0, diag[q][1], 1.0f},
                                     {diag[q][2], y0, diag[q][3], 1.0f},
                                     {diag[q][2], y0 + kBlock, diag[q][3], 0.0f},
                                     {diag[q][0], y0 + kBlock, diag[q][1], 0.0f}};
        for (int c = 0; c < 4; ++c)
        {
            v.pos[0] = corners[c][0];
            v.pos[1] = corners[c][1];
            v.pos[2] = corners[c][2];
            v.uv[0] = (c == 0 || c == 3) ? 0.0f : 1.0f;
            v.uv[1] = corners[c][3];
            v.extra[1] = corners[c][3] > 0.5f ? swayBottom : swayTop;
            out.push_back(v);
        }
    }
}

void addSeaPickle(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    struct Pickle
    {
        int x, z, height; // in sixteenths of the block
    };
    static const Pickle kClumps[4][4] = {{{6, 6, 6}},
                                         {{3, 3, 6}, {8, 8, 4}},
                                         {{6, 9, 6}, {2, 2, 4}, {8, 2, 6}},
                                         {{2, 2, 6}, {9, 10, 4}, {9, 2, 6}, {2, 8, 7}}};
    const size_t i = Grid::index(bx, j, bz);
    const int count = 1 + static_cast<int>(hash(bx, bz * 13 + j, 433u) % 4u);
    std::vector<Vertex> &out = batches[static_cast<size_t>(plantTexture(GLOW_BUD))];
    const float px = kBlock / 16.0f;
    const float x0 = static_cast<float>(bx) * kBlock;
    const float y0 = static_cast<float>(j) * kBlock;
    const float z0 = static_cast<float>(bz) * kBlock;

    Vertex v;
    v.color[0] = v.color[1] = v.color[2] = 1.0f;
    v.extra[1] = 0.0f;
    // (a sea pickle is not lit by its own light, which would have burnt
    // it white: only by the crystals' and lamps' light round it)
    v.extra[2] = glowFactor(static_cast<float>(g.glow[i]));
    v.extra[3] = skyFactor(static_cast<float>(g.sky[i]));
    // One quad: corners in pixels from the cell's corner, the normal, the
    // texture rectangle (u0, v0, u1, v1 in pixels) and how much it glows.
    auto quad = [&](const float (&c)[4][3], float nx, float ny, float nz, const float (&r)[4],
                    float glow) {
        const float uv[4][2] = {{r[0], r[3]}, {r[2], r[3]}, {r[2], r[1]}, {r[0], r[1]}};
        v.normal[0] = nx;
        v.normal[1] = ny;
        v.normal[2] = nz;
        v.extra[0] = glow;
        for (int k = 0; k < 4; ++k)
        {
            v.pos[0] = x0 + c[k][0] * px;
            v.pos[1] = y0 + c[k][1] * px;
            v.pos[2] = z0 + c[k][2] * px;
            v.uv[0] = uv[k][0] / 16.0f;
            v.uv[1] = uv[k][1] / 16.0f;
            out.push_back(v);
        }
    };
    // The body glows faintly and the sprouts brightly, enough to bloom, so
    // the light is seen to come from them; the sprouts are small, so even
    // bright they don't read as white blobs on the sea bed.
    const float body = 0.45f, sprout = 1.3f;
    for (int k = 0; k < count; ++k)
    {
        const Pickle &p = kClumps[count - 1][k];
        const float a = static_cast<float>(p.x), b = static_cast<float>(p.z);
        const float h = static_cast<float>(p.height), a1 = a + 4.0f, b1 = b + 4.0f;
        const float top[4] = {4.0f, 1.0f, 8.0f, 5.0f}, under[4] = {8.0f, 1.0f, 12.0f, 5.0f};
        quad({{a, h, b1}, {a1, h, b1}, {a1, h, b}, {a, h, b}}, 0.0f, 1.0f, 0.0f, top, body);
        quad({{a, 0.0f, b}, {a1, 0.0f, b}, {a1, 0.0f, b1}, {a, 0.0f, b1}}, 0.0f, -1.0f, 0.0f, under,
             body);
        // The sides, each from its own four columns of the band under row 5.
        const float sides[4][4][3] = {{{a, 0.0f, b1}, {a1, 0.0f, b1}, {a1, h, b1}, {a, h, b1}},
                                      {{a1, 0.0f, b1}, {a1, 0.0f, b}, {a1, h, b}, {a1, h, b1}},
                                      {{a1, 0.0f, b}, {a, 0.0f, b}, {a, h, b}, {a1, h, b}},
                                      {{a, 0.0f, b}, {a, 0.0f, b1}, {a, h, b1}, {a, h, b}}};
        const float normals[4][3] = {{0, 0, 1}, {1, 0, 0}, {0, 0, -1}, {-1, 0, 0}};
        for (int s = 0; s < 4; ++s)
        {
            const float u = 4.0f * static_cast<float>(s);
            const float r[4] = {u, 5.0f, u + 4.0f, 5.0f + h};
            quad(sides[s], normals[s][0], normals[s][1], normals[s][2], r, body);
        }
        // Two sprouts crossing over the middle of the top, five pixels tall.
        const float sprouts[2][4][3] = {
            {{a, h, b}, {a1, h, b1}, {a1, h + 5.0f, b1}, {a, h + 5.0f, b}},
            {{a, h, b1}, {a1, h, b}, {a1, h + 5.0f, b}, {a, h + 5.0f, b1}}};
        const float sproutUv[2][4] = {{0.0f, 0.0f, 4.0f, 5.0f}, {12.0f, 0.0f, 16.0f, 5.0f}};
        for (int s = 0; s < 2; ++s)
            quad(sprouts[s], 0.0f, 1.0f, 0.0f, sproutUv[s], sprout);
    }
}

void addFarFloor(Batches &batches)
{
    const float inner = static_cast<float>(kHalf) * kBlock;
    const float outer = 3500.0f;
    const float y = static_cast<float>(kDeepestTop + 1) * kBlock;
    const float rects[4][4] = {{-outer, -outer, outer, -inner},
                               {-outer, inner, outer, outer},
                               {-outer, -inner, -inner, inner},
                               {inner, -inner, outer, inner}};
    for (const float *r : rects)
    {
        const float xs[4] = {r[0], r[0], r[2], r[2]};
        const float zs[4] = {r[1], r[3], r[3], r[1]};
        for (int c = 0; c < 4; ++c)
        {
            Vertex v;
            v.pos[0] = xs[c];
            v.pos[1] = y;
            v.pos[2] = zs[c];
            v.normal[0] = 0.0f;
            v.normal[1] = 1.0f;
            v.normal[2] = 0.0f;
            v.uv[0] = xs[c] / kBlock;
            v.uv[1] = zs[c] / kBlock;
            v.color[0] = v.color[1] = v.color[2] = 0.95f;
            v.extra[0] = v.extra[1] = v.extra[2] = 0.0f;
            v.extra[3] = 1.0f;
            batches[SAND].push_back(v);
        }
    }
}

} // namespace Sea
