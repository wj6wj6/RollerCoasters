/************************************************************************
     File:        VulkanDrawSets.h

     Comment:     The descriptor sets VulkanTerrain, VulkanRide and
                  VulkanSeaLife draw with, laid out alike in all three:

                    set 0  the frame's camera and lights (FrameData), a
                           uniform buffer for each frame in flight and
                           each pass, kept mapped
                    set 1  one picture and its sampler
                    set 2  the sun's (VulkanSun::layout()), with a sun

                  and the pipeline layout naming them. What differs (how
                  many pictures, the push constants) is the caller's.

*************************************************************************/
#pragma once

#include "VulkanRenderer.h"
#include "VulkanResources.h"
#include "VulkanSun.h"

#include <string>

class VulkanDrawSets
{
  public:
    using FrameData = VulkanResources::FrameData; // blocks.vert's Frame block

    VulkanDrawSets() = default;
    ~VulkanDrawSets()
    {
        stop();
    }
    VulkanDrawSets(const VulkanDrawSets &) = delete;
    VulkanDrawSets &operator=(const VulkanDrawSets &) = delete;

    // The layouts of sets 0 and 1, a pool with room for `pictures` sets 1
    // (at least one), and set 0 with its buffer for every frame in flight
    // and pass. What an earlier start() made is let go of first. False
    // with `error` set when Vulkan refuses: then stop(), as after success.
    bool start(VulkanRenderer &renderer, uint32_t pictures, std::string &error);
    // One of the `pictures` sets 1, pointed at nothing yet (pointAt()).
    bool addPicture(VkDescriptorSet &set, std::string &error);
    // Points a set 1 at a picture. (No frame in flight may be using it.)
    void pointAt(VkDescriptorSet set, const VkDescriptorImageInfo &picture) const;
    // Alternate set for a mipmapped block or rail. Shadows and reflections
    // retain the original sampler, including when drawn in this same frame.
    VkDescriptorSet detailed(size_t index, VkDescriptorSet original, VkImageView view, bool repeatV,
                             float bias);
    void invalidateDetail(size_t index);
    // The pipeline layout: sets 0 and 1, the sun's where there is one
    // (VK_NULL_HANDLE: none), and the push constants (size 0: none).
    bool makeLayout(VkDescriptorSetLayout sun, const VkPushConstantRange &constants,
                    std::string &error);
    // Lets go of it all (with the card idle); fine when never started.
    void stop();

    // Are there sets to point at pictures?
    bool started() const
    {
        return m_pool != VK_NULL_HANDLE;
    }
    // VK_NULL_HANDLE until makeLayout()
    VkPipelineLayout layout() const
    {
        return m_layout;
    }
    // The camera and lights this frame in flight's pass (VulkanSun::Pass)
    // draws with, and the set 0 that reads them.
    void write(int frame, int pass, const FrameData &data);
    const VkDescriptorSet &frameSet(int frame, int pass) const
    {
        return m_frames[frame][pass].set;
    }

  private:
    struct Detail
    {
        VkDescriptorSet set{};
        VkImageView view{};
    };
    std::vector<Detail> m_detail;
    VkSampler m_samplers[2]{};
    float m_bias = 0;
    float m_maxBias = 0; // the card's maxSamplerLodBias
    struct FrameBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        VkDescriptorSet set = VK_NULL_HANDLE; // set 0: this buffer
    };

    bool makeSetLayouts(std::string &error);
    bool makeFrame(FrameBuffer &frame, std::string &error);

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_frameLayout = VK_NULL_HANDLE;   // set 0
    VkDescriptorSetLayout m_pictureLayout = VK_NULL_HANDLE; // set 1
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    FrameBuffer m_frames[VulkanRenderer::kMaxFramesInFlight][VulkanSun::kPasses];
};
