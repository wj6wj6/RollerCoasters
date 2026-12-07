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
// trestles, which must change a good part of the picture: they are really there.
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips the drawing unless
// --require (tests/linux passes it); --require-validation also fails it without the layer.
// --save <prefix> writes <prefix>-opengl-<n>.ppm, -vulkan-<n>.ppm and -notrestles.ppm.
#include "AdvancedLighting.h"
#include "BlockMesh.h"
#include "LandWorld.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "SunLight.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrackSampling.h"
#include "TrainModel.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"
#include "VulkanRide.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const int kShots = 3;
const float kHours[kShots] = {9.0f, 22.0f, 9.0f};
const int kViews[kShots] = {0, 0, 1}; // which camera below
const float kSeconds = 3.0f;          // the plants' sway and the riders' animation
// From the beach east of the jungle, over the trees: the track up on its
// tallest trestles there, the train coming down it from the mountain.
const float kTrainU = 44.0f;
// Step 10b: the second camera looks over the meadow north of the middle,
// at the windmill, the animals grazing there and a balloon beyond.
const float kEyes[2][3] = {{245.0f, 72.0f, 70.0f}, {-92.0f, 46.0f, -112.0f}};
const float kLookAts[2][3] = {{195.0f, 45.0f, 15.0f}, {-118.0f, 10.0f, -140.0f}};
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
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

// The sun's frame as TrainView fills it with Water off: the island's
// casters, the train and its headlight.
LightingFrame lightingFrame(const CTrack &track, const Camera &cam, float hour,
                            bool trestles = true)
{
    LightingFrame frame;
    frame.timeOfDay = hour;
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

void savePpm(const std::string &path, const std::vector<unsigned char> &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

// How many pixels differ by more than `tolerance` in a colour channel, and the most any differs.
int differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
              int tolerance, int &most)
{
    int count = 0;
    most = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
    {
        int worst = 0;
        for (int c = 0; c < 3; ++c)
            worst = (std::max)(worst, std::abs(int(a[i + c]) - int(b[i + c])));
        most = (std::max)(most, worst);
        if (worst > tolerance)
            ++count;
    }
    return count;
}

std::vector<unsigned char> readBack()
{
    glFinish();
    std::vector<unsigned char> upsideDown(static_cast<size_t>(kWidth) * kHeight * 4), rgba;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, upsideDown.data());
    rgba.resize(upsideDown.size());
    const size_t row = static_cast<size_t>(kWidth) * 4;
    for (int y = 0; y < kHeight; ++y)
        std::memcpy(&rgba[y * row], &upsideDown[(kHeight - 1 - y) * row], row);
    return rgba;
}

// OpenGL: TrainView's Lighting on, Water off, at each hour.
bool drawOpenGL(const CTrack &track, const std::vector<float> &path,
                std::vector<unsigned char> (&shots)[kShots], std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "SceneryParityCheck OpenGL", nullptr, nullptr);
    if (!window)
    {
        error = "no OpenGL window";
        return false;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) ||
        !GLAD_GL_VERSION_2_0)
    {
        error = "OpenGL 2.0 functions not found";
        glfwDestroyWindow(window);
        return false;
    }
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
            shots[shot] = readBack();
        }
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

// One frame drawn and read back (a few tries: frames in flight).
bool capture(VulkanRenderer &renderer, const float sky[4],
             const std::vector<VulkanRenderer::Overlay *> &overlays,
             std::vector<unsigned char> &rgba, std::string &error)
{
    if (!renderer.captureNext())
    {
        error = "the swapchain's pictures cannot be copied from";
        return false;
    }
    uint32_t width = 0, height = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (!renderer.drawFrame(sky, error, VulkanRenderer::Workload(), overlays))
            return false;
        if (renderer.captured(rgba, width, height))
        {
            if (width == static_cast<uint32_t>(kWidth) && height == static_cast<uint32_t>(kHeight))
                return true;
            error = "the Vulkan picture is " + std::to_string(width) + "x" + std::to_string(height);
            return false;
        }
    }
    error = "no frame was read back";
    return false;
}

struct VulkanRun
{
    VulkanRenderer::Info info;
    int trestleDraws = 0; // the trestles' draws in the first shot
};

// Vulkan: the island, the trestles and the ride lit by sun.frag, each shot
// read back, then the morning once more without the trestles.
bool drawVulkan(const CTrack &track, const std::vector<LandWorld::PackedChunk> &chunks,
                const LandWorld::PackedChunk &trestles, std::vector<unsigned char> (&shots)[kShots],
                std::vector<unsigned char> &noTrestles, VulkanRun &run, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "SceneryParityCheck Vulkan", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        VulkanRenderer renderer;
        VulkanSun sun;
        VulkanTerrain terrain, supports;
        VulkanRide ride;
        TrackMesh mesh;
        mesh.update(track, kSpline);
        if (renderer.start(window, error) && sun.start(renderer, error) &&
            terrain.start(renderer, error, &sun) && supports.start(renderer, error, &sun) &&
            ride.start(renderer, error, &sun) && terrain.upload(chunks, error) &&
            supports.upload({trestles}, error) && ride.setTrack(mesh, error))
        {
            ok = true;
            std::vector<TrainModel::Part> parts;
            TrainModel::parts(track, kSpline, kSeconds, parts);
            ride.setTrain(parts);
            for (int shot = 0; shot <= kShots && ok; ++shot)
            {
                const bool last = shot == kShots; // the morning without the trestles
                const int hour = last ? 0 : shot;
                const Camera cam = camera(kViews[hour]);
                for (VulkanTerrain *t : {&terrain, &supports})
                    t->set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sun.setCasters(last ? std::vector<VulkanSun::Caster *>{&terrain, &ride}
                                    : std::vector<VulkanSun::Caster *>{&terrain, &supports, &ride});
                sun.set(lightingFrame(track, cam, kHours[hour], !last), cam.eye);
                float sky[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                SunLight::skyColor(kHours[hour], sky);
                // (in OpenGL's order: the island, the trestles, the ride)
                const std::vector<VulkanRenderer::Overlay *> overlays = {
                    &sun, &terrain, last ? nullptr : &supports, &ride};
                ok = capture(renderer, sky, overlays, last ? noTrestles : shots[shot], error);
                if (shot == 0)
                    run.trestleDraws = supports.drawCalls();
            }
        }
        ride.stop();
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
    bool require = false, requireValidation = false;
    std::string save;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
    }
    auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require || failures > 0 ? 1 : 0; // what was checked before still counts
    };

    const CTrack track = demoRide();
    const std::vector<float> path = pathEveryUnit(track, kSpline);
    std::vector<LandWorld::PackedChunk> chunks;
    LandWorld::PackedChunk trestles{};
    {
        LandWorld world;
        while (!world.takePacked(false, 1.0f, chunks))
        {
        }
        expect(world.supportsPacked(path, trestles), "the demo ride stands on trestles");
    }
    std::printf("the island: %zu chunks; the trestles: %zu vertices, from (%.0f, %.0f, %.0f) to "
                "(%.0f, %.0f, %.0f)\n",
                chunks.size(), trestles.solid.memory.size(), static_cast<double>(trestles.lo[0]),
                static_cast<double>(trestles.lo[1]), static_cast<double>(trestles.lo[2]),
                static_cast<double>(trestles.hi[0]), static_cast<double>(trestles.hi[1]),
                static_cast<double>(trestles.hi[2]));

    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");

    std::vector<unsigned char> opengl[kShots], vk[kShots], noTrestles;
    std::string error;
    const bool glDrew = drawOpenGL(track, path, opengl, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRun run;
    error.clear();
    const bool vkDrew = drawVulkan(track, chunks, trestles, vk, noTrestles, run, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the island, the trestles and the ride with Lighting on");
    expect(vkDrew, "Vulkan drew them lit by the sun");
    std::printf("Vulkan on %s, %s, validation %s; %d draws for the trestles\n",
                run.info.gpu.c_str(), run.info.format.c_str(),
                run.info.validation ? "on" : "not installed", run.trestleDraws);
    if (requireValidation)
        expect(run.info.validation, "the validation layer was on");
    if (run.info.validation)
        expect(run.info.validationErrors == 0, "the validation layer found no errors");
    if (vkDrew)
        expect(run.trestleDraws > 0, "the trestles are drawn");

    const int total = kWidth * kHeight;
    for (int shot = 0; shot < kShots; ++shot)
    {
        const std::string n = std::to_string(shot);
        if (!save.empty() && !opengl[shot].empty())
            savePpm(save + "-opengl-" + n + ".ppm", opengl[shot]);
        if (!save.empty() && !vk[shot].empty())
            savePpm(save + "-vulkan-" + n + ".ppm", vk[shot]);
        if (!glDrew || !vkDrew)
            continue;
        int most = 0;
        const int different = differing(opengl[shot], vk[shot], 2, most);
        std::printf("%.0f:00: OpenGL vs Vulkan: %d of %d pixels differ by more than 2 (the most "
                    "%d)\n",
                    kHours[shot], different, total, most);
        char what[96];
        std::snprintf(what, sizeof(what), "%.0f:00: OpenGL and Vulkan drew the same scenery",
                      kHours[shot]);
        expect(different * 100 <= total, what);
    }
    if (!save.empty() && !noTrestles.empty())
        savePpm(save + "-notrestles.ppm", noTrestles);
    if (vkDrew)
    {
        int most = 0;
        const int changed = differing(vk[0], noTrestles, 2, most);
        std::printf("%.0f:00 without the trestles: %d pixels changed\n", kHours[0], changed);
        expect(changed * 50 >= total, "the trestles show (a fiftieth of the picture or more)");
    }

    std::printf("%s\n", failures == 0 ? "SceneryParityCheck passed" : "SceneryParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
