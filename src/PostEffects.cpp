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
#include "MatrixMath.h"
#include "PerfStats.h"
#include "LandWaterMotion.h"
#include "SkyHorizon.h"
#include "UnderwaterOptics.h"
#include "WaterSurface.h"
#include "WorldShape.h"

namespace
{

// ---------------------------------------------------------------------
// Shaders. All of them are GLSL 1.20 so they run on the same
// compatibility context as the rest of the program.
// ---------------------------------------------------------------------

// Full screen triangle pair: the quad is drawn in clip space.
const char *kQuadVertex = R"GLSL(
varying vec2 vUv;
void main()
{
    vUv = gl_Vertex.xy * 0.5 + 0.5;
    gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0);
}
)GLSL";

// Shared noise helpers, pasted in front of the shaders that use them.
const char *kNoise = R"GLSL(
float hash2(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float hash3(vec3 p)
{
    return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453);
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
)GLSL";

const char *kSkyFragment = R"GLSL(
varying vec2 vUv;
uniform mat4 uInvViewProj;
uniform vec3 uSunDir;
uniform vec3 uMoonDir;
uniform vec3 uSunColor;    // zero while the sun is down
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform float uDay;
uniform float uDusk;
uniform float uTime;
uniform float uOvercast;   // rain clouds closing in

void main()
{
    vec2 ndc = vUv * 2.0 - 1.0;
    vec4 nearP = uInvViewProj * vec4(ndc, -1.0, 1.0);
    vec4 farP = uInvViewProj * vec4(ndc, 1.0, 1.0);
    vec3 ray = normalize(farP.xyz / farP.w - nearP.xyz / nearP.w);
    float y = ray.y;

    vec3 col = skyGradient(uHorizon, uZenith, pow(clamp(y, 0.0, 1.0), 0.5), uDusk);
    if (y < 0.0)
        col = uHorizon * mix(1.0, 0.5, clamp(-y * 3.0, 0.0, 1.0));

    // The golden hour: the band of sky along the horizon glows orange on
    // the sun's side and rose to violet on the other (SkyHorizon.h: the fog
    // over the sea and the land takes the same colour at the horizon), and
    // fades upwards over a wide band.
    float band = exp(-max(y, 0.0) * 3.0) * (y < 0.0 ? mix(1.0, 0.4, clamp(-y * 3.0, 0.0, 1.0)) : 1.0);
    col = mix(col, horizonWarm(ray, uSunDir), band * uDusk * 0.9);
    // higher up the golden-hour sky turns a dusky blue (not mauve: the
    // warm band stays low, and the sky above it is blue in the references)
    col = mix(col, vec3(0.05, 0.09, 0.24), (1.0 - band) * uDusk * 0.45);

    // Sun: a square, as in a block game, with a glow round it that is wider
    // and warmer at dusk.
    vec3 east = normalize(cross(vec3(0.0, 1.0, 0.0), uSunDir));
    vec3 north = cross(uSunDir, east);
    float cs = max(dot(ray, uSunDir), 0.0);
    col += uSunColor * pow(cs, 400.0) * 2.0 + sunGlow(ray, uSunDir, uSunColor, uDusk);
    if (cs > 0.99) {
        vec2 q = abs(vec2(dot(ray, east), dot(ray, north)));
        // (low in the sky a warm gold, not a white square: the light it
        // sends has lost its blue on the long way through the air; and
        // dimmer, or every channel clipped to white whatever its colour)
        vec3 disc = vec3(1.0, 0.85 + 0.15 * uDay, 0.5 + 0.5 * uDay) * mix(vec3(1.0), vec3(1.0, 0.62, 0.3), uDusk);
        col += uSunColor * disc * (1.0 - smoothstep(0.034, 0.037, max(q.x, q.y))) * mix(18.0, 4.0, uDusk);
    }

    // Moon: a pale square with darker patches (its seas), a soft halo, and
    // two layers of tinted stars plus a delicate Milky Way band on clear nights.
    float night = 1.0 - uDay;
    vec3 mEast = normalize(cross(vec3(0.0, 1.0, 0.0), uMoonDir));
    vec3 mNorth = cross(uMoonDir, mEast);
    float cm = dot(ray, uMoonDir);
    if (cm > 0.99) {
        vec2 q = vec2(dot(ray, mEast), dot(ray, mNorth));
        float disc = 1.0 - smoothstep(0.030, 0.033, max(abs(q.x), abs(q.y)));
        vec2 pix = floor((q + 0.0315) / 0.063 * 8.0); // its 8 x 8 pixels
        float sea = step(0.62, hash2(pix + 3.0));
        vec3 face = mix(vec3(1.25, 1.3, 1.4), vec3(0.75, 0.8, 0.95), sea);
        col = mix(col, face * (0.35 + 0.65 * night), disc * night);
    }
    col += vec3(0.30, 0.38, 0.60) *
           (pow(max(cm, 0.0), 200.0) * 0.6 + pow(max(cm, 0.0), 12.0) * 0.12) * night;
    float clearNight = night * night * (1.0 - uOvercast * 0.95);
    if (y > 0.0 && clearNight > 0.005) {
        float horizonFade = smoothstep(0.0, 0.16, y);
        // Subtle Milky Way starlight band arching diagonally across clear night skies.
        vec3 galAxis = normalize(vec3(0.52, 0.34, 0.78));
        float galDist = dot(ray, galAxis);
        float galBand = exp(-galDist * galDist * 13.0);
        vec2 galUv = vec2(atan(ray.z, ray.x) * 2.2, ray.y * 5.0);
        float dust = fbm(galUv * 1.4 + vec2(3.7, -1.2));
        float rift = smoothstep(0.38, 0.72, fbm(galUv * 2.8 - vec2(1.4, 2.5)));
        vec3 milky = mix(vec3(0.18, 0.24, 0.42), vec3(0.32, 0.34, 0.48), dust) *
                     galBand * (0.45 + 0.55 * dust) * (1.0 - 0.55 * rift);
        col += milky * 0.055 * clearNight * horizonFade;

        // Primary brighter stars with subtle stellar colour temperature.
        vec3 d1 = ray * 250.0;
        vec3 c1 = floor(d1);
        float h1 = hash3(c1);
        float star1 = step(0.9970, h1) * smoothstep(0.45, 0.08, length(fract(d1) - 0.5));
        float tw1 = 0.62 + 0.38 * sin(uTime * 2.8 + h1 * 400.0);
        vec3 tint1 = mix(vec3(0.76, 0.88, 1.0), vec3(1.0, 0.90, 0.74), fract(h1 * 173.1));
        col += tint1 * (star1 * tw1 * 1.35 * clearNight * horizonFade);

        // Secondary faint pinpoint starfield (denser along the Milky Way band).
        vec3 d2 = ray * 420.0 + vec3(19.3, 7.1, 13.7);
        vec3 c2 = floor(d2);
        float h2 = hash3(c2);
        float star2 = step(0.9965 - 0.0025 * galBand, h2) *
                      smoothstep(0.42, 0.12, length(fract(d2) - 0.5));
        float tw2 = 0.70 + 0.30 * sin(uTime * 3.7 + h2 * 620.0);
        vec3 tint2 = mix(vec3(0.80, 0.88, 1.0), vec3(1.0, 0.94, 0.82), fract(h2 * 91.7));
        col += tint2 * (star2 * tw2 * 0.52 * clearNight * horizonFade);

        // Aurora curtains behind the clouds, away from the moon.
        // (not in the twilight glow after sunset: a green band across the
        // pink sky looked wrong)
        col += skyAurora(ray, uMoonDir, uTime, clearNight * (1.0 - uDusk));
    }

    // Multi-layer volumetric-feel cumulus and high wispy cirrus (SkyHorizon.h).
    col = skyClouds(ray, col, uSunDir, uMoonDir, uSunColor, uZenith, uHorizon, uDay, uDusk, uTime,
                    uOvercast, 1);

    gl_FragColor = vec4(col, 1.0);
}
)GLSL";

// The ocean's eight Gerstner waves live in UnderwaterOptics.h (kOceanWavesGlsl)
// so the water surface and underwater caustics/light shafts stay in lockstep.

// Coastal shoaling wave model shared by kWaterVertex and kWaterFragment so the
// lifted 3D wave ridge, its tilted sunlit normal, breaking foam lip and shore
// impact swash stay in exact lockstep all the way into bays and shore blocks.
const char *kCoastWaveGlsl = R"GLSL(
uniform sampler2D uCoastSdf; // continuous offshore distance (WorldShape::inland)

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
)GLSL";

// The surface is a grid of quads around the camera; the waves move its
// vertices. Further out the grid ends in flat skirts, so the waves fade to
// nothing before they get there.
// The water on land (uIsland) is the faces of its blocks instead, in world
// space, moved as LandWaterMotion.h says.
// With the height maps or the wave equation (uWaveModel, WaterSurface.h)
// the surface only rises and falls, by the height they give, on a finer
// mesh whose cells (gl_MultiTexCoord0.x wide) grow away from the middle.
const char *kWaterVertex = R"GLSL(
uniform vec2 uCenter;      // where the grid is, snapped to its cell size
uniform float uTime;
uniform float uWaveReach;  // half the size of the grid
uniform int uIsland;
varying vec3 vWorld;
varying vec2 vBase;
varying float vWave;
varying vec3 vFaceNormal;
varying float vStirred;    // the water on land: how stirred up it is, 0 to 0.4
varying float vSkyLight;   // how open to the sky it is (1 on the open sea)
void main()
{
    vStirred = 0.0;
    vSkyLight = 1.0;
    if (uIsland != 0) {
        vec3 land = gl_Vertex.xyz;
        float stirred;
        land += landWaterMotion(gl_MultiTexCoord1.x, land, uTime, stirred);
        vStirred = stirred;
        vSkyLight = gl_MultiTexCoord1.w;
        vBase = land.xz;
        vWave = 0.0;
        vWorld = land;
        vFaceNormal = gl_Normal;
        gl_Position = gl_ProjectionMatrix * (gl_ModelViewMatrix * vec4(land, 1.0));
        return;
    }
    vFaceNormal = vec3(0.0, 1.0, 0.0);
    // The modelview matrix holds only the camera here.
    vec3 base = vec3(gl_Vertex.x + uCenter.x, gl_Vertex.y, gl_Vertex.z + uCenter.y);
    float fade = 1.0 - smoothstep(0.55 * uWaveReach, 0.95 * uWaveReach, length(gl_Vertex.xz));
    vec3 disp;
    if (uWaveModel == 0) {
        vec3 normal;
        oceanWaves(base.xz, uTime, 12.0, disp, normal); // four grid cells or longer
    } else
        disp = vec3(0.0, waveHeightVertex(base.xz, uTime, gl_MultiTexCoord0.x), 0.0);
    vec2 sdfUv = base.xz / 1280.0 + 0.5;
    vec2 coast = texture2DLod(uCoastSdf, sdfUv, 0.0).rg;
    float sd = coast.r;
    if (sd > -9.0 && sd < 36.0) {
        float cH, cDh, cCrest, cWake, cEnv;
        coastWave(base.xz, sd, coast.g, uTime, cH, cDh, cCrest, cWake, cEnv);
        float du = 1.0 / 256.0;
        vec2 g = vec2(texture2DLod(uCoastSdf, sdfUv + vec2(du, 0.0), 0.0).r -
                          texture2DLod(uCoastSdf, sdfUv - vec2(du, 0.0), 0.0).r,
                      texture2DLod(uCoastSdf, sdfUv + vec2(0.0, du), 0.0).r -
                          texture2DLod(uCoastSdf, sdfUv - vec2(0.0, du), 0.0).r);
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
    gl_Position = gl_ProjectionMatrix * (gl_ModelViewMatrix * vec4(world, 1.0));
}
)GLSL";

// Screen space reflections: follow the mirrored ray through the depth
// buffer of what is already on screen and take the colour where it lands.
// Used by the water and by wet ground. Everything is in view space.
const char *kSsrGlsl = R"GLSL(
uniform sampler2D uRefraction; // the scene so far
uniform sampler2D uDepth;
uniform mat4 uProj;
uniform mat4 uInvProj;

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
    float d = texture2D(uDepth, uv).r;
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
    for (int i = 0; i < 32; ++i) {
        vec2 uv;
        vec3 scene;
        float behind = behindScene(P, R, t, uv, scene);
        if (behind > 1e8)
            break;
        float thick = (t - prev) * 1.45 + 0.35 + t * 0.025;
        if (behind > 0.0 && behind < thick && dot(scene - P, planeN) > 0.25) {
            // Close in on the surface between the last two steps.
            float lo = prev;
            float hi = t;
            for (int k = 0; k < 6; ++k) {
                float mid = 0.5 * (lo + hi);
                if (behindScene(P, R, mid, uv, scene) > 0.0)
                    hi = mid;
                else
                    lo = mid;
            }
            behindScene(P, R, hi, uv, scene);
            vec2 e = smoothstep(vec2(0.0), vec2(0.09), uv) *
                     (1.0 - smoothstep(vec2(0.91), vec2(1.0), uv));
            // Slightly vertical anisotropic blur (water ripples stretch
            // reflections vertically) guarded against sky/foreground bleed.
            float baseR = min(0.0014 + 0.00024 * hi, 0.016);
            vec2 r = vec2(baseR, baseR * 1.65);
            vec3 centerCol = texture2D(uRefraction, uv).rgb;
            vec3 sum = centerCol * 0.40;
            float wSum = 0.40;
            float zTol = max(3.5, hi * 0.18);
            for (int j = 0; j < 4; ++j) {
                vec2 off = j == 0 ? vec2(r.x, r.y)
                                  : (j == 1 ? vec2(-r.x, -r.y)
                                            : (j == 2 ? vec2(r.x, -r.y) : vec2(-r.x, r.y)));
                vec2 suvTap = clamp(uv + off, vec2(0.001), vec2(0.999));
                float td = texture2D(uDepth, suvTap).r;
                if (td < 0.9999) {
                    vec3 tapP = viewPos(suvTap, td);
                    if (abs(tapP.z - scene.z) < zTol) {
                        sum += texture2D(uRefraction, suvTap).rgb * 0.15;
                        wSum += 0.15;
                    }
                }
            }
            return vec4(sum / wSum, e.x * e.y);
        }
        prev = t;
        t = t * 1.19 + 0.52;
    }
    return vec4(0.0);
}
)GLSL";

// Split into parts passed to glShaderSource() so every raw string literal stays
// well below MSVC's 16,380-byte literal limit (C2026).
const char *kWaterHelpers = R"GLSL(
uniform sampler2D uMurk; // the view under the water, blurred (copyScene)
uniform float uNight;    // 1 once the sky is dark after sunset (SkyState::night)
varying vec3 vWorld;
varying vec2 vBase;
varying float vWave;
varying vec3 vFaceNormal;
varying float vStirred;
varying float vSkyLight;
uniform int uIsland;       // the water on land: no big waves, nothing under it to see from below
uniform sampler2D uReflection;
uniform sampler2DShadow uShadowMap;
uniform mat4 uLightMatrix;
uniform mat4 uView;
uniform int uShadowsOn;
uniform float uShadowTexel;
uniform vec2 uScreen;
uniform vec3 uCamPos;
uniform float uTime;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform vec3 uSunDir;      // for the colour the fog takes (SkyHorizon.h)
uniform vec3 uMoonDir;
uniform vec3 uSunColor;    // zero while the sun is down
uniform float uDay;
uniform float uDusk;
uniform float uOvercast;
uniform float uWaterLevel;
uniform float uFogDensity;
uniform int uUnder;        // the camera is below the surface
uniform vec3 uDeepColor;   // colour of the water around the camera
uniform int uSsrOn;        // screen space reflections (not in the top view)
uniform float uRain;

vec2 noiseSlope(vec2 p)
{
    float e = 0.08;
    float h = noise(p);
    return vec2(noise(p + vec2(e, 0.0)) - h, noise(p + vec2(0.0, e)) - h) / e;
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

// Light focused by the ripples into a moving net on the bed of still water.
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
        s += shadow2D(uShadowMap, vec3(c.xy + o, c.z - 0.0015)).r * 0.25;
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
)GLSL";

const char *kWaterFragment = R"GLSL(
void main()
{
    vec3 P = vWorld;
    vec3 toCam = uCamPos - P;
    float dist = length(toCam);
    vec3 V = toCam / dist;

    vec2 suv = gl_FragCoord.xy / uScreen;
    vec3 waterView = viewPos(suv, gl_FragCoord.z);
    vec3 upView = uView[1].xyz;
    vec2 sdfUv = vBase / 1280.0 + 0.5;
    vec2 coast = uIsland == 0 ? texture2D(uCoastSdf, sdfUv).rg : vec2(100.0, 0.0);
    float coastSdf = coast.r;
    float coastOpen = coast.g; // how much the shore here faces open water
    float seaCalm = uIsland == 0 ? 1.0 - coastOpen : 0.0; // sheltered from the open sea
    float cH = 0.0;
    float cDh = 0.0;
    float cCrest = 0.0;
    float cWake = 0.0;
    float cEnv = 0.0;
    float shallowMask = 0.0;
    if (uIsland == 0 && coastSdf > -9.0 && coastSdf < 36.0) {
        coastWave(vBase, coastSdf, coastOpen, uTime, cH, cDh, cCrest, cWake, cEnv);
        float cVert = max(0.0, dot(waterView - viewPos(suv, texture2D(uDepth, suv).r), upView));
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
    float fall = uIsland != 0 ? 1.0 - smoothstep(0.35, 0.85, faceN.y) : 0.0;
    if (uIsland != 0) {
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
        // on a fall the same ripples run down it
        vec3 across = normalize(vec3(-faceN.z, 0.0, faceN.x) + vec3(1e-4, 0.0, 0.0));
        vec2 s = rippleSlope(vec2(dot(P, across), P.y + uTime * 3.0), uTime) * 2.5;
        vec3 fallRipple = across * s.x + vec3(0.0, s.y, 0.0);
        N = normalize(faceN + mix(flatRipple, fallRipple, fall));
    } else {
        // the fine detail is a little weaker over the height maps, which
        // have their own, and over the wave equation's ripples, which
        // should stand out
        float fine = 1.0;
        if (uWaveModel == 0)
            oceanWaves(vBase, uTime, 0.0, disp, N);
        else {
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
            float du = 1.0 / 256.0;
            vec2 cg = vec2(texture2D(uCoastSdf, sdfUv + vec2(du, 0.0)).r -
                               texture2D(uCoastSdf, sdfUv - vec2(du, 0.0)).r,
                           texture2D(uCoastSdf, sdfUv + vec2(0.0, du)).r -
                               texture2D(uCoastSdf, sdfUv - vec2(0.0, du)).r);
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
    // Calm the waves far away so they do not shimmer.
    N = normalize(mix(N, vec3(0.0, 1.0, 0.0), clamp(dist / 500.0, 0.0, 0.85)));
    // (still water a few blocks off smooths out much sooner, so far away it
    // mirrors the bank in one piece, not torn into pale strips of sky)
    if (uIsland != 0)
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
        if (texture2D(uDepth, ruv).r < gl_FragCoord.z)
            ruv = suv;
        vec3 above = texture2D(uRefraction, ruv).rgb;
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
                        (texture2D(uDepth, u1).r < gl_FragCoord.z ? above : texture2D(uRefraction, u1).rgb) * 0.18 +
                        (texture2D(uDepth, u2).r < gl_FragCoord.z ? above : texture2D(uRefraction, u2).rgb) * 0.18 +
                        (texture2D(uDepth, u3).r < gl_FragCoord.z ? above : texture2D(uRefraction, u3).rgb) * 0.18 +
                        (texture2D(uDepth, u4).r < gl_FragCoord.z ? above : texture2D(uRefraction, u4).rgb) * 0.18;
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
        gl_FragColor = vec4(col, 1.0);
        return;
    }
    // (on the water on land only the ripples bend the view, not the slope
    // of the face, or the bend over an edge would show what is far away)
    vec2 distort = (uIsland != 0 ? N.xz - faceN.xz : N.xz) * 0.03;

    // Refraction: look through the surface at the sea bed. If the bent ray
    // lands on something in front of the water, fall back to the straight one.
    // The bed of still water is bent and shifted by its ripples the more the
    // deeper it lies, so the stones and the moss on it waver as through real
    // water (a block down about twice as much as the sea's).
    vec2 ruv = suv + distort;
    if (uIsland != 0) {
        float straight = max(0.0, dot(waterView - viewPos(suv, texture2D(uDepth, suv).r), upView));
        ruv = suv + distort * mix(1.2, 2.6, smoothstep(0.3, 3.0, straight)) * (1.0 - fall);
    }
    float sceneDepth = texture2D(uDepth, ruv).r;
    if (sceneDepth < gl_FragCoord.z) {
        ruv = suv;
        sceneDepth = texture2D(uDepth, suv).r;
    }
    vec3 bedView = viewPos(ruv, sceneDepth);
    float thickness = length(bedView - waterView);
    vec3 refr = texture2D(uRefraction, ruv).rgb;
    if (uIsland != 0 && fall < 0.5) {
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
    float vertDepth = max(0.0, dot(waterView - viewPos(ruv, sceneDepth), upView));
    float smoothVert = vertDepth;
    if (uIsland == 0) {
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
            float nd = texture2D(uDepth, nuv).r;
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

    float shadow = waterShadowAt(P) * skyCloudShadow(P, uSunDir, uTime, uOvercast);

    // Sea water both absorbs light, red first, and scatters it off what
    // floats in it: the further the view goes into it, the more of what is
    // seen is that scattered light, a deep blue-green, and the less the sea
    // bed. So the shallows over sand are clear turquoise and the open sea a
    // deep blue in which the bottom is lost after a few blocks, as in a real
    // sea. The water on land keeps the clearer water of a pond.
    float sunUp = clamp(uLightDir.y * 2.0, 0.0, 1.0);
    // A rich sapphire-blue open sea with turquoise shallows; the water on
    // land a clear, muted blue-green, as a pond or a stream.
    vec3 scatterColour = uIsland != 0 ? vec3(0.003, 0.020, 0.017) : vec3(0.0020, 0.030, 0.068);
    vec3 scatter = scatterColour * (uLightColor * sunUp * mix(0.55, 1.0, shadow) + uZenith * 2.2);
    float smoothPath = smoothVert / max(V.y, 0.28);
    // The water on land is only a few blocks deep: it takes its colour as
    // if it were deeper, so a shallow pond still looks like water, and a
    // fall (rock right behind it) as a pool about a block deep.
    // (still water dark and hard to see into, as the user asked: its bed
    // shows only in the shallowest edge, and a block or two down it is a
    // deep, dark teal)
    float looksDeep = uIsland != 0 ? thickness * mix(1.6, 3.2, smoothstep(1.0, 4.0, thickness)) + mix(1.0, 3.0, fall)
                                   : mix(thickness, max(0.0, smoothPath + coastNoise * 0.55), 0.72);
    // (the water on land a clear teal-green: the green of its bed shows
    // through it, the blue goes first after the red)
    vec3 extinction = uIsland != 0 ? vec3(0.55, 0.13, 0.20) : vec3(0.24, 0.062, 0.042);
    vec3 absorb = exp(-looksDeep * extinction);
    if (uIsland == 0)
        refr *= exp(-looksDeep * vec3(0.12, 0.03, 0.0));
    else
        refr *= 0.8; // (a pond's bed is a little dimmer through it than in the open air)
    vec3 body = refr * absorb + scatter * (1.0 - absorb);
    // Under rain clouds the sea loses its sapphire: no sun on it and a grey
    // sky over it turn it a dark slate blue-green, not the clear day's blue
    // under a grey sky.
    if (uIsland == 0)
        body = mix(body, vec3(dot(body, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.78, 1.0, 1.08),
                   0.6 * uOvercast);
    if (uIsland == 0) {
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
)GLSL";

// (in two string literals: MSVC takes one of at most 16380 bytes)
const char *kWaterFragmentTail = R"GLSL(
    // A wave's trough can tip a grazing reflection just under the horizon,
    // where it would dive into the bed and punch a hole of bright sky in the
    // mirror: such a ray is bounced back up off the water (from #81).
    vec3 Rworld = reflect(-V, N);
    if ((uIsland == 0 || fall < 0.5) && Rworld.y < 0.02)
        Rworld = normalize(vec3(Rworld.x, max(-Rworld.y * 0.35, 0.02), Rworld.z));

    // Reflection: for the open sea, softly ripple-filtered planar reflection
    // blended smoothly into skyRefl near distorted screen borders (preventing
    // clamped-edge streaks), then enhanced with near-field SSR. For ponds and
    // streams on land, crisp full sky/cloud/aurora reflections under open sky
    // (or shaded canopy colour under trees) plus multi-ray soft SSR of banks.
    vec3 refl;
    if (uIsland == 0) {
        vec2 puv = suv + distort * 1.35;
        // (only where the waves push the lookup off the screen: blended by
        // nearness to the edge, a frame of sky ran round the whole picture
        // in the top view, where the mirror and the sky differ most)
        vec2 off = max(-puv, puv - 1.0);
        float planarOk = 1.0 - smoothstep(0.0, 0.03, max(off.x, off.y));
        vec2 pClamp = clamp(puv, vec2(0.002), vec2(0.998));
        float vSpread = clamp(length(N.xz) * 0.014 + 0.0018, 0.0015, 0.010);
        vec3 planar = texture2D(uReflection, pClamp).rgb * 0.50 +
                      texture2D(uReflection, clamp(pClamp + vec2(0.0, vSpread), vec2(0.002), vec2(0.998))).rgb * 0.25 +
                      texture2D(uReflection, clamp(pClamp - vec2(0.0, vSpread), vec2(0.002), vec2(0.998))).rgb * 0.25;
        // (the sky, clouds and all, only where the mirrored view runs out:
        // worked out for every pixel of the sea it cost a quarter of the
        // frame and was thrown away)
        refl = planar;
        if (planarOk < 0.999)
            refl = mix(skyDomeColor(Rworld, uHorizon, uZenith, uSunDir, uMoonDir, uSunColor, uDay,
                                    uDusk, uTime, uOvercast, 0),
                       planar, planarOk);
    } else {
        refl = skyDomeColor(Rworld, uHorizon, uZenith, uSunDir, uMoonDir, uSunColor, uDay, uDusk,
                            uTime, uOvercast, 0);
        // (under a crown, where little sky reaches, what a pond mirrors
        // where nothing is found is the dark of the leaves, not bright sky)
        refl = mix(vec3(0.010, 0.020, 0.022) * (0.25 + 0.75 * clamp(uLightDir.y * 2.0, 0.0, 1.0)) +
                       uZenith * 0.04,
                   refl, smoothstep(0.45, 0.96, vSkyLight));
    }
    if (uSsrOn != 0) {
        mat3 viewRot = mat3(uView[0].xyz, uView[1].xyz, uView[2].xyz);
        vec3 plane = uIsland != 0 ? faceN : vec3(0.0, 1.0, 0.0);
        vec4 hit = traceReflection(waterView, viewRot * Rworld, viewRot * plane);
        if (uIsland != 0 && fall < 0.5) {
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
    refl = refl * (uIsland != 0 ? vec3(0.82, 0.94, 0.9) : vec3(0.84, 0.9, 0.96)) /
           (1.0 + 0.5 * max(reflLum - 0.45, 0.0));
    // (and in a pond the mirrored sky, clouds and all, is a muted grey-cyan,
    // not the sky's own saturated blue, which made the whole pond blue)
    if (uIsland != 0)
        refl = mix(refl, vec3(dot(refl, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.9, 1.04, 1.0), 0.5);
    // Fresnel (Schlick): a mirror at grazing angles, clear looking straight down.
    // (the water on land a little more of a mirror at middle angles, so the
    // trees and the sky stand out in a still pond as they do)
    float fresnel = uIsland != 0 ? 0.04 + 0.96 * pow(1.0 - max(dot(N, V), 0.0), 3.0)
                                 : 0.02 + 0.98 * pow(1.0 - max(dot(N, V), 0.0), 5.0);
    fresnel *= 1.0 - 2.4 * fall * (1.0 - fall); // the bend over an edge mirrors less of the sky
    vec3 col = mix(body, refl, fresnel);
    // (all of it the night's, once the dusk has faded: by day and at dusk
    // the sea skips the lookups, and the sunset mirrored in it is not taken
    // for lamplight)
    float nightR = uNight * uNight;
    if (uIsland == 0 && nightR > 0.0) {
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
            max(texture2D(uMurk, ruv).rgb * exp(-looksDeep * vec3(0.12, 0.03, 0.0)) - refr, vec3(0.0));
        // (taken by the water on the way up as the view through it is, red
        // first: unfaded it drew red and white blots over the reef)
        col += spread * absorb * 0.6 * nightR * smoothstep(0.5, 5.0, looksDeep) * (1.0 - fresnel);
)GLSL"
                                 R"GLSL(
        // The shore's lights drawn out into long, broken streaks on the dark
        // water, as lamps are mirrored in a sea that moves: the warm part of
        // the mirrored view a little way up the screen, swayed by the waves
        // (only the warm part: the moonlit sky would turn the sea to glow)
        vec3 streak = vec3(0.0);
        for (int k = 1; k <= 6; ++k) {
            float fk = float(k);
            vec2 su = suv + vec2(distort.x * (1.5 + fk * 0.7), fk * 0.012);
            vec3 rc = texture2D(uReflection, clamp(su, 0.002, 0.998)).rgb;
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
    vec3 Ls = normalize(uLightDir);
    vec3 H = normalize(Ls + V);
    float nh = max(dot(N, H), 0.0);
    float low = uIsland == 0 ? 1.0 - smoothstep(0.08, 0.45, Ls.y) : 0.0;
    float nl = max(dot(N, Ls), 0.0);
    float isDay = smoothstep(0.02, 0.25, uSunColor.g);
    float rough = mix(0.028, 0.068, smoothstep(14.0, 140.0, dist)) + low * 0.028;
    float spec = (waterGgx(nh, rough) * mix(0.045, 0.11, isDay) +
                  pow(nh, mix(68.0, 38.0, low)) * mix(0.12, 0.36, isDay)) * nl;
    vec3 warmPath = vec3(0.0);
    if (low > 0.001) {
        vec2 sp1 = mat2(0.84, 0.54, -0.54, 0.84) * (P.xz * 1.6) + vec2(uTime * 0.9, -uTime * 0.6);
        vec2 sp2 = mat2(-0.46, 0.89, -0.89, -0.46) * (P.xz * 2.9) + vec2(-uTime * 1.1, uTime * 0.8);
        vec2 micro = (noiseSlope(sp1) * 0.10 + noiseSlope(sp2) * 0.07) * (1.0 - smoothstep(150.0, 450.0, dist));
        float nhSpark = max(dot(normalize(vec3(N.x - micro.x, N.y, N.z - micro.y)), H), 0.0);
        float band = pow(nh, 9.0); // the width of the path
        // (no glitter on sheltered water, which has no such chop)
        spec += pow(nhSpark, 220.0) * mix(3.8, 7.0, isDay) * band * low * (1.0 - seaCalm);
        float sunSide = pow(max(dot(Rworld, Ls), 0.0), 5.0);
        // Golden-amber sun path at sunrise/sunset; cool silver-blue moon path at night.
        vec3 pathTint = mix(vec3(0.68, 0.82, 1.0), vec3(1.0, 0.60, 0.30), isDay);
        warmPath = uLightColor * pathTint * (sunSide * 0.9 + band * 0.6) * low;
    }
    // (hardly any on the bend over an edge and down a fall, where the
    // midday sun would make a white band across the water)
    float glints = uIsland != 0 ? mix(0.1, 1.0, smoothstep(0.93, 0.995, faceN.y)) : 1.0;
    vec3 glintColour = uLightColor *
                       mix(vec3(0.76, 0.88, 1.0),
                           mix(vec3(1.0, 0.93, 0.82), vec3(1.0, 0.78, 0.50), low), isDay);
    // (on sheltered water the glint follows the Fresnel term, as calm water
    // does: looked at steeply from above it reflects only a few percent of
    // the sun, and the bright floor turned a sunny channel milky white)
    float specFloor = uIsland == 0 ? mix(0.15 + fresnel, 0.06 + fresnel, seaCalm) : (0.15 + fresnel);
    vec3 glint = glintColour * spec * shadow * specFloor * glints;
    // (a soft shoulder, so even the brightest of it stays a warm glow and
    // does not clip to a hard white)
    glint /= 1.0 + 0.45 * glint;
    col += glint + warmPath * shadow * specFloor * glints;

    // Porous lacy shore swash (surging in and draining back in lockstep with
    // each incoming coastal roller instead of vanishing at the boundary),
    // breaking coastal rollers, and gusty wind whitecaps out at sea.
    float lace = foamLace(P.xz, uTime);
    // (on the water on land only a faint line, or the bank wore a white rim)
    float edgeFoam = uIsland == 0 ? 1.0 : 0.12 * (1.0 - fall);
    float hit = smoothstep(0.08, 0.85, cH) * shallowMask;
    float backwash = cWake * shallowMask;
    float swash = max(hit, backwash * 0.80);
    // (in a sheltered channel or bay only a thin line of froth at the edge:
    // the lace over all the shallows there turned a calm channel white)
    float lipReach = uIsland == 0 ? mix(0.25, mix(0.60, 1.85, swash), coastOpen) : 0.65;
    float webReach =
        uIsland == 0 ? mix(0.35, mix(1.90, 4.60, max(backwash, hit * 0.70)), coastOpen) : 2.20;
    float shoreLip = (1.0 - smoothstep(0.0, lipReach, smoothShore)) *
                     smoothstep(mix(0.28, 0.08, hit), mix(0.62, 0.40, hit), lace) *
                     (0.66 + 0.34 * hit);
    float shoreWeb = (1.0 - smoothstep(0.0, webReach, smoothShore)) *
                     smoothstep(0.36, 0.78, lace) * (0.52 + 0.46 * swash);
    float edge = max(shoreLip, shoreWeb) * edgeFoam;

    // Waterfall rushing foam streaks and frothy plunge-pool splash on island water.
    float cascadeFoam = 0.0;
    if (uIsland != 0) {
        if (fall > 0.08) {
            vec3 across = normalize(vec3(-faceN.z, 0.0, faceN.x) + vec3(1e-4, 0.0, 0.0));
            float uFall = dot(P, across);
            float streak1 = noise(vec2(uFall * 2.2, P.y * 0.45 + uTime * 3.8));
            float streak2 = noise(vec2(uFall * 4.8 + 5.1, P.y * 0.95 + uTime * 6.2));
            cascadeFoam = fall * smoothstep(0.44, 0.85, streak1 * 0.65 + streak2 * 0.35) * 0.48;
        }
        if (vStirred > 0.02) {
            float churn = foamLace(P.xz * 1.9 + vec2(uTime * 0.5, -uTime * 0.4), uTime);
            cascadeFoam = max(cascadeFoam,
                              smoothstep(0.04, 0.30, vStirred) * smoothstep(0.30, 0.74, churn) * 0.54);
        }
    }

    // Breaking coastal rollers: build smoothly from offshore swells into foamy
    // breakers and carry all the way into the shore impact swash without fading out.
    float surf = 0.0;
    if (uIsland == 0 && cEnv > 0.001 && shallowMask > 0.001) {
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
    if (uIsland == 0 && dist < 140.0) {
        // half a unit in pixels at this distance
        float reach = clamp(0.5 * uProj[1][1] * 0.5 * uScreen.y / max(-waterView.z, 1.0), 2.0, 28.0);
        float nearest = 9.0;
        for (int k = 0; k < 10; ++k) {
            float a = 3.14159 * (0.1 + 0.8 * float(k - (k / 5) * 5) / 4.0);
            float r = reach * (k < 5 ? 1.0 : 0.5);
            vec2 nuv = clamp(suv + vec2(cos(a), sin(a)) * r / uScreen, vec2(0.002), vec2(0.998));
            float nd = texture2D(uDepth, nuv).r;
            if (nd >= gl_FragCoord.z)
                continue; // behind the water: not standing out of it
            vec3 q = viewPos(nuv, nd) - waterView;
            float above = dot(q, upView);
            vec3 across = q - upView * above;
            if (above > -0.1 && above < 3.0)
                nearest = min(nearest, length(across));
        }
        float lap = 1.0 - smoothstep(0.08, 0.5 + 0.2 * lace, nearest);
        float bits = smoothstep(0.3, 0.7, foamLace(P.xz * 2.3 + vec2(uTime * 0.4, -uTime * 0.3), uTime));
        contact = lap * bits * 0.32 * (1.0 - smoothstep(60.0, 140.0, dist));
    }
    float foam = clamp(max(max(max(max(edge, surf), crest), contact), cascadeFoam), 0.0, 0.94);
    // (kept under the bloom's threshold: white foam is not a light, and in
    // the midday sun it bled a glow over the sleepers above it)
    vec3 foamLight =
        min(uLightColor * max(uLightDir.y, 0.0) * shadow + uZenith * 1.5 + uHorizon * 0.3, vec3(0.85));
    // Thin lacy foam picks up a subtle turquoise tint; thick breaking lips stay crisp white.
    vec3 foamTint = mix(vec3(0.76, 0.92, 0.96), vec3(0.98, 0.99, 1.0), foam);
    col = mix(col, foamLight * foamTint * 0.94, foam * 0.88);

    // (a pond a little muted overall, a soft teal-green as in the reference
    // picture rather than a saturated blue)
    if (uIsland != 0)
        col = mix(col, vec3(dot(col, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.94, 1.04, 1.0), 0.22);
    // Fade in over the first few centimetres so the shore line is soft.
    col = mix(refr, col, smoothstep(0.0, 0.25, thickness));

    // Aerial perspective matched seamlessly to the land and sky behind it.
    col = aerialFog(col, uCamPos, P, uWaterLevel, uFogDensity, uHorizon, uSunDir, uSunColor, uDusk,
                    uOvercast);
    gl_FragColor = vec4(col, 1.0);
}
)GLSL";

// Rain on the ground and the walls, mirrored with the same screen space
// reflections as the sea, blended over the scene by alpha. Only where the
// rain reaches: the scene's alpha holds how open each solid surface is to
// the sky (AdvancedLighting), so the ground under eaves, in tunnels and
// indoors stays dry. Floors get a film of water pooling into puddles,
// ringed by the drops while it rains; walls a thin film running down in
// streaks, which, as on real wet stone, shows mostly at grazing angles and
// mirrors softly (its normal broken up a little), not like glass.
const char *kWetFragment = R"GLSL(
varying vec2 vUv;
uniform mat4 uInvView;
uniform vec2 uTexel;
uniform float uWetness;
uniform float uRain;     // how hard it rains now: the drops' rings
uniform float uTime;
uniform float uWaterLevel;
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform vec3 uSunDir;
uniform vec3 uMoonDir;
uniform vec3 uSunColor;
uniform float uDay;
uniform float uDusk;
uniform float uOvercast;
uniform vec3 uLightDir;
uniform vec3 uLightColor;

float hash12(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

// The slope a raindrop's ring adds to a puddle at p (world x, z): one drop
// a cell, each at its own time, spreading and fading.
vec2 dropRings(vec2 p, float offset)
{
    vec2 q = p * 0.9 + offset;
    vec2 cell = floor(q);
    vec2 f = fract(q) - 0.5;
    float t = fract(uTime * 0.9 + hash12(cell + offset * 7.0));
    float r = length(f);
    float ring = exp(-pow((r - t * 0.45) * 22.0, 2.0)) * (1.0 - t);
    return f / max(r, 0.001) * ring;
}

void main()
{
    float d = texture2D(uDepth, vUv).r;
    if (d >= 1.0)
        discard;
    float exposure = texture2D(uRefraction, vUv).a;
    if (exposure < 0.05)
        discard; // sheltered: dry
    vec3 P = viewPos(vUv, d);
    // Normal from the depth buffer, using the nearer neighbour on each axis.
    vec3 px = viewPos(vUv + vec2(uTexel.x, 0.0), texture2D(uDepth, vUv + vec2(uTexel.x, 0.0)).r) - P;
    vec3 nx = P - viewPos(vUv - vec2(uTexel.x, 0.0), texture2D(uDepth, vUv - vec2(uTexel.x, 0.0)).r);
    vec3 py = viewPos(vUv + vec2(0.0, uTexel.y), texture2D(uDepth, vUv + vec2(0.0, uTexel.y)).r) - P;
    vec3 ny = P - viewPos(vUv - vec2(0.0, uTexel.y), texture2D(uDepth, vUv - vec2(0.0, uTexel.y)).r);
    vec3 N = normalize(cross(abs(px.z) < abs(nx.z) ? px : nx, abs(py.z) < abs(ny.z) ? py : ny));
    vec3 toEye = -normalize(P);
    if (dot(N, toEye) < 0.0)
        N = -N;

    mat3 invRot = mat3(uInvView[0].xyz, uInvView[1].xyz, uInvView[2].xyz);
    vec3 world = (uInvView * vec4(P, 1.0)).xyz;
    vec3 worldN = invRot * N;
    if (world.y < uWaterLevel + 0.3)
        discard;
    bool floorLike = worldN.y >= 0.8;
    if (!floorLike && abs(worldN.y) > 0.3)
        discard; // undersides, and the slivers along block edges

    float strength;
    vec3 bentN = worldN;
    if (floorLike) {
        // Puddles gather in the low patches of a noise field; between them
        // there is only a thin film.
        float pool = noise(world.xz * 0.11) + 0.35 * noise(world.xz * 0.41);
        float puddle = smoothstep(0.62, 0.80, pool);
        strength = uWetness * exposure * mix(0.22, 1.0, puddle);
        vec2 slope = (dropRings(world.xz, 0.0) + dropRings(world.xz, 0.5)) * 0.3;
        bentN = normalize(worldN + vec3(slope.x, 0.0, slope.y) * uRain * exposure * mix(0.3, 1.0, puddle));
    } else {
        // A film running down the wall in streaks, its sheen broken up.
        float along = dot(world.xz, vec2(-worldN.z, worldN.x));
        float run = noise(vec2(along * 1.3, world.y * 0.12 + uTime * 0.5));
        strength = uWetness * exposure * mix(0.4, 1.0, smoothstep(0.3, 0.75, run));
        vec3 side = vec3(-worldN.z, 0.0, worldN.x);
        bentN = normalize(worldN + side * (noise(vec2(along, world.y) * 2.3) - 0.5) * 0.25 +
                          vec3(0.0, noise(vec2(along, world.y) * 1.7 + 3.1) - 0.5, 0.0) * 0.2);
    }
    N = normalize(bentN * invRot); // back into view space (invRot is a rotation)

    vec3 R = reflect(-toEye, N);
    vec4 hit = traceReflection(P + N * 0.05, R, N);
    vec3 worldR = invRot * R;
    vec3 sky = skyDomeColor(worldR, uHorizon, uZenith, uSunDir, uMoonDir, uSunColor, uDay, uDusk,
                            uTime, uOvercast, 0);
    // Subtle sun/moon gleam on puddles and wet stone streaks.
    vec3 worldV = invRot * toEye;
    vec3 L = normalize(uLightDir);
    vec3 H = normalize(L + worldV);
    float glint = pow(max(dot(bentN, H), 0.0), floorLike ? 180.0 : 90.0) *
                  max(dot(bentN, L), 0.0) * (1.0 - 0.65 * uOvercast) * 0.65;
    vec3 reflCol = mix(sky, hit.rgb, hit.a) + uLightColor * glint;
    // a wet wall's film is rough and catches the light at any angle a
    // little, on top of what the water's Fresnel term mirrors
    float fresnel = (floorLike ? 0.04 : 0.1) + 0.96 * pow(1.0 - max(dot(N, toEye), 0.0), 5.0);
    gl_FragColor = vec4(reflCol, clamp(fresnel * strength * 1.4, 0.0, 1.0));
}
)GLSL";

// Under water, part 1 (half size): volumetric light shafts. Each view ray is
// marched with denser steps near the camera, checking both shadow cascades and
// modulating sunlight by broad drifting wave swells so rays stream down as
// smooth curtains rather than noisy high-frequency slices.
// Under water, part 0: the shaft map. waterShaftField() (the beams the
// waves focus, see UnderwaterOptics.h) at eight depths, over a square round
// the camera, drawn once a frame into two textures (four depths each). The
// light shafts below read it instead of working out the waves at every step
// of every pixel, which cost about 4 ms a frame at 2560x1559.
const char *kShaftMapFragment = R"GLSL(
varying vec2 vUv;
uniform vec2 uMapCenter;
uniform float uMapSize;
uniform float uTime;
uniform vec4 uDepths;
void main()
{
    vec2 s = uMapCenter + (vUv - 0.5) * uMapSize;
    gl_FragColor = vec4(waterShaftField(s, uDepths.x, uTime), waterShaftField(s, uDepths.y, uTime),
                        waterShaftField(s, uDepths.z, uTime), waterShaftField(s, uDepths.w, uTime));
}
)GLSL";

const char *kShaftsFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uDepth;
uniform sampler2D uShaftNear; // the shaft map at depths 2, 6, 11, 17
uniform sampler2D uShaftFar;  // ... and 24, 32, 42, 55
uniform vec2 uMapCenter;
uniform float uMapSize;
uniform sampler2DShadow uShadowMap;
uniform mat4 uLightMatrix;
uniform int uShadowsOn;
uniform sampler2DShadow uFarShadowMap;
uniform mat4 uFarMatrix;
uniform int uFarOn;
uniform mat4 uInvViewProj;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform float uWaterLevel;
uniform float uTime;
uniform int uHeadOn;       // the train headlight throws a beam too
uniform vec3 uHeadPos;
uniform vec3 uHeadDir;

float sunAt(vec3 p)
{
    if (uShadowsOn == 0)
        return 1.0;
    vec4 sc = uLightMatrix * vec4(p, 1.0);
    vec3 c = sc.xyz / sc.w;
    float edge = max(abs(c.x - 0.5), abs(c.y - 0.5));
    float fine = c.z >= 1.0 ? 1.0 : shadow2D(uShadowMap, vec3(c.xy, c.z - 0.002)).r;
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (uFarOn != 0) {
        vec4 fc = uFarMatrix * vec4(p, 1.0);
        vec3 f = fc.xyz / fc.w;
        float farEdge = max(abs(f.x - 0.5), abs(f.y - 0.5));
        coarse = f.z >= 1.0 ? 1.0 : shadow2D(uFarShadowMap, vec3(f.xy, f.z - 0.003)).r;
        coarse = mix(coarse, 1.0, smoothstep(0.44, 0.5, farEdge));
    }
    return mix(fine, coarse, toCoarse);
}

// waterShaftField(s, depth) from the shaft map: the two depths either
// side, mixed.
float shaftFromMap(vec2 s, float depth)
{
    vec2 uv = (s - uMapCenter) / uMapSize + 0.5;
    vec4 a = texture2D(uShaftNear, uv);
    vec4 b = texture2D(uShaftFar, uv);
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
    float d = texture2D(uDepth, vUv).r;
    vec4 hit = uInvViewProj * vec4(vUv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec3 ray = hit.xyz / hit.w - uCamPos;
    float dist = d >= 1.0 ? 2000.0 : length(ray);
    vec3 V = normalize(ray);
    float wdist = dist;
    if (V.y > 0.0001)
        wdist = min(dist, (uWaterLevel - uCamPos.y) / V.y);

    vec3 L = normalize(uLightDir);
    vec3 lr = refractedLightDir(L);
    const int steps = 40;
    // (the sun's shafts are gone past 130, farFade below; only the
    // headlight's cone reaches further)
    float maxDist = min(wdist, uHeadOn != 0 ? 145.0 : 130.0);
    // Interleaved gradient noise: a fixed, even dither that hides banding.
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 shafts = vec3(0.0);
    vec3 lamp = vec3(0.0);
    for (int i = 0; i < steps; ++i) {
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
        // (the shafts far off fade out sooner than the water's own haze: summed
        // over a long view along the shallows they turned into a milky band)
        float farFade = exp(-t * 0.02) * (1.0 - smoothstep(75.0, 130.0, t));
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
    float cosTheta = dot(V, lr);
    float g = 0.5;
    float hg = (1.0 - g * g) / (4.0 * pow(max(1.0 + g * g - 2.0 * g * cosTheta, 0.05), 1.5));
    float upBias = 0.68 + 0.48 * smoothstep(-0.25, 0.55, V.y);
    float phase = (0.2 + 0.8 * hg) * upBias;
    shafts *= uLightColor * phase * 0.024;
    // (with the camera inside one of the bright bundles every ray sums
    // beams the whole way, and the view went milky white for seconds at a
    // time: past 0.12 the sum rolls off, towards about 0.17 at most, so the
    // beams stay beams)
    shafts /= 1.0 + max(dot(shafts, vec3(0.333)) - 0.12, 0.0) * 6.0;
    shafts += lamp * vec3(0.55, 0.52, 0.42) * 0.011;
    gl_FragColor = vec4(shafts, 1.0);
}
)GLSL";

// Under water, part 2: distance fog that swallows red first, plus the shafts.
const char *kUnderwaterFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uDepth;
uniform sampler2D uShafts;
uniform mat4 uInvViewProj;
uniform vec3 uCamPos;
uniform vec3 uShallowColor; // the water looking up, and looking down
uniform vec3 uDeepColor;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform float uWaterLevel;

void main()
{
    vec3 col = texture2D(uScene, vUv).rgb;
    float d = texture2D(uDepth, vUv).r;
    vec4 hit = uInvViewProj * vec4(vUv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec3 ray = hit.xyz / hit.w - uCamPos;
    float dist = d >= 1.0 ? 2000.0 : length(ray);
    vec3 V = normalize(ray);

    // Only the stretch of the ray that is in the water fogs.
    float wdist = dist;
    if (V.y > 0.0001)
        wdist = min(dist, (uWaterLevel - uCamPos.y) / V.y);
    vec3 T = exp(-kFogExtinction * wdist);
    // the sunlight the water round the camera scatters has come down
    // through the water above it
    vec3 L = normalize(uLightDir);
    vec3 sunHere = uLightColor * sunThroughWater(uWaterLevel - uCamPos.y, L);
    vec3 water = openWater(V, L, sunHere, uShallowColor, uDeepColor);
    gl_FragColor = vec4(col * T + water * (1.0 - T) + texture2D(uShafts, vUv).rgb, 1.0);
}
)GLSL";

// Drifting specks of sea snow around the camera (mode 0) and bubbles rising
// from fixed sources to the surface (mode 1), drawn as point sprites.
const char *kParticleVertex = R"GLSL(
uniform vec3 uCamPos;
uniform float uTime;
uniform float uBox;
uniform float uPointScale;
uniform float uWaterLevel;
uniform int uMode;
varying float vFade;
void main()
{
    vec3 p;
    float size;
    if (uMode == 0) {
        // gl_Vertex holds a random seed; the specks wrap around the camera.
        vec3 seed = gl_Vertex.xyz;
        vec3 drift = vec3(sin(uTime * 0.11 + seed.y * 6.3) * 1.2,
                          -uTime * (0.15 + 0.25 * seed.z),
                          cos(uTime * 0.13 + seed.x * 6.3) * 1.2);
        p = uCamPos + mod(seed * uBox + drift - uCamPos + 0.5 * uBox, uBox) - 0.5 * uBox;
        size = 0.05 + 0.07 * seed.x;
        vFade = 1.0 - smoothstep(0.3 * uBox, 0.5 * uBox, length(p - uCamPos));
    } else if (uMode == 2) {
        // Rain: gl_Vertex.xyz is a random seed, w picks the end of the streak.
        vec3 fall = vec3(0.22, -1.0, 0.08);
        vec3 seed = gl_Vertex.xyz;
        p = uCamPos + mod(seed * uBox + fall * (uTime * (34.0 + 10.0 * seed.x)) - uCamPos + 0.5 * uBox, uBox) - 0.5 * uBox;
        p -= fall * (gl_Vertex.w * 1.5);
        size = 0.0;
        vFade = (1.0 - smoothstep(0.3 * uBox, 0.5 * uBox, length(p - uCamPos))) * step(uWaterLevel, p.y);
    } else {
        // gl_Vertex.xyz is the source, w a random seed.
        float seed = gl_Vertex.w;
        float height = max(uWaterLevel - gl_Vertex.y, 1.0);
        float rise = mod(uTime * (2.5 + 2.0 * fract(seed * 7.3)) + seed * height, height);
        p = gl_Vertex.xyz + vec3(sin(uTime * 3.0 + seed * 40.0) * 0.3 + (fract(seed * 13.7) - 0.5) * 1.5,
                                 rise,
                                 cos(uTime * 2.6 + seed * 31.0) * 0.3 + (fract(seed * 5.1) - 0.5) * 1.5);
        size = 0.12 + 0.16 * fract(seed * 3.7) + rise * 0.004;
        vFade = 1.0 - smoothstep(height - 1.5, height, rise);
    }
    if (uMode != 2 && p.y > uWaterLevel)
        vFade = 0.0;
    vec4 eye = gl_ModelViewMatrix * vec4(p, 1.0);
    gl_Position = gl_ProjectionMatrix * eye;
    gl_PointSize = clamp(uPointScale * size / max(-eye.z, 0.1), 1.0, 24.0);
}
)GLSL";

const char *kParticleFragment = R"GLSL(
uniform int uMode;
uniform vec3 uColor;
varying float vFade;
void main()
{
    if (uMode == 2) {
        gl_FragColor = vec4(uColor * vFade, 1.0);
        return;
    }
    vec2 c = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(c, c);
    if (r2 > 1.0)
        discard;
    float a = 1.0 - r2;
    if (uMode != 0) {
        // A thin bright rim and a highlight: a bubble.
        vec2 h = c + vec2(0.35, -0.35);
        a = smoothstep(0.45, 0.9, r2) * 0.9 + 0.8 * smoothstep(0.1, 0.0, dot(h, h));
    }
    gl_FragColor = vec4(uColor * a * vFade, 1.0);
}
)GLSL";

const char *kSsaoFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uDepth;
uniform mat4 uProj;
uniform mat4 uInvProj;
uniform vec2 uTexel;
uniform float uRadius;

vec3 unproject(vec2 uv, float d)
{
    vec4 p = uInvProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
}
vec3 viewPos(vec2 uv)
{
    return unproject(uv, texture2D(uDepth, uv).r);
}

// Comparisons use window depth (smaller is closer), so this works for the
// perspective cameras and for the top view's flipped orthographic camera.
void main()
{
    float d = texture2D(uDepth, vUv).r;
    if (d >= 1.0) {
        gl_FragColor = vec4(1.0);
        return;
    }
    vec3 P = viewPos(vUv);
    vec3 toCamera = normalize(unproject(vUv, d - 0.001) - P);

    // Normal from the neighbour on whichever side is closer (keeps edges crisp).
    vec3 px = viewPos(vUv + vec2(uTexel.x, 0.0)) - P;
    vec3 nx = P - viewPos(vUv - vec2(uTexel.x, 0.0));
    vec3 py = viewPos(vUv + vec2(0.0, uTexel.y)) - P;
    vec3 ny = P - viewPos(vUv - vec2(0.0, uTexel.y));
    vec3 dx = abs(px.z) < abs(nx.z) ? px : nx;
    vec3 dy = abs(py.z) < abs(ny.z) ? py : ny;
    vec3 N = normalize(cross(dx, dy));
    if (dot(N, toCamera) < 0.0)
        N = -N;

    // Probe 16 points in the hemisphere above the surface and count how many
    // end up behind other geometry; IGN rotation keeps half-res AO clean.
    float rnd = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) *
                6.2831853;
    float occlusion = 0.0;
    for (int i = 0; i < 16; ++i) {
        float fi = float(i);
        float z = 1.0 - (fi + 0.5) / 8.0;
        float r = sqrt(max(1.0 - z * z, 0.0));
        float a = fi * 2.39996 + rnd;
        vec3 dir = vec3(r * cos(a), r * sin(a), z);
        if (dot(dir, N) < 0.0)
            dir = -dir;
        float scale = mix(0.15, 1.0, (fi + 1.0) / 16.0);
        vec3 S = P + dir * (uRadius * scale * scale) + N * 0.02;
        vec4 c = uProj * vec4(S, 1.0);
        vec3 ndc = c.xyz / c.w;
        vec2 suv = ndc.xy * 0.5 + 0.5;
        if (suv.x < 0.0 || suv.x > 1.0 || suv.y < 0.0 || suv.y > 1.0)
            continue;
        float sampleDepth = ndc.z * 0.5 + 0.5;
        float sceneDepth = texture2D(uDepth, suv).r;
        float range = smoothstep(0.0, 1.0, uRadius / max(length(unproject(suv, sceneDepth) - P), 0.0001));
        occlusion += (sceneDepth < sampleDepth - 0.00002 ? 1.0 : 0.0) * range;
    }
    float ao = 1.0 - occlusion / 16.0;
    gl_FragColor = vec4(ao, ao, ao, 1.0);
}
)GLSL";

// Applies the depth-aware blurred AO as a multiplier (blended with DST * SRC).
const char *kAoApplyFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uAO;
uniform vec2 uTexel;
uniform float uStrength;
void main()
{
    float s = texture2D(uAO, vUv).r * 0.5 +
              (texture2D(uAO, vUv + vec2(uTexel.x, 0.0) * 0.5).r +
               texture2D(uAO, vUv - vec2(uTexel.x, 0.0) * 0.5).r +
               texture2D(uAO, vUv + vec2(0.0, uTexel.y) * 0.5).r +
               texture2D(uAO, vUv - vec2(0.0, uTexel.y) * 0.5).r) * 0.125;
    float ao = mix(1.0, s, uStrength);
    gl_FragColor = vec4(ao, ao, ao, 1.0);
}
)GLSL";

const char *kBrightFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uScene;
uniform vec2 uTexel;
void main()
{
    vec3 c = texture2D(uScene, vUv + vec2(-0.5, -0.5) * uTexel).rgb +
             texture2D(uScene, vUv + vec2(0.5, -0.5) * uTexel).rgb +
             texture2D(uScene, vUv + vec2(-0.5, 0.5) * uTexel).rgb +
             texture2D(uScene, vUv + vec2(0.5, 0.5) * uTexel).rgb;
    c = min(c * 0.25, vec3(40.0));
    // Soft quadratic knee from 0.90 up to the threshold of 1.08, so white sea
    // foam (< 0.85) never blooms while the sun, water glints and lanterns
    // bloom smoothly.
    float l = max(c.r, max(c.g, c.b));
    float threshold = 1.08;
    float knee = 0.18;
    float soft = clamp(l - threshold + knee, 0.0, 2.0 * knee);
    float contrib = max(l - threshold, soft * soft / (4.0 * knee + 0.0001));
    gl_FragColor = vec4(c * (contrib / max(l, 0.0001)), 1.0);
}
)GLSL";

const char *kBlurFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uSrc;
uniform vec2 uStep;
void main()
{
    vec3 c = texture2D(uSrc, vUv).rgb * 0.227027;
    c += (texture2D(uSrc, vUv + uStep).rgb + texture2D(uSrc, vUv - uStep).rgb) * 0.1945946;
    c += (texture2D(uSrc, vUv + uStep * 2.0).rgb + texture2D(uSrc, vUv - uStep * 2.0).rgb) * 0.1216216;
    c += (texture2D(uSrc, vUv + uStep * 3.0).rgb + texture2D(uSrc, vUv - uStep * 3.0).rgb) * 0.054054;
    c += (texture2D(uSrc, vUv + uStep * 4.0).rgb + texture2D(uSrc, vUv - uStep * 4.0).rgb) * 0.016216;
    gl_FragColor = vec4(c, 1.0);
}
)GLSL";

// The view under the sea, a quarter of its size, for the glow that spreads
// in the water at night (uMurk): only what lies under the surface, so the
// lights over it (the trestles' lanterns, the train) do not spread onto the
// water round them. Each of the sixteen pixels a texel covers is read at its
// centre and kept or dropped by its own depth (reading the colour between
// pixels mixed in a lit pixel over the water that the depth test never saw).
const char *kMurkFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uSrc;
uniform sampler2D uDepth;
uniform mat4 uInvProj;
uniform vec4 uWorldY; // the inverse view's second row: the world height of a view point
uniform float uWaterLevel;
uniform vec2 uTexel; // one pixel of the full-size view
void main()
{
    // (the texel's centre sits two pixels in from its block's corner, on a
    // whole number the rounding of 1/width could push either way; half a
    // pixel less floors to the block's corner, and never below 0 when the
    // width is not a multiple of 4)
    vec2 corner = floor(vUv / uTexel - 1.5);
    vec3 c = vec3(0.0);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            vec2 uv = (corner + vec2(float(i), float(j)) + 0.5) * uTexel;
            vec4 p = uInvProj * vec4(vec3(uv, texture2D(uDepth, uv).r) * 2.0 - 1.0, 1.0);
            float y = dot(uWorldY, vec4(p.xyz / p.w, 1.0));
            c += texture2D(uSrc, uv).rgb * step(y, uWaterLevel);
        }
    gl_FragColor = vec4(c / 16.0, 1.0);
}
)GLSL";

// Depth-aware separable blur for underwater light shafts and SSAO: smooths
// dither without haloing across foreground arches, trees, rails or the train.
const char *kShaftBlurFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uSrc;
uniform sampler2D uDepth;
uniform mat4 uInvProj;
uniform vec2 uStep;

float linearDepth(vec2 uv)
{
    float d = texture2D(uDepth, uv).r;
    if (d >= 1.0)
        return 2000.0;
    vec4 p = uInvProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return -p.z / p.w;
}

void main()
{
    float z0 = linearDepth(vUv);
    float sigmaZ = max(abs(z0) * 0.08, 2.0);
    vec3 sum = texture2D(uSrc, vUv).rgb * 0.227027;
    float wSum = 0.227027;
    for (int i = 1; i <= 4; ++i) {
        float fi = float(i);
        float gw = i == 1 ? 0.1945946 : (i == 2 ? 0.1216216 : (i == 3 ? 0.054054 : 0.016216));
        vec2 off = uStep * fi;
        vec2 uvP = vUv + off;
        vec2 uvN = vUv - off;
        float wP = gw * exp(-abs(linearDepth(uvP) - z0) / sigmaZ);
        float wN = gw * exp(-abs(linearDepth(uvN) - z0) / sigmaZ);
        sum += texture2D(uSrc, uvP).rgb * wP + texture2D(uSrc, uvN).rgb * wN;
        wSum += wP + wN;
    }
    gl_FragColor = vec4(sum / max(wSum, 0.0001), 1.0);
}
)GLSL";

// Marches from each pixel towards the sun and collects the open sky it
// passes: anything in between (trees, the train) leaves a dark streak.
const char *kRaysFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uDepth;
uniform sampler2D uScene;
uniform vec2 uSunUV;
uniform float uAspect;
void main()
{
    const int steps = 48;
    vec2 delta = (uSunUV - vUv) / float(steps);
    // (each pixel starts a little way along with IGN jitter, so shafts are soft)
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec2 uv = vUv + delta * jitter;
    float light = 0.0;
    float decay = 1.0;
    for (int i = 0; i < steps; ++i) {
        uv += delta;
        if (uv.x > 0.0 && uv.x < 1.0 && uv.y > 0.0 && uv.y < 1.0) {
            float sky = texture2D(uDepth, uv).r >= 0.99999 ? 1.0 : 0.0;
            vec3 s = texture2D(uScene, uv).rgb;
            float lum = min(dot(s, vec3(0.2126, 0.7152, 0.0722)), 4.0);
            vec2 d = (uv - uSunUV) * vec2(uAspect, 1.0);
            // (sky well away from the sun counts too: every gap in a
            // canopy then sends its own soft shaft, not only the one the
            // sun shows through)
            light += sky * lum * exp(-dot(d, d) * 3.0) * decay;
        }
        decay *= 0.975; // (long enough for shafts through the trees to reach the ground)
    }
    gl_FragColor = vec4(vec3(light / float(steps)), 1.0);
}
)GLSL";

const char *kCompositeFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform sampler2D uRays;
uniform int uBloomOn;
uniform vec3 uRayColor;
uniform float uExposure;
uniform float uVibrance;   // > 1 deepens the colours (under water)
uniform float uUnder;      // 1 under water: the sea's own grade

// Narkowicz's fit of the ACES filmic curve. (AgX was tried in this PR: it
// greyed the sea and the shallows into a milky haze, so ACES stays.)
vec3 aces(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main()
{
    vec3 c = texture2D(uScene, vUv).rgb;
    if (uBloomOn != 0) {
        c += texture2D(uBloom, vUv).rgb * 0.25;
        c += texture2D(uRays, vUv).r * uRayColor;
    }
    c = aces(c * uExposure);
    c = pow(c, vec3(1.0 / 2.2));
    c = clamp(mix(vec3(dot(c, vec3(0.2126, 0.7152, 0.0722))), c, uVibrance), 0.0, 1.0);
    // A gentle grade, as the shader packs that look natural do: a green
    // that reads as neon (grass and leaves in the sun) is taken a little
    // towards olive and grey, and the turquoise of the shallows a little
    // greyer, so no colour shouts over the rest.
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float neon = clamp((c.g - max(c.r, c.b)) * 2.5, 0.0, 1.0);
    c = mix(c, vec3(lum) + (c - vec3(lum)) * 0.62 + vec3(0.03, 0.0, -0.025), neon * 0.8);
    float teal = clamp((min(c.g, c.b) - c.r) * 2.0, 0.0, 1.0);
    c = mix(c, vec3(lum) + (c - vec3(lum)) * 0.85, teal * 0.45 * (1.0 - uUnder));
    c = clamp(c, 0.0, 1.0);
    vec2 q = vUv - 0.5;
    float vignette = 1.0 - dot(q, q) * 0.35;
    if (uUnder > 0.0) {
        // Under water, a grade like an underwater photograph's: the
        // shadows sink into a deep ink blue, the light parts lean a little
        // warm (sunlit sand, beams), the turquoise keeps its colour, and
        // the edges of the picture fall away into the depths so the eye
        // goes to the lit middle.
        lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
        vec3 shadowTone = vec3(0.00, 0.025, 0.07);
        vec3 lightTone = vec3(0.02, 0.03, 0.0);
        c = c + shadowTone * (1.0 - smoothstep(0.0, 0.35, lum)) * uUnder +
            lightTone * smoothstep(0.45, 1.0, lum) * uUnder;
        // a soft S-curve: deeper blacks, the same whites
        c = mix(c, c * c * (3.0 - 2.0 * c), 0.35 * uUnder);
        float edge = dot(q * vec2(1.1, 1.0), q * vec2(1.1, 1.0));
        vignette = mix(vignette, 1.0 - smoothstep(0.06, 0.5, edge) * 0.38, uUnder);
    }
    c *= vignette;
    // Subtle 8-bit IGN dithering to eliminate banding in smooth sky gradients.
    float dither = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    c = clamp(c + (dither - 0.5) / 255.0, 0.0, 1.0);
    gl_FragColor = vec4(c, 1.0);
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

float smooth01(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

// The fine part of the water surface: this many cells of this size.
const int kWaterGridCells = 160;
const float kWaterGridCell = 3.0f;

// The finer mesh for the height maps and the wave equation: as far out,
// with this many cells a side, about 0.85 units wide in the middle and
// 4 at the edge (x = reach (a s + (1 - a) s^3), s from -1 to 1).
const int kFineWaterCells = 256;
const float kFineWaterLinear = 0.45f;
const float kFineWaterSnap = 1.0f;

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
    m_triedInit = false;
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
    m_shaftNear = Target();
    m_shaftFar = Target();
    m_shaftMapProgram = 0;
    m_skyProgram = m_waterProgram = m_ssaoProgram = m_aoApplyProgram = 0;
    m_brightProgram = m_blurProgram = m_shaftBlurProgram = m_raysProgram = m_compositeProgram = 0;
    m_underwaterProgram = m_shaftsProgram = m_particleProgram = m_wetProgram = m_murkProgram = 0;
    m_waterList = 0;
    m_fineWaterList = 0;
    m_surface.invalidate();
    m_coastSdf = 0;
    m_skyLoc = {};
    m_ssaoLoc = {};
    m_aoApplyLoc = {};
    m_wetLoc = {};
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
    if (m_triedInit)
        return m_ok;
    m_triedInit = true;

    if (!glCreateShader || !glGenFramebuffers || !glBlitFramebuffer)
    {
        fprintf(stderr, "PostEffects: OpenGL 3.0 is not available\n");
        return false;
    }

    m_skyProgram = makeProgram(kSkyFragment, "sky", kNoise, kSkyHorizonGlsl);
    {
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
    }
    {
        const char *vertex[1] = {kQuadVertex};
        const char *fragment[4] = {kNoise, kSkyHorizonGlsl, kSsrGlsl, kWetFragment};
        m_wetProgram = makeProgramParts(vertex, 1, fragment, 4, "wet ground");
    }
    m_ssaoProgram = makeProgram(kSsaoFragment, "ssao", kNoise);
    m_aoApplyProgram = makeProgram(kAoApplyFragment, "ao apply");
    m_brightProgram = makeProgram(kBrightFragment, "bright");
    m_blurProgram = makeProgram(kBlurFragment, "blur");
    m_murkProgram = makeProgram(kMurkFragment, "night sea glow");
    m_shaftBlurProgram = makeProgram(kShaftBlurFragment, "shaft blur");
    m_raysProgram = makeProgram(kRaysFragment, "god rays");
    m_compositeProgram = makeProgram(kCompositeFragment, "composite");
    {
        const char *vertex[1] = {kQuadVertex};
        const char *fragment[4] = {kNoise, kOceanWavesGlsl, kUnderwaterOpticsGlsl, kShaftsFragment};
        m_shaftsProgram = makeProgramParts(vertex, 1, fragment, 4, "light shafts");
        const char *mapFragment[4] = {kNoise, kOceanWavesGlsl, kUnderwaterOpticsGlsl,
                                      kShaftMapFragment};
        m_shaftMapProgram = makeProgramParts(vertex, 1, mapFragment, 4, "shaft map");
    }
    m_underwaterProgram =
        makeProgram(kUnderwaterFragment, "underwater", kOceanWavesGlsl, kUnderwaterOpticsGlsl);
    {
        const char *vertex[1] = {kParticleVertex};
        const char *fragment[1] = {kParticleFragment};
        m_particleProgram = makeProgramParts(vertex, 1, fragment, 1, "particles");
    }
    buildCoastSdf();

    m_ok = m_skyProgram && m_waterProgram && m_ssaoProgram && m_aoApplyProgram && m_brightProgram &&
           m_blurProgram && m_shaftBlurProgram && m_raysProgram && m_compositeProgram &&
           m_underwaterProgram && m_shaftsProgram && m_shaftMapProgram && m_particleProgram &&
           m_wetProgram && m_murkProgram && m_coastSdf;
    if (!m_ok)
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

    m_ssaoLoc.depth = loc(m_ssaoProgram, "uDepth");
    m_ssaoLoc.proj = loc(m_ssaoProgram, "uProj");
    m_ssaoLoc.invProj = loc(m_ssaoProgram, "uInvProj");
    m_ssaoLoc.texel = loc(m_ssaoProgram, "uTexel");
    m_ssaoLoc.radius = loc(m_ssaoProgram, "uRadius");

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
    m_wetLoc.lightDir = loc(m_wetProgram, "uLightDir");
    m_wetLoc.lightColor = loc(m_wetProgram, "uLightColor");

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
    m_waterLoc.waterLevel = loc(m_waterProgram, "uWaterLevel");
    m_waterLoc.fogDensity = loc(m_waterProgram, "uFogDensity");
    m_waterLoc.under = loc(m_waterProgram, "uUnder");
    m_waterLoc.deepColor = loc(m_waterProgram, "uDeepColor");
    m_waterLoc.ssrOn = loc(m_waterProgram, "uSsrOn");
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
    releaseTarget(m_scene);
    releaseTarget(m_copy);
    releaseTarget(m_reflection);
    releaseTarget(m_halfA);
    releaseTarget(m_halfB);
    releaseTarget(m_rays);
    releaseTarget(m_murk);
    releaseTarget(m_murkTmp);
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

    if (width != m_width || height != m_height)
    {
        releaseTargets();
        m_width = width;
        m_height = height;
        createTarget(m_scene, width, height, true, false);
        createTarget(m_copy, width, height, true, false);
        createTarget(m_reflection, width / 2, height / 2, true, true);
        createTarget(m_halfA, width / 2, height / 2, false, false);
        createTarget(m_halfB, width / 2, height / 2, false, false);
        createTarget(m_rays, width / 2, height / 2, false, false);
        createTarget(m_murk, (width + 3) / 4, (height + 3) / 4, false, false);
        createTarget(m_murkTmp, (width + 3) / 4, (height + 3) / 4, false, false);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_outputFbo));
    }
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

void PostEffects::drawSky(const SkyState &sky, float time)
{
    float view[16];
    float proj[16];
    float viewProj[16];
    float invViewProj[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, view);
    glGetFloatv(GL_PROJECTION_MATRIX, proj);
    multiply(proj, view, viewProj);
    if (!invert(viewProj, invViewProj))
        identity(invViewProj);

    float sunColor[3] = {0.0f, 0.0f, 0.0f};
    if (sky.sunDir[1] > 0.0f)
        for (int i = 0; i < 3; ++i)
            sunColor[i] = sky.lightColor[i];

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
    fullscreenQuad();
    glUseProgram(0);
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
    glUniform1f(m_ssaoLoc.radius, 2.5f);
    fullscreenQuad();
    unbindTextures(1);

    // Depth-aware bilateral blur smooths half-res AO without dark halos across
    // silhouettes of trees, rails and posts against bright sky.
    bilateralBlur(m_halfA, m_halfB, m_scene.depth, 1.0f);

    // Multiply the blurred occlusion into the scene colour.
    bindTarget(m_scene);
    glUseProgram(m_aoApplyProgram);
    bindTexture(0, m_halfA.color);
    glUniform1i(m_aoApplyLoc.ao, 0);
    glUniform2f(m_aoApplyLoc.texel, 1.0f / static_cast<float>(m_halfA.width),
                1.0f / static_cast<float>(m_halfA.height));
    glUniform1f(m_aoApplyLoc.strength, 0.85f);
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
    float sunColor[3] = {0.0f, 0.0f, 0.0f};
    if (sky.sunDir[1] > 0.0f)
        for (int i = 0; i < 3; ++i)
            sunColor[i] = sky.lightColor[i];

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

// The water surface in a display list: a fine grid (the waves move its
// vertices) with four big flat quads round it out to the horizon.
void PostEffects::buildWaterMesh()
{
    const float reach = kWaterGridCell * static_cast<float>(kWaterGridCells) * 0.5f;
    const float horizon = 3500.0f;
    const float y = waterLevel;
    m_waterList = glGenLists(1);
    glNewList(m_waterList, GL_COMPILE);
    glBegin(GL_QUADS);
    for (int i = 0; i < kWaterGridCells; ++i)
        for (int k = 0; k < kWaterGridCells; ++k)
        {
            const float x0 = -reach + kWaterGridCell * static_cast<float>(i);
            const float z0 = -reach + kWaterGridCell * static_cast<float>(k);
            glVertex3f(x0, y, z0);
            glVertex3f(x0, y, z0 + kWaterGridCell);
            glVertex3f(x0 + kWaterGridCell, y, z0 + kWaterGridCell);
            glVertex3f(x0 + kWaterGridCell, y, z0);
        }
    const float skirts[4][4] = {{-horizon, -horizon, horizon, -reach},
                                {-horizon, reach, horizon, horizon},
                                {-horizon, -reach, -reach, reach},
                                {reach, -reach, horizon, reach}};
    for (const float *r : skirts)
    {
        glVertex3f(r[0], y, r[1]);
        glVertex3f(r[0], y, r[3]);
        glVertex3f(r[2], y, r[3]);
        glVertex3f(r[2], y, r[1]);
    }
    glEnd();
    glEndList();
}

// The finer mesh: cells grow from the middle out, with no seams between
// sizes; each vertex carries its cell's width in texture coordinate s.
void PostEffects::buildFineWaterMesh()
{
    const float reach = kWaterGridCell * static_cast<float>(kWaterGridCells) * 0.5f;
    const float horizon = 3500.0f;
    const float y = waterLevel;
    const float a = kFineWaterLinear;
    auto along = [&](int i) {
        const float s = static_cast<float>(i) / static_cast<float>(kFineWaterCells) * 2.0f - 1.0f;
        return reach * (a * s + (1.0f - a) * s * s * s);
    };
    auto width = [&](int i) {
        const float s = static_cast<float>(i) / static_cast<float>(kFineWaterCells) * 2.0f - 1.0f;
        return reach * (a + 3.0f * (1.0f - a) * s * s) * 2.0f / static_cast<float>(kFineWaterCells);
    };
    std::vector<float> at(kFineWaterCells + 1), cell(kFineWaterCells + 1);
    for (int i = 0; i <= kFineWaterCells; ++i)
    {
        at[static_cast<size_t>(i)] = along(i);
        cell[static_cast<size_t>(i)] = width(i);
    }
    m_fineWaterList = glGenLists(1);
    glNewList(m_fineWaterList, GL_COMPILE);
    for (int k = 0; k < kFineWaterCells; ++k)
    {
        glBegin(GL_TRIANGLE_STRIP);
        for (int i = 0; i <= kFineWaterCells; ++i)
        {
            const size_t ui = static_cast<size_t>(i), uk = static_cast<size_t>(k);
            glTexCoord1f(fmaxf(cell[ui], cell[uk + 1]));
            glVertex3f(at[ui], y, at[uk + 1]);
            glTexCoord1f(fmaxf(cell[ui], cell[uk]));
            glVertex3f(at[ui], y, at[uk]);
        }
        glEnd();
    }
    const float skirts[4][4] = {{-horizon, -horizon, horizon, -reach},
                                {-horizon, reach, horizon, horizon},
                                {-horizon, -reach, -reach, reach},
                                {reach, -reach, horizon, reach}};
    glTexCoord1f(cell[0]);
    glBegin(GL_QUADS);
    for (const float *r : skirts)
    {
        glVertex3f(r[0], y, r[1]);
        glVertex3f(r[0], y, r[3]);
        glVertex3f(r[2], y, r[3]);
        glVertex3f(r[2], y, r[1]);
    }
    glEnd();
    glEndList();
}

void PostEffects::buildCoastSdf()
{
    const int size = 256;
    const float span = 1280.0f;
    std::vector<float> data(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u, 0.0f);
    for (int z = 0; z < size; ++z)
    {
        const float wz = ((static_cast<float>(z) + 0.5f) / static_cast<float>(size) - 0.5f) * span;
        for (int x = 0; x < size; ++x)
        {
            const float wx =
                ((static_cast<float>(x) + 0.5f) / static_cast<float>(size) - 0.5f) * span;
            const size_t idx =
                (static_cast<size_t>(z) * static_cast<size_t>(size) + static_cast<size_t>(x)) * 4u;
            data[idx] = -WorldShape::inland(wx, wz);
            data[idx + 3u] = 1.0f;
        }
    }
    // Green: how much the shore faces open water, from the farthest offshore
    // point within about 40 units. A beach facing the sea has open water 40
    // units out (1); a narrow channel or a closed bay only shore all round
    // (0), so no rollers break there.
    const int reach = 8; // texels, 5 units each
    for (int z = 0; z < size; ++z)
        for (int x = 0; x < size; ++x)
        {
            float farthest = -1e9f;
            for (int dz = -reach; dz <= reach; ++dz)
                for (int dx = -reach; dx <= reach; ++dx)
                {
                    const int sx = x + dx, sz = z + dz;
                    if (dx * dx + dz * dz > reach * reach || sx < 0 || sz < 0 || sx >= size ||
                        sz >= size)
                        continue;
                    const size_t at = (static_cast<size_t>(sz) * static_cast<size_t>(size) +
                                       static_cast<size_t>(sx)) *
                                      4u;
                    farthest = fmaxf(farthest, data[at]); // (<windows.h>: no std::max)
                }
            const float open = (farthest - 6.0f) / 20.0f;
            data[(static_cast<size_t>(z) * static_cast<size_t>(size) + static_cast<size_t>(x)) *
                     4u +
                 1u] = open < 0.0f ? 0.0f : (open > 1.0f ? 1.0f : open);
        }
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
        float invView[16];
        if (!invert(m_view, invView))
            identity(invView);
        glUseProgram(m_murkProgram);
        bindTarget(m_murk);
        bindTexture(0, m_copy.color);
        bindTexture(1, m_copy.depth);
        glUniform1i(m_murkLoc.src, 0);
        glUniform1i(m_murkLoc.depth, 1);
        glUniformMatrix4fv(m_murkLoc.invProj, 1, GL_FALSE, m_invProj);
        glUniform4f(m_murkLoc.worldY, invView[1], invView[5], invView[9], invView[13]);
        glUniform1f(m_murkLoc.waterLevel, waterLevel);
        glUniform2f(m_murkLoc.texel, 1.0f / static_cast<float>(m_width),
                    1.0f / static_cast<float>(m_height));
        fullscreenQuad();
        bindTexture(1, 0);
        blur(m_murk, m_murkTmp, 1.5f);
        blur(m_murk, m_murkTmp, 3.0f);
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
    glUniform1f(m_waterLoc.shadowTexel, 1.0f / 2048.0f);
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
        float sunColor[3] = {0.0f, 0.0f, 0.0f};
        if (sky.sunDir[1] > 0.0f)
            for (int i = 0; i < 3; ++i)
                sunColor[i] = sky.lightColor[i];
        glUniform3fv(m_waterLoc.sunDir, 1, sky.sunDir);
        glUniform3fv(m_waterLoc.moonDir, 1, sky.moonDir);
        glUniform3fv(m_waterLoc.sunColor, 1, sunColor);
        glUniform1f(m_waterLoc.day, sky.day);
        glUniform1f(m_waterLoc.dusk, sky.dusk);
        glUniform1f(m_waterLoc.night, sky.night);
        glUniform1f(m_waterLoc.overcast, sky.overcast);
        glUniform1f(m_waterLoc.waterLevel, waterLevel);
    }
    glUniform1f(m_waterLoc.fogDensity, orthographic ? 0.0f : SunLight::haze(sky.sunDir[1], rain));
    glUniform1i(m_waterLoc.under, underwater ? 1 : 0);
    glUniform3fv(m_waterLoc.deepColor, 1, m_deepColor);
    glUniform1i(m_waterLoc.ssrOn, orthographic ? 0 : 1);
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

    // Put the fine grid where the camera is looking: under it when it looks
    // down, a little ahead when it looks along the surface. Snapping to the
    // cell size keeps the vertices from swimming as the camera moves.
    const float reach = kWaterGridCell * static_cast<float>(kWaterGridCells) * 0.5f;
    float cx = invView[12];
    float cz = invView[14];
    if (!orthographic)
    {
        const float fx = -invView[8], fy = -invView[9], fz = -invView[10];
        const float flat = sqrtf(fx * fx + fz * fz);
        float ahead = reach * 0.5f;
        if (fy < -0.01f && invView[13] > waterLevel)
            ahead = fminf(ahead * 2.4f, (invView[13] - waterLevel) / -fy * flat);
        if (flat > 0.0001f)
        {
            cx += fx / flat * ahead;
            cz += fz / flat * ahead;
        }
    }
    // the wave equation's grid stays round the same place; its steps due
    // run now, before the scene is copied (they draw into frame buffers
    // of their own)
    const bool fine = m_surface.model() != WaveModel::Gerstner;
    m_surface.simulate(time, cx, cz);
    // (the night glow's copy only when the shader will read it: above the
    // sea once the dusk has faded)
    copyScene(!underwater && lighting.sky().night > 0.0f);
    const float snap = fine ? kFineWaterSnap : kWaterGridCell;
    cx = floorf(cx / snap) * snap;
    cz = floorf(cz / snap) * snap;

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
    glPopAttrib();

    m_surface.unbind(kHeightMapUnit, kWaveStateUnit);
    bindTexture(kMurkUnit, 0);
    unbindTextures(5);
    glUseProgram(0);
}

void PostEffects::drawSurfaceWater(const AdvancedLighting &lighting, float time, bool orthographic,
                                   float rain, SceneCallbacks &scene)
{
    PerfScope part(PerfStage::Water);
    // after the sea, so the water on land sees the sea through it too
    copyScene(false);
    useWaterProgram(lighting, time, orthographic, false, rain, 1);

    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_CURRENT_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    // the water's display lists bind their textures: on a unit the
    // program does not read
    glActiveTexture(GL_TEXTURE7);
    scene.drawSurfaceWater();
    glBindTexture(GL_TEXTURE_2D, 0);
    glPopAttrib();

    bindTexture(kMurkUnit, 0);
    unbindTextures(5);
    glUseProgram(0);
}

void PostEffects::setUnderwaterCamera(const float cameraPos[3], const SkyState &sky)
{
    // The water around the camera: turquoise towards the surface and deep
    // blue below by day, a little darker the deeper the camera is, nearly
    // black at night.
    const float depth = fmaxf(waterLevel - cameraPos[1], 0.0f);
    // (a deeper turquoise: the paler one made the water milky)
    const float shallow[3] = {0.012f, 0.120f, 0.270f};
    const float deep[3] = {0.003f, 0.036f, 0.135f};
    const float absorb[3] = {0.020f, 0.0070f, 0.0045f};
    const float light = (0.06f + 0.94f * sky.day) * (1.0f - 0.35f * sky.overcast);
    // Near sunrise and sunset the water takes on the colour of the light
    // coming into it: a greener, golden turquoise instead of the noon blue.
    // Only while the sun is the light, faded in with it: at the moment the
    // light passes from the sun to the moon it is black for an instant, and
    // the water went half as bright and then jumped to blue.
    const float *c = sky.lightColor;
    const float lum = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    const float sunUp = sky.sunDir[1] > -0.02f && lum > 1e-3f ? 1.0f : 0.0f;
    // (from where sunUp starts, so it starts from no tint at all)
    const float rise = fminf(fmaxf((sky.sunDir[1] + 0.02f) / 0.05f, 0.0f), 1.0f);
    const float tint = 0.5f * sky.dusk * sunUp * rise * rise * (3.0f - 2.0f * rise);
    for (int i = 0; i < 3; ++i)
    {
        const float hue = 1.0f + (sunUp > 0.0f ? c[i] / lum - 1.0f : 0.0f) * tint;
        const float fade = light * hue * expf(-absorb[i] * depth * 0.5f);
        m_camera[i] = cameraPos[i];
        m_shallowColor[i] = shallow[i] * fade;
        m_deepColor[i] = deep[i] * fade;
    }
}

void PostEffects::drawRain(const SkyState &sky, float time, float rain)
{
    float invView[16];
    if (!invert(m_view, invView))
        identity(invView);
    const int streaks = static_cast<int>(1400.0f * rain);
    const float light = 0.03f + 0.10f * sky.day;

    glUseProgram(m_particleProgram);
    glUniform3f(m_particleLoc.camPos, invView[12], invView[13], invView[14]);
    glUniform1f(m_particleLoc.time, time);
    glUniform1f(m_particleLoc.box, 60.0f);
    glUniform1f(m_particleLoc.pointScale, 1.0f);
    glUniform1f(m_particleLoc.waterLevel, waterLevel);
    glUniform1i(m_particleLoc.mode, 2);
    glUniform3f(m_particleLoc.color, light, light * 1.05f, light * 1.15f);

    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glLineWidth(1.0f);
    glBegin(GL_LINES);
    for (int i = 0; i < streaks; ++i)
    {
        float seed[3];
        for (int k = 0; k < 3; ++k)
        {
            unsigned int h = static_cast<unsigned int>(i * 3 + k + 7919) * 2654435761u;
            h ^= h >> 15;
            h *= 2246822519u;
            h ^= h >> 13;
            seed[k] = static_cast<float>(h % 10000u) / 10000.0f;
        }
        glVertex4f(seed[0], seed[1], seed[2], 0.0f);
        glVertex4f(seed[0], seed[1], seed[2], 1.0f);
    }
    glEnd();
    glPopAttrib();
    glUseProgram(0);
}

void PostEffects::drawParticles(const SkyState &sky, float time)
{
    if (m_specks.empty())
    {
        for (int i = 0; i < 1400; ++i)
            for (int k = 0; k < 3; ++k)
            {
                unsigned int h = static_cast<unsigned int>(i * 3 + k) * 2654435761u;
                h ^= h >> 15;
                h *= 2246822519u;
                h ^= h >> 13;
                m_specks.push_back(static_cast<float>(h % 10000u) / 10000.0f);
            }
    }

    glUseProgram(m_particleProgram);
    glUniform3fv(m_particleLoc.camPos, 1, m_camera);
    glUniform1f(m_particleLoc.time, time);
    glUniform1f(m_particleLoc.box, 36.0f);
    glUniform1f(m_particleLoc.pointScale, m_proj[5] * 0.5f * static_cast<float>(m_height));
    glUniform1f(m_particleLoc.waterLevel, waterLevel);

    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_POINT_SPRITE);

    const float light = 0.1f + 0.9f * sky.day;
    glUniform1i(m_particleLoc.mode, 0);
    glUniform3f(m_particleLoc.color, 0.06f * light, 0.11f * light, 0.12f * light);
    glBegin(GL_POINTS);
    for (size_t i = 0; i + 2 < m_specks.size(); i += 3)
        glVertex3f(m_specks[i], m_specks[i + 1], m_specks[i + 2]);
    glEnd();

    glUniform1i(m_particleLoc.mode, 1);
    glUniform3f(m_particleLoc.color, 0.25f * light + 0.03f, 0.42f * light + 0.05f,
                0.5f * light + 0.06f);
    glBegin(GL_POINTS);
    for (size_t s = 0; s + 2 < bubbleSources.size(); s += 3)
        for (int i = 0; i < 16; ++i)
        {
            const float seed = static_cast<float>((s / 3) * 16 + static_cast<size_t>(i)) * 0.137f;
            glVertex4f(bubbleSources[s], bubbleSources[s + 1], bubbleSources[s + 2],
                       seed - floorf(seed));
        }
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
    const SkyState &sky = lighting.sky();

    // The shaft map: a square round the camera, shifted towards where the
    // sun rays it sees came through the surface, moved in whole texels so
    // the beams do not crawl as the camera moves.
    const int mapTexels = 512;
    const float mapSize = 400.0f;
    float mapCenter[2];
    {
        // as refractedLightDir() in UnderwaterOptics.h
        const float *l = sky.lightDir;
        const float inv = 1.0f / fmaxf(sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]), 1e-6f);
        const float hx = l[0] * inv * 0.75f;
        const float hz = l[2] * inv * 0.75f;
        const float vy = sqrtf(fmaxf(1.0f - hx * hx - hz * hz, 0.16f));
        const float depth = fmaxf(waterLevel - m_camera[1], 0.0f) + 15.0f;
        const float texel = mapSize / static_cast<float>(mapTexels);
        mapCenter[0] = floorf((m_camera[0] + hx / vy * depth) / texel) * texel;
        mapCenter[1] = floorf((m_camera[2] + hz / vy * depth) / texel) * texel;
    }
    if (m_shaftNear.fbo == 0)
    {
        createTarget(m_shaftNear, mapTexels, mapTexels, false, false);
        createTarget(m_shaftFar, mapTexels, mapTexels, false, false);
    }
    glUseProgram(m_shaftMapProgram);
    glUniform2fv(m_shaftMapLoc.mapCenter, 1, mapCenter);
    glUniform1f(m_shaftMapLoc.mapSize, mapSize);
    glUniform1f(m_shaftMapLoc.time, time);
    bindTarget(m_shaftNear);
    glUniform4f(m_shaftMapLoc.depths, 2.0f, 6.0f, 11.0f, 17.0f);
    fullscreenQuad();
    bindTarget(m_shaftFar);
    glUniform4f(m_shaftMapLoc.depths, 24.0f, 32.0f, 42.0f, 55.0f);
    fullscreenQuad();

    // Light shafts at half size (the expensive part), smoothed with a
    // depth-aware blur to hide dither without haloing foreground geometry.
    bindTarget(m_rays);
    glUseProgram(m_shaftsProgram);
    bindTexture(3, m_shaftNear.color);
    bindTexture(4, m_shaftFar.color);
    glUniform1i(m_shaftsLoc.shaftNear, 3);
    glUniform1i(m_shaftsLoc.shaftFar, 4);
    glUniform2fv(m_shaftsLoc.mapCenter, 1, mapCenter);
    glUniform1f(m_shaftsLoc.mapSize, mapSize);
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
    fullscreenQuad();
    unbindTextures(5);
    bilateralBlur(m_rays, m_halfB, m_copy.depth, 0.95f);

    // Fog the scene and add the shafts.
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

void PostEffects::finish(const SkyState &sky, bool bloom, bool underwater)
{
    float rayColor[3] = {0.0f, 0.0f, 0.0f};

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
        blur(m_halfA, m_halfB, 1.0f);
        blur(m_halfA, m_halfB, 2.4f);
        blur(m_halfA, m_halfB, 4.8f);

        // God rays: only when the sun is up and in front of the camera.
        float viewProj[16];
        multiply(m_proj, m_view, viewProj);
        const float d[4] = {sky.sunDir[0], sky.sunDir[1], sky.sunDir[2], 0.0f};
        float clip[4];
        for (int r = 0; r < 4; ++r)
            clip[r] = viewProj[r] * d[0] + viewProj[4 + r] * d[1] + viewProj[8 + r] * d[2] +
                      viewProj[12 + r] * d[3];
        if (clip[3] > 0.0f && sky.sunDir[1] > 0.0f && !underwater)
        {
            const float u = clip[0] / clip[3] * 0.5f + 0.5f;
            const float v = clip[1] / clip[3] * 0.5f + 0.5f;
            const float off = fmaxf(fabsf(u - 0.5f), fabsf(v - 0.5f));
            const float visible = 1.0f - smooth01(0.6f, 1.2f, off);
            if (visible > 0.0f)
            {
                bindTarget(m_rays);
                glUseProgram(m_raysProgram);
                bindTexture(0, m_scene.depth);
                bindTexture(1, m_scene.color);
                glUniform1i(m_raysLoc.depth, 0);
                glUniform1i(m_raysLoc.scene, 1);
                glUniform2f(m_raysLoc.sunUV, u, v);
                glUniform1f(m_raysLoc.aspect,
                            static_cast<float>(m_width) / static_cast<float>(m_height));
                fullscreenQuad();
                // (soft shafts through the trees by day too, not only at
                // dusk, as in the user's reference pictures)
                const float strength = 0.85f * visible * (0.65f + 0.5f * sky.dusk);
                for (int i = 0; i < 3; ++i)
                    rayColor[i] = sky.lightColor[i] * strength;
            }
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_outputFbo));
    glViewport(m_outputViewport[0], m_outputViewport[1], m_outputViewport[2], m_outputViewport[3]);
    glUseProgram(m_compositeProgram);
    bindTexture(0, m_scene.color);
    bindTexture(1, m_halfA.color);
    bindTexture(2, m_rays.color);
    glUniform1i(m_compositeLoc.scene, 0);
    glUniform1i(m_compositeLoc.bloom, 1);
    glUniform1i(m_compositeLoc.rays, 2);
    glUniform1i(m_compositeLoc.bloomOn, bloom ? 1 : 0);
    glUniform3fv(m_compositeLoc.rayColor, 1, rayColor);
    // a little brighter at night, as eyes adjust to the moonlight
    glUniform1f(m_compositeLoc.exposure,
                // (under water brighter by day only: at night the boost on
                // top made the sea bed glow as if lit)
                // (and only a little: a quarter brighter, the sand and the
                // water round it washed out to a milky pale turquoise)
                (underwater ? 1.0f + 0.08f * sky.day : 1.0f) * (1.0f + 0.35f * (1.0f - sky.day)));
    glUniform1f(m_compositeLoc.vibrance, underwater ? 1.18f : 1.0f);
    glUniform1f(m_compositeLoc.under, underwater ? 1.0f : 0.0f);
    fullscreenQuad();
    unbindTextures(3);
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

    lighting.prepare(frame);
    if (frame.shadows)
    {
        PerfScope phase(PerfStage::Shadows);
        for (int cascade = 0; cascade < lighting.shadowCascades(); ++cascade)
        {
            if (!lighting.cascadeNeedsUpdate(cascade))
                continue;
            lighting.beginShadowPass(cascade);
            scene.drawObjects(true);
            if (toggles.water)
                scene.drawUnderwater(true);
            lighting.endShadowPass();
        }
    }

    const bool post = (toggles.water || toggles.bloom || toggles.ssao) && effects.init();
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
    effects.beginFrame(width, height);
    const SkyState &sky = lighting.sky();
    if (underwater)
        effects.setUnderwaterCamera(camera, sky);

    if (toggles.water && !underwater)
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
        scene.drawGround();
        scene.drawUnderwater(false); // the islet sticks out of the water
        scene.drawObjects(false);
        lighting.end();
        glDisable(GL_STENCIL_TEST);
        glPopMatrix();
        effects.endReflection();
    }

    {
        PerfScope phase(PerfStage::Scene);
        effects.beginScene();
        effects.drawSky(sky, frame.time);
        lighting.begin(frame);
        scene.drawGround();
        if (toggles.water)
            scene.drawUnderwater(false);
        scene.waterLater = true; // drawn below, as the sea is
        scene.drawObjects(false);
        scene.waterLater = false;
        lighting.end();
        glDisable(GL_STENCIL_TEST);
    }

    PerfScope phase(PerfStage::Post);
    if (toggles.ssao)
        effects.applySSAO();
    if (frame.wetness > 0.01f && !underwater && !frame.orthographic)
        effects.applyWetGround(lighting, frame.wetness, frame.rain, frame.time);
    if (underwater)
        effects.drawParticles(sky, frame.time);
    if (toggles.water)
        effects.drawWater(lighting, frame.time, frame.orthographic, underwater, frame.rain);
    effects.drawSurfaceWater(lighting, frame.time, frame.orthographic, frame.rain, scene);
    if (frame.rain > 0.01f && !underwater && !frame.orthographic)
        effects.drawRain(sky, frame.time, frame.rain);
    if (underwater)
        effects.applyUnderwater(lighting, frame.time);
    effects.finish(sky, toggles.bloom, underwater);
}
