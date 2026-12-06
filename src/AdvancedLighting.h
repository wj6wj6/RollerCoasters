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

    // The sky colour for the given time of day, in display (gamma) space.
    static void skyColor(float timeOfDay, float rgb[3])
    {
        SunLight::skyColor(timeOfDay, rgb);
    }

    // Works out the sun, sky and shadow camera for this frame (SunLight::plan).
    // Call it first.
    void prepare(const LightingFrame &frame);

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
        return m_plan.farUsed ? 2 : 1;
    }
    bool cascadeNeedsUpdate(int cascade) const
    {
        return cascade == 1 ? (m_plan.farUsed && m_plan.farNeedsUpdate) : true;
    }
    // Does this frame's coarse map draw the train? Only while the train's
    // shadow reaches past the fine map; otherwise the coarse map stays
    // cached without it.
    bool farShadowHasTrain() const
    {
        return m_plan.farUsed && m_plan.farTrain;
    }
    bool inCoarseShadowPass() const
    {
        return m_inShadowPass && m_cascade == 1;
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

    bool m_triedInit;
    bool m_ok;
    bool m_active;
    bool m_shadowMapValid;
    bool m_inShadowPass = false; // between beginShadowPass() and endShadowPass()
    int m_cascade = 0;           // the one being drawn
    FarShadowState m_farState;

    unsigned int m_program;
    unsigned int m_shadowFbo;
    unsigned int m_shadowTexture;
    int m_shadowSize;
    unsigned int m_farFbo;
    unsigned int m_farTexture;
    int m_farSize;
    int m_previousFbo;

    int m_locInvView;
    int m_locLightMatrix;
    int m_locShadowMap;
    int m_locFarMatrix;
    int m_locFarShadowMap;
    int m_locFarOn;
    int m_locFarTexel;
    int m_locFarNormalOffset;
    int m_locFarDepthBias;
    int m_locShadowsOn;
    int m_locShadowTexel;
    int m_locNormalOffset;
    int m_locDepthBias;
    int m_locLightDir;
    int m_locLightColor;
    int m_locSkyAmbient;
    int m_locGroundAmbient;
    int m_locFogColor;
    int m_locSunDir;
    int m_locSunColor;
    int m_locDusk;
    int m_locFogDensity;
    int m_locHeadlightOn;
    int m_locHeadPos;
    int m_locHeadDir;
    int m_locHeadColor;
    int m_locHdr;
    int m_locClipY;
    int m_locTime;
    int m_locView;
    int m_locTexture;
    int m_locWaterLevel;
    int m_locBlockLightColor;
    int m_locWetness;
    int m_locTranslucent;
    int m_locDaylight;
    int m_locMaterialsOn = -1;
    int m_locMatReflect = -1;
    int m_locMatA = -1;
    int m_locMatB = -1;
    int m_locZenith = -1;
    int m_locHorizon = -1;
    int m_locNight = -1;
    int m_locOvercast = -1;

    // Results of prepare() (SunLight::plan), kept between the shadow and the
    // main passes, and the coarse map's camera between frames.
    SunLight::Plan m_plan;
    bool m_headOn; // the headlight as begin() last set it
};
