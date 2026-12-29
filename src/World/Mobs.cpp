/************************************************************************
     File:        Mobs.cpp

     Comment:     See Mobs.h.

*************************************************************************/

#include <cmath>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include "MatrixMath.h"
#include "Mobs.h"
#include "PixelArt.h"

namespace Mobs
{
namespace
{

const int kWidth = 64, kRows = 32; // the built-in pictures

void put(Picture &p, int x, int y, int r, int g, int b, int a = 255)
{
    if (x < 0 || y < 0 || x >= p.width || y >= p.height)
        return;
    unsigned char *t = &p.rgba[static_cast<size_t>((y * p.width + x) * 4)];
    const int c[4] = {r, g, b, a};
    for (int k = 0; k < 4; ++k)
        t[k] = static_cast<unsigned char>(c[k] < 0 ? 0 : (c[k] > 255 ? 255 : c[k]));
}

struct Colour
{
    int r, g, b;
};

// A colour with a little noise in it, the same for the same texel.
void speckle(Picture &p, int x, int y, Colour c, int amount, unsigned int seed)
{
    const unsigned int span = static_cast<unsigned int>(2 * amount + 1);
    const int n = static_cast<int>(PixelArt::hash(x, y, seed) % span) - amount;
    put(p, x, y, c.r + n, c.g + n, c.b + n);
}

// Fills a rectangle of the picture.
void fill(Picture &p, int x0, int y0, int w, int h, Colour rgb, int amount, unsigned int seed)
{
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
            speckle(p, x, y, rgb, amount, seed);
}

// Fills the whole net of a box: its top and bottom, then its sides.
void fillNet(Picture &p, int u, int v, int w, int h, int d, Colour rgb, int amount,
             unsigned int seed)
{
    fill(p, u + d, v, 2 * w, d, rgb, amount, seed);
    fill(p, u, v + d, 2 * (d + w), h, rgb, amount, seed);
}

Picture blankPicture()
{
    Picture p;
    p.width = kWidth;
    p.height = kRows;
    p.rgba.assign(static_cast<size_t>(kWidth * kRows * 4), 0);
    return p;
}

// Eyes on a face: a dark pupil with the white beside it, towards the
// middle of the face, at x and its mirror (face from x0, w wide).
void eyes(Picture &p, int x0, int w, int y, int inset)
{
    const int left = x0 + inset, right = x0 + w - 1 - inset;
    put(p, left, y, 30, 26, 24);
    put(p, left + 1, y, 236, 236, 236);
    put(p, right, y, 30, 26, 24);
    put(p, right - 1, y, 236, 236, 236);
}

Picture sheepSkin()
{
    Picture p = blankPicture();
    const Colour wool{222, 222, 216}, face{204, 168, 144}, skin{200, 164, 140};
    fillNet(p, 0, 0, 6, 6, 8, wool, 8, 11u); // the head, woolly round the face
    fill(p, 8, 8, 6, 6, face, 6, 12u);       // the face
    eyes(p, 8, 6, 10, 0);
    fill(p, 10, 12, 2, 1, Colour{232, 150, 150}, 4, 13u); // the nose
    fillNet(p, 28, 8, 8, 16, 6, skin, 8, 14u);            // under the wool
    fillNet(p, 0, 16, 4, 12, 4, face, 6, 15u);            // legs
    fill(p, 0, 30, 16, 2, Colour{96, 78, 66}, 4, 16u);    // hooves
    return p;
}

Picture sheepWool()
{
    Picture p = blankPicture();
    const Colour wool{236, 236, 232};
    fillNet(p, 0, 0, 6, 6, 6, wool, 10, 21u);
    fillNet(p, 28, 8, 8, 16, 6, wool, 10, 22u);
    fillNet(p, 0, 16, 4, 6, 4, wool, 10, 23u);
    return p;
}

Picture pigSkin()
{
    Picture p = blankPicture();
    const Colour pink{238, 164, 168};
    fillNet(p, 0, 0, 8, 8, 8, pink, 8, 31u);
    eyes(p, 8, 8, 12, 0);
    fillNet(p, 16, 16, 4, 3, 1, Colour{250, 190, 196}, 4, 32u); // the snout
    put(p, 17, 18, 160, 90, 100);                               // nostrils
    put(p, 20, 18, 160, 90, 100);
    fillNet(p, 28, 8, 10, 16, 8, pink, 8, 33u);
    fillNet(p, 0, 16, 4, 6, 4, pink, 8, 34u);
    fill(p, 0, 25, 16, 1, Colour{150, 96, 100}, 4, 35u); // trotters
    return p;
}

Picture cowSkin()
{
    Picture p = blankPicture();
    const Colour brown{84, 58, 42}, white{232, 230, 224};
    fillNet(p, 0, 0, 8, 8, 6, brown, 8, 41u);
    eyes(p, 6, 8, 9, 1);
    fill(p, 6, 11, 8, 3, Colour{204, 194, 176}, 5, 42u); // the muzzle
    put(p, 8, 12, 60, 44, 40);
    put(p, 11, 12, 60, 44, 40);
    fillNet(p, 22, 0, 1, 3, 1, Colour{222, 216, 198}, 4, 43u); // horns
    fillNet(p, 18, 4, 12, 18, 10, brown, 8, 44u);
    // white patches, in blobs three texels across
    for (int y = 4; y < 32; ++y)
        for (int x = 18; x < 62; ++x)
            if (p.rgba[static_cast<size_t>((y * kWidth + x) * 4 + 3)] != 0 &&
                PixelArt::hash(x / 3, y / 3, 45u) % 3u == 0u)
                speckle(p, x, y, white, 6, 46u);
    fillNet(p, 52, 0, 4, 6, 1, Colour{232, 164, 164}, 4, 47u); // the udder
    fillNet(p, 0, 16, 4, 12, 4, brown, 8, 48u);
    fill(p, 0, 30, 16, 2, Colour{52, 48, 46}, 3, 49u); // hooves
    return p;
}

// One face of a box: its corners, and the texture coordinate at each, in
// the game's pixels.
struct Corner
{
    float x, y, z, u, v;
};

// Where the quads go: the batches, the box's own batch in them, and how
// the animal stands in the world (step 10b: no OpenGL, the vertices in
// world space as the matrix stack would have put them).
struct Out
{
    BlockMesh::Batches &batches;
    int batch;
    const float *model;
    const float *colour;
    float atlas = 64;
};

void quad(float nx, float ny, float nz, const Corner (&c)[4], const Out &out)
{
    const float normal[3] = {nx, ny, nz};
    std::vector<BlockMesh::Vertex> &batch = out.batches[static_cast<size_t>(out.batch)];
    for (const Corner &k : c)
    {
        BlockMesh::Vertex v;
        const float p[3] = {k.x, k.y, k.z};
        transformPoint(out.model, p, v.pos);
        transformNormal(out.model, normal, v.normal);
        // a square picture: parrots use a 32-pixel net
        v.uv[0] = k.u / out.atlas;
        v.uv[1] = k.v / out.atlas;
        for (int i = 0; i < 3; ++i)
            v.color[i] = out.colour[i];
        // no glow, no sway, no crystal light, all the sky's
        v.extra[0] = v.extra[1] = v.extra[2] = 0.0f;
        v.extra[3] = 1.0f;
        batch.push_back(v);
    }
}

// A box's six faces, as the game cuts them from the picture (see Mobs.h).
void boxQuads(const Box &b, const Out &out)
{
    const float x0 = b.x0, y0 = b.y0, z0 = b.z0, x1 = b.x1, y1 = b.y1, z1 = b.z1;
    const float u = static_cast<float>(b.u), v = static_cast<float>(b.v);
    const float w = static_cast<float>(b.w), h = static_cast<float>(b.h),
                d = static_cast<float>(b.d);
    // the four columns of the side row, and the two rows
    const float a0 = u, a1 = u + d, a2 = u + d + w, a3 = u + 2 * d + w, a4 = u + 2 * d + 2 * w;
    const float r0 = v, r1 = v + d, r2 = v + d + h;
    if (!b.lying)
    {
        quad(0, 0, 1,
             {{x0, y0, z1, a1, r2},
              {x1, y0, z1, a2, r2},
              {x1, y1, z1, a2, r1},
              {x0, y1, z1, a1, r1}},
             out); // front (the face)
        quad(0, 0, -1,
             {{x1, y0, z0, a3, r2},
              {x0, y0, z0, a4, r2},
              {x0, y1, z0, a4, r1},
              {x1, y1, z0, a3, r1}},
             out);
        quad(-1, 0, 0,
             {{x0, y0, z0, a0, r2},
              {x0, y0, z1, a1, r2},
              {x0, y1, z1, a1, r1},
              {x0, y1, z0, a0, r1}},
             out); // its right side
        quad(1, 0, 0,
             {{x1, y0, z1, a2, r2},
              {x1, y0, z0, a3, r2},
              {x1, y1, z0, a3, r1},
              {x1, y1, z1, a2, r1}},
             out);
        quad(0, 1, 0,
             {{x0, y1, z1, a1, r1},
              {x1, y1, z1, a2, r1},
              {x1, y1, z0, a2, r0},
              {x0, y1, z0, a1, r0}},
             out);
        quad(0, -1, 0,
             {{x0, y0, z0, a2, r1},
              {x1, y0, z0, a2 + w, r1},
              {x1, y0, z1, a2 + w, r0},
              {x0, y0, z1, a2, r0}},
             out);
        return;
    }
    // Tipped forward: the picture's front face is the belly and its back
    // face the back, both running from the head (r1) to the tail (r2);
    // its top is the chest and its bottom the rump.
    quad(0, -1, 0,
         {{x0, y0, z0, a1, r2}, {x1, y0, z0, a2, r2}, {x1, y0, z1, a2, r1}, {x0, y0, z1, a1, r1}},
         out);
    quad(0, 1, 0,
         {{x0, y1, z1, a4, r1}, {x1, y1, z1, a3, r1}, {x1, y1, z0, a3, r2}, {x0, y1, z0, a4, r2}},
         out);
    quad(-1, 0, 0,
         {{x0, y0, z0, a1, r2}, {x0, y0, z1, a1, r1}, {x0, y1, z1, a0, r1}, {x0, y1, z0, a0, r2}},
         out);
    quad(1, 0, 0,
         {{x1, y0, z1, a2, r1}, {x1, y0, z0, a2, r2}, {x1, y1, z0, a3, r2}, {x1, y1, z1, a3, r1}},
         out);
    quad(0, 0, 1,
         {{x0, y0, z1, a1, r1}, {x1, y0, z1, a2, r1}, {x1, y1, z1, a2, r0}, {x0, y1, z1, a1, r0}},
         out);
    quad(0, 0, -1,
         {{x1, y0, z0, a2, r1},
          {x0, y0, z0, a2 + w, r1},
          {x0, y1, z0, a2 + w, r0},
          {x1, y1, z0, a2, r0}},
         out);
}

// Four legs, legW square and `tall` high, centred at x = +-spread and at
// z = front and z = back.
void addLegs(std::vector<Box> &out, int skin, float spread, float front, float back, float tall,
             int u, int v, int legW, int legH)
{
    const float half = static_cast<float>(legW) / 2.0f;
    const float xs[4] = {-spread, spread, -spread, spread};
    const float zs[4] = {front, front, back, back};
    for (int k = 0; k < 4; ++k)
        out.push_back(Box{xs[k] - half, 0.0f, zs[k] - half, xs[k] + half, tall, zs[k] + half, u, v,
                          legW, legH, legW, false, skin, k + 1});
}

} // namespace

Picture builtin(int skin)
{
    switch (skin)
    {
    case PANDA_SKIN:
    case GOAT_SKIN:
    case FROG_SKIN:
    case TEMPERATE_FROG_SKIN:
    case STRIDER_SKIN: {
        Picture p;
        p.width = (skin == FROG_SKIN || skin == TEMPERATE_FROG_SKIN) ? 48 : 64;
        p.height = skin == STRIDER_SKIN ? 128 : p.width;
        p.rgba.resize(static_cast<size_t>(p.width) * p.height * 4);
        const Colour coal{32, 29, 38}, cream{249, 240, 212}, ginger{231, 120, 51};
        if (skin == PANDA_SKIN)
        {
            fillNet(p, 0, 25, 19, 26, 13, cream, 9, 71);
            fill(p, 0, 38, 64, 9, coal, 7, 72);
            fillNet(p, 40, 0, 6, 9, 6, coal, 8, 73);
            fillNet(p, 52, 25, 5, 4, 1, coal, 6, 74);
            fillNet(p, 0, 6, 13, 10, 9, cream, 7, 75);
            for (int x : {10, 17})
            {
                fill(p, x, 18, 4, 4, coal, 5, 76);
                put(p, x + 1, 19, 255, 255, 255);
            }
            fillNet(p, 45, 16, 7, 5, 2, {228, 214, 192}, 5, 77);
            fill(p, 49, 18, 3, 2, coal, 2, 78);
        }
        else if (skin == GOAT_SKIN)
        {
            fillNet(p, 0, 28, 11, 14, 11, cream, 12, 80);
            fillNet(p, 1, 1, 9, 11, 16, {203, 182, 158}, 12, 81);
            fillNet(p, 34, 46, 5, 7, 10, cream, 11, 82);
            fillNet(p, 12, 55, 2, 7, 2, {84, 67, 63}, 10, 83);
            fillNet(p, 2, 61, 3, 2, 1, {184, 144, 120}, 6, 84);
            fillNet(p, 49, 2, 3, 10, 3, cream, 11, 85);
            fillNet(p, 49, 29, 3, 6, 3, cream, 11, 86);
            fill(p, 49, 13, 12, 2, coal, 6, 87);
            fill(p, 49, 36, 12, 2, coal, 6, 88);
            fill(p, 44, 60, 5, 3, {175, 134, 112}, 6, 89);
            for (int x : {42, 44, 48, 50})
                put(p, x, 58, 40, 28, 20);
        }
        else if (skin == FROG_SKIN || skin == TEMPERATE_FROG_SKIN)
        {
            const Colour body = skin == FROG_SKIN ? Colour{89, 136, 42} : ginger;
            fillNet(p, 3, 1, 7, 3, 9, cream, 8, 90);
            fillNet(p, 0, 13, 7, 2, 9, body, 12, 91);
            fillNet(p, 0, 0, 3, 2, 3, body, 7, 92);
            fillNet(p, 0, 5, 3, 2, 3, body, 7, 93);
            for (int y : {3, 8})
                fill(p, 3, y, 3, 2, coal, 3, 94);
            fillNet(p, 0, 32, 2, 3, 3, body, 7, 95);
            fillNet(p, 0, 25, 3, 3, 4, body, 9, 96);
        }
        else
        {
            fillNet(p, 0, 0, 16, 14, 16, {191, 49, 44}, 23, 100);
            fillNet(p, 0, 32, 4, 16, 4, {87, 48, 43}, 16, 101);
            fillNet(p, 0, 55, 4, 16, 4, {87, 48, 43}, 16, 102);
            for (int x : {17, 27})
            {
                fill(p, x, 21, 4, 3, cream, 2, 103);
                fill(p, x + 1, 21, 2, 3, coal, 3, 104);
            }
            fill(p, 20, 26, 8, 1, coal, 4, 105);
            fill(p, 16, 27, 16, 3, {98, 46, 46}, 15, 106);
        }
        return p;
    }
    case SHEEP_SKIN:
        return sheepSkin();
    case SHEEP_WOOL:
        return sheepWool();
    case PIG_SKIN:
        return pigSkin();
    case CHICKEN_SKIN: {
        Picture p = blankPicture();
        const Colour ivory{242, 239, 225};
        fillNet(p, 0, 0, 4, 6, 3, ivory, 10, 31);
        fillNet(p, 0, 9, 6, 8, 6, ivory, 10, 31);
        fillNet(p, 24, 13, 1, 4, 6, ivory, 10, 31);
        fillNet(p, 14, 0, 4, 2, 2, {252, 175, 42}, 12, 32);
        fillNet(p, 14, 4, 2, 2, 2, {202, 38, 30}, 8, 33);
        fillNet(p, 26, 0, 3, 5, 3, {235, 154, 38}, 8, 34);
        put(p, 3, 5, 30, 20, 13);
        put(p, 6, 5, 30, 20, 13);
        return p;
    }
    case BEE_SKIN: {
        Picture p = blankPicture();
        fillNet(p, 0, 0, 7, 7, 10, {255, 190, 39}, 14, 35);
        for (int x : {1, 6, 18, 23})
            fill(p, x, 10, 2, 7, {64, 36, 23}, 6, 36);
        for (int y : {2, 7})
            fill(p, 10, y, 14, 2, {64, 36, 23}, 6, 36);
        for (int x : {10, 15})
        {
            fill(p, x, 12, 2, 3, {27, 19, 31}, 3, 37);
            put(p, x, 12, 176, 240, 255);
        }
        fill(p, 0, 18, 30, 7, {200, 244, 255}, 9, 38);
        return p;
    }
    case RED_SKIN:
    case BLUE_SKIN:
    case GREEN_SKIN: {
        Picture p = blankPicture();
        p.width = 32;
        p.rgba.resize(32 * 32 * 4);
        const Colour plumage = skin == RED_SKIN    ? Colour{228, 34, 32}
                               : skin == BLUE_SKIN ? Colour{31, 137, 241}
                                                   : Colour{98, 201, 44};
        fillNet(p, 2, 2, 2, 3, 2, plumage, 10, 39);
        fillNet(p, 2, 8, 3, 6, 3, plumage, 12, 39);
        fillNet(p, 19, 8, 1, 5, 3, plumage, 12, 39);
        fill(p, 19, 12, 8, 2, {255, 201, 32}, 9, 40);
        fill(p, 19, 14, 8, 2, {26, 71, 180}, 10, 41);
        fillNet(p, 22, 1, 2, 4, 1, {25, 66, 163}, 10, 42);
        fillNet(p, 11, 7, 1, 2, 1, {255, 168, 34}, 6, 43);
        for (int x : {2, 6})
        {
            fill(p, x, 4, 2, 2, {252, 241, 214}, 4, 44);
            put(p, x, 5, 22, 17, 32);
        }
        return p;
    }
    default:
        return cowSkin();
    }
}

const char *packNames(int skin)
{
    switch (skin)
    {
    case SHEEP_SKIN:
        return "sheep/sheep";
    case SHEEP_WOOL:
        return "sheep/sheep_wool|sheep/sheep_fur";
    case PIG_SKIN:
        return "pig/pig_temperate|pig/pig|pig";
    case CHICKEN_SKIN:
        return "chicken/chicken_temperate|chicken/chicken|chicken";
    case BEE_SKIN:
        return "bee/bee";
    case RED_SKIN:
        return "parrot/parrot_red_blue";
    case BLUE_SKIN:
        return "parrot/parrot_blue";
    case GREEN_SKIN:
        return "parrot/parrot_green";
    case PANDA_SKIN:
        return "panda/panda|panda/playful_panda|panda/brown_panda";
    case GOAT_SKIN:
        return "goat/goat";
    case FROG_SKIN:
        return "frog/frog_cold|frog/cold_frog|frog/frog_temperate|frog/temperate_frog|"
               "frog/frog_warm|frog/warm_frog";
    case TEMPERATE_FROG_SKIN:
        return "frog/frog_temperate|frog/temperate_frog|frog/frog_cold|frog/cold_frog|"
               "frog/frog_warm|frog/warm_frog";
    case STRIDER_SKIN:
        return "strider/strider";
    default:
        return "cow/cow_temperate|cow/cow|cow";
    }
}

bool fits(int width, int height)
{
    return width >= 64 && width % 64 == 0 && (height * 2 == width || height == width);
}

bool fitsParrot(int width, int height)
{
    return width >= 32 && width % 32 == 0 && width == height;
}

std::vector<Box> model(int kind)
{
    // In the game's pixels, from its models: the heads stick out in front
    // of the bodies, which lie on the legs.
    std::vector<Box> out;
    if (kind == PANDA)
    {
        out = {{-9.5f, 9, -13, 9.5f, 22, 13, 0, 25, 19, 26, 13, true, PANDA_SKIN, 0},
               {-6.5f, 12, 13, 6.5f, 22, 22, 0, 6, 13, 10, 9, false, PANDA_SKIN, 0},
               {-3.5f, 12, 22, 3.5f, 17, 24, 45, 16, 7, 5, 2, false, PANDA_SKIN, 0},
               {-8, 21, 16, -3, 25, 17, 52, 25, 5, 4, 1, false, PANDA_SKIN, 0},
               {3, 21, 16, 8, 25, 17, 52, 25, 5, 4, 1, false, PANDA_SKIN, 0}};
        addLegs(out, PANDA_SKIN, 6, 9, -9, 9, 40, 0, 6, 9);
        return out;
    }
    if (kind == GOAT)
    {
        return {{-5.5f, 9, -6, 5.5f, 20, 8, 0, 28, 11, 14, 11, true, GOAT_SKIN, 0},
                {-4.5f, 6, -10, 4.5f, 17, 6, 1, 1, 9, 11, 16, false, GOAT_SKIN, 0},
                {-2.5f, 15, 8, 2.5f, 22, 18, 34, 46, 5, 7, 10, false, GOAT_SKIN, 0},
                {-2.5f, 22, 9, -0.5f, 29, 11, 12, 55, 2, 7, 2, false, GOAT_SKIN, 0},
                {0.5f, 22, 9, 2.5f, 29, 11, 12, 55, 2, 7, 2, false, GOAT_SKIN, 0},
                {-5.5f, 19, 11, -2.5f, 21, 12, 2, 61, 3, 2, 1, false, GOAT_SKIN, 0},
                {2.5f, 19, 11, 5.5f, 21, 12, 2, 61, 3, 2, 1, false, GOAT_SKIN, 0},
                {-4, 0, 4, -1, 10, 7, 49, 2, 3, 10, 3, false, GOAT_SKIN, 1},
                {1, 0, 4, 4, 10, 7, 49, 2, 3, 10, 3, false, GOAT_SKIN, 2},
                {-4, 0, -9, -1, 6, -6, 49, 29, 3, 6, 3, false, GOAT_SKIN, 3},
                {1, 0, -9, 4, 6, -6, 49, 29, 3, 6, 3, false, GOAT_SKIN, 4}};
    }
    if (kind == FROG)
    {
        return {{-3.5f, 1, -4.5f, 3.5f, 4, 4.5f, 3, 1, 7, 3, 9, false, FROG_SKIN, 0},
                {-3.5f, 4, -4, 3.5f, 6, 5, 0, 13, 7, 2, 9, false, FROG_SKIN, 0},
                {-3.5f, 6, 1, -0.5f, 8, 4, 0, 0, 3, 2, 3, false, FROG_SKIN, 0},
                {0.5f, 6, 1, 3.5f, 8, 4, 0, 5, 3, 2, 3, false, FROG_SKIN, 0},
                {-5.5f, 0, 1, -3.5f, 3, 4, 0, 32, 2, 3, 3, false, FROG_SKIN, 1},
                {3.5f, 0, 1, 5.5f, 3, 4, 0, 32, 2, 3, 3, false, FROG_SKIN, 2},
                {-6.5f, 0, -4, -3.5f, 3, 0, 0, 25, 3, 3, 4, false, FROG_SKIN, 3},
                {3.5f, 0, -4, 6.5f, 3, 0, 0, 25, 3, 3, 4, false, FROG_SKIN, 4}};
    }
    if (kind == STRIDER)
    {
        return {{-8, 16, -8, 8, 30, 8, 0, 0, 16, 14, 16, false, STRIDER_SKIN, 0},
                {-6, 0, -2, -2, 16, 2, 0, 32, 4, 16, 4, false, STRIDER_SKIN, 1},
                {2, 0, -2, 6, 16, 2, 0, 55, 4, 16, 4, false, STRIDER_SKIN, 2}};
    }
    if (kind >= RED_PARROT && kind <= GREEN_PARROT)
    {
        const int skin = RED_SKIN + (kind - RED_PARROT);
        return {{-1.5f, 4, -2, 1.5f, 10, 1, 2, 8, 3, 6, 3, false, skin, 0},
                {-1, 1, -3, 1, 5, -2, 22, 1, 2, 4, 1, false, skin, 0},
                {-1, 9, 0, 1, 12, 2, 2, 2, 2, 3, 2, false, skin, 0},
                {-0.5f, 9.5f, 2, 0.5f, 11.5f, 3, 11, 7, 1, 2, 1, false, skin, 0},
                {-2, 4, -2, -1, 9, 1, 19, 8, 1, 5, 3, false, skin, 1},
                {1, 4, -2, 2, 9, 1, 19, 8, 1, 5, 3, false, skin, 2}};
    }
    if (kind == BEE)
    {
        return {{-3.5f, 1, -5, 3.5f, 8, 5, 0, 0, 7, 7, 10, false, BEE_SKIN, 0},
                {-10, 8, -3, -1, 9, 3, 0, 18, 9, 1, 6, false, BEE_SKIN, 1},
                {1, 8, -3, 10, 9, 3, 0, 18, 9, 1, 6, false, BEE_SKIN, 2}};
    }
    if (kind == CHICKEN)
    {
        return {{-2, 9, 3, 2, 15, 6, 0, 0, 4, 6, 3, false, CHICKEN_SKIN, 0},
                {-2, 10, 6, 2, 12, 8, 14, 0, 4, 2, 2, false, CHICKEN_SKIN, 0},
                {-1, 8, 6, 1, 10, 8, 14, 4, 2, 2, 2, false, CHICKEN_SKIN, 0},
                {-3, 5, -4, 3, 11, 4, 0, 9, 6, 8, 6, true, CHICKEN_SKIN, 0},
                {-4, 7, -3, -3, 11, 3, 24, 13, 1, 4, 6, false, CHICKEN_SKIN, 0},
                {3, 7, -3, 4, 11, 3, 24, 13, 1, 4, 6, false, CHICKEN_SKIN, 0},
                {-3, 0, -1, 0, 5, 2, 26, 0, 3, 5, 3, false, CHICKEN_SKIN, 1},
                {0, 0, -1, 3, 5, 2, 26, 0, 3, 5, 3, false, CHICKEN_SKIN, 2}};
    }
    if (kind == SHEEP)
    {
        out.push_back(Box{-3, 16, 6, 3, 22, 14, 0, 0, 6, 6, 8, false, SHEEP_SKIN, 0});
        out.push_back(Box{-4, 12, -8, 4, 18, 8, 28, 8, 8, 16, 6, true, SHEEP_SKIN, 0});
        addLegs(out, SHEEP_SKIN, 3, 5, -7, 12, 0, 16, 4, 12);
        // the wool, a little bigger than what it covers
        out.push_back(
            Box{-3.6f, 15.4f, 5.4f, 3.6f, 22.6f, 12.6f, 0, 0, 6, 6, 6, false, SHEEP_WOOL, 0});
        out.push_back(Box{-5.75f, 10.25f, -9.75f, 5.75f, 19.75f, 9.75f, 28, 8, 8, 16, 6, true,
                          SHEEP_WOOL, 0});
        const float xs[4] = {-3, 3, -3, 3}, zs[4] = {5, 5, -7, -7};
        for (int k = 0; k < 4; ++k)
            out.push_back(Box{xs[k] - 2.5f, 5.5f, zs[k] - 2.5f, xs[k] + 2.5f, 12.5f, zs[k] + 2.5f,
                              0, 16, 4, 6, 4, false, SHEEP_WOOL, k + 1});
    }
    else if (kind == PIG)
    {
        out.push_back(Box{-4, 8, 6, 4, 16, 14, 0, 0, 8, 8, 8, false, PIG_SKIN, 0});
        out.push_back(Box{-2, 9, 14, 2, 12, 15, 16, 16, 4, 3, 1, false, PIG_SKIN, 0}); // snout
        out.push_back(Box{-5, 6, -8, 5, 14, 8, 28, 8, 10, 16, 8, true, PIG_SKIN, 0});
        addLegs(out, PIG_SKIN, 3, 5, -7, 6, 0, 16, 4, 6);
    }
    else
    {
        out.push_back(Box{-4, 16, 8, 4, 24, 14, 0, 0, 8, 8, 6, false, COW_SKIN, 0});
        out.push_back(Box{-5, 22, 11, -4, 25, 12, 22, 0, 1, 3, 1, false, COW_SKIN, 0}); // horns
        out.push_back(Box{4, 22, 11, 5, 25, 12, 22, 0, 1, 3, 1, false, COW_SKIN, 0});
        out.push_back(Box{-6, 12, -10, 6, 22, 8, 18, 4, 12, 18, 10, true, COW_SKIN, 0});
        out.push_back(Box{-2, 11, -10, 2, 12, -4, 52, 0, 4, 6, 1, true, COW_SKIN, 0}); // udder
        addLegs(out, COW_SKIN, 4, 6, -7, 12, 0, 16, 4, 12);
    }
    return out;
}

Picture square(Picture picture, int skin)
{
    if (picture.width > 0 && picture.height * 2 == picture.width)
    {
        picture.rgba.resize(static_cast<size_t>(picture.width) * picture.width * 4, 0);
        picture.height = picture.width;
    }
    // The strider uses the full height of a portrait atlas. The terrain
    // uploader expects power-of-two squares, including for 48px frogs.
    const int extent = picture.height;
    if (extent <= 0)
        return picture;
    int side = 1;
    while (side < extent)
        side *= 2;
    // Keep UV edges on integral texels. A frog occupies 48/64 of each
    // axis, including for HD variants that need a larger power-of-two atlas.
    const int span = (skin == FROG_SKIN || skin == TEMPERATE_FROG_SKIN) ? side / 4 * 3 : side;
    if (span == side && picture.width == side && extent == side)
        return picture;
    Picture padded{side, side, {}};
    padded.rgba.resize(static_cast<size_t>(side) * side * 4);
    for (int y = 0; y < span; ++y)
        for (int x = 0; x < span; ++x)
        {
            const int u = static_cast<int>((2LL * x + 1) * extent / (2 * span));
            const int v = static_cast<int>((2LL * y + 1) * extent / (2 * span));
            if (u >= picture.width)
                continue;
            for (int k = 0; k < 4; ++k)
                padded.rgba[(static_cast<size_t>(y) * side + x) * 4 + k] =
                    picture.rgba[(static_cast<size_t>(v) * picture.width + u) * 4 + k];
        }
    return padded;
}

void upload(Skins &skins, int skin, const Picture &picture)
{
    const Picture laid = square(picture, skin);
    unsigned int &texture = skins.texture[skin];
    if (texture == 0)
        glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, laid.width, laid.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 laid.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
}

FrogPose frogPose(const float reach[4], float seconds, float phase)
{
    // Each excursion returns to the same patch, so a seek needs no simulation.
    // Vary the destination, pauses and which leg is walked instead of hopped.
    const float clock = (seconds + phase) / 6.f;
    const float trip = floorf(clock);
    const float time = (clock - trip) * 6.f;
    const auto direction = [&](float n) {
        const int start = static_cast<int>(2.f + 1.99f * sinf(n * 2.37f + phase));
        for (int i = 0; i < 4; ++i)
            if (reach[(start + i) % 4] > 0)
                return (start + i) % 4;
        return 0;
    };
    const int d = direction(trip);
    const bool back = time >= 3;
    const float local = back ? time - 3 : time;
    const float seed = sinf(phase + 4.7f * trip);
    const bool jump = (seed > 0) != back;
    const float delay = 0.78f + 0.18f * seed;
    const float duration = jump ? 0.62f : 1.88f;
    const auto ease = [](float t) {
        t = fminf(1, fmaxf(0, t));
        return t * t * (3 - 2 * t);
    };
    const float u = fminf(1, fmaxf(0, (local - delay) / duration));
    const float angle = 90.f * static_cast<float>(d);
    const float from = back ? angle : 90.f * static_cast<float>(direction(trip - 1)) + 180.f;
    const float to = back ? angle + 180.f : angle;
    const float turn = remainderf(to - from, 360.f);
    const float yaw = from + turn * ease(local / delay);
    if (reach[d] == 0)
        return {0, 0, 98 + 22 * sinf(seconds + phase), 0, 0, 0, 0};
    const float travel = jump ? u : ease(u);
    // Stop short on some trips instead of always pacing to the far edge.
    const float span = reach[d] * (0.82f + 0.18f * cosf(trip * 3.7f + phase));
    const float distance = span * (back ? 1 - travel : travel);
    const float arc = 4 * u * (1 - u);
    const float crouch =
        jump ? ease((local - delay + 0.20f) / 0.17f) * (1 - ease(u * 4)) +
                   ease((u - 0.82f) / 0.18f) * (1 - ease((local - delay - duration) / 0.2f))
             : 0;
    constexpr float dx[] = {0, 1, 0, -1}, dz[] = {1, 0, -1, 0};
    return {dx[d] * distance,
            dz[d] * distance,
            yaw,
            jump ? arc * (0.62f + 0.16f * span) : 0.f,
            jump ? 0.f : 0.46f * arc * sinf(6.2831853f * travel * span),
            jump ? arc : 0.f,
            crouch};
}

void quads(int kind, float stride, const float wool[3], const float where[16], int firstSkin,
           BlockMesh::Batches &out, float leap, bool temperateFrog)
{
    static const std::vector<Box> kModels[KIND_COUNT] = {
        model(SHEEP), model(PIG),        model(COW),         model(CHICKEN),
        model(BEE),   model(RED_PARROT), model(BLUE_PARROT), model(GREEN_PARROT),
        model(PANDA), model(GOAT),       model(FROG),        model(STRIDER)};
    const int idx = (kind >= 0 && kind < KIND_COUNT) ? kind : COW;
    if (out.size() < static_cast<size_t>(firstSkin + SKIN_COUNT))
        out.resize(static_cast<size_t>(firstSkin + SKIN_COUNT));
    // The legs swing about their tops in pairs, front left with back right.

    const float atlas = idx >= RED_PARROT && idx <= GREEN_PARROT ? 32.0f
                        : idx == STRIDER                         ? 128.0f
                                                                 : 64.0f;
    const float swing = stride * 30.0f;
    static const float kWhite[3] = {1.0f, 1.0f, 1.0f};
    for (const Box &b : kModels[idx])
    {
        const int texture =
            firstSkin + (temperateFrog && idx == FROG ? TEMPERATE_FROG_SKIN : b.skin);
        const float *colour = b.skin == SHEEP_WOOL ? wool : kWhite;
        if (b.leg == 0)
        {
            boxQuads(b, Out{out, texture, where, colour, atlas});
            continue;
        }
        // glTranslatef, glRotatef, glTranslatef back, as the leg was drawn
        const float cx = (b.x0 + b.x1) * 0.5f, cz = (b.z0 + b.z1) * 0.5f;
        float leg[16];
        for (int k = 0; k < 16; ++k)
            leg[k] = where[k];
        if (idx >= BEE && idx <= GREEN_PARROT)
        {
            const float side = b.leg == 1 ? -1.0f : 1.0f;
            const float joint = idx == BEE ? 8.0f : 9.0f;
            translate(leg, side, joint, cz);
            rotate(leg, side * ((idx == BEE ? 15.0f : 80.0f) + stride * 39.0f), 0, 0, 1);
            translate(leg, -side, -joint, -cz);
            boxQuads(b, Out{out, texture, leg, colour, atlas});
            continue;
        }
        const float hip = b.skin == SHEEP_WOOL ? 12.0f : b.y1;
        translate(leg, cx, hip, cz);
        float angle = b.leg == 1 || b.leg == 4 ? swing : -swing;
        if (idx == FROG)
            angle += leap * (b.leg <= 2 ? -32.f : 55.f);
        rotate(leg, angle, 1.0f, 0.0f, 0.0f);
        translate(leg, -cx, -hip, -cz);
        boxQuads(b, Out{out, texture, leg, colour, atlas});
    }
}

} // namespace Mobs
