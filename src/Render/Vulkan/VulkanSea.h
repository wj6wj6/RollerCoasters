/************************************************************************
     File:        VulkanSea.h

     Comment:     Step 8a of the move to Vulkan (docs/adr/0022): the sky
                  and the sea, drawn as OpenGL's PostEffects draws them
                  with Water on (renderAdvancedFrame). What it brings is
                  pictures that one rendering draws and the next reads:

                    HDR             the scene is drawn into a picture of
                                    16-bit floats, linear light that may
                                    be brighter than white; the last pass
                                    tone maps it (ACES) into the window
                    reflection      the scene once more, mirrored in the
                                    water (y -> 2 h - y) at half size,
                                    nothing below the water, for the sea
                                    to mirror
                    refraction      the scene's colour and depth copied
                                    (vkCmdCopyImage) before the sea is
                                    drawn over it: the sea reads what is
                                    under it from the copy, as a picture
                                    cannot be read while drawn into
                    the sea         a grid of quads round the camera,
                                    moved by the waves in its vertex
                                    shader, coloured by OpenGL's own
                                    fragment shader
                    barriers        each picture changes from being drawn
                                    to being read (or copied) and back,
                                    each change with its barrier; one
                                    picture serves every frame in flight,
                                    the barriers keeping their uses apart

                  The sky's, the sea's and the last pass's shaders are
                  OpenGL's, made over by SeaGlsl::port(); the numbers they
                  are given come from SeaPlan, as PostEffects' do. So that
                  the shaders made for OpenGL read these pictures as they
                  are, the pictures keep OpenGL's rows (the first at the
                  bottom): the passes into them use OpenGL's clip space
                  with only the depth made Vulkan's (depthZeroToOne), and
                  only the last pass, into the window, turns them over.

                  The scene in those pictures is drawn by Drawers
                  (VulkanTerrain, VulkanRide), lit by the sun (VulkanSun,
                  whose data has a part for each pass): the sea needs
                  Lighting on, as OpenGL's does.

                  Use: start() after VulkanSun::start(); setDrawers();
                  set() each frame after VulkanSun::set(); pass it to
                  drawFrame() after the sun and in place of the drawers
                  (it draws them); stop() before the sun stops.

                  Step 8b: the other two kinds of waves (World > Waves),
                  the height maps and the wave equation, from VulkanWaves;
                  with them the sea is the finer mesh (SeaPlan::
                  fineSurface), as OpenGL's. What is under the water (8c)
                  comes later.

                  Step 8d, with the camera under the water (OpenGL's
                  drawParticles and applyUnderwater; VulkanSeaUnderwater.cpp):
                  specks and bubbles drawn as points into the scene; after
                  the sea the scene copied again; the shaft map (the beams
                  the waves focus, at eight depths) into two pictures; the
                  light shafts marched through it at half size, blurred
                  twice (across, then down: each pass reads the other's
                  picture); then the fog over the scene with the shafts
                  added. Each a full screen pass with OpenGL's shader.

                  Step 8e, the water on land (OpenGL's drawSurfaceWater):
                  after the sea the scene copied again, then the drawers'
                  ponds, streams and falls drawn with the sea's own shaders
                  (a second copy of its uniforms, uIsland 1) from the
                  blocks' packed vertices. The train's splash and the rain
                  stir the wave equation's grid through addDrop
                  (WaterWaves::Stir).

                  Step 9a, the passes after the scene (OpenGL's finish()
                  and the night glow in copyScene(); VulkanSeaPost.cpp):
                  above the sea at night, a quarter size copy of what lies
                  under it, blurred twice, for the sea's glow (uMurk);
                  with Bloom on, the bright part of the finished scene at
                  half size blurred three times (each blur across, then
                  down), and the god rays marched towards the sun through
                  the scene's depth; the last pass adds both. Each a full
                  screen pass with OpenGL's shader, read by the next.

                  Step 9b, right after the scene (OpenGL's applySSAO and
                  applyWetGround; VulkanSeaPost.cpp): with SSAO on, how much
                  of the sky each pixel sees, from the scene's depth, at
                  half size, blurred keeping edges and multiplied into the
                  scene; while the ground is wet, the scene copied, then the
                  rain's film and puddles mirrored over it. And as OpenGL's
                  renderAdvancedFrame, the pictures are drawn whenever Water,
                  Bloom or SSAO is on: with Water off there is no
                  reflection, no sea and nothing under it.

                  Step 9c, after the water on land (OpenGL's drawRain): in
                  the rain, above the water, the streaks round the camera
                  (SeaPlan::rainSeeds) as lines, with the specks' shader
                  (its mode 2), tested against the depth and added to the
                  scene. And the see-through blocks (the island's glass,
                  and in the reflection its water too) after the drawers'
                  solid ones (Drawer::recordSeeThrough), blended over
                  what is behind them, as LandWorld::drawWater does.

*************************************************************************/
#pragma once

#include "RenderPlan.h"
#include "SeaGlsl.h"
#include "SeaPlan.h"
#include "SeaUniforms.h"
#include "VulkanAverage.h"
#include "VulkanDlss.h"
#include "VulkanRenderer.h"
#include "VulkanResources.h"
#include "VulkanSun.h"
#include "VulkanWaves.h"

#include <string>
#include <vector>

class VulkanSea : public VulkanRenderer::Overlay
{
  public:
    // One of the sea's pictures being drawn: what a drawer needs.
    struct ScenePass
    {
        int pass = VulkanSun::kScenePass; // or kReflectionPass
        // the frame's first picture the drawers draw in (its counts start
        // again): the reflection, or the scene when there is none (under
        // the water)
        bool first = true;
        float clipBelowY = -1e9f;
        // Perspective depth z = scale * w + offset after depthZeroToOne.
        // Zero for passes matching the motion pipeline's combined matrix.
        float depthScale = 0, depthOffset = 0;
        float mipBias = 0; // main HDR scene only, for DLSS reconstruction
        float clip[16];    // world to the picture's clip space: OpenGL's rows, Vulkan's depth
        float glClip[16];  // the same as OpenGL has it, for Frustum
        VkExtent2D extent{};
        VkFormat colorFormat = VK_FORMAT_UNDEFINED; // the pictures' (HDR)
        VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    };
    // Something drawn in the sea's pictures (VulkanTerrain, VulkanRide).
    class Drawer
    {
      public:
        virtual void recordMotion(const VulkanDlss::Motion &)
        {
        }
        // Before anything is recorded: its pipelines for these pictures,
        // made the first time and again when the shadows turn from maps to
        // rays or back. (VulkanSea::ready(), so a loading thread can.)
        virtual void readyScene(VkFormat colorFormat, VkFormat depthFormat) = 0;
        // Inside the rendering into the picture (viewport and scissor are
        // the drawer's to set): draws itself lit by the sun's data for
        // pass.pass. Returns the draw calls it made.
        virtual int recordScene(VkCommandBuffer commands, int frame, const ScenePass &pass) = 0;
        // Step 8e: water on land (ponds, streams, falls) to draw as the sea
        // is, after it. The sea copies the scene again only when a drawer
        // has some that `glClip` (OpenGL's, for Frustum) sees.
        virtual bool hasLandWater(const float glClip[16]) const
        {
            (void)glClip;
            return false;
        }
        // May `eye` be in that water? Then recordLandWater() is called twice:
        // for the faces seen from outside, and, with those in the copy that is
        // looked through, for the ones round the eye.
        virtual bool roundLandWater(const float eye[3]) const
        {
            (void)eye;
            return false;
        }
        // Inside the rendering into the scene's picture, the sea's land
        // water pipeline and set bound (viewport and scissor set): binds
        // its packed vertices (BlockMesh::PackedVertex) and the quads'
        // indices, and draws the water `glClip` (OpenGL's, for Frustum)
        // sees. Returns the draw calls it made.
        virtual int recordLandWater(VkCommandBuffer commands, const float glClip[16])
        {
            (void)commands;
            (void)glClip;
            return 0;
        }
        // Step 9c: the see-through blocks (the glass; with `withWater`
        // the water on land too, as it is in the reflection, which has no
        // sea drawn after it), in the same rendering after every drawer's
        // recordScene: their depth first, then their colour blended over
        // what is behind them where they are the nearest (LandWorld::
        // drawWater). Returns the draw calls it made.
        virtual int recordSeeThrough(VkCommandBuffer commands, int frame, const ScenePass &pass,
                                     bool withWater)
        {
            (void)commands;
            (void)frame;
            (void)pass;
            (void)withWater;
            return 0;
        }

      protected:
        ~Drawer() = default;
    };

    // The pictures' colour: linear light, brighter than white allowed.
    static constexpr VkFormat kHdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
    // Step 10d: the second picture every pipeline drawing in the scene and
    // its reflection draws into at once (PipelineSetup::secondFormat): what
    // the light shader leaves for the special materials' traced
    // reflections (OpenGL's m_materialTarget, RGBA16F). The drawers' HDR
    // pipelines name it too.
    static constexpr VkFormat kMaterialFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

    VulkanSea() = default;
    ~VulkanSea();
    VulkanSea(const VulkanSea &) = delete;
    VulkanSea &operator=(const VulkanSea &) = delete;

    // The shaders, the coast's distance field, the samplers, layouts and
    // pipelines; the pictures are made by the first frame, at its size.
    bool start(VulkanRenderer &renderer, VulkanSun &sun, std::string &error);
    // Step 10n (ADR 0030): the first `ground` of them (the island and the
    // sea floor) drawn before the sky in the scene's picture, the sky then
    // only where they left the far depth (renderAdvancedFrame's drawSky
    // behind); 0: the sky first, as in the reflection.
    void setDrawers(const std::vector<Drawer *> &drawers, size_t ground = 0)
    {
        m_drawers = drawers;
        m_ground = ground < drawers.size() ? ground : drawers.size();
    }
    // World > Water: the sea, its reflection and what is under it.
    void setOn(bool on)
    {
        m_on = on;
    }
    // Draws the frame (into its HDR pictures, then the last pass): with
    // Lighting: Shader (the sun lights the pictures), whatever else is on,
    // as OpenGL's renderAdvancedFrame (ADR 0032: the sky and the tone map
    // no longer wait for Water, Bloom or SSAO).
    bool on() const
    {
        return started() && m_sun && m_sun->on();
    }
    // ... and with the sea in it.
    bool water() const
    {
        return m_on && on();
    }
    bool started() const
    {
        return m_device != VK_NULL_HANDLE;
    }
    // World > Waves, and a stone dropped (only the wave equation shows it).
    void setWaves(WaveModel model)
    {
        m_waves.setModel(model);
    }
    // World > Reflect: Sky (the sky map, not the scene) or Scene.
    void setSkyMapped(bool skyMapped)
    {
        m_skyMapped = skyMapped;
    }
    void addDrop(const WaterWaves::Drop &drop)
    {
        m_waves.addDrop(drop);
    }
    // Where the bubbles rise from (x, y, z each: OceanWorld::bubbleSources);
    // before start(), which puts them on the card.
    void setCoastArea(const SeaPlan::CoastArea &area)
    {
        m_coastArea = area; // (ADR 0045; the default one's else)
    }
    void setEraGrade(const SeaPlan::EraGrade &era)
    {
        m_era = era;
    }
    void setWake(const SeaPlan::Wake &wake)
    {
        m_wake = wake; // which parts of a sleeping map are awake
    }
    void setBubbleSources(const std::vector<float> &sources)
    {
        m_bubbleSources = sources;
    }
    // Video Settings > Bloom (step 9a), and God Rays (its own since ADR 0032).
    void setBloom(bool on)
    {
        m_bloomOn = on;
    }
    bool bloom() const
    {
        return m_bloomOn;
    }
    void setGodRays(bool on)
    {
        m_godRaysOn = on;
    }
    bool godRays() const
    {
        return m_godRaysOn;
    }
    // Video Settings > SSAO: the ambient occlusion (step 9b).
    void setSsao(bool on)
    {
        m_ssaoOn = on;
    }
    bool ssao() const
    {
        return m_ssaoOn;
    }
    // Video Settings > Water Reflections and Underwater (RenderPlan, ADR
    // 0032 phase 3): the mirrored picture drawn or not, its share of the
    // window (made again at the next prepare()), the traced reflections;
    // the light shafts' steps under the water.
    void setWaterDetail(const RenderPlan::WaterReflections &reflections,
                        const RenderPlan::Underwater &underwater)
    {
        m_reflectionsPlan = reflections;
        m_underwaterPlan = underwater;
    }
    // ... and SSAO's points, Particles and Clouds (phase 3c)
    void setEffectDetail(const RenderPlan::Ssao &ssao, const RenderPlan::Particles &particles,
                         const RenderPlan::Clouds &clouds)
    {
        m_ssaoPlan = ssao;
        m_particlesPlan = particles;
        m_cloudsPlan = clouds;
    }
    void setDlss(int mode, int camera)
    {
        if (m_cameraId != camera || m_dlssMode != mode)
            resetDlss();
        m_dlssMode = mode;
        m_cameraId = camera;
        if (!mode && (m_dlss.active() || !m_dlss.status().empty()))
            m_dlss.stop();
    }
    void resetDlss()
    {
        m_dlss.reset();
    }
    VkImage motionImage() const
    {
        return m_dlss.motionImage();
    }
    const std::string &dlssStatus() const
    {
        return m_dlss.status();
    }
    // ... and the Render Scale (phase 3d): its pictures at this percent of
    // the window (RenderPlan::renderSize), the tone map stretching them
    void setRenderScale(int percent)
    {
        m_renderScale = percent;
    }
    // ADR 0037, stage 2, Video Settings > Ray-Traced Reflections: what the
    // water, the wet ground and the special materials mirror found by rays
    // through the whole world, where the sun has a scene for them this
    // frame (VulkanSun::mirrorsOn()), at every level of Water Reflections
    // but Off; the mirrored picture is drawn at night only then, for the
    // lamps' streaks and the stars on the sea. For the water World >
    // Reflect: Sky still wins.
    void setRayReflections(bool on)
    {
        if (on != m_wantRays)
            m_rayError.clear(); // (switched on again: tried again)
        m_wantRays = on;
    }
    // Stage 4, Path Tracing: this picture is number `sample` of an average
    // (StillPicture), which is shown in its place; 0: none, shown itself.
    void setSample(int sample)
    {
        if (sample <= 0)
            m_average.forget();
        m_sample = sample;
    }
    int averaged() const // how many the last prepare()'s picture shows
    {
        return m_average.count();
    }
    const std::string &averageError() const
    {
        return m_averageError;
    }
    bool lightTraced() const // (VulkanSun::setRayLight) the last prepare()'s
    {
        return m_lightTraced;
    }
    bool raysTraced() const // the last prepare()'s
    {
        return m_raysTraced;
    }
    // Why they are not, when their pipelines could not be made.
    const std::string &rayError() const
    {
        return m_rayError;
    }
    VkExtent2D sceneExtent() const // (the scene's picture as made)
    {
        return m_scene.extent;
    }
    VkExtent2D reflectionExtent() const // (the mirrored picture as made)
    {
        return m_reflection.extent;
    }
    bool reflectionDrawn() const // this frame's: the scene drawn mirrored
    {
        return m_mirrorDrawn;
    }
    VulkanWaves &waves()
    {
        return m_waves;
    }
    const VulkanWaves &waves() const
    {
        return m_waves;
    }
    // The next frame: the camera as OpenGL's matrices give it, the sea's
    // height and the time (seconds: the waves). Gives the sun its two
    // passes (setPass).
    void set(const float glProjection[16], const float glView[16], float waterLevel, float time);
    // What a frame at this window's size needs, with the settings given:
    // its pictures, the sea's mesh, the waves' pictures, the pipelines of
    // what is drawn in them (setDrawers) and of its last pass, into the
    // window. prepare() makes what is not there yet; made before the first frame (by a loading
    // thread, VulkanScene::load), that frame does not wait for them. False
    // when the sea draws nothing, or could not make them (error()).
    bool ready(VkExtent2D window, float waterLevel);
    // The reflection, the scene, its copy and the sea, before the frame's
    // rendering into the window.
    bool prepare(VkCommandBuffer commands, int frame) override;
    // The last pass: the HDR picture tone mapped into the window.
    void record(VkCommandBuffer commands, int frame, VkExtent2D extent) override;
    // Lets everything go (waits for the card first). Safe to call twice.
    void stop();

    // For the checks and the preview's numbers: the last prepare()'s.
    int sceneDraws() const // the drawers' draw calls in both pictures
    {
        return m_sceneDraws;
    }
    bool skyBehind() const // step 10n: the scene's sky drawn after the ground
    {
        return m_skyBehindDrawn;
    }
    int seaQuads() const
    {
        return m_seaQuads;
    }
    // How many times every set's pictures were written: for a new window
    // size, or the sun's maps made again (VulkanSun::setShadowSizes)
    int setWrites() const
    {
        return m_setWrites;
    }
    // the drawers' draw calls for the water on land (0: none to draw)
    int landWaterDraws() const
    {
        return m_landWaterDraws;
    }
    // the picture was copied for that water: only when some was in view
    bool landWaterCopied() const
    {
        return m_landWaterCopied;
    }
    // The camera is below the water (no reflection drawn; the specks, the
    // light shafts and the fog drawn instead: step 8d).
    bool underwater() const
    {
        return m_underwater;
    }
    // Under the water, the last prepare()'s: the specks and bubbles drawn
    // (0 above it), and its full screen passes (the shaft maps, the shafts,
    // their blur and the fog: 6).
    int particlesDrawn() const
    {
        return m_particlesDrawn;
    }
    int underwaterPasses() const
    {
        return m_underwaterPasses;
    }
    // Step 9a, the last prepare()'s full screen passes for the bloom (its
    // bright part and three blurs of two passes: 7; 0 with Bloom off), the
    // god rays (1 or 0) and the night glow (its copy and two blurs: 5; 0 by
    // day and under the water).
    int bloomPasses() const
    {
        return m_bloomPasses;
    }
    bool godRaysDrawn() const
    {
        return m_godRaysDrawn;
    }
    int murkPasses() const
    {
        return m_murkPasses;
    }
    // Step 9b, the last prepare()'s full screen passes for the ambient
    // occlusion (its picture, the blur's two and the multiply: 4; 0 with
    // SSAO off), and whether the wet ground was drawn over the scene (the
    // sun's frame wet, the camera above the water).
    int aoPasses() const
    {
        return m_aoPasses;
    }
    bool wetDrawn() const
    {
        return m_wetDrawn;
    }
    // Step 9c, the last prepare()'s rain streaks drawn (0 when dry, under
    // the water or from above), and the see-through blocks' draw calls in
    // its two pictures.
    int rainStreaksDrawn() const
    {
        return m_rainDrawn;
    }
    int seeThroughDraws() const
    {
        return m_seeThroughDraws;
    }
    // Step 10d, the last prepare()'s special materials' reflections traced
    // on screen (applyMaterialReflections): 1, or 0 when not (Reflections
    // Off or Sky, no materials, under the water, from above).
    int materialPasses() const
    {
        return m_materialPasses;
    }
    VkFormat depthFormat() const
    {
        return m_depthFormat;
    }
    // The first uniform written by a name its block does not have, or with
    // the wrong number of values (empty when there was none).
    const std::string &uniformError() const
    {
        return m_uniformError;
    }
    // Why the last prepare() drew nothing although on (its pictures or its
    // mesh could not be made: the card out of memory), or why record()
    // could not tone map it; empty when it drew.
    const std::string &error() const
    {
        return m_error.empty() ? m_toneError : m_error;
    }
    // The last prepare() drew the sea (record() tone maps it).
    bool drew() const
    {
        return m_drew;
    }

  private:
    void readyTonemap();
    // One of SeaGlsl's programs on the card: its uniform block, layout,
    // pipeline and a set and buffer for each frame in flight (and pass,
    // for the sky).
    struct Program
    {
        SeaGlsl::Program which = SeaGlsl::Program::Sky;
        SeaGlsl::Port port;
        VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        // ADR 0037: the same with REFLECT_RAYS, which reads two more sets
        // (the sun's, VulkanRays' pictures); made when first wanted
        VkPipelineLayout rayLayout = VK_NULL_HANDLE;
        VkPipeline rayPipeline = VK_NULL_HANDLE;
        VkFormat pipelineFormat = VK_FORMAT_UNDEFINED;
        int copies = 0; // sets a frame in flight
        struct Set
        {
            VkBuffer buffer = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            unsigned char *mapped = nullptr;
            VkDescriptorSet set = VK_NULL_HANDLE;
        };
        std::vector<Set> sets; // frame * copies + copy
    };
    // A picture drawn into and read: colour or depth.
    struct Picture
    {
        VulkanResources::Image colour, depth;
        VkExtent2D extent{};
    };
    // Writes a program's uniforms by name into one of its sets' buffers.
    // A name the block does not have, or values that do not fit it, are
    // written nowhere and noted in `error` (the first only).
    class Block final : public SeaUniforms::Setter
    {
      public:
        Block(const SeaGlsl::Port &port, unsigned char *to, std::string &error)
            : m_port(port), m_to(to), m_error(error)
        {
        }
        // (an array's elements each on 16 bytes in the block, as std140 has
        // them)
        void floats(const char *name, const float *values, int count) const override;
        void integer(const char *name, int value) const override;

      private:
        const SeaGlsl::Port &m_port;
        unsigned char *m_to;
        std::string &m_error;
    };
    // ... of its set `copy` for this frame in flight.
    Block block(const Program &program, int frame, int copy = 0);

    bool chooseDepthFormat(std::string &error);
    bool makeTextures(std::string &error);
    bool makeProgram(Program &program, SeaGlsl::Program which, int copies, std::string &error);
    // shape: the vertices and the SPIR-V; the rest from the program
    bool makePipeline(Program &program, VulkanResources::PipelineSetup shape, VkFormat colour,
                      VkFormat depth, bool depthTest, std::string &error);
    bool makePictures(VkExtent2D extent, std::string &error);
    bool makeMirror(VkExtent2D extent, std::string &error);
    void dropPicture(Picture &picture);
    void dropPictures();
    void writeSets();             // every set's samplers: the pictures as they now are
    void writeWaveSet(int frame); // ... the waves' in this frame's sets for the sea
    void writeWaveSet(const Program::Set &set);
    bool makeLandWaterPipeline(std::string &error);
    VulkanResources::PipelineSetup landWaterShape() const;
    // ADR 0037, stage 2: the three programs' pipelines with rays, once.
    bool makeRayPipelines(std::string &error);
    // Binds a program's pipeline and its set `copy` for the draw after:
    // with rays this frame, theirs (`plain`, the sea's land water: another
    // pipeline of the same program and its own with rays).
    void bindProgram(VkCommandBuffer commands, int frame, const Program &program, int copy,
                     VkPipeline plain, VkPipeline rays) const;
    bool makeMesh(float waterLevel, std::string &error);
    // the finer mesh for the height maps and the wave equation (OpenGL's
    // choice: by the model picked, even when its pictures are missing)
    bool fineMesh() const
    {
        return WaterWaves::fineMesh(m_waves.model());
    }
    void dropProgram(Program &program);
    void fillUniforms(int frame);
    void drawScene(VkCommandBuffer commands, int frame, int pass, Picture &target);
    // The sky's pipeline shape (the materials' picture named too: the sky
    // writes 0 there, SeaGlsl::port()).
    static VulkanResources::PipelineSetup skyShape();
    static VulkanResources::PipelineSetup wetShape();       // (step 9b, blended over)
    static VulkanResources::PipelineSetup materialsShape(); // (step 10d, added)
    bool makeSkyBehind(std::string &error);
    // A full screen quad's pipeline: OpenGL's corners, these shaders.
    static VulkanResources::PipelineSetup quadShape(const uint32_t *vertex, size_t vertexBytes,
                                                    const uint32_t *fragment, size_t fragmentBytes);
    // Copies the scene's colour and depth into m_copy (for the sea, and
    // under the water again after it), the scene left to be drawn into.
    void copyScene(VkCommandBuffer commands);

    // Step 8d (VulkanSeaUnderwater.cpp): the programs, the specks' and
    // bubbles' points, the pictures, the uniforms, and the drawing.
    bool startUnderwater(std::string &error);
    bool makeUnderwaterPictures(VkExtent2D half, std::string &error);
    void fillUnderwater(int frame, const SeaUniforms::Frame &scene);
    void recordParticles(VkCommandBuffer commands, int frame);
    // ... in a rendering of their own into the scene (colour and depth as
    // they are): with SSAO on they come after it (step 9b)
    void drawParticlesOver(VkCommandBuffer commands, int frame);
    // A rendering into the scene's colour and depth as they are, after the
    // last one's writes (viewport and scissor set): the particles' with
    // SSAO, the rain's (step 9c). The caller ends it.
    void beginOverScene(VkCommandBuffer commands);
    // Step 9c: the rain's streaks (m_rainWanted of them), inside such a
    // rendering.
    void recordRain(VkCommandBuffer commands, int frame);
    void drawUnderwater(VkCommandBuffer commands, int frame);
    // One full screen pass into `target` (its whole picture: what was there
    // is not kept), with a program's set `copy`, then made readable; counted
    // in `passes`.
    void quadPass(VkCommandBuffer commands, int frame, Program &program, int copy, Picture &target,
                  int &passes);

    // Step 9a (VulkanSeaPost.cpp): the programs, the pictures, the uniforms,
    // and the drawing (the night glow after the scene's copy, the bloom and
    // the god rays once the scene is finished).
    bool startPost(std::string &error);
    bool makePostPictures(VkExtent2D half, VkExtent2D quarter, std::string &error);
    void fillPost(int frame, const SeaUniforms::Frame &scene);
    void drawMurk(VkCommandBuffer commands, int frame);
    void drawBloom(VkCommandBuffer commands, int frame);
    // Cleared to black and left readable: a picture made anew that the last
    // pass or the sea may read before anything is drawn into it.
    void clearPicture(VkCommandBuffer commands, Picture &target);
    // Step 9b, right after the scene: the ambient occlusion, then the wet
    // ground (each only when wanted).
    void drawAmbientOcclusion(VkCommandBuffer commands, int frame);
    void drawWetGround(VkCommandBuffer commands, int frame);
    // Step 10d, after the water on land: the scene copied, the special
    // materials' reflections traced on it and added (when m_traced).
    void drawMaterialReflections(VkCommandBuffer commands, int frame);
    // The materials' picture's writes (one rendering's) done before the
    // next rendering draws into it.
    void materialBarrier(VkCommandBuffer commands);
    // One full screen pass blended over the scene's colour as it is (its
    // pipeline's Blend), the scene left to be drawn into; counted in
    // `passes`.
    void overScene(VkCommandBuffer commands, int frame, Program &program, int &passes);

    VulkanRenderer *m_renderer = nullptr;
    VkDevice m_device = VK_NULL_HANDLE;
    VulkanSun *m_sun = nullptr;
    int m_sunMaps = 0;   // its mapsMade() when the sets were last written
    int m_setWrites = 0; // (setWrites())
    std::vector<Drawer *> m_drawers;
    size_t m_ground = 0; // step 10n: drawers before the sky (setDrawers)
    bool m_on = true;

    VkFormat m_depthFormat = VK_FORMAT_UNDEFINED;
    Program m_sky, m_water, m_tonemap;
    // step 10n: the sky at the far end, after the ground: the depth tested
    // (equal passes), not written; m_sky's layout and sets
    VkPipeline m_skyBehind = VK_NULL_HANDLE;
    bool m_skyBehindDrawn = false;
    VkSampler m_linear = VK_NULL_HANDLE;  // clamped, blended: OpenGL's GL_LINEAR
    VkSampler m_nearest = VK_NULL_HANDLE; // clamped: the depth (GL_NEAREST)
    SeaPlan::CoastArea m_coastArea;
    SeaPlan::Wake m_wake;
    SeaPlan::EraGrade m_era;
    VulkanResources::Image m_coast; // SeaPlan::coastField, RGBA16F
    // ADR 0045: what has been woken (SeaPlan::Wake::painted), R8, and a
    // buffer for each frame to fill it from
    static constexpr uint32_t kWakeSize = 1024;
    VulkanResources::Image m_wakeMap;
    std::vector<VkBuffer> m_wakeBuffers;
    std::vector<VkDeviceMemory> m_wakeMemory;
    std::vector<void *> m_wakeMapped;
    uint32_t m_wakeVersion = 0;
    void fillWakeMap(VkCommandBuffer commands, int frame);
    VulkanResources::Image m_blank2d, m_blank3d; // for the samplers 8a leaves unused

    Picture m_reflection, m_scene, m_copy;
    bool m_freshPictures = false; // made since the last prepare(): clear the ones read unmade
    // under the water (step 8d)
    Program m_shaftMap, m_shafts, m_shaftBlur, m_fog, m_particles;
    Picture m_shaftNear, m_shaftFar; // SeaPlan::kShaftTexels a side, four depths each
    Picture m_rays, m_raysAcross;    // half size: the shafts, and the first blur's
    // the specks' seeds, then the bubbles, then the rain's streaks (9c)
    VkBuffer m_points = VK_NULL_HANDLE;
    VkDeviceMemory m_pointsMemory = VK_NULL_HANDLE;
    uint32_t m_bubbles = 0;
    uint32_t m_rainFirst = 0; // the first streak's vertex in m_points
    std::vector<float> m_bubbleSources;
    // after the scene (step 9a)
    Program m_bright, m_blur, m_murkCopy, m_godRays;
    Picture m_bloom, m_bloomAcross; // half size: the bright part, blurred (OpenGL's m_halfA, B)
    Picture m_murk, m_murkAcross;   // a quarter: what is under the sea, blurred
    // (the god rays go into m_rays, as OpenGL's: under the water, where the
    // shafts use it, there are none)
    bool m_bloomOn = true;
    bool m_godRaysOn = true;
    SeaPlan::GodRays m_rayPlan; // this frame's
    bool m_murkWanted = false;
    int m_bloomPasses = 0, m_murkPasses = 0;
    bool m_godRaysDrawn = false;
    // right after the scene (step 9b): the SSAO (into m_bloom, blurred
    // through m_bloomAcross with the shafts' blur, sets 2 and 3), its
    // multiply into the scene, and the wet ground over it
    Program m_ssao, m_aoApply, m_wet;
    bool m_ssaoOn = true;
    RenderPlan::WaterReflections m_reflectionsPlan;
    RenderPlan::Underwater m_underwaterPlan;
    RenderPlan::Ssao m_ssaoPlan;
    RenderPlan::Particles m_particlesPlan;
    RenderPlan::Clouds m_cloudsPlan;
    int m_renderScale = 100;
    VulkanDlss m_dlss;
    int m_dlssMode = 0, m_cameraId = 0;
    bool m_reconstructed[VulkanRenderer::kMaxFramesInFlight]{};
    // Whether this frame's sea reads the mirrored picture
    bool mirrorRead() const;
    // This frame's rays (m_raysTraced), for the wet ground and the water:
    // Water Reflections Off, or for the water World > Reflect: Sky, is left
    // as it is without them.
    bool wetByRays() const
    {
        return m_raysTraced && m_reflectionsPlan.mirror;
    }
    bool waterByRays() const
    {
        return wetByRays() && !m_skyMapped;
    }
    int m_mirrorDivisor = 4; // the mirrored picture's, as made
    bool m_mirrorDrawn = false;
    bool m_wetWanted = false; // this frame's
    int m_aoPasses = 0;
    bool m_wetDrawn = false;
    // the rain (step 9c): m_particles' pipeline with lines, its third set
    VkPipeline m_rainLines = VK_NULL_HANDLE;
    int m_rainWanted = 0; // this frame's streaks (SeaPlan::rainStreaks), 0: none
    int m_rainDrawn = 0;
    int m_seeThroughDraws = 0;
    // the special materials' traced reflections (step 10d): the picture
    // the light shader and the water leave them in (full size; the
    // reflection draws into its corner, nothing kept), and the pass
    Picture m_material;
    Program m_materials;
    bool m_traced = false; // this frame's (VulkanSun::materialsTraced)
    int m_materialPasses = 0;
    VkBuffer m_quad = VK_NULL_HANDLE; // the full screen quad (two triangles)
    VkDeviceMemory m_quadMemory = VK_NULL_HANDLE;
    // The sea's two meshes: the grid of quads (the Gerstner waves) and the
    // finer one (the height maps, the wave equation); x, y, z and the
    // cell's width a vertex, as triangles.
    struct Mesh
    {
        VkBuffer vertices = VK_NULL_HANDLE, indices = VK_NULL_HANDLE;
        VkDeviceMemory vertexMemory = VK_NULL_HANDLE, indexMemory = VK_NULL_HANDLE;
        uint32_t indexCount = 0;
        int quads = 0; // (two triangles each)
    };
    Mesh m_coarseMesh, m_fineMesh;
    float m_meshLevel = 0.0f;
    bool m_hasMesh = false;
    VulkanWaves m_waves;

    // the next frame
    float m_projection[16] = {}, m_view[16] = {}, m_mirrorView[16] = {};
    float m_eye[3] = {0.0f, 0.0f, 0.0f};
    float m_waterLevel = -1.0f;
    float m_time = 0.0f;
    bool m_underwater = false;
    bool m_skyMapped = false; // World > Reflect: Sky
    bool m_prepared[VulkanRenderer::kMaxFramesInFlight] = {};
    int m_sceneDraws = 0;
    int m_seaQuads = 0;
    int m_landWaterDraws = 0;
    bool m_landWaterCopied = false;
    // the water on land: the sea's shaders, the blocks' vertices (step 8e)
    VkPipeline m_landWater = VK_NULL_HANDLE;
    // ADR 0037, stage 2
    VkPipeline m_landWaterRays = VK_NULL_HANDLE;
    bool m_wantRays = false, m_raysTraced = false;
    bool m_lightTraced = false;
    VulkanAverage m_average;
    int m_sample = 0;
    std::string m_averageError;
    std::string m_rayError;
    int m_particlesDrawn = 0;
    int m_underwaterPasses = 0;
    bool m_firstScene = true; // no drawer has drawn yet this frame
    std::string m_uniformError;
    std::string m_error;
    std::string m_toneError; // (kept apart: prepare() clears m_error each frame)
    bool m_drew = false;
};
