/************************************************************************
     File:        VulkanSun.h

     Comment:     Step 7 of the move to Vulkan (docs/adr/0022): Lighting
                  on, the sun's way, with shadows. The sums come from
                  SunLight::plan(), as OpenGL's AdvancedLighting takes
                  them; what is new is how a picture made by one rendering
                  is read by the next:

                    shadow maps     two depth images drawn from the sun:
                                    the fine one (2048 x 2048) round the
                                    camera every frame, the coarse one
                                    (4096 x 4096) round it, drawn again
                                    only when it has to move
                    prepare()       they are drawn before the frame's
                                    scene, in renderings of their own
                                    (VulkanRenderer::Overlay::prepare)
                    barriers        written as depth, then read by the
                                    scene's fragment shader: each change
                                    of use gets its barrier and layout
                    a comparing     the sampler compares a depth with the
                    sampler         map's instead of returning it, and
                                    blends the four nearest answers: the
                                    hardware's part of soft shadows
                    descriptor      the sun's data for the frame and both
                    set 2           maps, bound by VulkanTerrain and
                                    VulkanRide next to their own sets

                  The blocks, the track and the train cast the shadows
                  (Caster): each draws its depth with a pipeline of its
                  own (shadowBlocks.*, shadowModels.vert). Lighting them
                  is sun.frag's work.

                  Use: start() after VulkanRenderer::start() and before
                  the casters start (they make pipelines with layout()
                  and shadowFormat()); setCasters(); set() each frame;
                  pass it to drawFrame() first; stop() after the casters
                  stop. Rain, wet surfaces, the headlight and what is
                  under water are later steps.

                  Step 8a, the sea (VulkanSea): the scene is drawn twice
                  more, mirrored in the water for the reflection and as
                  it is, into HDR pictures the sea and the last pass then
                  read. Each of those passes has the sun's data of its
                  own (where the camera is, what is cut away below the
                  water, HDR out): set(frame, pass), filled by setPass().

                  Step 10m (ADR 0030): a far train stamped on the coarse
                  map instead of drawing the whole map again each frame it
                  moves (setStampFarTrain): the map without the train is
                  kept in an image of its own, and the one the shaders read
                  is a copy of it (vkCmdCopyImage: all of it when it was
                  drawn again, else only the rectangle the train was in)
                  with the train drawn on under a scissor. When, and where,
                  is SunLight::TrainStamp's, as for OpenGL.

                  Step 10n (ADR 0030): the clouds' shadow on the ground
                  worked out once a frame into a 512 x 512 map round the
                  focus (setBakeCloudShadows, cloudMap.frag), which
                  sun.frag reads (set 2's binding 3) instead of working it
                  out at every pixel of every pass.

                  ADR 0037: ray-traced shadows (setRayShadows), where the
                  card can: the casters' triangles sorted into a scene
                  rays can be shot into (VulkanRays, built in prepare()),
                  and the pieces lit with sun.frag's SUN_RAYS builds
                  (lightShader()), which shoot rays at the sun from each
                  pixel. The maps are drawn all the same: the sea's
                  surface and the light shafts under it still read them,
                  and they spare most pixels most of their rays (ADR 0041,
                  VulkanShadowTiles).

*************************************************************************/
#pragma once

#include "Materials.h"
#include "SeaPlan.h"
#include "SunLight.h"
#include "VulkanRayLight.h"
#include "VulkanRays.h"
#include "VulkanRenderer.h"
#include "VulkanResources.h"
#include "VulkanShadowTiles.h"

#include <string>
#include <vector>

class VulkanSun final : public VulkanRenderer::Overlay
{
  public:
    // One shadow map being drawn: what a caster needs to draw into it.
    struct ShadowPass
    {
        int cascade = 0;   // 0 the fine map round the camera, 1 the coarse one
        bool train = true; // the train too (the coarse map: only while it is far)
        // step 10m: the train alone (stamped on the coarse map's copy)
        bool onlyTrain = false;
        // ADR 0037: no map but the camera's own depth, for rays to start from:
        // what the scene leaves out (solid blocks' backs) is left out here too
        bool camera = false;
        float clip[16];   // world to the map's clip space, Vulkan's depth (0..1)
        float glClip[16]; // the same as OpenGL has it, for Frustum
    };
    // Something that casts a shadow (VulkanTerrain, VulkanRide).
    class Caster
    {
      public:
        // Inside the rendering into a shadow map (viewport and scissor
        // set): draws its depth. Returns the draw calls it made.
        virtual int recordShadow(VkCommandBuffer commands, int frame, const ShadowPass &pass) = 0;
        // ADR 0037: its shapes for rays, made (or made again, after what
        // it draws changed) before the frame is recorded; and, in the
        // frame, those that stand in the scene now. Its shapes are its own
        // to let go of, before the sun stops.
        virtual bool makeRays(VulkanRays &rays, std::string &error)
        {
            (void)rays;
            (void)error;
            return true;
        }
        // ADR 0045: whether they are there yet, where they are built over
        // some frames; until then the maps do. `wait`: now, however long.
        virtual bool raysReady(bool wait, std::string &error)
        {
            (void)wait;
            (void)error;
            return true;
        }
        // (in the frame's commands: what moves makes its shape again there)
        virtual void addRays(VulkanRays &rays, VkCommandBuffer commands, int frame)
        {
            (void)rays;
            (void)commands;
            (void)frame;
        }

      protected:
        ~Caster() = default;
    };

    // The comparisons OpenGL's glPolygonOffset(1.5, 4) makes in its shadow
    // pass: a caster's depth pushed back a little, so a surface does not
    // shadow itself.
    static constexpr float kBiasSlope = 1.5f;
    static constexpr float kBiasConstant = 4.0f;

    // The scene's passes, each with the sun's data of its own: straight
    // into the window (steps 7 and before), and VulkanSea's two.
    enum Pass
    {
        kMainPass = 0,
        kReflectionPass = 1, // mirrored in the water, nothing below it
        kScenePass = 2,      // as it is, in HDR, the sea drawn over it later
        kPasses = 3
    };

    VulkanSun() = default;
    ~VulkanSun();
    VulkanSun(const VulkanSun &) = delete;
    VulkanSun &operator=(const VulkanSun &) = delete;

    // The two shadow maps, the sampler, set 2's layout and one set and
    // uniform buffer for each frame in flight.
    bool start(VulkanRenderer &renderer, std::string &error);
    void setCasters(const std::vector<Caster *> &casters, Caster *fineOnly = nullptr)
    {
        m_fineOnly = fineOnly;
        m_casters = casters;
    }
    // Lighting: Sun (true) or Basic (false, the fixed lights of steps 5
    // and 6; nothing drawn here then).
    void setOn(bool on)
    {
        m_on = on;
    }
    bool on() const
    {
        return m_on && started() && !m_lost;
    }
    bool started() const
    {
        return m_device != VK_NULL_HANDLE;
    }
    // Step 10m: the far train stamped on a copy of the coarse map kept
    // without it (AdvancedLighting::setStampFarTrain, which the game turns
    // on; off by default: the train drawn into the coarse map, which is
    // drawn again as it moves). Where the card cannot copy its depth, or
    // had no memory for the second map, it stays off.
    void setStampFarTrain(bool on);

    // Video Settings > Shadows (RenderPlan::shadows): the fine and the
    // coarse maps' sizes in texels a side, farSize 0 for no coarse map;
    // 2048 and 4096 until told. A change waits for the card to finish
    // every frame in flight, makes both maps again (empty until their next
    // passes) and points every set at them; true then, and mapsMade()
    // counts it, for the sea's sets that read them too (VulkanSea). Sizes
    // the card cannot make fall back to 2048 and 4096, and are not tried
    // again until other sizes are asked for. Before start(): the sizes it
    // makes. Nothing for fineSize 0 (Shadows Off asks for Low's small maps,
    // RenderPlan::shadows, and the frame draws no passes). Before set() and
    // before the sea's set().
    bool setShadowSizes(int fineSize, int farSize);
    int mapsMade() const
    {
        return m_mapsMade;
    }
    int fineSize() const
    {
        return m_fineSize;
    }
    int farSize() const // 0: no coarse map
    {
        return m_farSize;
    }
    bool stamping() const
    {
        return m_stampTrain && m_farBase.image != VK_NULL_HANDLE;
    }
    // Step 10n: the clouds' shadow worked out once a frame into a map
    // (AdvancedLighting::setBakeCloudShadows, which the game turns on; off
    // by default: sun.frag works it out at each pixel).
    void setBakeCloudShadows(bool on)
    {
        m_bakeClouds = on;
    }
    // Clouds Off (RenderPlan::clouds): no cloud shadows, nothing baked
    // (AdvancedLighting::setCloudShadows). On by default.
    void setCloudShadows(bool on)
    {
        m_cloudShadows = on;
    }
    // ADR 0037: what stands in the scene for rays beside the casters, but is
    // not drawn into the shadow maps (the animals, the mill, the fish).
    void setRayMovers(std::vector<Caster *> movers)
    {
        m_movers = std::move(movers);
    }
    // ADR 0037, Video Settings > Ray-Traced Shadows (off by default): the
    // shadows of the scene's pictures from rays, where the card can trace
    // them (canTrace()); the maps' as ever elsewhere.
    void setRayShadows(bool on)
    {
        if (on != m_wantRays)
            m_rayError.clear(); // (switched on again: tried again)
        m_wantRays = on;
    }
    // Stage 2, Video Settings > Ray-Traced Reflections: the same scene for
    // the sea's shaders to trace what they mirror through, with or without
    // the shadows.
    void setRayReflections(bool on)
    {
        if (on != m_wantMirrored)
            m_rayError.clear();
        m_wantMirrored = on;
    }
    // Stage 3, Video Settings > RT Indirect Light: the sea's scene lit from
    // all round by what rays find there (VulkanRayLight), in place of
    // sun.frag's even light and most of the sea's ambient occlusion.
    void setRayLight(bool on)
    {
        if (on != m_wantLight)
        {
            m_rayError.clear();
            m_lightError.clear();
        }
        m_wantLight = on;
    }
    // Stage 4, Path Tracing: this frame's picture is number `sample` of an
    // average (StillPicture; 0: none): the shadows' and the light's rays are
    // others in each, and the light goes on from thing to thing.
    void setSample(int sample)
    {
        m_sample = sample;
    }
    bool canTrace() const
    {
        return m_rays.started();
    }
    // Every frame after set() and setCasters(), before drawFrame(): the
    // casters' shapes, those not made yet (the first time a moment's work;
    // a world in pieces takes some frames instead, unless told to `wait`).
    void readyRays(bool wait = false);
    // Whether this frame's pictures are lit with traced shadows, so with
    // which lightShader() a pipeline has to be made.
    bool raysOn() const
    {
        return on() && m_wantRays && m_raysReady && m_input.shadows;
    }
    // Whether this frame's scene can be traced for reflections. (Not under
    // the water, nor from above: nothing there is mirrored by rays, and the
    // scene need not be put together for them.)
    bool mirrorsOn() const
    {
        return on() && m_wantMirrored && m_raysReady && !m_input.cameraUnderwater &&
               !m_input.orthographic;
    }
    // Whether this frame's scene can be traced for the indirect light. (Nor
    // that under the water or from above: the light there is not traced.)
    bool lightOn() const
    {
        return on() && m_wantLight && m_raysReady && m_lightError.empty() &&
               !m_input.cameraUnderwater && !m_input.orthographic;
    }
    // What traceLight() needs for a scene of this size (its passes and
    // pictures), made now: while the world loads, not in its first frame.
    void readyLight(VkExtent2D size);
    // The sea's, before it draws the scene (kScenePass) as this camera sees
    // it into a picture of this size: true when that light was traced for it
    // (light: false where the camera has none, under the water, from above).
    bool traceLight(VkCommandBuffer commands, int frame, const float glProjection[16],
                    const float glView[16], VkExtent2D size, bool light);
    // Why they are not, when they could not be made (empty: no failure).
    const std::string &rayError() const
    {
        return m_rayError.empty() ? m_lightError : m_rayError;
    }
    const VulkanRays &rays() const
    {
        return m_rays;
    }
    // sun.frag as a pipeline needs it: into the window (no second picture)
    // or the sea's pictures, with the discards or without (Opaque, ADR
    // 0028), its shadows from the maps or from rays.
    struct Shader
    {
        const uint32_t *code;
        size_t bytes;
    };
    static Shader lightShader(bool window, bool opaque, bool rays);
    // The next frame: the time of day, shadows on or off, the focus and
    // the casters' box (as TrainView fills them for OpenGL), and where the
    // camera is. Works out SunLight::plan().
    void set(const LightingFrame &frame, const float camera[3]);
    // set()'s: the clock everything that sways goes by, and the camera
    float seconds() const
    {
        return m_input.time;
    }
    const float *eye() const
    {
        return m_passInput[kMainPass].camera;
    }
    // VulkanSea's passes (kReflectionPass, kScenePass) for the next frame:
    // where the camera is (mirrored for the reflection), what is cut away
    // below clipBelowY. Their colour is HDR, linear, for the last pass to
    // tone map. (The water's height, for the wet band along the shore and
    // the light under the water, is the frame's: LightingFrame::waterLevel.)
    // traceable (step 10d): the sea traces this pass's special materials'
    // reflections on screen afterwards (its materials pass), when the frame
    // asks for them (Reflections Screen); the light shader then leaves them
    // to it, as AdvancedLighting does for LightingFrame::materialsInPost.
    void setPass(int pass, const float camera[3], float clipBelowY, bool traceable = false);
    // Whether the scene's pass leaves its materials' reflections to the sea
    // this frame: traceable, and the frame (set()) asks for them
    // (SeaPlan::materialsTraced).
    bool materialsTraced() const;
    // ... and whether they mirror anything at all (Block Reflections)
    bool materialsMirror() const
    {
        return m_input.materials &&
               m_input.materialReflections != static_cast<int>(Materials::Reflections::Off);
    }
    // The shadow maps, before the scene; and this frame's uniform buffer.
    bool prepare(VkCommandBuffer commands, int frame) override;
    void record(VkCommandBuffer, int, VkExtent2D) override
    {
    }
    // Lets everything go (waits for the card first). Safe to call twice.
    void stop();

    // For the pipelines that use the sun: set 2's layout and this frame's
    // set, and the shadow maps' depth format.
    VkDescriptorSetLayout layout() const
    {
        return m_layout;
    }
    VkDescriptorSet set(int frame, int pass = kMainPass) const
    {
        return m_frames[frame][pass].set;
    }
    VkFormat shadowFormat() const
    {
        return m_format;
    }

    // For the checks and the preview's numbers.
    const SunLight::Plan &plan() const
    {
        return m_plan;
    }
    // The frame set() was last given (the sea's passes read its wetness).
    const LightingFrame &frame() const
    {
        return m_input;
    }
    int shadowPasses() const // drawn by the last prepare(): 0 to 3 (the stamp, step 10m)
    {
        return m_passes;
    }
    int shadowDraws() const // the casters' draw calls in them
    {
        return m_shadowDraws;
    }
    int farMapsDrawn() const // the coarse map, since start()
    {
        return m_farDrawn;
    }
    int stampsDrawn() const // the train stamped on it (step 10m), since start()
    {
        return m_stampsDrawn;
    }
    int cloudMapsDrawn() const // the clouds' shadow map (step 10n), since start()
    {
        return m_cloudsDrawn;
    }
    bool hasCoarseMap() const // false when the card had no memory left for it
    {
        return m_farSize > 0;
    }
    bool filtered() const // the maps are blended between texels (not every card can)
    {
        return m_linear;
    }
    // For the sea (VulkanSea), which reads the fine map too: its view and
    // the comparing sampler.
    VkImageView fineView() const
    {
        return m_fine.view;
    }
    VkSampler sampler() const
    {
        return m_sampler;
    }
    // ... and, for its light shafts under the water (step 8d), the coarse
    // map's view, and which maps the last prepare() lit the frame with.
    VkImageView farView() const
    {
        return m_far.view;
    }
    bool fineOn() const
    {
        return m_fineOn;
    }
    bool coarseOn() const
    {
        return m_coarseOn;
    }

  private:
    // VulkanSun::SunData is sun.frag's Sun block, std140: the matrices,
    // then a vec4 each.
    struct SunData
    {
        float fineMatrix[16];
        float farMatrix[16];
        float lightDirection[4]; // w: the water's level
        float lightColour[4];    // w: how overcast
        float skyAmbient[4];
        float groundAmbient[4];
        float fogColour[4];    // w: density
        float sunDirection[4]; // w: dusk
        float sunColour[4];    // w: daylight
        float camera[4];       // w: seconds
        float fine[4];         // normal offset, depth bias, texel, drawn
        float coarse[4];       // the same, used
        float blockLight[4];   // w: the picture's height in pixels
        float scene[4];        // clipBelowY, 1 for HDR out, night, wetness
        float headPosition[4]; // the headlight (step 10a); w: 1 when on
        float headDirection[4];
        float guidePos[4], guideColor[4];
        float headColour[4];
        // Step 10c: the special materials (AdvancedLighting's uZenith,
        // uHorizon, uMatA, uMatB)
        float zenith[4];  // w: 1 with the materials on
        float horizon[4]; // w: Materials::Reflections, Screen drawn as Sky (step 10d's)
        float materialA[Materials::Count][4];
        float materialB[Materials::Count][4];
        // Step 10n: the clouds' map: x and z of its corner, 1 / its reach;
        // w: 1 while it holds this frame's
        float cloudArea[4];
        SeaPlan::Tunnel tunnel;
    };
    // What differs between the passes.
    struct PassInput
    {
        float camera[3] = {0.0f, 0.0f, 0.0f};
        float clipBelowY = -1e9f;
        bool traceable = false;
    };
    struct FrameBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void *mapped = nullptr;
        VkDescriptorSet set = VK_NULL_HANDLE; // set 2: this buffer and both maps
    };

    bool chooseFormat(std::string &error);
    bool makeMaps(int fineSize, int farSize, std::string &error);
    bool makeMapsOrHigh(std::string &error);
    bool makeSets(std::string &error);
    void writeMapSets();
    void writeRaySets(int frame);
    void writeLightSet(int frame, VkImageView depth, VkImageView light);
    void dropMaps();
    void drawMap(VkCommandBuffer commands, int frame, int cascade);
    void stampTrain(VkCommandBuffer commands, int frame); // step 10m
    bool makeCloudMap(std::string &error);                // step 10n
    void bakeClouds(VkCommandBuffer commands);

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    Caster *m_fineOnly = nullptr; // transient, never baked into the coarse map or added to rays
    bool m_beyondRays = false;    // ... and in this frame's fine map: rayMaps.glsl trusts it less
    std::vector<Caster *> m_casters;
    bool m_on = true;

    VkFormat m_format = VK_FORMAT_UNDEFINED;
    bool m_linear = false;
    VulkanResources::Image m_fine, m_far;
    // step 10m: the coarse map without the train (none: no stamping)
    VulkanResources::Image m_farBase;
    bool m_stampTrain = false;
    SunLight::TrainStamp m_stamp;
    int m_stampsDrawn = 0;
    // step 10n: the clouds' shadow map, its sampler and the pass that bakes it
    VulkanResources::Image m_cloud;
    VkSampler m_cloudSampler = VK_NULL_HANDLE;
    VkPipelineLayout m_cloudLayout = VK_NULL_HANDLE;
    VkPipeline m_cloudPipeline = VK_NULL_HANDLE;
    bool m_bakeClouds = false;
    bool m_cloudShadows = true;
    float m_cloudArea[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    int m_cloudsDrawn = 0;
    int m_fineSize = 2048;
    int m_farSize = 4096; // 0: no coarse map (the card could not make it)
    int m_wantFineSize = 2048, m_wantFarSize = 4096; // (setShadowSizes)
    int m_mapsMade = 0;
    // ADR 0037
    VulkanRays m_rays;
    VulkanShadowTiles m_tiles; // (started when m_rays is)
    bool m_farTiled = false;   // the coarse map's hold what is in it now
    bool m_farTraced = false;  // whether the cached map omitted the trestle plants
    std::vector<Caster *> m_movers;
    bool m_wantRays = false, m_raysReady = false;
    bool m_wantMirrored = false;
    bool m_wantLight = false;
    std::string m_rayError, m_lightError;
    VulkanRayLight m_light;
    int m_sample = 0;
    bool m_lost = false; // the maps could not be made again: off
    VkSampler m_sampler = VK_NULL_HANDLE;

    VkDescriptorSetLayout m_layout = VK_NULL_HANDLE;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    FrameBuffer m_frames[VulkanRenderer::kMaxFramesInFlight][kPasses];
    PassInput m_passInput[kPasses];

    LightingFrame m_input;
    FarShadowState m_farState;
    SunLight::Plan m_plan;
    int m_passes = 0;
    int m_shadowDraws = 0;
    int m_farDrawn = 0;
    bool m_fineOn = false, m_coarseOn = false;
};
