#version 450
#extension GL_GOOGLE_include_directive : require
// Step 10n of the move to Vulkan (ADR 0030): the cloud shadows' map, as
// AdvancedLighting's kCloudFragment bakes it. Each texel holds
// skyCloudShadow() at its centre on the ground, once a frame (VulkanSun);
// sun.frag reads it there instead of working out the five noise lookups
// at every pixel of every pass.

layout(push_constant) uniform Cloud
{
    vec4 area;  // x and z of the map's corner, world units a texel, seconds
    vec4 light; // the sun's direction; .w: how overcast
} cloud;

layout(location = 0) out vec4 outCloud;

// SkyHorizon.h's GLSL, as it is there (SunParityCheck checks it is):
#include "skyHorizon.glsl"
// END SkyHorizon.h

void main()
{
    // gl_FragCoord's rows count from the image's first row, as OpenGL's
    // count from its texture's: the same texel for the same ground
    vec2 xz = cloud.area.xy + gl_FragCoord.xy * cloud.area.z;
    outCloud = vec4(skyCloudShadow(vec3(xz.x, 0.0, xz.y), cloud.light.xyz, cloud.area.w,
                                   cloud.light.w));
}
