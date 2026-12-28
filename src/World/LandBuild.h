/************************************************************************
     File:        LandBuild.h

     Comment:     The steps that build the island's blocks, each in a file of its
                  own: the ground and its water (LandTerrain.cpp), the village
                  (LandVillage.cpp), the other buildings (LandBuildings.cpp), the
                  trees (LandTrees.cpp), what grows and lives where
                  (LandPlants.cpp) and the light (LandLight.cpp); buildScenery()
                  and buildFlat() (LandScenery.cpp) take them in order.

                  The built island is saved (WorldSave.h), so every file whose code
                  shapes it has a stamp of when it was compiled, and
                  buildStamps() must name it: a file left out would leave an old
                  island on the disk after a change to it.

*************************************************************************/
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "LandGrid.h"

namespace Land
{

int clayBand(int j);

void buildTerrain(Grid &g);

// The lava lake in the crater.
void buildLavaLake(Grid &g);

// Lets lava run along a line of points (x, z pairs): it takes the place of
// the top block and never climbs, cutting a gully where the ground rises. A
// wide river also takes the columns beside it. (Water is not traced: it
// spreads from its sources by itself, see spreadWater().)
void traceLava(Grid &g, const float *points, int count, bool wide);

// A waterfall in a rocky gorge cut into the north side of the snow mountain:
// a stream nine blocks wide runs out of the rock to a sheer stone lip and
// falls kFallDrop blocks into a pool; the gorge opens north and a river runs
// from the pool down to the shore and into the sea. Only the sources are put
// here; the fall itself is the water flowing over the lip (spreadWater).
void buildWaterfall(Grid &g);

// Marks the cells of the room that must stay free of water round the ride
// (kWaterReach and the rest, in LandTerrain.cpp). ride: x, y, z for each
// point.
std::vector<unsigned char> waterZone(const std::vector<float> &ride);

// Lets the water flow from every water block (the sources) by the rules of
// a block game (WaterFlow.h): down first, seven blocks sideways at most and
// towards the nearest way down within four. Below the sea level the sea
// takes it. (The room carved for the ride is solid to it, but the springs
// are placed so it never gets there; see waterZone.)
void spreadWater(Grid &g);

// A hot spring on the badlands, after the user's reference: a round pool
// of clear water in bands of colour, yellow then orange then red, out to the
// red sand, on a level shelf.
void buildSpringPool(Grid &g, float x, float z, float radius);

// A round pond flush with a level bank.
void buildPond(Grid &g, float x, float z, float radius);

// The floating island: grass on top, tapering to a point of rock below,
// with a spring that falls from its edge to the pond in the meadow.
void buildFloatingIsland(Grid &g);

void fill(Grid &g, int x0, int x1, int j0, int j1, int z0, int z1, int block);

// Clears the plot and puts cobble under it down to the ground.
void footing(Grid &g, int x0, int x1, int z0, int z1, int floor);

// Half of a, rounded down also when it is negative (a / 2 rounds towards
// zero): the middle of a run of blocks from b0 to b1 is floorHalf(b0 + b1).
int floorHalf(int a);

// Is the cell free for a part of a building: air, with at most grass or a
// flower in it?
bool freeCell(const Grid &g, int bx, int j, int bz);

// A fence post in a cell, if it is free.
void putFence(Grid &g, int bx, int j, int bz);

// A lantern in a cell, if it is free: it stands on the block or fence below,
// or hangs from the block above on a chain. A dim one marks the way rather
// than lights it (its level 1: spreadGlow() gives it a weaker light).
void putLamp(Grid &g, int bx, int j, int bz, bool dim = false);

// A step of `block` rising towards kFacing[rises]; upside down if high; an
// outer corner (its upper quarter towards kFacing[rises] and the next way
// round) if corner.
void putStairs(Grid &g, int bx, int j, int bz, int rises, int block, bool high = false,
               bool corner = false);

// A gable roof of steps over the box b0..b1 along the ridge, a0..a1 across
// it, eaves included, the lowest course at layer `base`: two rows of steps
// rising from the eaves to the ridge (a row of slabs where it is odd), the
// inside and the gable ends filled with `gable`, set back a block under
// the steps. alongX: the ridge runs along x (a is z), else along z.
void buildGableRoof(Grid &g, int b0, int b1, int a0, int a1, int base, bool alongX, int roof,
                    int gable);

// A hipped roof of steps over x0..x1, z0..z1 (eaves included), the lowest
// course at layer `base`: rings of steps rising inwards, outer corner steps
// at the corners (four of them make a point where two by two are left),
// slabs on top, filled with `fill` inside.
void buildHipRoof(Grid &g, int x0, int x1, int z0, int z1, int base, int roof, int fill);

// Under about one window pane in three in a wall, outside: a trapdoor for
// a sill with a flower pot on it (a sill under every pane looked too
// busy). The panes are found in the wall's layer
// `paneLayer` between (x0, z0) and (x1, z1) (a straight run along x or
// z); `out` is the way out of the wall (kFacing). They are chosen by
// the distance from the middle of the wall, so the two halves mirror each
// other, as the walls do.
void dressWindows(Grid &g, int x0, int z0, int x1, int z1, int paneLayer, int out);

// A cottage as in a block game's plains village, shaped first, then
// coloured, then dressed: a cobble footing course, dark oak log posts at
// the corners and in the middle of each wall, glass between the posts two
// blocks high (they do not light up: the lamps do), a band of oak planks
// along the top, an oak door two blocks high in the middle of the front
// under a little roof of a step, a lantern hung under the eaves at each
// front corner; a gable roof of dark oak steps overhanging the walls by a
// block all round, its gable ends of oak planks set back under it, and a
// cobble chimney. Under the windows trapdoor sills, some with a flower pot,
// and flowers at the foot of the walls. The colours: the cobble's grey,
// dark oak, light oak, and the flowers. Walls run an even number of blocks
// between corners (x1 - x0 and z1 - z0 of 4 or 6), so the middle post and
// the windows either side of it are symmetrical.
void buildHouse(Grid &g, int x0, int z0, int x1, int z1, int floor, bool doorOnX);

// A lamp post: on a stone brick foot, an oak fence two high with a lantern
// on it.
void buildLampPost(Grid &g, int bx, int bz, int floor);

// A trodden path at ground level (layer `top`): dirt path with gravel here
// and there, never under a building or in the train's way.
void putPath(Grid &g, const Clearance &clear, int bx, int top, int bz, bool edge);

// Is the box of cells clear of the train (and inside the island)?
bool roomForBuilding(const Clearance &clear, int x0, int x1, int j0, int j1, int z0, int z1);

// The village: the first layout's cottages, well, wheat field, windmill and
// lamp posts, spread out to 1.6 times their spacing round the centre of a
// larger green, and more cottages round it. Every building stands only
// where all of it is clear of the train.
void buildVillage(Grid &g, Extras &extras, const Clearance &clear);

// The castle by the waterfall, after the user's reference: a curtain wall
// with battlements and four corner towers round a gravel court, a gate in
// the side facing the fall, and at the back a keep of stone and timber with
// lit windows and a tall main tower. Where the ground falls away a stone
// footing carries it, like a castle on a crag. It looks for the spot near
// the fall that needs the least footing, all of it clear of the train.
// Returns the block at the middle of the castle in at, or false if there
// was no room for it.
bool buildCastle(Grid &g, const Clearance &clear, int at[2]);

// A lighthouse on the green headland that reaches furthest out to sea, away
// from the lava: a tower in
// red and white bands on a stone base, a gallery, a lamp room of lanterns
// that glows at night and a pointed cap, with the keeper's cottage beside it.
// away: a block to stay at least 60 blocks from (the castle).
bool buildLighthouse(Grid &g, const Clearance &clear, const int away[2]);

// A timber footbridge over the pool below the fall, three blocks above the
// water, resting on the gorge's walls at both ends: a deck of planks two
// wide between dark oak beams, a fence rail along both sides and a lantern
// on the rail at each corner, symmetrical; left out if it would not reach
// rock on both sides or the train would pass through it.
void buildBridge(Grid &g, const Clearance &clear);

// Clears a tube around the ride and lays a bed of gravel under it.
void carveRide(Grid &g, const std::vector<float> &ride);

// Boulders: a block or two of stone, cobble or mossy cobble with a few
// beside it, half sunk into the ground, here and there on the meadows,
// the crags and more often in the spruce forest and among the bamboo,
// on level ground away from the water, the buildings and the train.
void scatterBoulders(Grid &g, const Clearance &clear);

// Lanterns in niches and crystals in the walls where the ride runs under a
// roof.
// along: the B-spline ride, x, y, z for each point.
void lightTunnels(Grid &g, const std::vector<float> &along, const Clearance &clear);

struct Placed
{
    int bx, j, bz, block;
};

// Puts the blocks down only if every one of them has room.
bool commit(Grid &g, const Clearance &clear, const std::vector<Placed> &blocks);

// A round-crowned tree: oak, birch or an autumn one, as a block game grows
// them, but no two alike: the crown is four or five layers, the outer
// leaves of each layer gone here and there (more of them on the corners
// and on the top), and a tree now and then has a leaf or two sticking out
// beyond the rest, so a wood is not rows of the same green box.
void roundTree(std::vector<Placed> &out, int bx, int base, int bz, int log, int leaves, int trunk,
               bool wide);

// A cherry tree as a block game grows one: a short trunk that splits into
// two or three branches leaning out and up, each ending in a wide, flat
// crown of blossom, its underside hanging down in places, so the grove is
// a pink roof on crooked dark trunks rather than stacked pyramids.
void cherryTree(std::vector<Placed> &out, int bx, int base, int bz, unsigned int h);

// A big oak, as a block game sometimes grows one: a taller trunk with
// three or four branches reaching out at different heights, each with
// its own ball of leaves, and a crown on top, so the big trees of a wood
// stand out from the small ones.
void bigOak(std::vector<Placed> &out, int bx, int base, int bz, unsigned int h);

// A spruce as a block game grows one: the trunk ends a block under a
// single leaf at the top, and from there down the layers of needles go
// radius 1, 2, 1, 2... (each a square with its corners cut, the lowest a
// little wider on a tall tree), so the trunk never shows inside the crown;
// it is bare only for the block or two above the ground (bare). Where it
// snows the snow settles on it in a thin layer (snowfall()).
void spruce(std::vector<Placed> &out, int bx, int base, int bz, int trunk, int bare);

// A giant spruce, as in a block game's old growth taiga: a trunk two by
// two and very tall, bare for most of its height, under a cone of needles
// that widens a block every two layers down from a cap of four leaves; the
// cone's layers are rounded. bx, bz: the trunk's corner with the lowest x
// and z.
void megaSpruce(std::vector<Placed> &out, int bx, int base, int bz, int height);

void giantMushroom(std::vector<Placed> &out, int bx, int base, int bz, int stem);

// Is there already a trunk within `reach` columns?
bool crowded(const Grid &g, int bx, int j, int bz, int reach);

// Is every column within `radius` of (bx, bz) open meadow, its top grass or
// dirt (nothing built on it), between low and high?
// biome: the one every column must be in, or -1 for the snow mountain's
// foot, where the meadow meets the spruce forest (either will do).
bool openGround(const Grid &g, int bx, int bz, int radius, int biome, int &low, int &high);

// Is a round area (radius in blocks, layers j0 to j1) clear of the train?
bool roomForRound(const Clearance &clear, int bx, int bz, int radius, int j0, int j1);

bool openMeadow(const Grid &g, int bx, int bz, int radius, int &low, int &high);

// Does the ride pass within about 30 blocks of (bx, bz), so it can be seen
// from the train?
bool seenFromRide(const Clearance &clear, int bx, int bz, int from, int to);

// A lake in the open meadow, where the train passes in sight of it: a
// basin cut down to its lowest shore, sandy banks, a little island
// with a tree in the middle and a wooden jetty. It is all still water at
// one level below its rim, so nothing flows out of it.
void buildLake(Grid &g, const Clearance &clear, Extras &extras);

// A giant oak standing alone in the meadow where the train passes in sight
// of it: a trunk three blocks thick with roots, boughs and a broad crown.
void buildGiantTree(Grid &g, const Clearance &clear, Extras &extras);

// A log cabin: spruce log walls on a cobble footing course, a door in the
// middle of the front (the z1 side, or z0 if frontZ0) under a step, a
// lantern under the eaves at each front corner (not in the doorway), a
// window on a trapdoor sill either side of the door and
// two at the back, a gable roof of dark oak steps with spruce plank gables,
// overhanging by a block, and a cobble chimney. Spruce, dark oak and
// cobble. w should be even, so the door has a middle.
void buildCabin(Grid &g, int x0, int z0, int w, int d, int floor, bool frontZ0);

bool buildTaigaCamp(Grid &g, const Clearance &clear);

// Fields round the village: a few plots of wheat on farmland with ditches
// of water between the rows and gravel lanes round them, on level meadow
// clear of the train.
void buildFarms(Grid &g, const Clearance &clear);

// Ice spikes on the snowfields high on the jagged peaks: tall pillars of
// packed ice, thick at the foot and thinning to a point.
void buildIceSpikes(Grid &g, const Clearance &clear);

// Hoodoos on the badlands: thin pillars of banded clay standing on the
// plateaus, as wind and water leave them, each with a harder cap.
void buildHoodoos(Grid &g, const Clearance &clear);

// The mangrove swamp's water: pools of still water in the mud at sea
// level, but none in the room kept free of water round the ride.
void buildSwampWater(Grid &g, const std::vector<unsigned char> &zone);

// A mangrove: a trunk raised on arching roots, a broad crown and vines
// hanging from its edge.
void mangrove(Grid &g, const Clearance &clear, int bx, int base, int bz, unsigned int h);

// A bamboo cane: stalks stacked up, a leafy top; only where every cell is
// open and clear of the train. Says whether it grew.
bool bambooCane(Grid &g, const Clearance &clear, int bx, int base, int bz, int height);

// Leaves round a cane's top, in the open cells beside it and one above,
// so from afar a thicket is a pale green canopy on slender stalks.
void bambooCanopy(Grid &g, const Clearance &clear, int bx, int top, int bz);

// A temple lost in the bamboo jungle, where the ride passes in sight of it:
// a stepped pyramid of mossy stone in four tiers, a stair up its south face
// and a little shrine on top round a glowing crystal, hung with vines. It
// stands on the flattest open ground found, filled under with cobble.
void buildJungleTemple(Grid &g, const Clearance &clear, Extras &extras);

void plantNorthEast(Grid &g, const Clearance &clear, const Extras &extras);

void plantTrees(Grid &g, const Clearance &clear, const Extras &extras);

// Flowers, grass and bushes on open ground. Needs the sky light.
void plantFlowers(Grid &g, const Clearance &clear, const Extras &extras);

// Animals graze where the meadow is open and level.
void placeAnimals(const Grid &g, const Clearance &clear, Extras &extras);

// Derive the small list before publishing gridReady. Scene::trim frees the plant layer.
void placeForagers(const Grid &g, std::vector<Forager> &foragers);

// Sky light pours down every open column and one level less far for every
// block sideways, so cuttings stay bright and tunnels get dark.
void spreadSky(Grid &g);

// Lanterns hung under the trees beside the ride through the woods. By day
// a lantern on a chain under a crown is an ornament; at night the woods
// along the track were one black mass, and a hung lantern lights the leaves
// and the trunk round it (spreadGlow() casts its light) and marks the way.
// Only a few: at most one in each patch of 9 x 9 blocks and none within 7
// blocks of another, in groups with dark stretches between them (a smooth
// noise along the ground), each where a crown overhangs open air a little
// way from the track, no more than a few blocks above the train so it is
// seen from it, and never in its way.
void hangForestLanterns(Grid &g, const Clearance &clear);

// Dim lanterns on posts along the beaches, where the sand meets the sea:
// at night they mark the shore between the lit houses and the bridges with
// soft pools of warm light (and their reflections in the water), instead of
// leaving it dark but for a few bright spots. Few: at most one in each
// patch of 12 x 12 blocks and none within 11 blocks of another, in groups
// with dark stretches between them, never in the train's way.
void hangShoreLanterns(Grid &g, const Clearance &clear);

void spreadGlow(Grid &g);

// Turns the ground on the banks of the lava into magma, as lava that has
// begun to cool: most of the blocks right beside it, fewer a step further,
// none beyond, so the magma follows the lava instead of dotting the slope.
void crustLava(Grid &g);

// How far a build has got, for the loading screen, and whether it should
// stop early (the world is being thrown away).
struct BuildProgress
{
    std::atomic<int> *permille = nullptr; // 0..1000
    const std::atomic<bool> *cancel = nullptr;

    // Records that the build has got this far (0..1); false: stop now.
    bool at(float done) const
    {
        if (permille)
            permille->store(static_cast<int>(done * 1000.0f));
        return !(cancel && cancel->load());
    }
};

void buildScenery(Grid &g, Extras &extras, const BuildProgress &progress = BuildProgress());

void buildFlat(Grid &g);

// The lighthouse island of Light the Archipelago (LandStorm.cpp), in a grid
// of its own round its middle.
void buildStorm(Grid &g, Extras &extras, const BuildProgress &progress = BuildProgress());

// The other large islands (Isles::Which, LandIsles.cpp); and what stands on
// the lighthouse island besides its lighthouse and its station.
void buildIsle(int isle, Grid &g, Extras &extras, const BuildProgress &progress = BuildProgress());
void buildStormSites(Grid &g, const Clearance &clear, Extras &extras);
// Is there something at (x, z) of an island that no tree may stand in?
bool keptOpen(int isle, float x, float z);

// When each of the files that build the island was compiled ...
const char *gridStamp();
const char *shapeStamp();
const char *terrainStamp();
const char *villageStamp();
const char *buildingsStamp();
const char *treesStamp();
const char *plantsStamp();
const char *lightStamp();
const char *sceneryStamp();
const char *stormStamp();
const char *islesStamp();
// ... and all of them together, for the key of a saved island.
std::string buildStamps();

} // namespace Land
