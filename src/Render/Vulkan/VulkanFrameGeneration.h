#pragma once

#include <volk.h>
#include <memory>
#include <string>

class VulkanRenderer;

// One Streamline session for the lifetime of the window. No SDK types in
// public headers. An unrequested or unsupported session leaves volk alone.
class VulkanFrameGeneration
{
  public:
    VulkanFrameGeneration();
    ~VulkanFrameGeneration();
    static bool installed();
    void load();
    VkResult createInstance(const VkInstanceCreateInfo &info, VkInstance *instance) const;
    void unavailable(const std::string &reason)
    {
        m_requested = true;
        fail(reason);
    }
    void checkAdapter(VulkanRenderer &renderer);
    void shutdown();
    bool available() const
    {
        return m_available;
    }
    int maxExtraFrames() const
    {
        return m_available ? m_maxExtraFrames : 0;
    }
    bool requestedAtStartup() const
    {
        return m_requested;
    }
    const std::string &status() const
    {
        return m_status;
    }
    bool proxied() const
    {
        return m_proxied;
    }
    bool enabled() const
    {
        return m_enabled;
    }
    bool hasInputs() const
    {
        return m_inputs;
    }
    // Can the swapchain present at once? Without IMMEDIATE no extra frames
    // are made, and the status says why.
    void setImmediate(bool immediate);
    void pause();
    void releaseImages();

    void simulationStart();
    void renderStart(int extraFrames);
    void cancelFrame();
    void presentStart();
    void presentEnd();

    // The HDR scene uses OpenGL's bottom-up texture convention. Convert
    // its buffers to swapchain orientation, leaving DLSS SR's inputs intact.
    void scene(VkCommandBuffer commands, VkExtent2D extent, VkImage depth, VkFormat format,
               VkImage velocity, const float *projection, const float *view, const float *previous,
               float jitterX, float jitterY, bool reset);
    VkImageView beginInterface(VkCommandBuffer commands, VkImage backbuffer);
    void endInterface(VkCommandBuffer commands);

  private:
    struct State;
    std::unique_ptr<State> m;
    std::string m_status;
    int m_maxExtraFrames = 0;
    bool m_proxied = false;
    bool m_immediate = true;
    bool m_requested = false, m_available = false, m_enabled = false, m_inputs = false;
    void fail(const std::string &reason);
};
