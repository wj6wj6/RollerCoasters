/************************************************************************
     File:        VulkanTerrain.cpp

     Comment:     See VulkanTerrain.h. start() makes the objects in the
                  order each needs the ones before; stop() lets them go in
                  the opposite order.

*************************************************************************/
#include "VulkanTerrain.h"

#include "Frustum.h"
#include "LandTextures.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "shaders/SpirV.h"

#include <algorithm>
#include <cstddef>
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

void imageBarrier(VkCommandBuffer commands, VkImage image, uint32_t levels, VkImageLayout from,
                  VkImageLayout to, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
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
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(commands, &dependency);
}

// A buffer on the card (DEVICE_LOCAL, fastest for the card to read, maybe
// not reachable from the processor at all) filled from `data` through a
// staging buffer the processor can write. The copy is followed by a
// barrier: the card's copy writes made visible to the stage that reads
// the buffer later (`readStage`/`readAccess`), even though runNow waits
// for the copy to finish; waiting on the processor's side alone does not
// order the card's memory for later work.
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
    return ok;
}
} // namespace

VulkanTerrain::~VulkanTerrain()
{
    stop();
}

bool VulkanTerrain::start(VulkanRenderer &renderer, std::string &error)
{
    m_renderer = &renderer;
    m_device = renderer.device();
    const VkFormat format = renderer.colorFormat();
    if (!makeTextures(error) || !makeLayouts(error) ||
        (format != VK_FORMAT_UNDEFINED && !makePipeline(format, error)))
    {
        stop();
        return false;
    }
    return true;
}

//************************************************************************
//
// * The textures: one image each, with all its mip levels
//========================================================================
bool VulkanTerrain::makeTextures(std::string &error)
{
    // Every texture's every level, one after another in one staging buffer.
    struct Level
    {
        int texture, level, size;
        VkDeviceSize offset;
    };
    std::vector<Level> levels;
    std::vector<unsigned char> bytes;
    std::vector<int> levelCounts(LandTextures::TEXTURE_COUNT, 0);
    std::vector<uint32_t> sides(LandTextures::TEXTURE_COUNT, 0);
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
    {
        const std::vector<PixelArt::Image> mips = PixelArt::mipmaps(LandTextures::make(t));
        int size = PixelArt::sizeOf(mips[0]);
        sides[static_cast<size_t>(t)] = static_cast<uint32_t>(size);
        for (size_t l = 0; l < mips.size(); ++l, size /= 2)
        {
            levels.push_back({t, static_cast<int>(l), size, bytes.size()});
            bytes.insert(bytes.end(), mips[l].begin(), mips[l].end());
        }
        levelCounts[static_cast<size_t>(t)] = static_cast<int>(mips.size());
    }

    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!m_renderer->makeBuffer(bytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                staging, stagingMemory, error))
        return false;
    void *mapped = nullptr;
    VkResult result = vkMapMemory(m_device, stagingMemory, 0, bytes.size(), 0, &mapped);
    if (result == VK_SUCCESS)
    {
        std::memcpy(mapped, bytes.data(), bytes.size());
        vkUnmapMemory(m_device, stagingMemory);
    }
    else
        error = failed("vkMapMemory", result);

    // The images, each with as many levels as its mipmaps.
    m_textures.resize(LandTextures::TEXTURE_COUNT);
    for (int t = 0; t < LandTextures::TEXTURE_COUNT && result == VK_SUCCESS; ++t)
    {
        Texture &texture = m_textures[static_cast<size_t>(t)];
        const uint32_t side = sides[static_cast<size_t>(t)];
        const uint32_t mipLevels = static_cast<uint32_t>(levelCounts[static_cast<size_t>(t)]);
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = VK_FORMAT_R8G8B8A8_UNORM; // GL_RGBA, the bytes as they are
        image.extent = {side, side, 1};
        image.mipLevels = mipLevels;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(m_device, &image, nullptr, &texture.image);
        if (result != VK_SUCCESS)
            break;
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(m_device, texture.image, &needs);
        VkMemoryAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex =
            m_renderer->memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        result = allocate.memoryTypeIndex == UINT32_MAX
                     ? VK_ERROR_FEATURE_NOT_PRESENT
                     : vkAllocateMemory(m_device, &allocate, nullptr, &texture.memory);
        if (result == VK_SUCCESS)
            result = vkBindImageMemory(m_device, texture.image, texture.memory, 0);
        if (result != VK_SUCCESS)
            break;
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = texture.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = VK_FORMAT_R8G8B8A8_UNORM;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
        result = vkCreateImageView(m_device, &view, nullptr, &texture.view);
    }
    if (result != VK_SUCCESS && error.empty())
        error = failed("texture (vkCreateImage / vkAllocateMemory / vkCreateImageView)", result);

    // One submission copies every level of every texture: each image to
    // TRANSFER_DST, the copies, then each to SHADER_READ_ONLY for the
    // fragment shader (step 4's two barriers, for all the levels at once).
    if (result == VK_SUCCESS &&
        !m_renderer->runNow(
            [&](VkCommandBuffer commands) {
                for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
                    imageBarrier(commands, m_textures[static_cast<size_t>(t)].image,
                                 static_cast<uint32_t>(levelCounts[static_cast<size_t>(t)]),
                                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COPY_BIT,
                                 VK_ACCESS_2_TRANSFER_WRITE_BIT);
                for (const Level &level : levels)
                {
                    VkBufferImageCopy region{};
                    region.bufferOffset = level.offset;
                    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,
                                               static_cast<uint32_t>(level.level), 0, 1};
                    region.imageExtent = {static_cast<uint32_t>(level.size),
                                          static_cast<uint32_t>(level.size), 1};
                    vkCmdCopyBufferToImage(commands, staging,
                                           m_textures[static_cast<size_t>(level.texture)].image,
                                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                }
                for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
                    imageBarrier(commands, m_textures[static_cast<size_t>(t)].image,
                                 static_cast<uint32_t>(levelCounts[static_cast<size_t>(t)]),
                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                 VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            },
            error))
        result = VK_ERROR_UNKNOWN;
    vkDestroyBuffer(m_device, staging, nullptr);
    vkFreeMemory(m_device, stagingMemory, nullptr);
    if (result != VK_SUCCESS)
        return false;

    // PixelArt::uploadInto's filtering: nearest up close (crisp pixels),
    // nearest within a level but blended between two levels far away
    // (GL_NEAREST_MIPMAP_LINEAR); wrapping across, and down too except for
    // the side textures, whose top row must stay at the top.
    for (VkSampler *sampler : {&m_repeat, &m_clampT})
    {
        VkSamplerCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_NEAREST;
        info.minFilter = VK_FILTER_NEAREST;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.addressModeV = sampler == &m_repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                                                 : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.maxLod = VK_LOD_CLAMP_NONE; // as many levels as the image has
        result = vkCreateSampler(m_device, &info, nullptr, sampler);
        if (result != VK_SUCCESS)
        {
            error = failed("vkCreateSampler", result);
            return false;
        }
    }
    return true;
}

//************************************************************************
//
// * Descriptor sets: the frame's data (set 0) and each texture (set 1)
//========================================================================
bool VulkanTerrain::makeLayouts(std::string &error)
{
    VkDescriptorSetLayoutBinding frame{};
    frame.binding = 0;
    frame.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    frame.descriptorCount = 1;
    frame.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    VkDescriptorSetLayoutBinding texture{};
    texture.binding = 0;
    texture.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    texture.descriptorCount = 1;
    texture.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = 1;
    layout.pBindings = &frame;
    VkResult result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_frameLayout);
    layout.pBindings = &texture;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_textureLayout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorSetLayout", result);
        return false;
    }

    const uint32_t textures = static_cast<uint32_t>(m_textures.size());
    const uint32_t frames = VulkanRenderer::kMaxFramesInFlight;
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frames},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, textures}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames + textures;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_descriptorPool);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorPool", result);
        return false;
    }

    // One uniform buffer for each frame in flight, kept mapped: record()
    // writes frame N+1's while the card may still read frame N's (step 3).
    for (FrameBuffer &buffer : m_frames)
    {
        if (!m_renderer->makeBuffer(sizeof(FrameData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                    buffer.buffer, buffer.memory, error))
            return false;
        result = vkMapMemory(m_device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped);
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_descriptorPool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &m_frameLayout;
        if (result == VK_SUCCESS)
            result = vkAllocateDescriptorSets(m_device, &allocate, &buffer.set);
        if (result != VK_SUCCESS)
        {
            error = failed("vkMapMemory / vkAllocateDescriptorSets", result);
            return false;
        }
        VkDescriptorBufferInfo info{buffer.buffer, 0, sizeof(FrameData)};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = buffer.set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &info;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }

    // A set for each texture, written once: binding one is OpenGL's
    // glBindTexture.
    for (size_t t = 0; t < m_textures.size(); ++t)
    {
        Texture &picture = m_textures[t];
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_descriptorPool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &m_textureLayout;
        result = vkAllocateDescriptorSets(m_device, &allocate, &picture.set);
        if (result != VK_SUCCESS)
        {
            error = failed("vkAllocateDescriptorSets", result);
            return false;
        }
        VkDescriptorImageInfo image{};
        image.sampler = LandTextures::repeatsVertically(static_cast<int>(t)) ? m_repeat : m_clampT;
        image.imageView = picture.view;
        image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = picture.set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }

    const VkDescriptorSetLayout sets[] = {m_frameLayout, m_textureLayout};
    VkPipelineLayoutCreateInfo pipelineLayout{};
    pipelineLayout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayout.setLayoutCount = 2;
    pipelineLayout.pSetLayouts = sets;
    result = vkCreatePipelineLayout(m_device, &pipelineLayout, nullptr, &m_layout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreatePipelineLayout", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * The pipeline: as the interface's, plus the depth test
//========================================================================
bool VulkanTerrain::makePipeline(VkFormat colorFormat, std::string &error)
{
    m_pipelineFormat = colorFormat;
    VkShaderModule vertexShader =
        makeModule(m_device, SpirV::blocksVert, sizeof(SpirV::blocksVert));
    VkShaderModule fragmentShader =
        makeModule(m_device, SpirV::blocksFrag, sizeof(SpirV::blocksFrag));
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    // BlockMesh::PackedVertex as BlockMesh::Arena::draw() hands it to
    // OpenGL (glVertexPointer, glTexCoordPointer, glNormalPointer with
    // GL_BYTE, glColorPointer with GL_UNSIGNED_BYTE).
    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(BlockMesh::PackedVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT,
                     static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, pos))};
    attributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT,
                     static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, uv))};
    attributes[2] = {2, 0, VK_FORMAT_R8G8B8A8_SNORM,
                     static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, normal))};
    attributes[3] = {3, 0, VK_FORMAT_R8G8B8A8_UNORM,
                     static_cast<uint32_t>(offsetof(BlockMesh::PackedVertex, color))};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 4;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; // the quads, from the index buffer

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
    raster.cullMode = VK_CULL_MODE_NONE; // OpenGL draws them without culling too
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LESS), glDepthMask(GL_TRUE):
    // a fragment is kept if it is nearer than what is there, and then is
    // what is there.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS;

    // Opaque: no blending (the holes are thrown away in the shader).
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1;
    blending.pAttachments = &blend;

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat;
    rendering.depthAttachmentFormat = m_renderer->depthFormat();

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
    pipeline.pDepthStencilState = &depth;
    pipeline.pColorBlendState = &blending;
    pipeline.pDynamicState = &dynamic;
    pipeline.layout = m_layout;
    const VkResult result = vertexShader && fragmentShader
                                ? vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipeline,
                                                            nullptr, &m_pipeline)
                                : VK_ERROR_UNKNOWN;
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
// * The island's vertices, once
//========================================================================
bool VulkanTerrain::upload(const std::vector<LandWorld::PackedChunk> &chunks, std::string &error)
{
    if (m_device == VK_NULL_HANDLE)
    {
        error = "VulkanTerrain is not started";
        return false;
    }
    m_renderer->waitIdle(); // the old buffers may still be read
    dropWorld();

    // Every chunk's blocks and plants, one after another; each range
    // remembers where its vertices start in the whole.
    std::vector<BlockMesh::PackedVertex> vertices;
    int longest = 0; // the most vertices one draw takes: the index buffer's length
    for (const LandWorld::PackedChunk &packed : chunks)
    {
        Chunk chunk;
        for (int k = 0; k < 3; ++k)
        {
            chunk.lo[k] = packed.lo[k];
            chunk.hi[k] = packed.hi[k];
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            const BlockMesh::Mesh &mesh = pass == 0 ? packed.solid : packed.plant;
            std::vector<Range> &ranges = pass == 0 ? chunk.solid : chunk.plant;
            const int base = static_cast<int>(vertices.size());
            vertices.insert(vertices.end(), mesh.memory.begin(), mesh.memory.end());
            for (const BlockMesh::Range &range : mesh.ranges)
            {
                if (range.count < 4)
                    continue; // not one whole quad: nothing to draw
                ranges.push_back({range.texture, base + range.first, range.count});
                longest = (std::max)(longest, range.count);
            }
        }
        if (!chunk.solid.empty() || !chunk.plant.empty())
            m_chunks.push_back(std::move(chunk));
    }
    if (vertices.empty() || longest < 4)
    {
        m_chunks.clear();
        return true; // nothing to draw (and a buffer cannot be 0 bytes)
    }

    // Quads to triangles: vertices 0 1 2 3 of a quad become 0 1 2 and 0 2
    // 3, the way OpenGL splits GL_QUADS. The same numbers serve every draw,
    // which adds its own first vertex to each (vertexOffset).
    std::vector<uint32_t> indices;
    indices.reserve(static_cast<size_t>(longest / 4) * 6);
    for (uint32_t quad = 0; quad < static_cast<uint32_t>(longest / 4); ++quad)
        for (uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
            indices.push_back(quad * 4 + corner);

    m_vertexBytes = vertices.size() * sizeof(BlockMesh::PackedVertex);
    if (!deviceBuffer(
            *m_renderer, vertices.data(), m_vertexBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT, VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT,
            m_vertexBuffer, m_vertexMemory, error) ||
        !deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                      VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                      VK_ACCESS_2_INDEX_READ_BIT, m_indexBuffer, m_indexMemory, error))
    {
        dropWorld();
        return false;
    }
    return true;
}

void VulkanTerrain::dropWorld()
{
    if (m_vertexBuffer != VK_NULL_HANDLE)
        vkDestroyBuffer(m_device, m_vertexBuffer, nullptr);
    if (m_vertexMemory != VK_NULL_HANDLE)
        vkFreeMemory(m_device, m_vertexMemory, nullptr);
    if (m_indexBuffer != VK_NULL_HANDLE)
        vkDestroyBuffer(m_device, m_indexBuffer, nullptr);
    if (m_indexMemory != VK_NULL_HANDLE)
        vkFreeMemory(m_device, m_indexMemory, nullptr);
    m_vertexBuffer = m_indexBuffer = VK_NULL_HANDLE;
    m_vertexMemory = m_indexMemory = VK_NULL_HANDLE;
    m_vertexBytes = 0;
    m_chunks.clear();
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanTerrain::set(const float glViewProjection[16], const BlockMesh::Lights &lights)
{
    std::memcpy(m_glViewProjection, glViewProjection, sizeof(m_glViewProjection));
    vulkanFromOpenGL(glViewProjection, m_next.viewProjection);
    for (int k = 0; k < 3; ++k)
    {
        m_next.ambient[k] = lights.ambient[k];
        for (int i = 0; i < 3; ++i)
        {
            m_next.lightDirection[i][k] = lights.direction[i][k];
            m_next.lightDiffuse[i][k] = lights.diffuse[i][k];
        }
    }
    m_next.ambient[3] = lights.on ? 1.0f : 0.0f;
}

void VulkanTerrain::record(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    m_chunksDrawn = 0;
    m_drawCalls = 0;
    const VkFormat format = m_renderer ? m_renderer->colorFormat() : VK_FORMAT_UNDEFINED;
    if (format != VK_FORMAT_UNDEFINED && format != m_pipelineFormat && m_layout != VK_NULL_HANDLE)
    {
        if (m_pipeline != VK_NULL_HANDLE)
        {
            m_renderer->waitIdle();
            vkDestroyPipeline(m_device, m_pipeline, nullptr);
            m_pipeline = VK_NULL_HANDLE;
        }
        std::string error;
        makePipeline(format, error); // none: no terrain until the format changes again
    }
    if (m_pipeline == VK_NULL_HANDLE || m_vertexBuffer == VK_NULL_HANDLE)
        return;

    // This frame in flight's uniform buffer: its fence was waited for.
    FrameBuffer &data = m_frames[frame];
    std::memcpy(data.mapped, &m_next, sizeof(m_next));

    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &data.set, 0,
                            nullptr);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &m_vertexBuffer, &offset);
    vkCmdBindIndexBuffer(commands, m_indexBuffer, 0, VK_INDEX_TYPE_UINT32);

    // The chunks in view (LandWorld::draw's test), the blocks and then the
    // plants, as OpenGL draws them. Within each, the draws sorted by
    // texture, then by first vertex: chunk order within a texture (the
    // chunks lie in the buffer in their order), as BlockMesh::Arena::draw
    // sorts them, so each texture is bound once. std::sort with that tie
    // break gives stable_sort's order without its scratch memory.
    const Frustum view(m_glViewProjection);
    m_visible.clear();
    for (const Chunk &chunk : m_chunks)
        if (view.sees(chunk.lo, chunk.hi))
            m_visible.push_back(&chunk);
    m_chunksDrawn = static_cast<int>(m_visible.size());
    for (int pass = 0; pass < 2; ++pass)
    {
        m_draws.clear();
        for (const Chunk *chunk : m_visible)
            for (const Range &range : pass == 0 ? chunk->solid : chunk->plant)
                m_draws.push_back({range.texture, range.first, range.count});
        std::sort(m_draws.begin(), m_draws.end(), [](const Draw &a, const Draw &b) {
            return a.texture != b.texture ? a.texture < b.texture : a.first < b.first;
        });
        unsigned int bound = ~0u;
        for (const Draw &draw : m_draws)
        {
            if (draw.texture >= m_textures.size())
                continue;
            if (draw.texture != bound)
            {
                vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 1,
                                        &m_textures[draw.texture].set, 0, nullptr);
                bound = draw.texture;
            }
            // 6 indices for each 4 vertices, read from index 0, each one
            // plus this range's first vertex
            vkCmdDrawIndexed(commands, static_cast<uint32_t>(draw.count / 4 * 6), 1, 0, draw.first,
                             0);
            ++m_drawCalls;
        }
    }
}

void VulkanTerrain::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    dropWorld();
    if (m_pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(m_device, m_pipeline, nullptr);
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    for (FrameBuffer &buffer : m_frames)
    {
        if (buffer.buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(m_device, buffer.buffer, nullptr);
        if (buffer.memory != VK_NULL_HANDLE)
            vkFreeMemory(m_device, buffer.memory, nullptr);
        buffer = FrameBuffer();
    }
    if (m_descriptorPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr); // and its sets
    if (m_textureLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_textureLayout, nullptr);
    if (m_frameLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_frameLayout, nullptr);
    for (VkSampler sampler : {m_repeat, m_clampT})
        if (sampler != VK_NULL_HANDLE)
            vkDestroySampler(m_device, sampler, nullptr);
    for (Texture &texture : m_textures)
    {
        if (texture.view != VK_NULL_HANDLE)
            vkDestroyImageView(m_device, texture.view, nullptr);
        if (texture.image != VK_NULL_HANDLE)
            vkDestroyImage(m_device, texture.image, nullptr);
        if (texture.memory != VK_NULL_HANDLE)
            vkFreeMemory(m_device, texture.memory, nullptr);
    }
    m_textures.clear();
    m_pipeline = VK_NULL_HANDLE;
    m_pipelineFormat = VK_FORMAT_UNDEFINED;
    m_layout = VK_NULL_HANDLE;
    m_descriptorPool = VK_NULL_HANDLE;
    m_textureLayout = m_frameLayout = VK_NULL_HANDLE;
    m_repeat = m_clampT = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
}
