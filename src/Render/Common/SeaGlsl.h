/************************************************************************
     File:        SeaGlsl.h

     Comment:     The GLSL of the sky, the sea and the last pass that
                  turns the HDR picture into the window's colours, as
                  OpenGL's PostEffects pastes it together (GLSL 1.20, one
                  string a part).

                  Step 8 of the move to Vulkan (docs/adr/0022): Vulkan
                  draws the same sky and sea. Its shaders (src/Render/shaders/
                  seaQuad.vert, sky.frag, sea.vert, sea.frag,
                  tonemap.vert, tonemap.frag) are made from these strings
                  by SeaGlsl::port(): each part as it is, only what GLSL
                  4.50 for Vulkan spells differently changed (the
                  uniforms in one block with a set and binding, the
                  samplers with bindings of their own, varyings with
                  locations, texture2D() as texture(), gl_FragColor as an
                  output of its own). So there is one sea, and
                  SeaParityCheck fails when a shader file no longer is
                  what the strings make.

*************************************************************************/
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace SeaGlsl
{
// The Sunken Line's glass, shared with the sun's fragment shader.
extern const char *const kTunnelUniform;
extern const char *const kTunnel;
extern const char *const kDryPath;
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

// Under the water (step 8d): the shaft map (waterShaftField at eight
// depths round the camera), the light shafts marched through it (half
// size), their depth-aware blur (the SSAO's too), the fog that swallows red
// first with the shafts added, and the specks and bubbles (and the rain:
// mode 2) drawn as points. The shafts, the map and the fog follow
// UnderwaterOptics.h's GLSL (and kOceanWavesGlsl; the map and the shafts
// kNoise first).
extern const char *const kShaftMapFragment;
extern const char *const kShaftsFragment;
extern const char *const kShaftBlurFragment;
extern const char *const kUnderwaterFragment;
extern const char *const kParticleVertex;
extern const char *const kParticleFragment;

// Bloom, god rays and the night's glow under the sea (step 9a): the bright
// part of the scene at half size (soft knee over 1.08), a nine tap blur
// along uStep (each blur two passes: across, then down), a quarter size
// copy of what lies under the sea (by its depth) for the glow the sea shows
// at night (uMurk), and the god rays marched from each pixel towards the
// sun through the depth (open sky adds light, anything in between a dark
// streak). The last pass (kCompositeFragment) adds the bloom and the rays.
extern const char *const kBrightFragment;
extern const char *const kBlurFragment;
extern const char *const kMurkFragment;
extern const char *const kRaysFragment;

// Ambient occlusion and wet ground (step 9b): how much of the sky each
// pixel sees, from the depth alone (half size, kNoise first; blurred with
// kShaftBlurFragment, which keeps edges), multiplied into the scene; and
// rain on the ground and the walls, mirrored with the sea's screen space
// reflections (kNoise, SkyHorizon's sky and kSsrGlsl first), blended over
// the scene where its alpha says the rain reaches.
extern const char *const kSsaoFragment;
extern const char *const kAoApplyFragment;
extern const char *const kWetFragment;
// The special materials' reflections traced on screen (step 10d moved it
// here from PostEffects): what the light shader left in the scene's second
// colour target (MaterialOptics.h) mirrored with kSsrGlsl's rays, the sky
// (SkyHorizon.h, MaterialOptics.h) where they find nothing; added over the
// scene.
extern const char *const kMaterialFragment;

// ---------------------------------------------------------------------
// The Vulkan versions (step 8a)
// ---------------------------------------------------------------------

// The programs Vulkan draws with: the sky, the sea's surface, and the last
// pass (in Vulkan it draws into the window, whose y runs down: its vertex
// shader turns the quad over, so the picture is the right way up); under
// the water (step 8d) the shaft map, the shafts, their blur, the fog and
// the specks and bubbles; the bloom's bright part and blur, the night
// glow's copy and the god rays (step 9a); the SSAO, its multiply into the
// scene and the wet ground (step 9b). Every full screen pass but the last
// has the same vertex shader (seaQuad.vert): a stage declares only the
// uniforms and samplers it names.
enum class Program
{
    Sky,
    Water,
    Tonemap,
    // step 8d, under the water: full screen passes but the particles
    ShaftMap,
    Shafts,
    ShaftBlur,
    Underwater,
    Particles,
    // step 9a, after the scene: full screen passes
    Bright,
    Blur,
    Murk,
    Rays,
    // step 9b: full screen passes
    Ssao,
    AoApply,
    Wet,
    // step 10d: the special materials' traced reflections
    Materials
};

// A uniform, as it lies in the block: its GLSL type, name, how many (1
// unless an array) and where it starts, in bytes (std140).
struct Member
{
    std::string type, name;
    int count = 1;
    uint32_t offset = 0;
};

// One program made over for Vulkan.
struct Port
{
    std::string vertex, fragment; // GLSL 4.50, ready for glslangValidator
    // OpenGL's own, as PostEffects compiles them (GLSL 1.20): for a strict
    // compiler to check (AMD's refuses what NVIDIA's lets by, such as
    // clamp() on ints)
    std::string openGlVertex, openGlFragment;
    // Set 0, binding 0, std140: every uniform that is not a sampler, both
    // stages' in one block (OpenGL's gl_ProjectionMatrix and
    // gl_ModelViewMatrix as glProjectionMatrix and glModelViewMatrix).
    std::vector<Member> block;
    uint32_t blockSize = 0;
    // Set 0, bindings 1, 2, ...: the samplers (type and name), in this order.
    struct Sampler
    {
        std::string type, name;
    };
    std::vector<Sampler> samplers;
    std::string error; // what could not be read; empty when all went well

    // The member called `name`, or nullptr.
    const Member *member(const std::string &name) const;
};

// The program's parts in the order PostEffects pastes them, made over.
Port port(Program program);
// The hashes' working values made `precise` (GLSL 4.50; 1.20 has no word
// for it): NVIDIA's Vulkan otherwise fuses their multiplies and adds into
// FMAs where OpenGL and AMD round each step, (p3.x + p3.y) * p3.z reaches
// ~10^4, and one last bit now and then flips fract() from 0.999 to 0.001 in
// a cell (the foam's lace, warped by its own noise, tore into shifted
// bands across the near sea). port() does this; SunGlsl::port() too.
std::string precise(std::string glsl);
// `text` with every whole word `from` (not part of a longer name) made `to`.
std::string replaceWord(const std::string &text, const std::string &from, const std::string &to);

// The shader files: where each lies (from the repository's root) and what
// it holds, for SeaParityCheck to compare and --write-shaders to write.
struct ShaderFile
{
    const char *path;
    std::string text;
};
std::vector<ShaderFile> shaderFiles();
} // namespace SeaGlsl
