/************************************************************************
     File:        Mobs.h

     Comment:     The island's grazing animals, chickens and flying wildlife,
                  built as a block game builds them: boxes measured in the
                  game's pixels (16 to a block), each box's faces cut from
                  one picture laid out the game's way (a box w wide, h tall
                  and d deep at (u, v) has its top and bottom in the row
                  from v, d tall, and its four sides in the row under it,
                  h tall). So a texture pack's entity pictures fit them as
                  they are (TexturePack::Pack::entityPicture()); without a
                  pack the built-in pictures here, in the same layout, are
                  used.

*************************************************************************/
#pragma once

#include <vector>

#include "BlockMesh.h"

namespace Mobs
{

enum Kind
{
    SHEEP,
    PIG,
    COW,
    CHICKEN,
    BEE,
    RED_PARROT,
    BLUE_PARROT,
    GREEN_PARROT,
    PANDA,
    GOAT,
    FROG,
    STRIDER,
    KIND_COUNT
};

// The pictures the animals are drawn with.
enum Skin
{
    SHEEP_SKIN, // its face, legs and the body under the wool
    SHEEP_WOOL, // the wool over them, see-through where there is none
    PIG_SKIN,
    COW_SKIN,
    CHICKEN_SKIN,
    BEE_SKIN,
    RED_SKIN,
    BLUE_SKIN,
    GREEN_SKIN,
    PANDA_SKIN,
    GOAT_SKIN,
    FROG_SKIN,
    STRIDER_SKIN,
    TEMPERATE_FROG_SKIN,
    SKIN_COUNT
};

// Native PNG dimensions, RGBA, row zero at the top.
struct Picture
{
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;
};

// The built-in picture of a skin in its native layout.
Picture builtin(int skin);

// The pack files a skin is read from, under the pack's
// assets/minecraft/textures/entity/, best first, '|' between them: the
// newer games' names before the older ones'.
const char *packNames(int skin);

// Can a picture of this size be laid out as the skins are (at least 64
// wide, a multiple of 64, and half as tall or as tall)?
bool fits(int width, int height);
bool fitsParrot(int width, int height);
inline auto validator(int skin)
{
    if (skin == FROG_SKIN || skin == TEMPERATE_FROG_SKIN)
        return +[](int w, int h) { return w == h && w >= 48 && w % 48 == 0; };
    if (skin == STRIDER_SKIN)
        return +[](int w, int h) { return w >= 64 && w % 64 == 0 && h == w * 2; };
    if (skin == PANDA_SKIN || skin == GOAT_SKIN)
        return +[](int w, int h) { return w == h && w >= 64 && w % 64 == 0; };
    return skin >= RED_SKIN ? fitsParrot : fits;
}

// One box of a model: where it is, in the game's pixels with y up from
// the ground and the animal facing +z, and where its faces are in the
// picture. A lying box is the body of a four-legged animal: modelled
// standing up (h tall) and tipped forward, so in the picture its belly
// and back are the front and back faces, h long.
struct Box
{
    float x0, y0, z0, x1, y1, z1;
    int u, v, w, h, d;
    bool lying;
    int skin;
    int leg; // 0 fixed, 1-4 walking legs or 1-2 beating wings
};

// The boxes of an animal (with its wool, for the sheep).
std::vector<Box> model(int kind);

// Pad to a square before upload. Frog UVs use 48 of 64 columns, strider UVs use
// the left half of a 128-column square, including its lower rows.
Picture square(Picture picture, int skin);

// The skins as uploaded: a texture name for each.
struct Skins
{
    unsigned int texture[SKIN_COUNT] = {};
};

// Uploads a picture, made square(), as a skin (nearest texel, no mip
// levels, clamped), into the texture name it has or a new one.
void upload(Skins &skins, int skin, const Picture &picture);

// An animal's faces as quads (step 10b of the move to Vulkan: no OpenGL,
// drawn by both from the same vertices). where: where it stands, as
// glTranslatef, glRotatef and glScalef would make it (column major); in
// it the animal stands on y = 0 facing +z, one unit to the game's pixel.
// stride (-1 to 1) swings the legs; wool: the colour the sheep's wool is
// dyed (1, 1, 1 for white). Each face goes into batch firstSkin + its
// skin (out grows to hold them), in world space, its texture coordinates
// for square() pictures; no glow and all the sky's light.
void quads(int kind, float stride, const float wool[3], const float where[16], int firstSkin,
           BlockMesh::Batches &out, float leap = 0.f, bool temperateFrog = false);

// Motion along the unobstructed mud rays measured at placement.
struct FrogPose
{
    float x, z, yaw, height, stride, leap, squat;
};
FrogPose frogPose(const float reach[4], float seconds, float phase);

} // namespace Mobs
