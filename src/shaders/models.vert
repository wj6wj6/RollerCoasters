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
    // the lamp (BlockMesh::Spot, phase 3e): position (w: 1 on), direction
    // (w: cos of the cutoff), diffuse (w: the exponent), attenuation
    vec4 spotPosition;
    vec4 spotDirection;
    vec4 spotDiffuse;
    vec4 spotAttenuation;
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
    vec4 world = part.model * vec4(position, 1.0);
    gl_Position = frame.viewProjection * world;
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
        if (frame.spotPosition.w > 0.5)
        {
            // the lamp (phase 3e), as OpenGL's fixed pipeline works out a
            // spotlight (BlockMesh::Spot)
            vec3 toLamp = frame.spotPosition.xyz - world.xyz;
            float d = length(toLamp);
            toLamp /= max(d, 0.0001);
            float facing = dot(-toLamp, frame.spotDirection.xyz);
            float spot = frame.spotDirection.w <= -1.0
                             ? 1.0
                             : (facing >= frame.spotDirection.w ? pow(max(facing, 0.0), frame.spotDiffuse.w) : 0.0);
            float reach = spot / (frame.spotAttenuation.x + frame.spotAttenuation.y * d +
                                  frame.spotAttenuation.z * d * d);
            light += frame.spotDiffuse.rgb * (reach * max(dot(n, toLamp), 0.0));
        }
        c.rgb = min(c.rgb * light, 1.0);
    }
    shade = c;
}
