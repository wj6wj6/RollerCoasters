/************************************************************************
     File:        SeaGrid.h

     Comment:     The sea floor's blocks (OceanWorld): the size of its grid, the
                  kinds of block and plant, the grid itself, the room kept free
                  round the ride, and where the sea bed and its reefs lie.

*************************************************************************/
#pragma once

#include <math.h>
#include <vector>

#include "WorldShape.h"

namespace Sea
{

const float kBlock = 5.0f;
const float kWaterLevel = -1.0f;
// The ride circles the island at kScale times its first distance
// (WorldShape.h); the layout below is given in the first units where noted.
const float kScale = WorldShape::kScale;
const int kHalf = 136; // blocks each side of the origin: +-680 units
const int kSizeXZ = 2 * kHalf;
const int kMinY = -10; // block layer j spans y = 5j .. 5j + 5
const int kMaxY = 10;  // the islet's hills rise to y = 55
const int kSizeY = kMaxY - kMinY + 1;
const int kDeepestTop = -9; // top layer of the deep sea bed (y = -40)

// Nothing that grows or is built on the sea bed reaches above this layer
// (y = -15), so the dolphins and the turtles can roam above it.
const int kSceneryTop = -4;

// Room kept free around the ride. Blocks are carved out of a tube around it;
// plants keep out of a slightly different one because they are thinner but
// sway. OceanWorld::rideObstructions() checks both against the real track.
const float kCarveRadius = 8.5f;
const float kCarveBelow = 3.0f;
const float kCarveAbove = 10.0f;
const float kPlantRadius = 8.0f;
const float kPlantBelow = 1.0f;
const float kPlantAbove = 9.0f;

enum Block
{
    AIR = 0,
    ISLAND, // under the island: solid but drawn by LandWorld
    SAND,
    STONE,
    CAVE_ROCK,
    BRICK,
    PILLAR,
    PLANKS,
    LOG,
    CORAL_PINK,
    CORAL_ORANGE,
    CORAL_VIOLET,
    CORAL_YELLOW,
    CORAL_RED,
    CRYSTAL,
    LANTERN, // a sea lantern: the lamps under water
    GOLD,
    PRISMARINE, // the ring gates, as an ocean monument's
    DARK_PRISMARINE,
    GRASS,     // on the islet above the sea
    GRASS_TOP, // only its top face's texture, never a block
    BLOCK_COUNT
};

enum Plant
{
    NO_PLANT = 0,
    SEAGRASS,
    KELP,
    FAN_CORAL,
    FAN_CORAL_GOLD,
    FAN_CORAL_VIOLET,
    TUBE_CORAL,
    ANEMONE,
    GLOW_BUD,
    CRYSTAL_SPIKE,
    PLANT_COUNT
};

// Texture slots: one per block (index = Block) then one per plant.
inline int plantTexture(int plant)
{
    return BLOCK_COUNT + plant;
}

const int kTextureCount = BLOCK_COUNT + PLANT_COUNT;

inline bool isCoral(int block)
{
    return block >= CORAL_PINK && block <= CORAL_RED;
}

float valueNoise(float x, float z, unsigned int seed);

struct Grid
{
    std::vector<unsigned char> block;
    std::vector<unsigned char> plant;
    std::vector<unsigned char> sky;  // 0..15
    std::vector<unsigned char> glow; // 0..14: cool light of crystals and lamps
    std::vector<unsigned char> warm; // 0..14: the sea pickles' light (its own layer; shaded cool)

    Grid()
        : block(static_cast<size_t>(kSizeXZ * kSizeY * kSizeXZ), AIR),
          plant(block.size(), NO_PLANT), sky(block.size(), 0), glow(block.size(), 0),
          warm(block.size(), 0)
    {
    }

    static bool inside(int bx, int j, int bz)
    {
        return bx >= -kHalf && bx < kHalf && bz >= -kHalf && bz < kHalf && j >= kMinY && j <= kMaxY;
    }
    static size_t index(int bx, int j, int bz)
    {
        return (static_cast<size_t>(bx + kHalf) * kSizeY + static_cast<size_t>(j - kMinY)) *
                   kSizeXZ +
               static_cast<size_t>(bz + kHalf);
    }
    int get(int bx, int j, int bz) const
    {
        if (!inside(bx, j, bz))
            return (j <= kDeepestTop) ? STONE : AIR;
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
    int skyAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? sky[index(bx, j, bz)] : 15;
    }
    int glowAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? glow[index(bx, j, bz)] : 0;
    }
    int warmAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? warm[index(bx, j, bz)] : 0;
    }
    // Highest solid layer of a column, or kMinY - 1.
    int top(int bx, int bz) const
    {
        for (int j = kMaxY; j >= kMinY; --j)
            if (solid(bx, j, bz))
                return j;
        return kMinY - 1;
    }
};

inline float centerOf(int b)
{
    return (static_cast<float>(b) + 0.5f) * kBlock;
}

inline int blockOf(float v)
{
    return static_cast<int>(floorf(v / kBlock));
}

// For every column of the grid: the lowest and highest the ride passes
// within reach of it. Plants stay out of that band.
struct Clearance
{
    std::vector<float> low, high;

    Clearance()
        : low(static_cast<size_t>(kSizeXZ * kSizeXZ), 1.0e9f),
          high(static_cast<size_t>(kSizeXZ * kSizeXZ), -1.0e9f)
    {
    }
    static size_t at(int bx, int bz)
    {
        return static_cast<size_t>(bx + kHalf) * kSizeXZ + static_cast<size_t>(bz + kHalf);
    }
    void add(const std::vector<float> &ride)
    {
        for (size_t i = 0; i + 2 < ride.size(); i += 3)
        {
            const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
            for (int bx = blockOf(x - kPlantRadius); bx <= blockOf(x + kPlantRadius); ++bx)
                for (int bz = blockOf(z - kPlantRadius); bz <= blockOf(z + kPlantRadius); ++bz)
                {
                    if (bx < -kHalf || bx >= kHalf || bz < -kHalf || bz >= kHalf)
                        continue;
                    const float dx = centerOf(bx) - x;
                    const float dz = centerOf(bz) - z;
                    if (dx * dx + dz * dz > kPlantRadius * kPlantRadius)
                        continue;
                    const size_t c = at(bx, bz);
                    low[c] = fminf(low[c], y);
                    high[c] = fmaxf(high[c], y);
                }
        }
    }
    // Would a plant in this cell reach into the room the train needs?
    bool blocks(int bx, int j, int bz) const
    {
        if (bx < -kHalf || bx >= kHalf || bz < -kHalf || bz >= kHalf)
            return false;
        const size_t c = at(bx, bz);
        const float bottom = static_cast<float>(j) * kBlock;
        return bottom + kBlock > low[c] - kPlantBelow && bottom < high[c] + kPlantAbove;
    }
};

// The ruins, the wreck and the glow squid over them need level ground: no outcrops here.
bool keptFlat(float cx, float cz);

// Where the shallow reef west of the island is, towards the sunset: coral on
// the terraces one block under the surface layer, which shows through the
// water from the shore and the ride. Its outline wanders with noise.
bool onShelf(float cx, float cz);

bool inReef(float cx, float cz);

// The top layer of the terraced sea bed at a column centre, `edge` units out
// from the island's edge (before outcrops, the islet and the carving).
int seaBedTop(float cx, float cz, float edge);

// How many blocks (0 to 2) under the scenery limit something tall stops
// here: changing slowly from place to place, with a block's jitter now and
// then, so the tops of what reaches the limit roll up and down instead of
// ending in one flat plane.
int underLimit(int bx, int bz, unsigned int seed);

// How strongly a block or plant shines by itself.
// Coral glows very softly, so the reef is just seen in its colours under
// the night sky (by day the sun drowns it out); what shows it at night is
// the light of the sea pickles among it.
float blockGlow(int block);

float plantGlow(int plant);

} // namespace Sea
