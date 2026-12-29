#version 460
// Made by SunGlsl::port() (src/Render/Common/SunGlsl.cpp) from the GLSL OpenGL's
// AdvancedLighting has too: do not edit. Change it there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
//
// The sun's light, worked out at each pixel: the fragment shader of the blocks
// (blocksSun.vert) and of the track and the train (modelsSun.vert) when Lighting
// is Sun (VulkanSun.cpp).
#define MATERIAL_COUNT 10

// ADR 0037: each of its builds once more with the shadows from rays shot at
// the sun (rayTracing.glsl) instead of from the two maps: SUN_RAYS, and with the
// others below SUN_WINDOW_RAYS, SUN_OPAQUE_RAYS, SUN_WINDOW_OPAQUE_RAYS.
// Only for cards that can (VulkanSun::lightShader()).
#ifdef SUN_WINDOW_RAYS
#define SUN_WINDOW
#define SUN_RAYS
#endif
#ifdef SUN_OPAQUE_RAYS
#define SUN_OPAQUE
#define SUN_RAYS
#endif
#ifdef SUN_WINDOW_OPAQUE_RAYS
#define SUN_WINDOW_OPAQUE
#define SUN_RAYS
#endif
#ifdef SUN_RAYS
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#endif
#extension GL_GOOGLE_include_directive : require

// this draw's picture (set 1, as blocks.frag and models.frag have it)
layout(set = 1, binding = 0) uniform sampler2D picture;

// the sun's data for this frame, set 2
#define SUN_SET 2
#include "sunData.glsl"
#include "crossFade.glsl"
// The two shadow maps, read with a comparison (VulkanSun's sampler):
// texture(map, vec3(uv, depth)) is 1 where depth <= the map's, else 0,
// blended between the four texels round uv.
layout(set = 2, binding = 1) uniform sampler2DShadow fineMap;
layout(set = 2, binding = 2) uniform sampler2DShadow farMap;
// step 10n: the clouds' shadow, worked out once a frame (cloudMap.frag)
layout(set = 2, binding = 3) uniform sampler2D cloudMap;
// ADR 0037, stage 3 (VulkanRayLight): the scene's depth drawn beforehand, and
// the light that reaches each of its pixels from all round, traced. Read only
// where groundAmbient.w and skyAmbient.w say so (the scene's own pass).
layout(set = 2, binding = 6) uniform sampler2D rayDepth;
layout(set = 2, binding = 7) uniform sampler2D rayLight;
#ifdef SUN_RAYS
#define RAYS_SET 2
#include "rayTracing.glsl"
#define RAY_MAP_TILES
#include "rayMaps.glsl"
#endif

layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 colour;
// glow; sway, or warm light as minus that; crystal light; sky light
layout(location = 4) in vec4 extra;
// what the draw is made of (Materials::tag(): the id, the mask in the
// fraction), as OpenGL's texture unit 2's coordinate (step 10c)
layout(location = 5) flat in float material;
layout(location = 6) in vec3 plantWind; // xz displacement; positive y marks a swaying plant

layout(location = 0) out vec4 outColor;
// Step 10d: the scene's second picture (VulkanSea's, OpenGL's gl_FragData[1]):
// what the post pass traces, MaterialOptics.h. The window's pipelines have no
// second picture: check.ps1 builds this file again with SUN_WINDOW for them
// (SpirV::sunWindowFrag), with no output there, the writes kept in a variable
// nothing reads.
// Step 10l (ADR 0028): built once more for the pictures with no cut-out
// (SUN_OPAQUE, SpirV::sunOpaqueFrag; the window's SUN_WINDOW_OPAQUE both):
// no discard at all, so the card tests the depth before the lighting. The
// mirrored picture's cut below the water is then the vertex shader's clip
// distance (blocksSun.vert built with CLIP_BELOW).
#ifdef SUN_WINDOW_OPAQUE
#define SUN_WINDOW
#define SUN_OPAQUE
#endif
#ifdef SUN_WINDOW
vec4 outMaterial;
#else
layout(location = 1) out vec4 outMaterial;
#endif

// Step 9c: built a second way for the see-through blocks (the glass, the
// water on land; OpenGL's uTranslucent): in HDR their own alpha out,
// which blends them, not how open they are to the rain.
layout(constant_id = 0) const bool kSeeThrough = false;

#include "skyHorizon.glsl"

// Slow spatial curvature so long swells bend and break instead of forming
// straight infinite ridges across the ocean.
vec2 waveWarp(vec2 p, float t)
{
    return vec2(sin(p.y * 0.023 + t * 0.17) * 5.5 + cos((p.x - p.y) * 0.017 - t * 0.13) * 4.0,
                cos(p.x * 0.021 - t * 0.15) * 5.5 + sin((p.x + p.y) * 0.019 + t * 0.11) * 4.0);
}

// Patchy wave-group envelope (sets of larger swells separated by calmer lulls).
float waveGroup(vec2 p, float t, float seed)
{
    float a = sin(p.x * 0.029 - p.y * 0.018 - t * 0.23 + seed);
    float b = cos(p.x * 0.015 + p.y * 0.031 + t * 0.19 - seed * 1.7);
    return 0.62 + 0.38 * (0.5 + 0.5 * a * b) * 1.6;
}

void gerstner(vec2 dir, float len, float amp, float phase, vec2 p, float t, float shortest,
              inout vec3 disp, inout vec3 slope)
{
    if (len < shortest)
        return;
    float k = 6.2831853 / len;
    float w = sqrt(9.8 * k) * 0.85;
    float ph = k * dot(dir, p) - w * t + phase;
    float q = 0.085 / (k * max(amp, 0.001));
    disp.xz += dir * (q * amp * cos(ph));
    disp.y += amp * sin(ph);
    slope.xz += dir * (k * amp * cos(ph));
    slope.y += q * k * amp * sin(ph);
}

// Displacement and normal of the surface at rest position p, from the
// waves at least `shortest` long (the grid's vertices are too far apart to
// follow the shortest ones, which only shade it).
void oceanWaves(vec2 p, float t, float shortest, out vec3 disp, out vec3 normal)
{
    disp = vec3(0.0);
    vec3 s = vec3(0.0);
    vec2 wp = p + waveWarp(p, t);
    float gA = waveGroup(p, t, 0.4);
    float gB = waveGroup(p, t, 2.7);
    gerstner(normalize(vec2(0.92, 0.39)), 43.7, 0.38 * gA, 0.0, wp, t, shortest, disp, s);
    gerstner(normalize(vec2(0.58, -0.81)), 29.3, 0.24 * gB, 2.1, wp, t, shortest, disp, s);
    gerstner(normalize(vec2(-0.31, 0.95)), 21.1, 0.18 * gA, 4.4, wp, t, shortest, disp, s);
    gerstner(normalize(vec2(0.87, -0.49)), 15.7, 0.13 * gB, 1.3, wp, t, shortest, disp, s);
    gerstner(normalize(vec2(-0.64, 0.77)), 11.9, 0.095 * gA, 5.6, wp, t, shortest, disp, s);
    gerstner(normalize(vec2(0.36, 0.93)), 8.9, 0.068 * gB, 3.2, wp, t, shortest, disp, s);
    gerstner(normalize(vec2(-0.82, -0.57)), 6.7, 0.050 * gA, 0.7, wp, t, shortest, disp, s);
    gerstner(normalize(vec2(0.76, 0.65)), 4.9, 0.034 * gB, 4.9, wp, t, shortest, disp, s);
    normal = normalize(vec3(-s.x, 1.0 - s.y, -s.z));
}

// Analytic slope (grad) and symmetric 2x2 curvature Hessian (Hxx, Hzz, Hxz) of
// one Gerstner wave, for optical caustic focusing and volumetric light shafts.
void gerstnerGradHessian(vec2 dir, float len, float amp, float phase, vec2 p, float t,
                         float shortest, inout vec2 grad, inout vec3 hess)
{
    if (len < shortest)
        return;
    float k = 6.2831853 / len;
    float w = sqrt(9.8 * k) * 0.85;
    float ph = k * dot(dir, p) - w * t + phase;
    grad += dir * (k * amp * cos(ph));
    float h = -k * k * amp * sin(ph);
    hess += vec3(h * dir.x * dir.x, h * dir.y * dir.y, h * dir.x * dir.y);
}

void oceanWavesGradHessian(vec2 p, float t, float shortest, out vec2 grad, out vec3 hess)
{
    grad = vec2(0.0);
    hess = vec3(0.0);
    vec2 wp = p + waveWarp(p, t);
    float gA = waveGroup(p, t, 0.4);
    float gB = waveGroup(p, t, 2.7);
    gerstnerGradHessian(normalize(vec2(0.92, 0.39)), 43.7, 0.38 * gA, 0.0, wp, t, shortest, grad,
                        hess);
    gerstnerGradHessian(normalize(vec2(0.58, -0.81)), 29.3, 0.24 * gB, 2.1, wp, t, shortest, grad,
                        hess);
    gerstnerGradHessian(normalize(vec2(-0.31, 0.95)), 21.1, 0.18 * gA, 4.4, wp, t, shortest, grad,
                        hess);
    gerstnerGradHessian(normalize(vec2(0.87, -0.49)), 15.7, 0.13 * gB, 1.3, wp, t, shortest, grad,
                        hess);
    gerstnerGradHessian(normalize(vec2(-0.64, 0.77)), 11.9, 0.095 * gA, 5.6, wp, t, shortest, grad,
                        hess);
    gerstnerGradHessian(normalize(vec2(0.36, 0.93)), 8.9, 0.068 * gB, 3.2, wp, t, shortest, grad,
                        hess);
    gerstnerGradHessian(normalize(vec2(-0.82, -0.57)), 6.7, 0.050 * gA, 0.7, wp, t, shortest, grad,
                        hess);
    gerstnerGradHessian(normalize(vec2(0.76, 0.65)), 4.9, 0.034 * gB, 4.9, wp, t, shortest, grad,
                        hess);
}

// The shorter waves on the open sea, on top of the swells: twenty of them,
// each about 1.2 times shorter than the last (with a little jitter, so no
// two line up), sharp-crested, each pushing the shorter ones along. The
// longer ones run nearer the wind; the shorter they are the wider they
// spread, as wind chop does, their headings stepped evenly across that
// spread so no run of them lines up. Each rises and falls in its own slowly
// drifting groups, and a slow warp bends the crests, so the sea has
// rougher and calmer patches and never repeats (twelve waves of one
// steady ratio, spread evenly round the compass, tiled into a lattice).
// About two in five run back against the rest (see kDetailWave).
// Their slope falls off about x0.89 per wave: strong into the finest
// ripples, the surface shattered the sun into white flecks.
// dist fades the finest ones out far away (they would shimmer); waves
// shorter than `shortest` are left out.
// (The bends change over minutes: changing in half a minute, as the
// swells' warp does, they carried every short wave sideways at up to a
// unit a second.) Its four bends: how
// fast each changes across the sea (along z, x - z, x and x + z) and in
// time, and how far the first two and the last two reach.
const vec4 kWarpFreq = vec4(0.023, 0.017, 0.021, 0.019);
const vec4 kWarpSpeed = vec4(0.021, -0.016, -0.019, 0.014);
const vec2 kWarpReach = vec2(3.3, 2.4);

vec4 oceanDetailBends(vec2 p, float t)
{
    return vec4(p.y, p.x - p.y, p.x, p.x + p.y) * kWarpFreq + t * kWarpSpeed;
}

vec2 oceanDetailWarp(vec2 p, float t)
{
    vec4 w = oceanDetailBends(p, t);
    return p + vec2(sin(w.x) * kWarpReach.x + cos(w.y) * kWarpReach.y,
                    cos(w.z) * kWarpReach.x + sin(w.w) * kWarpReach.y);
}

// The twenty waves, worked out once from the rules below and written down
// here: kDetailWave is each wave's heading (x, z), frequency and speed
// (negative: it runs back against the wind), kDetailPhase its phase, its
// groups' two phases and its slope. (every pixel of the sea and of the sea
// bed worked them all out again for every wave, two or three times a
// pixel: half the caustics' cost on llvmpipe, about a tenth on an RTX 5060
// Laptop, 0.1 of 1.1 ms under water; SeaParityCheck works them
// out again from these rules and checks the numbers here.)
// * Wave i's k-th number (k 1 to 5), 0 to 1: fract(i * a + k * 0.618), the
//   step a irrational and different for each k (the fractional parts of the
//   square roots of 2, 3, 5, 7 and 11), so the numbers spread evenly over
//   the twenty waves and no two of a wave's numbers keep step. (not
//   fract(sin(x) * 43758.5): each wave's frequency builds on the last, and
//   with sin() a driver that fused one multiply-add and another that did
//   not ran the shorter waves out of step; nor Dave Hoskins' hash, with
//   which Mesa's OpenGL and Vulkan drew 3 in 100 pixels of the sea
//   differently. Written down here, they are the same on every driver.)
// * Heading: 0.4 + (1.1 + i / 19) * (side * 2 - 1) * 1.2 radians, side =
//   fract(i * 0.6180339 + 0.13) * 0.8 + number 1 * 0.2. (golden-ratio steps
//   with a little jitter: random headings bunched up and drew the caustics
//   into parallel streaks) Even the longest spread up to about 75 degrees
//   either side of the wind, the shortest about 145: with the longest
//   within 40 of it, the five or six long waves the caustics deeper down
//   come from fell into two bunches about 65 degrees apart, one of them
//   along the x axis, and drew a grid of rounded squares on the sand.
// * Frequency: 0.72 for the longest, each next one 1.2 * (1 + 0.12 *
//   (number 5 - 0.5)) times the last: about 1.2 times, with a little jitter.
//   Slope: 0.13 for the longest, each next one 0.89 times the last.
// * Speed: sqrt(9.8 * frequency) * 0.58 + 0.30 * frequency.
// * Which way it runs: back against the wind where bit i of 247352 is set,
//   waves 3-5, 9, 10 and 14-17 (a still frame looks the same either way),
//   chosen so that any six neighbours, the few that draw the caustics at
//   one depth, run off in directions that all but cancel (their mean
//   velocity under a quarter of their speed). With all of them running
//   within 65 degrees of the wind the caustic net slid downwind as one
//   sheet, like a texture scrolled across the sand; with two in five picked
//   by the golden ratio running back, the ones that did mostly ran across
//   the wind, and the net still slid the same way. Now it re-forms in
//   place, its lines parting and joining, as under a choppy sea.
// * Phase: number 2 * 6.2831853; the groups' phases: numbers 3 and 4 * 6.28.
const float kDetailPush = 0.55; // how far each wave pushes the shorter ones
const vec4 kDetailWave[20] = vec4[20](
    vec4(0.94951248, -0.31372926, 0.72000003, 1.7566617),
    vec4(0.77116841, 0.63663119, 0.82150888, 1.8921393),
    vec4(0.99825448, 0.059058819, 0.97478479, 2.0850849),
    vec4(-0.21447788, 0.97672886, 1.2011029, -2.3502305),
    vec4(0.87010163, 0.49287239, 1.3617702, -2.5273457),
    vec4(0.97830993, -0.20714661, 1.6060177, -2.7828031),
    vec4(0.49777469, 0.86730641, 1.9672985, 3.1368799),
    vec4(0.95853728, 0.28496706, 2.4995477, 3.6204581),
    vec4(0.86377126, -0.50388414, 2.9298255, 3.9868109),
    vec4(0.64887971, 0.76089102, 3.5677547, -4.4998875),
    vec4(0.99994087, 0.01087516, 4.5072522, -5.2069325),
    vec4(0.052291092, 0.99863189, 5.250607, 5.7356844),
    vec4(0.80924916, 0.58746558, 6.3559551, 6.4843192),
    vec4(0.38524556, -0.92281407, 7.9837923, 7.5254717),
    vec4(0.24521507, 0.96946871, 9.2428856, -8.2929382),
    vec4(0.94292825, 0.33299592, 11.121965, -9.3918362),
    vec4(-0.061737157, -0.99809241, 13.890157, -10.934023),
    vec4(0.47489691, 0.88004142, 15.980457, -12.05245),
    vec4(0.55421263, -0.83237511, 19.113937, 13.672274),
    vec4(-0.31428114, 0.94932997, 23.733316, 15.965451));
const vec4 kDetailPhase[20] = vec4[20](
    vec4(1.4832591, 5.3637609, 2.9650142, 0.13),
    vec4(6.08287, 0.56626701, 0.74033201, 0.11569999),
    vec4(4.3992953, 2.0487742, 4.79565, 0.10297299),
    vec4(2.7157197, 3.5312812, 2.5709691, 0.091645963),
    vec4(1.0321474, 5.0137887, 0.34628832, 0.081564903),
    vec4(5.6317592, 0.21629544, 4.4016047, 0.072592765),
    vec4(3.948179, 1.6988026, 2.176924, 0.064607561),
    vec4(2.264605, 3.1813097, 6.2322402, 0.057500727),
    vec4(0.5810312, 4.6638169, 4.0075593, 0.051175646),
    vec4(5.1806426, 6.1463242, 1.7828758, 0.045546323),
    vec4(3.4970689, 1.3488295, 5.8381982, 0.040536229),
    vec4(1.8134949, 2.8313382, 3.6135144, 0.036077242),
    vec4(0.129915, 4.3138437, 1.3888305, 0.032108746),
    vec4(4.7295265, 5.7963524, 5.4441528, 0.028576784),
    vec4(3.0459526, 0.99885792, 3.2194631, 0.025433337),
    vec4(1.3623787, 2.4813666, 0.99478537, 0.02263567),
    vec4(5.9619904, 3.9638722, 5.050108, 0.020145746),
    vec4(4.2784162, 5.4463811, 2.825418, 0.017929714),
    vec4(2.5948424, 0.64888632, 0.60074013, 0.015957445),
    vec4(0.91126853, 2.1313949, 4.6560626, 0.014202125));

// How high wave i runs at p: 0.35 in its calm stretches, 1.35 in its groups.
float oceanDetailGroup(vec2 p, vec2 dir, vec2 phase, float t)
{
    vec2 across = vec2(-dir.y, dir.x);
    return 0.35 + 0.5 + 0.5 * sin(dot(p, across) * 0.031 + phase.x - t * 0.1) *
                             sin(dot(p, dir) * 0.019 + phase.y + t * 0.07);
}

vec2 oceanDetailSlope(vec2 p, float t, float dist, float shortest)
{
    vec2 q = oceanDetailWarp(p, t);
    vec2 g = vec2(0.0);
    for (int i = 0; i < 20; ++i) {
        vec2 dir = kDetailWave[i].xy;
        float freq = kDetailWave[i].z;
        float len = 6.2831853 / freq;
        float lod = (1.0 - smoothstep(35.0, 180.0, dist * freq * 0.14)) *
                    clamp((len - shortest) / max(shortest, 1e-3), 0.0, 1.0);
        if (lod <= 0.001)
            break;
        float x = dot(dir, q) * freq - t * kDetailWave[i].w + kDetailPhase[i].x;
        float slope1d = exp(sin(x) - 1.0) * cos(x);
        // each wave pushes the shorter ones along: sharper chop
        q -= dir * (slope1d * (kDetailPush / freq));
        g += dir * (slope1d * kDetailPhase[i].w * lod * oceanDetailGroup(p, dir, kDetailPhase[i].yz, t));
    }
    return g;
}

// Light focused by the ripples into a moving net on the bed of still water:
// the island's ponds (SeaGlsl's water) and the sea bed (causticsRgb()),
// about 0.15 on average, 1 at the brightest. (its own literal: MSVC takes
// one of at most 16380 bytes, C2026)
float pondCaustic(vec2 q, float t)
{
    // (a tile of 2 pi, far from the origin, where the net is well formed;
    // near it the terms blow up)
    vec2 p = mod(q, 6.2831853) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        float tt = t * (1.0 - 3.5 / float(n + 1));
        i = p + vec2(cos(tt - i.x) + sin(tt + i.y), sin(tt - i.y) + cos(tt + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + tt) / 0.005), p.y / (cos(i.y + tt) / 0.005)));
    }
    c = 1.17 - pow(c / 4.0, 1.4);
    return clamp(pow(abs(c), 7.0), 0.0, 1.0);
}

// Sunlight lost per world unit of depth (red, green, blue). (with half as
// much in the green and a third in the blue, and the caustics a faint net
// on flat light sand, the sand a few units down was as light as the beach
// and the sea bed looked like a swimming pool's; red alone, taken faster,
// turned it a glowing turquoise. At 0.034, 0.020, 0.015 the water was a
// quarter darker than that, and in the morning, when the sun's light comes
// down a longer way, the sea bed was a dull grey cyan, like a cloudy
// evening. At 0.027, 0.013, 0.0095 the sand under the water stayed nearly
// white and pale cyan, a swimming pool's floor again: sea water takes a
// little of the blue as well as the red, and the green goes furthest, so
// the sand a few units down is a soft sea green, about as light.)
const vec3 kWaterAbsorb = vec3(0.036, 0.013, 0.017);
// Light lost per world unit along the line of sight.
const vec3 kFogExtinction = vec3(0.0195, 0.0086, 0.0060);

// Direction towards the sun or moon after refracting into water (n_air / n_water = 0.75).
vec3 refractedLightDir(vec3 lightDir)
{
    vec2 hz = lightDir.xz * 0.75;
    float vy = sqrt(max(1.0 - dot(hz, hz), 0.16));
    return vec3(hz.x, vy, hz.y);
}

float opticsHash12(vec2 p)
{
    // no sin(): see SkyHorizon.h's skyHash2 (NVIDIA works sin of a large
    // x out differently, and the sea floor's caustics reach x ~ 10^5)
    precise vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}

float opticsValueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(opticsHash12(i), opticsHash12(i + vec2(1.0, 0.0)), u.x),
               mix(opticsHash12(i + vec2(0.0, 1.0)), opticsHash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

// Caustic multiplier for a point below the surface (mean about 1): the
// island's ponds' net of light (pondCaustic(), a fine net over broad, slow
// bands, as the water shader draws on a pond's bed), laid on the sea bed
// where the sun's light that reaches the point came through the surface,
// so it slides with the sun and breaks off in the shade. The blocks of the
// sea are twice the island's, and so is the net: the same pattern a block.
// (the sea had its own net worked out from the waves overhead, 1 / |det J|
// of the refraction map, tuned many times; it still read as a net of
// lines laid on the sand, and the ponds' soft bands of light were liked
// better.) soften > 0 fades it out (its lines are finer than a pixel far
// away), the fine net first.
vec3 causticsRgb(vec3 p, vec3 lightDir, float waterLevel, float t, float soften)
{
    float down = max(waterLevel - p.y, 0.0);
    vec3 lr = refractedLightDir(lightDir);
    vec2 s = p.xz + lr.xz / lr.y * down;
    // the ponds' net (bed.xz * 0.45 and 0.17 there, at their pace), each
    // layer's mean taken off, so the bed is as light on average as without.
    // (the fine net weighs more than on a pond, 6 to 3.5: here it is lit
    // through the scene's lighting, not added over the water, and at the
    // pond's weights the sea bed showed only a faint smudge)
    float fine = (pondCaustic(s * 0.225, t * 0.45) - 0.15) * 6.0 *
                 (1.0 - smoothstep(0.15, 0.6, soften));
    float broad = (pondCaustic(s * 0.085 + vec2(3.1, -1.7), t * 0.3) - 0.16) * 3.0;
    // (patchy, as real caustics are: some stretches of the bed are bright
    // with it, others faint; with the same net everywhere the pond's
    // pattern, which repeats every few blocks, showed as tiles)
    float patchiness = opticsValueNoise(s * 0.045 + vec2(t * 0.03, -t * 0.02)) * 0.65 +
                       opticsValueNoise(s * 0.13 + vec2(-t * 0.05, t * 0.04) + 5.3) * 0.35;
    // About as bright as on a pond's bed a block or so down, and fainter
    // but still there deep down, where the light has come a long way
    // through the water; quieter farther off. (at 0.6 times the net it was
    // a faint smudge on the sand)
    float strength = 1.6 * smoothstep(0.0, 1.5, down) *
                     mix(1.0, 0.5, smoothstep(5.0, 45.0, down)) *
                     mix(0.55, 1.0, smoothstep(0.25, 0.7, patchiness)) *
                     (1.0 - smoothstep(0.6, 1.4, soften)) *
                     mix(1.0, 0.45, smoothstep(0.0, 0.45, soften));
    float net = (fine + broad) * strength;
    // (a touch of colour where it is bright: the sea's light through the
    // water is a little greener than white; never below 0.3, so the dark
    // between the bands keeps some light)
    return max(vec3(1.0) + net * vec3(0.94, 1.03, 1.0), vec3(0.3));
}

// Irregular, domain-warped multi-scale volumetric sunbeams: sparse macro
// bundles leave wide calm gaps, heavily warped medium shafts vary in width
// and spacing, and transient narrow needles shimmer unpredictably inside,
// subtly steered by the curved overhead oceanWaves slopes.
float waterShaftField(vec2 s, float depth, float t)
{
    vec2 waveGrad;
    vec3 waveHess;
    oceanWavesGradHessian(s, t, 12.0, waveGrad, waveHess);
    vec2 warp =
        vec2(opticsValueNoise(s * 0.032 + vec2(t * 0.14, -t * 0.11)),
             opticsValueNoise(s * 0.032 + vec2(-t * 0.12, t * 0.15) + vec2(17.3, 9.1))) -
        0.5;
    vec2 r = s + warp * (16.0 + min(depth, 30.0) * 0.30) - waveGrad * (min(depth, 28.0) * 0.75);

    // Sparse asymmetric bundles (~50-70 unit calm stretches vs sunlit clusters).
    float m1 = opticsValueNoise(r * 0.024 + vec2(t * 0.07, -t * 0.05) + vec2(0.0, 3.1));
    float m2 = opticsValueNoise(mat2(0.68, 0.73, -0.73, 0.68) * (r * 0.031) +
                                vec2(-t * 0.06, t * 0.08) + vec2(8.4, -5.2));
    float bundle = smoothstep(0.14, 0.56, m1 * m2);

    // Uneven medium shafts with non-linear time wobble to break steady rhythm.
    float t1 = t * 0.24 + sin(t * 0.37) * 0.35;
    float t2 = t * 0.21 + cos(t * 0.43) * 0.35;
    vec2 a1 = mat2(0.91, 0.41, -0.41, 0.91) * (r * 0.058) + vec2(t1, -t2 * 0.8);
    vec2 a2 =
        mat2(0.53, -0.85, 0.85, 0.53) * (r * 0.095) + vec2(-t2, t1 * 0.7) + vec2(7.4, -3.9);
    float med = smoothstep(0.16, 0.54, opticsValueNoise(a1) * opticsValueNoise(a2));

    // Narrow, transient flickering slivers inside the clusters.
    vec2 b1 =
        mat2(0.37, 0.93, -0.93, 0.37) * (r * 0.17) + vec2(t * 0.44, t * 0.33) + vec2(2.1, -6.3);
    vec2 b2 = mat2(-0.84, 0.54, -0.54, -0.84) * (r * 0.22) + vec2(-t * 0.40, -t * 0.35) +
              vec2(-4.8, 9.2);
    float needle = smoothstep(0.22, 0.60, opticsValueNoise(b1) * opticsValueNoise(b2));

    float nearDetail = 1.0 - smoothstep(4.0, 30.0, depth);
    float swellPulse = mix(0.84, 1.22, smoothstep(-0.042, 0.046, -(waveHess.x + waveHess.y)));
    float shaft = bundle * (0.28 + 1.15 * med + 1.65 * needle * (0.35 + 0.65 * nearDetail)) *
                  swellPulse;
    shaft += 0.38 * med * needle * nearDetail;
    float depthFade = exp(-depth * 0.017);
    return (0.02 + 1.85 * shaft) * depthFade;
}

// Fraction of sunlight that reaches a point at this depth along the refracted ray.
vec3 sunThroughWater(float depth, vec3 lightDir)
{
    vec3 lr = refractedLightDir(lightDir);
    return exp(-kWaterAbsorb * (max(depth, 0.0) / lr.y));
}

// Henyey-Greenstein phase function: how much of the light travelling along
// a direction is scattered towards a viewer mu = cos(angle) off it.
float hgPhase(float mu, float g)
{
    float g2 = g * g;
    return (1.0 - g2) / (12.566371 * pow(max(1.0 + g2 - 2.0 * g * mu, 1e-3), 1.5));
}

// Colour of the open water looking along v: a deep, dark blue below, a
// clearer turquoise up towards the surface, brighter on the side the sun
// shines from, and a soft glow round the sun's refracted direction (the
// light the water scatters forwards), as underwater photographs show.
vec3 openWater(vec3 v, vec3 lightDir, vec3 lightColor, vec3 shallow, vec3 deep)
{
    vec3 lr = refractedLightDir(lightDir);
    float up = smoothstep(-0.55, 0.85, v.y);
    vec3 c = mix(deep * 0.62, shallow, up * up * (3.0 - 2.0 * up));
    // the half of the water the sun shines from is lighter
    vec2 hv = v.xz / max(length(v.xz), 1e-3);
    vec2 hl = lr.xz / max(length(lr.xz), 1e-3);
    // (towards the even middle looking straight up or down, with the sun
    // overhead, or as the light all but goes out at sunset, where it
    // passes from the sun to the moon on the other side of the sky and
    // the bright side would jump across)
    float sunSide = 0.5 + 0.5 * dot(hv, hl) * (1.0 - abs(v.y)) *
                              smoothstep(0.02, 0.10, length(lr.xz)) *
                              smoothstep(0.04, 0.25, length(lightColor));
    c *= mix(0.86, 1.18, sunSide);
    float mu = dot(v, lr);
    vec3 glow = vec3(0.10, 0.30, 0.34) * hgPhase(mu, 0.65) * 0.4 +
                vec3(0.30, 0.42, 0.40) * pow(max(mu, 0.0), 64.0) * 0.6;
    return c + lightColor * glow;
}

// p: the point; headPos, headDir: the lamp and where it points. toLamp:
// the way from p to the lamp, unit length. 0 outside the beam.
float headlightReach(vec3 p, vec3 headPos, vec3 headDir, out vec3 toLamp)
{
    vec3 offset = headPos - p;
    float d = length(offset);
    toLamp = offset / max(d, 0.0001);
    float cone = smoothstep(0.86, 0.965, dot(-toLamp, headDir));
    float falloff = (1.0 - smoothstep(60.0, 110.0, d)) / (1.0 + d * d * 0.006);
    return cone * falloff;
}

// submerge: 0 above the water, 1 under it.
vec3 headlightTint(float submerge)
{
    return mix(vec3(1.0), vec3(0.62, 0.92, 1.05), submerge);
}

#include "materialOptics.glsl"

// Which texels of a tagged texture are the material (Materials::Mask):
// all, the colourful flecks, the bright ones or the grey ones.
float materialMask(int mode, vec3 texel)
{
    if (mode == 0)
        return 1.0;
    float hi = max(texel.r, max(texel.g, texel.b));
    float sat = (hi - min(texel.r, min(texel.g, texel.b))) / max(hi, 0.001);
    if (mode == 1)
        return smoothstep(0.16, 0.3, sat);
    if (mode == 2)
        return smoothstep(0.6, 0.78, dot(texel, vec3(0.2126, 0.7152, 0.0722)));
    return 1.0 - smoothstep(0.15, 0.3, sat);
}

// Microfacet (GGX) highlight of a light from l, as Lambert's albedo * n.l
// is the diffuse light here (so times pi).
vec3 ggxSpecular(vec3 n, vec3 l, vec3 v, float rough, vec3 F0)
{
    float ndl = max(dot(n, l), 0.0);
    float ndv = clamp(dot(n, v), 0.001, 1.0);
    // (l + v is nought looking straight into the light from behind a
    // two-sided face: normalize() would give NaN, which bloom spreads)
    vec3 lv = l + v;
    if (ndl <= 0.0 || dot(lv, lv) < 1e-8)
        return vec3(0.0);
    vec3 h = lv / sqrt(dot(lv, lv));
    float ndh = max(dot(n, h), 0.0);
    float a = max(rough * rough, 0.0025);
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159 * d * d);
    float k = a * 0.5;
    float G = ndv / (ndv * (1.0 - k) + k) * ndl / (ndl * (1.0 - k) + k);
    // (clamped: a dot of unit vectors can come out a hair over 1, and pow()
    // of a negative number is NaN)
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - clamp(dot(h, v), 0.0, 1.0), 5.0);
    // capped: a near mirror would put out thousands of times the sun
    return min(D * G * F / (4.0 * ndv) * 3.14159, vec3(40.0));
}

// A thin film's colours (iridescence): they shift with the angle.
vec3 thinFilm(float ndv)
{
    return 0.5 + 0.5 * cos(6.2832 * (vec3(0.0, 0.33, 0.67) + ndv * 1.6 + 0.2));
}

// Glints (sparkle): a few texels are tiny facets turned their own way;
// one flashes when it mirrors the light to the eye. Returns how bright,
// and in hue a colour of its own (a gem's fire).
float glint(vec3 p, vec3 n, vec3 l, vec3 v, float sparkle, out vec3 hue)
{
    // one facet a texel (32 to a 2.5 unit block), from just inside the face
    vec3 cell = floor((p - n * 0.02) * 12.8);
    // three numbers in [0, 1) for it (Hoskins' hash33, folded)
    precise vec3 p3 = fract(cell * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    vec3 r = abs(fract((p3.xxy + p3.yxx) * p3.zyx) * 2.0 - 1.0);
    hue = 0.5 + 0.5 * cos(6.2832 * (r.y + vec3(0.0, 0.33, 0.67)));
    vec3 lv = l + v;
    float ndl = max(dot(n, l), 0.0);
    if (sparkle <= 0.0 || ndl <= 0.0 || dot(lv, lv) < 1e-8 || r.z > 0.15 + 0.35 * sparkle)
        return 0.0;
    vec3 facet = normalize(n + (r - 0.5) * 0.8);
    return pow(max(dot(facet, lv / sqrt(dot(lv, lv))), 0.0), 900.0) * ndl;
}
bool inTunnel(vec3 p)
{
    vec4 bounds = sun.tunnel[0];
    if (bounds.x == 0.0)
        return false;
    vec4 first = sun.tunnel[2];
    float index = (p.x + p.z - first.x - first.z) * bounds.x;
    if (index < -1.0 || index > 64.0)
        return false;
    int i = int(clamp(index, 0.0, 62.0)) + 2;
    vec4 a = sun.tunnel[i], axis = sun.tunnel[i + 1] - a;
    float t = dot(p.xz - a.xz, axis.xz) / dot(axis.xz, axis.xz);
    vec4 rail = a + axis * t;
    if (rail.w < bounds.z || rail.w > bounds.w)
        return false;
    vec2 offset = p.xz - rail.xz;
    float side2 = dot(offset, offset);
    vec4 shape = sun.tunnel[1];
    float up = p.y - rail.y;
    if (up < -4.5)
        return false;
    float h = up - shape.x;
    if (side2 + h * h <= shape.y * shape.y)
        return true;
    // Half cylinder over the station platforms.
    h = up + 2.5;
    return abs(p.x - bounds.y) <= shape.z + 1.25 &&
           side2 + h * h <= (shape.w + 2.5) * (shape.w + 2.5);
}

// This pixel, its row counted from the bottom as in OpenGL, so the dither
// matches AdvancedLighting's pixel for pixel (the sea's pictures have
// OpenGL's rows already).
vec2 openGlPixel()
{
    float rows = sun.blockLight.w;
    return vec2(gl_FragCoord.x, rows > 0.0 ? rows - gl_FragCoord.y : gl_FragCoord.y);
}

#ifdef SUN_RAYS
// ADR 0037: how much of the sun this point sees, by asking: rays shot at
// points all over its disc, and how many get there. Near what casts it a
// shadow is sharp (all rays meet it or none do), far from it soft, as the
// real sun's are; the maps blur every shadow alike. The disc is larger than
// the real one (0.0047 radians), so the softness shows on an island of
// blocks this size. sways: a plant, whose own pixels the plants do not
// shade: where it bends a hair differently for the rays it would be in its
// own shadow.
const float kSunSpread = 0.007;
// Under water the light comes in through waves, which send it about (each
// ripple a little its own way) and scatter it: the disc is this many times as
// large, so a shadow blurs fast with its distance from what casts it, and the
// waves too large for that bend the whole of it one way here and another
// there, so its edges ripple with them (a real surface bends the light by a
// quarter of its slope; twice that shows on blocks this size).
const float kWaterSpread = 7.0;
const float kWaterBend = 0.5;
const int kSunFirstRays = 4;
const int kSunMoreRays = 4;
const float kPlainNear = 60.0;
// Whether the light from the point of the sun's disc `aside` of its middle gets
// here, `under` below the water: from the surface up it goes straight on
// (`above`), however it was bent on its way down, but to the same point of the
// disc (as large as in air there: the soft edge of a pier's shadow runs on
// across the water's edge).
bool sunReached(vec3 from, vec3 l, vec3 aside, float blur, uint mask, float under, vec3 above)
{
    vec3 dir = normalize(l + aside);
    if (under <= 0.0)
        return !rayBlocked(from, dir, mask);
    float reach = under / max(dir.y, 0.05);
    return !rayBlocked(from, dir, mask, reach) &&
           !rayBlocked(from + dir * reach, normalize(above + aside / blur), mask);
}
// 1 if a ray from here to a point of the sun's disc gets there. within: how
// much of the disc's area is nearer its middle, 0 there to 1 at the rim.
int sunSeen(vec3 from, vec3 l, vec3 a, vec3 b, float within, float angle, float blur, uint mask,
            float under, vec3 above)
{
    float r = sqrt(within) * kSunSpread * blur;
    vec3 aside = (a * cos(angle) + b * sin(angle)) * r;
    return sunReached(from, l, aside, blur, mask, under, above) ? 1 : 0;
}
// One picture of many that are averaged (Path Tracing, stage 4): four rays
// anywhere on the sun's disc, a quarter of it each, others in each picture.
float shadowSampled(vec3 from, vec3 l, vec3 a, vec3 b, float noise, float blur, uint mask,
                    float under, vec3 above)
{
    float lit = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        float number = sun.headColour.w * 4.0 + float(i);
        vec2 u = fract(vec2(noise, noise * 7.0) + fract(number * vec2(0.7548776662, 0.5698402910)));
        float angle = (float(i) + u.x) * 1.5707963;
        float r = sqrt(u.y) * kSunSpread * blur;
        vec3 aside = (a * cos(angle) + b * sin(angle)) * r;
        lit += sunReached(from, l, aside, blur, mask, under, above) ? 0.25 : 0.0;
    }
    return lit;
}
// The sum of what the four pixels of a 2 x 2 block have. (Of one triangle:
// those past its edge are worked out beside it, and count for nothing here.)
vec3 ofBlock(vec3 mine)
{
    vec2 side = 1.0 - 2.0 * vec2(ivec2(gl_FragCoord.xy) & 1);
    vec3 row = mine * 2.0 + dFdxFine(mine) * side.x;
    return row * 2.0 + dFdyFine(row) * side.y;
}
// submerge: 0 above the water to 1 well under it, `under` below its surface.
float shadowTraced(vec3 p, vec3 n, vec3 above, float submerge, float under, bool foliage, bool sways,
                   bool cut)
{
    vec3 l = above;
    float blur = 1.0;
    if (submerge > 0.0)
    {
        vec3 down = refractedLightDir(above);
        // (the waves where the light that gets here came in)
        vec2 slope = oceanDetailSlope(p.xz + down.xz / down.y * under, sun.camera.w,
                                      length(p - sun.camera.xyz), 0.9);
        down.xz -= slope * kWaterBend;
        l = normalize(mix(above, down, submerge));
        blur = mix(1.0, kWaterSpread, submerge);
    }
    // turned away from the sun: no need to ask
    bool away = dot(n, l) <= 0.0 && !foliage && !sways;
    // (nor for the pixels past a triangle's edge the card works out beside it
    // only to know how the picture's coordinates change; Mesa's software
    // Vulkan reads zeros from the table of objects there, and crashed)
    bool asks = !away && !cut && !gl_HelperInvocation;
    // (nor where something nearer will be drawn over this pixel: a tree's
    // leaves are many layers close behind each other. The two depths are of
    // the same triangles, worked out by two shaders: alike to a rounding.)
    if (sun.groundAmbient.w > 0.5 && !sways &&
        1.0 - gl_FragCoord.z < (1.0 - texelFetch(rayDepth, ivec2(gl_FragCoord.xy), 0).r) * 0.999 - 2e-7)
        asks = false;
    // Started a little off the surface, or it would meet the surface itself;
    // further off, where numbers this large are coarser, a little more.
    float far = length(p - sun.camera.xyz);
    // (A leaf the sun shines on from behind: off its other side. A plant's
    // normal points up, along its upright face: there, off the face itself.)
    vec3 face = cross(dFdx(p), dFdy(p));
    float area = dot(face, face); // (about 1e-12 close by; 0 seen edge on: n then)
    face = area > 1e-30 ? face * inversesqrt(area) : n;
    vec3 off = abs(dot(face, n)) < 0.7 ? face : n;
    off = dot(off, l) < 0.0 ? -off : off;
    // Plant rays already exclude plants. Bias toward the sun instead of
    // flipping across a thin blade when the wind turns it past grazing.
    if (sways && submerge == 0.0)
        off = l;
    vec3 from = p + off * (0.01 + far * 0.0002);
    // Flowers and grass are not drawn far away (their holes fill the picture's
    // small levels), so there they cast no shadow either, or it would be
    // black dots from nowhere. (All four pixels of a block alike, or they
    // would seem to disagree below.)
    float fades = fract(skyIgn(floor(gl_FragCoord.xy * 0.5)) + sun.headColour.w * 0.6180339887);
    // (one of two levels changing places meets its own, and the ride)
    bool changing = abs(material) >= 16.0;
    uint land = !changing ? kRaySolid : kRayRide | (material > 0.0 ? kRayKept : kRayRest);
    uint mask = land | kRayMovers | kRaySeaLife;
    if (!sways && fades >= smoothstep(90.0, 160.0, far))
        mask |= kRayPlants;
    vec3 a, b;
    rayAcross(l, a, b);
    if (sun.headColour.w > 0.5)
        return asks ? shadowSampled(from, l, a, b, skyIgn(openGlPixel()), blur, mask, under, above)
                    : (away ? 0.0 : 1.0);
    // Most of the picture is far from any shadow's edge, and there the maps
    // know the answer (docs/adr/0041). Where they say nothing is in the way the
    // rays still look for what they do not hold (the flowers, what moves), or
    // hold too coarsely (the ride's thin posts), which is quickly done: not
    // for the island, most of the cost. (Under water the light is bent, and
    // comes another way than the maps were drawn; and of two levels changing
    // places they hold one.)
    int says = asks && under <= 0.0 && !changing ? rayMapsSay(from, off, kSunSpread) : kMapsAsk;
    if (says == kMapsClear)
        mask = (mask & ~kRaySolid) | kRayRide;
    bool dark = says == kMapsDark || (says == kMapsShaded && rayBlocked(from, l, mask));
    // The four pixels of a block share the work: each asks towards points of
    // the disc between the others', and the whole pattern is turned by a noise
    // from block to block, as shadowIn() turns its taps.
    ivec2 place = ivec2(gl_FragCoord.xy) & 1;
    float turn = skyIgn(floor(gl_FragCoord.xy * 0.5)) * 6.2831853;
    float number = float(place.x + place.y * 2);
    int lit = 0;
    // First a few rays, all round the disc's rim.
    if (asks && !dark)
        for (int i = 0; i < kSunFirstRays; ++i)
            lit += sunSeen(from, l, a, b, 1.0 - (float(i) + 0.5) / 16.0,
                           turn + (float(i) + number * 0.25) * 1.5707963, blur, mask, under, above);
    // When they agree the rest would too, most of the time (and it is most of
    // the picture); but all of them can pass a thin post by. The pixels beside
    // this one asked in other directions: they must agree as well.
    vec3 agree = ofBlock(asks ? vec3(float(lit), float(kSunFirstRays), 0.0) : vec3(0.0));
    bool edge = agree.x > 0.5 && agree.x < agree.y - 0.5;
    float seen = float(lit) / float(kSunFirstRays);
    // At an edge a few more, inside the disc. (Under water the disc is large,
    // and the first may well meet four leaves with light between them, which
    // left black dots: a few more there too.)
    if (asks && !dark && (edge || (under > 0.0 && agree.x < 0.5)))
    {
        // (farther out from ray to ray and round by the golden angle, so that
        // each pixel's own already ask all over the disc; the other pixels'
        // are a quarter turn on and a little farther out)
        // Twice as many under water, on the plain surfaces near the camera: the
        // soft edges are so wide there that blocks which found a little more
        // or less show as grains.
        bool plain = !foliage && !sways && far < kPlainNear;
        int rays = edge && under > 0.0 && plain ? kSunMoreRays * 2 : kSunMoreRays;
        float points = float(rays * 4);
        int inside = 0;
        for (int i = 0; i < rays; ++i)
            inside += sunSeen(from, l, a, b, 0.75 * (float(i * 4) + number + 0.5) / points,
                              turn + float(i) * 2.39996 + number * 1.5707963, blur, mask, under,
                              above);
        // (each stands for its part of the disc: the first four for the rim,
        // a quarter of it)
        seen = mix(float(inside) / float(rays), seen, 0.25);
    }
    // In a soft edge the block's pixels share what they found, 32 rays in all.
    // A sharp one stays as sharp as it is: there all of a pixel's own agree.
    bool soft = seen > 0.0 && seen < 1.0;
    vec3 block = ofBlock(asks ? vec3(seen, 1.0, soft ? 1.0 : 0.0) : vec3(0.0));
    if (!asks)
        return away ? 0.0 : 1.0;
    return mix(seen, block.x / block.y, soft ? 1.0 : block.z / block.y);
}
#endif

// How much of the guessed light from all round the traced one leaves at least.
const float kLeastLight = 0.5;
const float kGuessedShare = 0.25; // (Path Tracing's)
// ... and how much of what it is brighter by counts.
const float kBrighterLight = 0.35;

// ADR 0037, stage 3: the light from all round (ambient, guessed) as rays
// found it, the sky as far as it is seen and the light the things round it
// send back, where this is the surface they started from. A plant that sways
// is not (it is not in that picture): it takes the light of the ground close
// behind it, or it would stand out bright in the dark. (Under the water it is
// not traced: the light beside it is the shore's.)
// shadeCool: how much of the shadows' cool tint (main()) is on it.
vec3 tracedAmbient(vec3 ambient, float shadeCool)
{
    if (!kSeeThrough && sun.skyAmbient.w > 0.5 && worldPosition.y >= sun.lightDirection.w)
    {
        ivec2 pixel = ivec2(gl_FragCoord.xy);
        vec4 traced = texelFetch(rayLight, pixel, 0);
        float depth = 1.0 - texelFetch(rayDepth, pixel, 0).r;
        float apart = abs(depth - (1.0 - gl_FragCoord.z)) / max(depth, 1e-9);
        float same = traced.a > 0.5 ? 1.0 : 0.0;
        same *= plantWind.y > 0.0 ? 1.0 - smoothstep(0.03, 0.15, apart) : step(apart, 0.005);
        vec3 found = traced.rgb * mix(vec3(1.0), vec3(0.88, 0.98, 1.20), shadeCool * 0.72);
        // Neither of the next two for Path Tracing, where the light is followed
        // on, and what each grainy picture is bent by would stay in the average:
        // a fixed share of the guessed light instead, as an eye used to the
        // dark still makes out a tunnel's walls.
        bool live = sun.headColour.w < 0.5;
        // (where snow lights snow, or a canyon its walls, it is brighter than
        // the picture has room for, and the seams between the blocks drown:
        // of what is brighter than guessed only a part, of the same colour.)
        const vec3 seen = vec3(0.2126, 0.7152, 0.0722);
        float guess = dot(ambient, seen), bright = dot(found, seen);
        if (live && bright > guess)
            found *= mix(guess, bright, kBrighterLight) / bright;
        // (light that came round more than one corner is not followed: a
        // tunnel or the inside of a tree would be black. Part of the light
        // guessed above stays, so that the blocks there can be made out.)
        ambient = mix(ambient, live ? max(found, ambient * kLeastLight) : mix(found, ambient, kGuessedShare), same);
    }
    return ambient;
}

// Percentage closer filtering over a per-pixel rotated 12-tap Vogel spiral.
// Each tap is a hardware 2x2 comparison, and IGN rotation removes stepped PCF
// bands while slope-scaled normal offset reduces both acne and peter-panning.
// kSpiral: the taps' directions, cos and sin of i x 2.39996 (the golden
// angle), turned by the pixel's rotation with one cos and sin a pixel
// rather than one a tap: the same offsets. (Vulkan turns each tap itself:
// the offsets differ in their last bits, and its pictures with them.)
#ifndef VULKAN
const vec2 kSpiral[12] = vec2[12](
    vec2(1.00000000, 0.00000000), vec2(-0.73736670, 0.67549268), vec2(0.08741929, -0.99617161),
    vec2(0.60844655, 0.79359486), vec2(-0.98471574, -0.17416923), vec2(0.84374663, -0.53674168),
    vec2(-0.25958559, 0.96572010), vec2(-0.46092709, -0.88743801), vec2(0.93933016, 0.34301436),
    vec2(-0.92433446, 0.38158328), vec2(0.42381674, -0.90574796), vec2(0.29931776, 0.95415349));
#endif
float shadowIn(sampler2DShadow map, mat4 m, vec3 p, vec3 n, vec3 l, float offset, float bias,
               float texel, int taps, out float edge)
{
    float slopeOffset = offset * mix(0.65, 1.40, 1.0 - max(dot(n, l), 0.0));
    vec4 sc = m * vec4(p + n * slopeOffset, 1.0);
    vec3 c = sc.xyz / sc.w;
    edge = max(abs(c.x - 0.5), abs(c.y - 0.5));
    if (c.z >= 1.0) {
        edge = 1.0;
        return 1.0;
    }
    c.z -= bias;
    float rot = skyIgn(openGlPixel()) * 6.2831853;
#ifndef VULKAN
    vec2 turn = vec2(cos(rot), sin(rot));
#endif
    float lit = 0.0;
    for (int i = 0; i < 12; ++i) {
        if (i >= taps)
            break;
#ifdef VULKAN
        float a = float(i) * 2.39996 + rot;
        vec2 d = vec2(cos(a), sin(a));
#else
        vec2 d = vec2(kSpiral[i].x * turn.x - kSpiral[i].y * turn.y,
                      kSpiral[i].x * turn.y + kSpiral[i].y * turn.x);
#endif
        float r = sqrt((float(i) + 0.5) / float(taps)) * 1.85;
        vec2 o = d * (r * texel);
        lit += texture(map, vec3(c.xy + o, c.z)).r;
    }
    return lit / float(taps);
}

// The cloud shadows from their map (AdvancedLighting::setBakeCloudShadows)
// where it reaches and holds this frame's: sun.cloudArea's x and z its corner,
// z 1 / how far it reaches, w 1 while it is on. Elsewhere worked out; w
// below 0: no cloud shadows (Clouds Off).
float cloudShadowAt(vec3 p)
{
    if (sun.cloudArea.w < 0.0)
        return 1.0;
    vec2 at = (p.xz - sun.cloudArea.xy) * sun.cloudArea.z;
    if (sun.cloudArea.w > 0.0 && all(greaterThan(at, vec2(0.001))) && all(lessThan(at, vec2(0.999))))
        return texture(cloudMap, at).r;
    return skyCloudShadow(p, sun.sunDirection.xyz, sun.camera.w, sun.lightColour.w);
}

// The fine map round the camera, and past its edge the coarse one, which
// fades out at its own edge; between them they blend, so no line shows
// where one hands over to the other. blur widens the filter (under water,
// where the water scatters light round the edges of shadows).
float shadowAt(vec3 p, vec3 n, vec3 l, float blur)
{
    float edge;
    float fine = shadowIn(fineMap, sun.fineMatrix, p, n, l, sun.fine.x, sun.fine.y,
                          sun.fine.z * blur, 12, edge);
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (sun.coarse.w > 0.5) {
        float farEdge;
        coarse = shadowIn(farMap, sun.farMatrix, p, n, l, sun.coarse.x, sun.coarse.y,
                          sun.coarse.z * blur, 5, farEdge);
        coarse = mix(coarse, 1.0, smoothstep(0.44, 0.5, farEdge));
    }
    return mix(fine, coarse, toCoarse);
}

// A smooth value noise in 0..1, for the water running down wet walls.
float hash12(vec2 p)
{
    // no sin(): see SkyHorizon.h's skyHash2 (NVIDIA works sin of a large
    // x out differently, and the sea floor's caustics reach x ~ 10^5)
    precise vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}
float valueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), f.x),
               mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), f.x), f.y);
}

// Fresnel-weighted Blinn-Phong: dry matte blocks keep a calm dielectric sheen
// instead of uniform plastic highlights; a film of water makes the surface
// smoother, tighter and brighter.
vec3 blinnPhong(vec3 albedo, vec3 n, vec3 l, vec3 v, float wet, float specScale)
{
    float ndl = max(dot(n, l), 0.0);
    vec3 h = normalize(l + v);
    // (clamped: v.h can round a hair above 1, and pow() of the negative
    // 1 - vdh is NaN, which the bloom spread into a black band along the
    // horizon)
    float vdh = clamp(dot(v, h), 0.0, 1.0);
    float f0 = mix(0.03, 0.07, wet);
    float fresnel = f0 + (1.0 - f0) * pow(1.0 - vdh, 5.0);
    float spec = ndl > 0.0
                     ? pow(max(dot(n, h), 0.0), mix(36.0, 280.0, wet)) * fresnel *
                           mix(0.42, 3.2, wet) * specScale
                     : 0.0;
    return albedo * ndl + vec3(spec);
}

void main()
{
    float matValue = material;
    // (OpenGL's mirrored picture is clipped at the water by gl_ClipVertex: a
    // discard here would keep the card from testing the depth before the
    // shader. Vulkan's builds with no cut-out, SUN_OPAQUE, are clipped by the
    // vertex shader too; the others here.)
#ifdef VULKAN
#ifdef SUN_OPAQUE
    const bool cut = false;
#else
    bool cut = worldPosition.y < sun.scene.x; // the mirrored picture: nothing below the water
#ifndef SUN_RAYS
    if (cut)
        discard;
#endif
    if (abs(material) >= 16.0) {
        // One of two levels changing places (blocksSun.vert put both in here).
        // Thrown away only after its texel is read, below: the pixels beside
        // it need this one's place in the picture for the size of theirs.
        matValue = (floor(abs(material)) - 16.0) * 0.25;
        cut = cut || leftOut(sign(material) * (1.0 + fract(abs(material))), openGlPixel());
    }
#endif
#endif
    vec3 n = normalize(worldNormal);
    if (extra.x < -0.25 && n.y > 0.5) {
        // the island's water: small ripples running over it catch the sun
        vec2 p = worldPosition.xz;
        float a = cos((p.x + p.y) * 0.6 - sun.camera.w * 1.2) * 0.35;
        vec2 slope = vec2(cos(p.x * 0.9 + sun.camera.w * 1.6) * 0.5 + a, cos(p.y * 0.8 - sun.camera.w * 1.4) * 0.5 + a);
        n = normalize(vec3(-slope.x * 0.12, 1.0, -slope.y * 0.12));
    }
    vec3 cameraPos = sun.camera.xyz;
    vec4 texel = texture(picture, uv);
#ifdef CUTOUT
    if (texel.a < 0.5)
        discard; // cut-out plants
#endif
#if defined(VULKAN) && !defined(SUN_OPAQUE)
    cut = cut || texel.a < 0.5; // cut-out plants, the skins' see-through layer
#ifndef SUN_RAYS
    if (cut)
        discard;
#endif
#endif
    // leaves and plants: their colour's alpha is one step under full
    bool foliage = colour.a > 0.99 && colour.a < 0.999;
    vec4 base = vec4(colour.rgb, foliage ? 1.0 : colour.a) * texel;
    vec3 albedo = pow(base.rgb, vec3(2.2));

    // What it is made of (Materials.h), and how much of this texel is: an
    // ore's flecks, not the stone round them.
    float matTag = sun.zenith.w > 0.5 ? matValue : 0.0;
    int mat = int(floor(matTag + 0.05));
    float matMask = 0.0;
    vec4 mA = vec4(0.5, 0.0, 0.04, 0.0); // roughness, metallic, F0, clear coat
    vec4 mB = vec4(0.0, 0.0, 1.0, 0.0);  // sparkle, iridescence, emissive
    if (mat > 0 && mat < MATERIAL_COUNT) {
        mA = sun.materialA[mat];
        mB = sun.materialB[mat];
        matMask = materialMask(int(floor((matTag - float(mat)) * 4.0 + 0.5)), base.rgb);
        // Materials::Steel: worn rails show their painted grey through a soft reflection.
        if (mat == 1)
            matMask *= 0.18;
    }

    // Wet surfaces are darker and glossy: whatever the rain reaches, and
    // always the band just above the water line. How open a surface is to
    // the sky (its sky light, 1 out in the open) says how much rain reaches
    // it: under eaves and trees less, in tunnels and indoors none. Walls are
    // wet in streaks where the water runs down them.
    float exposure = smoothstep(0.5, 0.95, extra.w);
    float wet = 0.0;
    bool dry = false;
#ifdef VULKAN
    dry = inTunnel(worldPosition);
#endif
    if (!dry && worldPosition.y > sun.lightDirection.w) {
        float shore = 1.0 - smoothstep(0.2, 1.8, worldPosition.y - sun.lightDirection.w);
        float rain = sun.scene.w * exposure * (0.6 + 0.4 * max(n.y, 0.0));
        if (abs(n.y) < 0.5) {
            float along = dot(worldPosition.xz, vec2(-n.z, n.x));
            float run = valueNoise(vec2(along * 1.3, worldPosition.y * 0.12 + sun.camera.w * 0.5));
            rain *= mix(0.7, 1.15, smoothstep(0.3, 0.75, run));
        }
        wet = max(rain, shore * 0.8);
        albedo *= mix(1.0, 0.6, wet);
    }

    vec3 l = normalize(sun.lightDirection.xyz);
    float submerge = 0.0;
    if (!dry && worldPosition.y < sun.lightDirection.w)
        submerge = smoothstep(0.0, 0.9, sun.lightDirection.w - worldPosition.y);
    // A narrow shadow edge can sweep a whole flower as the crossed quads
    // bend. Keep most of the direct-light lookup in the plant's rest pose.
    // Geometry, its cast shadow and underwater plants still move fully.
    vec3 receiver = worldPosition;
    receiver.xz -= plantWind.xz * (0.80 * (1.0 - submerge));
    float shadow = 1.0;
    // (under water the edge only a little softer, for the light the water
    // scatters round it: the caustics are the sun's direct light, focused by
    // the waves, so whatever blocks the sun cuts a gap in them; they do not
    // wrap round into the shadow)
    if (sun.fine.w > 0.5)
#ifdef SUN_RAYS
        // (the maps' shadows in the sea's mirrored picture: a small picture that
        // the waves break up, and as many rays as a quarter of the screen)
        shadow = sun.fine.w > 1.5
                     ? shadowTraced(receiver, normalize(worldNormal), l, submerge,
                                    sun.lightDirection.w - worldPosition.y, foliage, plantWind.y > 0.0, cut)
                     : shadowAt(receiver, n, l, 1.0 + 0.3 * submerge);
#else
        shadow = shadowAt(receiver, n, l, 1.0 + 0.3 * submerge);
#endif
#if defined(SUN_RAYS) && !defined(SUN_OPAQUE)
    // (only here: shadowTraced() compares the pixels of a 2 x 2 block, and one
    // discarded before it would leave the others nothing to compare with)
    if (cut)
        discard;
#endif
    // (not worked out where the sun does not reach anyway: it costs five
    // noise lookups a pixel)
    float cloudSh = shadow > 0.001 ? cloudShadowAt(worldPosition) : 1.0;

    vec3 lightVec = l;
    shadow *= mix(cloudSh, 1.0, submerge * 0.5);

    vec3 light = sun.lightColour.rgb * shadow;
    // Lava (and a crystal, which shines as brightly by itself) is lit from
    // within: the sun adds little to it, so a side turned from the sun is
    // as bright as one facing it (at dusk the sides of the lava's steps
    // stood out as dark bands).
    float selfLit = smoothstep(0.9, 1.0, extra.x);
    light *= 1.0 - 0.75 * selfLit;
    vec3 skyAmbient = sun.skyAmbient.rgb * extra.w;
    vec3 groundAmbient = sun.groundAmbient.rgb * extra.w;
    vec3 waterFill = vec3(0.0);
    if (!dry && worldPosition.y < sun.lightDirection.w) {
        // Under water sunlight bends steeper (Snell), loses red first and
        // focuses into moving coloured caustics. Transition softly near the
        // surface, tone caustics down on vertical walls so they do not stretch
        // like a planar texture, and gate by sky light so caves stay dim (a
        // faint blue glow only, below).
        float depth = sun.lightDirection.w - worldPosition.y;
        lightVec = normalize(mix(l, refractedLightDir(l), submerge));
        float skyOpen = smoothstep(0.05, 0.35, extra.w);
        float upWeight = mix(0.32, 1.0, smoothstep(0.0, 0.7, n.y));
        // (by day only: the moon is too faint to draw bright caustics, and
        // with them the shallows at night glowed turquoise as if lit)
        // Far off a pixel covers several of the thin lines: blur them (and
        // at last let them go) instead of letting them flicker.
        // (from the distance, which runs on smoothly from one block's face to
        // the next: fwidth() differs from face to face, and far off the
        // shallows turned into a patchwork of flat tiles, each blurred its
        // own amount)
        float footprint = length(cameraPos - worldPosition) * 0.0018 / (1.0 + depth * 0.035);
        float soften = max(footprint - 0.04, 0.0) * 2.2;
        // (worked out only where it shows: it sums many waves several times,
        // and is 1 anyway far off, soften past 1.4, or on a face turned away
        // from the sun, which the sun does not light, or in full shadow: the
        // shadow blocks the light the waves would focus.)
        float causticWeight = upWeight * skyOpen * submerge * sun.sunColour.w;
        vec3 caustic = vec3(1.0);
        if (causticWeight > 0.001 && soften < 1.4 && shadow > 0.001 && dot(n, lightVec) > 0.0) {
            caustic = mix(caustic, causticsRgb(worldPosition, l, sun.lightDirection.w, sun.camera.w, soften),
                          causticWeight);
        }
        // By day more of the sea bed's light comes straight from the sun
        // and less from the sky's scattered blue (below), and the caustics'
        // cells are darker and their bands brighter: the sun's light really
        // gathers on the lines. (with the sky's light most of the sand's
        // brightness, twice the sun lit it only a tenth more, and however
        // sharp the net it was pressed flat: faint white cracks on the sand.
        // The sky's light at 0.6, the sun's at 1.35 keep the sea bed as
        // bright as before, within 1%; at 0.45 and 1.5 the shadows on the
        // sea bed were noticeably deeper.)
        float sunShare = submerge * sun.sunColour.w;
        light *= mix(vec3(1.0), sunThroughWater(depth, l), submerge) *
               pow(caustic, vec3(mix(1.0, 1.3, sunShare))) * mix(1.0, 1.35, sunShare);
        // the moon's light hardly reaches the sea bed: dark at night
        // (at night the shallows lit by the moon showed as one pale sheet
        // through the water: the moon reaches a sea bed faintly)
        light *= mix(1.0, mix(0.22, 1.0, sun.sunColour.w), submerge);
        // (at 1.25 and 1.55 the sky's light under water was stronger than
        // above it, and the sand glowed a pale pool blue; at 1.05 and 1.3
        // the water was a quarter darker than on the main branch; a sea's
        // light is a greener blue than a pool's: 1.12 and 1.18)
        vec3 tint = exp(-kWaterAbsorb * depth * 0.75) * vec3(0.80, 1.12, 1.18);
        // (at night the sky's faint light fades fast with depth: the sea bed
        // in the shallows was as light as the lit sand on the shore)
        tint *= mix(1.0, exp(-depth * 0.12) * 0.45, sun.scene.z);
        // With the sun low (all of it at 8 and 16, a tenth at 10, none at
        // noon) the light under water is warmer and fuller than the angle
        // alone gives: the long way down through the water scatters more of
        // the sun's light round it. (without it the sea bed at 8 was a dull
        // grey cyan, a cloudy evening under a bright morning.) And by day
        // 8% more of the sun's own light reaches the bed, which was a
        // quarter darker than on the main branch.
        float lowSun = (1.0 - smoothstep(0.45, 0.85, sun.sunDirection.y)) * sun.sunColour.w;
        tint *= mix(vec3(1.0), vec3(1.45, 1.3, 1.2), lowSun);
        // (the 8% by day only: at night it lifted the moon's light too)
        light *= mix(vec3(1.0), mix(mix(vec3(1.0), vec3(1.08), sun.sunColour.w), vec3(1.32, 1.18, 1.12), lowSun),
                   submerge);
        skyAmbient *= mix(vec3(1.0), tint, submerge) * mix(1.0, 0.6, sunShare);
        // the water scatters some sunlight into the shadows: under water a
        // shadow is soft and blue, not black. A bluer share of the sun's
        // light, on the faces turned to it, as much as the sky above reaches
        // (as ambient light it lit faces turned away from the sun, and the
        // undersides of arches, more in shadow than out of it). Scattered
        // light, so no caustics in it: they are the sun's direct light, and
        // the shadow has a gap in them. It is there between their bands as
        // well: those were darker than the shadows beside them, which shone
        // out as pale shapes whenever a dark patch drifted by. What casts a
        // shadow keeps some of it off too, or the shadow would be lost there.
        vec3 scattered = sun.lightColour.rgb * sunThroughWater(depth, l) *
                         vec3(0.66, 0.96, 1.08) * submerge * sun.sunColour.w * extra.w * 0.45;
        light = max(light, scattered * shadow);
        waterFill = scattered * 0.7 * (1.0 - shadow);
        // and a faint blue glow reaches into the tunnels under the sea bed,
        // so their walls can still be made out (with only the crystals and
        // the headlight they were black; at a third of this the grade's deep
        // blue shadows covered them, and the tunnel was one flat blue)
        skyAmbient += vec3(0.33, 0.57, 0.69) * submerge * (1.0 - skyOpen) *
                      mix(0.35, 1.0, sun.sunColour.w);
        // (all of the light under water comes from above: what faces down
        // or sideways gets much less of it, which gives the rocks and the
        // coral their shape)
        groundAmbient = mix(groundAmbient, skyAmbient * vec3(0.2, 0.3, 0.38), submerge);
    }

    vec3 v = normalize(cameraPos - worldPosition);
    vec3 ambient = mix(groundAmbient, skyAmbient, n.y * 0.5 + 0.5);
    // Warm sunlight vs cool luminous sky-blue shadows, plus a gentle warm
    // bounce from sunlit ground onto surrounding vertical surfaces.
    float shadeCool = (1.0 - shadow) * sun.sunColour.w * (1.0 - submerge) * (1.0 - 0.65 * sun.lightColour.w);
    ambient *= mix(vec3(1.0), vec3(0.88, 0.98, 1.20), shadeCool * 0.72);
    float bounce = (0.35 + 0.65 * (1.0 - abs(n.y))) * smoothstep(0.25, 0.95, extra.w) *
                   sun.sunColour.w * (1.0 - submerge) * (1.0 - 0.7 * sun.lightColour.w);
    float oppSun = 0.5 + 0.5 * dot(n, -lightVec);
    ambient += sun.lightColour.rgb * vec3(0.042, 0.038, 0.026) * bounce * (0.4 + 0.6 * oppSun);
#ifdef VULKAN
    ambient = tracedAmbient(ambient, shadeCool); // (or as rays found it, ADR 0037)
#endif

    // Warm bounce from the lamps along the covered line.
    if (dry)
        ambient += vec3(0.16, 0.095, 0.045);
    vec3 color = albedo * (ambient + waterFill * max(dot(n, lightVec), 0.0));
    float specScale = mix(foliage ? 0.15 : 1.0, 0.25, submerge);
    color += blinnPhong(albedo, n, lightVec, v, wet, specScale) * light;
    if (foliage) {
        // Leaves and blades let the light through: against the sun a
        // crown's edge and the grass glow a warm yellow-green, and they
        // are lit softly all round (a crown is no smooth wall). Deep in
        // a crown, where little sky reaches, none comes through.
        // Only where the sun itself reaches the leaf (a leaf in the shade
        // of another crown glowed as if lit from inside), and mostly on
        // the side away from the sun, where the light comes out through it
        // (a face turned to the sun is lit, not shone through). A plant's
        // blades face every way, so they count as half turned away.
        float wrap = clamp((dot(n, lightVec) + 0.5) / 1.5, 0.0, 1.0) - max(dot(n, lightVec), 0.0);
        float away = n.y > 0.99 ? 0.5 : smoothstep(-0.2, 0.6, -dot(n, lightVec));
        float through = pow(max(dot(-v, lightVec), 0.0), 3.0) * smoothstep(0.3, 0.9, extra.w) *
                        mix(0.25, 1.0, away);
        vec3 sunThrough = sun.lightColour.rgb * mix(shadow, 1.0, 0.08) * (1.0 - submerge);
        color += albedo * sunThrough * (wrap * 0.28 + through * 0.95) * vec3(0.98, 1.08, 0.60);
    }
    // A wet surface mirrors a little of the sky, most seen at a glance:
    // the sheen of a post or a rock the waves have just washed, or a
    // wall in the rain, even with the sun behind it; dry solid surfaces catch
    // a whisper of grazing sky light as real rough dielectrics do.
    // (not on plants that sway, which have no film of water on them)
    float ndv = clamp(dot(n, v), 0.0, 1.0);
    float glance = pow(1.0 - ndv, 3.0);
    // At night the edges of what faces away catch a little of the sky's
    // light, so the hills and the woods stand out from the night sky as
    // dim outlines instead of melting into it. (Only once the dusk has
    // faded: at sunset and in a rainy day the sky's light is many times the
    // night's, and drew bright rims.) In the surface's own colour, as light
    // it gives back: plain sky light frosted vines, bamboo and cane a pale
    // grey-blue, as their quads, which face up, are seen edge on from the
    // side. Not on leaves and plants that sway, thin and mostly seen at a
    // slant.
    if (!foliage && extra.y <= 0.0)
        color += albedo * sun.skyAmbient.rgb * extra.w * sun.scene.z * (1.0 - submerge) *
                 pow(1.0 - ndv, 4.0) * 2.0;
    float film = extra.y > 0.0 ? 0.0 : 1.0;
    color += skyAmbient * wet * film * (0.06 + 0.5 * glance);
    if (!foliage && film > 0.5)
        color += skyAmbient * (1.0 - wet) * (1.0 - submerge) * pow(1.0 - ndv, 4.0) * 0.055;

    // Special materials: a microfacet highlight as sharp as the surface is
    // smooth, metals without diffuse colour mirroring in their own colour,
    // a clear coat over it, glints, a thin film's colours, and the sky
    // mirrored with Fresnel (or, with Reflections Screen, traced in the post pass:
    // what it needs goes into the second target).
    float rough = mix(mA.x, mA.x * 0.35, wet); // water on it makes it smoother
    float metal = mA.y;
    float mdv = max(ndv, 0.001); // (never 0: Fresnel and GGX divide by it)
    // A metal mirrors in its own colour. The textures are painted as the
    // colour one sees: the linear albedo has its hue (the painted colour
    // as reflectance was too pale: gold mirroring a blue sky read olive),
    // but is far darker, so it is brought up to the painted colour's
    // brightness: gold's yellow is then about real gold's (1, 0.78, 0.34).
    vec3 metalF0 = albedo * (max(base.r, max(base.g, base.b)) /
                             max(max(albedo.r, max(albedo.g, albedo.b)), 0.0001));
    vec3 F0 = mix(vec3(mA.z), metalF0, metal);
    vec3 filmTint = mix(vec3(1.0), thinFilm(mdv) * 1.8, mB.y);
    vec3 matTint = vec3(0.0);
    float matRough = 0.0;
    float matColoured = 0.0;
    float skyOcc = smoothstep(0.05, 0.6, extra.w);
    if (matMask > 0.0) {
        float ndl = max(dot(n, lightVec), 0.0);
        // (a metal keeps a fifth of its painted colour as diffuse light: the
        // block textures paint its look under the sun, and gold that only
        // mirrored the blue sky read as green)
        vec3 diffuse = albedo * (1.0 - 0.8 * metal) * (ambient + ndl * light);
        vec3 spec = ggxSpecular(n, lightVec, v, rough, F0) * filmTint * light;
        float coat = mA.w;
        spec += coat * ggxSpecular(n, lightVec, v, 0.05, vec3(0.04)) * light;
        if (mB.x > 0.0 && ndl > 0.0) {
            vec3 hue;
            float g = glint(worldPosition, n, lightVec, v, mB.x, hue);
            spec += g * mB.x * 30.0 * mix(vec3(1.0), hue * 1.6, mB.y) * light;
        }

        vec3 R = reflect(-v, n);
        vec3 Fenv = (F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - mdv, 5.0)) * filmTint;
        float Fcoat = coat * (0.04 + 0.96 * pow(1.0 - mdv, 5.0));
        vec3 env = vec3(0.0);
        if (sun.horizon.w > 0.5) {
            vec3 allRound = mix(sun.groundAmbient.rgb, sun.skyAmbient.rgb, R.y * 0.5 + 0.5);
            vec3 ground = materialGround(sun.horizon.rgb, sun.groundAmbient.rgb, sun.sunColour.rgb);
            // (under a partial roof the low sky is the first hidden: a cart
            // under an overhang mirrored the bright horizon behind it)
            float skySeen = skyOcc * mix(skyOcc, 1.0, max(R.y, 0.0));
            vec3 skyBase = materialSky(R, rough, sun.zenith.rgb, sun.horizon.rgb, sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w,
                                       allRound, ground) * skySeen;
            vec3 skyCoat = materialSky(R, 0.05, sun.zenith.rgb, sun.horizon.rgb, sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w,
                                       allRound, ground) * skySeen;
            // under water it mirrors the water round it, not the sky
            skyBase = mix(skyBase, skyAmbient * 0.8, submerge);
            skyCoat = mix(skyCoat, skyAmbient * 0.8, submerge);
            // the share the post pass traces: the sharpest lobe, above water
            float traced = (sun.horizon.w > 1.5 && sun.scene.y > 0.5 && !kSeeThrough) ? 1.0 - submerge : 0.0;
            // The base and the coat over it, both traced in one ray: as rough
            // as the two are, weighted by how much each mirrors (so turning
            // the coat up blends, rather than swapping a lobe at a point).
            vec3 baseTint = Fenv * (1.0 - Fcoat);
            float coloured = materialColoured(F0);
            env = (baseTint * materialMirrored(skyBase, coloured) + Fcoat * skyCoat) * (1.0 - traced);
            matTint = (baseTint + Fcoat) * traced;
            float wBase = dot(baseTint, vec3(1.0 / 3.0));
            matRough = (wBase * rough + Fcoat * 0.05) / max(wBase + Fcoat, 0.0001);
            // the traced pass greys what it mirrors as the metal is coloured
            // (not a film's colours), the coat over it as little as it shows
            matColoured = coloured * wBase / max(wBase + Fcoat, 0.0001);
        }
        // See-through glass is blended by its alpha; what it mirrors is not
        // seen through it, so it is not to be faded with it.
        vec3 shine = (spec + env) / (kSeeThrough ? max(base.a, 0.15) : 1.0);
        color = mix(color, diffuse + shine, matMask);
        matTint *= matMask;
    }

    // Light sources look like ornaments by day and like lamps by night (and
    // in tunnels and under cover at any hour): how much the light they cast
    // shows depends on how dark it is where it falls, the sky light there
    // times the daylight; their own glow is kept stronger, as a lamp that is
    // lit still looks lit in the sun, only less so.
    float dark = 1.0 - sun.sunColour.w * extra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(mix(0.45, 1.0, dark), mix(0.75, 1.0, dark), selfLit);
    float warm = max(-extra.y, 0.0);
    float flicker = 0.96 + 0.04 * sin(sun.camera.w * 4.7 + worldPosition.x * 0.7) *
                                  cos(sun.camera.w * 3.1 + worldPosition.z * 0.9);
    vec3 warmTint = mix(vec3(1.0, 0.46, 0.16), vec3(1.0, 0.76, 0.42), clamp(warm, 0.0, 1.0));
    // (lava, lanterns, and the faint light on the train; under the sea, where
    // the water takes the warm part, it turns the sea's blue-green, a
    // little stronger, as the light the sea round it gives back)
    color += albedo * mix(warmTint, vec3(0.35, 0.75, 0.8), submerge * 0.8) * warm *
             mix(1.75, 3.2, submerge) * spill * flicker;
    // The train under the sea takes the sea's colour, as everything does
    // there: its paint a little greyer and bluer (the riders' reds and
    // yellows, as bright as above water, looked pasted on the sea bed).
    // Only at night, once the dusk has faded (by day, at sunset and in the
    // rain it looked as it does above water). Warm light under the sea is mostly the train's; the
    // shore's lanterns also reach a stone or a post just under the water,
    // which takes the sea's colour too, as everything lit there does.
    float trainUnder = submerge * smoothstep(0.02, 0.08, warm) * sun.scene.z;
    color = mix(color, vec3(dot(color, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.7, 0.98, 1.12),
                0.4 * trainUnder);
    color += albedo * sun.blockLight.rgb * max(extra.z, 0.0) * spill;     // crystals, sea lanterns
    // A sea pickle's light is brightest at its foot and gone a few blocks
    // away (a light that fell off gently lit the whole shallows alike, far
    // more than so small a light could), a cool white by it turning to the
    // sea's blue-green further out (a warm core muddied the cyan sand into
    // a dull yellow-brown); only once it is dark (at dusk pools of light
    // looked like lamps lit too early): in the open once the dusk has faded
    // (sun.scene.z, not the lamps' daylight, which falls before sunset and in the
    // rain), in caves and under cover at any hour.
    // (pickle is 0.62 to the power of how many levels under 13 the light
    // is: 1 by three or four pickles, 0.62 by one or two; skipped where
    // there is none, which is almost everywhere)
    float pickle = max(-extra.z, 0.0);
    if (pickle > 0.0) {
        // (rolled off near the pickle, so the sand by it is bright, not white)
        float pickleLight = pickle * sqrt(pickle) * 2.4;
        pickleLight /= 1.0 + 0.35 * pickleLight;
        color += albedo * mix(vec3(0.3, 0.72, 0.68), vec3(0.85, 0.95, 0.82), pickle * pickle) *
                 pickleLight * spill * smoothstep(0.65, 0.95, 1.0 - (1.0 - sun.scene.z) * extra.w);
    }
    // a material's own glow, stronger or weaker (only its own: the light a
    // lantern beside it casts on it is not its glow)
    float emissive = mix(1.0, mB.z, matMask);
    color += albedo * max(extra.x, 0.0) * 3.2 * own * emissive;

    // Small moving area light. Fade to zero at the edge and limit the
    // reflection on polished rails so it never washes out their texture.
    if (sun.guideColor.xyz.r > 0.0) {
        vec3 delta = sun.guidePos.xyz - worldPosition;
        float d2 = dot(delta, delta);
        if (d2 < 225.0) {
            vec3 l = delta * inversesqrt(max(d2, 0.0001));
            float edge = 1.0 - d2 / 225.0;
            float reach = edge * edge / (1.0 + 0.048 * d2);
            float facing = max(dot(n, l), 0.0);
            float shine = pow(max(dot(reflect(-v, n), l), 0.0), 24.0);
            float gloss = 0.06 + 0.48 * metal * matMask + 0.20 * wet;
            color += sun.guideColor.xyz * reach * facing * (1.55 * albedo + gloss * shine);
        }
    }

    // the train's headlight (Headlight.h)
    if (sun.headPosition.w > 0.5) {
        vec3 hl;
        float reach = headlightReach(worldPosition, sun.headPosition.xyz, sun.headDirection.xyz, hl);
        vec3 lamp = blinnPhong(albedo, n, hl, v, wet, mix(1.0, 0.35, submerge));
        if (matMask > 0.0)
            lamp = mix(lamp, albedo * (1.0 - 0.8 * metal) * max(dot(n, hl), 0.0) +
                                 ggxSpecular(n, hl, v, rough, F0) * filmTint, matMask);
        color += lamp * sun.headColour.rgb * headlightTint(submerge) * reach;
    }

    if (sun.scene.y > 0.5) {
        // Tone mapping happens in the final post pass. The alpha of solid
        // surfaces carries how open they are to the rain, for the wet ground
        // pass; see-through ones keep their own, which blends them. Plants
        // that sway (grass, flowers) get no film: their blades are no wall.
        // (aerialFog mixes towards the fog's colour: where a reflection is
        // traced, what it leaves of it is needed too, from what it makes of
        // black and of white; elsewhere one call)
        float clear = 1.0;
        bool inPost = dot(matTint, vec3(1.0)) > 0.001;
        if (inPost) {
            vec3 fogOnly = aerialFog(vec3(0.0), cameraPos, worldPosition, sun.lightDirection.w, sun.fogColour.w,
                                     sun.fogColour.rgb, sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w, sun.lightColour.w);
            clear = aerialFog(vec3(1.0), cameraPos, worldPosition, sun.lightDirection.w, sun.fogColour.w, sun.fogColour.rgb,
                              sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w, sun.lightColour.w).g - fogOnly.g;
            color = color * clear + fogOnly;
        } else {
            color = aerialFog(color, cameraPos, worldPosition, sun.lightDirection.w, sun.fogColour.w, sun.fogColour.rgb,
                              sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w, sun.lightColour.w);
        }
        float rainMask = extra.y > 0.0 ? 0.002 : max(exposure, 0.002);
        // a material traced in the post pass mirrors what is round it once,
        // there (rain already made it smoother): the wet ground pass leaves
        // it alone, or its reflection would be added twice
        if (inPost)
            rainMask = mix(rainMask, 0.002, matMask);
        outColor = vec4(color, kSeeThrough ? base.a : rainMask);
        // The second target (only bound while the post pass traces material
        // reflections): see MaterialOptics.h. Glass, blended, leaves it as
        // it was but for the colour, so nothing is traced behind it.
        if (kSeeThrough)
            outMaterial = vec4(0.0, 0.0, 0.0, 1.0);
        else if (inPost)
            outMaterial = vec4(matTint * clear, materialPack(skyOcc, matRough, matColoured));
        else
            outMaterial = vec4(0.0);
        return;
    }

    // Soft shoulder so bright highlights do not clip to flat white.
    color = color / (1.0 + color * 0.25) * 1.25;
    color = aerialFog(color, cameraPos, worldPosition, sun.lightDirection.w, sun.fogColour.w, sun.fogColour.rgb, sun.sunDirection.xyz,
                      sun.sunColour.rgb, sun.sunDirection.w, sun.lightColour.w);

    outColor = vec4(pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2)), base.a);
    outMaterial = vec4(0.0);
}
