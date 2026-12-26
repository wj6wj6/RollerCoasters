/************************************************************************
     File:        GlProgram.cpp

     Comment:     See GlProgram.h.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "GlProgram.h"

namespace
{
int floatsIn(GLenum type)
{
    switch (type)
    {
    case GL_FLOAT:
        return 1;
    case GL_FLOAT_VEC2:
        return 2;
    case GL_FLOAT_VEC3:
        return 3;
    case GL_FLOAT_VEC4:
        return 4;
    case GL_FLOAT_MAT4:
        return 16;
    default:
        return 0;
    }
}
} // namespace

void GlProgram::set(unsigned int program)
{
    m_program = program;
    m_uniforms.clear();
    if (!program)
        return;
    GLint count = 0;
    glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
    for (GLint i = 0; i < count; ++i)
    {
        char name[128] = {};
        GLint size = 0;
        GLenum type = 0;
        glGetActiveUniform(program, static_cast<GLuint>(i), static_cast<GLsizei>(sizeof(name)),
                           nullptr, &size, &type, name);
        Uniform uniform;
        uniform.location = glGetUniformLocation(program, name);
        if (uniform.location < 0) // (OpenGL's own, gl_ModelViewMatrix)
            continue;
        uniform.name = name;
        uniform.name = uniform.name.substr(0, uniform.name.find('[')); // (an array's: "uLayerA[0]")
        uniform.floats = floatsIn(type);
        uniform.array = size > 1 || uniform.name.size() < std::strlen(name);
        m_uniforms.push_back(uniform);
    }
    std::sort(m_uniforms.begin(), m_uniforms.end(),
              [](const Uniform &a, const Uniform &b) { return a.name < b.name; });
}

void GlProgram::use() const
{
    glUseProgram(m_program);
}

const GlProgram::Uniform *GlProgram::find(const char *name) const
{
    const auto at =
        std::lower_bound(m_uniforms.begin(), m_uniforms.end(), name,
                         [](const Uniform &u, const char *wanted) { return u.name < wanted; });
    return at != m_uniforms.end() && at->name == name ? &*at : nullptr;
}

void GlProgram::floats(const char *name, const float *values, int count) const
{
    const Uniform *uniform = find(name);
    if (!uniform)
        return;
    // (elements: more than one only for an array; the driver may have cut
    // its unread end off, and passes those over)
    const GLsizei elements = uniform->floats > 0 ? count / uniform->floats : 0;
    if (elements < 1 || elements * uniform->floats != count || (elements > 1 && !uniform->array))
    {
        fprintf(stderr, "GlProgram: %s is not %d floats\n", name, count);
        return;
    }
    switch (uniform->floats)
    {
    case 1:
        glUniform1fv(uniform->location, elements, values);
        break;
    case 2:
        glUniform2fv(uniform->location, elements, values);
        break;
    case 3:
        glUniform3fv(uniform->location, elements, values);
        break;
    case 4:
        glUniform4fv(uniform->location, elements, values);
        break;
    default:
        glUniformMatrix4fv(uniform->location, elements, GL_FALSE, values);
        break;
    }
}

void GlProgram::integer(const char *name, int value) const
{
    const Uniform *uniform = find(name);
    if (!uniform)
        return;
    if (uniform->floats > 0)
    {
        fprintf(stderr, "GlProgram: %s is not one int\n", name);
        return;
    }
    glUniform1i(uniform->location, value);
}

void GlProgram::texture(const char *name, int unit, unsigned int texture) const
{
    glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
    glBindTexture(GL_TEXTURE_2D, texture);
    integer(name, unit);
}
