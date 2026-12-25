/************************************************************************
     File:        MaterialLighting.h

     Comment:     GLSL shared by OpenGL's lighting shader (AdvancedLighting)
                  and Vulkan's (src/Render/shaders/sun.frag, which carries it as
                  it is: SunParityCheck checks it does), so a special
                  material (Materials.h) catches the light the same way in
                  both.

                  * materialMask(): which texels of a tagged texture are
                    the material (an ore's flecks, not the stone round
                    them).
                  * ggxSpecular(): the microfacet (GGX) highlight of a
                    light, as sharp as the surface is smooth.
                  * thinFilm(): a thin film's colours (iridescence).
                  * glint(): the glints of a sparkling surface, one facet
                    a texel.

                  Its one hash has no sin() (Dave Hoskins' hash, its last
                  fract() folded, as SeaGlsl's hash3): sin() of a large
                  number differs from driver to driver. Vulkan's copy has
                  its p3 `precise` (SeaGlsl::precise()), as the sea's.

                  Pasted into the fragment shader after "#version 120".

*************************************************************************/
#pragma once

const char *const kMaterialLightingGlsl = R"GLSL(
// Which texels of a tagged texture are the material (Materials::Mask):
// all, the colourful flecks, the bright ones or the grey ones.
float materialMask(int mode, vec3 texel)
{
    if (mode == 0)
        return 1.0;
    float hi = max(texel.r, max(texel.g, texel.b));
    float sat = (hi - min(texel.r, min(texel.g, texel.b))) / max(hi, 0.001);
    if (mode == 1)
        return smoothstep(0.16, 0.3, sat);
    if (mode == 2)
        return smoothstep(0.6, 0.78, dot(texel, vec3(0.2126, 0.7152, 0.0722)));
    return 1.0 - smoothstep(0.15, 0.3, sat);
}

// Microfacet (GGX) highlight of a light from l, as Lambert's albedo * n.l
// is the diffuse light here (so times pi).
vec3 ggxSpecular(vec3 n, vec3 l, vec3 v, float rough, vec3 F0)
{
    float ndl = max(dot(n, l), 0.0);
    float ndv = clamp(dot(n, v), 0.001, 1.0);
    // (l + v is nought looking straight into the light from behind a
    // two-sided face: normalize() would give NaN, which bloom spreads)
    vec3 lv = l + v;
    if (ndl <= 0.0 || dot(lv, lv) < 1e-8)
        return vec3(0.0);
    vec3 h = lv / sqrt(dot(lv, lv));
    float ndh = max(dot(n, h), 0.0);
    float a = max(rough * rough, 0.0025);
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159 * d * d);
    float k = a * 0.5;
    float G = ndv / (ndv * (1.0 - k) + k) * ndl / (ndl * (1.0 - k) + k);
    // (clamped: a dot of unit vectors can come out a hair over 1, and pow()
    // of a negative number is NaN)
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - clamp(dot(h, v), 0.0, 1.0), 5.0);
    // capped: a near mirror would put out thousands of times the sun
    return min(D * G * F / (4.0 * ndv) * 3.14159, vec3(40.0));
}

// A thin film's colours (iridescence): they shift with the angle.
vec3 thinFilm(float ndv)
{
    return 0.5 + 0.5 * cos(6.2832 * (vec3(0.0, 0.33, 0.67) + ndv * 1.6 + 0.2));
}

// Glints (sparkle): a few texels are tiny facets turned their own way;
// one flashes when it mirrors the light to the eye. Returns how bright,
// and in hue a colour of its own (a gem's fire).
float glint(vec3 p, vec3 n, vec3 l, vec3 v, float sparkle, out vec3 hue)
{
    // one facet a texel (32 to a 2.5 unit block), from just inside the face
    vec3 cell = floor((p - n * 0.02) * 12.8);
    // three numbers in [0, 1) for it (Hoskins' hash33, folded)
    vec3 p3 = fract(cell * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    vec3 r = abs(fract((p3.xxy + p3.yxx) * p3.zyx) * 2.0 - 1.0);
    hue = 0.5 + 0.5 * cos(6.2832 * (r.y + vec3(0.0, 0.33, 0.67)));
    vec3 lv = l + v;
    float ndl = max(dot(n, l), 0.0);
    if (sparkle <= 0.0 || ndl <= 0.0 || dot(lv, lv) < 1e-8 || r.z > 0.15 + 0.35 * sparkle)
        return 0.0;
    vec3 facet = normalize(n + (r - 0.5) * 0.8);
    return pow(max(dot(facet, lv / sqrt(dot(lv, lv))), 0.0), 900.0) * ndl;
}
)GLSL";
