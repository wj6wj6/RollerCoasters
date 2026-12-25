/************************************************************************
     File:        VulkanAverage.cpp

     Comment:     See VulkanAverage.h.

*************************************************************************/

#include "VulkanAverage.h"

#include "shaders/SpirV.h"

using VulkanResources::destroyImage;
using VulkanResources::failed;
using VulkanResources::Image;
using VulkanResources::imageBarrier;
using VulkanResources::PipelineSetup;

namespace
{
// (drawn into, read and copied from: every card can)
const VkFormat kFormat = VK_FORMAT_R32G32B32A32_SFLOAT;
} // namespace

void VulkanAverage::dropPictures()
{
    for (Image &image : m_sum)
        destroyImage(m_device, image);
    m_size = {};
    forget();
}

void VulkanAverage::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    dropPictures();
    VulkanResources::destroyPipeline(m_device, m_pipeline);
    vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    vkDestroyDescriptorPool(m_device, m_pool, nullptr);
    vkDestroyDescriptorSetLayout(m_device, m_setLayout, nullptr);
    vkDestroySampler(m_device, m_sampler, nullptr);
    m_layout = VK_NULL_HANDLE;
    m_pool = VK_NULL_HANDLE; // (its sets with it)
    for (VkDescriptorSet &set : m_sets)
        set = VK_NULL_HANDLE;
    m_setLayout = VK_NULL_HANDLE;
    m_sampler = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
}

bool VulkanAverage::ready(VkExtent2D size, std::string &error)
{
    VkResult result = VK_SUCCESS;
    if (m_sampler == VK_NULL_HANDLE)
    {
        VkSamplerCreateInfo sampler{};
        sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
            VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        result = vkCreateSampler(m_device, &sampler, nullptr, &m_sampler);
    }
    if (result == VK_SUCCESS && m_setLayout == VK_NULL_HANDLE)
    {
        VkDescriptorSetLayoutBinding bindings[2]{};
        for (uint32_t b = 0; b < 2; ++b)
        {
            bindings[b].binding = b;
            bindings[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bindings[b].descriptorCount = 1;
            bindings[b].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout.bindingCount = 2;
        layout.pBindings = bindings;
        result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_setLayout);
    }
    if (result == VK_SUCCESS && m_layout == VK_NULL_HANDLE)
    {
        VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(float)};
        VkPipelineLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &m_setLayout;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &push;
        result = vkCreatePipelineLayout(m_device, &layout, nullptr, &m_layout);
    }
    if (result == VK_SUCCESS && m_pool == VK_NULL_HANDLE)
    {
        const uint32_t sets = VulkanRenderer::kMaxFramesInFlight;
        const VkDescriptorPoolSize images{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * sets};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets = sets;
        pool.poolSizeCount = 1;
        pool.pPoolSizes = &images;
        result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_pool);
    }
    for (VkDescriptorSet &set : m_sets)
    {
        if (result != VK_SUCCESS || set != VK_NULL_HANDLE)
            continue;
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &m_setLayout;
        result = vkAllocateDescriptorSets(m_device, &allocate, &set);
    }
    if (result != VK_SUCCESS)
    {
        error = failed("making the average's pass", result);
        return false;
    }
    if (m_pipeline == VK_NULL_HANDLE)
    {
        PipelineSetup setup;
        setup.vertexCode = SpirV::cloudMapVert; // (one triangle over all of the picture)
        setup.vertexBytes = sizeof(SpirV::cloudMapVert);
        setup.fragmentCode = SpirV::averageFrag;
        setup.fragmentBytes = sizeof(SpirV::averageFrag);
        setup.layout = m_layout;
        setup.colorFormat = kFormat;
        setup.depthTest = false;
        setup.depthWrite = false;
        if (!VulkanResources::makePipeline(m_device, setup, m_pipeline, error))
            return false;
    }
    if (m_sum[1].view != VK_NULL_HANDLE && size.width == m_size.width &&
        size.height == m_size.height)
        return true;
    m_renderer->waitIdle(); // (frames in flight may still read the old ones)
    dropPictures();
    for (Image &image : m_sum)
        if (!VulkanResources::makeImage(*m_renderer, kFormat, size.width, size.height, 1,
                                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                            VK_IMAGE_USAGE_SAMPLED_BIT |
                                            VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                        VK_IMAGE_ASPECT_COLOR_BIT, image, error))
        {
            dropPictures();
            return false;
        }
    m_size = size;
    // The one before the first, named by its set though not read: readable.
    return m_renderer->runNow(
        [&](VkCommandBuffer commands) {
            for (const Image &image : m_sum)
                imageBarrier(commands, image.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        },
        error);
}

bool VulkanAverage::add(VkCommandBuffer commands, int frame, const Image &scene, VkExtent2D size,
                        int sample, std::string &error)
{
    if (!ready(size, error))
        return false;
    // (by the last one's number, not by how many there are: after a frame
    // that was not drawn, which leaves a gap, those differ from then on)
    m_count = sample > 1 && sample == m_last + 1 && m_count > 0 ? m_count + 1 : 1;
    m_last = sample;
    const Image &before = m_sum[m_turn];
    m_turn = 1 - m_turn;
    const Image &now = m_sum[m_turn];

    // this frame's set (its fence waited for)
    const VkDescriptorImageInfo images[2] = {
        {m_sampler, scene.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {m_sampler, before.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet writes[2]{};
    for (uint32_t b = 0; b < 2; ++b)
    {
        writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[b].dstSet = m_sets[frame];
        writes[b].dstBinding = b;
        writes[b].descriptorCount = 1;
        writes[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[b].pImageInfo = &images[b];
    }
    vkUpdateDescriptorSets(m_device, 2, writes, 0, nullptr);

    imageBarrier(commands, now.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = now.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, size};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(size.width), static_cast<float>(size.height), 0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, size};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1,
                            &m_sets[frame], 0, nullptr);
    const float number = static_cast<float>(m_count);
    vkCmdPushConstants(commands, m_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(number),
                       &number);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);

    // ... and it takes the scene's place. (A blit, for the scene's format is
    // another one.)
    imageBarrier(commands, now.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_BLIT_BIT,
                 VK_ACCESS_2_TRANSFER_READ_BIT);
    imageBarrier(commands, scene.image, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkImageBlit whole{};
    whole.srcSubresource = whole.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    whole.srcOffsets[1] = whole.dstOffsets[1] = {static_cast<int32_t>(size.width),
                                                 static_cast<int32_t>(size.height), 1};
    vkCmdBlitImage(commands, now.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, scene.image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &whole, VK_FILTER_NEAREST);
    imageBarrier(commands, now.image, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT, 0,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    imageBarrier(commands, scene.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    return true;
}
