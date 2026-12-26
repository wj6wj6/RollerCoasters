/************************************************************************
     File:        GlProgram.h

     Comment:     A linked OpenGL program and its uniforms, set by name.
                  They are looked up once, when it is given its program, so
                  a uniform set each frame asks the driver for nothing.
                  SeaUniforms writes through it, as it writes Vulkan's
                  uniform blocks.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "SeaUniforms.h"

class GlProgram final : public SeaUniforms::Setter
{
  public:
    // Takes a linked program (0: none) and finds its uniforms.
    void set(unsigned int program);
    bool made() const
    {
        return m_program != 0;
    }
    void use() const;

    // Below: the program in use. A name the program does not have is passed
    // over, as the compiler drops the uniforms a shader never reads.
    void floats(const char *name, const float *values, int count) const override;
    void integer(const char *name, int value) const override;
    // Binds a 2D texture to a unit (left the active one) and has the
    // sampler `name` read it.
    void texture(const char *name, int unit, unsigned int texture) const;

  private:
    struct Uniform
    {
        std::string name;
        int location = -1;
        int floats = 0; // in one element of it; 0: an int or a sampler
        bool array = false;
    };
    const Uniform *find(const char *name) const;

    unsigned int m_program = 0;
    std::vector<Uniform> m_uniforms; // by name
};
