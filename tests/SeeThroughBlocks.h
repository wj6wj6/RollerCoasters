// The flat island has no water and no glass: these make some for the parity
// checks, as LandWorld makes their faces (a pond, and a glass tank with water
// in it on the east shore), each a chunk of its own with only those faces.
// SeaParityCheck draws them through the sea's pictures (steps 8e, 9c),
// SunParityCheck and TerrainParityCheck straight into the window (step 10e).
#pragma once

#include "BlockMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"

#include <vector>

// Step 9c: the glass tank's north-west corner on the grass (x, z; tank())
const float kTank[2] = {85.0f, -22.0f};

// Water on the flat island's grass (which is at y 0), as LandWorld's
// addWaterFaces makes the faces of water blocks: `across` x `along` blocks
// from (x, z), its top `top` up and open to the sky, its corners bobbing
// (waterMark), and its four sides falling to the grass, their bottom
// corners still.
inline void addWater(float x0, float z0, int across, int along, float top,
                     BlockMesh::Batches &batches)
{
    const float block = 2.5f;
    const float lo[2] = {x0, z0}, hi[2] = {x0 + across * block, z0 + along * block};
    const float bob = -1.5f, still = -0.5f; // LandWorld's waterMark(true / false, false, 0)
    std::vector<BlockMesh::Vertex> &out = batches[LandTextures::WATER];
    auto corner = [&](float x, float y, float z, const float n[3], float mark) {
        BlockMesh::Vertex v;
        v.pos[0] = x;
        v.pos[1] = y;
        v.pos[2] = z;
        for (int k = 0; k < 3; ++k)
        {
            v.normal[k] = n[k];
            v.color[k] = 1.0f;
        }
        v.uv[0] = x / block;
        v.uv[1] = z / block;
        v.extra[0] = mark;
        v.extra[1] = v.extra[2] = 0.0f;
        v.extra[3] = 1.0f; // open to the sky
        out.push_back(v);
    };
    const float up[3] = {0.0f, 1.0f, 0.0f};
    for (int i = 0; i < across; ++i)
        for (int k = 0; k < along; ++k)
        {
            const float x = lo[0] + i * block, z = lo[1] + k * block;
            corner(x, top, z, up, bob);
            corner(x, top, z + block, up, bob);
            corner(x + block, top, z + block, up, bob);
            corner(x + block, top, z, up, bob);
        }
    // the sides, a block wide each: east (+x), west, south (+z), north
    const float sides[4][3] = {
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}};
    for (const float *n : sides)
        for (int i = 0; i < (n[0] != 0.0f ? along : across); ++i)
        {
            float a[2], b[2]; // the face's two upright edges (x, z)
            if (n[0] != 0.0f)
            {
                a[0] = b[0] = n[0] > 0.0f ? hi[0] : lo[0];
                a[1] = lo[1] + i * block;
                b[1] = a[1] + block;
            }
            else
            {
                a[1] = b[1] = n[2] > 0.0f ? hi[1] : lo[1];
                a[0] = lo[0] + i * block;
                b[0] = a[0] + block;
            }
            corner(a[0], 0.0f, a[1], n, still);
            corner(a[0], top, a[1], n, bob);
            corner(b[0], top, b[1], n, bob);
            corner(b[0], 0.0f, b[1], n, still);
        }
}

// Glass blocks on the grass, as LandWorld's addGlassFaces makes their
// faces: a box `across` x `high` x `along` blocks from (x, 0, z), its sides
// (the east one only with `east`) and its top (none between two panes,
// none on the grass).
inline void addGlass(float x0, float z0, int across, int high, int along, bool east,
                     BlockMesh::Batches &batches)
{
    const float block = 2.5f;
    std::vector<BlockMesh::Vertex> &out = batches[LandTextures::WINDOW];
    // a face of one block: its corner, the two edges from it, its normal
    auto face = [&](const float o[3], const float u[3], const float v[3], const float n[3]) {
        const float corners[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};
        for (const float *c : corners)
        {
            BlockMesh::Vertex vertex;
            for (int k = 0; k < 3; ++k)
            {
                vertex.pos[k] = o[k] + (u[k] * c[0] + v[k] * c[1]) * block;
                vertex.normal[k] = n[k];
                vertex.color[k] = 0.95f; // addGlassFaces' shade
            }
            vertex.uv[0] = c[0];
            vertex.uv[1] = 1.0f - c[1];
            vertex.extra[0] = vertex.extra[1] = vertex.extra[2] = 0.0f;
            vertex.extra[3] = 1.0f; // open to the sky
            out.push_back(vertex);
        }
    };
    const float x1 = x0 + across * block, z1 = z0 + along * block, y1 = high * block;
    const float eastward[3] = {1.0f, 0.0f, 0.0f}, west[3] = {-1.0f, 0.0f, 0.0f};
    const float south[3] = {0.0f, 0.0f, 1.0f}, north[3] = {0.0f, 0.0f, -1.0f};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    for (int j = 0; j < high; ++j)
    {
        const float y = j * block;
        for (int k = 0; k < along; ++k)
        {
            const float z = z0 + k * block;
            const float e[3] = {x1, y, z}, w[3] = {x0, y, z};
            if (east)
                face(e, south, up, eastward);
            face(w, south, up, west);
        }
        for (int i = 0; i < across; ++i)
        {
            const float x = x0 + i * block;
            const float s[3] = {x, y, z1}, n[3] = {x, y, z0};
            face(s, eastward, up, south);
            face(n, eastward, up, north);
        }
    }
    for (int i = 0; i < across; ++i)
        for (int k = 0; k < along; ++k)
        {
            const float o[3] = {x0 + i * block, y1, z0 + k * block};
            face(o, eastward, south, up);
        }
}

// One chunk of the island's batches, with the textures by number.
inline BlockMesh::PackedChunk packChunk(const BlockMesh::Batches &water,
                                        const BlockMesh::Batches &glass, const float lo[3],
                                        const float hi[3])
{
    std::vector<unsigned int> numbers(LandTextures::TEXTURE_COUNT);
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        numbers[static_cast<size_t>(t)] = static_cast<unsigned int>(t);
    BlockMesh::PackedChunk chunk;
    chunk.water = BlockMesh::pack(water, numbers);
    chunk.glass = BlockMesh::pack(glass, numbers);
    for (int k = 0; k < 3; ++k)
    {
        chunk.lo[k] = lo[k];
        chunk.hi[k] = hi[k];
    }
    return chunk;
}

// A pond: 6 x 6 blocks of water, its top 2.2 up. One chunk with only
// water in it.
inline BlockMesh::PackedChunk pond()
{
    BlockMesh::Batches water(LandTextures::TEXTURE_COUNT), glass(LandTextures::TEXTURE_COUNT);
    addWater(40.0f, -25.0f, 6, 6, 2.2f, water);
    const float lo[3] = {40.0f, 0.0f, -25.0f}, hi[3] = {55.0f, 2.2f, -10.0f};
    return packChunk(water, glass, lo, hi);
}

// Water in the air west of the pond, 2 x 2 blocks, its top 10 up: as the fall
// beside a pond, seen from in the pond through the pond's own side.
const float kHungWater[2] = {20.0f, -27.0f};
inline BlockMesh::PackedChunk hungWater()
{
    BlockMesh::Batches water(LandTextures::TEXTURE_COUNT), glass(LandTextures::TEXTURE_COUNT);
    addWater(kHungWater[0], kHungWater[1], 2, 2, 10.0f, water);
    const float lo[3] = {kHungWater[0], 0.0f, kHungWater[1]},
                hi[3] = {kHungWater[0] + 5.0f, 10.0f, kHungWater[1] + 5.0f};
    return packChunk(water, glass, lo, hi);
}

// Step 9c: a glass tank near the island's east shore, 4 x 3 x 4 blocks,
// open to the sea (no east wall), with 2 x 2 blocks of water 5 up in it
// against that open side: its panes seen in the scene and mirrored in the
// sea, and the water's east face too (in the mirror drawn as the blocks
// are, moving and lit as OpenGL's lighting shader does it).
inline BlockMesh::PackedChunk tank()
{
    BlockMesh::Batches water(LandTextures::TEXTURE_COUNT), glass(LandTextures::TEXTURE_COUNT);
    addWater(kTank[0] + 5.0f, kTank[1] + 2.5f, 2, 2, 5.0f, water);
    addGlass(kTank[0], kTank[1], 4, 3, 4, false, glass);
    const float lo[3] = {kTank[0], 0.0f, kTank[1]},
                hi[3] = {kTank[0] + 10.0f, 7.5f, kTank[1] + 10.0f};
    return packChunk(water, glass, lo, hi);
}
