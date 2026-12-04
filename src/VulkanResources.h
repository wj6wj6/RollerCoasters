/************************************************************************
     File:        VulkanResources.h

     Comment:     Step 6 of the move to Vulkan (docs/adr/0022): the helpers
                  step 5 wrote inside VulkanTerrain, shared now that a
                  second drawer (VulkanRide, the track and the train)
                  needs the same: a buffer filled once into the card's own
                  memory through a staging buffer, pictures into images
                  with all their mip levels, a shader module, an image
                  layout barrier.

                  Each call that makes something on the card returns false
                  with `error` set when Vulkan refuses, and leaves nothing
                  half made behind it (the caller lets go of what it got).

*************************************************************************/
#pragma once

#include "BlockMesh.h"
#include "VulkanRenderer.h"

#include <string>
#include <vector>

namespace VulkanResources
{
// What every draw of a frame reads (blocks.vert's and models.vert's Frame
// block, std140: every vec4 on 16 bytes, the matrix as four of them): the
// camera and the lights.
struct FrameData
{
    float viewProjection[16];
    float ambient[4]; // w: 1 lit
    float lightDirection[3][4];
    float lightDiffuse[3][4];
};
// The camera as OpenGL's matrices give it (projection x view, world to
// OpenGL's clip space; made Vulkan's here) and the lights.
FrameData frameData(const float glViewProjection[16], const BlockMesh::Lights &lights);

// "<call> failed (VkResult <n>)"
std::string failed(const char *call, VkResult result);

// A shader module from SPIR-V (src/shaders/SpirV.h); VK_NULL_HANDLE if refused.
VkShaderModule makeModule(VkDevice device, const uint32_t *code, size_t bytes);

// An image's colour levels 0..levels-1 from one layout to another, after
// srcStage's srcAccess and before dstStage's dstAccess.
void imageBarrier(VkCommandBuffer commands, VkImage image, uint32_t levels, VkImageLayout from,
                  VkImageLayout to, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                  VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess);

// A buffer on the card (DEVICE_LOCAL, fastest for the card to read, maybe
// not reachable from the processor at all) filled from `data` through a
// staging buffer the processor can write, then a barrier making the copy
// visible to the stage that reads it (`readStage` / `readAccess`).
// Waits for the copy. On failure `buffer` and `memory` are let go of again
// (VK_NULL_HANDLE).
bool deviceBuffer(VulkanRenderer &renderer, const void *data, VkDeviceSize bytes,
                  VkBufferUsageFlags usage, VkPipelineStageFlags2 readStage,
                  VkAccessFlags2 readAccess, VkBuffer &buffer, VkDeviceMemory &memory,
                  std::string &error);
// Lets go of a buffer and its memory (either may be VK_NULL_HANDLE).
void destroyBuffer(VkDevice device, VkBuffer &buffer, VkDeviceMemory &memory);

// A picture for the card: RGBA bytes, row 0 at the top, level 0 then each
// mip level (each half the one before on both sides, at least 1).
struct Picture
{
    uint32_t width = 0, height = 0;
    std::vector<std::vector<unsigned char>> levels;
};

// A picture on the card.
struct Image
{
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
};

// Every picture into an image of its own (R8G8B8A8_UNORM: OpenGL's GL_RGBA,
// the bytes as they are), every level, through one staging buffer and one
// submission, left in SHADER_READ_ONLY_OPTIMAL for fragment shaders.
// `images` gets one for each picture, in order; on failure the caller
// still destroys them.
bool uploadImages(VulkanRenderer &renderer, const std::vector<Picture> &pictures,
                  std::vector<Image> &images, std::string &error);
void destroyImage(VkDevice device, Image &image);
} // namespace VulkanResources
