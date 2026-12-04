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
    {
        Image &image = images[p];
        const uint32_t mipLevels = static_cast<uint32_t>(pictures[p].levels.size());
        VkImageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {pictures[p].width, pictures[p].height, 1};
        info.mipLevels = mipLevels;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        result = vkCreateImage(device, &info, nullptr, &image.image);
        if (result != VK_SUCCESS)
            break;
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
        if (result != VK_SUCCESS)
            break;
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = image.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = VK_FORMAT_R8G8B8A8_UNORM;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
        result = vkCreateImageView(device, &view, nullptr, &image.view);
    }
    if (result != VK_SUCCESS && error.empty())
        error = failed("image (vkCreateImage / vkAllocateMemory / vkCreateImageView)", result);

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
