#version 450
#extension GL_GOOGLE_include_directive : require
#include "plantSway.glsl"

// The same visible geometry and animation as blocksSun.vert. Only x,y,w
// of the old clip position are needed, leaving room for both timestamps.
layout(location = 0) in vec3 position;
layout(location = 1) in float sway;
layout(location = 2) in vec3 prior;
layout(location = 3) in float priorSway;
layout(push_constant) uniform Motion {
    mat4 current;
    vec4 oldX, oldY, oldW;
    vec4 times; // now, previous, 1 for geometry animated on the CPU
};
layout(location = 0) out vec4 old;
void main()
{
    vec3 now = position;
    vec3 before = position;
    if (times.z > 0.0) {
        // Particles may respawn or be replaced in the same batch.
        vec3 delta = prior - position;
        if (dot(delta, delta) <= 4.0)
            before = prior;
    }
    if (sway > 0.0)
        now += plantSway(position, sway, times.x);
    if (priorSway > 0.0)
        before += plantSway(before, priorSway, times.y);
    gl_Position = current * vec4(now, 1.0);
    vec4 p = vec4(before, 1.0);
    old = vec4(dot(oldX, p), dot(oldY, p), 0.0, dot(oldW, p));
}
