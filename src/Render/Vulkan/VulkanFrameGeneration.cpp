#include "VulkanFrameGeneration.h"

#include <cstdio>

namespace
{
constexpr const char *kNeedsImmediate = "Needs IMMEDIATE mode";
}

#ifdef ROLLERCOASTERS_STREAMLINE
#include "MatrixMath.h"
#include "PerfStats.h"
#include "VulkanResources.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <windows.h>
#include <sl.h>
#include <sl_dlss_g.h>
#include <sl_pcl.h>
#include <sl_reflex.h>
#include <sl_security.h>

namespace
{
using namespace VulkanResources;
constexpr auto ok = sl::Result::eOk;
constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
constexpr auto readUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
constexpr auto uiUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
constexpr auto velocityFormat = VK_FORMAT_R16G16_SFLOAT;
constexpr auto all = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
constexpr auto writes = VK_ACCESS_2_MEMORY_WRITE_BIT;
constexpr auto reads = VK_ACCESS_2_MEMORY_READ_BIT;
constexpr auto colour = VK_IMAGE_ASPECT_COLOR_BIT;
constexpr auto depthAspect = VK_IMAGE_ASPECT_DEPTH_BIT;
const sl::ViewportHandle viewport{0};
std::atomic<int> presentError{0};

std::filesystem::path directory()
{
    std::wstring path(32768, L'\0');
    const auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size())
        return {};
    path.resize(n);
    return std::filesystem::path(path).parent_path();
}

void message(sl::LogType type, const char *text)
{
    if (type == sl::LogType::eError || type == sl::LogType::eWarn)
        std::fprintf(stderr, "Streamline: %s\n", text);
}

template <typename T> bool symbol(HMODULE dll, const char *name, T &fn)
{
    const FARPROC address = GetProcAddress(dll, name);
    static_assert(sizeof(fn) == sizeof(address));
    std::memcpy(&fn, &address, sizeof(fn));
    return fn != nullptr;
}

std::string errorText(const char *step, sl::Result result)
{
    switch (result)
    {
    case sl::Result::eErrorOSDisabledHWS:
        return "Enable HAGS";
    case sl::Result::eErrorDriverOutOfDate:
        return "Update driver";
    case sl::Result::eErrorAdapterNotSupported:
    case sl::Result::eErrorNoSupportedAdapterFound:
        return "Unsupported GPU";
    default:
        return std::string(step) + " " + std::to_string(static_cast<int>(result));
    }
}
} // namespace

struct VulkanFrameGeneration::State
{
    HMODULE dll{};
    PFN_vkGetInstanceProcAddr native{};
    bool initialized = false, reset = true;
    VulkanRenderer *renderer{};
    sl::FrameToken *token{};
    SL_FUN_DECL(slInit);
    SL_FUN_DECL(slShutdown);
    SL_FUN_DECL(slGetFeatureFunction);
    SL_FUN_DECL(slGetNewFrameToken);
    SL_FUN_DECL(slIsFeatureSupported);
    SL_FUN_DECL(slSetConstants);
    SL_FUN_DECL(slSetTagForFrame);
    SL_FUN_DECL(slDLSSGSetOptions);
    SL_FUN_DECL(slDLSSGGetState);
    SL_FUN_DECL(slReflexSleep);
    SL_FUN_DECL(slReflexSetOptions);
    SL_FUN_DECL(slPCLSetMarker);
    SL_FUN_DECL(slPCLSetOptions);
    Image depth, motion, hudless, ui;
    VkExtent2D size{};
    VkFormat depthFormat{};
    uint32_t minimum{}, frames{}, presented{};
    int extraFrames{};

    std::string observedRate() const
    {
        if (presented <= frames)
            return "No extra frames";
        char rate[32]{};
        std::snprintf(rate, sizeof(rate), "%.1fx", static_cast<double>(presented) / frames);
        return rate;
    }

    template <typename T> bool feature(sl::Feature id, const char *name, T &function)
    {
        void *fn = nullptr;
        if (slGetFeatureFunction(id, name, fn) != ok || !fn)
            return false;
        std::memcpy(&function, &fn, sizeof(fn));
        return true;
    }
    ~State()
    {
        if (dll)
            FreeLibrary(dll);
    }

    bool images(VkExtent2D extent, VkFormat format);
    sl::Result tag(VkCommandBuffer cmd, bool valid);
};

bool VulkanFrameGeneration::installed()
{
    const auto dir = directory();
    std::error_code ec;
    if (dir.empty())
        return false;
    for (const auto *name :
         {L"sl.interposer.dll", L"sl.common.dll", L"sl.dlss_g.dll", L"sl.reflex.dll", L"sl.pcl.dll",
          L"nvngx_dlssg.dll", L"NvLowLatencyVk.dll", L"fgsync/FgSync.json",
          L"fgsync/RollerCoastersFgSync.dll"})
        if (!std::filesystem::is_regular_file(dir / name, ec))
            return false;
    return true;
}

void VulkanFrameGeneration::load()
{
    m_requested = true;
    if (!installed())
        return fail("Missing FG runtime");
    const auto dir = directory();
    const auto path = dir / L"sl.interposer.dll";
    if (!sl::security::verifyEmbeddedSignature(path.c_str()))
        return fail("Invalid signature");
    // Streamline starts driver helpers with handle inheritance. Keep them
    // from holding the caller's redirected log pipes open after we exit.
    for (const DWORD id : {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE})
    {
        const HANDLE handle = GetStdHandle(id);
        if (handle && handle != INVALID_HANDLE_VALUE && GetFileType(handle) == FILE_TYPE_PIPE)
            SetHandleInformation(handle, HANDLE_FLAG_INHERIT, 0);
    }
    m = std::make_unique<State>();
    m->dll = LoadLibraryExW(path.c_str(), nullptr,
                            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    PFN_vkGetInstanceProcAddr proxy{};
    if (!m->dll || !symbol(m->dll, "vkGetInstanceProcAddr", proxy) ||
        !symbol(m->dll, "slInit", m->slInit) || !symbol(m->dll, "slShutdown", m->slShutdown) ||
        !symbol(m->dll, "slGetFeatureFunction", m->slGetFeatureFunction) ||
        !symbol(m->dll, "slIsFeatureSupported", m->slIsFeatureSupported) ||
        !symbol(m->dll, "slGetNewFrameToken", m->slGetNewFrameToken) ||
        !symbol(m->dll, "slSetConstants", m->slSetConstants) ||
        !symbol(m->dll, "slSetTagForFrame", m->slSetTagForFrame))
        return fail("SDK unavailable");

    const sl::Feature features[] = {sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL};
    const wchar_t *plugins = dir.c_str();
    sl::Preferences pref{};
    pref.featuresToLoad = features;
    pref.numFeaturesToLoad = 3;
    pref.pathsToPlugins = &plugins;
    pref.numPathsToPlugins = 1;
    pref.renderAPI = sl::RenderAPI::eVulkan;
    pref.flags = sl::PreferenceFlags::eDisableCLStateTracking |
                 sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    pref.engineVersion = "1.0";
    pref.projectId = "9e46f5cd-c585-44d5-aa43-d527a217c0ed";
    pref.logMessageCallback = message;
    const auto result = m->slInit(pref, sl::kSDKVersion);
    if (result != ok)
        return fail(errorText("Init", result));
    m->initialized = m_proxied = true;
    m->native = vkGetInstanceProcAddr;
    volkInitializeCustom(proxy);
}

void VulkanFrameGeneration::checkAdapter(VulkanRenderer &renderer)
{
    if (!m || !m->initialized)
        return;
    m->renderer = &renderer;
    sl::AdapterInfo adapter{};
    adapter.vkPhysicalDevice = renderer.physicalDevice();
    for (const auto f : {sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL})
    {
        const auto result = m->slIsFeatureSupported(f, adapter);
        if (result != ok)
            return fail(errorText("Support", result));
    }
    if (!renderer.dlssCapable())
        return fail("Needs RTX + NGX");
    if (!m->feature(sl::kFeatureDLSS_G, "slDLSSGSetOptions", m->slDLSSGSetOptions) ||
        !m->feature(sl::kFeatureDLSS_G, "slDLSSGGetState", m->slDLSSGGetState) ||
        !m->feature(sl::kFeatureReflex, "slReflexSleep", m->slReflexSleep) ||
        !m->feature(sl::kFeatureReflex, "slReflexSetOptions", m->slReflexSetOptions) ||
        !m->feature(sl::kFeaturePCL, "slPCLSetMarker", m->slPCLSetMarker) ||
        !m->feature(sl::kFeaturePCL, "slPCLSetOptions", m->slPCLSetOptions))
        return fail("Plugin unavailable");
    sl::DLSSGState state{};
    if (m->slDLSSGGetState(viewport, state, nullptr) != ok || !state.numFramesToGenerateMax)
        return fail("No FG support");
    m_maxExtraFrames = static_cast<int>((std::min)(state.numFramesToGenerateMax, 5u));
    m->minimum = state.minWidthOrHeight;
    if (m->slPCLSetOptions({}) != ok)
        return fail("PCL unavailable");
    m_available = true;
    m_status = "Ready";
    std::printf("Frame Generation ready (minimum %u, max generated %u)\n", m->minimum,
                state.numFramesToGenerateMax);
}

void VulkanFrameGeneration::simulationStart()
{
    if (!m_available || m->token)
        return;
    if (m->slGetNewFrameToken(m->token, nullptr) != ok || !m->token ||
        m->slReflexSleep(*m->token) != ok ||
        m->slPCLSetMarker(sl::PCLMarker::eSimulationStart, *m->token) != ok)
        fail("Reflex failed");
}

void VulkanFrameGeneration::renderStart(int extraFrames)
{
    m_inputs = false;
    if (!m_available)
        return;
    simulationStart();
    if (!m_available)
        return;
    m->slPCLSetMarker(sl::PCLMarker::eSimulationEnd, *m->token);
    m->slPCLSetMarker(sl::PCLMarker::eRenderSubmitStart, *m->token);
    const auto extent = m->renderer->extent();
    if (extraFrames <= 0 || !m_immediate || (std::min)(extent.width, extent.height) < m->minimum)
    {
        pause();
        if (extraFrames > 0)
            m_status = m_immediate ? "Resolution too low" : kNeedsImmediate;
        return;
    }
    const int count = (std::min)(extraFrames, m_maxExtraFrames);
    if (m_enabled && m->extraFrames == count)
        return;
    pause();
    if (count != extraFrames)
        std::printf("Frame Generation limited: requested %dx, using %dx\n", extraFrames + 1,
                    count + 1);
    sl::ReflexOptions reflex{};
    reflex.mode = sl::ReflexMode::eLowLatency;
    if (m->slReflexSetOptions(reflex) != ok)
        return fail("Reflex unavailable");
    sl::DLSSGOptions options{};
    options.mode = sl::DLSSGMode::eOn;
    options.queueParallelismMode = sl::DLSSGQueueParallelismMode::eBlockPresentingClientQueue;
    options.numFramesToGenerate = static_cast<uint32_t>(count);
    options.enableUserInterfaceRecomposition = sl::eTrue;
    options.onErrorCallback = [](const sl::APIError &e) { presentError.store(e.vkRes); };
    presentError.store(0);
    auto result = m->slDLSSGSetOptions(viewport, options);
    if (result != ok)
    {
        m->slReflexSetOptions({});
        return fail(errorText("Enable", result));
    }
    m_enabled = true;
    m->extraFrames = count;
    std::printf("Frame Generation configured: %dx (Reflex on)\n", count + 1);
    m->frames = m->presented = 0;
    m->reset = true;
    m_status = "Warming up";
}

void VulkanFrameGeneration::cancelFrame()
{
    // An out-of-date acquire has no matching present. End only the scope
    // that actually started, and never consume a present count for it.
    if (!m_available || !m->token)
        return;
    m->slPCLSetMarker(sl::PCLMarker::eRenderSubmitEnd, *m->token);
    m->token = nullptr;
    m->reset = true;
}

void VulkanFrameGeneration::presentStart()
{
    if (!m_available || !m->token)
        return;
    if (m_enabled && !m_inputs)
    {
        m->tag(nullptr, false);
        m->reset = true;
        m_status = "No scene inputs";
    }
    m->slPCLSetMarker(sl::PCLMarker::eRenderSubmitEnd, *m->token);
    m->slPCLSetMarker(sl::PCLMarker::ePresentStart, *m->token);
}

void VulkanFrameGeneration::presentEnd()
{
    if (!m_available || !m->token)
        return;
    m->slPCLSetMarker(sl::PCLMarker::ePresentEnd, *m->token);
    m->token = nullptr;
    if (!m_enabled)
        return;
    sl::DLSSGState state{};
    auto result = m->slDLSSGGetState(viewport, state, nullptr);
    if (result != ok)
        return fail(errorText("State", result));
    const int error = presentError.exchange(0);
    if (error == VK_ERROR_OUT_OF_DATE_KHR || error == VK_SUBOPTIMAL_KHR)
        m->renderer->resized();
    else if (error)
        return fail("Present " + std::to_string(error));
    if (state.status != sl::DLSSGStatus::eOk)
        return fail("Status " + std::to_string(static_cast<unsigned>(state.status)));
    if (!m_inputs)
        return;
    ++m->frames;
    m->presented += state.numFramesActuallyPresented;
    if (PerfStats *perf = PerfStats::active(); perf && perf->enabled())
        perf->presented(static_cast<int>(state.numFramesActuallyPresented));
    if (m->frames == 8 || m->frames == 32 || m->frames == 120)
    {
        const bool generating = m->presented > m->frames;
        m_status = generating ? m->observedRate() + " + Reflex" : "No extra frames";
        std::printf("Frame Generation %s: %u rendered, %u presented (Reflex on)\n",
                    generating ? "active" : "pending", m->frames, m->presented);
    }
}

void VulkanFrameGeneration::pause()
{
    if (!m_enabled)
        return;
    // The default Off mode releases plugin allocations. Finish work
    // referencing the tagged inputs before changing the plugin's state.
    m->renderer->waitIdle();
    m->slDLSSGSetOptions(viewport, {});
    m->slReflexSetOptions({});
    m_enabled = m_inputs = false;
    if (m->frames > 0)
        std::printf("Frame Generation session: %u rendered, %u presented (Reflex on)\n", m->frames,
                    m->presented);
    m_status = m->presented > m->frames ? m->observedRate() + " paused" : "Paused";
}

void VulkanFrameGeneration::releaseImages()
{
    if (!m || !m->renderer)
        return;
    auto device = m->renderer->device();
    for (auto *image : {&m->depth, &m->motion, &m->hudless, &m->ui})
        destroyImage(device, *image);
    m->size = {};
}

void VulkanFrameGeneration::shutdown()
{
    if (!m || !m->initialized)
        return;
    pause();
    releaseImages();
    m->slShutdown();
    m->initialized = m_available = m_proxied = false;
    volkInitializeCustom(m->native);
}

bool VulkanFrameGeneration::State::images(VkExtent2D extent, VkFormat format)
{
    const auto window = renderer->extent();
    const auto output = renderer->colorFormat();
    constexpr auto required = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    for (auto f : {format, velocityFormat})
        if ((renderer->formatFeatures(f) & required) != required)
            return false;
    std::string error;
    size = extent;
    depthFormat = format;
    reset = true;
    return makeImage(*renderer, format, size.width, size.height, 1, readUsage, depthAspect, depth,
                     error) &&
           makeImage(*renderer, velocityFormat, size.width, size.height, 1, readUsage, colour,
                     motion, error) &&
           makeImage(*renderer, output, window.width, window.height, 1, readUsage, colour, hudless,
                     error) &&
           makeImage(*renderer, output, window.width, window.height, 1, uiUsage, colour, ui, error);
}

namespace
{
void flip(VkCommandBuffer cmd, VkExtent2D extent, VkImage src, VkImage dst,
          VkImageAspectFlags aspect)
{
    constexpr auto from = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto to = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto blit = VK_PIPELINE_STAGE_2_BLIT_BIT;
    imageBarrier(cmd, src, 1, sampled, from, all, writes, blit, VK_ACCESS_2_TRANSFER_READ_BIT,
                 aspect);
    imageBarrier(cmd, dst, 1, VK_IMAGE_LAYOUT_UNDEFINED, to, all, writes, blit,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT, aspect);
    VkImageBlit region{};
    region.srcSubresource = region.dstSubresource = {aspect, 0, 0, 1};
    const auto w = static_cast<int32_t>(extent.width), h = static_cast<int32_t>(extent.height);
    region.srcOffsets[0].y = h;
    region.srcOffsets[1] = {w, 0, 1};
    region.dstOffsets[1] = {w, h, 1};
    vkCmdBlitImage(cmd, src, from, dst, to, 1, &region, VK_FILTER_NEAREST);
    imageBarrier(cmd, src, 1, from, sampled, blit, VK_ACCESS_2_TRANSFER_READ_BIT, all, reads,
                 aspect);
    imageBarrier(cmd, dst, 1, to, sampled, blit, VK_ACCESS_2_TRANSFER_WRITE_BIT, all, reads,
                 aspect);
}

// The column-major matrices used here have the same memory layout as
// Streamline's transposed row-vector transforms. Exclude sample jitter.
void matrix(const float *a, sl::float4x4 &out)
{
    for (uint32_t i = 0; i < 4; ++i, a += 4)
        out[i] = {a[0], a[1], a[2], a[3]};
}
} // namespace

void VulkanFrameGeneration::scene(VkCommandBuffer cmd, VkExtent2D extent, VkImage depth,
                                  VkFormat format, VkImage velocity, const float *projection,
                                  const float *view, const float *previous, float jitterX,
                                  float jitterY, bool reset)
{
    if (!m_enabled)
        return;
    if (m->size.width != extent.width || m->size.height != extent.height ||
        format != m->depthFormat)
    {
        m->renderer->waitIdle();
        releaseImages();
        if (!m->images(extent, format))
            return fail("FG buffers");
    }
    sl::Constants c{};
    float proj[16], inverseProj[16], inverseView[16], inverseClip[16], toPrevious[16],
        toCurrent[16];
    depthZeroToOne(projection, proj);
    if (!invert(proj, inverseProj) || !invert(view, inverseView))
        return;
    multiply(inverseView, inverseProj, inverseClip);
    multiply(previous, inverseClip, toPrevious);
    if (reset || m->reset)
        identity(toPrevious);
    if (!invert(toPrevious, toCurrent))
        return;
    matrix(proj, c.cameraViewToClip);
    matrix(inverseProj, c.clipToCameraView);
    matrix(toPrevious, c.clipToPrevClip);
    matrix(toCurrent, c.prevClipToClip);
    c.cameraPos = {inverseView[12], inverseView[13], inverseView[14]};
    c.cameraRight = {inverseView[0], inverseView[1], inverseView[2]};
    c.cameraUp = {inverseView[4], inverseView[5], inverseView[6]};
    c.cameraFwd = {-inverseView[8], -inverseView[9], -inverseView[10]};
    const bool ortho = proj[15] != 0;
    c.orthographicProjection = ortho ? sl::eTrue : sl::eFalse;
    c.cameraNear = proj[14] / proj[10];
    c.cameraFar = (proj[14] - proj[15]) / (proj[10] - proj[11]);
    c.cameraFOV = 2.0f * std::atan(1.0f / proj[5]);
    c.cameraAspectRatio = proj[5] / proj[0];
    c.cameraPinholeOffset = {0, 0};
    c.jitterOffset = {jitterX, -jitterY};
    c.mvecScale = {1.0f / static_cast<float>(extent.width),
                   -1.0f / static_cast<float>(extent.height)};
    c.depthInverted = sl::eFalse;
    c.cameraMotionIncluded = sl::eTrue;
    c.motionVectors3D = sl::eFalse;
    c.reset = reset || m->reset ? sl::eTrue : sl::eFalse;
    const auto result = m->slSetConstants(c, *m->token, viewport);
    if (result != ok)
        return fail(errorText("Constants", result));
    flip(cmd, extent, depth, m->depth.image, depthAspect);
    flip(cmd, extent, velocity, m->motion.image, colour);
    m_inputs = true;
    m->reset = false;
}

VkImageView VulkanFrameGeneration::beginInterface(VkCommandBuffer cmd, VkImage backbuffer)
{
    const auto window = m->renderer->extent();
    constexpr auto from = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto to = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto copy = VK_PIPELINE_STAGE_2_COPY_BIT;
    imageBarrier(cmd, backbuffer, 1, attachment, from, all, writes, copy,
                 VK_ACCESS_2_TRANSFER_READ_BIT);
    imageBarrier(cmd, m->hudless.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, to, all, writes, copy,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkImageCopy region{};
    region.srcSubresource = region.dstSubresource = {colour, 0, 0, 1};
    region.extent = {window.width, window.height, 1};
    vkCmdCopyImage(cmd, backbuffer, from, m->hudless.image, to, 1, &region);
    imageBarrier(cmd, backbuffer, 1, from, attachment, copy, VK_ACCESS_2_TRANSFER_READ_BIT, all,
                 reads | writes);
    imageBarrier(cmd, m->hudless.image, 1, to, sampled, copy, VK_ACCESS_2_TRANSFER_WRITE_BIT, all,
                 reads);
    imageBarrier(cmd, m->ui.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, attachment, all, writes, all,
                 writes);
    return m->ui.view;
}

sl::Result VulkanFrameGeneration::State::tag(VkCommandBuffer cmd, bool valid)
{
    const auto window = renderer->extent();
    const sl::Extent input{0, 0, size.width, size.height},
        output{0, 0, window.width, window.height};
    auto resource = [](const Image &image, VkFormat format, sl::Extent extent,
                       VkImageUsageFlags usage) {
        sl::Resource r{sl::ResourceType::eTex2d, image.image, image.memory, image.view, sampled};
        r.width = extent.width;
        r.height = extent.height;
        r.nativeFormat = format;
        r.mipLevels = r.arrayLayers = 1;
        r.flags = 0;
        r.usage = usage;
        return r;
    };
    auto z = resource(depth, depthFormat, input, readUsage);
    auto v = resource(motion, velocityFormat, input, readUsage);
    auto scene = resource(hudless, renderer->colorFormat(), output, readUsage);
    auto overlay = resource(ui, renderer->colorFormat(), output, uiUsage);
    constexpr auto life = sl::ResourceLifecycle::eValidUntilPresent;
    const sl::ResourceTag tags[] = {
        {valid ? &z : nullptr, sl::kBufferTypeDepth, life, &input},
        {valid ? &v : nullptr, sl::kBufferTypeMotionVectors, life, &input},
        {valid ? &scene : nullptr, sl::kBufferTypeHUDLessColor, life, &output},
        {valid ? &overlay : nullptr, sl::kBufferTypeUIColorAndAlpha, life, &output},
        {nullptr, sl::kBufferTypeBackbuffer, life, valid ? &output : nullptr}};
    return slSetTagForFrame(*token, viewport, tags, 5, reinterpret_cast<sl::CommandBuffer *>(cmd));
}

void VulkanFrameGeneration::endInterface(VkCommandBuffer cmd)
{
    imageBarrier(cmd, m->ui.image, 1, attachment, sampled, all, writes, all, reads);
    const auto result = m->tag(cmd, true);
    if (result != ok)
        fail(errorText("Tag", result));
}

#else
struct VulkanFrameGeneration::State
{
};
bool VulkanFrameGeneration::installed()
{
    return false;
}
void VulkanFrameGeneration::load()
{
    m_requested = true;
    fail("SDK not built");
}
void VulkanFrameGeneration::checkAdapter(VulkanRenderer &)
{
}
void VulkanFrameGeneration::pause()
{
}
void VulkanFrameGeneration::shutdown()
{
}
void VulkanFrameGeneration::releaseImages()
{
}
void VulkanFrameGeneration::simulationStart()
{
}
void VulkanFrameGeneration::renderStart(int)
{
}
void VulkanFrameGeneration::cancelFrame()
{
}
void VulkanFrameGeneration::presentStart()
{
}
void VulkanFrameGeneration::presentEnd()
{
}
void VulkanFrameGeneration::scene(VkCommandBuffer, VkExtent2D, VkImage, VkFormat, VkImage,
                                  const float *, const float *, const float *, float, float, bool)
{
}
VkImageView VulkanFrameGeneration::beginInterface(VkCommandBuffer, VkImage)
{
    return VK_NULL_HANDLE;
}
void VulkanFrameGeneration::endInterface(VkCommandBuffer)
{
}
#endif

VkResult VulkanFrameGeneration::createInstance(const VkInstanceCreateInfo &info,
                                               VkInstance *instance) const
{
#ifdef ROLLERCOASTERS_STREAMLINE
    if (m_proxied)
    {
        // Only during single-threaded instance creation. VK_LAYER_PATH takes
        // precedence over VK_ADD_LAYER_PATH, including on SDK test machines.
        const wchar_t *key = GetEnvironmentVariableW(L"VK_LAYER_PATH", nullptr, 0)
                                 ? L"VK_LAYER_PATH"
                                 : L"VK_ADD_LAYER_PATH";
        std::wstring previous(GetEnvironmentVariableW(key, nullptr, 0), L'\0');
        if (!previous.empty())
        {
            const auto length =
                GetEnvironmentVariableW(key, previous.data(), static_cast<DWORD>(previous.size()));
            if (!length || length >= previous.size())
                return VK_ERROR_LAYER_NOT_PRESENT;
            previous.resize(length);
        }
        auto path = (directory() / L"fgsync").wstring();
        if (path.find(L';') != std::wstring::npos)
            return VK_ERROR_LAYER_NOT_PRESENT;
        if (!previous.empty())
            path += L";" + previous;
        if (!SetEnvironmentVariableW(key, path.c_str()))
            return VK_ERROR_LAYER_NOT_PRESENT;
        const auto result = vkCreateInstance(&info, nullptr, instance);
        SetEnvironmentVariableW(key, previous.empty() ? nullptr : previous.c_str());
        return result;
    }
#endif
    return vkCreateInstance(&info, nullptr, instance);
}

VulkanFrameGeneration::VulkanFrameGeneration() = default;
VulkanFrameGeneration::~VulkanFrameGeneration()
{
    shutdown();
}
void VulkanFrameGeneration::setImmediate(bool immediate)
{
    if (immediate == m_immediate)
        return;
    m_immediate = immediate;
    if (!m_available)
        return; // the status already says why
    m_status = immediate ? "Ready" : kNeedsImmediate;
    if (!immediate)
        std::printf("Frame Generation off: no IMMEDIATE present mode here\n");
}
void VulkanFrameGeneration::fail(const std::string &reason)
{
    pause();
    m_available = false;
    m_status = reason;
    std::printf("Frame Generation fallback: %s\n", reason.c_str());
}
