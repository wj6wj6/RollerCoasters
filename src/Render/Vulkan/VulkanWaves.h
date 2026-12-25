/************************************************************************
     File:        VulkanWaves.h

     Comment:     Step 8b of the move to Vulkan (docs/adr/0022): the sea's
                  two other kinds of waves (World > Waves), on the card as
                  OpenGL's WaterSurface has them, for VulkanSea to draw:

                    Height Map      the course's height map sequence as a
                                    3D image (x, z across a picture, y
                                    through the sequence) with its mip
                                    levels, made on the processor
                                    (WaterWaves::heightLevels, the same
                                    ones OpenGL gets), read through a
                                    sampler that repeats in all three
                                    directions
                    Wave Equation   the grid of heights in two images that
                                    take turns (ping-pong): each step a
                                    compute shader (waveStep.comp) reads
                                    one and writes the other, one
                                    invocation a cell, where OpenGL draws
                                    a full screen quad into a frame
                                    buffer; drops added the same way
                                    (waveDrop.comp)

                  When and where the grid steps is WaterWaves::GridSchedule,
                  the same for both, so the two run the same steps on the
                  same numbers. The images stay in VK_IMAGE_LAYOUT_GENERAL
                  (written by the compute shaders, read by the sea's
                  shaders); barriers keep each pass's writes before the
                  next pass's reads, and the sea's reads of the last frame
                  before this frame's writes.

                  Use: start() with VulkanSea; setModel() and addDrop() as
                  World > Waves and the stones say; record() in VulkanSea's
                  prepare(), before the sea is drawn; then the sea reads
                  heightView() and gridView() with uniforms().

*************************************************************************/
#pragma once

#include "VulkanRenderer.h"
#include "VulkanResources.h"
#include "WaterWaves.h"

#include <string>
#include <vector>

class VulkanWaves
{
  public:
    VulkanWaves() = default;
    ~VulkanWaves();
    VulkanWaves(const VulkanWaves &) = delete;
    VulkanWaves &operator=(const VulkanWaves &) = delete;

    // The samplers; the pictures are made the first time a model needs them.
    bool start(VulkanRenderer &renderer, std::string &error);
    // Lets everything go (waits for the card first). Safe to call twice.
    void stop();

    WaveModel model() const
    {
        return m_model;
    }
    // Switching to Wave Equation starts from still water.
    void setModel(WaveModel model);
    // A disturbance for the next frame (only the wave equation shows them).
    void addDrop(const WaterWaves::Drop &drop);

    // Makes what the model needs (waits for the card the first time:
    // VulkanSea's sets are written again then). True when something new
    // was made.
    bool ready();
    // Inside the frame's commands, before the sea is drawn: the grid's
    // passes due at `time` (seconds) with the grid round (x, z). Leaves the
    // current picture for the sea's shaders to read.
    void record(VkCommandBuffer commands, float time, float x, float z);

    // What the sea's shaders take: the model they draw (0, the Gerstner
    // waves, when the model's pictures could not be made) and the numbers.
    WaterWaves::SurfaceUniforms uniforms() const;
    // The height maps (VK_NULL_HANDLE before they are made), read in
    // SHADER_READ_ONLY_OPTIMAL with heightSampler().
    VkImageView heightView() const
    {
        return m_heights.view;
    }
    VkSampler heightSampler() const
    {
        return m_heightSampler;
    }
    // The grid's picture the sea reads now (it changes as they take turns;
    // VK_NULL_HANDLE before they are made), in GENERAL; its sampler blends
    // between cells as OpenGL's GL_LINEAR does (when the card can).
    VkImageView gridView() const
    {
        return m_grid[m_current].view;
    }
    VkSampler gridSampler() const
    {
        return m_gridSampler;
    }

    // For the checks and the preview's numbers.
    // Why the model now has no pictures (empty for the Gerstner waves, and
    // while the other two work).
    const std::string &error() const
    {
        static const std::string none;
        return m_model == WaveModel::HeightMap  ? m_heightError
               : m_model == WaveModel::Equation ? m_gridError
               : m_model == WaveModel::Blend
                   ? (!m_heightError.empty() ? m_heightError : m_gridError)
                   : none;
    }
    const std::string &heightSource() const
    {
        return m_heightSource;
    }
    int dispatches() const // the compute passes the last record() made
    {
        return m_dispatches;
    }
    int stepsTaken() const // the wave equation's steps since it started
    {
        return m_steps;
    }
    // The grid's heights now (cell x + z * cells), read back from the card
    // (waits for it).
    bool readGrid(std::vector<float> &heights, std::string &error);

  private:
    bool makeHeights(std::string &error);
    bool makeGrid(std::string &error);
    void dropGrid();

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    WaveModel m_model = WaveModel::Gerstner;
    WaterWaves::GridSchedule m_schedule;
    std::string m_heightError, m_gridError; // why each could not be made

    // the height maps
    bool m_triedHeights = false;
    VulkanResources::Image m_heights;
    VkSampler m_heightSampler = VK_NULL_HANDLE;
    float m_heightMean = 0.5f;
    int m_heightSize = 1;
    std::string m_heightSource;

    // the wave equation
    bool m_triedGrid = false;
    VulkanResources::Image m_grid[2];
    int m_current = 0;
    VkSampler m_gridSampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkDescriptorSet m_sets[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE}; // [i]: from grid i to the other
    VkPipelineLayout m_stepLayout = VK_NULL_HANDLE, m_dropLayout = VK_NULL_HANDLE;
    VkPipeline m_step = VK_NULL_HANDLE, m_drop = VK_NULL_HANDLE;
    int m_dispatches = 0;
    int m_steps = 0;
};
