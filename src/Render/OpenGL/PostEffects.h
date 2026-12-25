/************************************************************************
     File:        PostEffects.h

     Comment:     Shader-pack style effects on top of AdvancedLighting.

                  The scene is rendered into an HDR (16-bit float) frame
                  buffer and finished by full screen passes:

                  * Sky: gradient, a golden-hour glow along the horizon,
                    square sun and moon, stars at night and drifting
                    procedural clouds lit by the low sun.
                  * Water: an ocean around the island with animated wave
                    normals, planar reflection (the scene is rendered a
                    second time, mirrored), refraction of the sea bed,
                    depth-based colour absorption, Fresnel, sun glints,
                    shadows and shore foam. The waves are Gerstner waves,
                    the course's height maps or the wave equation
                    (WaterSurface.h, World > Waves).
                  * Under water (camera below the surface): blue distance
                    fog, light shafts traced through the shadow map and
                    the caustics, drifting specks and rising bubbles, and
                    the surface seen from below with Snell's window.
                  * Material reflections: gold, steel, ice and gems
                    (Materials.h) mirror what is on screen, traced
                    through the depth buffer as the sea does, the sky
                    where the ray finds nothing.
                  * SSAO: screen space ambient occlusion from the depth
                    buffer darkens creases and contact areas.
                  * Bloom: bright pixels glow.
                  * God rays: light shafts streaming from the sun past
                    the trees and the train.
                  * ACES filmic tone mapping and a soft vignette.

                  renderAdvancedFrame() runs the whole frame. The caller
                  only supplies how to draw the ground and the objects,
                  so the existing drawing code is reused unchanged.

*************************************************************************/
#pragma once

#include <vector>

#include "AdvancedLighting.h"
#include "RenderPlan.h"
#include "WaterSurface.h"

struct EffectToggles
{
    bool water = true;
    // the water mirrors and shows through itself only the sky map (no
    // reflection pass, no screen-space reflections, no scene behind it)
    bool skyMapped = false;
    bool bloom = true;
    bool godRays = true;
    bool ssao = true;
    int style = 0; // Video Settings > Style: 0 none, 1 toon, 2 sketch, 3 painterly
    // Video Settings > Water Reflections and Underwater (ADR 0032 phase 3)
    RenderPlan::WaterReflections reflections;
    RenderPlan::Underwater underwater;
    // ... and SSAO's points, Particles and Clouds (phase 3c)
    RenderPlan::Ssao ssaoPlan;
    RenderPlan::Particles particles;
    RenderPlan::Clouds clouds;
};

// What renderAdvancedFrame() needs to draw the scene.
class SceneCallbacks
{
  public:
    virtual ~SceneCallbacks()
    {
    }
    // The island's ground (the floor).
    virtual void drawGround() = 0;
    // Everything on the ground. shadowPass: draw without setting colours.
    virtual void drawObjects(bool shadowPass) = 0;
    // The train alone, for the shadow pass that stamps it on the coarse map
    // (AdvancedLighting::setStampFarTrain).
    virtual void drawTrainShadow()
    {
    }
    // The sea floor and what lies on it; only called while the water is on.
    virtual void drawUnderwater(bool shadowPass)
    {
        (void)shadowPass;
    }
    // The see-through water on land (ponds, streams, falls): only where its
    // faces are, the sea's shader colours them. While waterLater is set
    // (drawing the scene the post effects then finish), drawObjects()
    // leaves that water out.
    virtual void drawSurfaceWater()
    {
    }
    // Would drawSurfaceWater() draw anything with the current matrices? When
    // not, drawSurfaceWater skips the copy of the whole picture it needs.
    virtual bool surfaceWaterInView()
    {
        return true;
    }
    // May the eye be in that water? Then drawSurfaceWater() is called twice:
    // for the faces seen from outside, and, with those in the picture that
    // is looked through, for the ones round the eye.
    virtual bool surfaceWaterRound(const float eye[3])
    {
        (void)eye;
        return false;
    }
    bool waterLater = false;
    // While the mirrored picture for the water is drawn: the water's height.
    // That pass clips away everything below it (LightingFrame::clipBelowY),
    // so what lies wholly below it may be left out (drawUnderwater()).
    float clipBelowY = -1e9f;
};

class PostEffects
{
  public:
    PostEffects();

    void invalidate();
    bool init();
    // The same a shader program at a time, as AdvancedLighting::initStep(),
    // and how far it is, 0 to 1, for a loading screen.
    bool initStep();
    float initProgress() const;

    // Height of the sea.
    float waterLevel;
    // How the sea's surface moves (World > Waves), and the wave equation's
    // disturbances.
    WaterSurface &surface()
    {
        return m_surface;
    }
    // Points bubbles rise from (x, y, z for each), seen under water.
    std::vector<float> bubbleSources;

    // --- steps used by renderAdvancedFrame(), in order ---
    // Water Reflections and Underwater (RenderPlan): before beginFrame(),
    // which makes the mirrored picture again at another size
    void setWaterDetail(const RenderPlan::WaterReflections &reflections,
                        const RenderPlan::Underwater &underwater);
    // SSAO's points, Particles and Clouds (RenderPlan, phase 3c)
    void setEffectDetail(const RenderPlan::Ssao &ssao, const RenderPlan::Particles &particles,
                         const RenderPlan::Clouds &clouds);
    void beginFrame(int width, int height);
    void beginReflection();
    void endReflection();
    void beginScene();
    // behind: only where nothing is drawn yet (the depth still cleared), as
    // the far plane, after the ground: the sky's shader then runs only
    // where the sky shows. Only into the scene's colour, and the program
    // in use stays bound.
    void drawSky(const SkyState &sky, float time, bool behind = false);
    void setUnderwaterCamera(const float cameraPos[3], const SkyState &sky);
    // Video Settings > Style (EffectToggles::style), drawn by finish().
    void setStyle(int style)
    {
        m_style = style;
    }
    // World > Reflect: the scene drawn in passes, or the sky map alone.
    void setSkyMapped(bool skyMapped)
    {
        m_skyMapped = skyMapped;
    }
    void applySSAO();
    // Between these two, the scene's second colour target takes what the
    // light shader writes for the special materials (MaterialOptics.h).
    // The water drawn after them (drawWater(), drawSurfaceWater()) clears
    // that target where it covers a material, until
    // applyMaterialReflections(). False when the target could not be made:
    // then the materials only mirror the sky.
    bool materialsReady() const
    {
        return m_materialTarget != 0;
    }
    void beginMaterials();
    void endMaterials();
    // Adds what the special materials mirror, traced on screen (after the
    // scene pass that was drawn between beginMaterials() and endMaterials()).
    void applyMaterialReflections(const AdvancedLighting &lighting);
    void drawParticles(const SkyState &sky, float time);
    // Reflections on rain-soaked ground and walls (wetness 0..1), only where
    // the scene's alpha says the rain reaches; rain 0..1 rings the puddles.
    // What is on screen is traced in them only at Water Reflections High and
    // up (RenderPlan::WaterReflections::screenSpace), else they mirror the sky.
    void applyWetGround(const AdvancedLighting &lighting, float wetness, float rain, float time);
    // rain 0..1 adds drop rings to the surface.
    void drawWater(const AdvancedLighting &lighting, float time, bool orthographic, bool underwater,
                   float rain);
    // The water on land (scene.drawSurfaceWater()) as the sea is drawn:
    // see-through, with ripples, reflections and sun glints.
    void drawSurfaceWater(const AdvancedLighting &lighting, float time, bool orthographic,
                          float rain, SceneCallbacks &scene);
    void drawRain(const SkyState &sky, float time, float rain);
    void applyUnderwater(const AdvancedLighting &lighting, float time);
    // The bloom (bloom), the god rays (godRays) and the tone map into the
    // output.
    void finish(const SkyState &sky, bool bloom, bool godRays, bool underwater);

  private:
    void makePart(int part); // initStep()'s
    bool findUniforms();

    struct Target
    {
        unsigned int fbo = 0;
        unsigned int color = 0;
        unsigned int depth = 0; // texture, or renderbuffer when depthIsRenderbuffer
        bool depthIsRenderbuffer = false;
        int width = 0;
        int height = 0;
    };

    void createTarget(Target &t, int width, int height, bool withDepth, bool depthRenderbuffer);
    void releaseTarget(Target &t);
    // applyUnderwater()'s steps: the light shafts (their steps as
    // Underwater says, RenderPlan::underwater), then the fog
    void drawShafts(const AdvancedLighting &lighting, const float invViewProj[16], float time);
    void fogUnderwater(const AdvancedLighting &lighting, const float invViewProj[16]);
    void releaseTargets();
    void bindTarget(const Target &t);
    void fullscreenQuad();
    void blur(Target &src, Target &tmp, float radius);
    void bilateralBlur(Target &src, Target &tmp, unsigned int depthTex, float radius);
    void buildWaterMesh();
    void buildFineWaterMesh();
    void buildCoastSdf();
    // copies the scene so far for the water to look through
    void copyScene(bool murk);
    // binds the water's program and sets what the sea and the water on land
    // share; island: 1 for the water on land
    void useWaterProgram(const AdvancedLighting &lighting, float time, bool orthographic,
                         bool underwater, float rain, int island);

    int m_initStep; // initStep()'s next one
    bool m_ok;
    int m_style = 0;
    bool m_skyMapped = false;
    int m_width;
    int m_height;
    int m_outputFbo;
    int m_outputViewport[4];

    Target m_scene;                // HDR colour + depth of the main view
    unsigned int m_materialTarget; // ... and its second colour (MaterialOptics.h)
    bool m_materialsBound;         // drawing into both
    bool m_materialsPending;       // written this frame, not yet traced
    void coverMaterials(bool on);  // the water draws into both
    Target m_copy;                 // copy of m_scene before the water (refraction)
    Target m_reflection;           // mirrored view, a share of the size (m_mirrorDivisor)
    int m_mirrorDivisor = 4;       // ... the one it was made with
    RenderPlan::WaterReflections m_reflectionsPlan;
    RenderPlan::Underwater m_underwaterPlan;
    RenderPlan::Ssao m_ssaoPlan;
    RenderPlan::Particles m_particlesPlan;
    RenderPlan::Clouds m_cloudsPlan;
    Target m_halfA;   // AO, then bloom
    Target m_halfB;   // blur temporary
    Target m_rays;    // god rays, or the light shafts under water
    Target m_murk;    // m_copy blurred at a quarter size: light spread in the sea
    Target m_murkTmp; // its blur temporary
    Target m_styled;  // the composite's picture, for Video Settings > Style (made when first used)
    Target m_black;   // Sketch's black point, one texel (made when first used)
    Target m_shaftNear; // the shaft map round the camera, 4 depths each ...
    Target m_shaftFar;  // ... see kShaftMapFragment

    unsigned int m_skyProgram;
    unsigned int m_waterProgram;
    unsigned int m_ssaoProgram;
    unsigned int m_aoApplyProgram;
    unsigned int m_brightProgram;
    unsigned int m_blurProgram;
    unsigned int m_shaftBlurProgram;
    unsigned int m_raysProgram;
    unsigned int m_compositeProgram;
    unsigned int m_styleProgram; // kStyleFragment
    unsigned int m_blackProgram; // kBlackPointFragment (Sketch)
    int m_blackLoc;              // its uPicture
    unsigned int m_underwaterProgram;
    unsigned int m_shaftsProgram;
    unsigned int m_shaftMapProgram;
    unsigned int m_particleProgram;
    unsigned int m_wetProgram;
    unsigned int m_materialProgram;
    unsigned int m_murkProgram;
    unsigned int m_waterList;     // display list of the surface mesh
    unsigned int m_fineWaterList; // the finer one for the height maps and the wave equation
    unsigned int m_coastSdf;      // bilinear offshore distance field (WorldShape::inland)
    WaterSurface m_surface;

    struct SkyLocs
    {
        int invViewProj = -1, sunDir = -1, moonDir = -1, sunColor = -1, zenith = -1, horizon = -1;
        int day = -1, dusk = -1, time = -1, overcast = -1, cloudQuality = -1;
    } m_skyLoc;
    struct SsaoLocs
    {
        int depth = -1, proj = -1, invProj = -1, texel = -1, radius = -1, samples = -1;
    } m_ssaoLoc;
    struct AoApplyLocs
    {
        int ao = -1, texel = -1, strength = -1;
    } m_aoApplyLoc;
    struct WetLocs
    {
        int refraction = -1, depth = -1, proj = -1, invProj = -1, invView = -1, texel = -1;
        int wetness = -1, rain = -1, ssrOn = -1, time = -1, waterLevel = -1, zenith = -1,
            horizon = -1;
        int sunDir = -1, moonDir = -1, sunColor = -1, day = -1, dusk = -1, overcast = -1;
        int lightDir = -1, lightColor = -1, cloudQuality = -1;
    } m_wetLoc;
    struct MaterialLocs
    {
        int material = -1, refraction = -1, depth = -1, proj = -1, invProj = -1, invView = -1;
        int texel = -1, zenith = -1, horizon = -1, sunDir = -1, sunColor = -1, dusk = -1;
        int skyAmbient = -1, groundAmbient = -1;
    } m_materialLoc;
    struct MurkLocs
    {
        int src = -1, depth = -1, invProj = -1, worldY = -1, waterLevel = -1, texel = -1;
    } m_murkLoc;
    struct WaterLocs
    {
        int reflection = -1, refraction = -1, depth = -1, shadowMap = -1, coastSdf = -1;
        int lightMatrix = -1, shadowsOn = -1, shadowTexel = -1, proj = -1, invProj = -1, view = -1;
        int screen = -1, camPos = -1, time = -1, lightDir = -1, lightColor = -1, zenith = -1;
        int horizon = -1, sunDir = -1, moonDir = -1, sunColor = -1, day = -1, dusk = -1;
        int overcast = -1, waterLevel = -1, night = -1, fogDensity = -1, under = -1;
        int cloudQuality = -1;
        int deepColor = -1, ssrOn = -1, planarOn = -1, rain = -1, island = -1, center = -1,
            waveReach = -1;
        int murk = -1;
        int skyOnly = -1;
    } m_waterLoc;
    struct ParticleLocs
    {
        int camPos = -1, time = -1, box = -1, pointScale = -1, waterLevel = -1, mode = -1;
        int color = -1;
    } m_particleLoc;
    struct ShaftMapLocs
    {
        int mapCenter = -1, mapSize = -1, time = -1, depths = -1;
    } m_shaftMapLoc;
    struct ShaftsLocs
    {
        int shaftNear = -1, shaftFar = -1, mapCenter = -1, mapSize = -1, depth = -1, shadowMap = -1;
        int lightMatrix = -1, shadowsOn = -1, farShadowMap = -1, farMatrix = -1, farOn = -1;
        int invViewProj = -1, camPos = -1, lightDir = -1, lightColor = -1, waterLevel = -1;
        int time = -1, headOn = -1, headPos = -1, headDir = -1, steps = -1;
    } m_shaftsLoc;
    struct UnderwaterLocs
    {
        int scene = -1, depth = -1, shafts = -1, invViewProj = -1, camPos = -1, shallowColor = -1;
        int deepColor = -1, lightDir = -1, lightColor = -1, waterLevel = -1;
    } m_underwaterLoc;
    struct BlurLocs
    {
        int src = -1, step = -1;
    } m_blurLoc;
    struct ShaftBlurLocs
    {
        int src = -1, depth = -1, invProj = -1, step = -1;
    } m_shaftBlurLoc;
    struct BrightLocs
    {
        int scene = -1, texel = -1;
    } m_brightLoc;
    struct RaysLocs
    {
        int depth = -1, scene = -1, sunUV = -1, aspect = -1;
    } m_raysLoc;
    struct CompositeLocs
    {
        int scene = -1, bloom = -1, rays = -1, bloomOn = -1, rayColor = -1, exposure = -1;
        int vibrance = -1;
        int under = -1;
    } m_compositeLoc;
    struct StyleLocs
    {
        int picture = -1, scene = -1, depth = -1, invProj = -1, texel = -1, style = -1, under = -1;
        int black = -1;
    } m_styleLoc;

    float m_camera[3];       // camera position, set by setUnderwaterCamera()
    float m_deepColor[3];    // colour of the water looking down ...
    float m_shallowColor[3]; // ... and looking up towards the surface
    std::vector<float> m_specks;
    std::vector<float> m_rainSeeds; // SeaPlan::rainSeeds(), made the first time it rains

    // Camera of the main view, captured in beginScene().
    float m_view[16];
    float m_proj[16];
    float m_invProj[16];
};

// Draws one frame with shadows, the lighting shader and the post effects.
// Expects the camera projection on GL_PROJECTION and the view on GL_MODELVIEW.
// When the post effects are all off (or unavailable) it draws straight to the
// window like before.
void renderAdvancedFrame(AdvancedLighting &lighting, PostEffects &effects, LightingFrame frame,
                         const EffectToggles &toggles, int width, int height,
                         SceneCallbacks &scene);
