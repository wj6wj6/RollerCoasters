/************************************************************************
     File:        VulkanShadowTiles.cpp

     Comment:     See VulkanShadowTiles.h.

*************************************************************************/
#include "VulkanShadowTiles.h"

#include "shaders/SpirV.h"

using namespace VulkanResources;

namespace
{
// Tiles along each picture's side: at Shadows High 8 texels of either map to
// a tile, 1.2 and 2.3 world units. (Every size of map is a multiple of twice
// these: RenderPlan::shadows.)
const uint32_t kSides[VulkanShadowTiles::kMaps] = {256, 512};
// Two whole floats: a 24-bit depth fits, and a depth may not come out nearer
// or farther than it is.
const VkFormat kFormat = VK_FORMAT_R32G32_SFLOAT;
} // namespace

bool VulkanShadowTiles::start(VulkanRenderer &renderer, std::string &error)
{
    stop();
    m_renderer = &renderer;
    m_device = renderer.device();
    for (int map = 0; map < kMaps; ++map)
        if (!makeImage(renderer, kFormat, kSides[map], kSides[map], 1,
                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                       VK_IMAGE_ASPECT_COLOR_BIT, m_tiles[map], error))
        {
            stop();
            return false;
        }
    // (named by the sun's sets before they are drawn, and not read then:
    // readable, whatever is in them)
    if (!renderer.runNow(
            [&](VkCommandBuffer commands) {
                for (const Image &tiles : m_tiles)
                    imageBarrier(commands, tiles.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_NONE,
                                 0, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            },
            error))
    {
        stop();
        return false;
    }

    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = 0.0f;
    VkResult result = vkCreateSampler(m_device, &sampler, nullptr, &m_sampler);

    VkDescriptorSetLayoutBinding binding{};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo sets{};
    sets.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    sets.bindingCount = 1;
    sets.pBindings = &binding;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorSetLayout(m_device, &sets, nullptr, &m_setLayout);
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaps};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = kMaps;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_pool);
    const VkDescriptorSetLayout both[kMaps] = {m_setLayout, m_setLayout};
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = m_pool;
    allocate.descriptorSetCount = kMaps;
    allocate.pSetLayouts = both;
    if (result == VK_SUCCESS)
        result = vkAllocateDescriptorSets(m_device, &allocate, m_sets);
    const VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int)};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &m_setLayout;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    if (result == VK_SUCCESS)
        result = vkCreatePipelineLayout(m_device, &layout, nullptr, &m_layout);
    if (result != VK_SUCCESS)
    {
        error = failed("making the shadow maps' tiles", result);
        stop();
        return false;
    }

    PipelineSetup setup;
    setup.vertexCode = SpirV::cloudMapVert; // (one triangle over all of the picture)
    setup.vertexBytes = sizeof(SpirV::cloudMapVert);
    setup.fragmentCode = SpirV::shadowTilesFrag;
    setup.fragmentBytes = sizeof(SpirV::shadowTilesFrag);
    setup.layout = m_layout;
    setup.colorFormat = kFormat;
    setup.depthTest = false;
    setup.depthWrite = false;
    if (makePipeline(m_device, setup, m_pipeline, error))
        return true;
    stop();
    return false;
}

void VulkanShadowTiles::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    destroyPipeline(m_device, m_pipeline);
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    if (m_pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_pool, nullptr);
    if (m_setLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_setLayout, nullptr);
    if (m_sampler != VK_NULL_HANDLE)
        vkDestroySampler(m_device, m_sampler, nullptr);
    m_layout = VK_NULL_HANDLE;
    m_pool = VK_NULL_HANDLE;
    m_setLayout = VK_NULL_HANDLE;
    m_sampler = VK_NULL_HANDLE;
    for (int map = 0; map < kMaps; ++map)
    {
        destroyImage(m_device, m_tiles[map]);
        m_sets[map] = VK_NULL_HANDLE;
        m_side[map] = 0;
    }
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
}

void VulkanShadowTiles::setMaps(const VkImageView views[kMaps], const int sizes[kMaps])
{
    if (!started())
        return;
    for (int map = 0; map < kMaps; ++map)
    {
        // (read four texels at a time: an even number of them, and all the map)
        const int side = sizes[map] / static_cast<int>(kSides[map]);
        const bool whole = side * static_cast<int>(kSides[map]) == sizes[map];
        m_side[map] = whole && side % 2 == 0 ? side : 0;
        if (m_side[map] == 0)
            continue;
        const VkDescriptorImageInfo image{m_sampler, views[map],
                                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = m_sets[map];
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }
}

void VulkanShadowTiles::draw(VkCommandBuffer commands, Map map)
{
    if (!started())
        return;
    const VkExtent2D size{kSides[map], kSides[map]};
    // Write after read (earlier frames' scenes); all of it written, so from
    // UNDEFINED.
    imageBarrier(commands, m_tiles[map].image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = m_tiles[map].view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    // (a map of another size: "anything from the nearest to the farthest",
    // which rayMaps.glsl answers with rays)
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.clearValue.color = {{0.0f, 1.0f, 0.0f, 0.0f}};
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, size};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    vkCmdBeginRendering(commands, &rendering);
    if (m_side[map] > 0)
    {
        const VkViewport viewport{
            0.0f, 0.0f, static_cast<float>(size.width), static_cast<float>(size.height),
            0.0f, 1.0f};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        const VkRect2D scissor{{0, 0}, size};
        vkCmdSetScissor(commands, 0, 1, &scissor);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1,
                                &m_sets[map], 0, nullptr);
        vkCmdPushConstants(commands, m_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int),
                           &m_side[map]);
        vkCmdDraw(commands, 3, 1, 0, 0);
    }
    vkCmdEndRendering(commands);
    imageBarrier(commands, m_tiles[map].image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}
