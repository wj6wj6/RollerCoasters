/************************************************************************
     File:        VulkanAverage.h

     Comment:     ADR 0037, stage 4: the average of many pictures of the
                  same thing (Video Settings > Path Tracing; StillPicture
                  says which one each is). VulkanSea gives it the finished
                  HDR scene of a frame, before the bloom and the tone map;
                  it is added to those before and the average put in its
                  place, so the bloom and all after it work from that.

                  Two pictures in turns, one read and one written, in 32
                  bits a colour: after thousands of them each new one still
                  counts. Made the first time one is asked for and again
                  when the size changes; nothing of it exists before.

*************************************************************************/
#pragma once

#include "VulkanRenderer.h"
#include "VulkanResources.h"

#include <string>

class VulkanAverage
{
  public:
    VulkanAverage() = default;
    ~VulkanAverage()
    {
        stop();
    }
    VulkanAverage(const VulkanAverage &) = delete;
    VulkanAverage &operator=(const VulkanAverage &) = delete;

    void start(VulkanRenderer &renderer)
    {
        m_renderer = &renderer;
        m_device = renderer.device();
    }
    void stop(); // (waits for the card first)

    // What add() needs for a scene of this size, made before it: while the
    // world loads, not in the first frame that is averaged.
    bool ready(VkExtent2D size, std::string &error);
    // In the frame's commands, outside any rendering: `scene`, a picture to
    // be read by the fragment shaders, before and after, that can be copied
    // into. sample: which one it is, from 1, which begins a new average; one
    // that does not follow the last begins again too.
    bool add(VkCommandBuffer commands, int frame, const VulkanResources::Image &scene,
             VkExtent2D size, int sample, std::string &error);
    // How many the picture shows now.
    int count() const
    {
        return m_count;
    }
    // The next one begins again (the size changed, something moved).
    void forget()
    {
        m_count = m_last = 0;
    }

  private:
    void dropPictures();

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    VkExtent2D m_size{};
    VulkanResources::Image m_sum[2];
    int m_turn = 0; // the one written last
    int m_count = 0;
    int m_last = 0; // the number of the one added last
    VkSampler m_sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkDescriptorSet m_sets[VulkanRenderer::kMaxFramesInFlight] = {};
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
};
