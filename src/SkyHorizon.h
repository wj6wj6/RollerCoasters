/************************************************************************
     File:        SkyHorizon.h

     Comment:     Shared atmospheric sky, clouds, cloud shadows and aerial
                  perspective helpers for the sky shader, lighting shader,
                  water reflections and wet ground reflections.

                  * horizonWarm() / skyGradient() / sunGlow() / horizonSky():
                    golden-hour horizon band (amber towards the sun, dusty
                    rose away from it) and non-magenta dusk gradient, so
                    distant sea and islands dissolve seamlessly into the sky
                    behind them.
                  * skyCloudShadow(): soft drifting cloud shadows projected
                    from the shared cloud layer onto terrain and water.
                  * skyClouds() / skyDomeColor(): multi-layer cumulus (with
                    multi-step sun transmittance and Mie silver lining) plus
                    high wispy cirrus, shared by the sky pass, island water
                    reflections, ocean planar-edge fallback and rain puddles.
                  * aerialFog(): distance fog matched to horizonSky() with
                    gentle low-altitude valley mist and sun in-scattering.

*************************************************************************/
#pragma once

const char *const kSkyHorizonGlsl = R"GLSL(
// Interleaved gradient noise in [0, 1): low-discrepancy screen-space dither
// for shadow rotation, SSR jitter, SSAO rotation and 8-bit output dithering.
float skyIgn(vec2 pos)
{
    return fract(52.9829189 * fract(dot(pos, vec2(0.06711056, 0.00583715))));
}

float skyHash2(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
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
// in the rain).
vec3 horizonSky(vec3 dir, vec3 horizon, vec3 sunDir, vec3 sunColor, float dusk)
{
    vec3 level = normalize(vec3(dir.x, 0.0, dir.z) + vec3(1e-4, 0.0, 0.0));
    return mix(horizon, horizonWarm(level, sunDir), dusk * 0.9) +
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

// Delicate, flowing Aurora Borealis curtains in clear night skies (emerald-teal
// lower ribbons fading through aquamarine into soft violet tips). Drawn behind
// clouds and shared by skyDomeColor() so water and puddles mirror it seamlessly.
vec3 skyAurora(vec3 dir, float time, float clearNight)
{
    float y = dir.y;
    // (only once the sky is really dark)
    clearNight = smoothstep(0.55, 0.92, clearNight);
    if (y <= 0.05 || clearNight <= 0.005)
        return vec3(0.0);
    float altMask = smoothstep(0.05, 0.26, y) * (1.0 - smoothstep(0.72, 0.98, y) * 0.45);
    // Rays: a real aurora is a curtain of thin upright rays, brighter at its
    // lower edge, not a smooth glowing tube. They hang straight down the
    // sky, so they come from the bearing alone (the same at every layer of
    // the curtain), and shimmer slowly.
    float bearing = atan(dir.z, dir.x);
    float rays = skyNoise(vec2(bearing * 46.0 + time * 0.05, time * 0.08)) * 0.6 +
                 skyNoise(vec2(bearing * 130.0 - time * 0.09, 3.7)) * 0.4;
    rays = 0.25 + 0.75 * smoothstep(0.25, 0.85, rays);
    vec3 accum = vec3(0.0);
    for (int i = 0; i < 5; ++i) {
        float h = float(i) * 0.25;
        vec2 p = dir.xz / (y + 0.22) * (1.30 + h * 0.48);
        float drift = time * 0.038;
        vec2 warp = vec2(skyNoise(p * 0.65 + vec2(drift, -drift * 0.6)),
                         skyNoise(p * 0.65 + vec2(-drift * 0.5 + 4.3, drift * 0.7 + 1.9))) -
                    0.5;
        vec2 q = p + warp * 1.45;
        // Undulating ribbon wave + fine vertical curtain folds.
        float ribbon = sin(q.x * 1.35 + q.y * 0.85 + sin(q.y * 1.6 - drift * 2.2) * 1.4);
        float band = exp(-ribbon * ribbon * 16.0); // (a thinner curtain)
        float fold = 0.55 + 0.45 * skyNoise(vec2(q.x * 3.8 + drift * 2.5, q.y * 1.1));
        float vertical = exp(-h * 2.0) * (0.65 + 0.35 * sin(q.x * 6.5 - drift * 4.0 + h * 2.0));
        vec3 col = mix(vec3(0.08, 0.92, 0.62), vec3(0.12, 0.58, 0.90), smoothstep(0.0, 0.55, h));
        col = mix(col, vec3(0.48, 0.20, 0.82), smoothstep(0.45, 1.0, h));
        accum += col * band * fold * vertical * rays;
    }
    return accum * (0.10 * altMask * clearNight);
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
    col = mix(col, horizonWarm(dir, sunDir), band * dusk * 0.9);
    col = mix(col, vec3(0.05, 0.09, 0.24), (1.0 - band) * dusk * 0.45);
    col += sunGlow(dir, sunDir, sunColor, dusk);

    float night = 1.0 - day;
    float cm = max(dot(dir, moonDir), 0.0);
    col += vec3(0.28, 0.38, 0.62) * (pow(cm, 90.0) * 0.45 + pow(cm, 12.0) * 0.12) * night;
    col += skyAurora(dir, time, night * night * (1.0 - overcast * 0.95) * (1.0 - dusk));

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
)GLSL";
