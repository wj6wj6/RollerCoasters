/************************************************************************
     File:        LandGrid.cpp

     Comment:     What the island's blocks look like and the noise its land is made
                  of. See LandGrid.h.

*************************************************************************/

#include <math.h>

#include "LandGrid.h"
#include "LandTextures.h"
#include "PixelArt.h"

namespace Land
{

using PixelArt::hash;

int textureOf(int block, int face)
{
    namespace T = LandTextures;
    switch (block)
    {
    case GRASS:
        return face == 0 ? T::GRASS_TOP : (face == 1 ? T::DIRT : T::GRASS_SIDE);
    case DIRT:
        return T::DIRT;
    case STONE:
        return T::STONE;
    case COBBLE:
        return T::COBBLE;
    case MOSSY:
        return T::MOSSY;
    case SAND:
        return T::SAND;
    case GRAVEL:
        return T::GRAVEL;
    case SNOW:
        return T::SNOW;
    case SNOWY_DIRT:
        return face == 0 ? T::SNOW : (face == 1 ? T::DIRT : T::SNOW_SIDE);
    case BASALT:
        return T::BASALT;
    case MAGMA:
        return T::MAGMA;
    case LAVA:
        return T::LAVA;
    case CLAY_RED:
        return T::CLAY_RED;
    case CLAY_ORANGE:
        return T::CLAY_ORANGE;
    case CLAY_YELLOW:
        return T::CLAY_YELLOW;
    case CLAY_WHITE:
        return T::CLAY_WHITE;
    case CLAY_BROWN:
        return T::CLAY_BROWN;
    case CLAY_GREY:
        return T::CLAY_GREY;
    case RED_SAND:
        return T::RED_SAND;
    case OAK_LOG:
        return face == 2 ? T::OAK_SIDE : T::OAK_TOP;
    case BIRCH_LOG:
        return face == 2 ? T::BIRCH_SIDE : T::BIRCH_TOP;
    case SPRUCE_LOG:
        return face == 2 ? T::SPRUCE_SIDE : T::SPRUCE_TOP;
    case LEAVES_OAK:
        return T::LEAVES_OAK;
    case LEAVES_BIRCH:
        return T::LEAVES_BIRCH;
    case LEAVES_SPRUCE:
        return T::LEAVES_SPRUCE;
    case LEAVES_CHERRY:
        return T::LEAVES_CHERRY;
    case LEAVES_AUTUMN:
        return T::LEAVES_AUTUMN;
    case PLANKS:
        return T::PLANKS;
    case ROOF:
        return T::ROOF;
    case WINDOW:
        return T::WINDOW;
    case DOOR:
        return face == 2 ? T::DOOR : T::PLANKS;
    case CRYSTAL:
        return T::CRYSTAL;
    case ORE_COAL:
        return T::ORE_COAL;
    case ORE_IRON:
        return T::ORE_IRON;
    case ORE_GOLD:
        return T::ORE_GOLD;
    case ORE_DIAMOND:
        return T::ORE_DIAMOND;
    case CACTUS:
        return face == 2 ? T::CACTUS_SIDE : T::CACTUS_TOP;
    case MUSHROOM_CAP:
        return T::MUSHROOM_CAP;
    case MUSHROOM_STEM:
        return T::MUSHROOM_STEM;
    case HAY:
        return face == 2 ? T::HAY_SIDE : T::HAY_TOP;
    case FARMLAND:
        return face == 0 ? T::FARMLAND : T::DIRT;
    case WATER:
        return T::WATER;
    case ICE:
        return T::ICE;
    case MUD:
        return T::MUD;
    case MANGROVE_LOG:
        return face == 2 ? T::MANGROVE_SIDE : T::MANGROVE_TOP;
    case LEAVES_MANGROVE:
        return T::LEAVES_MANGROVE;
    case LEAVES_BAMBOO:
        return T::LEAVES_BAMBOO;
    case PATH:
        return face == 0 ? T::PATH_TOP : (face == 1 ? T::DIRT : T::PATH_SIDE);
    case SPRUCE_PLANKS:
        return T::SPRUCE_PLANKS;
    case CLAY:
        return T::CLAY;
    case PODZOL:
        return face == 0 ? T::PODZOL_TOP : (face == 1 ? T::DIRT : T::PODZOL_SIDE);
    case COARSE_DIRT:
        return T::COARSE_DIRT;
    case STONE_BRICKS:
        return T::STONE_BRICKS;
    case MOSSY_BRICKS:
        return T::MOSSY_BRICKS;
    case DARK_OAK_LOG:
        return face == 2 ? T::DARK_OAK_SIDE : T::DARK_OAK_TOP;
    case GOLD_BLOCK:
        return T::GOLD_BLOCK;
    case IRON_BLOCK:
        return T::IRON_BLOCK;
    case DIAMOND_BLOCK:
        return T::DIAMOND_BLOCK;
    default:
        return T::STONE;
    }
}

int plantTexture(int plant)
{
    if (plant == LILY_PAD)
        return LandTextures::LILY_PAD;
    if (plant == SUGAR_CANE)
        return LandTextures::SUGAR_CANE;
    return LandTextures::TALL_GRASS + (plant - TALL_GRASS);
}

unsigned char shapeLevel(int facing, bool high, bool corner, int block)
{
    int material = 0;
    for (int k = 0; k < 8; ++k)
        if (kShapeBlocks[k] == block)
            material = k;
    return static_cast<unsigned char>((facing & 3) | (high ? 4 : 0) | (corner ? 8 : 0) |
                                      (material << 4));
}

float blockGlow(int block)
{
    switch (block)
    {
    case LAVA:
        return 1.0f;
    case CRYSTAL:
        return 1.0f;
    case MAGMA:
        return 0.22f;
    case ORE_DIAMOND:
        return 0.1f;
    default:
        return 0.0f;
    }
}

float lattice(int x, int z, unsigned int seed)
{
    return static_cast<float>(hash(x, z, seed) & 0xffffu) / 65535.0f;
}

float valueNoise(float x, float z, unsigned int seed)
{
    const float fx = floorf(x);
    const float fz = floorf(z);
    const int ix = static_cast<int>(fx);
    const int iz = static_cast<int>(fz);
    float tx = x - fx;
    float tz = z - fz;
    tx = tx * tx * (3.0f - 2.0f * tx);
    tz = tz * tz * (3.0f - 2.0f * tz);
    const float a =
        lattice(ix, iz, seed) + (lattice(ix + 1, iz, seed) - lattice(ix, iz, seed)) * tx;
    const float b = lattice(ix, iz + 1, seed) +
                    (lattice(ix + 1, iz + 1, seed) - lattice(ix, iz + 1, seed)) * tx;
    return a + (b - a) * tz;
}

float fbm(float x, float z, unsigned int seed)
{
    return valueNoise(x, z, seed) * 0.67f + valueNoise(x * 2.1f, z * 2.1f, seed + 1u) * 0.33f;
}

float lavaHeight(const Grid &g, int bx, int j, int bz)
{
    if (g.get(bx, j + 1, bz) != AIR)
        return 1.0f;
    const int level = g.level[Grid::index(bx, j, bz)];
    return level == 0 ? 1.0f : static_cast<float>(level) / kLavaLevels;
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *gridStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
