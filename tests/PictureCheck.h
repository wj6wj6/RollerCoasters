// For the checks that draw a picture on the graphics card and look at it (the
// *ParityCheck ones, OpenGL's beside Vulkan's, the Ray*Check ones and
// VulkanGameCheck): their command line, their hidden windows, a frame read
// back from either renderer, two pictures compared, one written to a file.
// A picture is RGBA bytes, the top row first.
#pragma once

#include "Expect.h"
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

// The command line. A computer without a Vulkan card, or without a screen,
// skips the drawing unless --require (tests/linux passes it).
struct CheckOptions
{
    bool require = false;           // --require
    bool requireValidation = false; // --require-validation: fail without the layer
    std::string save;               // --save <prefix>: write the pictures there

    CheckOptions(int argc, char **argv)
    {
        for (int i = 1; i < argc; ++i)
        {
            if (std::strcmp(argv[i], "--require") == 0)
                require = true;
            else if (std::strcmp(argv[i], "--require-validation") == 0)
                requireValidation = true;
            else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
                save = argv[++i];
        }
    }

    // main()'s result when nothing can be drawn, and why it cannot. (What
    // was checked before that still counts.)
    int skip(const std::string &why) const
    {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require || failures > 0 ? 1 : 0;
    }

    // What the validation layer said of a renderer's whole run (and of
    // another run's errors, if there was one).
    void checkValidation(const VulkanRenderer::Info &info, int otherErrors = 0) const
    {
        if (requireValidation)
            expect(info.validation, "the validation layer was on");
        if (info.validation)
            expect(info.validationErrors + otherErrors == 0,
                   "the validation layer found no errors");
    }
};

// Whether a check's own switch is on the command line.
inline bool given(int argc, char **argv, const char *option)
{
    return std::any_of(argv + 1, argv + argc,
                       [&](const char *arg) { return std::strcmp(arg, option) == 0; });
}

// The Vulkan loader, a card and GLFW (glfwTerminate() when done), or why not.
inline bool startVulkan(std::string &why)
{
    if (volkInitialize() != VK_SUCCESS)
    {
        why = "no Vulkan loader";
        return false;
    }
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
    {
        why = probe.error;
        return false;
    }
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
    {
        why = "no window system (GLFW)";
        return false;
    }
    return true;
}

// A hidden window for a VulkanRenderer; null with `error` set when refused.
inline GLFWwindow *vulkanWindow(const char *title, int width, int height, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (!window)
        error = "no Vulkan window";
    return window;
}

// A hidden window with an OpenGL context (GLFW's defaults: 24 bits of depth, 8
// of stencil), made current and its functions loaded; null with `error` set when refused.
inline GLFWwindow *openGlWindow(const char *title, int width, int height, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (!window)
    {
        error = "no OpenGL window";
        return nullptr;
    }
    glfwMakeContextCurrent(window);
    int w = 0, h = 0;
    glfwGetFramebufferSize(window, &w, &h);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) ||
        !GLAD_GL_VERSION_2_0)
        error = "OpenGL 2.0 functions not found";
    else if (w != width || h != height)
        error = "the OpenGL window is not " + std::to_string(width) + "x" + std::to_string(height);
    else
        return window;
    glfwDestroyWindow(window);
    return nullptr;
}

// The picture in the current OpenGL window's back buffer.
inline std::vector<unsigned char> readBack(int width, int height)
{
    glFinish();
    const size_t row = static_cast<size_t>(width) * 4;
    std::vector<unsigned char> upsideDown(row * static_cast<size_t>(height)), rgba;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, upsideDown.data());
    rgba.resize(upsideDown.size());
    for (int y = 0; y < height; ++y)
        std::memcpy(&rgba[static_cast<size_t>(y) * row],
                    &upsideDown[static_cast<size_t>(height - 1 - y) * row], row);
    return rgba;
}

// OpenGL's lights as TrainView::drawFrame sets them with Lighting off, to be
// set after the camera.
inline void fixedLights()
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

inline constexpr float kBlack[4] = {0.0f, 0.0f, 0.0f, 1.0f};

// One frame drawn by Vulkan and read back (a few tries: a resize or an
// out-of-date swapchain may skip a frame).
inline bool captureFrame(VulkanRenderer &renderer, const float background[4],
                         const std::vector<VulkanRenderer::Overlay *> &overlays, int width,
                         int height, std::vector<unsigned char> &rgba, std::string &error)
{
    if (!renderer.captureNext())
    {
        error = "the swapchain's pictures cannot be copied from";
        return false;
    }
    uint32_t w = 0, h = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (!renderer.drawFrame(background, error, VulkanRenderer::Workload(), overlays))
            return false;
        if (renderer.captured(rgba, w, h))
        {
            if (w == static_cast<uint32_t>(width) && h == static_cast<uint32_t>(height))
                return true;
            error = "the Vulkan picture is " + std::to_string(w) + "x" + std::to_string(h);
            return false;
        }
    }
    error = "no frame was read back";
    return false;
}

// How many pixels differ by more than `tolerance` in a colour channel (alpha
// is not compared: the window's is not shown), and the most any differs.
inline int differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
                     int tolerance, int &most)
{
    int count = 0;
    most = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
    {
        int worst = 0;
        for (size_t c = 0; c < 3; ++c)
            worst = (std::max)(worst, std::abs(int(a[i + c]) - int(b[i + c])));
        most = (std::max)(most, worst);
        if (worst > tolerance)
            ++count;
    }
    return count;
}

inline void savePpm(const std::string &path, const std::vector<unsigned char> &rgba, int width,
                    int height)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << width << " " << height << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}
