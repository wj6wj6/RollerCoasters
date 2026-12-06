// Step 8a of the move to Vulkan (docs/adr/0022): the sky and the sea must look the same drawn by
// OpenGL and by Vulkan. The flat island, a looping track and the train on it are seen from over
// the sea, lit by the sun at two hours of the day, by
//   1. OpenGL, as TrainView draws them with Lighting and Water on (renderAdvancedFrame: the
//      shadow maps, the mirrored picture for the reflection, the sky and the scene in HDR, the
//      sea over a copy of it, then the tone mapping), and
//   2. Vulkan (VulkanSun's shadow maps, then VulkanSea: VulkanTerrain and VulkanRide drawn
//      mirrored and as they are into its HDR pictures, the sea over them, the last pass into
//      the window, read back with VulkanRenderer::captureNext),
// with what step 8a leaves for later (bloom, SSAO) off in both, and the two are compared pixel by
// pixel. Step 8b added the wave modes; step 8c the sea floor (OceanWorld::draw, and in Vulkan a
// second VulkanTerrain with OceanWorld::takePacked's chunks) and the sea life (VulkanSeaLife),
// with a fifth shot looking down through the water at a school of fish.
// Also checks, without a card, that Vulkan's shaders for the sea (src/shaders/seaQuad.vert,
// sky.frag, sea.vert, sea.frag, tonemap.vert, tonemap.frag) are what SeaGlsl::port() makes of
// OpenGL's GLSL today, and that sun.frag carries UnderwaterOptics.h's GLSL as it is (it runs
// from the repository root to read them). --write-shaders writes the six files again (then
// run scripts/check.ps1 -Stage shaders).
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips the drawing unless
// --require (tests/linux passes it); --require-validation also fails it without the layer.
// --save <prefix> writes <prefix>-opengl-<n>.ppm and -vulkan-<n>.ppm.
#include "AdvancedLighting.h"
#include "BlockMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "PixelArt.h"
#include "PostEffects.h"
#include "SeaGlsl.h"
#include "SunLight.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrainModel.h"
#include "UnderwaterOptics.h"
#include "WaterSurface.h"
#include "WaterWaves.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"
#include "VulkanRide.h"
#include "VulkanSea.h"
#include "VulkanSeaLife.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const float kSeconds = 3.0f; // the waves, the plants' sway, the riders
// What is drawn: the hour, the sea's waves (World > Waves) and the camera
// (0: at the island, 1: down at a school of fish). The wave equation's shot
// is the last of a run of frames a second long, from kSeconds - 1 to
// kSeconds, with stones dropped in the first.
struct Shot
{
    float hour;
    WaveModel waves;
    int camera;
};
const int kShots = 5;
const Shot kShotList[kShots] = {{9.0f, WaveModel::Gerstner, 0},
                                {17.0f, WaveModel::Gerstner, 0},
                                {9.0f, WaveModel::HeightMap, 0},
                                {9.0f, WaveModel::Equation, 0},
                                {11.0f, WaveModel::Gerstner, 1}};
const int kRunFrames = 16; // kSeconds - 1 .. kSeconds: 4 steps of 1/60 s each after the first
float runTime(int frame)
{
    return kSeconds - 1.0f + static_cast<float>(frame) / static_cast<float>(kRunFrames - 1);
}
// in front of the camera, in the wave equation's grid
const float kStones[2][2] = {{125.0f, -14.0f}, {112.0f, -3.0f}};
std::string shotName(const Shot &shot)
{
    char name[64];
    std::snprintf(name, sizeof(name), "%.0f:00, %s%s", static_cast<double>(shot.hour),
                  WaterWaves::name(shot.waves), shot.camera == 1 ? ", the fish" : "");
    return name;
}
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

// Eight points round a loop of radius 30 over the flat island's grass.
CTrack loopTrack()
{
    CTrack track;
    track.points.clear();
    for (int i = 0; i < 8; ++i)
    {
        const float a = static_cast<float>(i) * 6.2831853f / 8.0f;
        track.points.push_back(ControlPoint(Pnt3f(
            30.0f * std::cos(a), 8.0f + 3.0f * std::sin(3.0f * a), -10.0f + 30.0f * std::sin(a))));
    }
    track.trainU = 1.3f;
    return track;
}

struct Camera
{
    float eye[3], look[3];
    float projection[16], view[16], viewProjection[16];
};

// 0: out over the sea east of the island, low, looking back at it: the
// water in front, the island and the ride mirrored in it, the sky above.
// 1: over the deep water north of the island, looking down at a school of
// fish swimming 8 units under the surface at kSeconds, the sea bed below.
Camera camera(int which)
{
    Camera c;
    const float views[2][2][3] = {{{160.0f, 10.0f, -10.0f}, {0.0f, 6.0f, -10.0f}},
                                  {{189.5f, 6.0f, 505.0f}, {189.5f, -8.0f, 531.5f}}};
    const float *eye = views[which][0], *at = views[which][1];
    const float up[3] = {0.0f, 1.0f, 0.0f};
    for (int k = 0; k < 3; ++k)
    {
        c.eye[k] = eye[k];
        c.look[k] = at[k] - eye[k];
    }
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, c.projection);
    lookAt(eye, at, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

// The sun's frame as TrainView fills it, with what step 8a leaves for
// later off (rain, wetness, the headlight).
LightingFrame lightingFrame(const CTrack &track, float hour, float seconds = kSeconds)
{
    LightingFrame frame;
    frame.timeOfDay = hour;
    frame.shadows = true;
    frame.headlight = false;
    frame.time = seconds;
    // the island's and the sea floor's (the islet, ruins and wreck), as
    // TrainView has them with Water on
    LandWorld::shadowBounds(frame.casterMin, frame.casterMax);
    float lo[3], hi[3];
    OceanWorld::shadowBounds(lo, hi);
    for (int k = 0; k < 3; ++k)
    {
        frame.casterMin[k] = (std::min)(frame.casterMin[k], lo[k]);
        frame.casterMax[k] = (std::max)(frame.casterMax[k], hi[k]);
    }
    frame.staticSceneKey = 7;
    frame.hasTrain = TrainModel::shadowSphere(track, kSpline, frame.trainCenter, frame.trainRadius,
                                              frame.trainKey);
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

std::string readFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    std::string s = text.str();
    s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
    return s;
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

// What renderAdvancedFrame() draws, as TrainView's scene gives it: the
// island's blocks and plants, the sea floor with its life, the rails and
// the train.
class Scene : public SceneCallbacks
{
  public:
    Scene(const CTrack &track, BlockMesh::Arena &arena,
          const std::vector<const BlockMesh::Mesh *> &solids,
          const std::vector<const BlockMesh::Mesh *> &plants, OceanWorld &ocean,
          TrackRenderer &rails)
        : m_track(track), m_arena(arena), m_solids(solids), m_plants(plants), m_ocean(ocean),
          m_rails(rails)
    {
    }
    void drawUnderwater(bool shadowPass) override
    {
        m_ocean.draw(shadowPass, kSeconds, clipBelowY); // as TrainView's scene
    }
    void drawGround() override
    {
        glEnable(GL_TEXTURE_2D);
        m_arena.draw(m_solids, 0);
        m_arena.draw(m_plants, 0);
        glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f); // LandWorld's setGlow(0)
    }
    void drawObjects(bool shadowPass) override
    {
        if (shadowPass)
        {
            // LandWorld::draw's shadow pass: the blocks with the alpha test
            glEnable(GL_TEXTURE_2D);
            glEnable(GL_ALPHA_TEST);
            glAlphaFunc(GL_GREATER, 0.5f);
            m_arena.draw(m_solids, 0);
            glDisable(GL_ALPHA_TEST);
            glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f);
        }
        m_rails.draw(m_track, kSpline, shadowPass);
        TrainModel::draw(m_track, kSpline, shadowPass, kSeconds);
    }

  private:
    const CTrack &m_track;
    BlockMesh::Arena &m_arena;
    const std::vector<const BlockMesh::Mesh *> &m_solids, &m_plants;
    OceanWorld &m_ocean;
    TrackRenderer &m_rails;
};

// OpenGL: TrainView's Lighting and Water on, bloom and SSAO off.
// Which maker's card (or which software renderer) a renderer's name is,
// so a run can tell when OpenGL and Vulkan drew on two different cards (a
// laptop with two, where each API picks its own).
std::string maker(std::string name)
{
    for (char &c : name)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const char *const makers[][2] = {
        {"nvidia", "nvidia"}, {"geforce", "nvidia"}, {"radeon", "amd"},   {"radv", "amd"},
        {"amd", "amd"},       {"intel", "intel"},    {"llvmpipe", "cpu"}, {"lavapipe", "cpu"}};
    for (const auto &m : makers)
        if (name.find(m[0]) != std::string::npos)
            return m[1];
    return name;
}

bool drawOpenGL(const CTrack &track, const std::vector<LandWorld::PackedChunk> &chunks,
                std::vector<unsigned char> (&shots)[kShots], std::vector<float> &grid,
                std::string &renderer, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    glfwWindowHint(GLFW_STENCIL_BITS, 8);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "SeaParityCheck OpenGL", nullptr, nullptr);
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
    if (const GLubyte *name = glGetString(GL_RENDERER))
        renderer = reinterpret_cast<const char *>(name);
    bool ok = true;
    GLenum glError = GL_NO_ERROR;
    {
        std::vector<unsigned int> names(LandTextures::TEXTURE_COUNT);
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
            names[static_cast<size_t>(t)] =
                PixelArt::upload(LandTextures::make(t), LandTextures::repeatsVertically(t));
        OceanWorld ocean; // read from the save main()'s made (WorldSave.h)
        BlockMesh::Arena arena;
        std::vector<BlockMesh::Mesh> solids, plants;
        for (const LandWorld::PackedChunk &chunk : chunks)
        {
            BlockMesh::Mesh solid = chunk.solid, plant = chunk.plant;
            for (BlockMesh::Mesh *mesh : {&solid, &plant})
                for (BlockMesh::Range &range : mesh->ranges)
                    range.texture = names[range.texture];
            solids.push_back(arena.add(std::move(solid)));
            plants.push_back(arena.add(std::move(plant)));
        }
        arena.compact();
        std::vector<const BlockMesh::Mesh *> allSolids, allPlants;
        for (size_t i = 0; i < solids.size(); ++i)
        {
            allSolids.push_back(&solids[i]);
            allPlants.push_back(&plants[i]);
        }

        TrackRenderer rails;
        AdvancedLighting lighting;
        PostEffects effects;
        effects.waterLevel = OceanWorld::waterLevel();
        if (!lighting.init())
        {
            error = "AdvancedLighting could not start (OpenGL 3.0)";
            ok = false;
        }
        else if (!effects.init())
        {
            error = "PostEffects could not start";
            ok = false;
        }
        EffectToggles toggles;
        toggles.water = true;
        toggles.bloom = false;
        toggles.ssao = false;
        Scene scene(track, arena, allSolids, allPlants, ocean, rails);
        for (int shot = 0; shot < kShots && ok; ++shot)
        {
            const Shot &s = kShotList[shot];
            const Camera cam = camera(s.camera);
            effects.surface().setModel(s.waves);
            const bool run = s.waves == WaveModel::Equation;
            for (int f = run ? 0 : kRunFrames - 1; f < kRunFrames; ++f)
            {
                if (run && f == 0)
                    for (const float *stone : kStones)
                        effects.surface().addDrop(WaterWaves::stone(stone[0], stone[1]));
                glViewport(0, 0, kWidth, kHeight);
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
                glMatrixMode(GL_PROJECTION);
                glLoadMatrixf(cam.projection);
                glMatrixMode(GL_MODELVIEW);
                glLoadMatrixf(cam.view);
                glEnable(GL_DEPTH_TEST);
                renderAdvancedFrame(lighting, effects,
                                    lightingFrame(track, s.hour, run ? runTime(f) : kSeconds),
                                    toggles, kWidth, kHeight, scene);
            }
            shots[shot] = readBack();
            if (run)
                effects.surface().readGrid(grid);
        }
        glError = glGetError();
        rails.releaseResources();
        ocean.unload();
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
    int sceneDraws = 0; // the drawers' draws in the sea's two pictures, the last frame
    int seaQuads = 0;
    std::string uniformError; // VulkanSea::uniformError()
    std::string wavesError;   // VulkanWaves::error()
    int steps = 0;            // the wave equation's steps
    std::vector<float> grid;  // its heights after the run
    int boxes = 0;            // the sea life's boxes in the last picture
    std::string lifeError;    // VulkanSeaLife::error()
};

// One frame drawn and read back (a few tries: frames in flight).
bool capture(VulkanRenderer &renderer, const std::vector<VulkanRenderer::Overlay *> &overlays,
             std::vector<unsigned char> &rgba, std::string &error)
{
    if (!renderer.captureNext())
    {
        error = "the swapchain's pictures cannot be copied from";
        return false;
    }
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t width = 0, height = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (!renderer.drawFrame(black, error, VulkanRenderer::Workload(), overlays))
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

// Vulkan: the sun's maps, then the sea's pictures with the island and the
// ride in them, the sea and the last pass, each hour read back.
bool drawVulkan(const CTrack &track, const std::vector<LandWorld::PackedChunk> &chunks,
                const std::vector<BlockMesh::PackedChunk> &seaChunks,
                const std::vector<VulkanTerrain::Picture> &seaPictures,
                std::vector<unsigned char> (&shots)[kShots], VulkanRun &run, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "SeaParityCheck Vulkan", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        VulkanRenderer renderer;
        VulkanSun sun;
        VulkanTerrain terrain;
        VulkanTerrain seaFloor; // step 8c: the same class, the sea's pictures and chunks
        VulkanSeaLife life;
        VulkanRide ride;
        VulkanSea sea;
        TrackMesh mesh;
        mesh.update(track, kSpline);
        if (renderer.start(window, error) && sun.start(renderer, error) &&
            terrain.start(renderer, error, &sun) && ride.start(renderer, error, &sun) &&
            sea.start(renderer, sun, error) && seaFloor.start(renderer, error, &sun, seaPictures) &&
            life.start(renderer, sun, error) && terrain.upload(chunks, error) &&
            seaFloor.upload(seaChunks, error) && ride.setTrack(mesh, error))
        {
            ok = true;
            // in OpenGL's order: drawObjects(true), then drawUnderwater(true);
            // drawGround(), drawUnderwater(false), then drawObjects(false)
            sun.setCasters({&terrain, &ride, &seaFloor});
            sea.setDrawers({&terrain, &seaFloor, &life, &ride});
            std::vector<TrainModel::Part> parts;
            TrainModel::parts(track, kSpline, kSeconds, parts);
            ride.setTrain(parts);
            life.set(kSeconds);
            const float level = OceanWorld::waterLevel();
            const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            for (int shot = 0; shot < kShots && ok; ++shot)
            {
                const Shot &s = kShotList[shot];
                const Camera cam = camera(s.camera);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sea.setWaves(s.waves);
                // the same frames as OpenGL's: the wave equation's run, its
                // stones in the first (a frame drawn again at the same time
                // takes no steps, so capture()'s tries change nothing)
                const bool equation = s.waves == WaveModel::Equation;
                for (int f = equation ? 0 : kRunFrames - 1; f < kRunFrames && ok; ++f)
                {
                    if (equation && f == 0)
                        for (const float *stone : kStones)
                            sea.addDrop(WaterWaves::stone(stone[0], stone[1]));
                    // as renderAdvancedFrame() fills the frame with Water on
                    LightingFrame frame =
                        lightingFrame(track, s.hour, equation ? runTime(f) : kSeconds);
                    frame.waterLevel = level;
                    frame.cameraUnderwater = false;
                    frame.hdr = true;
                    float invView[16];
                    invert(cam.view, invView);
                    frame.hasFocus = true;
                    for (int k = 0; k < 3; ++k)
                        frame.focus[k] = cam.eye[k] - invView[8 + k] * kShadowReach * 0.55f;
                    sun.set(frame, cam.eye);
                    sea.set(cam.projection, cam.view, level, frame.time);
                    if (f + 1 < kRunFrames)
                        ok = renderer.drawFrame(black, error, VulkanRenderer::Workload(),
                                                {&sun, &sea});
                    else
                        ok = capture(renderer, {&sun, &sea}, shots[shot], error);
                }
                if (ok && !sea.waves().error().empty())
                    run.wavesError = sea.waves().error();
                if (ok && equation)
                {
                    run.steps = sea.waves().stepsTaken();
                    ok = sea.waves().readGrid(run.grid, error);
                }
            }
            run.sceneDraws = sea.sceneDraws();
            run.boxes = life.boxesDrawn();
            run.lifeError = life.error();
            run.seaQuads = sea.seaQuads();
            run.uniformError = sea.uniformError();
        }
        sea.stop();
        ride.stop();
        life.stop();
        seaFloor.stop();
        terrain.stop();
        sun.stop();
        renderer.stop();
        run.info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}

// The six shader files are what SeaGlsl::port() makes today; with
// --write-shaders they are written again first.
void checkShaders(bool write)
{
    for (const SeaGlsl::ShaderFile &file : SeaGlsl::shaderFiles())
    {
        if (write)
            std::ofstream(file.path, std::ios::binary) << file.text;
        const bool same = !file.text.empty() && readFile(file.path) == file.text;
        char what[160];
        std::snprintf(what, sizeof(what),
                      "%s is what SeaGlsl::port() makes (else: SeaParityCheck --write-shaders)",
                      file.path);
        expect(same, what);
    }
}

// sun.frag carries UnderwaterOptics.h's GLSL as it is (the caustics), its
// hash made precise as SeaGlsl::port() makes the sea's.
void checkOptics()
{
    const std::string frag = readFile("src/shaders/sun.frag");
    for (const char *part : {kOceanWavesGlsl, kUnderwaterOpticsGlsl})
    {
        std::string glsl = SeaGlsl::precise(part);
        glsl.erase(0, glsl.find_first_not_of('\n'));
        if (frag.empty() || frag.find(glsl) == std::string::npos)
        {
            expect(false, "sun.frag has UnderwaterOptics.h's GLSL as it is (copy it again)");
            return;
        }
    }
    expect(true, "sun.frag has UnderwaterOptics.h's GLSL as it is");
}
// The uniform blocks SeaGlsl::port() lays out, against std140 worked out
// again here, one member after another: a scalar on 4 bytes, vec2 on 8,
// vec3 and vec4 on 16 (a float may follow a vec3 in its last 4 bytes), a
// mat4 as four vec4, an array's elements each on 16. No card needed.
void checkLayout()
{
    struct Rule
    {
        const char *type;
        uint32_t align, size;
    };
    const Rule rules[] = {{"float", 4, 4},  {"int", 4, 4},    {"bool", 4, 4},  {"vec2", 8, 8},
                          {"vec3", 16, 12}, {"vec4", 16, 16}, {"mat4", 16, 64}};
    const SeaGlsl::Program programs[] = {SeaGlsl::Program::Sky, SeaGlsl::Program::Water,
                                         SeaGlsl::Program::Tonemap};
    const uint32_t sizes[] = {160, 832, 48}; // the blocks' sizes as the shaders have them
    bool vec3ThenFloat = false, array = false;
    for (int p = 0; p < 3; ++p)
    {
        const SeaGlsl::Port port = SeaGlsl::port(programs[p]);
        std::string wrong = port.error;
        uint32_t at = 0;
        std::string last;
        for (const SeaGlsl::Member &m : port.block)
        {
            const Rule *rule = nullptr;
            for (const Rule &r : rules)
                if (m.type == r.type)
                    rule = &r;
            if (!rule || m.count < 1)
            {
                wrong = m.name + ": no std140 rule for " + m.type;
                break;
            }
            uint32_t align = rule->align, size = rule->size;
            if (m.count > 1)
            {
                align = 16;
                size = (size + 15u) / 16u * 16u * static_cast<uint32_t>(m.count);
                array = true;
            }
            at = (at + align - 1u) / align * align;
            if (m.offset != at)
            {
                wrong = m.name + " at " + std::to_string(m.offset) + ", std140 has " +
                        std::to_string(at);
                break;
            }
            vec3ThenFloat = vec3ThenFloat || (last == "vec3" && m.type == "float");
            last = m.count > 1 ? std::string() : m.type;
            at += size;
        }
        if (wrong.empty() && port.blockSize != sizes[p])
            wrong = "the block is " + std::to_string(port.blockSize) + " bytes, not " +
                    std::to_string(sizes[p]);
        if (!wrong.empty())
            std::printf("program %d: %s\n", p, wrong.c_str());
        expect(wrong.empty(), "SeaGlsl::port() lays the uniforms out as std140 does");
    }
    expect(vec3ThenFloat && array,
           "... with a float after a vec3 and an array among them (so both rules were tried)");
}
// OpenGL's sea life (OceanWorld::lifeVertices), against each box worked out
// again here: 24 corners a box, each face's four the box's corners on that
// side (its matrix applied), drawn anticlockwise seen from outside, its
// normal length 1, flat on the face and facing out; the box's colour and
// glow on every corner; and the highest corner returned.
void checkLifeVertices(const std::vector<OceanWorld::Box> &boxes)
{
    std::vector<OceanWorld::LifeVertex> vertices;
    const float top = OceanWorld::lifeVertices(boxes, vertices);
    bool ok = !boxes.empty() && vertices.size() == boxes.size() * 24;
    float highest = -1e30f;
    const int axisOf[6] = {2, 2, 1, 1, 0, 0}; // +z, -z, +y, -y, +x, -x
    for (size_t b = 0; ok && b < boxes.size(); ++b)
    {
        const OceanWorld::Box &box = boxes[b];
        float corner[8][3], centre[3] = {0.0f, 0.0f, 0.0f};
        for (int c = 0; c < 8; ++c)
        {
            const float p[3] = {(c & 1) ? box.hi[0] : box.lo[0], (c & 2) ? box.hi[1] : box.lo[1],
                                (c & 4) ? box.hi[2] : box.lo[2]};
            for (int k = 0; k < 3; ++k)
            {
                corner[c][k] = box.model[k] * p[0] + box.model[4 + k] * p[1] +
                               box.model[8 + k] * p[2] + box.model[12 + k];
                centre[k] += corner[c][k] / 8.0f;
            }
            highest = (std::max)(highest, corner[c][1]);
        }
        for (int f = 0; ok && f < 6; ++f)
        {
            const OceanWorld::LifeVertex *v = &vertices[b * 24 + static_cast<size_t>(f) * 4];
            const int side = f % 2 == 0 ? 1 : 0; // + faces take hi
            int used = 0;
            float faceCentre[3] = {0.0f, 0.0f, 0.0f};
            for (int i = 0; i < 4 && ok; ++i)
            {
                int found = -1;
                for (int c = 0; c < 8; ++c)
                {
                    float apart = 0.0f;
                    for (int k = 0; k < 3; ++k)
                        apart = (std::max)(apart, std::fabs(corner[c][k] - v[i].pos[k]));
                    if (apart < 1e-3f)
                        found = c;
                }
                ok = found >= 0 && ((found >> axisOf[f]) & 1) == side && !(used & (1 << found));
                if (!ok)
                    break;
                used |= 1 << found;
                for (int k = 0; k < 3; ++k)
                    faceCentre[k] += v[i].pos[k] / 4.0f;
                ok = v[i].colour[0] == box.colour[0] && v[i].colour[1] == box.colour[1] &&
                     v[i].colour[2] == box.colour[2] && v[i].colour[3] == 255 &&
                     v[i].glow == box.glow;
            }
            if (!ok)
                break;
            const float *n = v[0].normal;
            float e1[3], e2[3], e3[3];
            for (int k = 0; k < 3; ++k)
            {
                e1[k] = v[1].pos[k] - v[0].pos[k];
                e2[k] = v[2].pos[k] - v[1].pos[k];
                e3[k] = v[3].pos[k] - v[0].pos[k];
            }
            const float turn[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                   e1[0] * e2[1] - e1[1] * e2[0]};
            auto dot = [](const float *a, const float *c) {
                return a[0] * c[0] + a[1] * c[1] + a[2] * c[2];
            };
            const float out[3] = {faceCentre[0] - centre[0], faceCentre[1] - centre[1],
                                  faceCentre[2] - centre[2]};
            const float l1 = std::sqrt(dot(e1, e1)), l3 = std::sqrt(dot(e3, e3));
            ok = std::fabs(dot(n, n) - 1.0f) < 1e-4f && std::fabs(dot(n, e1)) <= 1e-3f * l1 &&
                 std::fabs(dot(n, e3)) <= 1e-3f * l3 && dot(n, out) > 0.0f && dot(n, turn) > 0.0f;
            for (int i = 1; i < 4; ++i)
                ok = ok && std::memcmp(v[i].normal, n, sizeof(v[i].normal)) == 0;
        }
    }
    expect(ok && top == highest,
           "OceanWorld::lifeVertices(): each box's corners in the world, faces facing out "
           "anticlockwise with unit normals, its colour and glow, and the highest corner");
}

// Step 8c, without a card: MatrixMath's scale() is glScalef's matrix; the
// sea life is boxes with a corner below the other, moving with the time;
// every picture the sea floor draws with is a square one; an instance
// carries a box as it is.
void checkSeaData()
{
    float m[16], expected[16];
    identity(m);
    rotate(m, 30.0f, 0.0f, 1.0f, 0.0f);
    float s[16];
    identity(s);
    s[0] = 2.0f;
    s[5] = 0.5f;
    s[10] = 3.0f;
    multiply(m, s, expected);
    scale(m, 2.0f, 0.5f, 3.0f);
    bool same = true;
    for (int i = 0; i < 16; ++i)
        same = same && std::fabs(m[i] - expected[i]) < 1e-6f;
    expect(same, "scale() multiplies on the right, as glScalef");

    std::vector<OceanWorld::Box> now, later;
    OceanWorld::seaLife(kSeconds, now);
    OceanWorld::seaLife(kSeconds + 1.0f, later);
    bool boxes = now.size() > 1000 && now.size() == later.size(), glows = false, moved = false;
    for (size_t i = 0; boxes && i < now.size(); ++i)
    {
        for (int k = 0; k < 3; ++k)
            boxes = boxes && now[i].lo[k] < now[i].hi[k];
        glows = glows || now[i].glow > 0.0f;
        moved = moved || std::fabs(now[i].model[12] - later[i].model[12]) > 0.01f;
    }
    expect(boxes && glows && moved,
           ("seaLife(): " + std::to_string(now.size()) +
            " boxes, each lo < hi, some glowing (the jellyfish), moving with the time")
               .c_str());
    if (!now.empty())
    {
        const VulkanSeaLife::Instance i = VulkanSeaLife::instance(now.back());
        expect(std::memcmp(i.model, now.back().model, sizeof(i.model)) == 0 &&
                   i.lo[3] == now.back().glow && i.colour[3] == 255 &&
                   i.colour[0] == now.back().colour[0],
               "VulkanSeaLife::instance() carries the box's matrix, glow and colour");
    }
    checkLifeVertices(now);

    OceanWorld ocean;
    const std::vector<OceanWorld::Picture> pictures = ocean.pictures();
    bool square = !pictures.empty(), used = false;
    for (const OceanWorld::Picture &picture : pictures)
    {
        const int size = PixelArt::sizeOf(picture.pixels);
        square =
            square && size > 0 && picture.pixels.size() == static_cast<size_t>(size) * size * 4;
        used = used || picture.used;
    }
    expect(square && used, "OceanWorld::pictures(): every one square RGBA, some drawn with");
}
} // namespace

int main(int argc, char **argv)
{
    bool require = false, requireValidation = false, writeShaders = false;
    std::string save;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--write-shaders") == 0)
            writeShaders = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
    }
    auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require || failures > 0 ? 1 : 0;
    };

    checkShaders(writeShaders);
    checkOptics();
    checkLayout();
    checkSeaData();

    const CTrack track = loopTrack();
    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");
    std::vector<LandWorld::PackedChunk> chunks;
    {
        LandWorld world;
        while (!world.takePacked(true, 1.0f, chunks))
        {
        }
    }
    // The sea floor: built (or read from its save) once here, for Vulkan;
    // OpenGL's OceanWorld then reads it from the save.
    std::vector<BlockMesh::PackedChunk> seaChunks;
    std::vector<VulkanTerrain::Picture> seaPictures;
    {
        OceanWorld ocean;
        while (!ocean.takePacked(seaChunks))
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        for (OceanWorld::Picture &picture : ocean.pictures())
            seaPictures.push_back({std::move(picture.pixels), picture.repeat});
    }

    std::vector<unsigned char> opengl[kShots], vk[kShots];
    std::vector<float> glGrid;
    std::string error;
    std::string glRenderer;
    const bool glDrew = drawOpenGL(track, chunks, opengl, glGrid, glRenderer, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRun run;
    error.clear();
    const bool vkDrew = drawVulkan(track, chunks, seaChunks, seaPictures, vk, run, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the sea, the island and the ride");
    expect(vkDrew, "Vulkan drew them");
    std::printf("Vulkan on %s, %s, validation %s; %d draws into the sea's two pictures, %d quads "
                "of sea\n",
                run.info.gpu.c_str(), run.info.format.c_str(),
                run.info.validation ? "on" : "not installed", run.sceneDraws, run.seaQuads);
    if (requireValidation)
        expect(run.info.validation, "the validation layer was on");
    if (run.info.validation)
        expect(run.info.validationErrors == 0, "the validation layer found no errors");
    if (vkDrew)
    {
        expect(run.sceneDraws > 0 && run.seaQuads > 0, "the scene and the sea were drawn");
        if (!run.lifeError.empty())
            std::printf("sea life: %s\n", run.lifeError.c_str());
        expect(run.boxes > 1000 && run.lifeError.empty(),
               ("the sea life's boxes were drawn, one draw (" + std::to_string(run.boxes) + ")")
                   .c_str());
        if (!run.uniformError.empty())
            std::printf("uniform: %s\n", run.uniformError.c_str());
        expect(run.uniformError.empty(),
               "every uniform VulkanSea writes is in its block, with the right number of values");
        if (!run.wavesError.empty())
            std::printf("waves: %s\n", run.wavesError.c_str());
        expect(run.wavesError.empty(), "the height maps and the wave equation's grid were made");
        // The wave equation: the compute shaders ran the same steps on the
        // same numbers as OpenGL's draws into frame buffers.
        const size_t cells = static_cast<size_t>(WaterWaves::kGridCells) * WaterWaves::kGridCells;
        const bool both = glGrid.size() == cells && run.grid.size() == cells;
        expect(both, "both grids were read back");
        if (both)
        {
            double most = 0.0, apart = 0.0;
            for (size_t i = 0; i < cells; ++i)
            {
                most = (std::max)(most, std::fabs(static_cast<double>(glGrid[i])));
                apart = (std::max)(apart, std::fabs(static_cast<double>(glGrid[i] - run.grid[i])));
            }
            std::printf("wave equation: %d steps; the highest wave %.4f, the grids at most %.2g "
                        "apart\n",
                        run.steps, most, apart);
            expect(run.steps > 0 && most > 0.01, "the stones made waves");
            expect(apart <= 1e-4 + most * 1e-4,
                   "OpenGL's and Vulkan's wave equation grids hold the same heights");
        }
    }

    const int total = kWidth * kHeight;
    // On one card (or both in software) 1% of the pixels may differ; when
    // the two APIs picked cards of different makers (a laptop with two
    // cards, NVIDIA's Vulkan against radeonsi's OpenGL) their rounding
    // differs everywhere, so 2%.
    const bool twoCards = vkDrew && glDrew && maker(glRenderer) != maker(run.info.gpu);
    const int percent = twoCards ? 2 : 1;
    if (twoCards)
        std::printf("OpenGL drew on %s, Vulkan on %s: two cards, up to %d%% may differ\n",
                    glRenderer.c_str(), run.info.gpu.c_str(), percent);
    for (int shot = 0; shot < kShots; ++shot)
    {
        const std::string n = std::to_string(shot);
        if (!save.empty() && !opengl[shot].empty())
            savePpm(save + "-opengl-" + n + ".ppm", opengl[shot]);
        if (!save.empty() && !vk[shot].empty())
            savePpm(save + "-vulkan-" + n + ".ppm", vk[shot]);
        if (!glDrew || !vkDrew || vk[shot].empty())
            continue;
        const std::string name = shotName(kShotList[shot]);
        // The height maps' ripples are fine and break the reflection up
        // into small pieces, which magnify the cards' rounding: RADV's
        // Vulkan against radeonsi's OpenGL on the same card differed in
        // 1.5% of this shot (its Gerstner shots in 0.8%), speckles in the
        // reflection that look the same side by side, so twice as much for
        // it: 2% on one card, 4% on two (the Windows laptop's OpenGL on the
        // RTX against Vulkan on the Radeon 860M: 2.15%).
        const int allowed = kShotList[shot].waves == WaveModel::HeightMap ? 2 * percent : percent;
        int most = 0;
        const int different = differing(opengl[shot], vk[shot], 2, most);
        std::printf("%s: OpenGL vs Vulkan: %d of %d pixels differ by more than 2 (the most %d)\n",
                    name.c_str(), different, total, most);
        expect(different * 100 <= total * allowed,
               (name + ": OpenGL and Vulkan drew the same sky and sea").c_str());
    }

    std::printf("%s\n", failures == 0 ? "SeaParityCheck passed" : "SeaParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
