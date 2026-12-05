// The interface's fragment shader for Vulkan; see gui.vert.
#version 450

// the atlas, nearest filtering (descriptor set 0, binding 0)
layout(set = 0, binding = 0) uniform sampler2D atlasTexture;

layout(location = 0) in vec2 atlas;
layout(location = 1) in vec4 color;

layout(location = 0) out vec4 outColor;

void main()
{
    // the texel tinted by the vertex colour: OpenGL's GL_MODULATE
    outColor = texture(atlasTexture, atlas) * color;
}
