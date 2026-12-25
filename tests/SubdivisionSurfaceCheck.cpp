// Checks the Catmull-Clark subdivision surfaces (src/Track/SubdivisionSurface.*) against what is known
// of them: the counts, where a cube's vertices go, flat and regular meshes, creases, rims and
// pictures; and the smooth train made with them (TrainModel::setSubdivision): closed, looking
// outwards, filling the boxes it replaces, with the plain train as it was.
#include "EditOverlay.h"
#include "MatrixMath.h"
#include "SubdivisionSurface.h"
#include "Track.H"
#include "TrainModel.h"
#include "TransformGizmo.h"
#include "Ui/Gui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace SubdivisionSurface;

int failures = 0;

void expect(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::printf("%s FAILED\n", what.c_str());
        ++failures;
    }
}

bool close(float a, float b, float within = 1.0e-5f)
{
    return std::fabs(a - b) <= within;
}

bool at(const Point &p, float x, float y, float z, float within = 1.0e-5f)
{
    return close(p[0], x, within) && close(p[1], y, within) && close(p[2], z, within);
}

Mesh cube()
{
    return cellCage({-1, 1}, {-1, 1}, {-1, 1});
}

size_t edgeCount(const Mesh &mesh)
{
    std::set<std::pair<int, int>> edges;
    for (const Face &face : mesh.faces)
        for (size_t k = 0; k < 4; ++k)
            edges.insert(std::minmax(face.corner[k], face.corner[(k + 1) % 4]));
    return edges.size();
}

// Every edge has two faces and they run along it in opposite directions.
bool closedAndTurned(const Mesh &mesh)
{
    std::map<std::pair<int, int>, int> runs;
    for (const Face &face : mesh.faces)
        for (size_t k = 0; k < 4; ++k)
            ++runs[{face.corner[k], face.corner[(k + 1) % 4]}];
    for (const auto &run : runs)
        if (run.second != 1 || runs.count({run.first.second, run.first.first}) == 0)
            return false;
    return true;
}

// Six times the volume inside, positive when the faces look outwards.
float volume(const Mesh &mesh)
{
    float sum = 0.0f;
    for (const Face &face : mesh.faces)
        for (int half = 0; half < 2; ++half)
        {
            const Point &a = mesh.points[static_cast<size_t>(face.corner[0])];
            const Point &b =
                mesh.points[static_cast<size_t>(face.corner[static_cast<size_t>(half + 1)])];
            const Point &c =
                mesh.points[static_cast<size_t>(face.corner[static_cast<size_t>(half + 2)])];
            sum += a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) +
                   a[2] * (b[0] * c[1] - b[1] * c[0]);
        }
    return sum;
}

void checkCube()
{
    const Mesh cage = cube();
    expect(cage.points.size() == 8 && cage.faces.size() == 6 && closedAndTurned(cage) &&
               close(volume(cage), 48.0f),
           "the cube's cage is closed and looks outwards");
    expect(subdivide(cage, 0).points == cage.points, "no steps change nothing");

    // V' = V + E + F, E' = 2 E + 4 F, F' = 4 F
    Mesh mesh = cage;
    for (int step = 1; step <= 4; ++step)
    {
        const size_t v = mesh.points.size(), e = edgeCount(mesh), f = mesh.faces.size();
        mesh = subdivide(mesh);
        expect(mesh.points.size() == v + e + f && edgeCount(mesh) == 2 * e + 4 * f &&
                   mesh.faces.size() == 4 * f && closedAndTurned(mesh) && volume(mesh) > 0.0f,
               "step " + std::to_string(step) + ": the counts, closed, looking outwards");
        expect(mesh.points.size() + mesh.faces.size() == edgeCount(mesh) + 2,
               "step " + std::to_string(step) + ": Euler's V - E + F = 2");
    }

    // the first step by hand: (1,1,1) goes to (Q + 2 R + 0 P) / 3 with
    // Q = 1/3 and R = 2/3 along each axis: 5/9
    const Mesh once = subdivide(cage);
    bool vertices = true, facePoints = true, edgePoints = true;
    for (size_t i = 0; i < 8; ++i)
        for (size_t k = 0; k < 3; ++k)
            vertices = vertices && close(once.points[i][k], cage.points[i][k] * 5.0f / 9.0f);
    for (size_t i = 8; i < 14; ++i)
        facePoints =
            facePoints && close(std::fabs(once.points[i][0]) + std::fabs(once.points[i][1]) +
                                    std::fabs(once.points[i][2]),
                                1.0f);
    for (size_t i = 14; i < 26; ++i)
        edgePoints =
            edgePoints && close(std::fabs(once.points[i][0]) + std::fabs(once.points[i][1]) +
                                    std::fabs(once.points[i][2]),
                                1.5f);
    expect(vertices && facePoints && edgePoints,
           "one step puts a cube's vertices at 5/9, its face points at 1, its edge points at 3/4");

    // for ever: a vertex of n = 3 tends to (n^2 P + 4 sum E + sum F) /
    // (n (n + 5)), a cube's (9 + 4 - 1) / 24 = 1/2
    const Mesh limit = subdivide(cage, 6);
    bool half = true;
    for (size_t i = 0; i < 8; ++i)
        for (size_t k = 0; k < 3; ++k)
            half = half && close(limit.points[i][k], cage.points[i][k] * 0.5f, 1.0e-3f);
    expect(half, "a cube's vertices tend to the half of where they were");

    // smooth: the normals turn less at each step, and point outwards
    float turn[2] = {};
    for (int which = 0; which < 2; ++which)
    {
        const Mesh &m = which == 0 ? once : limit;
        const auto n = normals(m);
        for (size_t f = 0; f < m.faces.size(); ++f)
            for (size_t k = 0; k < 4; ++k)
            {
                const Point &a = n[f][k], &b = n[f][(k + 1) % 4];
                const float cosine = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
                turn[which] = std::fmax(turn[which], 1.0f - cosine);
                const Point &p = m.points[static_cast<size_t>(m.faces[f].corner[k])];
                expect(a[0] * p[0] + a[1] * p[1] + a[2] * p[2] > 0.0f,
                       "a cube's normals point outwards");
            }
    }
    expect(turn[1] < 0.01f * turn[0], "the normals tend to a smooth surface's");
}

// Moving, turning or stretching the cage does the same to the surface.
void checkStretch()
{
    Mesh stretched = cellCage({0, 1, 2}, {0, 3}, {-1, 0});
    Mesh after = subdivide(stretched, 2);
    const auto move = [](Mesh &mesh) {
        for (Point &p : mesh.points)
            p = {3.0f * p[0] + p[1] - 2.0f, 0.5f * p[1] - p[2], p[2] + p[0] + 7.0f};
    };
    move(stretched);
    move(after);
    const Mesh moved = subdivide(stretched, 2);
    bool same = moved.points.size() == after.points.size();
    for (size_t i = 0; same && i < moved.points.size(); ++i)
        same = at(moved.points[i], after.points[i][0], after.points[i][1], after.points[i][2],
                  1.0e-4f);
    expect(same, "a stretch of the cage stretches the surface the same way");

    Mesh fitted = subdivide(cube(), 3);
    fit(fitted, {0, 1, 2}, {4, 6, 8});
    Point low, high;
    bounds(fitted, low, high);
    expect(at(low, 0, 1, 2) && at(high, 4, 6, 8, 1.0e-4f), "fit() fills the box");
}

// A flat open grid: stays flat, its middle even, its rim the rim's curve.
void checkOpenGrid()
{
    Mesh grid;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            grid.points.push_back({static_cast<float>(x), static_cast<float>(y), 0.0f});
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
        {
            Face face;
            const int i = y * 4 + x;
            face.corner = {i, i + 1, i + 5, i + 4};
            for (size_t k = 0; k < 4; ++k)
                for (size_t c = 0; c < 2; ++c)
                    face.uv[k][c] = grid.points[static_cast<size_t>(face.corner[k])][c] / 3.0f;
            grid.faces.push_back(face);
        }
    const Mesh once = subdivide(grid);
    bool flat = true;
    for (const Point &p : once.points)
        flat = flat && p[2] == 0.0f;
    expect(flat, "a flat mesh stays flat");
    expect(at(once.points[5], 1, 1, 0), "a regular vertex of an even grid stays");
    // rim vertices: (a + 6 P + b) / 8; the corner's two rim edges pull it in
    expect(at(once.points[1], 1, 0, 0) && at(once.points[0], 0.125f, 0.125f, 0),
           "an open mesh's rim follows the curve's rule");
    // the picture is cut evenly: each new face has a quarter of its face's
    bool even = true;
    for (const Face &face : once.faces)
        even = even && close(std::fabs(face.uv[2][0] - face.uv[0][0]), 1.0f / 6.0f) &&
               close(std::fabs(face.uv[2][1] - face.uv[0][1]), 1.0f / 6.0f);
    expect(even, "each quarter of a face has its quarter of the picture");
}

void checkCreases()
{
    // every edge sharp for ever: the cube stays a cube, its normals split
    Mesh hard = cube();
    for (const Face &face : cube().faces)
        for (size_t k = 0; k < 4; ++k)
            hard.creases.push_back({face.corner[k], face.corner[(k + 1) % 4], 100.0f});
    const Mesh still = subdivide(hard, 3);
    expect(close(volume(still), 48.0f, 1.0e-3f), "a cube of creases keeps its volume");
    bool square = true;
    const auto n = normals(still);
    for (const auto &face : n)
        for (const Point &p : face)
            square = square &&
                     close((std::max)({std::fabs(p[0]), std::fabs(p[1]), std::fabs(p[2])}), 1.0f);
    expect(square, "the normals are not smoothed across a crease");

    // the sharper, the fuller; a part of a step lies between two whole ones
    float before = volume(subdivide(cube(), 4));
    for (float sharpness : {0.5f, 1.0f, 1.5f, 2.0f, 3.0f})
    {
        Mesh cage = cube();
        for (const Face &face : cube().faces)
            for (size_t k = 0; k < 4; ++k)
                cage.creases.push_back({face.corner[k], face.corner[(k + 1) % 4], sharpness});
        const float now = volume(subdivide(cage, 4));
        expect(now > before && now < 48.0f, "a sharper cube is fuller");
        before = now;
    }

    // less than smooth is smooth
    Mesh below = cube();
    for (const Face &face : cube().faces)
        for (size_t k = 0; k < 4; ++k)
            below.creases.push_back({face.corner[k], face.corner[(k + 1) % 4], -2.0f});
    expect(subdivide(below, 2).points == subdivide(cube(), 2).points,
           "a sharpness below 0 is a smooth edge");

    // the top's edges alone: the top's rim is the curve of its four corners
    Mesh lid = cube();
    for (const Face &face : cube().faces)
        if (face.tag == Top)
            for (size_t k = 0; k < 4; ++k)
                lid.creases.push_back({face.corner[k], face.corner[(k + 1) % 4], 100.0f});
    const Mesh open = subdivide(lid, 1);
    for (size_t i = 0; i < 8; ++i)
        if (lid.points[i][1] > 0.0f)
            expect(at(open.points[i], lid.points[i][0] * 0.75f, 1.0f, lid.points[i][2] * 0.75f),
                   "two creases at a vertex follow the curve's rule");
}

void checkCage()
{
    // a tub: the middle of the top layer left out
    const Mesh tub = cellCage({0, 1, 4, 5}, {0, 1, 5}, {0, 1, 4, 5},
                              [](int i, int j, int k) { return i != 1 || j != 1 || k != 1; });
    expect(closedAndTurned(tub) && close(volume(tub) / 6.0f, 125.0f - 9.0f * 4.0f, 1.0e-3f),
           "a tub's cage is closed and has the tub's volume");
    const Mesh round = subdivide(tub, 2);
    expect(closedAndTurned(round) &&
               round.points.size() + round.faces.size() == edgeCount(round) + 2,
           "a subdivided tub is still one closed skin");
    std::map<int, size_t> before, after;
    for (const Face &face : tub.faces)
        ++before[face.tag];
    for (const Face &face : round.faces)
        ++after[face.tag];
    bool kept = before.size() == 6;
    for (const auto &side : before)
        kept = kept && after[side.first] == side.second * 16;
    expect(kept, "the faces cut from a side keep its tag");
}

// The train's parts (TrainModel) at each level.
void checkTrain()
{
    CTrack track; // the round one it starts with
    const TrackSplineType spline = TRACK_SPLINE_BSPLINE;
    std::vector<TrainModel::Part> plain, parts;
    TrainModel::setSubdivision(0);
    const int boxes = TrainModel::triangles(0);
    TrainModel::parts(track, spline, 1.0f, plain);
    const std::vector<TrainModel::Vertex> &vertices = TrainModel::vertices();
    float low[3], high[3];
    const auto box = [&vertices](const TrainModel::Part &part, float (&lo)[3], float (&hi)[3]) {
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = 1.0e9f;
            hi[k] = -1.0e9f;
        }
        for (int i = part.first; i < part.first + part.count; ++i)
            for (int k = 0; k < 3; ++k)
            {
                lo[k] = (std::min)(lo[k], vertices[static_cast<size_t>(i)].position[k]);
                hi[k] = (std::max)(hi[k], vertices[static_cast<size_t>(i)].position[k]);
            }
    };

    const auto furnaceBox =
        std::find_if(plain.begin(), plain.end(), [](const TrainModel::Part &part) {
            return part.picture == TrainModel::kFurnacePicture + 1;
        });
    expect(furnaceBox != plain.end(), "the plain furnace has its box");
    if (furnaceBox == plain.end())
        return;

    int counted = 0, previous = boxes;
    for (const TrainModel::Part &part : plain)
        counted += part.count / 2;
    expect(counted == boxes, "triangles() counts the plain train's");
    float centre[3], radius = 0.0f;
    uint64_t plainKey = 0, key = 0;
    TrainModel::shadowSphere(track, spline, centre, radius, plainKey);
    for (int level = 1; level <= TrainModel::kMaxSubdivision; ++level)
    {
        const std::string name = "level " + std::to_string(level) + ": ";
        TrainModel::setSubdivision(level);
        TrainModel::parts(track, spline, 1.0f, parts);
        expect(parts.size() == plain.size(), name + "the same parts as the plain train");
        if (parts.size() != plain.size())
            return;
        counted = 0;
        bool whole = true, same = true, fills = true, normalled = true, pictured = true;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const TrainModel::Part &p = parts[i], &q = plain[i];
            counted += p.count / 2;
            whole = whole && p.first >= 0 && p.count > 0 && p.count % 4 == 0 &&
                    p.first + p.count <= static_cast<int>(vertices.size());
            same = same && p.picture == q.picture && p.material == q.material &&
                   p.cutout == q.cutout && p.vehicle == q.vehicle && p.glow == q.glow &&
                   std::equal(p.model, p.model + 16, q.model);
            if (!whole)
                break;
            // the furnace's three pictures are sides of one rounded block
            // here, of a box and two sheets there; the legs, turned after
            // they are made, reach a little less far: both inside the box
            float lo[3], hi[3];
            const bool furnace = p.picture >= TrainModel::kFurnacePicture;
            box(furnace ? *furnaceBox : q, low, high);
            box(p, lo, hi);
            for (int k = 0; k < 3; ++k)
                fills = fills && lo[k] > low[k] - 0.02f && hi[k] < high[k] + 0.02f;
            for (int v = p.first; v < p.first + p.count; ++v)
            {
                const TrainModel::Vertex &c = vertices[static_cast<size_t>(v)];
                normalled =
                    normalled && close(c.normal[0] * c.normal[0] + c.normal[1] * c.normal[1] +
                                           c.normal[2] * c.normal[2],
                                       1.0f, 1.0e-3f);
                pictured = pictured && c.texCoord[0] >= 0.0f && c.texCoord[0] <= 1.0f &&
                           c.texCoord[1] >= 0.0f && c.texCoord[1] <= 1.0f;
            }
        }
        expect(whole, name + "whole quads of the shared vertices");
        expect(same, name + "the plain train's pictures, materials and places");
        expect(fills, name + "no part leaves the box it replaces");
        expect(normalled && pictured, name + "unit normals, pictures inside their edges");
        expect(counted == TrainModel::triangles(level) &&
                   (level == 1 ? counted > previous : counted == previous * 4),
               name + "four times the triangles of the level before");
        previous = counted;
        TrainModel::shadowSphere(track, spline, centre, radius, key);
        expect(key != plainKey, name + "the far shadow is drawn again for it");
        std::printf("level %d: %d triangles (boxes: %d)\n", level, counted, boxes);
    }
    TrainModel::setSubdivision(99);
    expect(TrainModel::triangles(99) == previous, "more than the most is the most");
    TrainModel::setSubdivision(0);
    TrainModel::parts(track, spline, 1.0f, parts);
    TrainModel::shadowSphere(track, spline, centre, radius, key);
    bool back = parts.size() == plain.size() && key == plainKey;
    for (size_t i = 0; back && i < parts.size(); ++i)
        back = parts[i].first == plain[i].first && parts[i].count == plain[i].count;
    expect(back, "switched off, the plain train again");
}
// Ride > Cage (TrainModel::paintCage), drawn without a graphics card.
void checkCageDrawing()
{
    CTrack track;
    const TrackSplineType spline = TRACK_SPLINE_BSPLINE;
    const int width = 800, height = 600;
    std::vector<TrainModel::Part> parts;
    // seen from `eye`, looking at `at`
    const auto draw = [&](const float (&eye)[3], const float (&at)[3]) {
        float projection[16], view[16];
        perspective(45.0f, static_cast<float>(width) / height, 0.1f, 500.0f, projection);
        const float up[3] = {0.0f, 1.0f, 0.0f};
        lookAt(eye, at, up, view);
        TransformGizmo::Camera camera = {};
        std::copy(projection, projection + 16, camera.projection);
        std::copy(view, view + 16, camera.view);
        camera.viewport[2] = width;
        camera.viewport[3] = height;
        std::vector<ui::Vertex> out;
        EditOverlay::Painter painter(camera, out);
        TrainModel::paintCage(track, spline, 1.0f, painter);
        return out;
    };
    const auto inWindow = [&](const std::vector<ui::Vertex> &drawn) {
        return std::count_if(drawn.begin(), drawn.end(), [&](const ui::Vertex &v) {
            return v.x >= 0.0f && v.x < width && v.y >= 0.0f && v.y < height;
        });
    };

    TrainModel::setSubdivision(0);
    TrainModel::parts(track, spline, 1.0f, parts);
    // where vehicle `car` stands, and which way it looks
    const auto frameOf = [&parts](int car) {
        return std::find_if(parts.begin(), parts.end(),
                            [car](const TrainModel::Part &part) { return part.vehicle == car; })
            ->model;
    };
    const float *first = frameOf(0), *last = frameOf(5);
    // from beside the first car, square to the track
    const float beside[3] = {first[12] + first[0] * 20.0f, first[13] + 4.0f,
                             first[14] + first[2] * 20.0f};
    const float car[3] = {first[12], first[13] + 2.0f, first[14]};
    expect(draw(beside, car).empty(), "the plain train has no cage to draw");
    size_t most = 0;
    for (int level = 1; level <= TrainModel::kMaxSubdivision; ++level)
    {
        TrainModel::setSubdivision(level);
        const std::vector<ui::Vertex> drawn = draw(beside, car);
        expect(drawn.size() % 3 == 0 && inWindow(drawn) > 1000,
               "level " + std::to_string(level) + ": the cage is drawn");
        most = (std::max)(most, drawn.size());
    }
    std::printf("the cage at most: %zu vertices\n", most);
    // One or two cars' cages have some hundred corners and edges; drawn once
    // for every face that has them they were several times this.
    expect(most < 200000, "corners and edges are drawn once");

    // The eye just behind and under the last car, looking along the train:
    // that car is the nearest and huge, but over the window's top edge. The
    // ones ahead are drawn all the same.
    TrainModel::setSubdivision(2);
    const float eye[3] = {last[12] - last[8], last[13] - 1.2f, last[14] - last[10]};
    const float *next = frameOf(2);
    const float ahead[3] = {next[12], eye[1], next[14]};
    expect(inWindow(draw(eye, ahead)) > 1000, "a car outside the window does not take the cage");
    // looking away from the train
    const float away[3] = {2.0f * beside[0] - car[0], beside[1], 2.0f * beside[2] - car[2]};
    expect(draw(beside, away).empty(), "no car in the window, no cage");
    // looking up, with the whole train before the eye but under the window
    const float over[3] = {car[0], beside[1] + 35.0f, car[2]};
    expect(draw(beside, over).empty(), "every car past the window's edge, no cage");
    TrainModel::setSubdivision(0);
}
} // namespace

int main()
{
    checkCube();
    checkStretch();
    checkOpenGrid();
    checkCreases();
    checkCage();
    checkTrain();
    checkCageDrawing();
    std::printf(failures == 0 ? "SubdivisionSurfaceCheck passed\n"
                              : "SubdivisionSurfaceCheck FAILED\n");
    return failures == 0 ? 0 : 1;
}
