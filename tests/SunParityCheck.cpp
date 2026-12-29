// Step 7 of the move to Vulkan (docs/adr/0022): Lighting on, with shadows, must look the same
// drawn by OpenGL and by Vulkan. The flat island, a looping track and the train on it are drawn
// from a camera beside the train, lit by the sun at two hours of the day, and the island's display
// of the special materials (step 10c) in the afternoon, by
//   1. OpenGL, as TrainView draws them with Lighting on (AdvancedLighting: the two shadow maps
//      drawn first, the blocks with the alpha test, then the scene through its shader), and
//   2. Vulkan (VulkanSun's shadow maps, VulkanTerrain and VulkanRide lit by sun.frag, read back
//      with VulkanRenderer::captureNext),
// with what this step leaves for later (rain, wet surfaces, water) off in both, and the two
// are compared pixel by pixel; the headlight is on (step 10a) and the special materials too
// (step 10c, their reflections of the sky), as TrainView has them by default. Vulkan draws the
// display once more without the materials, which must change a good part of it, the last hour
// without the headlight, which must darken some of the picture, and the morning without
// shadows, which must brighten a good part of it (the maps are really read).
// Step 10e adds a fourth shot at noon of a pond and a glass tank with water in it, drawn last and
// blended (LandWorld::drawWater: the lighting shader's uTranslucent; Vulkan: VulkanTerrain::
// seeThrough()), and Vulkan draws it once more without them, which must change it.
// Also checks, without a card, SunLight's plan (the fine map centred on the focus, the coarse
// map drawn again only when the sun turns or the scenery changes), that the Sun block has room
// for every material and that blocksSun.vert carries LandWaterMotion.h's GLSL as it is (it runs
// from the repository root to read them; that sun.frag is what OpenGL's GLSL makes is
// SeaParityCheck's to check).
// Phase 3a of Video Settings (ADR 0032): both draw the 9:00 shot again at Shadows Low (one
// 1024 map) and Ultra (two 4096 maps), the maps made again at those sizes while running
// (AdvancedLighting / VulkanSun::setShadowSizes); the two must match, and differ from High's.
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips the drawing unless
// --require (tests/linux passes it); --require-validation also fails it without the layer.
// --save <prefix> writes <prefix>-opengl-<n>.ppm, -vulkan-<n>.ppm, -noshadow.ppm, -nolamp.ppm
// -nomaterials.ppm, and -opengl-Low.ppm, -vulkan-Ultra.ppm and so on.
#include "AdvancedLighting.h"
#include "VulkanScene.h"
#include "BlockMesh.h"
#include "CardMaker.h"
#include "PictureCheck.h"
#include "SeeThroughBlocks.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "RenderPlan.h"
#include "GraphicsSettings.h"
#include "LandWaterMotion.h"
#include "SunLight.h"
#include "TestTrack.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrackSampling.h"
#include "TrainModel.h"
#include "VulkanRide.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
// The flat island's display of the special materials (step 10c) in the
// afternoon, then the ride at two hours: the morning sun from the east, the
// low evening sun from the west.
// Step 10e: then at noon the pond and the glass tank (SeeThroughBlocks.h).
const int kShots = 4;
const float kHours[kShots] = {15.0f, 9.0f, 17.0f, 12.0f};
const int kViews[kShots] = {1, 0, 0, 2}; // camera(): the display, the ride, the see-through
const int kLampShot = 2; // the last hour with the ride: drawn again without the lamp
// Phase 3a (ADR 0032): the morning's shot again at two Shadows levels
const int kLevels = 2;
const int kLevelOf[kLevels] = {GraphicsSettings::ShadowsLow, GraphicsSettings::ShadowsUltra};
const int kLevelShot = 1;
const float kSeconds = 3.0f; // the plants' sway and the riders' animation
struct Camera
{
    float eye[3], look[3];
    float projection[16], view[16], viewProjection[16];
};

// View 0: from outside the loop and above the train: the train, the track
// and their shadows on the grass, the trees beyond. View 1: the display of
// the materials at the island's north edge (LandWorld's buildFlat: eight
// blocks on stands, on a floor of ice, z about -74), from the south-east.
// View 2 (step 10e): from the south, above, the pond (x 40 to 55) and the
// glass tank (x 85 to 95) on the grass east of the loop.
Camera camera(const CTrack &track, int view)
{
    std::vector<float> at;
    TrainModel::vehiclePositions(track, kSpline, at);
    float centre[3] = {at[3], at[4] - 4.0f, at[5]};
    Camera c;
    c.eye[0] = centre[0] * 1.6f + 6.0f;
    c.eye[1] = centre[1] + 22.0f;
    c.eye[2] = (centre[2] + 10.0f) * 1.6f - 10.0f;
    if (view == 1 || view == 2)
    {
        const float eyes[2][3] = {{0.0f, 19.0f, -36.0f}, {68.0f, 18.0f, 20.0f}};
        const float ats[2][3] = {{0.0f, 2.0f, -72.0f}, {68.0f, 1.0f, -18.0f}};
        for (int k = 0; k < 3; ++k)
        {
            c.eye[k] = eyes[view - 1][k];
            centre[k] = ats[view - 1][k];
        }
    }
    for (int k = 0; k < 3; ++k)
        c.look[k] = centre[k] - c.eye[k];
    const float up[3] = {0.0f, 1.0f, 0.0f};
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, c.projection);
    lookAt(c.eye, centre, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

// The special materials as they are by default (step 10c), their
// reflections of the sky (what Screen adds is traced in the post pass, which
// this picture has not).
const Materials::Table kMaterials;

// The sun's frame as TrainView fills it, with this step's leftovers off
// (the headlight on since step 10a, the special materials since 10c).
LightingFrame lightingFrame(const CTrack &track, const Camera &cam, float hour, bool shadows,
                            bool headlight = true, bool materials = true)
{
    LightingFrame frame;
    frame.timeOfDay = hour;
    frame.materials = materials ? &kMaterials : nullptr;
    frame.materialReflections = static_cast<int>(Materials::Reflections::Sky);
    frame.shadows = shadows;
    frame.headlight = headlight;
    frame.time = kSeconds;
    LandWorld::shadowBounds(frame.casterMin, frame.casterMax);
    frame.staticSceneKey = 7;
    frame.hasFocus = true;
    float length = std::sqrt(cam.look[0] * cam.look[0] + cam.look[1] * cam.look[1] +
                             cam.look[2] * cam.look[2]);
    for (int k = 0; k < 3; ++k)
        frame.focus[k] = cam.eye[k] + cam.look[k] / length * kShadowReach * 0.55f;
    frame.hasTrain =
        TrainModel::shadowSphere(track, kSpline, frame.trainCenter, frame.trainRadius,
                                 frame.trainKey) &&
        TrainModel::pose(track, kSpline, frame.trainPosition, frame.trainForward, frame.trainUp);
    return frame;
}

// Pixels of `lit` darker than in `unlit` by more than 12 (summed over the channels).
int darker(const std::vector<unsigned char> &lit, const std::vector<unsigned char> &unlit)
{
    int count = 0;
    for (size_t i = 0; i + 3 < lit.size() && i + 3 < unlit.size(); i += 4)
        count +=
            int(unlit[i]) + unlit[i + 1] + unlit[i + 2] - lit[i] - lit[i + 1] - lit[i + 2] > 12;
    return count;
}

// OpenGL: TrainView's Lighting on, at each hour.

bool drawOpenGL(CTrack track, const std::vector<LandWorld::PackedChunk> &chunks,
                std::vector<unsigned char> (&shots)[kShots],
                std::vector<unsigned char> (&levels)[kLevels], int (&levelSizes)[kLevels][2],
                std::string &renderer, std::string &error)
{
    GLFWwindow *window = openGlWindow("SunParityCheck OpenGL", kWidth, kHeight, error);
    if (!window)
        return false;
    if (const GLubyte *name = glGetString(GL_RENDERER))
        renderer = reinterpret_cast<const char *>(name);
    bool ok = true;
    GLenum glError = GL_NO_ERROR;
    {
        std::vector<unsigned int> names(LandTextures::TEXTURE_COUNT);
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
            names[static_cast<size_t>(t)] =
                PixelArt::upload(LandTextures::make(t), LandTextures::repeatsVertically(t));
        BlockMesh::Arena arena;
        std::vector<BlockMesh::Mesh> solids, plants, waters, glasses;
        for (const LandWorld::PackedChunk &chunk : chunks)
        {
            BlockMesh::Mesh solid = chunk.solid, plant = chunk.plant, water = chunk.water,
                            glass = chunk.glass;
            for (BlockMesh::Mesh *mesh : {&solid, &plant, &water, &glass})
                for (BlockMesh::Range &range : mesh->ranges)
                    range.texture = names[range.texture];
            solids.push_back(arena.add(std::move(solid)));
            plants.push_back(arena.add(std::move(plant)));
            waters.push_back(arena.add(std::move(water)));
            glasses.push_back(arena.add(std::move(glass)));
        }
        arena.compact();
        std::vector<const BlockMesh::Mesh *> allSolids, allPlants, seeThrough;
        for (size_t i = 0; i < solids.size(); ++i)
        {
            allSolids.push_back(&solids[i]);
            allPlants.push_back(&plants[i]);
            // LandWorld::drawSeeThrough's order: each chunk's water, its glass
            seeThrough.push_back(&waters[i]);
            seeThrough.push_back(&glasses[i]);
        }

        TrackRenderer rails;
        AdvancedLighting lighting;
        if (!lighting.init())
        {
            error = "AdvancedLighting could not start (OpenGL 3.0)";
            ok = false;
        }
        // the clouds' shadow from its map, as the game draws it (step 10n)
        lighting.setBakeCloudShadows(true);
        const auto drawShot = [&](int shot, std::vector<unsigned char> &into) {
            const Camera cam = camera(track, kViews[shot]);
            const LightingFrame frame = lightingFrame(track, cam, kHours[shot], true);
            lighting.prepare(frame);
            for (int cascade = 0; cascade < lighting.shadowCascades(); ++cascade)
            {
                if (!lighting.cascadeNeedsUpdate(cascade))
                    continue;
                lighting.beginShadowPass(cascade);
                // LandWorld::draw's shadow pass: the blocks (no plants)
                // with their textures and the alpha test, the leaves' holes
                glEnable(GL_TEXTURE_2D);
                glEnable(GL_ALPHA_TEST);
                glAlphaFunc(GL_GREATER, 0.5f);
                arena.draw(allSolids, 0);
                glDisable(GL_ALPHA_TEST);
                glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f);
                rails.draw(track, kSpline, true);
                if (cascade == 0 || lighting.farShadowHasTrain())
                    TrainModel::draw(track, kSpline, true, kSeconds);
                lighting.endShadowPass();
            }
            glViewport(0, 0, kWidth, kHeight);
            float sky[3];
            SunLight::skyColor(kHours[shot], sky);
            glClearColor(sky[0], sky[1], sky[2], 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(cam.projection);
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(cam.view);
            glEnable(GL_DEPTH_TEST);
            lighting.begin(frame);
            glEnable(GL_TEXTURE_2D);
            // the solid faces' backs culled, as LandWorld::draw() (ADR 0029;
            // Vulkan: setCullSolidBacks, step 10l)
            arena.draw(allSolids, 0, BlockMesh::Faces::CullSolidBacks);
            arena.draw(allPlants, 0);
            glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f); // LandWorld's setGlow(0)
            rails.draw(track, kSpline, false);
            TrainModel::draw(track, kSpline, false, kSeconds);
            // step 10e: the water and the glass last, blended (TrainView's
            // LandWorld::drawWater with Water off)
            lighting.setTranslucent(true);
            arena.drawSeeThrough(seeThrough, 0);
            lighting.setTranslucent(false);
            lighting.end();
            into = readBack(kWidth, kHeight);
        };
        for (int shot = 0; shot < kShots && ok; ++shot)
            drawShot(shot, shots[shot]);
        // phase 3a: the 9:00 shot at Shadows Low and Ultra, then High again
        for (int level = 0; level < kLevels && ok; ++level)
        {
            const RenderPlan::Shadows sizes = RenderPlan::shadows(kLevelOf[level]);
            lighting.setShadowSizes(sizes.fineSize, sizes.farSize);
            levelSizes[level][0] = lighting.fineShadowSize();
            levelSizes[level][1] = lighting.farShadowSize();
            drawShot(kLevelShot, levels[level]);
        }
        lighting.setShadowSizes(2048, 4096);
        glError = glGetError();
        rails.releaseResources();
        arena.release();
    }
    TrainModel::releaseTextures();
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (ok && glError != GL_NO_ERROR)
    {
        error = "OpenGL error " + std::to_string(glError);
        ok = false;
    }
    return ok;
}

struct VulkanRun
{
    VulkanRenderer::Info info;
    int passes[kShots] = {}; // shadow maps drawn in each shot's last frame
    int shadowDraws = 0;     // the casters' draws in the first shot's last frame
    int farMaps = 0;         // the coarse map, over the whole run
    bool filtered = false;
    int seeThroughDraws[kShots] = {}; // step 10e: the water's and glass's draws in each shot
    // step 10l: the first shot's block draws, and of them with no cut-out
    int blockDraws = 0, solidDraws = 0;
    // step 10m: a far train in the coarse map, at two places, drawn into it
    // and stamped on it (VulkanSun::setStampFarTrain): found far, the
    // pictures' differences at each place, the coarse map's redraws when
    // the train moved either way, the stamps then, and the pixels the
    // stamped train's shadow darkens
    bool stampFar = false;
    bool stamping = false; // the card keeps the second map (VulkanSun::stamping())
    int stampDiffer[2] = {-1, -1};
    int plainRedraws = -1, stampRedraws = -1, stampsMoved = -1, stampShadow = -1;
    // step 10n: the clouds' shadow map: drawn how many times, and the 9:00
    // shot's pixels that change when the clouds are worked out per pixel
    // instead, by more than 2 and at all
    int cloudMaps = 0, cloudDiffer = -1, cloudTouched = -1;
    // phase 3a: the maps' sizes at each Shadows level tried, and how many
    // times they were made again for it (the last: back to High, twice)
    int levelSizes[kLevels][2] = {};
    int levelRemade[kLevels + 1] = {};
};

// Vulkan: the sun's maps, the island and the ride lit by sun.frag, each shot
// read back, the display once more without the materials, the last hour once
// more without the headlight and the morning once more without shadows.
bool drawVulkan(CTrack track, const std::vector<LandWorld::PackedChunk> &chunks,
                std::vector<unsigned char> (&shots)[kShots],
                std::vector<unsigned char> (&levels)[kLevels], std::vector<unsigned char> &noShadow,
                std::vector<unsigned char> &noLamp, std::vector<unsigned char> &noMaterials,
                std::vector<unsigned char> &noSeeThrough, VulkanRun &run, std::string &error)
{
    GLFWwindow *window = vulkanWindow("SunParityCheck Vulkan", kWidth, kHeight, error);
    if (!window)
        return false;
    bool ok = false;
    {
        VulkanRenderer renderer;
        VulkanSun sun;
        VulkanTerrain terrain;
        terrain.setCullSolidBacks(true);
        VulkanRide ride;
        TrackMesh mesh;
        mesh.update(track, kSpline);
        if (renderer.start(window, error) && sun.start(renderer, error) &&
            terrain.start(renderer, error, &sun) && ride.start(renderer, error, &sun) &&
            terrain.upload(chunks, error) && ride.setTrack(mesh, error))
        {
            ok = true;
            run.filtered = sun.filtered();
            sun.setCasters({&terrain, &ride});
            sun.setBakeCloudShadows(true); // step 10n: as the game, and OpenGL above
            std::vector<TrainModel::Part> parts;
            TrainModel::parts(track, kSpline, kSeconds, parts);
            ride.setTrain(parts);
            // Each shot, the display once more without the materials (the
            // coarse map kept: the same hour), the last hour again without the
            // headlight (kept too), then the morning again, unshadowed.
            // Step 10e: then noon's see-through shot, and again without the
            // water and the glass.
            struct Frame
            {
                int shot;
                bool shadows, headlight, materials;
                std::vector<unsigned char> *into;
                bool seeThrough;
            };
            const Frame frames[] = {{0, true, true, true, &shots[0], true},
                                    {0, true, true, false, &noMaterials, true},
                                    {1, true, true, true, &shots[1], true},
                                    {2, true, true, true, &shots[2], true},
                                    {2, true, false, true, &noLamp, true},
                                    {1, false, true, true, &noShadow, true},
                                    {3, true, true, true, &shots[3], true},
                                    {3, true, true, true, &noSeeThrough, false}};
            for (const Frame &f : frames)
            {
                const Camera cam = camera(track, kViews[f.shot]);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sun.set(
                    lightingFrame(track, cam, kHours[f.shot], f.shadows, f.headlight, f.materials),
                    cam.eye);
                float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                SunLight::skyColor(kHours[f.shot], sky);
                VulkanRenderer::Overlay *last = f.seeThrough ? &terrain.seeThrough() : nullptr;
                ok = captureFrame(renderer, sky, {&sun, &terrain, &ride, last}, kWidth, kHeight,
                                  *f.into, error);
                if (!ok)
                    break;
                if (f.into == &shots[f.shot])
                    run.seeThroughDraws[f.shot] = terrain.windowSeeThroughDraws();
                if (f.into == &shots[0])
                {
                    run.blockDraws = terrain.drawCalls();
                    run.solidDraws = terrain.solidDraws();
                }
                if (f.into == &shots[f.shot])
                    run.passes[f.shot] = sun.shadowPasses();
                if (f.into == &shots[1])
                    run.shadowDraws = sun.shadowDraws();
            }
            run.farMaps = sun.farMapsDrawn();

            // Step 10n: the 9:00 shot again, its clouds' shadow worked out
            // per pixel (no map): nearly the same picture, and changed (the
            // map was read)
            run.cloudMaps = sun.cloudMapsDrawn();
            if (ok)
            {
                const Camera cam = camera(track, kViews[1]);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sun.setBakeCloudShadows(false);
                sun.set(lightingFrame(track, cam, kHours[1], true), cam.eye);
                float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                SunLight::skyColor(kHours[1], sky);
                std::vector<unsigned char> exact;
                ok = captureFrame(renderer, sky, {&sun, &terrain, &ride, &terrain.seeThrough()},
                                  kWidth, kHeight, exact, error);
                sun.setBakeCloudShadows(true);
                int most = 0;
                if (ok)
                {
                    run.cloudDiffer = differing(shots[1], exact, 2, most);
                    run.cloudTouched = differing(shots[1], exact, 0, most);
                }
            }

            // Phase 3a: the 9:00 shot at Shadows Low and Ultra, the maps
            // made again at their sizes, then High again
            for (int level = 0; level < kLevels && ok; ++level)
            {
                const RenderPlan::Shadows sizes = RenderPlan::shadows(kLevelOf[level]);
                const int made = sun.mapsMade();
                sun.setShadowSizes(sizes.fineSize, sizes.farSize);
                run.levelRemade[level] = sun.mapsMade() - made;
                run.levelSizes[level][0] = sun.fineSize();
                run.levelSizes[level][1] = sun.farSize();
                const Camera cam = camera(track, kViews[kLevelShot]);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sun.set(lightingFrame(track, cam, kHours[kLevelShot], true), cam.eye);
                float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                SunLight::skyColor(kHours[kLevelShot], sky);
                ok = captureFrame(renderer, sky, {&sun, &terrain, &ride, &terrain.seeThrough()},
                                  kWidth, kHeight, levels[level], error);
            }
            if (ok)
            {
                const int made = sun.mapsMade();
                sun.setShadowSizes(2048, 4096);
                sun.setShadowSizes(2048, 4096); // (the same again: nothing made)
                run.levelRemade[kLevels] = sun.mapsMade() - made;
            }

            // Step 10m: the far train stamped on the coarse map. The 9:00
            // shot's camera, but the shadows' focus moved away until the
            // train is past the fine map: its shadow comes from the coarse
            // map. The same pictures, the train at two places, drawn into
            // the coarse map (the map drawn again as it moves) and stamped
            // on a copy of it kept without the train (not drawn again): the
            // pictures must be the same, so the old shadow was wiped off.
            const Camera cam = camera(track, kViews[1]);
            const float startU = track.trainU;
            const float us[2] = {startU, startU + 0.15f};
            float shift[3] = {0.0f, 0.0f, 0.0f};
            const float offsets[4][2] = {
                {250.0f, 0.0f}, {0.0f, 250.0f}, {180.0f, 180.0f}, {180.0f, -180.0f}};
            for (int i = 0; i < 4 && ok && !run.stampFar; ++i)
            {
                LightingFrame f = lightingFrame(track, cam, kHours[1], true, false);
                f.focus[0] += offsets[i][0];
                f.focus[2] += offsets[i][1];
                FarShadowState scratch;
                SunLight::Plan p;
                SunLight::plan(f, 2048, 4096, scratch, p, true);
                run.stampFar = p.farTrain;
                shift[0] = offsets[i][0];
                shift[2] = offsets[i][1];
            }
            std::vector<unsigned char> pictures[2][2], noTrain;
            auto draw = [&](float u, bool withTrain, std::vector<unsigned char> &into) {
                track.trainU = u;
                std::vector<TrainModel::Part> moved;
                TrainModel::parts(track, kSpline, kSeconds, moved);
                ride.setTrain(moved);
                LightingFrame f = lightingFrame(track, cam, kHours[1], true, false);
                f.hasTrain = f.hasTrain && withTrain;
                for (int k = 0; k < 3; ++k)
                    f.focus[k] += shift[k];
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sun.set(f, cam.eye);
                float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                SunLight::skyColor(kHours[1], sky);
                return captureFrame(renderer, sky, {&sun, &terrain, &ride}, kWidth, kHeight, into,
                                    error);
            };
            for (int stamped = 0; stamped < 2 && ok && run.stampFar; ++stamped)
            {
                sun.setStampFarTrain(stamped == 1);
                if (stamped)
                    run.stamping = sun.stamping();
                ok = draw(us[0], true, pictures[stamped][0]);
                const int maps = sun.farMapsDrawn(), stamps = sun.stampsDrawn();
                ok = ok && draw(us[1], true, pictures[stamped][1]);
                (stamped ? run.stampRedraws : run.plainRedraws) = sun.farMapsDrawn() - maps;
                if (stamped)
                    run.stampsMoved = sun.stampsDrawn() - stamps;
            }
            if (ok && run.stampFar)
            {
                int most = 0;
                for (int i = 0; i < 2; ++i)
                    run.stampDiffer[i] = differing(pictures[0][i], pictures[1][i], 2, most);
                ok = draw(us[1], false, noTrain);
                run.stampShadow = darker(pictures[1][1], noTrain);
            }
            sun.setStampFarTrain(false);
            // Exercise the stream with the real shadow and colour pipelines.
            // Tag the blocks as region 7 panes to test the last array element,
            // including its isolation from region 1 and the default image.
            std::vector<unsigned char> reference, streamed, bright, dark;
            ok = ok && draw(us[0], true, reference);
            size_t vertices = 0;
            for (const auto &chunk : chunks)
                vertices += chunk.solid.memory.size() + chunk.plant.memory.size() +
                            chunk.water.memory.size() + chunk.glass.memory.size();
            ok = ok && terrain.beginStream(vertices, static_cast<int>(chunks.size()), 60000, error);
            std::vector<int> shown;
            for (size_t i = 0; i < chunks.size() && ok; ++i)
            {
                auto chunk = chunks[i];
                for (auto &v : chunk.solid.memory)
                    v.normal[3] = -7;
                const int id = static_cast<int>(i);
                ok = terrain.putPiece(id, chunk) ||
                     (terrain.copyNow(error) && terrain.putPiece(id, chunk));
                if (terrain.holdsPiece(id))
                    shown.push_back(id);
            }
            terrain.showPieces(shown);
            ok = ok && terrain.copyNow(error) && draw(us[0], true, streamed);
            const auto version = terrain.streamVersion();
            terrain.setRegionGlow({0, 1, 1, 1, 1, 1, 1}, 1.0f);
            ok = ok && draw(us[0], true, bright);
            terrain.setRegionGlow({1, 1, 1, 1, 1, 1, 0}, 1.0f);
            ok = ok && draw(us[0], true, dark);
            if (ok)
            {
                int most = 0;
                expect(differing(reference, streamed, 2, most) < kWidth * kHeight / 1000,
                       "stream and static terrain match with default glow");
                expect(differing(streamed, bright, 8, most) > kWidth * kHeight / 100,
                       "the last region lights independently of the first");
                expect(differing(streamed, dark, 2, most) == 0 &&
                           terrain.streamVersion() == version,
                       "region off restores the picture without changing geometry");
                expect(terrain.streamVerticesUsed() == vertices && terrain.residents() == shown,
                       "all stream spans accounted for");
                if (!shown.empty())
                {
                    terrain.dropPiece(shown.front());
                    expect(!terrain.holdsPiece(shown.front()) &&
                               terrain.residents().size() + 1 == shown.size(),
                           "one piece leaves the resident list");
                }
            }
            track.trainU = startU;
            ride.setTrain(parts);
        }
        ride.stop();
        terrain.stop();
        sun.stop();
        renderer.stop();
        run.info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}

// SunLight's plan, with no card: where the maps look and when the coarse
// one is drawn again.
void checkPlan(const CTrack &track)
{
    const Camera cam = camera(track, 0);
    LightingFrame frame = lightingFrame(track, cam, kHours[0], true);
    FarShadowState farState;
    SunLight::Plan plan;
    SunLight::plan(frame, 2048, 4096, farState, plan);
    // the focus lands in the middle of the fine map, between its near and far ends
    const float *m = plan.fine.matrix;
    const float *f = frame.focus;
    float c[3];
    for (int r = 0; r < 3; ++r)
        c[r] = m[r] * f[0] + m[4 + r] * f[1] + m[8 + r] * f[2] + m[12 + r];
    std::printf("plan at %.0f:00: the focus at (%.3f, %.3f, depth %.3f) of the fine map\n",
                kHours[0], c[0], c[1], c[2]);
    expect(std::fabs(c[0] - 0.5f) < 0.01f && std::fabs(c[1] - 0.5f) < 0.01f && c[2] > 0.0f &&
               c[2] < 1.0f,
           "the fine map is centred on the focus");
    expect(plan.farUsed && plan.farNeedsUpdate, "the coarse map is used and drawn the first time");
    farState.valid = true; // as if drawn
    SunLight::plan(frame, 2048, 4096, farState, plan);
    expect(plan.farUsed && !plan.farNeedsUpdate, "... and kept while nothing changes");
    frame.timeOfDay += 0.25f;
    SunLight::plan(frame, 2048, 4096, farState, plan);
    expect(plan.farNeedsUpdate, "... and drawn again when the sun turns");
    farState.valid = true;
    frame.staticSceneKey += 1;
    SunLight::plan(frame, 2048, 4096, farState, plan);
    expect(plan.farNeedsUpdate, "... or the scenery changes");

    // A train far off, its shadow past the fine map: in the coarse map,
    // which is drawn again as it moves; not so while AdvancedLighting
    // stamps it apart (trainApart, ADR 0030), when only farTrain says so.
    frame.hasTrain = true;
    frame.trainRadius = 8.0f;
    frame.trainKey = 1;
    const float offsets[4][2] = {
        {250.0f, 0.0f}, {0.0f, 250.0f}, {180.0f, 180.0f}, {180.0f, -180.0f}};
    bool farOff = false;
    for (int i = 0; i < 4 && !farOff; ++i)
    {
        frame.trainCenter[0] = frame.focus[0] + offsets[i][0];
        frame.trainCenter[1] = frame.focus[1];
        frame.trainCenter[2] = frame.focus[2] + offsets[i][1];
        farState.valid = true;
        SunLight::plan(frame, 2048, 4096, farState, plan, true);
        farOff = plan.farTrain;
    }
    expect(farOff, "a train 250 units off shows in the coarse map");
    farState.valid = true;
    frame.trainKey = 2;
    SunLight::plan(frame, 2048, 4096, farState, plan, true);
    expect(plan.farTrain && !plan.farNeedsUpdate,
           "... stamped apart, its moving does not draw the coarse map again");
    // Step 10m: the stamp's own rules (SunLight::TrainStamp, which both
    // OpenGL and Vulkan follow): due, whole, when the cached map is drawn
    // again; then only when the train moves in the map or leaves it, the
    // old rectangle copied back; its rectangle round the train.
    {
        SunLight::TrainStamp stamp;
        farState.valid = false;
        SunLight::plan(frame, 2048, 4096, farState, plan, true);
        stamp.update(plan, frame, 4096);
        const float *coarse = plan.coarse.matrix;
        const float *at = frame.trainCenter;
        bool inside = true;
        for (int axis = 0; axis < 2; ++axis)
        {
            const float texel = (coarse[axis] * at[0] + coarse[4 + axis] * at[1] +
                                 coarse[8 + axis] * at[2] + coarse[12 + axis]) *
                                4096;
            inside = inside && texel > static_cast<float>(stamp.trainRect[axis]) &&
                     texel < static_cast<float>(stamp.trainRect[2 + axis]);
        }
        bool rules = plan.farNeedsUpdate && stamp.needed && stamp.whole && inside;
        farState.valid = true;
        stamp.drawn(plan.farTrain);
        SunLight::plan(frame, 2048, 4096, farState, plan, true);
        stamp.update(plan, frame, 4096);
        rules = rules && !stamp.needed; // nothing moved
        frame.trainKey = 7;
        SunLight::plan(frame, 2048, 4096, farState, plan, true);
        stamp.update(plan, frame, 4096);
        rules = rules && stamp.needed && !stamp.whole && stamp.hasTrain;
        stamp.drawn(plan.farTrain);
        const float away[3] = {at[0], at[1], at[2]};
        for (int k = 0; k < 3; ++k)
            frame.trainCenter[k] = frame.focus[k]; // back near: in the fine map only
        SunLight::plan(frame, 2048, 4096, farState, plan, true);
        stamp.update(plan, frame, 4096);
        rules = rules && !plan.farTrain && stamp.needed && !stamp.whole;
        stamp.drawn(plan.farTrain);
        SunLight::plan(frame, 2048, 4096, farState, plan, true);
        stamp.update(plan, frame, 4096);
        rules = rules && !stamp.needed && !stamp.hasTrain;
        for (int k = 0; k < 3; ++k)
            frame.trainCenter[k] = away[k];
        expect(rules, "the train's stamp is due when the coarse map is drawn again (all of it), "
                      "when the train moves in it or leaves it, and only then");
    }
    SunLight::plan(frame, 2048, 4096, farState, plan, false);
    farState.valid = true;
    frame.trainKey = 3;
    SunLight::plan(frame, 2048, 4096, farState, plan, false);
    expect(plan.farNeedsUpdate, "... drawn into it, it does");

    // The fog: none under water (PostEffects draws it there), and asked
    // again for the frame AdvancedLighting::begin() is given, which may be
    // from above the water when prepare()'s was from below.
    frame.cameraUnderwater = true;
    SunLight::plan(frame, 2048, 4096, farState, plan);
    const bool under = plan.fogDensity == 0.0f && SunLight::fogDensity(frame) == 0.0f;
    frame.cameraUnderwater = false;
    expect(under && SunLight::fogDensity(frame) > 0.0f,
           "no fog under water, fog again for a frame from above it");
}

void checkEra()
{
    auto scene = std::make_unique<VulkanScene>();
    SeaPlan::Wake wake;
    wake.on = true;
    EraLayer era;
    const auto &look = scene->eraLook();
    expect(!look.grade.on && look.wake(wake).on, "legacy wake by default");
    scene->setEraLook(era.look(), 0, 0, 0, 0, true);
    expect(!look.wake(wake).on && look.grade.on && look.grade.warmth == 1 &&
               look.lighting.windowEmission == 1,
           "Past replaces the wake mask with warm light");
    era.begin(RegionEra::Reclaimed);
    scene->setEraLook(era.look(), 1, 1, 1, 1, true);
    expect(look.grade.mist > 0.25f && look.grade.aurora == 1 && look.grade.warmth == 0 &&
               look.lighting.windowEmission == 0 && look.mechanismSpeed[Realm::GLIMMER] == 0,
           "rain and fog over dark towns with stopped mills");
    EraLayer::Look partial = era.look();
    partial.shade = 1;
    for (int i = 0; i < Realm::REGIONS; ++i)
        partial.windowGlow[i] = static_cast<float>(i) / 8;
    scene->setEraLook(partial, 0, 0, 0, 0, true);
    expect(look.grade.shade == 1 && look.lighting.windowEmission == 0.75f &&
               std::equal(look.lighting.regionGlow.begin(), look.lighting.regionGlow.end(),
                          partial.windowGlow),
           "the tunnel can close over seven independent window gains");
    scene->setEraLook(partial, 0, 0, 0, 0, false);
    expect(look.wake(wake).on && !look.grade.on && look.lighting.windowEmission == 0,
           "leaving Expedition restores normal lighting");
}

void checkBridges()
{
    using namespace RealmRails;
    using Realm::Land3D;
    Realm::Land3D land;
    std::atomic<bool> cancel{false};
    expect(land.prepare(cancel) && land.mills().size() == 4,
           "four Glimmer mill hubs found in the site blocks");
    if (!land.mills().empty())
    {
        const auto hub = land.mills().front();
        auto chunk = land.mesh(Land3D::chunkOf(Land::centerOf(hub.x)),
                               Land3D::chunkOf(Land::centerOf(hub.z)));
        land.tagSails(chunk);
        expect(std::any_of(chunk.solid.memory.begin(), chunk.solid.memory.end(),
                           [](const auto &v) { return v.normal[3] == 8; }),
               "the first rotor is tagged on the near mesh");
    }
    Archipelago isles;
    auto remote = isles.land().chunk(-39, -39);
    int mixed = 0, affected = 0;
    for (int x = -40; x < 40; ++x)
        for (int z = -40; z < 40; ++z)
        {
            const auto mask = Land3D::bridgeMask(x, z);
            if (Land3D::bridgeMask(x, z, true))
                ++affected;
            if (mask & (mask - 1))
                ++mixed;
        }
    std::printf("Railway and light halo: %d of %d near chunks\n", affected,
                Realm::kChunksAcross * Realm::kChunksAcross);
    expect(affected > 0 && affected < Realm::kChunksAcross * Realm::kChunksAcross / 10,
           "even all gaps together affect less than a tenth of the map");
    expect(!mixed, "each far cache source chunk has at most one repair bit");
    for (int i = 0; i < CROSSINGS; ++i)
    {
        // Choose an exposed section, away from both abutments and surviving piers.
        const Gap &gap = crossings()[static_cast<size_t>(i)];
        const Sample *test = nullptr;
        float highest = -1e9f;
        for (const auto &s : samples())
            if (gapAt(s) == i && s.along > gap.begins + 12 && s.along < gap.ends - 12)
            {
                const float above = s.y - Archipelago::bareGround(s.x, s.z);
                if (above > highest)
                {
                    highest = above;
                    test = &s;
                }
            }
        expect(test != nullptr, gap.name);
        if (!test)
            continue;
        const auto &s = *test;
        const int x = Land3D::chunkOf(s.x), z = Land3D::chunkOf(s.z);
        const int bx = Land::blockOf(s.x) - x * Realm::kChunkBlocks;
        const int bz = Land::blockOf(s.z) - z * Realm::kChunkBlocks;
        const int y = Land::blockOf(s.y - Land::kCarveBelow - Land::kBlock * 0.5f);
        const auto whole = isles.land().chunk(x, z);
        const int deck = whole->get(bx, y, bz);
        Archipelago::Mesh old;
        old.number = Land3D::number(x, z);
        const float eye[] = {s.x, s.y, s.z};
        expect(isles.current(old, eye), "the old chunk is current before the break");
        isles.setBridgeBreaks(1u << i);
        const auto broken = isles.land().chunk(x, z);
        std::printf("%s: %.1f above ground, deck %d -> %d\n", gap.name, highest, deck,
                    broken->get(bx, y, bz));
        expect(!isles.current(old, eye) && deck != Land::AIR && broken->get(bx, y, bz) == Land::AIR,
               "old mesh rejected, no solid deck across the gap");
        isles.setBridgeBreaks(1u << i);
        expect(broken == isles.land().held(x, z), "same mask keeps the cached chunk");
        isles.setBridgeBreaks(0);
        expect(isles.land().chunk(x, z)->get(bx, y, bz) == deck, "repair restores the carrier");
    }
    isles.setBridgeBreaks(Archipelago::kWeathered);
    // The submerged bypass stays gone even when every crossing is repaired.
    bool testedTube = false;
    for (const auto &s : samples())
        if (s.carrier == GLASS && s.y < -60 && gapAt(s) >= CROSSINGS &&
            Realm::inland(s.x, s.z) < -50 && std::fmod(s.along, 20.0f) < 2.5f)
        {
            const int x = Land3D::chunkOf(s.x), z = Land3D::chunkOf(s.z);
            const int bx = Land::blockOf(s.x) - x * Realm::kChunkBlocks;
            const int bz = Land::blockOf(s.z) - z * Realm::kChunkBlocks;
            const int j = Land::blockOf(s.y + 10.0f);
            isles.setBridgeBreaks(Archipelago::kOvergrown);
            auto roof = [&] {
                const auto tube = isles.land().chunk(x, z);
                for (int y = j - 1; y <= j + 1; ++y)
                    if (tube->get(bx, y, bz) == Land::WINDOW ||
                        tube->get(bx, y, bz) == Land::IRON_BLOCK)
                        return true;
                return false;
            };
            const bool gone = !roof();
            isles.setBridgeBreaks(0);
            testedTube = gone && roof();
            std::printf("Tube at %.1f, %.1f, %.1f: absent %d, restored %d\n", s.x, s.y, s.z, gone,
                        roof());
            break;
        }
    expect(testedTube, "the glass tube returns only in the Past");
    // the whole map's two ages, on the same bits: one can never be taken for
    // the other, and what is broken already stays so
    isles.setPastEra(true);
    const bool past = isles.pastEra() && isles.bridgeBreaks() == 0;
    isles.setPastEra(false);
    const bool ruined = !isles.pastEra() && isles.bridgeBreaks() == Archipelago::kWeathered;
    isles.setBridgeBreaks(Archipelago::kOvergrown | 2u);
    isles.setPastEra(false);
    expect(past && ruined && isles.bridgeBreaks() == (Archipelago::kOvergrown | 2u),
           "the Past is whole, the ruined age keeps the bridges mended so far");
    isles.setPastEra(true);
    expect(isles.pastEra(), "and back to the Past");
    expect(remote == isles.land().held(-39, -39), "a distant chunk survives all bridge edits");
}

// The weather's easing (SunLight::Weather, TrainView's and the Vulkan
// preview's): the rain in 2 seconds, the ground wet in 6 and dry in 25, a
// step at most half a second, the first none (no card).
void checkWeather()
{
    SunLight::Weather weather;
    weather.advance(true, 10.0f); // the first: nothing yet
    const bool first = weather.rain == 0.0f && weather.wetness == 0.0f;
    weather.advance(true, 11.0f); // a second, counted as half
    const bool half =
        std::fabs(weather.rain - 0.25f) < 1e-6f && std::fabs(weather.wetness - 0.5f / 6.0f) < 1e-6f;
    for (float t = 11.25f; t <= 18.0f; t += 0.25f)
        weather.advance(true, t);
    const bool soaked = weather.rain == 1.0f && weather.wetness == 1.0f;
    weather.advance(false, 17.0f); // the clock back: no step
    const bool back = weather.rain == 1.0f && weather.wetness == 1.0f;
    weather.advance(false, 17.5f);
    const bool stopping = std::fabs(weather.rain - 0.75f) < 1e-6f &&
                          std::fabs(weather.wetness - (1.0f - 0.5f / 25.0f)) < 1e-6f;
    for (float t = 17.75f; t <= 43.0f; t += 0.25f)
        weather.advance(false, t);
    expect(first && half && soaked && back && stopping && weather.rain == 0.0f &&
               weather.wetness == 0.0f,
           "SunLight::Weather: rain in 2 s, wet in 6, dry in 25, steps of at most 0.5 s");
}

// The sun's light, the night and the horizon round sunset and sunrise
// (SunLight's plan and skyColor(), no card).
void checkSunset(const CTrack &track)
{
    const Camera cam = camera(track, 0);
    FarShadowState farState;
    SunLight::Plan plan;
    // Its light goes with its square, once each way, and the night's own
    // effects wait for the square to set.
    struct Span
    {
        float from, to;
        bool upAtStart;
    };
    const Span spans[] = {{17.8f, 18.4f, true}, {5.6f, 6.2f, false}};
    for (const Span &span : spans)
    {
        int turns = 0;
        bool was = span.upAtStart, lightWithSquare = true, darkWhileUp = false;
        for (float hour = span.from; hour <= span.to + 1e-4f; hour += 0.005f)
        {
            SunLight::plan(lightingFrame(track, cam, hour, true), 2048, 4096, farState, plan);
            const float sunLight = plan.sunColor[0] + plan.sunColor[1] + plan.sunColor[2];
            if (plan.sky.sunUp != was)
                ++turns;
            was = plan.sky.sunUp;
            lightWithSquare =
                lightWithSquare && (plan.sky.sunUp ? sunLight > 0.0f : sunLight == 0.0f);
            darkWhileUp = darkWhileUp || (plan.sky.sunUp && plan.sky.night > 0.0f);
        }
        std::printf("%.1f-%.1f: the sun's square %s once\n", span.from, span.to,
                    span.upAtStart ? "sets" : "rises");
        expect(turns == 1 && was != span.upAtStart, "the sun's square sets or rises once");
        expect(lightWithSquare, "... its light there while it is up, none once it has set");
        expect(!darkWhileUp, "... and no night while it is up");
    }
    SunLight::plan(lightingFrame(track, cam, 18.0f, true), 2048, 4096, farState, plan);
    expect(plan.sky.sunUp, "at 18:00 the square is still on the horizon");
    // The twilight takes from 18:00 to about 19:15 (kTwilightEnd): at 18:45
    // the sky still glows (it was night by 18:30), by 19:30 it is night.
    SunLight::plan(lightingFrame(track, cam, 18.75f, true), 2048, 4096, farState, plan);
    std::printf("at 18:45: dusk %.2f, night %.2f\n", plan.sky.dusk, plan.sky.night);
    expect(plan.sky.dusk > 0.25f && plan.sky.night < 0.9f, "at 18:45 the twilight still glows");
    SunLight::plan(lightingFrame(track, cam, 19.5f, true), 2048, 4096, farState, plan);
    expect(plan.sky.dusk < 0.01f && plan.sky.night > 0.99f, "by 19:30 it is night");
    SunLight::plan(lightingFrame(track, cam, 23.0f, true), 2048, 4096, farState, plan);
    expect(!plan.sky.sunUp && plan.sky.night > 0.99f &&
               plan.sky.lightColor[2] > plan.sky.lightColor[0],
           "at 23:00 it is night, lit by the moon's cool light");

    // The horizon: blue with the sun still a sixth of the way up (it was a
    // milky lavender, the noon blue and the sunset orange half and half),
    // orange with the sun on it.
    float rgb[3];
    SunLight::skyColor(16.8f, rgb);
    std::printf("horizon at 16:48: (%.3f, %.3f, %.3f)\n", rgb[0], rgb[1], rgb[2]);
    expect(rgb[2] > rgb[0] * 1.3f, "the horizon is blue at 16:48");
    SunLight::skyColor(7.2f, rgb);
    expect(rgb[2] > rgb[0] * 1.3f, "... and at 07:12");
    SunLight::skyColor(18.0f, rgb);
    std::printf("horizon at 18:00: (%.3f, %.3f, %.3f)\n", rgb[0], rgb[1], rgb[2]);
    expect(rgb[0] > rgb[2], "... and orange at 18:00");
}

// The Sun block (sunData.glsl, read from the repository root) has room for
// every material. (sun.frag itself is made from OpenGL's GLSL: SeaParityCheck
// checks it is.)
void checkMaterialCount()
{
    std::ifstream file("src/Render/shaders/sunData.glsl", std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    const std::string data = text.str();
    const std::string count = std::to_string(static_cast<int>(Materials::Count));
    expect(data.find("vec4 materialA[" + count + "];") != std::string::npos &&
               data.find("vec4 materialB[" + count + "];") != std::string::npos,
           "sunData.glsl's Sun block holds every material (Materials::Count)");
}

// blocksSun.vert carries LandWaterMotion.h's GLSL as it is (step 9c: the
// island's water drawn with it in the sea's mirrored picture).
void checkLandWaterMotion()
{
    std::ifstream file("src/Render/shaders/blocksSun.vert", std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    std::string vert = text.str(), motion = kLandWaterMotionGlsl;
    vert.erase(std::remove(vert.begin(), vert.end(), '\r'), vert.end());
    motion.erase(0, motion.find_first_not_of('\n'));
    expect(!vert.empty() && vert.find(motion) != std::string::npos,
           "blocksSun.vert has LandWaterMotion.h's GLSL as it is (copy it again if that changed)");
}

// TrainModel::pose (step 10a): where the train is, the way it goes and its
// up, for the headlight; nothing without a train.
void checkPose(const CTrack &track)
{
    float position[3], forward[3], up[3];
    expect(TrainModel::pose(track, kSpline, position, forward, up), "the train has a pose");
    const Pnt3f at = track.evaluatePosition(track.trainU, kSpline);
    const float along = forward[0] * forward[0] + forward[1] * forward[1] + forward[2] * forward[2];
    const float upward = up[0] * up[0] + up[1] * up[1] + up[2] * up[2];
    const float across = forward[0] * up[0] + forward[1] * up[1] + forward[2] * up[2];
    expect(position[0] == at.x && position[1] == at.y && position[2] == at.z,
           "the pose is where the train is on the track");
    expect(std::fabs(along - 1.0f) < 1e-4f && std::fabs(upward - 1.0f) < 1e-4f &&
               std::fabs(across) < 1e-4f && up[1] > 0.5f,
           "its forward and up are unit length, at right angles, up upwards");
    CTrack few = track;
    few.points.resize(3);
    expect(!TrainModel::pose(few, kSpline, position, forward, up), "no pose without a train");
    // and TrackSampling's path for the trestles: none without a track
    expect(pathEveryUnit(few, kSpline).empty() && pathEveryUnit(track, kSpline).size() > 30,
           "the trestles' path follows a track of four points or more, none with fewer");
}
} // namespace

int main(int argc, char **argv)
{
    const CheckOptions options(argc, argv);

    const CTrack track = loopTrack();
    checkPlan(track);
    checkPose(track);
    checkSunset(track);
    checkWeather();
    checkEra();
    checkBridges();
    checkLandWaterMotion();
    checkMaterialCount();

    std::string error;
    if (!startVulkan(error))
        return options.skip(error);

    std::vector<LandWorld::PackedChunk> chunks;
    {
        LandWorld world;
        while (!world.takePacked(true, 1.0f, chunks))
        {
        }
    }
    // step 10e: a pond and a glass tank (the flat island has neither)
    chunks.push_back(pond());
    chunks.push_back(tank());

    std::vector<unsigned char> opengl[kShots], vk[kShots], noShadow, noLamp, noMaterials,
        noSeeThrough, glLevels[kLevels], vkLevels[kLevels];
    int glLevelSizes[kLevels][2] = {};
    std::string glRenderer;
    const bool glDrew =
        drawOpenGL(track, chunks, opengl, glLevels, glLevelSizes, glRenderer, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRun run;
    error.clear();
    const bool vkDrew = drawVulkan(track, chunks, vk, vkLevels, noShadow, noLamp, noMaterials,
                                   noSeeThrough, run, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the island and the ride with Lighting on");
    expect(vkDrew, "Vulkan drew them lit by the sun");
    std::printf("Vulkan on %s, %s, validation %s; shadow maps %s; %d, %d, %d and %d maps drawn "
                "in the shots' last frames, %d draws into them, the coarse one drawn %d times\n",
                run.info.gpu.c_str(), run.info.format.c_str(),
                run.info.validation ? "on" : "not installed",
                run.filtered ? "filtered" : "not filtered", run.passes[0], run.passes[1],
                run.passes[2], run.passes[3], run.shadowDraws, run.farMaps);
    options.checkValidation(run.info);
    if (vkDrew)
    {
        expect(run.passes[0] >= 1 && run.passes[1] >= 1 && run.passes[2] >= 1 &&
                   run.passes[3] >= 1 && run.shadowDraws > 0,
               "the fine map is drawn every frame");
        expect(run.farMaps == kShots, "the coarse map is drawn once for each hour, then kept");
    }

    const int total = kWidth * kHeight;
    // As SeaParityCheck and SceneryParityCheck: 1% on one card (or both in
    // software), 2% when the two APIs picked cards of different makers (a
    // laptop with two), whose texture filtering and cut-out edges differ
    // everywhere: the materials' display came to 1.06% with radeonsi's
    // OpenGL against NVIDIA's Vulkan (the grass along the horizon, the
    // magma's faces), 2 pixels with both on NVIDIA.
    const bool twoCards = vkDrew && glDrew && cardMaker(glRenderer) != cardMaker(run.info.gpu);
    const int percent = twoCards ? 2 : 1;
    if (twoCards)
        std::printf("OpenGL drew on %s, Vulkan on %s: two cards, up to %d%% may differ\n",
                    glRenderer.c_str(), run.info.gpu.c_str(), percent);
    for (int shot = 0; shot < kShots; ++shot)
    {
        const std::string n = std::to_string(shot);
        if (!options.save.empty() && !opengl[shot].empty())
            savePpm(options.save + "-opengl-" + n + ".ppm", opengl[shot], kWidth, kHeight);
        if (!options.save.empty() && !vk[shot].empty())
            savePpm(options.save + "-vulkan-" + n + ".ppm", vk[shot], kWidth, kHeight);
        if (!glDrew || !vkDrew)
            continue;
        int most = 0;
        const int different = differing(opengl[shot], vk[shot], 2, most);
        std::printf("%.0f:00: OpenGL vs Vulkan: %d of %d pixels differ by more than 2 (the most "
                    "%d)\n",
                    kHours[shot], different, total, most);
        char what[96];
        std::snprintf(what, sizeof(what), "%.0f:00: OpenGL and Vulkan drew the same sunlight",
                      kHours[shot]);
        expect(different * 100 <= total * percent, what);
    }
    // phase 3a: Shadows Low and Ultra, the same in both, and not High's picture
    for (int level = 0; level < kLevels; ++level)
    {
        const char *name = GraphicsSettings::shadowName(kLevelOf[level]);
        if (!options.save.empty() && !glLevels[level].empty())
            savePpm(options.save + "-opengl-" + name + ".ppm", glLevels[level], kWidth, kHeight);
        if (!options.save.empty() && !vkLevels[level].empty())
            savePpm(options.save + "-vulkan-" + name + ".ppm", vkLevels[level], kWidth, kHeight);
        const RenderPlan::Shadows sizes = RenderPlan::shadows(kLevelOf[level]);
        char what[128];
        if (glDrew)
        {
            std::snprintf(what, sizeof(what), "Shadows %s: OpenGL made the maps %dx%d and %dx%d",
                          name, glLevelSizes[level][0], glLevelSizes[level][0],
                          glLevelSizes[level][1], glLevelSizes[level][1]);
            expect(glLevelSizes[level][0] == sizes.fineSize &&
                       glLevelSizes[level][1] == sizes.farSize,
                   what);
        }
        if (vkDrew)
        {
            std::snprintf(what, sizeof(what),
                          "Shadows %s: Vulkan made the maps %dx%d and %dx%d (once)", name,
                          run.levelSizes[level][0], run.levelSizes[level][0],
                          run.levelSizes[level][1], run.levelSizes[level][1]);
            expect(run.levelSizes[level][0] == sizes.fineSize &&
                       run.levelSizes[level][1] == sizes.farSize && run.levelRemade[level] == 1,
                   what);
        }
        if (!glDrew || !vkDrew)
            continue;
        int most = 0;
        const int different = differing(glLevels[level], vkLevels[level], 2, most);
        const int fromHigh = differing(vk[kLevelShot], vkLevels[level], 2, most);
        std::printf("Shadows %s at %.0f:00: OpenGL vs Vulkan %d pixels differ by more than 2; "
                    "%d differ from High's\n",
                    name, kHours[kLevelShot], different, fromHigh);
        std::snprintf(what, sizeof(what), "Shadows %s: OpenGL and Vulkan drew the same shadows",
                      name);
        expect(different * 100 <= total * percent, what);
        std::snprintf(what, sizeof(what), "Shadows %s: not High's picture (the maps' sizes show)",
                      name);
        expect(fromHigh > 0, what);
    }
    if (vkDrew)
        expect(run.levelRemade[kLevels] == 1, "back to High: made again once, not for the same");
    if (!options.save.empty() && !noShadow.empty())
        savePpm(options.save + "-noshadow.ppm", noShadow, kWidth, kHeight);
    if (!options.save.empty() && !noLamp.empty())
        savePpm(options.save + "-nolamp.ppm", noLamp, kWidth, kHeight);
    if (!options.save.empty() && !noMaterials.empty())
        savePpm(options.save + "-nomaterials.ppm", noMaterials, kWidth, kHeight);
    if (!options.save.empty() && !noSeeThrough.empty())
        savePpm(options.save + "-noseethrough.ppm", noSeeThrough, kWidth, kHeight);
    if (vkDrew)
    {
        int most = 0;
        const int changed = differing(vk[0], noMaterials, 2, most);
        std::printf("the display with the materials: %d pixels changed\n", changed);
        expect(changed * 50 >= total, "the materials show (a fiftieth of the picture or more)");
        const int shaded = darker(vk[1], noShadow);
        std::printf("%.0f:00 with shadows: %d pixels darker than without\n", kHours[1], shaded);
        expect(shaded * 50 >= total, "the shadows show (a fiftieth of the picture or more)");
        const int lit = darker(noLamp, vk[kLampShot]);
        std::printf("%.0f:00 with the headlight: %d pixels brighter than without\n",
                    kHours[kLampShot], lit);
        expect(lit * 50 >= total, "the headlight shows (a fiftieth of the picture or more)");
        // step 10e: the water and the glass, drawn last into the window
        const int seen = differing(vk[3], noSeeThrough, 2, most);
        std::printf("%.0f:00, the pond and the tank: %d draws; %d pixels changed by them\n",
                    kHours[3], run.seeThroughDraws[3], seen);
        expect(run.seeThroughDraws[3] > 0 && seen * 100 >= total,
               "the water and the glass show (a hundredth of the picture or more)");
        // step 10l (ADR 0028, 0029): the solid textures' blocks drawn with
        // no discard and their backs culled, the leaves still cut out
        std::printf("%.0f:00: %d of %d block draws with no cut-out\n", kHours[0], run.solidDraws,
                    run.blockDraws);
        expect(run.solidDraws > 0 && run.solidDraws < run.blockDraws,
               "the solid textures drew with no cut-out, the others with it");
        // step 10m: the far train stamped on the coarse map (ADR 0030)
        std::printf("the far train: drawn into the coarse map vs stamped on it: %d and %d pixels "
                    "differ; moving it drew the map %d time(s) drawn in, %d stamped (%d "
                    "stamp(s)); its stamped shadow darkens %d pixels\n",
                    run.stampDiffer[0], run.stampDiffer[1], run.plainRedraws, run.stampRedraws,
                    run.stampsMoved, run.stampShadow);
        expect(run.stampFar, "the train was found in the coarse map, the focus moved away");
        // (no second map: no memory for it, or the card cannot copy the
        // depth format; the train is then drawn into the coarse map)
        expect(run.stamping, "the card keeps the coarse map without the train (stamping on)");
        expect(run.stampDiffer[0] == 0 && run.stampDiffer[1] == 0,
               "stamped or drawn in, the same pictures (the old shadow wiped off)");
        expect(run.plainRedraws > 0 && run.stampRedraws == 0 && run.stampsMoved > 0,
               "stamped, the train's moving draws only the stamp, not the coarse map");
        expect(run.stampShadow * 1000 >= total,
               "the stamped train's shadow shows (a thousandth of the picture or more)");
        // step 10n: the clouds' shadow from its map (ADR 0030)
        std::printf("the clouds' shadow map: drawn %d time(s); %.0f:00 with it vs per pixel: %d "
                    "pixels differ by more than 2, %d at all\n",
                    run.cloudMaps, kHours[1], run.cloudDiffer, run.cloudTouched);
        expect(run.cloudMaps > 0, "the clouds' shadow map was drawn");
        expect(run.cloudDiffer >= 0 && run.cloudDiffer * 1000 <= total,
               "from the map, nearly the clouds per pixel (a thousandth of the picture or less)");
        expect(run.cloudTouched > 0, "... but not exactly: the map was read");
    }

    std::printf("%s\n", failures == 0 ? "SunParityCheck passed" : "SunParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
