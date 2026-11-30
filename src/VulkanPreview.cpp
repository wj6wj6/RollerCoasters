/************************************************************************
     File:        VulkanPreview.cpp

     Comment:     See VulkanPreview.h.

*************************************************************************/
#include "VulkanPreview.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <cmath>
#include <cstdio>

namespace VulkanPreview
{
namespace
{
const int kStartWidth = 1180;
const int kStartHeight = 720;
const double kTitleSeconds = 0.5; // the title's numbers change this often

struct Window
{
    VulkanRenderer renderer;
    bool escape = false;
};

void reportGlfwError(int code, const char *description)
{
    std::fprintf(stderr, "GLFW error %d: %s\n", code, description);
}

void onKey(GLFWwindow *window, int key, int, int action, int)
{
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
        static_cast<Window *>(glfwGetWindowUserPointer(window))->escape = true;
}

void onResize(GLFWwindow *window, int, int)
{
    static_cast<Window *>(glfwGetWindowUserPointer(window))->renderer.resized();
}
} // namespace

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
    Window window;
    glfwSetWindowUserPointer(glfwWindow, &window);
    glfwSetKeyCallback(glfwWindow, onKey);
    glfwSetFramebufferSizeCallback(glfwWindow, onResize);

    if (window.renderer.start(glfwWindow, result.error))
    {
        result.end = End::Closed;
        const double start = glfwGetTime();
        double titleAt = start;
        uint64_t titleFrames = 0;
        int drawn = 0;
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
            const double now = glfwGetTime();
            const float hour =
                settings.startHour + static_cast<float>(now - start) * settings.hoursPerSecond;
            float rgba[4] = {0.5f, 0.5f, 0.5f, 1.0f};
            if (settings.skyColor)
                settings.skyColor(hour, rgba);
            if (!window.renderer.drawFrame(rgba, result.error))
            {
                result.end = End::Failed;
                break;
            }
            ++drawn;
            if (settings.frames > 0)
            {
                if (drawn == settings.frames / 2)
                    glfwSetWindowSize(glfwWindow, kStartWidth / 2, kStartHeight / 2);
                if (drawn >= settings.frames)
                    break;
            }
            if (now - titleAt >= kTitleSeconds)
            {
                const VulkanRenderer::Info &info = window.renderer.info();
                const double fps = static_cast<double>(info.frames - titleFrames) / (now - titleAt);
                char title[256];
                std::snprintf(title, sizeof(title),
                              "Train and Roller Coaster (Vulkan preview)  %s  %.0f fps  %s  "
                              "Esc: back to OpenGL",
                              clockText(hour).c_str(), fps, info.gpu.c_str());
                glfwSetWindowTitle(glfwWindow, title);
                titleAt = now;
                titleFrames = info.frames;
            }
        }
    }
    result.info = window.renderer.info();
    glfwGetFramebufferSize(glfwWindow, &result.windowWidth, &result.windowHeight);
    window.renderer.stop();
    glfwDestroyWindow(glfwWindow);
    glfwTerminate();
    return result;
}
} // namespace VulkanPreview
