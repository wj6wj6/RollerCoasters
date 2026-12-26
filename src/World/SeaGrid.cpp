/************************************************************************
     File:        SeaGrid.cpp

     Comment:     How deep the sea bed lies, where the reefs are and what glows.
                  See SeaGrid.h.

*************************************************************************/

#include <algorithm>
#include <math.h>

#include "SeaGrid.h"
#include "PixelArt.h"

namespace Sea
{

using PixelArt::hash;

namespace
{
float lattice(int x, int z, unsigned int seed)
{
    return static_cast<float>(hash(x, z, seed) & 0xffffu) / 65535.0f;
}
} // namespace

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

bool keptFlat(float cx, float cz)
{
    cx /= kScale; // the first layout's units
    cz /= kScale;
    return cx > -150.0f && cx < 100.0f && cz > 150.0f && cz < 285.0f;
}

bool onShelf(float cx, float cz)
{
    cx /= kScale; // the first layout's units
    cz /= kScale;
    const float ex = (cx + 130.0f) / 28.0f;
    const float ez = (cz - 25.0f) / 96.0f;
    const float wobble = (valueNoise(cx * 0.05f, cz * 0.05f, 37u) - 0.5f) * 0.7f;
    return ex * ex + ez * ez < 1.0f + wobble && cx < -108.0f;
}

bool inReef(float cx, float cz)
{
    if (onShelf(cx, cz))
        return true;
    cx /= kScale; // the first layout's units
    cz /= kScale;
    return (cx > 112.0f && cx < 262.0f && cz > -72.0f && cz < 62.0f) ||
           (cx > -215.0f && cx < -105.0f && cz > -190.0f && cz < -92.0f);
}

int seaBedTop(float cx, float cz, float edge)
{
    cx /= kScale; // the first layout's units
    cz /= kScale;
    edge /= kScale;
    float depth =
        1.0f + (edge - 6.0f) / 11.0f + (valueNoise(cx * 0.025f, cz * 0.025f, 7u) - 0.5f) * 2.5f;
    depth = fmaxf(1.0f, fminf(8.0f, depth));
    // (The shallow reef has no shelf of its own: it grows where the terraces
    // are high enough. A shelf raised here asked onShelf() with the first
    // layout's units, which it divides by kScale again, and stood as a wall
    // of sand along the grid's west edge, a pale line on the sea from high up.)
    return -static_cast<int>(floorf(depth + 0.5f)) - 1;
}

int underLimit(int bx, int bz, unsigned int seed)
{
    const float n = valueNoise(centerOf(bx) * 0.07f, centerOf(bz) * 0.07f, seed);
    return (std::min)(2,
                      static_cast<int>(n * 2.6f) + static_cast<int>(hash(bx, bz, seed) % 5u == 0));
}

float blockGlow(int block)
{
    if (isCoral(block))
        return 0.03f;
    return block == CRYSTAL ? 1.0f : (block == LANTERN ? 1.3f : (block == GOLD ? 0.18f : 0.0f));
}

float plantGlow(int plant)
{
    switch (plant)
    {
    case CRYSTAL_SPIKE:
        return 1.0f;
    case ANEMONE:
        return 0.07f;
    case TUBE_CORAL:
        return 0.06f;
    case FAN_CORAL:
    case FAN_CORAL_GOLD:
    case FAN_CORAL_VIOLET:
        return 0.04f;
    default:
        return 0.0f;
    }
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *gridStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Sea
