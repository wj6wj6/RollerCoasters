#version 450
// Made by SeaGlsl::port() (src/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    int uBloomOn;
    vec3 uRayColor;
    float uExposure;
    float uVibrance;
    float uUnder;
};
layout(set = 0, binding = 1) uniform sampler2D uScene;
layout(set = 0, binding = 2) uniform sampler2D uBloom;
layout(set = 0, binding = 3) uniform sampler2D uRays;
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
