// What the shadow maps know already, so that fewer rays have to ask
// (docs/adr/0041). The maps are drawn every frame anyway; they are too coarse
// for a sharp edge, but most of the picture is nowhere near one.
//
// #included after rayTracing.glsl and sunData.glsl by a file that has the two
// maps as `fineMap` and `farMap` (sun.frag, rayLight.frag). RAY_MAP_TILES: with
// VulkanShadowTiles' pictures too, which rayMapsSay() needs.

#ifdef RAY_MAP_TILES
layout(set = RAYS_SET, binding = 8) uniform sampler2D fineTiles; // r: the nearest depth, g: the farthest
layout(set = RAYS_SET, binding = 9) uniform sampler2D farTiles;

const int kMapsAsk = 0;    // near an edge, or past the maps: rays as ever
const int kMapsClear = 1;  // nothing the maps hold is in the way
const int kMapsShaded = 2; // shaded here; one ray to be sure
const int kMapsDark = 3;   // in the middle of a large shadow
const int kMapsPast = 4;   // (rayMapSays: outside this map)

// One map's word on the light's way to p, on a surface facing n (towards the
// light); spread: how wide the sun's disc is from there. Two looks:
// - the 4 x 4 texels round p, each against the surface's own plane: whatever
//   casts from close by, up to where the disc is as wide as those texels;
// - the 4 x 4 tiles round it, for what stands farther off than that, whose
//   soft edge is wider (up to 250 units away at Shadows High).
// "Clear" only when both find nothing: a doubt is a kMapsAsk.
int rayMapSays(sampler2DShadow map, sampler2D tiles, mat4 toMap, vec3 p, vec3 n, float spread)
{
    vec3 c = (toMap * vec4(p, 1.0)).xyz;
    float across = float(textureSize(tiles, 0).x);
    vec2 tile = floor(c.xy * across - 0.5);
    if (any(lessThan(tile, vec2(2.0))) || any(greaterThan(tile, vec2(across - 4.0))) || c.z >= 1.0)
        return kMapsPast;
    float size = float(textureSize(map, 0).x);
    // the map's axes in the world, and how far apart its texels are there
    vec3 right = vec3(toMap[0].x, toMap[1].x, toMap[2].x);
    vec3 up = vec3(toMap[0].y, toMap[1].y, toMap[2].y);
    vec3 away = vec3(toMap[0].z, toMap[1].z, toMap[2].z);
    float unit = length(away); // of the map's depth in a world unit
    float texel = 1.0 / (length(right) * size);
    float facing = -dot(n, away) / unit;
    if (facing < 0.15)
        return kMapsAsk; // the light grazes it: its plane is too steep in the map

    // how much farther from the light the surface is a texel to the side
    vec2 steep = vec2(dot(n, normalize(right)), dot(n, normalize(up))) * (texel / facing);
    float slack = 0.05 + 0.5 * (abs(steep.x) + abs(steep.y));
    // What stands closer to the surface than this can be missed: the slack and
    // as much again at the far corner of four texels, and what the map itself
    // was drawn deeper by (VulkanSun's kBiasSlope). Under a low sun that is
    // more than a block is high, and a step would lose its shadow.
    bool coarse = 2.0 * slack + 1.5 * max(abs(steep.x), abs(steep.y)) > 1.0;
    float nearest = 1.0, farthest = 0.0;
    for (int k = 0; k < 4; ++k)
    {
        vec2 middle = (tile + vec2(k & 1, k >> 1) * 2.0) / across;
        vec4 near4 = textureGather(tiles, middle, 0), far4 = textureGather(tiles, middle, 1);
        nearest = min(nearest, min(min(near4.x, near4.y), min(near4.z, near4.w)));
        farthest = max(farthest, max(max(far4.x, far4.y), max(far4.z, far4.w)));
    }
    // (while something stands in the fine map that the rays do not hold, they decide)
    if (farthest < c.z - 0.1 * unit)
        return sun.fine.w > 2.5 ? kMapsAsk : kMapsDark;
    // (nothing as far off as the first look's texels are too few for: from
    // there a shadow's soft edge is wider than they reach, and a point they
    // call shaded may still see part of the sun)
    float close = 0.9 * texel / spread; // (a texel to the side at least)
    if (coarse || nearest <= c.z - close * unit)
        return kMapsAsk;
    vec2 at = c.xy * size;
    vec2 corner = floor(at - 0.5);
    float open = 0.0;
    for (int k = 0; k < 4; ++k)
    {
        vec2 middle = corner + vec2(k & 1, k >> 1) * 2.0;
        float depth = c.z + (dot(middle - at, steep) - slack) * unit;
        open += dot(textureGather(map, middle / size, depth), vec4(1.0));
    }
    if (open > 15.5)
        return kMapsClear;
    // (a caster the tiles know nothing of: a train stamped on the map after
    // them, which may be far off, its shadow's edge wide. Only where the ground
    // faces the light: a slope is nearer to it somewhere in the tiles itself,
    // and a high train's shadow on the coarse map is a little harder there.)
    return open < 0.5 && nearest < c.z - slack * unit ? kMapsShaded : kMapsAsk;
}

int rayMapsSay(vec3 p, vec3 n, float spread)
{
    int says = rayMapSays(fineMap, fineTiles, sun.fineMatrix, p, n, spread);
    if (says == kMapsPast && sun.coarse.w > 0.5)
        says = rayMapSays(farMap, farTiles, sun.farMatrix, p, n, spread);
    return says == kMapsPast ? kMapsAsk : says;
}
#endif

// How much of the sun a point sees by the maps alone, for light that is spread
// so wide that no edge of a shadow shows in it (rayLight.frag). off: its
// surface's normal, on the light's side. False past the maps: a ray then.
bool rayMapsShadow(vec3 p, vec3 off, out float seen)
{
    vec3 c = (sun.fineMatrix * vec4(p + off * sun.fine.x, 1.0)).xyz;
    if (all(greaterThan(c, vec3(0.002))) && all(lessThan(c, vec3(0.998))))
    {
        seen = textureLod(fineMap, vec3(c.xy, c.z - sun.fine.y), 0.0);
        return true;
    }
    seen = 1.0;
    if (sun.coarse.w < 0.5)
        return false;
    c = (sun.farMatrix * vec4(p + off * sun.coarse.x, 1.0)).xyz;
    if (any(lessThan(c, vec3(0.002))) || any(greaterThan(c, vec3(0.998))))
        return false;
    seen = textureLod(farMap, vec3(c.xy, c.z - sun.coarse.y), 0.0);
    return true;
}
