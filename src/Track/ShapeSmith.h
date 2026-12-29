/************************************************************************
     File:        ShapeSmith.h

     Comment:     Boxes, bars, tubes, plates and roofs, put together into the
                  shapes of the grand train (TrainModel.cpp) and of what one
                  works by hand or finds (MachineShapes.cpp, RelicShapes.cpp).
                  All of them lie in the one
                  list of vertices TrainModel hands out, painted from the one
                  picture grandPicture() makes: a square of sixteen texels for
                  each Paint.

                  No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <algorithm>
#include <cstddef>
#include <math.h>
#include <utility>
#include <vector>

#include "MatrixMath.h"
#include "TrackRenderer.H"
#include "TrainModel.h"

namespace Shape
{
// Quads of TrainModel::vertices().
struct Range
{
    int first = 0;
    int count = 0;
};

enum Paint
{
    Green,
    Black,
    Brass,
    Red,
    Planks,
    Panel,
    Canvas,
    Cream,
    Pane,
    Fire,
    Lamp,
    Velvet,
    Coal,
    Bright,
    Spokes,
    Bellows,
    // what stood out in the rain
    Timber,
    Iron,
    Rust,
    White,
    Stripes, // red and white, aslant
    Stone,
    Verdigris,
    Blue,
    Rope,
    Ivy,
    Flame,
    Glass, // clear, but for what gleams on it (a cutout Part)
    RedLight,
    GreenLight,
    Dial,
    Rivets,
    Paints
};
constexpr int kPaint = 16; // texels of each, both ways
constexpr int kPaintsAcross = 4, kPaintsDown = Paints / kPaintsAcross;
// One pixel of the train: a 2.5 unit block's, a quarter bigger, so the carts
// (16 pixels wide, 4 units) stand a little wider than the rails' outer
// edges (TrackRenderer) as a block game's minecarts do on its rails.
constexpr float kPx = 1.25f * 2.5f / 16.0f;
constexpr float kPaintPixels = 1.0f / kPx; // to a unit: as the riders' are

inline Pnt3f minus(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

inline float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline float size(const Pnt3f &v)
{
    return sqrtf(dot(v, v));
}

// Adds to one shape at a time.
class Smith
{
  public:
    explicit Smith(std::vector<TrainModel::Vertex> &out) : m_out(out), m_start(out.size())
    {
    }
    // What was added since the last time.
    Range done()
    {
        const Range range = {static_cast<int>(m_start), static_cast<int>(m_out.size() - m_start)};
        m_start = m_out.size();
        return range;
    }

    // Four corners, counter-clockwise from the outside, from the lower left.
    // `whole`: the paint once over it all, else in pieces no larger than it.
    void face(const Pnt3f &a, const Pnt3f &b, const Pnt3f &c, const Pnt3f &d, Paint paint,
              bool whole = false)
    {
        const Pnt3f across = minus(b, a), up = minus(d, a);
        Pnt3f normal = across * up;
        if (dot(normal, normal) < 1.0e-12f)
            normal = across * minus(c, a);
        normal.normalize();
        const float wide = (std::max)(size(across), size(minus(c, d))) * kPaintPixels;
        const float tall = (std::max)(size(up), size(minus(c, b))) * kPaintPixels;
        const int nx = whole ? 1 : (std::max)(1, static_cast<int>(ceilf(wide / kPaint - 0.05f)));
        const int ny = whole ? 1 : (std::max)(1, static_cast<int>(ceilf(tall / kPaint - 0.05f)));
        const float w = whole ? kPaint : (std::min)(1.0f * kPaint, wide / static_cast<float>(nx));
        const float h = whole ? kPaint : (std::min)(1.0f * kPaint, tall / static_cast<float>(ny));
        const auto at = [&](int i, int j) {
            const float s = static_cast<float>(i) / static_cast<float>(nx);
            const float t = static_cast<float>(j) / static_cast<float>(ny);
            return a * ((1.0f - s) * (1.0f - t)) + b * (s * (1.0f - t)) + c * (s * t) +
                   d * ((1.0f - s) * t);
        };
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
            {
                corner(at(i, j), normal, paint, 0.0f, h);
                corner(at(i + 1, j), normal, paint, w, h);
                corner(at(i + 1, j + 1), normal, paint, w, 0.0f);
                corner(at(i, j + 1), normal, paint, 0.0f, 0.0f);
            }
    }

    void box(float x0, float y0, float z0, float x1, float y1, float z1, Paint paint)
    {
        const Pnt3f p[8] = {Pnt3f(x0, y0, z0), Pnt3f(x1, y0, z0), Pnt3f(x1, y1, z0),
                            Pnt3f(x0, y1, z0), Pnt3f(x0, y0, z1), Pnt3f(x1, y0, z1),
                            Pnt3f(x1, y1, z1), Pnt3f(x0, y1, z1)};
        block(p, paint);
    }
    // On both sides of the middle: from x0 to x1, and from -x1 to -x0.
    void boxes(float x0, float y0, float z0, float x1, float y1, float z1, Paint paint)
    {
        box(x0, y0, z0, x1, y1, z1, paint);
        box(-x1, y0, z0, -x0, y1, z1, paint);
    }
    // A bar from a to b, so wide and so high.
    void bar(const Pnt3f &a, const Pnt3f &b, float wide, float high, Paint paint)
    {
        Pnt3f along = minus(b, a), side, up;
        along.normalize();
        makeTrackFrame(along, side, up);
        side = side * (0.5f * wide);
        up = up * (0.5f * high);
        const Pnt3f p[8] = {
            minus(minus(a, side), up), minus(a + side, up), a + side + up, minus(a, side) + up,
            minus(minus(b, side), up), minus(b + side, up), b + side + up, minus(b, side) + up};
        block(p, paint);
    }

    // Round, from a to b, as thick as r0 there and r1 there; closed at the ends
    // it has a cap on.
    void tube(const Pnt3f &a, const Pnt3f &b, float r0, float r1, int sides, Paint paint, bool capA,
              bool capB, Paint cap)
    {
        Pnt3f along = minus(b, a), side, up;
        const float length = size(along);
        along.normalize();
        makeTrackFrame(along, side, up);
        const float lean = (r0 - r1) / length;
        const auto way = [&](int i) {
            const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
            return side * cosf(t) + up * sinf(t);
        };
        const float w = (std::min)(1.0f * kPaint, 6.2831853f * (std::max)(r0, r1) * kPaintPixels /
                                                      static_cast<float>(sides));
        const float h = (std::min)(1.0f * kPaint, length * kPaintPixels);
        for (int i = 0; i < sides; ++i)
        {
            const Pnt3f from = way(i), to = way(i + 1);
            Pnt3f n0 = from + along * lean, n1 = to + along * lean;
            n0.normalize();
            n1.normalize();
            // (on round the paint, and back at its edge)
            const float u = fmodf(static_cast<float>(i) * w, (std::max)(1.0f, kPaint - w));
            corner(a + from * r0, n0, paint, u, h);
            corner(a + to * r0, n1, paint, u + w, h);
            corner(b + to * r1, n1, paint, u + w, 0.0f);
            corner(b + from * r1, n0, paint, u, 0.0f);
        }
        if (capA)
            disc(a, along * -1.0f, r0, sides, cap);
        if (capB)
            disc(b, along, r1, sides, cap);
    }
    // The paint once over a round plate that looks along `normal`; `sides` even.
    void disc(const Pnt3f &at, const Pnt3f &normal, float radius, int sides, Paint paint)
    {
        Pnt3f side, up;
        makeTrackFrame(normal, side, up);
        const auto rim = [&](int i) {
            const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
            const float c = cosf(t), s = sinf(t);
            corner(at + side * (radius * c) + up * (radius * s), normal, paint,
                   (0.5f + 0.49f * c) * kPaint, (0.5f - 0.49f * s) * kPaint);
        };
        for (int i = 0; i < sides; i += 2)
        {
            corner(at, normal, paint, 0.5f * kPaint, 0.5f * kPaint);
            rim(i);
            rim(i + 1);
            rim(i + 2);
        }
    }

    // A roof: its right half's outline (x, y) from the eaves up to the ridge
    // or the last flat piece, the same on the left, from z0 to z1.
    void roof(const std::vector<std::pair<float, float>> &half, float z0, float z1, Paint paint)
    {
        for (size_t i = 0; i + 1 < half.size(); ++i)
        {
            const float ax = half[i].first, ay = half[i].second;
            const float bx = half[i + 1].first, by = half[i + 1].second;
            face(Pnt3f(ax, ay, z1), Pnt3f(ax, ay, z0), Pnt3f(bx, by, z0), Pnt3f(bx, by, z1), paint);
            face(Pnt3f(-ax, ay, z0), Pnt3f(-ax, ay, z1), Pnt3f(-bx, by, z1), Pnt3f(-bx, by, z0),
                 paint);
            face(Pnt3f(-ax, ay, z1), Pnt3f(ax, ay, z1), Pnt3f(bx, by, z1), Pnt3f(-bx, by, z1),
                 paint);
            face(Pnt3f(ax, ay, z0), Pnt3f(-ax, ay, z0), Pnt3f(-bx, by, z0), Pnt3f(bx, by, z0),
                 paint);
        }
        const float x = half.back().first, y = half.back().second;
        face(Pnt3f(-x, y, z1), Pnt3f(x, y, z1), Pnt3f(x, y, z0), Pnt3f(-x, y, z0), paint);
        const float ex = half.front().first, ey = half.front().second;
        face(Pnt3f(-ex, ey, z0), Pnt3f(ex, ey, z0), Pnt3f(ex, ey, z1), Pnt3f(-ex, ey, z1), paint);
    }
    // A thin plate on both sides, with the paint once over it: a window.
    void panes(float x, float y0, float z0, float y1, float z1, Paint paint)
    {
        face(Pnt3f(x, y0, z1), Pnt3f(x, y0, z0), Pnt3f(x, y1, z0), Pnt3f(x, y1, z1), paint, true);
        face(Pnt3f(-x, y0, z0), Pnt3f(-x, y0, z1), Pnt3f(-x, y1, z1), Pnt3f(-x, y1, z0), paint,
             true);
    }

  private:
    // p: the four corners at one end, counter-clockwise seen from the other,
    // then those at that.
    void block(const Pnt3f (&p)[8], Paint paint)
    {
        face(p[4], p[5], p[6], p[7], paint);
        face(p[1], p[0], p[3], p[2], paint);
        face(p[5], p[1], p[2], p[6], paint);
        face(p[0], p[4], p[7], p[3], paint);
        face(p[7], p[6], p[2], p[3], paint);
        face(p[0], p[1], p[5], p[4], paint);
    }
    void corner(const Pnt3f &at, const Pnt3f &normal, Paint paint, float u, float v)
    {
        TrainModel::Vertex vertex;
        vertex.position[0] = at.x;
        vertex.position[1] = at.y;
        vertex.position[2] = at.z;
        vertex.normal[0] = normal.x;
        vertex.normal[1] = normal.y;
        vertex.normal[2] = normal.z;
        // (not quite to the edge: there the next paint begins)
        const auto within = [](float t) { return fminf(fmaxf(t, 0.02f), kPaint - 0.02f); };
        vertex.texCoord[0] = (static_cast<float>(paint % kPaintsAcross * kPaint) + within(u)) /
                             (kPaintsAcross * kPaint);
        vertex.texCoord[1] = (static_cast<float>(paint / kPaintsAcross * kPaint) + within(v)) /
                             (kPaintsDown * kPaint);
        m_out.push_back(vertex);
    }

    std::vector<TrainModel::Vertex> &m_out;
    size_t m_start;
};

// Where a shape stands: a Part's model matrix, moved on from place to place.
struct Frame
{
    float m[16];
    // z along `way`, a heading; the ground level
    Frame(const Pnt3f &p, float way)
    {
        const float c = cosf(way), s = sinf(way);
        const float values[16] = {s, 0.0f, -c, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                  c, 0.0f, s,  0.0f, p.x,  p.y,  p.z,  1.0f};
        std::copy(values, values + 16, m);
    }
    Frame moved(float x, float y, float z) const
    {
        Frame out = *this;
        translate(out.m, x, y, z);
        return out;
    }
    Frame turned(float angle, float x, float y, float z) const
    {
        Frame out = *this;
        rotate(out.m, angle * 57.29578f, x, y, z);
        return out;
    }
    Frame sized(float x, float y, float z) const
    {
        Frame out = *this;
        scale(out.m, x, y, z);
        return out;
    }
    Pnt3f axis(int i) const
    {
        return Pnt3f(m[4 * i], m[4 * i + 1], m[4 * i + 2]);
    }
    Pnt3f point(float x, float y, float z) const
    {
        return Pnt3f(m[12], m[13], m[14]) + axis(0) * x + axis(1) * y + axis(2) * z;
    }
};
} // namespace Shape
