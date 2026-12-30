/************************************************************************
     File:        VulkanPlantRays.h

     Comment:     The flowers and the grass for the rays (docs/adr/0037),
                  swaying as they are drawn.

                  A shape for rays holds still, and the plants bend in the
                  vertex shader: traced as they stand in the vertex buffer,
                  their shadows would not move with them. There are too
                  many of them to make again every frame (some 200,000
                  quads with the sea floor's), so they are a shape for each
                  chunk of the world, and each frame those round the camera
                  are bent by a compute shader (plantSway.comp) and fitted
                  to it, which keeps how a shape was sorted and costs far
                  less than making it. Further off they keep the pose they
                  had: no shadow of theirs is asked for there (sun.frag).

                  VulkanTerrain has one, and says which quads are plants.
*************************************************************************/
#pragma once

#include "VulkanRays.h"

#include <string>
#include <vector>

class VulkanPlantRays
{
  public:
    // One chunk's plants: some quads one after another in the table of
    // quads, and the box round them standing still.
    struct Patch
    {
        uint32_t first = 0, count = 0;
        float lo[3] = {}, hi[3] = {};
        bool sways = false; // (coral and bamboo stand still)
    };

    VulkanPlantRays() = default;
    ~VulkanPlantRays() = default; // (drop() first)
    VulkanPlantRays(const VulkanPlantRays &) = delete;
    VulkanPlantRays &operator=(const VulkanPlantRays &) = delete;

    // The shapes, standing still, and waits for them. vertices:
    // BlockMesh::PackedVertex; quads: two words each, the first its first
    // vertex (VulkanTerrain's); both are read every frame from here on.
    bool make(VulkanRenderer &renderer, VkDeviceAddress vertices, VkDeviceAddress quads,
              const std::vector<Patch> &patches, std::string &error);
    // The opening garden changes shape on the CPU too. Its vertices, quads
    // and output corners (four xyz per quad) belong to this frame in flight.
    bool makeMoving(VulkanRenderer &renderer, std::string &error);
    void bendMoving(VkCommandBuffer commands, VkDeviceAddress vertices, VkDeviceAddress quads,
                    VkDeviceAddress corners, uint32_t count, float seconds) const;
    void drop(); // (the card done with them)

    // Each frame, before VulkanRays::build(): bends those near the eye as
    // blocksSun.vert will draw them at `seconds`, and adds them all.
    // `object` is the plants', its quads and cutoutQuad set here.
    void add(VulkanRays &rays, VkCommandBuffer commands, const float eye[3], float seconds,
             VulkanRays::Object object);
    int bent() const // chunks bent in the last add()
    {
        return m_bent;
    }

    // Past this far from the eye a chunk's plants are not bent: sun.frag
    // asks for no shadow of theirs from 160 on.
    static constexpr float kNear = 170.0f;

  private:
    struct Chunk
    {
        Patch patch;
        VulkanRays::Shape shape; // (its handle and address: it lies in m_store)
        VkDeviceSize scratch = 0;
        float seconds = -1.0f; // when it was bent last
    };
    bool makePipeline(std::string &error);
    void bend(VkCommandBuffer commands, const Chunk &chunk, float seconds, float amount) const;
    VkAccelerationStructureGeometryKHR geometry(const Patch &patch) const;

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    std::vector<Chunk> m_chunks;
    VkDeviceAddress m_vertices = 0, m_quads = 0;
    // the bent corners, three floats each; the triangles' indices, the same
    // for every chunk; the shapes; what fitting them scribbles on
    VkBuffer m_corners = VK_NULL_HANDLE, m_indices = VK_NULL_HANDLE, m_store = VK_NULL_HANDLE,
             m_scratch = VK_NULL_HANDLE;
    VkDeviceMemory m_cornerMemory = VK_NULL_HANDLE, m_indexMemory = VK_NULL_HANDLE,
                   m_storeMemory = VK_NULL_HANDLE, m_scratchMemory = VK_NULL_HANDLE;
    VkDeviceAddress m_cornerAddress = 0, m_indexAddress = 0, m_scratchAddress = 0;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
    int m_bent = 0;
};
