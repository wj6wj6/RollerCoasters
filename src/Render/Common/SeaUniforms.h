/************************************************************************
     File:        SeaUniforms.h

     Comment:     Which number goes into which uniform of the sky's, the
                  sea's and the post effects' shaders (SeaGlsl): one
                  function for each of SeaGlsl's programs, for OpenGL and
                  Vulkan alike (docs/adr/0040).

                  PostEffects and VulkanSea each had this list by hand, so
                  a uniform added to a shader had to be given its number
                  twice. Now each only says how a number is written
                  (Setter: a glUniform call, or bytes into the program's
                  uniform block) and hands in what really differs between
                  them (whether a shadow map was drawn, whether rays trace
                  the reflections).

                  Not here: the samplers (OpenGL binds them to units as it
                  draws, Vulkan's descriptor sets name the pictures), and
                  Vulkan's glProjectionMatrix and glModelViewMatrix, which
                  OpenGL keeps itself.

                  A uniform added to a shader in SeaGlsl gets its number
                  here; SeaUniformsCheck says which one was forgotten.

*************************************************************************/
#pragma once

#include "RenderPlan.h"
#include "SeaPlan.h"
#include "SunLight.h"
#include "WaterWaves.h"

namespace SeaUniforms
{
// Writes one program's uniforms by name.
class Setter
{
  public:
    // count: every float of it (a mat4's 16), an array's elements one after
    // another
    virtual void floats(const char *name, const float *values, int count) const = 0;
    virtual void integer(const char *name, int value) const = 0;
    void number(const char *name, float value) const
    {
        floats(name, &value, 1);
    }
    void toggle(const char *name, bool on) const
    {
        integer(name, on ? 1 : 0);
    }

  protected:
    ~Setter() = default;
};

// The scene's camera and weather, which most of the passes take alike.
struct Frame
{
    SkyState sky;
    // OpenGL's matrices, column major (Vulkan's pictures keep OpenGL's rows,
    // and their depth is the same 0..1 number, so its inverses fit both)
    float projection[16] = {};
    float invProjection[16] = {};
    float view[16] = {};
    float invView[16] = {};
    int width = 1, height = 1; // the scene's picture
    float time = 0.0f;         // seconds
    float waterLevel = 0.0f;
    bool underwater = false; // the camera is below it

    const SeaPlan::Tunnel *tunnel = nullptr;
    bool dryEye = false;

    // ADR 0045: the coast's field (SeaPlan::CoastArea: its middle, its
    // width, a texel of it), and the parts of a sleeping map woken so far
    // (none in every other world)
    float coast[4] = {0.0f, 0.0f, SeaPlan::kCoastSpan, 1.0f / SeaPlan::kCoastSize};
    SeaPlan::Wake wake;
    SeaPlan::EraGrade era;

    // Continuous colour grading only. Visibility and refraction still
    // switch sides exactly at the water surface.
    float underwaterGrade() const;

    const float *eye() const
    {
        return invView + 12;
    }
};
Frame frame(const SkyState &sky, const float projection[16], const float view[16], int width,
            int height, float time, float waterLevel, bool underwater);

// --- the sky and the sea ---

// The matrices apart from Frame's: the reflection draws the sky mirrored.
void sky(const Setter &to, const SkyState &sky, const float projection[16], const float view[16],
         float time, const RenderPlan::Clouds &clouds);

// The sea, and the water on land drawn with its shaders.
struct Water
{
    bool island = false; // the water on land: never seen from below
    float rain = 0.0f;   // 0..1: the drops' rings, and the haze over it
    bool shadowsOn = false;
    // What it mirrors: the scene on screen traced (by the depth or by rays),
    // the mirrored picture, or with World > Reflect: Sky the sky map alone,
    // which wins over the tracing.
    bool traced = false;
    bool mirrored = false;
    bool skyMapped = false;
    RenderPlan::Clouds clouds;
};
void water(const Setter &to, const Frame &frame, const SunLight::Plan &plan, const Water &water);
// Where its grid is (x, z: SeaPlan::gridCentre, snapped), and its waves.
void waterGrid(const Setter &to, float x, float z);
void waves(const Setter &to, const WaterWaves::SurfaceUniforms &waves);

// --- after the scene ---

void ssao(const Setter &to, const Frame &frame, const RenderPlan::Ssao &plan);
// width, height: the occlusion's picture; strength: SeaPlan::kAoStrength or
// kAoStrengthTraced.
void aoApply(const Setter &to, int width, int height, float strength);
// traced: what is on screen mirrored in it, not the sky alone.
void wetGround(const Setter &to, const Frame &frame, float wetness, float rain, bool traced,
               const RenderPlan::Clouds &clouds);
void materials(const Setter &to, const Frame &frame, const SunLight::Plan &plan);
void murk(const Setter &to, const Frame &frame);
void bright(const Setter &to, const Frame &frame);
void godRays(const Setter &to, const SeaPlan::GodRays &rays);
// The last pass. rays: this frame's, or SeaPlan::GodRays() for none.
void composite(const Setter &to, const Frame &frame, bool bloom, const SeaPlan::GodRays &rays);

// One pass of a blur whose taps are `radius` texels apart in a picture this
// size. (The depth-aware one is the light shafts' and the SSAO's.)
enum class Along
{
    Across,
    Down
};
void blur(const Setter &to, float radius, int width, int height, Along along);
void depthBlur(const Setter &to, const Frame &frame, float radius, int width, int height,
               Along along);

// --- under the water, and the rain ---

// farDepths: the shaft map's second picture, with the deeper four.
void shaftMap(const Setter &to, const Frame &frame, bool farDepths);
// fineShadows, farShadows: whether each of the plan's shadow maps holds one.
void shafts(const Setter &to, const Frame &frame, const SunLight::Plan &plan, bool fineShadows,
            bool farShadows, const RenderPlan::Underwater &detail);
void fog(const Setter &to, const Frame &frame);

// (particles.vert's uMode)
enum class Points
{
    Specks = 0,
    Bubbles = 1,
    Rain = 2
};
// sized false: the card draws points of one pixel only.
void particles(const Setter &to, const Frame &frame, Points points, bool sized = true);
} // namespace SeaUniforms
