// Step 10h of the move to Vulkan (docs/adr/0022): with Lighting off, the level editor's flat
// island, the track on it and the train must look the same drawn by OpenGL and by Vulkan,
// with what that frame adds (ClassicFrame.h): the track's and the train's planar shadows on
// the floor, and the Fly camera's green horizon past the island. A loop of track stands on the
// flat island; three shots, by
//   1. OpenGL, as TrainView::drawFrame() draws them with Lighting off: the horizon (Fly), the
//      island after setupFloor(), the ride after setupObjects(), then the ride again between
//      setupShadows() and unsetupShadows() (3DUtils), with the window's 8-bit stencil, and
//   2. Vulkan, as the game window draws them: VulkanScene (the flat island, the ride, the
//      overlays in its order) with the window's depth and stencil buffer,
// and the two are compared pixel by pixel:
//   0. from beside the loop, Shadows on,
//   1. the same, Shadows off: the shadows must change part of the picture, alike in both,
//   2. the Fly camera from above the island's edge, out to the horizon, Shadows on,
//   3. the same with Water on (ADR 0032): the flat sea over the horizon, blended alike
//      (ClassicFrame::seaWanted) and the sea floor under it in the fixed lights, its plants
//      cut out,
//   4. and 5. shots 0 and 1 with Water on: the sea under the island must leave the floor's
//      planar shadows as they were (setupUnder(), Stencil::Under),
//   6. and 7. (phase 3e of the Video Settings) from behind the train down its lamp's beam,
//      without the headlight and with it: one more fixed light (BlockMesh::setSpotLight,
//      GL_LIGHT3; Lights::spot), its light on the ground ahead alike in both,
//   8. shot 0 in the rain: ClassicFrame::rainLines()' streaks, lines a pixel wide.
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips the drawing unless
// --require (tests/linux passes it); --require-validation also fails it without the layer.
// --save <prefix> writes <prefix>-opengl-<n>.ppm and -vulkan-<n>.ppm, to look at.
#include "3DUtils.h"
#include "BlockMesh.h"
#include "CardMaker.h"
#include "ClassicFrame.h"
#include "LandWorld.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "PictureCheck.h"
#include "SeaPlan.h"
#include "TestTrack.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrainModel.h"
#include "VulkanScene.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const float kClear[4] = {0.0f, 0.0f, 0.3f, 1.0f}; // TrainView's, Lighting off
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const float kSeconds = 2.5f; // the riders' animation
const int kShots = 9;
const bool kShadows[kShots] = {true, false, true, true, true, false, true, true, true};
const bool kFly[kShots] = {false, false, true, true, false, false, false, false, false};
const bool kWater[kShots] = {false, false, false, true, true, true, false, false, false};
// phase 3e of the Video Settings: from behind the train down its lamp's beam, without the
// headlight and with it; then shot 0 in the rain
const bool kBehind[kShots] = {false, false, false, false, false, false, true, true, false};
const bool kHeadlight[kShots] = {false, false, false, false, false, false, false, true, false};
const bool kRain[kShots] = {false, false, false, false, false, false, false, false, true};
// beside the loop, looking down at the train and its shadow; then from above the island's
// south edge, out over the sea to the horizon
const float kEyes[2][3] = {{58.0f, 30.0f, 62.0f}, {20.0f, 70.0f, 150.0f}};
const float kLookAts[2][3] = {{10.0f, 2.0f, 12.0f}, {-10.0f, 0.0f, -220.0f}};
struct Camera
{
    float projection[16], view[16], viewProjection[16];
    float eye[3], look[3];
};

Camera camera(int shot)
{
    const int view = kFly[shot] ? 1 : 0;
    float eye[3], at[3];
    for (int k = 0; k < 3; ++k)
    {
        eye[k] = kEyes[view][k];
        at[k] = kLookAts[view][k];
    }
    if (kBehind[shot])
    {
        // above and behind the train's lamp, looking down its beam
        float position[3], forward[3], up[3];
        TrainModel::pose(loopTrack(40.0f, 9.0f, 3.0f, 0.0f), kSpline, position, forward, up);
        for (int k = 0; k < 3; ++k)
        {
            eye[k] = position[k] - forward[k] * 4.0f + up[k] * 5.0f;
            at[k] = position[k] + forward[k] * 20.0f;
        }
    }
    Camera c;
    const float up[3] = {0.0f, 1.0f, 0.0f};
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, c.projection);
    lookAt(eye, at, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    for (int k = 0; k < 3; ++k)
    {
        c.eye[k] = eye[k];
        c.look[k] = at[k] - eye[k];
    }
    return c;
}

// Pixels of the horizon's colour (to within 2), as both draw it.
int horizonPixels(const std::vector<unsigned char> &rgba)
{
    int want[3];
    for (int k = 0; k < 3; ++k)
        want[k] = static_cast<int>(ClassicFrame::kHorizonColour[k] * 255.0f + 0.5f);
    int count = 0;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4)
        count += std::abs(rgba[i] - want[0]) <= 2 && std::abs(rgba[i + 1] - want[1]) <= 2 &&
                 std::abs(rgba[i + 2] - want[2]) <= 2;
    return count;
}

// TrainView::drawFlyHorizon().
void flyHorizon()
{
    float corners[4][3];
    ClassicFrame::horizonCorners(corners);
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_LIGHTING);
    glDisable(GL_STENCIL_TEST);
    glDepthMask(GL_FALSE);
    glColor3fv(ClassicFrame::kHorizonColour);
    glBegin(GL_QUADS);
    glNormal3f(0, 1, 0);
    for (const float (&corner)[3] : corners)
        glVertex3fv(corner);
    glEnd();
    glPopAttrib();
}

// TrainView::drawClassicSea(): the flat sea at the water's level, blended.
void classicSea()
{
    float corners[4][3];
    ClassicFrame::seaCorners(OceanWorld::waterLevel(), corners);
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT |
                 GL_STENCIL_BUFFER_BIT);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    setupUnder(); // (the floor's mark kept under the island, for its shadows)
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glColor4fv(ClassicFrame::kSeaColour);
    glBegin(GL_QUADS);
    for (const float (&corner)[3] : corners)
        glVertex3fv(corner);
    glEnd();
    glPopAttrib();
}

// TrainView::classicHeadlight(): the lamp on the train, or off.
BlockMesh::Spot headlight(const CTrack &track, int shot)
{
    float position[3], forward[3], up[3];
    const bool hasTrain = TrainModel::pose(track, kSpline, position, forward, up);
    if (!ClassicFrame::headlightWanted(false, kHeadlight[shot], hasTrain))
        return BlockMesh::Spot();
    return ClassicFrame::headlight(position, forward, up);
}

// TrainView::classicRain(): every streak (Particles: All, as hard as it rains) round the eye.
std::vector<float> rainLines(int shot)
{
    std::vector<float> lines;
    if (!kRain[shot])
        return lines;
    const Camera cam = camera(shot);
    ClassicFrame::rainLines(SeaPlan::rainSeeds(), SeaPlan::kRainStreaks, kSeconds, cam.eye,
                            SeaPlan::kRainBox, -1e9f, lines);
    return lines;
}

// TrainView::drawClassicRain().
void classicRain(const std::vector<float> &lines)
{
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT |
                 GL_LINE_BIT);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_LINE_SMOOTH);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(1.0f);
    glColor4fv(ClassicFrame::kRainColour);
    glBegin(GL_LINES);
    for (size_t i = 0; i + 2 < lines.size(); i += 3)
        glVertex3fv(&lines[i]);
    glEnd();
    glPopAttrib();
}

// OpenGL: each shot as TrainView::drawFrame() draws it with Lighting off.
bool drawOpenGL(const CTrack &track, std::vector<unsigned char> (&shots)[kShots],
                std::string &renderer, std::string &error)
{
    GLFWwindow *window = openGlWindow("ClassicParityCheck OpenGL", kWidth, kHeight, error);
    if (!window)
        return false;
    if (const GLubyte *name = glGetString(GL_RENDERER))
        renderer = reinterpret_cast<const char *>(name);
    GLenum glError = GL_NO_ERROR;
    {
        LandWorld world;
        while (!world.prepare(WorldKind::Flat, 1.0f))
        {
        }
        OceanWorld ocean; // (ADR 0032: the sea floor under the classic sea)
        while (!ocean.prepare())
        {
        }
        TrackRenderer rails;
        for (int shot = 0; shot < kShots; ++shot)
        {
            const Camera cam = camera(shot);
            glViewport(0, 0, kWidth, kHeight);
            glClearColor(kClear[0], kClear[1], kClear[2], kClear[3]);
            glClearStencil(0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(cam.projection);
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(cam.view);
            fixedLights();
            BlockMesh::setSpotLight(headlight(track, shot));
            glEnable(GL_DEPTH_TEST);
            if (ClassicFrame::horizonWanted(false, kFly[shot]))
                flyHorizon();
            setupFloor();
            world.draw(WorldKind::Flat, false, kSeconds);
            setupObjects();
            if (ClassicFrame::seaWanted(false, kWater[shot]))
            {
                // TrainView::drawClassicSeaFloor(): no fish, the plants cut out
                setupUnder();
                ocean.draw(false, kSeconds, -1e9f, false);
                setupObjects();
            }
            rails.draw(track, kSpline, false);
            TrainModel::draw(track, kSpline, false, kSeconds);
            world.drawWater(WorldKind::Flat);
            if (ClassicFrame::seaWanted(false, kWater[shot]))
                classicSea();
            if (ClassicFrame::shadowsWanted(false, kShadows[shot], false, false))
            {
                setupShadows();
                rails.draw(track, kSpline, true);
                TrainModel::draw(track, kSpline, true, kSeconds);
                unsetupShadows();
            }
            if (kRain[shot])
                classicRain(rainLines(shot));
            glDisable(GL_STENCIL_TEST);
            shots[shot] = readBack(kWidth, kHeight);
        }
        glError = glGetError();
        rails.releaseResources();
        ocean.releaseResources();
        world.releaseResources();
    }
    TrainModel::releaseTextures();
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (glError != GL_NO_ERROR)
    {
        error = "OpenGL error " + std::to_string(glError);
        return false;
    }
    return true;
}

struct VulkanRun
{
    VulkanRenderer::Info info;
    VkFormat depth = VK_FORMAT_UNDEFINED;
    int shadowDraws[kShots] = {};
    int horizonDraws[kShots] = {};
    int seaDraws[kShots] = {};
    int rainDrawn[kShots] = {};
};

// Vulkan: VulkanScene as the game window has it (the flat island, the ride, Lighting off),
// each shot read back.
bool drawVulkan(const CTrack &track, std::vector<unsigned char> (&shots)[kShots], VulkanRun &run,
                std::string &error)
{
    GLFWwindow *window = vulkanWindow("ClassicParityCheck Vulkan", kWidth, kHeight, error);
    if (!window)
        return false;
    bool ok = false;
    {
        VulkanRenderer renderer;
        // (on the heap: its pieces are large for the stack, as VulkanGame keeps it)
        std::unique_ptr<VulkanScene> owned(new VulkanScene);
        VulkanScene &scene = *owned;
        VulkanScene::Setup setup;
        setup.kind = WorldKind::Flat;
        setup.seaFloor = true; // (drawn in the shots with Water on, ADR 0032)
        std::vector<TrainModel::Part> parts;
        TrainModel::parts(track, kSpline, kSeconds, parts);
        if (renderer.start(window, error) && scene.start(renderer, setup, error))
        {
            run.depth = renderer.depthFormat();
            scene.setTrack(track, kSpline);
            ok = scene.rideStatus().empty();
            if (!ok)
                error = scene.rideStatus();
            for (int shot = 0; shot < kShots && ok; ++shot)
            {
                const Camera cam = camera(shot);
                VulkanScene::Frame frame;
                std::memcpy(frame.projection, cam.projection, sizeof(frame.projection));
                std::memcpy(frame.view, cam.view, sizeof(frame.view));
                std::memcpy(frame.eye, cam.eye, sizeof(frame.eye));
                std::memcpy(frame.look, cam.look, sizeof(frame.look));
                frame.pixelWidth = kWidth;
                frame.pixelHeight = kHeight;
                frame.seconds = kSeconds;
                frame.sun = false; // Lighting off
                frame.water = kWater[shot];
                frame.bloom = frame.ssao = false;
                frame.track = &track;
                frame.train = &parts;
                frame.trestles = false;
                frame.horizon = ClassicFrame::horizonWanted(false, kFly[shot]);
                frame.planarShadows =
                    ClassicFrame::shadowsWanted(false, kShadows[shot], false, false);
                frame.headlight = headlight(track, shot);
                const std::vector<float> rain = rainLines(shot);
                frame.rainLines = &rain;
                // the island onto the card first
                // (the sea floor's thread takes a while: up to two minutes)
                for (int tries = 0; tries < 120000 && !scene.build(frame); ++tries)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                if (kWater[shot] &&
                    (!scene.seaFloor().uploaded() || !scene.seaFloorError().empty()))
                {
                    error = "the sea floor did not go onto the card: " + scene.seaFloorError();
                    ok = false;
                    break;
                }
                if (!scene.islandDone() || !scene.islandStatus().empty())
                {
                    error = "the flat island did not go onto the card: " + scene.islandStatus();
                    ok = false;
                    break;
                }
                const std::vector<VulkanRenderer::Overlay *> overlays = scene.frame(frame, nullptr);
                ok = captureFrame(renderer, kClear, overlays, kWidth, kHeight, shots[shot], error);
                run.shadowDraws[shot] = scene.ride().planarShadowDraws();
                run.horizonDraws[shot] = scene.ride().horizonDraws();
                run.seaDraws[shot] = scene.ride().classicSeaDraws();
                run.rainDrawn[shot] = scene.ride().classicRainDrawn();
            }
        }
        scene.stop();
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

    // The rules, without a card: OpenGL's frame draws its shadows and horizon only so.
    expect(ClassicFrame::shadowsWanted(false, true, false, false) &&
               !ClassicFrame::shadowsWanted(true, true, false, false) &&
               !ClassicFrame::shadowsWanted(false, false, false, false) &&
               !ClassicFrame::shadowsWanted(false, true, true, false) &&
               !ClassicFrame::shadowsWanted(false, true, false, true),
           "planar shadows: Lighting off, Shadows on, not Top, the flat island");
    expect(ClassicFrame::horizonWanted(false, true) && !ClassicFrame::horizonWanted(true, true) &&
               !ClassicFrame::horizonWanted(false, false),
           "the horizon: Lighting off, the Fly camera");
    // phase 3e
    expect(ClassicFrame::headlightWanted(false, true, true) &&
               !ClassicFrame::headlightWanted(true, true, true) &&
               !ClassicFrame::headlightWanted(false, false, true) &&
               !ClassicFrame::headlightWanted(false, true, false),
           "the headlight: Lighting off, Headlight on, a train");
    expect(ClassicFrame::rainWanted(false, 0.5f, false, false) &&
               !ClassicFrame::rainWanted(true, 0.5f, false, false) &&
               !ClassicFrame::rainWanted(false, 0.0f, false, false) &&
               !ClassicFrame::rainWanted(false, 0.5f, true, false) &&
               !ClassicFrame::rainWanted(false, 0.5f, false, true),
           "the rain: Lighting off, raining, above the water, not Top");
    {
        const std::vector<float> seeds = SeaPlan::rainSeeds();
        const float eye[3] = {5.0f, 3.0f, -7.0f}, level = 0.5f;
        std::vector<float> all, few, dry;
        ClassicFrame::rainLines(seeds, SeaPlan::kRainStreaks, 12.5f, eye, SeaPlan::kRainBox, level,
                                all);
        ClassicFrame::rainLines(seeds, SeaPlan::kRainStreaks / 4, 12.5f, eye, SeaPlan::kRainBox,
                                level, few);
        ClassicFrame::rainLines(seeds, 0, 12.5f, eye, SeaPlan::kRainBox, level, dry);
        bool inReach = true, aboveWater = true, falling = true;
        const float reach = ClassicFrame::kRainReach * SeaPlan::kRainBox;
        for (size_t i = 0; i + 5 < all.size(); i += 6)
        {
            float middle = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                const float m = (all[i + k] + all[i + 3 + k]) * 0.5f - eye[k];
                middle += m * m;
            }
            inReach = inReach && middle <= reach * reach * 1.0001f;
            aboveWater = aboveWater && all[i + 1] >= level;
            falling = falling && std::fabs(all[i + 4] - all[i + 1] - 1.5f) < 1e-3f;
        }
        expect(all.size() % 6 == 0 && all.size() > few.size() && !few.empty() && dry.empty(),
               "the rain's lines: two points each, fewer with fewer streaks, none with none");
        expect(inReach && aboveWater && falling,
               "... each within reach of the eye, above the water, its head 1.5 over its foot");
    }
    {
        float squashed[16], point[4] = {3.0f, 7.0f, -2.0f, 1.0f}, out[4] = {};
        std::memcpy(squashed, ClassicFrame::kSquish, sizeof(squashed));
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                out[r] += squashed[c * 4 + r] * point[c];
        expect(out[0] == 3.0f && out[1] == 0.0f && out[2] == -2.0f && out[3] == 1.0f,
               "the squash keeps x and z and puts y at 0");
    }

    std::string error;
    if (!startVulkan(error))
        return options.skip(error);

    const CTrack track = loopTrack(40.0f, 9.0f, 3.0f, 0.0f);
    std::vector<unsigned char> opengl[kShots], vk[kShots];
    std::string glRenderer;
    const bool glDrew = drawOpenGL(track, opengl, glRenderer, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRun run;
    error.clear();
    const bool vkDrew = drawVulkan(track, vk, run, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the flat island and the ride with Lighting off");
    expect(vkDrew, "Vulkan drew them");
    std::printf("Vulkan on %s, %s, depth format %d, validation %s\n", run.info.gpu.c_str(),
                run.info.format.c_str(), static_cast<int>(run.depth),
                run.info.validation ? "on" : "not installed");
    options.checkValidation(run.info);
    if (vkDrew)
    {
        expect(VulkanRenderer::hasStencil(run.depth), "the window's depth buffer has a stencil");
        expect(run.shadowDraws[0] > 1 && run.shadowDraws[1] == 0 && run.shadowDraws[2] > 1,
               "the planar shadows are drawn with Shadows on, not off");
        expect(run.horizonDraws[2] == 1 && run.horizonDraws[0] == 0,
               "the horizon is drawn for the Fly camera alone");
        expect(run.seaDraws[3] == 1 && run.seaDraws[4] == 1 && run.seaDraws[2] == 0,
               "the flat sea is drawn with Water on alone");
        const int streaks = static_cast<int>(rainLines(8).size() / 6);
        std::printf("the rain: %d streaks round the camera, %d drawn by Vulkan\n", streaks,
                    run.rainDrawn[8]);
        expect(streaks > 100 && run.rainDrawn[8] == streaks && run.rainDrawn[0] == 0,
               "the rain's streaks are drawn in the rain alone, every one");
    }

    const int total = kWidth * kHeight;
    // 1% on one card (or both in software), 2% on two cards of different makers, as the other
    // parity checks allow
    const bool twoCards = glDrew && vkDrew && cardMaker(glRenderer) != cardMaker(run.info.gpu);
    const int percent = twoCards ? 2 : 1;
    const char *names[kShots] = {"Shadows on",
                                 "Shadows off",
                                 "Fly, to the horizon",
                                 "Fly, Water on",
                                 "Shadows on, Water on",
                                 "Shadows off, Water on",
                                 "Behind the train",
                                 "Headlight",
                                 "Rain"};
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
        std::printf("%s: OpenGL vs Vulkan: %d of %d pixels differ by more than 2 (the most %d)\n",
                    names[shot], different, total, most);
        char what[96];
        std::snprintf(what, sizeof(what), "%s: OpenGL and Vulkan drew the same", names[shot]);
        expect(different * 100 <= total * percent, what);
    }
    if (glDrew && vkDrew)
    {
        int most = 0;
        const int glShadow = differing(opengl[0], opengl[1], 2, most);
        const int vkShadow = differing(vk[0], vk[1], 2, most);
        std::printf("the planar shadows: %d pixels darker in OpenGL, %d in Vulkan\n", glShadow,
                    vkShadow);
        expect(glShadow * 100 >= total && vkShadow * 100 >= total,
               "the shadows show (a hundredth of the picture or more), in both");
        expect(std::abs(glShadow - vkShadow) * 20 <= glShadow,
               "as many shadow pixels in both (within a twentieth)");
        const int glGreen = horizonPixels(opengl[2]), vkGreen = horizonPixels(vk[2]);
        std::printf("the horizon: %d pixels of its green in OpenGL, %d in Vulkan\n", glGreen,
                    vkGreen);
        expect(glGreen * 20 >= total && vkGreen * 20 >= total,
               "the horizon shows past the island (a twentieth of the picture or more), in both");
        const int glSea = differing(opengl[2], opengl[3], 2, most);
        const int vkSea = differing(vk[2], vk[3], 2, most);
        std::printf("the flat sea: %d pixels changed in OpenGL, %d in Vulkan\n", glSea, vkSea);
        expect(glSea * 20 >= total && vkSea * 20 >= total,
               "the sea shows past the island (a twentieth of the picture or more), in both");
        expect(horizonPixels(opengl[3]) * 100 < total && horizonPixels(vk[3]) * 100 < total,
               "... over the horizon's green, in both");
        const int glWetShadow = differing(opengl[4], opengl[5], 2, most);
        const int vkWetShadow = differing(vk[4], vk[5], 2, most);
        std::printf("the planar shadows with Water on: %d pixels in OpenGL, %d in Vulkan\n",
                    glWetShadow, vkWetShadow);
        expect(std::abs(glWetShadow - glShadow) * 20 <= glShadow &&
                   std::abs(vkWetShadow - vkShadow) * 20 <= vkShadow,
               "the sea under the island leaves its planar shadows (within a twentieth), in both");
        const int glLamp = differing(opengl[6], opengl[7], 2, most);
        const int vkLamp = differing(vk[6], vk[7], 2, most);
        std::printf("the headlight: %d pixels lit in OpenGL, %d in Vulkan\n", glLamp, vkLamp);
        expect(glLamp * 20 >= total && vkLamp * 20 >= total,
               "the headlight lights the ground ahead (a twentieth of the picture or more), in "
               "both");
        expect(std::abs(glLamp - vkLamp) * 10 <= glLamp,
               "as many lit pixels in both (within a tenth)");
        const int glRain = differing(opengl[0], opengl[8], 2, most);
        const int vkRain = differing(vk[0], vk[8], 2, most);
        std::printf("the rain: %d pixels changed in OpenGL, %d in Vulkan\n", glRain, vkRain);
        expect(glRain >= 500 && vkRain >= 500, "the rain shows, in both");
        expect(std::abs(glRain - vkRain) * 5 <= glRain,
               "as many rain pixels in both (within a fifth: lines are drawn a little "
               "differently)");
    }

    std::printf("%s\n", failures == 0 ? "ClassicParityCheck passed" : "ClassicParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
