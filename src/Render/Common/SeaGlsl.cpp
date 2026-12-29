/************************************************************************
     File:        SeaGlsl.cpp

     Comment:     See SeaGlsl.h. Moved here from PostEffects.cpp as they
                  were (step 8 of the move to Vulkan).

*************************************************************************/
#include "SeaGlsl.h"

#include "LandWaterMotion.h"
#include "MaterialOptics.h"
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

// SeaPlan::Tunnel. The diagonal selects a short chord, then projection
// onto it gives the perpendicular section even at a bend. Extend the
// optical mask into the solid shell and deck to cover stepped block faces.
const char *const kTunnelUniform = "\nuniform vec4 uTunnel[66];\n";
const char *const kTunnel = R"GLSL(bool inTunnel(vec3 p)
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
)GLSL";

// Keep the surface and Snell window under the sea. For a dry camera
// integrate only from the glass (or the broken end) to the visible hit.
// Most rays stop inside. Bound the search for sky and very distant hits.
const char *const kDryPath = R"GLSL(
uniform int uDryEye;
float dryPath(vec3 eye, vec3 dir, float distanceToHit)
{
    if (uDryEye == 0)
        return 0.0;
    if (inTunnel(eye + dir * distanceToHit))
        return distanceToHit;
    float lo = 0.0, hi = min(distanceToHit, 320.0);
    for (int i = 0; i < 8; ++i) {
        float mid = (lo + hi) * 0.5;
        if (inTunnel(eye + dir * mid))
            lo = mid;
        else
            hi = mid;
    }
    return (lo + hi) * 0.5;
}
)GLSL";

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
// "hash without sine"). Nearly: (p3.x + p3.y) * p3.z reaches ~10^4, so
// one driver's last bit can still carry it over a whole number, and
// fract() jumps from 0.999 to 0.001 (Mesa's OpenGL and Vulkan compilers
// add up the dot() in different orders: a cloud or a bundle of light
// shafts came and went, step 8d). The last fract() is folded,
// abs(h * 2 - 1): still even over 0..1, but 0.999 and 0.001 both give
// 0.998, so a last bit moves the value by a last bit, never by a jump.
const char *const kNoise = R"GLSL(
float hash2(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}
float hash3(vec3 p)
{
    vec3 p3 = fract(p * 0.1031);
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
)GLSL";

const char *const kSkyFragment = R"GLSL(
varying vec2 vUv;
uniform mat4 uInvViewProj;
uniform int uCloudQuality; // Clouds: -1 none, 0 plain, 1 fine (RenderPlan::clouds)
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
    // Below the horizon: the haze the sea fades into before it ends
    // (aerialFog()), so seen from high up there is no edge where it stops.
    if (y < 0.0) {
        gl_FragColor = vec4(hazeColour(ray, uHorizon, uSunDir, uSunColor, uDusk, uOvercast), 1.0);
        return;
    }

    vec3 col = skyGradient(uHorizon, uZenith, sqrt(skyUp(y)), uDusk);

    // The golden hour: the band of sky along the horizon glows orange on
    // the sun's side and rose to violet on the other (SkyHorizon.h: the fog
    // over the sea and the land takes the same colour at the horizon), and
    // fades upwards over a wide band.
    float band = exp(-skyUp(y) * 3.0);
    // (both with the dusk squared, as the horizon's colour is (SunLight's
    // skyColor()): the orange and violet laid half over the blue sky greyed
    // it, and an hour before sunset the whole sky looked milky)
    float golden = uDusk * uDusk;
    col = mix(col, horizonWarm(ray, uSunDir), band * golden * 0.9);
    // higher up the golden-hour sky turns a dark wine red (the user's
    // sunset reference: the dusky blue before made a pastel evening)
    col = mix(col, vec3(0.10, 0.03, 0.055), (1.0 - band) * golden * 0.7);

    // Sun: a square, as in a block game, with a glow round it that is wider
    // and warmer at dusk.
    vec3 east = normalize(cross(vec3(0.0, 1.0, 0.0), uSunDir));
    vec3 north = cross(uSunDir, east);
    float cs = max(dot(ray, uSunDir), 0.0);
    col += uSunColor * pow(cs, 400.0) * 2.0 + sunGlow(ray, uSunDir, uSunColor, uDusk);
    // (and the haze's own glow, all of it at the horizon and thinning out
    // above: without it the sky met the haze below the horizon in a line)
    col += hazeSun(ray, uSunDir, uSunColor, uDusk, uOvercast) * exp(-skyUp(y) * 6.0);
    if (cs > 0.99) {
        vec2 q = abs(vec2(dot(ray, east), dot(ray, north)));
        // (low in the sky a warm gold, not a white square: the light it
        // sends has lost its blue on the long way through the air; and
        // dimmer, or every channel clipped to white whatever its colour;
        // but not as dim as the light it sends, which fades with the day:
        // on the horizon the square was lost in the glow round it while the
        // land was still lit by it) (at dusk brighter again, a blazing
        // square in its glow as in the user's sunset reference: the light it
        // sends is dim by then, and the square was a dull ember)
        vec3 disc = vec3(1.0, 0.85 + 0.15 * uDay, 0.5 + 0.5 * uDay) * mix(vec3(1.0), vec3(1.0, 0.62, 0.3), uDusk);
        col += uSunColor * disc * (1.0 - smoothstep(0.034, 0.037, max(q.x, q.y))) * mix(18.0, 30.0, uDusk) *
               max(1.0, 0.45 / max(uDay, 0.01));
    }

    // Moon: a pale square with darker patches (its seas), a soft halo, and
    // two layers of tinted stars plus a delicate Milky Way band on clear nights.
    // (the moon as the sun's square sinks, the stars once the sky is dark:
    // skyMoonUp(), skyStarsOut())
    float night = skyMoonUp(uSunDir);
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
    col += moonGlow(ray, uMoonDir, uSunDir);
    float stars = skyStarsOut(uSunDir);
    float clearNight = stars * stars * (1.0 - uOvercast * 0.95);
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
    // (the eye, where every ray of the view starts: the point the projection
    // sends to (0, 0, 1, 0); under the water in the sea's mirrored view. The
    // Top camera's rays run side by side, w is 0 there, and each starts at
    // its own point: its mirrored view looks straight up at the clouds.)
    vec4 eye = uInvViewProj[2];
    vec3 from = abs(eye.w) > 1e-6 ? eye.xyz / eye.w : nearP.xyz / nearP.w;
    col = skyClouds(from, ray, col, uSunDir, uMoonDir, uSunColor, uZenith, uHorizon,
                    uDay, uDusk, uTime, uOvercast, uCloudQuality);

    gl_FragColor = vec4(col, 1.0);
}
)GLSL";

// Coastal shoaling wave model shared by kWaterVertex and kWaterFragment so the
// lifted 3D wave ridge, its tilted sunlit normal, breaking foam lip and shore
// impact swash stay in exact lockstep all the way into bays and shore blocks.
const char *const kCoastWaveGlsl = R"GLSL(
uniform sampler2D uCoastSdf; // continuous offshore distance (WorldShape::inland)
uniform vec4 uCoastArea; // its middle (x, z), its width in units, a texel of it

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
// Blend (3) moves the Gerstner waves' mesh and lifts it by the height
// maps' middle layer too.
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
    if (uWaveModel == 0 || uWaveModel == 3) {
        vec3 normal;
        oceanWaves(base.xz, uTime, 12.0, disp, normal); // four grid cells or longer
        if (uWaveModel == 3)
            disp.y += waveHeightVertex(base.xz, uTime, 3.0); // (SeaPlan::kGridCell)
    } else
        disp = vec3(0.0, waveHeightVertex(base.xz, uTime, gl_MultiTexCoord0.x), 0.0);
    vec2 sdfUv = (base.xz - uCoastArea.xy) / uCoastArea.z + 0.5;
    vec2 coast = texture2DLod(uCoastSdf, sdfUv, 0.0).rg;
    float sd = coast.r;
    if (sd > -9.0 && sd < 36.0) {
        float cH, cDh, cCrest, cWake, cEnv;
        coastWave(base.xz, sd, coast.g, uTime, cH, cDh, cCrest, cWake, cEnv);
        float du = uCoastArea.w;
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
)GLSL";

// Split into parts passed to glShaderSource() so every raw string literal stays
// well below MSVC's 16,380-byte literal limit (C2026).
const char *const kWaterHelpers = R"GLSL(
uniform sampler2D uMurk; // the view under the water, blurred (copyScene)
uniform float uNight;    // 1 once the sky is dark after sunset (SkyState::night)
varying vec3 vWorld;
varying vec2 vBase;
varying float vWave;
varying vec3 vFaceNormal;
varying float vStirred;
varying float vSkyLight;
uniform vec3 uGuidePos;
uniform vec3 uGuideColor;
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
uniform int uDive;         // reef entrance
uniform vec3 uDeepColor;   // colour of the water around the camera
uniform int uSsrOn;        // screen space reflections (not in the top view)
uniform int uPlanarOn;     // the mirrored picture drawn (Water Reflections: not at Off)
uniform float uRain;
uniform int uSkyOnly;      // World > Reflect: Sky, the sky map alone (no scene passes)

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
// Clouds (RenderPlan::clouds): the mirrored sky's, -1 none (and no cloud
// shadows on the water), else 0 (always plain in the reflections)
uniform int uCloudQuality;
// Ease the last strip of surface into the undistorted scene at the ride
// camera's near plane. Otherwise clipping cuts a straight line across the rail.
vec3 diveEdge(vec3 col, vec2 suv, float viewDepth)
{
    if (uDive != 0 && viewDepth < 0.95)
        return mix(texture2D(uRefraction, suv).rgb, col, smoothstep(0.5, 0.95, viewDepth));
    return col;
}
void main()
{
    vec3 P = vWorld;
    if (uIsland == 0 && inTunnel(P))
        discard;
    vec3 toCam = uCamPos - P;
    float dist = length(toCam);
    vec3 V = toCam / dist;

    vec2 suv = gl_FragCoord.xy / uScreen;
    vec3 waterView = viewPos(suv, gl_FragCoord.z);
    vec3 upView = uView[1].xyz;
    vec2 sdfUv = (vBase - uCoastArea.xy) / uCoastArea.z + 0.5;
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
    // Calm the waves far away so they do not shimmer (their slopes go into
    // the sea's roughness instead: farCalm).
    float farCalm = clamp(dist / 500.0, 0.0, 0.85);
    N = normalize(mix(N, vec3(0.0, 1.0, 0.0), farCalm));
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
)GLSL"
                                   R"GLSL(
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
        gl_FragColor = vec4(diveEdge(col, suv, -waterView.z), 1.0);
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
    if (uIsland != 0) {
        vec3 side = cross(dFdx(P), dFdy(P));
        if (dot(side, faceN) < 0.0)
            side = -side;
        if (dot(side, V) < 0.0) {
            // (bent less where it lies close behind the face: at the foot of a
            // fall the bent look went past its edge, to the bare sky, a thin
            // bright line along it)
            float behind = length(viewPos(suv, texture2D(uDepth, suv).r) - waterView);
            vec2 bend = (N.xz - faceN.xz) * 0.024 * smoothstep(0.0, 4.0, behind);
            vec2 iuv = clamp(suv - bend, vec2(0.002), vec2(0.998));
            if (texture2D(uDepth, iuv).r < gl_FragCoord.z)
                iuv = suv;
            vec3 outside = uSkyOnly != 0 ? skyEnv(-V) : texture2D(uRefraction, iuv).rgb;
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
            gl_FragColor = vec4(mix(inside, inside * 0.55 + own * 1.6, graze), 1.0);
            return;
        }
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
        // (on a fall its streaks waver what is behind it a little, as
        // water does, not as glass)
        ruv = suv + distort * mix(mix(1.2, 2.6, smoothstep(0.3, 3.0, straight)), 0.8, fall);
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
    float vertDepth = max(0.0, dot(waterView - bedView, upView));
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
    vec3 scatterColour = uIsland != 0 ? vec3(0.003, 0.020, 0.017) : vec3(0.0020, 0.030, 0.068);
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
    float looksDeep = uIsland != 0 ? seenThrough * mix(1.6, 3.2, smoothstep(1.0, 4.0, seenThrough)) + mix(1.0, 2.0, fall)
                                   : mix(thickness, max(0.0, smoothPath + coastNoise * 0.55), 0.72);
    // (the water on land a clear teal-green: the green of its bed shows
    // through it, the blue goes first after the red)
    // (over the shore's sand the sea keeps more of the sand's warmth and
    // takes a little of its blue as well: a soft aquamarine, as the shallows
    // of a sandy beach, not the neon cyan that took all the red first)
    vec3 extinction = uIsland != 0 ? vec3(0.55, 0.13, 0.20)
                                   : mix(vec3(0.24, 0.062, 0.042), vec3(0.16, 0.05, 0.056), shallowMask);
    vec3 absorb = exp(-looksDeep * extinction);
    if (uIsland == 0)
        refr *= exp(-looksDeep * mix(vec3(0.12, 0.03, 0.0), vec3(0.08, 0.02, 0.01), shallowMask));
    else
        refr *= 0.8; // (a pond's bed is a little dimmer through it than in the open air)
    vec3 body = refr * absorb + scatter * (1.0 - absorb);
    // Under rain clouds the sea loses its sapphire: no sun on it and a grey
    // sky over it turn it a dark slate blue-green, not the clear day's blue
    // under a grey sky.
    if (uIsland == 0)
        body = mix(body, vec3(dot(body, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.78, 1.0, 1.08),
                   0.6 * uOvercast);
)GLSL";

// (in two string literals: MSVC takes one of at most 16380 bytes)
const char *const kWaterFragmentTail = R"GLSL(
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
    // Sky mapping: what is seen through the water is the sky box along the
    // refracted ray, not the scene drawn behind it, at a set depth.
    bool skyMapped = uSkyOnly != 0 && uUnder == 0;
    if (skyMapped) {
        refr = skyEnv(refract(-V, N, 0.75));
        absorb = exp(-(uIsland != 0 ? 1.5 : 5.0) * extinction);
        body = refr * absorb + scatter * (1.0 - absorb);
        thickness = 1.0;
    }
    // A wave's trough can tip a grazing reflection just under the horizon,
    // where it would dive into the bed and punch a hole of bright sky in the
    // mirror: such a ray is bounced back up off the water (from #81).
    vec3 Rworld = reflect(-V, N);
    if ((uIsland == 0 || fall < 0.5) && Rworld.y < 0.02)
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
    if (uIsland == 0) {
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
    } else if (uIsland == 0 && !pictured) {
        // (Water Reflections Off: nothing mirrored, the sky alone)
        refl = skyDomeColor(skyFrom, Rsky, uHorizon, uZenith, uSunDir, uMoonDir, uSunColor, uDay,
                            uDusk, uTime, uOvercast, uCloudQuality);
    } else if (uIsland == 0) {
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
    if (uIsland == 0 && uPlanarOn != 0) {
        vec3 planar = texture2D(uReflection, clamp(suv + distort * 1.35, vec2(0.002), vec2(0.998))).rgb;
        refl = mix(refl, planar, smoothstep(0.0, 0.6, uNight));
    }
#endif
    if (uSsrOn != 0) {
        mat3 viewRot = mat3(uView[0].xyz, uView[1].xyz, uView[2].xyz);
        vec3 plane = uIsland != 0 ? faceN : vec3(0.0, 1.0, 0.0);
        vec4 hit = traceReflection(waterView, viewRot * Rmirror, viewRot * plane);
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
    // (seen from high up, the far sea mirrors only about half of the pale sky
    // over the horizon: its waves, too small to see there, show the camera
    // their fronts, which are clearer; as the mirror it is when calmed
    // (farCalm) it was as pale as the sky and the horizon was lost)
    if (uIsland == 0)
        fresnel *= 1.0 - 0.6 * farCalm * skyHigh(uCamPos.y - uWaterLevel);
    fresnel *= 1.0 - 2.4 * fall * (1.0 - fall); // the bend over an edge mirrors less of the sky
    vec3 col = mix(body, refl, fresnel);
    // (all of it the night's, once the dusk has faded: by day and at dusk
    // the sea skips the lookups, and the sunset mirrored in it is not taken
    // for lamplight)
    float nightR = uNight * uNight;
    // (both read the scene: the view under the water and the mirrored view)
    if (uIsland == 0 && nightR > 0.0 && !skyMapped) {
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
        // (none with Water Reflections Off: nothing mirrored, and the
        // mirrored picture neither drawn nor read)
        vec3 streak = vec3(0.0);
        for (int k = 1; k <= 6 && uPlanarOn != 0; ++k) {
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
    float low = uIsland == 0 ? 1.0 - smoothstep(0.08, 0.45, Ls.y) : 0.0;
    float nl = max(dot(N, Ls), 0.0);
    float rough = mix(0.028, 0.08, smoothstep(14.0, 140.0, dist)) + low * 0.028;
    // Toward the horizon, where a pixel spans many waves, the sun's glint
    // is worked out on the level sea (the waves' mean) with the roughness
    // above standing in for them: one bright, unbroken column under the sun,
    // as in the user's glitter reference, that breaks into flashes nearer
    // in. (On each wave's own slope it was a broken strip of bars.)
    float farSea = (1.0 - smoothstep(0.0, 0.15, V.y)) * isDay * (uIsland == 0 ? 1.0 : 0.0);
    // The waves calmed far away still tilt the sea within each pixel: what
    // their slopes lost goes into the roughness, so seen from high up the far
    // sea is no flat mirror with the sun a speck in it but has a wide glint.
    // (not for the column toward the horizon, which keeps its own width)
    if (uIsland == 0)
        rough = sqrt(rough * rough + 0.26 * farCalm * farCalm * (1.0 - farSea));
    float nhG = max(dot(normalize(mix(N, vec3(0.0, 1.0, 0.0), farSea)), H), 0.0);
    float spec = (waterGgx(nhG, rough) * mix(0.045, 0.11, isDay) +
                  pow(nhG, mix(68.0, 38.0, low)) * mix(0.12, 0.2, isDay)) * nl;
    // (the sun's smooth glint fades toward the camera, to a tenth of it
    // close by: near, the sea is the separate flashes of the glitter below,
    // on dark water, as in the user's glitter reference, and only far off,
    // where they are too small to see one by one, do they add up to a glow)
    if (uIsland == 0)
        spec *= mix(1.0, mix(0.1, 1.0, smoothstep(10.0, 200.0, dist)), isDay);
    // Looking toward a sun that is not high, the open sea round its path
    // is a deep, clean blue, much darker than the sky, so the path and its
    // flashes stand out on it as in the user's glitter reference (the sky
    // mirrored there left it a light, milky grey that the flashes were lost
    // on). Bluer by day, keeping its colour toward sunset; not under clouds.
    // (only where the bed is lost in the water: the shallows over a reef or
    // sand, where it shows through, keep their colour)
    float pathSide = smoothstep(0.3, 0.9, -dot(V, Ls)) * (1.0 - smoothstep(0.45, 0.75, Ls.y)) * isDay *
                     (1.0 - uOvercast) * (uIsland == 0 ? 1.0 : 0.0) * (1.0 - smoothstep(0.35, 0.75, absorb.g));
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
    float glints = uIsland != 0 ? mix(0.1, 1.0, smoothstep(0.93, 0.995, faceN.y)) : 1.0;
    vec3 glintColour = sunLight *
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

)GLSL"
                                       R"GLSL(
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
        float fade = (uIsland == 0 ? 1.0 - 0.5 * seaCalm : 0.3) * (1.0 - uOvercast);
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

    // (no white on the water on land: the falls' threads of foam and the
    // froth where they land looked painted on, so the user had them taken
    // off; the water where a fall lands only ripples harder and faster)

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
    if (uIsland != 0)
        col = mix(col, vec3(dot(col, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.94, 1.04, 1.0), 0.22);
    // Fade in over the first few centimetres so the shore line is soft.
    col = mix(refr, col, smoothstep(0.0, 0.25, thickness));

    // Aerial perspective matched seamlessly to the land and sky behind it.
    col = aerialFog(col, uCamPos, P, uWaterLevel, uFogDensity, uHorizon, uSunDir, uSunColor, uDusk,
                    uOvercast);
    gl_FragColor = vec4(diveEdge(col, suv, -waterView.z), 1.0);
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
uniform float uUnder;      // 1 under water: the sea's own grade
uniform float uEntry;      // lens crossing the surface, from air to clear water
// ADR 0045: a map that sleeps in grey but for the circles woken on it (x, z,
// radius, how soft the edge is), each with a rim of light (its colour, and
// how strong), and for what has been woken before (uWakeMap, over a square:
// its middle, 1 / its side, whether there is one); uWakeOn 0 in every other
// world.
uniform int uEraOn;
uniform vec4 uEra; // warmth, mist, aurora, tunnel shade
uniform int uWakeOn;
uniform float uWakeSky; // how awake the sky is, 0 to 1
uniform vec4 uWake[4];
uniform vec4 uWakeRim[4];
uniform vec4 uWakeArea;
uniform sampler2D uWakeMap;
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;

// Narkowicz's fit of the ACES filmic curve. (AgX was tried in this PR: it
// greyed the sea and the shallows into a milky haze, so ACES stays.)
vec3 aces(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main()
{
    vec2 uv = vUv;
    if (uEntry > 0.0 && uEntry < 1.0) {
        // A curved meniscus refracts the scene most at the moving waterline.
        // Align the bloom and shafts with the same rays. No extra scene samples.
        float x = vUv.x - 0.5;
        float phase = 14.0 * x + 5.0 * uEntry;
        float edge = 1.5 * smoothstep(0.0, 0.72, uEntry) - 0.25
                   + 0.085 * x * x + 0.022 * sin(phase) + 0.009 * sin(phase * 2.7);
        float h = vUv.y - edge;
        float film = smoothstep(0.0, 0.18, uEntry) * (1.0 - smoothstep(0.55, 1.0, uEntry));
        float bend = film * exp(-38.0 * h * h);
        uv += bend * vec2(0.003 * cos(phase), 0.018 - 0.09 * h);
        uv -= (vUv - 0.5) * (0.016 * film * (1.0 - smoothstep(-0.12, 0.12, h)));
        uv = clamp(uv, 0.0, 1.0);
    }
    vec3 c = texture2D(uScene, uv).rgb;
    if (uBloomOn != 0)
        c += texture2D(uBloom, uv).rgb * 0.25;
    // the god rays, on their own (no colour: none, and not read: the
    // picture of them is only drawn when they are)
    if (dot(uRayColor, uRayColor) > 0.0)
        c += texture2D(uRays, uv).r * uRayColor;
    c = aces(c * uExposure);
    c = pow(c, vec3(1.0 / 2.2));
    c = clamp(mix(vec3(dot(c, vec3(0.2126, 0.7152, 0.0722))), c, uVibrance), 0.0, 1.0);
    if (uEraOn != 0) {
        // Preserve local colour. Cool, diffuse light gives way to warm
        // highlights as towns return. Keep the underwater grade separate.
        vec3 lit = c * mix(vec3(0.90, 0.96, 1.01), vec3(1.055, 1.015, 0.955), uEra.x);
        lit = mix(lit, vec3(0.62, 0.70, 0.77), uEra.y);
        lit += vec3(0.005, 0.065, 0.045) * uEra.z * (1.0 - c);
        c = mix(lit, c, uUnder);
    } else if (uWakeOn != 0) {
        float depth = texture2D(uDepth, uv).r;
        float awake = uWakeSky;
        vec3 rim = vec3(0.0);
        if (depth < 1.0) {
            // (the land and the sea do not wake by the sky, but at the end)
            awake = smoothstep(0.92, 1.0, awake);
            vec4 at = uInvViewProj * vec4(vec3(uv, depth) * 2.0 - 1.0, 1.0);
            at.xyz /= at.w;
            vec2 on = (at.xz - uWakeArea.xy) * uWakeArea.z + 0.5;
            if (uWakeArea.w > 0.0 && all(greaterThan(on, vec2(0.0))) && all(lessThan(on, vec2(1.0))))
                awake = max(awake, texture2D(uWakeMap, on).r);
            for (int i = 0; i < 4; ++i) {
                float away = distance(at.xz, uWake[i].xy);
                float edge = uWake[i].z - away;
                awake = max(awake, smoothstep(0.0, uWake[i].w, edge));
                float band = edge / 9.0 - 1.0;
                rim += uWakeRim[i].rgb * (uWakeRim[i].a * exp(-band * band));
            }
        }
        // Asleep: grey with a little of the night's blue, and dim; what
        // shines by itself still does.
        float grey = dot(c, vec3(0.2126, 0.7152, 0.0722));
        vec3 asleep = mix(vec3(grey), c, 0.16) * vec3(0.74, 0.84, 1.02) + vec3(0.012, 0.018, 0.030);
        awake = max(awake, smoothstep(0.80, 1.0, grey) * 0.8);
        c = clamp(mix(asleep, c, awake) + rim, 0.0, 1.0);
    }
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
        // a soft S-curve on the brightness: deeper blacks, the same whites
        // (on each channel it sank the weakest, under water the red, and
        // the morning's sea bed went a cold grey cyan)
        float lumC = clamp(dot(c, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
        c *= mix(1.0, lumC * (3.0 - 2.0 * lumC), 0.35 * uUnder);
        float edge = dot(q * vec2(1.1, 1.0), q * vec2(1.1, 1.0));
        vignette = mix(vignette, 1.0 - smoothstep(0.06, 0.5, edge) * 0.38, uUnder);
    }
    // (PostEffects' kStyleFragment takes this vignette off and puts it back:
    // its vignetteAt() must stay the same as this)
    c *= vignette;
    // Subtle 8-bit IGN dithering to eliminate banding in smooth sky gradients.
    float dither = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    c = clamp(c + (dither - 0.5) / 255.0, 0.0, 1.0);
    if (uEraOn != 0)
        c *= 1.0 - uEra.w;
    gl_FragColor = vec4(c, 1.0);
}
)GLSL";
// ---------------------------------------------------------------------
// Under the water (step 8d: moved here from PostEffects)
// ---------------------------------------------------------------------

// Under water, part 1 (half size): volumetric light shafts. Each view ray is
// marched with denser steps near the camera, checking both shadow cascades and
// modulating sunlight by broad drifting wave swells so rays stream down as
// smooth curtains rather than noisy high-frequency slices.
// Under water, part 0: the shaft map. waterShaftField() (the beams the
// waves focus, see UnderwaterOptics.h) at eight depths, over a square round
// the camera, drawn once a frame into two textures (four depths each). The
// light shafts below read it instead of working out the waves at every step
// of every pixel, which cost about 4 ms a frame at 2560x1559.
const char *const kShaftMapFragment = R"GLSL(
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

const char *const kShaftsFragment = R"GLSL(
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
uniform int uSteps;        // march steps, 40 Fancy, fewer Fast (RenderPlan::underwater)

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
    // (a constant loop bound, left early, for drivers that want one)
    const int kMaxSteps = 40;
    // (no clamp(): GLSL 1.20 has none for int, and AMD's compiler says so)
    int steps = uSteps < 1 ? 1 : (uSteps > kMaxSteps ? kMaxSteps : uSteps);
    float air = dryPath(uCamPos, V, wdist);
    float maxDist = min(wdist - air, 145.0);
    if (maxDist <= 0.0) {
        gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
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
        vec3 p = uCamPos + V * (t + air);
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
    gl_FragColor = vec4(shafts, 1.0);
}
)GLSL";

// Under water, part 2: distance fog that swallows red first, plus the shafts.
const char *const kUnderwaterFragment = R"GLSL(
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
    wdist -= dryPath(uCamPos, V, wdist);
    // Do not let the half-resolution shaft blur bleed across a rib.
    if (wdist <= 0.0) {
        gl_FragColor = vec4(col, 1.0);
        return;
    }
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
const char *const kParticleVertex = R"GLSL(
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

const char *const kParticleFragment = R"GLSL(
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

// Depth-aware separable blur for underwater light shafts and SSAO: smooths
// dither without haloing across foreground arches, trees, rails or the train.
const char *const kShaftBlurFragment = R"GLSL(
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

// ---------------------------------------------------------------------
// Bloom, god rays and the night's glow under the sea (step 9a)
// ---------------------------------------------------------------------

// The bright part of the scene, at half size: what blooms.
const char *const kBrightFragment = R"GLSL(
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

// A separable Gaussian blur, nine taps along uStep (bloom, the night glow).
const char *const kBlurFragment = R"GLSL(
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
const char *const kMurkFragment = R"GLSL(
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

// Marches from each pixel towards the sun and collects the open sky it
// passes: anything in between (trees, the train) leaves a dark streak.
const char *const kRaysFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uDepth;
uniform sampler2D uScene;
uniform vec2 uSunUV;
uniform float uAspect;

// Sky: nothing drawn there, the depth still the cleared 1 (or a bit or two
// short of it; the camera's near plane decides what any lower limit means:
// 0.99999 was 2300 units out for the Fly camera, and the sea past that, its
// glint too, was taken for sky).
float skyAt(vec2 uv)
{
    return texture2D(uDepth, uv).r >= 0.9999999 ? 1.0 : 0.0;
}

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
            float sky = skyAt(uv);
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
        open += skyAt(clamp(o, 0.001, 0.999));
    }
    // (and over the land and sea under an open sky, an eighth of that
    // again: the veil turned the dark sea round the sun's path a muddy,
    // milky brown, and there is nothing there for a shaft to come through)
    float hereSky = skyAt(vUv);
    light *= mix(1.0, mix(0.03, 0.25, hereSky), smoothstep(0.55, 0.95, open / 12.0));
    gl_FragColor = vec4(vec3(light / float(steps)), 1.0);
}
)GLSL";

// ---------------------------------------------------------------------
// Ambient occlusion and wet ground (step 9b)
// ---------------------------------------------------------------------

// How much of the sky each pixel sees (at half size): uSamples points (16
// at High, RenderPlan::ssao) probed in the hemisphere over the surface,
// from the depth alone.
const char *const kSsaoFragment = R"GLSL(
varying vec2 vUv;
uniform sampler2D uDepth;
uniform mat4 uProj;
uniform mat4 uInvProj;
uniform vec2 uTexel;
uniform float uRadius;
uniform int uSamples; // 8 to 24 (RenderPlan::kMostSsaoSamples)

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
    // A half size pixel's middle lies on the edge between two of the depth
    // picture's texels, and which of them GL_NEAREST picks then is left to
    // the rounding of each card: a quarter of this picture's texel over, it
    // is the middle of one of them (else the leaves' occlusion differs
    // card to card in blotches).
    vec2 uv = vUv + uTexel * 0.25;
    float d = texture2D(uDepth, uv).r;
    if (d >= 1.0) {
        gl_FragColor = vec4(1.0);
        return;
    }
    vec3 P = viewPos(uv);
    vec3 toCamera = normalize(unproject(uv, d - 0.001) - P);

    // Normal from the neighbour on whichever side is closer (keeps edges crisp).
    vec3 px = viewPos(uv + vec2(uTexel.x, 0.0)) - P;
    vec3 nx = P - viewPos(uv - vec2(uTexel.x, 0.0));
    vec3 py = viewPos(uv + vec2(0.0, uTexel.y)) - P;
    vec3 ny = P - viewPos(uv - vec2(0.0, uTexel.y));
    vec3 dx = abs(px.z) < abs(nx.z) ? px : nx;
    vec3 dy = abs(py.z) < abs(ny.z) ? py : ny;
    vec3 N = normalize(cross(dx, dy));
    if (dot(N, toCamera) < 0.0)
        N = -N;

    // Probe the points in the hemisphere above the surface and count how
    // many end up behind other geometry; IGN rotation keeps half-res AO clean.
    // (a constant loop bound, left early, for drivers that want one; no
    // clamp() on ints in GLSL 1.20)
    const int kMostSamples = 24;
    int samples = uSamples < 1 ? 1 : (uSamples > kMostSamples ? kMostSamples : uSamples);
    float n = float(samples);
    float rnd = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) *
                6.2831853;
    float occlusion = 0.0;
    for (int i = 0; i < kMostSamples; ++i) {
        if (i >= samples)
            break;
        float fi = float(i);
        float z = 1.0 - (fi + 0.5) / (n * 0.5);
        float r = sqrt(max(1.0 - z * z, 0.0));
        float a = fi * 2.39996 + rnd;
        vec3 dir = vec3(r * cos(a), r * sin(a), z);
        if (dot(dir, N) < 0.0)
            dir = -dir;
        float scale = mix(0.15, 1.0, (fi + 1.0) / n);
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
    float ao = 1.0 - occlusion / n;
    gl_FragColor = vec4(ao, ao, ao, 1.0);
}
)GLSL";

// Applies the depth-aware blurred AO as a multiplier (blended with DST * SRC).
const char *const kAoApplyFragment = R"GLSL(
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

// Reflections on special materials (Materials.h): gold, steel, ice, gems
// (moved here from PostEffects.cpp in step 10d, for Vulkan too).
// The light shader has left out what they mirror and written, for each
// pixel made of one, how much reaches the eye and how rough it is (the
// second colour target, MaterialOptics.h). Here the mirrored ray is traced
// through what is on screen as for the sea; where it finds nothing, the sky
// (blurred as rough as the surface is) takes its place. Added on top.
const char *const kMaterialFragment = R"GLSL(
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

    // Traced only where the surface is smooth enough to mirror things, one
    // ray (ADR 0030: the three more a rough surface spread cost about half a
    // millisecond); the roughness fades it towards the blurred sky instead.
    float sharp = 1.0 - smoothstep(0.3, 0.55, rough);
    vec4 hit = vec4(0.0);
    if (sharp > 0.0) {
        hit = traceReflection(P + N * 0.05, R, N);
        hit.a *= sharp;
    }
    gl_FragColor = vec4(m.rgb * materialMirrored(mix(sky, hit.rgb, hit.a), coloured), 0.0);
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
const char *const kWetFragment = R"GLSL(
varying vec2 vUv;
uniform int uCloudQuality; // the mirrored sky's clouds: -1 none, else 0 (RenderPlan::clouds)
uniform mat4 uInvView;
uniform vec2 uTexel;
uniform float uWetness;
uniform float uRain;     // how hard it rains now: the drops' rings
uniform int uSsrOn;      // 1: trace what is on screen; 0: the sky alone (Water Reflections)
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
    // no sin(): see SkyHorizon.h's skyHash2 (NVIDIA works sin of a large
    // x out differently); folded, as the others (a cell's 0.999 and 0.001
    // give the same, so a rounding apart cannot flip it)
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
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
    // (below Water Reflections High the puddles mirror the sky, as the sea
    // does: the trace is the costly part of the rain, phase 4)
    vec4 hit = uSsrOn != 0 ? traceReflection(P + N * 0.05, R, N) : vec4(0.0);
    vec3 worldR = invRot * R;
    vec3 sky = skyDomeColor(skyMirrored(uInvView[3].xyz, world.y), worldR, uHorizon, uZenith,
                            uSunDir, uMoonDir, uSunColor, uDay, uDusk, uTime, uOvercast,
                            uCloudQuality);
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

// ---------------------------------------------------------------------
// The Vulkan versions
// ---------------------------------------------------------------------

namespace
{
bool wordChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}
} // namespace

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

namespace
{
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

// What OpenGL's GLSL 1.20 and Vulkan's GLSL 4.50 spell differently. The
// sea's vertices carry the first texture coordinate (the finer mesh's cell
// widths, step 8b) as an input of their own; the water on land (step 8e)
// the second (its mark and how open to the sky it is) and the normal too.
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
    {"gl_MultiTexCoord0", "glMultiTexCoord0"},
    {"gl_MultiTexCoord1", "glMultiTexCoord1"},
    {"gl_Normal", "glNormal"},
    // A point sprite's coordinates run from its top in both, but Vulkan's
    // top is the picture's first row, which here is OpenGL's bottom one.
    {"gl_PointCoord", "vec2(gl_PointCoord.x, 1.0 - gl_PointCoord.y)"},
};

std::string joined(const std::vector<const char *> &parts)
{
    std::string text;
    for (const char *part : parts)
        text += part;
    return text;
}

const char *const kNote =
    "// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for\n"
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

std::string precise(std::string glsl)
{
    const std::string declaration = "vec3 p3 = fract(";
    for (size_t at = glsl.find(declaration); at != std::string::npos;
         at = glsl.find(declaration, at + 8 + declaration.size()))
        glsl.insert(at, "precise ");
    return glsl;
}

namespace
{
// ADR 0037, stage 2: a second build (REFLECT_RAYS) of the three programs that
// trace reflections on screen, which traces them through the world instead
// (rayReflection.glsl). Vulkan's alone; without the define it is as if these
// lines were not there. They stand before the program's own part, so only
// its calls change name.
const char *const kRayReflection = R"GLSL(
#ifdef REFLECT_RAYS
#define RAYS_SET 1
#define RAY_PICTURES_SET 2
#include "rayTracing.glsl"
#include "rayReflection.glsl"
#define traceReflection traceReflectionRays
#endif
)GLSL";
// ... and before it, for those that do not have it, MaterialOptics.h's
const char *const kRaysOnly = "\n#ifdef REFLECT_RAYS\n";
const char *const kRaysEnd = "#endif\n";
// (the water knows only the world's way into the view: turned and moved back)
const char *const kRayFromWater = R"GLSL(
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
)GLSL";
const char *const kRayFromScreen = R"GLSL(
#ifdef REFLECT_RAYS
#define RAY_CONE 1.0
mat4 rayViewToWorld()
{
    return uInvView;
}
#endif
)GLSL";
// (first in the file, as #extension lines must be)
const char *const kRayExtensions = R"GLSL(#ifdef REFLECT_RAYS
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
#endif
)GLSL";
} // namespace

Port port(Program program)
{
    std::vector<const char *> vertexParts, fragmentParts;
    // where the traced reflections go in, before the program's own part
    std::vector<const char *> rayParts;
    size_t raysAt = 0;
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
        fragmentParts = {kNoise,         kOceanWavesGlsl,   kSsrGlsl,
                         kCoastWaveGlsl, kSkyHorizonGlsl,   kTunnelUniform,
                         kTunnel,        kWaterHelpers,     kWaterSurfaceFragmentGlsl,
                         kWaterFragment, kWaterFragmentTail};
        rayParts = {kRaysOnly, kMaterialOpticsGlsl, kRaysEnd, kRayFromWater, kRayReflection};
        raysAt = 5; // (after the sky's functions, which it calls)
        break;
    case Program::Tonemap:
        vertexParts = {kQuadVertex};
        fragmentParts = {kCompositeFragment};
        flip = true;
        break;
    case Program::ShaftMap:
        vertexParts = {kQuadVertex};
        fragmentParts = {kNoise, kOceanWavesGlsl, kUnderwaterOpticsGlsl, kShaftMapFragment};
        break;
    case Program::Shafts:
        vertexParts = {kQuadVertex};
        fragmentParts = {kNoise,  kOceanWavesGlsl, kUnderwaterOpticsGlsl, kTunnelUniform,
                         kTunnel, kDryPath,        kShaftsFragment};
        break;
    case Program::ShaftBlur:
        vertexParts = {kQuadVertex};
        fragmentParts = {kShaftBlurFragment};
        break;
    case Program::Underwater:
        vertexParts = {kQuadVertex};
        fragmentParts = {kOceanWavesGlsl, kUnderwaterOpticsGlsl, kTunnelUniform, kTunnel,
                         kDryPath,        kUnderwaterFragment};
        break;
    case Program::Particles:
        vertexParts = {kParticleVertex};
        fragmentParts = {kParticleFragment};
        break;
    case Program::Bright:
        vertexParts = {kQuadVertex};
        fragmentParts = {kBrightFragment};
        break;
    case Program::Blur:
        vertexParts = {kQuadVertex};
        fragmentParts = {kBlurFragment};
        break;
    case Program::Murk:
        vertexParts = {kQuadVertex};
        fragmentParts = {kMurkFragment};
        break;
    case Program::Rays:
        vertexParts = {kQuadVertex};
        fragmentParts = {kRaysFragment};
        break;
    case Program::Ssao:
        vertexParts = {kQuadVertex};
        fragmentParts = {kNoise, kSsaoFragment};
        break;
    case Program::AoApply:
        vertexParts = {kQuadVertex};
        fragmentParts = {kAoApplyFragment};
        break;
    case Program::Wet:
        vertexParts = {kQuadVertex};
        fragmentParts = {kNoise, kSkyHorizonGlsl, kSsrGlsl, kWetFragment};
        rayParts = {kRaysOnly, kMaterialOpticsGlsl, kRaysEnd, kRayFromScreen, kRayReflection};
        raysAt = 3;
        break;
    case Program::Materials:
        vertexParts = {kQuadVertex};
        fragmentParts = {kSsrGlsl, kSkyHorizonGlsl, kMaterialOpticsGlsl, kMaterialFragment};
        rayParts = {kRayFromScreen, kRayReflection};
        raysAt = 3;
        break;
    }
    Port result;
    std::string vertex = joined(vertexParts), fragment = joined(fragmentParts);
    result.openGlVertex = "#version 120\n" + vertex;
    result.openGlFragment = "#version 120\n" + fragment;
    const bool rays = !rayParts.empty();
    if (rays)
    {
        fragmentParts.insert(fragmentParts.begin() + static_cast<std::ptrdiff_t>(raysAt),
                             rayParts.begin(), rayParts.end());
        fragment = joined(fragmentParts);
    }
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
    vertex = precise(vertex);
    fragment = precise(fragment);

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

    // Each stage declares the block when it names one of its uniforms, and
    // the samplers it names (the same block, bindings and layout either
    // way): so every full screen pass has the same vertex shader.
    const auto declarations = [&](const std::string &stage, bool withRays) {
        // (rays need 4.60: the same code but for the version it names)
        std::string head = withRays ? "#version 460\n" : "#version 450\n";
        head += kNote;
        if (withRays)
            head += kRayExtensions;
        bool usesBlock = false;
        for (const Declared &d : block)
            usesBlock = usesBlock || replaceWord(stage, d.name, "") != stage;
        if (usesBlock)
        {
            head += "layout(set = 0, binding = 0, std140) uniform SeaData\n{\n";
            for (const Declared &d : block)
                head += "    " + d.type + " " + d.name +
                        (d.count > 1 ? "[" + std::to_string(d.count) + "]" : std::string()) + ";\n";
            head += "};\n";
        }
        for (size_t i = 0; i < result.samplers.size(); ++i)
            if (replaceWord(stage, result.samplers[i].name, "") != stage)
                head += "layout(set = 0, binding = " + std::to_string(i + 1) + ") uniform " +
                        result.samplers[i].type + " " + result.samplers[i].name + ";\n";
        return head;
    };
    std::string vertexHead = declarations(vertex, false),
                fragmentHead = declarations(fragment, rays);
    if (replaceWord(vertex, "glVertex", "") != vertex)
        vertexHead += "layout(location = 0) in vec4 glVertex;\n";
    if (replaceWord(vertex, "glMultiTexCoord0", "") != vertex)
        vertexHead += "layout(location = 1) in vec4 glMultiTexCoord0;\n";
    if (replaceWord(vertex, "glMultiTexCoord1", "") != vertex)
        vertexHead += "layout(location = 2) in vec4 glMultiTexCoord1;\n";
    if (replaceWord(vertex, "glNormal", "") != vertex)
        vertexHead += "layout(location = 3) in vec3 glNormal;\n";
    for (size_t i = 0; i < varyings.size(); ++i)
    {
        const std::string location = "layout(location = " + std::to_string(i) + ") ";
        vertexHead += location + "out " + varyings[i].type + " " + varyings[i].name + ";\n";
        fragmentHead += location + "in " + varyings[i].type + " " + varyings[i].name + ";\n";
    }
    if (program == Program::Water)
    {
        // Vulkan already builds separate pipelines for the sea and land water.
        // Keep the original uniform path for inland water (including ponds
        // on software Vulkan). Only specialize open sea. The vertex stage and the shared
        // uniform layout still use uIsland, as does the original OpenGL program.
        fragmentHead += "layout(constant_id = 0) const bool kOpenSea = false;\n";
        fragment = replaceWord(fragment, "uIsland", "(kOpenSea ? 0 : uIsland)");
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
    if (program == Program::Tonemap)
    {
        // ADR 0045: the scene's depth goes into the window's own depth buffer
        // with its colour, so that lights drawn over the picture with the
        // interface (ui::Vertex::depth) are hidden by what stands before them.
        const size_t main = fragment.rfind("void main()");
        if (main == std::string::npos)
        {
            result.error = "the fragment shader has no \"void main()\"";
            return result;
        }
        fragment.replace(main, 11, "void glMain()");
        fragment +=
            "\n// the scene's depth for what is drawn over the picture\n"
            "void main()\n{\n    glMain();\n    gl_FragDepth = texture(uDepth, vUv).r;\n}\n";
    }
    if (program == Program::Water || program == Program::Sky)
    {
        // Step 10d: the scene's second picture (the special materials'
        // traced reflections, MaterialOptics.h), which every pipeline
        // drawing in the scene writes (Vulkan wants their blending alike).
        // The water: OpenGL's gl_FragColor goes to every picture bound, so
        // it takes the water's colour with alpha 1: "no material", nothing
        // traced on top of the water. The sky: nothing (OpenGL draws it
        // before the second picture is bound, then clears that to 0).
        const size_t main = fragment.rfind("void main()");
        if (main == std::string::npos)
        {
            result.error = "the fragment shader has no \"void main()\"";
            return result;
        }
        fragment.replace(main, 11, "void glMain()");
        fragmentHead += "layout(location = 1) out vec4 glFragMaterial;\n";
        fragment += program == Program::Water
                        ? "\n// the colour to both pictures, as OpenGL's gl_FragColor\n"
                          "void main()\n{\n    glMain();\n    glFragMaterial = glFragColor;\n}\n"
                        : "\n// no material in the second picture\n"
                          "void main()\n{\n    glMain();\n    glFragMaterial = vec4(0.0);\n}\n";
    }
    result.vertex = vertexHead + vertex;
    result.fragment = fragmentHead + fragment;
    return result;
}

std::vector<ShaderFile> shaderFiles()
{
    const Port sky = port(Program::Sky), water = port(Program::Water),
               tonemap = port(Program::Tonemap), particles = port(Program::Particles);
    return {{"src/Render/shaders/seaQuad.vert", sky.vertex},
            {"src/Render/shaders/sky.frag", sky.fragment},
            {"src/Render/shaders/sea.vert", water.vertex},
            {"src/Render/shaders/sea.frag", water.fragment},
            {"src/Render/shaders/tonemap.vert", tonemap.vertex},
            {"src/Render/shaders/tonemap.frag", tonemap.fragment},
            {"src/Render/shaders/shaftMap.frag", port(Program::ShaftMap).fragment},
            {"src/Render/shaders/shafts.frag", port(Program::Shafts).fragment},
            {"src/Render/shaders/shaftBlur.frag", port(Program::ShaftBlur).fragment},
            {"src/Render/shaders/underwater.frag", port(Program::Underwater).fragment},
            {"src/Render/shaders/particles.vert", particles.vertex},
            {"src/Render/shaders/particles.frag", particles.fragment},
            {"src/Render/shaders/bright.frag", port(Program::Bright).fragment},
            {"src/Render/shaders/blur.frag", port(Program::Blur).fragment},
            {"src/Render/shaders/murk.frag", port(Program::Murk).fragment},
            {"src/Render/shaders/rays.frag", port(Program::Rays).fragment},
            {"src/Render/shaders/ssao.frag", port(Program::Ssao).fragment},
            {"src/Render/shaders/aoApply.frag", port(Program::AoApply).fragment},
            {"src/Render/shaders/wet.frag", port(Program::Wet).fragment},
            {"src/Render/shaders/materials.frag", port(Program::Materials).fragment}};
}
} // namespace SeaGlsl
