#pragma once

#include "VulkanResources.h"

#include <functional>
#include <memory>

// One temporal history per scene. The SDK stays private to the implementation.
class VulkanDlss
{
  public:
    static bool extensions(VkInstance instance, VkPhysicalDevice gpu,
                           std::vector<const char *> &names,
                           const std::function<bool(const char *)> &offered);
    VulkanDlss();
    ~VulkanDlss();
    void stop();
    void reset()
    {
        m_reset = true;
    }
    static constexpr int motionOnly = -1;
    bool ready(VulkanRenderer &renderer, int mode, VkExtent2D window);
    VkExtent2D input() const
    {
        return m_input;
    }
    bool active() const
    {
        return m_active;
    }
    const std::string &status() const
    {
        return m_status;
    }
    void jitter(float *projection, const float *view);
    using Movers = std::function<void(VkPipelineLayout, const float *, const float *, bool)>;
    VkImageView evaluate(VkCommandBuffer commands, int frame, const VulkanResources::Image &colour,
                         const VulkanResources::Image &depth, VkFormat depthFormat,
                         VkSampler nearest, const Movers &movers);

  private:
    struct State;
    std::unique_ptr<State> m_state;
    VkExtent2D m_input{}, m_window{};
    int m_mode = 0;
    bool m_reset = true, m_active = false;
    std::string m_status;
    bool fallback(const std::string &reason);
};
