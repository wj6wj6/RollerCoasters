/************************************************************************
     File:        SubdivisionSurface.h

     Comment:     Catmull-Clark subdivision surfaces: a coarse mesh of
                  quads (the control cage) becomes a smooth one by cutting
                  every quad into four and moving the vertices, as often as
                  wanted; repeated for ever it tends to a surface that is
                  smooth everywhere (a B-spline surface but for the few
                  vertices where not four faces meet).

                  One step (E. Catmull and J. Clark, 1978):

                    face point     the middle of the face's four corners
                    edge point     the mean of the edge's two ends and the
                                   face points on its two sides
                    vertex point   (Q + 2 R + (n - 3) P) / n: P the vertex,
                                   n the faces round it, Q the mean of their
                                   face points, R the mean of the middles of
                                   its edges

                  An edge can be a crease with a sharpness (T. DeRose, M.
                  Kass and T. Truong, 1998, what Pixar's models use): for
                  that many steps it follows the rules of a curve instead
                  (its middle; (a + 6 P + b) / 8 at its vertices; a vertex
                  where three or more meet stays), then the smooth rules, so
                  the edge comes out rounded, the tighter the sharper. An
                  edge with one face (the rim of an open mesh) is a crease
                  for ever.

                  Pictures are laid on by face (uv), cut in the middle with
                  it, so a face's part of the picture stays its own.

                  No OpenGL here: tests/SubdivisionSurfaceCheck.cpp checks
                  it. TrainModel makes the smooth train with it
                  (docs/adr/0036).

*************************************************************************/
#pragma once

#include <array>
#include <functional>
#include <vector>

namespace SubdivisionSurface
{
using Point = std::array<float, 3>;

// Four corners (numbers of Mesh::points), counter-clockwise seen from
// outside, each with its place in the picture. `tag` is the caller's: the
// four faces a face is cut into keep it.
struct Face
{
    std::array<int, 4> corner = {};
    std::array<std::array<float, 2>, 4> uv = {};
    int tag = 0;
};

// The edge between two points stays sharp for `sharpness` steps (a part of
// one: between the two rules).
struct Crease
{
    int a = 0, b = 0;
    float sharpness = 0.0f;
};

struct Mesh
{
    std::vector<Point> points;
    std::vector<Face> faces;
    std::vector<Crease> creases;
};

// The mesh after `times` steps (0: as it is).
Mesh subdivide(const Mesh &cage, int times = 1);

// The normal at each corner of each face, in the faces' order: the mean of
// the faces round the vertex (the bigger ones count more), not across an
// edge that is still a crease.
std::vector<std::array<Point, 4>> normals(const Mesh &mesh);

// The smallest box round the points.
void bounds(const Mesh &mesh, Point &low, Point &high);

// Moves and stretches the mesh so its box is the one given. The surface
// shrinks inside its cage; as the steps are sums that a stretch passes
// through unchanged, this is the same as having stretched the cage.
void fit(Mesh &mesh, const Point &low, const Point &high);

// Which way a face of a cellCage() looks, its tag.
enum Side
{
    Left, // -x
    Right,
    Bottom, // -y
    Top,
    Back, // -z
    Front
};

// A cage round some cells of a grid cut at x, y and z (rising): the faces
// between a filled cell and an empty one or the outside. One cell is a
// box; more cuts keep the smooth shape nearer to the cage.
Mesh cellCage(const std::vector<float> &x, const std::vector<float> &y, const std::vector<float> &z,
              const std::function<bool(int, int, int)> &filled = nullptr);
} // namespace SubdivisionSurface
