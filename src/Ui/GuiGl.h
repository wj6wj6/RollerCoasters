/************************************************************************
     File:        GuiGl.h

     Comment:     Draws a Gui frame with OpenGL: uploads the UiAtlas once
                  (nearest filtering, so the pixels stay sharp at any GUI
                  scale), then each frame puts the frame's vertices
                  (ui::triangles) in a vertex buffer and draws them with a
                  small shader, over whatever is on screen.

                  Step 4 of the move to Vulkan (docs/adr/0022): it used to
                  send each corner with glBegin/glVertex and set up the
                  pixel projection with glOrtho on OpenGL's matrix stack.
                  Now the vertices and the matrix (Gui::projection) are the
                  program's own data, and VulkanGui.h draws the same ones
                  with the same shader written for Vulkan.

                  Call with the GL context current. The texture, buffer and
                  shader belong to that context: after the context is made
                  again, call forget() so the next draw makes new ones.

*************************************************************************/
#pragma once

#include <vector>

#include "Gui.h"

namespace ui
{
class GuiRenderer
{
  public:
    void draw(const Gui &gui);
    // The context that held them is gone (or about to go).
    void forget()
    {
        m_texture = m_buffer = m_program = 0;
        m_failed = false;
    }

  private:
    bool make();

    unsigned int m_texture = 0;
    unsigned int m_buffer = 0;  // the vertices, written again each frame
    unsigned int m_program = 0; // GuiShaders.h's OpenGL shader
    int m_projection = -1;      // where its matrix goes
    bool m_failed = false;      // the shader did not build: said once, not retried
    std::vector<Vertex> m_vertices;
};
} // namespace ui
