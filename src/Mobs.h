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
    SKIN_COUNT
};

// A picture as it comes (32 x 32 for parrots, otherwise 64 x 32, or a multiple;
// some packs make it 64 x 64 with the same layout in its upper half), RGBA,
// row 0 at the top.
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

// A picture laid out on a square, the way both renderers take the skins
// (step 10b): one half as tall as it is wide gets as many see-through rows
// under it (64 x 32 -> 64 x 64), so its layout fills the upper half, as a
// 64 x 64 pack picture's does. A face is then at v / 64 of the height,
// whichever the picture was, and Vulkan (whose block pictures are square)
// can take it as it is. With nearest texels the same ones are read.
Picture square(Picture picture);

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
           BlockMesh::Batches &out);

} // namespace Mobs
