#version 450
// Made by SeaGlsl::port() (src/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    vec2 uMapCenter;
    float uMapSize;
    mat4 uLightMatrix;
    int uShadowsOn;
    mat4 uFarMatrix;
    int uFarOn;
    mat4 uInvViewProj;
    vec3 uCamPos;
    vec3 uLightDir;
    vec3 uLightColor;
    float uWaterLevel;
    float uTime;
    int uHeadOn;
    vec3 uHeadPos;
    vec3 uHeadDir;
    int uSteps;
};
layout(set = 0, binding = 1) uniform sampler2D uDepth;
layout(set = 0, binding = 2) uniform sampler2D uShaftNear;
layout(set = 0, binding = 3) uniform sampler2D uShaftFar;
layout(set = 0, binding = 4) uniform sampler2DShadow uShadowMap;
layout(set = 0, binding = 5) uniform sampler2DShadow uFarShadowMap;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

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
// shorter than `shortest` are left out (the caustics deep down, which the
// finest ones cannot focus). The water's surface and the caustics on the
// sea bed both use these, so the light below comes from the waves above.
// (The bends change over minutes: changing in half a minute, as the
// swells' warp does, they carried every short wave sideways at up to a
// unit a second, the whole caustic net with them.) Its four bends: how
// fast each changes across the sea (along z, x - z, x and x + z) and in
// time, and how far the first two and the last two reach;
// oceanDetailSlopeChange() takes the warp's change along x and z from the
// same numbers.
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

// The same waves (close by, dist 0) at p, with how their slope changes
// along x and z there, for the caustics' curvature: one pass over the
// waves, the change carried along with each wave's push on the shorter
// ones (dq: how the pushed point moves as p moves). gdx is the slope's x
// part's change along x and z, gdz its z part's (the slope itself is not
// needed: the caustics take it at s with oceanDetailSlope()). (worked out at p and at
// two points e beside it the waves were summed three times, and far from
// the origin, at x ~ 10^5, e was hardly more than a float's last bit)
void oceanDetailSlopeChange(vec2 p, float t, float shortest, out vec2 gdx, out vec2 gdz)
{
    // the warp (oceanDetailWarp()) and its change: qdx is how q.x changes
    // along x and z, qdz how q.y does
    vec4 w = oceanDetailBends(p, t);
    vec4 fr = kWarpFreq * kWarpReach.xyxy;
    vec2 q = oceanDetailWarp(p, t);
    vec2 qdx = vec2(1.0 - sin(w.y) * fr.y, cos(w.x) * fr.x + sin(w.y) * fr.y);
    vec2 qdz = vec2(cos(w.w) * fr.w - sin(w.z) * fr.z, 1.0 + cos(w.w) * fr.w);
    gdx = vec2(0.0);
    gdz = vec2(0.0);
    for (int i = 0; i < 20; ++i) {
        vec2 dir = kDetailWave[i].xy;
        float freq = kDetailWave[i].z;
        float len = 6.2831853 / freq;
        float lod = clamp((len - shortest) / max(shortest, 1e-3), 0.0, 1.0);
        if (lod <= 0.001)
            break;
        float x = dot(dir, q) * freq + kDetailPhase[i].x - t * kDetailWave[i].w;
        float sx = sin(x);
        float cx = cos(x);
        float ex = exp(sx - 1.0);
        float s1 = ex * cx;
        // the slope's change along x and z: d(e^(sin x - 1) cos x)/dx times x's
        vec2 ds = ex * (cx * cx - sx) * freq * (dir.x * qdx + dir.y * qdz);
        float push = kDetailPush / freq;
        q -= dir * (s1 * push);
        qdx -= ds * (dir.x * push);
        qdz -= ds * (dir.y * push);
        // (the groups are a few hundred units long: taken as even here)
        vec2 a = dir * (kDetailPhase[i].w * lod * oceanDetailGroup(p, dir, kDetailPhase[i].yz, t));
        gdx += ds * a.x;
        gdz += ds * a.y;
    }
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

// How fast the caustics play the waves, as a share of their own pace.
const float kCausticPace = 0.32;

// Coloured caustic multiplier for a point below the surface (mean about 1),
// worked out from the same waves as the surface the camera sees: the
// swells (oceanWaves) and the shorter waves on them (oceanDetailSlope).
// Sunlight through the wavy surface is bent by its slope and lands bunched
// up (bright) or spread out (dim); the brightness on the bed is how much a
// little patch of surface is squeezed on its way down, 1 / |det J|, with
// J = I + lever * curvature and the lever growing with the path the light
// takes under water (Snell: about a quarter of it), softened along each of
// J's two axes by the sun's size, so where two lines cross, J squeezed both
// ways, the light gathers into a bright knot. Past the focus the light from
// either side of a crest overlaps, so the band between its two edges is lit
// as brightly as they are: one band, wider the further past the focus, not
// two thin parallel lines with a dark gap. The light reaching a
// point left the surface a little way off straight up its path, bent there
// by the slope, so the curvature is taken there, one step back along the
// slope, from the slope a little way either side. (with the lever two to
// three times the real one the step jumped between folds past the focus
// and drew jagged dark threads; at about the real one it stays short of
// them.) The irregular waves give an irregular net of bright bands
// round dimmer, rounded cells; deeper down only the longer waves still
// focus (the shorter ones are left out), so the net grows coarser, and the
// sun's own size softens it. soften > 0 blurs it further (the lines are
// finer than a pixel far away).
vec3 causticsRgb(vec3 p, vec3 lightDir, float waterLevel, float t, float soften)
{
    // The net plays the waves at kCausticPace of their pace. (at their own
    // pace it re-formed several times a second, and bright and busy on the
    // sand it drew the eye away from the scenery; at 0.4 it was calm, until
    // the sharper bands and the longer lever where the chop is coarse made
    // it change a quarter faster again. The surface seen from below keeps
    // its own pace, but the two are never side by side.)
    t *= kCausticPace;
    float down = max(waterLevel - p.y, 0.0);
    vec3 lr = refractedLightDir(lightDir);
    vec2 s = p.xz + lr.xz / lr.y * down;

    vec2 swellGrad;
    vec3 swellHess;
    oceanWavesGradHessian(s, t, 0.0, swellGrad, swellHess);

    // The sea overhead is not the same everywhere: in some stretches the
    // chop is fine and the net is fine and sharp, in others only the longer
    // waves focus, into a wider, looser net of softer bands. (one net, of
    // one size and sharpness, over the whole bed read as a pattern laid on
    // it)
    float chop = smoothstep(0.2, 0.8, opticsValueNoise(s * 0.022 + vec2(t * 0.012, 7.1)));
    float focus = smoothstep(0.15, 0.85, opticsValueNoise(s * 0.034 + vec2(-t * 0.016, 2.3)));
    // Waves much shorter than the depth focus well above the bed and only
    // blur it, so they are left out; in the shallows even the short ones
    // focus, and draw a fine net. Where the chop is coarse only the longer
    // waves are left, for cells two to three times as wide. (between 0.75
    // and 1.4 times, every stretch of the bed had cells of much the same
    // size: an even net, like a fishing net laid on the sand)
    float shortest = (0.12 + down * 0.065) * mix(0.6, 2.0, chop);
    // (about the real lever: at two to three times it, every wave folded
    // over past its focus and the net turned into thin wrinkled threads,
    // like crumpled cling film)
    // (and a longer lever where the chop is coarse: the longer waves left
    // there curve less, and with the same lever they hardly focused at all,
    // so the sand round the camera was blank at noon, when the sun's light
    // takes the shortest way down)
    float lever = down / lr.y * 0.25 * mix(1.15, 1.5, focus) * mix(1.0, 1.5, chop);
    // The light reaching p left the surface a little way from straight
    // above it, bent there by the slope: step back to that point. (the
    // curvature straight above drew the net's lines where the waves fold,
    // not where their light lands: winding threads round dented cells,
    // instead of bright lines round rounded ones)
    vec2 src = s - lever * (oceanDetailSlope(s, t, 0.0, shortest) + swellGrad * 0.12);
    vec2 gdx, gdz;
    oceanDetailSlopeChange(src, t, shortest, gdx, gdz);
    vec3 h = vec3(gdx.x, gdz.y, 0.5 * (gdx.y + gdz.x)) +
             swellHess * 0.12; // (the swells' full curvature drew lone long streaks)

    // (the sun's size: small enough that a band that comes to a focus is
    // several times brighter than one that only nearly does, so the bands
    // differ in brightness and, with the cut below, in width. At 0.2 to
    // 0.45 every line came out equally bright and equally wide. Wider where
    // the waves overhead focus less: there the bands are broad and soft.)
    float soft = mix(0.08, 0.2, smoothstep(4.0, 40.0, down)) * mix(1.6, 0.7, focus) + soften;
    // The same light, as if seen through frosted glass: softened over a
    // stretch several times wider, so it shows how much light gathers round
    // a point, not only at it (most where two bands cross, J squeezed both
    // ways). It sets how strongly each band shows, below.
    float wide = soft * 6.0 + 0.4;
    // J's two stretches are 1 + l * (the curvature's two principal values)
    float mid = 0.5 * (h.x + h.y);
    float apart = sqrt(0.25 * (h.x - h.y) * (h.x - h.y) + h.z * h.z);
    vec3 rgb;
    for (int i = 0; i < 3; ++i) {
        // (a little dispersion: red bends least, blue most)
        float l = lever * (0.96 + 0.04 * float(i));
        // (0 past the focus, where the light from both sides of the crest
        // overlaps: with the stretch's size there, |1 + l k|, each band past
        // its focus was drawn as two thin parallel lines round a dark core,
        // like a pipe or a cable. Held under 1.6, where they stretch out.)
        float a1 = clamp(1.0 + l * (mid + apart), 0.0, 1.6);
        float a2 = clamp(1.0 + l * (mid - apart), 0.0, 1.6);
        // (one softened 1 / |det J| for both axes, as before, gave a
        // crossing no more light than a line: an even net of equal threads,
        // like cracks in dry mud)
        float core = (1.0 + soft) * (1.0 + soft) / ((a1 + soft) * (a2 + soft));
        float halo = (1.0 + wide) * (1.0 + wide) / ((a1 + wide) * (a2 + wide));
        // Only the light a band gathers above the even sand is scaled, by how
        // much light gathers round it: more towards the crossings, so a band
        // swells and brightens into each knot and thins out between them;
        // the faint bands that only nearly focus fade to thin threads. The
        // cells are left as they were. (with every band scaled alike every
        // band came out as wide and as white as the next, the crossings no
        // brighter: a net of even white seams, like the joints between
        // paving stones, worst close up at noon)
        rgb[i] = core + max(core - 1.0, 0.0) * (pow(halo / 1.75, 2.5) - 1.0);
    }
    // A soft dark floor with a few bright bands on it: the faint ripples
    // under a quarter of the light are cut, so the cells are darker and
    // only the bands that come near a focus show, the brighter ones wider
    // (a band fades out further from its middle, the brighter it is), the
    // mean kept at about 1 (the 0.75). The bands roll off early instead of
    // clipping: soft glints, not white sparks. Only the knots rise on past
    // it, slowly, and themselves stop at about twice a plain band (the
    // second term, at most 4: with the roll-off alone every crossing
    // stopped at the brightness of a plain band; with an endless tail a
    // sharp knot in the shallows came out hundreds of times as bright as
    // the sand, and the bloom, which reads the light before it is toned
    // down, turned it into a white flare).
    rgb = pow(max(rgb - 0.25, 0.0), vec3(1.2)) / 0.75;
    rgb = rgb * 1.35 / (1.0 + rgb * 0.35) + rgb * 0.03 / (1.0 + rgb * 0.0075);
    float strength = smoothstep(0.0, 1.5, down) * mix(1.0, 0.55, smoothstep(10.0, 60.0, down)) *
                     (1.0 - smoothstep(0.6, 1.4, soften)) *
                     // quieter farther off, under half by about 150 blocks:
                     // there it is the scenery that should catch the eye
                     mix(1.0, 0.45, smoothstep(0.0, 0.45, soften));
    // (patchy, as real caustics are: where the waves overhead happen to
    // line up they focus sharply, elsewhere the net is faint; an even net
    // over the whole bed read as a texture laid on it)
    float patchiness = opticsValueNoise(s * 0.045 + vec2(t * 0.03, -t * 0.02)) * 0.65 +
                  opticsValueNoise(s * 0.13 + vec2(-t * 0.05, t * 0.04) + 5.3) * 0.35;
    // (faint stretches keep six tenths of it: at three quarters the whole
    // bed was the same even net; at less it broke into separate bright
    // patches)
    strength *= mix(0.6, 1.0, smoothstep(0.25, 0.7, patchiness));
    // (0.8 of the computed net: at 1.6 times it the net, bright and moving,
    // was the first thing the eye went to under water, and the scenery
    // behind it was lost; at 1, with one softening for both axes, the lines
    // were a faint, even net like cracks. Never below 0.3, so the cells keep
    // some light.)
    return max(mix(vec3(1.0), rgb, strength * 0.8), vec3(0.3));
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


float sunAt(vec3 p)
{
    if (uShadowsOn == 0)
        return 1.0;
    vec4 sc = uLightMatrix * vec4(p, 1.0);
    vec3 c = sc.xyz / sc.w;
    float edge = max(abs(c.x - 0.5), abs(c.y - 0.5));
    float fine = c.z >= 1.0 ? 1.0 : texture(uShadowMap, vec3(c.xy, c.z - 0.002)).r;
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (uFarOn != 0) {
        vec4 fc = uFarMatrix * vec4(p, 1.0);
        vec3 f = fc.xyz / fc.w;
        float farEdge = max(abs(f.x - 0.5), abs(f.y - 0.5));
        coarse = f.z >= 1.0 ? 1.0 : texture(uFarShadowMap, vec3(f.xy, f.z - 0.003)).r;
        coarse = mix(coarse, 1.0, smoothstep(0.44, 0.5, farEdge));
    }
    return mix(fine, coarse, toCoarse);
}

// waterShaftField(s, depth) from the shaft map: the two depths either
// side, mixed.
float shaftFromMap(vec2 s, float depth)
{
    vec2 uv = (s - uMapCenter) / uMapSize + 0.5;
    vec4 a = texture(uShaftNear, uv);
    vec4 b = texture(uShaftFar, uv);
    if (depth < 6.0)
        return mix(a.x, a.y, clamp((depth - 2.0) / 4.0, 0.0, 1.0));
    if (depth < 11.0)
        return mix(a.y, a.z, (depth - 6.0) / 5.0);
    if (depth < 17.0)
        return mix(a.z, a.w, (depth - 11.0) / 6.0);
    if (depth < 24.0)
        return mix(a.w, b.x, (depth - 17.0) / 7.0);
    if (depth < 32.0)
        return mix(b.x, b.y, (depth - 24.0) / 8.0);
    if (depth < 42.0)
        return mix(b.y, b.z, (depth - 32.0) / 10.0);
    return mix(b.z, b.w, clamp((depth - 42.0) / 13.0, 0.0, 1.0)) * exp(-max(depth - 55.0, 0.0) * 0.017);
}

void main()
{
    float d = texture(uDepth, vUv).r;
    vec4 hit = uInvViewProj * vec4(vUv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec3 ray = hit.xyz / hit.w - uCamPos;
    float dist = d >= 1.0 ? 2000.0 : length(ray);
    vec3 V = normalize(ray);
    float wdist = dist;
    if (V.y > 0.0001)
        wdist = min(dist, (uWaterLevel - uCamPos.y) / V.y);

    vec3 L = normalize(uLightDir);
    vec3 lr = refractedLightDir(L);
    // (a constant loop bound, left early, for drivers that want one)
    const int kMaxSteps = 40;
    // (no clamp(): GLSL 1.20 has none for int, and AMD's compiler says so)
    int steps = uSteps < 1 ? 1 : (uSteps > kMaxSteps ? kMaxSteps : uSteps);
    float maxDist = min(wdist, 145.0);
    // Interleaved gradient noise: a fixed, even dither that hides banding.
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 shafts = vec3(0.0);
    vec3 lamp = vec3(0.0);
    for (int i = 0; i < kMaxSteps; ++i) {
        if (i >= steps)
            break;
        float u = (float(i) + jitter) / float(steps);
        float t = maxDist * mix(u, u * u, 0.55);
        float dt = maxDist * mix(1.0, 2.0 * u, 0.55) / float(steps);
        vec3 p = uCamPos + V * t;
        float depth = uWaterLevel - p.y;
        if (depth < 0.0)
            break;
        vec2 s = p.xz + lr.xz / lr.y * depth;
        // Squared, so the bright beams stand out from the dim water between
        // them (summed along a long view, an even field read as milky fog),
        // but kept from running away where the field peaks just under the
        // surface, which washed the sun's side of the shallows white.
        float beam = shaftFromMap(s, depth);
        beam = beam * beam / (1.0 + 0.12 * beam * beam);
        float surfaceFade = smoothstep(0.0, 3.0, depth);
        // (they reach as far as the water's own haze, so a beam running up
        // to the surface far ahead still shows; cut short at 130 they were
        // all but gone from a still picture, and the roll-off below keeps a
        // long view along the shallows from summing into a milky band)
        float farFade = exp(-t * 0.011) * (1.0 - smoothstep(95.0, 145.0, t));
        shafts += sunAt(p) * beam * surfaceFade * farFade * sunThroughWater(depth, L) *
                  exp(-kFogExtinction * t) * dt;
        if (uHeadOn != 0) {
            // The headlight cone lighting up the water it passes through.
            vec3 toP = p - uHeadPos;
            float hd = length(toP);
            float cone = smoothstep(0.90, 0.985, dot(toP / max(hd, 0.001), uHeadDir));
            lamp += cone * (1.0 - smoothstep(50.0, 95.0, hd)) / (1.0 + hd * hd * 0.004) *
                    exp(-kFogExtinction * t) * dt;
        }
    }
    // Forward-peaked Henyey-Greenstein scattering, strongest towards the sun and surface.
    // (peaked enough that the beams stand out looking up towards the sun while
    // the water to the side stays clear: flatter, at g 0.5, the same light was
    // spread sideways as haze and the beams hardly showed)
    float cosTheta = dot(V, lr);
    float g = 0.58;
    float hg = (1.0 - g * g) / (4.0 * pow(max(1.0 + g * g - 2.0 * g * cosTheta, 0.05), 1.5));
    float upBias = 0.68 + 0.48 * smoothstep(-0.25, 0.55, V.y);
    float phase = (0.16 + 0.84 * hg) * upBias;
    shafts *= uLightColor * phase * 0.028;
    // (with the camera inside one of the bright bundles every ray sums
    // beams the whole way, and the view went milky white for seconds at a
    // time: past 0.12 the sum rolls off, towards about 0.17 at most, so the
    // beams stay beams)
    shafts /= 1.0 + max(dot(shafts, vec3(0.333)) - 0.12, 0.0) * 6.0;
    shafts += lamp * vec3(0.55, 0.52, 0.42) * 0.011;
    glFragColor = vec4(shafts, 1.0);
}
