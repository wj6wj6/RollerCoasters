#version 450
layout(location = 0) in vec3 position;
layout(push_constant) uniform Part { mat4 current; mat4 previous; };
layout(location = 0) out vec4 old;
void main()
{
    gl_Position = current * vec4(position, 1.0);
    old = previous * vec4(position, 1.0);
}
