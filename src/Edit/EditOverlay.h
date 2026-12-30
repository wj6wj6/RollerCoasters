/************************************************************************
     File:        EditOverlay.h

     Comment:     The editing aids drawn over the scene (the move handles,
                  Track > Samples, the place marker, the Fly crosshair) as
                  the interface's own triangles (ui::Vertex, window pixels),
                  without OpenGL: step 10g of the move to Vulkan
                  (docs/adr/0022).

                  They used to be OpenGL lines and points drawn in the
                  world with the depth test off (glLineWidth, glPointSize,
                  GL_LINE_SMOOTH); Vulkan has no wide or smooth lines on
                  every card. Here each world position is taken through
                  the camera to a pixel (the line cut where it passes
                  behind the eye first), and a line becomes a band that
                  many pixels wide with a pixel's soft edge, a dot a disc
                  or a square. The result goes under the menus with
                  Gui::shapes(), so both renderers draw it as they draw
                  the interface (GuiGl, VulkanGui).

                  tests/EditingAidsCheck.cpp checks where things land.

*************************************************************************/
#pragma once

#include <vector>

#include "TransformGizmo.h"
#include "Ui/Gui.h"

namespace EditOverlay
{
// A colour from OpenGL's 0..1 floats.
ui::Color colour(float r, float g, float b, float a = 1.0f);

class Painter
{
  public:
    // Adds to `out` (it is not cleared), seen by `camera`.
    Painter(const TransformGizmo::Camera &camera, std::vector<ui::Vertex> &out);

    // What follows is hidden by what stands before it (Vulkan only), or over
    // everything again, as it is at first. A light is seen as if it were
    // `nearer` units closer to the eye, so that its own lamp does not hide it.
    void inWorld(float nearer)
    {
        m_hides = true;
        m_nearer = nearer;
    }
    void onTop()
    {
        m_hides = false;
    }

    // In the world: a line `width` pixels wide,
    // a dot `size` pixels across (round, or square as OpenGL's points
    // without smoothing), a flat convex polygon of 3 to 6 corners.
    void line(const float a[3], const float b[3], float width, ui::Color c);
    void dot(const float p[3], float size, ui::Color c, bool round);
    void polygon(const float (*corners)[3], int count, ui::Color c);

    // The same in window pixels (y down from the top left).
    void flatLine(float ax, float ay, float bx, float by, float width, ui::Color c);
    void flatDot(float x, float y, float size, ui::Color c, bool round);

    // Where a world position lands in window pixels; false behind the eye.
    bool toScreen(const float p[3], float &x, float &y) const;

    // Whether that pixel is in the window.
    bool inWindow(float x, float y) const;
    int viewportHeight() const
    {
        return m_camera.viewport[3];
    }

  private:
    // (the two or three depths of the shape being drawn)
    struct Depths
    {
        float a = 0.0f, b = 0.0f, c = 0.0f;
    };
    void triangle(float ax, float ay, float bx, float by, float cx, float cy, ui::Color ca,
                  ui::Color cb, ui::Color cc, const Depths &depths);
    void band(float ax, float ay, float bx, float by, float width, ui::Color c, float da, float db);
    void disc(float x, float y, float size, ui::Color c, bool round, float depth);
    float depthOf(const double clip[4]) const;
    void screenOf(const double clip[4], float &x, float &y) const;

    const TransformGizmo::Camera &m_camera;
    double m_clip[16]; // projection x view
    std::vector<ui::Vertex> &m_out;
    bool m_hides = false;
    float m_nearer = 0.0f;
};
} // namespace EditOverlay
