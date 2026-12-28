#version 450
layout(binding = 0) uniform sampler2D sceneDepth;
layout(location = 0) in vec4 old;
layout(location = 0) out vec2 velocity;
void main()
{
    // Keep the background vectors behind glass, cutouts and occluders.
    float z = texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    if (z >= 1.0 || abs(z - gl_FragCoord.z) > 0.000002 || old.w <= 0.00001)
        discard;
    velocity = (old.xy / old.w * 0.5 + 0.5) * textureSize(sceneDepth, 0) - gl_FragCoord.xy;
}
