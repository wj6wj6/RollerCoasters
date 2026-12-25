#version 450
// Made by SeaGlsl::port() (src/Render/Common/SeaGlsl.cpp) from OpenGL's GLSL for
// PostEffects: do not edit. Change the GLSL there, then run
// SeaParityCheck --write-shaders and scripts/check.ps1 -Stage shaders.
layout(set = 0, binding = 0, std140) uniform SeaData
{
    vec2 uSunUV;
    float uAspect;
};
layout(set = 0, binding = 1) uniform sampler2D uDepth;
layout(set = 0, binding = 2) uniform sampler2D uScene;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 glFragColor;


// Sky: nothing drawn there, the depth still the cleared 1 (or a bit or two
// short of it; the camera's near plane decides what any lower limit means:
// 0.99999 was 2300 units out for the Fly camera, and the sea past that, its
// glint too, was taken for sky).
float skyAt(vec2 uv)
{
    return texture(uDepth, uv).r >= 0.9999999 ? 1.0 : 0.0;
}

void main()
{
    const int steps = 48;
    vec2 delta = (uSunUV - vUv) / float(steps);
    // (each pixel starts a little way along with IGN jitter, so shafts are soft)
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec2 uv = vUv + delta * jitter;
    float light = 0.0;
    float decay = 1.0;
    for (int i = 0; i < steps; ++i) {
        uv += delta;
        if (uv.x > 0.0 && uv.x < 1.0 && uv.y > 0.0 && uv.y < 1.0) {
            float sky = skyAt(uv);
            vec3 s = texture(uScene, uv).rgb;
            float lum = min(dot(s, vec3(0.2126, 0.7152, 0.0722)), 4.0);
            vec2 d = (uv - uSunUV) * vec2(uAspect, 1.0);
            // (sky well away from the sun counts too: every gap in a
            // canopy then sends its own soft shaft, not only the one the
            // sun shows through)
            light += sky * lum * exp(-dot(d, d) * 3.0) * decay;
        }
        decay *= 0.975; // (long enough for shafts through the trees to reach the ground)
    }
    // How open the sky round the sun is: shafts show where something hides
    // part of it (leaves, a ridge); with the sun in plain view over the sea
    // the whole bright sky round it summed into one milky veil over
    // everything looking towards a low sun.
    // (six round each of two rings, the outer turned half a step; the
    // step was a third of a turn, which took three points twice over)
    float open = 0.0;
    for (int k = 0; k < 12; ++k) {
        float a = float(k) * 1.0471976 + (k < 6 ? 0.0 : 0.5235988);
        float r = k < 6 ? 0.035 : 0.09;
        vec2 o = uSunUV + vec2(cos(a) / uAspect, sin(a)) * r;
        open += skyAt(clamp(o, 0.001, 0.999));
    }
    // (and over the land and sea under an open sky, an eighth of that
    // again: the veil turned the dark sea round the sun's path a muddy,
    // milky brown, and there is nothing there for a shaft to come through)
    float hereSky = skyAt(vUv);
    light *= mix(1.0, mix(0.03, 0.25, hereSky), smoothstep(0.55, 0.95, open / 12.0));
    glFragColor = vec4(vec3(light / float(steps)), 1.0);
}
