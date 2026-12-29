#include "VulkanDlss.h"

#include <cstdio>

#ifdef _WIN32
#include <windows.h>

std::filesystem::path VulkanDlss::programFolder()
{
    std::wstring path(32768, L'\0');
    const auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size())
        return {};
    path.resize(n);
    return std::filesystem::path(path).parent_path();
}
#endif

#ifdef ROLLERCOASTERS_NGX
#include "BlockMesh.h"
#include "MatrixMath.h"
#include "SeaCreatures.h"
#include "TrainModel.h"
#include "VulkanSea.h"
#include "shaders/SpirV.h"
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_vk.h>
#include <algorithm>
#include <cmath>
#include <cstring>

using namespace VulkanResources;
namespace
{
constexpr char project[] = "9e46f5cd-c585-44d5-aa43-d527a217c0ed";
constexpr VkFormat velocityFormat = VK_FORMAT_R16G16_SFLOAT;
constexpr auto stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr auto compute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

std::wstring logFolder()
{
    std::error_code error;
    auto dir = std::filesystem::absolute("data/ngx", error);
    std::filesystem::create_directories(dir, error);
    return dir.wstring();
}

float halton(unsigned n, unsigned base)
{
    float value = 0, weight = 1;
    for (; n; n /= base)
    {
        weight /= static_cast<float>(base);
        value += static_cast<float>(n % base) * weight;
    }
    return value - 0.5f;
}

void shift(float *clip, float x, float y)
{
    for (int i = 0; i < 16; i += 4)
    {
        clip[i] += x * clip[i + 3];
        clip[i + 1] += y * clip[i + 3];
    }
}

std::string reason(const char *step, NVSDK_NGX_Result result)
{
    return std::string(step) + " " + std::to_string(static_cast<unsigned>(result));
}
} // namespace

const char *VulkanDlss::missing()
{
    // (asked once: the menu calls this every frame)
    static const bool found = [] {
        const auto folder = programFolder();
        std::error_code error;
        return !folder.empty() &&
               std::filesystem::is_regular_file(folder / "nvngx_dlss.dll", error);
    }();
    return found ? nullptr : "nvngx_dlss.dll missing";
}

bool VulkanDlss::extensions(VkInstance instance, VkPhysicalDevice gpu,
                            std::vector<const char *> &names,
                            const std::function<bool(const char *)> &offered)
{
    const auto path = logFolder();
    NVSDK_NGX_FeatureDiscoveryInfo info{};
    info.SDKVersion = NVSDK_NGX_Version_API;
    info.FeatureID = NVSDK_NGX_Feature_SuperSampling;
    info.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    info.Identifier.v.ProjectDesc = {project, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0"};
    info.ApplicationDataPath = path.c_str();
    if (gpu)
    {
        NVSDK_NGX_FeatureRequirement requirement{};
        const auto query =
            NVSDK_NGX_VULKAN_GetFeatureRequirements(instance, gpu, &info, &requirement);
        if (NVSDK_NGX_FAILED(query) ||
            requirement.FeatureSupported != NVSDK_NGX_FeatureSupportResult_Supported)
            return false;
    }
    uint32_t count = 0;
    VkExtensionProperties *properties = nullptr;
    const auto result =
        gpu ? NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(instance, gpu, &info, &count,
                                                                     &properties)
            : NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&info, &count, &properties);
    if (NVSDK_NGX_FAILED(result) || (count && !properties))
        return false;
    for (uint32_t i = 0; i < count; ++i)
        if (!offered(properties[i].extensionName))
            return false;
    for (uint32_t i = 0; i < count; ++i)
    {
        const char *name = properties[i].extensionName;
        if (std::none_of(names.begin(), names.end(),
                         [&](const char *s) { return std::strcmp(name, s) == 0; }))
            names.push_back(name);
    }
    return true;
}

struct VulkanDlss::State
{
    VulkanRenderer &renderer;
    VkDevice device;
    explicit State(VulkanRenderer &r) : renderer(r), device(r.device())
    {
    }
    NVSDK_NGX_Parameter *params = nullptr;
    NVSDK_NGX_Handle *feature = nullptr;
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet sets[VulkanRenderer::kMaxFramesInFlight]{};
    VkPipeline camera{}, train{}, terrain{}, life{};
    uint64_t sequence = 0;
    Image velocity, output;
    unsigned phase = 0, phases = 8;
    float x = 0, y = 0;
    float last[16]{}, current[16]{}, previous[16]{}, transforms[32]{};
    float unjittered[16]{}, projection[16]{}, view[16]{};
    float lastEye[3]{};
    bool printed = false;

    ~State()
    {
        renderer.waitIdle();
        if (feature)
            NVSDK_NGX_VULKAN_ReleaseFeature(feature);
        if (params)
            NVSDK_NGX_VULKAN_DestroyParameters(params);
        destroyPipeline(device, life);
        destroyPipeline(device, terrain);
        destroyPipeline(device, train);
        destroyPipeline(device, camera);
        vkDestroyPipelineLayout(device, layout, nullptr);
        vkDestroyDescriptorPool(device, pool, nullptr);
        vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        destroyImage(device, velocity);
        destroyImage(device, output);
    }

    bool motionPass(VkExtent2D input, VkExtent2D window, std::string &error);
};

bool VulkanDlss::State::motionPass(VkExtent2D input, VkExtent2D window, std::string &error)
{
    if (!makeImage(renderer, velocityFormat, input.width, input.height, 1,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, velocity, error) ||
        (window.width && !makeImage(renderer, VulkanSea::kHdrFormat, window.width, window.height, 1,
                                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                                        VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                    VK_IMAGE_ASPECT_COLOR_BIT, output, error)))
        return false;

    const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                               VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo set{};
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set.bindingCount = 1;
    set.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(device, &set, nullptr, &setLayout) != VK_SUCCESS)
        return false;
    const VkPushConstantRange push{stages, 0, sizeof(transforms)};
    VkPipelineLayoutCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline.setLayoutCount = 1;
    pipeline.pSetLayouts = &setLayout;
    pipeline.pushConstantRangeCount = 1;
    pipeline.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &pipeline, nullptr, &layout) != VK_SUCCESS)
        return false;
    const VkDescriptorPoolSize size{binding.descriptorType, VulkanRenderer::kMaxFramesInFlight};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = size.descriptorCount;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &size;
    if (vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool) != VK_SUCCESS)
        return false;
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &setLayout;
    for (auto &descriptor : sets)
        if (vkAllocateDescriptorSets(device, &allocate, &descriptor) != VK_SUCCESS)
            return false;
    PipelineSetup setup;
    setup.layout = layout;
    setup.colorFormat = velocityFormat;
    setup.depthTest = setup.depthWrite = false;
    setup.vertexCode = SpirV::cloudMapVert;
    setup.vertexBytes = sizeof(SpirV::cloudMapVert);
    setup.fragmentCode = SpirV::motionFrag;
    setup.fragmentBytes = sizeof(SpirV::motionFrag);
    if (!makePipeline(device, setup, camera, error))
        return false;
    setup.binding = {0, sizeof(TrainModel::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    setup.attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}};
    setup.vertexCode = SpirV::trainMotionVert;
    setup.vertexBytes = sizeof(SpirV::trainMotionVert);
    setup.fragmentCode = SpirV::trainMotionFrag;
    setup.fragmentBytes = sizeof(SpirV::trainMotionFrag);
    if (!makePipeline(device, setup, train, error))
        return false;

    using Vertex = BlockMesh::PackedVertex;
    setup.binding = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    setup.instances = {1, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    setup.attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
                        {1, 0, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, extra) + sizeof(float)},
                        {2, 1, VK_FORMAT_R32G32B32_SFLOAT, 0},
                        {3, 1, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, extra) + sizeof(float)}};
    setup.vertexCode = SpirV::terrainMotionVert;
    setup.vertexBytes = sizeof(SpirV::terrainMotionVert);
    if (!makePipeline(device, setup, terrain, error))
        return false;

    setup.binding = {0, sizeof(SeaCreatures::Corner), VK_VERTEX_INPUT_RATE_VERTEX};
    setup.instances = {1, 32 * sizeof(float), VK_VERTEX_INPUT_RATE_INSTANCE};
    setup.attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}};
    for (uint32_t i = 0; i < 8; ++i)
        setup.attributes.push_back({1 + i, 1, VK_FORMAT_R32G32B32A32_SFLOAT, i * 16});
    setup.vertexCode = SpirV::lifeMotionVert;
    setup.vertexBytes = sizeof(SpirV::lifeMotionVert);
    return makePipeline(device, setup, life, error);
}

bool VulkanDlss::ready(VulkanRenderer &renderer, int mode, VkExtent2D window)
{
    if (mode == m_mode &&
        (!mode || (window.width == m_window.width && window.height == m_window.height)))
    {
        // An evaluation failure still has commands in flight. Release their
        // resources here on the next frame, retaining the diagnostic.
        if (!m_active)
            m_state.reset();
        return m_active;
    }
    stop();
    if (!mode)
        return false;
    m_mode = mode;
    m_window = window;
    if (!renderer.dlssCapable())
    {
        const char *lacks = missing();
        return fallback(lacks ? lacks : "Needs RTX + driver");
    }
    if (mode == motionOnly)
    {
        // Standalone Frame Generation at the user's chosen Render Scale.
        m_input = window;
        m_state = std::make_unique<State>(renderer);
        std::string error;
        if (!m_state->motionPass(m_input, {}, error))
            return fallback("Motion pass " + error);
        m_active = true;
        return true;
    }
    constexpr NVSDK_NGX_PerfQuality_Value quality[] = {
        NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality,
        NVSDK_NGX_PerfQuality_Value_Balanced, NVSDK_NGX_PerfQuality_Value_MaxPerf,
        NVSDK_NGX_PerfQuality_Value_UltraPerformance};
    if (mode < 1 || mode > 5)
        return fallback("Unknown mode");
    const auto preset = quality[mode - 1];
    m_state = std::make_unique<State>(renderer);
    State &s = *m_state;
    if (!renderer.m_ngxShutdown)
    {
        const auto init = NVSDK_NGX_VULKAN_Init_with_ProjectID(
            project, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", logFolder().c_str(), renderer.instance(),
            renderer.physicalDevice(), s.device, vkGetInstanceProcAddr, vkGetDeviceProcAddr);
        if (NVSDK_NGX_FAILED(init))
            return fallback(reason("Init", init));
        renderer.m_ngxShutdown = [](VkDevice d) { NVSDK_NGX_VULKAN_Shutdown1(d); };
    }
    auto result = NVSDK_NGX_VULKAN_GetCapabilityParameters(&s.params);
    if (NVSDK_NGX_FAILED(result) || !s.params)
        return fallback(reason("Query", result));
    int supported = 0;
    s.params->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &supported);
    if (!supported)
        return fallback("Unavailable");
    unsigned maxW, maxH, minW, minH;
    float sharpness = 0;
    result =
        NGX_DLSS_GET_OPTIMAL_SETTINGS(s.params, window.width, window.height, preset, &m_input.width,
                                      &m_input.height, &maxW, &maxH, &minW, &minH, &sharpness);
    if (mode == 1)
        m_input = window;
    if (NVSDK_NGX_FAILED(result) || !m_input.width || !m_input.height ||
        m_input.width > window.width || m_input.height > window.height)
        return fallback("Bad resolution");
    const float ratio = static_cast<float>(window.width) / static_cast<float>(m_input.width);
    s.phases = static_cast<unsigned>(std::round(8.0f * ratio * ratio));
    std::string error;
    if (!s.motionPass(m_input, window, error))
        return fallback("Motion pass " + error);
    NVSDK_NGX_DLSS_Create_Params create{};
    create.Feature = {m_input.width, m_input.height, window.width, window.height, preset};
    create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR |
                                  NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
                                  NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    if (!renderer.runNow(
            [&](VkCommandBuffer cmd) {
                result =
                    NGX_VULKAN_CREATE_DLSS_EXT1(s.device, cmd, 1, 1, &s.feature, s.params, &create);
            },
            error) ||
        NVSDK_NGX_FAILED(result) || !s.feature)
        return fallback(reason("Create", result) + error);
    m_active = true;
    return true;
}

void VulkanDlss::jitter(float *projection, const float *view)
{
    auto &s = *m_state;
    float inverse[16], clip[16];
    multiply(projection, view, clip);
    depthZeroToOne(clip, clip);
    if (!invert(view, inverse))
        identity(inverse);
    float delta[16];
    identity(delta);
    float distance2 = 0;
    for (int i = 0; i < 3; ++i)
    {
        delta[12 + i] = s.lastEye[i] - inverse[12 + i];
        distance2 += delta[12 + i] * delta[12 + i];
        s.lastEye[i] = inverse[12 + i];
    }
    // A cut can change the view direction without moving the eye (tour
    // edits, a camera snap, or switching projection on the same camera).
    const float facing = view[2] * s.view[2] + view[6] * s.view[6] + view[10] * s.view[10];
    if (distance2 > 2500.0f || facing < 0.5f || projection[15] != s.projection[15])
        m_reset = true;
    if (m_reset)
        s.phase = 0;
    s.phase = s.phase % s.phases + 1;
    s.x = s.feature ? halton(s.phase, 2) : 0;
    s.y = s.feature ? halton(s.phase, 3) : 0;
    std::memcpy(s.projection, projection, sizeof(s.projection));
    std::memcpy(s.view, view, sizeof(s.view));
    // A positive sample offset moves geometry towards smaller pixel indices.
    const float dx = -2.0f * s.x / static_cast<float>(m_input.width);
    const float dy = -2.0f * s.y / static_cast<float>(m_input.height);
    shift(projection, dx, dy);
    std::memcpy(s.previous, m_reset ? clip : s.last, sizeof(clip));
    std::memcpy(s.unjittered, s.previous, sizeof(clip));
    std::memcpy(s.last, clip, sizeof(clip));
    // Use exactly the same order as VulkanSea::drawScene for the
    // depth-tested motion replay, even far from the world origin.
    multiply(projection, view, s.current);
    depthZeroToOne(s.current, s.current);
    shift(s.previous, dx, dy);
    // A fixed camera should produce exact zero vectors, even far from
    // the origin where inverting a combined float matrix loses precision.
    const bool stationary = std::memcmp(clip, s.unjittered, sizeof(clip)) == 0;
    if (stationary)
        std::memcpy(s.previous, s.current, sizeof(clip));
    if (!m_reset && !stationary && invert(s.current, inverse))
    {
        multiply(s.previous, inverse, s.transforms);
        // At infinity only camera rotation contributes.
        multiply(s.previous, delta, s.transforms + 16);
        multiply(s.transforms + 16, inverse, s.transforms + 16);
    }
    else
    {
        identity(s.transforms);
        identity(s.transforms + 16);
        if (!stationary)
            m_reset = true;
    }
}

VkImageView VulkanDlss::evaluate(VkCommandBuffer cmd, int frame, const Image &colour,
                                 const Image &depth, VkFormat depthFormat, VkSampler nearest,
                                 const Movers &movers)
{
    auto &s = *m_state;
    const VkDescriptorImageInfo image{nearest, depth.view, sampled};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = s.sets[frame];
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(s.device, 1, &write, 0, nullptr);
    imageBarrier(
        cmd, s.velocity.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, attachment,
        compute | VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo target{};
    target.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    target.imageView = s.velocity.view;
    target.imageLayout = attachment;
    target.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    pass.renderArea.extent = m_input;
    pass.layerCount = 1;
    pass.colorAttachmentCount = 1;
    pass.pColorAttachments = &target;
    vkCmdBeginRendering(cmd, &pass);
    const VkViewport viewport{
        0, 0, static_cast<float>(m_input.width), static_cast<float>(m_input.height), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &pass.renderArea);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.camera);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.sets[frame], 0,
                            nullptr);
    vkCmdPushConstants(cmd, s.layout, stages, 0, sizeof(s.transforms), s.transforms);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    movers({cmd, s.layout, s.train, s.terrain, s.life, frame, s.current, s.previous, m_reset,
            ++s.sequence});
    vkCmdEndRendering(cmd);
    imageBarrier(cmd, s.velocity.image, 1, attachment, sampled,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, compute,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    auto &generation = s.renderer.generation();
    if (generation.enabled())
        generation.scene(cmd, m_input, depth.image, depthFormat, s.velocity.image, s.projection,
                         s.view, s.unjittered, s.x, s.y, m_reset);
    if (!s.feature)
    {
        m_reset = false;
        return VK_NULL_HANDLE;
    }
    // NGX can clear its output before dispatch, also on a history reset.
    constexpr auto writes = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    constexpr auto writers = compute | VK_PIPELINE_STAGE_2_CLEAR_BIT;
    imageBarrier(cmd, s.output.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | writers, writes, writers, writes);
    // The earlier transitions made the scene available to fragment shaders.
    // Include NGX's compute reads and its own history from the previous frame.
    VkMemoryBarrier2 memory{};
    memory.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    memory.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    memory.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    // NGX also reuses internal scratch buffers across frames. Its vkCmdFillBuffer
    // writes happen before dispatch and aren't covered by the output image barrier.
    memory.dstStageMask = writers;
    memory.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | writes;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &memory;
    vkCmdPipelineBarrier2(cmd, &dependency);
    const VkImageSubresourceRange rgb{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    const VkImageSubresourceRange z{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    auto input = NVSDK_NGX_Create_ImageView_Resource_VK(colour.view, colour.image, rgb,
                                                        VulkanSea::kHdrFormat, m_input.width,
                                                        m_input.height, false);
    auto depthIn = NVSDK_NGX_Create_ImageView_Resource_VK(depth.view, depth.image, z, depthFormat,
                                                          m_input.width, m_input.height, false);
    auto motion = NVSDK_NGX_Create_ImageView_Resource_VK(s.velocity.view, s.velocity.image, rgb,
                                                         velocityFormat, m_input.width,
                                                         m_input.height, false);
    auto output = NVSDK_NGX_Create_ImageView_Resource_VK(s.output.view, s.output.image, rgb,
                                                         VulkanSea::kHdrFormat, m_window.width,
                                                         m_window.height, true);
    NVSDK_NGX_VK_DLSS_Eval_Params params{};
    params.Feature.pInColor = &input;
    params.Feature.pInOutput = &output;
    params.pInDepth = &depthIn;
    params.pInMotionVectors = &motion;
    params.InJitterOffsetX = s.x;
    params.InJitterOffsetY = s.y;
    params.InMVScaleX = params.InMVScaleY = 1;
    params.InRenderSubrectDimensions = {m_input.width, m_input.height};
    params.InReset = m_reset;
    const auto result = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, s.feature, s.params, &params);
    if (NVSDK_NGX_FAILED(result))
    {
        fallback(reason("Evaluate", result));
        return VK_NULL_HANDLE;
    }
    m_reset = false;
    imageBarrier(cmd, s.output.image, 1, VK_IMAGE_LAYOUT_GENERAL, sampled, writers, writes,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    if (!s.printed)
    {
        m_status = std::to_string(m_input.width) + "x" + std::to_string(m_input.height) + " -> " +
                   std::to_string(m_window.width) + "x" + std::to_string(m_window.height);
        std::printf("DLSS active (mode %d): %s\n", m_mode, m_status.c_str());
        s.printed = true;
    }
    return s.output.view;
}
#else
struct VulkanDlss::State
{
};
const char *VulkanDlss::missing()
{
    return "Built without NGX SDK";
}
bool VulkanDlss::extensions(VkInstance, VkPhysicalDevice, std::vector<const char *> &,
                            const std::function<bool(const char *)> &)
{
    return false;
}
bool VulkanDlss::ready(VulkanRenderer &, int mode, VkExtent2D)
{
    if (mode != m_mode)
    {
        stop();
        m_mode = mode;
        if (mode)
            fallback(missing());
    }
    return false;
}
void VulkanDlss::jitter(float *, const float *)
{
}
VkImageView VulkanDlss::evaluate(VkCommandBuffer, int, const VulkanResources::Image &,
                                 const VulkanResources::Image &, VkFormat, VkSampler,
                                 const Movers &)
{
    return VK_NULL_HANDLE;
}
#endif

VkImage VulkanDlss::motionImage() const
{
#ifdef ROLLERCOASTERS_NGX
    if (m_active && m_state)
        return m_state->velocity.image;
#endif
    return VK_NULL_HANDLE;
}

VulkanDlss::VulkanDlss() = default;
VulkanDlss::~VulkanDlss() = default;
void VulkanDlss::stop()
{
    m_state.reset();
    m_input = m_window = {};
    m_mode = 0;
    m_active = false;
    m_reset = true;
    m_status.clear();
}
bool VulkanDlss::fallback(const std::string &message)
{
    m_status = "Fallback: " + message;
    m_active = false;
    std::printf("DLSS %s\n", m_status.c_str());
    return false;
}
