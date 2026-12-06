// The sun's light for Vulkan, worked out at each pixel: the fragment shader of
// the blocks (blocksSun.vert) and of the track and the train (modelsSun.vert)
// when Lighting is Sun (VulkanSun.cpp). AdvancedLighting.cpp has OpenGL's, in
// GLSL 1.20, to compare; this is that shader without what later steps bring:
// rain, the headlight, the sea pickles' light. Step 8a adds what the sea
// needs (VulkanSea): HDR out for its last pass, nothing below the water in
// the mirrored picture, the wet band along the shore, and the light under
// the water (the caustics, the sea's colour, the night there).
#version 450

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
} sun;
// The two shadow maps, read with a comparison (VulkanSun's sampler):
// texture(map, vec3(uv, depth)) is 1 where depth <= the map's, else 0,
// blended between the four texels round uv.
layout(set = 2, binding = 1) uniform sampler2DShadow fineMap;
layout(set = 2, binding = 2) uniform sampler2DShadow farMap;

layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 colour;
// glow; sway, or warm light as minus that; crystal light; sky light
layout(location = 4) in vec4 extra;

layout(location = 0) out vec4 outColor;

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
// without sine, as SeaGlsl's hash2).
float skyHash2(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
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
    // (away from the sun a soft dusty rose, the Belt of Venus, not magenta)
    return mix(vec3(0.30, 0.16, 0.24), vec3(1.25, 0.42, 0.09), toward * toward);
}

// The sky between the horizon and the zenith, t from 0 at the horizon to 1
// overhead. At dusk the horizon is orange and the zenith a deep blue, and
// mixed straight across they made the whole middle of the sky magenta; the
// evening sky passes instead through a pale gold to a soft blue-grey, so the
// middle loses most of its colour as dusk deepens.
vec3 skyGradient(vec3 horizon, vec3 zenith, float t, float dusk)
{
    vec3 col = mix(horizon, zenith, t);
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float mid = 4.0 * t * (1.0 - t) * dusk;
    return mix(col, lum * mix(vec3(1.25, 1.0, 0.72), vec3(0.85, 0.92, 1.2), t), 0.75 * mid);
}

// The wide glow round the sun, stronger and warmer at dusk (sunColor is
// zero while the sun is down).
vec3 sunGlow(vec3 dir, vec3 sunDir, vec3 sunColor, float dusk)
{
    float cs = max(dot(dir, sunDir), 0.0);
    float core = pow(cs, 24.0) * (0.28 + 0.52 * dusk);
    float aureole = pow(cs, 4.5) * (0.06 + 0.28 * dusk);
    return sunColor * (core + aureole);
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

// Multi-layer clouds: 2.5D lit cumulus (multi-step optical depth toward the
// sun + Henyey-Greenstein silver lining) and high wispy cirrus streaks.
vec3 skyClouds(vec3 dir, vec3 baseCol, vec3 sunDir, vec3 moonDir, vec3 sunColor, vec3 zenith,
               vec3 horizon, float day, float dusk, float time, float overcast, int quality)
{
    float y = dir.y;
    if (y <= 0.01)
        return baseCol;

    vec2 dirXZ = dir.xz / max(length(dir.xz), 1e-4);
    vec2 sunFlat = sunDir.xz / max(length(sunDir.xz), 1e-4);
    float toward = dot(dirXZ, sunFlat) * 0.5 + 0.5;
    float night = 1.0 - day;

    // Slight spherical-dome perspective near the horizon so clouds curve gently
    // into the distance instead of stretching infinitely flat.
    float projY = y + 0.055 * (1.0 - y) * (1.0 - y);
    vec2 wind = vec2(time * 0.012, time * 0.004);
    vec2 p = dir.xz / projY * 0.9 + wind;

    // High-altitude wispy cirrus streaks (clear skies and sunset glow).
    vec3 col = baseCol;
    if (overcast < 0.85) {
        vec2 pc = dir.xz / (y + 0.08) * 1.45 + vec2(time * 0.018, time * 0.007);
        vec2 stretched = vec2(pc.x * 1.7 + pc.y * 0.6, pc.y * 0.45 - pc.x * 0.25);
        float cWarp = skyNoise(stretched * 0.8 + vec2(4.2, -2.9));
        float cirrus = skyFbm3(stretched + vec2(cWarp * 0.9, -cWarp * 0.5));
        float wisp = smoothstep(0.56, 0.84, cirrus) * (1.0 - overcast * 0.95);
        vec3 cirrusDay = sunColor * 0.85 + zenith * 0.95 + horizon * 0.35;
        vec3 cirrusDusk = mix(vec3(0.42, 0.44, 0.62), vec3(1.55, 0.68, 0.36), toward * toward);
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

    // Sunlit cloud colour and cool shaded underside (keeping upper dusk sky
    // blue-grey away from the sun, warm amber-gold toward it).
    vec3 lit = sunColor * 0.80 + zenith * 0.72 + horizon * 0.30;
    vec3 shade = zenith * 0.76 + horizon * 0.34 + sunColor * 0.11;
    vec3 away = vec3(0.36, 0.41, 0.58);
    vec3 rose = vec3(0.95, 0.54, 0.48);
    vec3 amber = vec3(1.85, 0.80, 0.30);
    vec3 duskLit = mix(mix(away, rose, smoothstep(0.35, 0.72, toward)), amber,
                       smoothstep(0.66, 0.95, toward));
    vec3 duskShade = mix(vec3(0.12, 0.18, 0.36), vec3(0.46, 0.24, 0.24), toward * toward);
    lit = mix(lit, duskLit, dusk * 0.78);
    shade = mix(shade, duskShade, dusk * 0.75);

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
// and glow come in as the sun's square sinks (when its light takes over);
// the stars and the aurora only once the twilight has faded, about 18:30 to
// 19:20 (they showed in the pink sky round the setting sun).
float skyMoonUp(vec3 sunDir)
{
    return 1.0 - smoothstep(-0.16, -0.035, sunDir.y);
}
float skyStarsOut(vec3 sunDir)
{
    return 1.0 - smoothstep(-0.30, -0.10, sunDir.y);
}

// Aurora curtains in clear night skies: one or two folded sheets of light
// hanging over the far side of the sky from the moon (+z), emerald at their
// sharp lower edge, fading through teal into violet tips. Each view ray
// meets a sheet once: its rays depend only on where along the sheet that
// is, so they hang straight down the sky, and it brightens where the sheet
// is seen edge on, at its folds. A high moon washes it out. Drawn behind the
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
    // (only once the sky is really dark)
    clearNight = smoothstep(0.55, 0.92, clearNight);
    if (y <= 0.02 || clearNight <= 0.005)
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
    return accum * (0.16 * clearNight * mix(1.0, 0.55, moonUp));
}

// Complete sky colour along reflection ray dir (gradient, golden-hour band,
// sun/moon glow, night aurora and drifting clouds), used by pond/sea/puddle reflections.
vec3 skyDomeColor(vec3 dir, vec3 horizon, vec3 zenith, vec3 sunDir, vec3 moonDir, vec3 sunColor,
                  float day, float dusk, float time, float overcast, int cloudQuality)
{
    float y = dir.y;
    vec3 col = skyGradient(horizon, zenith, pow(clamp(y, 0.0, 1.0), 0.5), dusk);
    if (y < 0.0)
        col = horizon * mix(1.0, 0.5, clamp(-y * 3.0, 0.0, 1.0));

    float band = exp(-max(y, 0.0) * 3.0) *
                 (y < 0.0 ? mix(1.0, 0.4, clamp(-y * 3.0, 0.0, 1.0)) : 1.0);
    col = mix(col, horizonWarm(dir, sunDir), band * dusk * dusk * 0.9);
    col = mix(col, vec3(0.05, 0.09, 0.24), (1.0 - band) * dusk * dusk * 0.45);
    col += sunGlow(dir, sunDir, sunColor, dusk);

    float cm = max(dot(dir, moonDir), 0.0);
    col += vec3(0.28, 0.38, 0.62) * (pow(cm, 90.0) * 0.45 + pow(cm, 12.0) * 0.12) * skyMoonUp(sunDir);
    float stars = skyStarsOut(sunDir);
    col += skyAurora(dir, moonDir, time, stars * stars * (1.0 - overcast * 0.95) * (1.0 - dusk));

    col = skyClouds(dir, col, sunDir, moonDir, sunColor, zenith, horizon, day, dusk, time,
                    overcast, cloudQuality);
    return col;
}

// Aerial perspective: distance fog matched to horizonSky() plus gentle
// low-altitude shore/valley mist and warm forward sun in-scattering.
vec3 aerialFog(vec3 color, vec3 camPos, vec3 worldPos, float waterLevel, float density,
               vec3 horizon, vec3 sunDir, vec3 sunColor, float dusk, float rain)
{
    if (density <= 0.0)
        return color;
    vec3 toFrag = worldPos - camPos;
    float d = length(toFrag);
    vec3 viewDir = toFrag / max(d, 1e-4);

    // Base horizon fog (matches horizonSky seamlessly at the horizon).
    float f = d * density;
    float farVis = exp(-f * f);

    // Gentle low-altitude atmospheric mist (stronger near sea level / valleys
    // and at golden hour or rain; subtle at noon so ridges separate cleanly).
    float alt = max(0.5 * (camPos.y + worldPos.y) - waterLevel, 0.0);
    float heightWeight = exp(-alt * 0.032);
    float mistStrength = (0.00050 + 0.00105 * dusk + 0.0014 * rain) * heightWeight;
    float mist = 1.0 - exp(-d * mistStrength);
    mist *= 1.0 - smoothstep(0.0, 0.35, viewDir.y) * 0.45;

    float fogAmount = clamp(1.0 - farVis * (1.0 - mist * 0.42), 0.0, 1.0);
    vec3 fogCol = horizonSky(toFrag, horizon, sunDir, sunColor, dusk);

    // Forward Mie sun in-scattering through atmospheric haze (golden backlit
    // silhouettes when looking towards a low sun).
    float cs = max(dot(viewDir, sunDir), 0.0);
    vec3 mie = sunColor * (pow(cs, 6.0) * (0.05 + 0.20 * dusk) + pow(cs, 20.0) * 0.12 * dusk) *
               (1.0 - 0.65 * rain);
    fogCol += mie;

    return mix(color, fogCol, fogAmount);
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
// Sunlight lost per world unit of depth (red, green, blue).
const vec3 kWaterAbsorb = vec3(0.020, 0.0070, 0.0045);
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
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float opticsValueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(opticsHash12(i), opticsHash12(i + vec2(1.0, 0.0)), u.x),
               mix(opticsHash12(i + vec2(0.0, 1.0)), opticsHash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

// Analytic gradient and C2-continuous 2x2 Hessian (Hxx, Hyy, Hxy) of quintic
// value noise: second derivative vanishes at cell edges so Jacobian caustics
// show zero lattice seams.
void quinticNoiseGH(vec2 p, out vec2 grad, out vec3 hess)
{
    vec2 i = floor(p);
    vec2 f = p - i;
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec2 du = 30.0 * f * f * (f - 1.0) * (f - 1.0);
    vec2 d2u = 60.0 * f * (f - 1.0) * (2.0 * f - 1.0);
    float a = opticsHash12(i);
    float b = opticsHash12(i + vec2(1.0, 0.0));
    float c = opticsHash12(i + vec2(0.0, 1.0));
    float d = opticsHash12(i + vec2(1.0, 1.0));
    float k1 = b - a;
    float k2 = c - a;
    float k3 = a - b - c + d;
    grad = vec2((k1 + k3 * u.y) * du.x, (k2 + k3 * u.x) * du.y);
    hess = vec3((k1 + k3 * u.y) * d2u.x, (k2 + k3 * u.x) * d2u.y, k3 * du.x * du.y);
}

void accumRotatedRippleGH(vec2 p, float cRot, float sRot, float scale, vec2 offset, float amp,
                          inout vec2 grad, inout vec3 hess)
{
    vec2 q = scale * vec2(cRot * p.x - sRot * p.y, sRot * p.x + cRot * p.y) + offset;
    vec2 gq;
    vec3 hq;
    quinticNoiseGH(q, gq, hq);
    float gs = amp * scale;
    grad += gs * vec2(cRot * gq.x + sRot * gq.y, -sRot * gq.x + cRot * gq.y);
    float hs = amp * scale * scale;
    float m00 = hq.x * cRot + hq.z * sRot;
    float m01 = -hq.x * sRot + hq.z * cRot;
    float m10 = hq.z * cRot + hq.y * sRot;
    float m11 = -hq.z * sRot + hq.y * cRot;
    hess += hs * vec3(cRot * m00 + sRot * m10, -sRot * m01 + cRot * m11, cRot * m01 + sRot * m11);
}

// Combined water surface slope and curvature from the real 8 oceanWaves plus
// three rotated C2 quintic capillary ripple octaves at ocean-block tempo.
void oceanSurfaceGH(vec2 p, float t, float detail, out vec2 grad, out vec3 hess)
{
    oceanWavesGradHessian(p, t, 0.0, grad, hess);
    grad *= 2.8;
    hess *= 5.4;
    accumRotatedRippleGH(p, 0.94, 0.34, 0.19, vec2(-t * 0.84, -t * 0.32), 2.8, grad, hess);
    accumRotatedRippleGH(p, 0.65, -0.76, 0.32, vec2(t * 0.64 + 3.1, -t * 0.72 - 1.7), 1.55, grad,
                         hess);
    if (detail > 0.02)
        accumRotatedRippleGH(p, 0.31, 0.95, 0.54, vec2(-t * 1.05 - 4.3, t * 0.58 + 2.2),
                             0.62 * detail, grad, hess);
}

float jacobianIntensity(vec3 hess, float lever, float soft)
{
    float jxx = 1.0 + lever * hess.x;
    float jzz = 1.0 + lever * hess.y;
    float jxz = lever * hess.z;
    float det = jxx * jzz - jxz * jxz;
    return clamp((1.0 + soft) / (abs(det) + soft), 0.50, 2.75);
}

// Coloured caustic multiplier for a point below the surface: uses first-order
// inverse-ray fold warping, analytic Jacobian of oceanWaves + ripples, and
// macro swell lensing from the large overhead waves so light sweeps across
// the sea floor even at deep ride depths (25-40 units).
vec3 causticsRgb(vec3 p, vec3 lightDir, float waterLevel, float t)
{
    float down = max(waterLevel - p.y, 0.0);
    vec3 lr = refractedLightDir(lightDir);
    vec2 s = p.xz + lr.xz / lr.y * down;

    float nearSurface = smoothstep(0.0, 2.0, down);
    float deepSoft = clamp((down - 10.0) / 55.0, 0.0, 1.0);
    float detail = 1.0 - 0.55 * deepSoft;
    float strength = nearSurface * mix(1.0, 0.72, deepSoft);
    float lever = mix(0.88, 1.42, smoothstep(0.0, 10.0, down)) * mix(1.0, 0.85, deepSoft);

    vec2 grad0;
    vec3 hess0;
    oceanSurfaceGH(s, t, detail, grad0, hess0);
    vec2 warped = s - grad0 * (lever * 0.36);
    vec2 gradW;
    vec3 hessW;
    oceanSurfaceGH(warped, t, detail, gradW, hessW);

    // Broad light-and-shadow bands cast by the 5 large ocean swells overhead.
    vec2 swellGrad;
    vec3 swellHess;
    oceanWavesGradHessian(s, t, 12.0, swellGrad, swellHess);
    float swell = mix(1.0, mix(0.68, 1.40, smoothstep(-0.042, 0.046, -(swellHess.x + swellHess.y))),
                      nearSurface);

    float soft = mix(0.70, 0.36, detail);
    float dispScale = 0.08 * (1.0 - 0.35 * deepSoft);
    vec3 focused = vec3(jacobianIntensity(hessW, lever * (1.0 - dispScale), soft),
                        jacobianIntensity(hessW, lever, soft),
                        jacobianIntensity(hessW, lever * (1.0 + dispScale), soft));
    return mix(vec3(1.0), focused, strength) * swell;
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

// Colour of the open water looking along v.
vec3 openWater(vec3 v, vec3 lightDir, vec3 lightColor, vec3 shallow, vec3 deep)
{
    vec3 c = mix(deep, shallow, smoothstep(-0.35, 0.75, v.y));
    float sun = max(dot(v, lightDir), 0.0);
    return c + lightColor * vec3(0.03, 0.10, 0.13) * (pow(sun, 6.0) * 0.5 + pow(sun, 40.0));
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
// where one hands over to the other.
float shadowAt(vec3 p, vec3 n, vec3 l)
{
    float edge;
    float fine = shadowIn(fineMap, sun.fineMatrix, p, n, l, sun.fine, 12, edge);
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (sun.coarse.w > 0.5)
    {
        float farEdge;
        coarse = shadowIn(farMap, sun.farMatrix, p, n, l, sun.coarse, 5, farEdge);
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
    return fract((p3.x + p3.y) * p3.z);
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

void main()
{
    if (worldPosition.y < sun.scene.x)
        discard; // the mirrored picture: nothing below the water
    vec3 n = normalize(worldNormal);
    vec4 texel = texture(picture, uv);
    if (texel.a < 0.5)
        discard; // cut-out plants, the skins' see-through layer
    // leaves and plants: their colour's alpha is one step under full
    bool foliage = colour.a > 0.99 && colour.a < 0.999;
    vec4 base = vec4(colour.rgb, foliage ? 1.0 : colour.a) * texel;
    vec3 albedo = pow(base.rgb, vec3(2.2)); // the picture's colours are gamma, light is linear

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
    float shadow = 1.0;
    if (sun.fine.w > 0.5)
        shadow = shadowAt(worldPosition, n, l);
    // Clouds drifting over the sun (not worked out where the sun does not
    // reach anyway: it costs five noise lookups a pixel)
    float cloudShadow =
        shadow > 0.001 ? skyCloudShadow(worldPosition, sun.sunDirection.xyz, seconds, overcast)
                       : 1.0;

    vec3 lightVec = l;
    float submerge = 0.0;
    if (worldPosition.y < waterLevel)
        submerge = smoothstep(0.0, 0.9, waterLevel - worldPosition.y);
    shadow *= mix(cloudShadow, 1.0, submerge * 0.5);

    vec3 light = sun.lightColour.rgb * shadow;
    // how open to the sky the surface is (its sky light) dims both
    vec3 skyAmbient = sun.skyAmbient.rgb * extra.w;
    vec3 groundAmbient = sun.groundAmbient.rgb * extra.w;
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
        vec3 caustic = mix(vec3(1.0), causticsRgb(worldPosition, l, waterLevel, seconds),
                           upWeight * skyOpen * submerge * daylight);
        light *= mix(vec3(1.0), sunThroughWater(depth, l), submerge) * caustic;
        // the moon's light hardly reaches the sea bed: dark at night
        light *= mix(1.0, mix(0.22, 1.0, daylight), submerge);
        vec3 tint = exp(-kWaterAbsorb * depth * 0.75) * vec3(0.75, 1.25, 1.55);
        // (at night the sky's faint light fades fast with depth)
        tint *= mix(1.0, exp(-depth * 0.12) * 0.45, night);
        skyAmbient *= mix(vec3(1.0), tint, submerge);
        groundAmbient = mix(groundAmbient, skyAmbient * vec3(0.38, 0.48, 0.54), submerge);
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

    vec3 color = albedo * ambient;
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
    float ndv = max(dot(n, v), 0.0);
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
    // Light sources look like ornaments by day and like lamps by night (and
    // in tunnels at any hour): what they cast shows by how dark it is where
    // it falls; their own glow stays stronger.
    float dark = 1.0 - daylight * extra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(0.45, 1.0, dark);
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
    color += albedo * max(extra.x, 0.0) * 3.2 * own; // what glows by itself

    if (sun.scene.y > 0.5)
    {
        // HDR: the sea's last pass tone maps it. The alpha carries how
        // open the surface is to the rain (for the wet ground pass, a
        // later step); plants that sway get no film.
        color = aerialFog(color, sun.camera.xyz, worldPosition, waterLevel, sun.fogColour.w,
                          sun.fogColour.rgb, sun.sunDirection.xyz, sun.sunColour.rgb,
                          sun.sunDirection.w, overcast);
        float rainMask = extra.y > 0.0 ? 0.002 : max(exposure, 0.002);
        outColor = vec4(color, rainMask);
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
}
