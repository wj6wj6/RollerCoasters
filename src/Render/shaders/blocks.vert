// The blocks' vertex shader for Vulkan (VulkanTerrain.cpp), compiled to
// SPIR-V into SpirV.h by `pwsh scripts/check.ps1 -Stage shaders`.
// BlockMesh.cpp has the same shader in OpenGL's GLSL 1.20, to compare: the
// fixed lights' sums (BlockMesh::Lights), worked out at each vertex.
#version 450

// BlockMesh::PackedVertex, 44 bytes (the four "extra" floats at 20 are
// AdvancedLighting's and are not read here)
layout(location = 0) in vec3 position; // world units
layout(location = 1) in vec2 atlas;    // texture coordinates
layout(location = 2) in vec3 normal;   // 3 signed bytes, -127..127 read as -1..1
layout(location = 3) in vec4 color;    // 4 bytes read as 0..1

// What every draw of the frame shares, one copy for each frame in flight
// (VulkanTerrain::FrameData, std140 layout)
layout(set = 0, binding = 0) uniform Frame
{
    mat4 viewProjection;    // world to clip space, already flipped for Vulkan
    vec4 ambient;           // .w: 1 lit, 0 the vertex colour as it is
    vec4 lightDirection[3]; // towards each light, world space
    vec4 lightDiffuse[3];
    // the lamp (BlockMesh::Spot, phase 3e): position (w: 1 on), direction
    // (w: cos of the cutoff), diffuse (w: the exponent), attenuation
    vec4 spotPosition;
    vec4 spotDirection;
    vec4 spotDiffuse;
    vec4 spotAttenuation;
} frame;

layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 shade;
layout(location = 2) out vec3 glow; // the lamp's light, added after the clamp (phase 3e)

void main()
{
    gl_Position = frame.viewProjection * vec4(position, 1.0);
    uv = atlas;
    vec4 c = color;
    glow = vec3(0.0);
    if (frame.ambient.w > 0.5)
    {
        vec3 light = frame.ambient.xyz;
        for (int i = 0; i < 3; ++i)
            light += frame.lightDiffuse[i].xyz * max(dot(normal, frame.lightDirection[i].xyz), 0.0);
        if (frame.spotPosition.w > 0.5)
        {
            // the lamp (phase 3e), as OpenGL's fixed pipeline works out a
            // spotlight (BlockMesh::Spot)
            vec3 toLamp = frame.spotPosition.xyz - position;
            float d = length(toLamp);
            toLamp /= max(d, 0.0001);
            float facing = dot(-toLamp, frame.spotDirection.xyz);
            float spot = frame.spotDirection.w <= -1.0
                             ? 1.0
                             : (facing >= frame.spotDirection.w ? pow(max(facing, 0.0), frame.spotDiffuse.w) : 0.0);
            float reach = spot / (frame.spotAttenuation.x + frame.spotAttenuation.y * d +
                                  frame.spotAttenuation.z * d * d);
            glow = c.rgb * frame.spotDiffuse.rgb * (reach * max(dot(normal, toLamp), 0.0));
        }
        c.rgb = min(c.rgb * light, 1.0);
    }
    shade = c;
}
