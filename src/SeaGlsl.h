/************************************************************************
     File:        SeaGlsl.h

     Comment:     The GLSL of the sky, the sea and the last pass that
                  turns the HDR picture into the window's colours, as
                  OpenGL's PostEffects pastes it together (GLSL 1.20, one
                  string a part).

                  Step 8 of the move to Vulkan (docs/adr/0022): Vulkan
                  draws the same sky and sea. Its shaders
                  (src/shaders/sky.frag, sea.vert, sea.frag, tonemap.frag)
                  are made from these strings by SeaGlsl::vulkan(): each
                  part as it is, only what GLSL 4.50 for Vulkan spells
                  differently changed (the uniforms in blocks with set and
                  binding numbers, varyings with locations, texture2D() as
                  texture(), gl_FragColor as an output of its own). So
                  there is one sea, and SeaParityCheck fails when a
                  shader file no longer is what the strings make.

*************************************************************************/
#pragma once

#include <string>

namespace SeaGlsl
{
// A full screen quad (two triangles in clip space) and its vUv.
extern const char *const kQuadVertex;
// hash2, hash3, noise and fbm: pasted in front of the shaders that use them.
extern const char *const kNoise;
// The sky: gradient, golden hour, square sun and moon, stars, clouds.
extern const char *const kSkyFragment;
// The sea: the waves breaking on the coast, the surface's vertex shader,
// screen space reflections, the helpers and the fragment shader (in two
// parts, under MSVC's limit for one string).
extern const char *const kCoastWaveGlsl;
extern const char *const kWaterVertex;
extern const char *const kSsrGlsl;
extern const char *const kWaterHelpers;
extern const char *const kWaterFragment;
extern const char *const kWaterFragmentTail;
// The last pass: ACES tone mapping, gamma, the grade and the vignette.
extern const char *const kCompositeFragment;
} // namespace SeaGlsl
