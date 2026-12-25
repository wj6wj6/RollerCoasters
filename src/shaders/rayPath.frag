// The light that reaches a surface from all round, followed from thing to
// thing (docs/adr/0037, stage 4: Path Tracing): from each point the camera
// sees a path that goes on where it lands, up to kBounces times, taking along
// at each stop what the sun and the lamps send there, and at its end the
// sky's light. rayLight.frag, for a picture that moves, stops at the first
// thing and takes the blocks' word for the light all round it.
//
// The scene's size and nothing blurred: two paths a pixel are all grain, but
// this is one of many pictures that are averaged (StillPicture,
// VulkanAverage), each with other paths.
#version 460
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require

#include "rayLight.glsl"
layout(set = 0, binding = 1) uniform sampler2D depths; // the scene's, drawn beforehand

#define RAYS_SET 1
#define RAY_PICTURES_SET 2
#include "skyHorizon.glsl"
#include "materialOptics.glsl"
#include "rayTracing.glsl"
#include "rayReflection.glsl"

layout(location = 0) out vec4 outLight; // a: 0 where sun.frag is to use its own

const int kPaths = 2; // a pixel, in each picture
const int kBounces = 8;
const float kReach = 4000.0;
const float kBrightest = 16.0; // of one path: a rare bright one takes long to average out

// Two even numbers at a time, whole-number arithmetic only (PCG, Jarzynski
// and Olano 2020), so every card draws the same picture.
uvec2 seed;
vec2 random2()
{
    seed = seed * 1664525u + 1013904223u;
    seed.x += seed.y * 1664525u;
    seed.y += seed.x * 1664525u;
    seed ^= seed >> 16u;
    seed.x += seed.y * 1664525u;
    seed.y += seed.x * 1664525u;
    seed ^= seed >> 16u;
    return vec2(seed >> 8u) / 16777216.0;
}

// A direction out of the surface, more of them straight up than to the sides,
// as much as light from there counts for more.
vec3 anyWay(vec3 n, vec2 u)
{
    vec3 across = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0.0, 1.0, 0.0)) : cross(n, vec3(1.0, 0.0, 0.0)));
    vec3 along = cross(n, across);
    float r = sqrt(u.x), turn = u.y * 6.2831853;
    return normalize(across * (r * cos(turn)) + along * (r * sin(turn)) + n * sqrt(max(1.0 - u.x, 0.0)));
}

// The light a path brings that leaves `from` along dir.
vec3 lightAlong(vec3 from, vec3 dir)
{
    float level = sun.lightDirection.w;
    vec3 share = vec3(1.0), light = vec3(0.0);
    float width = 0.05;
    for (int bounce = 0; bounce < kBounces; ++bounce)
    {
        RayHit hit;
        bool found = rayNearest(from, dir, kReach, kRaySolid | kRayPlants | kRayMovers, hit);
        // The sea is no shape; it sends back about what the ground light is.
        float toSea = dir.y < -1e-4 && from.y > level ? (level - from.y) / dir.y : 1e9;
        if (!found || hit.reach > toSea)
        {
            light += share * mix(sun.groundAmbient.rgb, sun.skyAmbient.rgb, smoothstep(-0.05, 0.05, dir.y));
            break;
        }
        width += hit.reach * 0.1; // (the pictures' smaller levels the farther it went)
        RaySurface surface = raySurface(hit, width);
        vec3 p = from + dir * hit.reach;
        // (what glows left out, as rayLight.frag has it: the lamps' light is
        // in the blocks already)
        light += share * rayShade(surface, p, dir, false, false);
        share *= rayAlbedo(surface, p) * rayMatte(surface);
        // A path that carries little ends, the more likely the less it does;
        // those that go on stand for the others.
        vec2 dice = random2();
        if (bounce > 1)
        {
            float go = clamp(max(share.r, max(share.g, share.b)) * 1.5, 0.05, 1.0);
            if (dice.x > go)
                break;
            share /= go;
        }
        vec3 n = dot(surface.normal, dir) > 0.0 ? -surface.normal : surface.normal;
        dir = anyWay(n, random2());
        // (off the face itself where the normal lies along it: a plant's)
        vec3 off = abs(dot(surface.face, n)) < 0.7 ? surface.face : n;
        from = p + (dot(off, dir) < 0.0 ? -off : off) * 0.02;
    }
    return light;
}

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(depths, at, 0).r;
    outLight = vec4(0.0);
    // (rayTracing.glsl's readers ask nothing for the pixels beside a triangle)
    if (depth >= 1.0 || gl_HelperInvocation)
        return;
    vec3 p = worldAt((vec2(at) + 0.5) * view.size.zw, depth);
    if (p.y < sun.lightDirection.w)
        return; // under the water sun.frag's own light, the sea's, stays
    float away = length(p - view.camera.xyz);
    vec3 n = normalAt(depths, at, p, depth);

    vec3 from = p + n * (0.02 + away * 0.0006);
    // The first ways from the R2 sequence, begun elsewhere at each pixel:
    // spread evenly from picture to picture. The rest at random.
    seed = uvec2(at);
    vec2 begin = random2();
    seed = uvec2(at) + uvec2(view.camera.w) * uvec2(7919u, 104729u);
    vec3 light = vec3(0.0);
    for (int i = 0; i < kPaths; ++i)
    {
        float number = view.camera.w * float(kPaths) + float(i);
        vec2 u = fract(begin + fract(number * vec2(0.7548776662, 0.5698402910)));
        light += min(lightAlong(from, anyWay(n, u)), vec3(kBrightest));
    }
    outLight = vec4(light / float(kPaths), 1.0);
}
