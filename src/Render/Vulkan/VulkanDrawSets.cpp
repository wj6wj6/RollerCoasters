/************************************************************************
     File:        VulkanDrawSets.cpp

     Comment:     The descriptor sets the blocks, the ride and the sea's
                  creatures are drawn with (see VulkanDrawSets.h).

*************************************************************************/
#include "VulkanDrawSets.h"

#include <algorithm>
#include <cstring>

using VulkanResources::destroyBuffer;
using VulkanResources::failed;

bool VulkanDrawSets::start(VulkanRenderer &renderer, uint32_t pictures, std::string &error)
{
    stop();
    m_renderer = &renderer;
    m_device = renderer.device();
    if (!makeSetLayouts(error))
        return false;

    if (renderer.dlssCapable())
    {
        VkPhysicalDeviceProperties card{};
        vkGetPhysicalDeviceProperties(renderer.physicalDevice(), &card);
        m_maxBias = card.limits.maxSamplerLodBias;
        m_detail.resize(pictures);
        pictures *= 2;
    }
    const uint32_t frames = VulkanRenderer::kMaxFramesInFlight * VulkanSun::kPasses;
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frames},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, pictures}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames + pictures;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    const VkResult result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_pool);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorPool", result);
        return false;
    }

    // One uniform buffer for each frame in flight: write() fills frame
    // N+1's while the card may still read frame N's (step 3). And for each
    // pass, the sea's having cameras of their own (step 8a).
    for (auto &passes : m_frames)
        for (FrameBuffer &frame : passes)
            if (!makeFrame(frame, error))
                return false;
    return true;
}

//************************************************************************
//
// * The layouts: the frame's data (set 0), read by the vertex shaders,
//   and a picture (set 1), by the fragment shaders
//========================================================================
bool VulkanDrawSets::makeSetLayouts(std::string &error)
{
    VkDescriptorSetLayoutBinding frame{};
    frame.binding = 0;
    frame.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    frame.descriptorCount = 1;
    frame.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    VkDescriptorSetLayoutBinding picture{};
    picture.binding = 0;
    picture.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    picture.descriptorCount = 1;
    picture.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = 1;
    layout.pBindings = &frame;
    VkResult result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_frameLayout);
    layout.pBindings = &picture;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_pictureLayout);
    if (result != VK_SUCCESS)
        error = failed("vkCreateDescriptorSetLayout", result);
    return result == VK_SUCCESS;
}

bool VulkanDrawSets::makeFrame(FrameBuffer &frame, std::string &error)
{
    if (!m_renderer->makeBuffer(sizeof(FrameData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                frame.buffer, frame.memory, error))
        return false;
    VkResult result = vkMapMemory(m_device, frame.memory, 0, VK_WHOLE_SIZE, 0, &frame.mapped);
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = m_pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &m_frameLayout;
    if (result == VK_SUCCESS)
        result = vkAllocateDescriptorSets(m_device, &allocate, &frame.set);
    if (result != VK_SUCCESS)
    {
        error = failed("vkMapMemory / vkAllocateDescriptorSets", result);
        return false;
    }
    VkDescriptorBufferInfo data{frame.buffer, 0, sizeof(FrameData)};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = frame.set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    write.pBufferInfo = &data;
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    return true;
}

bool VulkanDrawSets::addPicture(VkDescriptorSet &set, std::string &error)
{
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = m_pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &m_pictureLayout;
    const VkResult result = vkAllocateDescriptorSets(m_device, &allocate, &set);
    if (result != VK_SUCCESS)
        error = failed("vkAllocateDescriptorSets", result);
    return result == VK_SUCCESS;
}

void VulkanDrawSets::pointAt(VkDescriptorSet set, const VkDescriptorImageInfo &picture) const
{
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &picture;
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
}

void VulkanDrawSets::invalidateDetail(size_t index)
{
    if (index < m_detail.size())
        m_detail[index].view = VK_NULL_HANDLE;
}

VkDescriptorSet VulkanDrawSets::detailed(size_t index, VkDescriptorSet original, VkImageView view,
                                         bool repeatV, float bias)
{
    // Ultra Performance asks for -2.6; Vulkan only promises 2 either way
    bias = std::clamp(bias, -m_maxBias, m_maxBias);
    if (bias == 0 || index >= m_detail.size())
        return original;
    if (bias != m_bias)
    {
        // Only on a mode/size change, never while a previous frame uses
        // the old samplers. These sets are only bound for the scene.
        if (m_bias != 0)
            m_renderer->waitIdle();
        for (auto &item : m_detail)
            item.view = VK_NULL_HANDLE;
        for (auto &sampler : m_samplers)
        {
            vkDestroySampler(m_device, sampler, nullptr);
            sampler = VK_NULL_HANDLE;
        }
        m_bias = bias;
    }
    auto &sampler = m_samplers[repeatV ? 1 : 0];
    if (!sampler)
    {
        VkSamplerCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.maxLod = VK_LOD_CLAMP_NONE;
        info.mipLodBias = bias;
        info.addressModeV =
            repeatV ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(m_device, &info, nullptr, &sampler) != VK_SUCCESS)
            return original;
    }
    auto &item = m_detail[index];
    if (item.view != view)
    {
        std::string error;
        if (!item.set && !addPicture(item.set, error))
            return original;
        pointAt(item.set, {sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        item.view = view;
    }
    return item.set;
}

bool VulkanDrawSets::makeLayout(VkDescriptorSetLayout sun, const VkPushConstantRange &constants,
                                std::string &error)
{
    const VkDescriptorSetLayout sets[] = {m_frameLayout, m_pictureLayout, sun};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = sun != VK_NULL_HANDLE ? 3 : 2;
    layout.pSetLayouts = sets;
    layout.pushConstantRangeCount = constants.size > 0 ? 1 : 0;
    layout.pPushConstantRanges = &constants;
    const VkResult result = vkCreatePipelineLayout(m_device, &layout, nullptr, &m_layout);
    if (result != VK_SUCCESS)
        error = failed("vkCreatePipelineLayout", result);
    return result == VK_SUCCESS;
}

void VulkanDrawSets::write(int frame, int pass, const FrameData &data)
{
    std::memcpy(m_frames[frame][pass].mapped, &data, sizeof(data));
}

void VulkanDrawSets::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    for (auto &passes : m_frames)
        for (FrameBuffer &frame : passes)
        {
            destroyBuffer(m_device, frame.buffer, frame.memory);
            frame = FrameBuffer();
        }
    if (m_pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_pool, nullptr); // and its sets
    m_detail.clear();
    for (auto &sampler : m_samplers)
    {
        vkDestroySampler(m_device, sampler, nullptr);
        sampler = VK_NULL_HANDLE;
    }
    m_bias = 0;
    if (m_pictureLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_pictureLayout, nullptr);
    if (m_frameLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_frameLayout, nullptr);
    m_layout = VK_NULL_HANDLE;
    m_pool = VK_NULL_HANDLE;
    m_pictureLayout = VK_NULL_HANDLE;
    m_frameLayout = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
}
