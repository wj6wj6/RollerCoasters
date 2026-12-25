/************************************************************************
     File:        VulkanRayLight.h

     Comment:     ADR 0037, stage 3: the light that reaches each surface
                  from all round, the sky's and what the things round it
                  send back, by tracing rays (Video Settings > RT Indirect
                  Light). VulkanSun owns it and draws it before the sea's
                  scene:

                    depth     what the scene's camera sees, its depth alone
                              (the shadow maps' pipelines, the camera in
                              the sun's place); also kept without the light,
                              for the traced shadows: a pixel something
                              nearer covers later need not ask
                    light     half the size: two rays a pixel
                              (rayLight.frag), added to what the frames
                              before found there: two pictures in turns,
                              one read and one written, and where each of
                              their pixels lay
                    blur      three times along the surfaces, each twice as
                              far (rayLightBlur.frag)
                    spread    to the scene's size (rayLightSpread.frag),
                              where sun.frag reads it for its ambient light

                  With Path Tracing (stage 4), while the picture is one of
                  many that are averaged (Scene::sample), instead of the
                  last three: two paths a pixel at the scene's size, from
                  thing to thing (rayPath.frag), nothing blurred.

                  Made the first time it is asked for, and again when the
                  scene's size changes; nothing of it exists before.

*************************************************************************/
#pragma once

#include "VulkanRenderer.h"
#include "VulkanResources.h"

#include <functional>
#include <string>

class VulkanRayLight
{
  public:
    // The scene about to be drawn.
    struct Scene
    {
        float projection[16], view[16]; // OpenGL's
        VkExtent2D size{};
        bool light = false; // the light too, not only the depth
        int sample = 0;     // Path Tracing: which picture of an average, from 1 (0: none)
        VkDescriptorSet sun = VK_NULL_HANDLE, pictures = VK_NULL_HANDLE; // rayLight.frag's 1, 2
    };
    // Draws the depth of everything, with this world to clip space (as the
    // casters want it: Vulkan's depth, and OpenGL's for Frustum).
    using DrawDepth = std::function<void(const float clip[16], const float glClip[16])>;

    VulkanRayLight() = default;
    ~VulkanRayLight()
    {
        stop();
    }
    VulkanRayLight(const VulkanRayLight &) = delete;
    VulkanRayLight &operator=(const VulkanRayLight &) = delete;

    // depthFormat: the casters' pipelines'; the layouts of the sun's set and
    // of the pictures' (VulkanRays).
    void start(VulkanRenderer &renderer, VkFormat depthFormat, VkDescriptorSetLayout sun,
               VkDescriptorSetLayout pictures);
    void stop(); // (waits for the card first)
    bool started() const
    {
        return m_device != VK_NULL_HANDLE;
    }
    // Before draw(): the pictures (light: not only the depth; path: for Path
    // Tracing) for a scene of this size, made (anew) if need be, so the sets
    // that name them can be written.
    bool ready(VkExtent2D size, bool light, bool path, std::string &error);
    // In the frame's commands, outside any rendering: afterwards both pictures
    // can be read by the scene's shaders.
    bool draw(VkCommandBuffer commands, int frame, const Scene &scene, const DrawDepth &drawDepth,
              std::string &error);
    // The frames before no longer show this world (another island, a cut).
    void forget()
    {
        m_remembers = false;
    }
    VkImageView depthView() const
    {
        return m_depth.view;
    }
    VkImageView lightView() const // none until the light was drawn once
    {
        return m_full.view;
    }

  private:
    // rayLight.glsl's View, std140.
    struct View
    {
        float fromClip[16];
        float lastClip[16];
        float camera[4];
        float lastCamera[4];
        float size[4];
        float half[4];
    };
    static constexpr int kBlurs = 3;
    enum Set
    {
        kTrace,
        kBlur,
        kSpread = kBlur + kBlurs,
        kSets
    };
    struct Frame
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        VkDescriptorSet sets[kSets] = {};
    };
    bool makePasses(std::string &error);
    bool makePath(std::string &error); // (the first time Path Tracing is used)
    bool makeDepth(VkExtent2D size, std::string &error);
    bool makeLight(VkExtent2D size, std::string &error);
    void dropPictures();
    void writeSets(int frame, int now);
    // A rendering into one or two pictures (no depth), their old contents
    // let go; begun, and ended with them ready to be read.
    void begin(VkCommandBuffer commands, VkExtent2D size,
               std::initializer_list<const VulkanResources::Image *> into) const;
    void end(VkCommandBuffer commands,
             std::initializer_list<const VulkanResources::Image *> into) const;

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    VkFormat m_depthFormat = VK_FORMAT_UNDEFINED;
    VkDescriptorSetLayout m_sunLayout = VK_NULL_HANDLE, m_pictureLayout = VK_NULL_HANDLE;

    VkExtent2D m_size{}, m_half{};
    VulkanResources::Image m_depth;
    VulkanResources::Image m_light[2], m_where[2]; // this frame's and the last's, in turns
    VulkanResources::Image m_blur[2];
    VulkanResources::Image m_full;
    int m_turn = 0; // which of the two is the last frame's

    VkSampler m_sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_tracePipeline = VK_NULL_HANDLE, m_blurPipeline = VK_NULL_HANDLE,
               m_spreadPipeline = VK_NULL_HANDLE, m_pathPipeline = VK_NULL_HANDLE;
    Frame m_frames[VulkanRenderer::kMaxFramesInFlight];

    bool m_remembers = false;
    float m_lastClip[16] = {}, m_lastCamera[3] = {};
    unsigned int m_count = 0;
};
