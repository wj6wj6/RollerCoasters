// Runs the Vulkan preview window (VulkanPreview.h) for real: on Linux CI that is lavapipe (Vulkan
// drawn by the processor) under Xvfb, with the validation layer when it is installed. It draws
// frames, makes the window smaller half way (so the swapchain is made again) and checks that
// every frame was shown, the swapchain followed the window, and the validation layer found no
// mistakes. --require-validation fails the run if the layer is not installed (Linux CI has it,
// tests/linux -DROLLERCOASTERS_REQUIRE_VALIDATION=ON); without it, the layer is used when
// installed and a computer with no Vulkan card (a Windows build machine) skips the check.
// Step 3 runs it again with one and three frames in flight and made-up work, with the layer's
// synchronisation checks on; --require-timestamps wants the card's time measured too.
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
    bool requireValidation = false, requireTimestamps = false;
    for (int i = 1; i < argc; ++i)
    {
        requireValidation = requireValidation || std::strcmp(argv[i], "--require-validation") == 0;
        requireTimestamps = requireTimestamps || std::strcmp(argv[i], "--require-timestamps") == 0;
    }

    if (!requireValidation && !requireTimestamps)
    {
        const VulkanProbe::Report probe = VulkanProbe::probe();
        if (probe.chosen < 0)
        {
            std::printf("skipped: %s\n", probe.error.c_str());
            return 0;
        }
    }

    // 1. Two frames in flight (the default), with a resize half way.
    VulkanPreview::Settings settings;
    settings.skyColor = testSky;
    settings.frames = 40;
    const VulkanPreview::Result result = VulkanPreview::run(settings);
    const VulkanRenderer::Info &info = result.info;
    std::printf("GPU %s, %s, %u images, last %ux%u (window %dx%d), %d swapchains, %s, "
                "validation %s\n",
                info.gpu.c_str(), info.format.c_str(), info.images, info.width, info.height,
                result.windowWidth, result.windowHeight, info.swapchainsMade,
                info.presentMode.c_str(),
                info.syncValidation ? "on, with synchronisation"
                : info.validation   ? "on"
                                    : "not installed");
    if (!result.error.empty())
        std::printf("error: %s\n", result.error.c_str());

    expect(result.end == VulkanPreview::End::Closed, "the preview ran its frames and ended");
    expect(info.frames >= 38, "(nearly) every frame was shown"); // a resize may skip one or two
    expect(info.framesInFlight == 2, "two frames in flight unless told");
    expect(info.swapchainsMade >= 2, "the swapchain was made again for the smaller window");
    // (the window manager may refuse the smaller size, as KWin does for a window
    // that filled a 2x-scaled screen: the swapchain follows the window either way)
    expect(info.width > 0 && static_cast<int>(info.width) == result.windowWidth &&
               static_cast<int>(info.height) == result.windowHeight,
           "the last swapchain has the window's size");
    expect(!requireTimestamps || info.gpuMs >= 0.0, "the card's time was measured (timestamps)");
    const bool checkValidation = requireValidation || info.validation;
    if (checkValidation)
    {
        expect(info.validation, "the validation layer was on");
        expect(!requireValidation || info.syncValidation, "synchronisation validation was on too");
        expect(info.validationErrors == 0, "the validation layer found no errors");
    }
    else
        std::printf("skipped: the validation layer is not installed\n");

    // 2. One and three frames in flight, with made-up work for the processor
    //    and the card and vsync off: still no mistake in the synchronisation.
    for (int inFlight : {1, 3})
    {
        VulkanPreview::Settings busy;
        busy.skyColor = testSky;
        busy.frames = 24;
        busy.framesInFlight = inFlight;
        busy.cpuWorkMs = 2.0;
        busy.gpuWorkMs = 2.0;
        busy.vsync = false;
        const VulkanPreview::Result run = VulkanPreview::run(busy);
        std::printf("%d in flight, cpu work 2 ms, gpu work 2 ms, %s: gpu %.2f ms, waited for "
                    "the fence %.2f ms\n",
                    inFlight, run.info.presentMode.c_str(), run.info.gpuMs, run.info.fenceWaitMs);
        char what[128];
        std::snprintf(what, sizeof(what), "%d in flight with work: every frame shown%s", inFlight,
                      checkValidation ? ", no validation errors" : "");
        expect(run.end == VulkanPreview::End::Closed && run.info.frames >= 22 &&
                   run.info.framesInFlight == inFlight &&
                   (!checkValidation || run.info.validationErrors == 0) &&
                   (!requireTimestamps || run.info.gpuMs > 0.0),
               what);
    }
    // 3. G's clears, against a made-up card where one clear takes 6 µs and the
    //    time read back is that of the frame two frames ago (2 in flight):
    //    from 0 to a 4 ms target it must settle near 666 clears without
    //    running far past it (the first version, which divided by the clears
    //    now, jumped to 50 000 in two frames).
    {
        const double perClear = 0.006;
        int sent[64] = {};
        int clears = 0, most = 0;
        for (int f = 0; f < 64; ++f)
        {
            sent[f] = clears;
            const int measured = f >= 2 ? sent[f - 2] : 0;
            const double gpuMs = f >= 2 ? (measured + 1) * perClear : -1.0;
            clears = VulkanPreview::tuneClears(clears, 4.0, gpuMs, measured);
            most = clears > most ? clears : most;
        }
        std::printf("G at 4 ms, 6 us a clear: %d clears at the end, %d at most\n", clears, most);
        expect(clears > 600 && clears < 730 && most < 1000,
               "G's clears settle at the target without running past it");
        expect(VulkanPreview::tuneClears(500, 0.0, 3.0, 500) == 0, "G off: no extra clears");
    }
    expect(VulkanPreview::clockText(14.5f) == "14:30" &&
               VulkanPreview::clockText(24.25f) == "00:15",
           "the title's clock");

    std::printf("%s\n", failures == 0 ? "VulkanPreviewCheck passed" : "VulkanPreviewCheck FAILED");
    return failures == 0 ? 0 : 1;
}
