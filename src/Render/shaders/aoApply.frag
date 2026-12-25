#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    vec2 uTexel;
    float uStrength;
};
layout(set = 0, binding = 1) uniform sampler2D uAO;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

void main()
{
    float s = texture(uAO, vUv).r * 0.5 +
              (texture(uAO, vUv + vec2(uTexel.x, 0.0) * 0.5).r +
               texture(uAO, vUv - vec2(uTexel.x, 0.0) * 0.5).r +
               texture(uAO, vUv + vec2(0.0, uTexel.y) * 0.5).r +
               texture(uAO, vUv - vec2(0.0, uTexel.y) * 0.5).r) * 0.125;
    float ao = mix(1.0, s, uStrength);
    glFragColor = vec4(ao, ao, ao, 1.0);
}
