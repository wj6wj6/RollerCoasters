// Step 4 of the move to Vulkan (docs/adr/0022): the interface must look the same drawn by
// either renderer. Lays out one screen with every kind of widget (panel, text, buttons, a
// disabled one, toggle, slider, list, icons, slots, see-through fill), draws it over the same
// colour with OpenGL (GuiGl.h, read back with glReadPixels) and with Vulkan (VulkanGui.h, read
// back with VulkanRenderer::captureNext), and compares the two pictures pixel by pixel. Both
// draw the same vertices (ui::triangles) with the same matrix (Gui::projection), so the only
// difference allowed is rounding in the blend (at most 2 of 255 in a channel).
//
// On Linux CI that is llvmpipe (OpenGL) and lavapipe (Vulkan) under Xvfb, with the validation
// layer when it is installed. A computer without a Vulkan card, or without a screen, skips it
// unless --require (tests/linux passes it); --require-validation also fails it when the
// validation layer is missing (CI). --save <prefix> writes both pictures as
// <prefix>-opengl.ppm and <prefix>-vulkan.ppm, to look at.
#include "Ui/Gui.h"
#include "Ui/GuiGl.h"
#include "VulkanGui.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480; // GUI scale 2
const float kSky[4] = {0.35f, 0.55f, 0.85f, 1.0f};
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

void layOut(ui::Gui &gui)
{
    gui.beginFrame(kWidth, kHeight);
    gui.fill({0, 0, gui.width(), 14}, ui::kDim);
    gui.text(gui.width() / 2, 3, "Same picture, two renderers", ui::kWhite, ui::Align::Center);
    gui.panel({8, 20, 200, 150});
    gui.text(16, 28, "Video Settings");
    bool on = true, off = false;
    gui.toggle({16, 40, 184, 20}, "VSync", on);
    gui.toggle({16, 62, 184, 20}, "Clouds", off);
    float value = 0.37f;
    gui.slider({16, 84, 184, 20}, "Speed", value, 0.0f, 1.0f, 2);
    int option = 1;
    gui.cycle({16, 106, 184, 20}, "Frames in Flight", {"1", "2", "3"}, option);
    gui.button({16, 128, 90, 20}, "Done");
    gui.button({110, 128, 90, 20}, "Locked", false);
    int selected = 2, scroll = 0;
    gui.list({216, 20, 96, 80}, {"Coaster.txt", "Loop", "Helix", "Bunny hop", "Long"}, selected,
             scroll);
    std::string name = "Track 7";
    gui.textField({216, 104, 96, 18}, name, 20);
    for (int i = 0; i < 5; ++i)
    {
        const int x = 8 + i * 24;
        gui.skin({x, 180, 22, 22}, i == 1 ? ui::UiAtlas::SLOT_SELECTED : ui::UiAtlas::SLOT);
        gui.icon(x + 3, 183, static_cast<ui::UiAtlas::IconId>(i));
    }
    gui.fill({140, 180, 60, 22}, {255, 80, 40, 128}); // half see-through: the blend
    gui.text(gui.width() - 4, gui.height() - 12, "lowercase & symbols: {[(0.5)]}", ui::kYellow,
             ui::Align::Right);
}

void savePpm(const std::string &path, const std::vector<unsigned char> &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

// OpenGL: a window with a GL context, cleared and drawn as TrainView draws the menu.
bool drawOpenGL(std::vector<unsigned char> &rgba, std::string &error)
{
    glfwDefaultWindowHints();
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "GuiParityCheck OpenGL", nullptr, nullptr);
    if (!window)
    {
        error = "no OpenGL window";
        return false;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
    {
        error = "OpenGL functions not found";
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
    ui::Gui gui;
    layOut(gui);
    ui::GuiRenderer renderer;
    glViewport(0, 0, kWidth, kHeight);
    glClearColor(kSky[0], kSky[1], kSky[2], kSky[3]);
    glClear(GL_COLOR_BUFFER_BIT);
    renderer.draw(gui);
    glFinish();
    // glReadPixels reads from the bottom row up; flip to top down.
    std::vector<unsigned char> upsideDown(static_cast<size_t>(kWidth) * kHeight * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, upsideDown.data());
    rgba.resize(upsideDown.size());
    const size_t row = static_cast<size_t>(kWidth) * 4;
    for (int y = 0; y < kHeight; ++y)
        std::memcpy(&rgba[y * row], &upsideDown[(kHeight - 1 - y) * row], row);
    const GLenum glError = glGetError();
    renderer.forget();
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (glError != GL_NO_ERROR)
    {
        error = "OpenGL error " + std::to_string(glError);
        return false;
    }
    return true;
}

// Vulkan: a window with no OpenGL, the renderer and VulkanGui, the frame read back.
bool drawVulkan(std::vector<unsigned char> &rgba, VulkanRenderer::Info &info, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "GuiParityCheck Vulkan", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        VulkanRenderer renderer;
        VulkanGui gui;
        ui::Gui screen;
        layOut(screen);
        if (renderer.start(window, error) && gui.start(renderer, error))
        {
            gui.set(screen);
            if (!renderer.captureNext())
                error = "the swapchain's pictures cannot be copied from";
            else
            {
                uint32_t width = 0, height = 0;
                // a resize or an out-of-date swapchain may skip a frame: a few tries
                for (int i = 0; i < 5 && !ok; ++i)
                {
                    if (!renderer.drawFrame(kSky, error, VulkanRenderer::Workload(), {&gui}))
                        break;
                    ok = renderer.captured(rgba, width, height);
                }
                if (ok && (width != static_cast<uint32_t>(kWidth) ||
                           height != static_cast<uint32_t>(kHeight)))
                {
                    error = "the Vulkan picture is " + std::to_string(width) + "x" +
                            std::to_string(height);
                    ok = false;
                }
                else if (!ok && error.empty())
                    error = "no frame was read back";
            }
        }
        gui.stop();
        renderer.stop();
        info = renderer.info();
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
        return require ? 1 : 0;
    };

    // The vertices both renderers draw: two triangles for each quad.
    {
        ui::Gui gui;
        layOut(gui);
        std::vector<ui::Vertex> vertices;
        ui::triangles(gui.quads(), vertices);
        expect(!gui.quads().empty() && vertices.size() == gui.quads().size() * 6,
               "six vertices for each quad");
        expect(sizeof(ui::Vertex) == 20, "a vertex is 20 bytes, as the pipeline reads it");
        float m[16];
        gui.projection(m);
        // pixel (0, 0) to the top left corner, (640, 480) to the bottom right, in OpenGL
        const float left = m[0] * 0.0f + m[12], top = m[5] * 0.0f + m[13];
        const float right = m[0] * kWidth + m[12], bottom = m[5] * kHeight + m[13];
        expect(left == -1.0f && top == 1.0f && right == 1.0f && bottom == -1.0f,
               "the projection puts the window's corners on OpenGL's");
    }

    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");

    std::string error;
    std::vector<unsigned char> gl, vk;
    VulkanRenderer::Info info;
    const bool glDrew = drawOpenGL(gl, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    error.clear();
    const bool vkDrew = drawVulkan(vk, info, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the screen");
    expect(vkDrew, "Vulkan drew the screen");
    std::printf("Vulkan on %s, %s, validation %s\n", info.gpu.c_str(), info.format.c_str(),
                info.validation ? "on" : "not installed");
    if (requireValidation)
        expect(info.validation, "the validation layer was on");
    if (info.validation)
        expect(info.validationErrors == 0, "the validation layer found no errors");

    if (!save.empty())
    {
        if (glDrew)
            savePpm(save + "-opengl.ppm", gl);
        if (vkDrew)
            savePpm(save + "-vulkan.ppm", vk);
    }
    if (glDrew && vkDrew && gl.size() == vk.size())
    {
        int different = 0, worst = 0, firstX = -1, firstY = -1;
        for (size_t i = 0; i < gl.size(); i += 4)
        {
            int most = 0;
            for (size_t c = 0; c < 3; ++c) // alpha is not shown
                most = (std::max)(most, std::abs(static_cast<int>(gl[i + c]) - vk[i + c]));
            worst = (std::max)(worst, most);
            if (most > 2 && different++ == 0)
            {
                firstX = static_cast<int>(i / 4 % kWidth);
                firstY = static_cast<int>(i / 4 / kWidth);
            }
        }
        std::printf("%d of %d pixels differ by more than 2 (the most %d)", different,
                    kWidth * kHeight, worst);
        if (different > 0)
        {
            const size_t i = (static_cast<size_t>(firstY) * kWidth + firstX) * 4;
            std::printf(", first at %d,%d: OpenGL %d %d %d, Vulkan %d %d %d", firstX, firstY, gl[i],
                        gl[i + 1], gl[i + 2], vk[i], vk[i + 1], vk[i + 2]);
        }
        std::printf("\n");
        expect(different == 0, "OpenGL and Vulkan drew the same picture");
        // and something was drawn: the sky alone would match too
        int sky = 0;
        for (size_t i = 0; i < vk.size(); i += 4)
            sky += std::abs(vk[i + 2] - static_cast<int>(kSky[2] * 255.0f + 0.5f)) <= 1 &&
                   std::abs(vk[i] - static_cast<int>(kSky[0] * 255.0f + 0.5f)) <= 1;
        expect(sky < kWidth * kHeight * 9 / 10, "the interface covers part of the sky");
    }

    std::printf("%s\n", failures == 0 ? "GuiParityCheck passed" : "GuiParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
