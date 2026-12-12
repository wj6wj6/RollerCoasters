// The track and the train drawn into a shadow map (VulkanRide::recordShadow):
// depth alone, so there is no fragment shader at all. As OpenGL's shadow pass
// draws them: no pictures, and no skins' see-through outer layer. Step 10h:
// also, with flat.frag, the horizon and the planar shadows of Lighting off
// (VulkanRide's horizon() and planarShadows()), the clip matrix the camera's.
#version 450

layout(location = 0) in vec3 position; // the part's own coordinates

// The shadow map's clip space times the part's matrix, multiplied on the
// processor: one matrix a draw, in the first 64 bytes of PartConstants.
layout(push_constant) uniform Part
{
    mat4 clip;
} part;

void main()
{
    gl_Position = part.clip * vec4(position, 1.0);
}
