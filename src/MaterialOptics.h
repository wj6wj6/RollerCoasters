/************************************************************************
     File:        MaterialOptics.h

     Comment:     GLSL shared by the light shader (AdvancedLighting) and
                  the traced material reflections (PostEffects): the sky a
                  special material (Materials.h) mirrors, and how the
                  light shader hands the post pass what it needs.

                  The light shader writes into the scene's second colour
                  target, where a surface is made of a material:
                  rgb  how much of the reflection reaches the eye (Fresnel,
                       in the metal's colour, already faded by the fog)
                  a    negative, -(1 + sky + 16 coloured + roughness): sky
                       the sky light there in fifteenths (0..15, how open
                       it is), coloured how far what it mirrors is greyed
                       (materialMirrored(), in 3 steps: 0, a half, all),
                       and the roughness (0..0.98) in the fraction (to
                       about 1/32 at the most: a half float's precision).
                  Anything else (0, or what other drawing leaves, which is
                  never negative: the water drawn over a material writes
                  alpha 1 there) is no material: nothing is added there.

                  Paste kSkyHorizonGlsl (SkyHorizon.h) before it.

*************************************************************************/
#pragma once

const char *const kMaterialOpticsGlsl = R"GLSL(
// The sky a surface mirrors along R (world space, unit length): the sky's
// gradient and the glow round the sun above the horizon, the dim ground
// below it. A rough surface blurs it all towards what it sees all round
// (ambient), as a matte metal shows only a soft gradient.
vec3 materialSky(vec3 R, float rough, vec3 zenith, vec3 horizon, vec3 sunDir, vec3 sunColor,
                 float dusk, vec3 ambient, vec3 ground)
{
    vec3 hz = horizonSky(R, horizon, sunDir, sunColor, dusk);
    vec3 sky = skyGradient(hz, zenith, sqrt(clamp(R.y, 0.0, 1.0)), dusk) +
               sunGlow(R, sunDir, sunColor, dusk) * 0.5;
    // a little paler than the sky drawn: the clouds and the haze in it
    // (gold that mirrored the plain blue turned olive)
    sky = mix(sky, vec3(dot(sky, vec3(0.2126, 0.7152, 0.0722))), 0.35);
    vec3 c = mix(ground, sky, smoothstep(-0.15, 0.05, R.y));
    return mix(c, ambient, smoothstep(0.3, 0.95, rough));
}

// What a surface mirrors below the horizon: the land and the sea round it,
// lit by the sky and the sun (their colour is not known here, so a sunlit
// grey: gold mirroring only the blue sky turned green).
vec3 materialGround(vec3 horizon, vec3 groundAmbient, vec3 sunColor)
{
    return horizon * 0.25 + groundAmbient * 0.5 + sunColor * 0.12;
}

// What a coloured metal (gold) mirrors, seen in its own colour: the world
// it mirrors is taken as grey as far as the metal is coloured. Gold times
// the blue sky is grey-green, and gold read olive from afar; a grey metal
// (steel, iron) still mirrors the sky's blue. F0 is the metal's colour at
// head-on, before any thin film (whose colours are to stay).
float materialColoured(vec3 F0)
{
    float hi = max(F0.r, max(F0.g, F0.b));
    float lo = min(F0.r, min(F0.g, F0.b));
    return clamp((hi - lo) / max(hi, 0.0001) * 2.0, 0.0, 0.85);
}
vec3 materialMirrored(vec3 seen, float coloured)
{
    return mix(seen, vec3(dot(seen, vec3(0.2126, 0.7152, 0.0722))), coloured);
}

// The second target's alpha, and back.
float materialPack(float skyLight, float rough, float coloured)
{
    float steps = floor(clamp(coloured / 0.85, 0.0, 1.0) * 2.0 + 0.5);
    return -(1.0 + floor(clamp(skyLight, 0.0, 1.0) * 15.0 + 0.5) + 16.0 * steps +
             clamp(rough, 0.0, 0.98));
}
bool materialUnpack(float a, out float skyLight, out float rough, out float coloured)
{
    if (a > -0.5)
        return false;
    float v = -a - 1.0;
    float whole = floor(v + 0.01);
    float steps = floor(whole / 16.0 + 0.01);
    skyLight = (whole - 16.0 * steps) / 15.0;
    coloured = steps * 0.5 * 0.85;
    rough = clamp(v - whole, 0.0, 1.0);
    return true;
}
)GLSL";
