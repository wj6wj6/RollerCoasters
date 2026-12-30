/************************************************************************
     File:        VulkanTerrain.h

     Comment:     Step 5 of the move to Vulkan (docs/adr/0022): the block
                  island drawn with Vulkan, from the same packed vertices
                  (BlockMesh::pack, via LandWorld::takePacked) and lit with
                  the same sums (BlockMesh::Lights) as OpenGL draws them
                  with Lighting off. What it adds to step 4's:

                    depth buffer     near blocks hide far ones; the
                                     renderer clears it each frame and the
                                     pipeline tests and writes it
                    staging upload   the island's vertices (tens of MB) go
                                     once into the card's own memory, which
                                     the processor cannot write, through a
                                     buffer it can
                    index buffer     Vulkan has no GL_QUADS: one shared list
                                     of indices turns every 4 vertices into
                                     2 triangles; each draw starts it at
                                     its own first vertex (vertexOffset)
                    uniform buffer   the frame's matrix and lights, read by
                                     every draw; one for each frame in
                                     flight, like the interface's vertices
                    many draws       one vkCmdDrawIndexed per texture range
                                     of each chunk in view, sorted by
                                     texture so each texture is bound once
                    mip levels       PixelArt::mipmaps, the same levels
                                     OpenGL is given, copied level by level

                  Use: start() after VulkanRenderer::start(), upload() once
                  the island is built, set() each frame with the camera
                  and lights, pass it to drawFrame() before the interface,
                  stop() before VulkanRenderer::stop(). The water, glass
                  and moving things are later steps.

                  Step 7: given the sun (VulkanSun), the same vertices lit
                  by it at each pixel (blocksSun.vert, sun.frag), and the
                  blocks drawn into its shadow maps (recordShadow).

                  Step 8a: with the sea on, VulkanSea asks for the blocks
                  in its pictures instead (recordScene): mirrored in the
                  water, and as they are, in HDR. Each pass has its own
                  camera, so each frame in flight has a uniform buffer for
                  each pass.

                  Step 8c: given pictures of its own instead of
                  LandTextures', it draws another block world: a second
                  VulkanTerrain draws the sea floor (OceanWorld::takePacked,
                  OceanWorld::pictures) into the sun's maps and the sea's
                  pictures.

                  Step 8e: the water's faces too (each chunk's water mesh),
                  which VulkanSea draws with the sea's own shaders after
                  the sea (recordLandWater): only their vertices, no
                  texture.

                  Step 9c: the glass too (each chunk's glass mesh), after
                  the blocks in the sea's pictures (recordSeeThrough): its
                  depth, then its colour laid over the picture by its
                  alpha; in the reflection the water's faces the same way.

                  Step 10b: what moves on the island (LandWorld::
                  movingPacked: the windmill's sails, the animals, the
                  balloons, the petals), given each frame (setMoving)
                  instead of uploaded once: each frame in flight copies
                  the vertices into a buffer of its own, which the card
                  reads where the processor wrote it, as VulkanSeaLife's
                  boxes. Its pictures are LandWorld::movingPicture's, the
                  animals' skins without mip levels (Picture::crisp).

                  ADR 0045: a map too large to be on the card at once
                  (Archipelago), a piece at a time: beginStream() makes one
                  buffer with room for many pieces, putPiece() and
                  dropPiece() change what is in it while it is drawn from,
                  and showPieces() says which of them the next frame draws.
                  The vertices go onto the card in the frame's own commands
                  (recordCopies), a few MB a frame, so nothing waits. Each
                  piece is a shape of its own for rays, built in the same
                  commands right after its vertices are there; the plants of
                  those round the camera too (VulkanPlantRays). When rays
                  are switched on in play the pieces already there follow
                  over some frames, and the shadow maps do until then
                  (raysReady).

*************************************************************************/
#pragma once

#include "BlockMesh.h"
#include "LandWorld.h"
#include "VulkanPlantRays.h"
#include "VulkanDrawSets.h"
#include "VulkanRenderer.h"
#include "VulkanResources.h"
#include "VulkanSea.h"
#include "VulkanSun.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

class VulkanTerrain : public VulkanRenderer::Overlay,
                      public VulkanSun::Caster,
                      public VulkanSea::Drawer
{
  public:
    VulkanTerrain() = default;
    ~VulkanTerrain();
    VulkanTerrain(const VulkanTerrain &) = delete;
    VulkanTerrain &operator=(const VulkanTerrain &) = delete;

    // A texture's picture: PixelArt's square RGBA, and whether it wraps
    // down as well as across (else its top row stays at the top).
    struct Picture
    {
        std::vector<unsigned char> pixels;
        bool repeat = false;
        // step 10b: one level only, nearest, clamped both ways (the
        // animals' skins, as Mobs::upload gives them to OpenGL)
        bool crisp = false;
    };
    // The textures (`pictures`, by number; none: LandTextures', built in),
    // the layouts and the pipeline. With the sun (step 7, started first):
    // also lit by it while it is on, and casting shadows into its maps.
    bool start(VulkanRenderer &renderer, std::string &error, VulkanSun *sun = nullptr,
               std::vector<Picture> pictures = {});
    // Step 10i: other pictures, as many as start() was given (none: the
    // built-in ones again), for a texture pack chosen while playing; the
    // card finishes with the old ones first. False (and why) if they
    // could not go onto the card: the caller stops drawing with it then.
    bool setPictures(std::vector<Picture> pictures, std::string &error);
    // Step 10h, before start(): whether what it draws into the window is
    // the floor the planar shadows of Lighting off fall on (the island,
    // as TrainView's drawGround() draws it after setupFloor()), or one of
    // the objects (the default: the trestles, as drawStuff() draws them).
    // Its glass and water are objects either way.
    void setFloor(bool floor)
    {
        m_stencil = floor ? VulkanResources::PipelineSetup::Stencil::Floor
                          : VulkanResources::PipelineSetup::Stencil::Object;
    }
    // ADR 0032: or under the floor (the sea floor, drawn with Lighting off
    // after the island): its mark kept where the island hides it
    void setUnderFloor()
    {
        m_stencil = VulkanResources::PipelineSetup::Stencil::Under;
    }
    // Step 10j: which part of F3's list its draws are timed as (PerfStage:
    // Land unless told; the sea floor is Ocean, the trestles Supports). Its
    // glass and water on land are Water whatever it is.
    void setPart(PerfStage part)
    {
        m_part = part;
    }
    // ADR 0041: these blocks are the ride's (the trestles): thin, so the traced
    // shadows always ask about them (VulkanRays::kRide).
    void setRide(bool ride)
    {
        m_ride = ride;
    }
    // Step 10l (ADR 0029), before start(): the blocks' faces seen from
    // behind left out where their texture has no cut-out (the island and
    // the sea floor, as LandWorld::draw() and OceanWorld::draw() pass
    // BlockMesh::Faces::CullSolidBacks); the default draws both sides
    // (the trestles, what moves). The plants and the shadow maps always
    // draw both.
    void setCullSolidBacks(bool cull)
    {
        m_cullSolidBacks = cull;
    }
    // The island's blocks and plants onto the card, replacing any before.
    // Waits for the copy (and for the card to finish with the old ones).
    bool upload(const std::vector<LandWorld::PackedChunk> &chunks, std::string &error);
    bool uploaded() const
    {
        return m_vertexBuffer != VK_NULL_HANDLE || (m_moving && !m_movingVertices.empty());
    }
    // Step 10b: draws these vertices (one chunk's solid, the moving things
    // at this frame's time) instead of an island, from the next frame on;
    // call each frame before drawFrame(). The first call lets go of any
    // upload(); upload() goes back to an island.
    void setMoving(const LandWorld::PackedChunk &chunk);
    // ADR 0045: room for `vertices` in all, in pieces numbered 0 to
    // `pieces` - 1, no draw of more than `quads`. In place of upload().
    bool beginStream(size_t vertices, int pieces, int quads, std::string &error);
    // Piece `number`, in place of the one there was, if any. False when it
    // cannot be taken now: the buffer is full, or this frame has copied
    // enough; try again in the next one. An empty chunk is dropPiece().
    bool putPiece(int number, const LandWorld::PackedChunk &chunk, bool pace = false);
    const std::vector<int> &residents() const
    {
        return m_residents;
    }
    void dropPiece(int number);
    // on the card, or on its way there in the next frame
    bool holdsPiece(int number) const
    {
        return !m_holds.empty() && m_holds[static_cast<size_t>(number)];
    }
    // Seven per-region gains and the base light of window panes (blocksSun.vert).
    // ... the pieces from this number on are the ride's (setRide())
    void setRidePieces(int first)
    {
        m_ridePieces = first;
    }
    // How long a piece takes to give way to those that replace it: both are
    // drawn meanwhile, each in the pixels the other leaves out (sun.frag).
    static constexpr float kCrossFadeSeconds = 0.40f;
    void setCrossFadeSeconds(float seconds)
    {
        m_crossFadeSeconds = seconds > 0.0f ? seconds : 0.0f;
    }
    void setRegionGlow(const std::array<float, 7> &glow, float windows);
    void setMill(size_t index, float x, float y, float angle);
    // The pieces that are to cover the map from now on, `dt` seconds after the
    // last ones; kAtOnce: with nothing in between (a cut to another place, a
    // test). Else those that differ change over kCrossFadeSeconds. Pieces on
    // their way go there first: what was asked of them meanwhile follows then,
    // or, when it is just what they came from, they turn back.
    static constexpr float kAtOnce = -1.0f;
    void showPieces(const std::vector<int> &numbers, float dt = kAtOnce);
    // Drawn, perhaps in some of its pixels only: not to be let go of.
    bool pieceShown(int number) const
    {
        return holdsPiece(number) && m_chunks[static_cast<size_t>(number)].shown;
    }
    // Of the two that change places the one that casts the shadows, is met by
    // the rays and has its water drawn: the old one, then, half way, the new.
    bool pieceCasts(int number) const
    {
        return pieceShown(number) && m_chunks[static_cast<size_t>(number)].casts;
    }
    // The share of its pixels it is drawn in.
    float pieceFade(int number) const
    {
        return pieceShown(number) ? m_chunks[static_cast<size_t>(number)].fade : 0.0f;
    }
    int fadingPieceCount() const
    {
        return m_fadingCount;
    }
    // changes with every step of a change (for a picture that is averaged)
    uint64_t fadeStamp() const
    {
        return m_fadeStamp;
    }
    // Copies what putPiece() took: in the frame's commands, before anything
    // is drawn; or here and now, waiting for the card (while it loads).
    void recordCopies(VkCommandBuffer commands, int frame);
    bool copyNow(std::string &error);
    // how full it is, for F3 and the tests
    size_t streamVerticesUsed() const
    {
        return m_streamUsed;
    }
    // ... the pieces that rays can be traced through, and what their shapes
    // take on the card
    int streamShapes() const
    {
        return m_streamShapes;
    }
    size_t streamShapeBytes() const
    {
        return static_cast<size_t>(m_store->bytes());
    }
    // changes whenever what is shown does (for the shadow maps kept)
    uint64_t streamVersion() const
    {
        return m_streamVersion;
    }
    // why the moving things are not drawn, if they could not be
    const std::string &movingError() const
    {
        return m_movingError;
    }
    // The next frame's camera, as OpenGL's matrices give it: projection x
    // view (world to OpenGL clip space; record() makes it Vulkan's and
    // culls the chunks with it), and the lights.
    void set(const float glViewProjection[16], const BlockMesh::Lights &lights);
    void record(VkCommandBuffer commands, int frame, VkExtent2D extent) override;
    // The blocks' depth into one of the sun's shadow maps.
    int recordShadow(VkCommandBuffer commands, int frame,
                     const VulkanSun::ShadowPass &pass) override;
    // ADR 0037: the blocks (the leaves' holes in a table) and the plants
    // as shapes rays are traced through, once for each upload(); what
    // moves, setMoving(), as one shape made again every frame.
    bool makeRays(VulkanRays &rays, std::string &error) override;
    bool raysReady(bool wait, std::string &error) override;
    void addRays(VulkanRays &rays, VkCommandBuffer commands, int frame) override;
    // The blocks and plants into one of the sea's pictures.
    void readyScene(VkFormat colorFormat, VkFormat depthFormat) override;
    void recordMotion(const VulkanDlss::Motion &motion) override;
    // Other things move from now on: this frame's have no frame before.
    void forgetMotion()
    {
        m_motionSequence = 0;
    }
    int recordScene(VkCommandBuffer commands, int frame, const VulkanSea::ScenePass &pass) override;
    // The water on land, with the sea's pipeline bound (step 8e).
    // (only when some chunk's water box is in view)
    bool hasLandWater(const float glClip[16]) const override;
    bool roundLandWater(const float eye[3]) const override;
    int recordLandWater(VkCommandBuffer commands, const float glClip[16]) override;
    // The glass (and the water) blended over the picture (step 9c).
    int recordSeeThrough(VkCommandBuffer commands, int frame, const VulkanSea::ScenePass &pass,
                         bool withWater) override;
    // Step 10e: the glass and the water on land straight into the window
    // (no sea's pictures: Water, Bloom and SSAO off), blended over
    // everything drawn before them, as TrainView draws them last
    // (LandWorld::drawWater). An overlay of its own, to give after every
    // solid one (the ride's too); it draws with this frame's numbers, so
    // after record() in the same frame. Lit as record() lit the rest.
    VulkanRenderer::Overlay &seeThrough()
    {
        return m_windowSeeThrough;
    }
    // ... its draws in the last frame (the depth's and the colour's)
    int windowSeeThroughDraws() const
    {
        return m_windowSeeThroughDraws;
    }
    // Lets everything go (waits for the card first). Safe to call twice.
    void stop();

    // For the checks and the preview's numbers: the last record()'s.
    int chunksDrawn() const
    {
        return m_chunksDrawn;
    }
    int chunkCount() const
    {
        return static_cast<int>(m_chunks.size());
    }
    int drawCalls() const
    {
        return m_drawCalls;
    }
    // ... of them of a special material (step 10c: tagged, Materials::tag())
    int materialDraws() const
    {
        return m_materialDraws;
    }
    // ... of them with the solid pipeline (step 10l: no cut-out, backs
    // culled where asked)
    int solidDraws() const
    {
        return m_solidDraws;
    }
    size_t vertexBytes() const
    {
        return m_vertexBytes;
    }

  private:
    bool makeTextures(std::vector<Picture> pictures, std::string &error);
    bool uploadPictures(std::vector<Picture> pictures, std::string &error);
    void writeTextureSet(size_t t);
    bool makeLayouts(std::string &error);
    bool makePipeline(VkFormat colorFormat, std::string &error); // and the sun's
    bool makeShadowPipeline(std::string &error);
    // the see-through blocks' two pipelines from a solid one's setup
    bool makeSeeThroughPipelines(VulkanResources::PipelineSetup setup, VkPipeline &depth,
                                 VkPipeline &colour, std::string &error);
    // the sun's pipeline again, for the sea's HDR pictures
    bool makeHdrPipeline(VkFormat colorFormat, VkFormat depthFormat, std::string &error);
    void dropWorld();
    // Binds the pipeline, this frame's and pass's sets and the vertices;
    // false, with nothing bound, when there are none.
    bool begin(VkCommandBuffer commands, int frame, int pass, VkPipeline pipeline, bool sunLit,
               VkExtent2D extent);
    // The see-through draws `glClip` sees (the glass, and with `withWater`
    // the water) into m_draws, sorted as drawChunks' are; false if none.
    bool gatherSeeThrough(const float glClip[16], bool withWater);
    // The see-through draws gathered (m_draws), once.
    int replaySeeThrough(VkCommandBuffer commands);
    // Step 10e: seeThrough()'s drawing.
    void recordWindowSeeThrough(VkCommandBuffer commands, int frame, VkExtent2D extent);
    class WindowSeeThrough : public VulkanRenderer::Overlay
    {
      public:
        explicit WindowSeeThrough(VulkanTerrain &terrain) : m_terrain(terrain)
        {
        }
        void record(VkCommandBuffer commands, int frame, VkExtent2D extent) override
        {
            m_terrain.recordWindowSeeThrough(commands, frame, extent);
        }

      private:
        VulkanTerrain &m_terrain;
    };
    void pushMaterial(VkCommandBuffer commands, float material, float fade, float &pushedMaterial,
                      float &pushedFade) const;
    // Step 10l: the pipelines drawChunks() changes between, and which way
    // round the front of a face is for the pass's Vulkan clip space.
    struct Pipelines
    {
        float clipBelowY = -1e9f;
        float mipBias = 0;
        VkPipeline cutout = VK_NULL_HANDLE; // bound by begin(): with the discards
        VkPipeline solid = VK_NULL_HANDLE;  // none: the cut-out one for all
        VkFrontFace front = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        bool sunLit = true; // the sun's shaders, which know the pattern of a Fade
    };
    static VkFrontFace frontOf(const float clip[16]);
    // The chunks `glClip` sees, the blocks and then the plants; the
    // blocks of a solid texture with `pipelines.solid` (step 10l).
    void drawChunks(VkCommandBuffer commands, const float glClip[16], const Pipelines &pipelines);
    VulkanResources::PipelineSetup::Stencil m_stencil =
        VulkanResources::PipelineSetup::Stencil::Object; // setFloor()
    // the vertex buffer a frame in flight reads (step 10b: the moving
    // things', written for it first); VK_NULL_HANDLE for none
    VkBuffer vertexBuffer(int frame);
    void dropMoving(); // (with the card idle)

    using FrameData = VulkanResources::FrameData; // blocks.vert's Frame block
    struct Texture
    {
        VulkanResources::Image image;
        VkDescriptorSet set = VK_NULL_HANDLE; // set 1: this image and its sampler
    };
    // A texture's vertices in the big buffer.
    struct Range
    {
        unsigned int texture;         // LandTextures number
        int first;                    // the first vertex, counted from the buffer's start
        int count;                    // a multiple of 4: quads
        float material;               // Materials::tag() (step 10c), BlockMesh::Range's
        bool fullAlpha = false;       // solids: no vertex asks for the alpha test
        float lo[3] = {}, hi[3] = {}; // streamed solids and plants
    };
    struct Chunk
    {
        float lo[3], hi[3];
        // the water's own box (BlockMesh::bounds), when it has water
        float waterLo[3] = {}, waterHi[3] = {};
        std::vector<Range> solid, plant, water, glass;
        // round its plants, where they are kept for rays (ADR 0037)
        float plantLo[3] = {}, plantHi[3] = {};
        bool sways = false; // some of them do
        // showPieces(): drawn; one of those the map is covered with (not
        // one that is leaving); see pieceCasts()
        bool shown = true, covers = true, casts = true;
        float fade = 1.0f; // see pieceFade()
        // for the shader, 0 when all of it is drawn: 1 + the share of the
        // pattern the leaving pieces keep, minus that for those that take
        // the rest. Both of a pair have the very same number.
        float pattern = 0.0f;
        bool paired = false; // while changing: the rays can meet either level
    };
    // Beside VulkanRays::Mask, what rays from the pixels of a piece that is
    // changing places meet of the land: the pieces drawn in the same part of
    // the pattern (pattern above 0, below 0), and all that are not changing.
    // (crossFade.glsl's)
    static constexpr uint32_t kRaysKept = 32, kRaysRest = 64;
    // Pieces changing places over the same ground.
    struct Fade
    {
        std::vector<int> from, to;
        float left = 1.0f;   // the share of the pixels `from` still has
        bool turned = false; // gone back half way: `from` has the other part of the pattern
    };
    static void settle(Chunk &chunk, bool shown);
    void dress(const Fade &fade);
    bool stillWhole(const Fade &fade) const;
    bool traceable(const std::vector<int> &numbers) const;
    // a chunk's ranges, counted from `base` in the vertex buffer
    static bool chunkOf(const LandWorld::PackedChunk &packed, int base, int &longest, Chunk &chunk,
                        std::string &error);
    struct Draw
    {
        unsigned int texture;
        int first, count;
        float material;
        bool fullAlpha = false; // Range's
        float pattern = 0.0f;   // Chunk's
    };

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    PerfStage m_part = PerfStage::Land; // (F3: setPart)
    bool m_ride = false;                // (setRide)

    std::vector<Texture> m_textures;
    std::vector<VkSampler *> m_samplers; // each texture's: one of the three below
    VkSampler m_repeat = VK_NULL_HANDLE; // wraps both ways
    VkSampler m_clampT = VK_NULL_HANDLE; // side textures: top row stays on top
    VkSampler m_clamp = VK_NULL_HANDLE;  // the skins (step 10b): neither way

    VulkanDrawSets m_sets;                            // sets 0 to 2 and the pipeline layout
    VkPipeline m_pipeline = VK_NULL_HANDLE;           // the fixed lights (blocks.*)
    VkPipeline m_sunPipeline = VK_NULL_HANDLE;        // the sun (blocksSun.vert, sun.frag)
    VkPipeline m_opaqueShadow = VK_NULL_HANDLE;       // fully covered blocks: position only
    VkPipeline m_shadowPipeline = VK_NULL_HANDLE;     // into a shadow map (shadowBlocks.*)
    VkPipeline m_depthSolidPipeline = VK_NULL_HANDLE; // the camera's depth, backs left out
    VkPipeline m_hdrPipeline = VK_NULL_HANDLE;        // the sun's, into the sea's pictures
    // Step 10l: the same three for the textures with no cut-out (ADR 0028:
    // no discard, ADR 0029: backs culled with m_cullSolidBacks); none
    // where they would be the same as the ones above
    VkPipeline m_solidPipeline = VK_NULL_HANDLE, m_sunSolidPipeline = VK_NULL_HANDLE;
    VkPipeline m_hdrSolidPipeline = VK_NULL_HANDLE;
    bool m_cullSolidBacks = false;
    std::vector<bool> m_solid; // each texture's: PixelArt::solid()
    // step 9c: the see-through blocks' depth, then their colour blended
    VkPipeline m_seeDepthPipeline = VK_NULL_HANDLE;
    VkPipeline m_seeColourPipeline = VK_NULL_HANDLE;
    // step 10e: the same two into the window, lit by the sun or by the
    // fixed lights (blocks.frag: without its alpha test, as OpenGL's
    // fixed pipeline draws them)
    VkPipeline m_windowSeeDepth = VK_NULL_HANDLE, m_windowSeeColour = VK_NULL_HANDLE;
    VkPipeline m_basicSeeDepth = VK_NULL_HANDLE, m_basicSeeColour = VK_NULL_HANDLE;
    WindowSeeThrough m_windowSeeThrough{*this};
    bool m_recorded[VulkanRenderer::kMaxFramesInFlight] = {}; // record() wrote the frame's numbers
    bool m_windowSunLit = false;                              // ... and lit it by the sun
    int m_windowSeeThroughDraws = 0;
    VkFormat m_pipelineFormat = VK_FORMAT_UNDEFINED;
    VkFormat m_hdrFormat = VK_FORMAT_UNDEFINED;
    VulkanSun *m_sun = nullptr;

    VkBuffer m_vertexBuffer = VK_NULL_HANDLE; // every chunk's vertices, on the card
    VkDeviceMemory m_vertexMemory = VK_NULL_HANDLE;
    VkBuffer m_indexBuffer = VK_NULL_HANDLE; // 0 1 2 0 2 3, 4 5 6 4 6 7, ...
    VkDeviceMemory m_indexMemory = VK_NULL_HANDLE;
    size_t m_vertexBytes = 0;
    int m_indexQuads = 0; // quads the index buffer reaches (setMoving's)
    std::vector<Chunk> m_chunks;
    bool m_hasWater = false; // some chunk has water's faces
    bool m_hasGlass = false; // ... glass's (step 9c)

    float m_glViewProjection[16] = {};
    FrameData m_next = {};
    // ADR 0037: every quad a ray can hit: two words each for the shader (its
    // first vertex, VulkanRays::quadWord()) and six indices, the solid
    // blocks' first, then the leaves', then the plants'; `ends` counts the
    // quads up to the end of each.
    void rayQuads(std::vector<uint32_t> &quads, std::vector<uint32_t> &indices,
                  uint32_t ends[3]) const;
    void addMovingRays(VulkanRays &rays, VkCommandBuffer commands, int frame);
    // what makeRays() made, the textures' holes as bits
    // (VulkanRays::holes), and which light shaders the pipelines are of
    void dropRays();
    VulkanRays *m_rays = nullptr;
    VulkanRays::Shape m_blockShape;
    const std::unique_ptr<VulkanPlantRays> m_plantRays = std::make_unique<VulkanPlantRays>();
    VulkanRays::Moving m_movingShape, m_gardenShape;
    std::vector<uint32_t> m_movingQuads, m_movingIndices;
    // ... and its tables, for each frame in flight: the quads, then the
    // triangles' indices, then space for plantSway.comp's bent corners
    struct MovingTable
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        size_t capacity = 0; // bytes
    };
    MovingTable m_movingTables[VulkanRenderer::kMaxFramesInFlight];
    VulkanRays::Object m_blockObject, m_plantObject;
    VkBuffer m_quadBuffer = VK_NULL_HANDLE, m_holeBuffer = VK_NULL_HANDLE;
    VkDeviceMemory m_quadMemory = VK_NULL_HANDLE, m_holeMemory = VK_NULL_HANDLE;
    std::vector<uint32_t> m_holes;
    bool m_raysMade = false;
    bool m_windowRays = false, m_hdrRays = false;
    bool raysOn() const
    {
        return m_sun && m_sun->raysOn();
    }

    std::vector<const Chunk *> m_visible; // kept between frames, so their memory is too
    std::vector<Draw> m_draws;
    int m_chunksDrawn = 0;
    int m_drawCalls = 0;
    int m_materialDraws = 0;
    int m_solidDraws = 0;

    // Step 10b: the moving things, in place of an island
    struct MovingBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        size_t capacity = 0;  // bytes
        uint64_t version = 0; // which setMoving() it holds
    };
    bool m_moving = false;

    // ADR 0045: the stream's buffer (m_vertexBuffer) in spans, and what is
    // copied into it from the frame's staging buffer
    struct Span
    {
        size_t first = 0, count = 0;
    };
    struct Staging
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
    };
    // ADR 0045: where in the piece the rays' quads are, all counted in the
    // stream's table of quads (vertex / 4)
    struct PieceRays
    {
        uint32_t first = 0;              // the solid blocks'
        uint32_t opaque = 0, cutout = 0; // ... those without holes, then with
        uint32_t plantFirst = 0, plantCount = 0;
        uint64_t stamp = 0; // which putPiece() it is of
        int pictures = 0;   // ... and which pictures the holes were of
        bool built = false; // its shape was
    };
    bool makeStreamRays(VulkanRays &rays, std::string &error);
    void addStreamRays(VulkanRays &rays, VkCommandBuffer commands);
    void recordShapes(VkCommandBuffer commands);
    void buildShapes(VkCommandBuffer commands);
    bool takeSpan(size_t count, size_t &first);
    void giveSpan(const Span &span);
    void copyBatch(VkCommandBuffer commands, VkBuffer staging);
    void dropStream(); // (with the card idle)
    bool m_streaming = false;
    float m_crossFadeSeconds = kCrossFadeSeconds;
    std::vector<Fade> m_fades;
    int m_fadingCount = 0; // the pieces in them
    uint64_t m_fadeStamp = 0;
    size_t m_streamUsed = 0;
    uint64_t m_streamVersion = 0;
    std::vector<Span> m_free;       // in order, none touching the next
    std::vector<Span> m_pieceSpans; // each piece's
    std::vector<int> m_holds;       // one-based index into m_residents, zero when absent
    std::vector<int> m_residents;
    std::vector<int> m_selected;        // indices into m_chunks, dense even in a sparse stream
    std::vector<unsigned char> m_marks; // showPieces()'s, all 0 between two
    float m_glow[8] = {1, 1, 1, 1, 1, 1, 1, 0};
    // let go of, but frames in flight may still read them
    std::vector<Span> m_leaving[VulkanRenderer::kMaxFramesInFlight + 1];
    size_t m_leavingNow = 0;
    // Slot kMaxFramesInFlight is always writable. Swap with a completed
    // frame's slot on submission so a vertex is copied by the CPU only once.
    Staging m_staging[VulkanRenderer::kMaxFramesInFlight + 1];
    size_t m_waiting = 0;
    std::vector<VkBufferCopy> m_copies; // from it into the buffer
    std::vector<PieceRays> m_pieceRays;
    // the pieces' shapes, by number (these and m_plantRays not in place: a
    // test has three terrains on its stack)
    const std::unique_ptr<VulkanRays::Store> m_store = std::make_unique<VulkanRays::Store>();
    // two words for every four vertices of the buffer (VulkanRays::quadWord())
    VkBuffer m_streamQuads = VK_NULL_HANDLE;
    VkDeviceMemory m_streamQuadMemory = VK_NULL_HANDLE;
    VkDeviceAddress m_streamAddress = 0, m_streamQuadAddress = 0, m_indexAddress = 0;
    std::vector<VulkanRays::Store::Order> m_orders;
    std::vector<VulkanPlantRays::Piece> m_plantPieces;
    std::string m_streamRayError;
    uint64_t m_stamp = 0;
    int m_pictureVersion = 0, m_streamShapes = 0, m_ridePieces = 1 << 30;
    int m_raysUnasked = 0;       // frames since makeRays() last asked for them
    bool m_raysCaughtUp = false; // all that was shown when they were asked for
    std::vector<BlockMesh::PackedVertex> m_movingVertices; // the last setMoving()'s
    // CPU history, independent of which frame-in-flight buffer is reused.
    std::vector<BlockMesh::PackedVertex> m_previousMoving;
    std::vector<Range> m_previousRanges;
    bool m_keepMoving = false;
    uint64_t m_motionSequence = 0;
    float m_previousSeconds = 0;
    uint64_t m_movingVersion = 0;
    MovingBuffer m_movingBuffers[VulkanRenderer::kMaxFramesInFlight];
    std::string m_movingError;
};
