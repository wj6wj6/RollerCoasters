/************************************************************************
     File:        SeaMesh.h

     Comment:     Turns the sea floor's blocks and plants into textured, lit faces.

*************************************************************************/
#pragma once

#include "BlockMesh.h"
#include "SeaGrid.h"

namespace Sea
{

typedef BlockMesh::Batches Batches; // one batch per texture

void addBlockFaces(const Grid &g, int bx, int j, int bz, Batches &batches);

void addPlant(const Grid &g, int bx, int j, int bz, Batches &batches);

// A clump of one to four sea pickles as a block game models them: small
// boxes four pixels square and four to seven tall, each with two crossed
// sprouts on top that glow brighter than the body. The boxes sit where the
// game puts them for that count, so a clump of three is not a row.
void addSeaPickle(const Grid &g, int bx, int j, int bz, Batches &batches);

// The flat far sea bed beyond the grid, out to the horizon.
void addFarFloor(Batches &batches);

} // namespace Sea
