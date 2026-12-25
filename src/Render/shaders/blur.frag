#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    vec2 uStep;
};
layout(set = 0, binding = 1) uniform sampler2D uSrc;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

void main()
{
    vec3 c = texture(uSrc, vUv).rgb * 0.227027;
    c += (texture(uSrc, vUv + uStep).rgb + texture(uSrc, vUv - uStep).rgb) * 0.1945946;
    c += (texture(uSrc, vUv + uStep * 2.0).rgb + texture(uSrc, vUv - uStep * 2.0).rgb) * 0.1216216;
    c += (texture(uSrc, vUv + uStep * 3.0).rgb + texture(uSrc, vUv - uStep * 3.0).rgb) * 0.054054;
    c += (texture(uSrc, vUv + uStep * 4.0).rgb + texture(uSrc, vUv - uStep * 4.0).rgb) * 0.016216;
    glFragColor = vec4(c, 1.0);
}
