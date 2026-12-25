// The ray-traced indirect light (docs/adr/0037, stage 3): what its three
// passes (rayLight.frag, rayLightBlur.frag, rayLightSpread.frag; and rayPath.frag) share: the
// camera, now and the frame before (VulkanRayLight's View), and where a pixel
// of the depth picture lies in the world.
layout(set = 0, binding = 0, std140) uniform View
{
    mat4 fromClip; // clip space (OpenGL's) back to the world
    mat4 lastClip; // the world to the last frame's clip space
    vec4 camera;   // w: the frame's number, for the noise (rayPath.frag: the sample's)
    vec4 lastCamera; // w: 1 when the last frame's light can be used again
    vec4 size;     // the scene's picture in pixels; 1 / that
    vec4 half_;    // this light's picture, half of it; 1 / that
} view;

// A point of the picture (0 to 1, from the bottom left) at a depth.
vec3 worldAt(vec2 uv, float depth)
{
    vec4 p = view.fromClip * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
}

// Directions on a square, and back (the octahedron unfolded).
vec2 packNormal(vec3 n)
{
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    vec2 folded = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return n.z >= 0.0 ? n.xy : folded;
}
vec3 unpackNormal(vec2 e)
{
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    float fold = max(-n.z, 0.0);
    n.xy += vec2(n.x >= 0.0 ? -fold : fold, n.y >= 0.0 ? -fold : fold);
    return normalize(n);
}

// The normal of the surface drawn at a pixel of the depth picture: across it
// to the neighbour nearer in depth on either side, so an edge keeps its own
// (as SeaGlsl's ambient occlusion finds it).
vec3 normalAt(sampler2D depths, ivec2 at, vec3 p, float depth)
{
    ivec2 last = textureSize(depths, 0) - 1;
    vec3 side[2];
    for (int axis = 0; axis < 2; ++axis)
    {
        ivec2 step_ = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
        ivec2 a = min(at + step_, last), b = max(at - step_, ivec2(0));
        float da = texelFetch(depths, a, 0).r, db = texelFetch(depths, b, 0).r;
        bool forth = b == at || (a != at && abs(da - depth) < abs(db - depth));
        ivec2 to = forth ? a : b;
        vec3 q = worldAt((vec2(to) + 0.5) * view.size.zw, forth ? da : db);
        side[axis] = forth ? q - p : p - q;
    }
    vec3 n = cross(side[0], side[1]);
    float size = length(n);
    if (size < 1e-12)
        return normalize(view.camera.xyz - p);
    n /= size;
    return dot(n, view.camera.xyz - p) < 0.0 ? -n : n;
}
