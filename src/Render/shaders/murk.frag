#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    mat4 uInvProj;
    vec4 uWorldY;
    float uWaterLevel;
    vec2 uTexel;
};
layout(set = 0, binding = 1) uniform sampler2D uSrc;
layout(set = 0, binding = 2) uniform sampler2D uDepth;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

void main()
{
    // (the texel's centre sits two pixels in from its block's corner, on a
    // whole number the rounding of 1/width could push either way; half a
    // pixel less floors to the block's corner, and never below 0 when the
    // width is not a multiple of 4)
    vec2 corner = floor(vUv / uTexel - 1.5);
    vec3 c = vec3(0.0);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            vec2 uv = (corner + vec2(float(i), float(j)) + 0.5) * uTexel;
            vec4 p = uInvProj * vec4(vec3(uv, texture(uDepth, uv).r) * 2.0 - 1.0, 1.0);
            float y = dot(uWorldY, vec4(p.xyz / p.w, 1.0));
            c += texture(uSrc, uv).rgb * step(y, uWaterLevel);
        }
    glFragColor = vec4(c / 16.0, 1.0);
}
