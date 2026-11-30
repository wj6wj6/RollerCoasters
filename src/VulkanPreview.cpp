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
// G steps through these extra clears of the whole picture (made-up work for the card).
const int kGpuWork[] = {0, 20, 80, 320};
const double kCpuWorkMs = 8.0; // C: made-up work for the processor

struct Window
{
    VulkanRenderer renderer;
    bool escape = false;
    // The keys' settings (see VulkanPreview.h)
    int framesInFlight = 2;
    double cpuWorkMs = 0.0;
    int gpuWork = 0;
    bool vsync = true;
    bool changed = false; // a key changed one: the renderer takes it before the next frame
};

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
    case GLFW_KEY_G: {
        const int steps = static_cast<int>(sizeof(kGpuWork) / sizeof(kGpuWork[0]));
        int next = 0;
        for (int i = 0; i < steps; ++i)
            if (kGpuWork[i] == window.gpuWork)
                next = (i + 1) % steps;
        window.gpuWork = kGpuWork[next];
        break;
    }
    case GLFW_KEY_V:
        window.vsync = !window.vsync;
        break;
    default:
        return;
    }
    window.changed = true;
}

// The processor busy for a while, as a game's update would keep it: a
// loop, not a sleep, which on Windows may oversleep by 15 ms.
void busyFor(double milliseconds)
{
    const double until = glfwGetTime() + milliseconds / 1000.0;
    while (glfwGetTime() < until)
    {
    }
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
    window.framesInFlight = settings.framesInFlight;
    window.cpuWorkMs = settings.cpuWorkMs;
    window.gpuWork = settings.gpuWork;
    window.vsync = settings.vsync;
    window.renderer.setFramesInFlight(window.framesInFlight);
    window.renderer.setVsync(window.vsync);
    glfwSetWindowUserPointer(glfwWindow, &window);
    glfwSetKeyCallback(glfwWindow, onKey);
    glfwSetFramebufferSizeCallback(glfwWindow, onResize);

    double runStart = glfwGetTime();
    if (window.renderer.start(glfwWindow, result.error))
    {
        result.end = End::Closed;
        const double start = glfwGetTime();
        runStart = start;
        double titleAt = start;
        uint64_t titleFrames = 0;
        // sums over the title's half second, shown as averages
        double gpuSum = 0.0, fenceSum = 0.0, acquireSum = 0.0;
        int gpuCount = 0;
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
            if (window.changed)
            {
                window.changed = false;
                if (window.framesInFlight != window.renderer.info().framesInFlight)
                    window.renderer.setFramesInFlight(window.framesInFlight);
                window.renderer.setVsync(window.vsync);
            }
            // The game's work for the frame would go here (C makes some up).
            if (window.cpuWorkMs > 0.0)
                busyFor(window.cpuWorkMs);
            const double now = glfwGetTime();
            const float hour =
                settings.startHour + static_cast<float>(now - start) * settings.hoursPerSecond;
            float rgba[4] = {0.5f, 0.5f, 0.5f, 1.0f};
            if (settings.skyColor)
                settings.skyColor(hour, rgba);
            if (!window.renderer.drawFrame(rgba, result.error, window.gpuWork))
            {
                result.end = End::Failed;
                break;
            }
            ++drawn;
            const VulkanRenderer::Info &frame = window.renderer.info();
            fenceSum += frame.fenceWaitMs;
            acquireSum += frame.acquireWaitMs;
            if (frame.gpuMs >= 0.0)
            {
                gpuSum += frame.gpuMs;
                ++gpuCount;
            }
            if (settings.frames > 0)
            {
                if (settings.resize && drawn == settings.frames / 2)
                    glfwSetWindowSize(glfwWindow, kStartWidth / 2, kStartHeight / 2);
                if (drawn >= settings.frames)
                    break;
            }
            if (now - titleAt >= kTitleSeconds)
            {
                const VulkanRenderer::Info &info = window.renderer.info();
                const uint64_t frames = info.frames - titleFrames;
                const double perFrame = frames > 0 ? 1.0 / static_cast<double>(frames) : 0.0;
                char gpu[32] = "gpu ?";
                if (gpuCount > 0)
                    std::snprintf(gpu, sizeof(gpu), "gpu %.1f ms", gpuSum / gpuCount);
                // Where a frame's time goes: the processor's made-up work, the
                // card's time, and the processor waiting for the card (fence)
                // and for the screen (acquire).
                char title[384];
                std::snprintf(
                    title, sizeof(title),
                    "Vulkan preview  %s  %.0f fps  |  %d in flight  %s  |  cpu work %.0f ms  "
                    "%s  waited: fence %.1f ms  acquire %.1f ms  |  %s  |  1-3 C G V, Esc: OpenGL",
                    clockText(hour).c_str(), static_cast<double>(frames) / (now - titleAt),
                    info.framesInFlight, window.vsync ? "vsync" : info.presentMode.c_str(),
                    window.cpuWorkMs, gpu, fenceSum * perFrame, acquireSum * perFrame,
                    info.gpu.c_str());
                glfwSetWindowTitle(glfwWindow, title);
                titleAt = now;
                titleFrames = info.frames;
                gpuSum = fenceSum = acquireSum = 0.0;
                gpuCount = 0;
            }
        }
    }
    result.seconds = glfwGetTime() - runStart;
    result.info = window.renderer.info();
    glfwGetFramebufferSize(glfwWindow, &result.windowWidth, &result.windowHeight);
    window.renderer.stop();
    glfwDestroyWindow(glfwWindow);
    glfwTerminate();
    return result;
}
} // namespace VulkanPreview
