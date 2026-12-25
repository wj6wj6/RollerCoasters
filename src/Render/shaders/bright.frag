#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    vec2 uTexel;
};
layout(set = 0, binding = 1) uniform sampler2D uScene;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

void main()
{
    vec3 c = texture(uScene, vUv + vec2(-0.5, -0.5) * uTexel).rgb +
             texture(uScene, vUv + vec2(0.5, -0.5) * uTexel).rgb +
             texture(uScene, vUv + vec2(-0.5, 0.5) * uTexel).rgb +
             texture(uScene, vUv + vec2(0.5, 0.5) * uTexel).rgb;
    c = min(c * 0.25, vec3(40.0));
    // Soft quadratic knee from 0.90 up to the threshold of 1.08, so white sea
    // foam (< 0.85) never blooms while the sun, water glints and lanterns
    // bloom smoothly.
    float l = max(c.r, max(c.g, c.b));
    float threshold = 1.08;
    float knee = 0.18;
    float soft = clamp(l - threshold + knee, 0.0, 2.0 * knee);
    float contrib = max(l - threshold, soft * soft / (4.0 * knee + 0.0001));
    glFragColor = vec4(c * (contrib / max(l, 0.0001)), 1.0);
}
