// Step 10 of the move to Vulkan (docs/adr/0022): the big island (the scenery) with the demo
// ride on it, lit by the sun, must look the same drawn by OpenGL and by Vulkan. It is where
// what step 10 brings to Vulkan shows: the trestles under the track and the train's headlight
// (step 10a). The island, the trestles, the track and the train are drawn from over the
// jungle at two hours (the morning, and the night, when the lamps and the headlight show), by
//   1. OpenGL, as TrainView draws them with Lighting on and Water off (LandWorld::prepare and
//      draw, drawSupports, the rails and the train, AdvancedLighting with its two shadow
//      maps), and
//   2. Vulkan (VulkanSun's maps; one VulkanTerrain for the island, from LandWorld::takePacked,
//      and another for the trestles, from LandWorld::supportsPacked; VulkanRide; all lit by
//      sun.frag and read back with VulkanRenderer::captureNext),
// and the two are compared pixel by pixel. Vulkan draws the morning once more without the
// trestles, which must change a good part of the picture: they are really there. Step 10h:
// both draw the morning again with every car seeing a tenth of the sky, as in a tunnel
// (TrainModel::setSkyLight): the train darker, in both alike.
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips the drawing unless
// --require (tests/linux passes it); --require-validation also fails it without the layer.
// --save <prefix> writes <prefix>-opengl-<n>.ppm, -vulkan-<n>.ppm and -notrestles.ppm.
#include "AdvancedLighting.h"
#include "BlockMesh.h"
#include "CardMaker.h"
#include "LandWorld.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "PictureCheck.h"
#include "SunLight.h"
#include "TourShow.h"
#include "Track.H"
#include "TestPack.h"
#include "TrackRenderer.H"
#include "TrackSampling.h"
#include "TrainModel.h"
#include "VulkanRide.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#include <cmath>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const int kShots = 5;
const float kHours[kShots] = {9.0f, 22.0f, 9.0f, 9.0f, 9.0f};
const int kViews[kShots] = {0, 0, 1, 0, 0}; // which camera below
// Step 10h: the morning again with every car seeing little of the sky, as in a tunnel
// (TrainModel::setSkyLight): the train darker, the same in both.
const int kTunnelShot = 3;
const float kTunnelSky = 0.1f;
// Step 10i: the morning again with a texture pack (TestPack.h), given to
// both while they draw (LandWorld::setTexturePack and the track's pictures;
// VulkanTerrain::setPictures and VulkanRide::setPictures): the last shot.
const int kPackShot = 4;
const float kSeconds = 3.0f; // the plants' sway and the riders' animation
// From the beach east of the jungle, over the trees: the track up on its
// tallest trestles there, the train coming down it from the mountain.
const float kTrainU = 44.0f;
// Step 10b: the second camera looks over the meadow north of the middle,
// at the windmill, the animals grazing there and a balloon beyond.
const float kEyes[2][3] = {{245.0f, 72.0f, 70.0f}, {-92.0f, 46.0f, -112.0f}};
const float kLookAts[2][3] = {{195.0f, 45.0f, 15.0f}, {-118.0f, 10.0f, -140.0f}};
// Every car under the open sky, or seeing kTunnelSky of it (step 10h).
void skyLight(bool tunnel)
{
    float sky[TrainModel::PlacementCache::kVehicleCount];
    for (float &car : sky)
        car = tunnel ? kTunnelSky : 1.0f;
    TrainModel::setSkyLight(sky);
}

// The cutout pass draws both sides. A mirrored copy in the same plane
// competes for depth when the plant moves or the camera is jittered.
void checkFootPlants(const BlockMesh::Mesh &plants)
{
    int count = 0;
    bool crossed = true, skyLit = true;
    for (const auto &range : plants.ranges)
    {
        if (range.texture == LandTextures::VINES)
            continue;
        crossed = crossed && range.count % 8 == 0;
        for (int j = 0; j + 8 <= range.count; j += 8)
        {
            const auto *p = plants.memory.data() + range.first + j;
            // Both planes grow from one stem, with perpendicular bottom edges.
            float dot = 0.0f;
            for (int k : {0, 2})
            {
                dot += (p[1].pos[k] - p[0].pos[k]) * (p[5].pos[k] - p[4].pos[k]);
                crossed = crossed && std::fabs((p[0].pos[k] + p[1].pos[k]) -
                                               (p[4].pos[k] + p[5].pos[k])) < 0.001f;
            }
            crossed = crossed && std::fabs(dot) < 0.001f;
            for (int i = 0; i < 8; ++i)
                skyLit = skyLit && p[i].normal[1] == 127;
            ++count;
        }
    }
    expect(count > 0 && crossed,
           "each trestle foot plant has two crossed planes without reverse copies");
    expect(count > 0 && skyLit,
           "both planes of the trestle flowers and grass face the sky for lighting");
}

// The demo ride, the train where the camera sees it.
CTrack demoRide()
{
    CTrack track;
    const std::vector<float> xyz = OceanWorld::demoTrack();
    track.points.clear();
    for (size_t i = 0; i + 2 < xyz.size(); i += 3)
        track.points.push_back(ControlPoint(Pnt3f(xyz[i], xyz[i + 1], xyz[i + 2])));
    track.trainU = kTrainU;
    return track;
}

struct Camera
{
    float eye[3], look[3];
    float projection[16], view[16], viewProjection[16];
};

Camera camera(int view)
{
    Camera c;
    const float *eye = kEyes[view];
    const float at[3] = {kLookAts[view][0], kLookAts[view][1], kLookAts[view][2]};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    for (int k = 0; k < 3; ++k)
    {
        c.eye[k] = eye[k];
        c.look[k] = at[k] - eye[k];
    }
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, c.projection);
    lookAt(c.eye, at, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

// The special materials as they are by default (step 10c), mirroring the sky.
const Materials::Table kMaterials;

// The sun's frame as TrainView fills it with Water off: the island's
// casters, the train and its headlight, the special materials (step 10c).
LightingFrame lightingFrame(const CTrack &track, const Camera &cam, float hour,
                            bool trestles = true)
{
    LightingFrame frame;
    frame.timeOfDay = hour;
    frame.materials = &kMaterials;
    frame.materialReflections = static_cast<int>(Materials::Reflections::Sky);
    frame.shadows = true;
    frame.headlight = true;
    frame.time = kSeconds;
    LandWorld::shadowBounds(frame.casterMin, frame.casterMax);
    frame.staticSceneKey = trestles ? 3 : 1; // the coarse map drawn again without them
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

// OpenGL: TrainView's Lighting on, Water off, at each hour.
bool drawOpenGL(const CTrack &track, const std::vector<float> &path,
                const std::shared_ptr<const TexturePack::Pack> &pack,
                std::vector<unsigned char> (&shots)[kShots], std::string &renderer,
                std::string &error)
{
    GLFWwindow *window = openGlWindow("SceneryParityCheck OpenGL", kWidth, kHeight, error);
    if (!window)
        return false;
    if (const GLubyte *name = glGetString(GL_RENDERER))
        renderer = reinterpret_cast<const char *>(name);
    bool ok = true;
    GLenum glError = GL_NO_ERROR;
    {
        LandWorld world;
        while (!world.prepare(false, 1.0f))
        {
        }
        TrackRenderer rails;
        AdvancedLighting lighting;
        if (!lighting.init())
        {
            error = "AdvancedLighting could not start (OpenGL 3.0)";
            ok = false;
        }
        for (int shot = 0; shot < kShots && ok; ++shot)
        {
            if (shot == kPackShot)
            {
                // as TrainView::setTexturePack()
                std::vector<unsigned char> wood, iron;
                trackPictures(pack.get(), wood, iron);
                rails.setPictures(wood, iron);
                TrainModel::setTexturePack(pack);
                world.setTexturePack(pack);
            }
            skyLight(shot == kTunnelShot);
            const Camera cam = camera(kViews[shot]);
            const LightingFrame frame = lightingFrame(track, cam, kHours[shot]);
            lighting.prepare(frame);
            for (int cascade = 0; cascade < lighting.shadowCascades(); ++cascade)
            {
                if (!lighting.cascadeNeedsUpdate(cascade))
                    continue;
                lighting.beginShadowPass(cascade);
                world.draw(false, true, kSeconds);
                world.drawSupports(path, true);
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
            world.draw(false, false, kSeconds);
            world.drawSupports(path, false);
            glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f); // LandWorld's setGlow(0)
            rails.draw(track, kSpline, false);
            TrainModel::draw(track, kSpline, false, kSeconds);
            lighting.end();
            shots[shot] = readBack(kWidth, kHeight);
        }
        skyLight(false);
        if (ok)
        {
            // LandWorld::waterInView: the post effects copy the picture for
            // the water on land only when some is in view. Looking down on
            // the island its streams and falls are; looking up at the sky
            // from above it none is.
            float projection[16], view[16];
            perspective(60.0f, 1.6f, 0.5f, 2000.0f, projection);
            const float north[3] = {0.0f, 0.0f, -1.0f};
            const float above[3] = {0.0f, 400.0f, 0.0f}, ground[3] = {0.0f, 0.0f, 0.0f};
            const float sky[3] = {0.0f, 800.0f, 0.0f};
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(projection);
            glMatrixMode(GL_MODELVIEW);
            lookAt(above, ground, north, view);
            glLoadMatrixf(view);
            const bool seenFromAbove = world.waterInView(false);
            lookAt(above, sky, north, view);
            glLoadMatrixf(view);
            const bool seenLookingUp = world.waterInView(false);
            expect(seenFromAbove && !seenLookingUp,
                   "the water on land is in view looking down on the island, not looking up");
        }
        TrainModel::setTexturePack(nullptr);
        glError = glGetError();
        rails.releaseResources();
        world.releaseResources();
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
    int trestleDraws = 0;    // the trestles' draws in the first shot
    int movingDraws = 0;     // the moving things' in the meadow's
    bool repictured = false; // the pack's pictures went onto the card
};

// Vulkan: the island, what moves on it, the trestles and the ride lit by
// sun.frag, each shot read back, then the morning once more without the
// trestles and the meadow without what moves.
bool drawVulkan(const CTrack &track, const std::vector<LandWorld::PackedChunk> &chunks,
                const LandWorld::PackedChunk &trestles, const LandWorld::PackedChunk &moving,
                std::vector<VulkanTerrain::Picture> movingPictures,
                const std::shared_ptr<const TexturePack::Pack> &pack,
                std::vector<unsigned char> (&shots)[kShots], std::vector<unsigned char> &noTrestles,
                std::vector<unsigned char> &standingStill, VulkanRun &run, std::string &error)
{
    GLFWwindow *window = vulkanWindow("SceneryParityCheck Vulkan", kWidth, kHeight, error);
    if (!window)
        return false;
    bool ok = false;
    {
        // (not on the stack: all of it is over 16 KB)
        const std::unique_ptr<VulkanRenderer> held = std::make_unique<VulkanRenderer>();
        VulkanRenderer &renderer = *held;
        struct Stage
        {
            VulkanSun sun;
            VulkanTerrain terrain, supports, movers;
        };
        const std::unique_ptr<Stage> stage = std::make_unique<Stage>();
        VulkanSun &sun = stage->sun;
        VulkanTerrain &terrain = stage->terrain, &supports = stage->supports;
        VulkanTerrain &movers = stage->movers;
        supports.setRide(true);
        terrain.setCullSolidBacks(true); // as LandWorld::draw() (step 10l)
        VulkanRide ride;
        TrackMesh mesh;
        mesh.update(track, kSpline);
        if (renderer.start(window, error) && sun.start(renderer, error) &&
            terrain.start(renderer, error, &sun) && supports.start(renderer, error, &sun) &&
            movers.start(renderer, error, &sun, std::move(movingPictures)) &&
            ride.start(renderer, error, &sun) && terrain.upload(chunks, error) &&
            supports.upload({trestles}, error) && ride.setTrack(mesh, error))
        {
            ok = true;
            std::vector<TrainModel::Part> parts;
            movers.setMoving(moving); // where they are at kSeconds, as OpenGL draws them
            // the shots before the pack's, the morning without the
            // trestles, the meadow without what moves, then the pack's
            for (int step = 0; step <= kShots + 1 && ok; ++step)
            {
                const bool last = step == kPackShot;
                const bool still = step == kPackShot + 1;
                const int shot = step < kPackShot ? step : (step == kShots + 1 ? kPackShot : -1);
                const int hour = last ? 0 : (still ? 2 : shot);
                if (shot == kPackShot)
                {
                    // as VulkanScene::setTexturePack(): the pictures
                    // again, in place of start()'s
                    TrainModel::setTexturePack(pack);
                    LandWorld packed;
                    packed.setTexturePack(pack);
                    std::vector<VulkanTerrain::Picture> island(LandTextures::TEXTURE_COUNT);
                    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
                    {
                        island[static_cast<size_t>(t)].pixels = packed.pictureOf(t);
                        island[static_cast<size_t>(t)].repeat = LandTextures::repeatsVertically(t);
                    }
                    VulkanRide::TrackPictures rails;
                    trackPictures(pack.get(), rails.wood, rails.iron);
                    ok = terrain.setPictures(island, error) &&
                         supports.setPictures(island, error) && ride.setPictures(rails, error);
                    run.repictured = ok;
                    if (!ok)
                        break;
                }
                // (each part carries its car's sky light: step 10h)
                skyLight(shot == kTunnelShot);
                TrainModel::parts(track, kSpline, kSeconds, parts);
                ride.setTrain(parts);
                const Camera cam = camera(kViews[hour]);
                for (VulkanTerrain *t : {&terrain, &supports, &movers})
                    t->set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sun.setCasters(last ? std::vector<VulkanSun::Caster *>{&terrain, &ride}
                                    : std::vector<VulkanSun::Caster *>{&terrain, &supports, &ride});
                sun.set(lightingFrame(track, cam, kHours[hour], !last), cam.eye);
                float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                SunLight::skyColor(kHours[hour], sky);
                // (in OpenGL's order: the island, what moves on it, the
                // trestles, the ride)
                const std::vector<VulkanRenderer::Overlay *> overlays = {
                    &sun, &terrain, still ? nullptr : &movers, last ? nullptr : &supports, &ride};
                ok = captureFrame(renderer, sky, overlays, kWidth, kHeight,
                                  last ? noTrestles : (still ? standingStill : shots[shot]), error);
                if (shot == 0)
                    run.trestleDraws = supports.drawCalls();
                if (shot == 2)
                    run.movingDraws = movers.drawCalls();
            }
        }
        skyLight(false);
        TrainModel::setTexturePack(nullptr);
        ride.stop();
        movers.stop();
        supports.stop();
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

    const CTrack track = demoRide();
    const std::vector<float> path = pathEveryUnit(track, kSpline);
    std::vector<LandWorld::PackedChunk> chunks;
    // These snapshots outlive the temporary world. Keep them off the test stack.
    const auto snapshots = std::make_unique<std::array<LandWorld::PackedChunk, 2>>();
    auto &[trestles, moving] = *snapshots;
    std::vector<VulkanTerrain::Picture> movingPictures;
    {
        const auto land = std::make_unique<LandWorld>(); // (large for the stack)
        LandWorld &world = *land;
        while (!world.takePacked(false, 1.0f, chunks))
        {
        }
        expect(world.supportsPacked(path, trestles), "the demo ride stands on trestles");
        checkFootPlants(trestles.plant);
        // A low stretch in the mangroves has room for a vine but no posts.
        const std::vector<float> low = {265, 3.75f, -320, 266, 3.75f, -320,
                                        267, 3.75f, -320, 268, 3.75f, -320};
        LandWorld::PackedChunk vines{};
        expect(world.supportsPacked(low, vines) && vines.solid.memory.empty() &&
                   !vines.plant.memory.empty() && vines.lo[0] > 260 && vines.hi[2] < -310 &&
                   vines.lo[1] < vines.hi[1],
               "sleeper vines survive without trestle posts and have their own bounds");
        const auto bends = [](const BlockMesh::PackedVertex &v) { return v.extra[1] > 0.0f; };
        expect(std::any_of(trestles.plant.memory.begin(), trestles.plant.memory.end(), bends) &&
                   std::none_of(trestles.solid.memory.begin(), trestles.solid.memory.end(), bends),
               "wind moves the trestles' flowers and vines separately from the posts");
        // step 10b: what moves, kept after the island is let go of
        std::shared_ptr<const LandWorld::Moving> movers = world.moving();
        expect(movers != nullptr, "the island's moving things are there once it is built");
        world.unload(false);
        if (movers)
        {
            LandWorld::movingPacked(*movers, kSeconds, moving);
            LandWorld::PackedChunk later{};
            LandWorld::movingPacked(*movers, kSeconds + 0.5f, later);
            bool numbered = !moving.solid.ranges.empty();
            for (const BlockMesh::Range &range : moving.solid.ranges)
                numbered = numbered &&
                           range.texture < static_cast<unsigned int>(LandWorld::kMovingTextures) &&
                           range.count % 4 == 0;
            expect(numbered, "the moving things are quads, each range one of their textures");
            const bool asMany = later.solid.memory.size() == moving.solid.memory.size();
            bool moved = false;
            for (size_t i = 0; asMany && i < moving.solid.memory.size() && !moved; ++i)
                moved = std::memcmp(moving.solid.memory[i].pos, later.solid.memory[i].pos,
                                    sizeof(moving.solid.memory[i].pos)) != 0;
            expect(asMany && moved, "half a second on, as many vertices, and they have moved");
            const auto frames = std::make_unique<std::array<LandWorld::PackedChunk, 3>>();
            auto &[blossoms, replay, birds] = *frames;
            LandWorld::movingPacked(*movers, kSeconds, blossoms, 57.2f);
            LandWorld::movingPacked(*movers, kSeconds, birds, 46.2f);
            LandWorld::movingPacked(*movers, kSeconds, replay, 57.2f);
            const auto samePositions = [](const auto &a, const auto &b) {
                if (a.size() != b.size())
                    return false;
                for (size_t i = 0; i < a.size(); ++i)
                    if (std::memcmp(a[i].pos, b[i].pos, sizeof(a[i].pos)) != 0)
                        return false;
                return true;
            };
            // Opening fixtures share the island textures. They must be dark and
            // furled at first, staggered in the village and restored after it.
            const auto garden = [&](float cue, float clockTime) {
                LandWorld::PackedChunk frame{};
                LandWorld::movingPacked(*movers, clockTime, frame, cue);
                return frame.solid;
            };
            const auto dawn = garden(0, kSeconds);
            const auto village = garden(3.5f, kSeconds);
            const auto again = garden(3.5f, kSeconds + 12);
            const auto afterOpening = garden(8, kSeconds);
            int lamps = 0, lit = 0, flowers = 0;
            bool replayed = true, restored = true;
            for (const auto &range : dawn.ranges)
            {
                const auto tex = range.texture;
                const bool lamp = tex == LandTextures::LANTERN_SMALL;
                const bool flower =
                    (tex >= LandTextures::POPPY && tex <= LandTextures::TULIP) ||
                    (tex >= LandTextures::OXEYE && tex <= LandTextures::TULIP_ORANGE);
                if (!lamp && !flower && tex != LandWorld::kMovingSkins + Mobs::BEE_SKIN &&
                    tex != LandWorld::kMovingSkins + Mobs::CHICKEN_SKIN)
                    continue;
                for (int n = 0; n < range.count; ++n)
                {
                    const size_t i = static_cast<size_t>(range.first + n);
                    const auto &v = village.memory.at(i);
                    const auto &full = afterOpening.memory.at(i);
                    const auto &bud = dawn.memory.at(i);
                    replayed = replayed &&
                               std::memcmp(v.pos, again.memory.at(i).pos, sizeof(v.pos)) == 0 &&
                               v.extra[0] == again.memory.at(i).extra[0];
                    if (lamp)
                    {
                        restored = restored && bud.extra[0] == 0 &&
                                   full.extra[0] == moving.solid.memory.at(i).extra[0];
                        ++lamps;
                        if (v.extra[0] > 0)
                            ++lit;
                    }
                    if (flower && full.pos[1] > bud.pos[1])
                        ++flowers;
                }
            }
            expect(replayed, "garden and visiting animals replay by cue");
            expect(restored, "lamps restore their normal glow");
            std::printf("garden %d lit of %d lamp vertices, %d flower tips\n", lit, lamps, flowers);
            expect(lit > 0 && lit < lamps && flowers > 0,
                   "lamps light in sequence and flowers open");
            expect(blossoms.solid.memory.size() > moving.solid.memory.size() &&
                       samePositions(blossoms.solid.memory, replay.solid.memory),
                   "passing through the grove raises petals identically on replay");
            // Re-enter at the same cue with a different wall clock. The
            // white texture batch ends with the grove and the train petals.
            LandWorld::movingPacked(*movers, kSeconds + 9.0f, replay, 57.2f);
            const auto petalsOnly = [](const auto &memory) {
                std::vector<BlockMesh::PackedVertex> vertices;
                for (const auto &v : memory)
                    if ((v.extra[0] == 0.08f && v.color[0] == 246) ||
                        (v.extra[0] == 0.15f && v.color[0] == 255))
                        vertices.push_back(v);
                return vertices;
            };
            expect(
                samePositions(petalsOnly(blossoms.solid.memory), petalsOnly(replay.solid.memory)),
                "tour petals replay independently of the wall clock");
            // Four two-sided strips. Count the natural petals separately
            // from the train's flurry, which must outlive the old cut at 62.
            constexpr size_t petalVertices = 4 * 4;
            const auto natural = std::count_if(
                moving.solid.memory.begin(), moving.solid.memory.end(),
                [](const auto &v) { return v.extra[0] == 0.08f && v.color[0] == 246; });
            expect(natural == 220 * petalVertices, "all 220 natural petals use the notched mesh");
            // Sample just ahead of the nose. A simultaneous gust used to
            // clear every low petal from the sleepers before the car arrived.
            for (const float cue : {56.95f, 57.33f, 58.09f, 58.85f, 59.23f})
            {
                float rail[3];
                TourShow::railPoint(cue, rail);
                LandWorld::movingPacked(*movers, kSeconds, later, cue - 0.13f);
                const auto vertices = petalsOnly(later.solid.memory);
                int close = 0;
                for (size_t n = 0; n + petalVertices <= vertices.size(); n += petalVertices)
                {
                    const auto &v = vertices[n + 4];
                    const float h = v.pos[1] - rail[1];
                    if (h > 0 && h < 1.9f &&
                        std::hypot(v.pos[0] - rail[0], v.pos[2] - rail[2]) < 2.5f)
                        ++close;
                }
                expect(close >= 2, "low petals still cross the track just ahead of the train");
            }
            // The first petal starts at age zero. Sample the centre of its
            // middle strip so a flip does not look like a change in fall speed.
            const auto height = [&](float seconds) {
                LandWorld::movingPacked(*movers, seconds, later);
                const auto vertices = petalsOnly(later.solid.memory);
                if (vertices.size() < petalVertices)
                    return 0.0f;
                return 0.5f * (vertices[4].pos[1] + vertices[6].pos[1]);
            };
            const float start = height(0.0f);
            const float mid = height(0.25f);
            const float end = height(0.5f);
            expect(start > mid && mid - end > start - mid,
                   "a petal eases away from the canopy before falling faster");
            LandWorld::movingPacked(*movers, kSeconds, later, 62.0f);
            const auto remaining = later.solid.memory.size();
            expect(remaining > moving.solid.memory.size() &&
                       remaining <= moving.solid.memory.size() + 27 * 22 * petalVertices,
                   "the train's petals survive until they reach ground");
            LandWorld::movingPacked(*movers, kSeconds, replay, 64.0f);
            expect(replay.solid.memory.size() < remaining &&
                       replay.solid.memory.size() > moving.solid.memory.size(),
                   "petals on different paths land at different times");
            LandWorld::movingPacked(*movers, kSeconds, replay, 70.0f);
            expect(replay.solid.memory.size() == moving.solid.memory.size(),
                   "no lifted petals remain after landing");
            LandWorld::movingPacked(*movers, kSeconds, replay, 62.0f);
            expect(samePositions(later.solid.memory, replay.solid.memory),
                   "rewinding after landing restores the same falling petals");
            expect(birds.solid.memory.size() == moving.solid.memory.size() &&
                       !samePositions(birds.solid.memory, moving.solid.memory),
                   "the bamboo flock reacts to the train without adding animals");
        }
        for (int t = 0; t < LandWorld::kMovingTextures; ++t)
        {
            LandWorld::MovingPicture picture = world.movingPicture(t);
            VulkanTerrain::Picture vk;
            vk.pixels = std::move(picture.pixels);
            vk.repeat = picture.repeat;
            vk.crisp = picture.crisp;
            movingPictures.push_back(std::move(vk));
        }
    }
    std::printf("the island: %zu chunks; the trestles: %zu vertices, from (%.0f, %.0f, %.0f) to "
                "(%.0f, %.0f, %.0f); what moves: %zu vertices\n",
                chunks.size(), trestles.solid.memory.size(), static_cast<double>(trestles.lo[0]),
                static_cast<double>(trestles.lo[1]), static_cast<double>(trestles.lo[2]),
                static_cast<double>(trestles.hi[0]), static_cast<double>(trestles.hi[1]),
                static_cast<double>(trestles.hi[2]), moving.solid.memory.size());

    std::string error;
    if (!startVulkan(error))
        return options.skip(error);

    // step 10i: the texture pack, written into a temporary folder
    const std::filesystem::path packFolder =
        std::filesystem::temp_directory_path() / "rollercoasters-scenery-parity-pack";
    auto opened = std::make_shared<TexturePack::Pack>();
    const bool packMade = TestPack::make(packFolder, *opened);
    int provided = 0;
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        provided += opened->provides(t) ? 1 : 0;
    std::printf("the test pack: %d of %d island textures\n", provided,
                static_cast<int>(LandTextures::TEXTURE_COUNT));
    expect(packMade && provided == LandTextures::TEXTURE_COUNT,
           "the test pack is written and opened, every island texture in it");
    const std::shared_ptr<const TexturePack::Pack> pack = opened;

    std::vector<unsigned char> opengl[kShots], vk[kShots], noTrestles, standingStill;
    std::string glRenderer;
    const bool glDrew = drawOpenGL(track, path, pack, opengl, glRenderer, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRun run;
    error.clear();
    const bool vkDrew = drawVulkan(track, chunks, trestles, moving, std::move(movingPictures), pack,
                                   vk, noTrestles, standingStill, run, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the island, the trestles and the ride with Lighting on");
    expect(vkDrew, "Vulkan drew them lit by the sun");
    std::printf("Vulkan on %s, %s, validation %s; %d draws for the trestles, %d for what moves\n",
                run.info.gpu.c_str(), run.info.format.c_str(),
                run.info.validation ? "on" : "not installed", run.trestleDraws, run.movingDraws);
    options.checkValidation(run.info);
    if (vkDrew)
    {
        expect(run.trestleDraws > 0, "the trestles are drawn");
        expect(run.movingDraws > 0, "the moving things are drawn");
    }

    const int total = kWidth * kHeight;
    // As SeaParityCheck: 1% on one card (or both in software), 2% when the
    // two APIs picked cards of different makers (a laptop with two), whose
    // rounding differs everywhere: the meadow, with much close texture, came
    // to 1.97% with radeonsi's OpenGL against NVIDIA's Vulkan, as much as
    // the two cards' OpenGL pictures differ from each other there.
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
        const char *tunnel = shot == kTunnelShot ? ", the cars in a tunnel's light"
                             : shot == kPackShot ? ", with the texture pack"
                                                 : "";
        std::printf("%.0f:00%s: OpenGL vs Vulkan: %d of %d pixels differ by more than 2 (the "
                    "most %d)\n",
                    kHours[shot], tunnel, different, total, most);
        char what[128];
        std::snprintf(what, sizeof(what), "%.0f:00%s: OpenGL and Vulkan drew the same scenery",
                      kHours[shot], tunnel);
        expect(different * 100 <= total * percent, what);
    }
    if (!options.save.empty() && !noTrestles.empty())
        savePpm(options.save + "-notrestles.ppm", noTrestles, kWidth, kHeight);
    if (vkDrew)
    {
        int most = 0;
        const int changed = differing(vk[0], noTrestles, 2, most);
        std::printf("%.0f:00 without the trestles: %d pixels changed\n", kHours[0], changed);
        expect(changed * 50 >= total, "the trestles show (a fiftieth of the picture or more)");
        // step 10h: the train darker with little sky, in both (the same amount, as the
        // pictures match)
        if (glDrew)
        {
            const int glDarker = differing(opengl[0], opengl[kTunnelShot], 2, most);
            const int vkDarker = differing(vk[0], vk[kTunnelShot], 2, most);
            std::printf("the cars in a tunnel's light: %d pixels changed in OpenGL, %d in "
                        "Vulkan\n",
                        glDarker, vkDarker);
            expect(glDarker > 300 && vkDarker > 300,
                   "the train's sky light shows in both (Vulkan reads each car's)");
        }
        // step 10i: the pack's pictures everywhere, in both
        if (glDrew)
        {
            const int glPacked = differing(opengl[0], opengl[kPackShot], 2, most);
            const int vkPacked = differing(vk[0], vk[kPackShot], 2, most);
            std::printf("with the texture pack: %d pixels changed in OpenGL, %d in Vulkan\n",
                        glPacked, vkPacked);
            expect(run.repictured && glPacked * 2 >= total && vkPacked * 2 >= total,
                   "the texture pack shows in both (half the picture or more changed)");
        }
        const int moved = differing(vk[2], standingStill, 2, most);
        std::printf("the meadow without what moves: %d pixels changed\n", moved);
        expect(moved * 200 >= total,
               "the windmill and the animals show (a two-hundredth of the picture or more)");
    }
    if (!options.save.empty() && !standingStill.empty())
        savePpm(options.save + "-still.ppm", standingStill, kWidth, kHeight);

    std::error_code removed;
    std::filesystem::remove_all(packFolder, removed);
    std::printf("%s\n", failures == 0 ? "SceneryParityCheck passed" : "SceneryParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
