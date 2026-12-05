// Step 8a of the move to Vulkan (docs/adr/0022): the sky and the sea must look the same drawn by
// OpenGL and by Vulkan. The flat island, a looping track and the train on it are seen from over
// the sea, lit by the sun at two hours of the day, by
//   1. OpenGL, as TrainView draws them with Lighting and Water on (renderAdvancedFrame: the
//      shadow maps, the mirrored picture for the reflection, the sky and the scene in HDR, the
//      sea over a copy of it, then the tone mapping), and
//   2. Vulkan (VulkanSea),
// with what step 8a leaves for later (bloom, SSAO, the sea floor, the wave modes) off in both,
// and the two are compared pixel by pixel.
//
// --save <prefix> writes <prefix>-opengl-<n>.ppm (and -vulkan-<n>.ppm).
#include "AdvancedLighting.h"
#include "BlockMesh.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "PixelArt.h"
#include "PostEffects.h"
#include "SunLight.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrainModel.h"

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
const int kShots = 2;
const float kHours[kShots] = {9.0f, 17.0f};
const float kSeconds = 3.0f; // the waves, the plants' sway, the riders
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
    float projection[16], view[16];
};

// Out over the sea east of the island, low, looking back at it: the
// water in front, the island and the ride mirrored in it, the sky above.
Camera camera()
{
    Camera c;
    const float eye[3] = {160.0f, 10.0f, -10.0f}, at[3] = {0.0f, 6.0f, -10.0f};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    for (int k = 0; k < 3; ++k)
    {
        c.eye[k] = eye[k];
        c.look[k] = at[k] - eye[k];
    }
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, c.projection);
    lookAt(eye, at, up, c.view);
    return c;
}

// The sun's frame as TrainView fills it, with what step 8a leaves for
// later off (rain, wetness, the headlight).
LightingFrame lightingFrame(const CTrack &track, float hour)
{
    LightingFrame frame;
    frame.timeOfDay = hour;
    frame.shadows = true;
    frame.headlight = false;
    frame.time = kSeconds;
    LandWorld::shadowBounds(frame.casterMin, frame.casterMax);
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
// island's blocks and plants, the rails and the train. No sea floor.
class Scene : public SceneCallbacks
{
  public:
    Scene(const CTrack &track, BlockMesh::Arena &arena,
          const std::vector<const BlockMesh::Mesh *> &solids,
          const std::vector<const BlockMesh::Mesh *> &plants, TrackRenderer &rails)
        : m_track(track), m_arena(arena), m_solids(solids), m_plants(plants), m_rails(rails)
    {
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
    TrackRenderer &m_rails;
};

// OpenGL: TrainView's Lighting and Water on, bloom and SSAO off.
bool drawOpenGL(const CTrack &track, const std::vector<LandWorld::PackedChunk> &chunks,
                std::vector<unsigned char> (&shots)[kShots], std::string &error)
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
    bool ok = true;
    GLenum glError = GL_NO_ERROR;
    {
        std::vector<unsigned int> names(LandTextures::TEXTURE_COUNT);
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
            names[static_cast<size_t>(t)] =
                PixelArt::upload(LandTextures::make(t), LandTextures::repeatsVertically(t));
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
        Scene scene(track, arena, allSolids, allPlants, rails);
        const Camera cam = camera();
        for (int shot = 0; shot < kShots && ok; ++shot)
        {
            glViewport(0, 0, kWidth, kHeight);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(cam.projection);
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(cam.view);
            glEnable(GL_DEPTH_TEST);
            renderAdvancedFrame(lighting, effects, lightingFrame(track, kHours[shot]), toggles,
                                kWidth, kHeight, scene);
            shots[shot] = readBack();
        }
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
} // namespace

int main(int argc, char **argv)
{
    bool require = false;
    std::string save;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
    }
    auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require || failures > 0 ? 1 : 0;
    };

    const CTrack track = loopTrack();
    if (!glfwInit())
        return skip("no window system (GLFW)");
    std::vector<LandWorld::PackedChunk> chunks;
    {
        LandWorld world;
        while (!world.takePacked(true, 1.0f, chunks))
        {
        }
    }

    std::vector<unsigned char> opengl[kShots];
    std::string error;
    const bool glDrew = drawOpenGL(track, chunks, opengl, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the sea, the island and the ride");
    for (int shot = 0; shot < kShots; ++shot)
        if (!save.empty() && !opengl[shot].empty())
            savePpm(save + "-opengl-" + std::to_string(shot) + ".ppm", opengl[shot]);

    std::printf("%s\n", failures == 0 ? "SeaParityCheck passed" : "SeaParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
