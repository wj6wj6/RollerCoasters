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
#include "SeaGlsl.h"
#include "SeaPlan.h"
#include "LandWaterMotion.h"
#include "MaterialOptics.h"
#include "Materials.h"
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
using SeaGlsl::kCoastWaveGlsl;
using SeaGlsl::kCompositeFragment;
using SeaGlsl::kNoise;
using SeaGlsl::kQuadVertex;
using SeaGlsl::kSkyFragment;
using SeaGlsl::kSsrGlsl;
using SeaGlsl::kWaterFragment;
using SeaGlsl::kWaterFragmentTail;
using SeaGlsl::kWaterHelpers;
using SeaGlsl::kWaterVertex;

// The ocean's eight Gerstner waves live in UnderwaterOptics.h (kOceanWavesGlsl)
// so the water surface and underwater caustics/light shafts stay in lockstep.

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

// Reflections on special materials (Materials.h): gold, steel, ice, gems.
// The light shader has left out what they mirror and written, for each
// pixel made of one, how much reaches the eye and how rough it is (the
// second colour target, MaterialOptics.h). Here the mirrored ray is traced
// through what is on screen as for the sea; where it finds nothing, the sky
// (blurred as rough as the surface is) takes its place. Added on top.
const char *kMaterialFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uMaterial;
uniform mat4 uInvView;
uniform vec2 uTexel;
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform float uDusk;
uniform vec3 uSkyAmbient;
uniform vec3 uGroundAmbient;

void main()
{
    vec4 m = texture2D(uMaterial, vUv);
    float skyLight, rough, coloured;
    if (!materialUnpack(m.a, skyLight, rough, coloured) || dot(m.rgb, vec3(1.0)) < 0.002)
        discard;
    float d = texture2D(uDepth, vUv).r;
    if (d >= 1.0)
        discard;
    vec3 P = viewPos(vUv, d);
    // Normal from the depth buffer, using the nearer neighbour on each axis
    // (so a block's edge does not bend it).
    vec3 px = viewPos(vUv + vec2(uTexel.x, 0.0), texture2D(uDepth, vUv + vec2(uTexel.x, 0.0)).r) - P;
    vec3 nx = P - viewPos(vUv - vec2(uTexel.x, 0.0), texture2D(uDepth, vUv - vec2(uTexel.x, 0.0)).r);
    vec3 py = viewPos(vUv + vec2(0.0, uTexel.y), texture2D(uDepth, vUv + vec2(0.0, uTexel.y)).r) - P;
    vec3 ny = P - viewPos(vUv - vec2(0.0, uTexel.y), texture2D(uDepth, vUv - vec2(0.0, uTexel.y)).r);
    vec3 N = normalize(cross(abs(px.z) < abs(nx.z) ? px : nx, abs(py.z) < abs(ny.z) ? py : ny));
    vec3 toEye = -normalize(P);
    if (dot(N, toEye) < 0.0)
        N = -N;
    vec3 R = reflect(-toEye, N);

    mat3 invRot = mat3(uInvView[0].xyz, uInvView[1].xyz, uInvView[2].xyz);
    vec3 worldR = normalize(invRot * R);
    vec3 allRound = mix(uGroundAmbient, uSkyAmbient, worldR.y * 0.5 + 0.5);
    // (under a partial roof the low sky is the first hidden, as in the
    // light shader)
    vec3 sky = materialSky(worldR, rough, uZenith, uHorizon, uSunDir, uSunColor, uDusk, allRound,
                           materialGround(uHorizon, uGroundAmbient, uSunColor)) *
               (skyLight * mix(skyLight, 1.0, max(worldR.y, 0.0)));

    // Traced only where the surface is smooth enough to mirror things; a
    // rougher one takes the mean of rays spread as wide as it is rough.
    float sharp = 1.0 - smoothstep(0.3, 0.55, rough);
    vec4 hit = vec4(0.0);
    if (sharp > 0.0) {
        hit = traceReflection(P + N * 0.05, R, N);
        if (rough > 0.06) {
            vec3 side = normalize(cross(N, abs(N.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
            vec3 up = cross(N, side);
            float spread = rough * 0.35;
            vec4 a = traceReflection(P + N * 0.05, normalize(R + side * spread), N);
            vec4 b = traceReflection(P + N * 0.05, normalize(R - side * spread + up * spread), N);
            vec4 c = traceReflection(P + N * 0.05, normalize(R - up * spread), N);
            // where a ray finds nothing it sees the sky
            vec3 sum = hit.rgb * hit.a + a.rgb * a.a + b.rgb * b.a + c.rgb * c.a;
            float w = hit.a + a.a + b.a + c.a;
            hit = vec4(w > 0.0 ? sum / w : vec3(0.0), w * 0.25);
        }
        hit.a *= sharp;
    }
    gl_FragColor = vec4(m.rgb * materialMirrored(mix(sky, hit.rgb, hit.a), coloured), 0.0);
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
    float maxDist = min(wdist, 145.0);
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
        float beam = shaftFromMap(s, depth);
        float surfaceFade = smoothstep(0.0, 1.0, depth);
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
    float cosTheta = dot(V, lr);
    float g = 0.58;
    float hg = (1.0 - g * g) / (4.0 * pow(max(1.0 + g * g - 2.0 * g * cosTheta, 0.05), 1.5));
    float upBias = 0.68 + 0.48 * smoothstep(-0.25, 0.55, V.y);
    float phase = (0.16 + 0.84 * hg) * upBias;
    shafts *= uLightColor * phase * 0.021;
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
    vec3 water = openWater(V, normalize(uLightDir), uLightColor, uShallowColor, uDeepColor);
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
    // How open the sky round the sun is: shafts show where something hides
    // part of it (leaves, a ridge); with the sun in plain view over the sea
    // the whole bright sky round it summed into one milky veil over
    // everything looking towards a low sun.
    // (six round each of two rings, the outer turned half a step; the
    // step was a third of a turn, which took three points twice over)
    float open = 0.0;
    for (int k = 0; k < 12; ++k) {
        float a = float(k) * 1.0471976 + (k < 6 ? 0.0 : 0.5235988);
        float r = k < 6 ? 0.035 : 0.09;
        vec2 o = uSunUV + vec2(cos(a) / uAspect, sin(a)) * r;
        open += texture2D(uDepth, clamp(o, 0.001, 0.999)).r >= 0.99999 ? 1.0 : 0.0;
    }
    light *= mix(1.0, 0.25, smoothstep(0.55, 0.95, open / 12.0));
    gl_FragColor = vec4(vec3(light / float(steps)), 1.0);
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

// The surface's grids: SeaPlan.h.
const int kFineWaterCells = SeaPlan::kFineCells;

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
    m_materialProgram = 0;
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
    {
        const char *vertex[1] = {kQuadVertex};
        const char *fragment[4] = {kSsrGlsl, kSkyHorizonGlsl, kMaterialOpticsGlsl,
                                   kMaterialFragment};
        m_materialProgram = makeProgramParts(vertex, 1, fragment, 4, "material reflections");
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
           m_wetProgram && m_murkProgram && m_materialProgram && m_coastSdf;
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

void PostEffects::beginMaterials()
{
    if (!m_materialTarget)
        return;
    // the light shader writes gl_FragData[1] into it; clear it to "no
    // material" first (the sky drawn before left nothing there)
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
    float sunColor[3] = {0.0f, 0.0f, 0.0f};
    if (sky.sunDir[1] > 0.0f)
        for (int i = 0; i < 3; ++i)
            sunColor[i] = sky.lightColor[i];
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
    glBegin(GL_QUADS);
    for (size_t i = 0; i + 2 < quads.size(); i += 3)
        glVertex3f(quads[i], quads[i + 1], quads[i + 2]);
    glEnd();
    glEndList();
}

// The finer mesh: cells grow from the middle out, with no seams between
// sizes; each vertex carries its cell's width in texture coordinate s.
void PostEffects::buildFineWaterMesh()
{
    const float reach = SeaPlan::gridReach();
    const float horizon = SeaPlan::kHorizon;
    const float y = waterLevel;
    const float a = SeaPlan::kFineLinear;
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
        float sunColor[3];
        SeaPlan::sunColour(sky, sunColor);
        glUniform3fv(m_waterLoc.sunDir, 1, sky.sunDir);
        glUniform3fv(m_waterLoc.moonDir, 1, sky.moonDir);
        glUniform3fv(m_waterLoc.sunColor, 1, sunColor);
        glUniform1f(m_waterLoc.day, sky.day);
        glUniform1f(m_waterLoc.dusk, sky.dusk);
        glUniform1f(m_waterLoc.night, sky.night);
        glUniform1f(m_waterLoc.overcast, sky.overcast);
        glUniform1f(m_waterLoc.waterLevel, waterLevel);
    }
    glUniform1f(m_waterLoc.fogDensity, SeaPlan::fogDensity(orthographic, sky.sunDir[1], rain));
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

    // Put the fine grid where the camera is looking (SeaPlan), snapped to
    // the cell size so the vertices do not swim as the camera moves.
    const float reach = SeaPlan::gridReach();
    float cx, cz;
    SeaPlan::gridCentre(invView, waterLevel, orthographic, cx, cz);
    // the wave equation's grid stays round the same place; its steps due
    // run now, before the scene is copied (they draw into frame buffers
    // of their own)
    const bool fine = m_surface.model() != WaveModel::Gerstner;
    m_surface.simulate(time, cx, cz);
    // (the night glow's copy only when the shader will read it: above the
    // sea once the dusk has faded)
    copyScene(!underwater && lighting.sky().night > 0.0f);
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
    coverMaterials(true);
    scene.drawSurfaceWater();
    coverMaterials(false);
    glBindTexture(GL_TEXTURE_2D, 0);
    glPopAttrib();

    bindTexture(kMurkUnit, 0);
    unbindTextures(5);
    glUseProgram(0);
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
        if (clip[3] > 0.0f && sky.sunUp && !underwater)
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
    glUniform1f(m_compositeLoc.exposure, SeaPlan::exposure(sky, underwater));
    glUniform1f(m_compositeLoc.vibrance, SeaPlan::vibrance(underwater));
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

    // Special materials' reflections traced on screen: not from under the
    // water (its own pass draws what is seen there) nor in the top view.
    const bool tracedMaterials =
        frame.materials != nullptr &&
        frame.materialReflections == static_cast<int>(Materials::Reflections::Screen) &&
        !underwater && !frame.orthographic && effects.materialsReady();
    {
        PerfScope phase(PerfStage::Scene);
        effects.beginScene();
        effects.drawSky(sky, frame.time);
        if (tracedMaterials)
            effects.beginMaterials();
        LightingFrame scenePass = frame;
        scenePass.materialsInPost = tracedMaterials;
        lighting.begin(scenePass);
        scene.drawGround();
        if (toggles.water)
            scene.drawUnderwater(false);
        scene.waterLater = true; // drawn below, as the sea is
        scene.drawObjects(false);
        scene.waterLater = false;
        lighting.end();
        effects.endMaterials();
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
    // after the water, so the rails over the sea mirror the sea and not the
    // sea bed under it (what is under the water traces nothing)
    if (tracedMaterials)
        effects.applyMaterialReflections(lighting);
    if (frame.rain > 0.01f && !underwater && !frame.orthographic)
        effects.drawRain(sky, frame.time, frame.rain);
    if (underwater)
        effects.applyUnderwater(lighting, frame.time);
    effects.finish(sky, toggles.bloom, underwater);
}
