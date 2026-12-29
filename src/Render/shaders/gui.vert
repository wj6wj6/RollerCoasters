// The interface's vertex shader for Vulkan (VulkanGui.cpp), compiled to
// SPIR-V into SpirV.h by `pwsh scripts/check.ps1 -Stage shaders`.
// GuiGl.cpp has the same shader in OpenGL's GLSL 1.20, to compare.
#version 450

// ui::Vertex, as the pipeline's vertex input describes it
layout(location = 0) in vec2 inPosition; // window pixels, y down
layout(location = 1) in vec2 inAtlas;    // 0..1 in the atlas
layout(location = 2) in vec4 inColor;    // 0..255 bytes read as 0..1
layout(location = 3) in float inDepth;   // 0 before everything, 1 the far end

// Gui::projection made ready for Vulkan, pushed with each draw
layout(push_constant) uniform Push
{
    mat4 projection;
} push;

layout(location = 0) out vec2 atlas;
layout(location = 1) out vec4 color;

void main()
{
    atlas = inAtlas;
    color = inColor;
    gl_Position = push.projection * vec4(inPosition, 0.0, 1.0);
    gl_Position.z = inDepth; // (w is 1)
}
