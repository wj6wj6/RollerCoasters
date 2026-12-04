// The track's and the train's vertex shader for Vulkan (VulkanRide.cpp),
// compiled to SPIR-V into SpirV.h by `pwsh scripts/check.ps1 -Stage shaders`.
// The same fixed lights as blocks.vert, but these shapes are not in world
// coordinates: each part (a cart, a rider's arm) brings its own matrix,
// as push constants, so a moving part costs 96 bytes a draw instead of
// new vertices.
#version 450

// TrackVertex and TrainModel::Vertex, both 32 bytes
layout(location = 0) in vec3 position; // the part's own coordinates
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 texCoord;

// What every draw of the frame shares, one copy for each frame in flight
// (VulkanResources::FrameData, std140 layout), as blocks.vert has it
layout(set = 0, binding = 0) uniform Frame
{
    mat4 viewProjection;    // world to clip space, already flipped for Vulkan
    vec4 ambient;           // .w: 1 lit, 0 the colour as it is
    vec4 lightDirection[3]; // towards each light, world space
    vec4 lightDiffuse[3];
} frame;

// This draw's own (VulkanRide::PartConstants): vkCmdPushConstants
layout(push_constant) uniform Part
{
    mat4 model;   // the part's coordinates to the world's (glMultMatrixf's)
    vec4 colour;  // glColor's, times the picture
    vec4 options; // .x: 1 for a see-through layer (cut out where alpha <= 0.5)
} part;

layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 shade;

void main()
{
    gl_Position = frame.viewProjection * (part.model * vec4(position, 1.0));
    uv = texCoord;
    vec4 c = part.colour;
    if (frame.ambient.w > 0.5)
    {
        // the normal turned with the part (its matrix only turns and
        // moves, so its 3 x 3 corner is enough), as OpenGL's normal matrix
        vec3 n = normalize(mat3(part.model) * normal);
        vec3 light = frame.ambient.xyz;
        for (int i = 0; i < 3; ++i)
            light += frame.lightDiffuse[i].xyz * max(dot(n, frame.lightDirection[i].xyz), 0.0);
        c.rgb = min(c.rgb * light, 1.0);
    }
    shade = c;
}
