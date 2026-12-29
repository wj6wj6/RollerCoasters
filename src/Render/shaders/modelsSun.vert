// The track's and the train's vertex shader for Vulkan when Lighting is Sun
// (VulkanRide.cpp); sun.frag lights each pixel. As models.vert, each part
// brings its own matrix as push constants; the lighting is left to the pixels.
#version 450

// TrackVertex and TrainModel::Vertex, both 32 bytes
layout(location = 0) in vec3 position; // the part's own coordinates
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 texCoord;

// set 0, as models.vert: only the camera is read here
layout(set = 0, binding = 0) uniform Frame
{
    mat4 viewProjection; // world to clip space, already flipped for Vulkan
    vec4 ambient;
    vec4 lightDirection[3];
    vec4 lightDiffuse[3];
} frame;

// This draw's own (VulkanRide::PartConstants)
layout(push_constant) uniform Part
{
    mat4 model;   // the part's coordinates to the world's
    vec4 colour;  // glColor's, times the picture
    vec4 options; // .y: how much it glows by itself (the furnace's fire); .z: its warm light;
                  // .w: what it is made of (Materials::tag(), step 10c)
    vec4 light;   // .x: how much of the sky its car sees (TrainModel::Part::sky, step 10h)
} part;

layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 colour;
layout(location = 4) out vec4 extra;
layout(location = 5) flat out float material;
layout(location = 6) out vec3 plantWind; // (never: blocksSun.vert)

void main()
{
    vec4 world = part.model * vec4(position, 1.0);
    gl_Position = frame.viewProjection * world;
    worldPosition = world.xyz;
    // the matrix only turns and moves: its 3 x 3 corner turns the normal
    worldNormal = mat3(part.model) * normal;
    uv = texCoord;
    colour = part.colour;
    // as OpenGL's texture unit 1 has it for these (TrainModel's glow()):
    // the glow, the warm light (as minus it), no block light, and the sky
    // light where its car is (step 10h: in a tunnel, little)
    extra = vec4(part.options.y, -part.options.z, 0.0, part.light.x);
    material = part.options.w;
    plantWind = vec3(0.0);
}
