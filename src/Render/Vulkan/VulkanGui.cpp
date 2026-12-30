/************************************************************************
     File:        VulkanGui.cpp

     Comment:     See VulkanGui.h. start() makes the objects in the order
                  each needs the ones before; stop() lets them go in the
                  opposite order.

*************************************************************************/
#include "VulkanGui.h"

#include "MatrixMath.h"
#include "Ui/UiAtlas.h"
#include "shaders/SpirV.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

namespace
{
std::string failed(const char *call, VkResult result)
{
    return std::string(call) + " failed (VkResult " + std::to_string(result) + ")";
}

VkShaderModule makeModule(VkDevice device, const uint32_t *code, size_t bytes)
{
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes;
    info.pCode = code;
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return module;
}

// The atlas's layout change, as a synchronization2 barrier (see
// VulkanRenderer.cpp's barrier()).
void atlasBarrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to,
                  VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                  VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    b.srcStageMask = srcStage;
    b.srcAccessMask = srcAccess;
    b.dstStageMask = dstStage;
    b.dstAccessMask = dstAccess;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(commands, &dependency);
}
} // namespace

VulkanGui::~VulkanGui()
{
    stop();
}

bool VulkanGui::start(VulkanRenderer &renderer, std::string &error)
{
    m_renderer = &renderer;
    m_device = renderer.device();
    // The pipeline names the swapchain's pixel format, which is not known
    // yet when the window starts minimised (no swapchain): then record()
    // makes it once there is one.
    const VkFormat format = renderer.colorFormat();
    if (!makeAtlas(error) || !makeLayout(error) ||
        (format != VK_FORMAT_UNDEFINED && !makePipeline(format, error)))
    {
        stop();
        return false;
    }
    return true;
}

//************************************************************************
//
// * The atlas: an image on the card, filled through a staging buffer
//========================================================================
bool VulkanGui::makeAtlas(std::string &error)
{
    const std::vector<unsigned char> pixels = ui::UiAtlas::build();
    const VkDeviceSize bytes = pixels.size();

    // 1. The pixels into a buffer the processor can write (host visible).
    //    The image itself lives in the card's own memory, which the
    //    processor may not be able to reach at all.
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!m_renderer->makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                staging, stagingMemory, error))
        return false;
    void *mapped = nullptr;
    const VkResult mapResult = vkMapMemory(m_device, stagingMemory, 0, bytes, 0, &mapped);
    if (mapResult != VK_SUCCESS)
    {
        error = failed("vkMapMemory", mapResult);
        vkDestroyBuffer(m_device, staging, nullptr);
        vkFreeMemory(m_device, stagingMemory, nullptr);
        return false;
    }
    std::memcpy(mapped, pixels.data(), pixels.size());
    vkUnmapMemory(m_device, stagingMemory);

    // 2. The image: UiAtlas::kSize square, RGBA, to be copied into and then sampled.
    //    UNORM, as the swapchain: the atlas's bytes are used as they are.
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_R8G8B8A8_UNORM;
    image.extent = {ui::UiAtlas::kSize, ui::UiAtlas::kSize, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL; // the card's own arrangement, fast to sample
    image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(m_device, &image, nullptr, &m_atlas);
    if (result == VK_SUCCESS)
    {
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(m_device, m_atlas, &needs);
        VkMemoryAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex =
            m_renderer->memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        result = allocate.memoryTypeIndex == UINT32_MAX
                     ? VK_ERROR_FEATURE_NOT_PRESENT
                     : vkAllocateMemory(m_device, &allocate, nullptr, &m_atlasMemory);
        if (result == VK_SUCCESS)
            result = vkBindImageMemory(m_device, m_atlas, m_atlasMemory, 0);
    }

    // 3. Copy, with the layouts the copy and then the shader want.
    if (result == VK_SUCCESS &&
        !m_renderer->runNow(
            [&](VkCommandBuffer commands) {
                atlasBarrier(commands, m_atlas, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                             VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {ui::UiAtlas::kSize, ui::UiAtlas::kSize, 1};
                vkCmdCopyBufferToImage(commands, staging, m_atlas,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                atlasBarrier(commands, m_atlas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                             VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            },
            error))
        result = VK_ERROR_UNKNOWN;
    else if (result != VK_SUCCESS)
        error = failed("vkCreateImage / vkAllocateMemory", result);
    // runNow waited for the copy, so the staging buffer can go now.
    vkDestroyBuffer(m_device, staging, nullptr);
    vkFreeMemory(m_device, stagingMemory, nullptr);
    if (result != VK_SUCCESS)
        return false;

    // 4. A view (the whole image, as RGBA) and a sampler: nearest
    //    filtering keeps the pixel font sharp, as GL_NEAREST does.
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = m_atlas;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = VK_FORMAT_R8G8B8A8_UNORM;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    result = vkCreateImageView(m_device, &view, nullptr, &m_atlasView);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateImageView", result);
        return false;
    }
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = VK_FILTER_NEAREST;
    sampler.minFilter = VK_FILTER_NEAREST;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    result = vkCreateSampler(m_device, &sampler, nullptr, &m_sampler);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateSampler", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * What the shaders read besides vertices: the descriptor set and the
//   pipeline layout, made once
//========================================================================
bool VulkanGui::makeLayout(std::string &error)
{
    // What the shader reads besides vertices: one image with its sampler
    // (gui.frag's set 0, binding 0). A descriptor set holds the actual
    // atlas; its layout says what kind of thing goes where.
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo setLayout{};
    setLayout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    setLayout.bindingCount = 1;
    setLayout.pBindings = &binding;
    VkResult result = vkCreateDescriptorSetLayout(m_device, &setLayout, nullptr, &m_setLayout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorSetLayout", result);
        return false;
    }
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = 1;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_descriptorPool);
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = m_descriptorPool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &m_setLayout;
    if (result == VK_SUCCESS)
        result = vkAllocateDescriptorSets(m_device, &allocate, &m_set);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorPool / vkAllocateDescriptorSets", result);
        return false;
    }
    // The atlas never changes, so the set is written once (OpenGL's
    // glBindTexture, but bound to the set, not to global state).
    VkDescriptorImageInfo atlas{};
    atlas.sampler = m_sampler;
    atlas.imageView = m_atlasView;
    atlas.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &atlas;
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);

    // The pipeline layout: the descriptor set plus 64 bytes of push
    // constants for gui.vert's matrix.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = sizeof(m_projection);
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &m_setLayout;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    result = vkCreatePipelineLayout(m_device, &layout, nullptr, &m_layout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreatePipelineLayout", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * The pipeline: everything about how to draw, made again only if the
//   swapchain's pixel format changes
//========================================================================
bool VulkanGui::makePipeline(VkFormat colorFormat, std::string &error)
{
    m_pipelineFormat = colorFormat;

    // The shaders, from SPIR-V compiled ahead of time.
    VkShaderModule vertexShader = makeModule(m_device, SpirV::guiVert, sizeof(SpirV::guiVert));
    VkShaderModule fragmentShader = makeModule(m_device, SpirV::guiFrag, sizeof(SpirV::guiFrag));
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    // How ui::Vertex is laid out: one buffer, 24 bytes a vertex, four
    // attributes at gui.vert's locations 0 to 3. The colour's four bytes
    // are read as 0..1 (UNORM), as glColorPointer's GL_UNSIGNED_BYTE are.
    VkVertexInputBindingDescription vertexBinding{};
    vertexBinding.binding = 0;
    vertexBinding.stride = sizeof(ui::Vertex);
    vertexBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ui::Vertex, x)};
    attributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ui::Vertex, u)};
    attributes[2] = {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(ui::Vertex, color)};
    attributes[3] = {3, 0, VK_FORMAT_R32_SFLOAT, offsetof(ui::Vertex, depth)};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount = 4;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; // 3 vertices a triangle

    // The viewport and scissor change with the window: set with each draw
    // (dynamic state) rather than making the pipeline again.
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE; // glDisable(GL_CULL_FACE)
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA): see-through panels
    // and the font's edges over what is behind them.
    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_TRUE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    // Premultiplied UI coverage when drawing into the transparent FG layer.
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1;
    blending.pAttachments = &blend;

    // Dynamic rendering: the pipeline names the formats it draws into
    // instead of a render pass.
    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat;
    // The frame's rendering has a depth buffer too (step 5), so the
    // pipeline names its format. The interface has depth 0, before
    // everything: it is simply drawn over the terrain. Lights in the world
    // drawn with it (ADR 0045) have their own, and are hidden by what stands
    // before them.
    rendering.depthAttachmentFormat = m_renderer->depthFormat();
    // (and its stencil, step 10h, in the same image: neither tested nor written)
    if (m_renderer->hasStencil())
        rendering.stencilAttachmentFormat = m_renderer->depthFormat();
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_FALSE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.pNext = &rendering;
    pipeline.stageCount = 2;
    pipeline.pStages = stages;
    pipeline.pVertexInputState = &vertexInput;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState = &viewport;
    pipeline.pRasterizationState = &raster;
    pipeline.pMultisampleState = &multisample;
    pipeline.pColorBlendState = &blending;
    pipeline.pDynamicState = &dynamic;
    pipeline.pDepthStencilState = &depth;
    pipeline.layout = m_layout;
    const VkResult result = vertexShader && fragmentShader
                                ? vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipeline,
                                                            nullptr, &m_pipeline)
                                : VK_ERROR_UNKNOWN;
    // The pipeline keeps its own copy of the compiled shaders.
    if (vertexShader)
        vkDestroyShaderModule(m_device, vertexShader, nullptr);
    if (fragmentShader)
        vkDestroyShaderModule(m_device, fragmentShader, nullptr);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateShaderModule / vkCreateGraphicsPipelines", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanGui::set(const ui::Gui &gui)
{
    ui::triangles(gui, m_vertices);
    // OpenGL's matrix, then flipped for Vulkan's clip space (y down).
    float glProjection[16];
    gui.projection(glProjection);
    vulkanFromOpenGL(glProjection, m_projection);
}

void VulkanGui::record(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    m_drawn = 0;
    // A new swapchain with another pixel format (or the first one, when the
    // window started minimised): a pipeline for it. The swapchain was made
    // after every frame in flight finished, but wait anyway before the old
    // pipeline goes; this happens about never.
    const VkFormat format = m_renderer->colorFormat();
    if (format != VK_FORMAT_UNDEFINED && format != m_pipelineFormat)
    {
        if (m_pipeline != VK_NULL_HANDLE)
        {
            m_renderer->waitIdle();
            vkDestroyPipeline(m_device, m_pipeline, nullptr);
            m_pipeline = VK_NULL_HANDLE;
        }
        std::string error;
        if (!makePipeline(format, error)) // no interface until the format changes again
            std::fprintf(stderr, "VulkanGui: %s\n", error.c_str());
    }
    if (m_pipeline == VK_NULL_HANDLE || m_vertices.empty())
        return;
    // This frame in flight's buffer: its fence was waited for, so the card
    // no longer reads it. Too small: make a bigger one (half as much again).
    FrameBuffer &buffer = m_buffers[frame];
    if (buffer.capacity < m_vertices.size())
    {
        if (buffer.buffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(m_device, buffer.buffer, nullptr);
            vkFreeMemory(m_device, buffer.memory, nullptr);
            buffer = FrameBuffer();
        }
        const size_t capacity = m_vertices.size() + m_vertices.size() / 2;
        std::string error;
        if (!m_renderer->makeBuffer(
                capacity * sizeof(ui::Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                buffer.buffer, buffer.memory, error) ||
            vkMapMemory(m_device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped) != VK_SUCCESS)
            return; // no interface this frame
        buffer.capacity = capacity;
    }
    // HOST_COHERENT: no flush needed; the submit makes the writes visible.
    std::memcpy(buffer.mapped, m_vertices.data(), m_vertices.size() * sizeof(ui::Vertex));

    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &m_set, 0,
                            nullptr);
    vkCmdPushConstants(commands, m_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(m_projection),
                       m_projection);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &buffer.buffer, &offset);
    vkCmdDraw(commands, static_cast<uint32_t>(m_vertices.size()), 1, 0, 0);
    m_drawn = m_vertices.size();
}

void VulkanGui::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle(); // nothing may be in use when it goes
    for (FrameBuffer &buffer : m_buffers)
    {
        if (buffer.buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(m_device, buffer.buffer, nullptr);
        if (buffer.memory != VK_NULL_HANDLE)
            vkFreeMemory(m_device, buffer.memory, nullptr); // unmaps it too
        buffer = FrameBuffer();
    }
    if (m_pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(m_device, m_pipeline, nullptr);
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    if (m_descriptorPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr); // and its set
    if (m_setLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_setLayout, nullptr);
    if (m_sampler != VK_NULL_HANDLE)
        vkDestroySampler(m_device, m_sampler, nullptr);
    if (m_atlasView != VK_NULL_HANDLE)
        vkDestroyImageView(m_device, m_atlasView, nullptr);
    if (m_atlas != VK_NULL_HANDLE)
        vkDestroyImage(m_device, m_atlas, nullptr);
    if (m_atlasMemory != VK_NULL_HANDLE)
        vkFreeMemory(m_device, m_atlasMemory, nullptr);
    m_pipeline = VK_NULL_HANDLE;
    m_pipelineFormat = VK_FORMAT_UNDEFINED;
    m_layout = VK_NULL_HANDLE;
    m_descriptorPool = VK_NULL_HANDLE;
    m_set = VK_NULL_HANDLE;
    m_setLayout = VK_NULL_HANDLE;
    m_sampler = VK_NULL_HANDLE;
    m_atlasView = VK_NULL_HANDLE;
    m_atlas = VK_NULL_HANDLE;
    m_atlasMemory = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
}
