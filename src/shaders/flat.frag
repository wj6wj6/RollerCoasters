// One colour, unlit, for what Lighting off draws besides the blocks and the
// ride (VulkanRide's horizon() and planarShadows(), step 10h; ClassicFrame.h):
// the Fly camera's green horizon, and the planar shadows' half-see-through
// black. The vertices come from shadowModels.vert (the clip matrix alone).
#version 450

// VulkanRide::PartConstants: the colour after the 64-byte matrix
layout(push_constant) uniform Part
{
    mat4 clip;
    vec4 colour; // glColor's, with its alpha (the shadows' 0.5)
} part;

layout(location = 0) out vec4 outColor;

void main()
{
    outColor = part.colour;
}
