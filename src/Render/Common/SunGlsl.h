/************************************************************************
     File:        SunGlsl.h

     Comment:     The GLSL of the sun's light, worked out at each pixel: one
                  source for both renderers, as SeaGlsl's is for the sea.

                  * openGlFragment(): GLSL 1.20, as AdvancedLighting
                    compiles it.
                  * port(): the same made over for Vulkan (GLSL 4.60), what
                    src/Render/shaders/sun.frag holds. The uniforms become
                    the fields of its Sun block (sunData.glsl, which
                    VulkanSun fills), the switches among them comparisons
                    ("uShadowsOn != 0" is "sun.fine.w > 0.5"), the varyings
                    its inputs.

                  What only one of them has stands beside the rest between
                  #ifdef VULKAN lines (the compiler defines it for Vulkan):
                  the cut-outs, the shadows from rays and the traced light
                  (ADR 0037), and how the shadow maps' taps are turned.

                  SeaParityCheck fails when a shader file no longer is what
                  this makes; with --write-shaders it writes them again.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "SeaGlsl.h"

namespace SunGlsl
{
// OpenGL's light shader, whole. cutout: its pictures have holes (plants),
// thrown away with discard; without it the card tests the depth first.
std::string openGlFragment(bool cutout);

// Vulkan's, whole; empty with the reason in `error` when something in it
// has no field in the Sun block (kNames in SunGlsl.cpp).
std::string port(std::string &error);

// sun.frag, and the two parts of it other hand-written shaders #include:
// skyHorizon.glsl and materialOptics.glsl.
std::vector<SeaGlsl::ShaderFile> shaderFiles();
} // namespace SunGlsl
