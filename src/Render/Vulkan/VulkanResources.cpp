/************************************************************************
     File:        VulkanResources.cpp

     Comment:     See VulkanResources.h.

*************************************************************************/
#include "VulkanResources.h"

#include "MatrixMath.h"

#include <cstring>

namespace VulkanResources
{
FrameData frameData(const float glViewProjection[16], const BlockMesh::Lights &lights)
{
    FrameData data{};
    vulkanFromOpenGL(glViewProjection, data.viewProjection);
    for (int k = 0; k < 3; ++k)
    {
        data.ambient[k] = lights.ambient[k];
        for (int i = 0; i < 3; ++i)
        {
            data.lightDirection[i][k] = lights.direction[i][k];
            data.lightDiffuse[i][k] = lights.diffuse[i][k];
        }
    }
    data.ambient[3] = lights.on ? 1.0f : 0.0f;
    const BlockMesh::Spot &spot = lights.spot;
    for (int k = 0; k < 3; ++k)
    {
        data.spotPosition[k] = spot.position[k];
        data.spotDirection[k] = spot.direction[k];
        data.spotDiffuse[k] = spot.diffuse[k];
        data.spotAttenuation[k] = spot.attenuation[k];
    }
    data.spotPosition[3] = spot.on ? 1.0f : 0.0f;
    data.spotDirection[3] = BlockMesh::cosCutoff(spot);
    data.spotDiffuse[3] = spot.exponent;
    return data;
}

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

void imageBarrier(VkCommandBuffer commands, VkImage image, uint32_t levels, VkImageLayout from,
                  VkImageLayout to, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                  VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess,
                  VkImageAspectFlags aspect)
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
    b.subresourceRange = {aspect, 0, levels, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(commands, &dependency);
}

// The copy is followed by a barrier: the card's copy writes made visible
// to the stage that reads the buffer later, even though runNow waits for
// the copy to finish; waiting on the processor's side alone does not order
// the card's memory for later work.
bool deviceBuffer(VulkanRenderer &renderer, const void *data, VkDeviceSize bytes,
                  VkBufferUsageFlags usage, VkPipelineStageFlags2 readStage,
                  VkAccessFlags2 readAccess, VkBuffer &buffer, VkDeviceMemory &memory,
                  std::string &error)
{
    const VkDevice device = renderer.device();
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!renderer.makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             staging, stagingMemory, error))
        return false;
    void *mapped = nullptr;
    const VkResult mapResult = vkMapMemory(device, stagingMemory, 0, bytes, 0, &mapped);
    bool ok = mapResult == VK_SUCCESS;
    if (!ok)
        error = failed("vkMapMemory", mapResult);
    if (ok)
    {
        std::memcpy(mapped, data, static_cast<size_t>(bytes));
        vkUnmapMemory(device, stagingMemory);
        ok = renderer.makeBuffer(bytes, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, buffer, memory, error);
    }
    if (ok)
        ok = renderer.runNow(
            [&](VkCommandBuffer commands) {
                VkBufferCopy region{0, 0, bytes};
                vkCmdCopyBuffer(commands, staging, buffer, 1, &region);
                VkBufferMemoryBarrier2 b{};
                b.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
                b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
                b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                b.dstStageMask = readStage;
                b.dstAccessMask = readAccess;
                b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.buffer = buffer;
                b.size = VK_WHOLE_SIZE;
                VkDependencyInfo dependency{};
                dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                dependency.bufferMemoryBarrierCount = 1;
                dependency.pBufferMemoryBarriers = &b;
                vkCmdPipelineBarrier2(commands, &dependency);
            },
            error);
    vkDestroyBuffer(device, staging, nullptr);
    vkFreeMemory(device, stagingMemory, nullptr);
    if (!ok) // nothing half made: the caller gets no buffer
        destroyBuffer(device, buffer, memory);
    return ok;
}

void destroyBuffer(VkDevice device, VkBuffer &buffer, VkDeviceMemory &memory)
{
    if (buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(device, buffer, nullptr);
    if (memory != VK_NULL_HANDLE)
        vkFreeMemory(device, memory, nullptr);
    buffer = VK_NULL_HANDLE;
    memory = VK_NULL_HANDLE;
}

bool makeImage(VulkanRenderer &renderer, VkFormat format, uint32_t width, uint32_t height,
               uint32_t levels, VkImageUsageFlags usage, VkImageAspectFlags aspect, Image &image,
               std::string &error, VkImageType type, uint32_t depth)
{
    const VkDevice device = renderer.device();
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = type;
    info.format = format;
    info.extent = {width, height, depth};
    info.mipLevels = levels;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(device, &info, nullptr, &image.image);
    if (result == VK_SUCCESS)
    {
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(device, image.image, &needs);
        VkMemoryAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex =
            renderer.memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        result = allocate.memoryTypeIndex == UINT32_MAX
                     ? VK_ERROR_FEATURE_NOT_PRESENT
                     : vkAllocateMemory(device, &allocate, nullptr, &image.memory);
        if (result == VK_SUCCESS)
            result = vkBindImageMemory(device, image.image, image.memory, 0);
    }
    if (result == VK_SUCCESS)
    {
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = image.image;
        view.viewType = type == VK_IMAGE_TYPE_3D ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {aspect, 0, levels, 0, 1};
        result = vkCreateImageView(device, &view, nullptr, &image.view);
    }
    if (result != VK_SUCCESS)
    {
        error = failed("image (vkCreateImage / vkAllocateMemory / vkCreateImageView)", result);
        destroyImage(device, image); // nothing half made
        return false;
    }
    return true;
}

bool makePipeline(VkDevice device, const PipelineSetup &setup, VkPipeline &pipeline,
                  std::string &error)
{
    VkShaderModule vertexShader = makeModule(device, setup.vertexCode, setup.vertexBytes);
    VkShaderModule fragmentShader =
        setup.fragmentCode ? makeModule(device, setup.fragmentCode, setup.fragmentBytes)
                           : VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";
    // (a bool constant is 32 bits in SPIR-V: VK_TRUE)
    const VkBool32 flag = VK_TRUE;
    const VkSpecializationMapEntry flagEntry{0, 0, sizeof(flag)};
    VkSpecializationInfo specialization{};
    specialization.mapEntryCount = 1;
    specialization.pMapEntries = &flagEntry;
    specialization.dataSize = sizeof(flag);
    specialization.pData = &flag;
    if (setup.fragmentFlag)
        stages[1].pSpecializationInfo = &specialization;

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    const VkVertexInputBindingDescription bindings[2] = {setup.binding, setup.instances};
    // (no attributes: no buffer either, the vertices made from
    // gl_VertexIndex, as cloudMap.vert's triangle, step 10n)
    vertexInput.vertexBindingDescriptionCount =
        setup.attributes.empty() ? 0 : (setup.instances.stride > 0 ? 2 : 1);
    vertexInput.pVertexBindingDescriptions = bindings;
    vertexInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(setup.attributes.size());
    vertexInput.pVertexAttributeDescriptions = setup.attributes.data();

    // Triangles: the quads (GL_QUADS, GL_QUAD_STRIP) through index buffers
    // (or points: step 8d's specks and bubbles).
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = setup.topology;

    // The viewport and scissor are set while recording (the window's size
    // changes; a shadow map has its own).
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    // Step 10l: and with backs culled, which way round is the front
    // (core since Vulkan 1.3, as dynamic rendering).
    // ADR 0037: and how far the depth is pushed back, where it is.
    VkDynamicState dynamicStates[5] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    uint32_t dynamicCount = 2;
    if (setup.cullAsSet)
        dynamicStates[dynamicCount++] = VK_DYNAMIC_STATE_CULL_MODE;
    if (setup.cullBacks || setup.cullAsSet)
        dynamicStates[dynamicCount++] = VK_DYNAMIC_STATE_FRONT_FACE;
    if (setup.depthBias)
        dynamicStates[dynamicCount++] = VK_DYNAMIC_STATE_DEPTH_BIAS;
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = dynamicCount;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    // OpenGL draws them without culling too, but the solid blocks (step 10l)
    raster.cullMode = setup.cullBacks ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    // glPolygonOffset(slope, constant): each fragment's depth pushed back
    // by slope x how steeply the triangle faces away + constant x the
    // smallest step the depth format has
    raster.depthBiasEnable = setup.depthBias ? VK_TRUE : VK_FALSE;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LESS), glDepthMask(GL_TRUE):
    // a fragment is kept if it is nearer than what is there, and then is
    // what is there (or as near, with GL_LEQUAL: setup.depthCompare).
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = setup.depthTest ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = setup.depthTest && setup.depthWrite ? VK_TRUE : VK_FALSE;
    depth.depthCompareOp = setup.depthCompare;
    // Step 10h: the stencil, its first bit only (glStencilMask(0x1))
    const bool stencil = VulkanRenderer::hasStencil(setup.depthFormat);
    if (stencil && setup.stencil != PipelineSetup::Stencil::Off)
    {
        VkStencilOpState op{};
        op.compareMask = op.writeMask = 1u;
        if (setup.stencil == PipelineSetup::Stencil::Shadow)
        {
            op.compareOp = VK_COMPARE_OP_EQUAL;
            op.reference = 1u;
            op.failOp = VK_STENCIL_OP_KEEP;
            op.passOp = op.depthFailOp = VK_STENCIL_OP_ZERO;
        }
        else
        {
            op.compareOp = VK_COMPARE_OP_ALWAYS;
            op.reference = setup.stencil == PipelineSetup::Stencil::Floor ? 1u : 0u;
            op.failOp = op.passOp = op.depthFailOp = VK_STENCIL_OP_REPLACE;
            if (setup.stencil == PipelineSetup::Stencil::Under) // (setupUnder())
                op.depthFailOp = VK_STENCIL_OP_KEEP;
        }
        depth.stencilTestEnable = VK_TRUE;
        depth.front = depth.back = op;
    }

    // Opaque: no blending (holes are thrown away in the shaders); or, added
    // to what is there (glBlendFunc(GL_ONE, GL_ONE): light that glows).
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = setup.colorWrite
                               ? VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
                               : 0;
    if (setup.blend != PipelineSetup::Blend::Off)
    {
        // source * src factor + picture * dst factor, the alpha alike
        VkBlendFactor source = VK_BLEND_FACTOR_ONE, picture = VK_BLEND_FACTOR_ONE; // Add
        if (setup.blend == PipelineSetup::Blend::Multiply)
        {
            source = VK_BLEND_FACTOR_ZERO;
            picture = VK_BLEND_FACTOR_SRC_COLOR;
        }
        else if (setup.blend == PipelineSetup::Blend::Over ||
                 setup.blend == PipelineSetup::Blend::OverKeepAlpha)
        {
            source = VK_BLEND_FACTOR_SRC_ALPHA;
            picture = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        }
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = source;
        // (SRC_COLOR for the alpha is the source's alpha, as OpenGL has it)
        blend.dstColorBlendFactor = blend.dstAlphaBlendFactor = picture;
        blend.colorBlendOp = blend.alphaBlendOp = VK_BLEND_OP_ADD;
        if (setup.blend == PipelineSetup::Blend::OverKeepAlpha)
        {
            // the picture's alpha as it was: 0 x the new one + 1 x its own
            blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        }
    }
    // Step 10d: a second picture (the sea's scene's, for the special
    // materials' traced reflections) blended the same way: they must be
    // alike unless the card's independentBlend feature is asked for
    const VkPipelineColorBlendAttachmentState blends[2] = {blend, blend};
    const VkFormat formats[2] = {setup.colorFormat, setup.secondFormat};
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    const bool colour = setup.colorFormat != VK_FORMAT_UNDEFINED;
    const uint32_t pictures =
        colour ? (setup.secondFormat != VK_FORMAT_UNDEFINED ? 2u : 1u) : 0u; // a shadow map: none
    blending.attachmentCount = pictures;
    blending.pAttachments = blends;

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = pictures;
    rendering.pColorAttachmentFormats = formats;
    rendering.depthAttachmentFormat = setup.depthFormat;
    // (the window's depth buffer has its stencil in the same image: step 10h)
    rendering.stencilAttachmentFormat = stencil ? setup.depthFormat : VK_FORMAT_UNDEFINED;

    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = setup.fragmentCode ? 2 : 1; // none: depth only
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blending;
    info.pDynamicState = &dynamic;
    info.layout = setup.layout;
    const bool modules = vertexShader && (fragmentShader || !setup.fragmentCode);
    const VkResult result =
        modules ? vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline)
                : VK_ERROR_UNKNOWN;
    if (vertexShader)
        vkDestroyShaderModule(device, vertexShader, nullptr);
    if (fragmentShader)
        vkDestroyShaderModule(device, fragmentShader, nullptr);
    if (result != VK_SUCCESS)
    {
        pipeline = VK_NULL_HANDLE;
        error = failed("vkCreateShaderModule / vkCreateGraphicsPipelines", result);
        return false;
    }
    return true;
}

void destroyPipeline(VkDevice device, VkPipeline &pipeline)
{
    if (pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(device, pipeline, nullptr);
    pipeline = VK_NULL_HANDLE;
}

bool uploadImages(VulkanRenderer &renderer, const std::vector<Picture> &pictures,
                  std::vector<Image> &images, std::string &error)
{
    const VkDevice device = renderer.device();
    // Every picture's every level, one after another in one staging buffer.
    struct Level
    {
        size_t picture;
        uint32_t level, width, height;
        VkDeviceSize offset;
    };
    std::vector<Level> levels;
    std::vector<unsigned char> bytes;
    for (size_t p = 0; p < pictures.size(); ++p)
    {
        uint32_t width = pictures[p].width, height = pictures[p].height;
        for (size_t l = 0; l < pictures[p].levels.size(); ++l)
        {
            levels.push_back({p, static_cast<uint32_t>(l), width, height, bytes.size()});
            bytes.insert(bytes.end(), pictures[p].levels[l].begin(), pictures[p].levels[l].end());
            width = width > 1 ? width / 2 : 1;
            height = height > 1 ? height / 2 : 1;
        }
    }
    images.assign(pictures.size(), Image());
    if (bytes.empty())
        return true;

    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!renderer.makeBuffer(bytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             staging, stagingMemory, error))
        return false;
    void *mapped = nullptr;
    VkResult result = vkMapMemory(device, stagingMemory, 0, bytes.size(), 0, &mapped);
    if (result == VK_SUCCESS)
    {
        std::memcpy(mapped, bytes.data(), bytes.size());
        vkUnmapMemory(device, stagingMemory);
    }
    else
        error = failed("vkMapMemory", result);

    // The images, each with as many levels as its picture.
    for (size_t p = 0; p < pictures.size() && result == VK_SUCCESS; ++p)
        if (!makeImage(renderer, VK_FORMAT_R8G8B8A8_UNORM, pictures[p].width, pictures[p].height,
                       static_cast<uint32_t>(pictures[p].levels.size()),
                       VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                       VK_IMAGE_ASPECT_COLOR_BIT, images[p], error))
            result = VK_ERROR_UNKNOWN;
    // One submission copies every level of every picture: each image to
    // TRANSFER_DST, the copies, then each to SHADER_READ_ONLY for the
    // fragment shader (step 4's two barriers, for all the levels at once).
    if (result == VK_SUCCESS &&
        !renderer.runNow(
            [&](VkCommandBuffer commands) {
                for (size_t p = 0; p < pictures.size(); ++p)
                    imageBarrier(commands, images[p].image,
                                 static_cast<uint32_t>(pictures[p].levels.size()),
                                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COPY_BIT,
                                 VK_ACCESS_2_TRANSFER_WRITE_BIT);
                for (const Level &level : levels)
                {
                    VkBufferImageCopy region{};
                    region.bufferOffset = level.offset;
                    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level.level, 0, 1};
                    region.imageExtent = {level.width, level.height, 1};
                    vkCmdCopyBufferToImage(commands, staging, images[level.picture].image,
                                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                }
                for (size_t p = 0; p < pictures.size(); ++p)
                    imageBarrier(
                        commands, images[p].image, static_cast<uint32_t>(pictures[p].levels.size()),
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            },
            error))
        result = VK_ERROR_UNKNOWN;
    vkDestroyBuffer(device, staging, nullptr);
    vkFreeMemory(device, stagingMemory, nullptr);
    return result == VK_SUCCESS;
}

void destroyImage(VkDevice device, Image &image)
{
    if (image.view != VK_NULL_HANDLE)
        vkDestroyImageView(device, image.view, nullptr);
    if (image.image != VK_NULL_HANDLE)
        vkDestroyImage(device, image.image, nullptr);
    if (image.memory != VK_NULL_HANDLE)
        vkFreeMemory(device, image.memory, nullptr);
    image = Image();
}
} // namespace VulkanResources
