#version 450
// Step 10n: one triangle over the whole picture (no vertex buffer: from
// the vertex's number), for passes that work on every pixel of it.

void main()
{
    const vec2 corners[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
    gl_Position = vec4(corners[gl_VertexIndex], 0.0, 1.0);
}
