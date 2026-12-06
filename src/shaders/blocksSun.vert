// The blocks' vertex shader for Vulkan when Lighting is Sun (VulkanTerrain.cpp,
// with VulkanSun's data); sun.frag lights each pixel. AdvancedLighting.cpp has
// OpenGL's (its kVertexShader), to compare: the same world position, normal and
// per-vertex extras handed on, and the plants swaying.
#version 450

// BlockMesh::PackedVertex, 44 bytes, this time with its four extras
layout(location = 0) in vec3 position; // world units
layout(location = 1) in vec2 atlas;    // texture coordinates
layout(location = 2) in vec3 normal;   // 3 signed bytes, -127..127 read as -1..1
layout(location = 3) in vec4 color;    // 4 bytes read as 0..1
// glow; sway (when positive) or warm light (as minus that); crystal light;
// sky light (1 out in the open, 0 deep in a cave)
layout(location = 4) in vec4 extraIn;

// set 0, as blocks.vert: only the camera is read here
layout(set = 0, binding = 0) uniform Frame
{
    mat4 viewProjection; // world to clip space, already flipped for Vulkan
    vec4 ambient;
    vec4 lightDirection[3];
    vec4 lightDiffuse[3];
} frame;

// set 2, the sun's (VulkanSun::SunData); sun.frag describes it
layout(set = 2, binding = 0) uniform Sun
{
    mat4 fineMatrix;
    mat4 farMatrix;
    vec4 lightDirection;
    vec4 lightColour;
    vec4 skyAmbient;
    vec4 groundAmbient;
    vec4 fogColour;
    vec4 sunDirection;
    vec4 sunColour;
    vec4 camera; // .w: seconds, for the swaying
    vec4 fine;
    vec4 coarse;
    vec4 blockLight;
} sun;

layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 colour;
layout(location = 4) out vec4 extra;

void main()
{
    vec3 world = position;
    // Only what asks for it sways (kelp, sea grass, flowers), the tips most.
    float sway = extraIn.y;
    if (sway > 0.0)
    {
        float phase = sun.camera.w * 0.9 + world.x * 0.05 + world.z * 0.04;
        world.x += sin(phase) * 1.4 * sway;
        world.z += cos(phase * 0.8 + 1.3) * 1.0 * sway;
    }
    gl_Position = frame.viewProjection * vec4(world, 1.0);
    worldPosition = world;
    worldNormal = normal;
    uv = atlas;
    colour = color;
    extra = extraIn;
}
