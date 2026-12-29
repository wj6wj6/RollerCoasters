/************************************************************************
     File:        VulkanRide.h

     Comment:     Step 6 of the move to Vulkan (docs/adr/0022): the track
                  (sleepers, plates, rails) and the train (carts, furnace,
                  riders) drawn with Vulkan, from the same data OpenGL
                  draws them from (TrackMesh, TrainModel::parts) and lit
                  with the same sums (BlockMesh::Lights) as OpenGL lights
                  them with Lighting off. What it adds to step 5's:

                    push constants   each part of the train (a cart, a
                                     rider's arm) brings its own matrix and
                                     colour, 96 bytes recorded straight
                                     into the command buffer: moving the
                                     train changes no buffer at all
                    shared vertices  the train's shapes go onto the card
                                     once; every cart and rider draws a
                                     range of them with its own matrix
                    a changing mesh  the track's mesh is uploaded again when
                                     it changes (a control point moved),
                                     after the card is done with the old one
                    triangles        the rails' GL_QUAD_STRIP and the
                                     sleepers' GL_QUADS as one index list
                                     (TrackMesh::triangles)

                  Use: start() after VulkanRenderer::start(); setTrack()
                  when the track's mesh changes; set() and setTrain() each
                  frame; pass it to drawFrame() after the terrain; stop()
                  before VulkanRenderer::stop(). Texture packs are a
                  later step.

                  Step 7: given the sun (VulkanSun), lit by it at each
                  pixel (modelsSun.vert, sun.frag; the furnace glows), and
                  drawn into its shadow maps (recordShadow).

*************************************************************************/
#pragma once

#include "BlockMesh.h"
#include "TrackRenderer.H"
#include "TrackSpans.h"
#include "TrainModel.h"
#include "VulkanDrawSets.h"
#include "VulkanRenderer.h"
#include "VulkanResources.h"
#include "VulkanSea.h"
#include "VulkanSun.h"

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

class VulkanRide : public VulkanRenderer::Overlay,
                   public VulkanSun::Caster,
                   public VulkanSea::Drawer
{
  public:
    VulkanRide() = default;
    ~VulkanRide();
    VulkanRide(const VulkanRide &) = delete;
    VulkanRide &operator=(const VulkanRide &) = delete;

    // Step 10i: the track's pictures (trackPictures(): a texture pack's);
    // either empty: the built-in one.
    struct TrackPictures
    {
        std::vector<unsigned char> wood, iron, gravel;
    };
    // The pictures (the track's, the train's: TrainModel::pictures()),
    // the layouts, the pipeline and the train's shapes. With the sun (step
    // 7, started first): also lit by it while it is on, and casting
    // shadows into its maps.
    bool start(VulkanRenderer &renderer, std::string &error, VulkanSun *sun = nullptr,
               TrackPictures track = {});
    // Step 10i: the track's pictures again, and the train's (a texture
    // pack chosen while playing: TrainModel::setTexturePack() first); the
    // card finishes with the old ones first. False (and why) if they could
    // not go onto the card: the caller stops drawing with it then.
    bool setPictures(TrackPictures track, std::string &error);
    // The track's mesh onto the card, replacing the one before (waits for
    // the card to finish with it). An empty mesh: no track.
    bool setTrack(const TrackMesh &mesh, std::string &error);
    // ADR 0045: rails beside the track, each its own mesh on the card. Only
    // those that were not there before are worked out and copied, and the
    // card is not waited for: those left out go once no frame draws them.
    bool setSidings(const std::vector<std::vector<ControlPoint>> &sidings, TrackSplineType spline,
                    bool adaptive, std::string &error);
    // Before the first shadow pass. The frame slot's fence has signalled.
    void recordSidingCopies(VkCommandBuffer commands, int frame);
    int sidingSamples(bool uniform) const; // as TrackMesh's, over them all
    void setShow(float show)
    {
        m_ranges = m_opening.ranges(show);
    }
    bool hasTrack() const
    {
        return m_trackIndices > 0 || !m_sidings.empty();
    }
    // Step 10g: whether the track is drawn this frame (kept on the card
    // either way); off while the ride is hidden but the control points show.
    void showTrack(bool shown)
    {
        m_trackShown = shown;
    }
    // The train's parts for the next frame (TrainModel::parts); empty: no train.
    void setTrain(const std::vector<TrainModel::Part> &parts);
    // Step 10g: the control points for the next frame (ControlPointShape::
    // parts, `first` counting in ControlPointShape::vertices()), drawn
    // after the train, lit as it is, casting no shadow (OpenGL's drawStuff()
    // leaves them out of its shadow pass); empty: none.
    void setPoints(const std::vector<TrainModel::Part> &points);
    bool hasPoints() const
    {
        return !m_points.empty();
    }
    // Step 10h, Lighting off (ClassicFrame.h): two overlays of their own,
    // each to give where TrainView draws it. horizon(): the Fly camera's
    // green floor out to the horizon, first of all, before the island.
    // planarShadows(): the track and the train squashed onto y = 0 in
    // half-see-through black where the floor (VulkanTerrain::setFloor) was
    // drawn last, after everything solid and see-through, before the
    // interface. Both one colour (flat.frag), with this frame's camera
    // (set()); the shadows need the window's stencil (else nothing).
    VulkanRenderer::Overlay &horizon()
    {
        return m_horizonOverlay;
    }
    VulkanRenderer::Overlay &planarShadows()
    {
        return m_shadowOverlay;
    }
    // ADR 0032, Lighting: Classic with Water: the sea's surface, a see-
    // through plane at `level` out to the horizon in ClassicFrame's colour,
    // after everything solid and see-through (depth tested, not written;
    // no planar shadow on it), over the sea floor drawn with the fixed lights.
    VulkanRenderer::Overlay &classicSea(float level)
    {
        m_seaLevel = level;
        return m_seaOverlay;
    }
    // Phase 3e of the Video Settings, Lighting: Classic: the rain's
    // streaks (ClassicFrame::rainLines(), two points each, world
    // coordinates) as lines a pixel wide in ClassicFrame's colour,
    // blended, depth tested and not written, last of all.
    VulkanRenderer::Overlay &classicRain(const std::vector<float> &lines)
    {
        m_rainLines = &lines;
        return m_rainOverlay;
    }
    // ... the streaks it drew in the last frame
    int classicRainDrawn() const
    {
        return m_rainDrawn;
    }
    // ... their draws in the last frame (none if not given since set())
    int horizonDraws() const
    {
        return m_horizonDraws;
    }
    int classicSeaDraws() const
    {
        return m_seaDraws;
    }
    int planarShadowDraws() const
    {
        return m_planarDraws;
    }
    // The next frame's camera, as OpenGL's matrices give it (projection x
    // view), and the lights.
    void set(const float glViewProjection[16], const BlockMesh::Lights &lights);
    void record(VkCommandBuffer commands, int frame, VkExtent2D extent) override;
    // The track's and the train's depth into one of the sun's shadow maps.
    int recordShadow(VkCommandBuffer commands, int frame,
                     const VulkanSun::ShadowPass &pass) override;
    // ADR 0037: the track as one shape rays are traced through (once for
    // each setTrack()), and each different part of the train as one, standing
    // where its matrix puts it this frame.
    bool makeRays(VulkanRays &rays, std::string &error) override;
    void addRays(VulkanRays &rays, VkCommandBuffer commands, int frame) override;
    // Step 8a: the track and the train into one of the sea's pictures.
    void readyScene(VkFormat colorFormat, VkFormat depthFormat) override;
    void recordMotion(const VulkanDlss::Motion &motion) override;
    int recordScene(VkCommandBuffer commands, int frame, const VulkanSea::ScenePass &pass) override;
    // Lets everything go (waits for the card first). Safe to call twice.
    void stop();

    // For the checks and the preview's numbers: the last record()'s.
    int trackDraws() const
    {
        return m_trackDraws;
    }
    int drawCalls() const
    {
        return m_drawCalls;
    }
    // ... of them of a special material (step 10c: the rails' steel, the
    // carts' iron)
    int materialDraws() const
    {
        return m_materialDraws;
    }

  private:
    bool drawsTrack() const
    {
        return hasTrack() && m_trackShown;
    }
    bool makeTextures(TrackPictures track, std::string &error);
    bool uploadPictures(TrackPictures track, std::string &error);
    VkDescriptorImageInfo pictureOf(size_t t) const; // texture t and its sampler
    void writeTextureSet(size_t t);
    bool makeLayouts(std::string &error);
    bool makePipeline(VkFormat colorFormat, std::string &error); // and the sun's
    void windowPipelines(); // makePipeline() again when the window's format changes
    bool makeShadowPipeline(std::string &error);
    // the sun's pipeline again, for the sea's HDR pictures
    bool makeHdrPipeline(VkFormat colorFormat, VkFormat depthFormat, std::string &error);
    // The track and the train, with this frame's and pass's sets bound.
    void draw(VkCommandBuffer commands, int frame, int pass, VkPipeline pipeline, bool sunLit,
              VkExtent2D extent, const float *glClip = nullptr, float mipBias = 0);
    std::vector<TrackSpans::Span> m_spans;
    int drawSpans(VkCommandBuffer commands, const std::vector<TrackSpans::Span> &spans,
                  const float *glClip, uint32_t first, uint32_t end) const;
    // The sidings: their wood, their iron, their ballast or all of it, with
    // everything but their buffers bound.
    enum class Of
    {
        Wood,
        Iron,
        Gravel,
        All
    };
    int drawSidings(VkCommandBuffer commands, const float *glClip, Of of) const;
    struct Siding
    {
        std::vector<Pnt3f> points; // what it was worked out from
        TrackSplineType spline = TRACK_SPLINE_LINEAR;
        bool adaptive = true;
        VkBuffer vertices = VK_NULL_HANDLE;
        VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
        // One transfer for both arrays. Only the index binding has an offset.
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        VkDeviceSize indexOffset = 0;
        int copiedIn = -1;
        uint32_t indices = 0, wood = 0, gravel = 0; // where the ballast's start
        std::vector<TrackSpans::Span> spans;
        int samples = 0, uniform = 0;
        int frames = 0;  // left out: how many more may still draw it
        int shapes = -1; // for rays: the first of its numbers in m_sidingShapes
    };
    // Its wood, its iron (and its ballast) for rays: a shape each, built in
    // the frame's commands after its vertices are there.
    static constexpr int kSidingParts = 3, kSidingsTraced = 1024;
    struct SidingPart
    {
        uint32_t first, end; // of its indices
        int picture;
        float material;
    };
    static std::array<SidingPart, kSidingParts> partsOf(const Siding &siding);
    void buildSidingShapes(VkCommandBuffer commands);
    VulkanRays::Store m_sidingShapes;
    std::vector<int> m_sidingNumbers; // free ones
    bool makeSiding(const std::vector<ControlPoint> &points, Siding &siding, std::string &error);
    void dropSiding(Siding &siding);
    std::vector<Siding> m_sidings, m_leftOut;
    bool makeTrain(std::string &error);
    void dropTrack();
    // Step 10h: horizon()'s and planarShadows()' drawing; ADR 0032 classicSea()'s.
    void recordHorizon(VkCommandBuffer commands, VkExtent2D extent, bool sea = false);
    void recordPlanarShadows(VkCommandBuffer commands, VkExtent2D extent);
    void recordRain(VkCommandBuffer commands, int frame, VkExtent2D extent); // phase 3e
    class Flat : public VulkanRenderer::Overlay
    {
      public:
        enum class Kind
        {
            Horizon,
            Shadows,
            Sea,
            Rain
        };
        Flat(VulkanRide &ride, Kind kind) : m_ride(ride), m_kind(kind)
        {
        }
        void record(VkCommandBuffer commands, int frame, VkExtent2D extent) override
        {
            if (m_kind == Kind::Shadows)
                m_ride.recordPlanarShadows(commands, extent);
            else if (m_kind == Kind::Rain)
                m_ride.recordRain(commands, frame, extent);
            else
                m_ride.recordHorizon(commands, extent, m_kind == Kind::Sea);
        }

      private:
        VulkanRide &m_ride;
        Kind m_kind;
    };

    // models.vert's push constants: 64 + 16 + 16 + 16 bytes, under the 128
    // every Vulkan card takes.
    struct PartConstants
    {
        float model[16];
        float colour[4];
        float options[4]; // x: see-through layer; y: glow, z: warm light, w: material
                          // (Materials::tag(), step 10c) (the sun's shader)
        float light[4];   // x: the sky light where its car is (Part::sky, step 10h)
    };
    TrackOpening m_opening;
    std::vector<TrackOpening::Range> m_ranges;
    int recordOpening(VkCommandBuffer commands, PartConstants constants, const float *clip);
    struct Texture
    {
        VulkanResources::Image image;
        VkDescriptorSet set = VK_NULL_HANDLE; // set 1: this image and its sampler
    };
    // m_textures' order: a white one (a part with no picture), the wood,
    // the iron, the ballast, then TrainModel::pictures().
    static const int kWhite = 0, kWood = 1, kIron = 2, kGravel = 3, kTrainPictures = 4;
    static bool isTrack(int texture)
    {
        return texture == kWood || texture == kIron || texture == kGravel;
    }

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;

    std::vector<Texture> m_textures;
    VkSampler m_repeat = VK_NULL_HANDLE; // the track's: wrapping, mip levels
    VkSampler m_clamp = VK_NULL_HANDLE;  // the train's: one level, clamped

    VulkanDrawSets m_sets;                        // sets 0 to 2 and the pipeline layout
    VkPipeline m_pipeline = VK_NULL_HANDLE;       // the fixed lights (models.*)
    VkPipeline m_sunPipeline = VK_NULL_HANDLE;    // the sun (modelsSun.vert, sun.frag)
    VkPipeline m_shadowPipeline = VK_NULL_HANDLE; // into a shadow map (shadowModels.vert)
    VkPipeline m_hdrPipeline = VK_NULL_HANDLE;    // the sun's, into the sea's pictures
    // step 10h, one colour into the window (shadowModels.vert, flat.frag):
    VkPipeline m_horizonPipeline = VK_NULL_HANDLE; // no depth, nothing blended
    VkPipeline m_planarPipeline = VK_NULL_HANDLE;  // no depth, blended, the stencil's 1s
    VkPipeline m_seaPipeline = VK_NULL_HANDLE;     // depth tested not written, blended (ADR 0032)
    VkPipeline m_rainPipeline = VK_NULL_HANDLE;    // ... as lines (phase 3e)
    VkFormat m_pipelineFormat = VK_FORMAT_UNDEFINED;
    VkFormat m_hdrFormat = VK_FORMAT_UNDEFINED;
    VulkanSun *m_sun = nullptr;

    // the track: its vertices and triangles, wood first, ballast last (from
    // m_gravelFirst on; none of a light one)
    VkBuffer m_trackVertices = VK_NULL_HANDLE, m_trackIndexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory m_trackVertexMemory = VK_NULL_HANDLE, m_trackIndexMemory = VK_NULL_HANDLE;
    uint32_t m_trackIndices = 0, m_woodIndices = 0, m_gravelFirst = 0;
    // the train: every part's shapes, and 0 1 2 0 2 3, 4 5 6 4 6 7, ...
    VkBuffer m_trainVertices = VK_NULL_HANDLE, m_trainIndexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory m_trainVertexMemory = VK_NULL_HANDLE, m_trainIndexMemory = VK_NULL_HANDLE;
    int m_longestPart = 0; // vertices; the quad indices cover this many

    // ADR 0037: the shapes for rays (a part's by its first vertex and
    // their number), and which light shader the pipelines are of
    bool castsRays(const TrainModel::Part &part) const;
    VulkanRays *m_rays = nullptr;
    VulkanRays::Shape m_woodShape, m_ironShape,
        m_gravelShape; // the track's sleepers, rails, ballast
    std::map<std::pair<int, int>, VulkanRays::Shape> m_partShapes;
    int m_trackVertexCount = 0;
    bool m_windowRays = false, m_hdrRays = false;
    bool raysOn() const
    {
        return m_sun && m_sun->raysOn();
    }

    VulkanResources::FrameData m_next = {};
    uint64_t m_motionSequence = 0;
    std::vector<TrainModel::Part> m_parts, m_previousParts;
    std::vector<TrainModel::Part> m_points; // the control points (setPoints)
    int m_pointsFirst = 0;                  // where their shape starts in the train's vertex buffer
    int m_horizonFirst = 0;                 // ... and the horizon's quad (step 10h)
    Flat m_horizonOverlay{*this, Flat::Kind::Horizon};
    Flat m_shadowOverlay{*this, Flat::Kind::Shadows};
    Flat m_seaOverlay{*this, Flat::Kind::Sea};
    Flat m_rainOverlay{*this, Flat::Kind::Rain};
    // phase 3e: classicRain()'s lines, and for each frame in flight a
    // buffer they are copied into (kept mapped, SeaPlan::kRainStreaks lines)
    const std::vector<float> *m_rainLines = nullptr;
    struct RainBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
    };
    RainBuffer m_rainBuffers[VulkanRenderer::kMaxFramesInFlight];
    int m_rainDrawn = 0;
    float m_seaLevel = 0.0f; // classicSea()'s
    int m_horizonDraws = 0, m_planarDraws = 0, m_seaDraws = 0;
    bool m_trackShown = true; // showTrack()
    int m_drawCalls = 0;
    int m_trackDraws = 0;
    int m_materialDraws = 0;
};
