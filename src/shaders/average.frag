// One more picture into an average (docs/adr/0037, stage 4: Path Tracing):
// `now` weighed against all those before it alike.
#version 460
layout(set = 0, binding = 0) uniform sampler2D now;
layout(set = 0, binding = 1) uniform sampler2D before;
layout(push_constant) uniform Push
{
    float number; // this one's, from 1
} push;

layout(location = 0) out vec4 outAverage;

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    vec4 here = texelFetch(now, at, 0);
    // (one bad pixel would stay in it for good)
    if (any(isnan(here)) || any(isinf(here)))
        here = vec4(0.0);
    here = clamp(here, vec4(0.0), vec4(256.0));
    outAverage = push.number > 1.5 ? mix(texelFetch(before, at, 0), here, 1.0 / push.number) : here;
}
