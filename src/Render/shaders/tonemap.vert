#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(location = 0) in vec4 glVertex;
layout(location = 0) out vec2 vUv;

void glMain()
{
    vUv = glVertex.xy * 0.5 + 0.5;
    gl_Position = vec4(glVertex.xy, 0.0, 1.0);
}

// Vulkan's y runs down the window
void main()
{
    glMain();
    gl_Position.y = -gl_Position.y;
}
