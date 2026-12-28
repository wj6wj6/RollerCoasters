#version 450
layout(location = 0) in vec3 corner;
layout(location = 1) in mat4 model;
layout(location = 5) in mat4 previousModel;
layout(push_constant) uniform Motion { mat4 current; mat4 previous; };
layout(location = 0) out vec4 old;
void main()
{
    vec4 p = vec4(corner, 1.0);
    vec4 world = model * p;
    vec4 before = previousModel * p;
    vec3 delta = before.xyz - world.xyz;
    // A fish crossing a loop boundary cannot reuse a distant predecessor.
    gl_Position = current * world;
    old = previous * (dot(delta, delta) < 16.0 ? before : world);
}
