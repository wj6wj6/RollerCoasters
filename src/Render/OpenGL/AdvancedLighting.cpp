/************************************************************************
     File:        AdvancedLighting.cpp

     Comment:     Shadow mapping, per-pixel lighting, time of day and the
                  train headlight. See AdvancedLighting.h for an overview.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <math.h>
#include <initializer_list>
#include <stdio.h>

#include "AdvancedLighting.h"
#include "BlockMesh.h"
#include "MatrixMath.h"
#include "Headlight.h"
#include "LandWaterMotion.h"
#include "MaterialLighting.h"
#include "MaterialOptics.h"
#include "Materials.h"
#include "SkyHorizon.h"
#include "UnderwaterOptics.h"

namespace
{

// The cloud shadows' map (setBakeCloudShadows): 512 x 512 texels of 4 units,
// 2048 units across. The clouds' smallest noise cells are some 90 units
// across, smooth (cubic) within: read back bilinearly they differ from
// what the light shader works out by under a thousandth.
const int kCloudMapSize = 512;
const float kCloudTexel = 4.0f;
const int kCloudUnit = 3; // the texture unit the light shader reads it on

const char *kCloudVertex = R"GLSL(
void main()
{
    gl_Position = gl_Vertex;
}
)GLSL";

// Pasted after "#version 120" and the sky's (SkyHorizon.h): each texel's
// cloud shadow, at its centre.
const char *kCloudFragment = R"GLSL(
uniform vec2 uCloudOrigin; // world x and z of the map's corner
uniform float uCloudTexel; // world units a texel
uniform vec3 uSunDir;
uniform float uTime;
uniform float uOvercast;
void main()
{
    vec2 xz = uCloudOrigin + gl_FragCoord.xy * uCloudTexel;
    gl_FragColor = vec4(skyCloudShadow(vec3(xz.x, 0.0, xz.y), uSunDir, uTime, uOvercast));
}
)GLSL";

// Pasted after "#version 120" and the island water's motion (LandWaterMotion.h).
const char *kVertexShader = R"GLSL(
// World space is recovered from the fixed function modelview matrix, so the
// existing glBegin/glEnd drawing code works unchanged.
uniform mat4 uInvView;
uniform mat4 uView;
uniform float uTime;
varying vec3 vWorldPos;
varying vec3 vWorldNormal;
varying vec4 vColor;
// emissive (negative on the island's water: -1 at its open surface, -0.5
// elsewhere); sway (when positive) or the warm light of lava and lanterns on
// a block that does not sway (as minus that); cool block light; sky light
varying vec4 vExtra;
// what the surface is made of (Materials::tag(), texture unit 2's s): 0 none
varying float vMaterial;

void main()
{
    vec4 eyePos = gl_ModelViewMatrix * gl_Vertex;
    vec4 world = uInvView * eyePos;
    mat3 invViewRot = mat3(uInvView[0].xyz, uInvView[1].xyz, uInvView[2].xyz);
    vWorldNormal = invViewRot * (gl_NormalMatrix * gl_Normal);
    vColor = gl_Color;
    gl_TexCoord[0] = gl_MultiTexCoord0;
    // Texture unit 1's coordinate carries extra per-vertex data. Code that
    // never sets it gets (0, 0, 0, 1): no glow, no sway, full sky light.
    vExtra = gl_MultiTexCoord1;
    vMaterial = gl_MultiTexCoord2.x;

    // Only what asks for it sways (the y of texture unit 1, below). Swaying
    // every green vertex up high, as for the old cone trees, also bent the
    // train's green cab and the riders' green shirts.

    // Kelp and sea grass sway in the current, the tips the most.
    float sway = gl_MultiTexCoord1.y;
    if (sway > 0.0) {
        float phase = uTime * 0.9 + world.x * 0.05 + world.z * 0.04;
        world.x += sin(phase) * 1.4 * sway;
        world.z += cos(phase * 0.8 + 1.3) * 1.0 * sway;
        eyePos = uView * world;
    }

    // The island's water moves a little, as the sea does (LandWaterMotion.h);
    // the picture on its surface drifts slowly.
    if (gl_MultiTexCoord1.x < -0.25) {
        float stirred;
        world.xyz += landWaterMotion(gl_MultiTexCoord1.x, world.xyz, uTime, stirred);
        eyePos = uView * world;
        if (vWorldNormal.y > 0.5)
            gl_TexCoord[0].s += uTime * 0.02;
    }

    vWorldPos = world.xyz;
    // the reflection's water plane (begin(): GL_CLIP_PLANE0, in eye space)
    gl_ClipVertex = eyePos;
    gl_Position = gl_ProjectionMatrix * eyePos;
}
)GLSL";

// Pasted after "#version 120", the underwater optics (UnderwaterOptics.h),
// the sky's, the materials' and the headlight's (Headlight.h).
// (in three string literals: MSVC takes each of at most 16380 bytes)
const char *kFragmentShader = R"GLSL(
uniform mat4 uInvView;
uniform mat4 uLightMatrix;     // world -> shadow map texture coordinates
uniform sampler2DShadow uShadowMap;
uniform int uShadowsOn;
uniform float uShadowTexel;    // 1 / shadow map size
uniform float uNormalOffset;   // world units, pushes the lookup off the surface
uniform float uDepthBias;      // shadow map depth units
uniform mat4 uFarMatrix;       // the coarse cascade round the fine one
uniform sampler2DShadow uFarShadowMap;
uniform int uFarOn;
uniform float uFarTexel;
uniform float uFarNormalOffset;
uniform float uFarDepthBias;

uniform vec3 uLightDir;        // towards the sun or moon
uniform vec3 uLightColor;
uniform vec3 uSkyAmbient;
uniform vec3 uGroundAmbient;
uniform vec3 uFogColor;        // linear
uniform vec3 uSunDir;          // for the colour the fog takes (SkyHorizon.h)
uniform vec3 uSunColor;        // zero while the sun is down
uniform float uDusk;
uniform float uFogDensity;

uniform int uHeadlightOn;
uniform vec3 uHeadPos;
uniform vec3 uHeadDir;
uniform vec3 uHeadColor;

uniform int uHdr;              // 1: linear HDR out for the post effects
uniform sampler2D uTexture;    // unit 0; plain white when nothing is bound
uniform float uTime;
uniform float uWaterLevel;     // very low when there is no water
uniform vec3 uBlockLightColor; // glow cast by crystals
uniform float uWetness;        // 0 dry, 1 soaked by rain
uniform int uTranslucent;      // 1 while the see-through water and glass are drawn
uniform float uDaylight;       // 1 in full day, 0 at night
uniform float uNight;          // 1 once the dusk has faded, whatever the weather
uniform float uOvercast;       // 0 clear, 1 rain clouds

// Special materials (Materials.h). uMatA: roughness, metallic, F0, clear
// coat; uMatB: sparkle, iridescence, emissive. uMatReflect: 0 no
// reflections, 1 the sky mirrored here, 2 the post pass traces them (only
// the light under water is mirrored here; the rest goes into the second
// target, see MaterialOptics.h).
uniform int uMaterialsOn;
uniform int uMatReflect;
uniform vec4 uMatA[MATERIAL_COUNT];
uniform vec4 uMatB[MATERIAL_COUNT];
uniform vec3 uZenith;
uniform vec3 uHorizon;

varying vec3 vWorldPos;
varying vec3 vWorldNormal;
varying vec4 vColor;
varying vec4 vExtra;
varying float vMaterial;

// Percentage closer filtering over a per-pixel rotated 12-tap Vogel spiral.
// Each tap is a hardware 2x2 comparison, and IGN rotation removes stepped PCF
// bands while slope-scaled normal offset reduces both acne and peter-panning.
// kSpiral: the taps' directions, cos and sin of i x 2.39996 (the golden
// angle), turned by the pixel's rotation with one cos and sin a pixel
// rather than one a tap: the same offsets. (Vulkan's sun.frag still turns
// each tap itself.)
const vec2 kSpiral[12] = vec2[12](
    vec2(1.00000000, 0.00000000), vec2(-0.73736670, 0.67549268), vec2(0.08741929, -0.99617161),
    vec2(0.60844655, 0.79359486), vec2(-0.98471574, -0.17416923), vec2(0.84374663, -0.53674168),
    vec2(-0.25958559, 0.96572010), vec2(-0.46092709, -0.88743801), vec2(0.93933016, 0.34301436),
    vec2(-0.92433446, 0.38158328), vec2(0.42381674, -0.90574796), vec2(0.29931776, 0.95415349));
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
    float rot = skyIgn(gl_FragCoord.xy) * 6.2831853;
    vec2 turn = vec2(cos(rot), sin(rot));
    float lit = 0.0;
    for (int i = 0; i < 12; ++i) {
        if (i >= taps)
            break;
        vec2 d = kSpiral[i];
        float r = sqrt((float(i) + 0.5) / float(taps)) * 1.85;
        vec2 o = vec2(d.x * turn.x - d.y * turn.y, d.x * turn.y + d.y * turn.x) * (r * texel);
        lit += shadow2D(map, vec3(c.xy + o, c.z)).r;
    }
    return lit / float(taps);
}

// The cloud shadows from their map (AdvancedLighting::setBakeCloudShadows)
// where it reaches and holds this frame's: uCloudArea's x and z its corner,
// z 1 / how far it reaches, w 1 while it is on. Elsewhere worked out; w
// below 0: no cloud shadows (Clouds Off).
uniform sampler2D uCloudMap;
uniform vec4 uCloudArea;
float cloudShadowAt(vec3 p)
{
    if (uCloudArea.w < 0.0)
        return 1.0;
    vec2 uv = (p.xz - uCloudArea.xy) * uCloudArea.z;
    if (uCloudArea.w > 0.0 && all(greaterThan(uv, vec2(0.001))) && all(lessThan(uv, vec2(0.999))))
        return texture2D(uCloudMap, uv).r;
    return skyCloudShadow(p, uSunDir, uTime, uOvercast);
}

// The fine map round the camera, and past its edge the coarse one, which
// fades out at its own edge; between them they blend, so no line shows
// where one hands over to the other. blur widens the filter (under water,
// where the water scatters light round the edges of shadows).
float shadowAt(vec3 p, vec3 n, vec3 l, float blur)
{
    float edge;
    float fine = shadowIn(uShadowMap, uLightMatrix, p, n, l, uNormalOffset, uDepthBias,
                          uShadowTexel * blur, 12, edge);
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (uFarOn != 0) {
        float farEdge;
        coarse = shadowIn(uFarShadowMap, uFarMatrix, p, n, l, uFarNormalOffset, uFarDepthBias,
                          uFarTexel * blur, 5, farEdge);
        coarse = mix(coarse, 1.0, smoothstep(0.44, 0.5, farEdge));
    }
    return mix(fine, coarse, toCoarse);
}

// A smooth value noise in 0..1, for the water running down wet walls.
float hash12(vec2 p)
{
    // no sin(): see SkyHorizon.h's skyHash2 (NVIDIA works sin of a large
    // x out differently, and the sea floor's caustics reach x ~ 10^5)
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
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
)GLSL"
                              // MSVC takes at most about 16 KB in one string literal: the rest is a
                              // second literal, joined to the first by the compiler.
                              R"GLSL(
void main()
{
    // (the mirrored picture's water plane clips by gl_ClipVertex: a discard
    // here would keep the card from testing the depth before the shader)
    vec3 n = normalize(vWorldNormal);
    if (vExtra.x < -0.25 && n.y > 0.5) {
        // the island's water: small ripples running over it catch the sun
        vec2 p = vWorldPos.xz;
        float a = cos((p.x + p.y) * 0.6 - uTime * 1.2) * 0.35;
        vec2 slope = vec2(cos(p.x * 0.9 + uTime * 1.6) * 0.5 + a, cos(p.y * 0.8 - uTime * 1.4) * 0.5 + a);
        n = normalize(vec3(-slope.x * 0.12, 1.0, -slope.y * 0.12));
    }
    vec3 cameraPos = uInvView[3].xyz;
)GLSL"
                              R"GLSL(
    vec4 texel = texture2D(uTexture, gl_TexCoord[0].st);
#ifdef CUTOUT
    if (texel.a < 0.5)
        discard; // cut-out plants
#endif
    // leaves and plants: their colour's alpha is one step under full
    bool foliage = vColor.a > 0.99 && vColor.a < 0.999;
    vec4 base = vec4(vColor.rgb, foliage ? 1.0 : vColor.a) * texel;
    vec3 albedo = pow(base.rgb, vec3(2.2));

    // What it is made of (Materials.h), and how much of this texel is: an
    // ore's flecks, not the stone round them.
    float matTag = uMaterialsOn != 0 ? vMaterial : 0.0;
    int mat = int(floor(matTag + 0.05));
    float matMask = 0.0;
    vec4 mA = vec4(0.5, 0.0, 0.04, 0.0); // roughness, metallic, F0, clear coat
    vec4 mB = vec4(0.0, 0.0, 1.0, 0.0);  // sparkle, iridescence, emissive
    if (mat > 0 && mat < MATERIAL_COUNT) {
        mA = uMatA[mat];
        mB = uMatB[mat];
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
    float exposure = smoothstep(0.5, 0.95, vExtra.w);
    float wet = 0.0;
    if (vWorldPos.y > uWaterLevel) {
        float shore = 1.0 - smoothstep(0.2, 1.8, vWorldPos.y - uWaterLevel);
        float rain = uWetness * exposure * (0.6 + 0.4 * max(n.y, 0.0));
        if (abs(n.y) < 0.5) {
            float along = dot(vWorldPos.xz, vec2(-n.z, n.x));
            float run = valueNoise(vec2(along * 1.3, vWorldPos.y * 0.12 + uTime * 0.5));
            rain *= mix(0.7, 1.15, smoothstep(0.3, 0.75, run));
        }
        wet = max(rain, shore * 0.8);
        albedo *= mix(1.0, 0.6, wet);
    }

    vec3 l = normalize(uLightDir);
    float submerge = 0.0;
    if (vWorldPos.y < uWaterLevel)
        submerge = smoothstep(0.0, 0.9, uWaterLevel - vWorldPos.y);
    float shadow = 1.0;
    // (under water the edge only a little softer, for the light the water
    // scatters round it: the caustics are the sun's direct light, focused by
    // the waves, so whatever blocks the sun cuts a gap in them; they do not
    // wrap round into the shadow)
    if (uShadowsOn != 0)
        shadow = shadowAt(vWorldPos, n, l, 1.0 + 0.3 * submerge);
    // (not worked out where the sun does not reach anyway: it costs five
    // noise lookups a pixel)
    float cloudSh = shadow > 0.001 ? cloudShadowAt(vWorldPos) : 1.0;

    vec3 lightVec = l;
    shadow *= mix(cloudSh, 1.0, submerge * 0.5);

    vec3 sun = uLightColor * shadow;
    // Lava (and a crystal, which shines as brightly by itself) is lit from
    // within: the sun adds little to it, so a side turned from the sun is
    // as bright as one facing it (at dusk the sides of the lava's steps
    // stood out as dark bands).
    float selfLit = smoothstep(0.9, 1.0, vExtra.x);
    sun *= 1.0 - 0.75 * selfLit;
    vec3 skyAmbient = uSkyAmbient * vExtra.w;
    vec3 groundAmbient = uGroundAmbient * vExtra.w;
    vec3 waterFill = vec3(0.0);
    if (vWorldPos.y < uWaterLevel) {
        // Under water sunlight bends steeper (Snell), loses red first and
        // focuses into moving coloured caustics. Transition softly near the
        // surface, tone caustics down on vertical walls so they do not stretch
        // like a planar texture, and gate by sky light so caves stay dim (a
        // faint blue glow only, below).
        float depth = uWaterLevel - vWorldPos.y;
        lightVec = normalize(mix(l, refractedLightDir(l), submerge));
        float skyOpen = smoothstep(0.05, 0.35, vExtra.w);
        float upWeight = mix(0.32, 1.0, smoothstep(0.0, 0.7, n.y));
        // (by day only: the moon is too faint to draw bright caustics, and
        // with them the shallows at night glowed turquoise as if lit)
        // Far off a pixel covers several of the thin lines: blur them (and
        // at last let them go) instead of letting them flicker.
        // (from the distance, which runs on smoothly from one block's face to
        // the next: fwidth() differs from face to face, and far off the
        // shallows turned into a patchwork of flat tiles, each blurred its
        // own amount)
        float footprint = length(cameraPos - vWorldPos) * 0.0018 / (1.0 + depth * 0.035);
        float soften = max(footprint - 0.04, 0.0) * 2.2;
        // (worked out only where it shows: it sums many waves several times,
        // and is 1 anyway far off, soften past 1.4, or on a face turned away
        // from the sun, which the sun does not light, or in full shadow: the
        // shadow blocks the light the waves would focus.)
        float causticWeight = upWeight * skyOpen * submerge * uDaylight;
        vec3 caustic = vec3(1.0);
        if (causticWeight > 0.001 && soften < 1.4 && shadow > 0.001 && dot(n, lightVec) > 0.0) {
            caustic = mix(caustic, causticsRgb(vWorldPos, l, uWaterLevel, uTime, soften),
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
        float sunShare = submerge * uDaylight;
        sun *= mix(vec3(1.0), sunThroughWater(depth, l), submerge) *
               pow(caustic, vec3(mix(1.0, 1.3, sunShare))) * mix(1.0, 1.35, sunShare);
        // the moon's light hardly reaches the sea bed: dark at night
        // (at night the shallows lit by the moon showed as one pale sheet
        // through the water: the moon reaches a sea bed faintly)
        sun *= mix(1.0, mix(0.22, 1.0, uDaylight), submerge);
        // (at 1.25 and 1.55 the sky's light under water was stronger than
        // above it, and the sand glowed a pale pool blue; at 1.05 and 1.3
        // the water was a quarter darker than on the main branch; a sea's
        // light is a greener blue than a pool's: 1.12 and 1.18)
        vec3 tint = exp(-kWaterAbsorb * depth * 0.75) * vec3(0.80, 1.12, 1.18);
        // (at night the sky's faint light fades fast with depth: the sea bed
        // in the shallows was as light as the lit sand on the shore)
        tint *= mix(1.0, exp(-depth * 0.12) * 0.45, uNight);
        // With the sun low (all of it at 8 and 16, a tenth at 10, none at
        // noon) the light under water is warmer and fuller than the angle
        // alone gives: the long way down through the water scatters more of
        // the sun's light round it. (without it the sea bed at 8 was a dull
        // grey cyan, a cloudy evening under a bright morning.) And by day
        // 8% more of the sun's own light reaches the bed, which was a
        // quarter darker than on the main branch.
        float lowSun = (1.0 - smoothstep(0.45, 0.85, uSunDir.y)) * uDaylight;
        tint *= mix(vec3(1.0), vec3(1.45, 1.3, 1.2), lowSun);
        // (the 8% by day only: at night it lifted the moon's light too)
        sun *= mix(vec3(1.0), mix(mix(vec3(1.0), vec3(1.08), uDaylight), vec3(1.32, 1.18, 1.12), lowSun),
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
        vec3 scattered = uLightColor * sunThroughWater(depth, l) *
                         vec3(0.66, 0.96, 1.08) * submerge * uDaylight * vExtra.w * 0.45;
        sun = max(sun, scattered * shadow);
        waterFill = scattered * 0.7 * (1.0 - shadow);
        // and a faint blue glow reaches into the tunnels under the sea bed,
        // so their walls can still be made out (with only the crystals and
        // the headlight they were black; at a third of this the grade's deep
        // blue shadows covered them, and the tunnel was one flat blue)
        skyAmbient += vec3(0.33, 0.57, 0.69) * submerge * (1.0 - skyOpen) *
                      mix(0.35, 1.0, uDaylight);
        // (all of the light under water comes from above: what faces down
        // or sideways gets much less of it, which gives the rocks and the
        // coral their shape)
        groundAmbient = mix(groundAmbient, skyAmbient * vec3(0.2, 0.3, 0.38), submerge);
    }

)GLSL"
                              R"GLSL(
    vec3 v = normalize(cameraPos - vWorldPos);
    vec3 ambient = mix(groundAmbient, skyAmbient, n.y * 0.5 + 0.5);
    // Warm sunlight vs cool luminous sky-blue shadows, plus a gentle warm
    // bounce from sunlit ground onto surrounding vertical surfaces.
    float shadeCool = (1.0 - shadow) * uDaylight * (1.0 - submerge) * (1.0 - 0.65 * uOvercast);
    ambient *= mix(vec3(1.0), vec3(0.88, 0.98, 1.20), shadeCool * 0.72);
    float bounce = (0.35 + 0.65 * (1.0 - abs(n.y))) * smoothstep(0.25, 0.95, vExtra.w) *
                   uDaylight * (1.0 - submerge) * (1.0 - 0.7 * uOvercast);
    float oppSun = 0.5 + 0.5 * dot(n, -lightVec);
    ambient += uLightColor * vec3(0.042, 0.038, 0.026) * bounce * (0.4 + 0.6 * oppSun);

    vec3 color = albedo * (ambient + waterFill * max(dot(n, lightVec), 0.0));
    float specScale = mix(foliage ? 0.15 : 1.0, 0.25, submerge);
    color += blinnPhong(albedo, n, lightVec, v, wet, specScale) * sun;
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
        float through = pow(max(dot(-v, lightVec), 0.0), 3.0) * smoothstep(0.3, 0.9, vExtra.w) *
                        mix(0.25, 1.0, away);
        vec3 sunThrough = uLightColor * mix(shadow, 1.0, 0.08) * (1.0 - submerge);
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
    if (!foliage && vExtra.y <= 0.0)
        color += albedo * uSkyAmbient * vExtra.w * uNight * (1.0 - submerge) *
                 pow(1.0 - ndv, 4.0) * 2.0;
    float film = vExtra.y > 0.0 ? 0.0 : 1.0;
    color += skyAmbient * wet * film * (0.06 + 0.5 * glance);
    if (!foliage && film > 0.5)
        color += skyAmbient * (1.0 - wet) * (1.0 - submerge) * pow(1.0 - ndv, 4.0) * 0.055;

    // Special materials: a microfacet highlight as sharp as the surface is
    // smooth, metals without diffuse colour mirroring in their own colour,
    // a clear coat over it, glints, a thin film's colours, and the sky
    // mirrored with Fresnel (or, uMatReflect 2, traced in the post pass:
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
    float skyOcc = smoothstep(0.05, 0.6, vExtra.w);
    if (matMask > 0.0) {
        float ndl = max(dot(n, lightVec), 0.0);
        // (a metal keeps a fifth of its painted colour as diffuse light: the
        // block textures paint its look under the sun, and gold that only
        // mirrored the blue sky read as green)
        vec3 diffuse = albedo * (1.0 - 0.8 * metal) * (ambient + ndl * sun);
        vec3 spec = ggxSpecular(n, lightVec, v, rough, F0) * filmTint * sun;
        float coat = mA.w;
        spec += coat * ggxSpecular(n, lightVec, v, 0.05, vec3(0.04)) * sun;
        if (mB.x > 0.0 && ndl > 0.0) {
            vec3 hue;
            float g = glint(vWorldPos, n, lightVec, v, mB.x, hue);
            spec += g * mB.x * 30.0 * mix(vec3(1.0), hue * 1.6, mB.y) * sun;
        }

        vec3 R = reflect(-v, n);
        vec3 Fenv = (F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - mdv, 5.0)) * filmTint;
        float Fcoat = coat * (0.04 + 0.96 * pow(1.0 - mdv, 5.0));
        vec3 env = vec3(0.0);
        if (uMatReflect != 0) {
            vec3 allRound = mix(uGroundAmbient, uSkyAmbient, R.y * 0.5 + 0.5);
            vec3 ground = materialGround(uHorizon, uGroundAmbient, uSunColor);
            // (under a partial roof the low sky is the first hidden: a cart
            // under an overhang mirrored the bright horizon behind it)
            float skySeen = skyOcc * mix(skyOcc, 1.0, max(R.y, 0.0));
            vec3 skyBase = materialSky(R, rough, uZenith, uHorizon, uSunDir, uSunColor, uDusk,
                                       allRound, ground) * skySeen;
            vec3 skyCoat = materialSky(R, 0.05, uZenith, uHorizon, uSunDir, uSunColor, uDusk,
                                       allRound, ground) * skySeen;
            // under water it mirrors the water round it, not the sky
            skyBase = mix(skyBase, skyAmbient * 0.8, submerge);
            skyCoat = mix(skyCoat, skyAmbient * 0.8, submerge);
            // the share the post pass traces: the sharpest lobe, above water
            float traced = (uMatReflect == 2 && uHdr != 0 && uTranslucent == 0) ? 1.0 - submerge : 0.0;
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
        vec3 shine = (spec + env) / (uTranslucent != 0 ? max(base.a, 0.15) : 1.0);
        color = mix(color, diffuse + shine, matMask);
        matTint *= matMask;
    }
)GLSL"
                              R"GLSL(
    // Light sources look like ornaments by day and like lamps by night (and
    // in tunnels and under cover at any hour): how much the light they cast
    // shows depends on how dark it is where it falls, the sky light there
    // times the daylight; their own glow is kept stronger, as a lamp that is
    // lit still looks lit in the sun, only less so.
    float dark = 1.0 - uDaylight * vExtra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(mix(0.45, 1.0, dark), mix(0.75, 1.0, dark), selfLit);
    float warm = max(-vExtra.y, 0.0);
    float flicker = 0.96 + 0.04 * sin(uTime * 4.7 + vWorldPos.x * 0.7) *
                                  cos(uTime * 3.1 + vWorldPos.z * 0.9);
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
    float trainUnder = submerge * smoothstep(0.02, 0.08, warm) * uNight;
    color = mix(color, vec3(dot(color, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.7, 0.98, 1.12),
                0.4 * trainUnder);
    color += albedo * uBlockLightColor * max(vExtra.z, 0.0) * spill;     // crystals, sea lanterns
    // A sea pickle's light is brightest at its foot and gone a few blocks
    // away (a light that fell off gently lit the whole shallows alike, far
    // more than so small a light could), a cool white by it turning to the
    // sea's blue-green further out (a warm core muddied the cyan sand into
    // a dull yellow-brown); only once it is dark (at dusk pools of light
    // looked like lamps lit too early): in the open once the dusk has faded
    // (uNight, not the lamps' daylight, which falls before sunset and in the
    // rain), in caves and under cover at any hour.
    // (pickle is 0.62 to the power of how many levels under 13 the light
    // is: 1 by three or four pickles, 0.62 by one or two; skipped where
    // there is none, which is almost everywhere)
    float pickle = max(-vExtra.z, 0.0);
    if (pickle > 0.0) {
        // (rolled off near the pickle, so the sand by it is bright, not white)
        float pickleLight = pickle * sqrt(pickle) * 2.4;
        pickleLight /= 1.0 + 0.35 * pickleLight;
        color += albedo * mix(vec3(0.3, 0.72, 0.68), vec3(0.85, 0.95, 0.82), pickle * pickle) *
                 pickleLight * spill * smoothstep(0.65, 0.95, 1.0 - (1.0 - uNight) * vExtra.w);
    }
    // a material's own glow, stronger or weaker (only its own: the light a
    // lantern beside it casts on it is not its glow)
    float emissive = mix(1.0, mB.z, matMask);
    color += albedo * max(vExtra.x, 0.0) * 3.2 * own * emissive;

    // the train's headlight (Headlight.h, shared with Vulkan's sun.frag)
    if (uHeadlightOn != 0) {
        vec3 hl;
        float reach = headlightReach(vWorldPos, uHeadPos, uHeadDir, hl);
        vec3 lamp = blinnPhong(albedo, n, hl, v, wet, mix(1.0, 0.35, submerge));
        if (matMask > 0.0)
            lamp = mix(lamp, albedo * (1.0 - 0.8 * metal) * max(dot(n, hl), 0.0) +
                                 ggxSpecular(n, hl, v, rough, F0) * filmTint, matMask);
        color += lamp * uHeadColor * headlightTint(submerge) * reach;
    }

    if (uHdr != 0) {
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
            vec3 fogOnly = aerialFog(vec3(0.0), cameraPos, vWorldPos, uWaterLevel, uFogDensity,
                                     uFogColor, uSunDir, uSunColor, uDusk, uOvercast);
            clear = aerialFog(vec3(1.0), cameraPos, vWorldPos, uWaterLevel, uFogDensity, uFogColor,
                              uSunDir, uSunColor, uDusk, uOvercast).g - fogOnly.g;
            color = color * clear + fogOnly;
        } else {
            color = aerialFog(color, cameraPos, vWorldPos, uWaterLevel, uFogDensity, uFogColor,
                              uSunDir, uSunColor, uDusk, uOvercast);
        }
        float rainMask = vExtra.y > 0.0 ? 0.002 : max(exposure, 0.002);
        // a material traced in the post pass mirrors what is round it once,
        // there (rain already made it smoother): the wet ground pass leaves
        // it alone, or its reflection would be added twice
        if (inPost)
            rainMask = mix(rainMask, 0.002, matMask);
        gl_FragData[0] = vec4(color, uTranslucent != 0 ? base.a : rainMask);
        // The second target (only bound while the post pass traces material
        // reflections): see MaterialOptics.h. Glass, blended, leaves it as
        // it was but for the colour, so nothing is traced behind it.
        if (uTranslucent != 0)
            gl_FragData[1] = vec4(0.0, 0.0, 0.0, 1.0);
        else if (inPost)
            gl_FragData[1] = vec4(matTint * clear, materialPack(skyOcc, matRough, matColoured));
        else
            gl_FragData[1] = vec4(0.0);
        return;
    }

    // Soft shoulder so bright highlights do not clip to flat white.
    color = color / (1.0 + color * 0.25) * 1.25;
    color = aerialFog(color, cameraPos, vWorldPos, uWaterLevel, uFogDensity, uFogColor, uSunDir,
                      uSunColor, uDusk, uOvercast);

    gl_FragData[0] = vec4(pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2)), base.a);
    gl_FragData[1] = vec4(0.0);
}
)GLSL";

GLuint compileShader(GLenum type, const char *const *parts, int count)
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
        fprintf(stderr, "AdvancedLighting: shader compile failed:\n%s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// One program from the two shaders, or 0 with the reason printed.
GLuint linkProgram(GLuint vs, GLuint fs)
{
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[2048];
        glGetProgramInfoLog(program, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        fprintf(stderr, "AdvancedLighting: shader link failed:\n%s\n", log);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

} // namespace

AdvancedLighting::AdvancedLighting()
{
    invalidate();
}

void AdvancedLighting::invalidateFarShadow()
{
    m_farState.valid = false;
    m_plan.farNeedsUpdate = false;
}

void AdvancedLighting::invalidate()
{
    m_initStep = 0;
    m_ok = false;
    m_active = false;
    m_shadowMapValid = false;
    m_programs[kCutout] = m_programs[kOpaque] = 0;
    m_clipping = false;
    m_shadowFbo = 0;
    m_shadowTexture = 0;
    m_shadowSize = m_wantShadowSize;
    m_inShadowPass = false;
    m_cascade = 0;
    m_farState = FarShadowState();
    m_farFbo = 0;
    m_farTexture = 0;
    m_farBaseFbo = 0;
    m_farBaseTexture = 0;
    m_cloudProgram = 0;
    m_cloudFbo = 0;
    m_cloudTexture = 0;
    m_cloudArea[3] = 0.0f;
    m_farSize = m_wantFarSize;
    m_stamp = SunLight::TrainStamp();
    m_previousFbo = 0;
    m_headOn = false;
    m_plan = SunLight::Plan();
}

void AdvancedLighting::releaseFramebuffer()
{
    for (unsigned int *fbo : {&m_shadowFbo, &m_farFbo, &m_farBaseFbo, &m_cloudFbo})
        if (*fbo)
        {
            glDeleteFramebuffers(1, fbo);
            *fbo = 0;
        }
    for (unsigned int *texture :
         {&m_shadowTexture, &m_farTexture, &m_farBaseTexture, &m_cloudTexture})
        if (*texture)
        {
            glDeleteTextures(1, texture);
            *texture = 0;
        }
}

// A depth texture with hardware comparison, so shadow2D() returns 0 or 1
// (bilinearly filtered between the four nearest texels), lit beyond its
// edge, and a framebuffer drawing into it. False if the framebuffer is not
// complete.
static bool makeShadowTarget(int size, unsigned int &texture, unsigned int &fbo)
{
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT,
                 GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const GLfloat border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindTexture(GL_TEXTURE_2D, 0);

    GLint previous = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous));
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        fprintf(stderr, "AdvancedLighting: shadow framebuffer incomplete (0x%x)\n", status);
        return false;
    }
    return true;
}

AdvancedLighting::Uniforms AdvancedLighting::locate(unsigned int program)
{
    Uniforms u;
    u.invView = glGetUniformLocation(program, "uInvView");
    u.lightMatrix = glGetUniformLocation(program, "uLightMatrix");
    u.shadowMap = glGetUniformLocation(program, "uShadowMap");
    u.farMatrix = glGetUniformLocation(program, "uFarMatrix");
    u.farShadowMap = glGetUniformLocation(program, "uFarShadowMap");
    u.farOn = glGetUniformLocation(program, "uFarOn");
    u.farTexel = glGetUniformLocation(program, "uFarTexel");
    u.farNormalOffset = glGetUniformLocation(program, "uFarNormalOffset");
    u.farDepthBias = glGetUniformLocation(program, "uFarDepthBias");
    u.shadowsOn = glGetUniformLocation(program, "uShadowsOn");
    u.shadowTexel = glGetUniformLocation(program, "uShadowTexel");
    u.normalOffset = glGetUniformLocation(program, "uNormalOffset");
    u.depthBias = glGetUniformLocation(program, "uDepthBias");
    u.lightDir = glGetUniformLocation(program, "uLightDir");
    u.lightColor = glGetUniformLocation(program, "uLightColor");
    u.skyAmbient = glGetUniformLocation(program, "uSkyAmbient");
    u.groundAmbient = glGetUniformLocation(program, "uGroundAmbient");
    u.fogColor = glGetUniformLocation(program, "uFogColor");
    u.sunDir = glGetUniformLocation(program, "uSunDir");
    u.sunColor = glGetUniformLocation(program, "uSunColor");
    u.dusk = glGetUniformLocation(program, "uDusk");
    u.fogDensity = glGetUniformLocation(program, "uFogDensity");
    u.headlightOn = glGetUniformLocation(program, "uHeadlightOn");
    u.headPos = glGetUniformLocation(program, "uHeadPos");
    u.headDir = glGetUniformLocation(program, "uHeadDir");
    u.headColor = glGetUniformLocation(program, "uHeadColor");
    u.hdr = glGetUniformLocation(program, "uHdr");
    u.time = glGetUniformLocation(program, "uTime");
    u.view = glGetUniformLocation(program, "uView");
    u.texture = glGetUniformLocation(program, "uTexture");
    u.waterLevel = glGetUniformLocation(program, "uWaterLevel");
    u.blockLightColor = glGetUniformLocation(program, "uBlockLightColor");
    u.wetness = glGetUniformLocation(program, "uWetness");
    u.translucent = glGetUniformLocation(program, "uTranslucent");
    u.daylight = glGetUniformLocation(program, "uDaylight");
    u.materialsOn = glGetUniformLocation(program, "uMaterialsOn");
    u.matReflect = glGetUniformLocation(program, "uMatReflect");
    u.matA = glGetUniformLocation(program, "uMatA");
    u.matB = glGetUniformLocation(program, "uMatB");
    u.zenith = glGetUniformLocation(program, "uZenith");
    u.horizon = glGetUniformLocation(program, "uHorizon");
    u.night = glGetUniformLocation(program, "uNight");
    u.overcast = glGetUniformLocation(program, "uOvercast");
    u.cloudMap = glGetUniformLocation(program, "uCloudMap");
    u.cloudArea = glGetUniformLocation(program, "uCloudArea");
    return u;
}

void AdvancedLighting::deletePrograms()
{
    if (m_cloudProgram)
    {
        glDeleteProgram(m_cloudProgram);
        m_cloudProgram = 0;
    }
    for (unsigned int &program : m_programs)
        if (program)
        {
            glDeleteProgram(program);
            program = 0;
        }
}

bool AdvancedLighting::makeShadowMaps()
{
    if (!makeShadowTarget(m_shadowSize, m_shadowTexture, m_shadowFbo))
        return false;
    // (none at a Shadows level without it: RenderPlan::shadows)
    if (m_farSize <= 0 || !makeShadowTarget(m_farSize, m_farTexture, m_farFbo))
    {
        if (m_farFbo)
            glDeleteFramebuffers(1, &m_farFbo);
        if (m_farTexture)
            glDeleteTextures(1, &m_farTexture);
        m_farFbo = m_farTexture = 0;
    }
    // The coarse map without the train, for stamping it (setStampFarTrain);
    // without it, or without glCopyImageSubData (OpenGL 4.3) to copy it,
    // the train is drawn into the coarse map with the rest.
    if (m_farTexture && glCopyImageSubData &&
        !makeShadowTarget(m_farSize, m_farBaseTexture, m_farBaseFbo))
    {
        if (m_farBaseFbo)
            glDeleteFramebuffers(1, &m_farBaseFbo);
        if (m_farBaseTexture)
            glDeleteTextures(1, &m_farBaseTexture);
        m_farBaseFbo = m_farBaseTexture = 0;
    }
    return true;
}

void AdvancedLighting::releaseShadowMaps()
{
    for (unsigned int *fbo : {&m_shadowFbo, &m_farFbo, &m_farBaseFbo})
        if (*fbo)
        {
            glDeleteFramebuffers(1, fbo);
            *fbo = 0;
        }
    for (unsigned int *texture : {&m_shadowTexture, &m_farTexture, &m_farBaseTexture})
        if (*texture)
        {
            glDeleteTextures(1, texture);
            *texture = 0;
        }
}

void AdvancedLighting::setShadowSizes(int fineSize, int farSize)
{
    // no size: the maps stay as they are (Shadows Off asks for Low's small
    // ones, RenderPlan::shadows, and draws no passes: frame.shadows)
    if (fineSize <= 0)
        return;
    farSize = farSize > 0 ? farSize : 0;
    // asked for before: made, or fallen back to High (not tried again
    // every frame; only another size tries again)
    if (fineSize == m_wantShadowSize && farSize == m_wantFarSize)
        return;
    m_wantShadowSize = fineSize;
    m_wantFarSize = farSize;
    if (!m_ok)
    {
        // (made at these sizes by init())
        m_shadowSize = fineSize;
        m_farSize = farSize;
        return;
    }
    if (fineSize == m_shadowSize && farSize == farShadowSize())
        return;
    // made again: nothing is in them until their next passes
    releaseShadowMaps();
    m_shadowMapValid = false;
    invalidateFarShadow();
    m_stamp = SunLight::TrainStamp();
    if (!makeShadowMapsOrHigh())
    {
        releaseShadowMaps();
        m_ok = false; // the fixed pipeline from now on, as on a card that cannot
    }
}

// The maps at the sizes asked for, or if the card cannot (memory), at
// High's, which it made before the levels.
bool AdvancedLighting::makeShadowMapsOrHigh()
{
    m_shadowSize = m_wantShadowSize;
    m_farSize = m_wantFarSize;
    if (makeShadowMaps())
        return true;
    releaseShadowMaps();
    m_shadowSize = 2048;
    m_farSize = 4096;
    return makeShadowMaps();
}

bool AdvancedLighting::init()
{
    while (!initStep())
    {
    }
    return m_ok;
}

bool AdvancedLighting::initStep()
{
    constexpr int kDone = 3;
    if (m_initStep >= kDone)
        return true;
    const int step = m_initStep++;
    bool made = true;
    if (step == 0)
        made = canInit() && makeLightProgram(kCutout);
    else if (step == 1)
        made = makeLightProgram(kOpaque);
    else
    {
        made = m_ok = makeTargets();
        if (m_ok)
            makeCloudShadows(); // (without them it is lit all the same)
    }
    if (!made)
    {
        deletePrograms();
        m_initStep = kDone; // not tried again
    }
    return m_initStep >= kDone;
}

// Shaders and framebuffer objects need OpenGL 2.0 and 3.0 (or the extensions).
bool AdvancedLighting::canInit()
{
    if (glCreateShader && glGenFramebuffers && glFramebufferTexture2D)
        return true;
    fprintf(stderr, "AdvancedLighting: OpenGL 3.0 is not available, using basic lighting\n");
    return false;
}

// The light shader, with or without the cut-out: the same fragment shader.
bool AdvancedLighting::makeLightProgram(int k)
{
    const char *vertexParts[3] = {"#version 120\n", kLandWaterMotionGlsl, kVertexShader};
    char materialCount[48];
    snprintf(materialCount, sizeof(materialCount), "#define MATERIAL_COUNT %d\n",
             static_cast<int>(Materials::Count));
    const char *fragmentParts[10] = {"#version 120\n",      k == kCutout ? "#define CUTOUT\n" : "",
                                     materialCount,         kOceanWavesGlsl,
                                     kUnderwaterOpticsGlsl, kSkyHorizonGlsl,
                                     kMaterialOpticsGlsl,   kMaterialLightingGlsl,
                                     kHeadlightGlsl,        kFragmentShader};
    const GLuint vs = compileShader(GL_VERTEX_SHADER, vertexParts, 3);
    const GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragmentParts, 10);
    m_programs[k] = vs && fs ? linkProgram(vs, fs) : 0;
    if (vs)
        glDeleteShader(vs);
    if (fs)
        glDeleteShader(fs);
    if (m_programs[k])
        m_uniforms[k] = locate(m_programs[k]);
    return m_programs[k] != 0;
}

bool AdvancedLighting::makeTargets()
{
    // Textured drawing code (glBindTexture on unit 0) keeps working through the
    // shader. Untextured code leaves the default texture object 0 bound, so
    // give that one a single white texel: multiplying by it changes nothing.
    {
        const GLubyte white[4] = {255, 255, 255, 255};
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }

    // The fine shadow map, and the coarse one round it; without the coarse
    // one (a GPU that cannot make it) the shadows fade out past the fine one.
    if (makeShadowMapsOrHigh())
        return true;
    releaseFramebuffer();
    return false;
}

// The cloud shadows' map and the program that fills it; without them
// the light shader works the cloud shadows out itself.
void AdvancedLighting::makeCloudShadows()
{
    {
        const char *cloudVertex[2] = {"#version 120\n", kCloudVertex};
        const char *cloudFragment[3] = {"#version 120\n", kSkyHorizonGlsl, kCloudFragment};
        const GLuint cvs = compileShader(GL_VERTEX_SHADER, cloudVertex, 2);
        const GLuint cfs = compileShader(GL_FRAGMENT_SHADER, cloudFragment, 3);
        m_cloudProgram = cvs && cfs ? linkProgram(cvs, cfs) : 0;
        if (cvs)
            glDeleteShader(cvs);
        if (cfs)
            glDeleteShader(cfs);
    }
    if (m_cloudProgram)
    {
        glGenTextures(1, &m_cloudTexture);
        glBindTexture(GL_TEXTURE_2D, m_cloudTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, kCloudMapSize, kCloudMapSize, 0, GL_RED, GL_FLOAT,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        GLint previous = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
        glGenFramebuffers(1, &m_cloudFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, m_cloudFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_cloudTexture,
                               0);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous));
        if (status != GL_FRAMEBUFFER_COMPLETE)
        {
            fprintf(stderr, "AdvancedLighting: cloud shadow framebuffer incomplete (0x%x)\n",
                    status);
            glDeleteFramebuffers(1, &m_cloudFbo);
            glDeleteTextures(1, &m_cloudTexture);
            glDeleteProgram(m_cloudProgram);
            m_cloudFbo = m_cloudTexture = m_cloudProgram = 0;
        }
    }
}

void AdvancedLighting::prepare(const LightingFrame &frame)
{
    m_shadowMapValid = false;
    m_plan.farUsed = false;
    m_plan.farNeedsUpdate = false;
    m_plan.farTrain = false;
    m_stamp.needed = false;
    m_cloudArea[3] = m_cloudShadows ? 0.0f : -1.0f; // (-1: Clouds Off, none)
    if (!m_ok)
        return;
    SunLight::plan(frame, m_shadowSize, m_farTexture ? m_farSize : 0, m_farState, m_plan,
                   stamping());
    // The stamp again when the coarse map under it is drawn again, or the
    // train moves in it, or comes out of it (its shadow wiped off).
    if (stamping())
        m_stamp.update(m_plan, frame, m_farSize);
    if (m_bakeClouds && m_cloudShadows && m_cloudProgram)
        bakeCloudShadows(frame);
}

void AdvancedLighting::bakeCloudShadows(const LightingFrame &frame)
{
    // Round the focus (or the shadow casters' middle), its corner on the
    // texel grid, so a texel stays on the same ground as the camera moves.
    float middle[3];
    for (int i = 0; i < 3; ++i)
        middle[i] =
            frame.hasFocus ? frame.focus[i] : 0.5f * (frame.casterMin[i] + frame.casterMax[i]);
    const float reach = kCloudTexel * static_cast<float>(kCloudMapSize);
    const float x0 = floorf((middle[0] - reach * 0.5f) / kCloudTexel) * kCloudTexel;
    const float z0 = floorf((middle[2] - reach * 0.5f) / kCloudTexel) * kCloudTexel;

    GLint previousDraw = 0, previousRead = 0, previousProgram = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousRead);
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glPushAttrib(GL_VIEWPORT_BIT | GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, m_cloudFbo);
    glViewport(0, 0, kCloudMapSize, kCloudMapSize);
    for (GLenum cap : {GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST,
                       GL_ALPHA_TEST, GL_CLIP_PLANE0})
        glDisable(cap);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(m_cloudProgram);
    glUniform2f(glGetUniformLocation(m_cloudProgram, "uCloudOrigin"), x0, z0);
    glUniform1f(glGetUniformLocation(m_cloudProgram, "uCloudTexel"), kCloudTexel);
    glUniform3fv(glGetUniformLocation(m_cloudProgram, "uSunDir"), 1, m_plan.sky.sunDir);
    glUniform1f(glGetUniformLocation(m_cloudProgram, "uTime"), frame.time);
    glUniform1f(glGetUniformLocation(m_cloudProgram, "uOvercast"), m_plan.sky.overcast);
    glBegin(GL_QUADS);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glVertex2f(1.0f, 1.0f);
    glVertex2f(-1.0f, 1.0f);
    glEnd();
    glUseProgram(static_cast<GLuint>(previousProgram));
    // the frame buffers back before the draw buffer is (GL_COLOR_BUFFER_BIT):
    // the caller's may not suit this one
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previousDraw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousRead));
    glPopAttrib();

    m_cloudArea[0] = x0;
    m_cloudArea[1] = z0;
    m_cloudArea[2] = 1.0f / reach;
    m_cloudArea[3] = 1.0f;
}

void AdvancedLighting::setStampFarTrain(bool on)
{
    if (on == m_stampTrain)
        return;
    // the coarse map is drawn into another texture now: draw it again
    m_stampTrain = on;
    m_farState.valid = false;
    m_stamp.hasTrain = false;
}

void AdvancedLighting::beginShadowPass(int cascade)
{
    if (!m_ok)
        return;
    m_cascade = cascade >= 1 && m_plan.farUsed ? (cascade == 2 && stamping() ? 2 : 1) : 0;
    m_inShadowPass = true;
    const bool coarse = m_cascade >= 1;

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_previousFbo);
    // While stamping: the coarse map without the train goes into its own
    // texture; the stamp starts from a copy of it.
    GLuint target = coarse ? m_farFbo : m_shadowFbo;
    if (m_cascade == 1 && stamping())
        target = m_farBaseFbo;

    glPushAttrib(GL_VIEWPORT_BIT | GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT |
                 GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_SCISSOR_BIT);
    if (m_cascade == 2)
    {
        // Off the copy with the train where it was: the whole map when it
        // was drawn again this frame, else only round where the train was.
        // The train is then drawn only round where it is now.
        glDisable(GL_SCISSOR_TEST);
        glDepthMask(GL_TRUE);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_farBaseFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_farFbo);
        if (m_stamp.whole)
            glBlitFramebuffer(0, 0, m_farSize, m_farSize, 0, 0, m_farSize, m_farSize,
                              GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        else if (m_stamp.hasTrain)
        {
            const int *r = m_stamp.rect;
            glCopyImageSubData(m_farBaseTexture, GL_TEXTURE_2D, 0, r[0], r[1], 0, m_farTexture,
                               GL_TEXTURE_2D, 0, r[0], r[1], 0, r[2] - r[0], r[3] - r[1], 1);
        }
        if (m_plan.farTrain)
        {
            const int *r = m_stamp.trainRect;
            glEnable(GL_SCISSOR_TEST);
            glScissor(r[0], r[1], r[2] - r[0], r[3] - r[1]);
        }
    }
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadMatrixf(coarse ? m_plan.coarse.projection : m_plan.fine.projection);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadMatrixf(coarse ? m_plan.coarse.view : m_plan.fine.view);

    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, coarse ? m_farSize : m_shadowSize, coarse ? m_farSize : m_shadowSize);
    glDepthMask(GL_TRUE);
    if (m_cascade != 2)
        glClear(GL_DEPTH_BUFFER_BIT);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 4.0f);
}

void AdvancedLighting::endShadowPass()
{
    if (!m_ok)
        return;
    m_inShadowPass = false;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_previousFbo));
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glPopAttrib();
    if (m_cascade == 2)
    {
        m_stamp.drawn(m_plan.farTrain);
    }
    else if (m_cascade == 1)
    {
        m_farState.valid = true;
        m_plan.farNeedsUpdate = false;
    }
    else
        m_shadowMapValid = true;
}

void AdvancedLighting::setUniforms(const Uniforms &u, const LightingFrame &frame,
                                   const float view[16], const float invView[16])
{
    const SunLight::Plan &p = m_plan;
    glUniformMatrix4fv(u.invView, 1, GL_FALSE, invView);
    glUniformMatrix4fv(u.lightMatrix, 1, GL_FALSE, p.fine.matrix);
    glUniform1i(u.shadowMap, 1);
    glUniform1i(u.shadowsOn, (frame.shadows && m_shadowMapValid) ? 1 : 0);
    glUniform1f(u.shadowTexel, p.fine.texel);
    glUniform1f(u.normalOffset, p.fine.normalOffset);
    glUniform1f(u.depthBias, p.fine.depthBias);
    glUniformMatrix4fv(u.farMatrix, 1, GL_FALSE, p.coarse.matrix);
    glUniform1i(u.farShadowMap, 2);
    glUniform1i(u.farOn, (frame.shadows && farShadowValid()) ? 1 : 0);
    glUniform1f(u.farTexel, p.coarse.texel);
    glUniform1f(u.farNormalOffset, p.coarse.normalOffset);
    glUniform1f(u.farDepthBias, p.coarse.depthBias);
    glUniform3fv(u.lightDir, 1, p.sky.lightDir);
    glUniform3fv(u.lightColor, 1, p.sky.lightColor);
    glUniformMatrix4fv(u.view, 1, GL_FALSE, view);
    glUniform1i(u.hdr, frame.hdr ? 1 : 0);
    glUniform1f(u.time, frame.time);
    glUniform1i(u.texture, 0);
    glUniform3fv(u.skyAmbient, 1, p.skyAmbient);
    glUniform3fv(u.groundAmbient, 1, p.groundAmbient);
    glUniform3fv(u.fogColor, 1, p.fogColor);
    glUniform3fv(u.sunDir, 1, p.sky.sunDir);
    glUniform3fv(u.sunColor, 1, p.sunColor);
    glUniform1f(u.dusk, p.sky.dusk);
    glUniform1f(u.fogDensity, SunLight::fogDensity(frame));
    glUniform1f(u.wetness,
                frame.wetness < 0.0f ? 0.0f : (frame.wetness > 1.0f ? 1.0f : frame.wetness));
    glUniform1i(u.translucent, 0);
    glUniform1f(u.daylight, p.daylight);
    glUniform1f(u.night, p.sky.night);
    glUniform1f(u.overcast, p.sky.overcast);
    glUniform1i(u.cloudMap, kCloudUnit);
    glUniform4fv(u.cloudArea, 1, m_cloudArea);
    glUniform1f(u.waterLevel, frame.waterLevel);
    const float crystalLight[3] = {0.12f, 0.55f, 0.75f};
    glUniform3fv(u.blockLightColor, 1, crystalLight);

    // Special materials: their numbers, and how their reflections are drawn
    // (the post pass traces them only in the pass that says so).
    const bool materials = frame.materials != nullptr;
    glUniform1i(u.materialsOn, materials ? 1 : 0);
    if (materials)
    {
        float a[Materials::Count * 4];
        float b[Materials::Count * 4];
        frame.materials->uniforms(a, b);
        glUniform4fv(u.matA, Materials::Count, a);
        glUniform4fv(u.matB, Materials::Count, b);
        int reflect = frame.materialReflections;
        if (reflect == static_cast<int>(Materials::Reflections::Screen) && !frame.materialsInPost)
            reflect = static_cast<int>(Materials::Reflections::Sky);
        glUniform1i(u.matReflect, reflect);
        glUniform3fv(u.zenith, 1, p.sky.zenith);
        glUniform3fv(u.horizon, 1, p.sky.horizon);
    }

    glUniform1i(u.headlightOn, p.headlightOn ? 1 : 0);
    if (p.headlightOn)
    {
        glUniform3fv(u.headPos, 1, p.headPos);
        glUniform3fv(u.headDir, 1, p.headDir);
        glUniform3fv(u.headColor, 1, p.headColor);
    }
}

void AdvancedLighting::begin(const LightingFrame &frame)
{
    if (!m_ok)
        return;

    float view[16];
    float invView[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, view);
    if (!invert(view, invView))
        identity(invView);

    // both programs alike; the one with the cut-out stays bound, as anything
    // drawn through the shader may need it (BlockMesh switches per texture)
    for (int k : {kOpaque, kCutout})
    {
        glUseProgram(m_programs[k]);
        setUniforms(m_uniforms[k], frame, view, invView);
    }
    m_headOn = m_plan.headlightOn;
    BlockMesh::setCutoutPrograms(m_programs[kCutout], m_programs[kOpaque]);

    // The mirrored picture leaves out what is below the water: the plane
    // y = clipBelowY in world space, which glClipPlane() takes through the
    // modelview matrix of now (the camera's), into eye space, where the
    // vertex shader's gl_ClipVertex is.
    m_clipping = frame.clipBelowY > -1.0e8f;
    if (m_clipping)
    {
        const GLdouble plane[4] = {0.0, 1.0, 0.0, -static_cast<GLdouble>(frame.clipBelowY)};
        glClipPlane(GL_CLIP_PLANE0, plane);
        glEnable(GL_CLIP_PLANE0);
    }

    glActiveTexture(GL_TEXTURE0 + kCloudUnit);
    glBindTexture(GL_TEXTURE_2D, m_cloudTexture);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_farTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_shadowTexture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0); // the white default texture
    m_active = true;
}

void AdvancedLighting::end()
{
    if (!m_active)
        return;
    if (m_clipping)
        glDisable(GL_CLIP_PLANE0);
    m_clipping = false;
    BlockMesh::setCutoutPrograms(0, 0);
    glActiveTexture(GL_TEXTURE0 + kCloudUnit);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(0);
    m_active = false;
}

void AdvancedLighting::setTranslucent(bool translucent)
{
    if (!m_active)
        return;
    // in both programs; the one with the cut-out bound again after
    for (int k : {kOpaque, kCutout})
    {
        glUseProgram(m_programs[k]);
        glUniform1i(m_uniforms[k].translucent, translucent ? 1 : 0);
    }
}
