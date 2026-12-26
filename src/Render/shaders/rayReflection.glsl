// What a surface mirrors, by asking (docs/adr/0037, stage 2): a ray along the
// mirrored direction, and the light where it lands. The screen space
// reflections (SeaGlsl's kSsrGlsl) follow the same ray through the depth of
// what is on screen, and know nothing of what is behind the camera, past the
// picture's edge or hidden; this ray goes through the whole world.
//
// The indirect light (rayLight.frag, stage 3) asks the same of the light that
// falls on a surface from all round; it leaves RAY_CONE undefined, and gets
// everything here but the reflections themselves.
//
// #included after rayTracing.glsl by the sea's shaders built with
// REFLECT_RAYS (SeaGlsl::port() writes the lines), which have SeaGlsl's
// viewPos(), SkyHorizon.h's and MaterialOptics.h's functions before it, and
// rayViewToWorld(). The sun's set (VulkanSun, the scene's pass) is set 1, the
// pictures of everything a ray can hit (VulkanRays) set RAY_PICTURES_SET.
#define SUN_SET RAYS_SET
#include "sunData.glsl"
// the clouds' shadows (VulkanSun's cloud map, as sun.frag's cloudShadowAt())
layout(set = RAYS_SET, binding = 3) uniform sampler2D rayCloudMap;
#ifdef RAY_SUN_FROM_MAPS
layout(set = RAYS_SET, binding = 1) uniform sampler2DShadow fineMap;
layout(set = RAYS_SET, binding = 2) uniform sampler2DShadow farMap;
#include "rayMaps.glsl"
#endif
layout(set = RAY_PICTURES_SET, binding = 0) uniform sampler2D rayPictures[1024]; // VulkanRays::kPictures

struct RayHit
{
    float reach; // how far along the ray
    uint object; // in rayObjects
    uint triangle;
    vec2 bary;
    mat3 turn; // its model's, for the normal
};

// The nearest thing of `mask` along dir, up to `reach` away.
bool rayNearest(vec3 p, vec3 dir, float reach, uint mask, out RayHit hit)
{
    rayQueryEXT query;
    rayQueryInitializeEXT(query, rayScene, gl_RayFlagsNoneEXT, mask, p, 0.0, dir, reach);
    while (rayQueryProceedEXT(query))
    {
        if (rayQueryGetIntersectionTypeEXT(query, false) !=
            gl_RayQueryCandidateIntersectionTriangleEXT)
            continue;
        RayObject object = rayObjects[rayQueryGetIntersectionInstanceCustomIndexEXT(query, false)];
        uint triangle = uint(rayQueryGetIntersectionPrimitiveIndexEXT(query, false));
        if (!rayHole(object, object.cutoutQuad + triangle / 2u, triangle & 1u,
                     rayQueryGetIntersectionBarycentricsEXT(query, false)))
            rayQueryConfirmIntersectionEXT(query);
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT)
        return false;
    hit.reach = rayQueryGetIntersectionTEXT(query, true);
    hit.object = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(query, true));
    hit.triangle = uint(rayQueryGetIntersectionPrimitiveIndexEXT(query, true));
    // (blocks: their second geometry is the leaves, whose quads come after
    // the solid ones)
    if (rayQueryGetIntersectionGeometryIndexEXT(query, true) > 0)
        hit.triangle += rayObjects[hit.object].cutoutQuad * 2u;
    hit.bary = rayQueryGetIntersectionBarycentricsEXT(query, true);
    hit.turn = mat3(rayQueryGetIntersectionObjectToWorldEXT(query, true));
    return true;
}

// What was hit: the vertices of that triangle blended at the spot, as the
// drawing blends them (blocksSun.vert, modelsSun.vert), and the picture there.
struct RaySurface
{
    vec4 base;   // the picture times the paint, gamma as sun.frag's
    vec3 normal; // the world's
    vec3 face;   // its triangle's own, whichever way (a plant's normal points up)
    vec4 extra;  // glow, warm light (minus), block light, sky light: sun.frag's
    float material;
    bool foliage;
    bool sways;  // a plant that is drawn swaying (one of its corners says so)
};

vec3 rayVec3(RayFloats from, uint at)
{
    return vec3(from.value[at], from.value[at + 1u], from.value[at + 2u]);
}

// width: how wide the ray's cone is there, which picks the picture's level.
RaySurface raySurface(RayHit hit, float width)
{
    RayObject object = rayObjects[hit.object];
    RayFloats floats = RayFloats(object.vertices);
    RayWords words = RayWords(object.vertices);
    uint stride = object.vertexStride / 4u;
    bool blocks = (object.quads.x | object.quads.y) != 0u;
    uvec3 corner;
    uint picture = object.picture;
    float material = object.material;
    if (blocks)
    {
        RayWords quads = RayWords(object.quads);
        uint quad = hit.triangle / 2u;
        uint first = quads.word[quad * 2u];
        uint what = quads.word[quad * 2u + 1u];
        picture += what & 0xffffu;
        material = float(what >> 16) * 0.25; // (Materials::tag(), in quarters)
        corner = first + ((hit.triangle & 1u) == 0u ? uvec3(0u, 1u, 2u) : uvec3(0u, 2u, 3u));
    }
    else
    {
        RayWords indices = RayWords(object.indices);
        corner = uvec3(indices.word[hit.triangle * 3u], indices.word[hit.triangle * 3u + 1u],
                       indices.word[hit.triangle * 3u + 2u]);
    }
    corner *= stride;
    vec3 share = vec3(1.0 - hit.bary.x - hit.bary.y, hit.bary);
    vec3 p[3];
    vec2 uvs[3];
    vec3 normal = vec3(0.0);
    vec4 paint = vec4(0.0);
    vec4 extra = vec4(0.0);
    bool sways = false;
    for (int k = 0; k < 3; ++k)
    {
        uint at = corner[k];
        p[k] = rayVec3(floats, at);
        uint uvAt = at + (blocks ? 3u : 6u);
        uvs[k] = vec2(floats.value[uvAt], floats.value[uvAt + 1u]);
        if (blocks) // BlockMesh::PackedVertex
        {
            extra += share[k] * vec4(rayVec3(floats, at + 5u), floats.value[at + 8u]);
            sways = sways || floats.value[at + 6u] > 0.0;
            normal += share[k] * unpackSnorm4x8(words.word[at + 9u]).xyz;
            paint += share[k] * unpackUnorm4x8(words.word[at + 10u]);
        }
        else // TrainModel::Vertex, TrackVertex
            normal += share[k] * rayVec3(floats, at + 3u);
    }
    if (!blocks)
    {
        paint = unpackUnorm4x8(object.colour);
        extra = vec4(object.glow, -object.warm, 0.0, object.skyLight);
    }
    vec2 uv = uvs[0] * share.x + uvs[1] * share.y + uvs[2] * share.z;

    // The picture's level where a texel is about as wide as the ray's cone
    // (what the drawing's derivatives do for a pixel).
    vec2 side = vec2(textureSize(rayPictures[nonuniformEXT(picture)], 0));
    vec2 uvAcross = (uvs[1] - uvs[0]) * side;
    vec2 uvAlong = (uvs[2] - uvs[0]) * side;
    float texels = abs(uvAcross.x * uvAlong.y - uvAcross.y * uvAlong.x);
    float area = length(cross(p[1] - p[0], p[2] - p[0]));
    float level = 0.5 * log2(max(texels / max(area, 1e-8), 1e-8)) + log2(max(width, 1e-6));

    RaySurface s;
    s.foliage = blocks && paint.a > 0.99 && paint.a < 0.999;
    s.base = vec4(paint.rgb, 1.0) *
             textureLod(rayPictures[nonuniformEXT(picture)], uv, max(level, 0.0));
    s.normal = normalize(hit.turn * normal);
    s.face = normalize(hit.turn * cross(p[1] - p[0], p[2] - p[0]));
    s.sways = sways;
    s.extra = extra;
    s.material = material;
    return s;
}

// How much of each colour a surface at p sends back (darker where wet).
vec3 rayAlbedo(RaySurface s, vec3 p)
{
    float exposure = smoothstep(0.5, 0.95, s.extra.w);
    float shore = 1.0 - smoothstep(0.2, 1.8, p.y - sun.lightDirection.w);
    float wet = max(sun.scene.w * exposure * (0.6 + 0.4 * max(s.normal.y, 0.0)), shore * 0.8);
    return pow(s.base.rgb, vec3(2.2)) * mix(1.0, 0.6, wet);
}

// The part of the light from all round that a surface scatters by its colour: a
// special material's metal mostly mirrors instead, which rayShade() adds.
float rayMatte(RaySurface s)
{
    int mat = sun.zenith.w > 0.5 && sun.horizon.w > 0.5 ? int(floor(s.material + 0.05)) : 0;
    bool special = mat > 1 && mat < 10 && s.material - float(mat) < 0.1;
    return special ? 1.0 - 0.8 * sun.materialA[mat].y : 1.0;
}

// RAY_SUN_FROM_MAPS (rayLight.frag, after rayMaps.glsl): whether the sun gets
// there from the shadow maps, not by another ray.
//
// The light a surface at p sends back along -dir: sun.frag's, above the
// water, without what a small, moving picture does not show (its highlights,
// the drops on it, the train's own lamp). glows: with what shines by itself.
// allRound: with the light from all round as the blocks have it; without, the
// caller traces that light too (rayPath.frag).
vec3 rayShade(RaySurface s, vec3 p, vec3 dir, bool glows, bool allRound)
{
    vec3 n = s.normal;
    vec3 albedo = rayAlbedo(s, p);
    vec4 extra = s.extra;
    vec3 l = normalize(sun.lightDirection.xyz);
    float overcast = sun.lightColour.w;
    float daylight = sun.sunColour.w;

    // One ray at the middle of the sun: its shadow's soft edge would not
    // show in the mirror. (Shadows Off: none, as everywhere; from the shadow
    // maps: what moves casts none there, so none here.) It starts off the
    // face on the light's side, as sun.frag's shadowTraced().
    bool turned = dot(n, l) > 0.0 || s.foliage || s.sways;
    float shadow = turned ? 1.0 : 0.0;
    vec3 off = abs(dot(s.face, n)) < 0.7 ? s.face : n;
    uint mask = s.sways ? kRaySolid : kRaySolid | kRayPlants;
    if (sun.fine.w > 1.5)
        mask |= kRayMovers | kRaySeaLife;
    off = dot(off, l) < 0.0 ? -off : off;
#ifdef RAY_SUN_FROM_MAPS
    // (a ray saved, docs/adr/0041; one all the same past the maps' edge)
    bool ask = turned && sun.fine.w > 0.5 && !rayMapsShadow(p, off, shadow);
#else
    bool ask = turned && sun.fine.w > 0.5;
#endif
    if (ask && rayBlocked(p + off * 0.02, l, mask))
        shadow = 0.0;
    if (shadow > 0.0 && sun.cloudArea.w >= 0.0)
    {
        vec2 at = (p.xz - sun.cloudArea.xy) * sun.cloudArea.z;
        if (sun.cloudArea.w > 0.0 && all(greaterThan(at, vec2(0.001))) &&
            all(lessThan(at, vec2(0.999))))
            shadow *= textureLod(rayCloudMap, at, 0.0).r;
        else
            shadow *= skyCloudShadow(p, sun.sunDirection.xyz, sun.camera.w, overcast);
    }
    float selfLit = smoothstep(0.9, 1.0, extra.x);
    vec3 light = sun.lightColour.rgb * shadow * (1.0 - 0.75 * selfLit);
    vec3 skyAmbient = sun.skyAmbient.rgb * extra.w;
    vec3 ambient = mix(sun.groundAmbient.rgb * extra.w, skyAmbient, n.y * 0.5 + 0.5);
    ambient *= mix(vec3(1.0), vec3(0.88, 0.98, 1.20),
                   (1.0 - shadow) * daylight * (1.0 - 0.65 * overcast) * 0.72);
    float bounce = (0.35 + 0.65 * (1.0 - abs(n.y))) * smoothstep(0.25, 0.95, extra.w) * daylight *
                   (1.0 - 0.7 * overcast);
    ambient += sun.lightColour.rgb * vec3(0.042, 0.038, 0.026) * bounce *
               (0.4 + 0.6 * (0.5 - 0.5 * dot(n, l)));
    float ndl = max(dot(n, l), 0.0);
    vec3 color = albedo * ((allRound ? ambient : vec3(0.0)) + ndl * light);
    if (s.foliage)
    {
        float wrap = clamp((dot(n, l) + 0.5) / 1.5, 0.0, 1.0) - ndl;
        float away = n.y > 0.99 ? 0.5 : smoothstep(-0.2, 0.6, -dot(n, l));
        float through = pow(max(dot(dir, l), 0.0), 3.0) * smoothstep(0.3, 0.9, extra.w) *
                        mix(0.25, 1.0, away);
        color += albedo * sun.lightColour.rgb * mix(shadow, 1.0, 0.08) *
                 (wrap * 0.28 + through * 0.95) * vec3(0.98, 1.08, 0.60);
    }

    // A special material that is one all over (not an ore's flecks): what a
    // metal is is mostly what it mirrors, here the sky alone.
    int mat = sun.zenith.w > 0.5 ? int(floor(s.material + 0.05)) : 0;
    float emissive = 1.0;
    if (mat > 1 && mat < 10 && s.material - float(mat) < 0.1)
        emissive = sun.materialB[mat].z; // (Block Reflections Off too)
    if (mat > 1 && mat < 10 && s.material - float(mat) < 0.1 && sun.horizon.w > 0.5)
    {
        vec4 mA = sun.materialA[mat];
        float metal = mA.y;
        vec3 metalF0 = albedo * (max(s.base.r, max(s.base.g, s.base.b)) /
                                 max(max(albedo.r, max(albedo.g, albedo.b)), 0.0001));
        vec3 F0 = mix(vec3(mA.z), metalF0, metal);
        vec3 mirrored = reflect(dir, n);
        vec3 even = mix(sun.groundAmbient.rgb, sun.skyAmbient.rgb, mirrored.y * 0.5 + 0.5);
        vec3 sky = materialSky(mirrored, mA.x, sun.zenith.rgb, sun.horizon.rgb,
                               sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w,
                               even,
                               materialGround(sun.horizon.rgb, sun.groundAmbient.rgb,
                                              sun.sunColour.rgb));
        vec3 F = F0 + (max(vec3(1.0 - mA.x), F0) - F0) * pow(1.0 - clamp(-dot(n, dir), 0.0, 1.0), 5.0);
        color = color * (1.0 - 0.8 * metal) +
                F * materialMirrored(sky, materialColoured(F0)) * smoothstep(0.05, 0.6, extra.w);
    }

    // what glows, and what the lamps, the lava and the crystals round it cast
    float dark = 1.0 - daylight * extra.w;
    float spill = mix(0.1, 1.0, dark);
    float own = mix(mix(0.45, 1.0, dark), mix(0.75, 1.0, dark), selfLit);
    float warm = max(-extra.y, 0.0);
    color += albedo * mix(vec3(1.0, 0.46, 0.16), vec3(1.0, 0.76, 0.42), clamp(warm, 0.0, 1.0)) *
             warm * 1.75 * spill;
    color += albedo * sun.blockLight.rgb * max(extra.z, 0.0) * spill;
    if (glows)
        color += albedo * max(extra.x, 0.0) * 3.2 * own * emissive;
    return color;
}

#ifdef RAY_CONE
// The open sea as a ray from above meets it: its own deep blue, and the sky
// in it (Schlick), the waves too small to see.
vec3 raySea(vec3 dir)
{
    float sunUp = clamp(sun.lightDirection.y * 2.0, 0.0, 1.0);
    vec3 deep = vec3(0.0020, 0.030, 0.068) * (sun.lightColour.rgb * sunUp + sun.zenith.rgb * 2.2);
    vec3 up = vec3(dir.x, abs(dir.y), dir.z);
    vec3 sky = skyGradient(horizonSky(up, sun.horizon.rgb, sun.sunDirection.xyz,
                                      sun.sunColour.rgb, sun.sunDirection.w),
                           sun.zenith.rgb, sqrt(up.y), sun.sunDirection.w);
    return mix(deep, sky, 0.02 + 0.98 * pow(1.0 - up.y, 5.0));
}

// kSsrGlsl's traceReflection(), by rays: rgb the colour mirrored at P along R
// (both in view space), a: 1, or 0 where the ray leaves the world, for the
// caller's own sky.
vec4 traceReflectionRays(vec3 P, vec3 R, vec3 planeN)
{
    // (rayTracing.glsl says why not for the pixels beside a triangle)
    if (gl_HelperInvocation)
        return vec4(0.0);
    mat4 toWorld = rayViewToWorld();
    vec3 dir = normalize(mat3(toWorld) * R);
    vec3 plane = normalize(mat3(toWorld) * planeN);
    // A ripple may turn the ray into the surface itself: along it then.
    float into = dot(dir, plane);
    if (into < 0.01)
        dir = normalize(dir + plane * (0.01 - into));
    float away = length(P);
    vec3 from = (toWorld * vec4(P, 1.0)).xyz + plane * (0.02 + away * 0.0004);

    RayHit hit;
    bool found = rayNearest(from, dir, 4000.0, kRaySolid | kRayPlants | kRayMovers, hit);
    // the sea's surface, which is no shape: where the ray goes under it
    float level = sun.lightDirection.w;
    float toSea = dir.y < -1e-4 && from.y > level ? (level - from.y) / dir.y : 1e9;
    bool sea = toSea < (found ? hit.reach : 4000.0);
    if (!found && !sea)
        return vec4(0.0);
    float reach = sea ? toSea : hit.reach;
    vec3 at = from + dir * reach;

    // On screen, and what is seen there is that very spot: its colour is
    // there already, with everything this file leaves out.
    float onScreen = 0.0;
    vec3 seen = vec3(0.0);
    vec3 view = P + (transpose(mat3(toWorld)) * (at - (toWorld * vec4(P, 1.0)).xyz));
    vec4 clip = uProj * vec4(view, 1.0);
    if (clip.w > 0.0)
    {
        vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0))))
        {
            float depth = textureLod(uDepth, uv, 0.0).r;
            float apart = depth < 1.0 ? abs(viewPos(uv, depth).z - view.z) : 1e9;
            vec2 edge = smoothstep(vec2(0.0), vec2(0.04), uv) *
                        (1.0 - smoothstep(vec2(0.96), vec2(1.0), uv));
            float close = 0.05 + length(view) * 0.004;
            onScreen = edge.x * edge.y * (1.0 - smoothstep(close, close * 2.0, apart));
            if (onScreen > 0.0)
                seen = textureLod(uRefraction, uv, 0.0).rgb;
        }
    }
    if (onScreen > 0.999)
        return vec4(seen, 1.0);

    vec3 color;
    if (sea)
        color = raySea(dir);
    else
    {
        // (a pixel's width at the mirror, wider the further the ray goes)
        float spread = 2.0 / (abs(uProj[1][1]) * float(textureSize(uDepth, 0).y));
        color = rayShade(raySurface(hit, spread * (away + reach) * RAY_CONE), at, dir, true, true);
    }
    // The haze over all the way it came, from the camera by the mirror (what a
    // camera mirrored in the surface would see): the surface's own haze lies
    // under what is laid over it.
    color = aerialFog(color, at - dir * (away + reach), at, level, sun.fogColour.w, sun.fogColour.rgb,
                      sun.sunDirection.xyz, sun.sunColour.rgb, sun.sunDirection.w,
                      sun.lightColour.w);
    return vec4(mix(color, seen, onScreen), 1.0);
}
#endif
