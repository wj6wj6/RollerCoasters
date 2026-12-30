#version 460
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
#ifdef REFLECT_RAYS
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
#endif
layout(set = 0, binding = 0, std140) uniform SeaData
{
    mat4 glProjectionMatrix;
    mat4 glModelViewMatrix;
    vec4 uCoastArea;
    int uWaveModel;
    vec4 uLayerA[3];
    vec4 uLayerB[3];
    float uLayerAmp[3];
    float uHeightMean;
    float uHeightTexels;
    vec4 uWaveGrid;
    vec2 uCenter;
    float uTime;
    float uWaveReach;
    int uIsland;
    mat4 uProj;
    mat4 uInvProj;
    vec4 uTunnel[66];
    float uNight;
    vec3 uGuidePos;
    vec3 uGuideColor;
    mat4 uLightMatrix;
    mat4 uView;
    int uShadowsOn;
    float uShadowTexel;
    vec2 uScreen;
    vec3 uCamPos;
    vec3 uLightDir;
    vec3 uLightColor;
    vec3 uZenith;
    vec3 uHorizon;
    vec3 uSunDir;
    vec3 uMoonDir;
    vec3 uSunColor;
    float uDay;
    float uDusk;
    float uOvercast;
    float uWaterLevel;
    float uFogDensity;
    int uUnder;
    int uDive;
    vec3 uDeepColor;
    int uSsrOn;
    int uPlanarOn;
    float uRain;
    int uSkyOnly;
    int uCloudQuality;
};
layout(set = 0, binding = 1) uniform sampler2D uCoastSdf;
layout(set = 0, binding = 2) uniform sampler3D uHeightMaps;
layout(set = 0, binding = 3) uniform sampler2D uWaveState;
layout(set = 0, binding = 4) uniform sampler2D uRefraction;
layout(set = 0, binding = 5) uniform sampler2D uDepth;
layout(set = 0, binding = 6) uniform sampler2D uMurk;
layout(set = 0, binding = 7) uniform sampler2D uReflection;
layout(set = 0, binding = 8) uniform sampler2DShadow uShadowMap;
layout(location = 0) in vec3 vWorld;
layout(location = 1) in vec2 vBase;
layout(location = 2) in float vWave;
layout(location = 3) in vec3 vFaceNormal;
layout(location = 4) in float vStirred;
layout(location = 5) in float vSkyLight;
layout(constant_id = 0) const bool kOpenSea = false;
layout(location = 0) out vec4 glFragColor;
layout(location = 1) out vec4 glFragMaterial;

float hash2(vec2 p)
{
    precise vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}
float hash3(vec3 p)
{
    precise vec3 p3 = fract(p * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}
float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1.0, 0.0)), u.x),
               mix(hash2(i + vec2(0.0, 1.0)), hash2(i + vec2(1.0, 1.0)), u.x), u.y);
}
float fbm(vec2 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 5; ++i) {
        v += a * noise(p);
        p = p * 2.03 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}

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


vec3 viewPos(vec2 uv, float depth)
{
    vec4 p = uInvProj * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
}

// How far the point on the ray at distance t lies behind what is on screen
// there (positive: behind it). uv: where on screen; 1e9 off screen or sky.
float behindScene(vec3 P, vec3 R, float t, out vec2 uv, out vec3 scene)
{
    vec3 S = P + R * t;
    vec4 c = uProj * vec4(S, 1.0);
    uv = vec2(-1.0);
    scene = S;
    if (c.w <= 0.0)
        return 1e9;
    uv = c.xy / c.w * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
        return 1e9;
    float d = texture(uDepth, uv).r;
    if (d >= 1.0)
        return -1e9;
    scene = viewPos(uv, d);
    return scene.z - S.z;
}

// Per-pixel interleaved gradient noise for banding-free SSR ray stepping.
float ssrIgn(vec2 pos)
{
    return fract(52.9829189 * fract(dot(pos, vec2(0.06711056, 0.00583715))));
}

// rgb: the reflected colour, a: how much to trust it (0 when the ray left
// the screen or hit nothing). planeN: only things in front of this plane
// through P count, so water does not mirror the sea bed under it.
vec4 traceReflection(vec3 P, vec3 R, vec3 planeN)
{
    float jitter = ssrIgn(gl_FragCoord.xy);
    float prev = 0.15;
    float t = mix(0.45, 1.25, jitter);
    vec2 uv;
    vec3 scene;
    bool found = false;
    for (int i = 0; i < 32; ++i) {
        float behind = behindScene(P, R, t, uv, scene);
        if (behind > 1e8)
            break;
        float thick = (t - prev) * 1.45 + 0.35 + t * 0.025;
        if (behind > 0.0 && behind < thick && dot(scene - P, planeN) > 0.25) {
            found = true;
            break;
        }
        prev = t;
        t = t * 1.19 + 0.52;
    }
    if (!found)
        return vec4(0.0);

    // Refine together even when adjacent rays hit at different steps.
    // Keep the sample at hi so the last step needs no extra depth fetch.
    float lo = prev;
    float hi = t;
    for (int k = 0; k < 6; ++k) {
        float mid = 0.5 * (lo + hi);
        vec2 midUv;
        vec3 midScene;
        if (behindScene(P, R, mid, midUv, midScene) > 0.0) {
            hi = mid;
            uv = midUv;
            scene = midScene;
        } else {
            lo = mid;
        }
    }
    vec2 e = smoothstep(vec2(0.0), vec2(0.09), uv) *
             (1.0 - smoothstep(vec2(0.91), vec2(1.0), uv));
    // Slightly vertical anisotropic blur (water ripples stretch
    // reflections vertically) guarded against sky/foreground bleed.
    float baseR = min(0.0014 + 0.00024 * hi, 0.016);
    vec2 r = vec2(baseR, baseR * 1.65);
    vec3 centerCol = texture(uRefraction, uv).rgb;
    vec3 sum = centerCol * 0.40;
    float wSum = 0.40;
    float zTol = max(3.5, hi * 0.18);
    for (int j = 0; j < 4; ++j) {
        vec2 off = j == 0 ? vec2(r.x, r.y)
                          : (j == 1 ? vec2(-r.x, -r.y)
                                    : (j == 2 ? vec2(r.x, -r.y) : vec2(-r.x, r.y)));
        vec2 suvTap = clamp(uv + off, vec2(0.001), vec2(0.999));
        float td = texture(uDepth, suvTap).r;
        if (td < 0.9999) {
            vec3 tapP = viewPos(suvTap, td);
            if (abs(tapP.z - scene.z) < zTol) {
                sum += texture(uRefraction, suvTap).rgb * 0.15;
                wSum += 0.15;
            }
        }
    }
    return vec4(sum / wSum, e.x * e.y);
}


void coastWave(vec2 p, float sd, float open, float t, out float h, out float dh, out float crest,
               out float wake, out float envOut)
{
    // Stays active all the way into recessed voxel coves (sd down to -3.5) so
    // incoming rollers never fade out before hitting the rocks or sand beach;
    // only the last crest or two before the shore, so they do not lie round
    // the island in rings like contour lines; and only where the shore faces
    // open water (open, from the coast map's green): a narrow channel or a
    // closed bay is calm.
    float env = smoothstep(-9.0, -3.5, sd) * (1.0 - smoothstep(6.0, 18.0, sd)) * open;
    if (env <= 0.001) {
        h = 0.0;
        dh = 0.0;
        crest = 0.0;
        wake = 0.0;
        envOut = 0.0;
        return;
    }
    // Nonlinear shoaling: waves slow and compress gently as depth drops near shore.
    float shoal = exp(-max(sd + 5.0, 0.0) * 0.09);
    float sEff = sd - 3.2 * shoal;
    float dsEff = 1.0 + 0.288 * shoal;
    float warp = (noise(p * 0.042 + vec2(t * 0.032, -t * 0.024)) - 0.5) * 4.2 +
                 (noise(p * 0.115 + vec2(-t * 0.048, t * 0.036)) - 0.5) * 1.3;
    // Sets of bigger rollers come and go along the shore, with stretches
    // where hardly any break.
    float waveSet =
        0.12 + 0.88 * smoothstep(0.3, 0.75, noise(p * 0.022 + vec2(-t * 0.045, t * 0.035)));
    // Periodic skewed Stokes/shoaling wave rolling shoreward (sd decreasing):
    // steep front face facing shore (dh > 0), sharp crest, gentle seaward back.
    float theta = (sEff + warp) * 0.40 + t * 1.18;
    float rawH = 0.62 * sin(theta) + 0.28 * sin(2.0 * theta - 0.65) +
                 0.12 * sin(3.0 * theta - 1.30);
    float rawDh = (0.62 * cos(theta) + 0.56 * cos(2.0 * theta - 0.65) +
                   0.36 * cos(3.0 * theta - 1.30)) *
                  0.40 * dsEff;
    float amp = env * waveSet;
    h = rawH * amp;
    dh = rawDh * amp;
    float wPh = fract((theta - 1.05) / 6.2831853);
    crest = smoothstep(0.32, 0.92, rawH) * amp;
    wake = smoothstep(0.0, 0.09, wPh) * pow(1.0 - smoothstep(0.09, 0.74, wPh), 1.65) * amp;
    envOut = amp;
}

// Interleaved gradient noise in [0, 1): low-discrepancy screen-space dither
// for shadow rotation, SSR jitter, SSAO rotation and 8-bit output dithering.
float skyIgn(vec2 pos)
{
    return fract(52.9829189 * fract(dot(pos, vec2(0.06711056, 0.00583715))));
}

// No sin(): fract(sin(x) * 43758.5) depends on how exactly each driver
// works out sin of a large x (the clouds near the horizon reach x ~ 10^6);
// NVIDIA's Vulkan drew them as faceted blocks where its OpenGL did not.
// Products and fract() come out the same everywhere (Dave Hoskins' hash
// without sine, as SeaGlsl's hash2), once p3 is `precise` in the
// Vulkan shaders (SeaGlsl::precise()), the last fract() folded (kNoise).
float skyHash2(vec2 p)
{
    precise vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}

float skyNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(skyHash2(i), skyHash2(i + vec2(1.0, 0.0)), u.x),
               mix(skyHash2(i + vec2(0.0, 1.0)), skyHash2(i + vec2(1.0, 1.0)), u.x), u.y);
}

float skyFbm3(vec2 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; ++i) {
        v += a * skyNoise(p);
        p = mat2(0.80, 0.60, -0.60, 0.80) * p * 2.04 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}

float skyFbm5(vec2 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 5; ++i) {
        v += a * skyNoise(p);
        p = mat2(0.80, 0.60, -0.60, 0.80) * p * 2.03 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}

// The golden-hour colour of the horizon looking along dir (only its x and
// z count): orange towards the sun, rose to violet away from it.
vec3 horizonWarm(vec3 dir, vec3 sunDir)
{
    vec2 d = dir.xz / max(length(dir.xz), 1e-4);
    vec2 s = sunDir.xz / max(length(sunDir.xz), 1e-4);
    float toward = dot(d, s) * 0.5 + 0.5;
    // (away from the sun a deep dusky red, the orange only close round the
    // sun, as in the user's sunset reference: spread wider, the whole
    // horizon glowed orange and the sea mirrored it from edge to edge)
    return mix(vec3(0.36, 0.09, 0.11), vec3(1.25, 0.34, 0.08), pow(clamp(toward, 0.0, 1.0), 20.0));
}

// How far up the sky a ray climbing at y (its unit direction's height)
// looks, for what changes with the height: y itself from 0.2 up, and nearer
// the horizon less, so the sky leaves the haze below the horizon (one flat
// colour) without a crease. (By y alone the gradient, which goes with its
// square root, was at its steepest right at the horizon: a line across the
// picture, all the way round.)
float skyUp(float y)
{
    return clamp(y, 0.0, 1.0) * smoothstep(0.0, 0.2, y);
}

// The sky between the horizon and the zenith, t from 0 at the horizon to 1
// overhead. At dusk the horizon is orange and the zenith a deep blue, and
// mixed straight across they made the whole middle of the sky magenta; the
// evening sky passes instead through a gold to a dusky rose, so the middle
// loses some of its colour as dusk deepens.
vec3 skyGradient(vec3 horizon, vec3 zenith, float t, float dusk)
{
    vec3 col = mix(horizon, zenith, t);
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float mid = 4.0 * t * (1.0 - t) * dusk;
    return mix(col, lum * mix(vec3(1.3, 0.62, 0.68), vec3(1.1, 0.62, 0.8), t), 0.25 * mid);
}

// The wide glow round the sun, stronger and warmer at dusk (sunColor is
// zero while the sun is down). (At dusk a blazing core and a tighter
// aureole: a glow as wide as at noon washed the whole sky orange.) (The
// aureole redder than the core at dusk: an orange-red halo round a
// yellow-white sun, as in the user's sunset reference, not a gold one.)
vec3 sunGlow(vec3 dir, vec3 sunDir, vec3 sunColor, float dusk)
{
    float cs = max(dot(dir, sunDir), 0.0);
    float core = pow(cs, 24.0) * (0.28 + 1.8 * dusk);
    float aureole = pow(cs, mix(4.5, 14.0, dusk)) * (0.06 + 0.65 * dusk);
    return sunColor * (core + aureole * mix(vec3(1.0), vec3(1.0, 0.72, 0.6), dusk));
}

// The sky right at the horizon looking along dir: what the fog over the
// water and the land fades into. horizon: the plain horizon colour (grey
// in the rain). The golden hour's tint goes with the dusk squared, as in
// the sky (PostEffects) and the horizon colour (SunLight's skyColor()).
vec3 horizonSky(vec3 dir, vec3 horizon, vec3 sunDir, vec3 sunColor, float dusk)
{
    vec3 level = normalize(vec3(dir.x, 0.0, dir.z) + vec3(1e-4, 0.0, 0.0));
    return mix(horizon, horizonWarm(level, sunDir), dusk * dusk * 0.9) +
           sunGlow(level, sunDir, sunColor, dusk);
}

// Shared cumulus field density at cloud-layer coordinate p (0 clear, 1 dense).
float skyCloudDensity(vec2 p, float overcast, int detailed)
{
    vec2 warp = vec2(skyNoise(p * 0.55 + vec2(3.1, -1.7)),
                     skyNoise(p * 0.55 + vec2(-2.4, 4.8))) -
                0.5;
    float base = detailed != 0 ? skyFbm5(p * 1.25 + warp * 0.45) : skyFbm3(p * 1.25 + warp * 0.45);
    float lo = 0.48 - 0.40 * overcast;
    float hi = 0.77 - 0.34 * overcast;
    return smoothstep(lo, hi, base);
}

// Soft drifting cloud shadow factor in [0.70, 1.0] for sunlit terrain and sea.
// Sun elevation is clamped so sunset shadows stay smooth and never streak.
float skyCloudShadow(vec3 worldPos, vec3 sunDir, float time, float overcast)
{
    float sunUp = smoothstep(0.05, 0.28, sunDir.y);
    if (sunUp <= 0.001)
        return 1.0;
    float clearSky = 1.0 - smoothstep(0.35, 0.95, overcast);
    if (clearSky <= 0.001)
        return 1.0;
    float elev = max(sunDir.y, 0.28);
    // Project onto the cloud deck (virtual altitude ~420 world units) with the
    // exact same wind drift as the sky clouds.
    vec2 deck = (worldPos.xz + sunDir.xz * (420.0 / elev)) * (0.9 / 420.0) +
                vec2(time * 0.012, time * 0.004);
    float cover = skyCloudDensity(deck, overcast, 0);
    return mix(1.0, 0.70, cover * sunUp * clearSky);
}

// How high the cumulus deck and the cirrus hang above the water, in world
// units: the clouds stay where they are as the camera goes under them, the
// higher cirrus passing more slowly behind the cumulus, and they come closer
// as it climbs (Fly goes up to 600). (They used to hang on the view
// direction alone and went along with the camera, like a picture painted on
// the sky.)
const float kCumulusHeight = 1600.0;
const float kCirrusHeight = 4000.0;

// Where a ray from `from` meets a cloud layer `height` up, in heights from
// the world's middle; across: how far the ray goes sideways for each unit it
// climbs. (Never closer than a quarter of the height: the World camera
// zoomed far out would be above the clouds.)
vec2 skyLayerAt(vec3 from, vec2 across, float height)
{
    return across * max(1.0 - from.y / height, 0.25) + from.xz / height;
}

// Multi-layer clouds: 2.5D lit cumulus (multi-step optical depth toward the
// sun + Henyey-Greenstein silver lining) and high wispy cirrus streaks, seen
// along dir from `from` (in a mirror: skyMirrored()).
vec3 skyClouds(vec3 from, vec3 dir, vec3 baseCol, vec3 sunDir, vec3 moonDir, vec3 sunColor,
               vec3 zenith, vec3 horizon, float day, float dusk, float time, float overcast,
               int quality)
{
    float y = dir.y;
    if (y <= 0.01 || quality < 0) // (quality -1: Clouds Off, RenderPlan::clouds)
        return baseCol;

    vec2 dirXZ = dir.xz / max(length(dir.xz), 1e-4);
    vec2 sunFlat = sunDir.xz / max(length(sunDir.xz), 1e-4);
    float toward = dot(dirXZ, sunFlat) * 0.5 + 0.5;
    float night = 1.0 - day;

    // Slight spherical-dome perspective near the horizon so clouds curve gently
    // into the distance instead of stretching infinitely flat.
    float projY = y + 0.055 * (1.0 - y) * (1.0 - y);
    vec2 wind = vec2(time * 0.012, time * 0.004);
    vec2 p = skyLayerAt(from, dir.xz / projY, kCumulusHeight) * 0.9 + wind;

    // High-altitude wispy cirrus streaks (clear skies and sunset glow).
    vec3 col = baseCol;
    if (overcast < 0.85) {
        vec2 pc = skyLayerAt(from, dir.xz / (y + 0.08), kCirrusHeight) * 1.45 +
                  vec2(time * 0.018, time * 0.007);
        vec2 stretched = vec2(pc.x * 1.7 + pc.y * 0.6, pc.y * 0.45 - pc.x * 0.25);
        float cWarp = skyNoise(stretched * 0.8 + vec2(4.2, -2.9));
        float cirrus = skyFbm3(stretched + vec2(cWarp * 0.9, -cWarp * 0.5));
        float wisp = smoothstep(0.56, 0.84, cirrus) * (1.0 - overcast * 0.95);
        vec3 cirrusDay = sunColor * 0.85 + zenith * 0.95 + horizon * 0.35;
        vec3 cirrusDusk = mix(vec3(0.5, 0.32, 0.55), vec3(0.95, 0.45, 0.32), toward * toward);
        vec3 cirrusCol = mix(cirrusDay, cirrusDusk, dusk * 0.85) + vec3(0.03, 0.04, 0.08) * night;
        float cirrusAlpha = wisp * 0.42 * smoothstep(0.02, 0.22, y);
        col = mix(col, cirrusCol, cirrusAlpha);
    }

    // Main cumulus deck.
    float cover = skyCloudDensity(p, overcast, quality);
    if (cover <= 0.001)
        return col;

    // Estimate optical thickness towards the active light (3 steps in sky pass,
    // 1 step in reflection fallback).
    vec2 lightXZ = day > 0.15 ? sunDir.xz : moonDir.xz;
    float optical = 0.0;
    if (quality != 0) {
        optical += skyCloudDensity(p + lightXZ * 0.055, overcast, 0) * 0.42;
        optical += skyCloudDensity(p + lightXZ * 0.135, overcast, 0) * 0.36;
        optical += skyCloudDensity(p + lightXZ * 0.250, overcast, 0) * 0.22;
    } else {
        optical = skyCloudDensity(p + lightXZ * 0.12, overcast, 0);
    }
    // Beer-Lambert + soft powder multiple-scatter so cloud bellies stay airy.
    float beer = exp(-optical * mix(2.3, 1.5, overcast));
    float powder = 1.0 - 0.55 * exp(-cover * 2.6);
    float lightReach = mix(beer, beer * (0.65 + 0.55 * powder), 0.5);

    // Sunlit cloud colour and cool shaded underside (at dusk lavender and
    // rose, as in the user's sunset reference, an orange-red only right by
    // the sun: amber over the whole sun's side made the sky one orange
    // sheet; and almost all dusk colour: the sun's gold in them turned the
    // clouds brown).
    vec3 lit = sunColor * 0.80 + zenith * 0.72 + horizon * 0.30;
    vec3 shade = zenith * 0.76 + horizon * 0.34 + sunColor * 0.11;
    vec3 away = vec3(0.5, 0.32, 0.55);
    vec3 rose = vec3(0.9, 0.48, 0.62);
    vec3 amber = vec3(1.85, 0.6, 0.28);
    vec3 duskLit = mix(mix(away, rose, smoothstep(0.35, 0.72, toward)), amber,
                       smoothstep(0.95, 1.0, toward));
    vec3 duskShade = mix(vec3(0.14, 0.08, 0.19), vec3(0.34, 0.12, 0.19), toward * toward);
    lit = mix(lit, duskLit, dusk * 0.92);
    shade = mix(shade, duskShade, dusk * 0.9);

    // Subtle moonlight silvering at night.
    lit += vec3(0.060, 0.080, 0.135) * night;
    shade += vec3(0.018, 0.026, 0.048) * night;

    vec3 cloudCol = mix(shade, lit, clamp(lightReach * 1.18, 0.0, 1.0));
    // Under rain clouds the deck covers the whole sky and the light through
    // it is the same everywhere, which left a flat grey sheet: thicker parts
    // of the deck hang darker, so the storm keeps its heavy, uneven bellies.
    if (overcast > 0.05) {
        float thick = skyFbm3(p * 1.3 + lightXZ * 0.12);
        cloudCol *= mix(1.0, mix(1.10, 0.52, smoothstep(0.32, 0.78, thick)), overcast);
    }

    // Mie forward-scattering silver lining around thin cloud rims near sun/moon.
    float rim = cover * (1.0 - cover * 0.72) * (1.0 - overcast * 0.65);
    float cs = max(dot(dir, sunDir), 0.0);
    float cm = max(dot(dir, moonDir), 0.0);
    vec3 silverSun = sunColor * (pow(cs, 7.0) * 0.42 + pow(cs, 36.0) * 1.05) *
                     mix(vec3(1.0), vec3(1.0, 0.74, 0.44), dusk);
    vec3 silverMoon = vec3(0.20, 0.28, 0.46) * (pow(cm, 12.0) * 0.45 + pow(cm, 48.0) * 0.80) *
                      night;
    cloudCol += (silverSun + silverMoon) * rim;
    cloudCol *= 1.0 - 0.32 * overcast;

    // Horizon aerial blend so distant clouds melt smoothly into the horizon.
    float horizonFade = smoothstep(0.01, 0.19, y);
    float alpha = cover * horizonFade * mix(0.92, 0.99, overcast);
    return mix(col, cloudCol, alpha);
}

// How far the night sky is out, from the sun's height: the moon's square
// and glow come in through the twilight, as the sun's square sinks and the
// sky darkens, about 18:15 to 19:15 (the end is SunLight's kTwilightEnd,
// -0.27: change the two together); the stars and the aurora only once the
// twilight has faded, about 18:45 to 19:40 (they showed in the pink sky
// round the setting sun).
float skyMoonUp(vec3 sunDir)
{
    return 1.0 - smoothstep(-0.27, -0.06, sunDir.y);
}
float skyStarsOut(vec3 sunDir)
{
    return 1.0 - smoothstep(-0.36, -0.16, sunDir.y);
}

// How lively the aurora is, 0 to 1, by the clock (seconds from the start):
// most of the time there is none; now and then it comes out for one to six
// minutes and fades again, about a quarter of the time in all, and never
// more than about a quarter of an hour apart. The first comes about six
// minutes after the start (it was in every clear night's sky, and outshone
// the village's lamps; with slower noise none came for the first ten
// minutes, then a quarter of an hour of it).
float skyAuroraActivity(float time)
{
    float a = skyNoise(vec2(time / 150.0, 4.7)) * 0.7 + skyNoise(vec2(time / 75.0, 9.1)) * 0.3;
    return smoothstep(0.5, 0.75, a);
}

// Aurora curtains in clear night skies: one or two folded sheets of light
// hanging over the far side of the sky from the moon (+z), emerald at their
// sharp lower edge, fading through teal into violet tips. Each view ray
// meets a sheet once: its rays depend only on where along the sheet that
// is, so they hang straight down the sky, and it brightens where the sheet
// is seen edge on, at its folds. A high moon washes it out, and it comes
// and goes (skyAuroraActivity()). Drawn behind the
// clouds and shared by skyDomeColor(), so water and puddles mirror it.
float skyAuroraSheet(vec3 dir, float y, float h, float dist, float seed, float time, out float v)
{
    // The ray along the ground: (dir.x, dir.z) / h per unit of distance;
    // it climbs y / h for each of them.
    v = -1.0;
    float dz = dir.z / h;
    if (dz <= 0.08)
        return 0.0;
    float dx = dir.x / h;
    float drift = time * 0.02;
    // Where the ray meets the sheet z = dist + fold(x): two steps of
    // substitution settle it closely enough.
    float r = dist / dz;
    float x = 0.0;
    float fold = 0.0;
    for (int i = 0; i < 2; ++i) {
        x = r * dx;
        fold = sin(x * 0.30 + seed + drift) * 0.9 +
               sin(x * 0.83 - seed * 1.7 - drift * 1.6) * 0.35;
        r = (dist + fold) / dz;
    }
    x = r * dx;
    // Its lower edge at height 1, its tips at 1 + 2.4 (v from 0 to 1).
    v = (r * y / h - 1.0) / 2.4;
    if (v <= 0.0 || v >= 1.0)
        return 0.0;
    // (the fold's slope dz/dx there: where the sheet turns edge on)
    float slope = cos(x * 0.30 + seed + drift) * 0.27 +
                  cos(x * 0.83 - seed * 1.7 - drift * 1.6) * 0.29;
    float edgeOn = clamp(abs(dz - dx * slope) / sqrt(1.0 + slope * slope), 0.25, 1.0);
    float rays = skyNoise(vec2(x * 7.0 + seed + time * 0.05, time * 0.06)) * 0.6 +
                 skyNoise(vec2(x * 23.0 - time * 0.09, seed + 3.7)) * 0.4;
    rays = 0.2 + 0.8 * smoothstep(0.2, 0.85, rays);
    float profile = smoothstep(0.0, 0.05, v) * exp(-v * 2.6);
    float span = exp(-x * x * 0.004); // the arc fades out east and west
    return rays * profile * span * 0.55 / edgeOn;
}

vec3 skyAurora(vec3 dir, vec3 moonDir, float time, float clearNight)
{
    float y = dir.y;
    // (only once the sky is really dark; the clock's noise only then, as
    // skyDomeColor() asks for it by day too)
    clearNight = smoothstep(0.55, 0.92, clearNight);
    if (y <= 0.02 || clearNight <= 0.005)
        return vec3(0.0);
    clearNight *= skyAuroraActivity(time);
    if (clearNight <= 0.005)
        return vec3(0.0);
    float h = max(length(dir.xz), 1e-3);
    vec3 accum = vec3(0.0);
    for (int i = 0; i < 2; ++i) {
        float v;
        float k = skyAuroraSheet(dir, y, h, 3.2 + float(i) * 1.6, float(i) * 2.9, time, v);
        if (k <= 0.0)
            continue;
        vec3 col = mix(vec3(0.08, 0.92, 0.55), vec3(0.10, 0.62, 0.85), smoothstep(0.05, 0.5, v));
        col = mix(col, vec3(0.45, 0.20, 0.80), smoothstep(0.45, 1.0, v));
        accum += col * k * (i == 0 ? 1.0 : 0.55);
    }
    // a bright moon high in the sky drowns the fainter light
    float moonUp = smoothstep(0.1, 0.8, moonDir.y);
    // (0.1: at 0.16 its green outshone the lamps on the pier)
    return accum * (0.1 * clearNight * mix(1.0, 0.55, moonUp));
}

// Where the clouds in a level mirror at height `level` are seen from: the
// eye's image under it, so they lie right under the ones in the sky.
vec3 skyMirrored(vec3 eye, float level)
{
    return vec3(eye.x, 2.0 * level - eye.y, eye.z);
}

// Complete sky colour along reflection ray dir (gradient, golden-hour band,
// sun/moon glow, night aurora and drifting clouds), used by pond/sea/puddle
// reflections. from: skyMirrored().
vec3 skyDomeColor(vec3 from, vec3 dir, vec3 horizon, vec3 zenith, vec3 sunDir, vec3 moonDir,
                  vec3 sunColor, float day, float dusk, float time, float overcast,
                  int cloudQuality)
{
    float y = dir.y;
    vec3 col = skyGradient(horizon, zenith, sqrt(skyUp(y)), dusk);
    if (y < 0.0)
        col = horizon * mix(1.0, 0.5, clamp(-y * 3.0, 0.0, 1.0));

    float band = exp(-skyUp(y) * 3.0) *
                 (y < 0.0 ? mix(1.0, 0.4, clamp(-y * 3.0, 0.0, 1.0)) : 1.0);
    col = mix(col, horizonWarm(dir, sunDir), band * dusk * dusk * 0.9);
    col = mix(col, vec3(0.10, 0.03, 0.055), (1.0 - band) * dusk * dusk * 0.7);
    col += sunGlow(dir, sunDir, sunColor, dusk);

    float cm = max(dot(dir, moonDir), 0.0);
    col += vec3(0.28, 0.38, 0.62) * (pow(cm, 90.0) * 0.45 + pow(cm, 12.0) * 0.12) * skyMoonUp(sunDir);
    float stars = skyStarsOut(sunDir);
    col += skyAurora(dir, moonDir, time, stars * stars * (1.0 - overcast * 0.95) * (1.0 - dusk));

    col = skyClouds(from, dir, col, sunDir, moonDir, sunColor, zenith, horizon, day, dusk, time,
                    overcast, cloudQuality);
    return col;
}


// Where the moon is, from the sun: opposite it, but never more than about 33
// degrees up (SunLight.cpp's SkyState::moonDir: change the two together),
// for the haze, whose shaders are not all told the moon's direction.
vec3 skyMoonDir(vec3 sunDir)
{
    vec3 m = -sunDir;
    if (m.y > 0.55) {
        float level = length(m.xz);
        vec2 along = level > 1e-4 ? m.xz * (0.835 / level) : vec2(0.835, 0.0);
        m = vec3(along.x, 0.55, along.y);
    }
    return m;
}

// The glow round the moon, in the sky and in the haze below the horizon (in
// the sky alone, it ended at the horizon in a line right across the night).
vec3 moonGlow(vec3 dir, vec3 moonDir, vec3 sunDir)
{
    float cm = max(dot(dir, moonDir), 0.0);
    return vec3(0.30, 0.38, 0.60) * (pow(cm, 200.0) * 0.6 + pow(cm, 12.0) * 0.12) *
           skyMoonUp(sunDir);
}

// The sunlight the haze scatters forward into the view (Mie): golden
// backlit silhouettes when looking towards a low sun.
vec3 hazeSun(vec3 dir, vec3 sunDir, vec3 sunColor, float dusk, float rain)
{
    float cs = max(dot(dir, sunDir), 0.0);
    return sunColor * (pow(cs, 6.0) * (0.05 + 0.20 * dusk) + pow(cs, 20.0) * 0.12 * dusk) *
           (1.0 - 0.65 * rain);
}

// The haze's colour looking along dir: what the fog over the water and the
// land fades into, and what the sky pass draws below the horizon (the sea
// out past its end). Looking level it is horizonSky(); the golden band
// fades out looking down and the glow round the sun is the one along dir,
// as the Mie in-scattering is (horizonSky()'s, which keeps only dir's
// bearing, made a bright wedge from the point under the camera towards
// the sun when looking down from high up).
vec3 hazeColour(vec3 dir, vec3 horizon, vec3 sunDir, vec3 sunColor, float dusk, float rain)
{
    vec3 v = normalize(dir);
    float across = dot(v.xz, v.xz); // the level part, squared
    // (horizonWarm() takes only the bearing, safely: no level vector here,
    // which came out zero, and NaN, for one direction just off straight down)
    vec3 col = mix(horizon, horizonWarm(v, sunDir), dusk * dusk * 0.9 * across * across) +
               sunGlow(v, sunDir, sunColor, dusk);
    return col + hazeSun(v, sunDir, sunColor, dusk, rain) +
           moonGlow(v, skyMoonDir(sunDir), sunDir);
}

// How far the haze reaches up: its density falls by e every this many
// units above the water.
const float kHazeHeight = 300.0;
// How much of what lies under it the haze leaves from high up, however far
// off: from up there the sea is seen all the way to the horizon and meets
// the sky there. (The haze used to close in fully by 2900 units, and from
// 600 up the sea ended some 12 degrees short of the horizon, with a band of
// plain haze in between: the sun's glint looked cut off in mid air.)
const float kHazeKeeps = 0.65;

// How far up the camera is for that, 0 near the water to 1 (height: above
// it). Near the water the far sea melts into the sky.
float skyHigh(float height)
{
    return smoothstep(30.0, 250.0, height);
}

// Aerial perspective: distance fog thinning with height, matched to the
// sky at the horizon (hazeColour()), plus gentle low-altitude shore/valley
// mist.
vec3 aerialFog(vec3 color, vec3 camPos, vec3 worldPos, float waterLevel, float density,
               vec3 horizon, vec3 sunDir, vec3 sunColor, float dusk, float rain)
{
    if (density <= 0.0)
        return color;
    vec3 toFrag = worldPos - camPos;
    float d = length(toFrag);
    vec3 viewDir = toFrag / max(d, 1e-4);

    // Base horizon fog. The haze thins with height: the way through it
    // counts as long as its density at the water times the mean of
    // exp(-height / kHazeHeight) between the two ends, so near the water
    // nothing changes and from high up the sea below stays clear. (Without
    // water the level is -1e9 (SunLight.h): the heights then count from
    // y = 0, about where the sea would be, or the haze was all gone.)
    float base = waterLevel < -1e6 ? 0.0 : waterLevel;
    float a0 = max(camPos.y - base, 0.0) / kHazeHeight;
    float a1 = max(worldPos.y - base, 0.0) / kHazeHeight;
    float thin = abs(a1 - a0) > 1e-3 ? (exp(-a0) - exp(-a1)) / (a1 - a0) : exp(-0.5 * (a0 + a1));
    float f = d * density * thin;
    // (not in the rain, which closes in)
    float high = skyHigh(camPos.y - base) * (1.0 - rain);
    float farVis = mix(exp(-f * f), 1.0, kHazeKeeps * high);

    // Gentle low-altitude atmospheric mist (stronger near sea level / valleys
    // and in rain; subtle at noon so ridges separate cleanly). (Only a little
    // more at golden hour: more laid a milky peach veil over the dark
    // evening sea.)
    float alt = max(0.5 * (camPos.y + worldPos.y) - waterLevel, 0.0);
    float heightWeight = exp(-alt * 0.032);
    float mistStrength = (0.00050 + 0.00020 * dusk + 0.0014 * rain) * heightWeight;
    float mist = 1.0 - exp(-d * mistStrength);
    mist *= 1.0 - smoothstep(0.0, 0.35, viewDir.y) * 0.45;

    float fogAmount = clamp(1.0 - farVis * (1.0 - mist * 0.42), 0.0, 1.0);
    return mix(color, hazeColour(viewDir, horizon, sunDir, sunColor, dusk, rain), fogAmount);
}

#ifdef REFLECT_RAYS

// The sky a surface mirrors along R (world space, unit length): the sky's
// gradient and the glow round the sun above the horizon, the dim ground
// below it. A rough surface blurs it all towards what it sees all round
// (ambient), as a matte metal shows only a soft gradient.
vec3 materialSky(vec3 R, float rough, vec3 zenith, vec3 horizon, vec3 sunDir, vec3 sunColor,
                 float dusk, vec3 ambient, vec3 ground)
{
    vec3 hz = horizonSky(R, horizon, sunDir, sunColor, dusk);
    vec3 sky = skyGradient(hz, zenith, sqrt(clamp(R.y, 0.0, 1.0)), dusk) +
               sunGlow(R, sunDir, sunColor, dusk) * 0.5;
    // a little paler than the sky drawn: the clouds and the haze in it
    // (gold that mirrored the plain blue turned olive)
    sky = mix(sky, vec3(dot(sky, vec3(0.2126, 0.7152, 0.0722))), 0.35);
    vec3 c = mix(ground, sky, smoothstep(-0.15, 0.05, R.y));
    return mix(c, ambient, smoothstep(0.3, 0.95, rough));
}

// What a surface mirrors below the horizon: the land and the sea round it,
// lit by the sky and the sun (their colour is not known here, so a sunlit
// grey: gold mirroring only the blue sky turned green).
vec3 materialGround(vec3 horizon, vec3 groundAmbient, vec3 sunColor)
{
    return horizon * 0.25 + groundAmbient * 0.5 + sunColor * 0.12;
}

// What a coloured metal (gold) mirrors, seen in its own colour: the world
// it mirrors is taken as grey as far as the metal is coloured. Gold times
// the blue sky is grey-green, and gold read olive from afar; a grey metal
// (steel, iron) still mirrors the sky's blue. F0 is the metal's colour at
// head-on, before any thin film (whose colours are to stay).
float materialColoured(vec3 F0)
{
    float hi = max(F0.r, max(F0.g, F0.b));
    float lo = min(F0.r, min(F0.g, F0.b));
    return clamp((hi - lo) / max(hi, 0.0001) * 2.0, 0.0, 0.85);
}
vec3 materialMirrored(vec3 seen, float coloured)
{
    return mix(seen, vec3(dot(seen, vec3(0.2126, 0.7152, 0.0722))), coloured);
}

// The second target's alpha, and back.
float materialPack(float skyLight, float rough, float coloured)
{
    float steps = floor(clamp(coloured / 0.85, 0.0, 1.0) * 2.0 + 0.5);
    return -(1.0 + floor(clamp(skyLight, 0.0, 1.0) * 15.0 + 0.5) + 16.0 * steps +
             clamp(rough, 0.0, 0.98));
}
bool materialUnpack(float a, out float skyLight, out float rough, out float coloured)
{
    if (a > -0.5)
        return false;
    float v = -a - 1.0;
    float whole = floor(v + 0.01);
    float steps = floor(whole / 16.0 + 0.01);
    skyLight = (whole - 16.0 * steps) / 15.0;
    coloured = steps * 0.5 * 0.85;
    rough = clamp(v - whole, 0.0, 1.0);
    return true;
}
#endif

#ifdef REFLECT_RAYS
#define RAY_CONE 3.0 // (the ripples spread what they mirror)
// The way back from the water with `part` of the ripples' slope, never into it.
vec3 calmMirror(vec3 V, vec3 N, float part)
{
    vec3 R = reflect(-V, normalize(vec3(N.x * part, N.y, N.z * part)));
    return normalize(vec3(R.x, max(abs(R.y), 0.004), R.z));
}
mat4 rayViewToWorld()
{
    mat3 turn = transpose(mat3(uView));
    return mat4(vec4(turn[0], 0.0), vec4(turn[1], 0.0), vec4(turn[2], 0.0),
                vec4(-(turn * uView[3].xyz), 1.0));
}
#endif

#ifdef REFLECT_RAYS
#define RAYS_SET 1
#define RAY_PICTURES_SET 2
#include "rayTracing.glsl"
#include "rayReflection.glsl"
#define traceReflection traceReflectionRays
#endif

bool inTunnel(vec3 p)
{
    vec4 bounds = uTunnel[0];
    if (bounds.x == 0.0)
        return false;
    vec4 first = uTunnel[2];
    float index = (p.x + p.z - first.x - first.z) * bounds.x;
    if (index < -1.0 || index > 64.0)
        return false;
    int i = int(clamp(index, 0.0, 62.0)) + 2;
    vec4 a = uTunnel[i], axis = uTunnel[i + 1] - a;
    float t = dot(p.xz - a.xz, axis.xz) / dot(axis.xz, axis.xz);
    vec4 rail = a + axis * t;
    if (rail.w < bounds.z || rail.w > bounds.w)
        return false;
    vec2 offset = p.xz - rail.xz;
    float side2 = dot(offset, offset);
    vec4 shape = uTunnel[1];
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


// The sky as an environment map (a sky box): the sky's gradient and the
// sun's glow above the horizon, below it the box's dim floor (the sky's deep
// blue darkened: the horizon's colour turned the sea brown at dusk), the two
// blended over a narrow band so a ray down a fall crosses no seam. With
// uSkyOnly the water mirrors and shows through itself only this, as the
// course's sky-mapped water does, instead of the scene drawn in passes.
vec3 skyEnv(vec3 d)
{
    vec3 above = skyGradient(uHorizon, uZenith, sqrt(max(d.y, 0.0)), uDusk) + sunGlow(d, uSunDir, uSunColor, uDusk);
    vec3 below = uZenith * mix(0.55, 0.2, clamp(-d.y * 2.0, 0.0, 1.0));
    return mix(below, above, smoothstep(-0.04, 0.04, d.y));
}

vec2 noiseSlope(vec2 p)
{
    float e = 0.08;
    float h = noise(p);
    return vec2(noise(p + vec2(e, 0.0)) - h, noise(p + vec2(0.0, e)) - h) / e;
}
// The exact slope of noise(): its four corners once, where noiseSlope()
// samples it three times (the glitter's ripples, run for every pixel of
// the sun's reflection).
vec2 noiseGrad(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    vec2 du = 6.0 * f * (1.0 - f);
    float a = hash2(i);
    float b = hash2(i + vec2(1.0, 0.0));
    float c = hash2(i + vec2(0.0, 1.0));
    float k = a - b - c + hash2(i + vec2(1.0, 1.0));
    return du * vec2(b - a + k * u.y, c - a + k * u.x);
}

// Fine ripples: three rotated, domain-warped layers of turbulent chop so the
// surface shows no axis-aligned noise grid regularity.
vec2 rippleSlope(vec2 p, float t)
{
    vec2 q1 = mat2(0.93, 0.37, -0.37, 0.93) * (p * 0.52) + vec2(t * 0.33, t * 0.21);
    vec2 g1 = noiseSlope(q1);
    vec2 q2 = mat2(0.57, -0.82, 0.82, 0.57) * (p * 1.18) + vec2(-t * 0.42, t * 0.29) + g1 * 0.35;
    vec2 g2 = noiseSlope(q2);
    vec2 q3 = mat2(-0.41, 0.91, -0.91, -0.41) * (p * 2.55) + vec2(t * 0.27, -t * 0.51) - g2 * 0.28;
    vec2 g3 = noiseSlope(q3);
    vec2 s1 = mat2(0.93, -0.37, 0.37, 0.93) * g1 * 0.062;
    vec2 s2 = mat2(0.57, 0.82, -0.82, 0.57) * g2 * 0.038;
    vec2 s3 = mat2(-0.41, -0.91, 0.91, -0.41) * g3 * 0.020;
    return s1 + s2 + s3;
}

// The ripples on still water (a pond, a lake, a stream), as the shader
// packs draw them: a few waves running mostly with the wind, each with a
// sharp crest and a broad trough, the place they are read at warped by a
// slow noise so they bend and never line up. Stretched along the wind they
// pull the mirrored sky and trees into long curved bands near by and thin
// bright lines on the crests far off, not a bubbly texture. The finer ones
// fade out with distance so far water does not shimmer.
vec2 pondWaveSlope(vec2 p, float t, float dist)
{
    vec2 q = p + (vec2(noise(p * 0.045 + vec2(t * 0.02, 0.0)),
                       noise(p * 0.045 + vec2(3.7, -t * 0.02))) - 0.5) * 9.0;
    vec2 g = vec2(0.0);
    float len = 7.5;  // wavelength
    float amp = 0.085; // slope
    float angle = 0.62;
    for (int i = 0; i < 6; ++i) {
        float lod = 1.0 - smoothstep(len * 9.0, len * 22.0, dist);
        if (lod <= 0.001)
            break;
        vec2 dir = vec2(cos(angle), sin(angle));
        float k = 6.2831853 / len;
        float x = dot(dir, q) * k - t * sqrt(9.8 * k) * 0.35 + float(i) * 1.91;
        float e = exp(sin(x) - 1.0);
        g += dir * (e * cos(x) * amp * lod);
        q -= dir * (e * cos(x) * 0.35 / k); // each pushes the finer ones along
        len *= 0.62;
        amp *= 0.78;
        angle += i - (i / 2) * 2 == 0 ? 0.55 : -0.85; // about the wind, never far from it
    }
    return g;
}

// The shadow map at a point (four taps), 1 in the light.
float waterShadowAt(vec3 pos)
{
    if (uShadowsOn == 0)
        return 1.0;
    vec4 sc = uLightMatrix * vec4(pos, 1.0);
    vec3 c = sc.xyz / sc.w;
    if (c.z >= 1.0)
        return 1.0;
    float s = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 o = vec2(float(i / 2) - 0.5, float(i - (i / 2) * 2) - 0.5) * (2.0 * uShadowTexel);
        s += texture(uShadowMap, vec3(c.xy + o, c.z - 0.0015)).r * 0.25;
    }
    return s;
}

// GGX (Trowbridge-Reitz): a cohesive, silky sun glint on smooth water,
// with soft tails instead of a hard-edged hot spot (from #81).
float waterGgx(float nh, float rough)
{
    float a2 = rough * rough * rough * rough;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / max(3.14159265 * d * d, 1e-5);
}

// Lacy cellular sea foam with porous open holes and stretched bubble strands
// so coves and trailing surf wakes never turn into solid flat grey-white slabs.
float foamLace(vec2 p, float t)
{
    vec2 warp = vec2(noise(p * 0.28 + vec2(t * 0.12, -t * 0.09)),
                     noise(p * 0.28 + vec2(-t * 0.10, t * 0.13) + vec2(7.1, 3.4))) -
                0.5;
    vec2 q = p + warp * 1.8;
    vec2 a1 = mat2(0.86, 0.51, -0.51, 0.86) * (q * 0.72) + vec2(t * 0.16, -t * 0.11);
    float w1 = 1.0 - abs(noise(a1) * 2.0 - 1.0);
    w1 *= w1;
    vec2 a2 = mat2(0.42, -0.91, 0.91, 0.42) * (q * 1.75) + vec2(-t * 0.22, t * 0.18) +
              vec2(4.3, -2.7);
    float w2 = 1.0 - abs(noise(a2) * 2.0 - 1.0);
    w2 *= w2;
    float holes = noise(q * 3.1 + vec2(-t * 0.25, t * 0.21));
    return (w1 * 0.58 + w2 * 0.42) * (0.55 + 0.65 * holes);
}

// Rings spreading from where rain drops land: one drop per cell at a time.
vec2 rainSlope(vec2 p, float t)
{
    vec2 g = vec2(0.0);
    for (int layer = 0; layer < 2; ++layer) {
        vec2 q = p * 0.5 + float(layer) * vec2(7.3, 3.1);
        vec2 cell = floor(q);
        vec2 f = fract(q) - 0.5;
        float h = hash2(cell + float(layer) * 17.0);
        float age = fract(t * 0.9 + h);
        vec2 d = f - (vec2(hash2(cell + 3.1), hash2(cell + 7.7)) - 0.5) * 0.4;
        float r = length(d);
        float ring = sin((r - age * 0.45) * 40.0) * smoothstep(0.08, 0.0, abs(r - age * 0.45)) * (1.0 - age);
        g += d / max(r, 0.001) * ring;
    }
    return g * 0.22;
}


// H(x, z, t) = sum of a_i (b(A_i (x, z) + B_i, At_i t + Bt_i) - mean)
float heightMapAt(vec2 p, float t)
{
    float h = 0.0;
    for (int i = 0; i < 3; ++i) {
        vec4 a = uLayerA[i];
        vec2 uv = vec2(a.x * p.x + a.y * p.y, a.z * p.x + a.w * p.y) + uLayerB[i].xy;
        h += uLayerAmp[i] * (texture(uHeightMaps, vec3(uv, t * uLayerB[i].z + uLayerB[i].w)).r - uHeightMean);
    }
    return h;
}

float waveGridAt(vec2 uv)
{
    if (uv.x <= 0.0 || uv.y <= 0.0 || uv.x >= 1.0 || uv.y >= 1.0)
        return 0.0;
    return texture(uWaveState, uv).r;
}

// Blend: the slope (dh/dx, dh/dz) and height the height maps' two
// smaller layers (half as high) and the wave equation's ripples add to the
// Gerstner waves; no ripples while the grid sleeps (uWaveGrid.z 0).
float heightLayerAt(int i, vec2 p, float t)
{
    vec4 a = uLayerA[i];
    vec2 uv = vec2(a.x * p.x + a.y * p.y, a.z * p.x + a.w * p.y) + uLayerB[i].xy;
    return uLayerAmp[i] * (texture(uHeightMaps, vec3(uv, t * uLayerB[i].z + uLayerB[i].w)).r - uHeightMean);
}

vec2 blendSlope(vec2 p, float t, out float h)
{
    float e = 0.2;
    h = 0.5 * (heightLayerAt(1, p, t) + heightLayerAt(2, p, t));
    float hx = 0.5 * (heightLayerAt(1, p + vec2(e, 0.0), t) + heightLayerAt(2, p + vec2(e, 0.0), t));
    float hz = 0.5 * (heightLayerAt(1, p + vec2(0.0, e), t) + heightLayerAt(2, p + vec2(0.0, e), t));
    vec2 s = vec2(hx - h, hz - h) / e;
    if (uWaveGrid.z > 0.0) {
        vec2 uv = (p - uWaveGrid.xy) * uWaveGrid.z;
        float step = uWaveGrid.w * uWaveGrid.z;
        h += waveGridAt(uv);
        s += vec2(waveGridAt(uv + vec2(step, 0.0)) - waveGridAt(uv - vec2(step, 0.0)),
                  waveGridAt(uv + vec2(0.0, step)) - waveGridAt(uv - vec2(0.0, step))) /
             (2.0 * uWaveGrid.w);
    }
    return s;
}

vec3 waveNormal(vec2 p, float t, out float h)
{
    if (uWaveModel == 1) {
        float e = 0.2;
        h = heightMapAt(p, t);
        float hx = heightMapAt(p + vec2(e, 0.0), t);
        float hz = heightMapAt(p + vec2(0.0, e), t);
        return normalize(vec3(h - hx, e, h - hz));
    }
    vec2 uv = (p - uWaveGrid.xy) * uWaveGrid.z;
    float step = uWaveGrid.w * uWaveGrid.z; // a cell, across the texture
    h = waveGridAt(uv);
    float l = waveGridAt(uv - vec2(step, 0.0));
    float r = waveGridAt(uv + vec2(step, 0.0));
    float d = waveGridAt(uv - vec2(0.0, step));
    float u = waveGridAt(uv + vec2(0.0, step));
    return normalize(vec3(l - r, 2.0 * uWaveGrid.w, d - u));
}

// Clouds (RenderPlan::clouds): the mirrored sky's, -1 none (and no cloud
// shadows on the water), else 0 (always plain in the reflections)
// Ease the last strip of surface into the undistorted scene at the ride
// camera's near plane. Otherwise clipping cuts a straight line across the rail.
vec3 diveEdge(vec3 col, vec2 suv, float viewDepth)
{
    if (uDive != 0 && viewDepth < 0.95)
        return mix(texture(uRefraction, suv).rgb, col, smoothstep(0.5, 0.95, viewDepth));
    return col;
}
void glMain()
{
    vec3 P = vWorld;
    if ((kOpenSea ? 0 : uIsland) == 0 && inTunnel(P))
        discard;
    vec3 toCam = uCamPos - P;
    float dist = length(toCam);
    vec3 V = toCam / dist;

    vec2 suv = gl_FragCoord.xy / uScreen;
    vec3 waterView = viewPos(suv, gl_FragCoord.z);
    vec3 upView = uView[1].xyz;
    vec2 sdfUv = (vBase - uCoastArea.xy) / uCoastArea.z + 0.5;
    vec2 coast = (kOpenSea ? 0 : uIsland) == 0 ? texture(uCoastSdf, sdfUv).rg : vec2(100.0, 0.0);
    float coastSdf = coast.r;
    float coastOpen = coast.g; // how much the shore here faces open water
    float seaCalm = (kOpenSea ? 0 : uIsland) == 0 ? 1.0 - coastOpen : 0.0; // sheltered from the open sea
    float cH = 0.0;
    float cDh = 0.0;
    float cCrest = 0.0;
    float cWake = 0.0;
    float cEnv = 0.0;
    float shallowMask = 0.0;
    if ((kOpenSea ? 0 : uIsland) == 0 && coastSdf > -9.0 && coastSdf < 36.0) {
        coastWave(vBase, coastSdf, coastOpen, uTime, cH, cDh, cCrest, cWake, cEnv);
        float cVert = max(0.0, dot(waterView - viewPos(suv, texture(uDepth, suv).r), upView));
        shallowMask = uUnder != 0 ? 1.0 : (1.0 - smoothstep(14.0, 24.0, cVert));
    }

    // Normal: the big waves, coastal shoaling rollers, then high-frequency
    // sharp-crested capillary chop (and rain rings) on top. The water on land
    // keeps smoother ripples; on a fall or the side of a step they run down it.
    vec3 disp = vec3(0.0);
    vec3 N = vec3(0.0, 1.0, 0.0);
    // The water on land's normal is smooth over the bend where it pours
    // over an edge (LandWorld gives the corners there a normal between up
    // and out), so the flat water, the bend and the fall are one surface:
    // `fall` goes from 0 on the flat to 1 on an upright face, and the
    // ripples, the colour and the foam go over with it.
    vec3 faceN = normalize(vFaceNormal);
    float fall = (kOpenSea ? 0 : uIsland) != 0 ? 1.0 - smoothstep(0.35, 0.85, faceN.y) : 0.0;
    if ((kOpenSea ? 0 : uIsland) != 0) {
        // Still water: long, soft ripples that bend the mirrored trees and
        // sky without breaking them up (finer and stronger, they crinkled
        // the whole pond white); where falling water lands the ripples are
        // stronger and quicker.
        vec2 g = pondWaveSlope(vBase, uTime, dist) +
                 rippleSlope(vBase * 0.55, uTime * 0.6 * (1.0 + vStirred * 3.0)) *
                     (0.25 + vStirred * 8.0);
        // and long, slow swells under them, so the surface plainly rises
        // and falls: the mirrored banks bend into waves and light and dark
        // bands roll across the pond
        g += rippleSlope(vBase * 0.2 + vec2(17.3, -5.1), uTime * 0.35) * 1.6;
        if (uRain > 0.0)
            g += rainSlope(vBase, uTime) * uRain;
        vec3 flatRipple = vec3(-g.x, 0.0, -g.y);
        // on a fall long, thin streaks running down it, as falling water
        // in a block game: the pond's round ripples on an upright face
        // (and strong) made big light and dark blotches that twisted the
        // column like glass
        // (only on the falls: the ponds' level tops skip its noise)
        vec3 fallRipple = vec3(0.0);
        if (fall > 0.001) {
            // (across the fall: the block axis it runs along, the same over
            // the whole face; turned with the normal, which turns over the
            // bend at the top, the world position along it swept through many
            // streaks a pixel and the bend was speckled white)
            vec3 across = abs(faceN.x) > abs(faceN.z) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
            vec2 s = rippleSlope(vec2(dot(P, across) * 2.4, P.y * 0.18 + uTime * 1.6), uTime * 0.4);
            fallRipple = across * s.x * 1.1;
        }
        N = normalize(faceN + mix(flatRipple, fallRipple, fall));
    } else {
        // the fine detail is a little weaker over the height maps, which
        // have their own, and over the wave equation's ripples, which
        // should stand out
        float fine = 1.0;
        if (uWaveModel == 0)
            oceanWaves(vBase, uTime, 0.0, disp, N);
        else if (uWaveModel == 3) {
            // Blend: the swell, then the chop and the ripples' slopes
            float h;
            oceanWaves(vBase, uTime, 0.0, disp, N);
            vec2 s = blendSlope(vBase, uTime, h);
            N = normalize(N / max(N.y, 0.2) - vec3(s.x, 0.0, s.y));
            disp.y += h;
            fine = 0.6;
        } else {
            float h;
            N = waveNormal(vBase, uTime, h);
            disp = vec3(0.0, h, 0.0);
            fine = uWaveModel == 1 ? 0.6 : 0.35;
        }
        vec2 g = oceanDetailSlope(vBase, uTime, dist, 0.0) * fine;
        // Water sheltered from the open sea (a narrow channel through the
        // rock, a closed bay) is calmer: smaller ripples and gentler swells,
        // so the midday sun makes a small patch of glitter there instead of
        // covering the whole channel in white.
        // (the wave equation's ripples are made there on purpose: they keep
        // their shape)
        g *= 1.0 - 0.75 * seaCalm;
        if (uWaveModel != 2)
            N = normalize(mix(N, vec3(0.0, 1.0, 0.0), 0.6 * seaCalm));
        if (cEnv > 0.001 && shallowMask > 0.001) {
            float du = uCoastArea.w;
            vec2 cg = vec2(texture(uCoastSdf, sdfUv + vec2(du, 0.0)).r -
                               texture(uCoastSdf, sdfUv - vec2(du, 0.0)).r,
                           texture(uCoastSdf, sdfUv + vec2(0.0, du)).r -
                               texture(uCoastSdf, sdfUv - vec2(0.0, du)).r);
            float gl = length(cg);
            vec2 seaDir = gl > 1e-4 ? cg / gl : vec2(1.0, 0.0);
            // Steep shoreward-facing front face and gentle seaward back give
            // each rolling breaker 3D curvature, refraction bending and highlights.
            g += seaDir * (cDh * 0.78 * shallowMask);
            disp.y += cH * 0.56 * shallowMask;
        }
        if (uRain > 0.0)
            g += rainSlope(vBase, uTime) * uRain * fine;
        N = normalize(vec3(N.x - g.x, N.y, N.z - g.y));
    }
    // Calm the waves far away so they do not shimmer (their slopes go into
    // the sea's roughness instead: farCalm).
    float farCalm = clamp(dist / 500.0, 0.0, 0.85);
    N = normalize(mix(N, vec3(0.0, 1.0, 0.0), farCalm));
    // (still water a few blocks off smooths out much sooner, so far away it
    // mirrors the bank in one piece, not torn into pale strips of sky)
    if ((kOpenSea ? 0 : uIsland) != 0)
        N = normalize(mix(N, faceN, smoothstep(10.0, 45.0, dist) * 0.65));

    if (uUnder != 0) {
        // Seen from below, light from above comes through Snell's window,
        // a wide undulating cone around straight up; outside it the underside
        // of the waves acts as a rippling silvery-blue liquid mirror.
        vec3 nUnder = -N;
        vec3 L = normalize(uLightDir);
        float cosView = max(dot(V, nUnder), 0.0);
        float directSun = max(dot(-V, L), 0.0);

        // Let the sun shine smoothly through the window even at lower angles.
        float window = max(smoothstep(0.24, 0.56, cosView), pow(directSun, 14.0) * 0.85);
        vec2 ruv = clamp(suv + N.xz * 0.026, vec2(0.002), vec2(0.998));
        if (texture(uDepth, ruv).r < gl_FragCoord.z)
            ruv = suv;
        vec3 above = texture(uRefraction, ruv).rgb;
        if (directSun > 0.88) {
            // Soften the crisp square sky sun through the moving water surface
            // into a luminous liquid glow rather than a jagged warped polygon.
            vec2 o1 = vec2(0.006, 0.003) + N.xz * 0.006;
            vec2 o2 = vec2(-0.004, 0.007) - N.xz * 0.005;
            vec2 u1 = clamp(ruv + o1, vec2(0.002), vec2(0.998));
            vec2 u2 = clamp(ruv - o1, vec2(0.002), vec2(0.998));
            vec2 u3 = clamp(ruv + o2, vec2(0.002), vec2(0.998));
            vec2 u4 = clamp(ruv - o2, vec2(0.002), vec2(0.998));
            vec3 soft = above * 0.28 +
                        (texture(uDepth, u1).r < gl_FragCoord.z ? above : texture(uRefraction, u1).rgb) * 0.18 +
                        (texture(uDepth, u2).r < gl_FragCoord.z ? above : texture(uRefraction, u2).rgb) * 0.18 +
                        (texture(uDepth, u3).r < gl_FragCoord.z ? above : texture(uRefraction, u3).rgb) * 0.18 +
                        (texture(uDepth, u4).r < gl_FragCoord.z ? above : texture(uRefraction, u4).rgb) * 0.18;
            above = mix(above, soft, smoothstep(0.88, 0.96, directSun));
        }
        // Wave-facet sun glitter aligned with the visible sky sun (no second
        // displaced sun or abrupt critical-angle cut across the sun).
        vec3 sunRay = normalize(-V + vec3(N.x, 0.0, N.z) * 0.42);
        float sunHit = max(dot(sunRay, L), 0.0);
        vec3 glitter =
            uLightColor * (pow(sunHit, 160.0) * 6.5 + pow(sunHit, 26.0) * 0.85 + pow(directSun, 10.0) * 0.25);
        // Total internal reflection outside the window: undulating wave facets
        // catch silvery turquoise light on crests and darken in troughs.
        vec3 R = reflect(-V, nUnder);
        vec3 reflWater = mix(uDeepColor * 0.75,
                             uDeepColor * 2.4 + vec3(0.015, 0.075, 0.115),
                             smoothstep(-0.45, 0.15, R.y));
        float waveTilt = max(dot(N, normalize(vec3(L.x, 0.45, L.z))), 0.0);
        float facet = smoothstep(0.45, 0.92, waveTilt);
        vec3 silver = (uDeepColor * 2.2 + uLightColor * vec3(0.05, 0.16, 0.22)) * facet;
        vec3 mirror = reflWater + silver + above * (0.14 + 0.14 * facet);
        vec3 col = mix(mirror, above + glitter, window);
        float rim = smoothstep(0.18, 0.30, cosView) - smoothstep(0.30, 0.46, cosView);
        col += (uDeepColor * 2.5 + uLightColor * vec3(0.06, 0.16, 0.20)) * rim * (0.65 + 0.7 * facet);
        glFragColor = vec4(diveEdge(col, suv, -waterView.z), 1.0);
        return;
    }
    // The water on land from inside it: the camera in a falling column, or
    // under a pond. Its faces' normals point out of the water, away from the
    // camera there, and taken as they were the face became a perfect mirror
    // (Schlick at a negative cosine) of rays that ran along it, smeared into
    // stripes from edge to edge. From inside the world outside shows through,
    // tinted by the water on the way to the face and wavered by its streaks,
    // and only at a grazing angle does the face shine with the water's own
    // light. (by the triangle's own side: the normal is smooth over the bend
    // at the top and can point away on a face seen from in front)
    if ((kOpenSea ? 0 : uIsland) != 0) {
        vec3 side = cross(dFdx(P), dFdy(P));
        if (dot(side, faceN) < 0.0)
            side = -side;
        if (dot(side, V) < 0.0) {
            // (bent less where it lies close behind the face: at the foot of a
            // fall the bent look went past its edge, to the bare sky, a thin
            // bright line along it)
            float behind = length(viewPos(suv, texture(uDepth, suv).r) - waterView);
            vec2 bend = (N.xz - faceN.xz) * 0.024 * smoothstep(0.0, 4.0, behind);
            vec2 iuv = clamp(suv - bend, vec2(0.002), vec2(0.998));
            if (texture(uDepth, iuv).r < gl_FragCoord.z)
                iuv = suv;
            vec3 outside = uSkyOnly != 0 ? skyEnv(-V) : texture(uRefraction, iuv).rgb;
            // (a fall farther off is seen from the pond under it: as teal
            // there as the side of it seen from outside right beside)
            float deep = 1.2 + min(dist, 16.0) * 0.55 + 2.5 * fall * smoothstep(3.0, 7.0, dist);
            vec3 through = exp(-deep * vec3(0.55, 0.13, 0.20));
            vec3 own = vec3(0.003, 0.020, 0.017) *
                       (uLightColor * clamp(uLightDir.y * 2.0, 0.0, 1.0) *
                            mix(0.55, 1.0, waterShadowAt(P)) +
                        uZenith * 2.2);
            float graze = pow(1.0 - clamp(-dot(N, V), 0.0, 1.0), 4.0);
            vec3 inside = outside * through + own * (1.0 - through);
            glFragColor = vec4(mix(inside, inside * 0.55 + own * 1.6, graze), 1.0);
            return;
        }
    }
    // (on the water on land only the ripples bend the view, not the slope
    // of the face, or the bend over an edge would show what is far away)
    vec2 distort = ((kOpenSea ? 0 : uIsland) != 0 ? N.xz - faceN.xz : N.xz) * 0.03;

    // Refraction: look through the surface at the sea bed. If the bent ray
    // lands on something in front of the water, fall back to the straight one.
    // The bed of still water is bent and shifted by its ripples the more the
    // deeper it lies, so the stones and the moss on it waver as through real
    // water (a block down about twice as much as the sea's).
    vec2 ruv = suv + distort;
    if ((kOpenSea ? 0 : uIsland) != 0) {
        float straight = max(0.0, dot(waterView - viewPos(suv, texture(uDepth, suv).r), upView));
        // (on a fall its streaks waver what is behind it a little, as
        // water does, not as glass)
        ruv = suv + distort * mix(mix(1.2, 2.6, smoothstep(0.3, 3.0, straight)), 0.8, fall);
    }
    float sceneDepth = texture(uDepth, ruv).r;
    if (sceneDepth < gl_FragCoord.z) {
        ruv = suv;
        sceneDepth = texture(uDepth, suv).r;
    }
    vec3 bedView = viewPos(ruv, sceneDepth);
    float thickness = length(bedView - waterView);
    vec3 refr = texture(uRefraction, ruv).rgb;
    if ((kOpenSea ? 0 : uIsland) != 0 && fall < 0.5) {
        // the sun's light focused into a moving net on the bed of still
        // water, brightest in the shallows and gone a few blocks down
        mat3 viewRot = mat3(uView[0].xyz, uView[1].xyz, uView[2].xyz);
        vec3 bed = (bedView - uView[3].xyz) * viewRot; // back into the world
        float bedDepth = max(0.0, dot(waterView - bedView, uView[1].xyz));
        float sunOn = clamp(uLightDir.y * 2.0, 0.0, 1.0) * smoothstep(0.02, 0.3, uLightColor.g);
        // (a fine net and broad, slow bands of light under it, so the sunlit
        // bed of the shallows shines through the water in bright patches as
        // in the reference picture, not just a faint web)
        float net = pondCaustic(bed.xz * 0.45, uTime * 0.45) * 3.5 +
                    pondCaustic(bed.xz * 0.17 + vec2(3.1, -1.7), uTime * 0.3) * 2.5;
        // (only where the sun reaches the bed: not in the shade of a tree or
        // under a canopy, from #81)
        sunOn *= waterShadowAt(bed + vec3(0.0, 0.15, 0.0)) * smoothstep(0.2, 0.85, vSkyLight);
        refr *= 1.0 + net * sunOn * exp(-bedDepth * 0.12) * smoothstep(0.0, 0.6, bedDepth) *
                          (1.0 - smoothstep(60.0, 120.0, dist));
    }

    // Smooth true vertical depth (guarded against foreground geometry) across
    // a two-ring kernel (~3.5 world units) to soften 5-unit voxel staircase
    // steps along shallow shelves without lateral offset bias.
    float vertDepth = max(0.0, dot(waterView - bedView, upView));
    float smoothVert = vertDepth;
    if ((kOpenSea ? 0 : uIsland) == 0) {
        vec2 stepUv = clamp(vec2(3200.0 / max(dist, 24.0)), vec2(2.5), vec2(16.0)) / uScreen;
        float tSum = vertDepth * 0.24;
        float wSum = 0.24;
        for (int k = 0; k < 8; ++k) {
            vec2 dir = k < 4
                           ? vec2(k == 0 || k == 2 ? 0.5 : -0.5, k < 2 ? 0.5 : -0.5)
                           : (k == 4 ? vec2(1.0, 0.0)
                                     : (k == 5 ? vec2(-1.0, 0.0)
                                               : (k == 6 ? vec2(0.0, 1.0) : vec2(0.0, -1.0))));
            float w = k < 4 ? 0.11 : 0.08;
            vec2 nuv = clamp(ruv + dir * stepUv, vec2(0.002), vec2(0.998));
            float nd = texture(uDepth, nuv).r;
            if (nd >= gl_FragCoord.z) {
                tSum += max(0.0, dot(waterView - viewPos(nuv, nd), upView)) * w;
                wSum += w;
            }
        }
        smoothVert = tSum / wSum;
        shallowMask = 1.0 - smoothstep(14.0, 24.0, smoothVert);
    }
    float coastNoise = (noise(P.xz * 0.14 + vec2(3.1, -1.7)) - 0.5) * 1.4 +
                       (noise(P.xz * 0.36 + vec2(-2.3, 4.9)) - 0.5) * 0.5;
    float smoothShore = max(0.0, smoothVert + coastNoise * 0.55);

    float shadow = waterShadowAt(P) *
                   (uCloudQuality >= 0 ? skyCloudShadow(P, uSunDir, uTime, uOvercast) : 1.0);

    // Sea water both absorbs light, red first, and scatters it off what
    // floats in it: the further the view goes into it, the more of what is
    // seen is that scattered light, a deep blue-green, and the less the sea
    // bed. So the shallows over sand are clear turquoise and the open sea a
    // deep blue in which the bottom is lost after a few blocks, as in a real
    // sea. The water on land keeps the clearer water of a pond.
    float sunUp = clamp(uLightDir.y * 2.0, 0.0, 1.0);
    // A rich sapphire-blue open sea with turquoise shallows; the water on
    // land a clear, muted blue-green, as a pond or a stream.
    vec3 scatterColour = (kOpenSea ? 0 : uIsland) != 0 ? vec3(0.003, 0.020, 0.017) : vec3(0.0020, 0.030, 0.068);
    vec3 scatter = scatterColour * (uLightColor * sunUp * mix(0.55, 1.0, shadow) + uZenith * 2.2);
    float smoothPath = smoothVert / max(V.y, 0.28);
    // The water on land is only a few blocks deep: it takes its colour as
    // if it were deeper, so a shallow pond still looks like water, and a
    // fall (rock right behind it) as a pool about a block deep.
    // (still water dark and hard to see into, as the user asked: its bed
    // shows only in the shallowest edge, and a block or two down it is a
    // deep, dark teal)
    // (a fall is a sheet about a block thick, whatever lies behind it: with
    // the sky or a far hill behind, it was taken as tens of blocks of water
    // and stood as a dark, solid pillar; now it lets what is behind it
    // through, tinted, as falling water does)
    float seenThrough = mix(thickness, min(thickness, 1.8), fall);
    float looksDeep = (kOpenSea ? 0 : uIsland) != 0 ? seenThrough * mix(1.6, 3.2, smoothstep(1.0, 4.0, seenThrough)) + mix(1.0, 2.0, fall)
                                   : mix(thickness, max(0.0, smoothPath + coastNoise * 0.55), 0.72);
    // (the water on land a clear teal-green: the green of its bed shows
    // through it, the blue goes first after the red)
    // (over the shore's sand the sea keeps more of the sand's warmth and
    // takes a little of its blue as well: a soft aquamarine, as the shallows
    // of a sandy beach, not the neon cyan that took all the red first)
    vec3 extinction = (kOpenSea ? 0 : uIsland) != 0 ? vec3(0.55, 0.13, 0.20)
                                   : mix(vec3(0.24, 0.062, 0.042), vec3(0.16, 0.05, 0.056), shallowMask);
    vec3 absorb = exp(-looksDeep * extinction);
    if ((kOpenSea ? 0 : uIsland) == 0)
        refr *= exp(-looksDeep * mix(vec3(0.12, 0.03, 0.0), vec3(0.08, 0.02, 0.01), shallowMask));
    else
        refr *= 0.8; // (a pond's bed is a little dimmer through it than in the open air)
    vec3 body = refr * absorb + scatter * (1.0 - absorb);
    // Under rain clouds the sea loses its sapphire: no sun on it and a grey
    // sky over it turn it a dark slate blue-green, not the clear day's blue
    // under a grey sky.
    if ((kOpenSea ? 0 : uIsland) == 0)
        body = mix(body, vec3(dot(body, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.78, 1.0, 1.08),
                   0.6 * uOvercast);

    if ((kOpenSea ? 0 : uIsland) == 0) {
        // Turquoise subsurface glow through thin sunlit wave crests, plus subtle
        // trough darkening ahead of each coastal breaker for crisp 3D relief.
        float back = pow(max(dot(-V, normalize(uLightDir)), 0.0), 3.0);
        // (only on the coastal rollers: out at sea it lit every swell
        // turquoise, and the open sea is a deep blue)
        float crestLift = max(cH, 0.0) * 1.15 * shallowMask;
        float sss = crestLift * (0.34 + 0.66 * back) * sunUp * mix(0.4, 1.0, shadow);
        body += vec3(0.016, 0.115, 0.135) * uLightColor * sss * (0.35 + 0.65 * (1.0 - absorb.g));
        body *= 1.0 - 0.16 * max(-cH, 0.0) * shallowMask;
    }
    // Sky mapping: what is seen through the water is the sky box along the
    // refracted ray, not the scene drawn behind it, at a set depth.
    bool skyMapped = uSkyOnly != 0 && uUnder == 0;
    if (skyMapped) {
        refr = skyEnv(refract(-V, N, 0.75));
        absorb = exp(-((kOpenSea ? 0 : uIsland) != 0 ? 1.5 : 5.0) * extinction);
        body = refr * absorb + scatter * (1.0 - absorb);
        thickness = 1.0;
    }
    // A wave's trough can tip a grazing reflection just under the horizon,
    // where it would dive into the bed and punch a hole of bright sky in the
    // mirror: such a ray is bounced back up off the water (from #81).
    vec3 Rworld = reflect(-V, N);
    if (((kOpenSea ? 0 : uIsland) == 0 || fall < 0.5) && Rworld.y < 0.02)
        Rworld = normalize(vec3(Rworld.x, max(-Rworld.y * 0.35, 0.02), Rworld.z));
    // Which way the reflection is looked up. By rays (REFLECT_RAYS) the open
    // sea has no mirrored picture, and looks everything up along it: with the
    // ripples' whole slope the shore came apart into specks and the clouds
    // into hard, flickering scraps, where the picture is only pushed about a
    // little; so the ripples turn it by a part of their slope, less the
    // farther off, where a pixel holds many of them and one ray sees one. The
    // clouds need it calmer than the shore, which may well waver.
    vec3 Rsky = Rworld;
    vec3 Rmirror = Rworld;
    bool pictured = uPlanarOn != 0;
#ifdef REFLECT_RAYS
    if ((kOpenSea ? 0 : uIsland) == 0) {
        Rsky = calmMirror(V, N, clamp(2.0 / dist, 0.03, 0.2));
        Rmirror = calmMirror(V, N, clamp(10.0 / dist, 0.03, 0.2));
        pictured = false;
    }
#endif

    // Reflection: for the open sea, softly ripple-filtered planar reflection
    // blended smoothly into skyRefl near distorted screen borders (preventing
    // clamped-edge streaks), then enhanced with near-field SSR. For ponds and
    // streams on land, crisp full sky/cloud/aurora reflections under open sky
    // (or shaded canopy colour under trees) plus multi-ray soft SSR of banks.
    vec3 refl;
    vec3 skyFrom = skyMirrored(uCamPos, P.y);
    if (skyMapped) {
        refl = skyEnv(Rworld); // the sky box along the mirrored ray (no mirrored view drawn)
    } else if ((kOpenSea ? 0 : uIsland) == 0 && !pictured) {
        // (Water Reflections Off: nothing mirrored, the sky alone)
        refl = skyDomeColor(skyFrom, Rsky, uHorizon, uZenith, uSunDir, uMoonDir, uSunColor, uDay,
                            uDusk, uTime, uOvercast, uCloudQuality);
    } else if ((kOpenSea ? 0 : uIsland) == 0) {
        vec2 puv = suv + distort * 1.35;
        // (only where the waves push the lookup off the screen: blended by
        // nearness to the edge, a frame of sky ran round the whole picture
        // in the top view, where the mirror and the sky differ most)
        vec2 off = max(-puv, puv - 1.0);
        float planarOk = 1.0 - smoothstep(0.0, 0.03, max(off.x, off.y));
        vec2 pClamp = clamp(puv, vec2(0.002), vec2(0.998));
        float vSpread = clamp(length(N.xz) * 0.014 + 0.0018, 0.0015, 0.010);
        vec3 planar = texture(uReflection, pClamp).rgb * 0.50 +
                      texture(uReflection, clamp(pClamp + vec2(0.0, vSpread), vec2(0.002), vec2(0.998))).rgb * 0.25 +
                      texture(uReflection, clamp(pClamp - vec2(0.0, vSpread), vec2(0.002), vec2(0.998))).rgb * 0.25;
        // (the sky, clouds and all, only where the mirrored view runs out:
        // worked out for every pixel of the sea it cost a quarter of the
        // frame and was thrown away)
        refl = planar;
        if (planarOk < 0.999)
            refl = mix(skyDomeColor(skyFrom, Rworld, uHorizon, uZenith, uSunDir, uMoonDir,
                                    uSunColor, uDay, uDusk, uTime, uOvercast, uCloudQuality),
                       planar, planarOk);
    } else {
        refl = skyDomeColor(skyFrom, Rworld, uHorizon, uZenith, uSunDir, uMoonDir, uSunColor, uDay,
                            uDusk, uTime, uOvercast, uCloudQuality);
        // (under a crown, where little sky reaches, what a pond mirrors
        // where nothing is found is the dark of the leaves, not bright sky)
        refl = mix(vec3(0.010, 0.020, 0.022) * (0.25 + 0.75 * clamp(uLightDir.y * 2.0, 0.0, 1.0)) +
                       uZenith * 0.04,
                   refl, smoothstep(0.45, 0.96, vSkyLight));
    }
#ifdef REFLECT_RAYS
    // (the stars are in the mirrored picture alone, drawn by night)
    if ((kOpenSea ? 0 : uIsland) == 0 && uPlanarOn != 0) {
        vec3 planar = texture(uReflection, clamp(suv + distort * 1.35, vec2(0.002), vec2(0.998))).rgb;
        refl = mix(refl, planar, smoothstep(0.0, 0.6, uNight));
    }
#endif
    if (uSsrOn != 0) {
        mat3 viewRot = mat3(uView[0].xyz, uView[1].xyz, uView[2].xyz);
        vec3 plane = (kOpenSea ? 0 : uIsland) != 0 ? faceN : vec3(0.0, 1.0, 0.0);
        vec4 hit = traceReflection(waterView, viewRot * Rmirror, viewRot * plane);
        if ((kOpenSea ? 0 : uIsland) != 0 && fall < 0.5) {
            // On still water three more rays, their normals turned a little
            // each way, so where a tree's reflection ends it fades into the
            // mirrored sky over a soft margin.
            vec3 sum = hit.rgb * hit.a;
            float cover = hit.a;
            for (int k = 0; k < 3; ++k) {
                vec3 o = k == 0 ? vec3(0.11, 0.0, -0.05) : (k == 1 ? vec3(-0.09, 0.0, 0.08) : vec3(0.02, 0.0, -0.12));
                vec4 h = traceReflection(waterView, reflect(normalize(waterView), viewRot * normalize(N + o)),
                                         viewRot * plane);
                sum += h.rgb * h.a;
                cover += h.a;
            }
            vec3 found = sum / max(cover, 1e-4);
            cover *= 0.25;
            // (and the sky where they miss is drawn towards the colour of
            // what they did find, a little darker, so no pale streak with a
            // hard edge lies between the mirrored banks)
            refl = mix(refl * 0.72, found, step(0.01, cover) * 0.7);
            hit = vec4(found, smoothstep(0.0, 0.9, cover));
        }
        refl = mix(refl, hit.rgb, hit.a);
    }
    // What water mirrors is a little darker and bluer than the thing itself,
    // and its brightest parts (white clouds, the pale band of the horizon)
    // are held down, so the mirrored sky stays a gentle part of the water
    // as in the reference pictures, not patches of hard white on it.
    float reflLum = dot(refl, vec3(0.2126, 0.7152, 0.0722));
    // (the water on land mirrors it a little greener, a cyan-teal, as a
    // pond does, the sea a little bluer)
    refl = refl * ((kOpenSea ? 0 : uIsland) != 0 ? vec3(0.82, 0.94, 0.9) : vec3(0.84, 0.9, 0.96)) /
           (1.0 + 0.5 * max(reflLum - 0.45, 0.0));
    // (and in a pond the mirrored sky, clouds and all, is a muted grey-cyan,
    // not the sky's own saturated blue, which made the whole pond blue)
    if ((kOpenSea ? 0 : uIsland) != 0)
        refl = mix(refl, vec3(dot(refl, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.9, 1.04, 1.0), 0.5);
    // Fresnel (Schlick): a mirror at grazing angles, clear looking straight down.
    // (the water on land a little more of a mirror at middle angles, so the
    // trees and the sky stand out in a still pond as they do)
    float fresnel = (kOpenSea ? 0 : uIsland) != 0 ? 0.04 + 0.96 * pow(1.0 - max(dot(N, V), 0.0), 3.0)
                                 : 0.02 + 0.98 * pow(1.0 - max(dot(N, V), 0.0), 5.0);
    // (seen from high up, the far sea mirrors only about half of the pale sky
    // over the horizon: its waves, too small to see there, show the camera
    // their fronts, which are clearer; as the mirror it is when calmed
    // (farCalm) it was as pale as the sky and the horizon was lost)
    if ((kOpenSea ? 0 : uIsland) == 0)
        fresnel *= 1.0 - 0.6 * farCalm * skyHigh(uCamPos.y - uWaterLevel);
    fresnel *= 1.0 - 2.4 * fall * (1.0 - fall); // the bend over an edge mirrors less of the sky
    vec3 col = mix(body, refl, fresnel);
    // (all of it the night's, once the dusk has faded: by day and at dusk
    // the sea skips the lookups, and the sunset mirrored in it is not taken
    // for lamplight)
    float nightR = uNight * uNight;
    // (both read the scene: the view under the water and the mirrored view)
    if ((kOpenSea ? 0 : uIsland) == 0 && nightR > 0.0 && !skyMapped) {
        // At night the light of what is lit under the sea (the coral round
        // the sea pickles, crystals, lanterns) spreads in the water on its
        // way up: a faint, soft glow over the water round each lit patch,
        // as the sea bed shows at night in the shader packs. The view under
        // the water blurred at a quarter size (uMurk), only where it is
        // brighter than the sharp view (the light spreading out into the
        // dark round it, never a veil over it).
        // (A glow from blurring the brightest parts only drew square, fuzzy
        // blots, or ghost copies of the pickles' tips, or grain; making the
        // tips brighter turned the far ones into white sparkles.)
        // (tinted as refr is, so where a patch is lit evenly it adds nothing)
        vec3 spread =
            max(texture(uMurk, ruv).rgb * exp(-looksDeep * vec3(0.12, 0.03, 0.0)) - refr, vec3(0.0));
        // (taken by the water on the way up as the view through it is, red
        // first: unfaded it drew red and white blots over the reef)
        col += spread * absorb * 0.6 * nightR * smoothstep(0.5, 5.0, looksDeep) * (1.0 - fresnel);

        // The shore's lights drawn out into long, broken streaks on the dark
        // water, as lamps are mirrored in a sea that moves: the warm part of
        // the mirrored view a little way up the screen, swayed by the waves
        // (only the warm part: the moonlit sky would turn the sea to glow)
        // (none with Water Reflections Off: nothing mirrored, and the
        // mirrored picture neither drawn nor read)
        vec3 streak = vec3(0.0);
        for (int k = 1; k <= 6 && uPlanarOn != 0; ++k) {
            float fk = float(k);
            vec2 su = suv + vec2(distort.x * (1.5 + fk * 0.7), fk * 0.012);
            vec3 rc = texture(uReflection, clamp(su, 0.002, 0.998)).rgb;
            // (lamplight is yellow to orange and bright: a red roof lit by it
            // drew pink blots)
            streak += rc * smoothstep(0.015, 0.12, min(rc.r, rc.g) - rc.b) *
                      smoothstep(0.12, 0.35, rc.g) * (1.0 - fk / 7.0);
        }
        col += streak * vec3(1.0, 0.85, 0.6) * 0.3 * nightR;
        // and the water by the shore a little lighter than the open sea
        col *= 1.0 + 0.15 * nightR * (1.0 - smoothstep(3.0, 40.0, coastSdf));
    }

    // Sun & moon glints: one silky GGX glint where the waves face the light
    // (bloom adds the soft halo) and a broken shimmer path when low over the sea.
    // The sun's glint and path while its square is up (uSunColor is zero
    // once it has set), as bright as the square: the sky draws it brighter
    // than the light it sends as the day fades, and so does the sea. (By
    // how bright the light was, the path turned the moon's silver and all
    // but went out at 18:00, under a sun still on the horizon.)
    float isDay = smoothstep(0.0, 0.02, uSunColor.g);
    vec3 sunLight = uLightColor * mix(1.0, max(1.0, 0.45 / max(uDay, 0.01)), isDay);
    vec3 Ls = normalize(uLightDir);
    vec3 H = normalize(Ls + V);
    float nh = max(dot(N, H), 0.0);
    float low = (kOpenSea ? 0 : uIsland) == 0 ? 1.0 - smoothstep(0.08, 0.45, Ls.y) : 0.0;
    float nl = max(dot(N, Ls), 0.0);
    float rough = mix(0.028, 0.08, smoothstep(14.0, 140.0, dist)) + low * 0.028;
    // Toward the horizon, where a pixel spans many waves, the sun's glint
    // is worked out on the level sea (the waves' mean) with the roughness
    // above standing in for them: one bright, unbroken column under the sun,
    // as in the user's glitter reference, that breaks into flashes nearer
    // in. (On each wave's own slope it was a broken strip of bars.)
    float farSea = (1.0 - smoothstep(0.0, 0.15, V.y)) * isDay * ((kOpenSea ? 0 : uIsland) == 0 ? 1.0 : 0.0);
    // The waves calmed far away still tilt the sea within each pixel: what
    // their slopes lost goes into the roughness, so seen from high up the far
    // sea is no flat mirror with the sun a speck in it but has a wide glint.
    // (not for the column toward the horizon, which keeps its own width)
    if ((kOpenSea ? 0 : uIsland) == 0)
        rough = sqrt(rough * rough + 0.26 * farCalm * farCalm * (1.0 - farSea));
    float nhG = max(dot(normalize(mix(N, vec3(0.0, 1.0, 0.0), farSea)), H), 0.0);
    float spec = (waterGgx(nhG, rough) * mix(0.045, 0.11, isDay) +
                  pow(nhG, mix(68.0, 38.0, low)) * mix(0.12, 0.2, isDay)) * nl;
    // (the sun's smooth glint fades toward the camera, to a tenth of it
    // close by: near, the sea is the separate flashes of the glitter below,
    // on dark water, as in the user's glitter reference, and only far off,
    // where they are too small to see one by one, do they add up to a glow)
    if ((kOpenSea ? 0 : uIsland) == 0)
        spec *= mix(1.0, mix(0.1, 1.0, smoothstep(10.0, 200.0, dist)), isDay);
    // Looking toward a sun that is not high, the open sea round its path
    // is a deep, clean blue, much darker than the sky, so the path and its
    // flashes stand out on it as in the user's glitter reference (the sky
    // mirrored there left it a light, milky grey that the flashes were lost
    // on). Bluer by day, keeping its colour toward sunset; not under clouds.
    // (only where the bed is lost in the water: the shallows over a reef or
    // sand, where it shows through, keep their colour)
    float pathSide = smoothstep(0.3, 0.9, -dot(V, Ls)) * (1.0 - smoothstep(0.45, 0.75, Ls.y)) * isDay *
                     (1.0 - uOvercast) * ((kOpenSea ? 0 : uIsland) == 0 ? 1.0 : 0.0) * (1.0 - smoothstep(0.35, 0.75, absorb.g));
    vec3 darkSea = mix(vec3(1.0), mix(vec3(1.0), vec3(0.25, 0.52, 1.0), 1.0 - 0.7 * low) * 0.2, pathSide);
    col *= darkSea;
    vec3 warmPath = vec3(0.0);
    if (low > 0.001) {
        vec2 sp1 = mat2(0.84, 0.54, -0.54, 0.84) * (P.xz * 1.6) + vec2(uTime * 0.9, -uTime * 0.6);
        vec2 sp2 = mat2(-0.46, 0.89, -0.89, -0.46) * (P.xz * 2.9) + vec2(-uTime * 1.1, uTime * 0.8);
        vec2 micro = (noiseSlope(sp1) * 0.10 + noiseSlope(sp2) * 0.07) * (1.0 - smoothstep(150.0, 450.0, dist));
        float nhSpark = max(dot(normalize(vec3(N.x - micro.x, N.y, N.z - micro.y)), H), 0.0);
        float band = pow(nh, 9.0); // the width of the path
        // (no glitter on sheltered water, which has no such chop)
        // (by day only a twentieth of it close by, with the band below:
        // near, the sun path is the glitter's flashes on dark water)
        float nearPath = mix(1.0, mix(0.05, 1.0, smoothstep(10.0, 300.0, dist)), isDay);
        spec += pow(nhSpark, 220.0) * mix(3.8, 7.0, isDay) * band * low * (1.0 - seaCalm) * nearPath;
        float sunSide = pow(max(dot(Rworld, Ls), 0.0), 5.0);
        // Golden-amber sun path at sunrise/sunset; cool silver-blue moon path at night.
        vec3 pathTint = mix(vec3(0.68, 0.82, 1.0), vec3(1.0, 0.60, 0.30), isDay);
        // (the wide warm sheen a fifth as strong while the sun is still up:
        // it laid a milky veil over the whole sea toward it)
        warmPath = sunLight * pathTint *
                   (sunSide * mix(0.9, 0.2, isDay * (1.0 - low)) + band * 0.6 * nearPath) * low;
    }
    // (hardly any on the bend over an edge and down a fall, where the
    // midday sun would make a white band across the water)
    float glints = (kOpenSea ? 0 : uIsland) != 0 ? mix(0.1, 1.0, smoothstep(0.93, 0.995, faceN.y)) : 1.0;
    vec3 glintColour = sunLight *
                       mix(vec3(0.76, 0.88, 1.0),
                           mix(vec3(1.0, 0.93, 0.82), vec3(1.0, 0.78, 0.50), low), isDay);
    // (on sheltered water the glint follows the Fresnel term, as calm water
    // does: looked at steeply from above it reflects only a few percent of
    // the sun, and the bright floor turned a sunny channel milky white)
    float specFloor = (kOpenSea ? 0 : uIsland) == 0 ? mix(0.15 + fresnel, 0.06 + fresnel, seaCalm) : (0.15 + fresnel);
    vec3 glint = glintColour * spec * shadow * specFloor * glints;
    // (a soft shoulder, so even the brightest of it stays a warm glow and
    // does not clip to a hard white)
    glint /= 1.0 + 0.45 * glint;
    // (and the column toward the horizon six times as bright, after the
    // shoulder: the brightest part of the sea, where the flashes merge)
    glint *= mix(1.0, 6.0, farSea);
    // The same guide reflected by the local wave normal. Only the side
    // of the water facing the light receives its highlight.
    if (uGuideColor.r > 0.0) {
        vec3 toGuide = uGuidePos - P;
        float r2 = dot(toGuide, toGuide);
        if (r2 < 900.0 && dot(toGuide, N) > 0.0) {
            float alignment = max(dot(Rworld, toGuide * inversesqrt(max(r2, 0.0001))), 0.0);
            float edge = 1.0 - r2 / 900.0;
            col += uGuideColor * edge * edge * (0.055 + 1.6 * pow(alignment, 48.0));
        }
    }
    col += glint + warmPath * darkSea * shadow * specFloor * glints;


    // Glitter: the flashes of the sun on the small waves, as in the user's
    // glitter reference: short bars, crescents and flakes along the ripples
    // that face the sun, many and merged toward the horizon, few and
    // scattered on dark water close by. Two layers of ripples (noise, so
    // there is nothing to load) drift different ways and tilt the water,
    // and near the camera a finer, faster chop tilts it once more, so a
    // glint breaks into grains; where a facet meets the half vector it is a
    // tiny, sharp highlight as bright as a light (HDR, so the bloom rings
    // it) over a faint glow, weighted by Fresnel. (A wide, soft glint was
    // half the light before: it lit whole ripples a matte white that, with
    // the sun high, looked like patches of foam, not like the sun.) Only on
    // the big waves'
    // slopes that face the sun (onWave), so they gather on the crests and
    // thin out fast away from the path, with the troughs between dark.
    // The ripples are long across the view and much longer along it: seen
    // this low, the sea along the view is squeezed into a few pixels, and
    // finer ripples broke into single-pixel dots and moire (salt). Two
    // fields fixed to the world, one stretched along x and one along z, are
    // blended by how the view runs over the water, so the flashes stay put
    // on the sea as the camera moves and turns (a field turned with the view
    // turned about the world's origin, and far from it slid across the
    // sea). They grow with the distance an octave at a time, blended. Specular
    // anti-aliasing: the lobes widen (and dim) as far as the ripples' slope
    // and the wave normal change across a pixel, and the sharp highlight has
    // no threshold, so an edge is never a hard white step; kept light so
    // the peaks stay bright. (Only where it can flash: further from the
    // half vector, in shadow, in the rain, down a fall or with no glint,
    // nothing is worked out.)
    vec2 dPx = dFdx(P.xz); // (derivatives out here: inside the branch they
    vec2 dPy = dFdy(P.xz); // are undefined)
    vec3 dN = fwidth(N);
    float glitterOn = shadow * glints * (1.0 - uOvercast) * (1.0 - fall);
    if (nh > 0.86 && glitterOn > 0.001) {
        float lod = log2(max(dist, 6.0) / 6.0);
        // (how much the view runs along x over the water, for the blend)
        float alongX = V.x * V.x / max(V.x * V.x + V.z * V.z, 1e-6);
        const vec2 stretch = vec2(0.3, 0.08); // (across, along the view)
        vec2 drift = vec2(uTime * 0.12, -uTime * 0.35);
        mat2 r1 = mat2(0.94, 0.34, -0.34, 0.94);
        mat2 r2 = mat2(0.94, -0.34, 0.34, 0.94);
        vec2 micro = vec2(0.0);
        float px = 0.0;
        for (int b = 0; b < 2; ++b) {
            // (b = 0 for a view along x: across it is z; b = 1 along z)
            float w = b == 0 ? alongX : 1.0 - alongX;
            if (w < 0.01)
                continue;
            vec2 side = b == 0 ? vec2(0.0, 1.0) : vec2(1.0, 0.0);
            vec2 fwd = b == 0 ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
            mat2 toRipple = mat2(side.x * stretch.x, fwd.x * stretch.y, side.y * stretch.x, fwd.y * stretch.y);
            vec2 pp = toRipple * P.xz;
            vec2 g = vec2(0.0);
            for (int k = 0; k < 2; ++k) {
                vec2 q = pp * (2.0 * exp2(-floor(lod) - float(k)));
                vec2 m = noiseGrad(r1 * q + drift) * 0.16 + noiseGrad(r2 * q * 1.7 - drift * 1.7) * 0.1;
                g += m * (k == 0 ? 1.0 - fract(lod) : fract(lod));
            }
            micro += (side * (g.x * stretch.x) + fwd * (g.y * stretch.y)) * w;
            px += max(length(toRipple * dPx), length(toRipple * dPy)) * w;
        }
        // (two fields half and half are smoother than one: back to the
        // slope of one)
        micro /= sqrt(alongX * alongX + (1.0 - alongX) * (1.0 - alongX));
        float nearG = smoothstep(10.0, 150.0, dist);
        micro *= mix(1.5, 1.0, nearG);
        // (the finer chop, half a block across, only near the camera:
        // further off it is smaller than a pixel and would only flicker, so
        // it is not worked out there at all)
        float fine = 0.0;
        if (dist < 160.0) {
            vec2 fq = P.xz * 1.9;
            fine = 0.07 * (1.0 - smoothstep(40.0, 160.0, dist));
            micro += (noiseGrad(fq + vec2(uTime * 0.7, uTime * 0.4)) +
                      noiseGrad(mat2(0.6, -0.8, 0.8, 0.6) * fq * 1.6 - uTime * 0.9)) *
                     fine;
        }
        vec3 Nd = normalize(vec3(N.x - micro.x, N.y, N.z - micro.y));
        float c = max(dot(Nd, H), 0.0);
        // How far the ripples' slope swings across this pixel: the pixel's
        // size in ripples times how fast the slope turns (Toksvig: an
        // exponent n spread by a variance v becomes n / (1 + n v), and as
        // much dimmer, so the light it sends stays the same).
        // (blended between the two octaves as they are: by the first alone it
        // halved from one octave to the next, a step across the glint far out)
        px *= 2.0 * exp2(-floor(lod)) * mix(1.0, 0.5, fract(lod));
        // (and a little for the finer chop's across the pixel's narrow
        // side, so a glint thinner than a pixel does not come and go as the
        // camera turns; counted in full, across the long side too, it
        // spread the near flashes into soft, milky patches)
        float fpx = fine * 1.9 * 2.6 * 0.3 * min(min(length(dPx), length(dPy)), 1.0);
        float v = px * px * 3.0 + 0.3 * dot(dN, dN) + fpx * fpx;
        float nSoft = 1200.0 / (1.0 + 1200.0 * v);
        // (near the camera a sharper highlight still: there a pixel is a
        // small piece of water, and each facet's flash is a point, not a
        // spot)
        float nMax = mix(40000.0, 10000.0, nearG);
        float nSharp = nMax / (1.0 + nMax * v);
        float F = 0.02 + 0.98 * pow(1.0 - max(dot(Nd, V), 0.0), 5.0);
        // (only faint under the moon; dimmer on sheltered water and on the
        // island's, and fading as the clouds close over the sun)
        float fade = ((kOpenSea ? 0 : uIsland) == 0 ? 1.0 - 0.5 * seaCalm : 0.3) * (1.0 - uOvercast);
        float onWave = pow(nh, 120.0);
        float soft = pow(c, nSoft) * 0.05 * nSoft / 1200.0 * mix(0.5, 1.0, nearG);
        // (near the camera the flashes dimmer and the glow round them
        // fainter, so only their cores are as bright as a light: at full
        // strength the whole of every facet near the half vector went white
        // and the flashes ran together into lumpy white clusters that, with
        // the morning sun, looked like spray; and a little of the sun's
        // warmth in them there, so a near flash is the sun, not a white
        // fleck)
        float sharp = pow(c, nSharp) * 600.0 * nSharp / 10000.0 * mix(0.3, 1.0, nearG);
        vec3 flash = glintColour * mix(vec3(1.0, 0.9, 0.74), vec3(1.0), nearG);
        col += flash * F * (soft + sharp) * mix(0.03, 1.0, isDay) * onWave * fade *
               smoothstep(0.86, 0.88, nh) * glitterOn;
    }

    // Porous lacy shore swash (surging in and draining back in lockstep with
    // each incoming coastal roller instead of vanishing at the boundary),
    // breaking coastal rollers, and gusty wind whitecaps out at sea.
    float lace = foamLace(P.xz, uTime);
    // (on the water on land only a faint line, or the bank wore a white rim)
    float edgeFoam = (kOpenSea ? 0 : uIsland) == 0 ? 1.0 : 0.12 * (1.0 - fall);
    float hit = smoothstep(0.08, 0.85, cH) * shallowMask;
    float backwash = cWake * shallowMask;
    float swash = max(hit, backwash * 0.80);
    // (in a sheltered channel or bay only a thin line of froth at the edge:
    // the lace over all the shallows there turned a calm channel white)
    float lipReach = (kOpenSea ? 0 : uIsland) == 0 ? mix(0.25, mix(0.60, 1.85, swash), coastOpen) : 0.65;
    float webReach =
        (kOpenSea ? 0 : uIsland) == 0 ? mix(0.35, mix(1.90, 4.60, max(backwash, hit * 0.70)), coastOpen) : 2.20;
    float shoreLip = (1.0 - smoothstep(0.0, lipReach, smoothShore)) *
                     smoothstep(mix(0.28, 0.08, hit), mix(0.62, 0.40, hit), lace) *
                     (0.66 + 0.34 * hit);
    float shoreWeb = (1.0 - smoothstep(0.0, webReach, smoothShore)) *
                     smoothstep(0.36, 0.78, lace) * (0.52 + 0.46 * swash);
    float edge = max(shoreLip, shoreWeb) * edgeFoam;

    // (no white on the water on land: the falls' threads of foam and the
    // froth where they land looked painted on, so the user had them taken
    // off; the water where a fall lands only ripples harder and faster)

    // Breaking coastal rollers: build smoothly from offshore swells into foamy
    // breakers and carry all the way into the shore impact swash without fading out.
    float surf = 0.0;
    if ((kOpenSea ? 0 : uIsland) == 0 && cEnv > 0.001 && shallowMask > 0.001) {
        float breakAmp = (1.0 - smoothstep(10.0, 28.0, coastSdf)) * shallowMask;
        float surfCrest = cCrest * smoothstep(0.18, 0.56, lace) * 0.95;
        float surfWake = cWake * smoothstep(0.36, 0.78, lace) * 0.58;
        surf = max(surfCrest, surfWake) * breakAmp;
    }

    float gust = noise(P.xz * 0.011 + vec2(uTime * 0.021, uTime * 0.013)) * 0.65 +
                 noise(P.xz * 0.037 - vec2(uTime * 0.017, -uTime * 0.029)) * 0.35;
    gust = mix(smoothstep(0.44, 0.72, gust), 1.0, uRain * 0.6);
    float breaking = smoothstep(0.38, 0.68, noise(P.xz * 0.13 + vec2(uTime * 0.06, -uTime * 0.04)));
    float crest = smoothstep(0.60, 0.96, disp.y) * vWave * 0.55 * gust * breaking *
                  smoothstep(0.32, 0.74, lace);
    // A thin, broken ring of froth where the sea laps round something
    // standing up out of it (a trestle's post): water within half a unit
    // (across the surface) of something that stands out of it right there,
    // found on screen a little above and to the sides. A shallow shelf that
    // stays under water does not count. Faint and patchy, moving with the
    // water, not a solid white collar.
    float contact = 0.0;
    if ((kOpenSea ? 0 : uIsland) == 0 && dist < 140.0) {
        // half a unit in pixels at this distance
        float reach = clamp(0.5 * uProj[1][1] * 0.5 * uScreen.y / max(-waterView.z, 1.0), 2.0, 28.0);
        float nearest = 9.0;
        for (int k = 0; k < 10; ++k) {
            float a = 3.14159 * (0.1 + 0.8 * float(k - (k / 5) * 5) / 4.0);
            float r = reach * (k < 5 ? 1.0 : 0.5);
            vec2 nuv = clamp(suv + vec2(cos(a), sin(a)) * r / uScreen, vec2(0.002), vec2(0.998));
            float nd = texture(uDepth, nuv).r;
            if (nd >= gl_FragCoord.z)
                continue; // behind the water: not standing out of it
            vec3 q = viewPos(nuv, nd) - waterView;
            float above = dot(q, upView);
            vec3 across = q - upView * above;
            if (above > -0.1 && above < 3.0)
                nearest = min(nearest, length(across));
        }
        float lap = 1.0 - smoothstep(0.08, 0.5 + 0.2 * lace, nearest);
        if (lap > 0.0) {
            float bits = smoothstep(0.3, 0.7, foamLace(P.xz * 2.3 + vec2(uTime * 0.4, -uTime * 0.3), uTime));
            contact = lap * bits * 0.32 * (1.0 - smoothstep(60.0, 140.0, dist));
        }
    }
    float foam = clamp(max(max(max(edge, surf), crest), contact), 0.0, 0.94);
    // (kept under the bloom's threshold: white foam is not a light, and in
    // the midday sun it bled a glow over the sleepers above it)
    vec3 foamLight =
        min(uLightColor * max(uLightDir.y, 0.0) * shadow + uZenith * 1.5 + uHorizon * 0.3, vec3(0.85));
    // Thin lacy foam picks up a subtle turquoise tint; thick breaking lips stay crisp white.
    vec3 foamTint = mix(vec3(0.76, 0.92, 0.96), vec3(0.98, 0.99, 1.0), foam);
    col = mix(col, foamLight * foamTint * 0.94, foam * 0.88);

    // (a pond a little muted overall, a soft teal-green as in the reference
    // picture rather than a saturated blue)
    if ((kOpenSea ? 0 : uIsland) != 0)
        col = mix(col, vec3(dot(col, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.94, 1.04, 1.0), 0.22);
    // Fade in over the first few centimetres so the shore line is soft.
    col = mix(refr, col, smoothstep(0.0, 0.25, thickness));

    // Aerial perspective matched seamlessly to the land and sky behind it.
    col = aerialFog(col, uCamPos, P, uWaterLevel, uFogDensity, uHorizon, uSunDir, uSunColor, uDusk,
                    uOvercast);
    glFragColor = vec4(diveEdge(col, suv, -waterView.z), 1.0);
}

// the colour to both pictures, as OpenGL's gl_FragColor
void main()
{
    glMain();
    glFragMaterial = glFragColor;
}
