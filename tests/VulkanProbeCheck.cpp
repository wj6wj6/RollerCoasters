// Checks step 0 of the move to Vulkan (VulkanProbe.h): which graphics card the renderer would
// pick (a usable discrete card before an integrated one, before a processor-drawn one; cards
// that cannot draw or are older than Vulkan 1.3 are passed over), and, where a Vulkan loader is
// installed, that the real probe makes an instance and finds a card that can run the renderer.
//
//   VulkanProbeCheck                   without a loader only the choice is checked
//   VulkanProbeCheck --require-loader  a missing loader fails (the Linux CI installs lavapipe)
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

// VK_MAKE_API_VERSION(0, major, minor, 0), without the Vulkan headers.
uint32_t version(uint32_t major, uint32_t minor)
{
    return (major << 22) | (minor << 12);
}

VulkanProbe::Gpu gpu(VulkanProbe::Kind kind, uint32_t minor, uint64_t megabytes,
                     bool graphics = true)
{
    VulkanProbe::Gpu g;
    g.name = "card";
    g.kind = kind;
    g.apiVersion = version(1, minor);
    g.memory = megabytes << 20;
    g.graphics = graphics;
    return g;
}
} // namespace

int main(int argc, char **argv)
{
    using VulkanProbe::chooseGpu;
    using VulkanProbe::Kind;
    const bool requireLoader = argc > 1 && std::strcmp(argv[1], "--require-loader") == 0;

    expect(chooseGpu({}) == -1, "no cards: none chosen");
    expect(chooseGpu({gpu(Kind::Integrated, 3, 512), gpu(Kind::Discrete, 3, 4096)}) == 1,
           "the discrete card is chosen over the integrated one listed first");
    expect(chooseGpu({gpu(Kind::Discrete, 4, 6144), gpu(Kind::Integrated, 4, 8192)}) == 0,
           "a discrete card wins even with less memory");
    expect(chooseGpu({gpu(Kind::Cpu, 4, 1024), gpu(Kind::Integrated, 3, 512)}) == 1,
           "an integrated card is chosen over one drawn by the processor");
    expect(chooseGpu({gpu(Kind::Discrete, 2, 8192), gpu(Kind::Integrated, 3, 512)}) == 1,
           "a Vulkan 1.2 card is passed over: the renderer needs 1.3");
    expect(chooseGpu({gpu(Kind::Discrete, 3, 8192, false), gpu(Kind::Cpu, 3, 512)}) == 1,
           "a card without a drawing queue is passed over");
    expect(chooseGpu({gpu(Kind::Discrete, 3, 4096), gpu(Kind::Discrete, 3, 8192)}) == 1,
           "between two discrete cards, the one with more memory");
    expect(chooseGpu({gpu(Kind::Discrete, 3, 4096), gpu(Kind::Discrete, 3, 4096)}) == 0,
           "between equal cards, the first listed");
    expect(chooseGpu({gpu(Kind::Discrete, 2, 4096)}) == -1, "only an old card: none chosen");
    expect(VulkanProbe::versionText(version(1, 3) | 280) == "1.3.280",
           "the version reads major.minor.patch");

    const VulkanProbe::Report report = VulkanProbe::probe();
    if (!report.loaderFound)
    {
        std::printf("no Vulkan loader here: %s\n", report.error.c_str());
        expect(!requireLoader, "a Vulkan loader is installed");
    }
    else
    {
        VulkanProbe::print(report, stdout);
        expect(!report.gpus.empty(), "the probe lists at least one card");
        expect(report.chosen >= 0 && VulkanProbe::usable(report.gpus[report.chosen]),
               "the probe chooses a card that can run the renderer");
        expect(report.error.empty(), "the probe reports no error");
    }

    std::printf("%s\n", failures == 0 ? "VulkanProbeCheck passed" : "VulkanProbeCheck FAILED");
    return failures == 0 ? 0 : 1;
}
