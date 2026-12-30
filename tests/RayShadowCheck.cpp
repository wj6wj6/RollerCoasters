// Ray-traced shadows in Vulkan (ADR 0037: VulkanRays, sun.frag's SUN_RAYS builds), on a card that
// can trace rays (lavapipe, Mesa's Vulkan in software, can) and as on one that cannot:
//   1. a little world of three pieces, a stone floor, a stone slab above it and a sheet of oak
//      leaves, seen from above: every point of the floor that should lie in the slab's shadow, worked
//      out here from the sun's direction, is dark, every other one lit; and under the leaves each
//      texel of the picture by itself, its holes lit (VulkanRays::holes, rayTracing.glsl's rayHole)
//      The same with a picture of leaves that has no holes, put in while it runs, and in a world of
//      stone alone. And a wall of leaves the sun shines on from behind: they do not shade themselves;
//      nor does a plant beside a lamp, which way ever the wind bends it. And what moves (as the
//      animals do: VulkanTerrain::setMoving) casts its shadow where it is now, no longer where it was;
//      and the sea's creatures stand in the rays' scene, each box where it is drawn. A swaying
//      plant's shadow sways with it (VulkanPlantRays). Under water the sun's light is bent at the
//      surface, a shadow's edges are softer and move with the ripples, and nothing is lighter in
//      a shadow than it would be out of it
//   2. the flat island with a ride: the shadows from rays lie where the shadow maps' do, and the
//      train's go along with it
//   3. the little world again as a stream of pieces (ADR 0045: VulkanTerrain::beginStream), whose
//      shapes are built in the frames' own commands: rays switched on while it runs (the maps until
//      the shapes are there), a piece replaced, dropped and hidden, other pictures, a swaying plant,
//      and switched off long enough for the shapes to be let go of: the shadows always lie where
//      the sun says the pieces shown cast them
//   4. switched off, or on a card without ray tracing (VulkanRenderer::allowRayTracing), the picture
//      is the maps' own to the pixel
// The validation layer finds nothing wrong in any of it. Before all that, without a card, the table
// of the textures' holes.
//
// Skipped without a Vulkan card or a screen unless --require; --require-validation also fails it
// without the validation layer. --save <prefix> writes the pictures as <prefix>-<name>.ppm.
#include "BlockMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "PictureCheck.h"
#include "PixelArt.h"
#include "SunLight.h"
#include "TestTrack.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrainModel.h"
#include "VulkanRays.h"
#include "VulkanRide.h"
#include "VulkanSeaLife.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const float kHour = 8.0f; // a low sun: the shadows lie well beside what casts them
using Picture = std::vector<unsigned char>;

//************************************************************************
//
// * The table of holes, without a card
//========================================================================
void checkHoles()
{
    // 8 x 8, solid but for two texels; then one of 2 x 2, all holes
    std::vector<unsigned char> a(8 * 8 * 4, 255), b(2 * 2 * 4, 0);
    const auto pierce = [&](int x, int y, unsigned char alpha) {
        a[static_cast<size_t>((y * 8 + x) * 4 + 3)] = alpha;
    };
    pierce(3, 0, 127); // just a hole
    pierce(4, 0, 128); // just not
    pierce(1, 5, 0);
    const std::vector<uint32_t> words = VulkanRays::holes({{&a, true}, {&b, false}});
    const auto solid = [&](size_t picture, uint32_t x, uint32_t y) {
        const uint32_t start = words[picture * 2];
        const uint32_t side = words[picture * 2 + 1] & ~VulkanRays::kWraps;
        const uint32_t i = y * side + x;
        return (words[start + i / 32] >> (i % 32) & 1u) != 0;
    };
    bool ok = words.size() == 4 + 2 + 1 && words[1] == (8u | VulkanRays::kWraps) && words[3] == 2u;
    for (uint32_t y = 0; y < 8 && ok; ++y)
        for (uint32_t x = 0; x < 8 && ok; ++x)
            ok = solid(0, x, y) != ((x == 3 && y == 0) || (x == 1 && y == 5));
    for (uint32_t i = 0; i < 4 && ok; ++i)
        ok = !solid(1, i % 2, i / 2);
    expect(ok, "the textures' holes as bits: alpha under 128, each picture's own size");
}

//************************************************************************
//
// * The little world
//========================================================================
// Level sheets, all facing up: the floor at y 0, the slab and the leaves.
struct Sheet
{
    float x0, z0, x1, z1, y;
};
const Sheet kFloor = {-40.0f, -40.0f, 40.0f, 40.0f, 0.0f};
const Sheet kSlab = {-22.0f, -8.0f, -10.0f, 8.0f, 6.0f};
// A step as high as a block, alone on the floor.
const Sheet kStep = {-4.0f, -8.0f, 4.0f, 8.0f, 1.0f};
const float kLowHour = 6.7f; // the sun just up
// Medium's maps, Low's (no coarse one), coarser ones than any, some that do
// not divide into tiles (VulkanShadowTiles), and High's again.
const int kMapSizes[][2] = {{1024, 2048}, {1024, 0}, {512, 0}, {300, 700}, {2048, 4096}};
const float kLeafSize = 16.0f; // one picture across all of it
const Sheet kLeaf = {4.0f, -8.0f, 4.0f + kLeafSize, -8.0f + kLeafSize, 2.0f};

void addSheet(const Sheet &s, float repeat, std::vector<BlockMesh::Vertex> &out)
{
    // counted round as the world's tops are: (0,0) (0,1) (1,1) (1,0)
    const float corners[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};
    for (const float *c : corners)
    {
        BlockMesh::Vertex v;
        v.pos[0] = s.x0 + (s.x1 - s.x0) * c[0];
        v.pos[1] = s.y;
        v.pos[2] = s.z0 + (s.z1 - s.z0) * c[1];
        for (int k = 0; k < 3; ++k)
        {
            v.normal[k] = k == 1 ? 1.0f : 0.0f;
            v.color[k] = 1.0f;
        }
        v.uv[0] = c[0] * repeat;
        v.uv[1] = c[1] * repeat;
        v.extra[0] = v.extra[1] = v.extra[2] = 0.0f;
        v.extra[3] = 1.0f;
        out.push_back(v);
    }
}

// A wall of leaves across the floor at x 0, facing `facing` along x.
const float kWallHigh = 12.0f, kWallHalf = 12.0f;

void addLeafWall(float facing, std::vector<BlockMesh::Vertex> &out)
{
    std::vector<BlockMesh::Vertex> wall;
    addSheet({0.0f, 0.0f, 1.0f, 1.0f, 0.0f}, 1.0f, wall);
    for (BlockMesh::Vertex &v : wall)
    {
        const float across = v.pos[0], up = v.pos[2];
        v.pos[0] = 0.0f;
        v.pos[1] = up * kWallHigh;
        v.pos[2] = (across * 2.0f - 1.0f) * kWallHalf;
        v.normal[0] = facing;
        v.normal[1] = 0.0f;
        v.foliage = 1.0f;
        out.push_back(v);
    }
}

// The wall as a plant beside a lamp: its foot keeps the lamp's warm light where
// its tips keep how far they sway (LandWorld's addPlant), so in between the
// one number runs through nought.
// Or it stands still (coral, bamboo): its foot and tips alike 0. Its normal is up,
// as every plant's, not across its face; and it stands askew, as they do, so
// its pixels lie a rounding before or behind it.
const float kStillSlant = 0.73f;
void addPlantWall(float facing, bool sways, std::vector<BlockMesh::Vertex> &out)
{
    std::vector<BlockMesh::Vertex> wall;
    addLeafWall(facing, wall);
    for (BlockMesh::Vertex &v : wall)
    {
        v.pos[0] = v.pos[2] * (sways ? 0.0f : kStillSlant);
        v.normal[0] = 0.0f;
        v.normal[1] = 1.0f;
        v.extra[1] = !sways ? 0.0f : v.pos[1] > 0.0f ? 0.09f : -0.8f;
        out.push_back(v);
    }
}

enum class World
{
    Little,
    Stone,      // without the leaves
    Step,       // the floor and the step
    LeafWall,   // the floor and the wall
    PlantWall,  // the floor and the plant
    StillPlant, // ... that does not sway
    Awning      // the floor and a level plant over it, all of it swaying far
};

// The awning: a plant without holes, bent by plantSway.glsl's sway as a whole.
const Sheet kAwning = {4.0f, -8.0f, 16.0f, 8.0f, 6.0f};
const float kAwningSway = 2.0f;

// Where it is at `seconds`: all of it covers `least`, none of it is outside `most`
// (its corners do not sway quite together).
void awningAt(float seconds, Sheet &least, Sheet &most)
{
    float d[4][2];
    for (int c = 0; c < 4; ++c)
    {
        const float x = c & 1 ? kAwning.x1 : kAwning.x0, z = c & 2 ? kAwning.z1 : kAwning.z0;
        const float phase = seconds * 0.9f + x * 0.05f + z * 0.04f;
        d[c][0] = std::sin(phase) * 1.4f * kAwningSway;
        d[c][1] = std::cos(phase * 0.8f + 1.3f) * kAwningSway;
    }
    least = most = kAwning;
    least.x0 += (std::max)(d[0][0], d[2][0]);
    most.x0 += (std::min)(d[0][0], d[2][0]);
    least.x1 += (std::min)(d[1][0], d[3][0]);
    most.x1 += (std::max)(d[1][0], d[3][0]);
    least.z0 += (std::max)(d[0][1], d[1][1]);
    most.z0 += (std::min)(d[0][1], d[1][1]);
    least.z1 += (std::min)(d[2][1], d[3][1]);
    most.z1 += (std::max)(d[2][1], d[3][1]);
}

std::vector<BlockMesh::PackedChunk> littleWorld(World world, float facing = 1.0f)
{
    BlockMesh::Batches solid(LandTextures::TEXTURE_COUNT);
    addSheet(kFloor, 32.0f, solid[LandTextures::STONE]);
    BlockMesh::Batches plants(LandTextures::TEXTURE_COUNT);
    if (world == World::LeafWall)
        addLeafWall(facing, solid[LandTextures::LEAVES_OAK]);
    else if (world == World::PlantWall || world == World::StillPlant)
        addPlantWall(facing, world == World::PlantWall, plants[LandTextures::LEAVES_OAK]);
    else if (world == World::Awning)
    {
        addSheet(kAwning, 4.0f, plants[LandTextures::STONE]);
        for (BlockMesh::Vertex &v : plants[LandTextures::STONE])
            v.extra[1] = kAwningSway;
    }
    else if (world == World::Step)
        addSheet(kStep, 4.0f, solid[LandTextures::STONE]);
    else
        addSheet(kSlab, 4.0f, solid[LandTextures::STONE]);
    if (world == World::Little)
        addSheet(kLeaf, 1.0f, solid[LandTextures::LEAVES_OAK]);
    std::vector<unsigned int> numbers;
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        numbers.push_back(static_cast<unsigned int>(t));
    std::vector<BlockMesh::PackedChunk> chunks(1);
    chunks[0].solid = BlockMesh::pack(solid, numbers);
    chunks[0].plant = BlockMesh::pack(plants, numbers);
    const float lo[3] = {-40.0f, 0.0f, -40.0f}, hi[3] = {40.0f, kWallHigh, 40.0f};
    for (int k = 0; k < 3; ++k)
    {
        chunks[0].lo[k] = lo[k];
        chunks[0].hi[k] = hi[k];
    }
    return chunks;
}

struct Camera
{
    float eye[3];
    float viewProjection[16];
};

Camera camera(const float eye[3], const float at[3])
{
    Camera c;
    float projection[16], view[16];
    const float up[3] = {0.0f, 0.0f, -1.0f}, upright[3] = {0.0f, 1.0f, 0.0f};
    const bool down = eye[0] == at[0] && eye[2] == at[2];
    for (int k = 0; k < 3; ++k)
        c.eye[k] = eye[k];
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, projection);
    lookAt(eye, at, down ? up : upright, view);
    multiply(projection, view, c.viewProjection);
    return c;
}

// The picture's brightness where a point of the world is; -1 outside it.
int brightness(const Picture &picture, const Camera &cam, float x, float y, float z)
{
    const float *m = cam.viewProjection;
    float clip[4];
    for (int r = 0; r < 4; ++r)
        clip[r] = m[r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r];
    const int px = static_cast<int>((clip[0] / clip[3] * 0.5f + 0.5f) * kWidth);
    const int py = static_cast<int>((0.5f - clip[1] / clip[3] * 0.5f) * kHeight);
    if (clip[3] <= 0.0f || px < 0 || py < 0 || px >= kWidth || py >= kHeight)
        return -1;
    const unsigned char *p = &picture[static_cast<size_t>(py * kWidth + px) * 4];
    return p[0] + p[1] + p[2];
}

// How far inside the sheet (x, z) is; negative outside.
float inside(const Sheet &s, float x, float z)
{
    return (std::min)((std::min)(x - s.x0, s.x1 - x), (std::min)(z - s.z0, s.z1 - z));
}

const float kNoWater = -1000.0f;
LightingFrame sunFrame(const Camera &cam, const float at[3], float hour, bool shadows,
                       float seconds = 3.0f, float waterLevel = kNoWater)
{
    LightingFrame frame;
    frame.timeOfDay = hour;
    frame.shadows = shadows;
    frame.time = seconds;
    frame.waterLevel = waterLevel;
    LandWorld::shadowBounds(frame.casterMin, frame.casterMax);
    frame.staticSceneKey = 7;
    frame.hasFocus = true;
    (void)cam;
    for (int k = 0; k < 3; ++k)
        frame.focus[k] = at[k];
    return frame;
}

// Each point of the floor on a grid, dark or lit as it should be: `rays`
// against `unlit`, the same picture without shadows. Seen from above past
// the slab and the leaves, and not nearer the edge of a shadow than the
// sun's softness there.
enum class Leaves
{
    Built,  // with LandTextures' picture
    Filled, // its holes filled in
    None
};
void checkLittleWorld(const Picture &rays, const Picture &unlit, const Camera &cam, float hour,
                      Leaves kind)
{
    FarShadowState farState;
    SunLight::Plan plan;
    const float at[3] = {0.0f, 0.0f, 0.0f};
    SunLight::plan(sunFrame(cam, at, hour, true), 2048, 4096, farState, plan);
    const float *l = plan.sky.lightDir;
    const PixelArt::Image leaves = LandTextures::make(LandTextures::LEAVES_OAK);
    const int side = PixelArt::sizeOf(leaves);
    const float texel = kLeafSize / static_cast<float>(side);
    int slab[2] = {}, open[2] = {}, leaf[2] = {}, hole[2] = {}; // right, wrong
    for (float z = -20.0f; z <= 20.0f; z += 0.13f)
        for (float x = -30.0f; x <= 30.0f; x += 0.13f)
        {
            // not where something stands before the floor for the camera
            bool hidden = false;
            for (const Sheet *s : {&kSlab, &kLeaf})
            {
                if (s == &kLeaf && kind == Leaves::None)
                    continue;
                const float t = s->y / cam.eye[1];
                hidden = hidden ||
                         inside(*s, x + (cam.eye[0] - x) * t, z + (cam.eye[2] - z) * t) > -0.4f;
            }
            if (hidden)
                continue;
            const int lit = brightness(unlit, cam, x, 0.0f, z);
            const int now = brightness(rays, cam, x, 0.0f, z);
            if (lit < 0)
                continue;
            const bool dark = now<lit * 0.75f, bright = now> lit * 0.97f;
            const float slabIn =
                inside(kSlab, x + l[0] / l[1] * kSlab.y, z + l[2] / l[1] * kSlab.y);
            const float u = x + l[0] / l[1] * kLeaf.y, v = z + l[2] / l[1] * kLeaf.y;
            const float leafIn = kind == Leaves::None ? -1.0f : inside(kLeaf, u, v);
            if (slabIn > 0.4f)
                ++slab[dark ? 0 : 1];
            else if (slabIn < -0.4f && leafIn < -0.3f)
                ++open[bright ? 0 : 1];
            else if (slabIn < -0.4f && leafIn > 0.0f)
            {
                const float tx = (u - kLeaf.x0) / texel, tz = (v - kLeaf.z0) / texel;
                const float fx = tx - std::floor(tx), fz = tz - std::floor(tz);
                if ((std::min)((std::min)(fx, 1.0f - fx), (std::min)(fz, 1.0f - fz)) < 0.35f)
                    continue; // (its middle only)
                const size_t i =
                    static_cast<size_t>(static_cast<int>(tz) * side + static_cast<int>(tx));
                if (kind == Leaves::Filled || leaves[i * 4 + 3] >= 128)
                    ++leaf[dark ? 0 : 1];
                else
                    ++hole[bright ? 0 : 1];
            }
        }
    std::printf("the floor: %d points in the slab's shadow (%d wrong), %d in the open (%d wrong), "
                "%d behind a leaf's texel (%d wrong), %d behind a hole in it (%d wrong)\n",
                slab[0] + slab[1], slab[1], open[0] + open[1], open[1], leaf[0] + leaf[1], leaf[1],
                hole[0] + hole[1], hole[1]);
    expect(slab[0] > 1000 && slab[1] == 0 && open[0] > 5000 && open[1] == 0,
           "the slab's shadow lies where the sun's direction says, and nowhere else");
    if (kind == Leaves::None)
        return;
    if (kind == Leaves::Filled)
    {
        expect(leaf[0] > 200 && leaf[1] == 0,
               "another picture of leaves, without holes, put in: no light comes through");
        return;
    }
    // (a pixel in a hundred: the pixel's centre is not quite the point)
    expect(leaf[0] > 200 && leaf[1] * 100 <= leaf[0] && hole[0] > 50 && hole[1] * 100 <= hole[0],
           "light falls through the leaves' holes, texel by texel");
}

// The step's shadow, longer than the step is high.
void checkStep(const Picture &rays, const Picture &unlit, const Camera &cam)
{
    FarShadowState farState;
    SunLight::Plan plan;
    const float at[3] = {0.0f, 0.0f, 0.0f};
    SunLight::plan(sunFrame(cam, at, kLowHour, true), 2048, 4096, farState, plan);
    const float *l = plan.sky.lightDir;
    int right = 0, wrong = 0;
    for (float z = -12.0f; z <= 12.0f; z += 0.13f)
        for (float x = -16.0f; x <= 16.0f; x += 0.13f)
        {
            const float t = kStep.y / cam.eye[1];
            if (inside(kStep, x + (cam.eye[0] - x) * t, z + (cam.eye[2] - z) * t) > -0.2f)
                continue; // (the step before it, or beside it)
            if (inside(kStep, x + l[0] / l[1] * kStep.y, z + l[2] / l[1] * kStep.y) < 0.2f)
                continue;
            const int lit = brightness(unlit, cam, x, 0.0f, z);
            ++(brightness(rays, cam, x, 0.0f, z) < lit * 0.9f ? right : wrong);
        }
    std::printf("a step under a low sun (%.2f up): %d points in its shadow, %d of them lit\n", l[1],
                right + wrong, wrong);
    expect(right > 200 && wrong == 0, "a step one block high keeps its shadow under a low sun");
}

// The wall of leaves, seen from its shady side: what shines through each leaf
// is all there, as in the picture without shadows (nothing else stands between
// the wall and the sun); the leaf itself does not count.
void checkLeafWall(const Picture &rays, const Picture &unlit, const Camera &cam, const char *what,
                   float slant = 0.0f)
{
    int right = 0, wrong = 0;
    for (float y = 0.6f; y < kWallHigh - 0.6f; y += 0.05f)
        for (float z = -kWallHalf + 0.6f; z < kWallHalf - 0.6f; z += 0.05f)
        {
            const int lit = brightness(unlit, cam, z * slant, y, z);
            const int now = brightness(rays, cam, z * slant, y, z);
            if (lit >= 0)
                ++(now > lit * 0.97f ? right : wrong);
        }
    std::printf("the wall: %d points, %d darker than without shadows\n", right + wrong, wrong);
    // (the floor seen through the holes lies in the light too)
    expect(right > 5000 && wrong * 200 < right, what);
}

// What moves, a board in the air: its shadow on the floor (of stone alone, the
// slab's shadow beside it) where the board is now and not where it was.
const Sheet kBoards[2] = {{12.0f, -18.0f, 20.0f, -10.0f, 5.0f}, {12.0f, 8.0f, 20.0f, 16.0f, 5.0f}};

LandWorld::PackedChunk boardChunk(const Sheet &board)
{
    BlockMesh::Batches solid(LandTextures::TEXTURE_COUNT);
    addSheet(board, 4.0f, solid[LandTextures::STONE]);
    std::vector<unsigned int> numbers;
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        numbers.push_back(static_cast<unsigned int>(t));
    LandWorld::PackedChunk chunk;
    chunk.solid = BlockMesh::pack(solid, numbers);
    for (int k = 0; k < 3; ++k)
    {
        chunk.lo[k] = -40.0f;
        chunk.hi[k] = 40.0f;
    }
    return chunk;
}

void checkBoard(const Picture &rays, const Picture &unlit, const Camera &cam, int now)
{
    const float at[3] = {0.0f, 0.0f, 0.0f};
    FarShadowState farState;
    SunLight::Plan plan;
    SunLight::plan(sunFrame(cam, at, kHour, true), 2048, 4096, farState, plan);
    const float *l = plan.sky.lightDir;
    int right[2] = {}, wrong[2] = {}; // in the shadow, in the light
    for (float z = -20.0f; z <= 20.0f; z += 0.13f)
        for (float x = -30.0f; x <= 30.0f; x += 0.13f)
        {
            const Sheet &board = kBoards[now];
            const float in = inside(board, x + l[0] / l[1] * board.y, z + l[2] / l[1] * board.y);
            const Sheet &old = kBoards[1 - now];
            const bool was = inside(old, x + l[0] / l[1] * old.y, z + l[2] / l[1] * old.y) > 0.4f;
            const int lit = brightness(unlit, cam, x, 0.0f, z);
            const int is = brightness(rays, cam, x, 0.0f, z);
            if (lit < 0)
                continue;
            if (in > 0.4f)
                ++(is < lit * 0.75f ? right : wrong)[0];
            else if (was)
                ++(is > lit * 0.97f ? right : wrong)[1];
        }
    std::printf(
        "the moving board: %d points in its shadow (%d wrong), %d where it was (%d wrong)\n",
        right[0] + wrong[0], wrong[0], right[1] + wrong[1], wrong[1]);
    expect(right[0] > 1000 && wrong[0] == 0 && right[1] > 1000 && wrong[1] == 0,
           "what moves casts its shadow where it is now, not where it was");
}

// Whether a sheet hides the floor's point (x, z) from the camera above.
bool hides(const Sheet &s, const Camera &cam, float x, float z)
{
    const float t = s.y / cam.eye[1];
    return inside(s, x + (cam.eye[0] - x) * t, z + (cam.eye[2] - z) * t) > -0.4f;
}

// The awning's shadow: under it as it is drawn at `seconds`, and none where it
// was at `before`.
void checkAwning(const Picture &rays, const Picture &unlit, const Camera &cam, float seconds,
                 float before)
{
    const float at[3] = {0.0f, 0.0f, 0.0f};
    FarShadowState farState;
    SunLight::Plan plan;
    SunLight::plan(sunFrame(cam, at, kHour, true), 2048, 4096, farState, plan);
    const float *l = plan.sky.lightDir;
    Sheet least, most, leastBefore, mostBefore;
    awningAt(seconds, least, most);
    awningAt(before, leastBefore, mostBefore);
    int right[2] = {}, wrong[2] = {}, left = 0; // in the shadow, in the light; where it was
    for (float z = -20.0f; z <= 20.0f; z += 0.13f)
        for (float x = -30.0f; x <= 30.0f; x += 0.13f)
        {
            const int lit = brightness(unlit, cam, x, 0.0f, z);
            const int is = brightness(rays, cam, x, 0.0f, z);
            if (lit < 0 || hides(most, cam, x, z))
                continue;
            const float u = x + l[0] / l[1] * kAwning.y, v = z + l[2] / l[1] * kAwning.y;
            if (inside(least, u, v) > 0.4f)
                ++(is < lit * 0.75f ? right : wrong)[0];
            else if (inside(most, u, v) < -0.4f)
            {
                ++(is > lit * 0.97f ? right : wrong)[1];
                left += inside(leastBefore, u, v) > 0.4f;
            }
        }
    std::printf("the swaying plant at %.2f s: %d points in its shadow (%d wrong), %d in the light "
                "(%d wrong), %d of them in its shadow before\n",
                static_cast<double>(seconds), right[0] + wrong[0], wrong[0], right[1] + wrong[1],
                wrong[1], left);
    expect(right[0] > 1000 && wrong[0] == 0 && right[1] > 5000 && wrong[1] == 0 && left > 300,
           "a swaying plant's shadow lies where the plant is drawn");
}

// The slab's shadow on the floor with the water's surface at waterLevel: bent
// there, straight above it. Between the caustics' bands the shadow is only a
// little darker than the floor, but it is there as well. `strip`: the points
// just outside the shadow a sharp one would be: 1 for those it darkens all the
// same, 0 for lit ones, -1 where that could not show.
void checkUnderWater(const Picture &rays, const Picture &unlit, const Camera &cam, float waterLevel,
                     std::vector<int> &strip)
{
    const float at[3] = {0.0f, 0.0f, 0.0f};
    FarShadowState farState;
    SunLight::Plan plan;
    SunLight::plan(sunFrame(cam, at, kHour, true), 2048, 4096, farState, plan);
    const float *l = plan.sky.lightDir;
    // sun.frag's refractedLightDir()
    const float bx = l[0] * 0.75f, bz = l[2] * 0.75f;
    const float by = std::sqrt((std::max)(1.0f - bx * bx - bz * bz, 0.16f));
    const float under = (std::max)((std::min)(waterLevel, kSlab.y), 0.0f), over = kSlab.y - under;
    const float shiftX = bx / by * under + l[0] / l[1] * over;
    const float shiftZ = bz / by * under + l[2] / l[1] * over;
    struct Point
    {
        float inside; // the shadow
        int lit, is;
    };
    std::vector<Point> points;
    std::vector<int> shades;
    int lighter = 0;
    for (float z = -20.0f; z <= 20.0f; z += 0.13f)
        for (float x = -45.0f; x <= 10.0f; x += 0.13f)
        {
            const Point p = {inside(kSlab, x + shiftX, z + shiftZ),
                             brightness(unlit, cam, x, 0.0f, z), brightness(rays, cam, x, 0.0f, z)};
            if (p.lit < 0 || std::fabs(x) > 39.0f || hides(kSlab, cam, x, z))
                continue;
            points.push_back(p);
            lighter += p.is > p.lit + 6;
            if (p.inside > 2.0f)
                shades.push_back(p.is);
        }
    expect(shades.size() > 1000, "the slab's shadow is in the picture");
    if (shades.empty())
        return;
    std::nth_element(shades.begin(), shades.begin() + static_cast<long>(shades.size() / 2),
                     shades.end());
    const float shade = static_cast<float>(shades[shades.size() / 2]);
    int in[2] = {}, out[2] = {};
    strip.clear();
    for (const Point &p : points)
    {
        const float lit = static_cast<float>(p.lit), is = static_cast<float>(p.is);
        const bool tells = lit > shade * 1.2f;
        if (p.inside > 2.0f)
            ++in[is < lit * 0.97f ? 0 : 1];
        else if (p.inside < -2.0f)
            ++out[is > lit * 0.97f ? 0 : 1];
        else if (p.inside < -0.2f && p.inside > -0.8f)
            strip.push_back(!tells ? -1 : is < lit * 0.97f ? 1 : 0);
    }
    std::printf("the water at %.0f: %d points well in the slab's shadow (%d wrong), %d well out of "
                "it (%d wrong), %d of %d just outside its edge darkened, %d lighter than lit\n",
                static_cast<double>(waterLevel), in[0] + in[1], in[1], out[0] + out[1], out[1],
                static_cast<int>(std::count(strip.begin(), strip.end(), 1)),
                static_cast<int>(strip.size() -
                                 static_cast<size_t>(std::count(strip.begin(), strip.end(), -1))),
                lighter);
    expect(in[0] > 500 && in[1] == 0 && out[0] > 5000 && out[1] == 0,
           "the shadow lies where the sun's light, bent at the water's surface, says");
    expect(lighter == 0, "nothing is lighter in the shadow than out of it");
}

// The sea's creatures, without a card: the cube's corners by cubeMatrix() are
// the box's own corners (OceanWorld::boxCorner, what is drawn).
void checkBoxes()
{
    std::vector<OceanWorld::Box> boxes;
    OceanWorld::seaLife(3.0f, boxes);
    float most = 0.0f;
    int casting = 0;
    for (const OceanWorld::Box &box : boxes)
    {
        casting += OceanWorld::castsShadow(box);
        float m[16];
        VulkanSeaLife::cubeMatrix(box, m);
        for (int c = 0; c < 24; ++c)
        {
            float want[3], uv[2];
            OceanWorld::boxCorner(box, c, want, uv);
            const float *k = SeaCreatures::kCube[c].corner;
            for (int a = 0; a < 3; ++a)
                most = (std::max)(most, std::fabs(m[a] * k[0] + m[4 + a] * k[1] + m[8 + a] * k[2] +
                                                  m[12 + a] - want[a]));
        }
    }
    std::printf("the sea's creatures: %zu boxes, %d cast a shadow, furthest corner off by %g\n",
                boxes.size(), casting, static_cast<double>(most));
    expect(casting > 1000 && most < 0.01f,
           "each box of the sea's creatures stands where it is drawn");
    OceanWorld::Box box = boxes[0];
    box.glow = 1.0f;
    expect(!OceanWorld::castsShadow(box), "what burns casts no shadow");
}

// Pixels whose brightness differs by more than `tolerance` (of 765).
int differing(const Picture &a, const Picture &b, int tolerance)
{
    int count = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
        count += std::abs(a[i] + a[i + 1] + a[i + 2] - b[i] - b[i + 1] - b[i + 2]) > tolerance;
    return count;
}

struct Run
{
    VulkanRenderer::Info info;
    bool can = false;      // the card traces rays (and was let)
    bool on[3] = {};       // rays used: the little world, the island, switched off
    int instances[2] = {}; // what stood in the rays' scene
    int creatures = 0;     // ... with the sea's creatures in it
    std::string rayError;
    Picture littleUnlit, littleRays, wallUnlit, wallRays, plantRays, waterRays;
    Picture unlit, maps, rays, off, movedMaps, movedRays;
};

// ADR 0045: puts the stream's new pieces on the card, as VulkanScene's
// PieceCopies does.
class Copies : public VulkanRenderer::Overlay
{
  public:
    explicit Copies(VulkanTerrain &terrain) : m_terrain(terrain)
    {
    }
    bool prepare(VkCommandBuffer commands, int frame) override
    {
        m_terrain.recordCopies(commands, frame);
        return false;
    }
    void record(VkCommandBuffer, int, VkExtent2D) override
    {
    }

  private:
    VulkanTerrain &m_terrain;
};

// The leaves' picture without its holes, as a texture pack may have it.
std::vector<VulkanTerrain::Picture> filledLeaves()
{
    std::vector<VulkanTerrain::Picture> pack;
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        pack.push_back({LandTextures::make(t), LandTextures::repeatsVertically(t)});
    for (size_t i = 3; i < pack[LandTextures::LEAVES_OAK].pixels.size(); i += 4)
        pack[LandTextures::LEAVES_OAK].pixels[i] = 255;
    return pack;
}

// 3. (see the top). `can`: the card traces rays.
bool checkStream(VulkanRenderer &renderer, VulkanSun &sun, bool can, std::string &error)
{
    constexpr int kPieces = 6;
    VulkanTerrain terrain;
    terrain.setCullSolidBacks(true);
    Copies copies(terrain);
    float seconds = 3.0f;
    const float eye[3] = {0.0f, 40.0f, 0.0f}, at[3] = {0.0f, 0.0f, 0.0f};
    const Camera above = camera(eye, at);
    Picture unlit, shaded;
    const auto shoot = [&](bool rays, Picture &into) {
        terrain.set(above.viewProjection, BlockMesh::basicLights(false));
        sun.set(sunFrame(above, at, kHour, rays, seconds, kNoWater), above.eye);
        sun.setCasters({&terrain});
        sun.setRayShadows(rays);
        sun.readyRays();
        float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        SunLight::skyColor(kHour, sky);
        return captureFrame(renderer, sky, {&copies, &sun, &terrain}, kWidth, kHeight, into, error);
    };
    // (the first puts the shapes there, the second traces them)
    const auto both = [&] {
        for (const bool rays : {false, true, true})
            if (!shoot(rays, rays ? shaded : unlit))
                return false;
        return true;
    };
    const BlockMesh::PackedChunk little = littleWorld(World::Little)[0];
    const BlockMesh::PackedChunk stone = littleWorld(World::Stone)[0];
    bool ok = terrain.start(renderer, error, &sun) &&
              terrain.beginStream(4096, kPieces, 1024, error) && terrain.putPiece(2, little);
    terrain.showPieces({2});
    ok = ok && shoot(false, unlit);
    expect(!ok || terrain.streamShapes() == 0, "no shapes before rays are asked for");
    ok = ok && shoot(true, shaded);
    expect(!ok || !sun.raysOn(), "the maps until a stream's shapes are there");
    ok = ok && shoot(true, shaded);
    if (!ok)
    {
        terrain.stop();
        return false;
    }
    if (!can)
    {
        expect(!sun.raysOn() && terrain.streamShapes() == 0, "a stream without rays on this card");
        terrain.stop();
        return true;
    }
    std::printf("a stream of pieces:\n");
    expect(sun.raysOn() && terrain.streamShapes() == 1, "a piece has its shape in the next frame");
    checkLittleWorld(shaded, unlit, above, kHour, Leaves::Built);
    // the same world, a piece for each texture: the leaves alone in one
    std::vector<int> shown;
    for (size_t i = 0; i < little.solid.ranges.size(); ++i)
    {
        BlockMesh::PackedChunk part = little;
        BlockMesh::Range &range = part.solid.ranges[0];
        range = little.solid.ranges[i];
        part.solid.ranges.resize(1);
        shown.push_back(3 + static_cast<int>(i));
        ok = ok && terrain.putPiece(shown.back(), part);
    }
    terrain.showPieces(shown);
    ok = ok && both();
    expect(shown.size() == 2 && sun.rays().instances() == 2 && terrain.streamShapes() == 3,
           "only the pieces shown stand in the rays' scene");
    if (ok)
        checkLittleWorld(shaded, unlit, above, kHour, Leaves::Built);
    // back to the one: other pictures, then stone in its place
    terrain.showPieces({2});
    for (const int number : shown)
        terrain.dropPiece(number);
    ok = ok && terrain.setPictures(filledLeaves(), error) && shoot(true, shaded) && both();
    expect(sun.raysOn() && terrain.streamShapes() == 1, "other pictures: the shapes again");
    if (ok)
        checkLittleWorld(shaded, unlit, above, kHour, Leaves::Filled);
    ok = ok && terrain.setPictures({}, error) && terrain.putPiece(2, stone) && both();
    if (ok)
        checkLittleWorld(shaded, unlit, above, kHour, Leaves::None);
    // pieces come and go in every frame, more often than any is shrunk
    for (int i = 0; ok && i < 40; ++i)
    {
        ok = terrain.putPiece(i % kPieces, (i % 3) != 0 ? little : stone) &&
             renderer.drawFrame(kBlack, error, VulkanRenderer::Workload(),
                                {&copies, &sun, &terrain});
        terrain.dropPiece((i + 3) % kPieces);
        sun.readyRays();
    }
    ok = ok && terrain.putPiece(2, little);
    terrain.showPieces({2});
    for (int i = 0; ok && i < 10; ++i) // (shrunk meanwhile)
        ok = shoot(true, shaded);
    ok = ok && both();
    if (ok)
        checkLittleWorld(shaded, unlit, above, kHour, Leaves::Built);
    // the swaying plant
    ok = ok && terrain.putPiece(2, littleWorld(World::Awning)[0]);
    const float sways[2] = {1.745f, 5.236f};
    for (int now = 0; now < 2; ++now)
    {
        seconds = sways[now];
        ok = ok && both();
        if (ok)
            checkAwning(shaded, unlit, above, sways[now], sways[1 - now]);
    }
    seconds = 3.0f;
    // long without rays: nothing is kept for them; and on again
    ok = ok && terrain.putPiece(2, little);
    sun.setRayShadows(false);
    for (int i = 0; ok && i < 140; ++i)
    {
        sun.readyRays();
        ok = renderer.drawFrame(kBlack, error, VulkanRenderer::Workload(),
                                {&copies, &sun, &terrain});
    }
    expect(terrain.streamShapes() == 0, "no shapes are kept when no rays are asked for");
    sun.setCasters({&terrain});
    sun.setRayShadows(true);
    sun.readyRays(true);
    expect(sun.raysOn() && terrain.streamShapes() == static_cast<int>(terrain.residents().size()),
           "waited for, they are there before the frame");
    ok = ok && both();
    if (ok)
        checkLittleWorld(shaded, unlit, above, kHour, Leaves::Built);
    if (!sun.rayError().empty())
        std::printf("the stream's rays: %s\n", sun.rayError().c_str());
    expect(sun.rayError().empty(), "no failure of the stream's rays");
    sun.setCasters({});
    terrain.stop();
    return ok;
}

struct Stage
{
    VulkanTerrain terrain, movers, mapOnly;
};

bool draw(bool allow, const std::vector<BlockMesh::PackedChunk> &island, CTrack track, Run &run,
          std::string &error)
{
    GLFWwindow *window = vulkanWindow("RayShadowCheck", kWidth, kHeight, error);
    if (!window)
        return false;
    bool ok = false;
    {
        // (not on the stack: with the rest it is over 16 KB)
        const std::unique_ptr<VulkanRenderer> held = std::make_unique<VulkanRenderer>();
        VulkanRenderer &renderer = *held;
        renderer.allowRayTracing(allow);
        const std::unique_ptr<VulkanSun> light = std::make_unique<VulkanSun>();
        VulkanSun &sun = *light;
        const auto stage = std::make_unique<Stage>();
        VulkanTerrain &terrain = stage->terrain, &movers = stage->movers, &mapOnly = stage->mapOnly;
        VulkanSeaLife life;
        terrain.setCullSolidBacks(true);
        VulkanRide ride;
        TrackMesh mesh;
        mesh.update(track, kSpline);
        ok = renderer.start(window, error) && sun.start(renderer, error) &&
             terrain.start(renderer, error, &sun) && ride.start(renderer, error, &sun) &&
             terrain.upload(littleWorld(World::Little), error) && ride.setTrack(mesh, error);
        run.can = ok && sun.canTrace();
        // One picture: as VulkanScene::frame() goes about it.
        float seconds = 3.0f; // the wind's
        float waterLevel = kNoWater;
        float hour = kHour;
        VulkanSun::Caster *fineOnly = nullptr; // (in the fine map, unknown to the rays)
        bool garden = false;
        const auto shoot = [&](const Camera &cam, const float at[3], bool shadows, bool rays,
                               bool withRide, Picture &into) {
            terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
            ride.set(cam.viewProjection, BlockMesh::basicLights(false));
            sun.set(sunFrame(cam, at, hour, shadows, seconds, waterLevel), cam.eye);
            sun.setCasters({&terrain, withRide ? &ride : nullptr}, fineOnly);
            sun.setRayShadows(rays);
            sun.readyRays();
            float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            SunLight::skyColor(hour, sky);
            if (garden)
            {
                movers.set(cam.viewProjection, BlockMesh::basicLights(false));
                return captureFrame(renderer, sky, {&sun, &terrain, &movers}, kWidth, kHeight, into,
                                    error);
            }
            return withRide ? captureFrame(renderer, sky, {&sun, &terrain, &ride}, kWidth, kHeight,
                                           into, error)
                            : captureFrame(renderer, sky, {&sun, &terrain}, kWidth, kHeight, into,
                                           error);
        };
        if (ok)
        {
            const float eye[3] = {0.0f, 40.0f, 0.0f}, at[3] = {0.0f, 0.0f, 0.0f};
            const Camera above = camera(eye, at);
            ok = shoot(above, at, false, false, false, run.littleUnlit) &&
                 shoot(above, at, true, true, false, run.littleRays);
            run.on[0] = sun.raysOn();
            run.instances[0] = sun.rays().instances();
            if (ok && run.can)
                checkLittleWorld(run.littleRays, run.littleUnlit, above, kHour, Leaves::Built);

            ok = ok && checkStream(renderer, sun, run.can, error);
            Picture plain, shaded;
            ok = ok && terrain.setPictures(filledLeaves(), error) &&
                 shoot(above, at, false, false, false, plain) &&
                 shoot(above, at, true, true, false, shaded);
            if (ok && run.can)
                checkLittleWorld(shaded, plain, above, kHour, Leaves::Filled);
            // stone alone: a shape with nothing for the shader to look at
            ok = ok && terrain.setPictures({}, error) &&
                 terrain.upload(littleWorld(World::Stone), error) &&
                 shoot(above, at, false, false, false, plain) &&
                 shoot(above, at, true, true, false, shaded);
            if (ok && run.can)
                checkLittleWorld(shaded, plain, above, kHour, Leaves::None);
            // The maps asked first (ADR 0041) in every size Shadows has, and in one
            // that does not divide into tiles; made again while it runs. Under a
            // low sun a step's shadow too, less deep in the map than its texels.
            for (const int *size : kMapSizes)
            {
                sun.setShadowSizes(size[0], size[1]);
                std::printf("maps of %d and %d:\n", size[0], size[1]);
                ok = ok && terrain.upload(littleWorld(World::Stone), error) &&
                     shoot(above, at, false, false, false, plain) &&
                     shoot(above, at, true, true, false, shaded);
                if (ok && run.can)
                    checkLittleWorld(shaded, plain, above, kHour, Leaves::None);
                hour = kLowHour;
                ok = ok && terrain.upload(littleWorld(World::Step), error) &&
                     shoot(above, at, false, false, false, plain) &&
                     shoot(above, at, true, true, false, shaded);
                if (ok && run.can)
                    checkStep(shaded, plain, above);
                hour = kHour;
            }
            // The other way about, a slab in the fine map that the rays do not
            // hold (the dragon's wings): with rays no part of its shadow shows.
            Picture without, mapped;
            ok = ok && mapOnly.start(renderer, error, &sun) &&
                 mapOnly.upload(littleWorld(World::Stone), error) &&
                 terrain.upload(littleWorld(World::Step), error) &&
                 shoot(above, at, true, false, false, plain) &&
                 shoot(above, at, true, true, false, without);
            fineOnly = &mapOnly;
            ok = ok && shoot(above, at, true, false, false, mapped) &&
                 shoot(above, at, true, true, false, shaded);
            fineOnly = nullptr;
            if (ok && run.can)
            {
                const int inMaps = differing(plain, mapped, 6);
                const int inRays = differing(without, shaded, 6);
                std::printf("a slab in the fine map alone: %d pixels by the maps, %d by rays\n",
                            inMaps, inRays);
                expect(inMaps > 1000 && inRays == 0,
                       "what only the fine map holds leaves no part of a shadow among the rays'");
            }
            ok = ok && terrain.upload(littleWorld(World::Stone), error) &&
                 shoot(above, at, false, false, false, plain);
            // what moves, over that stone: rays only, no shadow map
            ok = ok && movers.start(renderer, error, &sun) && life.start(renderer, sun, error);
            sun.setRayMovers({&movers});
            for (int now = 0; now < 2 && ok; ++now)
            {
                movers.setMoving(boardChunk(kBoards[now]));
                ok = shoot(above, at, true, true, false, shaded);
                if (ok && run.can)
                    checkBoard(shaded, plain, above, now);
            }
            if (ok && !movers.movingError().empty())
                std::printf("what moves: %s\n", movers.movingError().c_str());
            sun.setRayMovers({&movers, &life});
            life.set(3.0f);
            ok = ok && shoot(above, at, true, true, false, shaded);
            run.creatures = sun.rays().instances();
            sun.setRayMovers({});
            // under water: the slab in it, and over it; the same without water
            std::vector<int> strip, later;
            // (from further to the side: the light comes down steeper there, and
            // the slab would hide most of its shadow)
            const float aside[3] = {-36.0f, 40.0f, 0.0f}, below[3] = {-36.0f, 0.0f, 0.0f};
            const Camera beside = camera(aside, below);
            for (const float level : {kNoWater, 3.0f, 20.0f})
            {
                waterLevel = level;
                for (std::vector<int> *each : {&strip, &later})
                {
                    seconds = each == &strip ? 3.0f : 4.0f;
                    ok = ok && shoot(beside, at, false, false, false, plain) &&
                         shoot(beside, at, true, true, false, shaded);
                    if (ok && run.can)
                        checkUnderWater(shaded, plain, beside, level, *each);
                }
                if (!ok || !run.can)
                    continue;
                int dark = 0, both = 0, changed = 0;
                for (size_t i = 0; i < strip.size() && i < later.size(); ++i)
                    if (strip[i] >= 0 && later[i] >= 0)
                    {
                        ++both;
                        dark += strip[i] + later[i];
                        changed += strip[i] != later[i];
                    }
                std::printf("just outside its edge: %d points twice, %d darkened, %d changed in a "
                            "second\n",
                            both, dark, changed);
                if (level < 0.0f)
                    expect(both > 500 && dark == 0 && changed == 0,
                           "without water a shadow's edge is sharp there and stands still");
                else if (level > kSlab.y) // (deep under it)
                    expect(both > 100 && dark * 20 > both && changed * 20 > both,
                           "under water it is softer, and moves with the ripples");
            }
            waterLevel = kNoWater;
            run.waterRays = shaded;
            seconds = 3.0f;
            // a level plant, swaying: bent one way, then the other
            ok = ok && terrain.upload(littleWorld(World::Awning), error);
            // Trestle plants belong in the maps only while traced shadows are off.
            // Keep the eye, sun and scene key fixed, as when toggling in Settings.
            if (ok && run.can && sun.hasCoarseMap())
            {
                terrain.setRide(true);
                sun.setStampFarTrain(true);
                ok = shoot(above, at, true, false, false, plain);
                const int before = sun.farMapsDrawn();
                const int copies = sun.stampsDrawn();
                ok = ok && shoot(above, at, true, true, false, shaded);
                expect(sun.farMapsDrawn() == before + 1,
                       "tracing drops trestle plants from the coarse map immediately");
                ok = ok && shoot(above, at, true, true, false, shaded);
                expect(sun.farMapsDrawn() == before + 1,
                       "unchanged traced shadows reuse the coarse map");
                ok = ok && shoot(above, at, true, false, false, plain);
                expect(sun.farMapsDrawn() == before + 2,
                       "turning tracing off restores the trestle plants immediately");
                expect(!sun.stamping() || sun.stampsDrawn() == copies + 2,
                       "the train's copy follows both changes to the coarse map");
                sun.setStampFarTrain(false);
                terrain.setRide(false);
            }
            const float sways[2] = {1.745f, 5.236f};
            for (int now = 0; now < 2; ++now)
            {
                seconds = sways[now];
                ok = ok && shoot(above, at, false, false, false, plain) &&
                     shoot(above, at, true, true, false, shaded);
                if (ok && run.can)
                    checkAwning(shaded, plain, above, sways[now], sways[1 - now]);
            }
            seconds = 3.0f;
            // the wall, its face and the camera away from the sun
            FarShadowState farState;
            SunLight::Plan plan;
            SunLight::plan(sunFrame(above, at, kHour, true), 2048, 4096, farState, plan);
            const float side = plan.sky.lightDir[0] > 0.0f ? -1.0f : 1.0f;
            const float from[3] = {side * 22.0f, 9.0f, 0.0f}, middle[3] = {0.0f, 6.0f, 0.0f};
            const Camera facing = camera(from, middle);
            ok = ok && terrain.upload(littleWorld(World::LeafWall, side), error) &&
                 shoot(facing, at, false, false, false, run.wallUnlit) &&
                 shoot(facing, at, true, true, false, run.wallRays);
            if (ok && run.can)
                checkLeafWall(run.wallRays, run.wallUnlit, facing,
                              "leaves the sun shines on from behind do not shade themselves");
            // the plant, bent furthest one way and then the other (blocksSun.vert's
            // sine at 1 and -1): bent for the rays by a rounding more or less
            // it is between itself and the sun one of the two times
            ok = ok && terrain.upload(littleWorld(World::PlantWall, side), error);
            for (const float when : {1.745f, 5.236f})
            {
                seconds = when;
                ok = ok && shoot(facing, at, false, false, false, plain) &&
                     shoot(facing, at, true, true, false, run.plantRays);
                if (ok && run.can)
                    checkLeafWall(run.plantRays, plain, facing,
                                  "a swaying plant beside a lamp does not shade itself");
            }
            // The opening garden blooms with the show. Its plants arrive in the
            // moving batch even outside the show, and still sway in the vertex shader.
            garden = true;
            sun.setRayMovers({&movers});
            for (const World world : {World::PlantWall, World::Awning})
            {
                auto floor = littleWorld(world, side);
                // An ordinary mover below the floor keeps the two shapes in
                // the same buffer, with a nonzero start for the plant table.
                auto moving = boardChunk({0.0f, 0.0f, 1.0f, 1.0f, -1.0f});
                auto plant = std::exchange(floor.front().plant, {});
                for (auto range : plant.ranges)
                {
                    range.first += static_cast<int>(moving.solid.memory.size());
                    moving.solid.ranges.push_back(range);
                }
                moving.solid.memory.insert(moving.solid.memory.end(), plant.memory.begin(),
                                           plant.memory.end());
                ok = ok && terrain.upload(floor, error);
                const Camera &cam = world == World::PlantWall ? facing : above;
                for (int now = 0; now < 2 && ok; ++now)
                {
                    seconds = sways[now];
                    movers.setMoving(moving);
                    ok = shoot(cam, at, false, false, false, plain) &&
                         shoot(cam, at, true, true, false, shaded);
                    if (ok && run.can)
                    {
                        if (world == World::PlantWall)
                            checkLeafWall(shaded, plain, cam,
                                          "the moving garden does not shade itself");
                        else
                            checkAwning(shaded, plain, cam, seconds, sways[1 - now]);
                    }
                }
            }
            garden = false;
            sun.setRayMovers({});
            seconds = 3.0f;
            ok = ok && terrain.upload(littleWorld(World::StillPlant, side), error) &&
                 shoot(facing, at, false, false, false, plain) &&
                 shoot(facing, at, true, true, false, shaded);
            if (ok && run.can)
                checkLeafWall(shaded, plain, facing, "nor does a plant that stands still",
                              kStillSlant);
        }
        // the island in the same pieces: their shapes made again
        ok = ok && terrain.upload(island, error);
        if (ok)
        {
            const float eye[3] = {46.0f, 34.0f, 40.0f}, at[3] = {8.0f, 2.0f, -8.0f};
            const Camera cam = camera(eye, at);
            std::vector<TrainModel::Part> parts;
            TrainModel::parts(track, kSpline, 3.0f, parts);
            ride.setTrain(parts);
            ok = shoot(cam, at, false, false, true, run.unlit) &&
                 shoot(cam, at, true, false, true, run.maps) &&
                 shoot(cam, at, true, true, true, run.rays);
            run.on[1] = sun.raysOn();
            run.instances[1] = sun.rays().instances();
            ok = ok && shoot(cam, at, true, false, true, run.off);
            run.on[2] = sun.raysOn();
            track.trainU += 0.4f;
            TrainModel::parts(track, kSpline, 3.0f, parts);
            ride.setTrain(parts);
            ok = ok && shoot(cam, at, true, false, true, run.movedMaps) &&
                 shoot(cam, at, true, true, true, run.movedRays);
        }
        run.rayError = sun.rayError();
        ride.stop();
        life.stop();
        movers.stop();
        mapOnly.stop();
        terrain.stop();
        sun.stop();
        renderer.stop();
        run.info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}

} // namespace

int main(int argc, char **argv)
{
    const CheckOptions options(argc, argv);
    checkHoles();
    checkBoxes();

    std::string error;
    if (!startVulkan(error))
        return options.skip(error);
    std::vector<BlockMesh::PackedChunk> island;
    {
        LandWorld world;
        while (!world.takePacked(true, 1.0f, island))
        {
        }
    }
    const CTrack track = loopTrack();
    Run with, without;
    const bool drew = draw(true, island, track, with, error);
    if (!drew)
        std::printf("Vulkan: %s\n", error.c_str());
    error.clear();
    const bool drewWithout = draw(false, island, track, without, error);
    if (!drewWithout)
        std::printf("Vulkan without ray tracing: %s\n", error.c_str());
    glfwTerminate();
    expect(drew && drewWithout, "Vulkan drew both worlds");
    std::printf("Vulkan on %s, validation %s; ray tracing: %s\n", with.info.gpu.c_str(),
                with.info.validation ? "on" : "not installed", with.can ? "yes" : "no");
    options.checkValidation(with.info, without.info.validationErrors);
    if (!drew || !drewWithout)
        return 1;
    if (!options.save.empty())
    {
        savePpm(options.save + "-little.ppm", with.littleRays, kWidth, kHeight);
        savePpm(options.save + "-wall.ppm", with.wallRays, kWidth, kHeight);
        savePpm(options.save + "-plant.ppm", with.plantRays, kWidth, kHeight);
        savePpm(options.save + "-water.ppm", with.waterRays, kWidth, kHeight);
        savePpm(options.save + "-maps.ppm", with.maps, kWidth, kHeight);
        savePpm(options.save + "-rays.ppm", with.rays, kWidth, kHeight);
        savePpm(options.save + "-moved.ppm", with.movedRays, kWidth, kHeight);
    }

    // As on a card that cannot: asked for, and drawn with the maps.
    expect(!without.can && !without.on[0] && !without.on[1] && without.rays == without.maps &&
               without.rayError.empty(),
           "without ray tracing the switch changes nothing: the shadow maps' picture");
    if (!with.can)
    {
        // (the drawing is checked where a card can: lavapipe, in CI)
        std::printf("this card has no ray tracing: %s\n", with.rayError.c_str());
        expect(!options.require || with.info.gpu.find("llvmpipe") == std::string::npos,
               "lavapipe traces rays");
        return failures > 0 ? 1 : 0;
    }
    if (!with.rayError.empty())
        std::printf("rays: %s\n", with.rayError.c_str());
    expect(with.on[0] && with.on[1] && !with.on[2] && with.rayError.empty(),
           "the rays are used when switched on, and only then");
    std::printf("in the rays' scene: %d in the little world, %d on the island with the ride\n",
                with.instances[0], with.instances[1]);
    expect(with.instances[0] == 1 && with.instances[1] > 10,
           "the island, its plants, the track and each part of the train stand in the scene");
    expect(with.creatures > 1000, "the sea's creatures stand in it too");
    expect(with.off == with.maps && with.maps == without.maps,
           "switched off again: the shadow maps' picture, as on a card without ray tracing");

    // The island: the same shadows (their edges softer or sharper).
    const int total = kWidth * kHeight;
    const int shaded = differing(with.maps, with.unlit, 45);
    const int apart = differing(with.rays, with.maps, 45);
    const int movedBy = differing(with.movedRays, with.rays, 45);
    const int movedApart = differing(with.movedRays, with.movedMaps, 45);
    std::printf("the island: the maps' shadows change %d of %d pixels; the rays' picture differs "
                "from the maps' in %d, after the train moved (%d pixels changed) in %d\n",
                shaded, total, apart, movedBy, movedApart);
    expect(shaded > total / 50 && apart * 4 < shaded, "the rays' shadows lie where the maps' do");
    expect(movedBy > 1000 && movedApart * 4 < shaded, "... the moving train's too");
    return failures > 0 ? 1 : 0;
}
