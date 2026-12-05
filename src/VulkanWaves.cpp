/************************************************************************
     File:        VulkanWaves.cpp

     Comment:     See VulkanWaves.h.

*************************************************************************/
#include "VulkanWaves.h"

#include "shaders/SpirV.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace VulkanResources;
using WaterWaves::GridFrame;

namespace
{
// The grid's pictures: the height now (r) and a step before (g). Four
// floats a cell, not OpenGL's two (GL_RG32F): rgba32f is a format every
// Vulkan card can store into from a shader, rg32f only some.
const VkFormat kGridFormat = VK_FORMAT_R32G32B32A32_SFLOAT;
const uint32_t kCells = static_cast<uint32_t>(WaterWaves::kGridCells);
const uint32_t kGroup = 16; // waveStep.comp's and waveDrop.comp's local size
const uint32_t kGroups = (kCells + kGroup - 1) / kGroup;
// waveDrop.comp has the grid's size written in (its push constants are all
// drops), so the two must change together.
static_assert(WaterWaves::kGridCells == 1024, "waveDrop.comp's kCells is 1024");

// waveStep.comp's push constants
struct StepConstants
{
    int32_t shift[2];
    float k;
    float damping;
    float sponge;
    int32_t advance;
    int32_t cells;
};

// A barrier over all memory: what srcStage wrote (srcAccess) is finished
// and visible before dstStage reads or writes it (dstAccess). The grid's
// pictures stay in GENERAL, so no layout changes: only the order and the
// memory.
void memoryBarrier(VkCommandBuffer commands, VkPipelineStageFlags2 srcStage,
                   VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage,
                   VkAccessFlags2 dstAccess)
{
    VkMemoryBarrier2 b{};
    b.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    b.srcStageMask = srcStage;
    b.srcAccessMask = srcAccess;
    b.dstStageMask = dstStage;
    b.dstAccessMask = dstAccess;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(commands, &dependency);
}

// Levels base .. base + count - 1 of a colour image from one layout to
// another (the mip chain is made one level at a time).
void levelBarrier(VkCommandBuffer commands, VkImage image, uint32_t base, uint32_t count,
                  VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 srcStage,
                  VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage,
                  VkAccessFlags2 dstAccess)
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
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, base, count, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(commands, &dependency);
}

// The sea's shaders read the pictures in its vertex and fragment shaders.
const VkPipelineStageFlags2 kSeaStages =
    VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
// What the grid's passes do: clear it (a transfer), or the compute shaders.
const VkPipelineStageFlags2 kGridStages =
    VK_PIPELINE_STAGE_2_CLEAR_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
const VkAccessFlags2 kGridWrites =
    VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
const VkAccessFlags2 kGridUses = kGridWrites | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
} // namespace

VulkanWaves::~VulkanWaves()
{
    stop();
}

bool VulkanWaves::start(VulkanRenderer &renderer, std::string &error)
{
    stop();
    m_renderer = &renderer;
    m_device = renderer.device();
    // The height maps: blended between texels and between mip levels,
    // repeating in all three directions (OpenGL's GL_REPEAT and
    // GL_LINEAR_MIPMAP_LINEAR).
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
        VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    VkResult result = vkCreateSampler(m_device, &sampler, nullptr, &m_heightSampler);
    // The grid: blended between cells (OpenGL's GL_LINEAR), clamped at its
    // edge; a card that cannot blend 32-bit floats reads the nearest cell.
    const bool blends = (renderer.formatFeatures(kGridFormat) &
                         VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    sampler.magFilter = sampler.minFilter = blends ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = 0.0f;
    if (result == VK_SUCCESS)
        result = vkCreateSampler(m_device, &sampler, nullptr, &m_gridSampler);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateSampler (the waves)", result);
        stop();
        return false;
    }
    return true;
}

void VulkanWaves::setModel(WaveModel model)
{
    if (model == m_model)
        return;
    m_model = model;
    m_schedule.restart();
    m_schedule.dropAll();
    m_schedule.restartTime();
}

void VulkanWaves::addDrop(const WaterWaves::Drop &drop)
{
    if (m_model == WaveModel::Equation)
        m_schedule.addDrop(drop);
}

bool VulkanWaves::ready()
{
    if (m_device == VK_NULL_HANDLE)
        return false;
    std::string error;
    if (m_model == WaveModel::HeightMap && !m_triedHeights)
    {
        m_triedHeights = true;
        if (!makeHeights(error))
        {
            destroyImage(m_device, m_heights);
            m_heightError = "No height maps: " + error;
        }
        return true;
    }
    if (m_model == WaveModel::Equation && !m_triedGrid)
    {
        m_triedGrid = true;
        if (!makeGrid(error))
        {
            dropGrid();
            m_gridError = "No wave equation: " + error;
        }
        m_schedule.restart();
        return true;
    }
    return false;
}

//************************************************************************
//
// * The height maps: a 3D image and its mip levels
//========================================================================
bool VulkanWaves::makeHeights(std::string &error)
{
    const WaterWaves::HeightFrames frames = WaterWaves::surfaceFrames(m_heightSource);
    const VkFormat format = VK_FORMAT_R8_UNORM; // OpenGL's GL_R8: a byte a texel
    const VkFormatFeatureFlags needed =
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    if ((m_renderer->formatFeatures(format) & needed) != needed)
    {
        error = "the card cannot blend and blit R8_UNORM";
        return false;
    }
    const uint32_t size = static_cast<uint32_t>(frames.size);
    const uint32_t count = static_cast<uint32_t>(frames.count);
    // as many levels as OpenGL makes: down to 1 x 1 x 1 along the longest side
    uint32_t levels = 1;
    while (((std::max)(size, count) >> levels) > 0)
        ++levels;
    if (!makeImage(*m_renderer, format, size, size, levels,
                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                       VK_IMAGE_USAGE_SAMPLED_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, m_heights, error, VK_IMAGE_TYPE_3D, count))
        return false;

    const VkDeviceSize bytes = frames.texels.size();
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!m_renderer->makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                staging, stagingMemory, error))
        return false;
    void *mapped = nullptr;
    bool ok = vkMapMemory(m_device, stagingMemory, 0, bytes, 0, &mapped) == VK_SUCCESS;
    if (ok)
    {
        std::memcpy(mapped, frames.texels.data(), static_cast<size_t>(bytes));
        vkUnmapMemory(m_device, stagingMemory);
        const VkImage image = m_heights.image;
        ok = m_renderer->runNow(
            [&](VkCommandBuffer commands) {
                levelBarrier(commands, image, 0, levels, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                             VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                // level 0: the pictures, one after the other along z
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {size, size, count};
                vkCmdCopyBufferToImage(commands, staging, image,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                // each level after it: the one before, halved on every side
                // (at least 1) and blended (glGenerateMipmap)
                int32_t w = static_cast<int32_t>(size), d = static_cast<int32_t>(count);
                for (uint32_t level = 1; level < levels; ++level)
                {
                    levelBarrier(
                        commands, image, level - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_BLIT_BIT,
                        VK_ACCESS_2_TRANSFER_READ_BIT);
                    const int32_t halfW = (std::max)(w / 2, 1), halfD = (std::max)(d / 2, 1);
                    VkImageBlit blit{};
                    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
                    blit.srcOffsets[1] = {w, w, d};
                    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
                    blit.dstOffsets[1] = {halfW, halfW, halfD};
                    vkCmdBlitImage(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                                   VK_FILTER_LINEAR);
                    w = halfW;
                    d = halfD;
                }
                levelBarrier(commands, image, levels - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                             VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
                // all of them read by the sea's shaders from now on
                levelBarrier(commands, image, 0, levels, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                             VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             kSeaStages, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            },
            error);
    }
    else
        error = "vkMapMemory failed for the height maps";
    destroyBuffer(m_device, staging, stagingMemory);
    if (!ok)
        return false;
    m_heightMean = frames.mean;
    m_heightSize = frames.size;
    return true;
}

//************************************************************************
//
// * The wave equation: its two pictures, sets and compute pipelines
//========================================================================
bool VulkanWaves::makeGrid(std::string &error)
{
    if (!m_renderer->queueComputes())
    {
        error = "the card's queue runs no compute shaders";
        return false;
    }
    const VkFormatFeatureFlags needed =
        VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((m_renderer->formatFeatures(kGridFormat) & needed) != needed)
    {
        error = "the card cannot store R32G32B32A32_SFLOAT from a shader";
        return false;
    }
    for (VulkanResources::Image &grid : m_grid)
        if (!makeImage(*m_renderer, kGridFormat, kCells, kCells, 1,
                       VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                           VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                       VK_IMAGE_ASPECT_COLOR_BIT, grid, error))
            return false;
    // both in GENERAL for good, still water to start with
    const bool cleared = m_renderer->runNow(
        [&](VkCommandBuffer commands) {
            const VkClearColorValue zero{};
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            for (VulkanResources::Image &grid : m_grid)
            {
                imageBarrier(commands, grid.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                             VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                vkCmdClearColorImage(commands, grid.image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &all);
            }
            memoryBarrier(commands, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          kSeaStages | kGridStages,
                          VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | kGridUses);
        },
        error);
    if (!cleared)
        return false;

    // Set 0: binding 0 the picture read, 1 the one written. Two sets, one
    // for each way round.
    VkDescriptorSetLayoutBinding bindings[2]{};
    for (uint32_t b = 0; b < 2; ++b)
    {
        bindings[b].binding = b;
        bindings[b].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        bindings[b].descriptorCount = 1;
        bindings[b].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = 2;
    layout.pBindings = bindings;
    VkResult result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_setLayout);
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 4};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = 2;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_pool);
    const VkDescriptorSetLayout layouts[2] = {m_setLayout, m_setLayout};
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = m_pool;
    allocate.descriptorSetCount = 2;
    allocate.pSetLayouts = layouts;
    if (result == VK_SUCCESS)
        result = vkAllocateDescriptorSets(m_device, &allocate, m_sets);
    if (result != VK_SUCCESS)
    {
        error = failed("the wave grid's descriptor sets", result);
        return false;
    }
    for (int s = 0; s < 2; ++s)
    {
        VkDescriptorImageInfo images[2] = {
            {VK_NULL_HANDLE, m_grid[s].view, VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE, m_grid[1 - s].view, VK_IMAGE_LAYOUT_GENERAL}};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = m_sets[s];
        write.dstBinding = 0;
        write.descriptorCount = 2;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        write.pImageInfo = images;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }

    // The two compute pipelines: the set, and their numbers as push constants.
    struct Kernel
    {
        const uint32_t *code;
        size_t bytes;
        uint32_t constants;
        VkPipelineLayout *layout;
        VkPipeline *pipeline;
    } kernels[2] = {{SpirV::waveStepComp, sizeof(SpirV::waveStepComp), sizeof(StepConstants),
                     &m_stepLayout, &m_step},
                    {SpirV::waveDropComp, sizeof(SpirV::waveDropComp), 8 * 4 * sizeof(float),
                     &m_dropLayout, &m_drop}};
    for (Kernel &kernel : kernels)
    {
        const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, kernel.constants};
        VkPipelineLayoutCreateInfo pipelineLayout{};
        pipelineLayout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        pipelineLayout.setLayoutCount = 1;
        pipelineLayout.pSetLayouts = &m_setLayout;
        pipelineLayout.pushConstantRangeCount = 1;
        pipelineLayout.pPushConstantRanges = &range;
        result = vkCreatePipelineLayout(m_device, &pipelineLayout, nullptr, kernel.layout);
        VkShaderModule module = makeModule(m_device, kernel.code, kernel.bytes);
        if (result == VK_SUCCESS && module == VK_NULL_HANDLE)
            result = VK_ERROR_INITIALIZATION_FAILED;
        if (result == VK_SUCCESS)
        {
            VkComputePipelineCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
            info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            info.stage.module = module;
            info.stage.pName = "main";
            info.layout = *kernel.layout;
            result = vkCreateComputePipelines(m_device, VK_NULL_HANDLE, 1, &info, nullptr,
                                              kernel.pipeline);
        }
        if (module != VK_NULL_HANDLE)
            vkDestroyShaderModule(m_device, module, nullptr);
        if (result != VK_SUCCESS)
        {
            error = failed("the wave grid's compute pipelines", result);
            return false;
        }
    }
    m_current = 0;
    return true;
}

void VulkanWaves::dropGrid()
{
    for (VkPipeline *pipeline : {&m_step, &m_drop})
        destroyPipeline(m_device, *pipeline);
    for (VkPipelineLayout *layout : {&m_stepLayout, &m_dropLayout})
        if (*layout != VK_NULL_HANDLE)
        {
            vkDestroyPipelineLayout(m_device, *layout, nullptr);
            *layout = VK_NULL_HANDLE;
        }
    if (m_pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_pool, nullptr); // and its sets
    m_pool = VK_NULL_HANDLE;
    m_sets[0] = m_sets[1] = VK_NULL_HANDLE;
    if (m_setLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_setLayout, nullptr);
    m_setLayout = VK_NULL_HANDLE;
    for (VulkanResources::Image &grid : m_grid)
        destroyImage(m_device, grid);
    m_current = 0;
}

//************************************************************************
//
// * Each frame: the grid's passes due
//========================================================================
void VulkanWaves::record(VkCommandBuffer commands, float time, float x, float z)
{
    m_dispatches = 0;
    if (m_model != WaveModel::Equation || m_step == VK_NULL_HANDLE)
        return;
    const GridFrame frame = m_schedule.frame(time, x, z);
    if (frame.idle())
        return;

    // Last frame's sea read the pictures and last frame's passes wrote
    // them: both finished, and those writes seen, before this frame's
    // passes write them again. (A barrier orders everything submitted to
    // the queue before it, last frame's commands too.)
    memoryBarrier(commands, kSeaStages | kGridStages, kGridWrites, kGridStages, kGridUses);
    if (frame.clear)
    {
        const VkClearColorValue zero{};
        const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        for (VulkanResources::Image &grid : m_grid)
            vkCmdClearColorImage(commands, grid.image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &all);
    }
    // One pass: from the current picture into the other, which is then
    // current. Each pass waits for the one before it to have written.
    auto pass = [&](VkPipeline pipeline, VkPipelineLayout layout, const void *constants,
                    uint32_t bytes) {
        memoryBarrier(commands, kGridStages, kGridWrites, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                      VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1,
                                &m_sets[m_current], 0, nullptr);
        vkCmdPushConstants(commands, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, bytes, constants);
        vkCmdDispatch(commands, kGroups, kGroups, 1);
        m_current = 1 - m_current;
        ++m_dispatches;
    };

    // the drops, eight at a time (the ones not used far away, of no strength)
    const size_t drops = frame.drops.size() / 4;
    for (size_t first = 0; first < drops; first += 8)
    {
        float batch[8 * 4];
        for (int i = 0; i < 8; ++i)
        {
            const size_t d = first + static_cast<size_t>(i);
            const float none[4] = {-1.0e4f, -1.0e4f, 1.0f, 0.0f};
            std::memcpy(batch + i * 4, d < drops ? &frame.drops[d * 4] : none, sizeof(none));
        }
        pass(m_drop, m_dropLayout, batch, sizeof(batch));
    }
    // the steps (the first moves the grid as well)
    for (int i = 0; i < frame.passes; ++i)
    {
        StepConstants step{};
        step.shift[0] = i == 0 ? frame.shiftX : 0;
        step.shift[1] = i == 0 ? frame.shiftZ : 0;
        step.k = WaterWaves::courantSquared();
        step.damping = WaterWaves::kDamping;
        step.sponge = static_cast<float>(WaterWaves::kSpongeCells);
        step.advance = i < frame.steps ? 1 : 0;
        step.cells = static_cast<int32_t>(kCells);
        pass(m_step, m_stepLayout, &step, sizeof(step));
    }
    m_steps += frame.steps;
    // the sea reads the result in its vertex and fragment shaders
    memoryBarrier(commands, kGridStages, kGridWrites, kSeaStages,
                  VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

WaterWaves::SurfaceUniforms VulkanWaves::uniforms() const
{
    int model = static_cast<int>(m_model);
    if ((m_model == WaveModel::HeightMap && m_heights.view == VK_NULL_HANDLE) ||
        (m_model == WaveModel::Equation && m_step == VK_NULL_HANDLE))
        model = 0;
    return WaterWaves::surfaceUniforms(model, m_heightMean, m_heightSize, m_schedule.originX(),
                                       m_schedule.originZ());
}

bool VulkanWaves::readGrid(std::vector<float> &heights, std::string &error)
{
    if (m_grid[m_current].image == VK_NULL_HANDLE)
    {
        error = "no wave grid";
        return false;
    }
    const VkDeviceSize bytes = VkDeviceSize(kCells) * kCells * 4 * sizeof(float);
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    if (!m_renderer->makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                buffer, memory, error))
        return false;
    const VkImage image = m_grid[m_current].image;
    bool ok = m_renderer->runNow(
        [&](VkCommandBuffer commands) {
            memoryBarrier(commands, kGridStages, kGridWrites, VK_PIPELINE_STAGE_2_COPY_BIT,
                          VK_ACCESS_2_TRANSFER_READ_BIT);
            VkBufferImageCopy region{};
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageExtent = {kCells, kCells, 1};
            vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_GENERAL, buffer, 1, &region);
            memoryBarrier(commands, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
        },
        error);
    void *mapped = nullptr;
    if (ok && vkMapMemory(m_device, memory, 0, bytes, 0, &mapped) == VK_SUCCESS)
    {
        const float *cells = static_cast<const float *>(mapped);
        heights.resize(static_cast<size_t>(kCells) * kCells);
        for (size_t i = 0; i < heights.size(); ++i)
            heights[i] = cells[i * 4];
        vkUnmapMemory(m_device, memory);
    }
    else if (ok)
    {
        error = "vkMapMemory failed for the wave grid";
        ok = false;
    }
    destroyBuffer(m_device, buffer, memory);
    return ok;
}

void VulkanWaves::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    dropGrid();
    destroyImage(m_device, m_heights);
    for (VkSampler *sampler : {&m_heightSampler, &m_gridSampler})
        if (*sampler != VK_NULL_HANDLE)
        {
            vkDestroySampler(m_device, *sampler, nullptr);
            *sampler = VK_NULL_HANDLE;
        }
    m_triedHeights = m_triedGrid = false;
    m_heightError.clear();
    m_gridError.clear();
    m_heightSource.clear();
    m_dispatches = m_steps = 0;
    m_schedule = WaterWaves::GridSchedule();
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
}
