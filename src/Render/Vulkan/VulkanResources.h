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
    // the lamp (BlockMesh::Spot, phase 3e: the headlight with Lighting:
    // Classic): where (w: 1 on), the way it points (w: cos of its cutoff),
    // its colour (w: its exponent), its attenuation; last, so the shaders
    // that read only the far lights (the sun's) keep their layout
    float spotPosition[4];
    float spotDirection[4];
    float spotDiffuse[4];
    float spotAttenuation[4];
};
// The camera as OpenGL's matrices give it (projection x view, world to
// OpenGL's clip space; made Vulkan's here) and the lights.
FrameData frameData(const float glViewProjection[16], const BlockMesh::Lights &lights);

// "<call> failed (VkResult <n>)"
std::string failed(const char *call, VkResult result);

// A shader module from SPIR-V (src/Render/shaders/SpirV.h); VK_NULL_HANDLE if refused.
VkShaderModule makeModule(VkDevice device, const uint32_t *code, size_t bytes);

// An image's levels 0..levels-1 (its colour, or its depth) from one layout
// to another, after srcStage's srcAccess and before dstStage's dstAccess.
void imageBarrier(VkCommandBuffer commands, VkImage image, uint32_t levels, VkImageLayout from,
                  VkImageLayout to, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                  VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess,
                  VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT);

// What differs between the pipelines here (VulkanTerrain's and
// VulkanRide's: lit by the fixed lights or by the sun, or drawing a shadow
// map; VulkanSea's: the sky, the sea, the last pass); the rest they all
// share: triangle lists, no culling, no blending, the viewport and
// scissor set while recording.
struct PipelineSetup
{
    const uint32_t *vertexCode = nullptr; // SPIR-V (SpirV.h) and its size in bytes
    size_t vertexBytes = 0;
    const uint32_t *fragmentCode = nullptr; // none: depth only (a shadow map)
    size_t fragmentBytes = 0;
    VkVertexInputBindingDescription binding{}; // the vertices, and what each holds
    // Step 8c: a second buffer read once for each instance (binding 1,
    // VK_VERTEX_INPUT_RATE_INSTANCE: VulkanSeaLife's boxes); stride 0: none
    VkVertexInputBindingDescription instances{};
    std::vector<VkVertexInputAttributeDescription> attributes;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkFormat colorFormat = VK_FORMAT_UNDEFINED; // UNDEFINED: no colour (a shadow map)
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    // glPolygonOffset() on, how much set while recording (vkCmdSetDepthBias):
    // the shadow maps' (VulkanSun::kBiasSlope), which push it back, and the
    // camera's depth by the same pipelines, which does not (VulkanRayLight)
    bool depthBias = false;
    // off: a full screen pass (the sky, the last pass), drawn over
    // whatever is there and leaving the depth as it is
    bool depthTest = true;
    // Step 8d: points (each vertex a square gl_PointSize pixels wide), not
    // triangles; the depth tested but left as it is (glDepthMask(GL_FALSE)).
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    bool depthWrite = true;
    // How the colour drawn meets the picture's (OpenGL's glBlendFunc, the
    // same for the alpha): written over it (no blending); added to it
    // (GL_ONE, GL_ONE: the specks, step 8d); multiplied into it (GL_ZERO,
    // GL_SRC_COLOR: the ambient occlusion, step 9b); laid over it by its
    // alpha (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA: the wet ground, 9b);
    // laid over it so, the picture's alpha kept (glBlendFuncSeparate(
    // GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE): the glass
    // and the water on land, step 9c).
    enum class Blend
    {
        Off,
        Add,
        Multiply,
        Over,
        OverKeepAlpha
    };
    Blend blend = Blend::Off;
    // Step 9c: off, only the depth written where a colour picture is bound
    // (glColorMask(GL_FALSE, ...): the see-through blocks' first pass).
    bool colorWrite = true;
    // Step 9c: the fragment shader's constant_id 0 (a bool), when set: one
    // shader built two ways (sun.frag's kSeeThrough).
    bool fragmentFlag = false;
    // Step 8e: glDepthFunc(GL_LEQUAL), the water on land's (the faces of
    // its blocks drawn where the depth is equal too)
    VkCompareOp depthCompare = VK_COMPARE_OP_LESS;
    // Step 10d: a second picture drawn into at once (UNDEFINED: none): the
    // sea's scene's, where the light shader leaves what the special
    // materials' traced reflections need (VulkanSea::kMaterialFormat). The
    // fragment shader writes it (its location 1), blended and masked as
    // the first: without the independentBlend feature the two must be
    // alike (OpenGL's glBlendFunc is for every draw buffer too).
    VkFormat secondFormat = VK_FORMAT_UNDEFINED;
    // Step 10h: what it does with the stencil, as OpenGL's 3DUtils set it
    // up for Lighting off's planar shadows (only where depthFormat has a
    // stencil: the window's; none elsewhere): left alone; set to 1 where
    // the floor is drawn (setupFloor(): glStencilFunc(GL_ALWAYS, 1),
    // GL_REPLACE however the depth test goes); set to 0 where anything else
    // is (setupObjects()); or drawn only where it is 1, and set to 0 there
    // (setupShadows(): GL_EQUAL, so each pixel is darkened once).
    enum class Stencil
    {
        Off,
        Floor,
        Object,
        Shadow,
        // ADR 0032: under the floor (the classic sea and its floor): the
        // mark cleared where it shows, kept where the floor hides it
        Under
    };
    Stencil stencil = Stencil::Off;
    // Step 10l (ADR 0029): the triangles facing away from the eye left
    // out (glEnable(GL_CULL_FACE)), the solid blocks'. Which way round is
    // the front is set while recording (vkCmdSetFrontFace, as glFrontFace):
    // a mirrored camera turns it over.
    bool cullBacks = false;
    // Which side is left out set while recording too (vkCmdSetCullMode,
    // vkCmdSetFrontFace): the water on land, whose two sides are drawn one
    // after the other for a camera in it.
    bool cullAsSet = false;
};
// The pipeline; VK_NULL_HANDLE and false, with `error`, when refused.
bool makePipeline(VkDevice device, const PipelineSetup &setup, VkPipeline &pipeline,
                  std::string &error);
// Lets go of a pipeline (if any) and sets it to VK_NULL_HANDLE.
void destroyPipeline(VkDevice device, VkPipeline &pipeline);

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

// An image on the card (DEVICE_LOCAL) with `levels` mip levels, and a view
// of all of them (its colour, or its depth: `aspect`), still UNDEFINED.
// On failure nothing is left made. (VK_IMAGE_TYPE_3D: `depth` deep, the
// height maps' sequence, or one for a sampler3D with nothing to read.)
bool makeImage(VulkanRenderer &renderer, VkFormat format, uint32_t width, uint32_t height,
               uint32_t levels, VkImageUsageFlags usage, VkImageAspectFlags aspect, Image &image,
               std::string &error, VkImageType type = VK_IMAGE_TYPE_2D, uint32_t depth = 1);

// Every picture into an image of its own (R8G8B8A8_UNORM: OpenGL's GL_RGBA,
// the bytes as they are), every level, through one staging buffer and one
// submission, left in SHADER_READ_ONLY_OPTIMAL for fragment shaders.
// `images` gets one for each picture, in order; on failure the caller
// still destroys them.
bool uploadImages(VulkanRenderer &renderer, const std::vector<Picture> &pictures,
                  std::vector<Image> &images, std::string &error);
void destroyImage(VkDevice device, Image &image);
} // namespace VulkanResources
