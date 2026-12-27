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
#include "VulkanScene.h"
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
    // the world (steps 5 to 10e): the island, the ride, the sun, the sea
    VulkanScene scene;
    // the special materials' numbers (step 10c): data/materials.txt's, as
    // the program's window has them, or the defaults in a run of set frames
    Materials::Table materials;
    CTrack track;           // the Grand Tour's
    TrackArcTable arcs;     // how far along it the train is -> its parameter
    float travelled = 0.0f; // ... this far
    std::vector<TrainModel::Part> parts;
    VulkanGui gui;   // draws `screen` with Vulkan (step 4)
    ui::Gui screen;  // the settings screen, laid out each frame
    GlfwInput input; // GLFW's mouse events as the Gui takes them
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
    bool bloom = true;                     // O: Video Settings > Bloom, with the god rays (step 9a)
    bool ssao = true;                      // A: Video Settings > SSAO (step 9b)
    // how hard it rains and how wet the ground is, eased on the run's
    // clock as TrainView's (SunLight::Weather)
    SunLight::Weather weather;
    double mouseX = -1.0, mouseY = -1.0; // in pixels; negative: not over the window
    float hour = 6.0f;                   // the time of day now
    bool changed = false; // a setting changed: the renderer takes it before the next frame
    // The numbers the title and the screen show, every kTitleSeconds.
    std::vector<std::string> stats;
};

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
    const VulkanScene &scene = window.scene;
    if (!scene.islandStatus().empty() || (seaShown && !scene.seaFloorStatus().empty()))
        gui.text(gui.width() / 2, gui.height() / 3,
                 !scene.islandStatus().empty() ? scene.islandStatus() : scene.seaFloorStatus(),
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
// B-spline, the train where the ride comes ashore; its mesh onto the card
// (VulkanScene::rideStatus says why when it cannot go).
void startRide(Window &window)
{
    const std::vector<float> xyz = OceanWorld::demoTrack();
    window.track.points.clear();
    for (size_t i = 0; i + 2 < xyz.size(); i += 3)
        window.track.points.push_back(ControlPoint(Pnt3f(xyz[i], xyz[i + 1], xyz[i + 2])));
    window.scene.setTrack(window.track, kRideSpline);
    window.arcs.build(window.track, kRideSpline, 64);
    window.travelled = distanceAt(window.arcs, static_cast<float>(OceanWorld::landStart()) - 1.3f);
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
    perspective(kTrainFieldOfView, aspect, 0.5f, kFarPlane, projection);
    lookAt(from, at, riderUp, view);
    for (int k = 0; k < 3; ++k)
    {
        eyeOut[k] = from[k];
        lookOut[k] = at[k] - from[k];
    }
}

// The numbers averaged between two refreshes of the title, and those lines.
class Numbers
{
  public:
    explicit Numbers(double now) : m_since(now)
    {
    }
    void add(const VulkanRenderer::Info &frame);
    bool due(double now) const
    {
        return now - m_since >= kTitleSeconds;
    }
    // Frames, waits, the card: what the title shows.
    std::vector<std::string> lines(const Window &window, double now) const;
    // The card's time before the scene (Info::prepareMs): the shadow maps,
    // and with the sea its pictures too, so it is shown on the sea's line then.
    std::string prepare() const;
    void restart(double now, uint64_t frames);

  private:
    double m_since;
    uint64_t m_framesThen = 0;
    double m_gpu = 0.0, m_prepare = 0.0, m_fence = 0.0, m_acquire = 0.0; // sums
    int m_gpuCount = 0;
};

void Numbers::add(const VulkanRenderer::Info &frame)
{
    m_fence += frame.fenceWaitMs;
    m_acquire += frame.acquireWaitMs;
    if (frame.gpuMs >= 0.0)
    {
        m_gpu += frame.gpuMs;
        m_prepare += frame.prepareMs;
        ++m_gpuCount;
    }
}

void Numbers::restart(double now, uint64_t frames)
{
    *this = Numbers(now);
    m_framesThen = frames;
}

std::string Numbers::prepare() const
{
    char text[24] = "gpu ?";
    if (m_gpuCount > 0)
        std::snprintf(text, sizeof(text), "gpu %.1f ms", m_prepare / m_gpuCount);
    return text;
}

// Where a frame's time goes: the processor's made-up work, the card's time,
// and the processor waiting for the card (fence) and for the screen (acquire).
std::vector<std::string> Numbers::lines(const Window &window, double now) const
{
    const VulkanRenderer::Info &info = window.renderer.info();
    const uint64_t frames = info.frames - m_framesThen;
    const double perFrame = frames > 0 ? 1.0 / static_cast<double>(frames) : 0.0;
    const double seconds = now - m_since;
    const double fps = seconds > 0.0 ? static_cast<double>(frames) / seconds : 0.0;
    char gpu[48] = "gpu ?";
    if (m_gpuCount > 0)
        std::snprintf(gpu, sizeof(gpu), "gpu %.1f ms (work %.0f ms)", m_gpu / m_gpuCount,
                      window.gpuWorkMs);
    // (the very first frame has nothing to average yet)
    char fpsText[16] = "-- fps";
    if (seconds >= kTitleSeconds / 2)
        std::snprintf(fpsText, sizeof(fpsText), "%.0f fps", fps);
    char line[4][160];
    std::snprintf(line[0], sizeof(line[0]), "Vulkan preview  %s  %s",
                  clockText(window.hour).c_str(), fpsText);
    std::snprintf(line[1], sizeof(line[1]), "%d in flight  %s  cpu work %.0f ms",
                  info.framesInFlight, window.vsync ? "vsync" : info.presentMode.c_str(),
                  window.cpuWorkMs);
    std::snprintf(line[2], sizeof(line[2]), "%s  waited: fence %.1f ms  acquire %.1f ms", gpu,
                  m_fence * perFrame, m_acquire * perFrame);
    std::snprintf(line[3], sizeof(line[3]), "%s  1-3 C G V T R L P W N B K O A, F1, Esc: OpenGL",
                  info.gpu.c_str());
    return std::vector<std::string>(line, line + 4);
}

// The lines about the scene, each about the last frame drawn (or why there
// is nothing of it).
std::string islandLine(const VulkanTerrain &terrain)
{
    char line[160];
    std::snprintf(line, sizeof(line), "island: %d of %d chunks, %d draws, %.0f MB of vertices",
                  terrain.chunksDrawn(), terrain.chunkCount(), terrain.drawCalls(),
                  static_cast<double>(terrain.vertexBytes()) / (1 << 20));
    return line;
}

std::string rideLine(const Window &window)
{
    if (!window.scene.rideStatus().empty())
        return window.scene.rideStatus();
    char line[160];
    std::snprintf(line, sizeof(line), "ride: %s, %d draws (%zu train parts), %.0f of %.0f along",
                  window.showRide ? "shown" : "hidden",
                  window.showRide ? window.scene.ride().drawCalls() : 0, window.parts.size(),
                  window.travelled, window.arcs.totalLength());
    return line;
}

std::string sunLine(const Window &window, const std::string &prepare)
{
    const VulkanScene &scene = window.scene;
    if (!scene.sunStatus().empty())
        return scene.sunStatus();
    if (!scene.sun().on())
        return "lighting: basic (fixed lights)";
    char line[160];
    std::snprintf(line, sizeof(line),
                  "sun: %d shadow maps, %d draws in them%s%s, the far one drawn %d times%s",
                  scene.sun().shadowPasses(), scene.sun().shadowDraws(), scene.post() ? "" : ", ",
                  scene.post() ? "" : prepare.c_str(), scene.sun().farMapsDrawn(),
                  window.timePasses ? "" : " (time stopped)");
    return line;
}

std::string seaLine(const Window &window, const std::string &prepare)
{
    const VulkanScene &scene = window.scene;
    const VulkanSea &sea = scene.sea();
    if (!scene.seaStatus().empty())
        return scene.seaStatus();
    if (!sea.error().empty())
        return sea.error();
    char line[160];
    if (scene.seaShown() && sea.underwater())
        // step 8d: the shaft map, the shafts, their blur and the fog are
        // full screen passes; the specks and bubbles points
        std::snprintf(line, sizeof(line),
                      "sea: %d quads, %d draws (HDR); under the water %d passes, "
                      "%d specks and bubbles; shadow maps %s",
                      sea.seaQuads(), sea.sceneDraws(), sea.underwaterPasses(),
                      sea.particlesDrawn(), prepare.c_str());
    else if (scene.seaShown())
        std::snprintf(line, sizeof(line),
                      "sea: %d quads, %d draws in its reflection and scene (HDR), "
                      "with the shadow maps %s",
                      sea.seaQuads(), sea.sceneDraws(), prepare.c_str());
    else if (scene.post()) // (Water off, Bloom or SSAO on)
        std::snprintf(line, sizeof(line),
                      "water: off, HDR for the effects (W: Water); with the shadow maps %s",
                      prepare.c_str());
    else
        std::snprintf(line, sizeof(line), "water: %s",
                      !window.water   ? "off"
                      : window.sunLit ? "starting"
                                      : "off (needs Lighting: Sun)");
    return line;
}

// step 8c: the sea floor and its life
std::string seaFloorLine(const VulkanScene &scene)
{
    if (!scene.seaFloorError().empty())
        return scene.seaFloorError();
    if (!scene.life().error().empty())
        return scene.life().error();
    if (!scene.seaFloorStatus().empty())
        return scene.seaFloorStatus();
    char line[160];
    std::snprintf(line, sizeof(line),
                  "sea floor: %d of %d chunks, %d draws; sea life: %d boxes in one draw",
                  scene.seaFloor().chunksDrawn(), scene.seaFloor().chunkCount(),
                  scene.seaFloor().drawCalls(), scene.life().boxesDrawn());
    return line;
}

// steps 9a and 9b: the passes after the scene
std::string effectsLine(const VulkanSea &sea)
{
    char line[160];
    std::snprintf(line, sizeof(line),
                  "after the scene: SSAO %d passes%s; bloom %d passes%s, night "
                  "glow %d (A: SSAO, O: Bloom)",
                  sea.aoPasses(), sea.wetDrawn() ? ", wet ground" : "", sea.bloomPasses(),
                  sea.godRaysDrawn() ? " + god rays" : "", sea.murkPasses());
    return line;
}

// step 8e: the water on land
std::string landWaterLine(const VulkanSea &sea)
{
    char line[128];
    std::snprintf(line, sizeof(line), "water on land: %d draws; glass %d draws; rain %d streaks",
                  sea.landWaterDraws(), sea.seeThroughDraws(), sea.rainStreaksDrawn());
    return line;
}

// step 8b: the waves, and how the wave equation is going
std::string wavesLine(const Window &window)
{
    const VulkanWaves &waves = window.scene.sea().waves();
    char line[160];
    if (!waves.error().empty())
        std::snprintf(line, sizeof(line), "waves: %s", waves.error().c_str());
    else if (WaterWaves::usesGrid(window.waves))
        std::snprintf(line, sizeof(line),
                      "waves: %s, %d steps, %d compute passes in the last frame, %d drops "
                      "(B a stone, K rain)",
                      WaterWaves::name(window.waves), waves.stepsTaken(), waves.dispatches(),
                      window.scene.drops());
    else if (window.waves == WaveModel::HeightMap)
    {
        // the file's name (the whole path runs off the screen)
        const std::string &source = waves.heightSource();
        const size_t slash = source.find_last_of("/\\");
        std::snprintf(line, sizeof(line), "waves: Height Map, from %s",
                      source.c_str() + (slash == std::string::npos ? 0 : slash + 1));
    }
    else
        std::snprintf(line, sizeof(line), "waves: Gerstner (N: others)");
    return line;
}

// The title's and the screen's numbers, new (every kTitleSeconds).
void showNumbers(Window &window, GLFWwindow *glfwWindow, bool riding, const Numbers &numbers,
                 double now)
{
    const VulkanScene &scene = window.scene;
    std::vector<std::string> stats = numbers.lines(window, now);
    const std::string title =
        stats[0] + "  |  " + stats[1] + "  |  " + stats[2] + "  |  " + stats[3];
    const std::string prepare = numbers.prepare();
    if (scene.terrain().uploaded())
        stats.push_back(islandLine(scene.terrain()));
    if (riding)
        stats.push_back(rideLine(window));
    stats.push_back(sunLine(window, prepare));
    if (scene.sun().started())
        stats.push_back(seaLine(window, prepare));
    if (scene.seaShown() && scene.seaFloorTried())
        stats.push_back(seaFloorLine(scene));
    if (scene.post())
    {
        stats.push_back(effectsLine(scene.sea()));
        stats.push_back(landWaterLine(scene.sea()));
    }
    if (scene.seaShown())
        stats.push_back(wavesLine(window));
    window.stats = stats;
    glfwSetWindowTitle(glfwWindow, title.c_str());
}

// Loads Vulkan and opens the window. Null, with `error`, when it cannot.
GLFWwindow *openWindow(const Settings &settings, std::string &error)
{
    // volk finds the Vulkan loader; GLFW is told to use the same one,
    // rather than opening it a second time on its own.
    if (volkInitialize() != VK_SUCCESS)
    {
        error = "the Vulkan loader (vulkan-1.dll / libvulkan.so.1) was not found";
        return nullptr;
    }
    glfwSetErrorCallback(reportGlfwError);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
    {
        error = "the window system could not be started (GLFW)";
        return nullptr;
    }
    if (!glfwVulkanSupported())
    {
        error = "GLFW cannot show Vulkan in a window here";
        glfwTerminate();
        return nullptr;
    }
    // No OpenGL context: Vulkan draws into the window through a surface.
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    if (settings.frames > 0)
    {
#ifdef _WIN32
        // Keep fixed-frame checks hidden on Windows so they do not steal focus;
        // X11/Xvfb keeps the window mapped so mid-run resizes reach the swapchain.
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
#endif
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    }
    GLFWwindow *glfwWindow = glfwCreateWindow(
        kStartWidth, kStartHeight, "Train and Roller Coaster (Vulkan preview)", nullptr, nullptr);
    if (!glfwWindow)
    {
        error = "no window could be made";
        glfwTerminate();
    }
    return glfwWindow;
}

// What the keys and buttons change, as the run starts; and the callbacks.
void setUp(Window &window, GLFWwindow *glfwWindow, const Settings &settings)
{
    window.framesInFlight = settings.framesInFlight;
    window.cpuWorkMs = settings.cpuWorkMs;
    window.gpuWorkMs = settings.gpuWorkMs;
    window.showInterface = settings.showInterface;
    window.vsync = settings.vsync;
    window.trainCamera = settings.trainCamera;
    window.sunLit = settings.sun;
    window.timePasses = settings.timePasses;
    window.hour = settings.startHour;
    window.water = settings.water;
    window.waves = settings.waves;
    window.rain = settings.rain;
    window.stone = settings.stone;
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
}

// The camera going round the island, `seconds` into the run.
void orbitCamera(double seconds, float aspect, VulkanScene::Frame &shot)
{
    // Round the island like the block game's title screen: from
    // above its shore, looking at its middle (the Top view's).
    const float low = -WorldShape::kIslandReach;
    const float high = WorldShape::kNorthEastX + WorldShape::kNorthEastRadius + 20.0f;
    const float middle = (low + high) * 0.5f, span = high - low;
    const float turn =
        static_cast<float>(std::fmod(seconds, kTurnSeconds) / kTurnSeconds) * 6.2831853f;
    const float centre[3] = {middle, 10.0f, -middle};
    shot.eye[0] = middle + 0.8f * span * std::cos(turn);
    shot.eye[1] = 0.3f * span;
    shot.eye[2] = -middle + 0.8f * span * std::sin(turn);
    for (int k = 0; k < 3; ++k)
        shot.look[k] = centre[k] - shot.eye[k];
    const float up[3] = {0.0f, 1.0f, 0.0f};
    perspective(60.0f, aspect, 1.0f, 4.0f * span, shot.projection);
    lookAt(shot.eye, centre, up, shot.view);
}

// The train goes on by how long the last frame took (not more
// than a quarter of a second: a dragged window, a breakpoint).
void rideOn(Window &window, float dt, float seconds)
{
    const float length = window.arcs.totalLength();
    window.travelled = std::fmod(window.travelled + kRideSpeed * dt, length);
    window.track.trainU = window.arcs.parameterAtDistance(window.travelled);
    TrainModel::parts(window.track, kRideSpline, seconds, window.parts);
}

// The camera: riding the train (T), or going round the island.
void aimCamera(const Window &window, bool riding, double seconds, VulkanScene::Frame &shot)
{
    const float aspect =
        shot.pixelHeight > 0 ? static_cast<float>(shot.pixelWidth) / shot.pixelHeight : 1.0f;
    if (riding && window.trainCamera)
        trainCamera(window.track, aspect, shot.projection, shot.view, shot.eye, shot.look);
    else
        orbitCamera(seconds, aspect, shot);
}

// What the keys and buttons changed that the renderer has to be told.
void takeChanges(Window &window)
{
    if (!window.changed)
        return;
    window.changed = false;
    if (window.framesInFlight != window.renderer.info().framesInFlight)
        window.renderer.setFramesInFlight(window.framesInFlight);
    window.renderer.setVsync(window.vsync);
}

// The scene's numbers but the camera and the size, from the settings now.
void fillShot(Window &window, bool ride, float runSeconds, VulkanScene::Frame &shot)
{
    // Step 8e: the rain sets in and stops over 2 seconds, the ground
    // gets wet over 6 and dries over 25 (SunLight::Weather, as
    // TrainView::fillLightingFrame), on the run's clock (the checks'
    // fixed one too); with the wave equation, the train where it
    // runs through the sea and the rain's drops round the camera
    // stir its grid (TrainView::stirWater).
    window.weather.advance(window.rain, runSeconds);
    shot.hour = window.hour;
    shot.seconds = runSeconds;
    shot.sun = window.sunLit;
    shot.water = window.water;
    shot.waves = window.waves;
    shot.bloom = window.bloom;
    shot.godRays = window.bloom; // (the preview's O: both, as before ADR 0032)
    shot.ssao = window.ssao;
    shot.rain = window.weather.rain;
    shot.wetness = window.weather.wetness;
    shot.track = ride ? &window.track : nullptr;
    shot.showRide = window.showRide;
    shot.train = &window.parts;
    shot.materials = &window.materials;
}

// What the scene drew in the last frame, for the checks.
void takeResult(const Window &window, Result &result)
{
    const VulkanScene &scene = window.scene;
    const VulkanSea &water = scene.sea();
    const bool post = scene.post(), sea = scene.seaShown();
    const bool ride = scene.rideShown();
    const bool trestles = ride && scene.trestles().uploaded();
    const bool movers = scene.movers().uploaded();
    const bool under = scene.underShown();
    result.interfaceVertices = window.gui.lastVertexCount();
    result.chunksDrawn = scene.terrain().chunksDrawn();
    result.terrainDraws = scene.terrain().drawCalls();
    result.trackDraws = ride ? scene.ride().trackDraws() : 0;
    result.rideDraws = ride ? scene.ride().drawCalls() : 0;
    result.trestleDraws = trestles ? scene.trestles().drawCalls() : 0;
    result.movingDraws = movers ? scene.movers().drawCalls() : 0;
    result.movingError = scene.movers().movingError();
    result.rayTracing = window.renderer.rayTracing();
    result.materialDraws = scene.terrain().materialDraws() +
                           (trestles ? scene.trestles().materialDraws() : 0) +
                           (ride ? scene.ride().materialDraws() : 0);
    result.trainParts = ride ? static_cast<int>(window.parts.size()) : 0;
    result.rideError = scene.rideStatus();
    result.islandError = scene.islandDone() ? scene.islandStatus() : std::string();
    result.sunLit = scene.sun().on();
    result.shadowPasses = scene.sun().shadowPasses();
    result.shadowDraws = scene.sun().shadowDraws();
    result.farMapsDrawn = scene.sun().farMapsDrawn();
    result.coarseMap = scene.sun().hasCoarseMap();
    result.sunError = scene.sunStatus();
    // drawn, not only on (VulkanSea::prepare may have given up)
    result.seaDrawn = sea && water.drew();
    result.seaDraws = sea ? water.sceneDraws() : 0;
    result.seaQuads = sea ? water.seaQuads() : 0;
    result.seaError = !scene.seaStatus().empty() ? scene.seaStatus() : water.error();
    result.waveModel = sea ? water.waves().uniforms().model : 0;
    result.waveSteps = water.waves().stepsTaken();
    result.wavesError = water.waves().error();
    result.heightSource = water.waves().heightSource();
    result.seaFloorChunks = under ? scene.seaFloor().chunksDrawn() : 0;
    result.seaFloorDraws = under ? scene.seaFloor().drawCalls() : 0;
    result.seaLifeBoxes = under ? scene.life().boxesDrawn() : 0;
    result.underwaterPasses = sea ? water.underwaterPasses() : 0;
    result.particlesDrawn = sea ? water.particlesDrawn() : 0;
    result.postDrawn = post && water.drew();
    result.landWaterDraws = post ? water.landWaterDraws() : 0;
    result.bloomPasses = post ? water.bloomPasses() : 0;
    result.godRays = post && water.godRaysDrawn();
    result.murkPasses = post ? water.murkPasses() : 0;
    result.aoPasses = post ? water.aoPasses() : 0;
    result.wetDrawn = post && water.wetDrawn();
    result.rainStreaks = post ? water.rainStreaksDrawn() : 0;
    result.seeThroughDraws =
        post ? water.seeThroughDraws() : scene.terrain().windowSeeThroughDraws();
    result.materialPasses = post ? water.materialPasses() : 0;
    result.drops = scene.drops();
    result.seaFloorError =
        !scene.seaFloorError().empty() ? scene.seaFloorError() : scene.life().error();
}

// The run: frame after frame until the window is closed, Esc, a failure
// (result.error) or the last of settings.frames. `start` is its first moment.
End drawFrames(Window &window, GLFWwindow *glfwWindow, const Settings &settings, double start,
               Result &result)
{
    // the scene's numbers, filled in each frame
    VulkanScene::Frame shot;
    Numbers numbers(start);
    int drawn = 0;
    double halfAt = start; // when the second half of `frames` began
    double lastNow = start;
    while (!glfwWindowShouldClose(glfwWindow))
    {
        glfwPollEvents();
        if (window.escape)
            return End::OpenGL;
        // Minimised: nothing to show, so wait for the window to come back.
        if (glfwGetWindowAttrib(glfwWindow, GLFW_ICONIFIED))
        {
            glfwWaitEvents();
            continue;
        }
        takeChanges(window);
        const double now = glfwGetTime();
        const float dt = static_cast<float>(std::clamp(now - lastNow, 0.0, 0.25));
        lastNow = now;
        if (window.timePasses)
            window.hour = std::fmod(window.hour + dt * settings.hoursPerSecond, 24.0f);
        float rgba[4] = {0.5f, 0.5f, 0.5f, 1.0f};
        if (settings.skyColor)
            settings.skyColor(window.hour, rgba);
        // Made-up work (C and G): the processor's inside drawFrame, after
        // the fence, where it can overlap the card only with 2 or more
        // frames in flight.
        VulkanRenderer::Workload work;
        work.recordMs = window.cpuWorkMs;
        work.extraClears = window.clears;

        glfwGetFramebufferSize(glfwWindow, &shot.pixelWidth, &shot.pixelHeight);
        const bool riding = settings.ride && window.track.points.size() >= 4;
        if (riding)
            rideOn(window, dt, static_cast<float>(now - start));
        aimCamera(window, riding, now - start, shot);
        const float runSeconds =
            settings.frameSeconds > 0.0
                ? static_cast<float>(static_cast<double>(window.renderer.info().frames) *
                                     settings.frameSeconds)
                : static_cast<float>(now - start);
        fillShot(window, settings.ride, runSeconds, shot);
        // The frames counted (and the one read back) wait for what is being
        // built: the island, and while the sea is shown the sea floor.
        const bool built = window.scene.build(shot);
        if (window.stone)
        {
            window.scene.dropStone(window.mouseX, window.mouseY);
            window.stone = false;
        }
        const std::vector<VulkanRenderer::Overlay *> overlays =
            window.scene.frame(shot, &window.gui);
        // The interface for this frame, laid out for the window's size
        // now; a click on it changes a setting for the next frame.
        layOut(window, shot.pixelWidth, shot.pixelHeight);
        window.gui.set(window.screen);
        if (settings.captureFrame > 0 && drawn + 1 == settings.captureFrame && built)
            window.renderer.captureNext();
        if (!window.renderer.drawFrame(rgba, result.error, work, overlays))
            return End::Failed;
        // With `frames`, they are counted once the island is there, so
        // the checks see it.
        if (built)
            ++drawn;
        takeResult(window, result);
        const VulkanRenderer::Info &frame = window.renderer.info();
        window.clears = tuneClears(window.clears, window.gpuWorkMs, frame.gpuMs, frame.gpuClears);
        numbers.add(frame);
        if (settings.frames > 0 && drawn == settings.frames / 2)
        {
            halfAt = glfwGetTime();
            if (settings.resize)
                glfwSetWindowSize(glfwWindow, kStartWidth / 2, kStartHeight / 2);
        }
        if (settings.frames > 0 && drawn >= settings.frames)
        {
            const double later = glfwGetTime() - halfAt;
            if (later > 0.0)
                result.laterFps = (settings.frames - settings.frames / 2) / later;
            return End::Closed;
        }
        if (numbers.due(now) || window.stats.empty())
        {
            showNumbers(window, glfwWindow, riding, numbers, now);
            numbers.restart(now, frame.frames);
        }
    }
    return End::Closed;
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
    char text[16]; // "23:59"; room for any int, as GCC's -Wformat-truncation asks
    std::snprintf(text, sizeof(text), "%02d:%02d", minutes / 60, minutes % 60);
    return text;
}

Result run(const Settings &settings)
{
    Result result;
    GLFWwindow *const glfwWindow = openWindow(settings, result.error);
    if (!glfwWindow)
        return result;
    // (on the heap: the renderer, the sun, the sea and the rest are too big
    // for run()'s stack frame, MSVC /analyze C6262)
    const std::unique_ptr<Window> owned = std::make_unique<Window>();
    Window &window = *owned;
    setUp(window, glfwWindow, settings);
    VulkanScene::Setup setup;
    setup.island = settings.island;
    setup.ride = settings.ride;
    setup.seaFloor = settings.seaFloor;
    double runStart = glfwGetTime();
    if (window.renderer.start(glfwWindow, result.error) &&
        window.gui.start(window.renderer, result.error) &&
        window.scene.start(window.renderer, setup, result.error))
    {
        if (settings.ride)
            startRide(window);
        runStart = glfwGetTime();
        result.end = drawFrames(window, glfwWindow, settings, runStart, result);
    }
    result.seconds = glfwGetTime() - runStart;
    result.info = window.renderer.info();
    window.renderer.captured(result.captured, result.capturedWidth, result.capturedHeight);
    glfwGetFramebufferSize(glfwWindow, &result.windowWidth, &result.windowHeight);
    window.scene.stop(); // before the renderer: its objects belong to the device
    window.gui.stop();
    window.renderer.stop();
    glfwDestroyWindow(glfwWindow);
    glfwTerminate();
    return result;
}
} // namespace VulkanPreview
