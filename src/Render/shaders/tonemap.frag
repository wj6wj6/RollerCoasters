#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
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
    if (uBloomOn != 0)
        c += texture(uBloom, vUv).rgb * 0.25;
    // the god rays, on their own (no colour: none, and not read: the
    // picture of them is only drawn when they are)
    if (dot(uRayColor, uRayColor) > 0.0)
        c += texture(uRays, vUv).r * uRayColor;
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
    c = mix(c, vec3(lum) + (c - vec3(lum)) * 0.85, teal * 0.45 * (1.0 - uUnder));
    c = clamp(c, 0.0, 1.0);
    vec2 q = vUv - 0.5;
    float vignette = 1.0 - dot(q, q) * 0.35;
    if (uUnder > 0.0) {
        // Under water, a grade like an underwater photograph's: the
        // shadows sink into a deep ink blue, the light parts lean a little
        // warm (sunlit sand, beams), the turquoise keeps its colour, and
        // the edges of the picture fall away into the depths so the eye
        // goes to the lit middle.
        lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
        vec3 shadowTone = vec3(0.00, 0.025, 0.07);
        vec3 lightTone = vec3(0.02, 0.03, 0.0);
        c = c + shadowTone * (1.0 - smoothstep(0.0, 0.35, lum)) * uUnder +
            lightTone * smoothstep(0.45, 1.0, lum) * uUnder;
        // a soft S-curve on the brightness: deeper blacks, the same whites
        // (on each channel it sank the weakest, under water the red, and
        // the morning's sea bed went a cold grey cyan)
        float lumC = clamp(dot(c, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
        c *= mix(1.0, lumC * (3.0 - 2.0 * lumC), 0.35 * uUnder);
        float edge = dot(q * vec2(1.1, 1.0), q * vec2(1.1, 1.0));
        vignette = mix(vignette, 1.0 - smoothstep(0.06, 0.5, edge) * 0.38, uUnder);
    }
    // (PostEffects' kStyleFragment takes this vignette off and puts it back:
    // its vignetteAt() must stay the same as this)
    c *= vignette;
    // Subtle 8-bit IGN dithering to eliminate banding in smooth sky gradients.
    float dither = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    c = clamp(c + (dither - 0.5) / 255.0, 0.0, 1.0);
    glFragColor = vec4(c, 1.0);
}
