// The blocks' fragment shader for Vulkan; see blocks.vert.
#version 450

// this draw's texture (descriptor set 1, binding 0): set 0 is the frame's
layout(set = 1, binding = 0) uniform sampler2D blockTexture;

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 shade;
layout(location = 2) in vec3 glow; // the lamp's light (blocks.vert)

layout(location = 0) out vec4 outColor;

// Step 10e: built a second way for the see-through blocks (the glass, the
// water on land), which OpenGL's fixed pipeline draws with the alpha test
// off: blended by their alpha, nothing thrown away.
layout(constant_id = 0) const bool kSeeThrough = false;

void main()
{
    vec4 c = texture(blockTexture, uv) * vec4(shade.rgb + glow, shade.a); // GL_MODULATE
    // OpenGL's glAlphaFunc(GL_GREATER, 0.5): the leaves' and plants' holes.
    // Vulkan has no alpha test; the shader throws the fragment away itself.
    if (!kSeeThrough && c.a <= 0.5)
        discard;
    outColor = c;
}
