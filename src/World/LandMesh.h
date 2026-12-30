/************************************************************************
     File:        LandMesh.h

     Comment:     Turns the island's blocks into textured, lit faces: each function
                  adds one cell's to the batches. Blocks and plants are in
                  LandMesh.cpp, water and lava in LandFluidMesh.cpp.

*************************************************************************/
#pragma once

#include <vector>

#include "BlockMesh.h"
#include "LandGrid.h"
#include "LandTextures.h"

namespace Land
{

// What each texture is made of, for the light shader (Materials.h): one
// tag per texture slot, 0 for the ones lit as before.
const std::vector<float> &landMaterials();

float skyFactor(float level);

float glowFactor(float level);

typedef BlockMesh::Vertex Vertex;   // glow, sway, crystal light, sky light in extra
typedef BlockMesh::Batches Batches; // one batch per texture

struct Face
{
    int normal[3];
    int corner[4][3];
    float uv[4][2];
};

const Face kFaces[6] = {
    {{1, 0, 0}, {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{-1, 0, 0}, {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 1, 0}, {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, -1, 0}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 0, 1}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 0, -1}, {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}}};

// How high the lava's surface stands at the grid point (gx, gz) (in
// blocks, from the bottom of the world), for the cell whose surface is
// own: the mean of the surfaces round it that run on from it (those
// within two and a half blocks of each other, so the cells of a river
// join in one surface even where it steps down diagonally). Where the lava
// beside it is much lower, or open air (it pours over an edge), the
// surface bends down a little, as water does (lipDrop()). It never dips
// more than two blocks below the floor of the highest of those cells
// (slopeLava() puts lava under the river where it dips) nor rises more
// than two above the lowest. Worked out the same for every cell that
// shares the point, to the last bit, so their faces meet without a crack.
float lavaCorner(const Grid &g, int gx, int gz, float own);

// How high the lava in the column of the lava cell (bx, j, bz) stands at
// the grid point (gx, gz), in blocks from the bottom of the world: its
// surface there (lavaCorner()), or the top of its top cell under water or
// a block.
float lavaFill(const Grid &g, int bx, int j, int bz, int gx, int gz);

// How far under the lava's surface the faces that meet it reach, in
// blocks: the lava hides that much of them, and with it any pixel a crack
// along the seam could let through.
constexpr float kLavaSkirt = 0.04f;

// Puts on out the part of a side face (its corners as for sidePoint())
// between the lines low and high across it (their heights at t 0 and 1,
// from the bottom of the world, in blocks) and within floorY..ceilY. It is
// cut where a line crosses the floor, the ceiling or the other line, so
// each piece is exactly that shape and its edges lie on the lines; a piece
// that comes to a point there has a corner twice (a triangle).
void addSidePart(const Vertex corners[4], float floorY, float ceilY, const float low[2],
                 const float high[2], std::vector<Vertex> &out);

void addBlockFaces(const Grid &g, int bx, int j, int bz, Batches &batches);

// The faces of a water block: towards the air, and the part of a side that
// stands above lower water next to it. Lit by the light of the open cell
// each face looks into.
void addWaterFaces(const Grid &g, int bx, int j, int bz, Batches &batches);

// The faces of a lava block, in the solid batches: the surface of its
// column if it is the top cell, which slopes and joins the lava round it
// (lavaCorner()), and its sides and underside where they show. Every
// height is worked out from the bottom of the world in the same way for
// every face that shares it, so faces meet to the last bit and no crack
// shows between them: a side shows, layer by layer, from what fills the
// column beside it (filledTo(): the same for the two sides that meet at an
// upright edge) up to this column's lava there. It shines by itself,
// every face alike, lit by the sky above the lava rather than the light
// each face looks into, so a side facing away from the sun is no darker
// than the surface.
void addLavaFaces(const Grid &g, int bx, int j, int bz, Batches &batches);

// A glass block: its faces towards anything that does not hide them, into
// the see-through batch with the water, so they are blended over what is
// behind them (the dark of a room, the trees beyond); none between two
// panes of glass.
void addGlassFaces(const Grid &g, int bx, int j, int bz, Batches &batches,
                   int texture = LandTextures::WINDOW);

// A snow layer: a thin slab on the block below, its top and the parts of
// its sides that stand above the snow (or the open air) next to it. Drawn
// with the solid blocks, so it is lit, shaded and casts shadows like them.
void addSnowLayer(const Grid &g, int bx, int j, int bz, Batches &batches);

// An oak fence as in a block game: a square post in the middle of the cell
// and two rails out to each fence or block beside it.
void addFence(const Grid &g, int bx, int j, int bz, Batches &batches);

// A lantern as a block game draws it: a body six sixteenths across and
// seven high with a narrower cap, glowing; on the block below, or hung from
// the block above on a chain (then a sixteenth higher, as it is there).
void addLantern(const Grid &g, int bx, int j, int bz, Batches &batches);

// A lily pad: one flat leaf just above the still water in its cell, a
// little smaller than the cell and turned a random way.
void addLilyPad(const Grid &g, int bx, int j, int bz, Batches &batches);

// A step, a slab, a trapdoor or a flower pot (see shapeLevel()), drawn
// with the solid blocks, so it is lit and casts shadows like them.
void addShape(const Grid &g, int bx, int j, int bz, Batches &batches);

// A door as a block game has it: a board three sixteenths thick standing at
// one side of its cell, the bottom or top half of the door's picture by
// whether there is door below. It closes the doorway on the inside, so the
// doorway is set back in the wall: the wall runs along the axis where the
// cells either side are built (wall or window), and the inside is the side
// that gets less sky.
void addDoor(const Grid &g, int bx, int j, int bz, Batches &batches);

// Two quads crossing diagonally, smaller than the cell and off centre.
void addPlant(const Grid &g, int bx, int j, int bz, Batches &batches);

} // namespace Land
