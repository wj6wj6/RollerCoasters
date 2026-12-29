// The sea life's vertex shader for Vulkan (VulkanSeaLife.cpp, step 8c);
// sun.frag lights each pixel. Every box is the same cube drawn once more
// (instancing): the cube's corner comes from binding 0, a step for each
// vertex; the box's matrix, corners, colour, glow and net in its picture
// from binding 1, a step for each instance. OpenGL draws the same boxes
// from one vertex buffer of their corners (OceanWorld::drawSeaLife).
#version 450

// binding 0, the cube (SeaCreatures::kCube, 24 corners)
layout(location = 0) in vec3 corner; // 0 or 1 on each axis: lo's or hi's
layout(location = 1) in vec3 normal;
layout(location = 9) in vec3 du; // its place in the net, across: . (w, h, d)
layout(location = 10) in vec3 dv; // and down
// binding 1, the box (VulkanSeaLife::Instance)
layout(location = 2) in mat4 model; // its coordinates to the world's (locations 2-5)
layout(location = 6) in vec4 loGlow; // a corner; w: how much it glows by itself
layout(location = 7) in vec4 hi;     // the opposite corner
layout(location = 8) in vec4 boxColour;
layout(location = 11) in vec4 netU; // the net's corner, then its w, h, d, across
layout(location = 12) in vec4 netV; // and down (all 0: the white picture)

// set 0, as models.vert: only the camera is read here
layout(set = 0, binding = 0) uniform Frame
{
    mat4 viewProjection; // world to clip space, already in Vulkan's depth
    vec4 ambient;
    vec4 lightDirection[3];
    vec4 lightDiffuse[3];
} frame;

layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 colour;
layout(location = 4) out vec4 extra;
layout(location = 5) flat out float material; // (no special material: step 10c)
layout(location = 6) out vec3 plantWind; // (never: blocksSun.vert)

void main()
{
    vec4 world = model * vec4(mix(loGlow.xyz, hi.xyz, corner), 1.0);
    gl_Position = frame.viewProjection * world;
    worldPosition = world.xyz;
    // the matrix turns, moves and scales along the box's own axes (the
    // jellyfish pulse), so its 3 x 3 corner keeps each face's normal
    // pointing the right way; sun.frag makes it length 1
    worldNormal = mat3(model) * normal;
    // OceanWorld::boxCorner()'s place in the picture
    uv = vec2(netU.x + dot(du, netU.yzw), netV.x + dot(dv, netV.yzw));
    colour = boxColour;
    // as OceanWorld's setGlow() gives texture unit 1: the glow, no sway, no
    // crystal light, full sky light
    extra = vec4(loGlow.w, 0.0, 0.0, 1.0);
    material = 0.0;
    plantWind = vec3(0.0);
}
