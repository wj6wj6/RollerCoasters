/************************************************************************
     File:        GameProps.cpp

     Comment:     See GameProps.h.

*************************************************************************/

#include "GameProps.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"
#include "PixelArt.h"

namespace
{
constexpr float kDegree = 0.0174532925f;

Pnt3f mixed(const Pnt3f &a, float x, const Pnt3f &b, float y)
{
    return Pnt3f(a.x * x + b.x * y, a.y * x + b.y * y, a.z * x + b.z * y);
}

float roll(int seed, int which)
{
    return static_cast<float>(PixelArt::hash(seed, which, 977u) % 1000u) / 1000.0f;
}
} // namespace

namespace GameProps
{

Pnt3f Frame::point(float x, float y, float z) const
{
    return Pnt3f(at.x + side.x * x + up.x * y + forward.x * z,
                 at.y + side.y * x + up.y * y + forward.y * z,
                 at.z + side.z * x + up.z * y + forward.z * z);
}

Frame Frame::moved(float x, float y, float z) const
{
    Frame f = *this;
    f.at = point(x, y, z);
    return f;
}

Frame Frame::turned(float degrees) const
{
    const float c = cosf(degrees * kDegree), s = sinf(degrees * kDegree);
    Frame f = *this;
    f.side = mixed(side, c, forward, -s);
    f.forward = mixed(forward, c, side, s);
    return f;
}

Frame Frame::pitched(float degrees) const
{
    const float c = cosf(degrees * kDegree), s = sinf(degrees * kDegree);
    Frame f = *this;
    f.forward = mixed(forward, c, up, s);
    f.up = mixed(up, c, forward, -s);
    return f;
}

Frame Frame::rolled(float degrees) const
{
    const float c = cosf(degrees * kDegree), s = sinf(degrees * kDegree);
    Frame f = *this;
    f.side = mixed(side, c, up, s);
    f.up = mixed(up, c, side, -s);
    return f;
}

Frame facing(const Pnt3f &at, float x, float z)
{
    const float length = (std::max)(1e-5f, sqrtf(x * x + z * z));
    Frame f;
    f.at = at;
    f.forward = Pnt3f(x / length, 0.0f, z / length);
    f.side = Pnt3f(f.forward.z, 0.0f, -f.forward.x);
    return f;
}

Prop paint(const Colour &colour, float glow, int material)
{
    Prop p;
    p.colour[0] = colour.r;
    p.colour[1] = colour.g;
    p.colour[2] = colour.b;
    p.glow = glow;
    p.material = material;
    return p;
}

void box(std::vector<Prop> &out, const Prop &paint, const Frame &frame, float x, float y, float z,
         float width, float height, float depth)
{
    Prop p = paint;
    const Pnt3f *const axes[3] = {&frame.side, &frame.up, &frame.forward};
    const float sizes[3] = {width, height, depth};
    for (int k = 0; k < 3; ++k)
    {
        p.model[k * 4] = axes[k]->x * sizes[k];
        p.model[k * 4 + 1] = axes[k]->y * sizes[k];
        p.model[k * 4 + 2] = axes[k]->z * sizes[k];
    }
    const Pnt3f middle = frame.point(x, y, z);
    p.model[12] = middle.x;
    p.model[13] = middle.y;
    p.model[14] = middle.z;
    p.model[15] = 1.0f;
    out.push_back(p);
}

Frame frameOf(const RidePath::Place &place)
{
    Frame f;
    f.at = place.at;
    f.side = place.side;
    f.up = place.up;
    f.forward = place.forward;
    return f;
}

void beam(std::vector<Prop> &out, const Prop &paint, const Frame &frame, const Pnt3f &a,
          const Pnt3f &b, float width, float height)
{
    Frame f = frame;
    f.at = mixed(a, 0.5f, b, 0.5f);
    f.forward = mixed(b, 1.0f, a, -1.0f);
    const float length =
        sqrtf(f.forward.x * f.forward.x + f.forward.y * f.forward.y + f.forward.z * f.forward.z);
    f.forward.normalize();
    box(out, paint, f, 0.0f, 0.0f, 0.0f, width, height, length + 0.15f);
}

void rails(std::vector<Prop> &out, const Prop &sleeper, const Prop &rail, const Frame &from,
           const Frame &to)
{
    box(out, sleeper, from, 0.0f, 0.0f, 0.0f, 4.2f, 0.4f, 1.3f);
    for (const float x : {-1.15f, 1.15f})
        beam(out, rail, from, from.point(x, 0.35f, 0.0f), to.point(x, 0.35f, 0.0f), 0.4f, 0.4f);
}

void person(std::vector<Prop> &out, const Frame &frame, const Colour &shirt, float arms)
{
    const Prop skin = paint({232, 184, 146}), cloth = paint(shirt), dark = paint({58, 62, 92});
    const Prop hair = paint({78, 52, 34});
    box(out, dark, frame, 0.0f, 0.65f, 0.0f, 0.85f, 1.3f, 0.45f);
    box(out, cloth, frame, 0.0f, 2.0f, 0.0f, 0.95f, 1.4f, 0.5f);
    box(out, skin, frame, 0.0f, 3.15f, 0.0f, 0.9f, 0.9f, 0.9f);
    box(out, hair, frame, 0.0f, 3.65f, -0.04f, 0.96f, 0.22f, 0.98f);
    for (const float s : {-1.0f, 1.0f})
        box(out, skin, frame.moved(s * 0.65f, 2.55f, 0.0f).pitched(-90.0f + 175.0f * arms), 0.0f,
            0.0f, 0.55f, 0.32f, 0.32f, 1.3f);
}

void light(std::vector<Prop> &boxes, size_t first, float glow)
{
    for (size_t i = first; i < boxes.size(); ++i)
        boxes[i].glow = (std::max)(boxes[i].glow, glow);
}

void enlarge(std::vector<Prop> &boxes, size_t first, const Pnt3f &about, float times)
{
    const float centre[3] = {about.x, about.y, about.z};
    for (size_t i = first; i < boxes.size(); ++i)
    {
        float *const m = boxes[i].model;
        for (int k = 0; k < 12; ++k)
            m[k] *= times;
        for (int k = 0; k < 3; ++k)
            m[12 + k] = centre[k] + (m[12 + k] - centre[k]) * times;
    }
}

void cart(std::vector<Prop> &out, const Frame &frame, const Colour &body, const Colour &shirt)
{
    const Prop shell = paint(body), iron = paint({88, 90, 98}, 0.0f, Materials::Iron);
    const Prop trim = paint({250, 246, 232});
    box(out, iron, frame, 0.0f, 0.5f, 0.0f, 2.4f, 0.4f, 4.4f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, shell, frame, s * 1.25f, 1.35f, 0.0f, 0.35f, 1.5f, 4.6f);
        box(out, trim, frame, s * 1.28f, 2.05f, 0.0f, 0.42f, 0.25f, 4.7f);
        box(out, shell, frame, 0.0f, 1.35f, s * 2.15f, 2.3f, 1.5f, 0.35f);
        for (const float z : {-1.4f, 1.4f})
            box(out, iron, frame, s * 1.15f, 0.25f, z, 0.3f, 0.8f, 0.8f);
    }
    // a nose, so its front is plain to see
    box(out, trim, frame, 0.0f, 1.2f, 2.6f, 1.4f, 0.9f, 0.6f);
    person(out, frame.moved(0.0f, 0.55f, -0.2f), shirt, 0.35f);
}

void dragon(std::vector<Prop> &out, const Frame &frame, float time, float hurt)
{
    const auto tint = [hurt](int r, int g, int b) {
        const auto mix = [hurt](int from, int to) {
            return static_cast<unsigned char>(static_cast<float>(from) +
                                              static_cast<float>(to - from) * hurt);
        };
        return Colour{mix(r, 255), mix(g, 70), mix(b, 60)};
    };
    const Prop hide = paint(tint(46, 40, 62), 0.7f * hurt);
    const Prop belly = paint(tint(98, 82, 124), 0.7f * hurt);
    const Prop web = paint(tint(122, 62, 158), 0.7f * hurt);
    const Prop eye = paint({236, 120, 255}, 1.2f);
    box(out, hide, frame, 0.0f, 0.0f, 0.0f, 3.4f, 3.0f, 7.0f);
    box(out, belly, frame, 0.0f, -1.6f, 0.0f, 2.6f, 0.5f, 6.4f);
    for (int i = 0; i < 4; ++i)
        box(out, belly, frame, 0.0f, 1.9f, -2.7f + 1.8f * static_cast<float>(i), 0.4f, 1.0f, 0.9f);
    // neck and head, nodding
    Frame neck = frame.moved(0.0f, 0.6f, 3.5f).pitched(14.0f + 8.0f * sinf(time * 2.0f));
    for (int i = 0; i < 3; ++i)
    {
        box(out, hide, neck, 0.0f, 0.0f, 0.8f, 1.7f, 1.7f, 1.7f);
        neck = neck.moved(0.0f, 0.0f, 1.6f).pitched(-7.0f);
    }
    box(out, hide, neck, 0.0f, 0.2f, 1.4f, 2.8f, 2.4f, 2.9f);
    box(out, hide, neck, 0.0f, 0.1f, 3.4f, 2.0f, 1.0f, 2.2f);
    box(out, belly, neck.pitched(-12.0f - 10.0f * sinf(time * 3.1f)), 0.0f, -0.9f, 3.1f, 1.8f, 0.5f,
        2.4f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, eye, neck, s * 1.42f, 0.6f, 2.1f, 0.12f, 0.5f, 0.8f);
        box(out, belly, neck, s * 0.9f, 1.9f, 0.6f, 0.4f, 1.3f, 0.5f);
        // a wing in two parts, the outer one trailing the beat
        const float beat = sinf(time * 5.0f), late = sinf(time * 5.0f - 0.9f);
        const Frame inner = frame.moved(s * 1.6f, 1.0f, 1.2f).rolled(s * 34.0f * beat);
        box(out, hide, inner, s * 3.4f, 0.0f, 1.4f, 6.8f, 0.5f, 0.6f);
        box(out, web, inner, s * 3.4f, 0.0f, -0.9f, 6.8f, 0.16f, 4.4f);
        const Frame outer = inner.moved(s * 6.8f, 0.0f, 0.0f).rolled(s * 30.0f * late);
        box(out, hide, outer, s * 3.2f, 0.0f, 1.2f, 6.4f, 0.4f, 0.5f);
        box(out, web, outer, s * 2.9f, 0.0f, -0.6f, 5.8f, 0.14f, 3.4f);
        for (const float z : {-2.2f, 2.0f})
            box(out, hide, frame, s * 1.6f, -2.0f, z, 0.9f, 2.0f, 0.9f);
    }
    Frame tail = frame.moved(0.0f, 0.2f, -3.4f).turned(180.0f);
    for (int i = 0; i < 6; ++i)
    {
        const float n = static_cast<float>(i);
        tail = tail.turned(9.0f * sinf(time * 2.4f - n * 0.7f)).pitched(3.0f);
        const float thick = 1.7f - 0.2f * n;
        box(out, hide, tail, 0.0f, 0.0f, 0.8f, thick, thick, 1.7f);
        box(out, belly, tail, 0.0f, thick * 0.5f + 0.25f, 0.8f, 0.3f, 0.6f, 0.7f);
        tail = tail.moved(0.0f, 0.0f, 1.6f);
    }
}

void whale(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop back = paint({62, 96, 142}), belly = paint({224, 232, 236});
    const Prop eye = paint({20, 22, 30});
    box(out, back, frame, 0.0f, 0.8f, 2.0f, 9.0f, 6.0f, 15.0f);
    box(out, belly, frame, 0.0f, -2.6f, 2.4f, 8.0f, 1.6f, 13.6f);
    box(out, back, frame, 0.0f, 0.6f, -8.0f, 6.0f, 4.2f, 6.0f);
    const Frame tail = frame.moved(0.0f, 0.6f, -10.5f).pitched(16.0f * sinf(time * 2.0f));
    box(out, back, tail, 0.0f, 0.0f, -2.0f, 3.0f, 2.2f, 5.0f);
    box(out, back, tail, 0.0f, 0.0f, -5.2f, 12.0f, 0.8f, 3.4f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, eye, frame, s * 4.55f, 0.0f, 6.8f, 0.2f, 1.0f, 1.0f);
        box(out, back, frame.moved(s * 4.4f, -1.8f, 3.4f).rolled(-s * 28.0f), s * 2.6f, 0.0f, 0.0f,
            5.4f, 0.7f, 2.8f);
    }
}

void target(std::vector<Prop> &out, const Frame &frame, float radius, Board board)
{
    const Colour rings[3][2] = {{{226, 52, 44}, {250, 246, 236}},
                                {{44, 116, 226}, {250, 246, 236}},
                                {{255, 196, 40}, {255, 240, 170}}};
    const Colour *const pair = rings[static_cast<int>(board)];
    const float glow = board == Board::Gold ? 0.55f : 0.18f;
    // square rings, each a little in front of the one round it
    for (int i = 0; i < 4; ++i)
    {
        const float r = radius * (1.0f - 0.25f * static_cast<float>(i));
        box(out, paint(pair[i % 2], glow), frame, 0.0f, 0.0f, 0.12f * static_cast<float>(i),
            2.0f * r, 2.0f * r, 0.5f);
    }
    box(out, paint({96, 66, 40}), frame, 0.0f, 0.0f, -0.35f, 2.15f * radius, 2.15f * radius, 0.3f);
}

void arrow(std::vector<Prop> &out, const Pnt3f &tip, const Pnt3f &way)
{
    Frame f;
    f.at = tip;
    f.forward = way;
    f.forward.normalize();
    f.side = fabsf(f.forward.y) > 0.99f ? Pnt3f(1.0f, 0.0f, 0.0f)
                                        : Pnt3f(f.forward.z, 0.0f, -f.forward.x);
    f.side.normalize();
    f.up = Pnt3f(f.forward.y * f.side.z - f.forward.z * f.side.y,
                 f.forward.z * f.side.x - f.forward.x * f.side.z,
                 f.forward.x * f.side.y - f.forward.y * f.side.x);
    box(out, paint({142, 98, 56}, 0.2f), f, 0.0f, 0.0f, -1.4f, 0.16f, 0.16f, 2.8f);
    box(out, paint({214, 216, 222}, 0.3f), f, 0.0f, 0.0f, 0.0f, 0.36f, 0.36f, 0.5f);
    box(out, paint({250, 250, 250}, 0.3f), f, 0.0f, 0.0f, -2.6f, 0.6f, 0.08f, 0.6f);
    box(out, paint({250, 250, 250}, 0.3f), f, 0.0f, 0.0f, -2.6f, 0.08f, 0.6f, 0.6f);
}

void burst(std::vector<Prop> &out, const Pnt3f &from, float age, float life, int count, float speed,
           float size, int seed, const Colour *colours, int colourCount, float glow)
{
    if (age < 0.0f || age >= life)
        return;
    const float left = 1.0f - age / life;
    for (int i = 0; i < count; ++i)
    {
        const int bit = seed * 64 + i;
        const float way = roll(bit, 0) * 6.2831853f, high = roll(bit, 1) * 2.0f - 0.7f;
        const float fast = speed * (0.4f + 0.6f * roll(bit, 2));
        const float away = fast * (1.0f - expf(-2.2f * age)) / 2.2f;
        Frame f;
        f.at = Pnt3f(from.x + cosf(way) * away, from.y + high * away - 9.0f * age * age,
                     from.z + sinf(way) * away);
        f = f.turned(400.0f * age * roll(bit, 3)).pitched(300.0f * age * roll(bit, 4));
        const float s = size * (0.5f + roll(bit, 5)) * left;
        box(out, paint(colours[i % colourCount], glow * left), f, 0.0f, 0.0f, 0.0f, s, s, s);
    }
}

void monster(std::vector<Prop> &out, Monster which, const Frame &frame, float time, float hurt,
             float glow)
{
    const size_t first = out.size();
    const auto tint = [hurt, glow](int r, int g, int b) {
        const auto mix = [hurt](int from) {
            return static_cast<unsigned char>(static_cast<float>(from) +
                                              static_cast<float>(255 - from) * hurt);
        };
        return paint({mix(r), mix(g), mix(b)}, (std::max)(glow, 0.8f * hurt));
    };
    const float step = 32.0f * sinf(time * 7.0f);
    switch (which)
    {
    case Monster::Zombie:
    case Monster::Brute: {
        const bool brute = which == Monster::Brute;
        const float s = brute ? 2.3f : 1.0f;
        const Prop skin = brute ? tint(150, 78, 70) : tint(98, 160, 82);
        const Prop shirt = brute ? tint(70, 60, 74) : tint(44, 132, 146);
        for (const float side : {-1.0f, 1.0f})
        {
            box(out, tint(60, 58, 130),
                frame.moved(side * 0.42f * s, 1.5f * s, 0.0f).pitched(side * step), 0.0f,
                -0.75f * s, 0.0f, 0.7f * s, 1.5f * s, 0.7f * s);
            // arms held out before it
            box(out, skin, frame, side * 0.95f * s, 2.8f * s, 0.9f * s, 0.5f * s, 0.5f * s,
                1.9f * s);
        }
        box(out, shirt, frame, 0.0f, 2.3f * s, 0.0f, 1.5f * s, 1.7f * s, 0.8f * s);
        box(out, skin, frame, 0.0f, 3.85f * s, 0.0f, 1.35f * s, 1.35f * s, 1.35f * s);
        box(out, paint(brute ? Colour{255, 90, 40} : Colour{20, 30, 20}, brute ? 1.3f : 0.0f),
            frame, 0.0f, 3.95f * s, 0.7f * s, 0.95f * s, 0.25f * s, 0.1f * s);
        break;
    }
    case Monster::Spider: {
        const Prop hide = tint(66, 52, 56);
        box(out, hide, frame, 0.0f, 1.2f, -0.9f, 1.9f, 1.3f, 2.1f);
        box(out, hide, frame, 0.0f, 1.2f, 0.8f, 1.3f, 1.1f, 1.2f);
        box(out, paint({255, 40, 40}, 1.4f), frame, 0.0f, 1.4f, 1.43f, 0.9f, 0.3f, 0.1f);
        for (const float side : {-1.0f, 1.0f})
            for (int i = 0; i < 2; ++i)
                box(out, hide,
                    frame.moved(side * 0.8f, 1.2f, 0.7f - 1.2f * static_cast<float>(i))
                        .turned(side * (i == 0 ? 0.6f : -0.6f) * step)
                        .rolled(-side * 28.0f),
                    side * 1.3f, 0.0f, 0.0f, 2.8f, 0.3f, 0.3f);
        break;
    }
    case Monster::Creeper: {
        const Prop skin = tint(88, 190, 80), dark = paint({16, 30, 16});
        for (const float side : {-1.0f, 1.0f})
            for (const float z : {-0.6f, 0.6f})
                box(out, skin, frame, side * 0.4f, 0.5f, z + 0.004f * side * z * step, 0.75f, 1.0f,
                    0.75f);
        box(out, skin, frame, 0.0f, 2.2f, 0.0f, 1.3f, 2.6f, 0.8f);
        box(out, skin, frame, 0.0f, 4.1f, 0.0f, 1.5f, 1.5f, 1.5f);
        for (const float side : {-1.0f, 1.0f})
            box(out, dark, frame, side * 0.38f, 4.35f, 0.77f, 0.36f, 0.36f, 0.08f);
        box(out, dark, frame, 0.0f, 3.8f, 0.77f, 0.4f, 0.6f, 0.08f);
        break;
    }
    }
    enlarge(out, first, frame.at, 1.4f); // (seen from far above)
}

void engine(std::vector<Prop> &out, const Frame &frame, const Colour &body)
{
    const Prop red = paint(body), black = paint({44, 46, 54});
    const Prop brass = paint({240, 196, 80}, 0.0f, Materials::Gold);
    box(out, black, frame, 0.0f, 0.8f, 0.0f, 3.2f, 0.8f, 7.6f);
    box(out, red, frame, 0.0f, 2.5f, 1.0f, 2.6f, 2.6f, 5.4f);
    box(out, red, frame, 0.0f, 3.4f, -2.4f, 3.4f, 4.6f, 2.8f);
    box(out, black, frame, 0.0f, 5.9f, -2.4f, 4.0f, 0.4f, 3.6f);
    box(out, black, frame, 0.0f, 4.6f, 2.6f, 0.9f, 1.8f, 0.9f);
    box(out, brass, frame, 0.0f, 5.6f, 2.6f, 1.3f, 0.4f, 1.3f);
    box(out, brass, frame, 0.0f, 2.6f, 3.8f, 1.2f, 1.2f, 0.3f);
    for (const float x : {-1.6f, 1.6f})
        for (const float z : {-2.6f, 0.0f, 2.6f})
            box(out, brass, frame, x, 0.5f, z, 0.3f, 1.4f, 1.4f);
}

void thing(std::vector<Prop> &out, Thing which, const Frame &frame, float time)
{
    const Prop wood = paint({120, 84, 50}), stone = paint({150, 152, 156});
    const Prop white = paint({246, 242, 232}), red = paint({214, 56, 48});
    switch (which)
    {
    case Thing::Tree:
        box(out, wood, frame, 0.0f, 3.0f, 0.0f, 1.4f, 6.0f, 1.4f);
        box(out, paint({72, 142, 56}), frame, 0.0f, 7.0f, 0.0f, 7.0f, 4.0f, 7.0f);
        box(out, paint({88, 162, 66}), frame, 0.0f, 10.0f, 0.0f, 4.4f, 2.4f, 4.4f);
        break;
    case Thing::Flowers: {
        const Colour petals[] = {{240, 88, 120}, {252, 214, 72}, {150, 110, 236}, {250, 250, 250}};
        box(out, paint({86, 60, 40}), frame, 0.0f, 0.2f, 0.0f, 4.4f, 0.4f, 4.4f);
        for (int i = 0; i < 9; ++i)
        {
            const float x = static_cast<float>(i % 3 - 1) * 1.35f;
            const float z = static_cast<float>(i / 3 - 1) * 1.35f;
            box(out, paint({80, 150, 60}), frame, x, 0.9f, z, 0.2f, 1.2f, 0.2f);
            box(out, paint(petals[i % 4], 0.1f), frame, x, 1.6f, z, 0.8f, 0.6f, 0.8f);
        }
        break;
    }
    case Thing::Lamp:
        box(out, paint({60, 62, 70}, 0.0f, Materials::Iron), frame, 0.0f, 3.0f, 0.0f, 0.5f, 6.0f,
            0.5f);
        box(out, paint({255, 214, 130}, 1.3f), frame, 0.0f, 6.6f, 0.0f, 1.4f, 1.6f, 1.4f);
        box(out, paint({60, 62, 70}), frame, 0.0f, 7.6f, 0.0f, 1.9f, 0.4f, 1.9f);
        break;
    case Thing::Stall:
        box(out, wood, frame, 0.0f, 1.3f, 1.8f, 7.0f, 2.6f, 0.8f);
        box(out, white, frame, 0.0f, 2.75f, 1.8f, 7.4f, 0.3f, 1.4f);
        for (const float x : {-3.3f, 3.3f})
            for (const float z : {-2.0f, 2.0f})
                box(out, wood, frame, x, 3.0f, z, 0.4f, 6.0f, 0.4f);
        for (int i = 0; i < 6; ++i)
            box(out, i % 2 == 0 ? red : white, frame, -3.5f + 1.4f * static_cast<float>(i), 6.3f,
                0.0f, 1.4f, 0.6f, 5.6f);
        person(out, frame.moved(0.0f, 0.0f, -0.2f), {250, 250, 250}, 0.15f);
        break;
    case Thing::Fountain: {
        const Prop water = paint({96, 176, 240}, 0.25f, Materials::Glass);
        for (const float s : {-1.0f, 1.0f})
        {
            box(out, stone, frame, s * 4.5f, 0.8f, 0.0f, 1.0f, 1.6f, 10.0f);
            box(out, stone, frame, 0.0f, 0.8f, s * 4.5f, 8.0f, 1.6f, 1.0f);
        }
        box(out, water, frame, 0.0f, 0.7f, 0.0f, 8.0f, 0.9f, 8.0f);
        box(out, stone, frame, 0.0f, 2.2f, 0.0f, 1.6f, 4.4f, 1.6f);
        for (int i = 0; i < 16; ++i)
        {
            const float n = static_cast<float>(i);
            const float t = time * 0.9f + n * 0.0625f * 3.0f, age = t - floorf(t);
            const float way = n * 1.5708f + 0.4f;
            box(out, water, frame, cosf(way) * 3.4f * age, 4.6f + 4.5f * age - 8.4f * age * age,
                sinf(way) * 3.4f * age, 0.6f, 0.6f, 0.6f);
        }
        break;
    }
    case Thing::Wheel: {
        const Colour cabins[] = {{226, 60, 52},  {250, 190, 52}, {76, 170, 92},  {60, 126, 226},
                                 {170, 92, 206}, {250, 130, 60}, {70, 200, 210}, {240, 120, 170}};
        constexpr float kRadius = 13.0f, kHub = 16.5f;
        for (const float z : {-2.2f, 2.2f})
            for (const float s : {-1.0f, 1.0f})
                box(out, white, frame.moved(s * 3.6f, 8.2f, z).rolled(s * 12.5f), 0.0f, 0.0f, 0.0f,
                    0.9f, 17.4f, 0.9f);
        const Frame hub = frame.moved(0.0f, kHub, 0.0f);
        box(out, red, hub, 0.0f, 0.0f, 0.0f, 2.2f, 2.2f, 5.6f);
        for (int i = 0; i < 8; ++i)
        {
            const float angle = time * 14.0f + 45.0f * static_cast<float>(i);
            const Frame arm = hub.rolled(angle);
            box(out, white, arm, 0.0f, kRadius * 0.5f, 0.0f, 0.5f, kRadius, 0.5f);
            box(out, white, hub.rolled(angle + 22.5f), 0.0f, kRadius * 0.93f, 0.0f, 10.2f, 0.5f,
                0.5f);
            const Pnt3f at = arm.point(0.0f, kRadius, 0.0f);
            Frame cabin = frame;
            cabin.at = at;
            box(out, paint(cabins[i], 0.1f), cabin, 0.0f, -1.9f, 0.0f, 2.8f, 1.8f, 2.8f);
            box(out, white, cabin, 0.0f, 0.1f, 0.0f, 3.2f, 0.4f, 3.2f);
        }
        break;
    }
    case Thing::Count:
        break;
    }
}

} // namespace GameProps
