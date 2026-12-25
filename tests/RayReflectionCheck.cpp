// Ray-traced reflections in Vulkan (ADR 0037, stage 2: rayReflection.glsl, VulkanSea's REFLECT_RAYS
// builds), on a card that can trace rays (lavapipe, Mesa's Vulkan in software, can):
//   1. a perfect mirror on a wall, and behind the camera, so nowhere on screen, a painted wall with
//      a slab, a sheet with holes, a moving box and a train before it. What the mirror shows must be
//      what a camera standing where the mirror would put this one sees, looking out of the mirror:
//      the same picture the other way round. That is every part of a hit at once: where it lands,
//      which picture and which texel, the paint, the sun, the shadows, the holes, the parts of the
//      train. Reflections on screen (SSR) find none of it
//   2. the flat island and the ride in the sea: nearly the mirrored picture's reflection, which is
//      not drawn then (but at night, for the lamps' streaks), and as calm: from one frame to the
//      next no more of the sea jumps. Under the water no scene is put together for the rays
//   3. a soaked floor: mirrors what is out of the picture; Water Reflections Off: nothing does
//   4. switched off, or on a card without ray tracing, the picture is the old one to the pixel
// The validation layer finds nothing wrong in any of it.
//
// The shadow maps soften the edges of the shadows a camera sees and the rays do not, so a small share
// of the pixels may differ.
//
// Skipped without a Vulkan card or a screen unless --require; --require-validation also fails it
// without the validation layer. --save <prefix> writes the pictures as <prefix>-<name>.ppm.
#include "BlockMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "RenderPlan.h"
#include "SunLight.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrainModel.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"
#include "VulkanRide.h"
#include "VulkanSea.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const float kHour = 10.0f;
int failures = 0;

using Picture = std::vector<unsigned char>;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

//************************************************************************
//
// * The room: a mirror at z 0 facing -z, a painted wall at z -30 facing it (and the sun)
//========================================================================
enum Texture : unsigned int
{
    kWhite,
    kChecks, // four colours, a texel of black in one corner: which way up shows
    kHoles,  // yellow, every other pair of texels open
    kTextures
};

std::vector<VulkanTerrain::Picture> pictures()
{
    std::vector<VulkanTerrain::Picture> made(kTextures);
    for (VulkanTerrain::Picture &picture : made)
    {
        picture.pixels.assign(16 * 16 * 4, 255);
        picture.repeat = true;
    }
    for (size_t y = 0; y < 16; ++y)
        for (size_t x = 0; x < 16; ++x)
        {
            unsigned char *checks = &made[kChecks].pixels[(y * 16 + x) * 4];
            checks[0] = x < 8 ? 230 : 60;
            checks[1] = y < 8 ? 210 : 70;
            checks[2] = (x < 8) == (y < 8) ? 60 : 190;
            if (x < 3 && y < 3)
                checks[0] = checks[1] = checks[2] = 10;
            unsigned char *holes = &made[kHoles].pixels[(y * 16 + x) * 4];
            holes[2] = 40;
            holes[3] = (x / 2 + y / 2) % 2 == 0 ? 255 : 0;
        }
    return made;
}

// An upright sheet from (x0, y0) to (x1, y1) at z, facing +z or -z.
void addSheet(float x0, float y0, float x1, float y1, float z, float facing, float repeat,
              const float paint[3], float sky, std::vector<BlockMesh::Vertex> &out)
{
    const float corners[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    for (int i = 0; i < 4; ++i)
    {
        const float *c = corners[facing > 0.0f ? i : 3 - i];
        BlockMesh::Vertex v;
        v.pos[0] = x0 + (x1 - x0) * c[0];
        v.pos[1] = y0 + (y1 - y0) * c[1];
        v.pos[2] = z;
        for (int k = 0; k < 3; ++k)
        {
            v.normal[k] = k == 2 ? facing : 0.0f;
            v.color[k] = paint[k];
        }
        v.uv[0] = c[0] * repeat;
        v.uv[1] = c[1] * repeat;
        v.extra[0] = v.extra[1] = v.extra[2] = 0.0f;
        v.extra[3] = sky;
        out.push_back(v);
    }
}

BlockMesh::PackedChunk chunkOf(const BlockMesh::Batches &solid)
{
    std::vector<unsigned int> numbers;
    for (unsigned int t = 0; t < kTextures; ++t)
        numbers.push_back(t);
    BlockMesh::PackedChunk chunk;
    chunk.solid = BlockMesh::pack(solid, numbers);
    for (int k = 0; k < 3; ++k)
    {
        chunk.lo[k] = -60.0f;
        chunk.hi[k] = 60.0f;
    }
    return chunk;
}

const float kMirror[4] = {-9.0f, 1.0f, 9.0f, 13.0f}; // x0, y0, x1, y1

std::vector<BlockMesh::PackedChunk> room(bool mirror, bool floor = false)
{
    BlockMesh::Batches solid(kTextures);
    const float white[3] = {1.0f, 1.0f, 1.0f}, paint[3] = {0.9f, 0.7f, 1.0f};
    const float slab[3] = {0.3f, 0.8f, 0.4f};
    addSheet(-40.0f, -20.0f, 40.0f, 40.0f, -30.0f, 1.0f, 20.0f, paint, 1.0f, solid[kChecks]);
    addSheet(-14.0f, 10.0f, -6.0f, 14.0f, -26.0f, 1.0f, 1.0f, slab, 1.0f, solid[kWhite]);
    addSheet(4.0f, 9.0f, 14.0f, 19.0f, -27.0f, 1.0f, 1.0f, white, 1.0f, solid[kHoles]);
    if (floor)
    {
        const size_t first = solid[kWhite].size();
        addSheet(-40.0f, -20.0f, 40.0f, 30.0f, 0.0f, 1.0f, 1.0f, slab, 1.0f, solid[kWhite]);
        for (size_t i = first; i < solid[kWhite].size(); ++i)
        {
            BlockMesh::Vertex &v = solid[kWhite][i]; // the upright sheet laid down
            v.pos[2] = -v.pos[1];
            v.pos[1] = v.normal[2] = 0.0f;
            v.normal[1] = 1.0f;
        }
    }
    std::vector<BlockMesh::PackedChunk> chunks;
    chunks.push_back(chunkOf(solid));
    // a plant (one that stands still): in a shape of its own for the rays
    BlockMesh::Batches plants(kTextures);
    const float leaf[3] = {0.3f, 0.9f, 0.3f};
    addSheet(-4.0f, 12.0f, 3.0f, 19.0f, -27.0f, 1.0f, 1.0f, leaf, 1.0f, plants[kHoles]);
    BlockMesh::PackedChunk plant = chunkOf(plants);
    std::swap(plant.solid, plant.plant);
    chunks.push_back(std::move(plant));
    if (mirror)
    {
        // (no sky reaches it: all it shows is what it mirrors)
        BlockMesh::Batches glass(kTextures);
        const float black[3] = {0.0f, 0.0f, 0.0f};
        addSheet(kMirror[0], kMirror[1], kMirror[2], kMirror[3], 0.0f, -1.0f, 1.0f, black, 0.0f,
                 glass[kWhite]);
        BlockMesh::PackedChunk own = chunkOf(glass);
        for (BlockMesh::Range &range : own.solid.ranges)
            range.material = Materials::tag(Materials::Ice);
        chunks.push_back(std::move(own));
    }
    return chunks;
}

// What moves: a box's side, painted, before the wall.
BlockMesh::PackedChunk mover(float x)
{
    BlockMesh::Batches solid(kTextures);
    const float paint[3] = {1.0f, 0.25f, 0.2f};
    addSheet(x, 2.0f, x + 4.0f, 6.0f, -24.0f, 1.0f, 1.0f, paint, 1.0f, solid[kWhite]);
    return chunkOf(solid);
}

struct Camera
{
    float eye[3], at[3];
    float projection[16], view[16], viewProjection[16];
};

Camera camera(float ex, float ey, float ez, float ax, float ay, float az)
{
    Camera c;
    const float eye[3] = {ex, ey, ez}, at[3] = {ax, ay, az}, up[3] = {0.0f, 1.0f, 0.0f};
    for (int k = 0; k < 3; ++k)
    {
        c.eye[k] = eye[k];
        c.at[k] = at[k];
    }
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 3000.0f, c.projection);
    lookAt(eye, at, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

// Where a point of the world is in the picture, in pixels.
void pixelOf(const Camera &cam, float x, float y, float z, int &px, int &py)
{
    const float *m = cam.viewProjection;
    float clip[4];
    for (int r = 0; r < 4; ++r)
        clip[r] = m[r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r];
    px = static_cast<int>((clip[0] / clip[3] * 0.5f + 0.5f) * kWidth);
    py = static_cast<int>((0.5f - clip[1] / clip[3] * 0.5f) * kHeight);
}

CTrack loopTrack(float radius, float height, float z, float trainU)
{
    CTrack track;
    track.points.clear();
    for (int i = 0; i < 8; ++i)
    {
        const float a = static_cast<float>(i) * 6.2831853f / 8.0f;
        track.points.push_back(
            ControlPoint(Pnt3f(radius * std::cos(a), height + 1.5f * std::sin(3.0f * a),
                               z + radius * 0.35f * std::sin(a))));
    }
    track.trainU = trainU;
    return track;
}

//************************************************************************
//
// * Drawing
//========================================================================
bool capture(VulkanRenderer &renderer, const std::vector<VulkanRenderer::Overlay *> &overlays,
             Picture &rgba, std::string &error)
{
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    if (!renderer.captureNext())
    {
        error = "the swapchain's pictures cannot be copied from";
        return false;
    }
    uint32_t width = 0, height = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (!renderer.drawFrame(black, error, VulkanRenderer::Workload(), overlays))
            return false;
        if (renderer.captured(rgba, width, height))
        {
            if (width == static_cast<uint32_t>(kWidth) && height == static_cast<uint32_t>(kHeight))
                return true;
            error = "the picture is " + std::to_string(width) + "x" + std::to_string(height);
            return false;
        }
    }
    error = "no frame was read back";
    return false;
}

struct Run
{
    VulkanRenderer::Info info;
    bool can = false;         // the card traces rays (and was let)
    bool traced[2] = {};      // rays used: in the room, over the sea
    bool tracedOff = true;    // ... after they were switched off
    bool mirrorDrawn[2] = {}; // the mirrored picture drawn: without rays, with
    int instances = 0;
    std::string rayError, uniformError;
    Picture screen, rays, moved, outside, movedOutside;
    Picture seaPlanar, seaRays, seaOff, seaSky;
    Picture nextPlanar, nextRays; // ... a thirtieth of a second later
    // Out over the open sea, clouds and nothing else in it, at both moments.
    Picture openPlanar[2], openRays[2];
    // A soaked floor, looked down on: what it mirrors is out of the picture.
    Picture wetScreen, wetRays;
    // Water Reflections Off, with the switch off and on: the floor, the sea.
    Picture wetNone, wetNoneRays, openNone, openNoneRays;
    bool skyTraced = false;  // Reflect: Sky and Block Reflections: Sky, by rays still
    bool nightDrawn = false; // the mirrored picture, by rays at night
    bool underReady = true;  // a scene for the rays under the water
};

// Everything drawn with (on the heap: too much for a function's stack).
struct Stage
{
    VulkanRenderer renderer;
    VulkanSun sun;
    VulkanTerrain terrain, movers, ground; // the room, what moves in it; the island
    VulkanRide ride;
    VulkanSea sea;
};

// The room, then the island in the sea. allow: as on a card with ray
// tracing, or on one without.
bool draw(bool allow, const std::vector<BlockMesh::PackedChunk> &island, Run &run,
          std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window = glfwCreateWindow(kWidth, kHeight, "RayReflectionCheck", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        const auto stage = std::make_unique<Stage>();
        VulkanRenderer &renderer = stage->renderer;
        VulkanSun &sun = stage->sun;
        VulkanTerrain &terrain = stage->terrain, &movers = stage->movers, &ground = stage->ground;
        VulkanRide &ride = stage->ride;
        VulkanSea &sea = stage->sea;
        renderer.allowRayTracing(allow);
        // the mirror a perfect one (a reflectance of 2.5 is all of the light:
        // Materials::Table::uniforms), painted black; the carts and the rails dull, for what
        // they mirror in turn is the sky alone in the rays' picture
        Materials::Table materials;
        for (const Materials::Id id : {Materials::Ice, Materials::Iron, Materials::Steel})
        {
            Materials::Params &params = materials[id];
            params = Materials::Params();
            params.roughness = id == Materials::Ice ? 0.0f : 1.0f;
            params.reflectance = id == Materials::Ice ? 2.5f : 0.0f;
        }
        materials.changed();
        ok = renderer.start(window, error) && sun.start(renderer, error) &&
             terrain.start(renderer, error, &sun, pictures()) &&
             movers.start(renderer, error, &sun, pictures()) &&
             ground.start(renderer, error, &sun) && ride.start(renderer, error, &sun) &&
             sea.start(renderer, sun, error);
        run.can = ok && sun.canTrace();
        sea.setBloom(false);
        sea.setGodRays(false);
        sea.setSsao(false);
        float hour = kHour, seconds = 3.0f, wetness = 0.0f;
        bool blocks = true; // Block Reflections
        // One picture: as VulkanScene::frame() goes about it.
        const auto shoot = [&](const Camera &cam, VulkanTerrain &world, bool water, bool rays,
                               Picture &into) {
            const BlockMesh::Lights lights = BlockMesh::basicLights(false);
            VulkanTerrain *moving = movers.uploaded() && !water ? &movers : nullptr;
            world.set(cam.viewProjection, lights);
            movers.set(cam.viewProjection, lights);
            ride.set(cam.viewProjection, lights);
            LightingFrame frame;
            frame.timeOfDay = hour;
            frame.shadows = true;
            frame.time = seconds;
            frame.wetness = wetness;
            frame.cameraUnderwater = water && cam.eye[1] < OceanWorld::waterLevel();
            frame.materials = &materials;
            // (the rays need only that the materials mirror at all)
            frame.materialReflections =
                static_cast<int>(!blocks          ? Materials::Reflections::Off
                                 : rays && !water ? Materials::Reflections::Sky
                                                  : Materials::Reflections::Screen);
            if (water)
                LandWorld::shadowBounds(frame.casterMin, frame.casterMax);
            else
                for (int k = 0; k < 3; ++k)
                {
                    frame.casterMin[k] = -45.0f;
                    frame.casterMax[k] = 45.0f;
                }
            frame.staticSceneKey = water ? 7 : 3;
            frame.hasFocus = true;
            frame.focus[1] = 8.0f;
            frame.focus[2] = water ? 0.0f : -20.0f;
            frame.hdr = true;
            frame.waterLevel = water ? OceanWorld::waterLevel() : -1e9f;
            sun.set(frame, cam.eye);
            sea.setOn(water);
            sea.set(cam.projection, cam.view, OceanWorld::waterLevel(), frame.time);
            sun.setCasters({&world, &ride});
            sun.setRayMovers({moving});
            sun.setRayReflections(rays);
            sea.setRayReflections(rays);
            sun.readyRays();
            sea.setDrawers({&world, moving, &ride}, 2);
            return capture(renderer, {&sun, &sea}, into, error);
        };
        // the room
        const CTrack track = loopTrack(9.0f, 5.0f, -18.0f, 1.2f);
        TrackMesh mesh;
        if (ok)
        {
            mesh.update(track, kSpline);
            std::vector<TrainModel::Part> parts;
            TrainModel::parts(track, kSpline, 3.0f, parts);
            // (without the skins' outer layer, half see-through: rays pass
            // it, as the shadows do)
            parts.erase(std::remove_if(parts.begin(), parts.end(),
                                       [](const TrainModel::Part &part) { return part.cutout; }),
                        parts.end());
            ride.setTrain(parts);
            ok = ride.setTrack(mesh, error);
        }
        const Camera into = camera(1.0f, 7.0f, -10.0f, 1.0f, 7.0f, 0.0f);
        const Camera out = camera(1.0f, 7.0f, 10.0f, 1.0f, 7.0f, 0.0f);
        ok = ok && terrain.upload(room(true), error);
        movers.setMoving(mover(-3.0f));
        ok = ok && shoot(into, terrain, false, false, run.screen) &&
             shoot(into, terrain, false, true, run.rays);
        run.traced[0] = sea.raysTraced();
        run.instances = sun.rays().instances();
        movers.setMoving(mover(1.0f));
        ok = ok && shoot(into, terrain, false, true, run.moved);
        ok = ok && terrain.upload(room(false), error);
        ok = ok && shoot(out, terrain, false, false, run.movedOutside);
        movers.setMoving(mover(-3.0f));
        ok = ok && shoot(out, terrain, false, false, run.outside);
        const RenderPlan::WaterReflections none = RenderPlan::waterReflections(0);
        const RenderPlan::WaterReflections high = RenderPlan::waterReflections(3);
        const Camera down = camera(1.0f, 3.0f, 10.0f, 1.0f, 0.0f, 5.4f);
        wetness = 1.0f;
        blocks = false;
        ok = ok && terrain.upload(room(false, true), error);
        ok = ok && shoot(down, terrain, false, false, run.wetScreen) &&
             shoot(down, terrain, false, true, run.wetRays);
        sea.setWaterDetail(none, RenderPlan::Underwater());
        ok = ok && shoot(down, terrain, false, false, run.wetNone) &&
             shoot(down, terrain, false, true, run.wetNoneRays);
        sea.setWaterDetail(high, RenderPlan::Underwater());
        wetness = 0.0f;
        blocks = true;
        // the island
        if (ok)
        {
            const CTrack over = loopTrack(40.0f, 9.0f, 40.0f, 5.2f);
            mesh.update(over, kSpline);
            std::vector<TrainModel::Part> parts;
            TrainModel::parts(over, kSpline, 3.0f, parts);
            ride.setTrain(parts);
            ok = ride.setTrack(mesh, error) && ground.upload(island, error);
        }
        const float level = OceanWorld::waterLevel();
        const Camera low = camera(0.0f, level + 7.0f, 175.0f, 0.0f, level + 3.0f, 0.0f);
        ok = ok && shoot(low, ground, true, false, run.seaPlanar);
        run.mirrorDrawn[0] = sea.reflectionDrawn();
        ok = ok && shoot(low, ground, true, true, run.seaRays);
        run.mirrorDrawn[1] = sea.reflectionDrawn();
        run.traced[1] = sea.raysTraced();
        const Camera away = camera(0.0f, level + 7.0f, 175.0f, 0.0f, level + 3.0f, 350.0f);
        ok = ok && shoot(away, ground, true, false, run.openPlanar[0]) &&
             shoot(away, ground, true, true, run.openRays[0]);
        seconds += 1.0f / 30.0f;
        ok = ok && shoot(away, ground, true, false, run.openPlanar[1]) &&
             shoot(away, ground, true, true, run.openRays[1]);
        ok = ok && shoot(low, ground, true, false, run.nextPlanar) &&
             shoot(low, ground, true, true, run.nextRays);
        seconds = 3.0f;
        Picture unseen;
        hour = 22.0f;
        ok = ok && shoot(low, ground, true, true, unseen);
        run.nightDrawn = sea.raysTraced() && sea.reflectionDrawn();
        hour = kHour;
        const Camera under = camera(0.0f, level - 7.0f, 175.0f, 0.0f, level - 5.0f, 0.0f);
        ok = ok && shoot(under, ground, true, true, unseen);
        run.underReady = sun.mirrorsOn();
        ok = ok && shoot(low, ground, true, false, run.seaOff);
        run.tracedOff = sea.raysTraced();
        sea.setSkyMapped(true);
        ok = ok && shoot(low, ground, true, true, unseen);
        run.skyTraced = sea.raysTraced();
        sea.setSkyMapped(false);
        sea.setWaterDetail(none, RenderPlan::Underwater());
        ok = ok && shoot(low, ground, true, false, run.seaSky);
        blocks = false;
        ok = ok && shoot(away, ground, true, false, run.openNone) &&
             shoot(away, ground, true, true, run.openNoneRays);
        run.rayError = sun.rayError() + sea.rayError();
        run.uniformError = sea.uniformError();
        sea.stop();
        ride.stop();
        movers.stop();
        ground.stop();
        terrain.stop();
        sun.stop();
        renderer.stop();
        run.info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}

void save(const std::string &path, const Picture &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

//************************************************************************
//
// * Comparing
//========================================================================
int apart(const Picture &a, size_t i, const Picture &b, size_t j)
{
    int most = 0;
    for (size_t k = 0; k < 3; ++k)
        most = (std::max)(most, std::abs(a[i + k] - b[j + k]));
    return most;
}

// The mirror's part of `in` against `out` the other way round: how many of
// its pixels are more than `tolerance` (of 255, any channel) off.
int wrongInMirror(const Picture &in, const Picture &out, int tolerance, int &pixels)
{
    const Camera into = camera(1.0f, 7.0f, -10.0f, 1.0f, 7.0f, 0.0f);
    int x0, y0, x1, y1;
    pixelOf(into, kMirror[0], kMirror[3], 0.0f, x0, y0);
    pixelOf(into, kMirror[2], kMirror[1], 0.0f, x1, y1);
    if (x0 > x1)
        std::swap(x0, x1); // (looking along +z, +x is to the left)
    x0 = (std::max)(x0, 0) + 2;
    y0 = (std::max)(y0, 0) + 2;
    x1 = (std::min)(x1, kWidth) - 2;
    y1 = (std::min)(y1, kHeight) - 2;
    int wrong = 0;
    pixels = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            const size_t i = static_cast<size_t>(y * kWidth + x) * 4;
            // (or a pixel next to it: an edge may fall on either side)
            int least = 255;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const int at = (y + dy) * kWidth + (kWidth - 1 - x) + dx;
                    least = (std::min)(least, apart(in, i, out, static_cast<size_t>(at) * 4));
                }
            ++pixels;
            wrong += least > tolerance;
        }
    return wrong;
}

// Pixels a good deal lighter or darker than a moment before (all three colours
// together).
int jumping(const Picture &a, const Picture &b, int by = 45)
{
    int count = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
        count += std::abs(a[i] + a[i + 1] + a[i + 2] - b[i] - b[i + 1] - b[i + 2]) > by;
    return count;
}

// How far apart the two are over the picture's cells of 16 pixels a side, on
// average (of 255): the ripples even out, what is mirrored where does not.
double cellsApart(const Picture &a, const Picture &b)
{
    const int cell = 16;
    double sum = 0.0;
    int cells = 0;
    for (int y = 0; y < kHeight; y += cell)
        for (int x = 0; x < kWidth; x += cell, ++cells)
            for (int k = 0; k < 3; ++k)
            {
                int off = 0;
                for (int j = 0; j < cell; ++j)
                    for (int i = 0; i < cell; ++i)
                    {
                        const size_t at = static_cast<size_t>(((y + j) * kWidth + x + i) * 4 + k);
                        off += a[at] - b[at];
                    }
                sum += std::abs(off) / (3.0 * cell * cell);
            }
    return sum / cells;
}
} // namespace

int main(int argc, char **argv)
{
    bool require = false, requireValidation = false;
    std::string prefix;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            prefix = argv[++i];
    }
    const auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require ? 1 : 0;
    };
    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");
    std::vector<BlockMesh::PackedChunk> island;
    {
        LandWorld world;
        while (!world.takePacked(true, 1.0f, island))
        {
        }
    }
    std::string error;
    Run with, without;
    const bool drew = draw(true, island, with, error);
    if (!drew)
        std::printf("Vulkan: %s\n", error.c_str());
    error.clear();
    const bool drewWithout = draw(false, island, without, error);
    if (!drewWithout)
        std::printf("Vulkan without ray tracing: %s\n", error.c_str());
    glfwTerminate();
    expect(drew && drewWithout, "Vulkan drew the room and the sea");
    std::printf("Vulkan on %s, validation %s; ray tracing: %s\n", with.info.gpu.c_str(),
                with.info.validation ? "on" : "not installed", with.can ? "yes" : "no");
    if (requireValidation)
        expect(with.info.validation, "the validation layer was on");
    if (with.info.validation)
        expect(with.info.validationErrors + without.info.validationErrors == 0,
               "the validation layer found no errors");
    if (!with.uniformError.empty())
        std::printf("uniforms: %s\n", with.uniformError.c_str());
    expect(with.uniformError.empty(), "every uniform was one its shader has");
    if (!drew || !drewWithout)
        return 1;
    if (!prefix.empty())
    {
        save(prefix + "-screen.ppm", with.screen);
        save(prefix + "-rays.ppm", with.rays);
        save(prefix + "-outside.ppm", with.outside);
        save(prefix + "-sea-planar.ppm", with.seaPlanar);
        save(prefix + "-sea-rays.ppm", with.seaRays);
        save(prefix + "-sea-sky.ppm", with.seaSky);
        save(prefix + "-wet-screen.ppm", with.wetScreen);
        save(prefix + "-wet-rays.ppm", with.wetRays);
        save(prefix + "-wet-none.ppm", with.wetNone);
        save(prefix + "-open-planar.ppm", with.openPlanar[0]);
        save(prefix + "-open-rays.ppm", with.openRays[0]);
    }
    expect(!without.can && !without.traced[0] && !without.traced[1] &&
               without.seaRays == without.seaPlanar && without.rayError.empty() &&
               without.mirrorDrawn[1],
           "without ray tracing the switch changes nothing: the mirrored picture's reflections");
    if (!with.can)
    {
        expect(!require || with.info.gpu.find("llvmpipe") == std::string::npos,
               "lavapipe traces rays");
        return failures > 0 ? 1 : 0;
    }
    if (!with.rayError.empty())
        std::printf("rays: %s\n", with.rayError.c_str());
    expect(with.traced[0] && with.traced[1] && !with.tracedOff && with.rayError.empty(),
           "the rays are used when switched on, and only then");

    // The room.
    int pixels = 0;
    const int wrong = wrongInMirror(with.rays, with.outside, 12, pixels);
    const int blind = wrongInMirror(with.screen, with.outside, 12, pixels);
    const int still = wrongInMirror(with.moved, with.outside, 12, pixels);
    const int moved = wrongInMirror(with.moved, with.movedOutside, 12, pixels);
    std::printf("the mirror: %d pixels, %d not what a camera looking out of it sees (%d with "
                "reflections on screen); the box moved: %d, against where it was %d; %d things in "
                "the rays' scene\n",
                pixels, wrong, blind, moved, still, with.instances);
    expect(pixels > 40000 && wrong * 50 < pixels, "the mirror shows what is behind the camera");
    expect(blind * 2 > pixels, "... which reflections on screen cannot");
    expect(moved * 50 < pixels && still > moved + pixels / 200,
           "... and what moves, where it is now");

    // The soaked floor.
    const int soaked = jumping(with.wetRays, with.wetNone, 20);
    const int soakedScreen = jumping(with.wetScreen, with.wetNone, 20);
    std::printf("the soaked floor: %d pixels mirror something by rays, %d on screen\n", soaked,
                soakedScreen);
    expect(soaked > 5000 && soaked > soakedScreen * 2,
           "soaked ground mirrors what is out of the picture");
    expect(with.wetNoneRays == with.wetNone && with.openNoneRays == with.openNone,
           "Water Reflections Off: none, on the ground and the sea, by rays either");
    expect(with.skyTraced, "Reflect: Sky: the materials' reflections still by rays");

    // The sea.
    const double mirrored = cellsApart(with.seaPlanar, with.seaSky);
    const double off = cellsApart(with.seaRays, with.seaPlanar);
    std::printf("the sea, cell by cell: the mirrored picture is %.2f from the sky alone, the rays' "
                "%.2f from the mirrored picture\n",
                mirrored, off);
    expect(mirrored > 1.0 && off * 2.0 < mirrored, "the sea mirrors the island by rays too");
    expect(with.mirrorDrawn[0] && !with.mirrorDrawn[1],
           "... and the scene is not drawn a second time for it");
    const int jumpsPlanar = jumping(with.nextPlanar, with.seaPlanar);
    const int jumpsRays = jumping(with.nextRays, with.seaRays);
    std::printf("a thirtieth of a second later: %d pixels jump with the mirrored picture, %d by "
                "rays\n",
                jumpsPlanar, jumpsRays);
    expect(jumpsRays * 2 <= jumpsPlanar * 3 + 400, "... and it is as calm by rays");
    const int openPlanar = jumping(with.openPlanar[1], with.openPlanar[0], 20);
    const int openRays = jumping(with.openRays[1], with.openRays[0], 20);
    std::printf("... out over the open sea: %d with the mirrored picture, %d by rays\n", openPlanar,
                openRays);
    expect(openRays <= openPlanar + 200, "... the clouds in it too, far out");
    expect(with.nightDrawn, "at night it is, for the lamps' streaks");
    expect(!with.underReady, "under the water no scene is put together for the rays");
    expect(with.seaOff == with.seaPlanar && with.seaPlanar == without.seaPlanar,
           "switched off again: the same picture as before, as on a card without ray tracing");
    return failures > 0 ? 1 : 0;
}
