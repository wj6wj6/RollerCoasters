/************************************************************************
     File:        VulkanSeaLife.h

     Comment:     Step 8c of the move to Vulkan (docs/adr/0022): the sea
                  life (the reef fish, turtles, squid, the glowing glow
                  squid, the dolphins) drawn with Vulkan into the sea's
                  pictures, from the same boxes OpenGL draws them from
                  (OceanWorld::seaLife), lit by the sun (sun.frag). What it
                  adds to the steps before:

                    instancing      some 6000 boxes, every one the same
                                    cube: the cube's 24 corners go onto the
                                    card once, and each box is one
                                    "instance" of it, 132 bytes (its
                                    matrix, its corners, its colour, glow
                                    and net in its picture) read by the
                                    vertex shader from a second vertex
                                    buffer that advances once per
                                    instance, not once per vertex. The
                                    boxes of one picture are one
                                    vkCmdDrawIndexed with instanceCount =
                                    their number: one draw without a
                                    texture pack, one more for each
                                    creature it dresses (setPictures()).
                    a growing       the boxes move every frame, so each
                    buffer          frame in flight has its own instance
                                    buffer the processor writes (step 3's
                                    rule); when there are more boxes than
                                    it holds, that frame's buffer is made
                                    again, larger (its fence was waited
                                    for, so nothing reads it any more)

                  Neither draws them into the shadow maps (rays
                  meet them: addRays()). Both draw them
                  in the scene; in the mirrored picture, where the water
                  clips them away, this draws them always and OpenGL only
                  while one rises above the water (OceanWorld::draw's
                  clipBelowY), which gives the same picture.

                  Use: start() after VulkanSun::start(); setPictures()
                  with the texture pack's (OceanWorld::lifePictures()),
                  again when it changes; set() each frame with the
                  seconds that move them; VulkanSea::setDrawers() after
                  the sea floor's VulkanTerrain; stop() before
                  VulkanRenderer::stop().

*************************************************************************/
#pragma once

#include "OceanWorld.h"
#include "VulkanRenderer.h"
#include "VulkanResources.h"
#include "VulkanSea.h"
#include "VulkanSun.h"

#include <string>
#include <vector>

class VulkanSeaLife : public VulkanSea::Drawer, public VulkanSun::Caster
{
  public:
    VulkanSeaLife() = default;
    ~VulkanSeaLife();
    VulkanSeaLife(const VulkanSeaLife &) = delete;
    VulkanSeaLife &operator=(const VulkanSeaLife &) = delete;

    // The white picture, the layouts, the cube and the instance buffers.
    // Needs the sun (lit by it alone: the sea is never drawn without it).
    bool start(VulkanRenderer &renderer, VulkanSun &sun, std::string &error);
    // The pictures the creatures wear, as OceanWorld::lifePictures() reads
    // them from a texture pack (one for each, empty where it has none: that
    // creature stays plain), onto the card. Waits for the card first.
    bool setPictures(const std::vector<SeaCreatures::Picture> &pictures, std::string &error);
    // Where the sea life is in the next frame: OceanWorld::seaLife(seconds).
    void set(float seconds, float show = -1);
    // The boxes, a draw for each picture, into one of the sea's pictures.
    void readyScene(VkFormat colorFormat, VkFormat depthFormat) override;
    int recordScene(VkCommandBuffer commands, int frame, const VulkanSea::ScenePass &pass) override;
    // ADR 0037: every box that casts a shadow (OceanWorld::castsShadow) stands
    // in the scene for rays, the same cube each time with a matrix of its own.
    // None is drawn into the shadow maps, as with OpenGL.
    bool makeRays(VulkanRays &rays, std::string &error) override;
    void addRays(VulkanRays &rays, VkCommandBuffer commands, int frame) override;
    int recordShadow(VkCommandBuffer, int, const VulkanSun::ShadowPass &) override
    {
        return 0;
    }
    // Lets everything go (waits for the card first). Safe to call twice.
    void stop();

    // For the checks: the boxes the last picture drew, its draws (one for
    // each picture the boxes wear, one for the plain ones), and the first
    // error making a frame's instance buffer larger met (empty: none).
    int boxesDrawn() const
    {
        return m_boxesDrawn;
    }
    int draws() const
    {
        return m_draws;
    }
    // the creatures dressed in a texture pack's picture (setPictures()):
    // none with the built-in look
    int picturesWorn() const
    {
        // The final descriptor holds the built-in tour atlas, not a pack skin.
        int worn = 0;
        for (size_t i = 0; i + OceanWorld::builtInLifePictures < m_pictures.size(); ++i)
            if (m_pictures[i].width > 0)
                ++worn;
        return worn;
    }
    const std::string &error() const
    {
        return m_error;
    }

    // seaLife.vert's per-instance input: one box, 132 bytes.
    struct Instance
    {
        float model[16]; // the box's own coordinates to the world's
        float lo[4];     // its corner, and w: how much it glows by itself
        float hi[4];     // the opposite corner (w unused)
        float netU[4];   // OceanWorld::Box's net in its picture: across
        float netV[4];   // and down
        unsigned char colour[4];
    };
    static Instance instance(const OceanWorld::Box &box);
    // the matrix that makes the unit cube (0..1 on each axis) this box
    static void cubeMatrix(const OceanWorld::Box &box, float model[16]);

  private:
    bool makeTexture(std::string &error);
    void pointSet(VkDescriptorSet set, VkImageView view);
    bool makeLayouts(std::string &error);
    bool makeCube(std::string &error);
    bool makePipeline(VkFormat colorFormat, VkFormat depthFormat, std::string &error);
    // frame's instance buffer, holding at least `boxes`
    bool makeInstances(int frame, size_t boxes, std::string &error);

    struct FrameBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        VkDescriptorSet set = VK_NULL_HANDLE; // set 0: this buffer
    };
    // the boxes of one picture (-1: none), one draw
    struct Run
    {
        int picture;
        uint32_t first, count;
    };
    struct InstanceBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        size_t capacity = 0;   // boxes
        uint32_t count = 0;    // the boxes written for this frame
        std::vector<Run> runs; // ... picture by picture
    };

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    VulkanSun *m_sun = nullptr;

    VulkanResources::Image m_white; // sun.frag multiplies by the picture: 1 x 1 white
    VkSampler m_sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_frameLayout = VK_NULL_HANDLE;   // set 0
    VkDescriptorSetLayout m_textureLayout = VK_NULL_HANDLE; // set 1
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet m_whiteSet = VK_NULL_HANDLE;
    // the creatures' pictures (setPictures()) and a set for each (set 1),
    // the white picture's where there is none
    std::vector<SeaCreatures::Picture> m_pictures;
    std::vector<VulkanResources::Image> m_pictureImages;
    std::vector<VkDescriptorSet> m_pictureSets;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE; // into the sea's HDR pictures
    VkFormat m_pipelineFormat = VK_FORMAT_UNDEFINED;
    bool m_pipelineRays = false; // of which light shader (VulkanSun::raysOn)
    FrameBuffer m_frames[VulkanRenderer::kMaxFramesInFlight][VulkanSun::kPasses];
    InstanceBuffer m_instances[VulkanRenderer::kMaxFramesInFlight];

    VkBuffer m_cubeVertices = VK_NULL_HANDLE, m_cubeIndices = VK_NULL_HANDLE;
    VkDeviceMemory m_cubeVertexMemory = VK_NULL_HANDLE, m_cubeIndexMemory = VK_NULL_HANDLE;

    float m_show = -1;
    float m_seconds = 0.0f;
    std::vector<OceanWorld::Box> m_boxes; // kept, so their memory is too
    void placeBoxes();                    // m_boxes where set() says, once for each set()
    bool m_placed = false;
    VulkanRays *m_rays = nullptr;
    VulkanRays::Shape m_cubeShape;
    int m_boxesDrawn = 0;
    int m_draws = 0;
    std::string m_error;
};
