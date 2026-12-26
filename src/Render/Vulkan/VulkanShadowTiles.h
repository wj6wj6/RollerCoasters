/************************************************************************
     File:        VulkanShadowTiles.h

     Comment:     ADR 0041: the two shadow maps in brief, for the ray-traced
                  shadows. Each map is cut into square tiles, and a small
                  picture holds for each tile the depth nearest to the
                  light and the one farthest from it (shadowTiles.frag).
                  sun.frag reads a few tiles (rayMaps.glsl) to know at once
                  that nothing stands over a wide spot, or that all of it is
                  in the shade, and shoots its rays at the island only near
                  the shadows' edges.

                  VulkanSun owns it, where the card can trace rays, and
                  draws the tiles again after the map they are of.

*************************************************************************/
#pragma once

#include "VulkanRenderer.h"
#include "VulkanResources.h"

#include <string>

class VulkanShadowTiles
{
  public:
    enum Map
    {
        kFine = 0,
        kCoarse = 1,
        kMaps = 2
    };

    VulkanShadowTiles() = default;
    ~VulkanShadowTiles()
    {
        stop();
    }
    VulkanShadowTiles(const VulkanShadowTiles &) = delete;
    VulkanShadowTiles &operator=(const VulkanShadowTiles &) = delete;

    bool start(VulkanRenderer &renderer, std::string &error);
    void stop(); // (waits for the card first)
    bool started() const
    {
        return m_pipeline != VK_NULL_HANDLE;
    }
    // The maps to read, and their sizes in texels a side (0: there is none),
    // when they were made or made again: no frame may still be drawing.
    void setMaps(const VkImageView views[kMaps], const int sizes[kMaps]);
    // In the frame's commands, outside any rendering, after the map was drawn
    // and made ready for fragment shaders to read; the tiles are after it.
    void draw(VkCommandBuffer commands, Map map);
    VkDescriptorImageInfo picture(Map map) const
    {
        return {m_sampler, m_tiles[map].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    }

  private:
    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    VulkanResources::Image m_tiles[kMaps];
    VkSampler m_sampler = VK_NULL_HANDLE; // no blending, no comparing
    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkDescriptorSet m_sets[kMaps] = {}; // each its map
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
    int m_side[kMaps] = {}; // texels along a tile's side, 0: no map
};
