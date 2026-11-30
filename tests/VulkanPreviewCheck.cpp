// Runs the Vulkan preview window (VulkanPreview.h) for real: on Linux CI that is lavapipe (Vulkan
// drawn by the processor) under Xvfb, with the validation layer when it is installed. It draws
// frames, makes the window smaller half way (so the swapchain is made again) and checks that
// every frame was shown, the swapchain followed the window, and the validation layer found no
// mistakes. --require-validation fails the run if the layer is not installed (Linux CI has it,
// tests/linux -DROLLERCOASTERS_REQUIRE_VALIDATION=ON); without it, the layer is used when
// installed and a computer with no Vulkan card (a Windows build machine) skips the check.
#include "VulkanPreview.h"
#include "VulkanProbe.h"

#include <cstdio>
#include <cstring>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

// A colour that changes with the hour, so every frame clears to a new one.
void testSky(float hour, float rgb[3])
{
    rgb[0] = hour / 24.0f;
    rgb[1] = 0.5f;
    rgb[2] = 1.0f - hour / 24.0f;
}
} // namespace

int main(int argc, char **argv)
{
    bool requireValidation = false;
    for (int i = 1; i < argc; ++i)
        requireValidation = requireValidation || std::strcmp(argv[i], "--require-validation") == 0;

    if (!requireValidation)
    {
        const VulkanProbe::Report probe = VulkanProbe::probe();
        if (probe.chosen < 0)
        {
            std::printf("skipped: %s\n", probe.error.c_str());
            return 0;
        }
    }

    VulkanPreview::Settings settings;
    settings.skyColor = testSky;
    settings.frames = 40;
    const VulkanPreview::Result result = VulkanPreview::run(settings);
    const VulkanRenderer::Info &info = result.info;
    std::printf("GPU %s, %s, %u images, last %ux%u (window %dx%d), %d swapchains, validation %s\n",
                info.gpu.c_str(), info.format.c_str(), info.images, info.width, info.height,
                result.windowWidth, result.windowHeight, info.swapchainsMade,
                info.validation ? "on" : "not installed");
    if (!result.error.empty())
        std::printf("error: %s\n", result.error.c_str());

    expect(result.end == VulkanPreview::End::Closed, "the preview ran its frames and ended");
    expect(info.frames >= 38, "(nearly) every frame was shown"); // a resize may skip one or two
    expect(info.swapchainsMade >= 2, "the swapchain was made again for the smaller window");
    // (the window manager may refuse the smaller size, as KWin does for a window
    // that filled a 2x-scaled screen: the swapchain follows the window either way)
    expect(info.width > 0 && static_cast<int>(info.width) == result.windowWidth &&
               static_cast<int>(info.height) == result.windowHeight,
           "the last swapchain has the window's size");
    if (requireValidation || info.validation)
    {
        expect(info.validation, "the validation layer was on");
        expect(info.validationErrors == 0, "the validation layer found no errors");
    }
    else
        std::printf("skipped: the validation layer is not installed\n");
    expect(VulkanPreview::clockText(14.5f) == "14:30" &&
               VulkanPreview::clockText(24.25f) == "00:15",
           "the title's clock");

    std::printf("%s\n", failures == 0 ? "VulkanPreviewCheck passed" : "VulkanPreviewCheck FAILED");
    return failures == 0 ? 0 : 1;
}
