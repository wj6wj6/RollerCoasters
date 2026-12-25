/************************************************************************
     File:        SeaLife.h

     Comment:     The boxes the sea life and the show (TourScenes.h) are built from,
                  and the pictures they wear. OceanWorld::seaLife() puts them all
                  together.

*************************************************************************/
#pragma once

#include <array>
#include <cstring>
#include <vector>

#include "MatrixMath.h"
#include "OceanWorld.h"
#include "SeaCreatures.h"

namespace Sea
{

// Four 64x32 unfolded cube nets. The first three modulate the original
// colour. The muzzle has a dark lip and nostrils.
enum class Surface
{
    Scales,
    Stone,
    Skin,
    Crystal
};

// How wide the show's atlas (TourShow::tourAtlas()) is, in texels.
constexpr int tourWidth = 256;

void mapSurface(OceanWorld::Box &box, int atlas, Surface surface);

// The sea life as boxes (OceanWorld::seaLife), with OpenGL's matrix stack,
// current colour and glow kept by hand: each call does to `matrix` what the
// OpenGL call of the same name did to the top of the stack (MatrixMath.h's
// translate, rotate and scale multiply on the right as they do), and box()
// is a box drawn with the matrix, colour and glow as they are now.
struct Life
{
    explicit Life(std::vector<OceanWorld::Box> &boxes) : out(boxes)
    {
        identity(matrix);
    }
    void push()
    {
        saved.emplace_back();
        std::memcpy(saved.back().data(), matrix, sizeof(matrix));
    }
    void pop()
    {
        std::memcpy(matrix, saved.back().data(), sizeof(matrix));
        saved.pop_back();
    }
    void translate(float x, float y, float z)
    {
        ::translate(matrix, x, y, z);
    }
    void rotate(float degrees, float x, float y, float z)
    {
        ::rotate(matrix, degrees, x, y, z);
    }
    void scale(float x, float y, float z)
    {
        ::scale(matrix, x, y, z);
    }
    void colour(const unsigned char rgb[3])
    {
        colour(rgb[0], rgb[1], rgb[2]);
    }
    void colour(int r, int g, int b)
    {
        current[0] = static_cast<unsigned char>(r);
        current[1] = static_cast<unsigned char>(g);
        current[2] = static_cast<unsigned char>(b);
    }
    void box(float x0, float y0, float z0, float x1, float y1, float z1)
    {
        OceanWorld::Box b;
        std::memcpy(b.model, matrix, sizeof(matrix));
        b.lo[0] = x0;
        b.lo[1] = y0;
        b.lo[2] = z0;
        b.hi[0] = x1;
        b.hi[1] = y1;
        b.hi[2] = z1;
        for (int k = 0; k < 3; ++k)
            b.colour[k] = current[k];
        b.glow = glow;
        if (atlas >= 0 && (glow == 0 || surface == Surface::Crystal))
            mapSurface(b, atlas, surface);
        out.push_back(b);
    }
    // A box of a block game's model (SeaCreatures.h) on a part whose matrix
    // is `part`, wearing `picture`: white, so the picture shows as it is;
    // with none (-1), in the colour as it is now.
    void box(const float part[16], int kind, const SeaCreatures::Box &from, int picture)
    {
        OceanWorld::Box b;
        multiply(matrix, part, b.model);
        // A fin (no depth in the game) is given a hair's thickness, its two
        // faces a little apart: the one nearer the eye is in front, and
        // where its texels are see-through the other shows through from
        // behind, as the game shows it, without the two fighting over the
        // depth.
        const float hair = 0.05f; // game pixels either side
        for (int k = 0; k < 3; ++k)
        {
            const bool flat = from.size[k] == 0.0f;
            b.lo[k] = from.origin[k] - (flat ? hair : 0.0f);
            b.hi[k] = from.origin[k] + from.size[k] + (flat ? hair : 0.0f);
            b.colour[k] = picture >= 0 ? 255 : current[k];
        }
        b.glow = glow;
        b.picture = picture;
        if (picture < 0)
        {
            out.push_back(b);
            return;
        }
        const float across = 1.0f / static_cast<float>(SeaCreatures::layoutWidth(kind));
        const float down = 1.0f / static_cast<float>(SeaCreatures::layoutHeight(kind));
        b.netU[0] = static_cast<float>(from.u) * across;
        b.netV[0] = static_cast<float>(from.v) * down;
        for (int k = 0; k < 3; ++k)
        {
            b.netU[k + 1] = from.size[k] * across;
            b.netV[k + 1] = from.size[k] * down;
        }
        out.push_back(b);
    }

    std::vector<OceanWorld::Box> &out;
    int atlas = -1;
    Surface surface = Surface::Stone;
    float matrix[16];
    std::vector<std::array<float, 16>> saved;
    unsigned char current[3] = {255, 255, 255};
    float glow = 0.0f;
    std::vector<float> parts; // a model's part matrices, kept with their memory
};

// The pictures seaLife() can put on its creatures (OceanWorld::lifePictures):
// the cod, the salmon, the pufferfish and the turtle, then one for each
// variety of tropical fish (kTropical), then the squid, the glow squid and
// the dolphin (after the fish, so the numbers the fish had stay theirs).
enum LifePicture
{
    COD_PICTURE,
    SALMON_PICTURE,
    PUFFERFISH_PICTURE,
    TURTLE_PICTURE,
    TROPICAL_PICTURES, // the first of kTropicalCount
};

// The varieties of tropical fish on the reefs. With a texture pack each is
// one of the two shapes with one of the six patterns, the base tinted with
// its body colour and the pattern with its second colour, as the game
// tints the two layers; without one, a plain fish in the same two colours.
struct Tropical
{
    int shape;   // 0: the long one (tropical_a), 1: the tall one (tropical_b)
    int pattern; // 1..6
    unsigned char body[3], stripes[3];
};

const Tropical kTropical[] = {
    {0, 1, {250, 200, 60}, {40, 60, 120}},    {1, 2, {235, 120, 45}, {250, 250, 250}},
    {0, 3, {90, 150, 230}, {250, 220, 80}},   {1, 4, {240, 110, 150}, {250, 240, 200}},
    {0, 5, {60, 200, 190}, {30, 90, 110}},    {1, 6, {250, 170, 60}, {60, 60, 70}},
    {0, 2, {170, 110, 230}, {250, 230, 120}}, {1, 1, {250, 220, 90}, {230, 90, 60}},
    {0, 4, {245, 245, 240}, {240, 130, 40}},  {1, 3, {50, 80, 200}, {255, 210, 60}},
    {0, 6, {150, 210, 60}, {120, 60, 160}},   {1, 5, {210, 50, 50}, {250, 250, 250}},
    {0, 1, {60, 190, 230}, {30, 30, 36}},     {1, 2, {210, 80, 190}, {140, 200, 250}},
    {0, 3, {150, 155, 160}, {220, 60, 50}},   {1, 4, {245, 245, 245}, {35, 35, 40}},
    {0, 5, {245, 140, 40}, {40, 90, 200}},    {1, 6, {150, 210, 240}, {240, 140, 170}},
    {0, 2, {200, 40, 45}, {250, 210, 70}},    {1, 3, {70, 150, 70}, {200, 230, 90}},
    {0, 6, {130, 70, 190}, {250, 250, 250}},  {1, 1, {90, 60, 40}, {240, 150, 50}}};
const int kTropicalCount = static_cast<int>(sizeof(kTropical) / sizeof(kTropical[0]));
const int SQUID_PICTURE = TROPICAL_PICTURES + kTropicalCount;
const int GLOW_SQUID_PICTURE = SQUID_PICTURE + 1;
const int DOLPHIN_PICTURE = SQUID_PICTURE + 2;
const int kLifePictures = DOLPHIN_PICTURE + 1;
const int kTntPicture = kLifePictures;
const int kCartPicture = kTntPicture + 1;
const int kGlassPicture = kCartPicture + 1;
const int kTourAtlas = kGlassPicture + 1;

// What a reef fish (seaLife()) is: a variety of tropical fish (0 ..
// kTropicalCount - 1), or one of these after them.
enum OtherFish
{
    COD_FISH = kTropicalCount,
    SALMON_FISH,
    PUFFER_FISH,
};

struct FishLook
{
    int kind, picture;
    const unsigned char *body, *fin; // the plain fish's colours
    // how much larger than as built: dressed, about the size the game
    // draws them beside its blocks; plain, a box fish about as long
    float dressed, plain;
};

FishLook fishLook(int what);

// Does `pictures` have picture n?
bool wears(const std::vector<SeaCreatures::Picture> *pictures, int n);

// A block game's creature where the plain one would be (facing +z, its
// middle at the origin), wearing `picture`. motion: degrees its tail wags
// or its flippers beat. Without a picture (-1) its boxes are given
// `plain`'s colours, one for each box (the last for the rest), and `eyes`,
// a box on one of its parts, is drawn dark.
struct PlainLook
{
    std::vector<std::array<unsigned char, 3>> colours;
    SeaCreatures::Box eyes;
};

void addCreature(Life &life, int kind, int picture, float motion, const PlainLook *plain = nullptr);

void addFishShape(Life &life, const unsigned char body[3], const unsigned char fin[3], float wag);

} // namespace Sea
