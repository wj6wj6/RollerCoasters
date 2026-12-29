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

                  ADR 0045: of a world in pieces that come and go
                  (beginStream(), follow()) only those round the camera have
                  shapes, made a few a frame as it comes near and let go of
                  behind it.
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

    // Or of a world in pieces: none yet, and each frame before add() those
    // there are now (follow()). `indices`: 0 1 2 0 2 3, 4 5 6 4 6 7 ... for as
    // many quads as a patch has. A piece whose `stamp` is another than before
    // is another one, though the number is the same.
    bool beginStream(VulkanRenderer &renderer, VkDeviceAddress vertices, VkDeviceAddress quads,
                     VkDeviceAddress indices, std::string &error);
    struct Piece
    {
        int number = 0;
        uint64_t stamp = 0;
        Patch patch;
    };
    void follow(const std::vector<Piece> &pieces, const float eye[3]);
    int patches() const
    {
        return static_cast<int>(m_chunks.size());
    }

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
    // ... and a piece's have a shape from kMade on, until kLeft
    static constexpr float kMade = 260.0f, kLeft = 300.0f;

  private:
    struct Chunk
    {
        Patch patch;
        VulkanRays::Shape shape; // (its handle and address: it lies in m_store)
        VkDeviceSize scratch = 0;
        float seconds = -1.0f; // when it was bent last
        // the corner of the table's quad 0, if its corners were as many
        VkDeviceAddress corners = 0;
        // a streamed piece's: which it is, where they lie, and what making it
        // scribbles on while it is not made yet (0: it is)
        int number = -1;
        uint64_t stamp = 0;
        VulkanRays::Room::Place cornerPlace, shapePlace;
        VkDeviceSize making = 0;
    };
    static constexpr int kTicks = VulkanRenderer::kMaxFramesInFlight + 1;
    static constexpr int kMadeAtOnce = 8; // patches a frame
    static constexpr VkDeviceSize kStreamScratch = 16u << 20;
    bool makePatch(Chunk &chunk, std::string &error);
    void letGo(Chunk &chunk); // (the card done with it)
    bool makePipeline(std::string &error);
    void bend(VkCommandBuffer commands, const Chunk &chunk, float seconds, float amount) const;
    VkAccelerationStructureGeometryKHR geometry(const Chunk &chunk) const;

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
    VkDeviceAddress m_indexAddress = 0, m_scratchAddress = 0;
    VkDeviceSize m_scratchBytes = 0;
    // a stream's corners and shapes, and those frames in flight may still read
    VulkanRays::Room m_cornerRoom, m_shapeRoom;
    std::vector<Chunk> m_leaving[kTicks];
    int m_now = 0;
    bool m_streaming = false, m_full = false;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
    int m_bent = 0;
};
