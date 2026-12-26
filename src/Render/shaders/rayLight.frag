// The light that reaches a surface from all round, not from the sun itself
// (docs/adr/0037, stage 3): a few rays from each point the camera sees, spread
// over the half of the world above it. A ray that leaves the world brings the
// sky's light, one that meets something the light that thing sends back: the
// sunlit grass its green, a wall's shaded side its dusk. Corners get dark by
// themselves, for their rays meet the walls beside them: little ambient
// occlusion is needed on top (SeaPlan::kAoStrengthTraced).
//
// Half the scene's size, before the scene is lit; two rays a pixel are far too
// few, so they are added to what earlier frames found at the same spot of the
// world, then blurred along each surface (rayLightBlur.frag) and spread to the
// scene's size (rayLightSpread.frag), where sun.frag takes it for its ambient
// light.
#version 460
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require

#include "rayLight.glsl"
layout(set = 0, binding = 1) uniform sampler2D depths;    // the scene's, drawn beforehand
layout(set = 0, binding = 2) uniform sampler2D lastLight; // these two a frame ago
layout(set = 0, binding = 3) uniform sampler2D lastWhere;

#define RAYS_SET 1
#define RAY_PICTURES_SET 2
#include "skyHorizon.glsl"
#include "materialOptics.glsl"
#include "rayTracing.glsl"
#define RAY_SUN_FROM_MAPS
#include "rayReflection.glsl"

layout(location = 0) out vec4 outLight; // a: 0 where there is nothing to light
layout(location = 1) out vec4 outWhere; // how far from the camera, frames added up, the normal

const int kRays = 2;
const float kReach = 400.0;      // further away nothing darkens a corner
const float kMostFrames = 32.0;  // then the oldest fade away
const float kBrightest = 6.0;    // of one ray: a rare bright one would sparkle

vec3 lightFrom(vec3 from, vec3 dir)
{
    RayHit hit;
    bool found = rayNearest(from, dir, kReach, kRaySolid | kRayPlants | kRayMovers, hit);
    // The sea is no shape; it sends back about what the ground light is.
    float level = sun.lightDirection.w;
    float toSea = dir.y < -1e-4 && from.y > level ? (level - from.y) / dir.y : 1e9;
    if (!found || hit.reach > toSea)
        return mix(sun.groundAmbient.rgb, sun.skyAmbient.rgb, smoothstep(-0.05, 0.05, dir.y));
    // (a wide cone: the picture's small levels do, a ray stands for many)
    RaySurface surface = raySurface(hit, 0.05 + hit.reach * 0.25);
    // What glows is left out: the lamps' light is in the blocks already
    // (BlockMesh's extra), and small bright things would only sparkle.
    return min(rayShade(surface, from + dir * hit.reach, dir, false, true), vec3(kBrightest));
}

void main()
{
    ivec2 at = min(ivec2(gl_FragCoord.xy) * 2, textureSize(depths, 0) - 1);
    float depth = texelFetch(depths, at, 0).r;
    outLight = vec4(0.0);
    outWhere = vec4(-1.0, 0.0, 0.0, 0.0);
    // (rayTracing.glsl's readers ask nothing for the pixels beside a triangle)
    if (depth >= 1.0 || gl_HelperInvocation)
        return;
    vec3 p = worldAt((vec2(at) + 0.5) * view.size.zw, depth);
    if (p.y < sun.lightDirection.w)
        return; // under the water sun.frag's own light, the sea's, stays
    float away = length(p - view.camera.xyz);
    vec3 n = normalAt(depths, at, p, depth);

    // Two numbers a ray, other ones each frame (the R2 sequence), begun
    // elsewhere at each pixel.
    vec2 begin = vec2(skyIgn(gl_FragCoord.xy), skyIgn(gl_FragCoord.yx + vec2(47.0, 113.0)));
    vec3 across = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0.0, 1.0, 0.0)) : cross(n, vec3(1.0, 0.0, 0.0)));
    vec3 along = cross(n, across);
    vec3 from = p + n * (0.02 + away * 0.0006);
    vec3 light = vec3(0.0);
    for (int i = 0; i < kRays; ++i)
    {
        float number = view.camera.w * float(kRays) + float(i);
        vec2 u = fract(begin + number * vec2(0.7548776662, 0.5698402910));
        // more of them straight up than to the sides, as much as light from
        // there counts for more (cosine)
        float r = sqrt(u.x), turn = u.y * 6.2831853;
        vec3 dir = normalize(across * (r * cos(turn)) + along * (r * sin(turn)) + n * sqrt(1.0 - u.x));
        light += lightFrom(from, dir);
    }
    light /= float(kRays);

    // The same spot in the last frame's picture: the four pixels round it,
    // those that showed the same surface.
    float frames = 0.0;
    vec4 clip = view.lastClip * vec4(p, 1.0);
    if (view.lastCamera.w > 0.5 && clip.w > 0.0)
    {
        // (pixel k is the scene's 2k; half of an odd size is not half_)
        vec2 spot = (clip.xy / clip.w * 0.5 + 0.5) * view.size.xy * 0.5 - 0.25;
        vec2 corner = floor(spot), part = spot - corner;
        float lastAway = length(p - view.lastCamera.xyz);
        vec3 sum = vec3(0.0);
        float weights = 0.0, count = 0.0;
        for (int k = 0; k < 4; ++k)
        {
            ivec2 o = ivec2(k & 1, k >> 1), q = ivec2(corner) + o;
            if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(view.half_.xy))))
                continue;
            vec4 there = texelFetch(lastWhere, q, 0);
            if (there.x < 0.0 || abs(there.x - lastAway) > 0.05 + lastAway * 0.015 ||
                dot(unpackNormal(there.zw), n) < 0.8)
                continue;
            float w = (o.x == 1 ? part.x : 1.0 - part.x) * (o.y == 1 ? part.y : 1.0 - part.y) + 1e-3;
            sum += w * texelFetch(lastLight, q, 0).rgb;
            count += w * there.y;
            weights += w;
        }
        if (weights > 0.0)
        {
            frames = min(count / weights, kMostFrames - 1.0);
            light = mix(sum / weights, light, 1.0 / (frames + 1.0));
        }
    }
    outLight = vec4(light, 1.0);
    outWhere = vec4(away, frames + 1.0, packNormal(n));
}
