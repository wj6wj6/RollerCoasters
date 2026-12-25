// The sun's light for Vulkan, worked out at each pixel: the fragment shader of
// the blocks (blocksSun.vert) and of the track and the train (modelsSun.vert)
// when Lighting is Sun (VulkanSun.cpp). AdvancedLighting.cpp has OpenGL's, in
// GLSL 1.20, to compare; this is that shader, the special materials too
// (step 10c: the sky mirrored here; 10d: with Reflections Screen, what the
// sea's post pass traces written into the scene's second picture). Step 8a
// adds what the sea
// needs (VulkanSea): HDR out for its last pass, nothing below the water in
// the mirrored picture, the wet band along the shore, and the light under
// the water (the caustics, the sea's colour, the night there).
#version 460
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
#extension GL_GOOGLE_include_directive : require
#endif

// this draw's picture (set 1, as blocks.frag and models.frag have it)
layout(set = 1, binding = 0) uniform sampler2D picture;

// The sun's data for this frame (VulkanSun::SunData, std140), set 2
layout(set = 2, binding = 0) uniform Sun
{
    mat4 fineMatrix;     // world to the fine shadow map's texture coordinates and depth
    mat4 farMatrix;      // ... the coarse one's, round it
    vec4 lightDirection; // towards the sun or the moon; .w: the water's level
    vec4 lightColour;    // .w: how overcast, 0 clear, 1 rain clouds
    vec4 skyAmbient;     // the light from the sky ...
    vec4 groundAmbient;  // ... and from the ground
    vec4 fogColour;      // linear; .w: the fog's density
    vec4 sunDirection;   // .w: how much it is dusk
    vec4 sunColour;      // zero while the sun is down; .w: daylight, 1 by day
    vec4 camera;         // where it is; .w: seconds
    vec4 fine;           // normal offset, depth bias, texel; .w: 1 if drawn this frame
    vec4 coarse;         // the same for the coarse map; .w: 1 if it is used
    vec4 blockLight;     // the colour crystals and sea lanterns cast; .w: the picture's
                         // height, 0 when its rows are OpenGL's already (the sea's)
    vec4 scene;          // the pass (VulkanSun::Pass): below this height cut away;
                         // 1 for HDR out; 1 once the night is dark; wetness
    vec4 headPosition;   // the train's headlight (step 10a); .w: 1 when it is on
    vec4 headDirection;  // where it points
    vec4 headColour;
    // Step 10c: the special materials (Materials.h), AdvancedLighting's
    // uZenith, uHorizon, uMatA and uMatB
    vec4 zenith;  // .w: 1 with the special materials on
    vec4 horizon; // .w: how they mirror (Materials::Reflections): 0 not, 1 the sky, 2 the sky
                  // and, traced by the sea's post pass (step 10d), what is on screen
    vec4 materialA[10]; // roughness, metallic, F0, clear coat (Materials::Count of them)
    vec4 materialB[10]; // sparkle, iridescence, emissive
    // Step 10n: the cloud shadows' map (VulkanSun::setBakeCloudShadows): x
    // and z of its corner, 1 / how far it reaches; .w: 1 while it holds
    // this frame's
    vec4 cloudArea;
} sun;
// The two shadow maps, read with a comparison (VulkanSun's sampler):
// texture(map, vec3(uv, depth)) is 1 where depth <= the map's, else 0,
// blended between the four texels round uv.
layout(set = 2, binding = 1) uniform sampler2DShadow fineMap;
layout(set = 2, binding = 2) uniform sampler2DShadow farMap;
// step 10n: the clouds' shadow, worked out once a frame (cloudMap.frag)
layout(set = 2, binding = 3) uniform sampler2D cloudMap;
#ifdef SUN_RAYS
#define RAYS_SET 2
#include "rayTracing.glsl"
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
layout(location = 6) in float swaying; // over 0: a plant that sways (blocksSun.vert); SUN_RAYS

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

// SkyHorizon.h's GLSL, as it is there (SunParityCheck checks it is):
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
// END SkyHorizon.h

// UnderwaterOptics.h's GLSL, as it is there (SeaParityCheck checks it is):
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
// END UnderwaterOptics.h

// Percentage closer filtering over a per-pixel rotated 12-tap Vogel spiral.
// Each tap is a hardware 2x2 comparison, and IGN rotation removes stepped PCF
// bands while slope-scaled normal offset reduces both acne and peter-panning.
// edge: how near the edge of the map p lies (0.5 at it), 1 past its far plane.
float shadowIn(sampler2DShadow map, mat4 m, vec3 p, vec3 n, vec3 l, vec4 settings, int taps,
               out float edge)
{
    float slopeOffset = settings.x * mix(0.65, 1.40, 1.0 - max(dot(n, l), 0.0));
    vec4 sc = m * vec4(p + n * slopeOffset, 1.0);
    vec3 c = sc.xyz / sc.w;
    edge = max(abs(c.x - 0.5), abs(c.y - 0.5));
    if (c.z >= 1.0)
    {
        edge = 1.0;
        return 1.0;
    }
    c.z -= settings.y;
    // (gl_FragCoord counted from the bottom row, as in OpenGL, so the dither
    // matches AdvancedLighting's pixel for pixel; the sea's pictures have
    // OpenGL's rows already)
    float rows = sun.blockLight.w;
    vec2 pixel = vec2(gl_FragCoord.x, rows > 0.0 ? rows - gl_FragCoord.y : gl_FragCoord.y);
    float rot = skyIgn(pixel) * 6.2831853;
    float lit = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        if (i >= taps)
            break;
        float a = float(i) * 2.39996 + rot;
        float r = sqrt((float(i) + 0.5) / float(taps)) * 1.85;
        vec2 o = vec2(cos(a), sin(a)) * (r * settings.z);
        lit += texture(map, vec3(c.xy + o, c.z));
    }
    return lit / float(taps);
}

// The fine map round the camera, and past its edge the coarse one, which
// fades out at its own edge; between them they blend, so no line shows
// where one hands over to the other. blur widens the filter (under water,
// where the water scatters light round the edges of shadows).
float shadowAt(vec3 p, vec3 n, vec3 l, float blur)
{
    float edge;
    vec4 fine4 = vec4(sun.fine.xy, sun.fine.z * blur, sun.fine.w);
    float fine = shadowIn(fineMap, sun.fineMatrix, p, n, l, fine4, 12, edge);
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (sun.coarse.w > 0.5)
    {
        float farEdge;
        vec4 coarse4 = vec4(sun.coarse.xy, sun.coarse.z * blur, sun.coarse.w);
        coarse = shadowIn(farMap, sun.farMatrix, p, n, l, coarse4, 5, farEdge);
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
// instead of uniform plastic highlights; a film of water (wet) makes the
// surface smoother, tighter and brighter. specScale tones it down on leaves
// and under the water.
vec3 blinnPhong(vec3 albedo, vec3 n, vec3 l, vec3 v, float wet, float specScale)
{
    float ndl = max(dot(n, l), 0.0);
    vec3 h = normalize(l + v);
    // (clamped: v.h can round a hair above 1, and pow() of the negative
    // 1 - vdh is NaN)
    float vdh = clamp(dot(v, h), 0.0, 1.0);
    float f0 = mix(0.03, 0.07, wet);
    float fresnel = f0 + (1.0 - f0) * pow(1.0 - vdh, 5.0);
    float spec = ndl > 0.0 ? pow(max(dot(n, h), 0.0), mix(36.0, 280.0, wet)) * fresnel *
                                 mix(0.42, 3.2, wet) * specScale
                           : 0.0;
    return albedo * ndl + vec3(spec);
}

// Headlight.h's GLSL, as it is (SunParityCheck checks it is):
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

// Step 10c: MaterialOptics.h's GLSL as it is (SunParityCheck checks it is):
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

// ... and MaterialLighting.h's, its p3 precise:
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

// The cloud shadows from their map where it reaches (AdvancedLighting's
// cloudShadowAt(), ADR 0030; Vulkan step 10n), else worked out here.
float cloudShadowAt(vec3 p, float seconds, float overcast)
{
    if (sun.cloudArea.w < 0.0) // (Clouds Off)
        return 1.0;
    vec2 at = (p.xz - sun.cloudArea.xy) * sun.cloudArea.z;
    if (sun.cloudArea.w > 0.0 && all(greaterThan(at, vec2(0.001))) && all(lessThan(at, vec2(0.999))))
        return texture(cloudMap, at).r;
    return skyCloudShadow(p, sun.sunDirection.xyz, seconds, overcast);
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
const int kSunRays = 16;
const int kSunFirstRays = 4;
const int kSunMoreRays = 8;
const float kSunFewFrom = 60.0;
// 1 if ray i of them, from here to a point of the sun's disc, gets there.
// under: how far below the water it is; from the surface up the light goes
// straight on (`above`), however it was bent on its way down, but to the same
// point of the disc (as large as in air there: the soft edge of a pier's
// shadow runs on across the water's edge).
int sunSeen(vec3 from, vec3 l, vec3 a, vec3 b, int i, float noise, float blur, uint mask,
            float under, vec3 above)
{
    float angle = float(i) * 2.39996 + noise * 6.2831853;
    float r = sqrt((float(kSunRays - i) - 0.5) / float(kSunRays)) * kSunSpread * blur;
    vec3 aside = (a * cos(angle) + b * sin(angle)) * r;
    vec3 dir = normalize(l + aside);
    if (under <= 0.0)
        return rayBlocked(from, dir, mask) ? 0 : 1;
    float reach = under / max(dir.y, 0.05);
    return rayBlocked(from, dir, mask, reach) ||
                   rayBlocked(from + dir * reach, normalize(above + aside / blur), mask)
               ? 0
               : 1;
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
    // Started a little off the surface, or it would meet the surface itself;
    // further off, where numbers this large are coarser, a little more.
    float far = length(p - sun.camera.xyz);
    // (A leaf the sun shines on from behind: off its other side. A plant's
    // normal points up, along its upright face: there, off the face itself.)
    vec3 face = cross(dFdx(p), dFdy(p));
    float area = dot(face, face); // (about 1e-12 close by; 0 seen edge on: n then)
    face = area > 1e-30 ? face * inversesqrt(area) : n;
    vec3 off = abs(dot(face, n)) < 0.7 ? face : n;
    vec3 from = p + (dot(off, l) < 0.0 ? -off : off) * (0.01 + far * 0.0002);
    // (turned by a noise from pixel to pixel, as shadowIn() turns its taps)
    float rows = sun.blockLight.w;
    vec2 pixel = vec2(gl_FragCoord.x, rows > 0.0 ? rows - gl_FragCoord.y : gl_FragCoord.y);
    float noise = skyIgn(pixel);
    // Flowers and grass are not drawn far away (their holes fill the picture's
    // small levels), so there they cast no shadow either, or it would be
    // black dots from nowhere. (All four pixels of a block alike, or they
    // would seem to disagree below.)
    float fades = skyIgn(floor(gl_FragCoord.xy * 0.5));
    uint mask = kRaySolid | kRayMovers | kRaySeaLife;
    if (!sways && fades >= smoothstep(90.0, 160.0, far))
        mask |= kRayPlants;
    vec3 a, b;
    rayAcross(l, a, b);
    int lit = 0;
    // From the disc's edge inwards: first a few rays, all round the edge.
    if (asks)
        for (int i = 0; i < kSunFirstRays; ++i)
            lit += sunSeen(from, l, a, b, i, noise, blur, mask, under, above);
    // When they agree the rest would too, most of the time (and it is most of
    // the picture); but all of them can pass a thin post by. The pixels beside
    // this one asked in other directions: they must agree as well. (The half
    // tells one that did not ask.)
    float found = asks ? float(lit) : float(kSunFirstRays) * 0.5 + 0.5;
    vec2 beside = vec2(dFdxFine(found), dFdyFine(found));
    bool torn = (beside.x != 0.0 && fract(beside.x) == 0.0) ||
                (beside.y != 0.0 && fract(beside.y) == 0.0);
    if (!asks)
        return away ? 0.0 : 1.0;
    if (!torn && lit == kSunFirstRays)
        return 1.0;
    // (Under water the disc is large, and four rays may well meet four leaves
    // with light between them, which left black dots: a few more to be sure.)
    int asked = kSunFirstRays;
    if (!torn && lit == 0)
    {
        for (; under > 0.0 && asked < kSunMoreRays; ++asked)
            lit += sunSeen(from, l, a, b, asked, noise, blur, mask, under, above);
        if (lit == 0)
            return 0.0;
    }
    // (Far off under water, much of it seen through the waves from above,
    // that few will do: the wide soft edges are half of the sea bed there.)
    int all = under > 0.0 && far > kSunFewFrom ? kSunMoreRays : kSunRays;
    for (; asked < all; ++asked)
        lit += sunSeen(from, l, a, b, asked, noise, blur, mask, under, above);
    return float(lit) / float(all);
}
#endif

void main()
{
#ifndef SUN_OPAQUE
    bool cut = worldPosition.y < sun.scene.x; // the mirrored picture: nothing below the water
#ifndef SUN_RAYS
    if (cut)
        discard;
#endif
#endif
    vec3 n = normalize(worldNormal);
    if (extra.x < -0.25 && n.y > 0.5)
    {
        // the island's water: small ripples running over it catch the sun
        // (step 9c: drawn here in the sea's mirrored picture)
        vec2 p = worldPosition.xz;
        float t = sun.camera.w;
        float a = cos((p.x + p.y) * 0.6 - t * 1.2) * 0.35;
        vec2 slope = vec2(cos(p.x * 0.9 + t * 1.6) * 0.5 + a, cos(p.y * 0.8 - t * 1.4) * 0.5 + a);
        n = normalize(vec3(-slope.x * 0.12, 1.0, -slope.y * 0.12));
    }
    vec4 texel = texture(picture, uv);
#ifndef SUN_OPAQUE
    cut = cut || texel.a < 0.5; // cut-out plants, the skins' see-through layer
#ifndef SUN_RAYS
    if (cut)
        discard;
#endif
#endif
    // leaves and plants: their colour's alpha is one step under full
    bool foliage = colour.a > 0.99 && colour.a < 0.999;
    vec4 base = vec4(colour.rgb, foliage ? 1.0 : colour.a) * texel;
    vec3 albedo = pow(base.rgb, vec3(2.2)); // the picture's colours are gamma, light is linear

    // What it is made of (Materials.h), and how much of this texel is: an
    // ore's flecks, not the stone round them.
    float matTag = sun.zenith.w > 0.5 ? material : 0.0;
    int mat = int(floor(matTag + 0.05));
    float matMask = 0.0;
    vec4 mA = vec4(0.5, 0.0, 0.04, 0.0); // roughness, metallic, F0, clear coat
    vec4 mB = vec4(0.0, 0.0, 1.0, 0.0);  // sparkle, iridescence, emissive
    if (mat > 0 && mat < 10)
    {
        mA = sun.materialA[mat];
        mB = sun.materialB[mat];
        matMask = materialMask(int(floor((matTag - float(mat)) * 4.0 + 0.5)), base.rgb);
        // Materials::Steel: worn rails show their painted grey through a soft reflection.
        if (mat == 1)
            matMask *= 0.18;
    }

    float seconds = sun.camera.w;
    float overcast = sun.lightColour.w;
    float waterLevel = sun.lightDirection.w;
    float daylight = sun.sunColour.w;
    float night = sun.scene.z;

    // Wet surfaces are darker and glossy: whatever the rain reaches, and
    // always the band just above the water line. How open a surface is to
    // the sky (its sky light, 1 out in the open) says how much rain reaches
    // it. Walls are wet in streaks where the water runs down them.
    float exposure = smoothstep(0.5, 0.95, extra.w);
    float wet = 0.0;
    if (worldPosition.y > waterLevel)
    {
        float shore = 1.0 - smoothstep(0.2, 1.8, worldPosition.y - waterLevel);
        float rain = sun.scene.w * exposure * (0.6 + 0.4 * max(n.y, 0.0));
        if (abs(n.y) < 0.5)
        {
            float along = dot(worldPosition.xz, vec2(-n.z, n.x));
            float run = valueNoise(vec2(along * 1.3, worldPosition.y * 0.12 + seconds * 0.5));
            rain *= mix(0.7, 1.15, smoothstep(0.3, 0.75, run));
        }
        wet = max(rain, shore * 0.8);
        albedo *= mix(1.0, 0.6, wet);
    }

    vec3 l = normalize(sun.lightDirection.xyz);
    float submerge = 0.0;
    if (worldPosition.y < waterLevel)
        submerge = smoothstep(0.0, 0.9, waterLevel - worldPosition.y);
    float shadow = 1.0;
    // (under water the edge a little softer, for the light the water
    // scatters round it; the shadow still cuts a gap in the caustics)
    if (sun.fine.w > 0.5)
#ifdef SUN_RAYS
#ifdef SUN_OPAQUE
        shadow = shadowTraced(worldPosition, normalize(worldNormal), l, submerge,
                              waterLevel - worldPosition.y, foliage, swaying > 0.0, false);
#else
        shadow = shadowTraced(worldPosition, normalize(worldNormal), l, submerge,
                              waterLevel - worldPosition.y, foliage, swaying > 0.0, cut);
#endif
#else
        shadow = shadowAt(worldPosition, n, l, 1.0 + 0.3 * submerge);
#endif
#if defined(SUN_RAYS) && !defined(SUN_OPAQUE)
    // (only here: shadowTraced() compares the pixels of a 2 x 2 block, and one
    // discarded before it would leave the others nothing to compare with)
    if (cut)
        discard;
#endif
    // Clouds drifting over the sun (not worked out where the sun does not
    // reach anyway: it costs five noise lookups a pixel)
    float cloudShadow = shadow > 0.001 ? cloudShadowAt(worldPosition, seconds, overcast) : 1.0;

    vec3 lightVec = l;
    shadow *= mix(cloudShadow, 1.0, submerge * 0.5);

    vec3 light = sun.lightColour.rgb * shadow;
    // lava (and a crystal) is lit from within: the sun adds little to it,
    // so its sides are as bright as its surface whichever way they face
    float selfLit = smoothstep(0.9, 1.0, extra.x);
    light *= 1.0 - 0.75 * selfLit;
    // how open to the sky the surface is (its sky light) dims both
    vec3 skyAmbient = sun.skyAmbient.rgb * extra.w;
    vec3 groundAmbient = sun.groundAmbient.rgb * extra.w;
    vec3 waterFill = vec3(0.0);
    if (worldPosition.y < waterLevel)
    {
        // Under water sunlight bends steeper (Snell), loses red first and
        // focuses into moving coloured caustics; softly near the surface,
        // less on walls, and only where the sky reaches.
        float depth = waterLevel - worldPosition.y;
        lightVec = normalize(mix(l, refractedLightDir(l), submerge));
        float skyOpen = smoothstep(0.05, 0.35, extra.w);
        float upWeight = mix(0.32, 1.0, smoothstep(0.0, 0.7, n.y));
        // (by day only: the moon is too faint to draw bright caustics)
        // Far off a pixel covers several of the thin lines: blur them (and
        // at last let them go) instead of letting them flicker (from the
        // distance, which runs on smoothly from face to face).
        float footprint = length(sun.camera.xyz - worldPosition) * 0.0018 / (1.0 + depth * 0.035);
        float soften = max(footprint - 0.04, 0.0) * 2.2;
        // (worked out only where it shows: it sums many waves several times;
        // not in full shadow, which blocks the light the waves would focus)
        float causticWeight = upWeight * skyOpen * submerge * daylight;
        vec3 caustic = vec3(1.0);
        if (causticWeight > 0.001 && soften < 1.4 && shadow > 0.001 && dot(n, lightVec) > 0.0)
        {
            caustic = mix(caustic, causticsRgb(worldPosition, l, waterLevel, seconds, soften),
                          causticWeight);
        }
        // by day more of the sea bed's light comes straight from the sun and
        // less from the sky's scattered blue, and the caustics' cells are
        // darker and their bands brighter
        float sunShare = submerge * daylight;
        light *= mix(vec3(1.0), sunThroughWater(depth, l), submerge) *
                 pow(caustic, vec3(mix(1.0, 1.3, sunShare))) * mix(1.0, 1.35, sunShare);
        // the moon's light hardly reaches the sea bed: dark at night
        light *= mix(1.0, mix(0.22, 1.0, daylight), submerge);
        vec3 tint = exp(-kWaterAbsorb * depth * 0.75) * vec3(0.80, 1.12, 1.18);
        // (at night the sky's faint light fades fast with depth)
        tint *= mix(1.0, exp(-depth * 0.12) * 0.45, night);
        // with the sun low the light under water is warmer and fuller (the
        // long way down scatters more of it round), and by day a little
        // more of the sun's own light reaches the bed
        float lowSun = (1.0 - smoothstep(0.45, 0.85, sun.sunDirection.y)) * daylight;
        tint *= mix(vec3(1.0), vec3(1.45, 1.3, 1.2), lowSun);
        light *= mix(vec3(1.0), mix(mix(vec3(1.0), vec3(1.08), daylight), vec3(1.32, 1.18, 1.12), lowSun),
                     submerge);
        skyAmbient *= mix(vec3(1.0), tint, submerge) * mix(1.0, 0.6, sunShare);
        // the water scatters some sunlight: soft and blue, no caustics in it,
        // on the faces turned to the sun, as much as the sky above reaches.
        // It is there between the caustics' bands as well: those were darker
        // than the shadows beside them, which shone out as pale shapes
        // whenever a dark patch drifted by. What casts a shadow keeps some of
        // it off too, or the shadow would be lost in that patch
        vec3 scattered = sun.lightColour.rgb * sunThroughWater(depth, l) *
                         vec3(0.66, 0.96, 1.08) * submerge * daylight * extra.w * 0.45;
        light = max(light, scattered * shadow);
        waterFill = scattered * 0.7 * (1.0 - shadow);
        // and a faint blue glow reaches into the tunnels under the sea bed
        skyAmbient += vec3(0.33, 0.57, 0.69) * submerge * (1.0 - skyOpen) * mix(0.35, 1.0, daylight);
        // (all of the light under water comes from above)
        groundAmbient = mix(groundAmbient, skyAmbient * vec3(0.2, 0.3, 0.38), submerge);
    }

    vec3 v = normalize(sun.camera.xyz - worldPosition);
    vec3 ambient = mix(groundAmbient, skyAmbient, n.y * 0.5 + 0.5);
    // Warm sunlight vs cool luminous sky-blue shadows, plus a gentle warm
    // bounce from sunlit ground onto surrounding vertical surfaces.
    float shadeCool = (1.0 - shadow) * daylight * (1.0 - submerge) * (1.0 - 0.65 * overcast);
    ambient *= mix(vec3(1.0), vec3(0.88, 0.98, 1.20), shadeCool * 0.72);
    float bounce = (0.35 + 0.65 * (1.0 - abs(n.y))) * smoothstep(0.25, 0.95, extra.w) * daylight *
                   (1.0 - submerge) * (1.0 - 0.7 * overcast);
    float oppSun = 0.5 + 0.5 * dot(n, -lightVec);
    ambient += sun.lightColour.rgb * vec3(0.042, 0.038, 0.026) * bounce * (0.4 + 0.6 * oppSun);

    vec3 color = albedo * (ambient + waterFill * max(dot(n, lightVec), 0.0));
    float specScale = mix(foliage ? 0.15 : 1.0, 0.25, submerge);
    color += blinnPhong(albedo, n, lightVec, v, wet, specScale) * light;
    if (foliage)
    {
        // Leaves and blades let the light through, mostly on the side away
        // from the sun and only where the sun itself reaches the leaf.
        float wrap = clamp((dot(n, lightVec) + 0.5) / 1.5, 0.0, 1.0) - max(dot(n, lightVec), 0.0);
        float away = n.y > 0.99 ? 0.5 : smoothstep(-0.2, 0.6, -dot(n, lightVec));
        float through = pow(max(dot(-v, lightVec), 0.0), 3.0) * smoothstep(0.3, 0.9, extra.w) *
                        mix(0.25, 1.0, away);
        vec3 sunThrough = sun.lightColour.rgb * mix(shadow, 1.0, 0.08) * (1.0 - submerge);
        color += albedo * sunThrough * (wrap * 0.28 + through * 0.95) * vec3(0.98, 1.08, 0.60);
    }
    float ndv = clamp(dot(n, v), 0.0, 1.0);
    float glance = pow(1.0 - ndv, 3.0);
    // At night the edges of what faces away catch a little of the sky's
    // light, so the hills and the woods stand out from the night sky as dim
    // outlines (not leaves and plants that sway).
    if (!foliage && extra.y <= 0.0)
        color += albedo * sun.skyAmbient.rgb * extra.w * night * (1.0 - submerge) *
                 pow(1.0 - ndv, 4.0) * 2.0;
    // A wet surface mirrors a little of the sky, most seen at a glance; dry
    // solid surfaces catch a whisper of grazing sky light, as real rough
    // dielectrics do (not plants that sway: no film of water on them).
    float film = extra.y > 0.0 ? 0.0 : 1.0;
    color += skyAmbient * wet * film * (0.06 + 0.5 * glance);
    if (!foliage && film > 0.5)
        color += skyAmbient * (1.0 - wet) * (1.0 - submerge) * pow(1.0 - ndv, 4.0) * 0.055;

    // Step 10c, special materials: a microfacet highlight as sharp as the
    // surface is smooth, metals without diffuse colour mirroring in their
    // own colour, a clear coat over it, glints, a thin film's colours, and
    // the sky mirrored with Fresnel.
    float rough = mix(mA.x, mA.x * 0.35, wet); // water on it makes it smoother
    float metal = mA.y;
    float mdv = max(ndv, 0.001); // (never 0: Fresnel and GGX divide by it)
    // A metal mirrors in its own colour: the linear albedo's hue at the
    // painted colour's brightness.
    vec3 metalF0 = albedo * (max(base.r, max(base.g, base.b)) /
                             max(max(albedo.r, max(albedo.g, albedo.b)), 0.0001));
    vec3 F0 = mix(vec3(mA.z), metalF0, metal);
    vec3 filmTint = mix(vec3(1.0), thinFilm(mdv) * 1.8, mB.y);
    vec3 matTint = vec3(0.0);
    float matRough = 0.0;
    float matColoured = 0.0;
    float skyOcc = smoothstep(0.05, 0.6, extra.w);
    if (matMask > 0.0)
    {
        float ndl = max(dot(n, lightVec), 0.0);
        // (a metal keeps a fifth of its painted colour as diffuse light)
        vec3 diffuse = albedo * (1.0 - 0.8 * metal) * (ambient + ndl * light);
        vec3 spec = ggxSpecular(n, lightVec, v, rough, F0) * filmTint * light;
        float coat = mA.w;
        spec += coat * ggxSpecular(n, lightVec, v, 0.05, vec3(0.04)) * light;
        if (mB.x > 0.0 && ndl > 0.0)
        {
            vec3 hue;
            float g = glint(worldPosition, n, lightVec, v, mB.x, hue);
            spec += g * mB.x * 30.0 * mix(vec3(1.0), hue * 1.6, mB.y) * light;
        }

        vec3 R = reflect(-v, n);
        vec3 Fenv = (F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - mdv, 5.0)) * filmTint;
        float Fcoat = coat * (0.04 + 0.96 * pow(1.0 - mdv, 5.0));
        vec3 env = vec3(0.0);
        if (sun.horizon.w > 0.5)
        {
            vec3 allRound = mix(sun.groundAmbient.rgb, sun.skyAmbient.rgb, R.y * 0.5 + 0.5);
            vec3 ground = materialGround(sun.horizon.rgb, sun.groundAmbient.rgb, sun.sunColour.rgb);
            // (under a partial roof the low sky is the first hidden)
            float skySeen = skyOcc * mix(skyOcc, 1.0, max(R.y, 0.0));
            vec3 skyBase = materialSky(R, rough, sun.zenith.rgb, sun.horizon.rgb,
                                       sun.sunDirection.xyz, sun.sunColour.rgb,
                                       sun.sunDirection.w, allRound, ground) *
                           skySeen;
            vec3 skyCoat = materialSky(R, 0.05, sun.zenith.rgb, sun.horizon.rgb,
                                       sun.sunDirection.xyz, sun.sunColour.rgb,
                                       sun.sunDirection.w, allRound, ground) *
                           skySeen;
            // under water it mirrors the water round it, not the sky
            skyBase = mix(skyBase, skyAmbient * 0.8, submerge);
            skyCoat = mix(skyCoat, skyAmbient * 0.8, submerge);
            // the share the post pass traces: the sharpest lobe, above water
            // (step 10d: in the sea's scene picture, Reflections Screen)
            float traced = (sun.horizon.w > 1.5 && sun.scene.y > 0.5 && !kSeeThrough)
                               ? 1.0 - submerge
                               : 0.0;
            // The base and the coat over it, both traced in one ray: as rough
            // as the two are, weighted by how much each mirrors.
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
    // in tunnels at any hour): what they cast shows by how dark it is where
    // it falls; their own glow stays stronger.
    float dark = 1.0 - daylight * extra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(mix(0.45, 1.0, dark), mix(0.75, 1.0, dark), selfLit);
    float warm = max(-extra.y, 0.0);
    float flicker = 0.96 + 0.04 * sin(seconds * 4.7 + worldPosition.x * 0.7) *
                               cos(seconds * 3.1 + worldPosition.z * 0.9);
    vec3 warmTint = mix(vec3(1.0, 0.46, 0.16), vec3(1.0, 0.76, 0.42), clamp(warm, 0.0, 1.0));
    // (lava, lanterns, the faint light on the train; under the sea the
    // water takes the warm part: the sea's blue-green, a little stronger)
    color += albedo * mix(warmTint, vec3(0.35, 0.75, 0.8), submerge * 0.8) * warm *
             mix(1.75, 3.2, submerge) * spill * flicker;
    // The train under the sea at night takes the sea's colour, as
    // everything lit there does: its paint a little greyer and bluer.
    float trainUnder = submerge * smoothstep(0.02, 0.08, warm) * night;
    color = mix(color, vec3(dot(color, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.7, 0.98, 1.12),
                0.4 * trainUnder);
    color += albedo * sun.blockLight.rgb * max(extra.z, 0.0) * spill; // crystals, sea lanterns
    // Step 8c: a sea pickle's light (the sea floor bakes it as minus
    // extra.z), as AdvancedLighting lights it: bright at its foot, gone a
    // few blocks away, a cool white turning to the sea's blue-green, only
    // once it is dark in the open, in caves at any hour.
    float pickle = max(-extra.z, 0.0);
    if (pickle > 0.0)
    {
        float pickleLight = pickle * sqrt(pickle) * 2.4;
        pickleLight /= 1.0 + 0.35 * pickleLight;
        color += albedo * mix(vec3(0.3, 0.72, 0.68), vec3(0.85, 0.95, 0.82), pickle * pickle) *
                 pickleLight * spill * smoothstep(0.65, 0.95, 1.0 - (1.0 - night) * extra.w);
    }
    // what glows by itself; a material's own glow stronger or weaker (only
    // its own: the light a lantern beside it casts on it is not its glow)
    float emissive = mix(1.0, mB.z, matMask);
    color += albedo * max(extra.x, 0.0) * 3.2 * own * emissive;

    // Step 10a: the train's headlight, as AdvancedLighting lights it (the
    // special materials' part since step 10c)
    if (sun.headPosition.w > 0.5)
    {
        vec3 hl;
        float reach = headlightReach(worldPosition, sun.headPosition.xyz, sun.headDirection.xyz, hl);
        vec3 lamp = blinnPhong(albedo, n, hl, v, wet, mix(1.0, 0.35, submerge));
        if (matMask > 0.0)
            lamp = mix(lamp, albedo * (1.0 - 0.8 * metal) * max(dot(n, hl), 0.0) +
                                 ggxSpecular(n, hl, v, rough, F0) * filmTint, matMask);
        color += lamp * sun.headColour.rgb * headlightTint(submerge) * reach;
    }

    if (sun.scene.y > 0.5)
    {
        // HDR: the sea's last pass tone maps it. The alpha carries how
        // open the surface is to the rain (for the wet ground pass); plants
        // that sway get no film. (aerialFog mixes towards the fog's colour:
        // where a reflection is traced, what it leaves of it is needed too,
        // from what it makes of black and of white; elsewhere one call)
        float clear = 1.0;
        bool inPost = dot(matTint, vec3(1.0)) > 0.001;
        if (inPost)
        {
            vec3 fogOnly = aerialFog(vec3(0.0), sun.camera.xyz, worldPosition, waterLevel,
                                     sun.fogColour.w, sun.fogColour.rgb, sun.sunDirection.xyz,
                                     sun.sunColour.rgb, sun.sunDirection.w, overcast);
            clear = aerialFog(vec3(1.0), sun.camera.xyz, worldPosition, waterLevel,
                              sun.fogColour.w, sun.fogColour.rgb, sun.sunDirection.xyz,
                              sun.sunColour.rgb, sun.sunDirection.w, overcast)
                        .g -
                    fogOnly.g;
            color = color * clear + fogOnly;
        }
        else
        {
            color = aerialFog(color, sun.camera.xyz, worldPosition, waterLevel, sun.fogColour.w,
                              sun.fogColour.rgb, sun.sunDirection.xyz, sun.sunColour.rgb,
                              sun.sunDirection.w, overcast);
        }
        float rainMask = extra.y > 0.0 ? 0.002 : max(exposure, 0.002);
        // a material traced in the post pass mirrors what is round it once,
        // there: the wet ground pass leaves it alone
        if (inPost)
            rainMask = mix(rainMask, 0.002, matMask);
        outColor = vec4(color, kSeeThrough ? base.a : rainMask);
        // The second picture: see MaterialOptics.h. Glass, blended, leaves
        // it as it was but for the colour, so nothing is traced behind it.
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
    // Aerial fog: into the sky at the horizon behind it, golden towards the
    // setting sun, plus low mist and the sun's glow through the haze.
    color = aerialFog(color, sun.camera.xyz, worldPosition, waterLevel, sun.fogColour.w,
                      sun.fogColour.rgb, sun.sunDirection.xyz, sun.sunColour.rgb,
                      sun.sunDirection.w, overcast);
    outColor = vec4(pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2)), base.a);
    outMaterial = vec4(0.0);
}
