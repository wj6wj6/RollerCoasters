/************************************************************************
     File:        VulkanScene.h

     Comment:     The world as Vulkan draws it (docs/adr/0022, step 10f):
                  the block island and what moves on it, the track on its
                  trestles and the train, the sun and its shadow maps, the
                  sea with its floor and life, and the effects after the
                  scene, each its own Vulkan piece (VulkanTerrain,
                  VulkanRide, VulkanSun, VulkanSea, VulkanSeaLife) started,
                  fed and ordered here.

                  Steps 5 to 10e put these pieces into the preview's
                  window one by one; this gathers what the preview did
                  with them, so that the program's own window can draw
                  the same world: it owns the pieces and builds the island
                  (and, once the sea is first shown, the sea floor) on
                  threads, a little each frame; each frame it is given
                  the camera and the settings (Frame) and gives back what
                  the renderer draws, in TrainView's order.

                  The window, the interface, the keys and the camera stay
                  with whoever shows it (VulkanPreview).

*************************************************************************/
#pragma once

#include "RenderPlan.h"
#include "Archipelago.h"
#include "EraLayer.h"
#include "LandWorld.h"
#include "Materials.h"
#include "OceanWorld.h"
#include "SunLight.h"
#include "Track.H"
#include "TrainModel.h"
#include "StillPicture.h"
#include "VulkanRenderer.h"
#include "VulkanRide.h"
#include "VulkanSea.h"
#include "VulkanSeaLife.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"
#include "WaterWaves.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

class VulkanScene
{
  public:
    // What the scene has, chosen once (the preview's Settings).
    struct Setup
    {
        bool island = true;   // build and draw the block island (and what moves on it)
        bool ride = true;     // a track and a train (setTrack gives the track)
        bool seaFloor = true; // with the sea: the sea floor and its life
        // Step 10f, for the program's window: the level editor's flat
        // island rather than the scenery, and the island's blocks kept
        // after they are on the card (setTrack() stands a new track on the
        // scenery's trestles from them, as TrainView's LandWorld keeps them).
        bool flat = false;
        bool keepWorld = false;
        // ADR 0045: the islands of Light the Archipelago in one sea, drawn
        // in pieces round the camera, in place of the one island
        bool archipelago = false;
        // Video Settings > Shadows (RenderPlan::shadows): the sun's maps'
        // sizes to start with (Frame's change them later)
        int shadowFineSize = 2048;
        int shadowFarSize = 4096;
        // Step 10i: the texture pack whose pictures the island, the
        // trestles, what moves, the sea floor and the track are given
        // (nullptr: the built-in ones); setTexturePack() changes it.
        std::shared_ptr<const TexturePack::Pack> pack;
    };

    // This frame's camera and settings.
    struct Frame
    {
        float projection[16] = {}; // OpenGL's matrices (MatrixMath), as TrainView makes them
        float view[16] = {};
        float eye[3] = {};  // where the camera is
        float look[3] = {}; // ... and which way it looks
        int pixelWidth = 0, pixelHeight = 0;
        float hour = 12.0f; // the time of day
        float show = -1;
        float seconds = 0.0f; // the run's clock: the waves, the clouds, what moves
        bool sun = true;      // Lighting: Sun (else Basic, the fixed lights)
        bool water = true;    // World > Water (ADR 0032: with the fixed lights too, plainer)
        WaveModel waves = WaveModel::Gerstner;
        bool skyMapped = false; // World > Reflect: Sky
        bool bloom = true;
        bool godRays = true; // Video Settings > God Rays (ADR 0032)
        bool ssao = true;
        // Video Settings > Shadows (RenderPlan::shadows): the sun's maps'
        // sizes, the coarse one 0 for none; 0 for the fine one keeps them
        // (Shadows Off: the lighting frame's shadows are off).
        int shadowFineSize = 2048;
        int shadowFarSize = 4096;
        // ADR 0037: Video Settings > Ray-Traced Shadows, where the card can
        bool rayShadows = false;
        bool rayReflections = false; // ... and Ray-Traced Reflections (stage 2)
        bool rayLight = false;       // ... and RT Indirect Light (stage 3)
        // ... and Path Tracing (stage 4): while the time stands still (World >
        // Freeze Time) all three are on, and with the camera at rest the
        // picture is drawn again and again, averaged
        bool pathTracing = false;
        bool frozen = false;
        // Video Settings > Water Reflections and Underwater (RenderPlan)
        RenderPlan::WaterReflections reflections;
        RenderPlan::Underwater underwater;
        // ... SSAO's points, Particles and Clouds (phase 3c)
        RenderPlan::Ssao ssaoPlan;
        RenderPlan::Particles particles;
        RenderPlan::Clouds clouds;
        bool frameGeneration = false;
        int dlss = 0, cameraId = 0;
        int renderScale = 100; // ... and the Render Scale, in percent (phase 3d)
        float rain = 0.0f;     // how hard it rains, 0 to 1 (SunLight::Weather)
        float wetness = 0.0f;  // how wet the ground is, 0 to 1
        // The track and the train on it (trainU where the train is), shown
        // or not; its parts (TrainModel::parts) as they are this frame.
        const CTrack *track = nullptr;
        bool showRide = true;
        const std::vector<TrainModel::Part> *train = nullptr; // none: the track without it
        // Step 10g: the control points (ControlPointShape::parts) while Edit
        // shows them; none: hidden.
        const std::vector<TrainModel::Part> *points = nullptr;
        bool trestles = true; // the track on its trestles (the scenery only)
        // Step 10h, with Lighting off (ClassicFrame.h: horizonWanted,
        // shadowsWanted): the Fly camera's horizon under everything, and
        // the track's and the train's planar shadows on the flat island.
        bool horizon = false;
        bool planarShadows = false;
        // Phase 3e of the Video Settings (ClassicFrame.h), with Lighting off:
        // the train's headlight, one more fixed light (TrainView::
        // classicHeadlight(); off: none), and the rain's streaks, two points
        // each (TrainView::classicRain(); none or empty: no rain), drawn
        // last, over the planar shadows.
        BlockMesh::Spot headlight;
        const std::vector<float> *rainLines = nullptr;
        // The sun's frame as TrainView fills it for OpenGL (fillLightingFrame:
        // the casters' box, the train, the weather, the materials, Top's
        // orthographic camera); the scene adds what renderAdvancedFrame()
        // adds (where the shadow maps centre, the water, HDR). None: one
        // made from the numbers above, as the preview has it.
        const LightingFrame *lighting = nullptr;
        // ADR 0045: what of the islands is awake
        SeaPlan::Wake wake;
        // The special materials' numbers (step 10c); none: the defaults.
        const Materials::Table *materials = nullptr;
    };

    VulkanScene() = default;
    VulkanScene(const VulkanScene &) = delete;
    VulkanScene &operator=(const VulkanScene &) = delete;
    ~VulkanScene()
    {
        stop();
    }

    // Starts the pieces in `renderer` (started before; the scene draws into
    // its window): the sun first (the rest make pipelines with its set),
    // then the sea, the island, the ride, the trestles and what moves.
    // Without a sun or a sea the rest still start (sunStatus, seaStatus say
    // why); false only when the island or the ride cannot.
    bool start(VulkanRenderer &renderer, const Setup &setup, std::string &error);
    // Lets go of everything, before the renderer stops.
    void stop();

    // Step 10i: another texture pack (nullptr: the built-in pictures)
    // while playing: every piece's pictures again, the train's from
    // TrainModel::pictures() (TrainModel::setTexturePack() first). The
    // card finishes with the old ones first, so only when it changes
    // (nothing done for the same pack). False and why if they could not
    // go onto the card: the window stops drawing with Vulkan then.
    bool setTexturePack(std::shared_ptr<const TexturePack::Pack> pack, std::string &error);
    const std::shared_ptr<const TexturePack::Pack> &texturePack() const
    {
        return m_pack;
    }
    // the sea life's pictures from the pack (0 before the sea floor starts)
    int lifePicturesWorn() const
    {
        return m_seaFloorStarted ? m_life.picturesWorn() : 0;
    }

    // The track (its mesh onto the card, its trestles once the island is
    // built) as the spline type draws it; rideStatus says why when it
    // cannot go onto the card.
    void setTrack(const CTrack &track, TrackSplineType spline, bool adaptive = true);
    // ... and how many points its rails were built from, and how many the
    // fixed sampling would take (F3's and --benchmark's Rails line)
    int railSampleCount() const
    {
        return m_railSamples;
    }
    int uniformSampleCount() const
    {
        return m_uniformSamples;
    }

    // Hands what is being built over to the card, a little each frame (for
    // up to `seconds`): the island, and while the sea is shown the sea floor
    // (its thread is started the first time). True once both are there (or
    // given up on).
    bool build(const Frame &frame, float seconds = 0.004f);

    // The whole of it on a thread of its own, so the window goes on drawing
    // its loading screen meanwhile (VulkanGame::loadWorld): the pipelines,
    // the pictures and the copies to the card took far longer than one
    // frame, and only the blocks were built on a thread.
    struct Order
    {
        Setup setup;
        CTrack track; // (copied: the window's own may be edited meanwhile)
        TrackSplineType spline = TRACK_SPLINE_BSPLINE;
        bool adaptive = true;
        // the settings the first frame will have; no camera, and none of its
        // pointers followed
        Frame frame;
        VkExtent2D window{}; // the size it will be drawn at
    };
    // On the window's thread first: the worlds start to be built (each on
    // its own thread), beside what load() starts.
    void beginLoad(const Order &order);
    // On the loading thread: start(), setTrack(), build() to its end, then
    // what the first frame would make before it can draw. False, with
    // nothing kept, when start() fails or cancelLoad() was called.
    bool load(VulkanRenderer &renderer, const Order &order, std::string &error);
    // On the window's thread once load() is done and its thread joined: the
    // blocks are let go of here (without keepWorld), not by load(), as the
    // loading screen reads from them how far they are.
    void finishLoad();
    // For the window's thread while load() runs: to give up soon, how far it
    // is (0 to 1), and what the loading screen says it is doing.
    void cancelLoad()
    {
        m_cancel = true;
    }
    float loadProgress() const;
    const char *loadStage() const;
    // "Building the island 40%" (or the sea floor) while it is, else empty.
    const std::string &buildStatus() const;
    // How far the island is from ready, 0 to 1, and whether it is being read
    // from its save, for a loading screen (LandWorld::progress, loadingSave).
    float islandProgress() const;
    bool loadingSave() const;

    // Whether a block stands at (x, y, z), on the island or (once it is
    // built) the sea floor, as TrainView's chaseBlocked() asks its own
    // worlds: the Chase camera keeps out of them. Only with keepWorld (the
    // grids are let go of otherwise).
    bool solidAt(float x, float y, float z) const
    {
        if (m_isles)
            return m_isles->solidAt(x, y, z) || m_ocean.solidAt(x, y, z);
        return m_world.solidAt(m_setup.flat, x, y, z) || m_ocean.solidAt(x, y, z);
    }

    // ADR 0045: the islands (none in another world): what a journey over them
    // lays its track on.
    Archipelago *archipelago()
    {
        return m_isles.get();
    }
    // A piece of its own among the islands' (the trestles under one stretch
    // of new track), 0 to kExtraPieces - 1; an empty chunk takes it away.
    // False when there is no room on the card for it now: try again later.
    static constexpr int kExtraPieces = 512;
    void setExtraPiece(int number, const BlockMesh::PackedChunk &chunk);

    struct ExpeditionLook
    {
        Archipelago::Lighting lighting;
        SeaPlan::EraGrade grade;
        std::array<float, Realm::REGIONS> mechanismSpeed{};
        float rain = 0;

        SeaPlan::Wake wake(const SeaPlan::Wake &legacy) const
        {
            return grade.on ? SeaPlan::Wake{} : legacy;
        }
    };
    // Game thread, before frame(). ADR 0045: the islands' map in the Past, or as the years left it
    // (Archipelago::setPastEra()); nothing without them.
    void setPastEra(bool past)
    {
        if (m_isles)
            m_isles->setPastEra(past);
    }
    // Game thread, before frame(). Bridge repairs are separate from lighting.
    void setEraLook(const EraLayer::Look &look, float rain, float fog, float clouds, float aurora,
                    bool useEraGrading);
    const ExpeditionLook &eraLook() const
    {
        return m_expedition;
    }

    // One is a full stone, smaller values stir the water while swimming.
    // Queued until after setWaves(), which resets the grid on a model change.
    void dropStoneAt(float worldX, float worldZ, float strength);
    const std::vector<WaterWaves::Drop> &pendingRipples() const
    {
        return m_ripples;
    }

    // B: a stone where the pixel (x, y; negative: the middle of the
    // picture) meets the sea, as TrainView::dropStone; dropped in the next
    // frame() that shows the sea.
    void dropStone(double x, double y)
    {
        m_stone = true;
        m_stoneX = x;
        m_stoneY = y;
    }

    // This frame's numbers into every piece; gives the overlays the
    // renderer draws, in order, with `gui` last.
    std::vector<VulkanRenderer::Overlay *> frame(const Frame &frame, VulkanRenderer::Overlay *gui);

    // What the last frame() chose: the sea's pictures were drawn (Water,
    // Bloom or SSAO), the sea in them, the ride, the sea floor.
    bool post() const
    {
        return m_post;
    }
    bool seaShown() const
    {
        return m_sea;
    }
    bool rideShown() const
    {
        return m_rideShown;
    }
    bool underShown() const
    {
        return m_under;
    }
    // Path Tracing: how many pictures the one shown is the average of; 0
    // while something moves (or without it).
    int averaged() const
    {
        return m_still.samples() > 0 ? m_seaPiece.averaged() : 0;
    }
    int drops() const
    {
        return m_drops;
    } // the train's splash and the rain's, so far

    // The pieces, for their numbers.
    const VulkanSun &sun() const
    {
        return m_sun;
    }
    const VulkanTerrain &terrain() const
    {
        return m_terrain;
    }
    const VulkanTerrain &trestles() const
    {
        return m_trestles;
    }
    const VulkanTerrain &movers() const
    {
        return m_movers;
    }
    const VulkanRide &ride() const
    {
        return m_ride;
    }
    const VulkanSea &sea() const
    {
        return m_seaPiece;
    }
    const VulkanTerrain &seaFloor() const
    {
        return m_seaFloor;
    }
    const VulkanSeaLife &life() const
    {
        return m_life;
    }
    bool seaFloorTried() const
    {
        return m_seaFloorTried;
    }
    bool islandDone() const
    {
        return m_islandDone;
    }
    // Why a piece is missing, if it is (empty when it is there).
    const std::string &sunStatus() const
    {
        return m_sunStatus;
    }
    const std::string &seaStatus() const
    {
        return m_seaStatus;
    }
    const std::string &rideStatus() const
    {
        return m_rideStatus;
    }
    const std::string &islandStatus() const
    {
        return m_islandStatus;
    }
    const std::string &seaFloorStatus() const
    {
        return m_seaFloorStatus;
    }
    const std::string &seaFloorError() const
    {
        return m_seaFloorError;
    }

  private:
    bool seaFloorWanted(const Frame &frame) const;
    void choose(const Setup &setup);
    bool startPieces(VulkanRenderer &renderer, std::string &error);
    void useSettings(const Frame &frame);
    bool showRide(const Frame &frame);
    void placeMovers(const Frame &frame);
    void gatherPieces(const Frame &frame);
    bool nextPiece(bool started);
    void startSeaFloor();
    void standTrack();
    bool startIsles(std::string &error); // ADR 0045: the pieces round the first camera
    void streamIsles(const Frame &frame);
    float follow(const Frame &frame);
    // Archipelago::priorityOf() of what is on the screen, or close beside it:
    // as much of that in a frame as the staging buffer takes.
    static constexpr float kUrgent = 2.5f;
    void dress(Archipelago::Mesh &mesh) const;
    void steerReach();
    bool putExtraPiece(int number, const BlockMesh::PackedChunk &chunk);
    LightingFrame sunFrame(const Frame &frame, bool riding, bool sea) const;
    int sampleOf(const Frame &in);
    static void traceAll(Frame &in);
    void dropQueuedStone(const Frame &frame, const float viewProjection[16]);

    VulkanRenderer *m_renderer = nullptr;
    // F3's phases in the window without the sea's pictures (step 10j): the
    // scene, then Lighting off's planar shadows
    VulkanRenderer::Mark m_sceneBegin{PerfStage::Scene, true};
    VulkanRenderer::Mark m_sceneEnd{PerfStage::Scene, false};
    VulkanRenderer::Mark m_shadowsBegin{PerfStage::Shadows, true};
    VulkanRenderer::Mark m_shadowsEnd{PerfStage::Shadows, false};
    Setup m_setup;
    VulkanSun m_sun; // Lighting: Sun, and its shadow maps (step 7)
    std::string m_sunStatus;
    VulkanTerrain m_terrain;                         // the island (step 5)
    std::shared_ptr<const TexturePack::Pack> m_pack; // step 10i: whose pictures
    LandWorld m_world; // builds it, without OpenGL (LandWorld::takePacked)
    std::vector<LandWorld::PackedChunk> m_packed;
    bool m_islandDone = false;   // on the card, or given up on (islandStatus says why)
    std::string m_islandStatus;  // "Building the island 40%", or why there is none
    VulkanRide m_ride;           // the track and the train (step 6)
    uint64_t m_railsVersion = 0; // the islands' rails: how often others are shown
    VulkanTerrain m_trestles;    // ... on its trestles, from the island's grid (step 10a)
    CTrack m_track;              // the track given, for its trestles
    int m_railSamples = 0, m_uniformSamples = 0; // its rails' points (railSampleCount)
    TrackSplineType m_spline = TRACK_SPLINE_BSPLINE;
    std::string m_rideStatus;
    // what moves on the island (step 10b), given again each frame from what
    // LandWorld::moving() copied out of the island before it was let go of
    VulkanTerrain m_movers;
    std::shared_ptr<const LandWorld::Moving> m_moving;
    LandWorld::PackedChunk m_movingNow;
    // ADR 0045: the islands, and what copies their new pieces onto the card
    // before the frame's other work
    class PieceCopies : public VulkanRenderer::Overlay
    {
      public:
        PieceCopies(VulkanTerrain &terrain, VulkanRide &ride) : m_to(terrain), m_ride(ride)
        {
        }
        bool prepare(VkCommandBuffer commands, int frame) override
        {
            m_to.recordCopies(commands, frame);
            m_ride.recordSidingCopies(commands, frame);
            return false;
        }
        void record(VkCommandBuffer, int, VkExtent2D) override
        {
        }

      private:
        VulkanTerrain &m_to;
        VulkanRide &m_ride;
    };
    std::unique_ptr<Archipelago> m_isles;
    ExpeditionLook m_expedition;
    std::vector<WaterWaves::Drop> m_ripples;
    float m_lastMotion = -1.0f, m_mechanismTime = 0.0f;
    PieceCopies m_copies{m_terrain, m_ride};
    std::vector<int> m_shownPieces, m_droppedPieces;
    size_t m_streamRoom = 0; // vertices (startIsles())
    float m_reach = 1.0f;    // steerReach()'s
    std::vector<Archipelago::Mesh> m_newPieces;
    std::vector<unsigned char> m_extraShown;                            // kExtraPieces
    std::vector<std::pair<int, BlockMesh::PackedChunk>> m_extraWaiting; // no room yet
    // the camera in the last frame, and where it is going: follow()
    struct Travel
    {
        bool known = false;
        float eye[3] = {}, velocity[3] = {}, seconds = 0.0f;
        int camera = 0;
        std::chrono::steady_clock::time_point at{};
    };
    Travel m_travel;
    // Little room left for pieces: none kept, nor made ahead.
    bool m_crowded = false;
    float m_firstEye[3] = {};    // the camera of Order::frame
    Materials::Table m_defaults; // the materials when the frame gives none
    VulkanSea m_seaPiece;        // World > Water: the sky and the sea (step 8a)
    std::string m_seaStatus;
    // the sea floor and its life (step 8c), with the sea
    VulkanTerrain m_seaFloor;
    VulkanSeaLife m_life;
    OceanWorld m_ocean;             // builds the sea floor, without OpenGL
    bool m_seaFloorTried = false;   // started once the sea is first shown
    bool m_seaFloorStarted = false; // ... and the floor and life could start
    bool m_seaFloorDone = false;    // on the card, or given up on (seaFloorError says why)
    std::string m_seaFloorStatus;   // "Building the sea floor 40%" while it is
    std::string m_seaFloorError;
    WaterWaves::Stir m_stir; // the train's splash and the rain, into the wave equation
    int m_drops = 0;
    StillPicture m_still; // Path Tracing (ADR 0037, stage 4)
    bool m_stone = false; // dropStone(), waiting for the sea
    double m_stoneX = -1.0, m_stoneY = -1.0;
    bool m_post = false, m_sea = false, m_rideShown = false, m_under = false;
    bool m_loading = false; // from beginLoad() to finishLoad()
    // load(), read by the window's thread meanwhile
    static constexpr int kPieces = 10; // started or put on the card, one after the other
    std::atomic<bool> m_cancel{false};
    std::atomic<int> m_pieces{0};          // ... so far
    std::atomic<bool> m_started{false};    // start() is done
    std::atomic<float> m_floorBuilt{0.0f}; // the sea floor's blocks, 0 to 1
};
