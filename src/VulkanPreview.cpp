/************************************************************************
     File:        VulkanPreview.cpp

     Comment:     See VulkanPreview.h.

*************************************************************************/
#include "VulkanPreview.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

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

struct Window
{
    VulkanRenderer renderer;
    bool escape = false;
    // The keys' settings (see VulkanPreview.h)
    int framesInFlight = 2;
    double cpuWorkMs = 0.0;
    double gpuWorkMs = 0.0;
    int clears = 0; // extra clears now, tuned towards gpuWorkMs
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
        const int steps = static_cast<int>(sizeof(kGpuWorkMs) / sizeof(kGpuWorkMs[0]));
        int next = 0;
        for (int i = 0; i < steps; ++i)
            if (kGpuWorkMs[i] == window.gpuWorkMs)
                next = (i + 1) % steps;
        window.gpuWorkMs = kGpuWorkMs[next];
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

void onResize(GLFWwindow *window, int, int)
{
    static_cast<Window *>(glfwGetWindowUserPointer(window))->renderer.resized();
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
    Window window;
    window.framesInFlight = settings.framesInFlight;
    window.cpuWorkMs = settings.cpuWorkMs;
    window.gpuWorkMs = settings.gpuWorkMs;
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
        double halfAt = start; // when the second half of `frames` began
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
            const float hour =
                settings.startHour + static_cast<float>(now - start) * settings.hoursPerSecond;
            float rgba[4] = {0.5f, 0.5f, 0.5f, 1.0f};
            if (settings.skyColor)
                settings.skyColor(hour, rgba);
            // Made-up work (C and G): the processor's inside drawFrame, after
            // the fence, where it can overlap the card only with 2 or more
            // frames in flight.
            VulkanRenderer::Workload work;
            work.recordMs = window.cpuWorkMs;
            work.extraClears = window.clears;
            if (!window.renderer.drawFrame(rgba, result.error, work))
            {
                result.end = End::Failed;
                break;
            }
            ++drawn;
            const VulkanRenderer::Info &frame = window.renderer.info();
            window.clears =
                tuneClears(window.clears, window.gpuWorkMs, frame.gpuMs, frame.gpuClears);
            fenceSum += frame.fenceWaitMs;
            acquireSum += frame.acquireWaitMs;
            if (frame.gpuMs >= 0.0)
            {
                gpuSum += frame.gpuMs;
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
                    break;
                }
            }
            if (now - titleAt >= kTitleSeconds)
            {
                const VulkanRenderer::Info &info = window.renderer.info();
                const uint64_t frames = info.frames - titleFrames;
                const double perFrame = frames > 0 ? 1.0 / static_cast<double>(frames) : 0.0;
                char gpu[48] = "gpu ?";
                if (gpuCount > 0)
                    std::snprintf(gpu, sizeof(gpu), "gpu %.1f ms (work %.0f ms)", gpuSum / gpuCount,
                                  window.gpuWorkMs);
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
