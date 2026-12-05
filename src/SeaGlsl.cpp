/************************************************************************
     File:        SeaGlsl.cpp

     Comment:     See SeaGlsl.h. Moved here from PostEffects.cpp as they
                  were (step 8 of the move to Vulkan).

*************************************************************************/
#include "SeaGlsl.h"

#include "LandWaterMotion.h"
#include "SkyHorizon.h"
#include "UnderwaterOptics.h"
#include "WaterSurface.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

namespace SeaGlsl
{
// ---------------------------------------------------------------------
// All of them are GLSL 1.20 so they run on the same compatibility
// context as the rest of the program.
// ---------------------------------------------------------------------

// Full screen triangle pair: the quad is drawn in clip space.
const char *const kQuadVertex = R"GLSL(
varying vec2 vUv;
void main()
{
    vUv = gl_Vertex.xy * 0.5 + 0.5;
    gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0);
}
)GLSL";

// Shared noise helpers, pasted in front of the shaders that use them.
// The hashes use no sin(): fract(sin(x) * 43758.5) depends on how exactly
// each driver works out sin of a large x (the clouds near the horizon
// reach x ~ 10^6), and NVIDIA's Vulkan drew them as sheared blocks where
// its OpenGL did not (and radeonsi's OpenGL drew others again). Products
// and fract() come out (nearly) the same everywhere (Dave Hoskins'
// "hash without sine").
const char *const kNoise = R"GLSL(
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
)GLSL";

const char *const kSkyFragment = R"GLSL(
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
    vec2 dirXZ = ray.xz / max(length(ray.xz), 1e-4);
    vec2 sunFlat = uSunDir.xz / max(length(uSunDir.xz), 1e-4);
    float toward = dot(dirXZ, sunFlat) * 0.5 + 0.5;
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
    // the stars; they come out as the sky darkens.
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
    col += vec3(0.30, 0.38, 0.60) * (pow(max(cm, 0.0), 200.0) * 0.6 + pow(max(cm, 0.0), 12.0) * 0.12) * night;
    if (y > 0.0 && night > 0.01) {
        vec3 d = ray * 260.0;
        vec3 cell = floor(d);
        float h = hash3(cell);
        float star = step(0.9972, h) * smoothstep(0.45, 0.1, length(fract(d) - 0.5));
        float twinkle = 0.6 + 0.4 * sin(uTime * 3.0 + h * 400.0);
        col += vec3(star * twinkle * 1.3 * night * night * smoothstep(0.0, 0.15, y));
    }

    // Clouds: fractal noise on a flat layer high above, drifting with the wind.
    if (y > 0.01) {
        vec2 p = ray.xz / y * 0.9 + vec2(uTime * 0.012, uTime * 0.004);
        float n = fbm(p * 1.3);
        float cover = smoothstep(0.48 - 0.42 * uOvercast, 0.78 - 0.36 * uOvercast, n);
        float thick = fbm(p * 1.3 + uSunDir.xz * 0.12);
        vec3 lit = uSunColor * 0.9 + uZenith * 0.8 + uHorizon * 0.3;
        // at dusk the clouds catch the low sun from below: amber towards
        // it, a soft rose between, a dusky blue-grey overhead and away from
        // it (pink all round, they turned the whole upper sky pink, where
        // the references keep it blue)
        vec3 away = vec3(0.40, 0.40, 0.56);
        vec3 rose = vec3(0.95, 0.52, 0.48);
        vec3 amber = vec3(1.6, 0.72, 0.28);
        vec3 duskLit = mix(mix(away, rose, smoothstep(0.35, 0.7, toward)), amber, smoothstep(0.65, 0.95, toward));
        lit = mix(lit, duskLit, uDusk * 0.75);
        // at night the moon gives them a silver edge
        lit += vec3(0.05, 0.06, 0.10) * night;
        vec3 cloudCol = mix(lit, lit * 0.55, smoothstep(0.4, 0.8, thick));
        cloudCol *= 1.0 - 0.35 * uOvercast;
        float alpha = cover * smoothstep(0.01, 0.18, y) * mix(0.92, 1.0, uOvercast);
        col = mix(col, cloudCol, alpha);
    }

    gl_FragColor = vec4(col, 1.0);
}
)GLSL";

// Coastal shoaling wave model shared by kWaterVertex and kWaterFragment so the
// lifted 3D wave ridge, its tilted sunlit normal, breaking foam lip and shore
// impact swash stay in exact lockstep all the way into bays and shore blocks.
const char *const kCoastWaveGlsl = R"GLSL(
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
const char *const kWaterVertex = R"GLSL(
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
const char *const kSsrGlsl = R"GLSL(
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

// rgb: the reflected colour, a: how much to trust it (0 when the ray left
// the screen or hit nothing). planeN: only things in front of this plane
// through P count, so water does not mirror the sea bed under it.
vec4 traceReflection(vec3 P, vec3 R, vec3 planeN)
{
    float prev = 0.3;
    float t = 1.2;
    for (int i = 0; i < 30; ++i) {
        vec2 uv;
        vec3 scene;
        float behind = behindScene(P, R, t, uv, scene);
        if (behind > 1e8)
            break;
        if (behind > 0.0 && behind < (t - prev) + 3.0 && dot(scene - P, planeN) > 0.3) {
            // Close in on the surface between the last two steps.
            float lo = prev;
            float hi = t;
            for (int k = 0; k < 5; ++k) {
                float mid = 0.5 * (lo + hi);
                if (behindScene(P, R, mid, uv, scene) > 0.0)
                    hi = mid;
                else
                    lo = mid;
            }
            behindScene(P, R, hi, uv, scene);
            vec2 e = smoothstep(vec2(0.0), vec2(0.1), uv) * (1.0 - smoothstep(vec2(0.9), vec2(1.0), uv));
            // A little blurred, the more the further the ray went, as real
            // water mirrors (a sharp copy made hard edges and tears).
            vec2 r = vec2(0.0015 + 0.00025 * hi);
            vec3 c = texture2D(uRefraction, uv).rgb * 0.4 +
                     (texture2D(uRefraction, clamp(uv + r, 0.001, 0.999)).rgb +
                      texture2D(uRefraction, clamp(uv - r, 0.001, 0.999)).rgb +
                      texture2D(uRefraction, clamp(uv + vec2(r.x, -r.y), 0.001, 0.999)).rgb +
                      texture2D(uRefraction, clamp(uv - vec2(r.x, -r.y), 0.001, 0.999)).rgb) * 0.15;
            return vec4(c, e.x * e.y);
        }
        prev = t;
        t = t * 1.2 + 0.6;
    }
    return vec4(0.0);
}
)GLSL";

// Split into parts passed to glShaderSource() so every raw string literal stays
// well below MSVC's 16,380-byte literal limit (C2026).
const char *const kWaterHelpers = R"GLSL(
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
uniform vec3 uSunColor;    // zero while the sun is down
uniform float uDusk;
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

// The shorter waves on the open sea, sharp-crested and pushing each other
// along, with distance LOD to prevent far shimmer. Their slope falls off
// with frequency (amp 0.15, x0.8 per octave): with it staying strong into
// the finest ripples the surface shattered the sun into white flecks and
// the mirrored view into noise; calmer, the sea shows long soft ripples, a
// mirror that bends, and one bright glint, as in the shader packs.
vec2 oceanDetailSlope(vec2 p, float t, float dist)
{
    vec2 q = p;
    vec2 g = vec2(0.0);
    float freq = 0.72;
    float amp = 0.15;
    float angle = 0.35;
    for (int i = 0; i < 12; ++i) {
        float lod = 1.0 - smoothstep(35.0, 180.0, dist * freq * 0.14);
        if (lod <= 0.001)
            break;
        vec2 dir = vec2(cos(angle), sin(angle));
        float speed = sqrt(9.8 * freq) * 0.58 + 0.30 * freq;
        float x = dot(dir, q) * freq - t * speed + float(i) * 1.73;
        float e = exp(sin(x) - 1.0);
        float slope1d = e * cos(x);
        // Domain drag: each wave pushes higher-frequency wavelets for realistic chop.
        q -= dir * (slope1d * (0.55 / freq));
        g += dir * (slope1d * amp * lod);
        freq *= 1.38;
        amp *= 0.8;
        angle += 2.3999632;
    }
    return g;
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

const char *const kWaterFragment = R"GLSL(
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
        vec2 g = oceanDetailSlope(vBase, uTime, dist) * fine;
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

    float shadow = waterShadowAt(P);

    // Sea water both absorbs light, red first, and scatters it off what
    // floats in it: the further the view goes into it, the more of what is
    // seen is that scattered light, a deep blue-green, and the less the sea
    // bed. So the shallows over sand are clear turquoise and the open sea a
    // deep blue in which the bottom is lost after a few blocks, as in a real
    // sea. The water on land keeps the clearer water of a pond.
    float sunUp = clamp(uLightDir.y * 2.0, 0.0, 1.0);
    // (the water on land a clear, muted blue-green, as a pond or a stream)
    vec3 scatterColour = uIsland != 0 ? vec3(0.003, 0.020, 0.017) : vec3(0.0018, 0.022, 0.046);
    vec3 scatter = scatterColour * (uLightColor * sunUp * mix(0.6, 1.0, shadow) + uZenith * 2.0);
    // The water on land is only a few blocks deep: it takes its colour as
    // if it were deeper, so a shallow pond still looks like water.
    // A fall has the rock right behind it, so it takes the colour of a
    // pool about a block deep as well, and looks like the water it pours
    // from.
    float smoothPath = smoothVert / max(V.y, 0.28);
    // (still water dark and hard to see into, as the user asked: its bed
    // shows only in the shallowest edge, and a block or two down it is a
    // deep, dark teal)
    float looksDeep = uIsland != 0 ? thickness * mix(1.6, 3.2, smoothstep(1.0, 4.0, thickness)) + mix(1.0, 3.0, fall)
                                   : mix(thickness, max(0.0, smoothPath + coastNoise * 0.55), 0.72);
    // (the water on land takes the red, then a little more of the blue than
    // the green, as fresh water does: a muted teal, not a saturated blue)
    // (the water on land a clear teal-green, as in the reference picture:
    // the green of its bed shows through it, the blue goes first after the
    // red)
    vec3 extinction = uIsland != 0 ? vec3(0.55, 0.13, 0.20) : vec3(0.22, 0.060, 0.045);
    vec3 absorb = exp(-looksDeep * extinction);
    // Seen through even a block or two of sea, the sea bed loses its red
    // first and then its green, as real water takes them, on top of the
    // haze above: the coral in the shallows turns deeper, bluer pinks and
    // purples and dark reds instead of a bright rainbow carpet, and the sand
    // turquoise. (Fading it towards grey looked milky.)
    if (uIsland == 0)
        refr *= exp(-looksDeep * vec3(0.12, 0.03, 0.0));
    else
        refr *= 0.8; // (a pond's bed is a little dimmer through it than in the open air)
    vec3 body = refr * absorb + scatter * (1.0 - absorb);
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

const char *const kWaterFragmentTail = R"GLSL(
    // Reflection: what is on screen where the mirrored ray lands (SSR);
    // where that finds nothing, the mirrored view drawn beforehand (it is
    // mirrored in the sea's surface, so the water on land, higher up, takes
    // the sky's colour instead).
    // (the sea's waves bend the mirrored view a little more than the view
    // through it: a mirror that sways, not a sheet of glass nor noise)
    vec3 refl = texture2D(uReflection, suv + distort * (uIsland != 0 ? 1.2 : 1.4)).rgb;
    // (the water on land mirrors the sky above it: the horizon's pale band
    // low down (with some of the blue in it even there: mirroring the
    // whitish band itself made a pond seen low across pale), a soft blue
    // above it, not the deep blue straight overhead, which turned a pond a
    // saturated blue)
    // A wave's trough can tip a grazing reflection just under the horizon,
    // where it would dive into the bed and punch a hole of bright sky in the
    // mirror: such a ray is bounced back up off the water (from #81).
    vec3 Rworld = reflect(-V, N);
    if ((uIsland == 0 || fall < 0.5) && Rworld.y < 0.02)
        Rworld = normalize(vec3(Rworld.x, max(-Rworld.y * 0.35, 0.02), Rworld.z));
    if (uIsland != 0) {
        refl = skyGradient(uHorizon, uZenith, clamp(0.3 + Rworld.y * 1.8, 0.0, 0.75), uDusk);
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
            // mirrored sky over a soft margin, and the sky where they miss
            // is drawn towards the colour of what they did find (and a little
            // darker), so no pale streak with a hard edge lies between the
            // mirrored banks.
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
    // (and in a pond the mirrored sky is a muted grey-cyan, not the sky's
    // own saturated blue, which made the whole pond blue)
    if (uIsland != 0)
        refl = mix(refl, vec3(dot(refl, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.9, 1.04, 1.0), 0.5);
    // Fresnel (Schlick): a mirror at grazing angles, clear looking straight down.
    // (the water on land a little more of a mirror at middle angles, so the
    // trees and the sky stand out in a still pond as they do)
    float fresnel = uIsland != 0 ? 0.04 + 0.96 * pow(1.0 - max(dot(N, V), 0.0), 3.0)
                                 : 0.02 + 0.98 * pow(1.0 - max(dot(N, V), 0.0), 5.0);
    fresnel *= 1.0 - 2.4 * fall * (1.0 - fall); // the bend over an edge mirrors less of the sky
    vec3 col = mix(body, refl, fresnel);

    // Sun glints: one bright, tight glint where the waves face the sun (the
    // bloom gives it its halo) and a soft sheen round it, not a sparkle
    // scattered all over the sea.
    vec3 Ls = normalize(uLightDir);
    vec3 H = normalize(Ls + V);
    float nh = max(dot(N, H), 0.0);
    // With the sun low over the sea its path is wider, golden and broken
    // up by the waves, not a narrow white bar: the core is softer and
    // dimmer (bright as it was, it clipped to white and drew a pillar of
    // white paint under the sun), a wider gold band round it glitters
    // where the small waves catch the sun, and the sea on the sun's side
    // takes a broad warm glow, so the light fades out through orange into
    // the sea instead of dropping from white to grey.
    float low = uIsland == 0 ? 1.0 - smoothstep(0.08, 0.45, Ls.y) : 0.0;
    // The glint is mild, as in the user's reference picture of a pond: a
    // soft warm core with a wide glow round it (the bloom does the rest),
    // not a cluster of hard white sparks where every facet that faces the
    // sun flashes (a core to the power 1400 at 70 times the light did).
    // (a GGX lobe, rougher with distance, so the glint is one silky,
    // cohesive patch with soft tails, from #81)
    float nl = max(dot(N, Ls), 0.0);
    float isDay = smoothstep(0.02, 0.25, uSunColor.g);
    float rough = mix(0.028, 0.068, smoothstep(14.0, 140.0, dist)) + low * 0.028;
    float spec = (waterGgx(nh, rough) * mix(0.035, 0.11, isDay) +
                  pow(nh, mix(68.0, 38.0, low)) * mix(0.10, 0.36, isDay)) * nl;
    vec3 warmPath = vec3(0.0);
    if (low > 0.001) {
        vec2 sp1 = mat2(0.84, 0.54, -0.54, 0.84) * (P.xz * 1.6) + vec2(uTime * 0.9, -uTime * 0.6);
        vec2 sp2 = mat2(-0.46, 0.89, -0.89, -0.46) * (P.xz * 2.9) + vec2(-uTime * 1.1, uTime * 0.8);
        vec2 micro = (noiseSlope(sp1) * 0.10 + noiseSlope(sp2) * 0.07) * (1.0 - smoothstep(150.0, 450.0, dist));
        float nhSpark = max(dot(normalize(vec3(N.x - micro.x, N.y, N.z - micro.y)), H), 0.0);
        float band = pow(nh, 9.0); // the width of the path
        // (no glitter on sheltered water, which has no such chop)
        spec += pow(nhSpark, 220.0) * 7.0 * band * low * (1.0 - seaCalm);
        float sunSide = pow(max(dot(Rworld, Ls), 0.0), 5.0);
        warmPath = uLightColor * vec3(1.0, 0.6, 0.3) * (sunSide * 0.9 + band * 0.6) * low;
    }
    // (hardly any on the bend over an edge and down a fall, where the
    // midday sun would make a white band across the water)
    float glints = uIsland != 0 ? mix(0.1, 1.0, smoothstep(0.93, 0.995, faceN.y)) : 1.0;
    vec3 glintColour = uLightColor * mix(vec3(1.0, 0.93, 0.82), vec3(1.0, 0.78, 0.5), low);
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
    if (uIsland != 0)
        col = mix(col, vec3(dot(col, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.94, 1.04, 1.0), 0.22);
    // Fade in over the first few centimetres so the shore line is soft.
    col = mix(refr, col, smoothstep(0.0, 0.25, thickness));

    float f = dist * uFogDensity;
    // into the sky at the horizon behind it, as the land does
    col = mix(horizonSky(-V, uHorizon, uSunDir, uSunColor, uDusk), col, exp(-f * f));
    gl_FragColor = vec4(col, 1.0);
}
)GLSL";

const char *const kCompositeFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform sampler2D uRays;
uniform int uBloomOn;
uniform vec3 uRayColor;
uniform float uExposure;
uniform float uVibrance;   // > 1 deepens the colours (under water)

// Narkowicz's fit of the ACES filmic curve.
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
    c = mix(c, vec3(lum) + (c - vec3(lum)) * 0.85, teal * 0.45);
    c = clamp(c, 0.0, 1.0);
    vec2 q = vUv - 0.5;
    c *= 1.0 - dot(q, q) * 0.35;
    gl_FragColor = vec4(c, 1.0);
}
)GLSL";
// ---------------------------------------------------------------------
// The Vulkan versions
// ---------------------------------------------------------------------

namespace
{
bool wordChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// `text` with every whole word `from` (not part of a longer name) made `to`.
std::string replaceWord(const std::string &text, const std::string &from, const std::string &to)
{
    std::string out;
    size_t at = 0;
    for (;;)
    {
        const size_t found = text.find(from, at);
        if (found == std::string::npos)
        {
            out.append(text, at, std::string::npos);
            return out;
        }
        const size_t end = found + from.size();
        const bool inWord =
            (found > 0 && wordChar(text[found - 1])) || (end < text.size() && wordChar(text[end]));
        out.append(text, at, found - at);
        out += inWord ? from : to;
        at = end;
    }
}

struct Declared
{
    std::string type, name;
    int count = 1;
};

// Takes the `keyword` declarations (uniform or varying) out of `text`, each
// one a line of its own ("uniform vec3 uSunDir; // a comment"), adding the
// ones not seen before to `list`. False, with `error`, for one in another
// form, or declared twice differently.
bool takeOut(std::string &text, const std::string &keyword, std::vector<Declared> &list,
             std::string &error)
{
    std::istringstream in(text);
    std::string line, out;
    const std::string start = keyword + " ";
    while (std::getline(in, line))
    {
        const size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line.compare(first, start.size(), start) != 0)
        {
            out += line;
            out += '\n';
            continue;
        }
        const std::string rest = line.substr(first + start.size());
        const size_t semicolon = rest.find(';');
        Declared d;
        std::string more;
        std::istringstream words(rest.substr(0, semicolon));
        if (semicolon == std::string::npos || !(words >> d.type >> d.name) || (words >> more))
        {
            error = "cannot read \"" + line + "\"";
            return false;
        }
        const size_t bracket = d.name.find('[');
        if (bracket != std::string::npos)
        {
            // a number of elements, written as digits (no constant's name)
            const std::string size = d.name.substr(bracket + 1);
            const size_t digits = size.find_first_not_of("0123456789");
            d.count = std::atoi(size.c_str());
            if (digits == 0 || digits == std::string::npos || size.substr(digits) != "]" ||
                d.count < 1)
            {
                error = "cannot read the array size in \"" + line + "\"";
                return false;
            }
            d.name.erase(bracket);
        }
        bool seen = false;
        for (const Declared &e : list)
            if (e.name == d.name)
            {
                seen = true;
                if (e.type != d.type || e.count != d.count)
                {
                    error = d.name + " is declared twice, differently";
                    return false;
                }
            }
        if (!seen)
            list.push_back(d);
    }
    text = out;
    return true;
}

// std140: where a uniform of this type starts (a multiple of this) and
// how many bytes it takes. An array's elements each start on 16 bytes.
bool std140(const Declared &d, uint32_t &align, uint32_t &size)
{
    static const struct
    {
        const char *type;
        uint32_t align, size;
    } kTypes[] = {{"float", 4, 4},  {"int", 4, 4},    {"bool", 4, 4},  {"vec2", 8, 8},
                  {"vec3", 16, 12}, {"vec4", 16, 16}, {"mat4", 16, 64}};
    for (const auto &t : kTypes)
        if (d.type == t.type)
        {
            align = t.align;
            size = t.size;
            if (d.count > 1)
            {
                const uint32_t stride = (size + 15u) / 16u * 16u;
                align = 16;
                size = stride * static_cast<uint32_t>(d.count);
            }
            return true;
        }
    return false;
}

// What OpenGL's GLSL 1.20 and Vulkan's GLSL 4.50 spell differently.
// The sea's vertices have no texture coordinates and no normal (the finer
// mesh and the water on land, which use them, come in steps 8b and 8c):
// those read as constants.
const char *const kRenames[][2] = {
    {"texture2DLod", "textureLod"},
    {"texture3DLod", "textureLod"},
    {"texture2D", "texture"},
    {"texture3D", "texture"},
    {"shadow2D", "texture"}, // one float: its .r is still that float
    {"gl_FragColor", "glFragColor"},
    {"gl_Vertex", "glVertex"},
    {"gl_ProjectionMatrix", "glProjectionMatrix"},
    {"gl_ModelViewMatrix", "glModelViewMatrix"},
    {"gl_MultiTexCoord0", "vec4(0.0)"},
    {"gl_MultiTexCoord1", "vec4(0.0, 0.0, 0.0, 1.0)"},
    {"gl_Normal", "vec3(0.0, 1.0, 0.0)"},
};

std::string joined(const std::vector<const char *> &parts)
{
    std::string text;
    for (const char *part : parts)
        text += part;
    return text;
}

const char *const kNote =
    "// Made by SeaGlsl::port() (src/SeaGlsl.cpp) from OpenGL's GLSL for\n"
    "// PostEffects: do not edit. Change the GLSL there, then run\n"
    "// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.\n";
} // namespace

const Member *Port::member(const std::string &name) const
{
    for (const Member &m : block)
        if (m.name == name)
            return &m;
    return nullptr;
}

Port port(Program program)
{
    std::vector<const char *> vertexParts, fragmentParts;
    bool flip = false;
    switch (program)
    {
    case Program::Sky:
        vertexParts = {kQuadVertex};
        fragmentParts = {kNoise, kSkyHorizonGlsl, kSkyFragment};
        break;
    case Program::Water:
        vertexParts = {kNoise,         kOceanWavesGlsl,         kLandWaterMotionGlsl,
                       kCoastWaveGlsl, kWaterSurfaceVertexGlsl, kWaterVertex};
        fragmentParts = {kNoise,
                         kOceanWavesGlsl,
                         kSsrGlsl,
                         kCoastWaveGlsl,
                         kSkyHorizonGlsl,
                         kWaterHelpers,
                         kWaterSurfaceFragmentGlsl,
                         kWaterFragment,
                         kWaterFragmentTail};
        break;
    case Program::Tonemap:
        vertexParts = {kQuadVertex};
        fragmentParts = {kCompositeFragment};
        flip = true;
        break;
    }
    Port result;
    std::string vertex = joined(vertexParts), fragment = joined(fragmentParts);
    std::vector<Declared> uniforms, varyings;
    if (!takeOut(vertex, "uniform", uniforms, result.error) ||
        !takeOut(fragment, "uniform", uniforms, result.error) ||
        !takeOut(vertex, "varying", varyings, result.error) ||
        !takeOut(fragment, "varying", varyings, result.error))
        return result;
    for (const auto &rename : kRenames)
    {
        vertex = replaceWord(vertex, rename[0], rename[1]);
        fragment = replaceWord(fragment, rename[0], rename[1]);
    }

    // The block: OpenGL's matrices first (when the vertex shader uses
    // them), then the uniforms in the order they come.
    std::vector<Declared> block;
    for (const char *matrix : {"glProjectionMatrix", "glModelViewMatrix"})
        if (replaceWord(vertex, matrix, "") != vertex)
            block.push_back({"mat4", matrix, 1});
    for (const Declared &u : uniforms)
        if (u.type.compare(0, 7, "sampler") == 0)
            result.samplers.push_back({u.type, u.name});
        else
            block.push_back(u);
    uint32_t at = 0;
    for (const Declared &d : block)
    {
        uint32_t align = 0, size = 0;
        if (!std140(d, align, size))
        {
            result.error = "no std140 rule for " + d.type;
            return result;
        }
        at = (at + align - 1) / align * align;
        Member m;
        m.type = d.type;
        m.name = d.name;
        m.count = d.count;
        m.offset = at;
        result.block.push_back(m);
        at += size;
    }
    result.blockSize = (at + 15u) / 16u * 16u;

    std::string head = "#version 450\n";
    head += kNote;
    if (!block.empty())
    {
        head += "layout(set = 0, binding = 0, std140) uniform SeaData\n{\n";
        for (const Declared &d : block)
            head += "    " + d.type + " " + d.name +
                    (d.count > 1 ? "[" + std::to_string(d.count) + "]" : std::string()) + ";\n";
        head += "};\n";
    }
    for (size_t i = 0; i < result.samplers.size(); ++i)
        head += "layout(set = 0, binding = " + std::to_string(i + 1) + ") uniform " +
                result.samplers[i].type + " " + result.samplers[i].name + ";\n";
    std::string vertexHead = head, fragmentHead = head;
    if (replaceWord(vertex, "glVertex", "") != vertex)
        vertexHead += "layout(location = 0) in vec4 glVertex;\n";
    for (size_t i = 0; i < varyings.size(); ++i)
    {
        const std::string location = "layout(location = " + std::to_string(i) + ") ";
        vertexHead += location + "out " + varyings[i].type + " " + varyings[i].name + ";\n";
        fragmentHead += location + "in " + varyings[i].type + " " + varyings[i].name + ";\n";
    }
    fragmentHead += "layout(location = 0) out vec4 glFragColor;\n";
    if (flip)
    {
        // Vulkan's window has y down the screen, OpenGL's up it: the same
        // quad, turned over once OpenGL's main() has placed it.
        const size_t main = vertex.rfind("void main()");
        if (main == std::string::npos)
        {
            result.error = "the vertex shader has no \"void main()\" to turn over";
            return result;
        }
        vertex.replace(main, 11, "void glMain()");
        vertex += "\n// Vulkan's y runs down the window\nvoid main()\n{\n    glMain();\n"
                  "    gl_Position.y = -gl_Position.y;\n}\n";
    }
    result.vertex = vertexHead + vertex;
    result.fragment = fragmentHead + fragment;
    return result;
}

std::vector<ShaderFile> shaderFiles()
{
    const Port sky = port(Program::Sky), water = port(Program::Water),
               tonemap = port(Program::Tonemap);
    return {{"src/shaders/seaQuad.vert", sky.vertex},
            {"src/shaders/sky.frag", sky.fragment},
            {"src/shaders/sea.vert", water.vertex},
            {"src/shaders/sea.frag", water.fragment},
            {"src/shaders/tonemap.vert", tonemap.vertex},
            {"src/shaders/tonemap.frag", tonemap.fragment}};
}
} // namespace SeaGlsl
