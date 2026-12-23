// Step 5 of the move to Vulkan (docs/adr/0022): the block island must look the same drawn three
// ways. The flat island (LandWorld::takePacked, no OpenGL) is drawn from one camera, lit with
// TrainView's fixed lights (Lighting off), by
//   1. OpenGL's fixed pipeline (BlockMesh::useShader(false)), as before this step,
//   2. OpenGL with the blocks shader (BlockMesh::Lights, the default now), and
//   3. Vulkan (VulkanTerrain, read back with VulkanRenderer::captureNext),
// and 1 is compared with 2 (the shader does what the fixed lights did), 2 with 3 (Vulkan draws
// what OpenGL draws). Also checks BlockMesh::basicLights against the lights OpenGL reports, the
// depth buffer (blocks behind others hidden) and the alpha cut (leaves have holes). Step 10e adds
// a pond and a glass tank (the flat island has neither; SeeThroughBlocks.h), drawn last and
// blended as LandWorld::drawWater draws them (BlockMesh::Arena::drawSeeThrough, the alpha test
// off; Vulkan: VulkanTerrain::seeThrough()), with the glass made clearer than the built-in
// one, as a texture pack's may be (alpha at most 0.5, which the alpha cut would drop), and
// checked where they are: Vulkan drawn again without them, the pixels that changed compared.
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips it unless --require
// (tests/linux passes it); --require-validation also fails it without the layer. --save <prefix>
// writes <prefix>-fixed.ppm, -shader.ppm and -vulkan.ppm, to look at. --scenery draws the big
// island instead (slower to build), from a camera you may want to change here.
#include "BlockMesh.h"
#include "Frustum.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "SeeThroughBlocks.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"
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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const float kSky[4] = {0.0f, 0.0f, 0.3f, 0.0f}; // TrainView's clear colour, Lighting off
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

struct Camera
{
    float projection[16], view[16], viewProjection[16];
};

Camera camera(bool scenery)
{
    Camera c;
    // looking down across the flat island's grass towards its trees, near
    // enough for the leaves' holes and far enough for the mip levels
    const float eye[3] = {scenery ? -160.0f : -70.0f, scenery ? 90.0f : 28.0f,
                          scenery ? 160.0f : 70.0f};
    const float centre[3] = {scenery ? 0.0f : 10.0f, scenery ? 10.0f : 2.0f,
                             scenery ? 0.0f : -10.0f};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, c.projection);
    lookAt(eye, centre, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

void savePpm(const std::string &path, const std::vector<unsigned char> &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

// The textures both renderers are given: LandTextures', but the glass clearer (step 10e). The
// built-in glass and water are more than half opaque, so the alpha cut (GL_GREATER 0.5, and
// blocks.frag's discard) would keep them anyway; a texture pack's glass may not be. OpenGL
// draws the see-through blocks with the alpha test off, Vulkan with blocks.frag's kSeeThrough:
// at 0.6 of its alpha the clear part of the glass is at most 0.5, so without kSeeThrough
// Vulkan would drop it.
PixelArt::Image texture(int t)
{
    PixelArt::Image pixels = LandTextures::make(t);
    if (t == LandTextures::WINDOW)
        for (size_t i = 3; i < pixels.size(); i += 4)
            pixels[i] = static_cast<unsigned char>(pixels[i] * 3 / 5);
    return pixels;
}

// How many pixels differ by more than `tolerance` in a colour channel (alpha is not compared:
// the window's alpha is not shown), and the most any differs.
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

// TrainView::drawFrame's lights when Lighting is off, set the way it sets them: after the
// camera, so their directions are in world space.
void fixedLights()
{
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glEnable(GL_LIGHT2);
    const GLfloat position1[] = {0, 1, 1, 0}, position2[] = {1, 0, 0, 0},
                  position3[] = {0, -1, 0, 0};
    const GLfloat yellow[] = {0.5f, 0.5f, .1f, 1.0}, white[] = {1.0f, 1.0f, 1.0f, 1.0};
    const GLfloat blue[] = {.1f, .1f, .3f, 1.0}, gray[] = {.3f, .3f, .3f, 1.0};
    glLightfv(GL_LIGHT0, GL_POSITION, position1);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, white);
    glLightfv(GL_LIGHT0, GL_AMBIENT, gray);
    glLightfv(GL_LIGHT1, GL_POSITION, position2);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, yellow);
    glLightfv(GL_LIGHT2, GL_POSITION, position3);
    glLightfv(GL_LIGHT2, GL_DIFFUSE, blue);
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

// OpenGL: the island as LandWorld::draw() draws it, twice (fixed lights, then the shader).
bool drawOpenGL(const std::vector<LandWorld::PackedChunk> &chunks, const Camera &cam,
                std::vector<unsigned char> &fixed, std::vector<unsigned char> &shader,
                std::vector<unsigned char> &shaderWithout, bool &lightsMatch, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "TerrainParityCheck OpenGL", nullptr, nullptr);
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
    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width != kWidth || height != kHeight)
    {
        error =
            "the OpenGL window is not " + std::to_string(kWidth) + "x" + std::to_string(kHeight);
        glfwDestroyWindow(window);
        return false;
    }

    // the textures by name, the meshes in an arena (LandWorld::prepare's work)
    std::vector<unsigned int> names(LandTextures::TEXTURE_COUNT);
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        names[static_cast<size_t>(t)] =
            PixelArt::upload(texture(t), LandTextures::repeatsVertically(t));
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
    const Frustum view(cam.viewProjection);
    std::vector<const BlockMesh::Mesh *> visibleSolids, visiblePlants, visibleSeeThrough;
    for (size_t i = 0; i < chunks.size(); ++i)
        if (view.sees(chunks[i].lo, chunks[i].hi))
        {
            visibleSolids.push_back(&solids[i]);
            visiblePlants.push_back(&plants[i]);
            // LandWorld::drawSeeThrough's order: each chunk's water, its glass
            visibleSeeThrough.push_back(&waters[i]);
            visibleSeeThrough.push_back(&glasses[i]);
        }

    for (int pass = 0; pass < 2; ++pass)
    {
        glViewport(0, 0, kWidth, kHeight);
        glClearColor(kSky[0], kSky[1], kSky[2], kSky[3]);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadMatrixf(cam.projection);
        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(cam.view);
        fixedLights();
        if (pass == 0)
        {
            // what OpenGL reports, as the shader will be given it
            BlockMesh::Lights reported;
            const BlockMesh::Lights expected = BlockMesh::basicLights(false);
            lightsMatch = BlockMesh::fixedLights(reported) && reported.on;
            for (int i = 0; i < 3 && lightsMatch; ++i)
                for (int k = 0; k < 3; ++k)
                    lightsMatch =
                        lightsMatch &&
                        std::fabs(reported.ambient[k] - expected.ambient[k]) < 1e-4f &&
                        std::fabs(reported.direction[i][k] - expected.direction[i][k]) < 1e-4f &&
                        std::fabs(reported.diffuse[i][k] - expected.diffuse[i][k]) < 1e-4f;
        }
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glEnable(GL_ALPHA_TEST); // as LandWorld::draw does without a shader
        glAlphaFunc(GL_GREATER, 0.5f);
        BlockMesh::useShader(pass == 1);
        // the solid faces' backs culled, as LandWorld::draw() (ADR 0029;
        // Vulkan: setCullSolidBacks, step 10l)
        arena.draw(visibleSolids, 0, BlockMesh::Faces::CullSolidBacks);
        arena.draw(visiblePlants, 0);
        glDisable(GL_ALPHA_TEST);
        if (pass == 1)
            shaderWithout = readBack(); // (to see where the water and the glass are)
        // step 10e: the water and the glass last, blended (LandWorld::drawWater)
        arena.drawSeeThrough(visibleSeeThrough, 0);
        (pass == 0 ? fixed : shader) = readBack();
    }
    BlockMesh::useShader(true);
    const GLenum glError = glGetError();
    arena.release();
    glDeleteTextures(static_cast<GLsizei>(names.size()), names.data());
    BlockMesh::forgetShader();
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (glError != GL_NO_ERROR)
    {
        error = "OpenGL error " + std::to_string(glError);
        return false;
    }
    return true;
}

// Vulkan: a window with no OpenGL, the renderer and VulkanTerrain, two frames read back: the
// island with the water and the glass after the rest (`rgba`), then without them (`without`,
// to see where they are), from the same upload.
bool drawVulkan(const std::vector<LandWorld::PackedChunk> &chunks, const Camera &cam,
                std::vector<unsigned char> &rgba, std::vector<unsigned char> &without,
                VulkanRenderer::Info &info, int &chunksDrawn, int &draws, int &seeThroughDraws,
                std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "TerrainParityCheck Vulkan", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        VulkanRenderer renderer;
        VulkanTerrain terrain;
        std::vector<VulkanTerrain::Picture> pictures(LandTextures::TEXTURE_COUNT);
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
        {
            pictures[static_cast<size_t>(t)].pixels = texture(t);
            pictures[static_cast<size_t>(t)].repeat = LandTextures::repeatsVertically(t);
        }
        terrain.setCullSolidBacks(true);
        if (renderer.start(window, error) &&
            terrain.start(renderer, error, nullptr, std::move(pictures)) &&
            terrain.upload(chunks, error))
        {
            terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
            auto capture = [&](bool seeThrough, std::vector<unsigned char> &out) {
                if (!renderer.captureNext())
                {
                    error = "the swapchain's pictures cannot be copied from";
                    return false;
                }
                uint32_t width = 0, height = 0;
                bool got = false;
                for (int i = 0; i < 5 && !got; ++i)
                {
                    std::vector<VulkanRenderer::Overlay *> overlays = {&terrain};
                    if (seeThrough)
                        overlays.push_back(&terrain.seeThrough());
                    if (!renderer.drawFrame(kSky, error, VulkanRenderer::Workload(), overlays))
                        return false;
                    got = renderer.captured(out, width, height);
                }
                if (got && (width != static_cast<uint32_t>(kWidth) ||
                            height != static_cast<uint32_t>(kHeight)))
                {
                    error = "the Vulkan picture is " + std::to_string(width) + "x" +
                            std::to_string(height);
                    return false;
                }
                if (!got && error.empty())
                    error = "no frame was read back";
                return got;
            };
            ok = capture(true, rgba);
            chunksDrawn = terrain.chunksDrawn();
            draws = terrain.drawCalls();
            seeThroughDraws = terrain.windowSeeThroughDraws();
            if (ok && !capture(false, without))
            {
                error = "without the water and the glass: " + error;
                ok = false;
            }
        }
        terrain.stop();
        renderer.stop();
        info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}
} // namespace

int main(int argc, char **argv)
{
    bool require = false, requireValidation = false, scenery = false;
    std::string save;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--scenery") == 0)
            scenery = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
    }
    auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        // what was checked before (the meshes, the mip levels) still counts
        return require || failures > 0 ? 1 : 0;
    };

    // The island's chunks, as VulkanTerrain is given them, without OpenGL.
    std::vector<LandWorld::PackedChunk> chunks;
    {
        const auto start = std::chrono::steady_clock::now();
        LandWorld world;
        while (!world.takePacked(!scenery, 1.0f, chunks))
        {
        }
        if (!scenery) // step 10e: a pond and a glass tank
        {
            chunks.push_back(pond());
            chunks.push_back(tank());
        }
        const double seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        size_t quads = 0;
        for (const LandWorld::PackedChunk &chunk : chunks)
            quads += (chunk.solid.memory.size() + chunk.plant.memory.size()) / 4;
        std::printf("%s island: %zu chunks, %zu quads, built in %.1f s\n",
                    scenery ? "scenery" : "flat", chunks.size(), quads, seconds);
        expect(!chunks.empty() && quads > 0, "the island was meshed without OpenGL");
        bool numbered = true;
        for (const LandWorld::PackedChunk &chunk : chunks)
            for (const BlockMesh::Mesh *mesh : {&chunk.solid, &chunk.plant})
                for (const BlockMesh::Range &range : mesh->ranges)
                    numbered = numbered && range.texture < LandTextures::TEXTURE_COUNT &&
                               range.count % 4 == 0;
        expect(numbered, "every range names a LandTextures texture and holds whole quads");
    }

    // The mip levels both renderers are given: halving to 1 x 1.
    {
        const std::vector<PixelArt::Image> levels = PixelArt::mipmaps(LandTextures::make(0));
        bool halves = !levels.empty();
        for (size_t l = 1; l < levels.size(); ++l)
            halves = halves && PixelArt::sizeOf(levels[l]) * 2 == PixelArt::sizeOf(levels[l - 1]);
        expect(halves && PixelArt::sizeOf(levels.back()) == 1,
               "the mip levels halve down to 1 x 1");
    }

    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");

    const Camera cam = camera(scenery);
    std::vector<unsigned char> fixed, shaded, shadedWithout, vk, vkWithout;
    std::string error;
    bool lightsMatch = false;
    const bool glDrew = drawOpenGL(chunks, cam, fixed, shaded, shadedWithout, lightsMatch, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRenderer::Info info;
    int chunksDrawn = 0, draws = 0, seeThroughDraws = 0;
    error.clear();
    const bool vkDrew =
        drawVulkan(chunks, cam, vk, vkWithout, info, chunksDrawn, draws, seeThroughDraws, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the island twice (fixed lights, shader)");
    expect(lightsMatch, "BlockMesh::basicLights() is what OpenGL reports for TrainView's lights");
    expect(vkDrew, "Vulkan drew the island, with the water and the glass and without");
    std::printf("Vulkan on %s, %s, validation %s; %d of %zu chunks in view, %d draws, %d of the "
                "water and the glass\n",
                info.gpu.c_str(), info.format.c_str(), info.validation ? "on" : "not installed",
                chunksDrawn, chunks.size(), draws, seeThroughDraws);
    if (vkDrew)
        expect(seeThroughDraws > 0, "the water and the glass were drawn into the window");
    if (requireValidation)
        expect(info.validation, "the validation layer was on");
    if (info.validation)
        expect(info.validationErrors == 0, "the validation layer found no errors");

    if (!save.empty())
    {
        if (!fixed.empty())
            savePpm(save + "-fixed.ppm", fixed);
        if (!shaded.empty())
            savePpm(save + "-shader.ppm", shaded);
        if (!vk.empty())
            savePpm(save + "-vulkan.ppm", vk);
    }
    if (glDrew && vkDrew)
    {
        const int total = kWidth * kHeight;
        int most = 0;
        const int fixedVsShader = differing(fixed, shaded, 2, most);
        std::printf("fixed lights vs shader: %d of %d pixels differ by more than 2 (the most %d)\n",
                    fixedVsShader, total, most);
        expect(fixedVsShader * 1000 <= total,
               "the shader lights the blocks as the fixed lights did");
        const int openglVsVulkan = differing(shaded, vk, 2, most);
        std::printf("OpenGL vs Vulkan: %d of %d pixels differ by more than 2 (the most %d)\n",
                    openglVsVulkan, total, most);
        expect(openglVsVulkan * 200 <= total, "OpenGL and Vulkan drew the same island");
        // step 10e: the pond and the tank are too small a part of the picture for the 0.5%
        // above to see them, so where the water and the glass are (what they changed in
        // either picture: a renderer that left some out still shows them in the other's),
        // OpenGL and Vulkan are compared alone
        {
            int changed = 0, unlike = 0;
            const size_t size =
                (std::min)({vk.size(), vkWithout.size(), shaded.size(), shadedWithout.size()});
            for (size_t i = 0; i + 3 < size; i += 4)
            {
                int moved = 0, apart = 0;
                for (int c = 0; c < 3; ++c)
                {
                    moved = (std::max)(moved, std::abs(int(vk[i + c]) - int(vkWithout[i + c])));
                    moved =
                        (std::max)(moved, std::abs(int(shaded[i + c]) - int(shadedWithout[i + c])));
                    apart = (std::max)(apart, std::abs(int(vk[i + c]) - int(shaded[i + c])));
                }
                if (moved > 2)
                {
                    ++changed;
                    if (apart > 2)
                        ++unlike;
                }
            }
            std::printf("the water and the glass changed %d pixels in the pictures; there, "
                        "OpenGL and Vulkan differ in %d\n",
                        changed, unlike);
            expect(changed >= 500, "the water and the glass show in the pictures");
            expect(unlike * 20 <= changed,
                   "where they show, OpenGL and Vulkan drew the same water and glass");
        }
        // the island covers the lower part of the picture: not the clear colour there
        int ground = 0;
        for (int y = kHeight * 3 / 4; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
            {
                const unsigned char *p = &vk[(static_cast<size_t>(y) * kWidth + x) * 4];
                if (!(p[0] < 8 && p[1] < 8 && p[2] > 60 && p[2] < 90))
                    ++ground;
            }
        expect(ground * 2 > kWidth * kHeight / 4, "the island fills the bottom of the picture");
    }

    std::printf("%s\n", failures == 0 ? "TerrainParityCheck passed" : "TerrainParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
