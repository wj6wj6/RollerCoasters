/************************************************************************
     File:        ControlPointShape.h

     Comment:     A control point's shape as data, without OpenGL (step
                  10g of the move to Vulkan, docs/adr/0022): a box 4 wide
                  with no top and a pyramid on it whose tip shows which
                  way the point is up (ControlPoint::orient), as
                  ControlPoint::draw() has always drawn it.

                  vertices() are its corners in the point's own
                  coordinates and model() the matrix that takes them to
                  the world's: OpenGL draws them (ControlPoint::draw) and
                  VulkanRide draws the same ones (parts()).

                  pick() finds the point under the mouse by following the
                  line of sight through the pixel into these same
                  triangles, the nearest one hit winning. It replaces
                  OpenGL's GL_SELECT, which drew every point again into a
                  5 x 5 pixel window and took the first one drawn there
                  (not the nearest), and which Vulkan does not have.
                  tests/EditingAidsCheck.cpp checks it.

*************************************************************************/
#pragma once

#include <vector>

#include "TrainModel.h"
#include "TransformGizmo.h"

class ControlPoint;
class CTrack;

namespace ControlPointShape
{
// Half the box's width; the pyramid's tip is 3 times as high.
constexpr float kSize = 2.0f;

// The shape as quads, 4 corners each (the pyramid's sides are triangles:
// their last corner is the third again), in the point's own coordinates,
// with their normals. 9 quads, 36 corners.
const std::vector<TrainModel::Vertex> &vertices();

// The point's coordinates to the world's, column major: moved to the
// point, then turned so that its up (y) is orient, as ControlPoint::draw()
// turned OpenGL's matrix (glTranslatef, glRotatef about y, then about z).
void model(const ControlPoint &point, float out[16]);

// The colours ControlPoint::draw() is given: grey, the selected one orange.
void colour(bool selected, unsigned char out[3]);

// One part for each control point (TrainModel::Part, picture -1: the
// colour alone), `first` counting from the start of vertices().
void parts(const CTrack &track, int selected, std::vector<TrainModel::Part> &out);

// How far along the line from `origin` in the unit `direction` it meets the
// point's shape; false when it misses.
bool hit(const ControlPoint &point, const double origin[3], const double direction[3],
         double &distance);

// The control point under window pixel (mouseX, mouseY) (y down, as the
// window reports it): the nearest one any line of sight within
// `slackPixels` of the pixel meets, as OpenGL's 5 x 5 pick window did;
// -1 when there is none.
int pick(const CTrack &track, const TransformGizmo::Camera &camera, int mouseX, int mouseY,
         int slackPixels = 2);

// The same for aiming rather than pointing (the Fly crosshair, the middle
// button): the point the pixel is on, else the one whose shape, from its
// middle to its tip, is nearest on screen, if within `reachPixels`; so a far
// point, a few pixels large, is as easy to aim at as a near one. -1: none.
int pickNear(const CTrack &track, const TransformGizmo::Camera &camera, int mouseX, int mouseY,
             float reachPixels);
} // namespace ControlPointShape
