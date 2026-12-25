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
    mat4 uProj;
    mat4 uInvProj;
    int uCloudQuality;
    mat4 uInvView;
    vec2 uTexel;
    float uWetness;
    float uRain;
    int uSsrOn;
    float uTime;
    float uWaterLevel;
    vec3 uZenith;
    vec3 uHorizon;
    vec3 uSunDir;
    vec3 uMoonDir;
    vec3 uSunColor;
    float uDay;
    float uDusk;
    float uOvercast;
    vec3 uLightDir;
    vec3 uLightColor;
};
layout(set = 0, binding = 1) uniform sampler2D uRefraction;
layout(set = 0, binding = 2) uniform sampler2D uDepth;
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
        prev = t;
        t = t * 1.19 + 0.52;
    }
    return vec4(0.0);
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
#define RAY_CONE 1.0
mat4 rayViewToWorld()
{
    return uInvView;
}
#endif

#ifdef REFLECT_RAYS
#define RAYS_SET 1
#define RAY_PICTURES_SET 2
#include "rayTracing.glsl"
#include "rayReflection.glsl"
#define traceReflection traceReflectionRays
#endif


float hash12(vec2 p)
{
    // no sin(): see SkyHorizon.h's skyHash2 (NVIDIA works sin of a large
    // x out differently); folded, as the others (a cell's 0.999 and 0.001
    // give the same, so a rounding apart cannot flip it)
    precise vec3 p3 = fract(vec3(p.xyx) * 0.1031);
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
    float d = texture(uDepth, vUv).r;
    if (d >= 1.0)
        discard;
    float exposure = texture(uRefraction, vUv).a;
    if (exposure < 0.05)
        discard; // sheltered: dry
    vec3 P = viewPos(vUv, d);
    // Normal from the depth buffer, using the nearer neighbour on each axis.
    vec3 px = viewPos(vUv + vec2(uTexel.x, 0.0), texture(uDepth, vUv + vec2(uTexel.x, 0.0)).r) - P;
    vec3 nx = P - viewPos(vUv - vec2(uTexel.x, 0.0), texture(uDepth, vUv - vec2(uTexel.x, 0.0)).r);
    vec3 py = viewPos(vUv + vec2(0.0, uTexel.y), texture(uDepth, vUv + vec2(0.0, uTexel.y)).r) - P;
    vec3 ny = P - viewPos(vUv - vec2(0.0, uTexel.y), texture(uDepth, vUv - vec2(0.0, uTexel.y)).r);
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
    glFragColor = vec4(reflCol, clamp(fresnel * strength * 1.4, 0.0, 1.0));
}
