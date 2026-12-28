// Checks that every face of the islands' blocks (LandWorld::takePacked, the scenery and the flat
// island the editor uses) and of the sea floor's (OceanWorld::takePacked) that has a solid texture
// is wound counter-clockwise seen from the side its normal points to: LandWorld::draw and
// OceanWorld::draw cull the backs of those faces (ADR 0029), so one wound the other way would
// vanish from in front and show from behind. The textures with holes (leaves, flowers, kelp) keep
// both sides and are not checked. The water's faces are wound the same way (with the camera in the
// water its two sides are drawn apart), and corners in one place move alike (LandWaterMotion.h),
// or a crack would open between their faces. No OpenGL.
#include "BlockMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "OceanWorld.h"
#include "PixelArt.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace
{

// The turn of the triangle a, b, c round the normal: positive when it is
// counter-clockwise seen from the normal's side.
float turn(const BlockMesh::PackedVertex &a, const BlockMesh::PackedVertex &b,
           const BlockMesh::PackedVertex &c, const float normal[3])
{
    float u[3], v[3];
    for (int k = 0; k < 3; ++k)
    {
        u[k] = b.pos[k] - a.pos[k];
        v[k] = c.pos[k] - a.pos[k];
    }
    const float cross[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                            u[0] * v[1] - u[1] * v[0]};
    return cross[0] * normal[0] + cross[1] * normal[1] + cross[2] * normal[2];
}

struct Count
{
    long long faces = 0, backwards = 0;
};

// The faces of a solid mesh that have a solid texture (solid: by texture number).
void checkMesh(const char *name, const BlockMesh::Mesh &mesh, const std::vector<bool> &solid,
               Count &count)
{
    for (const BlockMesh::Range &range : mesh.ranges)
    {
        if (range.texture >= solid.size() || !solid[range.texture])
            continue;
        for (int q = 0; q + 3 < range.count; q += 4)
        {
            const BlockMesh::PackedVertex *v = &mesh.memory[static_cast<size_t>(range.first + q)];
            const float normal[3] = {static_cast<float>(v[0].normal[0]),
                                     static_cast<float>(v[0].normal[1]),
                                     static_cast<float>(v[0].normal[2])};
            ++count.faces;
            // both of the triangles OpenGL makes of the quad; a face cut to
            // a triangle (the lava's, LandFluidMesh.cpp addSidePart()) has a
            // corner twice, and one of no area, which shows from neither side
            const float first = turn(v[0], v[1], v[2], normal);
            const float second = turn(v[0], v[2], v[3], normal);
            if (!(first >= 0.0f && second >= 0.0f && first + second > 0.0f))
            {
                if (count.backwards < 5)
                    std::printf("  %s, texture %u: a face at (%.2f, %.2f, %.2f) wound backwards\n",
                                name, range.texture, v[0].pos[0], v[0].pos[1], v[0].pos[2]);
                ++count.backwards;
            }
        }
    }
}

// How each place's corners move (the part of the mark that says so), over all chunks.
struct Corners
{
    std::map<std::array<int, 3>, int> moves;
    int apart = 0;
};

void checkCorners(const BlockMesh::Mesh &water, Corners &corners)
{
    for (const BlockMesh::PackedVertex &v : water.memory)
    {
        std::array<int, 3> at{};
        for (size_t k = 0; k < 3; ++k)
            at[k] = static_cast<int>(std::lround(v.pos[k] * 1000.0f));
        const int moves = static_cast<int>(std::floor(-v.extra[0] - 0.5f + 0.001f));
        const auto found = corners.moves.emplace(at, moves);
        if (found.second || found.first->second == moves)
            continue;
        if (corners.apart++ < 5)
            std::printf("  water: corners at (%.2f, %.2f, %.2f) move as %d and %d\n",
                        static_cast<double>(v.pos[0]), static_cast<double>(v.pos[1]),
                        static_cast<double>(v.pos[2]), found.first->second, moves);
    }
}

void checkIsland(WorldKind kind, const char *name, const std::vector<bool> &solid, Count &count,
                 Count &water, Corners &corners)
{
    const std::vector<bool> all(solid.size(), true);
    LandWorld world;
    std::vector<LandWorld::PackedChunk> chunks;
    while (!world.takePacked(kind, 1.0f, chunks))
    {
    }
    for (const LandWorld::PackedChunk &chunk : chunks)
    {
        checkMesh(name, chunk.solid, solid, count);
        checkMesh("water", chunk.water, all, water);
        checkCorners(chunk.water, corners);
    }
}

// The sea floor, with the sea bed beyond its grid (the first chunk).
void checkSeaFloor(Count &count, int &solids)
{
    OceanWorld ocean;
    std::vector<BlockMesh::PackedChunk> chunks;
    while (!ocean.takePacked(chunks))
    {
    }
    std::vector<bool> solid;
    for (const OceanWorld::Picture &picture : ocean.pictures())
    {
        solid.push_back(picture.used && PixelArt::solid(picture.pixels));
        solids += solid.back() ? 1 : 0;
    }
    for (const BlockMesh::PackedChunk &chunk : chunks)
        checkMesh("sea floor", chunk.solid, solid, count);
}

} // namespace

int main()
{
    std::vector<bool> solid(LandTextures::TEXTURE_COUNT);
    int solids = 0;
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
    {
        solid[static_cast<size_t>(t)] = PixelArt::solid(LandTextures::make(t));
        solids += solid[static_cast<size_t>(t)] ? 1 : 0;
    }

    Count scenery, flat, canyon, park, sea, water;
    Corners corners;
    int seaSolids = 0;
    checkIsland(WorldKind::GrandTour, "scenery", solid, scenery, water, corners);
    checkIsland(WorldKind::Flat, "flat island", solid, flat, water, corners);
    checkIsland(WorldKind::Canyon, "canyon", solid, canyon, water, corners);
    checkIsland(WorldKind::Park, "park", solid, park, water, corners);
    checkSeaFloor(sea, seaSolids);
    std::printf("%d solid textures; scenery: %lld faces, %lld backwards; flat: %lld faces, %lld "
                "backwards\n",
                solids, scenery.faces, scenery.backwards, flat.faces, flat.backwards);
    std::printf("canyon: %lld faces, %lld backwards\n", canyon.faces, canyon.backwards);
    std::printf("park: %lld faces, %lld backwards\n", park.faces, park.backwards);
    std::printf("sea floor: %d solid textures, %lld faces, %lld backwards\n", seaSolids, sea.faces,
                sea.backwards);
    std::printf("water: %lld faces, %lld backwards; %zu corners, %d that do not move alike\n",
                water.faces, water.backwards, corners.moves.size(), corners.apart);

    bool ok = water.faces > 1000 && solids > 10 && scenery.faces > 100000 && flat.faces > 1000 &&
              canyon.faces > 100000 && park.faces > 50000 && seaSolids > 5 && sea.faces > 10000;
    if (!ok)
        std::printf("FAIL: too few solid textures or faces to have checked anything\n");
    if (scenery.backwards != 0 || flat.backwards != 0 || canyon.backwards != 0 ||
        park.backwards != 0 || sea.backwards != 0)
    {
        std::printf("FAIL: faces with a solid texture wound backwards\n");
        ok = false;
    }
    if (water.backwards != 0 || corners.apart != 0)
    {
        std::printf("FAIL: the water's faces wound backwards, or not joined\n");
        ok = false;
    }
    std::printf(ok ? "LandWindingCheck passed\n" : "LandWindingCheck FAILED\n");
    return ok ? 0 : 1;
}
