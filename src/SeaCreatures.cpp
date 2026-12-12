/************************************************************************
     File:        SeaCreatures.cpp

     Comment:     See SeaCreatures.h. The boxes are the game's, read off
                  its models and checked against where its pictures are
                  not see-through: every face that shows something lands
                  on painted texels (tests/SeaCreaturesCheck.cpp checks
                  the nets against the layouts).

*************************************************************************/

#include "SeaCreatures.h"

#include "MatrixMath.h"

#include <cmath>
#include <cstring>

namespace SeaCreatures
{

// u = u0 + du . (w, h, d) and v = v0 + dv . (w, h, d): the columns of a net
// (u, u + d, u + d + w, u + d + 2w, u + 2d + w, u + 2d + 2w) and its rows
// (v, v + d, v + d + h), as the game cuts each face from them.
#define U0 {0, 0, 0}
#define U1 {0, 0, 1}
#define U2 {1, 0, 1}
#define U3 {2, 0, 1}
#define U4 {1, 0, 2}
#define U5 {2, 0, 2}
#define V0 {0, 0, 0}
#define V1 {0, 0, 1}
#define V2 {0, 1, 1}
const Corner kCube[24] = {
    // +z, the back (the game's south face)
    {{0, 0, 1}, {0, 0, 1}, U5, V1},
    {{1, 0, 1}, {0, 0, 1}, U4, V1},
    {{1, 1, 1}, {0, 0, 1}, U4, V2},
    {{0, 1, 1}, {0, 0, 1}, U5, V2},
    // -z, the front (north)
    {{1, 0, 0}, {0, 0, -1}, U2, V1},
    {{0, 0, 0}, {0, 0, -1}, U1, V1},
    {{0, 1, 0}, {0, 0, -1}, U1, V2},
    {{1, 1, 0}, {0, 0, -1}, U2, V2},
    // +y, the bottom (y grows downward)
    {{0, 1, 0}, {0, 1, 0}, U2, V1},
    {{0, 1, 1}, {0, 1, 0}, U2, V0},
    {{1, 1, 1}, {0, 1, 0}, U3, V0},
    {{1, 1, 0}, {0, 1, 0}, U3, V1},
    // -y, the top
    {{0, 0, 0}, {0, -1, 0}, U1, V1},
    {{1, 0, 0}, {0, -1, 0}, U2, V1},
    {{1, 0, 1}, {0, -1, 0}, U2, V0},
    {{0, 0, 1}, {0, -1, 0}, U1, V0},
    // +x (east)
    {{1, 0, 0}, {1, 0, 0}, U2, V1},
    {{1, 1, 0}, {1, 0, 0}, U2, V2},
    {{1, 1, 1}, {1, 0, 0}, U4, V2},
    {{1, 0, 1}, {1, 0, 0}, U4, V1},
    // -x (west)
    {{0, 0, 1}, {-1, 0, 0}, U0, V1},
    {{0, 1, 1}, {-1, 0, 0}, U0, V2},
    {{0, 1, 0}, {-1, 0, 0}, U1, V2},
    {{0, 0, 0}, {-1, 0, 0}, U1, V1}};
#undef U0
#undef U1
#undef U2
#undef U3
#undef U4
#undef U5
#undef V0
#undef V1
#undef V2

int layoutWidth(int kind)
{
    return kind == TURTLE ? 128 : kind >= SQUID ? 64 : 32;
}

int layoutHeight(int kind)
{
    return kind == TURTLE || kind == DOLPHIN ? 64 : 32;
}

const char *packName(int kind)
{
    switch (kind)
    {
    case COD:
        return "fish/cod";
    case SALMON:
        return "fish/salmon";
    case PUFFERFISH:
        return "fish/pufferfish";
    case TROPICAL_A:
        return "fish/tropical_a";
    case TROPICAL_B:
        return "fish/tropical_b";
    case SQUID:
        // the older games keep it beside the other creatures
        return "squid/squid|squid";
    case GLOW_SQUID:
        return "squid/glow_squid";
    case DOLPHIN:
        // the newer games (26.1 on) keep it in a folder of its own
        return "dolphin/dolphin|dolphin";
    default:
        // the newer games name it turtle/turtle
        return "turtle/big_sea_turtle|turtle/turtle";
    }
}

std::string patternName(int kind, int pattern)
{
    return std::string(kind == TROPICAL_B ? "fish/tropical_b_pattern_"
                                          : "fish/tropical_a_pattern_") +
           std::to_string(pattern);
}

bool fitsFish(int width, int height)
{
    return width >= 32 && width % 32 == 0 && height == width;
}

bool fitsTurtle(int width, int height)
{
    return width >= 128 && width % 128 == 0 && height * 2 == width;
}

bool fitsSquid(int width, int height)
{
    return width >= 64 && width % 64 == 0 && height * 2 == width;
}

bool fitsDolphin(int width, int height)
{
    return width >= 64 && width % 64 == 0 && height == width;
}

bool fits(int kind, int width, int height)
{
    switch (kind)
    {
    case TURTLE:
        return fitsTurtle(width, height);
    case SQUID:
    case GLOW_SQUID:
        return fitsSquid(width, height);
    case DOLPHIN:
        return fitsDolphin(width, height);
    default:
        return fitsFish(width, height);
    }
}

Picture tropical(const Picture &base, const Picture *pattern, const unsigned char body[3],
                 const unsigned char stripes[3])
{
    if (base.width <= 0 || base.height <= 0 ||
        base.rgba.size() < static_cast<size_t>(base.width) * static_cast<size_t>(base.height) * 4)
        return Picture(); // no picture: the fish stays plain
    Picture out = base;
    const bool over = pattern && pattern->width > 0 && pattern->height > 0 &&
                      pattern->rgba.size() >= static_cast<size_t>(pattern->width) *
                                                  static_cast<size_t>(pattern->height) * 4;
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x)
        {
            unsigned char *t = &out.rgba[(static_cast<size_t>(y) * out.width + x) * 4];
            for (int k = 0; k < 3; ++k)
                t[k] = static_cast<unsigned char>(t[k] * body[k] / 255);
            if (!over)
                continue;
            // the pattern's texel over this one (nearest, if its size differs)
            const int px = x * pattern->width / out.width, py = y * pattern->height / out.height;
            const unsigned char *p =
                &pattern->rgba[(static_cast<size_t>(py) * pattern->width + px) * 4];
            if (p[3] < 128)
                continue;
            for (int k = 0; k < 3; ++k)
                t[k] = static_cast<unsigned char>(p[k] * stripes[k] / 255);
            t[3] = 255;
        }
    return out;
}

namespace
{
// A part: parent, pivot, rotation, swing.
Part part(int parent, float px, float py, float pz, float rx = 0, float ry = 0, float rz = 0,
          float sx = 0, float sy = 0, float sz = 0)
{
    return Part{parent, {px, py, pz}, {rx, ry, rz}, {sx, sy, sz}};
}

// A box: part, origin, size, its net's corner in the picture.
Box box(int on, float x, float y, float z, float w, float h, float d, int u, int v)
{
    return Box{on, {x, y, z}, {w, h, d}, u, v};
}

Model cod()
{
    Model m;
    m.parts = {part(-1, 0, 22, 0),                // 0 body
               part(-1, 0, 22, 0),                // 1 head
               part(-1, 0, 22, -3),               // 2 nose
               part(-1, -1, 23, 0, 0, 0, -45),    // 3 right fin, hanging down and out
               part(-1, 1, 23, 0, 0, 0, 45),      // 4 left fin
               part(-1, 0, 22, 7, 0, 0, 0, 0, 1), // 5 tail, wagging
               part(-1, 0, 20, 3)};               // 6 top fin
    m.boxes = {box(0, -1, -2, 0, 2, 4, 7, 0, 0),  box(1, -1, -2, -3, 2, 4, 3, 11, 0),
               box(2, -1, -2, -1, 2, 3, 1, 0, 0), box(3, -2, 0, -1, 2, 0, 2, 24, 1),
               box(4, 0, 0, -1, 2, 0, 2, 24, 4),  box(5, 0, -2, 0, 0, 4, 4, 22, 3),
               box(6, 0, -1, -1, 0, 1, 6, 20, -6)};
    m.centre[0] = 0.0f;
    m.centre[1] = 21.5f;
    m.centre[2] = 3.5f;
    return m;
}

Model salmon()
{
    Model m;
    m.parts = {part(-1, 0, 20, 0),                   // 0 front half
               part(-1, 0, 20, 8, 0, 0, 0, 0, 0.6f), // 1 back half, swaying
               part(-1, 0, 20, 0),                   // 2 head
               part(1, 0, 0, 8, 0, 0, 0, 0, 0.8f),   // 3 tail, on the back half
               part(-1, -1.5f, 21.5f, 0, 0, 0, -45), // 4 right fin
               part(-1, 1.5f, 21.5f, 0, 0, 0, 45)};  // 5 left fin
    m.boxes = {box(0, -1.5f, -2.5f, 0, 3, 5, 8, 0, 0), box(1, -1.5f, -2.5f, 0, 3, 5, 8, 0, 13),
               box(2, -1, -2, -3, 2, 4, 3, 22, 0),     box(3, 0, -2.5f, 0, 0, 5, 6, 20, 10),
               box(0, 0, -4.5f, 6, 0, 2, 2, 4, 2), // the fin on its back, front
               box(1, 0, -4.5f, 0, 0, 2, 3, 2, 3), // and behind it
               box(4, -2, 0, 0, 2, 0, 2, -2, 0),       box(5, 0, 0, 0, 2, 0, 2, 2, 0)};
    m.centre[0] = 0.0f;
    m.centre[1] = 20.0f;
    m.centre[2] = 9.5f;
    return m;
}

Model pufferfish()
{
    // Puffed up, its spines standing out: the front ones lean forward, the
    // back ones back, from the edges of the body.
    Model m;
    m.parts = {part(-1, 0, 22, 0),                     // 0 body
               part(-1, -4, 15, -2, 0, 0, 0, 0, 0, 1), // 1 right fin, beating
               part(-1, 4, 15, -2, 0, 0, 0, 0, 0, -1), // 2 left fin
               part(-1, 0, 14, -4, 45, 0, 0),          // 3 spines on top: front,
               part(-1, 0, 14, 0),                     // 4 middle,
               part(-1, 0, 14, 4, -45, 0, 0),          // 5 back
               part(-1, 0, 22, -4, -45, 0, 0),         // 6 underneath: front,
               part(-1, 0, 22, 0),                     // 7 middle,
               part(-1, 0, 22, 4, 45, 0, 0),           // 8 back
               part(-1, -4, 22, -4, 0, -45, 0),        // 9 on the right: front,
               part(-1, -4, 22, 4, 0, 45, 0),          // 10 back
               part(-1, 4, 22, -4, 0, 45, 0),          // 11 on the left: front,
               part(-1, 4, 22, 4, 0, -45, 0)};         // 12 back
    m.boxes = {box(0, -4, -8, -4, 8, 8, 8, 0, 0),  box(1, -2, 0, 0, 2, 1, 2, 24, 0),
               box(2, 0, 0, 0, 2, 1, 2, 24, 3),    box(3, -4, -1, 0, 8, 1, 0, 15, 17),
               box(4, -4, -1, 0, 8, 1, 1, 14, 16), box(5, -4, -1, 0, 8, 1, 0, 23, 18),
               box(6, -4, 0, 0, 8, 1, 0, 15, 20),  box(7, -4, 0, 0, 8, 1, 0, 15, 20),
               box(8, -4, 0, 0, 8, 1, 0, 15, 20),  box(9, -1, -8, 0, 1, 8, 0, 5, 17),
               box(10, -1, -8, 0, 1, 8, 0, 9, 17), box(11, 0, -8, 0, 1, 8, 0, 1, 17),
               box(12, 0, -8, 0, 1, 8, 0, 9, 17)};
    m.centre[0] = 0.0f;
    m.centre[1] = 18.0f;
    m.centre[2] = 0.0f;
    return m;
}

Model tropicalA()
{
    Model m;
    m.parts = {part(-1, 0, 22, 0),                // 0 body
               part(-1, 0, 22, 3, 0, 0, 0, 0, 1), // 1 tail
               part(-1, -1, 22.5f, 0, 0, 45, 0),  // 2 right fin
               part(-1, 1, 22.5f, 0, 0, -45, 0),  // 3 left fin
               part(-1, 0, 20.5f, -3)};           // 4 top fin
    m.boxes = {box(0, -1, -1.5f, -3, 2, 3, 6, 0, 0), box(1, 0, -1.5f, 0, 0, 3, 6, 22, -6),
               box(2, -2, -1, 0, 2, 2, 0, 2, 16), box(3, 0, -1, 0, 2, 2, 0, 2, 12),
               box(4, 0, -3, 0, 0, 3, 6, 10, -5)};
    m.centre[0] = 0.0f;
    m.centre[1] = 21.0f;
    m.centre[2] = 1.0f;
    return m;
}

Model tropicalB()
{
    Model m;
    m.parts = {part(-1, 0, 19, 0),                // 0 body
               part(-1, 0, 19, 3, 0, 0, 0, 0, 1), // 1 tail
               part(-1, -1, 20, 0, 0, 45, 0),     // 2 right fin
               part(-1, 1, 20, 0, 0, -45, 0),     // 3 left fin
               part(-1, 0, 16, -3),               // 4 top fin
               part(-1, 0, 22, -3)};              // 5 bottom fin
    m.boxes = {box(0, -1, -3, -3, 2, 6, 6, 0, 20), box(1, 0, -3, 0, 0, 6, 5, 21, 16),
               box(2, -2, 0, 0, 2, 2, 0, 2, 16),   box(3, 0, 0, 0, 2, 2, 0, 2, 12),
               box(4, 0, -4, 0, 0, 4, 6, 20, 11),  box(5, 0, 0, 0, 0, 4, 6, 20, 21)};
    m.centre[0] = 0.0f;
    m.centre[1] = 19.0f;
    m.centre[2] = 2.5f;
    return m;
}

Model turtle()
{
    // The shell and the belly are modelled standing up and tipped forward
    // (turned 90 degrees about x), as the game does.
    Model m;
    m.parts = {part(-1, 0, 19, -10),                      // 0 head
               part(-1, 0, 11, -10, 90, 0, 0),            // 1 shell and belly
               part(-1, -3.5f, 22, 11, 0, 0, 0, 0, 0.4f), // 2 right hind flipper
               part(-1, 3.5f, 22, 11, 0, 0, 0, 0, -0.4f), // 3 left hind flipper
               part(-1, -5, 21, -4, 0, 0, 0, 0, 0, 1),    // 4 right front flipper
               part(-1, 5, 21, -4, 0, 0, 0, 0, 0, -1)};   // 5 left front flipper
    m.boxes = {box(0, -3, -1, -3, 6, 5, 6, 3, 0),       box(1, -9.5f, 3, -10, 19, 20, 6, 7, 37),
               box(1, -5.5f, 3, -13, 11, 18, 3, 31, 1), box(2, -2, 0, 0, 4, 1, 10, 1, 23),
               box(3, -2, 0, 0, 4, 1, 10, 1, 12),       box(4, -13, 0, -2, 13, 1, 5, 27, 30),
               box(5, 0, 0, -2, 13, 1, 5, 27, 24)};
    m.centre[0] = 0.0f;
    m.centre[1] = 19.5f;
    m.centre[2] = 4.0f;
    return m;
}
Model squid()
{
    // The body stands up, its top at y = 0; the eight tentacles hang from a
    // ring under it, each turned to face out, so turning one about its own
    // x spreads it outwards (how far: the motion, in degrees).
    Model m;
    m.parts = {part(-1, 0, 8, 0)}; // 0 body
    m.boxes = {box(0, -6, -8, -6, 12, 16, 12, 0, 0)};
    for (int k = 0; k < 8; ++k)
    {
        const float a = static_cast<float>(k) * 0.78539816f;
        m.parts.push_back(part(-1, cosf(a) * 5.0f, 15, sinf(a) * 5.0f, 0,
                               90.0f - 45.0f * static_cast<float>(k), 0, 1));
        m.boxes.push_back(box(k + 1, -1, 0, -1, 2, 18, 2, 48, 0));
    }
    m.centre[0] = 0.0f;
    m.centre[1] = 12.0f;
    m.centre[2] = 0.0f;
    return m;
}

Model dolphin()
{
    // Everything hangs on the body; the tail and its fin beat up and down
    // (a dolphin's tail beats so, not from side to side). The game draws
    // the left flipper's picture mirrored; here both flippers wear it the
    // same way round.
    Model m;
    m.parts = {part(-1, 0, 22, -5),                   // 0 body
               part(0, 0, 0, 0, 60),                  // 1 the fin on its back
               part(0, 2, -2, 4, 60, 0, 120),         // 2 left flipper
               part(0, -2, -2, 4, 60, 0, -120),       // 3 right flipper
               part(0, 0, -2.5f, 11, -6, 0, 0, 0.6f), // 4 tail
               part(4, 0, 0, 9, 0, 0, 0, 1),          // 5 its fin
               part(0, 0, -4, -3)};                   // 6 head
    m.boxes = {box(0, -4, -7, 0, 8, 7, 13, 22, 0),
               box(1, -0.5f, 0, 8, 1, 4, 5, 51, 0),
               box(2, -0.5f, -4, 0, 1, 4, 7, 48, 20),
               box(3, -0.5f, -4, 0, 1, 4, 7, 48, 20),
               box(4, -2, -2.5f, 0, 4, 5, 11, 0, 19),
               box(5, -5, -0.5f, 0, 10, 1, 6, 19, 20),
               box(6, -4, -3, -3, 8, 7, 6, 0, 0),
               box(6, -1, 2, -7, 2, 2, 4, 0, 13)}; // the beak, on the head
    m.centre[0] = 0.0f;
    m.centre[1] = 18.5f;
    m.centre[2] = 3.0f;
    return m;
}
} // namespace

const Model &model(int kind)
{
    static const Model kModels[KIND_COUNT] = {cod(),       salmon(),    pufferfish(),
                                              tropicalA(), tropicalB(), turtle(),
                                              squid(),     squid(),     dolphin()};
    return kModels[kind >= 0 && kind < KIND_COUNT ? kind : COD];
}

void partMatrices(const Model &model, float motion, std::vector<float> &matrices)
{
    matrices.resize(model.parts.size() * 16);
    for (size_t i = 0; i < model.parts.size(); ++i)
    {
        const Part &p = model.parts[i];
        float *m = &matrices[i * 16];
        if (p.parent >= 0 && static_cast<size_t>(p.parent) < i)
            std::memcpy(m, &matrices[static_cast<size_t>(p.parent) * 16], 16 * sizeof(float));
        else
            identity(m);
        translate(m, p.pivot[0], p.pivot[1], p.pivot[2]);
        // about z, then y, then x, as the game turns its parts
        const float z = p.rotation[2] + p.swing[2] * motion;
        const float y = p.rotation[1] + p.swing[1] * motion;
        const float x = p.rotation[0] + p.swing[0] * motion;
        if (z != 0.0f)
            rotate(m, z, 0.0f, 0.0f, 1.0f);
        if (y != 0.0f)
            rotate(m, y, 0.0f, 1.0f, 0.0f);
        if (x != 0.0f)
            rotate(m, x, 1.0f, 0.0f, 0.0f);
    }
}

void cornerUv(int kind, const Box &box, int c, float &u, float &v)
{
    const Corner &k = kCube[c];
    const float *s = box.size;
    u = (static_cast<float>(box.u) + k.du[0] * s[0] + k.du[1] * s[1] + k.du[2] * s[2]) /
        static_cast<float>(layoutWidth(kind));
    v = (static_cast<float>(box.v) + k.dv[0] * s[0] + k.dv[1] * s[1] + k.dv[2] * s[2]) /
        static_cast<float>(layoutHeight(kind));
}

} // namespace SeaCreatures
