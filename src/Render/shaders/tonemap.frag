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
    float uEntry;
    int uEraOn;
    vec4 uEra;
    int uWakeOn;
    float uWakeSky;
    vec4 uWake[4];
    vec4 uWakeRim[4];
    vec4 uWakeArea;
    mat4 uInvViewProj;
};
layout(set = 0, binding = 1) uniform sampler2D uScene;
layout(set = 0, binding = 2) uniform sampler2D uBloom;
layout(set = 0, binding = 3) uniform sampler2D uRays;
layout(set = 0, binding = 4) uniform sampler2D uWakeMap;
layout(set = 0, binding = 5) uniform sampler2D uDepth;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;

// ADR 0045: a map that sleeps in grey but for the circles woken on it (x, z,
// radius, how soft the edge is), each with a rim of light (its colour, and
// how strong), and for what has been woken before (uWakeMap, over a square:
// its middle, 1 / its side, whether there is one); uWakeOn 0 in every other
// world.

// Narkowicz's fit of the ACES filmic curve. (AgX was tried in this PR: it
// greyed the sea and the shallows into a milky haze, so ACES stays.)
vec3 aces(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void glMain()
{
    vec2 uv = vUv;
    if (uEntry > 0.0 && uEntry < 1.0) {
        // A curved meniscus refracts the scene most at the moving waterline.
        // Align the bloom and shafts with the same rays. No extra scene samples.
        float x = vUv.x - 0.5;
        float phase = 14.0 * x + 5.0 * uEntry;
        float edge = 1.5 * smoothstep(0.0, 0.72, uEntry) - 0.25
                   + 0.085 * x * x + 0.022 * sin(phase) + 0.009 * sin(phase * 2.7);
        float h = vUv.y - edge;
        float film = smoothstep(0.0, 0.18, uEntry) * (1.0 - smoothstep(0.55, 1.0, uEntry));
        float bend = film * exp(-38.0 * h * h);
        uv += bend * vec2(0.003 * cos(phase), 0.018 - 0.09 * h);
        uv -= (vUv - 0.5) * (0.016 * film * (1.0 - smoothstep(-0.12, 0.12, h)));
        uv = clamp(uv, 0.0, 1.0);
    }
    vec3 c = texture(uScene, uv).rgb;
    if (uBloomOn != 0)
        c += texture(uBloom, uv).rgb * 0.25;
    // the god rays, on their own (no colour: none, and not read: the
    // picture of them is only drawn when they are)
    if (dot(uRayColor, uRayColor) > 0.0)
        c += texture(uRays, uv).r * uRayColor;
    c = aces(c * uExposure);
    c = pow(c, vec3(1.0 / 2.2));
    c = clamp(mix(vec3(dot(c, vec3(0.2126, 0.7152, 0.0722))), c, uVibrance), 0.0, 1.0);
    if (uEraOn != 0) {
        // Preserve local colour. Cool, diffuse light gives way to warm
        // highlights as towns return. Keep the underwater grade separate.
        vec3 lit = c * mix(vec3(0.90, 0.96, 1.01), vec3(1.055, 1.015, 0.955), uEra.x);
        lit = mix(lit, vec3(0.62, 0.70, 0.77), uEra.y);
        lit += vec3(0.005, 0.065, 0.045) * uEra.z * (1.0 - c);
        c = mix(lit, c, uUnder);
    } else if (uWakeOn != 0) {
        float depth = texture(uDepth, uv).r;
        float awake = uWakeSky;
        vec3 rim = vec3(0.0);
        if (depth < 1.0) {
            // (the land and the sea do not wake by the sky, but at the end)
            awake = smoothstep(0.92, 1.0, awake);
            vec4 at = uInvViewProj * vec4(vec3(uv, depth) * 2.0 - 1.0, 1.0);
            at.xyz /= at.w;
            vec2 on = (at.xz - uWakeArea.xy) * uWakeArea.z + 0.5;
            if (uWakeArea.w > 0.0 && all(greaterThan(on, vec2(0.0))) && all(lessThan(on, vec2(1.0))))
                awake = max(awake, texture(uWakeMap, on).r);
            for (int i = 0; i < 4; ++i) {
                float away = distance(at.xz, uWake[i].xy);
                float edge = uWake[i].z - away;
                awake = max(awake, smoothstep(0.0, uWake[i].w, edge));
                float band = edge / 9.0 - 1.0;
                rim += uWakeRim[i].rgb * (uWakeRim[i].a * exp(-band * band));
            }
        }
        // Asleep: grey with a little of the night's blue, and dim; what
        // shines by itself still does.
        float grey = dot(c, vec3(0.2126, 0.7152, 0.0722));
        vec3 asleep = mix(vec3(grey), c, 0.16) * vec3(0.74, 0.84, 1.02) + vec3(0.012, 0.018, 0.030);
        awake = max(awake, smoothstep(0.80, 1.0, grey) * 0.8);
        c = clamp(mix(asleep, c, awake) + rim, 0.0, 1.0);
    }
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
    if (uEraOn != 0)
        c *= 1.0 - uEra.w;
    glFragColor = vec4(c, 1.0);
}

// the scene's depth for what is drawn over the picture
void main()
{
    glMain();
    gl_FragDepth = texture(uDepth, vUv).r;
}
