// The track's and the train's fragment shader for Vulkan; see models.vert.
#version 450

// this draw's picture (descriptor set 1, binding 0): set 0 is the frame's
layout(set = 1, binding = 0) uniform sampler2D picture;

layout(push_constant) uniform Part
{
    mat4 model;
    vec4 colour;
    vec4 options; // .x: 1 for a see-through layer
} part;

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 shade;

layout(location = 0) out vec4 outColor;

void main()
{
    vec4 c = texture(picture, uv) * shade; // GL_MODULATE
    // the skins' outer layer (hair, sleeves): OpenGL's alpha test, which
    // TrainModel turns on for those parts alone
    if (part.options.x > 0.5 && c.a <= 0.5)
        discard;
    outColor = c;
}
