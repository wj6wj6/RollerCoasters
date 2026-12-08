/************************************************************************
     File:        VulkanPreview.cpp

     Comment:     See VulkanPreview.h.

*************************************************************************/
#include "VulkanPreview.h"

#include "BlockMesh.h"
#include "LandWorld.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "TrackRenderer.H"
#include "TrackSampling.h"
#include "TrainModel.h"
#include "Ui/PixelFont.h"
#include "Utilities/GlfwInput.H"
#include "VulkanGui.h"
#include "VulkanRide.h"
#include "VulkanSea.h"
#include "VulkanSeaLife.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"
#include "WaterWaves.h"
#include "WorldShape.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace VulkanPreview
{
namespace
{
const int kStartWidth = 1180;
const int kStartHeight = 720;
const double kTitleSeconds = 0.5; // the title's numbers change this often
// G steps through these times of made-up work for the card, in ms.
const double kGpuWorkMs[] = {0.0, 4.0, 8.0, 16.0};
const double kCpuWorkMs = 8.0; // C: made-up work for the processor

const char *const kGpuWorkNames[] = {"0 ms", "4 ms", "8 ms", "16 ms"};
const int kGpuWorkSteps = 4;

const double kTurnSeconds = 120.0; // the camera goes once round the island in this long
// The Grand Tour's speed in the program: 1.8 units a step, 30 steps a
// second (TrainWindow::advanceTrain), along the track's length.
const float kRideSpeed = 1.8f * 30.0f;
const float kTrainFieldOfView = 70.0f; // TrainView's
const TrackSplineType kRideSpline = TRACK_SPLINE_BSPLINE;

struct Window
{
    VulkanRenderer renderer;
    VulkanSun sun;         // Lighting: Sun, and its shadow maps (step 7)
    std::string sunStatus; // why there is no sun, if there is none
    VulkanTerrain terrain; // the island (step 5)
    LandWorld world;       // builds it, without OpenGL (LandWorld::takePacked)
    std::vector<LandWorld::PackedChunk> packed;
    bool islandDone = false;  // on the card, or given up on (islandStatus says why)
    std::string islandStatus; // "Building the island 40%", or why there is none
    VulkanRide ride;          // the track and the train (step 6)
    VulkanTerrain trestles;   // ... on its trestles, from the island's grid (step 10a)
    // what moves on the island (step 10b): its sails, animals, balloons and
    // petals, given again each frame from what LandWorld::moving() copied
    // out of the island before it was let go of
    VulkanTerrain movers;
    std::shared_ptr<const LandWorld::Moving> moving;
    // the special materials' numbers (step 10c): data/materials.txt's, as
    // the program's window has them, or the defaults in a run of set frames
    Materials::Table materials;
    LandWorld::PackedChunk movingNow;
    CTrack track;           // the Grand Tour's
    TrackArcTable arcs;     // how far along it the train is -> its parameter
    float travelled = 0.0f; // ... this far
    std::vector<TrainModel::Part> parts;
    std::string rideStatus; // why there is no ride, if there is none
    VulkanSea sea;          // World > Water: the sky and the sea (step 8a)
    std::string seaStatus;  // why there is no sea, if there is none
    // the sea floor and its life (step 8c), with the sea
    VulkanTerrain seaFloor; // another VulkanTerrain, with the sea's pictures
    VulkanSeaLife life;
    OceanWorld ocean;             // builds the sea floor, without OpenGL (OceanWorld::takePacked)
    bool seaFloorTried = false;   // started once the sea is first shown (W)
    bool seaFloorStarted = false; // ... and seaFloor and life could start
    bool seaFloorDone = false;    // on the card, or given up on (seaFloorError says why)
    std::string seaFloorStatus;   // "Building the sea floor 40%" while it is
    std::string seaFloorError;    // why there is none, if there is none
    VulkanGui gui;                // draws `screen` with Vulkan (step 4)
    ui::Gui screen;               // the settings screen, laid out each frame
    GlfwInput input;              // GLFW's mouse events as the Gui takes them
    bool escape = false;
    // The keys' and buttons' settings (see VulkanPreview.h)
    int framesInFlight = 2;
    double cpuWorkMs = 0.0;
    double gpuWorkMs = 0.0;
    int clears = 0; // extra clears now, tuned towards gpuWorkMs
    bool vsync = true;
    bool showInterface = true;
    bool trainCamera = false;              // T: riding along, else circling the island
    bool showRide = true;                  // R: the track and the train
    bool sunLit = true;                    // L: Lighting: Sun, else Basic (the fixed lights)
    bool timePasses = true;                // P: the day goes on (and the shadows move with it)
    bool water = true;                     // W: World > Water, the sea (with Lighting: Sun)
    WaveModel waves = WaveModel::Gerstner; // N: World > Waves
    bool stone = false;                    // B: a stone, next frame
    bool rain = false;                     // K: it rains (Settings::rain)
    bool bloom = true;                     // O: Lighting > Bloom, with the god rays (step 9a)
    bool ssao = true;                      // A: Lighting > SSAO (step 9b)
    // how hard it rains and how wet the ground is, eased on the run's
    // clock as TrainView's (SunLight::Weather)
    SunLight::Weather weather;
    WaterWaves::Stir stir;               // the train's splash and the rain, into the wave equation
    int drops = 0;                       // ... so far
    double mouseX = -1.0, mouseY = -1.0; // in pixels; negative: not over the window
    float hour = 6.0f;                   // the time of day now
    bool changed = false; // a setting changed: the renderer takes it before the next frame
    // The numbers the title and the screen show, every kTitleSeconds.
    std::vector<std::string> stats;
};

// Step 10b: the moving things' pictures, by LandWorld::movingPicture's
// numbers (the built-in ones: the preview loads no texture pack).
std::vector<VulkanTerrain::Picture> movingPictures(const LandWorld &world)
{
    std::vector<VulkanTerrain::Picture> pictures;
    for (int t = 0; t < LandWorld::kMovingTextures; ++t)
    {
        LandWorld::MovingPicture picture = world.movingPicture(t);
        VulkanTerrain::Picture vk;
        vk.pixels = std::move(picture.pixels);
        vk.repeat = picture.repeat;
        vk.crisp = picture.crisp;
        pictures.push_back(std::move(vk));
    }
    return pictures;
}

// Which of G's steps the card's made-up work is at (the last not above it).
int gpuWorkStep(double ms)
{
    int step = 0;
    for (int i = 0; i < kGpuWorkSteps; ++i)
        if (kGpuWorkMs[i] <= ms)
            step = i;
    return step;
}

void reportGlfwError(int code, const char *description)
{
    std::fprintf(stderr, "GLFW error %d: %s\n", code, description);
}

void onKey(GLFWwindow *glfwWindow, int key, int, int action, int)
{
    if (action != GLFW_PRESS)
        return;
    Window &window = *static_cast<Window *>(glfwGetWindowUserPointer(glfwWindow));
    switch (key)
    {
    case GLFW_KEY_ESCAPE:
        window.escape = true;
        return;
    case GLFW_KEY_1:
    case GLFW_KEY_2:
    case GLFW_KEY_3:
        window.framesInFlight = key - GLFW_KEY_0;
        break;
    case GLFW_KEY_C:
        window.cpuWorkMs = window.cpuWorkMs > 0.0 ? 0.0 : kCpuWorkMs;
        break;
    case GLFW_KEY_G:
        window.gpuWorkMs = kGpuWorkMs[(gpuWorkStep(window.gpuWorkMs) + 1) % kGpuWorkSteps];
        break;
    case GLFW_KEY_F1: // hide the interface, as in the block game
        window.showInterface = !window.showInterface;
        return;
    case GLFW_KEY_V:
        window.vsync = !window.vsync;
        break;
    case GLFW_KEY_T: // the camera, the renderer needs nothing new
        window.trainCamera = !window.trainCamera;
        return;
    case GLFW_KEY_R:
        window.showRide = !window.showRide;
        return;
    case GLFW_KEY_L:
        window.sunLit = !window.sunLit;
        return;
    case GLFW_KEY_P:
        window.timePasses = !window.timePasses;
        return;
    case GLFW_KEY_W:
        window.water = !window.water;
        return;
    case GLFW_KEY_N: // (V is VSync here; the program's World > Waves key)
        window.waves = WaterWaves::next(window.waves);
        return;
    case GLFW_KEY_B:
        window.stone = true;
        return;
    case GLFW_KEY_K:
        window.rain = !window.rain;
        return;
    case GLFW_KEY_O: // (B drops a stone)
        window.bloom = !window.bloom;
        return;
    case GLFW_KEY_A:
        window.ssao = !window.ssao;
        return;
    default:
        return;
    }
    window.changed = true;
}

void onResize(GLFWwindow *window, int, int)
{
    static_cast<Window *>(glfwGetWindowUserPointer(window))->renderer.resized();
}

// The mouse, in framebuffer pixels (which the Gui and the swapchain use;
// GLFW gives window coordinates, which differ on a scaled screen).
void toPixels(GLFWwindow *glfwWindow, double &x, double &y)
{
    int width = 0, height = 0, fbWidth = 0, fbHeight = 0;
    glfwGetWindowSize(glfwWindow, &width, &height);
    glfwGetFramebufferSize(glfwWindow, &fbWidth, &fbHeight);
    if (width > 0 && height > 0)
    {
        x *= static_cast<double>(fbWidth) / width;
        y *= static_cast<double>(fbHeight) / height;
    }
}

void onCursor(GLFWwindow *glfwWindow, double x, double y)
{
    Window &window = *static_cast<Window *>(glfwGetWindowUserPointer(glfwWindow));
    toPixels(glfwWindow, x, y);
    window.mouseX = x;
    window.mouseY = y;
    window.screen.feed(window.input.cursor(x, y));
}

void onButton(GLFWwindow *glfwWindow, int button, int action, int mods)
{
    Window &window = *static_cast<Window *>(glfwGetWindowUserPointer(glfwWindow));
    // Presses only while the buttons show; a release always, or a button
    // held when F1 hid them would stay down in the Gui.
    if (window.showInterface || action == GLFW_RELEASE)
        window.screen.feed(window.input.button(button, action, mods, glfwGetTime()));
}

// The settings screen, like the block game's Video Settings: the numbers
// at the top left (as its debug screen), buttons for the keys at the
// bottom. Every frame from scratch (an immediate-mode Gui, see Gui.h).
void layOut(Window &window, int pixelWidth, int pixelHeight)
{
    ui::Gui &gui = window.screen;
    gui.beginFrame(pixelWidth, pixelHeight);
    if (!window.showInterface)
        return;
    // (the sea floor's progress only while the sea is shown: it waits for it)
    const bool seaShown = window.water && window.sunLit;
    if (!window.islandStatus.empty() || (seaShown && !window.seaFloorStatus.empty()))
        gui.text(gui.width() / 2, gui.height() / 3,
                 !window.islandStatus.empty() ? window.islandStatus : window.seaFloorStatus,
                 ui::kWhite, ui::Align::Center);
    int y = 2;
    for (const std::string &line : window.stats)
    {
        // a dark strip behind each line, so it reads over any sky
        gui.fill({1, y - 1, ui::PixelFont::textWidth(line) + 2, 10}, ui::kDim);
        gui.text(2, y, line);
        y += 10;
    }

    const int w = 150, h = 20, gap = 4;
    const int left = gui.width() / 2 - w - gap / 2, right = gui.width() / 2 + gap / 2;
    const int top = gui.height() - 8 * (h + gap) - 4;
    const std::vector<std::string> inFlight = {"1", "2", "3"};
    int inFlightIndex = window.framesInFlight - 1;
    if (gui.cycle({left, top, w, h}, "Frames in Flight", inFlight, inFlightIndex))
    {
        window.framesInFlight = inFlightIndex + 1;
        window.changed = true;
    }
    if (gui.toggle({right, top, w, h}, "VSync", window.vsync))
        window.changed = true;
    bool cpuWork = window.cpuWorkMs > 0.0;
    if (gui.toggle({left, top + h + gap, w, h}, "CPU Work 8 ms", cpuWork))
        window.cpuWorkMs = cpuWork ? kCpuWorkMs : 0.0;
    const std::vector<std::string> gpuWork(kGpuWorkNames, kGpuWorkNames + kGpuWorkSteps);
    int step = gpuWorkStep(window.gpuWorkMs);
    if (gui.cycle({right, top + h + gap, w, h}, "GPU Work", gpuWork, step))
        window.gpuWorkMs = kGpuWorkMs[step];
    const std::vector<std::string> cameras = {"Orbit", "Train"};
    int camera = window.trainCamera ? 1 : 0;
    if (gui.cycle({left, top + 2 * (h + gap), w, h}, "Camera", cameras, camera))
        window.trainCamera = camera == 1;
    gui.toggle({right, top + 2 * (h + gap), w, h}, "Ride", window.showRide);
    const std::vector<std::string> lighting = {"Basic", "Sun"};
    int lit = window.sunLit ? 1 : 0;
    if (gui.cycle({left, top + 3 * (h + gap), w, h}, "Lighting", lighting, lit))
        window.sunLit = lit == 1;
    gui.toggle({right, top + 3 * (h + gap), w, h}, "Time Passes", window.timePasses);
    gui.toggle({left, top + 4 * (h + gap), w, h}, "Water", window.water);
    gui.toggle({right, top + 4 * (h + gap), w, h}, "Rain", window.rain);
    std::vector<std::string> waves;
    for (int i = 0; i < WaterWaves::kModels; ++i)
        waves.push_back(WaterWaves::name(WaterWaves::fromIndex(i)));
    int model = static_cast<int>(window.waves);
    if (gui.cycle({left, top + 5 * (h + gap), w, h}, "Waves", waves, model))
        window.waves = WaterWaves::fromIndex(model);
    // (the button is under the mouse: the stone lands in the middle)
    if (gui.button({right, top + 5 * (h + gap), w, h}, "Drop a Stone"))
    {
        window.stone = true;
        window.mouseX = window.mouseY = -1.0;
    }
    gui.toggle({left, top + 6 * (h + gap), w, h}, "Bloom", window.bloom);
    gui.toggle({right, top + 6 * (h + gap), w, h}, "SSAO", window.ssao);
    // (bottom right, where the checks look for it)
    if (gui.button({right, top + 7 * (h + gap), w, h}, "Back to OpenGL"))
        window.escape = true;
}

// B: a stone where the mouse (in pixels) meets the sea, or in the middle of
// the picture when it is not over the window, as the program drops one
// (TrainView::dropStone: the line of sight through that pixel).
void dropStone(Window &window, const float viewProjection[16], int pixelWidth, int pixelHeight)
{
    float inverse[16];
    if (pixelWidth <= 0 || pixelHeight <= 0 || !invert(viewProjection, inverse))
        return;
    const bool over = window.mouseX >= 0.0 && window.mouseY >= 0.0;
    const double nx = over ? 2.0 * window.mouseX / pixelWidth - 1.0 : 0.0;
    const double ny = over ? 1.0 - 2.0 * window.mouseY / pixelHeight : 0.0;
    // the pixel at the near and the far plane (OpenGL's depth, -1 to 1)
    double ends[2][3];
    for (int e = 0; e < 2; ++e)
    {
        const double clip[4] = {nx, ny, e == 0 ? -1.0 : 1.0, 1.0};
        double p[4] = {0.0, 0.0, 0.0, 0.0};
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                p[r] += static_cast<double>(inverse[c * 4 + r]) * clip[c];
        for (int k = 0; k < 3; ++k)
            ends[e][k] = p[3] != 0.0 ? p[k] / p[3] : 0.0;
    }
    const double direction[3] = {ends[1][0] - ends[0][0], ends[1][1] - ends[0][1],
                                 ends[1][2] - ends[0][2]};
    float x = 0.0f, z = 0.0f;
    if (WaterWaves::hitWater(ends[0], direction, OceanWorld::waterLevel(), x, z))
        window.sea.addDrop(WaterWaves::stone(x, z));
}

// How far along the track (its arc length from u = 0) parameter u is.
float distanceAt(const TrackArcTable &arcs, float u)
{
    const std::vector<TrackArcSample> &samples = arcs.samples();
    for (size_t i = 1; i < samples.size(); ++i)
        if (samples[i].u >= u)
        {
            const TrackArcSample &a = samples[i - 1], &b = samples[i];
            const float t = b.u > a.u ? (u - a.u) / (b.u - a.u) : 0.0f;
            return a.distance + t * (b.distance - a.distance);
        }
    return 0.0f;
}

// The Grand Tour, as its button in the program sets it: its points, the
// B-spline, the train where the ride comes ashore. The track's mesh onto
// the card; false only when VulkanRide cannot start (a track that cannot
// go onto the card leaves rideStatus saying why).
bool startRide(Window &window, std::string &error)
{
    if (!window.ride.start(window.renderer, error, window.sun.started() ? &window.sun : nullptr))
        return false;
    const std::vector<float> xyz = OceanWorld::demoTrack();
    window.track.points.clear();
    for (size_t i = 0; i + 2 < xyz.size(); i += 3)
        window.track.points.push_back(ControlPoint(Pnt3f(xyz[i], xyz[i + 1], xyz[i + 2])));
    TrackMesh mesh;
    mesh.update(window.track, kRideSpline);
    std::string trackError;
    if (!window.ride.setTrack(mesh, trackError))
        window.rideStatus = "No track: " + trackError;
    window.arcs.build(window.track, kRideSpline, 64);
    window.travelled = distanceAt(window.arcs, static_cast<float>(OceanWorld::landStart()) - 1.3f);
    return true;
}

// The camera riding the train, as TrainView's Train camera: above the
// front of the first cart, looking along the track, tipped down a little.
void trainCamera(const CTrack &track, float aspect, float projection[16], float view[16],
                 float eyeOut[3], float lookOut[3])
{
    const Pnt3f position = track.evaluatePosition(track.trainU, kRideSpline);
    const Pnt3f forward = track.evaluateTangent(track.trainU, kRideSpline);
    Pnt3f side, up;
    makeTrackFrame(forward, side, up);
    const Pnt3f eye = position + up * 3.0f + forward * 3.0f;
    const Pnt3f target = eye + forward * 15.0f + up * -3.6f;
    const float from[3] = {eye.x, eye.y, eye.z};
    const float at[3] = {target.x, target.y, target.z};
    const float riderUp[3] = {up.x, up.y, up.z};
    perspective(kTrainFieldOfView, aspect, 0.5f, 3000.0f, projection);
    lookAt(from, at, riderUp, view);
    for (int k = 0; k < 3; ++k)
    {
        eyeOut[k] = from[k];
        lookOut[k] = at[k] - from[k];
    }
}

// Step 7: the sun's frame, as TrainView fills it for OpenGL (Lighting on,
// the headlight on as TrainView has it by default, step 10a): the hour, the
// casters' box (the island and the track), the shadow maps centred a
// little ahead of the camera, and the train for the coarse map. With the
// sea (step 8a) as renderAdvancedFrame() adds to it: the water's height,
// the camera above or below it; HDR colour whenever the sea's pictures are
// drawn (`post`: with Water, Bloom or SSAO on, step 9b).
LightingFrame sunFrame(const Window &window, bool island, bool riding, bool sea, bool post,
                       float seconds, const float eye[3], const float look[3])
{
    LightingFrame frame;
    frame.timeOfDay = window.hour;
    frame.shadows = true;
    frame.headlight = true;
    frame.time = seconds;
    // step 8e: the rain greys the sky, the light and the haze (SunLight::
    // plan), and the sea takes it from there; step 9b: the wet ground darkens
    // and turns glossy (sun.frag), and is mirrored over (VulkanSea)
    frame.rain = window.weather.rain;
    frame.wetness = window.weather.wetness;
    // step 10c: the special materials, as TrainView has them by default
    // (Reflections Screen: traced on screen by the sea's pass, step 10d;
    // without the sea's pictures, or under the water, the sky)
    frame.materials = &window.materials;
    frame.materialReflections = static_cast<int>(Materials::Reflections::Screen);
    // What casts a shadow now: the island once it is on the card, the
    // track and the train while they are shown (R).
    const bool islandIn = island && window.terrain.uploaded();
    const bool rideIn = riding && window.showRide;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    if (island)
        LandWorld::shadowBounds(lo, hi);
    // step 8c: with the sea, the sea floor's too (the islet, ruins and
    // wreck), as TrainView adds them with Water on
    const bool seaFloorIn = sea && window.seaFloor.uploaded();
    if (seaFloorIn)
    {
        float seaLo[3], seaHi[3];
        OceanWorld::shadowBounds(seaLo, seaHi);
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = (std::min)(lo[k], seaLo[k]);
            hi[k] = (std::max)(hi[k], seaHi[k]);
        }
    }
    if (rideIn)
        for (const ControlPoint &point : window.track.points)
        {
            const float c[3] = {point.pos.x, point.pos.y, point.pos.z};
            for (int k = 0; k < 3; ++k)
            {
                lo[k] = (std::min)(lo[k], c[k] - 6.0f);
                hi[k] = (std::max)(hi[k], c[k] + 6.0f);
            }
        }
    for (int k = 0; k < 3; ++k)
        if (lo[k] <= hi[k])
        {
            frame.casterMin[k] = lo[k];
            frame.casterMax[k] = hi[k];
        }
    // Their fingerprint: the coarse map is drawn again when the island
    // arrives or the ride is shown or hidden, even with the time stopped.
    frame.staticSceneKey = 4u | (seaFloorIn ? 8u : 0u) | (islandIn ? 2u : 0u) | (rideIn ? 1u : 0u);
    float length = std::sqrt(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
    length = length > 0.0f ? length : 1.0f;
    frame.hasFocus = true;
    for (int k = 0; k < 3; ++k)
        frame.focus[k] = eye[k] + look[k] / length * kShadowReach * 0.55f;
    frame.hasTrain = rideIn &&
                     TrainModel::shadowSphere(window.track, kRideSpline, frame.trainCenter,
                                              frame.trainRadius, frame.trainKey) &&
                     TrainModel::pose(window.track, kRideSpline, frame.trainPosition,
                                      frame.trainForward, frame.trainUp);
    if (sea)
    {
        frame.waterLevel = OceanWorld::waterLevel();
        frame.cameraUnderwater = eye[1] < frame.waterLevel;
    }
    frame.hdr = post;
    return frame;
}
} // namespace

int tuneClears(int clears, double targetMs, double gpuMs, int measuredClears)
{
    if (targetMs <= 0.0)
        return 0;
    if (clears <= 0 || gpuMs <= 0.0)
        return clears > 0 ? clears : kFirstClears; // nothing to go on yet
    // The time is of a frame a few frames ago, which may have had other
    // clears than now (G was just pressed): divide by its own count, plus
    // the one clear every frame has.
    const double perClear = gpuMs / (measuredClears + 1);
    const double wanted = targetMs / perClear - 1.0;
    // at most double or half each frame, so one odd frame cannot swing it
    const double next = std::clamp(wanted, 0.5 * clears, 2.0 * clears);
    return static_cast<int>(std::clamp(next, 1.0, static_cast<double>(kMostClears)));
}

std::string clockText(float hour)
{
    int minutes = static_cast<int>(std::fmod(hour, 24.0f) * 60.0f + 0.5f) % (24 * 60);
    if (minutes < 0)
        minutes += 24 * 60;
    char text[8];
    std::snprintf(text, sizeof(text), "%02d:%02d", minutes / 60, minutes % 60);
    return text;
}

Result run(const Settings &settings)
{
    Result result;
    // volk finds the Vulkan loader; GLFW is told to use the same one,
    // rather than opening it a second time on its own.
    if (volkInitialize() != VK_SUCCESS)
    {
        result.error = "the Vulkan loader (vulkan-1.dll / libvulkan.so.1) was not found";
        return result;
    }
    glfwSetErrorCallback(reportGlfwError);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
    {
        result.error = "the window system could not be started (GLFW)";
        return result;
    }
    if (!glfwVulkanSupported())
    {
        result.error = "GLFW cannot show Vulkan in a window here";
        glfwTerminate();
        return result;
    }
    // No OpenGL context: Vulkan draws into the window through a surface.
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    GLFWwindow *glfwWindow = glfwCreateWindow(
        kStartWidth, kStartHeight, "Train and Roller Coaster (Vulkan preview)", nullptr, nullptr);
    if (!glfwWindow)
    {
        result.error = "no window could be made";
        glfwTerminate();
        return result;
    }
    // (on the heap: the renderer, the sun, the sea and the rest are too big
    // for run()'s stack frame, MSVC /analyze C6262)
    const std::unique_ptr<Window> owned = std::make_unique<Window>();
    Window &window = *owned;
    window.framesInFlight = settings.framesInFlight;
    window.cpuWorkMs = settings.cpuWorkMs;
    window.gpuWorkMs = settings.gpuWorkMs;
    window.showInterface = settings.showInterface;
    window.vsync = settings.vsync;
    window.trainCamera = settings.trainCamera;
    if (settings.frames == 0)
        window.materials.loadFile(); // (the checks keep the defaults, as main's automated runs)
    window.renderer.setFramesInFlight(window.framesInFlight);
    window.renderer.setVsync(window.vsync);
    glfwSetWindowUserPointer(glfwWindow, &window);
    glfwSetKeyCallback(glfwWindow, onKey);
    glfwSetFramebufferSizeCallback(glfwWindow, onResize);
    // A run of a set number of frames (--doctor, the checks) ignores the
    // mouse: a pointer resting over a button on a real desktop would
    // otherwise light it up in the frame a check reads back.
    if (settings.frames == 0)
    {
        glfwSetCursorPosCallback(glfwWindow, onCursor);
        glfwSetMouseButtonCallback(glfwWindow, onButton);
    }

    double runStart = glfwGetTime();
    window.sunLit = settings.sun;
    window.timePasses = settings.timePasses;
    window.hour = settings.startHour;
    // The sun goes first: the terrain and the ride make pipelines with its
    // set and its maps' format. Without it they keep the fixed lights. The
    // sea after it, as it is lit by it (and without it there is none).
    window.water = settings.water;
    window.waves = settings.waves;
    window.rain = settings.rain;
    window.stone = settings.stone;
    auto startSun = [&]() {
        std::string error;
        if ((settings.island || settings.ride) && !window.sun.start(window.renderer, error))
            window.sunStatus = "No sun: " + error;
        error.clear();
        // step 8d: the bubbles rise from the sea floor's vents (as OpenGL's)
        window.sea.setBubbleSources(OceanWorld::bubbleSources());
        if (window.sun.started() && !window.sea.start(window.renderer, window.sun, error))
            window.seaStatus = "No sea: " + error;
        return true;
    };
    // Step 8c: the sea floor goes with the sea, so it is started (its
    // pictures, its life) and built only once the sea is first shown: not
    // at all with the water off or Lighting: Basic.
    auto seaFloorWanted = [&]() {
        return settings.seaFloor && window.sea.started() && window.water && window.sunLit;
    };
    auto startSeaFloor = [&]() {
        window.seaFloorTried = true;
        std::vector<VulkanTerrain::Picture> pictures;
        for (OceanWorld::Picture &picture : window.ocean.pictures())
            pictures.push_back({std::move(picture.pixels), picture.repeat});
        std::string error;
        window.seaFloorStarted =
            window.seaFloor.start(window.renderer, error, &window.sun, std::move(pictures)) &&
            window.life.start(window.renderer, window.sun, error);
        if (!window.seaFloorStarted)
        {
            window.seaFloor.stop(); // what did start, let go of again
            window.life.stop();
            window.seaFloorError = "No sea floor: " + error;
            window.seaFloorDone = true;
        }
    };
    // The frames counted (and the one read back) wait for what is being
    // built: the island, and while the sea is shown the sea floor.
    auto built = [&]() {
        return (!settings.island || window.islandDone) &&
               (!seaFloorWanted() || window.seaFloorDone);
    };
    if (window.renderer.start(glfwWindow, result.error) &&
        window.gui.start(window.renderer, result.error) && startSun() &&
        (!settings.island || window.terrain.start(window.renderer, result.error,
                                                  window.sun.started() ? &window.sun : nullptr)) &&
        (!settings.ride || startRide(window, result.error)) &&
        (!settings.island || !settings.ride ||
         window.trestles.start(window.renderer, result.error,
                               window.sun.started() ? &window.sun : nullptr)) &&
        (!settings.island || window.movers.start(window.renderer, result.error,
                                                 window.sun.started() ? &window.sun : nullptr,
                                                 movingPictures(window.world))))
    {
        result.end = End::Closed;
        const double start = glfwGetTime();
        runStart = start;
        double titleAt = start;
        uint64_t titleFrames = 0;
        // sums over the title's half second, shown as averages
        double gpuSum = 0.0, prepareSum = 0.0, fenceSum = 0.0, acquireSum = 0.0;
        int gpuCount = 0;
        int drawn = 0;
        double halfAt = start;  // when the second half of `frames` began
        double recordSum = 0.0; // Info::recordMs over the second half
        double lastNow = start;
        while (!glfwWindowShouldClose(glfwWindow))
        {
            glfwPollEvents();
            if (window.escape)
            {
                result.end = End::OpenGL;
                break;
            }
            // Minimised: nothing to show, so wait for the window to come back.
            if (glfwGetWindowAttrib(glfwWindow, GLFW_ICONIFIED))
            {
                glfwWaitEvents();
                continue;
            }
            if (window.changed)
            {
                window.changed = false;
                if (window.framesInFlight != window.renderer.info().framesInFlight)
                    window.renderer.setFramesInFlight(window.framesInFlight);
                window.renderer.setVsync(window.vsync);
            }
            const double now = glfwGetTime();
            const float dt = static_cast<float>(std::clamp(now - lastNow, 0.0, 0.25));
            lastNow = now;
            if (window.timePasses)
                window.hour = std::fmod(window.hour + dt * settings.hoursPerSecond, 24.0f);
            const float hour = window.hour;
            float rgba[4] = {0.5f, 0.5f, 0.5f, 1.0f};
            if (settings.skyColor)
                settings.skyColor(hour, rgba);
            // Made-up work (C and G): the processor's inside drawFrame, after
            // the fence, where it can overlap the card only with 2 or more
            // frames in flight.
            VulkanRenderer::Workload work;
            work.recordMs = window.cpuWorkMs;
            work.extraClears = window.clears;
            // The interface for this frame, laid out for the window's size
            // now; a click on it changes a setting for the next frame.
            int pixelWidth = 0, pixelHeight = 0;
            glfwGetFramebufferSize(glfwWindow, &pixelWidth, &pixelHeight);
            // The island: handed over by the building thread a little each
            // frame (so the window keeps drawing), then copied to the card
            // in one go.
            if (settings.island && !window.islandDone)
            {
                if (window.world.takePacked(false, 0.004f, window.packed))
                {
                    std::string error;
                    window.islandStatus.clear();
                    if (!window.terrain.upload(window.packed, error))
                        window.islandStatus = "No island: " + error;
                    std::vector<LandWorld::PackedChunk>().swap(window.packed);
                    // step 10a: the track's trestles stand on its grid,
                    // so they are worked out before it is let go of
                    // (a failure kept after the island's own, if any)
                    std::vector<LandWorld::PackedChunk> trestles(1);
                    if (settings.ride &&
                        window.world.supportsPacked(pathEveryUnit(window.track, kRideSpline),
                                                    trestles[0]) &&
                        !window.trestles.upload(trestles, error) && window.islandStatus.empty())
                        window.islandStatus = "No trestles: " + error;
                    // step 10b: what moves keeps what it needs of the island
                    window.moving = window.world.moving();
                    window.world.unload(false); // its blocks are on the card now
                    window.islandDone = true;
                }
                else
                {
                    char text[64];
                    std::snprintf(text, sizeof(text), "Building the island %.0f%%",
                                  100.0f * window.world.progress(false));
                    window.islandStatus = text;
                }
            }
            // Step 8c: the sea floor, the same way once its thread is done
            // (while the sea is shown).
            if (seaFloorWanted() && !window.seaFloorTried)
                startSeaFloor();
            if (seaFloorWanted() && window.seaFloorStarted && !window.seaFloorDone)
            {
                std::vector<BlockMesh::PackedChunk> packed;
                if (window.ocean.takePacked(packed))
                {
                    std::string error;
                    window.seaFloorStatus.clear();
                    if (!window.seaFloor.upload(packed, error))
                        window.seaFloorError = "No sea floor: " + error;
                    window.ocean.unload(); // its blocks are on the card now
                    window.seaFloorDone = true;
                }
                else
                {
                    char text[64];
                    std::snprintf(text, sizeof(text), "Building the sea floor %.0f%%",
                                  100.0f * window.ocean.progress());
                    window.seaFloorStatus = text;
                }
            }
            // The train goes on by how long the last frame took (not more
            // than a quarter of a second: a dragged window, a breakpoint).
            const float aspect =
                pixelHeight > 0 ? static_cast<float>(pixelWidth) / pixelHeight : 1.0f;
            const bool riding = settings.ride && window.track.points.size() >= 4;
            if (riding)
            {
                const float length = window.arcs.totalLength();
                window.travelled = std::fmod(window.travelled + kRideSpeed * dt, length);
                window.track.trainU = window.arcs.parameterAtDistance(window.travelled);
                TrainModel::parts(window.track, kRideSpline, static_cast<float>(now - start),
                                  window.parts);
                window.ride.setTrain(window.parts);
            }
            float projection[16], view[16], viewProjection[16];
            float eye[3], look[3]; // where the camera is and which way it looks
            if (riding && window.trainCamera)
                trainCamera(window.track, aspect, projection, view, eye, look);
            else
            {
                // Round the island like the block game's title screen: from
                // above its shore, looking at its middle (the Top view's).
                const float low = -WorldShape::kIslandReach;
                const float high = WorldShape::kNorthEastX + WorldShape::kNorthEastRadius + 20.0f;
                const float middle = (low + high) * 0.5f, span = high - low;
                const float turn =
                    static_cast<float>(std::fmod(now - start, kTurnSeconds) / kTurnSeconds) *
                    6.2831853f;
                const float centre[3] = {middle, 10.0f, -middle};
                eye[0] = middle + 0.8f * span * std::cos(turn);
                eye[1] = 0.3f * span;
                eye[2] = -middle + 0.8f * span * std::sin(turn);
                for (int k = 0; k < 3; ++k)
                    look[k] = centre[k] - eye[k];
                const float up[3] = {0.0f, 1.0f, 0.0f};
                perspective(60.0f, aspect, 1.0f, 4.0f * span, projection);
                lookAt(eye, centre, up, view);
            }
            multiply(projection, view, viewProjection);
            if (window.terrain.uploaded())
                window.terrain.set(viewProjection, BlockMesh::basicLights(false));
            if (window.trestles.uploaded())
                window.trestles.set(viewProjection, BlockMesh::basicLights(false));
            window.ride.set(viewProjection, BlockMesh::basicLights(false));
            window.sun.setOn(window.sunLit);
            window.sea.setOn(window.water);
            window.sea.setBloom(window.bloom);
            window.sea.setSsao(window.ssao);
            window.sea.setWaves(window.waves);
            // the sea's pictures (with Water, Bloom or SSAO: step 9b), and
            // the sea in them; both need the sun
            const bool post = window.sea.on();
            const bool sea = window.sea.water();
            if (sea && window.stone)
            {
                dropStone(window, viewProjection, pixelWidth, pixelHeight);
                window.stone = false;
            }
            const float runSeconds =
                settings.frameSeconds > 0.0
                    ? static_cast<float>(static_cast<double>(window.renderer.info().frames) *
                                         settings.frameSeconds)
                    : static_cast<float>(now - start);
            // Step 8e: the rain sets in and stops over 2 seconds, the ground
            // gets wet over 6 and dries over 25 (SunLight::Weather, as
            // TrainView::fillLightingFrame), on the run's clock (the checks'
            // fixed one too); with the wave equation, the train where it
            // runs through the sea and the rain's drops round the camera
            // stir its grid (TrainView::stirWater).
            window.weather.advance(window.rain, runSeconds);
            if (sea)
            {
                std::vector<float> vehicles;
                if (riding && window.showRide && WaterWaves::usesGrid(window.waves))
                    TrainModel::vehiclePositions(window.track, kRideSpline, vehicles);
                const float camera[2] = {eye[0], eye[2]};
                std::vector<WaterWaves::Drop> drops;
                window.stir.update(runSeconds, window.waves, vehicles, OceanWorld::waterLevel(),
                                   window.weather.rain, camera, drops);
                for (const WaterWaves::Drop &drop : drops)
                    window.sea.addDrop(drop);
                window.drops += static_cast<int>(drops.size());
            }
            if (window.sun.on())
                window.sun.set(
                    sunFrame(window, settings.island, riding, sea, post, runSeconds, eye, look),
                    eye);
            if (post)
                window.sea.set(projection, view, OceanWorld::waterLevel(), runSeconds);
            if (window.seaFloor.uploaded())
                window.seaFloor.set(viewProjection, BlockMesh::basicLights(false));
            window.life.set(runSeconds);
            // Step 10b: where the moving things are now, on the run's clock
            // (the checks' fixed one too), as LandWorld::draw is given it
            if (window.moving)
            {
                LandWorld::movingPacked(*window.moving, runSeconds, window.movingNow);
                window.movers.setMoving(window.movingNow);
                window.movers.set(viewProjection, BlockMesh::basicLights(false));
            }
            layOut(window, pixelWidth, pixelHeight);
            window.gui.set(window.screen);
            if (settings.captureFrame > 0 && drawn + 1 == settings.captureFrame && built())
                window.renderer.captureNext();
            // the sun's shadow maps first (VulkanSun::prepare), then the
            // island, the ride in it (the depth buffer sorts them out), then
            // the interface over both. With the sea, it draws the island and
            // the ride itself, into its own pictures (VulkanSea::prepare),
            // and its last pass puts them into the window.
            // Step 8c: with the sea, the sea floor casts shadows after the
            // island and the ride, and is drawn after the island and before
            // the ride, with its life (OpenGL's drawUnderwater()).
            // Step 10a: the trestles with the ride, after the island (as
            // TrainView's drawSupports()).
            // Step 10b: what moves right after the island, as LandWorld::
            // draw() draws it, in the reflection too; it casts no shadow
            // (OpenGL's shadow pass leaves it out).
            VulkanRenderer::Overlay *ride = riding && window.showRide ? &window.ride : nullptr;
            VulkanTerrain *trestles =
                ride && window.trestles.uploaded() ? &window.trestles : nullptr;
            VulkanTerrain *movers = window.movers.uploaded() ? &window.movers : nullptr;
            const bool under = sea && window.seaFloorStarted;
            window.sun.setCasters({&window.terrain, trestles, ride ? &window.ride : nullptr,
                                   under ? &window.seaFloor : nullptr});
            window.sea.setDrawers({&window.terrain, movers, trestles,
                                   under ? &window.seaFloor : nullptr,
                                   under ? &window.life : nullptr, ride ? &window.ride : nullptr});
            const std::vector<VulkanRenderer::Overlay *> overlays =
                post ? std::vector<VulkanRenderer::Overlay *>{&window.sun, &window.sea, &window.gui}
                     : std::vector<VulkanRenderer::Overlay *>{
                           &window.sun, &window.terrain, movers, trestles, ride,
                           // step 10e: the glass and the water on land last,
                           // blended over everything solid (TrainView's order)
                           &window.terrain.seeThrough(), &window.gui};
            if (!window.renderer.drawFrame(rgba, result.error, work, overlays))
            {
                result.end = End::Failed;
                break;
            }
            // With `frames`, they are counted once the island is there, so
            // the checks see it.
            if (built())
                ++drawn;
            if (settings.frames > 0 && drawn > settings.frames / 2)
                recordSum += window.renderer.info().recordMs;
            result.interfaceVertices = window.gui.lastVertexCount();
            result.chunksDrawn = window.terrain.chunksDrawn();
            result.terrainDraws = window.terrain.drawCalls();
            result.rideDraws = ride ? window.ride.drawCalls() : 0;
            result.trestleDraws = trestles ? window.trestles.drawCalls() : 0;
            result.movingDraws = movers ? window.movers.drawCalls() : 0;
            result.movingError = window.movers.movingError();
            result.materialDraws = window.terrain.materialDraws() +
                                   (trestles ? window.trestles.materialDraws() : 0) +
                                   (ride ? window.ride.materialDraws() : 0);
            result.trainParts = ride ? static_cast<int>(window.parts.size()) : 0;
            result.rideError = window.rideStatus;
            result.islandError = window.islandDone ? window.islandStatus : std::string();
            result.sunLit = window.sun.on();
            result.shadowPasses = window.sun.shadowPasses();
            result.shadowDraws = window.sun.shadowDraws();
            result.farMapsDrawn = window.sun.farMapsDrawn();
            result.coarseMap = window.sun.hasCoarseMap();
            result.sunError = window.sunStatus;
            // drawn, not only on (VulkanSea::prepare may have given up)
            result.seaDrawn = sea && window.sea.drew();
            result.seaDraws = sea ? window.sea.sceneDraws() : 0;
            result.seaQuads = sea ? window.sea.seaQuads() : 0;
            result.seaError = !window.seaStatus.empty() ? window.seaStatus : window.sea.error();
            result.waveModel = sea ? window.sea.waves().uniforms().model : 0;
            result.waveSteps = window.sea.waves().stepsTaken();
            result.wavesError = window.sea.waves().error();
            result.heightSource = window.sea.waves().heightSource();
            result.seaFloorChunks = under ? window.seaFloor.chunksDrawn() : 0;
            result.seaFloorDraws = under ? window.seaFloor.drawCalls() : 0;
            result.seaLifeBoxes = under ? window.life.boxesDrawn() : 0;
            result.underwaterPasses = sea ? window.sea.underwaterPasses() : 0;
            result.particlesDrawn = sea ? window.sea.particlesDrawn() : 0;
            result.postDrawn = post && window.sea.drew();
            result.landWaterDraws = post ? window.sea.landWaterDraws() : 0;
            result.bloomPasses = post ? window.sea.bloomPasses() : 0;
            result.godRays = post && window.sea.godRaysDrawn();
            result.murkPasses = post ? window.sea.murkPasses() : 0;
            result.aoPasses = post ? window.sea.aoPasses() : 0;
            result.wetDrawn = post && window.sea.wetDrawn();
            result.rainStreaks = post ? window.sea.rainStreaksDrawn() : 0;
            result.seeThroughDraws =
                post ? window.sea.seeThroughDraws() : window.terrain.windowSeeThroughDraws();
            result.materialPasses = post ? window.sea.materialPasses() : 0;
            result.drops = window.drops;
            result.seaFloorError =
                !window.seaFloorError.empty() ? window.seaFloorError : window.life.error();
            const VulkanRenderer::Info &frame = window.renderer.info();
            window.clears =
                tuneClears(window.clears, window.gpuWorkMs, frame.gpuMs, frame.gpuClears);
            fenceSum += frame.fenceWaitMs;
            acquireSum += frame.acquireWaitMs;
            if (frame.gpuMs >= 0.0)
            {
                gpuSum += frame.gpuMs;
                prepareSum += frame.prepareMs;
                ++gpuCount;
            }
            if (settings.frames > 0)
            {
                if (drawn == settings.frames / 2)
                {
                    halfAt = glfwGetTime();
                    if (settings.resize)
                        glfwSetWindowSize(glfwWindow, kStartWidth / 2, kStartHeight / 2);
                }
                if (drawn >= settings.frames)
                {
                    const double later = glfwGetTime() - halfAt;
                    if (later > 0.0)
                        result.laterFps = (settings.frames - settings.frames / 2) / later;
                    result.recordMs = recordSum / (settings.frames - settings.frames / 2);
                    break;
                }
            }
            if (now - titleAt >= kTitleSeconds || window.stats.empty())
            {
                const VulkanRenderer::Info &info = window.renderer.info();
                const uint64_t frames = info.frames - titleFrames;
                const double perFrame = frames > 0 ? 1.0 / static_cast<double>(frames) : 0.0;
                const double seconds = now - titleAt;
                const double fps = seconds > 0.0 ? static_cast<double>(frames) / seconds : 0.0;
                char gpu[48] = "gpu ?";
                if (gpuCount > 0)
                    std::snprintf(gpu, sizeof(gpu), "gpu %.1f ms (work %.0f ms)", gpuSum / gpuCount,
                                  window.gpuWorkMs);
                // Where a frame's time goes: the processor's made-up work, the
                // card's time, and the processor waiting for the card (fence)
                // and for the screen (acquire).
                char line[9][160];
                // (the very first frame has nothing to average yet)
                char fpsText[16] = "-- fps";
                if (seconds >= kTitleSeconds / 2)
                    std::snprintf(fpsText, sizeof(fpsText), "%.0f fps", fps);
                std::snprintf(line[0], sizeof(line[0]), "Vulkan preview  %s  %s",
                              clockText(hour).c_str(), fpsText);
                std::snprintf(line[1], sizeof(line[1]), "%d in flight  %s  cpu work %.0f ms",
                              info.framesInFlight,
                              window.vsync ? "vsync" : info.presentMode.c_str(), window.cpuWorkMs);
                std::snprintf(line[2], sizeof(line[2]),
                              "%s  waited: fence %.1f ms  acquire %.1f ms", gpu,
                              fenceSum * perFrame, acquireSum * perFrame);
                std::snprintf(line[3], sizeof(line[3]),
                              "%s  1-3 C G V T R L P W N B K O A, F1, Esc: OpenGL",
                              info.gpu.c_str());
                std::snprintf(line[4], sizeof(line[4]),
                              "island: %d of %d chunks, %d draws, %.0f MB of vertices",
                              window.terrain.chunksDrawn(), window.terrain.chunkCount(),
                              window.terrain.drawCalls(),
                              static_cast<double>(window.terrain.vertexBytes()) / (1 << 20));
                std::vector<std::string> stats(line, line + 4);
                if (window.terrain.uploaded())
                    stats.push_back(line[4]);
                if (riding)
                {
                    std::snprintf(line[5], sizeof(line[5]),
                                  "ride: %s, %d draws (%zu train parts), %.0f of %.0f along",
                                  window.showRide ? "shown" : "hidden",
                                  window.showRide ? window.ride.drawCalls() : 0,
                                  window.parts.size(), window.travelled, window.arcs.totalLength());
                    stats.push_back(window.rideStatus.empty() ? line[5] : window.rideStatus);
                }
                // the card's time before the scene (Info::prepareMs): the
                // shadow maps, and with the sea its pictures too, so it is
                // shown on the sea's line then
                char prepareGpu[24] = "gpu ?";
                if (gpuCount > 0)
                    std::snprintf(prepareGpu, sizeof(prepareGpu), "gpu %.1f ms",
                                  prepareSum / gpuCount);
                if (window.sun.on())
                    std::snprintf(line[6], sizeof(line[6]),
                                  "sun: %d shadow maps, %d draws in them%s%s, the far one drawn "
                                  "%d times%s",
                                  window.sun.shadowPasses(), window.sun.shadowDraws(),
                                  post ? "" : ", ", post ? "" : prepareGpu,
                                  window.sun.farMapsDrawn(),
                                  window.timePasses ? "" : " (time stopped)");
                else
                    std::snprintf(line[6], sizeof(line[6]), "lighting: basic (fixed lights)");
                stats.push_back(window.sunStatus.empty() ? line[6] : window.sunStatus);
                if (sea && window.sea.underwater())
                    // step 8d: the shaft map, the shafts, their blur and
                    // the fog are full screen passes; the specks and
                    // bubbles points
                    std::snprintf(line[7], sizeof(line[7]),
                                  "sea: %d quads, %d draws (HDR); under the water %d passes, "
                                  "%d specks and bubbles; shadow maps %s",
                                  window.sea.seaQuads(), window.sea.sceneDraws(),
                                  window.sea.underwaterPasses(), window.sea.particlesDrawn(),
                                  prepareGpu);
                else if (sea)
                    std::snprintf(line[7], sizeof(line[7]),
                                  "sea: %d quads, %d draws in its reflection and scene (HDR), "
                                  "with the shadow maps %s",
                                  window.sea.seaQuads(), window.sea.sceneDraws(), prepareGpu);
                else if (post) // (Water off, Bloom or SSAO on)
                    std::snprintf(line[7], sizeof(line[7]),
                                  "water: off, HDR for the effects (W: Water); with the shadow "
                                  "maps %s",
                                  prepareGpu);
                else
                    std::snprintf(line[7], sizeof(line[7]), "water: %s",
                                  !window.water   ? "off"
                                  : window.sunLit ? "starting"
                                                  : "off (needs Lighting: Sun)");
                if (window.sun.started())
                    stats.push_back(!window.seaStatus.empty()     ? window.seaStatus
                                    : !window.sea.error().empty() ? window.sea.error()
                                                                  : std::string(line[7]));
                // step 8c: the sea floor and its life
                if (sea && window.seaFloorTried)
                {
                    char floorLine[160];
                    std::snprintf(floorLine, sizeof(floorLine),
                                  "sea floor: %d of %d chunks, %d draws; sea life: %d boxes in "
                                  "one draw",
                                  window.seaFloor.chunksDrawn(), window.seaFloor.chunkCount(),
                                  window.seaFloor.drawCalls(), window.life.boxesDrawn());
                    stats.push_back(!window.seaFloorError.empty()    ? window.seaFloorError
                                    : !window.life.error().empty()   ? window.life.error()
                                    : !window.seaFloorStatus.empty() ? window.seaFloorStatus
                                                                     : std::string(floorLine));
                }
                // steps 9a and 9b: the passes after the scene
                if (post)
                {
                    char postLine[160];
                    std::snprintf(
                        postLine, sizeof(postLine),
                        "after the scene: SSAO %d passes%s; bloom %d passes%s, night "
                        "glow %d (A: SSAO, O: Bloom)",
                        window.sea.aoPasses(), window.sea.wetDrawn() ? ", wet ground" : "",
                        window.sea.bloomPasses(), window.sea.godRaysDrawn() ? " + god rays" : "",
                        window.sea.murkPasses());
                    stats.push_back(postLine);
                }
                // step 8e: the water on land
                if (post)
                {
                    char landLine[128];
                    std::snprintf(landLine, sizeof(landLine),
                                  "water on land: %d draws; glass %d draws; rain %d streaks",
                                  window.sea.landWaterDraws(), window.sea.seeThroughDraws(),
                                  window.sea.rainStreaksDrawn());
                    stats.push_back(landLine);
                }
                // step 8b: the waves, and how the wave equation is going
                if (sea)
                {
                    const VulkanWaves &waves = window.sea.waves();
                    if (!waves.error().empty())
                        std::snprintf(line[8], sizeof(line[8]), "waves: %s", waves.error().c_str());
                    else if (WaterWaves::usesGrid(window.waves))
                        std::snprintf(line[8], sizeof(line[8]),
                                      "waves: %s, %d steps, %d compute passes in the "
                                      "last frame, %d drops (B a stone, K rain)",
                                      WaterWaves::name(window.waves), waves.stepsTaken(),
                                      waves.dispatches(), window.drops);
                    else if (window.waves == WaveModel::HeightMap)
                    {
                        // the file's name (the whole path runs off the screen)
                        const std::string &source = waves.heightSource();
                        const size_t slash = source.find_last_of("/\\");
                        std::snprintf(line[8], sizeof(line[8]), "waves: Height Map, from %s",
                                      source.c_str() +
                                          (slash == std::string::npos ? 0 : slash + 1));
                    }
                    else
                        std::snprintf(line[8], sizeof(line[8]), "waves: Gerstner (N: others)");
                    stats.push_back(line[8]);
                }
                window.stats = stats;
                char title[384];
                std::snprintf(title, sizeof(title), "%s  |  %s  |  %s  |  %s", line[0], line[1],
                              line[2], line[3]);
                glfwSetWindowTitle(glfwWindow, title);
                titleAt = now;
                titleFrames = info.frames;
                gpuSum = prepareSum = fenceSum = acquireSum = 0.0;
                gpuCount = 0;
            }
        }
    }
    result.seconds = glfwGetTime() - runStart;
    result.info = window.renderer.info();
    window.renderer.captured(result.captured, result.capturedWidth, result.capturedHeight);
    glfwGetFramebufferSize(glfwWindow, &result.windowWidth, &result.windowHeight);
    window.sea.stop(); // before the renderer: their objects belong to the device
    window.life.stop();
    window.seaFloor.stop();
    window.ride.stop();
    window.trestles.stop();
    window.movers.stop();
    window.terrain.stop();
    window.sun.stop(); // after the two that draw into its maps
    window.gui.stop();
    window.renderer.stop();
    glfwDestroyWindow(glfwWindow);
    glfwTerminate();
    return result;
}
} // namespace VulkanPreview
