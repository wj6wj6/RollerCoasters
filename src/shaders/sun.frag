// The sun's light for Vulkan, worked out at each pixel: the fragment shader of
// the blocks (blocksSun.vert) and of the track and the train (modelsSun.vert)
// when Lighting is Sun (VulkanSun.cpp). AdvancedLighting.cpp has OpenGL's, in
// GLSL 1.20, to compare; this is that shader without what later steps bring:
// rain, the headlight. Step 8a adds what the sea needs (VulkanSea): HDR out
// for its last pass, nothing below the water in the mirrored picture, the
// wet band along the shore and the caustics on what lies under the water.
#version 450

// this draw's picture (set 1, as blocks.frag and models.frag have it)
layout(set = 1, binding = 0) uniform sampler2D picture;

// The sun's data for this frame (VulkanSun::SunData, std140), set 2
layout(set = 2, binding = 0) uniform Sun
{
    mat4 fineMatrix;     // world to the fine shadow map's texture coordinates and depth
    mat4 farMatrix;      // ... the coarse one's, round it
    vec4 lightDirection; // towards the sun or the moon
    vec4 lightColour;
    vec4 skyAmbient;     // the light from the sky ...
    vec4 groundAmbient;  // ... and from the ground
    vec4 fogColour;      // linear; .w: the fog's density
    vec4 sunDirection;   // .w: how much it is dusk
    vec4 sunColour;      // zero while the sun is down; .w: daylight, 1 by day
    vec4 camera;         // where it is; .w: seconds
    vec4 fine;           // normal offset, depth bias, texel; .w: 1 if drawn this frame
    vec4 coarse;         // the same for the coarse map; .w: 1 if it is used
    vec4 blockLight;     // the colour crystals and sea lanterns cast
    vec4 scene;          // the pass (VulkanSun::Pass): below this height cut
                         // away; 1 for HDR out; the water's height; wetness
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

// Percentage closer filtering over a 12 tap spiral. Each tap is itself a
// hardware 2x2 comparison, so the edge comes out soft. edge: how near the
// edge of the map p lies (0.5 at it), 1 past its far plane.
float shadowIn(sampler2DShadow map, mat4 m, vec3 p, vec3 n, vec4 settings, int taps,
               out float edge)
{
    vec4 sc = m * vec4(p + n * settings.x, 1.0);
    vec3 c = sc.xyz / sc.w;
    edge = max(abs(c.x - 0.5), abs(c.y - 0.5));
    if (c.z >= 1.0)
    {
        edge = 1.0;
        return 1.0;
    }
    c.z -= settings.y;
    float lit = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        if (i >= taps)
            break;
        float a = float(i) * 2.39996;
        float r = sqrt((float(i) + 0.5) / float(taps)) * 1.8;
        vec2 o = vec2(cos(a), sin(a)) * (r * settings.z);
        lit += texture(map, vec3(c.xy + o, c.z));
    }
    return lit / float(taps);
}

// The fine map round the camera, and past its edge the coarse one, which
// fades out at its own edge; between them they blend, so no line shows
// where one hands over to the other.
float shadowAt(vec3 p, vec3 n)
{
    float edge;
    float fine = shadowIn(fineMap, sun.fineMatrix, p, n, sun.fine, 12, edge);
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (sun.coarse.w > 0.5)
    {
        float farEdge;
        coarse = shadowIn(farMap, sun.farMatrix, p, n, sun.coarse, 5, farEdge);
        coarse = mix(coarse, 1.0, smoothstep(0.44, 0.5, farEdge));
    }
    return mix(fine, coarse, toCoarse);
}

// A smooth value noise in 0..1, for the water running down wet walls.
float hash12(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float valueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), f.x),
               mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), f.x), f.y);
}

// Lit straight by the light (diffuse) plus its highlight. wet: a film of
// water makes the surface smoother, so the highlight gets both tighter and
// much brighter. specScale tones down plastic specular on matte submerged
// surfaces.
vec3 blinnPhong(vec3 albedo, vec3 n, vec3 l, vec3 v, float wet, float specScale)
{
    float ndl = max(dot(n, l), 0.0);
    vec3 h = normalize(l + v);
    float spec = ndl > 0.0
                     ? pow(max(dot(n, h), 0.0), mix(48.0, 260.0, wet)) * mix(0.3, 1.8, wet) *
                           specScale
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

    // Wet surfaces are darker and glossy: whatever the rain reaches, and
    // always the band just above the water line. How open a surface is to
    // the sky (its sky light, 1 out in the open) says how much rain reaches
    // it. Walls are wet in streaks where the water runs down them.
    float waterLevel = sun.scene.z;
    float time = sun.camera.w;
    float exposure = smoothstep(0.5, 0.95, extra.w);
    float wet = 0.0;
    if (worldPosition.y > waterLevel)
    {
        float shore = 1.0 - smoothstep(0.2, 1.8, worldPosition.y - waterLevel);
        float rain = sun.scene.w * exposure * (0.6 + 0.4 * max(n.y, 0.0));
        if (abs(n.y) < 0.5)
        {
            float along = dot(worldPosition.xz, vec2(-n.z, n.x));
            float run = valueNoise(vec2(along * 1.3, worldPosition.y * 0.12 + time * 0.5));
            rain *= mix(0.7, 1.15, smoothstep(0.3, 0.75, run));
        }
        wet = max(rain, shore * 0.8);
        albedo *= mix(1.0, 0.6, wet);
    }

    float shadow = 1.0;
    if (sun.fine.w > 0.5)
        shadow = shadowAt(worldPosition, n);

    vec3 l = normalize(sun.lightDirection.xyz);
    vec3 lightVec = l;
    vec3 light = sun.lightColour.rgb * shadow;
    // how open to the sky the surface is (its sky light) dims both
    vec3 skyAmbient = sun.skyAmbient.rgb * extra.w;
    vec3 groundAmbient = sun.groundAmbient.rgb * extra.w;
    float daylight = sun.sunColour.w;
    float submerge = 0.0;
    if (worldPosition.y < waterLevel)
    {
        // Under water sunlight bends steeper (Snell), loses red first and
        // focuses into moving coloured caustics; softly near the surface,
        // less on walls, and only where the sky reaches.
        float depth = waterLevel - worldPosition.y;
        submerge = smoothstep(0.0, 0.9, depth);
        lightVec = normalize(mix(l, refractedLightDir(l), submerge));
        float skyOpen = smoothstep(0.05, 0.35, extra.w);
        float upWeight = mix(0.32, 1.0, smoothstep(0.0, 0.7, n.y));
        // (by day only: the moon is too faint to draw bright caustics)
        vec3 caustic = mix(vec3(1.0), causticsRgb(worldPosition, l, waterLevel, time),
                           upWeight * skyOpen * submerge * daylight);
        light *= mix(vec3(1.0), sunThroughWater(depth, l), submerge) * caustic;
        // the moon's light hardly reaches the sea bed: dark at night
        light *= mix(1.0, mix(0.4, 1.0, daylight), submerge);
        vec3 tint = exp(-kWaterAbsorb * depth * 0.75) * vec3(0.75, 1.25, 1.55);
        skyAmbient *= mix(vec3(1.0), tint, submerge);
        groundAmbient = mix(groundAmbient, skyAmbient * vec3(0.38, 0.48, 0.54), submerge);
    }

    vec3 v = normalize(sun.camera.xyz - worldPosition);
    vec3 ambient = mix(groundAmbient, skyAmbient, n.y * 0.5 + 0.5);
    vec3 color = albedo * ambient;
    color += blinnPhong(albedo, n, lightVec, v, wet, mix(1.0, 0.25, submerge)) * light;
    if (foliage)
    {
        // Leaves and blades let the light through, mostly on the side away
        // from the sun and only where the sun itself reaches the leaf.
        float wrap = clamp((dot(n, lightVec) + 0.5) / 1.5, 0.0, 1.0) - max(dot(n, lightVec), 0.0);
        float away = n.y > 0.99 ? 0.5 : smoothstep(-0.2, 0.6, -dot(n, lightVec));
        float through = pow(max(dot(-v, lightVec), 0.0), 3.0) * smoothstep(0.3, 0.9, extra.w) *
                        mix(0.25, 1.0, away);
        vec3 sunThrough = sun.lightColour.rgb * mix(shadow, 1.0, 0.08) * (1.0 - submerge);
        color += albedo * sunThrough * (wrap * 0.35 + through * 1.3) * vec3(1.0, 1.06, 0.62);
    }
    // A wet surface mirrors a little of the sky, most seen at a glance
    // (not on plants that sway, which have no film of water on them).
    float glance = pow(1.0 - max(dot(n, v), 0.0), 3.0);
    float film = extra.y > 0.0 ? 0.0 : 1.0;
    color += skyAmbient * wet * film * (0.06 + 0.5 * glance);
    // Light sources look like ornaments by day and like lamps by night (and
    // in tunnels at any hour): what they cast shows by how dark it is where
    // it falls; their own glow stays stronger.
    float dark = 1.0 - daylight * extra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(0.45, 1.0, dark);
    float warm = max(-extra.y, 0.0);
    color += albedo * vec3(1.0, 0.62, 0.32) * warm * 1.6 * spill; // lava, lanterns
    color += albedo * sun.blockLight.rgb * extra.z * spill;      // crystals, sea lanterns
    color += albedo * max(extra.x, 0.0) * 3.0 * own;             // what glows by itself

    // Fog: into the sky at the horizon behind it, golden towards the
    // setting sun, rose to violet away from it.
    float dist = length(sun.camera.xyz - worldPosition) * sun.fogColour.w;
    vec3 fogColor = horizonSky(worldPosition - sun.camera.xyz, sun.fogColour.rgb,
                               sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w);
    if (sun.scene.y > 0.5)
    {
        // HDR: the sea's last pass tone maps it. The alpha carries how
        // open the surface is to the rain (for the wet ground pass, a
        // later step); plants that sway get no film.
        color = mix(fogColor, color, exp(-dist * dist));
        float rainMask = extra.y > 0.0 ? 0.002 : max(exposure, 0.002);
        outColor = vec4(color, rainMask);
        return;
    }
    // Soft shoulder so bright highlights do not clip to flat white.
    color = color / (1.0 + color * 0.25) * 1.25;
    color = mix(fogColor, color, exp(-dist * dist));
    outColor = vec4(pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2)), base.a);
}
