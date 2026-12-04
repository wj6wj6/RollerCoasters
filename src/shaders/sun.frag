// The sun's light for Vulkan, worked out at each pixel: the fragment shader of
// the blocks (blocksSun.vert) and of the track and the train (modelsSun.vert)
// when Lighting is Sun (VulkanSun.cpp). AdvancedLighting.cpp has OpenGL's, in
// GLSL 1.20, to compare; this is that shader without what later steps bring:
// rain and wet surfaces, under water, the headlight, HDR for the post effects.
#version 450

// this draw's picture (set 1, as blocks.frag and models.frag have it)
layout(set = 1, binding = 0) uniform sampler2D picture;

// The sun's data for this frame (VulkanSun::SunData, std140), set 2
layout(set = 2, binding = 0) uniform Sun
{
    mat4 fineMatrix;     // world to the fine shadow map's texture coordinates and depth
    mat4 farMatrix;      // ... the coarse one's, round it
    vec4 lightDirection; // towards the sun or the moon
    vec4 lightColour;
    vec4 skyAmbient;     // the light from the sky ...
    vec4 groundAmbient;  // ... and from the ground
    vec4 fogColour;      // linear; .w: the fog's density
    vec4 sunDirection;   // .w: how much it is dusk
    vec4 sunColour;      // zero while the sun is down; .w: daylight, 1 by day
    vec4 camera;         // where it is; .w: seconds
    vec4 fine;           // normal offset, depth bias, texel; .w: 1 if drawn this frame
    vec4 coarse;         // the same for the coarse map; .w: 1 if it is used
    vec4 blockLight;     // the colour crystals and sea lanterns cast
} sun;
// The two shadow maps, read with a comparison (VulkanSun's sampler):
// texture(map, vec3(uv, depth)) is 1 where depth <= the map's, else 0,
// blended between the four texels round uv.
layout(set = 2, binding = 1) uniform sampler2DShadow fineMap;
layout(set = 2, binding = 2) uniform sampler2DShadow farMap;

layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 colour;
// glow; sway, or warm light as minus that; crystal light; sky light
layout(location = 4) in vec4 extra;

layout(location = 0) out vec4 outColor;

// SkyHorizon.h's GLSL, as it is there (SunParityCheck checks it is):
// The golden-hour colour of the horizon looking along dir (only its x and
// z count): orange towards the sun, rose to violet away from it.
vec3 horizonWarm(vec3 dir, vec3 sunDir)
{
    vec2 d = dir.xz / max(length(dir.xz), 1e-4);
    vec2 s = sunDir.xz / max(length(sunDir.xz), 1e-4);
    float toward = dot(d, s) * 0.5 + 0.5;
    // (away from the sun a soft dusty rose, the Belt of Venus, not magenta)
    return mix(vec3(0.30, 0.16, 0.24), vec3(1.25, 0.40, 0.08), toward * toward);
}

// The sky between the horizon and the zenith, t from 0 at the horizon to 1
// overhead. At dusk the horizon is orange and the zenith a deep blue, and
// mixed straight across they made the whole middle of the sky magenta; the
// evening sky passes instead through a pale gold to a soft blue-grey, so the
// middle loses most of its colour as dusk deepens.
vec3 skyGradient(vec3 horizon, vec3 zenith, float t, float dusk)
{
    vec3 col = mix(horizon, zenith, t);
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float mid = 4.0 * t * (1.0 - t) * dusk;
    return mix(col, lum * mix(vec3(1.25, 1.0, 0.72), vec3(0.85, 0.92, 1.2), t), 0.75 * mid);
}

// The wide glow round the sun, stronger and warmer at dusk (sunColor is
// zero while the sun is down).
vec3 sunGlow(vec3 dir, vec3 sunDir, vec3 sunColor, float dusk)
{
    float cs = max(dot(dir, sunDir), 0.0);
    return sunColor * (pow(cs, 24.0) * (0.25 + 0.5 * dusk) + pow(cs, 4.0) * 0.3 * dusk);
}

// The sky right at the horizon looking along dir: what the fog over the
// water and the land fades into. horizon: the plain horizon colour (grey
// in the rain).
vec3 horizonSky(vec3 dir, vec3 horizon, vec3 sunDir, vec3 sunColor, float dusk)
{
    vec3 level = normalize(vec3(dir.x, 0.0, dir.z) + vec3(1e-4, 0.0, 0.0));
    return mix(horizon, horizonWarm(level, sunDir), dusk * 0.9) +
           sunGlow(level, sunDir, sunColor, dusk);
}
// END SkyHorizon.h

// Percentage closer filtering over a 12 tap spiral. Each tap is itself a
// hardware 2x2 comparison, so the edge comes out soft. edge: how near the
// edge of the map p lies (0.5 at it), 1 past its far plane.
float shadowIn(sampler2DShadow map, mat4 m, vec3 p, vec3 n, vec4 settings, int taps,
               out float edge)
{
    vec4 sc = m * vec4(p + n * settings.x, 1.0);
    vec3 c = sc.xyz / sc.w;
    edge = max(abs(c.x - 0.5), abs(c.y - 0.5));
    if (c.z >= 1.0)
    {
        edge = 1.0;
        return 1.0;
    }
    c.z -= settings.y;
    float lit = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        if (i >= taps)
            break;
        float a = float(i) * 2.39996;
        float r = sqrt((float(i) + 0.5) / float(taps)) * 1.8;
        vec2 o = vec2(cos(a), sin(a)) * (r * settings.z);
        lit += texture(map, vec3(c.xy + o, c.z));
    }
    return lit / float(taps);
}

// The fine map round the camera, and past its edge the coarse one, which
// fades out at its own edge; between them they blend, so no line shows
// where one hands over to the other.
float shadowAt(vec3 p, vec3 n)
{
    float edge;
    float fine = shadowIn(fineMap, sun.fineMatrix, p, n, sun.fine, 12, edge);
    float toCoarse = smoothstep(0.42, 0.5, edge);
    if (toCoarse <= 0.0)
        return fine;
    float coarse = 1.0;
    if (sun.coarse.w > 0.5)
    {
        float farEdge;
        coarse = shadowIn(farMap, sun.farMatrix, p, n, sun.coarse, 5, farEdge);
        coarse = mix(coarse, 1.0, smoothstep(0.44, 0.5, farEdge));
    }
    return mix(fine, coarse, toCoarse);
}

// Lit straight by the light (diffuse) plus its highlight, on a dry surface.
vec3 blinnPhong(vec3 albedo, vec3 n, vec3 l, vec3 v)
{
    float ndl = max(dot(n, l), 0.0);
    vec3 h = normalize(l + v);
    float spec = ndl > 0.0 ? pow(max(dot(n, h), 0.0), 48.0) * 0.3 : 0.0;
    return albedo * ndl + vec3(spec);
}

void main()
{
    vec3 n = normalize(worldNormal);
    vec4 texel = texture(picture, uv);
    if (texel.a < 0.5)
        discard; // cut-out plants, the skins' see-through layer
    // leaves and plants: their colour's alpha is one step under full
    bool foliage = colour.a > 0.99 && colour.a < 0.999;
    vec4 base = vec4(colour.rgb, foliage ? 1.0 : colour.a) * texel;
    vec3 albedo = pow(base.rgb, vec3(2.2)); // the picture's colours are gamma, light is linear

    float shadow = 1.0;
    if (sun.fine.w > 0.5)
        shadow = shadowAt(worldPosition, n);

    vec3 l = normalize(sun.lightDirection.xyz);
    vec3 light = sun.lightColour.rgb * shadow;
    // how open to the sky the surface is (its sky light) dims both
    vec3 skyAmbient = sun.skyAmbient.rgb * extra.w;
    vec3 groundAmbient = sun.groundAmbient.rgb * extra.w;

    vec3 v = normalize(sun.camera.xyz - worldPosition);
    vec3 ambient = mix(groundAmbient, skyAmbient, n.y * 0.5 + 0.5);
    vec3 color = albedo * ambient;
    color += blinnPhong(albedo, n, l, v) * light;
    if (foliage)
    {
        // Leaves and blades let the light through, mostly on the side away
        // from the sun and only where the sun itself reaches the leaf.
        float wrap = clamp((dot(n, l) + 0.5) / 1.5, 0.0, 1.0) - max(dot(n, l), 0.0);
        float away = n.y > 0.99 ? 0.5 : smoothstep(-0.2, 0.6, -dot(n, l));
        float through = pow(max(dot(-v, l), 0.0), 3.0) * smoothstep(0.3, 0.9, extra.w) *
                        mix(0.25, 1.0, away);
        vec3 sunThrough = sun.lightColour.rgb * mix(shadow, 1.0, 0.08);
        color += albedo * sunThrough * (wrap * 0.35 + through * 1.3) * vec3(1.0, 1.06, 0.62);
    }
    // Light sources look like ornaments by day and like lamps by night (and
    // in tunnels at any hour): what they cast shows by how dark it is where
    // it falls; their own glow stays stronger.
    float daylight = sun.sunColour.w;
    float dark = 1.0 - daylight * extra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(0.45, 1.0, dark);
    float warm = max(-extra.y, 0.0);
    color += albedo * vec3(1.0, 0.62, 0.32) * warm * 1.6 * spill; // lava, lanterns
    color += albedo * sun.blockLight.rgb * extra.z * spill;      // crystals, sea lanterns
    color += albedo * max(extra.x, 0.0) * 3.0 * own;             // what glows by itself

    // Fog: into the sky at the horizon behind it, golden towards the
    // setting sun, rose to violet away from it.
    float dist = length(sun.camera.xyz - worldPosition) * sun.fogColour.w;
    vec3 fogColor = horizonSky(worldPosition - sun.camera.xyz, sun.fogColour.rgb,
                               sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w);
    // Soft shoulder so bright highlights do not clip to flat white.
    color = color / (1.0 + color * 0.25) * 1.25;
    color = mix(fogColor, color, exp(-dist * dist));
    outColor = vec4(pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2)), base.a);
}
