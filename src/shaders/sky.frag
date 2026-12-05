#version 450
// Made by SeaGlsl::port() (src/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    mat4 uInvViewProj;
    vec3 uSunDir;
    vec3 uMoonDir;
    vec3 uSunColor;
    vec3 uZenith;
    vec3 uHorizon;
    float uDay;
    float uDusk;
    float uTime;
    float uOvercast;
};
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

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

// The golden-hour colour of the horizon looking along dir (only its x and
// z count): orange towards the sun, rose to violet away from it.
vec3 horizonWarm(vec3 dir, vec3 sunDir)
{
    vec2 d = dir.xz / max(length(dir.xz), 1e-4);
    vec2 s = sunDir.xz / max(length(sunDir.xz), 1e-4);
    float toward = dot(d, s) * 0.5 + 0.5;
    // (away from the sun a soft dusty rose, the Belt of Venus, not magenta)
    return mix(vec3(0.30, 0.16, 0.24), vec3(1.25, 0.40, 0.08), toward * toward);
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
    return sunColor * (pow(cs, 24.0) * (0.25 + 0.5 * dusk) + pow(cs, 4.0) * 0.3 * dusk);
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

    glFragColor = vec4(col, 1.0);
}
