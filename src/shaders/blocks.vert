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
} frame;

layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 shade;

void main()
{
    gl_Position = frame.viewProjection * vec4(position, 1.0);
    uv = atlas;
    vec4 c = color;
    if (frame.ambient.w > 0.5)
    {
        vec3 light = frame.ambient.xyz;
        for (int i = 0; i < 3; ++i)
            light += frame.lightDiffuse[i].xyz * max(dot(normal, frame.lightDirection[i].xyz), 0.0);
        c.rgb = min(c.rgb * light, 1.0);
    }
    shade = c;
}
