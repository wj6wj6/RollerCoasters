/************************************************************************
     File:        LandGrid.h

     Comment:     The island's blocks (LandWorld): the size of its grid, the kinds
                  of block, plant and biome, the grid itself, and the room kept
                  free round the ride. For the files that build the island
                  (LandBuild.h), turn it into faces (LandMesh.h) and draw it.

*************************************************************************/
#pragma once

#include <math.h>
#include <vector>

#include "PixelArt.h"
#include "WorldShape.h"

namespace Land
{

const float kBlock = WorldShape::kLandBlock;
const float kScale = WorldShape::kScale; // see WorldShape.h
const float kLift = WorldShape::kLift;
// The editor's flat island keeps the first size: +-100 units.
const float kFlatHalf = 100.0f;
// The highest layer of blocks that touches the sea (the sea is at y = -1;
// layer 0 spans 0 to 2.5): water in it is coloured like the sea.
const int kSeaLayer = 0;
// The grid's columns: the main island reaches at most
// WorldShape::kIslandReach (278 units, 111 blocks) from the middle, the
// north-east land (WorldShape.h) out to x = 525, z = -525; two more rings of
// open air round them, over the sea, for water running off the land to
// fall through. Blocks x from kMinBX up to (not including) kMaxBX, and z.
const int kMinBX = -113, kMaxBX = 212;
const int kMinBZ = -212, kMaxBZ = 113;
const int kSizeX = kMaxBX - kMinBX;
const int kSizeZ = kMaxBZ - kMinBZ;
// The grid's extent in world units, x and z.
const float kGridLo[2] = {static_cast<float>(kMinBX) * kBlock, static_cast<float>(kMinBZ) * kBlock};
const float kGridHi[2] = {static_cast<float>(kMaxBX) * kBlock, static_cast<float>(kMaxBZ) * kBlock};
const int kMinY = -2; // block layer j spans y = 2.5 j .. 2.5 j + 2.5
const int kMaxY = 90; // the jagged peaks top out near y = 220
const int kSizeY = kMaxY - kMinY + 1;

// Room kept free around the ride. Blocks are carved out of a tube around
// it; LandWorld::rideObstructions() checks the result against the real
// track.
const float kCarveRadius = 5.6f;
const float kCarveBelow = 1.9f;
const float kCarveAbove = 8.5f;
// What the train itself needs (see rideObstructions()), with a margin:
// nothing is built or planted inside this.
const float kTrainReach = 3.5f;
const float kTrainBelow = 0.5f;
const float kTrainAbove = 7.2f; // (the grand train is 6.9 high, its chimney 7.0)

enum Block
{
    AIR = 0,
    GRASS,
    DIRT,
    STONE,
    COBBLE,
    MOSSY,
    SAND,
    GRAVEL,
    SNOW,
    SNOWY_DIRT, // snow on top, dirt below
    BASALT,
    MAGMA,
    LAVA,
    CLAY_RED,
    CLAY_ORANGE,
    CLAY_YELLOW,
    CLAY_WHITE,
    CLAY_BROWN,
    CLAY_GREY,
    RED_SAND,
    OAK_LOG,
    BIRCH_LOG,
    SPRUCE_LOG,
    LEAVES_OAK,
    LEAVES_BIRCH,
    LEAVES_SPRUCE,
    LEAVES_CHERRY,
    LEAVES_AUTUMN,
    PLANKS,
    ROOF,
    WINDOW,
    DOOR,
    CRYSTAL,
    ORE_COAL,
    ORE_IRON,
    ORE_GOLD,
    ORE_DIAMOND,
    CACTUS,
    MUSHROOM_CAP,
    MUSHROOM_STEM,
    HAY,
    FARMLAND,
    WATER,
    ICE, // packed ice: the ice spikes
    MUD, // the mangrove swamp's ground
    MANGROVE_LOG,
    LEAVES_MANGROVE,
    LEAVES_BAMBOO, // the canopy over a bamboo thicket
    PATH,          // a trodden dirt path
    SPRUCE_PLANKS, // dark planks
    CLAY,          // the bed of the lakes and ponds
    PODZOL,        // the spruce forest's floor
    COARSE_DIRT,   // where the meadow meets the badlands and the volcano
    STONE_BRICKS,  // dressed stone: the castle, the church, the lighthouse's base
    MOSSY_BRICKS,  // the same, mossy, on the castle's old walls
    DARK_OAK_LOG,  // dark timber: window frames and beams
    GOLD_BLOCK,    // polished blocks on the editor island's display of materials
    IRON_BLOCK,
    DIAMOND_BLOCK,
    BLOCK_COUNT
};

enum Plant
{
    NO_PLANT = 0,
    TALL_GRASS,
    FERN,
    POPPY,
    DANDELION,
    CORNFLOWER,
    TULIP,
    DEAD_BUSH,
    WHEAT,
    PETALS, // fallen cherry blossom
    OXEYE,
    ALLIUM,
    TULIP_ORANGE,
    BAMBOO,     // a stalk; they stack into tall canes
    BAMBOO_TOP, // the leafy top of a cane
    VINES,      // hanging under the mangroves' crowns
    SNOW_LAYER, // fallen snow, 1 to 8 eighths of a block deep (Grid::level)
    FENCE,      // an oak fence: a post, and rails to the fences and blocks beside it
    LAMP,       // a lantern, standing on what is below or hanging from what is above
    LILY_PAD,   // floating on still water (in the water's own cell)
    SUGAR_CANE, // stalks by the water's edge; they stack
    // the parts of buildings smaller than a block, as a block game has them;
    // what each is made of and which way it faces is kept in Grid::level
    // (see shapeLevel())
    STAIRS,   // a step: a half block with a quarter block on its back half
    SLAB,     // a half block, low or high in the cell
    TRAPDOOR, // a thin board: closed at the top of the cell, or open against a wall
    POT,      // a flower pot with a flower in it (Grid::level: the flower)
    PLANT_COUNT
};

enum Biome
{
    MEADOW = 0,
    ALPINE,
    VOLCANO,
    MESA,
    CRAG,
    BAMBOO_JUNGLE, // the north-east land's hills
    MANGROVE       // the north-east land's swamp, facing the strait
};

// The texture of one face of a block: 0 top, 1 bottom, 2 side.
int textureOf(int block, int face);

int plantTexture(int plant);

// The parts of buildings in plant cells (fences, lanterns, steps, slabs,
// trapdoors, flower pots): nothing else is put where one of them is.
inline bool isFixture(int plant)
{
    return plant == FENCE || plant == LAMP || (plant >= STAIRS && plant <= POT);
}

// The four ways a step can rise, a trapdoor lean or a corner turn, in this
// order: +x, +z, -x, -z.
const int kFacing[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

// What steps and slabs can be made of: their block, its index kept in
// Grid::level.
const int kShapeBlocks[8] = {PLANKS,       SPRUCE_PLANKS, ROOF,  COBBLE,
                             STONE_BRICKS, MOSSY_BRICKS,  STONE, DARK_OAK_LOG};

// Grid::level of a step, slab or trapdoor: bits 0..1 which way it faces
// (kFacing), bit 2 high in the cell (an upside-down step, a high slab, a
// closed trapdoor), bit 3 an outer corner step, bits 4..6 what it is made
// of (kShapeBlocks).
unsigned char shapeLevel(int facing, bool high, bool corner, int block);

// Leaves are cut out (their pictures have holes), so they hide nothing
// behind them: the faces next to them are drawn, as with fancy leaves in a
// block game.
inline bool isLeafBlock(int block)
{
    return (block >= LEAVES_OAK && block <= LEAVES_AUTUMN) || block == LEAVES_MANGROVE ||
           block == LEAVES_BAMBOO;
}

// Trees and the like: the ground is what lies under them.
inline bool isGrowth(int block)
{
    return (block >= OAK_LOG && block <= LEAVES_AUTUMN) || block == CACTUS ||
           block == MUSHROOM_CAP || block == MUSHROOM_STEM || block == MANGROVE_LOG ||
           block == LEAVES_MANGROVE || block == LEAVES_BAMBOO;
}

// How strongly a block shines by itself.
float blockGlow(int block);

float lattice(int x, int z, unsigned int seed);

float valueNoise(float x, float z, unsigned int seed);

// Two octaves, 0..1.
float fbm(float x, float z, unsigned int seed);

// 0 at a, 1 at b, smooth in between; a may be larger than b.
inline float ramp(float a, float b, float x)
{
    float t = (x - a) / (b - a);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

inline float centerOf(int b)
{
    return (static_cast<float>(b) + 0.5f) * kBlock;
}

// Is this column part of the island, not the sea round it?
inline bool onIsland(int bx, int bz)
{
    return WorldShape::inland(centerOf(bx), centerOf(bz)) > 0.0f;
}

// ... of the editor's flat island?
inline bool onFlatIsland(int bx, int bz)
{
    return fabsf(centerOf(bx)) < kFlatHalf && fabsf(centerOf(bz)) < kFlatHalf;
}

inline int blockOf(float v)
{
    return static_cast<int>(floorf(v / kBlock));
}

// A chance of one in n for this column.
inline bool oneIn(int bx, int bz, unsigned int seed, unsigned int n)
{
    return PixelArt::hash(bx, bz, seed) % n == 0;
}

// The columns and layers a grid holds: blocks x from x0 up to (not including)
// x1, the same for z, and layers y0 to y1. The Grand Tour's island unless
// said otherwise (Archipelago's pieces of land have their own).
struct Extent
{
    int x0 = kMinBX, x1 = kMaxBX, z0 = kMinBZ, z1 = kMaxBZ;
    int y0 = kMinY, y1 = kMaxY;

    int wide() const
    {
        return x1 - x0;
    }
    int deep() const
    {
        return z1 - z0;
    }
    int tall() const
    {
        return y1 - y0 + 1;
    }
    size_t columns() const
    {
        return static_cast<size_t>(wide()) * static_cast<size_t>(deep());
    }
    bool insideColumn(int bx, int bz) const
    {
        return bx >= x0 && bx < x1 && bz >= z0 && bz < z1;
    }
    bool inside(int bx, int j, int bz) const
    {
        return insideColumn(bx, bz) && j >= y0 && j <= y1;
    }
    size_t index(int bx, int j, int bz) const
    {
        return (static_cast<size_t>(bx - x0) * static_cast<size_t>(tall()) +
                static_cast<size_t>(j - y0)) *
                   static_cast<size_t>(deep()) +
               static_cast<size_t>(bz - z0);
    }
    size_t column(int bx, int bz) const
    {
        return static_cast<size_t>(bx - x0) * static_cast<size_t>(deep()) +
               static_cast<size_t>(bz - z0);
    }
};

struct Grid : Extent
{
    std::vector<unsigned char> block;
    std::vector<unsigned char> plant;
    std::vector<unsigned char> sky;    // 0..15
    std::vector<unsigned char> warm;   // light of lava and lanterns, 0..14
    std::vector<unsigned char> cool;   // light of crystals, 0..14
    std::vector<unsigned char> carved; // 1: cleared for the ride
    std::vector<unsigned char> level;  // water: 0 source, 1..7 flowing, 8 falling;
                                       // a snow layer: its depth in eighths;
                                       // lava: its height (setLavaHeight())
    std::vector<unsigned char> biome;  // per column

    explicit Grid(const Extent &extent = Extent())
        : Extent(extent), block(columns() * static_cast<size_t>(tall()), AIR),
          plant(block.size(), NO_PLANT), sky(block.size(), 0), warm(block.size(), 0),
          cool(block.size(), 0), carved(block.size(), 0), level(block.size(), 0),
          biome(columns(), MEADOW)
    {
    }

    int get(int bx, int j, int bz) const
    {
        if (!inside(bx, j, bz))
            return (j < y0 && insideColumn(bx, bz)) ? STONE : AIR;
        return block[index(bx, j, bz)];
    }
    void put(int bx, int j, int bz, int b)
    {
        if (inside(bx, j, bz))
            block[index(bx, j, bz)] = static_cast<unsigned char>(b);
    }
    bool solid(int bx, int j, int bz) const
    {
        return get(bx, j, bz) != AIR;
    }
    // Solid and not see-through: water and glass let light through and show
    // what is behind them, so they hide no faces and cast no ambient
    // occlusion.
    bool opaque(int bx, int j, int bz) const
    {
        const int b = get(bx, j, bz);
        // a door is a thin board in its cell, so it hides nothing beside it
        return b != AIR && b != WATER && b != WINDOW && b != DOOR;
    }
    int skyAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? sky[index(bx, j, bz)] : (j < y0 ? 0 : 15);
    }
    int warmAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? warm[index(bx, j, bz)] : 0;
    }
    int coolAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? cool[index(bx, j, bz)] : 0;
    }
    // Highest layer of the ground in a column (not counting trees), or y0 - 1.
    int top(int bx, int bz) const
    {
        for (int j = y1; j >= y0; --j)
        {
            const int b = get(bx, j, bz);
            if (b != AIR && !isGrowth(b))
                return j;
        }
        return y0 - 1;
    }
    // Clears a column above layer j.
    void clearAbove(int bx, int j, int bz)
    {
        for (int k = j + 1; k <= y1; ++k)
            put(bx, k, bz, AIR);
    }
};

// For every column: the lowest and highest the ride passes within reach of
// it. Nothing may be built or planted in that band; trees keep away from a
// wider one.
struct Clearance : Extent
{
    std::vector<float> low, high;         // the train itself
    std::vector<float> nearLow, nearHigh; // room for a tree's crown

    explicit Clearance(const Extent &extent = Extent())
        : Extent(extent), low(columns(), 1.0e9f), high(low.size(), -1.0e9f),
          nearLow(low.size(), 1.0e9f), nearHigh(low.size(), -1.0e9f)
    {
    }
    void add(const std::vector<float> &ride)
    {
        const float wide = 9.0f;
        for (size_t i = 0; i + 2 < ride.size(); i += 3)
        {
            const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
            if (x < static_cast<float>(x0) * kBlock - wide ||
                x > static_cast<float>(x1) * kBlock + wide ||
                z < static_cast<float>(z0) * kBlock - wide ||
                z > static_cast<float>(z1) * kBlock + wide)
                continue;
            for (int bx = blockOf(x - wide); bx <= blockOf(x + wide); ++bx)
                for (int bz = blockOf(z - wide); bz <= blockOf(z + wide); ++bz)
                {
                    if (!insideColumn(bx, bz))
                        continue;
                    const size_t c = column(bx, bz);
                    // distance to the column's square
                    const float left = static_cast<float>(bx) * kBlock;
                    const float back = static_cast<float>(bz) * kBlock;
                    const float nx = fmaxf(left, fminf(x, left + kBlock));
                    const float nz = fmaxf(back, fminf(z, back + kBlock));
                    const float d2 = (x - nx) * (x - nx) + (z - nz) * (z - nz);
                    if (d2 < kTrainReach * kTrainReach)
                    {
                        low[c] = fminf(low[c], y - kTrainBelow);
                        high[c] = fmaxf(high[c], y + kTrainAbove);
                    }
                    if (d2 < wide * wide)
                    {
                        nearLow[c] = fminf(nearLow[c], y);
                        nearHigh[c] = fmaxf(nearHigh[c], y);
                    }
                }
        }
    }
    // Would a block in this cell be in the train's way?
    bool blocks(int bx, int j, int bz) const
    {
        if (!insideColumn(bx, bz))
            return false;
        const size_t c = column(bx, bz);
        const float bottom = static_cast<float>(j) * kBlock;
        return bottom + kBlock > low[c] && bottom < high[c];
    }
    // May something as tall as a tree stand on layer j of this column?
    bool roomForTree(int bx, int j, int bz) const
    {
        if (!insideColumn(bx, bz))
            return false;
        const size_t c = column(bx, bz);
        if (nearHigh[c] < -1.0e8f)
            return true;
        const float ground = static_cast<float>(j + 1) * kBlock;
        return ground + 24.0f < nearLow[c] || ground > nearHigh[c] + 14.0f;
    }
};

// Things that move, placed when the world is built.
struct Animal
{
    float x, z;
    int kind; // 0 sheep, 1 pig, 2 cow
    float phase;
};

struct Forager
{
    float x, y, z, phase;
    int kind;
    // Flat, clear mud in +Z, +X, -Z, -X. Derived again on cache load.
    float reach[4]{};
};

struct Extras
{
    std::vector<Forager> foragers; // derived on load, not serialized
    std::vector<Animal> animals;
    float mill[3] = {0.0f, 0.0f, 0.0f}; // hub of the windmill's sails
    bool hasMill = false;
    // the cherry grove round the lake: its middle and how high its ground
    // is, for the falling petals
    float grove[3] = {0.0f, 0.0f, 0.0f};
    bool hasGrove = false;
    // the flower meadow round the giant oak
    float meadow[2] = {0.0f, 0.0f};
    bool hasMeadow = false;
    // the jungle temple's middle, in blocks: the bamboo leaves a clearing
    // round it so it can be seen
    int temple[2] = {0, 0};
    bool hasTemple = false;
    // For the checks: the landmarks built, one name each ("house" once for
    // each house), as buildScenery() made them (LandWorld::landmarks()).
    // Not saved: only the checks' own build reads it.
    std::vector<const char *> landmarks;
};

const float kGroveRadius = 75.0f; // world units
const float kMeadowRadius = 85.0f;

// How high the lava in the top cell of a column stands, in blocks, kept in
// Grid::level as 200ths of a block (0, as in every other cell, is a full
// block): as in a block game, lava that flows stands lower the further it
// has run, so a river slopes down from step to step instead of standing in
// full blocks (addLavaFaces()).
const float kLavaLevels = 200.0f;

// The height of the lava in a cell, in blocks: full under anything but air.
float lavaHeight(const Grid &g, int bx, int j, int bz);

} // namespace Land
