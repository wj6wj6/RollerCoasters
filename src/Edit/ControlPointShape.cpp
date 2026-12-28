/************************************************************************
     File:        ControlPointShape.cpp

     Comment:     See ControlPointShape.h.
*************************************************************************/
#include "ControlPointShape.h"

#include "ControlPoint.H"
#include "MatrixMath.h"
#include "Track.H"
#include "Utilities/3DUtils.h"

#include <math.h>

namespace
{
TrainModel::Vertex corner(float x, float y, float z, float nx, float ny, float nz)
{
    TrainModel::Vertex v;
    v.position[0] = x;
    v.position[1] = y;
    v.position[2] = z;
    v.normal[0] = nx;
    v.normal[1] = ny;
    v.normal[2] = nz;
    return v;
}

std::vector<TrainModel::Vertex> makeShape()
{
    const float s = ControlPointShape::kSize;
    std::vector<TrainModel::Vertex> v;
    v.reserve(36);
    // The box's sides and bottom, in ControlPoint::draw()'s order; no top:
    // the pyramid sits there.
    const float faces[5][4][3] = {
        {{s, s, s}, {-s, s, s}, {-s, -s, s}, {s, -s, s}},     // front (+z)
        {{s, s, -s}, {s, -s, -s}, {-s, -s, -s}, {-s, s, -s}}, // back
        {{s, -s, s}, {-s, -s, s}, {-s, -s, -s}, {s, -s, -s}}, // bottom
        {{s, s, s}, {s, -s, s}, {s, -s, -s}, {s, s, -s}},     // right (+x)
        {{-s, s, s}, {-s, s, -s}, {-s, -s, -s}, {-s, -s, s}}, // left
    };
    const float normals[5][3] = {{0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {1, 0, 0}, {-1, 0, 0}};
    for (int f = 0; f < 5; ++f)
        for (const float *p : faces[f])
            v.push_back(corner(p[0], p[1], p[2], normals[f][0], normals[f][1], normals[f][2]));

    // The pyramid: OpenGL's fan from the tip round the box's top corners,
    // each corner's normal pointing out along its diagonal. The old fan
    // gave them as (1, 0, 1), 1.41 long; they are 1 long here, as a shader
    // makes them anyway (only OpenGL's fixed lights, Lighting off, read
    // the length: those sides were a little too bright).
    const float d = 0.70710678f;
    const float rim[5][3] = {{s, s, s}, {-s, s, s}, {-s, s, -s}, {s, s, -s}, {s, s, s}};
    const float rimNormals[5][3] = {{d, 0, d}, {-d, 0, d}, {-d, 0, -d}, {d, 0, -d}, {d, 0, d}};
    for (int i = 0; i < 4; ++i)
    {
        const TrainModel::Vertex tip = corner(0, 3.0f * s, 0, 0, 1, 0);
        const TrainModel::Vertex a = corner(rim[i][0], rim[i][1], rim[i][2], rimNormals[i][0],
                                            rimNormals[i][1], rimNormals[i][2]);
        const TrainModel::Vertex b =
            corner(rim[i + 1][0], rim[i + 1][1], rim[i + 1][2], rimNormals[i + 1][0],
                   rimNormals[i + 1][1], rimNormals[i + 1][2]);
        // a triangle as a quad: (tip, a, b) and (tip, b, b), the second
        // one of no size
        v.push_back(tip);
        v.push_back(a);
        v.push_back(b);
        v.push_back(b);
    }
    return v;
}

double dot3(const double a[3], const double b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Möller and Trumbore: where the line meets triangle (a, b, c), either side.
bool meets(const double origin[3], const double direction[3], const float a[3], const float b[3],
           const float c[3], double &t)
{
    const double e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const double p[3] = {direction[1] * e2[2] - direction[2] * e2[1],
                         direction[2] * e2[0] - direction[0] * e2[2],
                         direction[0] * e2[1] - direction[1] * e2[0]};
    const double det = dot3(e1, p);
    if (fabs(det) < 1.0e-12)
        return false; // edge on, or a triangle of no size
    const double inv = 1.0 / det;
    const double s[3] = {origin[0] - a[0], origin[1] - a[1], origin[2] - a[2]};
    const double u = dot3(s, p) * inv;
    if (u < 0.0 || u > 1.0)
        return false;
    const double q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2],
                         s[0] * e1[1] - s[1] * e1[0]};
    const double v = dot3(direction, q) * inv;
    if (v < 0.0 || u + v > 1.0)
        return false;
    t = dot3(e2, q) * inv;
    return t >= 0.0;
}
} // namespace

const std::vector<TrainModel::Vertex> &ControlPointShape::vertices()
{
    static const std::vector<TrainModel::Vertex> shape = makeShape();
    return shape;
}

void ControlPointShape::model(const ControlPoint &point, float out[16])
{
    translation(point.pos.x, point.pos.y, point.pos.z, out);
    const float theta1 = -radiansToDegrees(atan2f(point.orient.z, point.orient.x));
    rotate(out, theta1, 0.0f, 1.0f, 0.0f);
    // (a point turned from the menu, R+X and the rest, is not made 1 long
    // again: y may come out a hair past 1, where acosf gives NaN)
    const float up =
        point.orient.y > 1.0f ? 1.0f : (point.orient.y < -1.0f ? -1.0f : point.orient.y);
    const float theta2 = -radiansToDegrees(acosf(up));
    rotate(out, theta2, 0.0f, 0.0f, 1.0f);
}

void ControlPointShape::colour(bool selected, unsigned char out[3])
{
    out[0] = selected ? 255 : 215;
    out[1] = selected ? 150 : 215;
    out[2] = selected ? 30 : 215;
}

void ControlPointShape::parts(const CTrack &track, int selected, std::vector<TrainModel::Part> &out)
{
    out.clear();
    out.reserve(track.points.size());
    for (size_t i = 0; i < track.points.size(); ++i)
    {
        TrainModel::Part part;
        part.first = 0;
        part.count = static_cast<int>(vertices().size());
        part.picture = -1;
        colour(static_cast<int>(i) == selected, part.colour);
        model(track.points[i], part.model);
        out.push_back(part);
    }
}

bool ControlPointShape::hit(const ControlPoint &point, const double origin[3],
                            const double direction[3], double &distance)
{
    // The line in the point's own coordinates: the model's turn is undone
    // by its transpose, so lengths along the line stay as they were.
    float m[16];
    model(point, m);
    const double away[3] = {origin[0] - m[12], origin[1] - m[13], origin[2] - m[14]};
    double o[3], d[3];
    for (int k = 0; k < 3; ++k)
    {
        const double axis[3] = {m[k * 4], m[k * 4 + 1], m[k * 4 + 2]}; // column k
        o[k] = dot3(away, axis);
        d[k] = dot3(direction, axis);
    }
    const std::vector<TrainModel::Vertex> &shape = vertices();
    bool any = false;
    for (size_t q = 0; q + 3 < shape.size(); q += 4)
        for (int half = 0; half < 2; ++half)
        {
            const float *a = shape[q].position;
            const float *b = shape[q + (half == 0 ? 1 : 2)].position;
            const float *c = shape[q + (half == 0 ? 2 : 3)].position;
            double t = 0.0;
            if (meets(o, d, a, b, c, t) && (!any || t < distance))
            {
                distance = t;
                any = true;
            }
        }
    return any;
}

int ControlPointShape::pick(const CTrack &track, const TransformGizmo::Camera &camera, int mouseX,
                            int mouseY, int slackPixels)
{
    // The pixel's own line first: what is right under the mouse wins.
    // Only when it meets nothing do the lines through the pixels round it
    // count, the nearest point they meet winning (OpenGL's pick window
    // took the first one drawn).
    for (int ring = 0; ring < 2; ++ring)
    {
        const int reach = ring == 0 ? 0 : slackPixels;
        int best = -1;
        double bestDistance = 0.0;
        for (int dy = -reach; dy <= reach; ++dy)
            for (int dx = -reach; dx <= reach; ++dx)
            {
                if (ring > 0 && dx == 0 && dy == 0)
                    continue;
                double origin[3], direction[3];
                if (!TransformGizmo::lineOfSight(camera, mouseX + dx, mouseY + dy, origin,
                                                 direction))
                    continue;
                for (size_t i = 0; i < track.points.size(); ++i)
                {
                    double distance = 0.0;
                    if (hit(track.points[i], origin, direction, distance) &&
                        (best < 0 || distance < bestDistance))
                    {
                        best = static_cast<int>(i);
                        bestDistance = distance;
                    }
                }
            }
        if (best >= 0)
            return best;
    }
    return -1;
}

int ControlPointShape::pickNear(const CTrack &track, const TransformGizmo::Camera &camera,
                                int mouseX, int mouseY, float reachPixels)
{
    const int under = pick(track, camera, mouseX, mouseY, 0);
    if (under >= 0)
        return under;
    int found = -1;
    float best = 0.0f;
    double bestDepth = 0.0;
    for (size_t i = 0; i < track.points.size(); ++i)
    {
        float m[16];
        model(track.points[i], m);
        const float base[3] = {m[12], m[13], m[14]};
        const float up = 3.0f * kSize; // column 1 is the point's up
        const float tip[3] = {m[12] + m[4] * up, m[13] + m[5] * up, m[14] + m[6] * up};
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
        const bool baseSeen = TransformGizmo::project(camera, base, ax, ay);
        const bool tipSeen = TransformGizmo::project(camera, tip, bx, by);
        if (!baseSeen && !tipSeen)
            continue;
        // close to the eye one end may be behind it: the other alone counts
        if (!tipSeen)
        {
            bx = ax;
            by = ay;
        }
        else if (!baseSeen)
        {
            ax = bx;
            ay = by;
        }
        // the spot between the two nearest the mouse
        const float dx = bx - ax, dy = by - ay;
        const float toX = static_cast<float>(mouseX) - ax, toY = static_cast<float>(mouseY) - ay;
        const float lengthSquared = dx * dx + dy * dy;
        float along = lengthSquared > 1.0e-6f ? (toX * dx + toY * dy) / lengthSquared : 0.0f;
        along = along < 0.0f ? 0.0f : (along > 1.0f ? 1.0f : along);
        const float offX = toX - dx * along, offY = toY - dy * along;
        const float d = sqrtf(offX * offX + offY * offY);
        if (d > reachPixels)
            continue;
        // of two as near on screen (within a pixel), the one drawn in front:
        // by the depth after the projection, as Top's runs the other way
        // along the camera's own z
        const float *const seen = baseSeen ? base : tip;
        const double z = camera.view[2] * seen[0] + camera.view[6] * seen[1] +
                         camera.view[10] * seen[2] + camera.view[14];
        const double depth = (camera.projection[10] * z + camera.projection[14]) /
                             (camera.projection[11] * z + camera.projection[15]);
        if (found < 0 || d < best - 1.0f || (d <= best + 1.0f && depth < bestDepth))
        {
            best = d;
            bestDepth = depth;
            found = static_cast<int>(i);
        }
    }
    return found;
}
