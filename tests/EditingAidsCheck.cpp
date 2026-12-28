// Checks the editing aids without a graphics card (step 10g): the control point's shape and
// the line of sight that picks a point (ControlPointShape), and the overlay painter that turns
// the move handles and the other aids into the interface's triangles (EditOverlay, Gui::shapes).
#include "ControlPoint.H"
#include "ControlPointShape.h"
#include "EditOverlay.h"
#include "Expect.h"
#include "MatrixMath.h"
#include "Track.H"
#include "TransformGizmo.h"
#include "Ui/Gui.h"

#include <cmath>
#include <cstdio>

namespace
{
const int kWidth = 800, kHeight = 600;

// A camera at `eye` looking at `at`, y up, 45 degrees, kWidth x kHeight pixels.
TransformGizmo::Camera camera(float ex, float ey, float ez, float ax, float ay, float az)
{
    float projection[16], view[16];
    perspective(45.0f, static_cast<float>(kWidth) / kHeight, 1.0f, 500.0f, projection);
    const float eye[3] = {ex, ey, ez}, at[3] = {ax, ay, az}, up[3] = {0.0f, 1.0f, 0.0f};
    lookAt(eye, at, up, view);
    TransformGizmo::Camera c = {};
    for (int i = 0; i < 16; ++i)
    {
        c.projection[i] = projection[i];
        c.view[i] = view[i];
    }
    c.viewport[2] = kWidth;
    c.viewport[3] = kHeight;
    return c;
}

bool near(float a, float b, float within)
{
    return std::fabs(a - b) <= within;
}

bool finite(const std::vector<ui::Vertex> &v)
{
    for (const ui::Vertex &x : v)
        if (!std::isfinite(x.x) || !std::isfinite(x.y) || std::fabs(x.x) > 1.0e6f ||
            std::fabs(x.y) > 1.0e6f)
            return false;
    return true;
}

void checkShape()
{
    const std::vector<TrainModel::Vertex> &shape = ControlPointShape::vertices();
    expect(shape.size() == 36, "the shape is 9 quads (5 sides of the box, 4 of the pyramid)");
    bool unit = true;
    for (const TrainModel::Vertex &v : shape)
    {
        const float length = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] +
                                       v.normal[2] * v.normal[2]);
        unit = unit && near(length, 1.0f, 1.0e-4f);
    }
    expect(unit, "every normal is 1 long");

    // Up (0, 1, 0): only moved. Turned to point along x: the tip, 6 up in
    // its own coordinates, is 6 along x in the world's.
    const ControlPoint upright(Pnt3f(3.0f, 4.0f, 5.0f));
    float m[16];
    ControlPointShape::model(upright, m);
    expect(near(m[0], 1.0f, 1e-5f) && near(m[5], 1.0f, 1e-5f) && near(m[12], 3.0f, 1e-5f) &&
               near(m[13], 4.0f, 1e-5f) && near(m[14], 5.0f, 1e-5f),
           "an upright point's matrix only moves it");
    const ControlPoint sideways(Pnt3f(0.0f, 0.0f, 0.0f), Pnt3f(1.0f, 0.0f, 0.0f));
    ControlPointShape::model(sideways, m);
    const float tip[3] = {0.0f, 6.0f, 0.0f};
    float world[3];
    transformPoint(m, tip, world);
    expect(near(world[0], 6.0f, 1e-4f) && near(world[1], 0.0f, 1e-4f) &&
               near(world[2], 0.0f, 1e-4f),
           "a point turned to x has its tip along x");
    // turned from the menu (R+X and the rest), orient is not made 1 long
    // again, and y can come out a hair past 1
    ControlPoint longUp(Pnt3f(1.0f, 2.0f, 3.0f));
    longUp.orient = Pnt3f(0.0f, 1.0000001f, 0.0f);
    ControlPointShape::model(longUp, m);
    bool numbers = true;
    for (float v : m)
        numbers = numbers && std::isfinite(v);
    expect(numbers && near(m[5], 1.0f, 1e-5f), "an up a hair longer than 1 still gives a matrix");
    const ControlPoint back(Pnt3f(0.0f, 0.0f, 0.0f), Pnt3f(0.0f, 0.0f, -1.0f));
    ControlPointShape::model(back, m);
    transformPoint(m, tip, world);
    expect(near(world[2], -6.0f, 1e-4f), "... and one turned to -z along -z");

    // Lines of sight straight down: onto the tip, onto the box's corner
    // (no top there: the pyramid's side), past it.
    const double down[3] = {0.0, -1.0, 0.0};
    const double overTip[3] = {0.0, 20.0, 0.0}, overCorner[3] = {1.9, 20.0, 1.9},
                 past[3] = {2.2, 20.0, 0.0};
    const double overUpright[3] = {3.0, 20.0, 5.0};
    double distance = 0.0;
    expect(ControlPointShape::hit(upright, overUpright, down, distance) &&
               std::fabs(distance - 10.0) < 1e-4,
           "a line down onto an upright point meets its tip (6 above it)");
    expect(ControlPointShape::hit(ControlPoint(Pnt3f(0, 0, 0)), overCorner, down, distance) &&
               distance > 13.0 && distance < 18.0,
           "... near a corner, the pyramid's side");
    expect(!ControlPointShape::hit(ControlPoint(Pnt3f(0, 0, 0)), past, down, distance),
           "... and misses beside the box");
    expect(ControlPointShape::hit(ControlPoint(Pnt3f(0, 0, 0)), overTip, down, distance),
           "the shape is met from any side (from below too)");
    const double up[3] = {0.0, 1.0, 0.0}, under[3] = {0.0, -20.0, 0.0};
    expect(ControlPointShape::hit(ControlPoint(Pnt3f(0, 0, 0)), under, up, distance) &&
               std::fabs(distance - 18.0) < 1e-4,
           "... the box's bottom 2 below the point");

    CTrack track;
    track.points.clear();
    track.points.push_back(ControlPoint(Pnt3f(0, 0, 0)));
    track.points.push_back(ControlPoint(Pnt3f(10, 0, 0)));
    std::vector<TrainModel::Part> parts;
    ControlPointShape::parts(track, 1, parts);
    expect(parts.size() == 2 && parts[0].count == 36 && parts[0].picture == -1 &&
               parts[0].colour[0] == 215 && parts[1].colour[1] == 150 &&
               near(parts[1].model[12], 10.0f, 1e-5f),
           "one part a point, the selected one orange, each at its point");
}

void checkPick()
{
    // Two points on one line of sight, the far one first in the list: the
    // near one is picked (OpenGL's pick window took the first drawn).
    CTrack track;
    track.points.clear();
    track.points.push_back(ControlPoint(Pnt3f(0, 0, -40)));
    track.points.push_back(ControlPoint(Pnt3f(0, 0, 0)));
    track.points.push_back(ControlPoint(Pnt3f(30, 0, 0), Pnt3f(1, 1, 0)));
    const TransformGizmo::Camera cam = camera(0.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f);
    float x = 0.0f, y = 0.0f;
    std::vector<ui::Vertex> unused;
    const EditOverlay::Painter painter(cam, unused);
    const float origin[3] = {0.0f, 0.0f, 0.0f};
    expect(painter.toScreen(origin, x, y) && near(x, 400.0f, 0.01f) && near(y, 300.0f, 0.01f),
           "the camera looks at the middle of the window");
    expect(ControlPointShape::pick(track, cam, 400, 300) == 1,
           "of two points behind one another the nearer is picked");

    // The box is 4 wide; at 60 away it is this many pixels across.
    const float corner[3] = {2.0f, 0.0f, 2.0f};
    float cx = 0.0f, cy = 0.0f;
    painter.toScreen(corner, cx, cy);
    const int edge = static_cast<int>(std::ceil(cx));
    expect(ControlPointShape::pick(track, cam, edge + 1, 300) == 1,
           "a pixel just beside a point still picks it (OpenGL's 5 x 5 window)");
    expect(ControlPointShape::pick(track, cam, edge + 1, 300, 0) == -1,
           "... but not without the slack");
    expect(ControlPointShape::pick(track, cam, edge + 6, 300) == -1, "farther off: nothing");

    // The tilted point: its tip leans towards +x, +y.
    const float tip[3] = {30.0f + 4.24f * 0.99f, 4.24f * 0.99f, 0.0f};
    painter.toScreen(tip, x, y);
    expect(ControlPointShape::pick(track, cam, static_cast<int>(x), static_cast<int>(y)) == 2,
           "a tilted point is picked by its tip");

    // Aiming near is enough (pickNear), measured on screen from the shape.
    expect(ControlPointShape::pickNear(track, cam, 400, 300, 30.0f) == 1,
           "aimed at: of two behind one another the nearer");
    expect(ControlPointShape::pickNear(track, cam, 400 - 29, 300, 30.0f) == 1 &&
               ControlPointShape::pickNear(track, cam, 400 - 31, 300, 30.0f) == -1,
           "aimed beside a point: picked within the reach, not past it");
    expect(ControlPointShape::pickNear(track, cam, static_cast<int>(x) + 20,
                                       static_cast<int>(y) - 20, 30.0f) == 2,
           "... measured from the tip too");
    const TransformGizmo::Camera away = camera(0.0f, 0.0f, -60.0f, 0.0f, 0.0f, -120.0f);
    expect(ControlPointShape::pickNear(track, away, 400, 300, 300.0f) == -1,
           "points behind the camera are not picked");
    CTrack nearFirst = track;
    nearFirst.points[0] = track.points[1];
    nearFirst.points[1] = track.points[0];
    expect(ControlPointShape::pickNear(nearFirst, cam, 400 - 29, 300, 30.0f) == 0,
           "aimed beside two behind one another: the nearer, in either order");
    // The Top camera's depth runs the other way: the higher of two is in front.
    TransformGizmo::Camera top = {};
    float projection[16], view[16];
    ortho(-100.0f * kWidth / kHeight, 100.0f * kWidth / kHeight, -100.0f, 100.0f, 230.0f, -400.0f,
          projection);
    rotationX(-90.0f, view);
    for (int i = 0; i < 16; ++i)
    {
        top.projection[i] = projection[i];
        top.view[i] = view[i];
    }
    top.viewport[2] = kWidth;
    top.viewport[3] = kHeight;
    CTrack stacked;
    stacked.points.assign(2, ControlPoint(Pnt3f(0, 10, 0)));
    stacked.points[1].pos.y = 60.0f;
    CTrack stackedHighFirst = stacked;
    stackedHighFirst.points[0].pos.y = 60.0f;
    stackedHighFirst.points[1].pos.y = 10.0f;
    expect(ControlPointShape::pickNear(stacked, top, 400, 300, 30.0f) == 1 &&
               ControlPointShape::pickNear(stacked, top, 420, 300, 30.0f) == 1 &&
               ControlPointShape::pickNear(stackedHighFirst, top, 420, 300, 30.0f) == 0,
           "from the top, aimed at or beside two above one another: the higher");
    // 4 ahead and leaning towards the eye, its tip is behind it
    CTrack leaning;
    leaning.points.assign(1, ControlPoint(Pnt3f(4, 0, 56), Pnt3f(0, 0, 1)));
    const float base[3] = {4.0f, 0.0f, 56.0f};
    painter.toScreen(base, x, y);
    expect(ControlPointShape::pick(leaning, cam, static_cast<int>(x) - 500, 300, 0) == -1 &&
               ControlPointShape::pickNear(leaning, cam, static_cast<int>(x) - 500, 300, 510.0f) ==
                   0,
           "a point whose tip is behind the camera is still picked by its middle");
    // The other way round: the middle on the eye's plane or behind it, the tip
    // ahead, and a far point at the same place on screen.
    for (const float behind : {0.0f, 1.0f})
    {
        CTrack passing;
        passing.points.assign(1, ControlPoint(Pnt3f(4, 0, 60.0f + behind), Pnt3f(0, 0, -1)));
        const float ahead = 6.0f - behind;
        passing.points.push_back(ControlPoint(Pnt3f(4.0f * 100.0f / ahead, 0, -40)));
        const float end[3] = {4.0f, 0.0f, 60.0f - ahead};
        painter.toScreen(end, x, y);
        const int px = static_cast<int>(x), py = static_cast<int>(y) + 25;
        expect(ControlPointShape::pick(passing, cam, px, py, 0) == -1 &&
                   ControlPointShape::pickNear(passing, cam, px, py, 30.0f) == 0,
               "a point whose tip alone is ahead wins over a far one behind it");
    }
}

void checkPainter()
{
    const TransformGizmo::Camera cam = camera(0.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f);
    std::vector<ui::Vertex> out;
    EditOverlay::Painter painter(cam, out);
    const float centre[3] = {0.0f, 0.0f, 0.0f};

    painter.flatLine(100.0f, 100.0f, 200.0f, 100.0f, 3.0f, EditOverlay::colour(1, 0, 0));
    bool across = out.size() == 18;
    float lowest = 1e9f, highest = -1e9f;
    for (const ui::Vertex &v : out)
    {
        lowest = std::fmin(lowest, v.y);
        highest = std::fmax(highest, v.y);
    }
    expect(across && near(lowest, 98.0f, 1e-4f) && near(highest, 102.0f, 1e-4f),
           "a line 3 pixels wide: a solid band 2 across with a pixel fading off each side");
    bool fades = true;
    for (const ui::Vertex &v : out)
        fades = fades &&
                (near(std::fabs(v.y - 100.0f), 2.0f, 1e-4f) ? v.color.a == 0 : v.color.a == 255);
    expect(fades, "... clear at its edges, solid inside");

    out.clear();
    const float a[3] = {-5.0f, 0.0f, 0.0f}, b[3] = {5.0f, 0.0f, 0.0f};
    painter.line(a, b, 2.0f, EditOverlay::colour(1, 1, 1));
    float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
    painter.toScreen(a, ax, ay);
    painter.toScreen(b, bx, by);
    bool ends = !out.empty();
    for (const ui::Vertex &v : out)
        ends = ends && v.x >= ax - 0.01f && v.x <= bx + 0.01f && near(v.y, 300.0f, 1.6f);
    expect(ends, "a line in the world lands between its ends' pixels");

    // From in front of the camera to far behind it: cut at the near plane,
    // nothing at infinity or turned round.
    out.clear();
    const float ahead[3] = {5.0f, 0.0f, 0.0f}, behind[3] = {5.0f, 0.0f, 200.0f};
    painter.line(ahead, behind, 2.0f, EditOverlay::colour(1, 1, 1));
    painter.toScreen(ahead, ax, ay);
    bool cut = !out.empty() && finite(out);
    for (const ui::Vertex &v : out)
        cut = cut && v.x >= ax - 1.6f; // goes off to the right, towards the eye's side
    expect(cut, "a line passing behind the eye is cut where it does");
    out.clear();
    const float behind2[3] = {-5.0f, 0.0f, 100.0f};
    painter.line(behind, behind2, 2.0f, EditOverlay::colour(1, 1, 1));
    painter.dot(behind, 10.0f, EditOverlay::colour(1, 1, 1), true);
    expect(out.empty(), "a line or dot all behind the eye draws nothing");
    float sx = 0.0f, sy = 0.0f;
    expect(!painter.toScreen(behind, sx, sy), "... and has no place on screen");

    // A polygon half behind the eye: what is in front, nothing turned round.
    out.clear();
    const float square[4][3] = {{-3, -3, 0}, {3, -3, 0}, {3, -3, 120}, {-3, -3, 120}};
    painter.polygon(square, 4, EditOverlay::colour(0, 1, 0, 0.35f));
    expect(!out.empty() && out.size() % 3 == 0 && finite(out) && out[0].color.a == 89,
           "a polygon half behind the eye is cut, see-through as asked");

    out.clear();
    painter.dot(centre, 12.0f, EditOverlay::colour(1, 0.62f, 0.16f), true);
    float far = 0.0f;
    for (const ui::Vertex &v : out)
        far = std::fmax(far, std::hypot(v.x - 400.0f, v.y - 300.0f));
    expect(near(far, 6.5f, 1e-3f), "a round dot 12 across reaches 6 and a soft half pixel");
    out.clear();
    painter.dot(centre, 8.0f, EditOverlay::colour(0, 0, 0), false);
    expect(out.size() == 6 && near(out[0].x, 396.0f, 1e-3f) && near(out[2].y, 304.0f, 1e-3f),
           "a square dot 8 across");

    // The handles: planes, arrows and the dot; a held axis: its line alone.
    out.clear();
    const float position[3] = {0.0f, 0.0f, 0.0f};
    const float size = TransformGizmo::worldSize(cam, position, 90.0f);
    TransformGizmo::draw(painter, position, size, TransformGizmo::NONE, false);
    const size_t handles = out.size();
    expect(handles > 500 && finite(out), "the handles are drawn");
    out.clear();
    TransformGizmo::draw(painter, position, size, TransformGizmo::AXIS_X, true);
    expect(!out.empty() && out.size() < handles && finite(out),
           "moving along x from the keyboard: its line and the dot");
}

void checkGui()
{
    ui::Gui gui;
    gui.beginFrame(kWidth, kHeight);
    const std::vector<ui::Vertex> shape = {
        {1, 2, 0, 0, ui::kWhite}, {3, 4, 0, 0, ui::kWhite}, {5, 6, 0, 0, ui::kWhite}};
    gui.fill({0, 0, 10, 10}, ui::kGrey);
    gui.shapes(shape);
    std::vector<ui::Vertex> all;
    ui::triangles(gui, all);
    std::vector<ui::Vertex> quads;
    ui::triangles(gui.quads(), quads);
    expect(all.size() == quads.size() + 3 && all[0].x == 1.0f && all[2].y == 6.0f,
           "the shapes come first, under the widgets");
    gui.beginFrame(kWidth, kHeight);
    expect(gui.shapes().empty(), "a new frame starts without them");
}
} // namespace

int main()
{
    checkShape();
    checkPick();
    checkPainter();
    checkGui();
    if (failures)
    {
        std::printf("EditingAidsCheck: %d FAILED\n", failures);
        return 1;
    }
    std::printf("EditingAidsCheck: all passed\n");
    return 0;
}
