// Ray tracing for the fragment shaders (docs/adr/0037), #included by a source
// built with its rays on (sun.frag's SUN_RAYS), after its #extension lines
// (GL_EXT_ray_query, which needs #version 460, GL_EXT_buffer_reference,
// GL_EXT_buffer_reference_uvec2).
// What is traced is made by VulkanRays.cpp and lies in descriptor set
// RAYS_SET, which the including file defines first. check.ps1 counts this
// file into the hash of the sources that include it.

// The card's memory read by address, as VulkanRays hands it over.
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayWords
{
    uint word[];
};
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayFloats
{
    float value[];
};
// VulkanRays::Object, std430: 64 bytes. Addresses as two words, low first,
// so no card has to do 64-bit sums here.
struct RayObject
{
    uvec2 vertices;    // a vertex: its position, then its texture coordinate (blocks)
    uvec2 quads;       // two words a quad of blocks: its first vertex, its texture (the low
                       // half) and four times its material's tag (Materials::tag())
    uvec2 holes;       // VulkanRays::holes()
    uint cutoutQuad;   // the first quad with holes
    uint vertexStride; // bytes
    // what a reflection wants to know beside (rayReflection.glsl)
    uvec2 indices;     // three a triangle (the track, the train); 0: blocks' quads
    uint picture;      // the number of its picture (blocks: of texture 0)
    uint colour;       // the paint over it, four bytes
    float glow;        // what blocks have in each vertex
    float warm;
    float skyLight;
    float material;
};
layout(set = RAYS_SET, binding = 4) uniform accelerationStructureEXT rayScene;
layout(set = RAYS_SET, binding = 5, std430) readonly buffer RayObjects
{
    RayObject rayObjects[];
};

const uint kRaySolid = 1u;  // VulkanRays::Mask
const uint kRayPlants = 2u;
const uint kRayMovers = 4u;
const uint kRaySeaLife = 8u;
const uint kRayRide = 16u; // the track, the trestles and the train, which are solid too
const uint kRayWraps = 0x80000000u; // VulkanRays::kWraps

// Where in its picture a quad of blocks was hit. Its two triangles are the
// corners 0 1 2 and 0 2 3; bary is how much of the second and third corner.
vec2 rayUv(RayObject object, uint firstVertex, uint triangle, vec2 bary)
{
    RayFloats vertices = RayFloats(object.vertices);
    uint stride = object.vertexStride / 4u;
    uint a = firstVertex * stride + 3u; // (after the position)
    uint b = a + stride * (triangle == 0u ? 1u : 2u);
    uint c = a + stride * (triangle == 0u ? 2u : 3u);
    vec2 uvA = vec2(vertices.value[a], vertices.value[a + 1u]);
    vec2 uvB = vec2(vertices.value[b], vertices.value[b + 1u]);
    vec2 uvC = vec2(vertices.value[c], vertices.value[c + 1u]);
    return uvA * (1.0 - bary.x - bary.y) + uvB * bary.x + uvC * bary.y;
}

// Whether a ray goes through a hole of the picture there (its alpha under
// a half, as the shaders' alpha test, at full size).
bool rayHole(RayObject object, uint quad, uint triangle, vec2 bary)
{
    RayWords quads = RayWords(object.quads);
    uint firstVertex = quads.word[quad * 2u];
    uint pictureNumber = quads.word[quad * 2u + 1u] & 0xffffu;
    vec2 at = rayUv(object, firstVertex, triangle, bary);
    RayWords holes = RayWords(object.holes);
    uint start = holes.word[pictureNumber * 2u];
    uint side = holes.word[pictureNumber * 2u + 1u];
    bool wraps = (side & kRayWraps) != 0u;
    side &= ~kRayWraps;
    // repeated sideways always, downwards where the picture's sampler does
    at.x = fract(at.x);
    at.y = wraps ? fract(at.y) : clamp(at.y, 0.0, 1.0);
    uvec2 texel = min(uvec2(at * float(side)), uvec2(side - 1u));
    uint i = texel.y * side + texel.x;
    return (holes.word[start + (i >> 5)] & (1u << (i & 31u))) == 0u;
}

// Whether anything of `mask` stands between p and the light far off along
// dir, or within `reach`. The first thing found will do: which one does not matter.
bool rayBlocked(vec3 p, vec3 dir, uint mask, float reach)
{
    rayQueryEXT query;
    rayQueryInitializeEXT(query, rayScene, gl_RayFlagsTerminateOnFirstHitEXT, mask, p, 0.0, dir,
                          reach);
    while (rayQueryProceedEXT(query))
    {
        // (only what has holes is asked about: the rest is opaque)
        if (rayQueryGetIntersectionTypeEXT(query, false) !=
            gl_RayQueryCandidateIntersectionTriangleEXT)
            continue;
        RayObject object = rayObjects[rayQueryGetIntersectionInstanceCustomIndexEXT(query, false)];
        uint triangle = uint(rayQueryGetIntersectionPrimitiveIndexEXT(query, false));
        if (!rayHole(object, object.cutoutQuad + triangle / 2u, triangle & 1u,
                     rayQueryGetIntersectionBarycentricsEXT(query, false)))
            rayQueryConfirmIntersectionEXT(query);
    }
    return rayQueryGetIntersectionTypeEXT(query, true) !=
           gl_RayQueryCommittedIntersectionNoneEXT;
}

bool rayBlocked(vec3 p, vec3 dir, uint mask)
{
    return rayBlocked(p, dir, mask, 4000.0);
}

// Two directions square to dir (length 1) and to each other.
void rayAcross(vec3 dir, out vec3 a, out vec3 b)
{
    a = normalize(abs(dir.y) < 0.9 ? cross(dir, vec3(0.0, 1.0, 0.0))
                                   : cross(dir, vec3(1.0, 0.0, 0.0)));
    b = cross(dir, a);
}
