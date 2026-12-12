/************************************************************************
     File:        SeaCreatures.h

     Comment:     The fish, the turtle, the squid and the dolphin a
                  texture pack has pictures of, built as a block game
                  builds them, so the pack's pictures
                  (assets/minecraft/textures/entity/fish/, entity/turtle/,
                  entity/squid/ and entity/dolphin.png) fit them as they
                  are: cod, salmon, the puffed-up pufferfish, the two
                  shapes of tropical fish (their pattern laid over the
                  base, each tinted with a colour of the variety), the sea
                  turtle, the squid and the glow squid (one model, two
                  pictures) and the dolphin.

                  A model is boxes measured in the game's pixels, in the
                  game's own model space: y grows downward (the ground is
                  y = 24) and the head points to -z. Each box hangs on a
                  part, which is moved to its pivot and turned there
                  (about z, then y, then x, as the game does), and a part
                  may hang on another (the salmon's tail on its back
                  half). A box w wide, h tall and d deep cut from the
                  picture at (u, v) has its top and bottom in the row
                  from v, d tall, and its four sides in the row under it,
                  h tall; kCube says which corner of the picture each of
                  a box's corners takes. Fins are boxes with no depth (or
                  width): the game draws both of their faces and the
                  picture is see-through on one, and so does this.

                  No picture of the game's is part of this program: the
                  pictures are read from the user's texture pack
                  (OceanWorld::lifePictures). Without one the sea life
                  keeps its plain coloured boxes (OceanWorld.cpp).

*************************************************************************/
#pragma once

#include <string>
#include <vector>

namespace SeaCreatures
{

enum Kind
{
    COD,
    SALMON,
    PUFFERFISH,
    TROPICAL_A, // the small tropical fish
    TROPICAL_B, // the tall one
    TURTLE,
    SQUID,
    GLOW_SQUID, // the squid's model, its own picture
    DOLPHIN,
    KIND_COUNT
};

// The size of a kind's picture in the game's pixels: 32 x 32, the turtle
// 128 x 64, the squid 64 x 32, the dolphin 64 x 64. A pack's picture may
// be a whole number of times larger.
int layoutWidth(int kind);
int layoutHeight(int kind);

// The pack file a kind is read from, under the pack's
// assets/minecraft/textures/entity/ ("fish/cod"): names split by "|", the
// first the pack has (the turtle and the squid have two, the older and the
// newer games').
const char *packName(int kind);
// A tropical fish's pattern laid over its base, 1 to 6
// ("fish/tropical_a_pattern_3").
std::string patternName(int kind, int pattern);

// Is a picture of this size laid out as the kind's (the layout's size
// times a whole number)? For TexturePack::Pack::entityPicture().
bool fitsFish(int width, int height);
bool fitsTurtle(int width, int height);
bool fitsSquid(int width, int height);
bool fitsDolphin(int width, int height);
// The one for `kind`.
bool fits(int kind, int width, int height);

// A picture as it comes from the pack: RGBA, row 0 at the top.
struct Picture
{
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;
};

// A tropical fish's picture: the base tinted by `body`, and the pattern
// (stretched to the base's size if it is not) tinted by `stripes` and laid
// over it where it is not see-through, as the game tints the two layers.
// pattern may be null (only the base). A base short of its pixels gives
// no picture (width 0).
Picture tropical(const Picture &base, const Picture *pattern, const unsigned char body[3],
                 const unsigned char stripes[3]);

// Where a part hangs, in the game's pixels, and how it is turned there:
// degrees about x, y and z, plus `swing` degrees about each for every
// degree of the creature's motion (a tail's wag, a flipper's beat).
struct Part
{
    int parent; // a part before it, or -1
    float pivot[3];
    float rotation[3];
    float swing[3];
};

// One box: its corner and size on its part, and where its net is in the
// picture (u, v: its top-left corner, which may lie outside the picture
// where the box has no depth or height there).
struct Box
{
    int part;
    float origin[3], size[3];
    int u, v;
};

struct Model
{
    std::vector<Part> parts;
    std::vector<Box> boxes;
    // the middle of the creature in model space: what it turns about
    float centre[3];
};
const Model &model(int kind);

// A part's matrix (column major, as glMultMatrixf): from the part's own
// coordinates to the model's, for `motion` degrees of motion. Parts come
// after their parents, so `matrices` (one for each part, filled in order)
// holds the parent's when a part needs it.
void partMatrices(const Model &model, float motion, std::vector<float> &matrices);

// The 24 corners of a box, 4 for each face, in the order OceanWorld's
// plain boxes have them (+z, -z, +y, -y, +x, -x, each face's corners
// counter-clockwise seen from outside): 0 or 1 on each axis (the box's
// lower or upper corner), the face's normal, and the corner's place in
// the picture: u + du . (w, h, d) across and v + dv . (w, h, d) down, in
// the game's pixels. The faces are named after the game's model space:
// -y is the top of a box, -z its front.
struct Corner
{
    float corner[3];
    float normal[3];
    float du[3], dv[3];
};
extern const Corner kCube[24];

// Where corner c (0..23) of a box lies in its picture, 0..1 across and down.
void cornerUv(int kind, const Box &box, int c, float &u, float &v);

} // namespace SeaCreatures
