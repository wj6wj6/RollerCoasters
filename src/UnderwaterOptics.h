/************************************************************************
     File:        UnderwaterOptics.h

     Comment:     GLSL shared by the ocean surface, the lighting shader, the
                  light shafts and the underwater fog pass, so the sea
                  surface and everything below it move with the same waves.

                  * kOceanWavesGlsl: the eight Gerstner ocean swells (used
                    for surface displacement/normals, underwater caustic
                    focusing and volumetric light shafts).
                  * refractedLightDir(): Snell's law bend of sunlight
                    entering the water (n = 1.333).
                  * causticsRgb(): sunlight focused by short wind waves
                    (causticWaves) into a net of sharp lines, 1 / |det J|
                    of the refraction map, coarser and softer with depth,
                    sharpened and moved by the big swells overhead.
                  * waterShaftField(): distinct, swaying volumetric beam
                    modulation driven directly by the ocean swells overhead.
                  * sunThroughWater(): depth absorption along the refracted
                    sun ray (red absorbed first).
                  * openWater(): water colour along a line of sight.

                  Pasted into the shaders after "#version 120".

*************************************************************************/
#pragma once

// Shared by the water surface shaders and underwater optics: the large waves.
// Gerstner waves move each point of the surface round a circle instead of
// just up and down, which sharpens the crests and flattens the troughs.
// Eight waves with unrelated lengths and directions spread round the wind's
// avoid any repeating grid of crests.
const char *const kOceanWavesGlsl = R"GLSL(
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
)GLSL";

const char *const kUnderwaterOpticsGlsl = R"GLSL(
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
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float opticsValueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(opticsHash12(i), opticsHash12(i + vec2(1.0, 0.0)), u.x),
               mix(opticsHash12(i + vec2(0.0, 1.0)), opticsHash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

// The short wind waves that focus sunlight into caustics: eight crests
// round the wind's direction, 1.7 to 6.8 units long, their steepness
// relative (causticsRgb() scales the whole set to focus). A slow warp,
// partly from the big swells overhead, keeps the net from ever repeating.
// Out: slope (grad) and curvature (Hxx, Hzz, Hxz) at p.
void causticWave(vec2 dir, float len, float amp, float phase, vec2 p, float t, inout vec2 grad,
                 inout vec3 hess)
{
    float k = 6.2831853 / len;
    float ph = k * dot(dir, p) - sqrt(9.8 * k) * 0.85 * t + phase;
    grad += dir * (k * amp * cos(ph));
    float h = -k * k * amp * sin(ph);
    hess += vec3(h * dir.x * dir.x, h * dir.y * dir.y, h * dir.x * dir.y);
}

void causticWaves(vec2 p, float t, out vec2 grad, out vec3 hess)
{
    grad = vec2(0.0);
    hess = vec3(0.0);
    p += vec2(sin(p.y * 0.11 + t * 0.2) * 1.6 + sin((p.x + p.y) * 0.07 - t * 0.13) * 1.2,
              cos(p.x * 0.10 - t * 0.17) * 1.6 + cos((p.x - p.y) * 0.08 + t * 0.11) * 1.2);
    causticWave(vec2(0.940, 0.342), 6.8, 1.00, 0.0, p, t, grad, hess);
    causticWave(vec2(0.906, -0.423), 5.3, 0.80, 1.7, p, t, grad, hess);
    causticWave(vec2(0.574, 0.819), 4.4, 0.65, 4.1, p, t, grad, hess);
    causticWave(vec2(0.500, -0.866), 3.6, 0.50, 2.6, p, t, grad, hess);
    causticWave(vec2(0.996, 0.087), 3.0, 0.42, 5.3, p, t, grad, hess);
    causticWave(vec2(-0.174, 0.985), 2.5, 0.30, 0.9, p, t, grad, hess);
    causticWave(vec2(-0.087, -0.996), 2.1, 0.26, 3.3, p, t, grad, hess);
    causticWave(vec2(0.819, 0.574), 1.7, 0.20, 2.2, p, t, grad, hess);
}

// Sum over the waves above of k * k * amp: how strongly they can bend light.
const float kCausticCurvature = 13.6;

// Coloured caustic multiplier for a point below the surface (mean about 1).
// The sun's rays through the wavy surface are bent by its slope and land
// bunched up (bright) or spread out (dim): the brightness on the bed is how
// much a little patch of surface is squeezed on its way down, 1 / |det J|
// with J = I + lever * curvature. The point of the surface whose light lands
// here is found by stepping back along the slope twice. This gives the net
// of thin, sharp bright lines round dimmer cells that real caustics have;
// deeper down the longer waves are the ones that focus, so the net grows
// coarser and softer, and the sun's own size blurs it. The big swells
// overhead sharpen it where they bulge (focusing more light) and move it.
// soften > 0 blurs it further (the lines are finer than a pixel far away).
vec3 causticsRgb(vec3 p, vec3 lightDir, float waterLevel, float t, float soften)
{
    float down = max(waterLevel - p.y, 0.0);
    vec3 lr = refractedLightDir(lightDir);
    vec2 s = p.xz + lr.xz / lr.y * down;

    vec2 swellGrad;
    vec3 swellHess;
    oceanWavesGradHessian(s, t, 12.0, swellGrad, swellHess);
    float bulge = smoothstep(-0.04, 0.045, -(swellHess.x + swellHess.y));

    float scale = 1.0 + down * 0.035;
    vec2 q = s * 1.6 / scale - swellGrad * 9.0;
    float focus = mix(2.4, 3.2, bulge) * smoothstep(0.0, 3.0, down);
    float lever = focus / kCausticCurvature;
    vec2 g;
    vec3 h;
    // (the net is drawn finer than the waves' own scale, so they run a
    // little slower to keep the lines from racing)
    float tc = t * 0.7;
    causticWaves(q, tc, g, h);
    vec2 q1 = q - lever * g;
    causticWaves(q1, tc, g, h);
    causticWaves(q - lever * g, tc, g, h);

    float soft = mix(0.06, 0.22, smoothstep(4.0, 40.0, down)) + soften;
    vec3 rgb;
    for (int i = 0; i < 3; ++i) {
        // (a little dispersion: red bends least, blue most)
        float l = lever * (0.94 + 0.06 * float(i));
        float det = (1.0 + l * h.x) * (1.0 + l * h.y) - l * l * h.z * h.z;
        rgb[i] = (1.0 + soft) / (abs(det) + soft);
    }
    // the brightest lines roll off instead of clipping
    rgb = rgb / (1.0 + rgb * 0.08) * 1.08;
    float strength = smoothstep(0.0, 1.5, down) * mix(1.0, 0.55, smoothstep(10.0, 60.0, down)) *
                     (1.0 - smoothstep(0.6, 1.4, soften));
    return mix(vec3(1.0), rgb, strength);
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
    float sunSide = (dot(hv, hl) * 0.5 + 0.5) * (1.0 - abs(v.y)) * step(0.05, length(lr.xz));
    c *= mix(0.86, 1.18, sunSide);
    float mu = dot(v, lr);
    vec3 glow = vec3(0.10, 0.30, 0.34) * hgPhase(mu, 0.65) * 0.4 +
                vec3(0.30, 0.42, 0.40) * pow(max(mu, 0.0), 64.0) * 0.6;
    return c + lightColor * glow;
}
)GLSL";
