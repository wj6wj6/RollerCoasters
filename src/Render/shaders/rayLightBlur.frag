// The indirect light blurred along each surface, not over its edges
// (docs/adr/0037, stage 3): rayLight.frag's few rays leave it grainy where the
// frames before cannot help (what has just come into sight, what moves). Run
// a few times, each reaching twice as far with as few reads (an a-trous blur).
#version 460
#extension GL_GOOGLE_include_directive : require
#include "rayLight.glsl"
layout(set = 0, binding = 1) uniform sampler2D light;
layout(set = 0, binding = 2) uniform sampler2D where; // rayLight.frag's outWhere

layout(push_constant) uniform Pass
{
    int stride; // pixels from one read to the next
} pass;

layout(location = 0) out vec4 outLight;

vec3 toward(ivec2 at)
{
    vec2 uv = (vec2(at * 2) + 0.5) * view.size.zw;
    return normalize(worldAt(uv, 0.9) - view.camera.xyz);
}

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    vec4 here = texelFetch(where, at, 0);
    outLight = texelFetch(light, at, 0);
    if (here.x < 0.0)
        return;
    vec3 n = unpackNormal(here.zw), p = toward(at) * here.x;
    // Where many frames agree already there is little left to blur: only the
    // near reads, so contact shadows stay where they are.
    float settled = clamp(here.y / 32.0, 0.0, 1.0);
    float wide = mix(1.0, 0.25, settled * float(min(pass.stride - 1, 3)) / 3.0);
    vec3 sum = outLight.rgb;
    float weights = 1.0;
    ivec2 last = ivec2(view.half_.xy) - 1;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x)
        {
            ivec2 q = at + ivec2(x, y) * pass.stride;
            if ((x == 0 && y == 0) || any(lessThan(q, ivec2(0))) || any(greaterThan(q, last)))
                continue;
            vec4 there = texelFetch(where, q, 0);
            if (there.x < 0.0)
                continue;
            // on the same plane? (how far off it, against how far away)
            float off = abs(dot(toward(q) * there.x - p, n)) / (0.02 + here.x * 0.003);
            float same = max(dot(unpackNormal(there.zw), n), 0.0);
            float w = exp(-float(x * x + y * y) * 0.35 - off) * pow(same, 16.0) * wide;
            sum += w * texelFetch(light, q, 0).rgb;
            weights += w;
        }
    outLight.rgb = sum / weights;
}
