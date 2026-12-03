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
                  a    negative, -(1 + sky + roughness): sky the sky light
                       there in sixteenths (0..15, how open it is), and
                       the roughness (0..0.98) in the fraction.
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
// it mirrors is taken as grey as far as the metal (tint) is coloured. Gold
// times the blue sky is grey-green, and gold read olive from afar; a grey
// metal (steel, iron) still mirrors the sky's blue.
vec3 materialMirrored(vec3 seen, vec3 tint)
{
    float hi = max(tint.r, max(tint.g, tint.b));
    float lo = min(tint.r, min(tint.g, tint.b));
    float coloured = clamp((hi - lo) / max(hi, 0.0001) * 2.0, 0.0, 0.85);
    return mix(seen, vec3(dot(seen, vec3(0.2126, 0.7152, 0.0722))), coloured);
}

// The second target's alpha, and back.
float materialPack(float skyLight, float rough)
{
    return -(1.0 + floor(clamp(skyLight, 0.0, 1.0) * 15.0 + 0.5) + clamp(rough, 0.0, 0.98));
}
bool materialUnpack(float a, out float skyLight, out float rough)
{
    if (a > -0.5)
        return false;
    float v = -a - 1.0;
    skyLight = floor(v + 0.01) / 15.0;
    rough = clamp(v - floor(v + 0.01), 0.0, 1.0);
    return true;
}
)GLSL";
