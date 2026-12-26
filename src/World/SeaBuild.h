/************************************************************************
     File:        SeaBuild.h

     Comment:     The steps that build the sea floor's blocks: the bed and its reefs
                  (SeaTerrain.cpp), the ruins, the wreck and the gates
                  (SeaRuins.cpp); buildWorld() (SeaBuild.cpp) takes them in order.

                  The built sea floor is saved (WorldSave.h), so every file whose
                  code shapes it has a stamp of when it was compiled, and
                  buildStamps() must name it: a file left out would leave an old
                  sea floor on the disk after a change to it.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "SeaGrid.h"

namespace Sea
{

// Sand and stone terraces that step down away from the island, rocky
// outcrops on the deep bed, and the rocky islet (its tunnel is carved later).
void buildTerrain(Grid &g);

// Rock arches across the ride (the ride is carved through them afterwards)
// and spires beside it.
void buildRocks(Grid &g);

// Paired lanterns at the ascent, leaving the view across the bay open.
void buildExitLights(Grid &g, float u);

// A gate across the ride at parameter u: a round ring of marble and lapis,
// or a square stone portal with a lamp in each upper corner. It stands
// upright in the grid plane closest to square-on to the ride, one block
// thick, so it reads as a clean blocky ring.
void buildGate(Grid &g, float u, bool portal);

// On the reefs the rocks are reef rock: the faces of stone that the water
// touches crusted over with coral in the reef's colours, a few blocks of
// rock showing through on the sides, so the coral grows out of the rock and
// the reef has no bare grey stone in it. Before the ride is carved, so the
// tunnels through it keep their rock.
void crustReefRocks(Grid &g);

// Coral mounds and branching coral trees in five colours. Built before the
// ride is carved, so none of it ends up on the rails.
void buildReefs(Grid &g);

// The coral of the shallow reef: patches of one colour each, mostly the
// warm pinks, reds and oranges that glow at sunset, with sand showing
// between them. One layer only (y = -10 .. -5), so it stays four units
// under the surface and the ride passes well above it.
void buildShallowReef(Grid &g);

void buildCoralHeads(Grid &g);

void buildRuins(Grid &g);

// A wrecked ship lying beside the ride, as a block game's shipwrecks are
// built: a hull of planks with a pointed bow, sides that flare out from a
// narrower bottom, a main deck broken open over the hold, a raised stern
// castle with a railing of posts, the sides rotted to different heights,
// the stump of the snapped main mast, and sand drifted against one side
// and into the hold. A breach in the side shows the lamp-lit gold inside.
void buildWreck(Grid &g);

// The middle of the flooded hall (buildSunkenHall()).
constexpr float hallX = -517.5f, hallZ = 127.5f;

// A flooded hall midway down the northbound bore. Leave the roof and
// foundation intact, and run the normal clearance pass after the masonry.
void buildSunkenHall(Grid &g);

// Crystals in the tunnel walls.
void embedCrystals(Grid &g);

// The solid sea bed, its reefs, ruins and gates, the ride carved through:
// what buildWorld() and findReef() both start from, so the reef the fish
// are placed on is the one drawn.
void buildSeaBed(Grid &g, const std::vector<float> &ride);

// Builds the whole world into the grid: no OpenGL here, so tests can use it.
void buildWorld(Grid &g);

// When each of the files that build the sea floor was compiled ...
const char *gridStamp();
const char *terrainStamp();
const char *ruinsStamp();
const char *buildStamp();
// ... and all of them together with the ride's (GrandTour), for the key of a
// saved sea floor (OceanWorld::buildStamp()).
std::string buildStamps();

} // namespace Sea
