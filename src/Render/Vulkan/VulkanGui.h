/************************************************************************
     File:        VulkanGui.h

     Comment:     Step 4 of the move to Vulkan (docs/adr/0022): the block
                  game style interface (ui::Gui) drawn with Vulkan, from the
                  same vertices (ui::triangles) and matrix (Gui::projection)
                  as OpenGL's GuiGl.h. It is the first thing Vulkan draws
                  with shaders, so it brings in what every later step uses:

                    shader modules   src/Render/shaders/gui.vert and gui.frag,
                                     compiled to SPIR-V (shaders/SpirV.h)
                    pipeline         the whole drawing set-up in one object:
                                     shaders, vertex layout, blending; what
                                     OpenGL keeps as state set call by call
                    image + sampler  the UiAtlas copied to the card through
                                     a staging buffer, read with nearest
                                     filtering
                    descriptor set   tells the shader where the atlas is
                    push constants   the matrix, a few bytes sent with the
                                     draw instead of a uniform buffer
                    vertex buffers   one for each frame in flight (step 3):
                                     the processor writes frame N+1's
                                     while the card may still read frame N's

                  Use: start() after VulkanRenderer::start(), set() each
                  frame with the laid-out Gui, pass it to drawFrame() as its
                  Overlay, stop() before VulkanRenderer::stop().

*************************************************************************/
#pragma once

#include "Ui/Gui.h"
#include "VulkanRenderer.h"

#include <string>
#include <vector>

class VulkanGui : public VulkanRenderer::Overlay
{
  public:
    VulkanGui() = default;
    ~VulkanGui();
    VulkanGui(const VulkanGui &) = delete;
    VulkanGui &operator=(const VulkanGui &) = delete;

    bool start(VulkanRenderer &renderer, std::string &error);
    // The frame to draw next: its quads become vertices now.
    void set(const ui::Gui &gui);
    bool isInterface() const override
    {
        return true;
    }
    void record(VkCommandBuffer commands, int frame, VkExtent2D extent) override;
    // Lets everything go (waits for the card first). Safe to call twice.
    void stop();

    // Vertices drawn by the last record(), for the checks.
    size_t lastVertexCount() const
    {
        return m_drawn;
    }

  private:
    bool makeAtlas(std::string &error);
    bool makeLayout(std::string &error);
    bool makePipeline(VkFormat colorFormat, std::string &error);

    // One frame in flight's vertices, in memory the processor writes
    // straight into (host visible, kept mapped).
    struct FrameBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        size_t capacity = 0; // in vertices
    };

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;

    VkImage m_atlas = VK_NULL_HANDLE;
    VkDeviceMemory m_atlasMemory = VK_NULL_HANDLE;
    VkImageView m_atlasView = VK_NULL_HANDLE;
    VkSampler m_sampler = VK_NULL_HANDLE;

    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet m_set = VK_NULL_HANDLE;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
    VkFormat m_pipelineFormat = VK_FORMAT_UNDEFINED; // the swapchain format it draws into

    FrameBuffer m_buffers[VulkanRenderer::kMaxFramesInFlight];

    std::vector<ui::Vertex> m_vertices; // the frame set() was given
    float m_projection[16] = {};        // ... and its matrix, ready for Vulkan
    size_t m_drawn = 0;
};
