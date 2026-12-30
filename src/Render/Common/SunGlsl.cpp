/************************************************************************
     File:        SunGlsl.cpp

     Comment:     The sun's light for OpenGL and Vulkan. See SunGlsl.h.

*************************************************************************/

#include "SunGlsl.h"

#include <cctype>

#include "Headlight.h"
#include "MaterialLighting.h"
#include "MaterialOptics.h"
#include "Materials.h"
#include "SkyHorizon.h"
#include "UnderwaterOptics.h"

namespace
{
// ---------------------------------------------------------------------
// OpenGL's own declarations (Vulkan's: kVulkanHead)
// ---------------------------------------------------------------------

const char *const kOpenGlDeclarations = R"GLSL(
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
uniform vec3 uGuidePos;
uniform vec3 uGuideColor;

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
uniform sampler2D uCloudMap;   // the cloud shadows (cloudShadowAt()) ...
uniform vec4 uCloudArea;       // ... and where they lie

varying vec3 vWorldPos;
varying vec3 plantWind;
varying vec3 vWorldNormal;
varying vec4 vColor;
varying vec4 vExtra;
varying float vMaterial;
)GLSL";

// ---------------------------------------------------------------------
// Both renderers' (in several string literals: MSVC takes each of at most
// 16380 bytes). Written with OpenGL's names; port() puts Vulkan's in.
// ---------------------------------------------------------------------

const char *const kFunctions = R"GLSL(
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
    float rot = skyIgn(gl_FragCoord.xy) * 6.2831853;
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
        lit += shadow2D(map, vec3(c.xy + o, c.z)).r;
    }
    return lit / float(taps);
}

// The cloud shadows from their map (AdvancedLighting::setBakeCloudShadows)
// where it reaches and holds this frame's: uCloudArea's x and z its corner,
// z 1 / how far it reaches, w 1 while it is on. Elsewhere worked out; w
// below 0: no cloud shadows (Clouds Off).
float cloudShadowAt(vec3 p)
{
    if (uCloudArea.w < 0.0)
        return 1.0;
    vec2 at = (p.xz - uCloudArea.xy) * uCloudArea.z;
    if (uCloudArea.w > 0.0 && all(greaterThan(at, vec2(0.001))) && all(lessThan(at, vec2(0.999))))
        return texture2D(uCloudMap, at).r;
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
)GLSL";

// main(): what the surface is, how wet, and how much of the sun reaches it.
const char *const kMainSurface = R"GLSL(
void main()
{
    float matValue = vMaterial;
    // (OpenGL's mirrored picture is clipped at the water by gl_ClipVertex: a
    // discard here would keep the card from testing the depth before the
    // shader. Vulkan's builds with no cut-out, SUN_OPAQUE, are clipped by the
    // vertex shader too; the others here.)
#ifdef VULKAN
#ifdef SUN_OPAQUE
    const bool cut = false;
#else
    bool cut = vWorldPos.y < sun.scene.x; // the mirrored picture: nothing below the water
#ifndef SUN_RAYS
    if (cut)
        discard;
#endif
    if (abs(vMaterial) >= 16.0) {
        // One of two levels changing places (blocksSun.vert put both in here).
        // Thrown away only after its texel is read, below: the pixels beside
        // it need this one's place in the picture for the size of theirs.
        matValue = (floor(abs(vMaterial)) - 16.0) * 0.25;
        cut = cut || leftOut(sign(vMaterial) * (1.0 + fract(abs(vMaterial))), gl_FragCoord.xy);
    }
#endif
#endif
    vec3 n = normalize(vWorldNormal);
    if (vExtra.x < -0.25 && n.y > 0.5) {
        // the island's water: small ripples running over it catch the sun
        vec2 p = vWorldPos.xz;
        float a = cos((p.x + p.y) * 0.6 - uTime * 1.2) * 0.35;
        vec2 slope = vec2(cos(p.x * 0.9 + uTime * 1.6) * 0.5 + a, cos(p.y * 0.8 - uTime * 1.4) * 0.5 + a);
        n = normalize(vec3(-slope.x * 0.12, 1.0, -slope.y * 0.12));
    }
    vec3 cameraPos = uInvView[3].xyz;
    vec4 texel = texture2D(uTexture, gl_TexCoord[0].st);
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
    bool foliage = vColor.a > 0.99 && vColor.a < 0.999;
    vec4 base = vec4(vColor.rgb, foliage ? 1.0 : vColor.a) * texel;
    vec3 albedo = pow(base.rgb, vec3(2.2));

    // What it is made of (Materials.h), and how much of this texel is: an
    // ore's flecks, not the stone round them.
    float matTag = uMaterialsOn != 0 ? matValue : 0.0;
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
    bool dry = false;
#ifdef VULKAN
    dry = inTunnel(vWorldPos);
#endif
    if (!dry && vWorldPos.y > uWaterLevel) {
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
    if (!dry && vWorldPos.y < uWaterLevel)
        submerge = smoothstep(0.0, 0.9, uWaterLevel - vWorldPos.y);
    // A narrow shadow edge can sweep a whole flower as the crossed quads
    // bend. Keep most of the direct-light lookup in the plant's rest pose.
    // Geometry, its cast shadow and underwater plants still move fully.
    vec3 receiver = vWorldPos;
    receiver.xz -= plantWind.xz * (0.80 * (1.0 - submerge));
    float shadow = 1.0;
    // (under water the edge only a little softer, for the light the water
    // scatters round it: the caustics are the sun's direct light, focused by
    // the waves, so whatever blocks the sun cuts a gap in them; they do not
    // wrap round into the shadow)
    if (uShadowsOn != 0)
#ifdef SUN_RAYS
        // (the maps' shadows in the sea's mirrored picture: a small picture that
        // the waves break up, and as many rays as a quarter of the screen)
        shadow = sun.fine.w > 1.5
                     ? shadowTraced(receiver, normalize(vWorldNormal), l, submerge,
                                    uWaterLevel - vWorldPos.y, foliage, plantWind.y > 0.0, cut)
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
    float cloudSh = shadow > 0.001 ? cloudShadowAt(vWorldPos) : 1.0;

    vec3 lightVec = l;
    shadow *= mix(cloudSh, 1.0, submerge * 0.5);

    vec3 light = uLightColor * shadow;
    // Lava (and a crystal, which shines as brightly by itself) is lit from
    // within: the sun adds little to it, so a side turned from the sun is
    // as bright as one facing it (at dusk the sides of the lava's steps
    // stood out as dark bands).
    float selfLit = smoothstep(0.9, 1.0, vExtra.x);
    light *= 1.0 - 0.75 * selfLit;
    vec3 skyAmbient = uSkyAmbient * vExtra.w;
    vec3 groundAmbient = uGroundAmbient * vExtra.w;
    vec3 waterFill = vec3(0.0);
    if (!dry && vWorldPos.y < uWaterLevel) {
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
        light *= mix(vec3(1.0), sunThroughWater(depth, l), submerge) *
               pow(caustic, vec3(mix(1.0, 1.3, sunShare))) * mix(1.0, 1.35, sunShare);
        // the moon's light hardly reaches the sea bed: dark at night
        // (at night the shallows lit by the moon showed as one pale sheet
        // through the water: the moon reaches a sea bed faintly)
        light *= mix(1.0, mix(0.22, 1.0, uDaylight), submerge);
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
        light *= mix(vec3(1.0), mix(mix(vec3(1.0), vec3(1.08), uDaylight), vec3(1.32, 1.18, 1.12), lowSun),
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
        light = max(light, scattered * shadow);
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
)GLSL";

// ... the light on it: from all round, from the sun, and what it mirrors.
const char *const kMainLight = R"GLSL(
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
    float skyOcc = smoothstep(0.05, 0.6, vExtra.w);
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
            float g = glint(vWorldPos, n, lightVec, v, mB.x, hue);
            spec += g * mB.x * 30.0 * mix(vec3(1.0), hue * 1.6, mB.y) * light;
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
)GLSL";

// ... the lamps, the headlight, the haze, and out.
const char *const kMainLamps = R"GLSL(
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

    // Small moving area light. Fade to zero at the edge and limit the
    // reflection on polished rails so it never washes out their texture.
    if (uGuideColor.r > 0.0) {
        vec3 delta = uGuidePos - vWorldPos;
        float d2 = dot(delta, delta);
        if (d2 < 225.0) {
            vec3 l = delta * inversesqrt(max(d2, 0.0001));
            float edge = 1.0 - d2 / 225.0;
            float reach = edge * edge / (1.0 + 0.048 * d2);
            float facing = max(dot(n, l), 0.0);
            float shine = pow(max(dot(reflect(-v, n), l), 0.0), 24.0);
            float gloss = 0.06 + 0.48 * metal * matMask + 0.20 * wet;
            color += uGuideColor * reach * facing * (1.55 * albedo + gloss * shine);
        }
    }

    // the train's headlight (Headlight.h)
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

// ---------------------------------------------------------------------
// Vulkan's own
// ---------------------------------------------------------------------

const char *const kVulkanNote =
    "// Made by SunGlsl::port() (src/Render/Common/SunGlsl.cpp) from the GLSL OpenGL's\n"
    "// AdvancedLighting has too: do not edit. Change it there, then run\n"
    "// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.\n"
    "//\n"
    "// The sun's light, worked out at each pixel: the fragment shader of the blocks\n"
    "// (blocksSun.vert) and of the track and the train (modelsSun.vert) when Lighting\n"
    "// is Sun (VulkanSun.cpp).\n";

const char *const kVulkanHead = R"GLSL(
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
)GLSL";

// (after the sky's and the sea's GLSL, which it calls)
const char *const kVulkanRays = R"GLSL(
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
)GLSL";

// What the shared GLSL calls by OpenGL's names, in Vulkan's: first the
// switches (OpenGL's are ints, the Sun block's floats) and what is more than
// one word, then the names.
const char *const kPhrases[][2] = {
    {"uShadowsOn != 0", "sun.fine.w > 0.5"},     {"uFarOn != 0", "sun.coarse.w > 0.5"},
    {"uMaterialsOn != 0", "sun.zenith.w > 0.5"}, {"uMatReflect != 0", "sun.horizon.w > 0.5"},
    {"uMatReflect == 2", "sun.horizon.w > 1.5"}, {"uHeadlightOn != 0", "sun.headPosition.w > 0.5"},
    {"uHdr != 0", "sun.scene.y > 0.5"},          {"uTranslucent != 0", "kSeeThrough"},
    {"uTranslucent == 0", "!kSeeThrough"},       {"uInvView[3].xyz", "sun.camera.xyz"},
    {"uSunDir.y", "sun.sunDirection.y"},         {"gl_TexCoord[0].st", "uv"},
    {"gl_FragCoord.xy", "openGlPixel()"},        {"gl_FragData[0]", "outColor"},
    {"gl_FragData[1]", "outMaterial"},
};
const char *const kNames[][2] = {
    {"uShadowMap", "fineMap"},
    {"uLightMatrix", "sun.fineMatrix"},
    {"uNormalOffset", "sun.fine.x"},
    {"uDepthBias", "sun.fine.y"},
    {"uShadowTexel", "sun.fine.z"},
    {"uFarShadowMap", "farMap"},
    {"uFarMatrix", "sun.farMatrix"},
    {"uFarNormalOffset", "sun.coarse.x"},
    {"uFarDepthBias", "sun.coarse.y"},
    {"uFarTexel", "sun.coarse.z"},
    {"uLightDir", "sun.lightDirection.xyz"},
    {"uLightColor", "sun.lightColour.rgb"},
    {"uSkyAmbient", "sun.skyAmbient.rgb"},
    {"uGroundAmbient", "sun.groundAmbient.rgb"},
    {"uFogColor", "sun.fogColour.rgb"},
    {"uFogDensity", "sun.fogColour.w"},
    {"uSunDir", "sun.sunDirection.xyz"},
    {"uDusk", "sun.sunDirection.w"},
    {"uSunColor", "sun.sunColour.rgb"},
    {"uDaylight", "sun.sunColour.w"},
    {"uNight", "sun.scene.z"},
    {"uWetness", "sun.scene.w"},
    {"uOvercast", "sun.lightColour.w"},
    {"uWaterLevel", "sun.lightDirection.w"},
    {"uTime", "sun.camera.w"},
    {"uBlockLightColor", "sun.blockLight.rgb"},
    {"uHeadPos", "sun.headPosition.xyz"},
    {"uHeadDir", "sun.headDirection.xyz"},
    {"uGuidePos", "sun.guidePos.xyz"},
    {"uGuideColor", "sun.guideColor.xyz"},
    {"uHeadColor", "sun.headColour.rgb"},
    {"uZenith", "sun.zenith.rgb"},
    {"uHorizon", "sun.horizon.rgb"},
    {"uMatA", "sun.materialA"},
    {"uMatB", "sun.materialB"},
    {"uCloudMap", "cloudMap"},
    {"uCloudArea", "sun.cloudArea"},
    {"uTexture", "picture"},
    {"vWorldPos", "worldPosition"},
    {"vWorldNormal", "worldNormal"},
    {"vColor", "colour"},
    {"vExtra", "extra"},
    {"vMaterial", "material"},
    {"texture2D", "texture"},
    {"shadow2D", "texture"}, // one float: its .r is still that float
};

// A name of OpenGL's still in `glsl` (uSomething, vSomething, gl_Frag...,
// gl_TexCoord), or empty: one kNames does not know.
std::string leftOver(const std::string &glsl)
{
    const auto inWord = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    };
    for (size_t at = 0; at < glsl.size();)
    {
        if (!inWord(glsl[at]))
        {
            ++at;
            continue;
        }
        size_t end = at;
        while (end < glsl.size() && inWord(glsl[end]))
            ++end;
        const std::string word = glsl.substr(at, end - at);
        if ((word.size() > 1 && (word[0] == 'u' || word[0] == 'v') &&
             std::isupper(static_cast<unsigned char>(word[1]))) ||
            word.compare(0, 7, "gl_Frag") == 0 || word == "gl_TexCoord")
            return word;
        at = end;
    }
    return "";
}

std::string materialCount()
{
    return "#define MATERIAL_COUNT " + std::to_string(static_cast<int>(Materials::Count)) + "\n";
}

// A part that a file of its own holds for several shaders to #include.
std::string included(const char *header, const char *what, const char *glsl)
{
    return std::string("// Made by SunGlsl::shaderFiles() from ") + header +
           ": do not edit. Change it there,\n// then run SeaParityCheck --write-shaders and "
           "scripts/check.ps1 -Stage shaders.\n" +
           what + SeaGlsl::precise(glsl);
}
} // namespace

namespace SunGlsl
{
std::string openGlFragment(bool cutout)
{
    std::string text = "#version 120\n";
    if (cutout)
        text += "#define CUTOUT\n";
    text += materialCount();
    for (const char *part : {kOceanWavesGlsl, kUnderwaterOpticsGlsl, kSkyHorizonGlsl,
                             kMaterialOpticsGlsl, kMaterialLightingGlsl, kHeadlightGlsl,
                             kOpenGlDeclarations, kFunctions, kMainSurface, kMainLight, kMainLamps})
        text += part;
    return text;
}

std::string port(std::string &error)
{
    std::string shared;
    for (const char *part : {kFunctions, kMainSurface, kMainLight, kMainLamps})
        shared += part;
    for (const auto &phrase : kPhrases)
        for (size_t at = shared.find(phrase[0]); at != std::string::npos;
             at = shared.find(phrase[0], at + std::string(phrase[1]).size()))
            shared.replace(at, std::string(phrase[0]).size(), phrase[1]);
    for (const auto &name : kNames)
        shared = SeaGlsl::replaceWord(shared, name[0], name[1]);
    const std::string unknown = leftOver(shared);
    if (!unknown.empty())
    {
        error = "the sun's GLSL: " + unknown + " has no name in Vulkan (kNames in SunGlsl.cpp)";
        return "";
    }
    // The functions it calls, then Vulkan's own, then what both have. (The
    // hashes `precise`: see SeaGlsl::precise().)
    std::string parts = "\n#include \"skyHorizon.glsl\"\n";
    for (const char *part : {kOceanWavesGlsl, kUnderwaterOpticsGlsl, kHeadlightGlsl})
        parts += part;
    parts += "\n#include \"materialOptics.glsl\"\n";
    parts += kMaterialLightingGlsl;
    parts += SeaGlsl::replaceWord(SeaGlsl::kTunnel, "uTunnel", "sun.tunnel");
    return "#version 460\n" + std::string(kVulkanNote) + materialCount() + kVulkanHead +
           SeaGlsl::precise(parts) + kVulkanRays + SeaGlsl::precise(shared);
}

std::vector<SeaGlsl::ShaderFile> shaderFiles()
{
    std::string error;
    const std::string sun = port(error);
    return {
        {"src/Render/shaders/sun.frag", error.empty() ? sun : ""},
        {"src/Render/shaders/skyHorizon.glsl",
         included("SkyHorizon.h", "// The sky's colours, the haze, the clouds and their shadows.\n",
                  kSkyHorizonGlsl)},
        {"src/Render/shaders/materialOptics.glsl",
         included("MaterialOptics.h",
                  "// What the special materials mirror of the sky; after skyHorizon.glsl.\n",
                  kMaterialOpticsGlsl)}};
}
} // namespace SunGlsl
