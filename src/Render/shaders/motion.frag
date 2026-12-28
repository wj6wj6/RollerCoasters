#version 450
// The offscreen HDR and depth textures both have row zero at NDC -1.
// Previous and current clip transforms carry the SAME subpixel shift.
// Thus their difference excludes jitter, even for a still camera.
layout(binding = 0) uniform sampler2D sceneDepth;
layout(push_constant) uniform Motion { mat4 previousFromCurrent; mat4 skyFromCurrent; };
layout(location = 0) out vec2 velocity;
void main()
{
    vec2 pixels = textureSize(sceneDepth, 0);
    vec2 uv = gl_FragCoord.xy / pixels;
    float z = texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    vec4 p = vec4(uv * 2.0 - 1.0, z, 1.0);
    vec4 old = z == 1.0 ? skyFromCurrent * p : previousFromCurrent * p;
    velocity = old.w > 0.00001 ? (old.xy / old.w - p.xy) * 0.5 * pixels : vec2(0.0);
}
