#version 450
// Made by SeaGlsl::port() (src/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    mat4 glProjectionMatrix;
    mat4 glModelViewMatrix;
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
    float uNight;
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
    vec3 uDeepColor;
    int uSsrOn;
    float uRain;
};
layout(set = 0, binding = 1) uniform sampler2D uCoastSdf;
layout(set = 0, binding = 2) uniform sampler3D uHeightMaps;
layout(set = 0, binding = 3) uniform sampler2D uWaveState;
layout(set = 0, binding = 4) uniform sampler2D uRefraction;
layout(set = 0, binding = 5) uniform sampler2D uDepth;
layout(set = 0, binding = 6) uniform sampler2D uMurk;
layout(set = 0, binding = 7) uniform sampler2D uReflection;
layout(set = 0, binding = 8) uniform sampler2DShadow uShadowMap;
layout(location = 0) in vec4 glVertex;
layout(location = 1) in vec4 glMultiTexCoord0;
layout(location = 0) out vec3 vWorld;
layout(location = 1) out vec2 vBase;
layout(location = 2) out float vWave;
layout(location = 3) out vec3 vFaceNormal;
layout(location = 4) out float vStirred;
layout(location = 5) out float vSkyLight;

float hash2(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}
float hash3(vec3 p)
{
    vec3 p3 = fract(p * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return fract((p3.x + p3.y) * p3.z);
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
    // (in 0..2 pi before sin and cos: their arguments reach ~10^3 out at
    // sea, and NVIDIA's Vulkan works sin of a large x out a little
    // differently, in bands along the sea's rows)
    float ph = mod(k * dot(dir, p) - w * t + phase, 6.2831853);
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
    // (in 0..2 pi before sin and cos: their arguments reach ~10^3 out at
    // sea, and NVIDIA's Vulkan works sin of a large x out a little
    // differently, in bands along the sea's rows)
    float ph = mod(k * dot(dir, p) - w * t + phase, 6.2831853);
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

// mark: the vertex's first extra value (water when below -0.25); p: where
// it is; t: the time. stirred: 0 to 0.4, how stirred up the surface is.
vec3 landWaterMotion(float mark, vec3 p, float t, out float stirred)
{
    stirred = 0.0;
    vec3 d = vec3(0.0);
    if (mark > -0.25)
        return d;
    float v = -mark;
    float kind = floor(v - 0.5 + 0.001); // 1: bobs, 2: sways
    stirred = clamp(v - 0.5 - kind, 0.0, 0.4);
    if (mod(kind, 2.0) > 0.5) {
        float bob = sin(p.x * 0.42 + t * 1.3) * cos(p.z * 0.37 - t * 1.05);
        bob = 0.6 * bob + 0.4 * sin(t * 0.7 + (p.x + p.z) * 0.08);
        float churn = 0.5 + 0.5 * sin(t * 6.0 + p.x * 1.7 + p.z * 1.3);
        d.y = 0.08 * (bob - 1.0) - stirred * 0.2 * churn;
    }
    if (kind > 1.5) {
        d.x = 0.12 * sin(p.z * 0.9 + p.y * 0.7 + t * 3.1);
        d.z = 0.12 * cos(p.x * 0.8 - p.y * 0.6 + t * 2.7);
    }
    return d;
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


float heightLayerLod(int i, vec2 p, float t, float cell)
{
    vec4 a = uLayerA[i];
    vec2 uv = vec2(a.x * p.x + a.y * p.y, a.z * p.x + a.w * p.y) + uLayerB[i].xy;
    float w = t * uLayerB[i].z + uLayerB[i].w;
    float texel = 1.0 / (length(a.xy) * uHeightTexels);
    float lod = max(log2(cell / texel), 0.0);
    return uLayerAmp[i] * (textureLod(uHeightMaps, vec3(uv, w), lod).r - uHeightMean);
}

float waveStateAt(vec2 p)
{
    vec2 uv = (p - uWaveGrid.xy) * uWaveGrid.z;
    if (uv.x <= 0.0 || uv.y <= 0.0 || uv.x >= 1.0 || uv.y >= 1.0)
        return 0.0;
    return textureLod(uWaveState, uv, 0.0).r;
}

float waveHeightVertex(vec2 p, float t, float cell)
{
    if (uWaveModel == 1)
        return heightLayerLod(0, p, t, cell) + heightLayerLod(1, p, t, cell) +
               heightLayerLod(2, p, t, cell);
    if (uWaveModel == 2) {
        float e = 0.35 * cell;
        return waveStateAt(p) * 0.4 + (waveStateAt(p + vec2(e, 0.0)) + waveStateAt(p - vec2(e, 0.0)) +
                                       waveStateAt(p + vec2(0.0, e)) + waveStateAt(p - vec2(0.0, e))) * 0.15;
    }
    return 0.0;
}

void main()
{
    vStirred = 0.0;
    vSkyLight = 1.0;
    if (uIsland != 0) {
        vec3 land = glVertex.xyz;
        float stirred;
        land += landWaterMotion(vec4(0.0, 0.0, 0.0, 1.0).x, land, uTime, stirred);
        vStirred = stirred;
        vSkyLight = vec4(0.0, 0.0, 0.0, 1.0).w;
        vBase = land.xz;
        vWave = 0.0;
        vWorld = land;
        vFaceNormal = vec3(0.0, 1.0, 0.0);
        gl_Position = glProjectionMatrix * (glModelViewMatrix * vec4(land, 1.0));
        return;
    }
    vFaceNormal = vec3(0.0, 1.0, 0.0);
    // The modelview matrix holds only the camera here.
    vec3 base = vec3(glVertex.x + uCenter.x, glVertex.y, glVertex.z + uCenter.y);
    float fade = 1.0 - smoothstep(0.55 * uWaveReach, 0.95 * uWaveReach, length(glVertex.xz));
    vec3 disp;
    if (uWaveModel == 0) {
        vec3 normal;
        oceanWaves(base.xz, uTime, 12.0, disp, normal); // four grid cells or longer
    } else
        disp = vec3(0.0, waveHeightVertex(base.xz, uTime, glMultiTexCoord0.x), 0.0);
    vec2 sdfUv = base.xz / 1280.0 + 0.5;
    vec2 coast = textureLod(uCoastSdf, sdfUv, 0.0).rg;
    float sd = coast.r;
    if (sd > -9.0 && sd < 36.0) {
        float cH, cDh, cCrest, cWake, cEnv;
        coastWave(base.xz, sd, coast.g, uTime, cH, cDh, cCrest, cWake, cEnv);
        float du = 1.0 / 256.0;
        vec2 g = vec2(textureLod(uCoastSdf, sdfUv + vec2(du, 0.0), 0.0).r -
                          textureLod(uCoastSdf, sdfUv - vec2(du, 0.0), 0.0).r,
                      textureLod(uCoastSdf, sdfUv + vec2(0.0, du), 0.0).r -
                          textureLod(uCoastSdf, sdfUv - vec2(0.0, du), 0.0).r);
        float gl = length(g);
        vec2 seaDir = gl > 1e-4 ? g / gl : vec2(1.0, 0.0);
        // Lift the rolling coastal crest and pitch its lip gently shoreward.
        disp.y += cH * 0.56;
        disp.xz -= seaDir * (cCrest * 0.45);
    }
    vec3 world = base + disp * fade;
    vBase = base.xz;
    vWave = fade;
    vWorld = world;
    gl_Position = glProjectionMatrix * (glModelViewMatrix * vec4(world, 1.0));
}
