/************************************************************************
     File:        VulkanRays.h

     Comment:     Ray tracing, stage 1 (docs/adr/0037): what a shader
                  shoots rays into. Drawing turns triangles into pixels
                  one after another; a ray asks the other way round, "what
                  is the first thing in this direction?", and needs the
                  whole world sorted by place to answer fast. The card
                  keeps that in two levels of boxes in boxes:

                    a shape         (bottom level) the triangles of one
                                    piece, built once: the island, the
                                    track, one part of a cart. Made from
                                    the same vertex buffers the drawing uses
                    the scene       (top level) which shapes stand where
                                    this frame, each with its matrix: a few
                                    hundred entries, built again every
                                    frame, so the train moves for nearly
                                    nothing
                    a mask          a bit for each kind of thing, so a ray
                                    can leave some out (a flower's own
                                    pixels skip the flowers)
                    objects         a table the shader reads with the
                                    number of the shape a ray hit: where
                                    its vertices are, which texture each
                                    quad has, where the textures' holes are

                  Leaves are quads with holes in the picture. The card
                  only knows triangles, so it hands each leaf a ray meets
                  to the shader, which looks the texel up in a table of
                  bits (Holes) and lets the ray on through a hole
                  (src/Render/shaders/rayTracing.glsl).

                  A world in pieces (ADR 0045) has a shape for each, in a
                  Store: built and let go of in the frames' own commands.

                  Only where VulkanRenderer::rayTracing(). VulkanSun owns
                  one and gives it to its casters.

*************************************************************************/
#pragma once

#include "VulkanRenderer.h"

#include <cstdint>
#include <string>
#include <vector>

class VulkanRays
{
  public:
    // What a ray may hit, one bit each (gl's cull mask).
    enum Mask : uint32_t
    {
        kSolid = 1,   // blocks (the leaves too), the track, the train
        kPlants = 2,  // flowers and grass, which sway as they are drawn
        kMovers = 4,  // the animals on land, the mill's sails, the balloons
        kSeaLife = 8, // the fish and turtles (boxes the shader reads nothing of)
        // the track, the trestles and the train, beside kSolid: thin, so
        // asked about where the shadow maps say there is nothing (ADR 0041)
        kRide = 16,
    };
    // What rayTracing.glsl reads about a shape (its RayObject, std430). The
    // addresses are 0 where there is nothing.
    struct Object
    {
        uint64_t vertices = 0; // the vertex buffer
        // for each quad of blocks: its first vertex; its texture's number and
        // what it is made of (quadWord())
        uint64_t quads = 0;
        uint64_t holes = 0;        // Holes' table
        uint32_t cutoutQuad = 0;   // the first quad with holes, counted from quads
        uint32_t vertexStride = 0; // bytes
        // Stage 2, for the light where a mirrored ray lands
        // (rayReflection.glsl): three indices a triangle (the track, the
        // train: no quads table), the number pictures() gave its pictures,
        // and what blocks have in each vertex (BlockMesh's extra) and the
        // train in each part.
        uint64_t indices = 0;
        uint32_t picture = 0;
        uint32_t colour = 0xffffffffu; // the paint over the picture, r first
        float glow = 0.0f, warm = 0.0f, skyLight = 1.0f;
        float material = 0.0f; // Materials::tag()
    };
    // The second word of a quad in Object::quads.
    static uint32_t quadWord(uint32_t texture, float material)
    {
        return (texture & 0xffffu) | static_cast<uint32_t>(material * 4.0f + 0.5f) << 16;
    }
    // The triangles of one piece in boxes. Kept by the piece that made it.
    struct Shape
    {
        VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
        VkBuffer buffer = VK_NULL_HANDLE; // where it lies
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceAddress address = 0;
        VkDeviceSize bytes = 0;
        bool made() const
        {
            return handle != VK_NULL_HANDLE;
        }
    };
    // Triangles for a shape: positions (three floats at the start of each
    // vertex) and 32-bit indices, both in buffers made with kInputUsage.
    struct Triangles
    {
        VkDeviceAddress vertices = 0;
        uint32_t stride = 0;
        uint32_t vertexCount = 0;
        VkDeviceAddress indices = 0; // of the first index
        uint32_t triangles = 0;
        bool holes = false; // hits are the shader's to accept
    };

    // What a vertex or index buffer needs beside its own use for rays to be
    // traced against it, and for a shader to read what was hit.
    static constexpr VkBufferUsageFlags kInputUsage =
        VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    // ... 0 on a card without ray tracing: the buffers are as they were
    static VkBufferUsageFlags inputUsage(const VulkanRenderer &renderer)
    {
        return renderer.rayTracing() ? kInputUsage : 0;
    }
    // ... and who reads it then, for the barrier after its upload (the
    // compute shader: plantSway.comp)
    static VkPipelineStageFlags2 inputStages(const VulkanRenderer &renderer)
    {
        return renderer.rayTracing() ? VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR |
                                           VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                                           VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT
                                     : 0;
    }
    static VkAccessFlags2 inputAccess(const VulkanRenderer &renderer)
    {
        return renderer.rayTracing() ? VK_ACCESS_2_SHADER_READ_BIT : 0;
    }

    VulkanRays() = default;
    ~VulkanRays()
    {
        stop();
    }
    VulkanRays(const VulkanRays &) = delete;
    VulkanRays &operator=(const VulkanRays &) = delete;

    // An empty scene for each frame in flight. False (with `error`) on a
    // card without ray tracing.
    bool start(VulkanRenderer &renderer, std::string &error);
    bool started() const
    {
        return m_device != VK_NULL_HANDLE;
    }
    void stop(); // (waits for the card first)

    VkDeviceAddress addressOf(VkBuffer buffer) const;
    // A buffer on the card only shaders read, by address.
    bool table(const void *data, VkDeviceSize bytes, VkBuffer &buffer, VkDeviceMemory &memory,
               std::string &error) const;

    // Builds a shape from these pieces (one geometry each, in order) and
    // waits for it; then shrinks it to the size it turned out to need.
    bool make(const std::vector<Triangles> &pieces, Shape &shape, std::string &error);
    void drop(Shape &shape) const; // (the card done with it)

    // A shape that changes every frame (the animals): one for each frame in
    // flight, made again in the frame's command buffer before build(). The
    // buffers `pieces` names are that frame's own. A quick build, not as
    // good to trace as make()'s: there is little in it.
    struct Moving
    {
        Shape shapes[VulkanRenderer::kMaxFramesInFlight];
        VkBuffer scratch[VulkanRenderer::kMaxFramesInFlight] = {};
        VkDeviceMemory scratchMemory[VulkanRenderer::kMaxFramesInFlight] = {};
        VkDeviceSize scratchBytes[VulkanRenderer::kMaxFramesInFlight] = {};
    };
    bool makeNow(VkCommandBuffer commands, int frame, const std::vector<Triangles> &pieces,
                 Moving &moving, std::string &error);
    void drop(Moving &moving) const; // (the card done with it)

    // Room for many things that come and go, in a few large buffers on the
    // card (which allows only so many pieces of memory, and is slow to give
    // each). Another buffer when they are full; one that is empty is let go.
    class Room
    {
      public:
        struct Place
        {
            size_t block = 0;
            VkDeviceSize at = 0, bytes = 0;
        };
        // `block`: how large each buffer is; `step`: what every place is a
        // multiple of
        void start(VulkanRenderer &renderer, VkBufferUsageFlags usage, VkDeviceSize block,
                   VkDeviceSize step);
        void stop(); // (the card done with all of it)
        bool take(VkDeviceSize bytes, Place &place, std::string &error);
        void give(const Place &place); // (the card done with it)
        VkBuffer buffer(const Place &place) const
        {
            return m_blocks[place.block].buffer;
        }
        VkDeviceAddress address(const Place &place) const
        {
            return m_blocks[place.block].address + place.at;
        }
        VkDeviceSize bytes() const; // of the buffers

      private:
        struct Free
        {
            VkDeviceSize at, bytes;
        };
        struct Block
        {
            VkBuffer buffer = VK_NULL_HANDLE; // none: let go of, the number stays
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkDeviceAddress address = 0;
            VkDeviceSize bytes = 0;
            std::vector<Free> free; // in order, none touching the next
        };
        VulkanRenderer *m_renderer = nullptr;
        VkBufferUsageFlags m_usage = 0;
        VkDeviceSize m_block = 0, m_step = 1;
        std::vector<Block> m_blocks;
    };

    // ADR 0045: the shapes of a world in pieces, which come and go while it is
    // drawn. Each is built in the frame's own commands, so nothing waits for
    // the card, and shrunk to its real size some frames later, in others'.
    class Store
    {
      public:
        ~Store()
        {
            stop();
        }
        // `block`: Room's; `scratch`: what one lot of builds may scribble on
        bool start(VulkanRenderer &renderer, int shapes, std::string &error,
                   VkDeviceSize block = 64u << 20, VkDeviceSize scratch = 32u << 20);
        bool started() const
        {
            return m_renderer != nullptr;
        }
        void stop(); // (the card done with all of them)
        // Once in each frame, before make(): what was dropped as many frames
        // ago as can be in flight is let go of, and some shapes are shrunk.
        void frame(VkCommandBuffer commands);
        struct Order
        {
            int number;
            std::vector<Triangles> pieces;
        };
        // Builds them all, each in place of the shape its number had. (What
        // `pieces` names must be ready to be read by the build.) False when
        // there is no room: those that are there are whole.
        bool make(VkCommandBuffer commands, const std::vector<Order> &orders, std::string &error);
        void drop(int number); // (frames in flight may still trace it)
        const Shape &shape(int number) const
        {
            return m_shapes[static_cast<size_t>(number)].shape;
        }
        VkDeviceSize bytes() const
        {
            return m_room.bytes();
        }

      private:
        struct Kept
        {
            Shape shape; // (its buffer is m_room's: not its own)
            Room::Place place;
        };
        struct Measured // its real size is being asked for
        {
            int number;
            VkAccelerationStructureKHR handle;
            VkDeviceSize bytes;
        };
        static constexpr int kTicks = VulkanRenderer::kMaxFramesInFlight + 1;
        static constexpr uint32_t kQueries = 512; // a frame's builds that are shrunk
        static constexpr int kShrunk = 24;        // ... and copied into place in a frame
        bool create(VkDeviceSize bytes, Kept &kept, std::string &error);
        void leave(Kept &kept);
        VulkanRenderer *m_renderer = nullptr;
        VkDevice m_device = VK_NULL_HANDLE;
        Room m_room;
        std::vector<Kept> m_shapes;
        std::vector<Kept> m_leaving[kTicks];
        VkQueryPool m_queries[kTicks] = {};
        std::vector<Measured> m_asked[kTicks]; // by query
        std::vector<Measured> m_known;         // to be shrunk
        int m_now = 0;
        VkBuffer m_scratch = VK_NULL_HANDLE;
        VkDeviceMemory m_scratchMemory = VK_NULL_HANDLE;
        VkDeviceAddress m_scratchAddress = 0;
        VkDeviceSize m_scratchBytes = 0;
    };

    // The textures' holes as bits, for rayTracing.glsl's rayHole(): a header of
    // two words for each texture (where its bits start, counted in words;
    // its side, plus kWraps where it repeats downwards too), then a bit a
    // texel, row 0 first, set where it is solid (alpha 128 and up, as the
    // shaders' alpha test).
    struct Picture
    {
        const std::vector<unsigned char> *rgba; // square, level 0
        bool repeat;                            // downwards too
    };
    static constexpr uint32_t kWraps = 1u << 31;
    static std::vector<uint32_t> holes(const std::vector<Picture> &pictures);

    // Each frame: clear(), add() everything that stands in it, and in the
    // frame's command buffer build(). model is column-major (OpenGL's).
    void clear();
    void add(const Shape &shape, const float model[16], uint32_t mask, const Object &object);
    // where it is; `solid`: its holes stop rays too (so far off that none is
    // as large as a pixel: no shader is asked about them, which costs most)
    void add(const Shape &shape, uint32_t mask, const Object &object, bool solid = false);
    // Between them: these pictures for this frame's reflections, by number
    // from the one returned (what Object::picture says). At most kPictures
    // in all: with more build() fails, and nothing is traced.
    static constexpr uint32_t kPictures = 1024; // rayReflection.glsl's rayPictures
    uint32_t pictures(const std::vector<VkDescriptorImageInfo> &images);
    // Pictures were made again: a new one may have an old one's name, so the
    // sets are written whatever they hold.
    void picturesChanged()
    {
        ++m_picturesMade;
    }
    // The set the shaders find them in (binding 0), and this frame's.
    VkDescriptorSetLayout pictureLayout() const
    {
        return m_pictureLayout;
    }
    VkDescriptorSet pictureSet(int frame) const
    {
        return m_frames[frame].pictures;
    }
    // The scene of this frame in flight (its fence waited for), and the
    // barrier for the shaders that trace it. False: it could not be made
    // (error() says why), and nothing may be traced. `moved` when the scene
    // or the table had to be made again larger: sets that name them must be
    // written again.
    bool build(VkCommandBuffer commands, int frame, bool &moved);
    const std::string &error() const
    {
        return m_error;
    }

    VkAccelerationStructureKHR scene(int frame) const
    {
        return m_frames[frame].handle;
    }
    VkBuffer objects(int frame) const
    {
        return m_frames[frame].objects;
    }
    int instances() const // in the last build()
    {
        return static_cast<int>(m_instances.size());
    }

  private:
    struct Frame
    {
        VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        // the instances and the objects, written by the processor each frame
        VkBuffer instances = VK_NULL_HANDLE, objects = VK_NULL_HANDLE;
        VkDeviceMemory instanceMemory = VK_NULL_HANDLE, objectMemory = VK_NULL_HANDLE;
        void *mappedInstances = nullptr, *mappedObjects = nullptr;
        VkBuffer scratch = VK_NULL_HANDLE;
        VkDeviceMemory scratchMemory = VK_NULL_HANDLE;
        uint32_t capacity = 0;
        // its set of pictures, and what is written there
        VkDescriptorSet pictures = VK_NULL_HANDLE;
        std::vector<VkDescriptorImageInfo> written;
        uint64_t writtenMade = 0;
    };
    bool makePictureSets(std::string &error);
    void writePictures(Frame &frame);
    bool grow(Frame &frame, uint32_t capacity, std::string &error);
    void dropFrame(Frame &frame);
    bool makeStructure(VkAccelerationStructureTypeKHR type, VkDeviceSize bytes, VkBuffer &buffer,
                       VkDeviceMemory &memory, VkAccelerationStructureKHR &handle,
                       std::string &error) const;
    VkDeviceAddress scratchAddress(VkBuffer buffer) const;

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    Frame m_frames[VulkanRenderer::kMaxFramesInFlight];
    std::vector<VkAccelerationStructureInstanceKHR> m_instances;
    std::vector<Object> m_objects;
    VkDescriptorSetLayout m_pictureLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_picturePool = VK_NULL_HANDLE;
    std::vector<VkDescriptorImageInfo> m_pictures; // this frame's
    bool m_overfull = false;                       // ... more than kPictures
    uint64_t m_picturesMade = 1;
    std::string m_error;
};
