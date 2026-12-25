/************************************************************************
     File:        PostEffects.cpp

     Comment:     Sky, water, SSAO, bloom, god rays and tone mapping.
                  See PostEffects.h for an overview.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <math.h>
#include <stdio.h>

#include "PostEffects.h"
#include "BlockMesh.h"
#include "MatrixMath.h"
#include "PerfStats.h"
#include "SeaGlsl.h"
#include "SeaPlan.h"
#include "LandWaterMotion.h"
#include "MaterialOptics.h"
#include "SkyHorizon.h"
#include "UnderwaterOptics.h"
#include "WaterSurface.h"
#include "WorldShape.h"

namespace
{

// ---------------------------------------------------------------------
// Shaders. All of them are GLSL 1.20 so they run on the same
// compatibility context as the rest of the program. The sky's, the
// sea's and the last pass's are in SeaGlsl.cpp, which Vulkan's are made
// from (step 8 of the move to Vulkan).
// ---------------------------------------------------------------------
using SeaGlsl::kAoApplyFragment;
using SeaGlsl::kBlurFragment;
using SeaGlsl::kBrightFragment;
using SeaGlsl::kCoastWaveGlsl;
using SeaGlsl::kCompositeFragment;
using SeaGlsl::kMaterialFragment;
using SeaGlsl::kMurkFragment;
using SeaGlsl::kNoise;
using SeaGlsl::kParticleFragment;
using SeaGlsl::kParticleVertex;
using SeaGlsl::kQuadVertex;
using SeaGlsl::kRaysFragment;
using SeaGlsl::kShaftBlurFragment;
using SeaGlsl::kShaftMapFragment;
using SeaGlsl::kShaftsFragment;
using SeaGlsl::kSkyFragment;
using SeaGlsl::kSsaoFragment;
using SeaGlsl::kSsrGlsl;
using SeaGlsl::kUnderwaterFragment;
using SeaGlsl::kWaterFragment;
using SeaGlsl::kWaterFragmentTail;
using SeaGlsl::kWaterHelpers;
using SeaGlsl::kWaterVertex;
using SeaGlsl::kWetFragment;

// The ocean's eight Gerstner waves live in UnderwaterOptics.h (kOceanWavesGlsl)
// so the water surface and underwater caustics/light shafts stay in lockstep.

// Non-photorealistic styles (Video Settings > Style), OpenGL only: a pass after
// the composite (SeaGlsl, shared with Vulkan), on the picture it drew.
// 1 toon (cel bands and ink outlines), 2 sketch (pencil hatching on paper),
// 3 painterly (a Kuwahara filter: flat strokes of paint that keep the edges).
const char *kStyleFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uPicture; // what the composite drew: tone mapped, graded, its vignette on
uniform sampler2D uScene;   // the HDR scene, for the ink
uniform sampler2D uDepth;
uniform mat4 uInvProj;
uniform vec2 uTexel;        // one pixel of the scene
uniform int uStyle;
uniform float uUnder;       // 1 under water (the composite's own vignette)
uniform sampler2D uBlack;   // Sketch: the page's black point, one texel (kBlackPointFragment)

// The composite's vignette (kCompositeFragment), taken off the picture first
// and put back last, so the styles work on the picture itself and the paper
// and canvas darken towards the edges as the picture does. (The same as
// the composite's: change the two together.)
float vignetteAt(vec2 uv)
{
    vec2 q = uv - 0.5;
    float edge = dot(q * vec2(1.1, 1.0), q * vec2(1.1, 1.0));
    return mix(1.0 - dot(q, q) * 0.35, 1.0 - smoothstep(0.06, 0.5, edge) * 0.38, uUnder);
}

// The picture at uv as it is shown: the bloom and the sun's rays on it,
// tone mapped. (The scene alone has none of a sunrise's haze in it, most of
// which is the bloom and the rays.)
vec3 shown(vec2 uv)
{
    // (off the picture its edge, so the edge's vignette: a tap past the edge
    // came out a little bright)
    vec2 on = clamp(uv, 0.0, 1.0);
    return texture2D(uPicture, on).rgb / vignetteAt(on);
}

// Distance from the camera to what is drawn at uv (the sky far off).
float viewDepth(vec2 uv)
{
    float d = texture2D(uDepth, uv).r;
    if (d >= 1.0)
        return 100000.0; // (kFarPlane)
    vec4 p = uInvProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return -p.z / p.w;
}

// The scene's colour at uv, compressed as the eye sees it.
vec3 sceneTone(vec3 s)
{
    return log(1.0 + s * 4.0);
}

float sceneLum(vec3 s)
{
    return log(1.0 + dot(s, vec3(0.2126, 0.7152, 0.0722)) * 4.0);
}

// Where an ink line goes: a jump in depth (an outline, also between two
// things at different distances; a slope seen at a glance is smooth in
// depth and gets none), or a sharp change of brightness (creases, the
// edges of a block's faces), both a little fainter far off.
float inkEdge(vec2 uv, float w)
{
    vec2 dx = vec2(uTexel.x * w, 0.0);
    vec2 dy = vec2(0.0, uTexel.y * w);
    float d = viewDepth(uv);
    float lap = abs(viewDepth(uv - dx) + viewDepth(uv + dx) - 2.0 * d) +
                abs(viewDepth(uv - dy) + viewDepth(uv + dy) - 2.0 * d);
    float depthEdge = smoothstep(0.015, 0.05, lap / max(d, 1.0));
    // (each neighbour read once, for both its brightness and its colour)
    vec3 sl = max(texture2D(uScene, uv - dx).rgb, 0.0);
    vec3 sr = max(texture2D(uScene, uv + dx).rgb, 0.0);
    vec3 sd = max(texture2D(uScene, uv - dy).rgb, 0.0);
    vec3 su = max(texture2D(uScene, uv + dy).rgb, 0.0);
    float gx = sceneLum(sr) - sceneLum(sl);
    float gy = sceneLum(su) - sceneLum(sd);
    // (only strong ones: the leaves' and the waves' own texture inked
    // everything into noise)
    float lumEdge = smoothstep(0.45, 0.9, length(vec2(gx, gy)));
    // Further off, an outline only as strong as the picture itself still
    // shows the edge: what the fog, the haze or the sea has taken (the far
    // bridge, the end of the tunnel under water) differs from what is
    // behind it in depth alone and was drawn back in black.
    vec3 c0 = sceneTone(max(texture2D(uScene, uv).rgb, 0.0));
    float seen = max(max(length(sceneTone(sl) - c0), length(sceneTone(sr) - c0)),
                     max(length(sceneTone(sd) - c0), length(sceneTone(su) - c0)));
    depthEdge *= max(smoothstep(0.04, 0.3, seen), 1.0 - smoothstep(15.0, 50.0, d));
    return max(depthEdge, lumEdge * 0.5) * (1.0 - smoothstep(250.0, 900.0, d) * 0.6);
}

// Pixels of a picture 540 lines high, as many on the picture at any size.
vec2 pictureScale()
{
    return uTexel * max(1.0, 0.00185 / uTexel.y);
}

// Kuwahara: of the four squares round the pixel, the colour of the one that
// varies least, so flat areas become even strokes and edges stay sharp.
vec3 kuwahara(vec2 uv)
{
    vec3 best = vec3(0.0);
    float bestVar = 1e9;
    // (strokes a few pixels wide at 540 lines: at one and a half pixels
    // they hardly showed, less still on a bigger screen)
    vec2 stroke = pictureScale() * 2.4;
    for (int q = 0; q < 4; ++q) {
        vec2 dir = vec2(q == 0 || q == 2 ? -1.0 : 1.0, q < 2 ? -1.0 : 1.0);
        vec3 sum = vec3(0.0);
        vec3 sum2 = vec3(0.0);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                vec3 c = shown(uv + dir * vec2(float(i), float(j)) * stroke);
                sum += c;
                sum2 += c * c;
            }
        vec3 mean = sum / 16.0;
        vec3 var = sum2 / 16.0 - mean * mean;
        float v = var.r + var.g + var.b;
        if (v < bestVar) {
            bestVar = v;
            best = mean;
        }
    }
    return best;
}

float grain(vec2 p)
{
    return fract(sin(dot(floor(p), vec2(12.9898, 78.233))) * 43758.5453);
}

// A pencil stroke every `gap` pixels along v, about a pixel and a half wide.
float hatch(float v, float gap)
{
    return 1.0 - smoothstep(0.4, 1.4, abs(mod(v, gap) - gap * 0.5));
}

void main()
{
    vec3 lw = vec3(0.2126, 0.7152, 0.0722);
    vec3 c = uStyle == 3 ? kuwahara(vUv) : shown(vUv);
    if (uStyle == 1) {
        // Toon: the light and shade in flat bands with soft edges, the
        // colours a little richer, and ink round the shapes. What is put
        // into bands is the light, not the textures: the brightness taken
        // over a few pixels round this one (banding each pixel cut the
        // blocks' own patterns and their shading into noise and triangles),
        // and the bands are even steps of its square root, as the eye sees
        // it, so the night has bands too.
        float l = max(dot(c, lw), 1e-4);
        float lb = l * 0.2;
        float lo = l;
        float hi = l;
        vec2 reach = pictureScale() * 4.0; // (as far on the picture at any size)
        for (int k = 0; k < 8; ++k) {
            float a = float(k) * 0.785398;
            float lt = dot(shown(vUv + vec2(cos(a), sin(a)) * reach), lw);
            lb += lt * 0.1;
            lo = min(lo, lt);
            hi = max(hi, lt);
        }
        lb = max(lb, 1e-4);
        float f = sqrt(lb) * 4.0;
        float q = (floor(f) + smoothstep(0.3, 0.7, fract(f)) + 0.4) / 4.0;
        // A band moves the light no further than the shading round it goes:
        // in a soft, bright gradient (snow against a low sun, haze) a step of
        // a few percent on a band's edge was blown up into a hard dark
        // triangle on every block, and the sky into white.
        float band = clamp(q * q, lb - 0.02 - (hi - lo) * 1.5, lb + 0.02 + (hi - lo) * 1.5);
        // (the gain held between 0.65 and 1.5: the bands shift the light,
        // they do not light up the dark)
        float gain = clamp(band / lb, 0.65, 1.5);
        float sat = 1.0 + 0.2 * smoothstep(0.05, 0.3, l); // (richer only where lit)
        c = clamp(mix(vec3(l), c, sat) * gain, 0.0, 1.0);
        // (ink fainter in the dark: black lines over the dark night drew it
        // into mud)
        c *= 1.0 - inkEdge(vUv, 1.0) * mix(0.3, 0.8, smoothstep(0.03, 0.3, l));
    } else if (uStyle == 2) {
        // Sketch: pencil on warm paper. Darker parts get more layers of
        // hatching, each at its own angle; ink outlines; a hint of colour.
        // (its darks lifted first: in a dark tunnel every pixel was hatched
        // and the train could hardly be seen)
        float lit = pow(max(dot(c, lw), 1e-5), 0.6);
        // (and a picture with no dark in it, a sunrise into the haze, given
        // a darker black point: with the hatching set by the brightness alone
        // it had none at all and was a few lines on a blank page. Found once
        // a frame, kBlackPointFragment.)
        float black = texture2D(uBlack, vec2(0.5)).r;
        float l = clamp((lit - black) / (1.0 - black), 0.0, 1.0);
        vec2 px = gl_FragCoord.xy;
        float ink = hatch(px.x + px.y, 7.0) * (1.0 - smoothstep(0.5, 0.7, l));
        ink = max(ink, hatch(px.x - px.y, 7.0) * (1.0 - smoothstep(0.3, 0.45, l)));
        ink = max(ink, hatch(px.y * 1.0 + px.x * 0.3, 5.0) * (1.0 - smoothstep(0.12, 0.24, l)));
        float paperGrain = 0.94 + 0.06 * grain(px * 0.5);
        vec3 paper = vec3(0.97, 0.95, 0.89) * paperGrain;
        // (the colour taken by its brightness before the black point: by the
        // stretched one, a dark part of a bright picture came out brighter than
        // the paper between its strokes)
        vec3 tint = clamp(mix(paper, paper * (0.55 + 0.45 * c / max(lit, 0.05)), 0.25), 0.0, 1.0);
        c = mix(tint, vec3(0.16, 0.16, 0.2), max(ink * 0.75, inkEdge(vUv, 1.0) * 0.9));
    } else if (uStyle == 3) {
        // Painterly: the strokes above, on canvas, with soft dark contours.
        float canvas = 0.95 + 0.05 * (grain(gl_FragCoord.xy * 0.33) * 0.6 +
                                      grain(gl_FragCoord.xy * vec2(1.0, 0.25)) * 0.4);
        // (colours a little richer, as paint is)
        float pl = dot(c, lw);
        c = mix(vec3(pl), c, 1.15);
        c = clamp(c * canvas * (1.0 - inkEdge(vUv, 2.0) * 0.3), 0.0, 1.0);
    }
    gl_FragColor = vec4(c * vignetteAt(vUv), 1.0);
}
)GLSL";

// Sketch's black point (Video Settings > Style), once a frame into one texel:
// where the darkest of the picture is, a soft minimum over a 4 x 4 grid of
// it, each point the mean of 16 round it (about a twentieth of the picture
// across), so a thin dark thing passing one does not flick the whole page's
// hatching. A picture with dark parts gets none (0); one with no dark in it
// (a sunrise into the haze) a darker black point.
const char *kBlackPointFragment = R"GLSL(
uniform sampler2D uPicture; // the composite's picture (kStyleFragment's)
void main()
{
    vec3 lw = vec3(0.2126, 0.7152, 0.0722);
    float darkest = 0.0;
    for (int k = 0; k < 16; ++k) {
        vec2 g = (vec2(mod(float(k), 4.0), floor(float(k) / 4.0)) + 0.5) / 4.0;
        vec3 m = vec3(0.0);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                m += texture2D(uPicture, g + (vec2(float(i), float(j)) - 1.5) * vec2(0.012, 0.02)).rgb;
        darkest += exp(-pow(max(dot(m / 16.0, lw), 1e-5), 0.6) * 16.0) / 16.0;
    }
    darkest = -log(darkest) / 16.0;
    gl_FragColor = vec4((darkest - 0.25) * smoothstep(0.56, 0.68, darkest), 0.0, 0.0, 1.0);
}
)GLSL";

GLuint compile(GLenum type, const char *const *parts, int count, const char *name)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, count, parts, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE)
    {
        char log[2048];
        glGetShaderInfoLog(shader, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        fprintf(stderr, "PostEffects: %s shader failed:\n%s\n", name, log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// Builds a program from a vertex and a fragment shader, each given as a list
// of source strings ("#version 120" goes in front of both).
GLuint makeProgramParts(const char *const *vertex, int vertexCount, const char *const *fragment,
                        int fragmentCount, const char *name)
{
    const char *parts[12] = {"#version 120\n"};
    for (int i = 0; i < vertexCount && i < 11; ++i)
        parts[i + 1] = vertex[i];
    GLuint vs = compile(GL_VERTEX_SHADER, parts, vertexCount + 1, name);
    for (int i = 0; i < fragmentCount && i < 11; ++i)
        parts[i + 1] = fragment[i];
    GLuint fs = compile(GL_FRAGMENT_SHADER, parts, fragmentCount + 1, name);
    if (!vs || !fs)
    {
        if (vs)
            glDeleteShader(vs);
        if (fs)
            glDeleteShader(fs);
        return 0;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[2048];
        glGetProgramInfoLog(program, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        fprintf(stderr, "PostEffects: %s link failed:\n%s\n", name, log);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

// A full screen pass: the quad vertex shader and one fragment shader, with
// optional helper sources in front of it.
GLuint makeProgram(const char *fragment, const char *name, const char *helperA = nullptr,
                   const char *helperB = nullptr)
{
    const char *vertex[1] = {kQuadVertex};
    const char *parts[3];
    int count = 0;
    if (helperA)
        parts[count++] = helperA;
    if (helperB)
        parts[count++] = helperB;
    parts[count++] = fragment;
    return makeProgramParts(vertex, 1, parts, count, name);
}

GLint loc(GLuint program, const char *name)
{
    return glGetUniformLocation(program, name);
}

void bindTexture(int unit, GLuint texture)
{
    glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
    glBindTexture(GL_TEXTURE_2D, texture);
}

void unbindTextures(int count)
{
    for (int i = count - 1; i >= 0; --i)
    {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D, 0);
    }
}

// The texture units the surface's height maps and wave grid are bound to.
// (0 to 4 are the reflection, refraction, depth, shadow map and coast.)
const int kHeightMapUnit = 5;
const int kWaveStateUnit = 6;
// (7 is where the water's display lists bind their own textures)
const int kMurkUnit = 8;

} // namespace

PostEffects::PostEffects() : waterLevel(-1.0f)
{
    invalidate();
}

void PostEffects::invalidate()
{
    m_initStep = 0;
    m_ok = false;
    m_width = 0;
    m_height = 0;
    m_outputFbo = 0;
    for (int i = 0; i < 4; ++i)
        m_outputViewport[i] = 0;
    m_scene = Target();
    m_copy = Target();
    m_reflection = Target();
    m_halfA = Target();
    m_halfB = Target();
    m_rays = Target();
    m_murk = Target();
    m_murkTmp = Target();
    m_styled = Target();
    m_black = Target();
    m_shaftNear = Target();
    m_shaftFar = Target();
    m_shaftMapProgram = 0;
    m_skyProgram = m_waterProgram = m_ssaoProgram = m_aoApplyProgram = 0;
    m_brightProgram = m_blurProgram = m_shaftBlurProgram = m_raysProgram = m_compositeProgram = 0;
    m_underwaterProgram = m_shaftsProgram = m_particleProgram = m_wetProgram = m_murkProgram = 0;
    m_materialProgram = 0;
    m_styleProgram = 0;
    m_blackProgram = 0;
    m_blackLoc = -1;
    m_styleLoc = {};
    m_materialTarget = 0;
    m_materialsBound = false;
    m_materialsPending = false;
    m_waterList = 0;
    m_fineWaterList = 0;
    m_surface.invalidate();
    m_coastSdf = 0;
    m_skyLoc = {};
    m_ssaoLoc = {};
    m_aoApplyLoc = {};
    m_wetLoc = {};
    m_materialLoc = {};
    m_murkLoc = {};
    m_waterLoc = {};
    m_particleLoc = {};
    m_shaftMapLoc = {};
    m_shaftsLoc = {};
    m_underwaterLoc = {};
    m_blurLoc = {};
    m_shaftBlurLoc = {};
    m_brightLoc = {};
    m_raysLoc = {};
    m_compositeLoc = {};
    for (int i = 0; i < 3; ++i)
        m_camera[i] = m_deepColor[i] = m_shallowColor[i] = 0.0f;
    identity(m_view);
    identity(m_proj);
    identity(m_invProj);
}

bool PostEffects::init()
{
    while (!initStep())
    {
    }
    return m_ok;
}

namespace
{
constexpr int kInitSteps = 13; // makePart()'s, then where their uniforms are
}

float PostEffects::initProgress() const
{
    return static_cast<float>(m_initStep) / static_cast<float>(kInitSteps + 1);
}

bool PostEffects::initStep()
{
    if (m_initStep > kInitSteps)
        return true;
    if (m_initStep == 0 && (!glCreateShader || !glGenFramebuffers || !glBlitFramebuffer))
    {
        fprintf(stderr, "PostEffects: OpenGL 3.0 is not available\n");
        m_initStep = kInitSteps + 1; // not tried again
        return true;
    }
    if (m_initStep < kInitSteps)
        makePart(m_initStep);
    else
        m_ok = findUniforms();
    ++m_initStep;
    return m_initStep > kInitSteps;
}

// One of the shader programs (the small ones two or three at a time), or
// the coast's picture.
void PostEffects::makePart(int part)
{
    switch (part)
    {
    case 0:
        m_skyProgram = makeProgram(kSkyFragment, "sky", kNoise, kSkyHorizonGlsl);
        break;
    case 1: {
        const char *vertex[6] = {kNoise,         kOceanWavesGlsl,         kLandWaterMotionGlsl,
                                 kCoastWaveGlsl, kWaterSurfaceVertexGlsl, kWaterVertex};
        const char *fragment[9] = {kNoise,
                                   kOceanWavesGlsl,
                                   kSsrGlsl,
                                   kCoastWaveGlsl,
                                   kSkyHorizonGlsl,
                                   kWaterHelpers,
                                   kWaterSurfaceFragmentGlsl,
                                   kWaterFragment,
                                   kWaterFragmentTail};
        m_waterProgram = makeProgramParts(vertex, 6, fragment, 9, "water");
        if (m_waterProgram)
        {
            // The surface's textures have units of their own from the
            // start: a 3D and a 2D sampler left on the same unit would
            // make every draw with the program fail.
            glUseProgram(m_waterProgram);
            glUniform1i(loc(m_waterProgram, "uWaveModel"), 0);
            glUniform1i(loc(m_waterProgram, "uHeightMaps"), kHeightMapUnit);
            glUniform1i(loc(m_waterProgram, "uWaveState"), kWaveStateUnit);
            glUseProgram(0);
        }
        break;
    }
    case 2: {
        const char *vertex[1] = {kQuadVertex};
        const char *fragment[4] = {kNoise, kSkyHorizonGlsl, kSsrGlsl, kWetFragment};
        m_wetProgram = makeProgramParts(vertex, 1, fragment, 4, "wet ground");
        break;
    }
    case 3: {
        const char *vertex[1] = {kQuadVertex};
        const char *fragment[4] = {kSsrGlsl, kSkyHorizonGlsl, kMaterialOpticsGlsl,
                                   kMaterialFragment};
        m_materialProgram = makeProgramParts(vertex, 1, fragment, 4, "material reflections");
        break;
    }
    case 4:
        m_ssaoProgram = makeProgram(kSsaoFragment, "ssao", kNoise);
        m_aoApplyProgram = makeProgram(kAoApplyFragment, "ao apply");
        break;
    case 5:
        m_brightProgram = makeProgram(kBrightFragment, "bright");
        m_blurProgram = makeProgram(kBlurFragment, "blur");
        m_murkProgram = makeProgram(kMurkFragment, "night sea glow");
        break;
    case 6:
        m_shaftBlurProgram = makeProgram(kShaftBlurFragment, "shaft blur");
        m_raysProgram = makeProgram(kRaysFragment, "god rays");
        break;
    case 7:
        m_compositeProgram = makeProgram(kCompositeFragment, "composite");
        m_styleProgram = makeProgram(kStyleFragment, "style");
        m_blackProgram = makeProgram(kBlackPointFragment, "sketch black point");
        break;
    case 8: {
        const char *vertex[1] = {kQuadVertex};
        const char *fragment[4] = {kNoise, kOceanWavesGlsl, kUnderwaterOpticsGlsl, kShaftsFragment};
        m_shaftsProgram = makeProgramParts(vertex, 1, fragment, 4, "light shafts");
        break;
    }
    case 9: {
        const char *vertex[1] = {kQuadVertex};
        const char *fragment[4] = {kNoise, kOceanWavesGlsl, kUnderwaterOpticsGlsl,
                                   kShaftMapFragment};
        m_shaftMapProgram = makeProgramParts(vertex, 1, fragment, 4, "shaft map");
        break;
    }
    case 10:
        m_underwaterProgram =
            makeProgram(kUnderwaterFragment, "underwater", kOceanWavesGlsl, kUnderwaterOpticsGlsl);
        break;
    case 11: {
        const char *vertex[1] = {kParticleVertex};
        const char *fragment[1] = {kParticleFragment};
        m_particleProgram = makeProgramParts(vertex, 1, fragment, 1, "particles");
        break;
    }
    case 12:
        buildCoastSdf();
        break;
    default:
        break;
    }
}

// Whether every one was made, and where their uniforms are.
bool PostEffects::findUniforms()
{
    const bool made = m_skyProgram && m_waterProgram && m_ssaoProgram && m_aoApplyProgram &&
                      m_brightProgram && m_blurProgram && m_shaftBlurProgram && m_raysProgram &&
                      m_compositeProgram && m_styleProgram && m_blackProgram &&
                      m_underwaterProgram && m_shaftsProgram && m_shaftMapProgram &&
                      m_particleProgram && m_wetProgram && m_murkProgram && m_materialProgram &&
                      m_coastSdf;
    if (!made)
        return false;

    m_skyLoc.invViewProj = loc(m_skyProgram, "uInvViewProj");
    m_skyLoc.sunDir = loc(m_skyProgram, "uSunDir");
    m_skyLoc.moonDir = loc(m_skyProgram, "uMoonDir");
    m_skyLoc.sunColor = loc(m_skyProgram, "uSunColor");
    m_skyLoc.zenith = loc(m_skyProgram, "uZenith");
    m_skyLoc.horizon = loc(m_skyProgram, "uHorizon");
    m_skyLoc.day = loc(m_skyProgram, "uDay");
    m_skyLoc.dusk = loc(m_skyProgram, "uDusk");
    m_skyLoc.time = loc(m_skyProgram, "uTime");
    m_skyLoc.overcast = loc(m_skyProgram, "uOvercast");
    m_skyLoc.cloudQuality = loc(m_skyProgram, "uCloudQuality");

    m_ssaoLoc.depth = loc(m_ssaoProgram, "uDepth");
    m_ssaoLoc.proj = loc(m_ssaoProgram, "uProj");
    m_ssaoLoc.invProj = loc(m_ssaoProgram, "uInvProj");
    m_ssaoLoc.texel = loc(m_ssaoProgram, "uTexel");
    m_ssaoLoc.radius = loc(m_ssaoProgram, "uRadius");
    m_ssaoLoc.samples = loc(m_ssaoProgram, "uSamples");

    m_aoApplyLoc.ao = loc(m_aoApplyProgram, "uAO");
    m_aoApplyLoc.texel = loc(m_aoApplyProgram, "uTexel");
    m_aoApplyLoc.strength = loc(m_aoApplyProgram, "uStrength");

    m_wetLoc.refraction = loc(m_wetProgram, "uRefraction");
    m_wetLoc.depth = loc(m_wetProgram, "uDepth");
    m_wetLoc.proj = loc(m_wetProgram, "uProj");
    m_wetLoc.invProj = loc(m_wetProgram, "uInvProj");
    m_wetLoc.invView = loc(m_wetProgram, "uInvView");
    m_wetLoc.texel = loc(m_wetProgram, "uTexel");
    m_wetLoc.wetness = loc(m_wetProgram, "uWetness");
    m_wetLoc.rain = loc(m_wetProgram, "uRain");
    m_wetLoc.ssrOn = loc(m_wetProgram, "uSsrOn");
    m_wetLoc.time = loc(m_wetProgram, "uTime");
    m_wetLoc.waterLevel = loc(m_wetProgram, "uWaterLevel");
    m_wetLoc.zenith = loc(m_wetProgram, "uZenith");
    m_wetLoc.horizon = loc(m_wetProgram, "uHorizon");
    m_murkLoc.src = loc(m_murkProgram, "uSrc");
    m_murkLoc.depth = loc(m_murkProgram, "uDepth");
    m_murkLoc.invProj = loc(m_murkProgram, "uInvProj");
    m_murkLoc.worldY = loc(m_murkProgram, "uWorldY");
    m_murkLoc.waterLevel = loc(m_murkProgram, "uWaterLevel");
    m_murkLoc.texel = loc(m_murkProgram, "uTexel");
    m_wetLoc.sunDir = loc(m_wetProgram, "uSunDir");
    m_wetLoc.moonDir = loc(m_wetProgram, "uMoonDir");
    m_wetLoc.sunColor = loc(m_wetProgram, "uSunColor");
    m_wetLoc.day = loc(m_wetProgram, "uDay");
    m_wetLoc.dusk = loc(m_wetProgram, "uDusk");
    m_wetLoc.overcast = loc(m_wetProgram, "uOvercast");
    m_wetLoc.cloudQuality = loc(m_wetProgram, "uCloudQuality");
    m_wetLoc.lightDir = loc(m_wetProgram, "uLightDir");
    m_wetLoc.lightColor = loc(m_wetProgram, "uLightColor");
    m_materialLoc.material = loc(m_materialProgram, "uMaterial");
    m_materialLoc.refraction = loc(m_materialProgram, "uRefraction");
    m_materialLoc.depth = loc(m_materialProgram, "uDepth");
    m_materialLoc.proj = loc(m_materialProgram, "uProj");
    m_materialLoc.invProj = loc(m_materialProgram, "uInvProj");
    m_materialLoc.invView = loc(m_materialProgram, "uInvView");
    m_materialLoc.texel = loc(m_materialProgram, "uTexel");
    m_materialLoc.zenith = loc(m_materialProgram, "uZenith");
    m_materialLoc.horizon = loc(m_materialProgram, "uHorizon");
    m_materialLoc.sunDir = loc(m_materialProgram, "uSunDir");
    m_materialLoc.sunColor = loc(m_materialProgram, "uSunColor");
    m_materialLoc.dusk = loc(m_materialProgram, "uDusk");
    m_materialLoc.skyAmbient = loc(m_materialProgram, "uSkyAmbient");
    m_materialLoc.groundAmbient = loc(m_materialProgram, "uGroundAmbient");

    m_waterLoc.reflection = loc(m_waterProgram, "uReflection");
    m_waterLoc.refraction = loc(m_waterProgram, "uRefraction");
    m_waterLoc.depth = loc(m_waterProgram, "uDepth");
    m_waterLoc.shadowMap = loc(m_waterProgram, "uShadowMap");
    m_waterLoc.coastSdf = loc(m_waterProgram, "uCoastSdf");
    m_waterLoc.murk = loc(m_waterProgram, "uMurk");
    m_waterLoc.lightMatrix = loc(m_waterProgram, "uLightMatrix");
    m_waterLoc.shadowsOn = loc(m_waterProgram, "uShadowsOn");
    m_waterLoc.shadowTexel = loc(m_waterProgram, "uShadowTexel");
    m_waterLoc.proj = loc(m_waterProgram, "uProj");
    m_waterLoc.invProj = loc(m_waterProgram, "uInvProj");
    m_waterLoc.view = loc(m_waterProgram, "uView");
    m_waterLoc.screen = loc(m_waterProgram, "uScreen");
    m_waterLoc.camPos = loc(m_waterProgram, "uCamPos");
    m_waterLoc.time = loc(m_waterProgram, "uTime");
    m_waterLoc.lightDir = loc(m_waterProgram, "uLightDir");
    m_waterLoc.lightColor = loc(m_waterProgram, "uLightColor");
    m_waterLoc.zenith = loc(m_waterProgram, "uZenith");
    m_waterLoc.horizon = loc(m_waterProgram, "uHorizon");
    m_waterLoc.sunDir = loc(m_waterProgram, "uSunDir");
    m_waterLoc.moonDir = loc(m_waterProgram, "uMoonDir");
    m_waterLoc.sunColor = loc(m_waterProgram, "uSunColor");
    m_waterLoc.day = loc(m_waterProgram, "uDay");
    m_waterLoc.dusk = loc(m_waterProgram, "uDusk");
    m_waterLoc.night = loc(m_waterProgram, "uNight");
    m_waterLoc.overcast = loc(m_waterProgram, "uOvercast");
    m_waterLoc.cloudQuality = loc(m_waterProgram, "uCloudQuality");
    m_waterLoc.waterLevel = loc(m_waterProgram, "uWaterLevel");
    m_waterLoc.fogDensity = loc(m_waterProgram, "uFogDensity");
    m_waterLoc.under = loc(m_waterProgram, "uUnder");
    m_waterLoc.deepColor = loc(m_waterProgram, "uDeepColor");
    m_waterLoc.ssrOn = loc(m_waterProgram, "uSsrOn");
    m_waterLoc.skyOnly = loc(m_waterProgram, "uSkyOnly");
    m_waterLoc.planarOn = loc(m_waterProgram, "uPlanarOn");
    m_waterLoc.rain = loc(m_waterProgram, "uRain");
    m_waterLoc.island = loc(m_waterProgram, "uIsland");
    m_waterLoc.center = loc(m_waterProgram, "uCenter");
    m_waterLoc.waveReach = loc(m_waterProgram, "uWaveReach");

    m_particleLoc.camPos = loc(m_particleProgram, "uCamPos");
    m_particleLoc.time = loc(m_particleProgram, "uTime");
    m_particleLoc.box = loc(m_particleProgram, "uBox");
    m_particleLoc.pointScale = loc(m_particleProgram, "uPointScale");
    m_particleLoc.waterLevel = loc(m_particleProgram, "uWaterLevel");
    m_particleLoc.mode = loc(m_particleProgram, "uMode");
    m_particleLoc.color = loc(m_particleProgram, "uColor");

    m_shaftMapLoc.mapCenter = loc(m_shaftMapProgram, "uMapCenter");
    m_shaftMapLoc.mapSize = loc(m_shaftMapProgram, "uMapSize");
    m_shaftMapLoc.time = loc(m_shaftMapProgram, "uTime");
    m_shaftMapLoc.depths = loc(m_shaftMapProgram, "uDepths");

    m_shaftsLoc.shaftNear = loc(m_shaftsProgram, "uShaftNear");
    m_shaftsLoc.shaftFar = loc(m_shaftsProgram, "uShaftFar");
    m_shaftsLoc.mapCenter = loc(m_shaftsProgram, "uMapCenter");
    m_shaftsLoc.mapSize = loc(m_shaftsProgram, "uMapSize");
    m_shaftsLoc.depth = loc(m_shaftsProgram, "uDepth");
    m_shaftsLoc.shadowMap = loc(m_shaftsProgram, "uShadowMap");
    m_shaftsLoc.lightMatrix = loc(m_shaftsProgram, "uLightMatrix");
    m_shaftsLoc.shadowsOn = loc(m_shaftsProgram, "uShadowsOn");
    m_shaftsLoc.farShadowMap = loc(m_shaftsProgram, "uFarShadowMap");
    m_shaftsLoc.farMatrix = loc(m_shaftsProgram, "uFarMatrix");
    m_shaftsLoc.farOn = loc(m_shaftsProgram, "uFarOn");
    m_shaftsLoc.invViewProj = loc(m_shaftsProgram, "uInvViewProj");
    m_shaftsLoc.camPos = loc(m_shaftsProgram, "uCamPos");
    m_shaftsLoc.lightDir = loc(m_shaftsProgram, "uLightDir");
    m_shaftsLoc.lightColor = loc(m_shaftsProgram, "uLightColor");
    m_shaftsLoc.waterLevel = loc(m_shaftsProgram, "uWaterLevel");
    m_shaftsLoc.time = loc(m_shaftsProgram, "uTime");
    m_shaftsLoc.headOn = loc(m_shaftsProgram, "uHeadOn");
    m_shaftsLoc.headPos = loc(m_shaftsProgram, "uHeadPos");
    m_shaftsLoc.headDir = loc(m_shaftsProgram, "uHeadDir");
    m_shaftsLoc.steps = loc(m_shaftsProgram, "uSteps");

    m_underwaterLoc.scene = loc(m_underwaterProgram, "uScene");
    m_underwaterLoc.depth = loc(m_underwaterProgram, "uDepth");
    m_underwaterLoc.shafts = loc(m_underwaterProgram, "uShafts");
    m_underwaterLoc.invViewProj = loc(m_underwaterProgram, "uInvViewProj");
    m_underwaterLoc.camPos = loc(m_underwaterProgram, "uCamPos");
    m_underwaterLoc.shallowColor = loc(m_underwaterProgram, "uShallowColor");
    m_underwaterLoc.deepColor = loc(m_underwaterProgram, "uDeepColor");
    m_underwaterLoc.lightDir = loc(m_underwaterProgram, "uLightDir");
    m_underwaterLoc.lightColor = loc(m_underwaterProgram, "uLightColor");
    m_underwaterLoc.waterLevel = loc(m_underwaterProgram, "uWaterLevel");

    m_blurLoc.src = loc(m_blurProgram, "uSrc");
    m_blurLoc.step = loc(m_blurProgram, "uStep");

    m_shaftBlurLoc.src = loc(m_shaftBlurProgram, "uSrc");
    m_shaftBlurLoc.depth = loc(m_shaftBlurProgram, "uDepth");
    m_shaftBlurLoc.invProj = loc(m_shaftBlurProgram, "uInvProj");
    m_shaftBlurLoc.step = loc(m_shaftBlurProgram, "uStep");

    m_brightLoc.scene = loc(m_brightProgram, "uScene");
    m_brightLoc.texel = loc(m_brightProgram, "uTexel");

    m_raysLoc.depth = loc(m_raysProgram, "uDepth");
    m_raysLoc.scene = loc(m_raysProgram, "uScene");
    m_raysLoc.sunUV = loc(m_raysProgram, "uSunUV");
    m_raysLoc.aspect = loc(m_raysProgram, "uAspect");

    m_compositeLoc.scene = loc(m_compositeProgram, "uScene");
    m_compositeLoc.bloom = loc(m_compositeProgram, "uBloom");
    m_compositeLoc.rays = loc(m_compositeProgram, "uRays");
    m_compositeLoc.bloomOn = loc(m_compositeProgram, "uBloomOn");
    m_compositeLoc.rayColor = loc(m_compositeProgram, "uRayColor");
    m_compositeLoc.exposure = loc(m_compositeProgram, "uExposure");
    m_compositeLoc.vibrance = loc(m_compositeProgram, "uVibrance");
    m_compositeLoc.under = loc(m_compositeProgram, "uUnder");
    m_styleLoc.picture = loc(m_styleProgram, "uPicture");
    m_styleLoc.scene = loc(m_styleProgram, "uScene");
    m_styleLoc.depth = loc(m_styleProgram, "uDepth");
    m_styleLoc.invProj = loc(m_styleProgram, "uInvProj");
    m_styleLoc.texel = loc(m_styleProgram, "uTexel");
    m_styleLoc.style = loc(m_styleProgram, "uStyle");
    m_styleLoc.under = loc(m_styleProgram, "uUnder");
    m_styleLoc.black = loc(m_styleProgram, "uBlack");
    m_blackLoc = loc(m_blackProgram, "uPicture");
    return true;
}

void PostEffects::createTarget(Target &t, int width, int height, bool withDepth,
                               bool depthRenderbuffer)
{
    t.width = width;
    t.height = height;
    t.depthIsRenderbuffer = depthRenderbuffer;

    glGenTextures(1, &t.color);
    glBindTexture(GL_TEXTURE_2D, t.color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.color, 0);

    if (withDepth)
    {
        if (depthRenderbuffer)
        {
            glGenRenderbuffers(1, &t.depth);
            glBindRenderbuffer(GL_RENDERBUFFER, t.depth);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                      t.depth);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
        }
        else
        {
            glGenTextures(1, &t.depth);
            glBindTexture(GL_TEXTURE_2D, t.depth);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, width, height, 0, GL_DEPTH_STENCIL,
                         GL_UNSIGNED_INT_24_8, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
                                   t.depth, 0);
        }
    }
    glBindTexture(GL_TEXTURE_2D, 0);

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        fprintf(stderr, "PostEffects: framebuffer incomplete (0x%x)\n", status);
}

void PostEffects::releaseTarget(Target &t)
{
    if (t.fbo)
        glDeleteFramebuffers(1, &t.fbo);
    if (t.color)
        glDeleteTextures(1, &t.color);
    if (t.depth)
    {
        if (t.depthIsRenderbuffer)
            glDeleteRenderbuffers(1, &t.depth);
        else
            glDeleteTextures(1, &t.depth);
    }
    t = Target();
}

void PostEffects::releaseTargets()
{
    if (m_materialTarget)
        glDeleteTextures(1, &m_materialTarget);
    m_materialTarget = 0;
    releaseTarget(m_scene);
    releaseTarget(m_copy);
    releaseTarget(m_reflection);
    releaseTarget(m_halfA);
    releaseTarget(m_halfB);
    releaseTarget(m_rays);
    releaseTarget(m_murk);
    releaseTarget(m_murkTmp);
    releaseTarget(m_styled);
    releaseTarget(m_black);
    releaseTarget(m_shaftNear);
    releaseTarget(m_shaftFar);
}

void PostEffects::bindTarget(const Target &t)
{
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glViewport(0, 0, t.width, t.height);
}

void PostEffects::fullscreenQuad()
{
    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDepthMask(GL_FALSE);
    glBegin(GL_QUADS);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glVertex2f(1.0f, 1.0f);
    glVertex2f(-1.0f, 1.0f);
    glEnd();
    glPopAttrib();
}

void PostEffects::beginFrame(int width, int height)
{
    if (width < 2)
        width = 2;
    if (height < 2)
        height = 2;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_outputFbo);
    glGetIntegerv(GL_VIEWPORT, m_outputViewport);
    m_materialsPending = false;

    if (width != m_width || height != m_height)
    {
        releaseTargets();
        m_width = width;
        m_height = height;
        createTarget(m_scene, width, height, true, false);
        // the scene's second colour target, for the material reflections
        // (two draw buffers and glClearBufferfv: without them the materials
        // only mirror the sky, materialsReady())
        GLint drawBuffers = 1;
        if (glDrawBuffers && glClearBufferfv)
            glGetIntegerv(GL_MAX_DRAW_BUFFERS, &drawBuffers);
        if (drawBuffers >= 2)
            glGenTextures(1, &m_materialTarget);
        if (m_materialTarget)
        {
            glBindTexture(GL_TEXTURE_2D, m_materialTarget);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT,
                         nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, m_scene.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D,
                                   m_materialTarget, 0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0); // the second only while beginMaterials() says so
            const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
            if (status != GL_FRAMEBUFFER_COMPLETE)
            {
                // without it the materials only mirror the sky (materialsReady())
                fprintf(stderr, "PostEffects: no material target (0x%x)\n", status);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
                glDeleteTextures(1, &m_materialTarget);
                m_materialTarget = 0;
            }
        }
        createTarget(m_copy, width, height, true, false);
        m_mirrorDivisor = m_reflectionsPlan.divisor;
        createTarget(m_reflection, SeaPlan::reflectionSize(width, m_mirrorDivisor),
                     SeaPlan::reflectionSize(height, m_mirrorDivisor), true, true);
        const int halfWidth = SeaPlan::halfSize(width), halfHeight = SeaPlan::halfSize(height);
        const int quarterWidth = SeaPlan::quarterSize(width);
        const int quarterHeight = SeaPlan::quarterSize(height);
        createTarget(m_halfA, halfWidth, halfHeight, false, false);
        createTarget(m_halfB, halfWidth, halfHeight, false, false);
        createTarget(m_rays, halfWidth, halfHeight, false, false);
        // (no rays until they are drawn: never what the card had there)
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        createTarget(m_murk, quarterWidth, quarterHeight, false, false);
        createTarget(m_murkTmp, quarterWidth, quarterHeight, false, false);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_outputFbo));
    }
    else if (m_reflectionsPlan.mirror && m_mirrorDivisor != m_reflectionsPlan.divisor)
    {
        // Water Reflections at another level: the mirrored picture alone
        // again (with Off it is not drawn and keeps its size)
        releaseTarget(m_reflection);
        m_mirrorDivisor = m_reflectionsPlan.divisor;
        createTarget(m_reflection, SeaPlan::reflectionSize(width, m_mirrorDivisor),
                     SeaPlan::reflectionSize(height, m_mirrorDivisor), true, true);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_outputFbo));
    }
}

void PostEffects::setWaterDetail(const RenderPlan::WaterReflections &reflections,
                                 const RenderPlan::Underwater &underwater)
{
    m_reflectionsPlan = reflections;
    m_underwaterPlan = underwater;
}

void PostEffects::setEffectDetail(const RenderPlan::Ssao &ssao,
                                  const RenderPlan::Particles &particles,
                                  const RenderPlan::Clouds &clouds)
{
    m_ssaoPlan = ssao;
    m_particlesPlan = particles;
    m_cloudsPlan = clouds;
}

void PostEffects::beginReflection()
{
    bindTarget(m_reflection);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}

void PostEffects::endReflection()
{
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_outputFbo));
}

void PostEffects::beginScene()
{
    bindTarget(m_scene);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glGetFloatv(GL_MODELVIEW_MATRIX, m_view);
    glGetFloatv(GL_PROJECTION_MATRIX, m_proj);
    if (!invert(m_proj, m_invProj))
        identity(m_invProj);
}

void PostEffects::drawSky(const SkyState &sky, float time, bool behind)
{
    GLint previousProgram = 0;
    if (behind)
        glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    float view[16];
    float proj[16];
    float viewProj[16];
    float invViewProj[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, view);
    glGetFloatv(GL_PROJECTION_MATRIX, proj);
    multiply(proj, view, viewProj);
    if (!invert(viewProj, invViewProj))
        identity(invViewProj);

    float sunColor[3];
    SeaPlan::sunColour(sky, sunColor);

    glUseProgram(m_skyProgram);
    glUniformMatrix4fv(m_skyLoc.invViewProj, 1, GL_FALSE, invViewProj);
    glUniform3fv(m_skyLoc.sunDir, 1, sky.sunDir);
    glUniform3fv(m_skyLoc.moonDir, 1, sky.moonDir);
    glUniform3fv(m_skyLoc.sunColor, 1, sunColor);
    glUniform3fv(m_skyLoc.zenith, 1, sky.zenith);
    glUniform3fv(m_skyLoc.horizon, 1, sky.horizon);
    glUniform1f(m_skyLoc.day, sky.day);
    glUniform1f(m_skyLoc.dusk, sky.dusk);
    glUniform1f(m_skyLoc.time, time);
    glUniform1f(m_skyLoc.overcast, sky.overcast);
    glUniform1i(m_skyLoc.cloudQuality, m_cloudsPlan.skyQuality()); // (Clouds)
    if (!behind)
    {
        fullscreenQuad();
        glUseProgram(0);
        return;
    }
    // at the far plane (depth 1, which the clear left where nothing is),
    // tested but not written; not into the materials' target
    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_VIEWPORT_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDepthRange(1.0, 1.0);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CLIP_PLANE0);
    if (m_materialsBound)
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glBegin(GL_QUADS);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glVertex2f(1.0f, 1.0f);
    glVertex2f(-1.0f, 1.0f);
    glEnd();
    if (m_materialsBound)
    {
        const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        glDrawBuffers(2, both);
    }
    glPopAttrib();
    glUseProgram(static_cast<GLuint>(previousProgram));
}

void PostEffects::applySSAO()
{
    bindTarget(m_halfA);
    glUseProgram(m_ssaoProgram);
    bindTexture(0, m_scene.depth);
    glUniform1i(m_ssaoLoc.depth, 0);
    glUniformMatrix4fv(m_ssaoLoc.proj, 1, GL_FALSE, m_proj);
    glUniformMatrix4fv(m_ssaoLoc.invProj, 1, GL_FALSE, m_invProj);
    glUniform2f(m_ssaoLoc.texel, 2.0f / static_cast<float>(m_width),
                2.0f / static_cast<float>(m_height));
    glUniform1f(m_ssaoLoc.radius, SeaPlan::kSsaoRadius);
    glUniform1i(m_ssaoLoc.samples, m_ssaoPlan.samples);
    fullscreenQuad();
    unbindTextures(1);

    // Depth-aware bilateral blur smooths half-res AO without dark halos across
    // silhouettes of trees, rails and posts against bright sky.
    bilateralBlur(m_halfA, m_halfB, m_scene.depth, SeaPlan::kAoBlurRadius);

    // Multiply the blurred occlusion into the scene colour.
    bindTarget(m_scene);
    glUseProgram(m_aoApplyProgram);
    bindTexture(0, m_halfA.color);
    glUniform1i(m_aoApplyLoc.ao, 0);
    glUniform2f(m_aoApplyLoc.texel, 1.0f / static_cast<float>(m_halfA.width),
                1.0f / static_cast<float>(m_halfA.height));
    glUniform1f(m_aoApplyLoc.strength, SeaPlan::kAoStrength);
    glPushAttrib(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_SRC_COLOR);
    fullscreenQuad();
    glPopAttrib();
    unbindTextures(1);
    glUseProgram(0);
}

void PostEffects::applyWetGround(const AdvancedLighting &lighting, float wetness, float rain,
                                 float time)
{
    // The reflections read the scene, so they need a copy of it.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_scene.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_copy.fbo);
    glBlitFramebuffer(0, 0, m_width, m_height, 0, 0, m_width, m_height,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                      GL_NEAREST);
    bindTarget(m_scene);

    float invView[16];
    if (!invert(m_view, invView))
        identity(invView);
    const SkyState &sky = lighting.sky();
    float sunColor[3];
    SeaPlan::sunColour(sky, sunColor);

    glUseProgram(m_wetProgram);
    bindTexture(0, m_copy.color);
    bindTexture(1, m_copy.depth);
    glUniform1i(m_wetLoc.refraction, 0);
    glUniform1i(m_wetLoc.depth, 1);
    glUniformMatrix4fv(m_wetLoc.proj, 1, GL_FALSE, m_proj);
    glUniformMatrix4fv(m_wetLoc.invProj, 1, GL_FALSE, m_invProj);
    glUniformMatrix4fv(m_wetLoc.invView, 1, GL_FALSE, invView);
    glUniform2f(m_wetLoc.texel, 1.0f / static_cast<float>(m_width),
                1.0f / static_cast<float>(m_height));
    glUniform1f(m_wetLoc.wetness, wetness);
    glUniform1f(m_wetLoc.rain, rain);
    glUniform1i(m_wetLoc.ssrOn, m_reflectionsPlan.screenSpace ? 1 : 0); // (Water Reflections)
    glUniform1f(m_wetLoc.time, time);
    glUniform1f(m_wetLoc.waterLevel, waterLevel);
    glUniform3fv(m_wetLoc.zenith, 1, sky.zenith);
    glUniform3fv(m_wetLoc.horizon, 1, sky.horizon);
    glUniform3fv(m_wetLoc.sunDir, 1, sky.sunDir);
    glUniform3fv(m_wetLoc.moonDir, 1, sky.moonDir);
    glUniform3fv(m_wetLoc.sunColor, 1, sunColor);
    glUniform1f(m_wetLoc.day, sky.day);
    glUniform1f(m_wetLoc.dusk, sky.dusk);
    glUniform1f(m_wetLoc.overcast, sky.overcast);
    glUniform1i(m_wetLoc.cloudQuality, m_cloudsPlan.workedOutQuality()); // (Clouds)
    glUniform3fv(m_wetLoc.lightDir, 1, sky.lightDir);
    glUniform3fv(m_wetLoc.lightColor, 1, sky.lightColor);
    glPushAttrib(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    fullscreenQuad();
    glPopAttrib();
    unbindTextures(2);
    glUseProgram(0);
}

void PostEffects::beginMaterials()
{
    if (!m_materialTarget)
        return;
    // the light shader writes gl_FragData[1] into it; clear it to "no
    // material" first (the sky, drawn after the ground, writes only the
    // scene's colour: drawSky's behind)
    const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, both);
    const GLfloat none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glClearBufferfv(GL_COLOR, 1, none);
    m_materialsBound = true;
    m_materialsPending = true;
}

void PostEffects::coverMaterials(bool on)
{
    if (!m_materialsPending)
        return;
    // The water shader writes gl_FragColor, which goes to every draw buffer:
    // its alpha, 1, is "no material" in the second (MaterialOptics.h), so a
    // material the water covers is not traced on top of the water.
    const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    if (on)
        glDrawBuffers(2, both);
    else
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
}

void PostEffects::endMaterials()
{
    if (!m_materialsBound)
        return;
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    m_materialsBound = false;
}

void PostEffects::applyMaterialReflections(const AdvancedLighting &lighting)
{
    m_materialsPending = false;
    if (!m_materialTarget)
        return;
    // The rays read the scene, so they need a copy of it.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_scene.fbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_copy.fbo);
    glBlitFramebuffer(0, 0, m_width, m_height, 0, 0, m_width, m_height,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                      GL_NEAREST);
    bindTarget(m_scene);

    float invView[16];
    if (!invert(m_view, invView))
        identity(invView);
    const SkyState &sky = lighting.sky();
    float sunColor[3];
    SeaPlan::sunColour(sky, sunColor); // (as the light shader's, till the sun's square sinks)
    // the ambient light the light shader lights with (AdvancedLighting::prepare)
    const float *skyAmbient = lighting.skyAmbient();
    const float *groundAmbient = lighting.groundAmbient();

    glUseProgram(m_materialProgram);
    bindTexture(0, m_copy.color);
    bindTexture(1, m_copy.depth);
    bindTexture(2, m_materialTarget);
    glUniform1i(m_materialLoc.refraction, 0);
    glUniform1i(m_materialLoc.depth, 1);
    glUniform1i(m_materialLoc.material, 2);
    glUniformMatrix4fv(m_materialLoc.proj, 1, GL_FALSE, m_proj);
    glUniformMatrix4fv(m_materialLoc.invProj, 1, GL_FALSE, m_invProj);
    glUniformMatrix4fv(m_materialLoc.invView, 1, GL_FALSE, invView);
    glUniform2f(m_materialLoc.texel, 1.0f / static_cast<float>(m_width),
                1.0f / static_cast<float>(m_height));
    glUniform3fv(m_materialLoc.zenith, 1, sky.zenith);
    glUniform3fv(m_materialLoc.horizon, 1, sky.horizon);
    glUniform3fv(m_materialLoc.sunDir, 1, sky.sunDir);
    glUniform3fv(m_materialLoc.sunColor, 1, sunColor);
    glUniform1f(m_materialLoc.dusk, sky.dusk);
    glUniform3fv(m_materialLoc.skyAmbient, 1, skyAmbient);
    glUniform3fv(m_materialLoc.groundAmbient, 1, groundAmbient);
    glPushAttrib(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    fullscreenQuad();
    glPopAttrib();
    unbindTextures(3);
    glUseProgram(0);
}

// The water surface in a display list: a fine grid (the waves move its
// vertices) with four big flat quads round it out to the horizon.
void PostEffects::buildWaterMesh()
{
    const std::vector<float> quads = SeaPlan::surfaceQuads(waterLevel);
    m_waterList = glGenLists(1);
    glNewList(m_waterList, GL_COMPILE);
    // Each quad as two triangles, 0 1 3 and 1 2 3: the waves bend a quad
    // and the split shows in its shape, and GL_QUADS leaves the split to the
    // driver (Mesa's is this one, NVIDIA's the other diagonal: a faint grid
    // over the sea seen from above). VulkanSea splits them the same way.
    glBegin(GL_TRIANGLES);
    for (size_t q = 0; q + 11 < quads.size(); q += 12)
        for (int corner : {0, 1, 3, 1, 2, 3})
        {
            const float *v = &quads[q + static_cast<size_t>(corner) * 3];
            glVertex3f(v[0], v[1], v[2]);
        }
    glEnd();
    glEndList();
}

// The finer mesh (SeaPlan::fineSurface): cells grow from the middle out,
// with no seams between sizes; each vertex carries its cell's width in
// texture coordinate s.
void PostEffects::buildFineWaterMesh()
{
    const SeaPlan::FineSurface surface = SeaPlan::fineSurface(waterLevel);
    const float *v = surface.vertices.data();
    m_fineWaterList = glGenLists(1);
    glNewList(m_fineWaterList, GL_COMPILE);
    for (int k = 0; k < surface.rows; ++k)
    {
        glBegin(GL_TRIANGLE_STRIP);
        for (int i = 0; i < surface.rowVertices; ++i, v += 4)
        {
            glTexCoord1f(v[3]);
            glVertex3f(v[0], v[1], v[2]);
        }
        glEnd();
    }
    glTexCoord1f(v[3]); // (the skirts' cells are all one size)
    glBegin(GL_QUADS);
    for (int i = 0; i < surface.quads * 4; ++i, v += 4)
        glVertex3f(v[0], v[1], v[2]);
    glEnd();
    glEndList();
}

void PostEffects::buildCoastSdf()
{
    const int size = SeaPlan::kCoastSize;
    const std::vector<float> data = SeaPlan::coastField();
    glGenTextures(1, &m_coastSdf);
    glBindTexture(GL_TEXTURE_2D, m_coastSdf);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, size, size, 0, GL_RGBA, GL_FLOAT, data.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void PostEffects::copyScene(bool murk)
{
    // The water needs to see what is under it: copy colour and depth first,
    // because a texture cannot be read while it is being drawn into.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_scene.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_copy.fbo);
    glBlitFramebuffer(0, 0, m_width, m_height, 0, 0, m_width, m_height,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                      GL_NEAREST);
    // and, for the sea at night seen from above, a soft copy of what is
    // under it, for the light that spreads in the water round what is lit
    // there (uMurk; nothing reads it by day, under water or on the ponds)
    if (murk)
    {
        float worldY[4];
        SeaPlan::worldHeightRow(m_view, worldY);
        glUseProgram(m_murkProgram);
        bindTarget(m_murk);
        bindTexture(0, m_copy.color);
        bindTexture(1, m_copy.depth);
        glUniform1i(m_murkLoc.src, 0);
        glUniform1i(m_murkLoc.depth, 1);
        glUniformMatrix4fv(m_murkLoc.invProj, 1, GL_FALSE, m_invProj);
        glUniform4fv(m_murkLoc.worldY, 1, worldY);
        glUniform1f(m_murkLoc.waterLevel, waterLevel);
        glUniform2f(m_murkLoc.texel, 1.0f / static_cast<float>(m_width),
                    1.0f / static_cast<float>(m_height));
        fullscreenQuad();
        bindTexture(1, 0);
        for (float radius : SeaPlan::kMurkRadii)
            blur(m_murk, m_murkTmp, radius);
    }
    bindTarget(m_scene);
}

void PostEffects::useWaterProgram(const AdvancedLighting &lighting, float time, bool orthographic,
                                  bool underwater, float rain, int island)
{
    float invView[16];
    if (!invert(m_view, invView))
        identity(invView);
    const SkyState &sky = lighting.sky();
    glUseProgram(m_waterProgram);
    bindTexture(0, m_reflection.color);
    bindTexture(1, m_copy.color);
    bindTexture(2, m_copy.depth);
    bindTexture(3, lighting.shadowTexture());
    bindTexture(4, m_coastSdf);
    bindTexture(kMurkUnit, m_murk.color);
    glUniform1i(m_waterLoc.reflection, 0);
    glUniform1i(m_waterLoc.refraction, 1);
    glUniform1i(m_waterLoc.depth, 2);
    glUniform1i(m_waterLoc.shadowMap, 3);
    glUniform1i(m_waterLoc.coastSdf, 4);
    glUniform1i(m_waterLoc.murk, kMurkUnit);
    glUniformMatrix4fv(m_waterLoc.lightMatrix, 1, GL_FALSE, lighting.lightMatrix());
    glUniform1i(m_waterLoc.shadowsOn, lighting.shadowMapValid() ? 1 : 0);
    // (the fine map's texel at this Shadows level, as VulkanSea's plan.fine.texel)
    glUniform1f(m_waterLoc.shadowTexel, 1.0f / static_cast<float>(lighting.fineShadowSize()));
    glUniformMatrix4fv(m_waterLoc.proj, 1, GL_FALSE, m_proj);
    glUniformMatrix4fv(m_waterLoc.invProj, 1, GL_FALSE, m_invProj);
    glUniformMatrix4fv(m_waterLoc.view, 1, GL_FALSE, m_view);
    glUniform2f(m_waterLoc.screen, static_cast<float>(m_width), static_cast<float>(m_height));
    glUniform3f(m_waterLoc.camPos, invView[12], invView[13], invView[14]);
    glUniform1f(m_waterLoc.time, time);
    glUniform3fv(m_waterLoc.lightDir, 1, sky.lightDir);
    glUniform3fv(m_waterLoc.lightColor, 1, sky.lightColor);
    glUniform3fv(m_waterLoc.zenith, 1, sky.zenith);
    glUniform3fv(m_waterLoc.horizon, 1, sky.horizon);
    {
        float sunColor[3];
        SeaPlan::sunColour(sky, sunColor);
        glUniform3fv(m_waterLoc.sunDir, 1, sky.sunDir);
        glUniform3fv(m_waterLoc.moonDir, 1, sky.moonDir);
        glUniform3fv(m_waterLoc.sunColor, 1, sunColor);
        glUniform1f(m_waterLoc.day, sky.day);
        glUniform1f(m_waterLoc.dusk, sky.dusk);
        glUniform1f(m_waterLoc.night, sky.night);
        glUniform1f(m_waterLoc.overcast, sky.overcast);
        glUniform1i(m_waterLoc.cloudQuality, m_cloudsPlan.workedOutQuality()); // (Clouds)
        glUniform1f(m_waterLoc.waterLevel, waterLevel);
    }
    glUniform1f(m_waterLoc.fogDensity, SeaPlan::fogDensity(orthographic, sky.sunDir[1], rain));
    glUniform1i(m_waterLoc.under, underwater ? 1 : 0);
    glUniform3fv(m_waterLoc.deepColor, 1, m_deepColor);
    // (World > Reflect: Sky reads the sky map and wins over Water
    // Reflections: no mirrored view and no screen-space rays)
    glUniform1i(m_waterLoc.ssrOn,
                !orthographic && !m_skyMapped && m_reflectionsPlan.screenSpace ? 1 : 0);
    glUniform1i(m_waterLoc.skyOnly, m_skyMapped ? 1 : 0);
    glUniform1i(m_waterLoc.planarOn, m_reflectionsPlan.mirror && !m_skyMapped ? 1 : 0);
    glUniform1f(m_waterLoc.rain, rain);
    glUniform1i(m_waterLoc.island, island);
}

void PostEffects::drawWater(const AdvancedLighting &lighting, float time, bool orthographic,
                            bool underwater, float rain)
{
    PerfScope part(PerfStage::Water);
    float invView[16];
    if (!invert(m_view, invView))
        identity(invView);

    // Put the fine grid where the camera is looking (SeaPlan), snapped to
    // the cell size so the vertices do not swim as the camera moves.
    const float reach = SeaPlan::gridReach();
    float cx, cz;
    SeaPlan::gridCentre(invView, waterLevel, orthographic, cx, cz);
    // the wave equation's grid stays round the same place; its steps due
    // run now, before the scene is copied (they draw into frame buffers
    // of their own)
    const bool fine = WaterWaves::fineMesh(m_surface.model());
    m_surface.simulate(time, cx, cz);
    // (the night glow's copy only when the shader will read it: above the
    // sea once the dusk has faded)
    copyScene(SeaPlan::murkWanted(lighting.sky(), underwater) &&
              !m_skyMapped); // (the sky map reads no scene)
    SeaPlan::snapCentre(fine, cx, cz);

    useWaterProgram(lighting, time, orthographic, underwater, rain, 0);
    glUniform2f(m_waterLoc.center, cx, cz);
    glUniform1f(m_waterLoc.waveReach, reach);
    m_surface.bind(m_waterProgram, kHeightMapUnit, kWaveStateUnit);

    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    coverMaterials(true);
    if (fine)
    {
        if (!m_fineWaterList)
            buildFineWaterMesh();
        glCallList(m_fineWaterList);
    }
    else
    {
        if (!m_waterList)
            buildWaterMesh();
        glCallList(m_waterList);
    }
    coverMaterials(false);
    glPopAttrib();

    m_surface.unbind(kHeightMapUnit, kWaveStateUnit);
    bindTexture(kMurkUnit, 0);
    unbindTextures(5);
    glUseProgram(0);
}

void PostEffects::drawSurfaceWater(const AdvancedLighting &lighting, float time, bool orthographic,
                                   float rain, SceneCallbacks &scene)
{
    // no pond, stream or fall in view: nothing to draw, and no copy of the
    // whole picture for it (the passes after it copy what they read)
    if (!scene.surfaceWaterInView())
        return;
    PerfScope part(PerfStage::Water);
    // With the eye in it (a fall, a pond) the faces seen from outside come
    // first, the others with those in the picture they look through: a fall
    // is seen from under the pond beside it.
    float invView[16];
    const bool within = invert(m_view, invView) && scene.surfaceWaterRound(invView + 12);
    for (int side = 0; side < (within ? 2 : 1); ++side)
    {
        // after the sea, so the water on land sees the sea through it too
        copyScene(false);
        useWaterProgram(lighting, time, orthographic, false, rain, 1);

        glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_CURRENT_BIT);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        if (within)
        {
            glEnable(GL_CULL_FACE);
            glFrontFace(BlockMesh::counterClockwiseFront(m_view, m_proj) ? GL_CCW : GL_CW);
            glCullFace(side == 0 ? GL_BACK : GL_FRONT);
        }
        glDepthMask(GL_TRUE);
        // the water's display lists bind their textures: on a unit the
        // program does not read
        glActiveTexture(GL_TEXTURE7);
        coverMaterials(true);
        scene.drawSurfaceWater();
        coverMaterials(false);
        glBindTexture(GL_TEXTURE_2D, 0);
        glPopAttrib();

        bindTexture(kMurkUnit, 0);
        unbindTextures(5);
        glUseProgram(0);
    }
}

void PostEffects::setUnderwaterCamera(const float cameraPos[3], const SkyState &sky)
{
    // The water around the camera (SeaPlan).
    for (int i = 0; i < 3; ++i)
        m_camera[i] = cameraPos[i];
    SeaPlan::waterColours(waterLevel, cameraPos, sky, m_shallowColor, m_deepColor);
}

void PostEffects::drawRain(const SkyState &sky, float time, float rain)
{
    float invView[16];
    if (!invert(m_view, invView))
        identity(invView);
    if (m_rainSeeds.empty())
        m_rainSeeds = SeaPlan::rainSeeds();
    // (Particles: a share of them, RenderPlan::particles)
    const int streaks = RenderPlan::particleCount(SeaPlan::rainStreaks(rain), m_particlesPlan);
    float colour[3];
    SeaPlan::rainColour(sky.day, colour);

    glUseProgram(m_particleProgram);
    glUniform3f(m_particleLoc.camPos, invView[12], invView[13], invView[14]);
    glUniform1f(m_particleLoc.time, time);
    glUniform1f(m_particleLoc.box, SeaPlan::kRainBox);
    glUniform1f(m_particleLoc.pointScale, 1.0f);
    glUniform1f(m_particleLoc.waterLevel, waterLevel);
    glUniform1i(m_particleLoc.mode, 2);
    glUniform3fv(m_particleLoc.color, 1, colour);

    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glLineWidth(1.0f);
    glBegin(GL_LINES);
    for (int i = 0; i < 2 * streaks; ++i)
        glVertex4fv(&m_rainSeeds[static_cast<size_t>(i) * 4]);
    glEnd();
    glPopAttrib();
    glUseProgram(0);
}

void PostEffects::drawParticles(const SkyState &sky, float time)
{
    if (m_specks.empty())
        m_specks = SeaPlan::specks();
    const std::vector<float> bubbles = SeaPlan::bubbles(bubbleSources);
    float speckColour[3], bubbleColour[3];
    SeaPlan::particleColours(sky.day, speckColour, bubbleColour);

    glUseProgram(m_particleProgram);
    glUniform3fv(m_particleLoc.camPos, 1, m_camera);
    glUniform1f(m_particleLoc.time, time);
    glUniform1f(m_particleLoc.box, 36.0f);
    glUniform1f(m_particleLoc.pointScale, SeaPlan::pointScale(m_proj, m_height));
    glUniform1f(m_particleLoc.waterLevel, waterLevel);

    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_POINT_SPRITE);

    glUniform1i(m_particleLoc.mode, 0);
    glUniform3fv(m_particleLoc.color, 1, speckColour);
    // (Particles: the first of them, RenderPlan::particles; the bubbles
    // from every source, SeaPlan::bubbles)
    const size_t specks = static_cast<size_t>(
        RenderPlan::particleCount(static_cast<int>(m_specks.size() / 3), m_particlesPlan));
    const size_t bubbleCount = static_cast<size_t>(
        RenderPlan::particleCount(static_cast<int>(bubbles.size() / 4), m_particlesPlan));
    glBegin(GL_POINTS);
    for (size_t i = 0; i + 2 < m_specks.size() && i < 3 * specks; i += 3)
        glVertex3f(m_specks[i], m_specks[i + 1], m_specks[i + 2]);
    glEnd();

    glUniform1i(m_particleLoc.mode, 1);
    glUniform3fv(m_particleLoc.color, 1, bubbleColour);
    glBegin(GL_POINTS);
    for (size_t i = 0; i + 3 < bubbles.size() && i < 4 * bubbleCount; i += 4)
        glVertex4f(bubbles[i], bubbles[i + 1], bubbles[i + 2], bubbles[i + 3]);
    glEnd();

    glPopAttrib();
    glUseProgram(0);
}

void PostEffects::applyUnderwater(const AdvancedLighting &lighting, float time)
{
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_scene.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_copy.fbo);
    glBlitFramebuffer(0, 0, m_width, m_height, 0, 0, m_width, m_height,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                      GL_NEAREST);

    float viewProj[16];
    float invViewProj[16];
    multiply(m_proj, m_view, viewProj);
    if (!invert(viewProj, invViewProj))
        identity(invViewProj);

    drawShafts(lighting, invViewProj, time);

    // Fog the scene and add the shafts.
    fogUnderwater(lighting, invViewProj);
}

// The shafts into m_rays at half size: the shaft map, then the rays.
void PostEffects::drawShafts(const AdvancedLighting &lighting, const float invViewProj[16],
                             float time)
{
    const SkyState &sky = lighting.sky();
    // The shaft map: a square round the camera (SeaPlan::shaftMap).
    const SeaPlan::ShaftMap map = SeaPlan::shaftMap(sky.lightDir, m_camera, waterLevel);
    if (m_shaftNear.fbo == 0)
    {
        createTarget(m_shaftNear, SeaPlan::kShaftTexels, SeaPlan::kShaftTexels, false, false);
        createTarget(m_shaftFar, SeaPlan::kShaftTexels, SeaPlan::kShaftTexels, false, false);
    }
    glUseProgram(m_shaftMapProgram);
    glUniform2fv(m_shaftMapLoc.mapCenter, 1, map.centre);
    glUniform1f(m_shaftMapLoc.mapSize, SeaPlan::kShaftMapSize);
    glUniform1f(m_shaftMapLoc.time, time);
    bindTarget(m_shaftNear);
    glUniform4fv(m_shaftMapLoc.depths, 1, map.nearDepths);
    fullscreenQuad();
    bindTarget(m_shaftFar);
    glUniform4fv(m_shaftMapLoc.depths, 1, map.farDepths);
    fullscreenQuad();

    // Light shafts at half size (the expensive part), smoothed with a
    // depth-aware blur to hide dither without haloing foreground geometry.
    bindTarget(m_rays);
    glUseProgram(m_shaftsProgram);
    bindTexture(3, m_shaftNear.color);
    bindTexture(4, m_shaftFar.color);
    glUniform1i(m_shaftsLoc.shaftNear, 3);
    glUniform1i(m_shaftsLoc.shaftFar, 4);
    glUniform2fv(m_shaftsLoc.mapCenter, 1, map.centre);
    glUniform1f(m_shaftsLoc.mapSize, SeaPlan::kShaftMapSize);
    bindTexture(0, m_copy.depth);
    bindTexture(1, lighting.shadowTexture());
    bindTexture(2, lighting.farShadowTexture());
    glUniform1i(m_shaftsLoc.depth, 0);
    glUniform1i(m_shaftsLoc.shadowMap, 1);
    glUniformMatrix4fv(m_shaftsLoc.lightMatrix, 1, GL_FALSE, lighting.lightMatrix());
    glUniform1i(m_shaftsLoc.shadowsOn, lighting.shadowMapValid() ? 1 : 0);
    glUniform1i(m_shaftsLoc.farShadowMap, 2);
    glUniformMatrix4fv(m_shaftsLoc.farMatrix, 1, GL_FALSE, lighting.farMatrix());
    glUniform1i(m_shaftsLoc.farOn,
                (lighting.shadowMapValid() && lighting.farShadowValid()) ? 1 : 0);
    glUniformMatrix4fv(m_shaftsLoc.invViewProj, 1, GL_FALSE, invViewProj);
    glUniform3fv(m_shaftsLoc.camPos, 1, m_camera);
    glUniform3fv(m_shaftsLoc.lightDir, 1, sky.lightDir);
    glUniform3fv(m_shaftsLoc.lightColor, 1, sky.lightColor);
    glUniform1f(m_shaftsLoc.waterLevel, waterLevel);
    glUniform1f(m_shaftsLoc.time, time);
    glUniform1i(m_shaftsLoc.headOn, lighting.headlightOn() ? 1 : 0);
    glUniform3fv(m_shaftsLoc.headPos, 1, lighting.headlightPosition());
    glUniform3fv(m_shaftsLoc.headDir, 1, lighting.headlightDirection());
    glUniform1i(m_shaftsLoc.steps, m_underwaterPlan.shaftSteps);
    fullscreenQuad();
    unbindTextures(5);
    bilateralBlur(m_rays, m_halfB, m_copy.depth, SeaPlan::kShaftBlurRadius);
}

void PostEffects::fogUnderwater(const AdvancedLighting &lighting, const float invViewProj[16])
{
    const SkyState &sky = lighting.sky();
    bindTarget(m_scene);
    glUseProgram(m_underwaterProgram);
    bindTexture(0, m_copy.color);
    bindTexture(1, m_copy.depth);
    bindTexture(2, m_rays.color);
    glUniform1i(m_underwaterLoc.scene, 0);
    glUniform1i(m_underwaterLoc.depth, 1);
    glUniform1i(m_underwaterLoc.shafts, 2);
    glUniformMatrix4fv(m_underwaterLoc.invViewProj, 1, GL_FALSE, invViewProj);
    glUniform3fv(m_underwaterLoc.camPos, 1, m_camera);
    glUniform3fv(m_underwaterLoc.shallowColor, 1, m_shallowColor);
    glUniform3fv(m_underwaterLoc.deepColor, 1, m_deepColor);
    glUniform3fv(m_underwaterLoc.lightDir, 1, sky.lightDir);
    glUniform3fv(m_underwaterLoc.lightColor, 1, sky.lightColor);
    glUniform1f(m_underwaterLoc.waterLevel, waterLevel);
    fullscreenQuad();
    unbindTextures(3);
    glUseProgram(0);
}

void PostEffects::blur(Target &src, Target &tmp, float radius)
{
    glUseProgram(m_blurProgram);
    glUniform1i(m_blurLoc.src, 0);

    bindTarget(tmp);
    bindTexture(0, src.color);
    glUniform2f(m_blurLoc.step, radius / static_cast<float>(src.width), 0.0f);
    fullscreenQuad();

    bindTarget(src);
    bindTexture(0, tmp.color);
    glUniform2f(m_blurLoc.step, 0.0f, radius / static_cast<float>(src.height));
    fullscreenQuad();
}

void PostEffects::bilateralBlur(Target &src, Target &tmp, unsigned int depthTex, float radius)
{
    glUseProgram(m_shaftBlurProgram);
    glUniform1i(m_shaftBlurLoc.src, 0);
    glUniform1i(m_shaftBlurLoc.depth, 1);
    glUniformMatrix4fv(m_shaftBlurLoc.invProj, 1, GL_FALSE, m_invProj);
    bindTexture(1, depthTex);

    bindTarget(tmp);
    bindTexture(0, src.color);
    glUniform2f(m_shaftBlurLoc.step, radius / static_cast<float>(src.width), 0.0f);
    fullscreenQuad();

    bindTarget(src);
    bindTexture(0, tmp.color);
    glUniform2f(m_shaftBlurLoc.step, 0.0f, radius / static_cast<float>(src.height));
    fullscreenQuad();
    unbindTextures(2);
}

void PostEffects::finish(const SkyState &sky, bool bloom, bool godRays, bool underwater)
{
    SeaPlan::GodRays rays; // (none: no colour)

    if (bloom)
    {
        // Bloom: keep the bright part at half size and blur across three radii
        // for a soft, wide halo around the sun, water glints and night lamps.
        bindTarget(m_halfA);
        glUseProgram(m_brightProgram);
        bindTexture(0, m_scene.color);
        glUniform1i(m_brightLoc.scene, 0);
        glUniform2f(m_brightLoc.texel, 1.0f / static_cast<float>(m_width),
                    1.0f / static_cast<float>(m_height));
        fullscreenQuad();
        for (float radius : SeaPlan::kBloomRadii)
            blur(m_halfA, m_halfB, radius);
    }

    // God rays (Video Settings, on their own since ADR 0032): only when the
    // sun is up and in front of the camera.
    if (godRays)
        rays = SeaPlan::godRays(sky, m_proj, m_view, underwater, m_width, m_height);
    if (rays.drawn)
    {
        bindTarget(m_rays);
        glUseProgram(m_raysProgram);
        bindTexture(0, m_scene.depth);
        bindTexture(1, m_scene.color);
        glUniform1i(m_raysLoc.depth, 0);
        glUniform1i(m_raysLoc.scene, 1);
        glUniform2fv(m_raysLoc.sunUV, 1, rays.sunUv);
        glUniform1f(m_raysLoc.aspect, rays.aspect);
        fullscreenQuad();
    }

    // (with a style, into a picture of its own for the style pass below)
    const bool styled = m_style != 0;
    if (styled)
    {
        if (!m_styled.fbo)
            createTarget(m_styled, m_width, m_height, false, false);
        bindTarget(m_styled);
    }
    else
    {
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_outputFbo));
        glViewport(m_outputViewport[0], m_outputViewport[1], m_outputViewport[2],
                   m_outputViewport[3]);
    }
    glUseProgram(m_compositeProgram);
    bindTexture(0, m_scene.color);
    bindTexture(1, m_halfA.color);
    bindTexture(2, m_rays.color);
    glUniform1i(m_compositeLoc.scene, 0);
    glUniform1i(m_compositeLoc.bloom, 1);
    glUniform1i(m_compositeLoc.rays, 2);
    glUniform1i(m_compositeLoc.bloomOn, bloom ? 1 : 0);
    glUniform3fv(m_compositeLoc.rayColor, 1, rays.colour);
    glUniform1f(m_compositeLoc.exposure, SeaPlan::exposure(sky, underwater, m_view));
    glUniform1f(m_compositeLoc.vibrance, SeaPlan::vibrance(sky, underwater));
    glUniform1f(m_compositeLoc.under, underwater ? 1.0f : 0.0f);
    fullscreenQuad();
    if (styled)
    {
        if (m_style == 2)
        {
            // Sketch's black point, into one texel (kBlackPointFragment)
            if (!m_black.fbo)
                createTarget(m_black, 1, 1, false, false);
            bindTarget(m_black);
            glUseProgram(m_blackProgram);
            bindTexture(0, m_styled.color);
            glUniform1i(m_blackLoc, 0);
            fullscreenQuad();
        }
        // Video Settings > Style on the picture just drawn (kStyleFragment)
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_outputFbo));
        glViewport(m_outputViewport[0], m_outputViewport[1], m_outputViewport[2],
                   m_outputViewport[3]);
        glUseProgram(m_styleProgram);
        bindTexture(0, m_styled.color);
        bindTexture(1, m_scene.color);
        bindTexture(2, m_scene.depth);
        glUniform1i(m_styleLoc.picture, 0);
        glUniform1i(m_styleLoc.scene, 1);
        glUniform1i(m_styleLoc.depth, 2);
        glUniformMatrix4fv(m_styleLoc.invProj, 1, GL_FALSE, m_invProj);
        glUniform2f(m_styleLoc.texel, 1.0f / static_cast<float>(m_width),
                    1.0f / static_cast<float>(m_height));
        glUniform1i(m_styleLoc.style, m_style);
        glUniform1f(m_styleLoc.under, underwater ? 1.0f : 0.0f);
        bindTexture(3, m_black.color); // (0 until Sketch, which alone reads it)
        glUniform1i(m_styleLoc.black, 3);
        fullscreenQuad();
    }
    unbindTextures(4);
    glUseProgram(0);
}

void renderAdvancedFrame(AdvancedLighting &lighting, PostEffects &effects, LightingFrame frame,
                         const EffectToggles &toggles, int width, int height, SceneCallbacks &scene)
{
    // Where the camera is, to know whether it is under water.
    float view[16];
    float invView[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, view);
    if (!invert(view, invView))
        identity(invView);
    const float camera[3] = {invView[12], invView[13], invView[14]};
    const bool underwater = toggles.water && !frame.orthographic && camera[1] < effects.waterLevel;
    if (toggles.water)
        frame.waterLevel = effects.waterLevel;
    frame.cameraUnderwater = underwater;
    // The shadow map follows the camera: centred a little ahead of it, where
    // most of what it sees lies.
    frame.hasFocus = true;
    for (int k = 0; k < 3; ++k)
        frame.focus[k] = camera[k] - invView[8 + k] * kShadowReach * 0.55f;

    // (a far train stamped on the cached coarse map, not the world drawn
    // into it again each frame it moves: cascade 2, the train alone)
    lighting.setStampFarTrain(true);
    // (and the cloud shadows worked out once into a map, not again for
    // every pixel of every pass)
    lighting.setBakeCloudShadows(true);
    lighting.setCloudShadows(toggles.clouds.drawn); // (Clouds Off: none)
    lighting.prepare(frame);
    if (frame.shadows)
    {
        PerfScope phase(PerfStage::Shadows);
        for (int cascade = 0; cascade < lighting.shadowCascades(); ++cascade)
        {
            if (!lighting.cascadeNeedsUpdate(cascade))
                continue;
            lighting.beginShadowPass(cascade);
            if (cascade == 2)
            {
                if (lighting.farShadowHasTrain())
                    scene.drawTrainShadow();
            }
            else
            {
                scene.drawObjects(true);
                if (toggles.water)
                    scene.drawUnderwater(true);
            }
            lighting.endShadowPass();
        }
    }

    // The sky, the HDR picture and its tone map whatever else is on (ADR
    // 0032: they waited for Water, Bloom or SSAO before); the fixed lights'
    // look only when the effects cannot start on this card. (A
    // non-photorealistic style is drawn in the post pass too; not in the
    // top view, which takes no style.)
    const bool styleOn = toggles.style != 0 && !frame.orthographic;
    const bool post = effects.init();
    if (!post)
    {
        PerfScope phase(PerfStage::Scene);
        frame.hdr = false;
        frame.waterLevel = -1e9f;
        frame.cameraUnderwater = false;
        lighting.begin(frame);
        scene.drawGround();
        scene.drawObjects(false);
        lighting.end();
        glDisable(GL_STENCIL_TEST);
        return;
    }

    frame.hdr = true;
    effects.setWaterDetail(toggles.reflections, toggles.underwater);
    effects.setEffectDetail(toggles.ssaoPlan, toggles.particles, toggles.clouds);
    effects.beginFrame(width, height);
    // (not in the top view, which is for placing control points: there the
    // ink outlined every ripple of the sea and every leaf into dark smears)
    effects.setStyle(styleOn ? toggles.style : 0);
    const SkyState &sky = lighting.sky();
    if (underwater)
        effects.setUnderwaterCamera(camera, sky);

    effects.setSkyMapped(toggles.skyMapped);
    // (Water Reflections Off, or World > Reflect: Sky, which reads the sky
    // map: the mirrored picture neither drawn nor read, uPlanarOn)
    if (toggles.water && !underwater && toggles.reflections.mirror && !toggles.skyMapped)
    {
        PerfScope phase(PerfStage::Reflection);
        // Mirror the camera in the water plane: y -> 2h - y.
        effects.beginReflection();
        glMatrixMode(GL_MODELVIEW);
        glPushMatrix();
        float mirror[16];
        identity(mirror);
        mirror[5] = -1.0f;
        mirror[13] = 2.0f * effects.waterLevel;
        glMultMatrixf(mirror);
        effects.drawSky(sky, frame.time);
        LightingFrame reflected = frame;
        reflected.clipBelowY = effects.waterLevel;
        lighting.begin(reflected);
        scene.clipBelowY = reflected.clipBelowY;
        scene.drawGround();
        scene.drawUnderwater(false); // only what sticks out of the water: the islet
        scene.drawObjects(false);
        scene.clipBelowY = -1e9f;
        lighting.end();
        glDisable(GL_STENCIL_TEST);
        glPopMatrix();
        effects.endReflection();
    }

    // Special materials' reflections traced on screen: not from under the
    // water (its own pass draws what is seen there) nor in the top view.
    const bool tracedMaterials =
        SeaPlan::materialsTraced(frame, underwater) && effects.materialsReady();
    {
        PerfScope phase(PerfStage::Scene);
        effects.beginScene();
        if (tracedMaterials)
            effects.beginMaterials();
        LightingFrame scenePass = frame;
        scenePass.materialsInPost = tracedMaterials;
        lighting.begin(scenePass);
        scene.drawGround();
        if (toggles.water)
            scene.drawUnderwater(false);
        // The sky after the ground and the sea floor, only where they left
        // the depth cleared: its shader no longer runs under the island.
        // (before the objects: the glass blends over it)
        effects.drawSky(sky, frame.time, true);
        scene.waterLater = true; // drawn below, as the sea is
        scene.drawObjects(false);
        scene.waterLater = false;
        lighting.end();
        effects.endMaterials();
        glDisable(GL_STENCIL_TEST);
    }

    PerfScope phase(PerfStage::Post);
    if (toggles.ssao && toggles.ssaoPlan.on) // (SSAO Off: no passes)
        effects.applySSAO();
    if (SeaPlan::wetWanted(frame.wetness, underwater, frame.orthographic))
        effects.applyWetGround(lighting, frame.wetness, frame.rain, frame.time);
    if (underwater)
        effects.drawParticles(sky, frame.time);
    if (toggles.water)
        effects.drawWater(lighting, frame.time, frame.orthographic, underwater, frame.rain);
    effects.drawSurfaceWater(lighting, frame.time, frame.orthographic, frame.rain, scene);
    // after the water, so the rails over the sea mirror the sea and not the
    // sea bed under it (what is under the water traces nothing)
    if (tracedMaterials)
        effects.applyMaterialReflections(lighting);
    if (SeaPlan::rainWanted(frame.rain, underwater, frame.orthographic))
        effects.drawRain(sky, frame.time, frame.rain);
    if (underwater)
        effects.applyUnderwater(lighting, frame.time);
    effects.finish(sky, toggles.bloom, toggles.godRays, underwater);
}
