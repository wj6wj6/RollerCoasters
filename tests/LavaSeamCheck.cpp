// Checks that the lava rivers' faces (LandFluidMesh.cpp addLavaFaces()) and the
// faces of the blocks round them (addBlockFaces(), cut to the lava's
// surface) close up with no crack: every edge of every face near the lava
// meets another face, along that face's edge or across it, or lies under
// the lava's surface, where the lava hides it. A crack there shows the sky
// through the volcano as bright specks. The scenery island, no OpenGL.
#include "BlockMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>
#include <vector>

namespace
{

struct Quad
{
    float p[4][3];
    unsigned int texture;
    bool lavaTop; // the lava's surface: its face looks up
};

typedef std::tuple<int, int, int> Cell;

Cell cellOf(const float *p)
{
    const float size = 2.5f; // a block
    return std::make_tuple(static_cast<int>(std::floor(p[0] / size)),
                           static_cast<int>(std::floor(p[1] / size)),
                           static_cast<int>(std::floor(p[2] / size)));
}

// Whether p lies on the triangle a, b, c (within 0.001 of its plane and
// inside it, the edges included).
bool onTriangle(const float *a, const float *b, const float *c, const float *p)
{
    float u[3], v[3], w[3];
    for (int k = 0; k < 3; ++k)
    {
        u[k] = b[k] - a[k];
        v[k] = c[k] - a[k];
        w[k] = p[k] - a[k];
    }
    const float n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                        u[0] * v[1] - u[1] * v[0]};
    const float area = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (area < 1e-6f)
        return false;
    if (std::fabs((n[0] * w[0] + n[1] * w[1] + n[2] * w[2]) / area) > 1e-3f)
        return false;
    const float uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2];
    const float vv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    const float uv = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    const float wu = w[0] * u[0] + w[1] * u[1] + w[2] * u[2];
    const float wv = w[0] * v[0] + w[1] * v[1] + w[2] * v[2];
    const float d = uu * vv - uv * uv;
    const float s = (vv * wu - uv * wv) / d, t = (uu * wv - uv * wu) / d;
    const float slack = 1e-3f;
    return s >= -slack && t >= -slack && s + t <= 1.0f + slack;
}

// Whether a lava surface stands over p (more than 0.001 above it).
bool underLava(const Quad &q, const float *p)
{
    const int triangles[2][3] = {{0, 1, 2}, {0, 2, 3}};
    for (const auto &t : triangles)
    {
        const float *a = q.p[t[0]], *b = q.p[t[1]], *c = q.p[t[2]];
        const float det = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2]);
        if (std::fabs(det) < 1e-6f)
            continue;
        const float l1 = ((p[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (p[2] - a[2])) / det;
        const float l2 = ((b[0] - a[0]) * (p[2] - a[2]) - (p[0] - a[0]) * (b[2] - a[2])) / det;
        if (l1 < -1e-3f || l2 < -1e-3f || l1 + l2 > 1.001f)
            continue;
        if (a[1] + l1 * (b[1] - a[1]) + l2 * (c[1] - a[1]) > p[1] + 1e-3f)
            return true;
    }
    return false;
}

} // namespace

int main()
{
    LandWorld world;
    std::vector<LandWorld::PackedChunk> chunks;
    while (!world.takePacked(WorldKind::GrandTour, 1.0f, chunks))
    {
    }
    std::vector<Quad> quads;
    std::map<Cell, bool> lavaCells; // the cells the lava's faces are in
    for (const LandWorld::PackedChunk &chunk : chunks)
        for (const BlockMesh::Range &range : chunk.solid.ranges)
            for (int q = 0; q + 3 < range.count; q += 4)
            {
                const BlockMesh::PackedVertex *v =
                    &chunk.solid.memory[static_cast<size_t>(range.first + q)];
                Quad quad;
                quad.texture = range.texture;
                quad.lavaTop = range.texture == LandTextures::LAVA && v[0].normal[1] > 20;
                float centre[3] = {0.0f, 0.0f, 0.0f};
                for (int c = 0; c < 4; ++c)
                    for (int k = 0; k < 3; ++k)
                    {
                        quad.p[c][k] = v[c].pos[k];
                        centre[k] += 0.25f * v[c].pos[k];
                    }
                quads.push_back(quad);
                if (range.texture == LandTextures::LAVA)
                    lavaCells[cellOf(centre)] = true;
            }

    // the faces in or next to a lava cell, by the cells they touch
    auto nearLava = [&](const float *p) {
        const Cell c = cellOf(p);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dz = -1; dz <= 1; ++dz)
                    if (lavaCells.count(std::make_tuple(std::get<0>(c) + dx, std::get<1>(c) + dy,
                                                        std::get<2>(c) + dz)))
                        return true;
        return false;
    };
    std::map<Cell, std::vector<size_t>> byCell;
    std::vector<size_t> near;
    for (size_t i = 0; i < quads.size(); ++i)
    {
        bool in = false;
        for (int c = 0; c < 4; ++c)
            in = in || nearLava(quads[i].p[c]);
        if (!in)
            continue;
        near.push_back(i);
        std::map<Cell, bool> touched;
        for (int c = 0; c < 4; ++c)
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dz = -1; dz <= 1; ++dz)
                    {
                        const Cell at = cellOf(quads[i].p[c]);
                        touched[std::make_tuple(std::get<0>(at) + dx, std::get<1>(at) + dy,
                                                std::get<2>(at) + dz)] = true;
                    }
        for (const auto &t : touched)
            byCell[t.first].push_back(i);
    }

    // every edge, at nine points along it
    long long edges = 0, open = 0;
    for (size_t i : near)
    {
        const Quad &quad = quads[i];
        for (int c = 0; c < 4; ++c)
        {
            const float *a = quad.p[c], *b = quad.p[(c + 1) % 4];
            if (std::fabs(a[0] - b[0]) + std::fabs(a[1] - b[1]) + std::fabs(a[2] - b[2]) < 1e-4f)
                continue; // the corner a triangle has twice
            ++edges;
            for (int s = 1; s < 10; ++s)
            {
                const float t = static_cast<float>(s) / 10.0f;
                float p[3];
                for (int k = 0; k < 3; ++k)
                    p[k] = a[k] + t * (b[k] - a[k]);
                if (!nearLava(p))
                    continue;
                bool met = false;
                const auto found = byCell.find(cellOf(p));
                if (found != byCell.end())
                    for (size_t j : found->second)
                    {
                        if (j == i)
                            continue;
                        const Quad &other = quads[j];
                        if (onTriangle(other.p[0], other.p[1], other.p[2], p) ||
                            onTriangle(other.p[0], other.p[2], other.p[3], p) ||
                            (other.lavaTop && underLava(other, p)))
                        {
                            met = true;
                            break;
                        }
                    }
                if (!met)
                {
                    if (open < 10)
                        std::printf("  an edge of a face (texture %u) meets nothing at (%.3f, "
                                    "%.3f, %.3f)\n",
                                    quad.texture, p[0], p[1], p[2]);
                    ++open;
                    break;
                }
            }
        }
    }
    std::printf("%zu lava cells, %zu faces near them, %lld edges, %lld meet nothing\n",
                lavaCells.size(), near.size(), edges, open);
    bool ok = lavaCells.size() > 100 && edges > 4000;
    if (!ok)
        std::printf("FAIL: too little lava to have checked anything\n");
    if (open != 0)
    {
        std::printf("FAIL: a crack beside the lava\n");
        ok = false;
    }
    std::printf(ok ? "LavaSeamCheck passed\n" : "LavaSeamCheck FAILED\n");
    return ok ? 0 : 1;
}
