#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    mat4 uInvProj;
    vec2 uStep;
};
layout(set = 0, binding = 1) uniform sampler2D uSrc;
layout(set = 0, binding = 2) uniform sampler2D uDepth;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;


float linearDepth(vec2 uv)
{
    float d = texture(uDepth, uv).r;
    if (d >= 1.0)
        return 2000.0;
    vec4 p = uInvProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return -p.z / p.w;
}

void main()
{
    float z0 = linearDepth(vUv);
    float sigmaZ = max(abs(z0) * 0.08, 2.0);
    vec3 sum = texture(uSrc, vUv).rgb * 0.227027;
    float wSum = 0.227027;
    for (int i = 1; i <= 4; ++i) {
        float fi = float(i);
        float gw = i == 1 ? 0.1945946 : (i == 2 ? 0.1216216 : (i == 3 ? 0.054054 : 0.016216));
        vec2 off = uStep * fi;
        vec2 uvP = vUv + off;
        vec2 uvN = vUv - off;
        float wP = gw * exp(-abs(linearDepth(uvP) - z0) / sigmaZ);
        float wN = gw * exp(-abs(linearDepth(uvN) - z0) / sigmaZ);
        sum += texture(uSrc, uvP).rgb * wP + texture(uSrc, uvN).rgb * wN;
        wSum += wP + wN;
    }
    glFragColor = vec4(sum / max(wSum, 0.0001), 1.0);
}
