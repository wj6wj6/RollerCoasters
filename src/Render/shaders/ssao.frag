#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    mat4 uProj;
    mat4 uInvProj;
    vec2 uTexel;
    float uRadius;
    int uSamples;
};
layout(set = 0, binding = 1) uniform sampler2D uDepth;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

float hash2(vec2 p)
{
    precise vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}
float hash3(vec3 p)
{
    precise vec3 p3 = fract(p * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return abs(fract((p3.x + p3.y) * p3.z) * 2.0 - 1.0);
}
float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1.0, 0.0)), u.x),
               mix(hash2(i + vec2(0.0, 1.0)), hash2(i + vec2(1.0, 1.0)), u.x), u.y);
}
float fbm(vec2 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 5; ++i) {
        v += a * noise(p);
        p = p * 2.03 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}


vec3 unproject(vec2 uv, float d)
{
    vec4 p = uInvProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
}
vec3 viewPos(vec2 uv)
{
    return unproject(uv, texture(uDepth, uv).r);
}

// Comparisons use window depth (smaller is closer), so this works for the
// perspective cameras and for the top view's flipped orthographic camera.
void main()
{
    // A half size pixel's middle lies on the edge between two of the depth
    // picture's texels, and which of them GL_NEAREST picks then is left to
    // the rounding of each card: a quarter of this picture's texel over, it
    // is the middle of one of them (else the leaves' occlusion differs
    // card to card in blotches).
    vec2 uv = vUv + uTexel * 0.25;
    float d = texture(uDepth, uv).r;
    if (d >= 1.0) {
        glFragColor = vec4(1.0);
        return;
    }
    vec3 P = viewPos(uv);
    vec3 toCamera = normalize(unproject(uv, d - 0.001) - P);

    // Normal from the neighbour on whichever side is closer (keeps edges crisp).
    vec3 px = viewPos(uv + vec2(uTexel.x, 0.0)) - P;
    vec3 nx = P - viewPos(uv - vec2(uTexel.x, 0.0));
    vec3 py = viewPos(uv + vec2(0.0, uTexel.y)) - P;
    vec3 ny = P - viewPos(uv - vec2(0.0, uTexel.y));
    vec3 dx = abs(px.z) < abs(nx.z) ? px : nx;
    vec3 dy = abs(py.z) < abs(ny.z) ? py : ny;
    vec3 N = normalize(cross(dx, dy));
    if (dot(N, toCamera) < 0.0)
        N = -N;

    // Probe the points in the hemisphere above the surface and count how
    // many end up behind other geometry; IGN rotation keeps half-res AO clean.
    // (a constant loop bound, left early, for drivers that want one; no
    // clamp() on ints in GLSL 1.20)
    const int kMostSamples = 24;
    int samples = uSamples < 1 ? 1 : (uSamples > kMostSamples ? kMostSamples : uSamples);
    float n = float(samples);
    float rnd = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) *
                6.2831853;
    float occlusion = 0.0;
    for (int i = 0; i < kMostSamples; ++i) {
        if (i >= samples)
            break;
        float fi = float(i);
        float z = 1.0 - (fi + 0.5) / (n * 0.5);
        float r = sqrt(max(1.0 - z * z, 0.0));
        float a = fi * 2.39996 + rnd;
        vec3 dir = vec3(r * cos(a), r * sin(a), z);
        if (dot(dir, N) < 0.0)
            dir = -dir;
        float scale = mix(0.15, 1.0, (fi + 1.0) / n);
        vec3 S = P + dir * (uRadius * scale * scale) + N * 0.02;
        vec4 c = uProj * vec4(S, 1.0);
        vec3 ndc = c.xyz / c.w;
        vec2 suv = ndc.xy * 0.5 + 0.5;
        if (suv.x < 0.0 || suv.x > 1.0 || suv.y < 0.0 || suv.y > 1.0)
            continue;
        float sampleDepth = ndc.z * 0.5 + 0.5;
        float sceneDepth = texture(uDepth, suv).r;
        float range = smoothstep(0.0, 1.0, uRadius / max(length(unproject(suv, sceneDepth) - P), 0.0001));
        occlusion += (sceneDepth < sampleDepth - 0.00002 ? 1.0 : 0.0) * range;
    }
    float ao = 1.0 - occlusion / n;
    glFragColor = vec4(ao, ao, ao, 1.0);
}
