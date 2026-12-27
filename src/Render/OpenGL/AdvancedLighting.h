/************************************************************************
     File:        AdvancedLighting.h

     Comment:     Optional high quality lighting for the TrainView.

                  * Shadow mapping: the scene is rendered once from the
                    sun (or moon) into a depth texture, and every pixel
                    then checks that texture to know whether it is lit.
                    Percentage-closer filtering softens the edges.
                  * Per-pixel Blinn-Phong lighting with a sky/ground
                    hemisphere ambient term, gamma correction and
                    distance fog.
                  * A time-of-day sun that moves across the sky, orange
                    and golden near the horizon, and a cool blue moon
                    with its ambient light at night.
                  * A spotlight headlight attached to the front of the
                    train.
                  * Below the water level: sunlight absorbed with depth
                    (red first) and focused into moving caustics.
                  * Special materials (Materials.h), tagged in texture
                    unit 2's coordinate: steel, gold, gems, glass, ice
                    and the like, each with its own roughness, metalness,
                    clear coat, glints and thin-film colours, mirroring
                    the sky (or, traced on screen, the scene: PostEffects).
                  * Optional per-vertex data in texture unit 1's
                    coordinate: glow, sway, crystal light and sky light
                    (OceanWorld bakes these; other code leaves the
                    default, which changes nothing). Texels with alpha
                    below 0.5 are cut out.

                  The geometry is still drawn with the fixed function
                  (glBegin/glEnd) calls used everywhere else. The GLSL
                  1.20 shaders read the built-in gl_Vertex, gl_Normal and
                  gl_Color attributes, so no drawing code has to change.
                  If the shaders or the framebuffer cannot be created,
                  init() returns false and the caller keeps the original
                  rendering path.

*************************************************************************/
#pragma once

#include <cstdint>

#include "SunLight.h"

class AdvancedLighting
{
  public:
    // Cached state of the coarse shadow map (SunLight.h).
    using FarShadowState = ::FarShadowState;

    AdvancedLighting();

    // Call when the OpenGL context was recreated: the old object names are gone.
    void invalidate();
    // Marks the cached coarse shadow map stale (e.g. when switching worlds).
    void invalidateFarShadow();

    // Does a sphere (centre, radius) reach past kFineShadowCore of the fine
    // map centred on fineCenter, as seen from the light? Then its shadow
    // falls (partly) where the coarse map is used. No OpenGL needed.
    static bool reachesPastFineShadow(const float lightDir[3], const float fineCenter[3],
                                      const float centre[3], float radius)
    {
        return SunLight::reachesPastFineShadow(lightDir, fineCenter, centre, radius);
    }

    // Creates the shaders and the shadow framebuffer the first time it is called
    // with a current context. Returns false if this GPU cannot run them.
    bool init();
    // The same a step at a time (a shader program is one: the driver may take
    // long over it), so a loading screen can be drawn between them. True once
    // nothing is left to make: init() then says at once how it went.
    bool initStep();

    // The sky colour for the given time of day, in display (gamma) space.
    static void skyColor(float timeOfDay, float rgb[3])
    {
        SunLight::skyColor(timeOfDay, rgb);
    }

    // Works out the sun, sky and shadow camera for this frame (SunLight::plan).
    // Call it first.
    void prepare(const LightingFrame &frame);

    // Off by default. While on (renderAdvancedFrame), the coarse map is kept
    // without the train, and the train is stamped on a copy of it only when
    // it moves there: a third shadow pass, cascade 2, where the caller draws
    // the train alone (when farShadowHasTrain()) and nothing else. A far
    // train then costs a copy and the train each frame, not the whole
    // world drawn into the coarse map again. Call it before prepare().
    void setStampFarTrain(bool on);

    // Video Settings > Shadows (RenderPlan::shadows): the fine and the
    // coarse maps' sizes in texels a side, farSize 0 for no coarse map.
    // 2048 and 4096 until told; before init(), the sizes it makes. A
    // change makes them again (empty until their next passes). Sizes the
    // card cannot make fall back to 2048 and 4096, not tried again until
    // other sizes are asked for. Call it before prepare().
    void setShadowSizes(int fineSize, int farSize);
    int fineShadowSize() const
    {
        return m_shadowSize;
    }
    int farShadowSize() const // 0: no coarse map
    {
        return m_farTexture ? m_farSize : 0;
    }

    // Off by default. While on (renderAdvancedFrame), prepare() works the
    // cloud shadows (skyCloudShadow, five noise lookups) out once a frame
    // into a map round the focus, which the light shader reads instead of
    // working them out again for each pixel of each pass; past the map it
    // still works them out. Call it before prepare().
    void setBakeCloudShadows(bool on)
    {
        m_bakeClouds = on;
    }
    // Clouds Off (RenderPlan::clouds): no cloud shadows at all, nothing
    // baked (the shader reads uCloudArea.w < 0 as none). On by default.
    void setCloudShadows(bool on)
    {
        m_cloudShadows = on;
    }

    const SkyState &sky() const
    {
        return m_plan.sky;
    }
    // This frame's sums, as prepare() worked them out.
    const SunLight::Plan &plan() const
    {
        return m_plan;
    }
    // The ambient light from the sky and from the ground this frame (linear).
    const float *skyAmbient() const
    {
        return m_plan.skyAmbient;
    }
    const float *groundAmbient() const
    {
        return m_plan.groundAmbient;
    }
    unsigned int shadowTexture() const
    {
        return m_shadowTexture;
    }
    const float *lightMatrix() const
    {
        return m_plan.fine.matrix;
    }
    bool shadowMapValid() const
    {
        return m_shadowMapValid;
    }
    unsigned int farShadowTexture() const
    {
        return m_farTexture;
    }
    const float *farMatrix() const
    {
        return m_plan.coarse.matrix;
    }
    bool farShadowValid() const
    {
        return m_plan.farUsed && m_farState.valid;
    }

    // The train headlight as set up by the last begin(): is it on, where
    // it is and which way it points.
    bool headlightOn() const
    {
        return m_headOn;
    }
    const float *headlightPosition() const
    {
        return m_plan.headPos;
    }
    const float *headlightDirection() const
    {
        return m_plan.headDir;
    }

    // Shadow pass, once for each cascade (0: the fine map round the camera,
    // 1: the coarse one out to kFarShadowReach; shadowCascades() says how
    // many this frame uses, and cascadeNeedsUpdate() whether that cascade
    // needs to be redrawn this frame). Between these two calls the caller
    // draws every shadow caster with colours off. Both matrix stacks, the
    // viewport and the framebuffer are restored by endShadowPass().
    int shadowCascades() const
    {
        return m_plan.farUsed ? (stamping() ? 3 : 2) : 1;
    }
    bool cascadeNeedsUpdate(int cascade) const
    {
        if (cascade == 2)
            return m_plan.farUsed && m_stamp.needed;
        return cascade == 1 ? (m_plan.farUsed && m_plan.farNeedsUpdate) : true;
    }
    // Does this frame's coarse map draw the train? Only while the train's
    // shadow reaches past the fine map; otherwise the coarse map stays
    // cached without it. While the train is stamped apart
    // (setStampFarTrain), only in the stamp's pass.
    bool farShadowHasTrain() const
    {
        return m_plan.farUsed && m_plan.farTrain && (!stamping() || m_cascade == 2);
    }
    bool inCoarseShadowPass() const
    {
        return m_inShadowPass && m_cascade >= 1;
    }
    void beginShadowPass(int cascade = 0);
    void endShadowPass();

    // Main pass. Call begin() with the camera view matrix on GL_MODELVIEW (right
    // after setting up the projection), draw the scene, then call end().
    void begin(const LightingFrame &frame);
    void end();

    // While see-through surfaces (the island's water and glass) are drawn:
    // their alpha blends them. Otherwise the alpha of a solid surface carries
    // how open it is to the rain, for the wet ground pass (PostEffects).
    // Does nothing when the shader is not active.
    void setTranslucent(bool translucent);

    bool active() const
    {
        return m_active;
    }

  private:
    void releaseFramebuffer();
    // the fine and coarse shadow maps (and the coarse one's train-free copy)
    // at m_shadowSize and m_farSize; false if the fine one cannot be made
    bool makeShadowMaps();
    bool makeShadowMapsOrHigh();
    // initStep()'s
    static bool canInit();
    bool makeLightProgram(int k);
    bool makeTargets();
    void makeCloudShadows();
    void releaseShadowMaps();

    int m_initStep; // initStep()'s next one
    bool m_ok;
    bool m_active;
    bool m_shadowMapValid;
    bool m_inShadowPass = false; // between beginShadowPass() and endShadowPass()
    int m_cascade = 0;           // the one being drawn
    FarShadowState m_farState;

    // The train stamped on the coarse map (setStampFarTrain): asked for,
    // and when and where (SunLight::TrainStamp, shared with Vulkan).
    bool stamping() const
    {
        return m_stampTrain && m_farBaseTexture;
    }
    // The cloud shadows' map (setBakeCloudShadows): x and z of its corner,
    // 1 / how far it reaches, and 1 while it holds this frame's.
    void bakeCloudShadows(const LightingFrame &frame);
    bool m_bakeClouds = false;
    bool m_cloudShadows = true;
    float m_cloudArea[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    unsigned int m_cloudProgram = 0;
    unsigned int m_cloudFbo = 0;
    unsigned int m_cloudTexture = 0;

    bool m_stampTrain = false;
    SunLight::TrainStamp m_stamp;

    // The same lighting shader twice: kCutout throws away the texels a
    // cut-out texture leaves open (plants, leaves); kOpaque has no discard at
    // all, so the graphics card can test and write the depth before it runs
    // the shader, and a block hidden behind others costs no lighting.
    // BlockMesh::Arena::draw picks kOpaque for the textures with no holes.
    enum
    {
        kCutout = 0,
        kOpaque = 1
    };
    unsigned int m_programs[2] = {0, 0};
    unsigned int m_shadowFbo;
    unsigned int m_shadowTexture;
    int m_shadowSize;
    unsigned int m_farFbo;
    unsigned int m_farTexture;
    // the coarse map without the train, the train stamped on a copy of it
    // (m_farTexture) while stamping()
    unsigned int m_farBaseFbo;
    unsigned int m_farBaseTexture;
    int m_farSize;
    // the sizes Video Settings asks for (setShadowSizes), kept through
    // invalidate(); the coarse 4096 over kFarShadowReach gives texels of about
    // a third of a unit
    int m_wantShadowSize = 2048, m_wantFarSize = 4096;
    int m_previousFbo;

    // Where each uniform is in one of the two programs (compiled apart, the
    // driver may number them differently).
    struct Uniforms
    {
        int invView = -1;
        int lightMatrix = -1;
        int shadowMap = -1;
        int farMatrix = -1;
        int farShadowMap = -1;
        int farOn = -1;
        int farTexel = -1;
        int farNormalOffset = -1;
        int farDepthBias = -1;
        int shadowsOn = -1;
        int shadowTexel = -1;
        int normalOffset = -1;
        int depthBias = -1;
        int lightDir = -1;
        int lightColor = -1;
        int skyAmbient = -1;
        int groundAmbient = -1;
        int fogColor = -1;
        int sunDir = -1;
        int sunColor = -1;
        int dusk = -1;
        int fogDensity = -1;
        int headlightOn = -1;
        int headPos = -1;
        int headDir = -1;
        int guidePos = -1, guideColor = -1;
        int headColor = -1;
        int hdr = -1;
        int time = -1;
        int view = -1;
        int texture = -1;
        int waterLevel = -1;
        int blockLightColor = -1;
        int wetness = -1;
        int translucent = -1;
        int daylight = -1;
        int materialsOn = -1;
        int matReflect = -1;
        int matA = -1;
        int matB = -1;
        int zenith = -1;
        int horizon = -1;
        int night = -1;
        int overcast = -1;
        int cloudMap = -1;
        int cloudArea = -1;
    };
    Uniforms m_uniforms[2];
    static Uniforms locate(unsigned int program);
    void deletePrograms();
    void setUniforms(const Uniforms &u, const LightingFrame &frame, const float view[16],
                     const float invView[16]);
    bool m_clipping = false; // begin() turned on GL_CLIP_PLANE0 (the mirrored picture)

    // Results of prepare() (SunLight::plan), kept between the shadow and the
    // main passes, and the coarse map's camera between frames.
    SunLight::Plan m_plan;
    bool m_headOn; // the headlight as begin() last set it
};
