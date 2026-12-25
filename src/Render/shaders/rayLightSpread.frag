// The indirect light at the scene's size (docs/adr/0037, stage 3): each pixel
// takes it from the half size pixels round it that lie on its own surface.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "rayLight.glsl"
layout(set = 0, binding = 1) uniform sampler2D light;
layout(set = 0, binding = 2) uniform sampler2D where;
layout(set = 0, binding = 3) uniform sampler2D depths;

layout(location = 0) out vec4 outLight; // a: 0 where sun.frag is to use its own

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(depths, at, 0).r;
    outLight = vec4(0.0);
    if (depth >= 1.0)
        return;
    vec3 p = worldAt((vec2(at) + 0.5) * view.size.zw, depth);
    vec3 n = normalAt(depths, at, p, depth);
    float away = length(p - view.camera.xyz);
    ivec2 last = ivec2(view.half_.xy) - 1;
    // (half size pixel k shows the scene's pixel 2k)
    vec2 spot = vec2(at) * 0.5;
    ivec2 corner = ivec2(floor(spot));
    vec2 part = spot - vec2(corner);
    vec3 sum = vec3(0.0), any_ = vec3(0.0);
    float weights = 0.0, anyWeights = 0.0;
    // the four round it, then, where none is on its surface, a ring further
    for (int ring = 0; ring < 2 && weights < 1e-3; ++ring)
        for (int y = -ring; y <= 1 + ring; ++y)
            for (int x = -ring; x <= 1 + ring; ++x)
            {
                ivec2 q = clamp(corner + ivec2(x, y), ivec2(0), last);
                vec4 there = texelFetch(where, q, 0);
                if (there.x < 0.0)
                    continue;
                vec3 value = texelFetch(light, q, 0).rgb;
                vec2 near_ = max(1.0 - abs(vec2(x, y) - part), vec2(0.02));
                vec3 from = normalize(worldAt((vec2(q * 2) + 0.5) * view.size.zw, 0.9) -
                                      view.camera.xyz) * there.x + view.camera.xyz;
                float off = abs(dot(from - p, n)) / (0.02 + away * 0.003);
                float w = near_.x * near_.y * exp(-off) *
                          pow(max(dot(unpackNormal(there.zw), n), 0.0), 16.0);
                sum += w * value;
                weights += w;
                float loose = near_.x * near_.y / (1.0 + abs(there.x - away));
                any_ += loose * value;
                anyWeights += loose;
            }
    if (weights >= 1e-3)
        outLight = vec4(sum / weights, 1.0);
    else if (anyWeights > 0.0)
        outLight = vec4(any_ / anyWeights, 1.0);
}
