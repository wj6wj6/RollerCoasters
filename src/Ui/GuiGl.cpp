/************************************************************************
     File:        GuiGl.cpp

     Comment:     See GuiGl.h.

*************************************************************************/

#include "GuiGl.h"
#include "UiAtlas.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <cstddef>
#include <cstdio>

namespace
{
// The same shader as src/shaders/gui.vert and gui.frag (Vulkan's), in the
// GLSL 1.20 the rest of the program's OpenGL shaders use. The vertices come
// in through the old fixed attributes (gl_Vertex, gl_MultiTexCoord0,
// gl_Color) set with glVertexPointer and friends, as BlockMesh's do, so
// nothing here clashes with the arrays other code leaves switched on.
const char *const kVertexShader = R"(#version 120
uniform mat4 projection; // Gui::projection
varying vec2 atlas;
varying vec4 color;
void main()
{
    atlas = gl_MultiTexCoord0.xy;
    color = gl_Color;
    gl_Position = projection * vec4(gl_Vertex.xy, 0.0, 1.0);
}
)";

const char *const kFragmentShader = R"(#version 120
uniform sampler2D atlasTexture;
varying vec2 atlas;
varying vec4 color;
void main()
{
    gl_FragColor = texture2D(atlasTexture, atlas) * color;
}
)";

GLuint compile(GLenum type, const char *source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE)
    {
        char log[1024];
        glGetShaderInfoLog(shader, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        std::fprintf(stderr, "GuiGl: shader compile failed:\n%s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}
} // namespace

// Called inside draw()'s glPushAttrib / glPushClientAttrib, so the texture
// binding, active unit and unpack alignment it changes are put back.
bool ui::GuiRenderer::make()
{
    // Buffers, shaders and glActiveTexture are OpenGL 2.0: on an older
    // context (Windows' bare 1.1 fallback) glad leaves them null.
    if (!GLAD_GL_VERSION_2_0)
    {
        std::fprintf(stderr, "GuiGl: the interface needs OpenGL 2.0\n");
        return false;
    }
    const std::vector<unsigned char> atlas = UiAtlas::build();
    GLuint texture = 0;
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, UiAtlas::kSize, UiAtlas::kSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, atlas.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    m_texture = texture;

    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    m_buffer = buffer;

    const GLuint vertex = compile(GL_VERTEX_SHADER, kVertexShader);
    const GLuint fragment = compile(GL_FRAGMENT_SHADER, kFragmentShader);
    GLuint program = 0;
    if (vertex && fragment)
    {
        program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);
        GLint ok = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (ok != GL_TRUE)
        {
            char log[1024];
            glGetProgramInfoLog(program, static_cast<GLsizei>(sizeof(log)), nullptr, log);
            std::fprintf(stderr, "GuiGl: shader link failed:\n%s\n", log);
            glDeleteProgram(program);
            program = 0;
        }
    }
    if (vertex)
        glDeleteShader(vertex); // the program keeps what it needs
    if (fragment)
        glDeleteShader(fragment);
    if (!program)
    {
        glDeleteBuffers(1, &buffer);
        glDeleteTextures(1, &texture);
        m_texture = m_buffer = 0;
        return false;
    }
    m_program = program;
    m_projection = glGetUniformLocation(program, "projection");
    // The sampler reads texture unit 0. A program's uniforms belong to the
    // program, so this needs setting only once (draw() binds it next).
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "atlasTexture"), 0);
    return true;
}

void ui::GuiRenderer::draw(const Gui &gui)
{
    if (m_failed)
        return;
    triangles(gui.quads(), m_vertices);
    if (m_vertices.empty())
        return;

    // Everything changed below is put back after: the current colour is in
    // GL_CURRENT_BIT (drawing with a colour array leaves it undefined), the
    // texture unit and bindings in GL_TEXTURE_BIT, the unpack alignment
    // make() sets in GL_CLIENT_PIXEL_STORE_BIT. The program and the array
    // buffer are in no attribute group, so they are read and set back.
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT | GL_COLOR_BUFFER_BIT |
                 GL_VIEWPORT_BIT);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT | GL_CLIENT_PIXEL_STORE_BIT);
    GLint program = 0, arrayBuffer = 0;
    if (GLAD_GL_VERSION_2_0)
    {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
    }
    if (m_program == 0 && !make())
    {
        m_failed = true; // the interface stays undrawn; the error is on stderr
        if (GLAD_GL_VERSION_2_0)
            glUseProgram(static_cast<GLuint>(program));
        glPopClientAttrib();
        glPopAttrib();
        return;
    }
    glViewport(0, 0, gui.pixelWidth(), gui.pixelHeight());
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST); // still applies after a GLSL 1.20 fragment shader
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(m_program);
    float projection[16];
    gui.projection(projection);
    glUniformMatrix4fv(m_projection, 1, GL_FALSE, projection);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_texture);

    // The whole frame's vertices in one go: STREAM_DRAW tells the driver
    // they are written once and drawn once.
    glBindBuffer(GL_ARRAY_BUFFER, m_buffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_vertices.size() * sizeof(Vertex)),
                 m_vertices.data(), GL_STREAM_DRAW);
    const GLsizei stride = sizeof(Vertex);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, stride, reinterpret_cast<const void *>(offsetof(Vertex, x)));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, stride, reinterpret_cast<const void *>(offsetof(Vertex, u)));
    glEnableClientState(GL_COLOR_ARRAY);
    glColorPointer(4, GL_UNSIGNED_BYTE, stride,
                   reinterpret_cast<const void *>(offsetof(Vertex, color)));
    glDisableClientState(GL_NORMAL_ARRAY);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size()));

    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(arrayBuffer));
    glUseProgram(static_cast<GLuint>(program));
    glPopClientAttrib();
    glPopAttrib();
}
