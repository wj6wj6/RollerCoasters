#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    mat4 glProjectionMatrix;
    mat4 glModelViewMatrix;
    vec3 uCamPos;
    float uTime;
    float uBox;
    float uPointScale;
    float uWaterLevel;
    int uMode;
    vec3 uColor;
};
layout(location = 0) in float vFade;
layout(location = 0) out vec4 glFragColor;

void main()
{
    if (uMode == 2) {
        glFragColor = vec4(uColor * vFade, 1.0);
        return;
    }
    vec2 c = vec2(gl_PointCoord.x, 1.0 - gl_PointCoord.y) * 2.0 - 1.0;
    float r2 = dot(c, c);
    if (r2 > 1.0)
        discard;
    float a = 1.0 - r2;
    if (uMode != 0) {
        // A thin bright rim and a highlight: a bubble.
        vec2 h = c + vec2(0.35, -0.35);
        a = smoothstep(0.45, 0.9, r2) * 0.9 + 0.8 * smoothstep(0.1, 0.0, dot(h, h));
    }
    glFragColor = vec4(uColor * a * vFade, 1.0);
}
