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
};
layout(set = 0, binding = 1) uniform sampler2D uScene;
layout(set = 0, binding = 2) uniform sampler2D uBloom;
layout(set = 0, binding = 3) uniform sampler2D uRays;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;


// Narkowicz's fit of the ACES filmic curve. (AgX was tried in this PR: it
// greyed the sea and the shallows into a milky haze, so ACES stays.)
vec3 aces(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main()
{
    vec3 c = texture(uScene, vUv).rgb;
    if (uBloomOn != 0) {
        c += texture(uBloom, vUv).rgb * 0.25;
        c += texture(uRays, vUv).r * uRayColor;
    }
    c = aces(c * uExposure);
    c = pow(c, vec3(1.0 / 2.2));
    c = clamp(mix(vec3(dot(c, vec3(0.2126, 0.7152, 0.0722))), c, uVibrance), 0.0, 1.0);
    // A gentle grade, as the shader packs that look natural do: a green
    // that reads as neon (grass and leaves in the sun) is taken a little
    // towards olive and grey, and the turquoise of the shallows a little
    // greyer, so no colour shouts over the rest.
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float neon = clamp((c.g - max(c.r, c.b)) * 2.5, 0.0, 1.0);
    c = mix(c, vec3(lum) + (c - vec3(lum)) * 0.62 + vec3(0.03, 0.0, -0.025), neon * 0.8);
    float teal = clamp((min(c.g, c.b) - c.r) * 2.0, 0.0, 1.0);
    c = mix(c, vec3(lum) + (c - vec3(lum)) * 0.85, teal * 0.45);
    c = clamp(c, 0.0, 1.0);
    vec2 q = vUv - 0.5;
    c *= 1.0 - dot(q, q) * 0.35;
    // Subtle 8-bit IGN dithering to eliminate banding in smooth sky gradients.
    float dither = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    c = clamp(c + (dither - 0.5) / 255.0, 0.0, 1.0);
    glFragColor = vec4(c, 1.0);
}
