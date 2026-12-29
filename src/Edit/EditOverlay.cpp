/************************************************************************
     File:        EditOverlay.cpp

     Comment:     See EditOverlay.h.
*************************************************************************/
#include "EditOverlay.h"

#include "Ui/UiAtlas.h"

#include <math.h>

#include <algorithm>

namespace
{
const float kPi = 3.14159265358979f;

// Where the atlas is plain white: every shape samples it, so its colour
// comes out as it is.
void whiteTexel(float &u, float &v)
{
    const ui::UiAtlas::Skin &white = ui::UiAtlas::skin(ui::UiAtlas::WHITE);
    u = (static_cast<float>(white.x) + static_cast<float>(white.w) * 0.5f) / ui::UiAtlas::kSize;
    v = (static_cast<float>(white.y) + static_cast<float>(white.h) * 0.5f) / ui::UiAtlas::kSize;
}

ui::Color faded(ui::Color c, float factor)
{
    const float a = static_cast<float>(c.a) * factor;
    c.a = static_cast<unsigned char>(a < 0.0f ? 0.0f : (a > 255.0f ? 255.0f : a + 0.5f));
    return c;
}

void multiply(const double a[16], const double b[16], double out[16])
{
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = sum;
        }
}

struct Clip
{
    double v[4];
};

Clip toClip(const double m[16], const float p[3])
{
    Clip c;
    for (int r = 0; r < 4; ++r)
        c.v[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
    return c;
}

// How far inside the near (plane 0) or far (plane 1) clipping plane: z + w
// and w - z, as OpenGL clips; negative is outside.
double inside(const Clip &c, int plane)
{
    return plane == 0 ? c.v[2] + c.v[3] : c.v[3] - c.v[2];
}

Clip between(const Clip &a, const Clip &b, double t)
{
    Clip c;
    for (int k = 0; k < 4; ++k)
        c.v[k] = a.v[k] + (b.v[k] - a.v[k]) * t;
    return c;
}
} // namespace

ui::Color EditOverlay::colour(float r, float g, float b, float a)
{
    const auto byte = [](float x) {
        return static_cast<unsigned char>(x <= 0.0f ? 0.0f
                                                    : (x >= 1.0f ? 255.0f : x * 255.0f + 0.5f));
    };
    return {byte(r), byte(g), byte(b), byte(a)};
}

EditOverlay::Painter::Painter(const TransformGizmo::Camera &camera, std::vector<ui::Vertex> &out)
    : m_camera(camera), m_out(out)
{
    multiply(camera.projection, camera.view, m_clip);
}

void EditOverlay::Painter::screenOf(const double clip[4], float &x, float &y) const
{
    const double w = clip[3] > 1.0e-9 ? clip[3] : 1.0e-9;
    x = static_cast<float>(m_camera.viewport[0] + (clip[0] / w * 0.5 + 0.5) * m_camera.viewport[2]);
    y = static_cast<float>(m_camera.viewport[3] - (clip[1] / w * 0.5 + 0.5) * m_camera.viewport[3]);
}

// Where the depth buffer has it, 0 to 1. Far away the lamp is drawn coarser
// and the buffer is too: closer by a part of the way as well.
float EditOverlay::Painter::depthOf(const double clip[4]) const
{
    if (!m_hides)
        return 0.0f;
    const double w = clip[3];
    const double nearer = (std::min)(0.9 * w, (std::max)(static_cast<double>(m_nearer), 0.015 * w));
    // (along the view: the projection's third column, whose w is -1)
    const double z = clip[2] + nearer * m_camera.projection[10];
    const double depth = 0.5 * z / (std::max)(1.0e-6, w - nearer) + 0.5;
    return static_cast<float>((std::min)(1.0, (std::max)(0.0, depth)));
}

bool EditOverlay::Painter::toScreen(const float p[3], float &x, float &y) const
{
    const Clip c = toClip(m_clip, p);
    if (c.v[3] <= 1.0e-9 || inside(c, 0) < 0.0 || inside(c, 1) < 0.0)
        return false;
    screenOf(c.v, x, y);
    return true;
}

bool EditOverlay::Painter::inWindow(float x, float y) const
{
    const float left = static_cast<float>(m_camera.viewport[0]);
    return x >= left && x < left + static_cast<float>(m_camera.viewport[2]) && y >= 0.0f &&
           y < static_cast<float>(m_camera.viewport[3]);
}

void EditOverlay::Painter::triangle(float ax, float ay, float bx, float by, float cx, float cy,
                                    ui::Color ca, ui::Color cb, ui::Color cc, const Depths &depths)
{
    float u = 0.0f, v = 0.0f;
    whiteTexel(u, v);
    m_out.push_back({ax, ay, u, v, ca, depths.a});
    m_out.push_back({bx, by, u, v, cb, depths.b});
    m_out.push_back({cx, cy, u, v, cc, depths.c});
}

void EditOverlay::Painter::line(const float a[3], const float b[3], float width, ui::Color c)
{
    Clip p = toClip(m_clip, a), q = toClip(m_clip, b);
    // cut away what is in front of the near plane (behind the eye) or past the far one
    for (int plane = 0; plane < 2; ++plane)
    {
        const double dp = inside(p, plane), dq = inside(q, plane);
        if (dp < 0.0 && dq < 0.0)
            return;
        if (dp < 0.0)
            p = between(p, q, dp / (dp - dq));
        else if (dq < 0.0)
            q = between(p, q, dp / (dp - dq));
    }
    float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
    screenOf(p.v, ax, ay);
    screenOf(q.v, bx, by);
    band(ax, ay, bx, by, width, c, depthOf(p.v), depthOf(q.v));
}

void EditOverlay::Painter::dot(const float p[3], float size, ui::Color c, bool round)
{
    float x = 0.0f, y = 0.0f;
    if (toScreen(p, x, y))
        disc(x, y, size, c, round, depthOf(toClip(m_clip, p).v));
}

void EditOverlay::Painter::polygon(const float (*corners)[3], int count, ui::Color c)
{
    // (the handles' shapes have 3 or 4 corners; each plane cut adds one at
    // most, so fixed arrays do: nothing is allocated a frame)
    const int kMost = 8;
    if (count < 3 || count > kMost - 2)
        return;
    Clip shape[kMost], cut[kMost];
    int n = 0;
    for (int i = 0; i < count; ++i)
        shape[n++] = toClip(m_clip, corners[i]);
    // Sutherland and Hodgman, one plane at a time
    for (int plane = 0; plane < 2 && n > 0; ++plane)
    {
        int m = 0;
        for (int i = 0; i < n; ++i)
        {
            const Clip &from = shape[i], &to = shape[(i + 1) % n];
            const double df = inside(from, plane), dt = inside(to, plane);
            if (df >= 0.0)
                cut[m++] = from;
            if ((df >= 0.0) != (dt >= 0.0))
                cut[m++] = between(from, to, df / (df - dt));
        }
        for (int i = 0; i < m; ++i)
            shape[i] = cut[i];
        n = m;
    }
    if (n < 3)
        return;
    float xy[kMost][2];
    for (int i = 0; i < n; ++i)
        screenOf(shape[i].v, xy[i][0], xy[i][1]);
    for (int i = 1; i + 1 < n; ++i)
        triangle(xy[0][0], xy[0][1], xy[i][0], xy[i][1], xy[i + 1][0], xy[i + 1][1], c, c, c,
                 {depthOf(shape[0].v), depthOf(shape[i].v), depthOf(shape[i + 1].v)});
}

void EditOverlay::Painter::flatLine(float ax, float ay, float bx, float by, float width,
                                    ui::Color c)
{
    band(ax, ay, bx, by, width, c, 0.0f, 0.0f);
}

void EditOverlay::Painter::band(float ax, float ay, float bx, float by, float width, ui::Color c,
                                float da, float db)
{
    const float dx = bx - ax, dy = by - ay;
    const float length = sqrtf(dx * dx + dy * dy);
    if (length < 1.0e-4f || width <= 0.0f)
        return;
    // across the line
    const float nx = -dy / length, ny = dx / length;
    // A band `width` across: solid in the middle, then a pixel fading to
    // nothing on each side, as a smoothed OpenGL line covers its pixels.
    // A line under a pixel wide is that much fainter instead.
    const float half = width * 0.5f;
    const float inner = half > 0.5f ? half - 0.5f : 0.0f;
    const float outer = half + 0.5f;
    const ui::Color solid = faded(c, width < 1.0f ? width : 1.0f);
    const ui::Color clear = faded(c, 0.0f);
    const float offsets[4] = {-outer, -inner, inner, outer};
    const ui::Color colours[4] = {clear, solid, solid, clear};
    for (int band = 0; band < 3; ++band)
    {
        if (band == 1 && inner <= 0.0f)
            continue;
        const float o0 = offsets[band], o1 = offsets[band + 1];
        const float a0x = ax + nx * o0, a0y = ay + ny * o0, b0x = bx + nx * o0, b0y = by + ny * o0;
        const float a1x = ax + nx * o1, a1y = ay + ny * o1, b1x = bx + nx * o1, b1y = by + ny * o1;
        triangle(a0x, a0y, b0x, b0y, b1x, b1y, colours[band], colours[band], colours[band + 1],
                 {da, db, db});
        triangle(a0x, a0y, b1x, b1y, a1x, a1y, colours[band], colours[band + 1], colours[band + 1],
                 {da, db, da});
    }
}

void EditOverlay::Painter::flatDot(float x, float y, float size, ui::Color c, bool round)
{
    disc(x, y, size, c, round, 0.0f);
}

void EditOverlay::Painter::disc(float x, float y, float size, ui::Color c, bool round, float depth)
{
    const Depths depths = {depth, depth, depth};
    const float half = size * 0.5f;
    if (!round)
    {
        triangle(x - half, y - half, x + half, y - half, x + half, y + half, c, c, c, depths);
        triangle(x - half, y - half, x + half, y + half, x - half, y + half, c, c, c, depths);
        return;
    }
    // a disc with a pixel's soft rim, as OpenGL's smoothed points
    const int segments = 24;
    const float inner = half > 0.5f ? half - 0.5f : 0.0f;
    const float outer = half + 0.5f;
    const ui::Color clear = faded(c, 0.0f);
    for (int i = 0; i < segments; ++i)
    {
        const float a0 = static_cast<float>(i) * 2.0f * kPi / segments;
        const float a1 = static_cast<float>(i + 1) * 2.0f * kPi / segments;
        const float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        if (inner > 0.0f)
            triangle(x, y, x + c0 * inner, y + s0 * inner, x + c1 * inner, y + s1 * inner, c, c, c,
                     depths);
        triangle(x + c0 * inner, y + s0 * inner, x + c0 * outer, y + s0 * outer, x + c1 * outer,
                 y + s1 * outer, c, clear, clear, depths);
        triangle(x + c0 * inner, y + s0 * inner, x + c1 * outer, y + s1 * outer, x + c1 * inner,
                 y + s1 * inner, c, clear, c, depths);
    }
}
