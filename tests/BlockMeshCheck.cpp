// Checks how BlockMesh::pack() lays out a chunk's batches for its vertex
// buffer: the batches in texture order as the display lists drew them, one
// range per non-empty batch with its texture name, positions, texture
// coordinates and the lighting data unchanged, normals and colours as bytes
// that give the same values back, and the last vertex kept for the current
// values a draw leaves. Then how an Arena (in memory, as without OpenGL)
// places meshes in pages and which calls a pass makes: one per page and
// texture, the textures in order of their names, the ranges of one texture
// in the order of the meshes. Last, which pictures the lighting shader may
// draw without its cut-out (PixelArt::solid(), for
// BlockMesh::setCutoutPrograms()), and which way round the faces in front are
// wound under a camera, the water's reflection and the Top view
// (counterClockwiseFront(), for Faces::CullSolidBacks). No OpenGL.
#include "BlockMesh.h"
#include "LandTextures.h"
#include "MatrixMath.h"
#include "PixelArt.h"

#include <cmath>
#include <cstdio>

static BlockMesh::Vertex vertex(float x, float nx, float ny, float nz, float shade, float glow)
{
    BlockMesh::Vertex v = {};
    v.pos[0] = x;
    v.pos[1] = -40.0f + x;
    v.pos[2] = 3500.0f - x;
    v.normal[0] = nx;
    v.normal[1] = ny;
    v.normal[2] = nz;
    v.uv[0] = -700.0f + x;
    v.uv[1] = 0.25f * x;
    v.color[0] = shade;
    v.color[1] = shade;
    v.color[2] = 1.0f;
    v.extra[0] = glow;
    v.extra[1] = 1.1f;
    v.extra[2] = 1.6129f;
    v.extra[3] = 0.015833f;
    return v;
}

// Whether the triangle comes out counter-clockwise on the screen (in
// normalised device coordinates) under these OpenGL matrices.
static bool screenCounterClockwise(const float modelview[16], const float projection[16],
                                   const float (&triangle)[3][3])
{
    float clip[16];
    multiply(projection, modelview, clip);
    float x[3], y[3];
    for (int i = 0; i < 3; ++i)
    {
        float p[4];
        for (int row = 0; row < 4; ++row)
            p[row] = clip[row] * triangle[i][0] + clip[4 + row] * triangle[i][1] +
                     clip[8 + row] * triangle[i][2] + clip[12 + row];
        x[i] = p[0] / p[3];
        y[i] = p[1] / p[3];
    }
    return (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]) > 0.0f;
}

int main()
{
    bool ok = true;
    auto expect = [&](bool condition, const char *what) {
        if (!condition)
        {
            std::printf("%s FAILED\n", what);
            ok = false;
        }
    };

    expect(sizeof(BlockMesh::PackedVertex) == 44, "44 bytes a vertex");

    BlockMesh::Batches batches(5);
    batches[1] = {vertex(1, 1, 0, 0, 0.85f, -2.5f), vertex(2, -1, 0, 0, 0.9f, 0.0f),
                  vertex(3, 0, 1, 0, 0.95f, 1.3f), vertex(4, 0, -1, 0, 1.0f, -1.0f)};
    batches[3] = {vertex(5, 0, 0, 1, 0.85f, 0.5f), vertex(6, 0, 0, -1, 0.9f, 0.0f),
                  vertex(7, 0.7071f, 0, 0.7071f, 1.0f, 0.0f), vertex(8, 0, 1, 0, 0.9f, 0.2f)};
    const std::vector<unsigned int> textures = {10, 11, 12, 13, 14};

    const BlockMesh::Mesh mesh = BlockMesh::pack(batches, textures);
    expect(mesh.page == -1, "pack() puts it in no arena");
    expect(mesh.ranges.size() == 2, "one range per non-empty batch");
    expect(mesh.ranges.size() == 2 && mesh.ranges[0].texture == 11 && mesh.ranges[0].first == 0 &&
               mesh.ranges[0].count == 4,
           "first range: texture 1's name, vertices 0..3");
    expect(mesh.ranges.size() == 2 && mesh.ranges[1].texture == 13 && mesh.ranges[1].first == 4 &&
               mesh.ranges[1].count == 4,
           "second range: texture 3's name, vertices 4..7");
    expect(mesh.memory.size() == 8, "all vertices kept");
    expect(BlockMesh::bytes(mesh) == 8 * 44, "bytes()");

    // the vertices in the same order, values as the display list had them
    size_t i = 0;
    for (const std::vector<BlockMesh::Vertex> &batch : batches)
        for (const BlockMesh::Vertex &v : batch)
        {
            const BlockMesh::PackedVertex &p = mesh.memory[i++];
            bool same = true;
            for (int k = 0; k < 3; ++k)
                same = same && p.pos[k] == v.pos[k];
            for (int k = 0; k < 2; ++k)
                same = same && p.uv[k] == v.uv[k];
            for (int k = 0; k < 4; ++k)
                same = same && p.extra[k] == v.extra[k];
            // signed bytes read back as b / 127 (OpenGL 4.2 and later)
            for (int k = 0; k < 3; ++k)
                same = same && std::fabs(static_cast<float>(p.normal[k]) / 127.0f - v.normal[k]) <
                                   0.5f / 127.0f + 1e-6f;
            for (int k = 0; k < 3; ++k)
                same = same && std::fabs(static_cast<float>(p.color[k]) / 255.0f - v.color[k]) <
                                   0.5f / 255.0f + 1e-6f;
            same = same && p.color[3] == 255;
            if (!same)
            {
                std::printf("vertex %d differs\n", static_cast<int>(i - 1));
                ok = false;
            }
        }
    // block faces face along an axis: those normals are exact
    expect(mesh.memory[0].normal[0] == 127 && mesh.memory[1].normal[0] == -127 &&
               mesh.memory[2].normal[1] == 127,
           "axis normals exact");
    expect(mesh.last.pos[0] == 8.0f && mesh.last.extra[0] == 0.2f, "last vertex kept");

    const BlockMesh::Mesh empty = BlockMesh::pack(BlockMesh::Batches(3), textures);
    expect(empty.ranges.empty() && empty.memory.empty(), "empty batches: nothing to draw");

    // An arena of 10-vertex pages, in memory (no OpenGL here).
    BlockMesh::Arena arena(10);
    const BlockMesh::Mesh a = arena.add(BlockMesh::pack(batches, textures)); // 8 vertices
    const BlockMesh::Mesh none = arena.add(BlockMesh::pack(BlockMesh::Batches(3), textures));
    BlockMesh::Batches two(5);
    two[3] = {vertex(9, 0, 1, 0, 1.0f, 0.0f), vertex(10, 0, 1, 0, 1.0f, 0.0f)};
    const BlockMesh::Mesh b = arena.add(BlockMesh::pack(two, textures)); // fits after a
    BlockMesh::Batches big(5);
    for (int k = 0; k < 12; ++k)
        big[k % 2 == 0 ? 0 : 3].push_back(
            vertex(20.0f + static_cast<float>(k), 0, 1, 0, 1.0f, 0.0f));
    const BlockMesh::Mesh c = arena.add(BlockMesh::pack(big, textures)); // a page of its own
    expect(a.page == 0 && b.page == 0 && c.page == 1,
           "pages filled in turn, a large mesh gets its own");
    expect(none.page == -1 && none.ranges.empty(), "an empty mesh takes no room");
    expect(a.memory.empty() && b.memory.empty(), "the arena took the vertices");
    expect(b.ranges.size() == 1 && b.ranges[0].first == 8 && b.ranges[0].count == 2,
           "ranges count from the page's start");
    expect(c.ranges.size() == 2 && c.ranges[0].first == 0 && c.ranges[1].first == 6,
           "a new page starts at 0");
    expect(arena.bytes() == 22 * 44 && arena.capacity() == 22 * 44 && arena.buffers() == 2,
           "bytes(), capacity(), buffers()");
    arena.compact(); // needs OpenGL 3.1: leaves it as it is here
    expect(arena.buffers() == 2, "compact() without OpenGL changes nothing");

    const std::vector<BlockMesh::Arena::Call> calls = arena.plan({&c, &none, &a, &b});
    // page 0: texture 11 (a), texture 13 (a then b); page 1: texture 10, 13 (c)
    expect(calls.size() == 4, "one call per page and texture");
    if (calls.size() == 4)
    {
        expect(calls[0].buffer == 0 && calls[0].texture == 11 &&
                   calls[0].first == std::vector<int>{0} && calls[0].count == std::vector<int>{4},
               "page 0, texture 11");
        expect(calls[1].buffer == 0 && calls[1].texture == 13 &&
                   calls[1].first == std::vector<int>({4, 8}) &&
                   calls[1].count == std::vector<int>({4, 2}),
               "page 0, texture 13: a's range, then b's");
        expect(calls[2].buffer == 1 && calls[2].texture == 10 &&
                   calls[2].first == std::vector<int>{0} && calls[2].count == std::vector<int>{6},
               "page 1, texture 10");
        expect(calls[3].buffer == 1 && calls[3].texture == 13 &&
                   calls[3].first == std::vector<int>{6} && calls[3].count == std::vector<int>{6},
               "page 1, texture 13");
    }
    expect(arena.plan({&none}).empty(), "nothing to draw: no calls");
    expect(calls.size() == 4 && calls[0].material == 0.0f && calls[3].material == 0.0f,
           "no materials given: every range is made of none");

    // what each texture is made of goes with its ranges (Materials::tag()),
    // and ranges of one texture but different materials are drawn apart
    const std::vector<float> materials = {0.0f, 3.25f, 0.0f, 6.0f};
    const BlockMesh::Mesh tagged = BlockMesh::pack(batches, textures, materials);
    expect(tagged.ranges.size() == 2 && tagged.ranges[0].material == 3.25f &&
               tagged.ranges[1].material == 6.0f,
           "materials[t] goes with batch t's range");
    const BlockMesh::Mesh past = BlockMesh::pack(big, textures, {0.0f, 2.0f});
    expect(past.ranges.size() == 2 && past.ranges[0].material == 0.0f &&
               past.ranges[1].material == 0.0f,
           "textures past the end of materials are made of none");
    BlockMesh::Arena tags(64);
    const BlockMesh::Mesh plain = tags.add(BlockMesh::pack(two, textures));
    const BlockMesh::Mesh ice = tags.add(BlockMesh::pack(two, textures, {0.0f, 0.0f, 0.0f, 6.0f}));
    const std::vector<BlockMesh::Arena::Call> split = tags.plan({&plain, &ice});
    expect(split.size() == 2 && split[0].texture == 13 && split[1].texture == 13 &&
               split[0].material == 0.0f && split[1].material == 6.0f,
           "one texture, two materials: two calls");

    // windows of one mesh: each mesh's textures on their own, in mesh order
    const std::vector<BlockMesh::Arena::Call> one = arena.plan({&b, &a}, 1);
    expect(one.size() == 3 && one[0].texture == 13 && one[0].first == std::vector<int>{8} &&
               one[1].texture == 11 && one[2].texture == 13 && one[2].first == std::vector<int>{4},
           "window 1: b, then a's two textures");
    // a window of two takes both together again
    expect(arena.plan({&b, &a}, 2).size() == 2, "window 2: one call per texture");

    // which window for which card (ADR 0018)
    expect(BlockMesh::windowFor("NVIDIA Corporation") == 0 &&
               BlockMesh::windowFor("ATI Technologies Inc.") == 1 &&
               BlockMesh::windowFor("Intel") == 1 && BlockMesh::windowFor(nullptr) == 1,
           "windowFor(): NVIDIA all at once, others one chunk at a time");
    arena.forget();
    expect(arena.bytes() == 0 && arena.buffers() == 0, "forget() empties it");

    // Solid: no texel under half opaque, so a cut-out (alpha < 0.5) never
    // throws any of it away, even averaged into the mip levels.
    PixelArt::Image picture(4 * 4 * 4, 255);
    expect(PixelArt::solid(picture), "an opaque picture is solid");
    picture[7] = 128;
    expect(PixelArt::solid(picture), "alpha 128 is still solid");
    picture[7] = 127;
    expect(!PixelArt::solid(picture), "alpha 127 is a hole");
    expect(!PixelArt::solid(PixelArt::Image()), "no picture is not solid");
    expect(!PixelArt::solid(PixelArt::Image(3, 255)), "less than one texel is not solid");
    expect(!PixelArt::solid(PixelArt::Image(9, 255)), "a broken last texel is not solid");
    expect(!PixelArt::solid(PixelArt::blank(4)), "a blank picture is not solid");
    expect(PixelArt::solid(LandTextures::make(LandTextures::STONE)), "stone is solid");
    expect(PixelArt::solid(LandTextures::make(LandTextures::DIRT)), "dirt is solid");
    // drawSeeThrough() draws them through Arena::draw: kOpaque (ADR 0028)
    expect(PixelArt::solid(LandTextures::make(LandTextures::WATER)), "water has no holes");
    expect(PixelArt::solid(LandTextures::make(LandTextures::WINDOW)), "glass has no holes");
    expect(!PixelArt::solid(LandTextures::make(LandTextures::LEAVES_OAK)), "oak leaves have holes");
    expect(!PixelArt::solid(LandTextures::make(LandTextures::TALL_GRASS)), "tall grass has holes");
    expect(!PixelArt::uploadedSolid(12345u), "a name never uploaded is not solid");

    // counterClockwiseFront() against the picture itself: a face the camera
    // sees, wound counter-clockwise round its normal, comes out on the screen
    // counter-clockwise exactly when it says so (ADR 0029).
    float camera[16], lens[16];
    const float eye[3] = {10.0f, 20.0f, 30.0f}, centre[3] = {0.0f, 0.0f, 0.0f};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    lookAt(eye, centre, up, camera);
    perspective(60.0f, 1.6f, 0.1f, 1000.0f, lens);
    const float top[3][3] = {{0, 0, 0}, {0, 0, 1}, {1, 0, 0}};    // normal +y
    const float bottom[3][3] = {{0, 5, 0}, {1, 5, 0}, {0, 5, 1}}; // normal -y, above the water
    expect(BlockMesh::counterClockwiseFront(camera, lens) &&
               screenCounterClockwise(camera, lens, top),
           "a camera keeps the winding");
    // the water's reflection (PostEffects): y -> -y round the water at 0; it
    // sees the undersides of what is above the water
    float mirror[16], mirrored[16];
    identity(mirror);
    mirror[5] = -1.0f;
    multiply(camera, mirror, mirrored);
    expect(!BlockMesh::counterClockwiseFront(mirrored, lens) &&
               !screenCounterClockwise(mirrored, lens, bottom),
           "the reflection turns it round");
    // the Top view (TrainView): straight down, near 230 behind far -400
    float turn[16], move[16], topView[16], topLens[16];
    rotationX(-90.0f, turn);
    translation(-20.0f, 0.0f, 30.0f, move);
    multiply(turn, move, topView);
    ortho(-160.0f, 160.0f, -100.0f, 100.0f, 230.0f, -400.0f, topLens);
    expect(!BlockMesh::counterClockwiseFront(topView, topLens) &&
               !screenCounterClockwise(topView, topLens, top),
           "the Top view turns it round");
    ortho(-160.0f, 160.0f, -100.0f, 100.0f, 0.1f, 1000.0f, topLens);
    expect(BlockMesh::counterClockwiseFront(camera, topLens) &&
               screenCounterClockwise(camera, topLens, top),
           "an ordinary ortho keeps it");

    // bounds(): the water's own box, so the frame can skip copying the
    // picture for water out of view (LandWorld::waterInView)
    {
        float lo[3] = {7.0f, 7.0f, 7.0f}, hi[3] = {7.0f, 7.0f, 7.0f};
        BlockMesh::Batches noWater(3);
        expect(!BlockMesh::bounds(noWater, 0.5f, lo, hi) && lo[0] == 7.0f && hi[2] == 7.0f,
               "no vertices: no box, lo and hi untouched");
        BlockMesh::Batches water(3);
        BlockMesh::Vertex corner = {};
        corner.pos[0] = 2.0f;
        water[1].push_back(corner);
        corner.pos[0] = -3.0f, corner.pos[1] = 4.0f, corner.pos[2] = 9.0f;
        water[2].push_back(corner);
        expect(BlockMesh::bounds(water, 0.5f, lo, hi) && lo[0] == -3.5f && hi[0] == 2.5f &&
                   lo[1] == -0.5f && hi[1] == 4.5f && lo[2] == -0.5f && hi[2] == 9.5f,
               "the box round every batch's vertices, widened by the margin");
        std::vector<BlockMesh::PackedVertex> packed(2, BlockMesh::PackedVertex());
        packed[0].pos[0] = 1.0f, packed[0].pos[1] = -2.0f, packed[0].pos[2] = 3.0f;
        packed[1].pos[0] = 5.0f, packed[1].pos[1] = 6.0f, packed[1].pos[2] = -7.0f;
        expect(BlockMesh::bounds(packed, 0.0f, lo, hi) && lo[0] == 1.0f && hi[0] == 5.0f &&
                   lo[1] == -2.0f && hi[1] == 6.0f && lo[2] == -7.0f && hi[2] == 3.0f,
               "the same for packed vertices (VulkanTerrain)");
        expect(!BlockMesh::bounds(std::vector<BlockMesh::PackedVertex>(), 0.0f, lo, hi),
               "no packed vertices: no box");
    }

    std::printf(ok ? "BlockMeshCheck passed\n" : "BlockMeshCheck FAILED\n");
    return ok ? 0 : 1;
}
