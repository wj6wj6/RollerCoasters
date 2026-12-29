// The blocks drawn into a shadow map (VulkanTerrain::recordShadow): their
// depth as the sun sees them, nothing else. The leaves' holes are cut out
// (shadowBlocks.frag), as OpenGL's alpha test cuts them out of its maps.
#version 450

layout(location = 0) in vec3 position; // world units
layout(location = 1) in vec2 atlas;
layout(location = 3) in vec4 color;    // its alpha counts towards the cut-out

// world to the shadow map's clip space (VulkanSun::ShadowPass::clip)
layout(push_constant) uniform Light
{
    mat4 clip;
    vec4 tag; // .y: crossFade.glsl's pattern (only in the camera's own depth), or 0
} light;

layout(location = 0) out vec2 uv;
layout(location = 1) out float alpha;
layout(location = 2) flat out float pattern;

void main()
{
    gl_Position = light.clip * vec4(position, 1.0);
    uv = atlas;
    alpha = color.a;
    pattern = light.tag.y;
}
