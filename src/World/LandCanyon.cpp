/************************************************************************
     File:        LandCanyon.cpp

     Comment:     Builds Coaster Canyon, the island of the track trials: the
                  rock CanyonShape says is there, in bands of clay, with the
                  six stations on their ring and what little grows in a
                  desert. Nothing but that rock stands where a track may be
                  laid (between CanyonShape::kInnerRadius and kOuterRadius),
                  save the stations: what is seen is what is run into.

*************************************************************************/

#include <math.h>

#include "CanyonShape.h"
#include "LandBuild.h"

namespace Land
{
namespace
{

using PixelArt::hash;

void buildRock(Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
        {
            const int top = CanyonShape::groundTop(bx, bz);
            if (top < kMinY)
                continue;
            g.biome[Grid::column(bx, bz)] = MESA;
            const float patch = valueNoise(centerOf(bx) * 0.05f, centerOf(bz) * 0.05f, 831u);
            for (int j = kMinY; j <= top; ++j)
            {
                int block = clayBand(j);
                if (top <= 0)
                    block = j == top || j >= -1 ? SAND : STONE; // the beaches
                else if (j == top)
                    block = patch > 0.68f && top <= 2 ? COARSE_DIRT : RED_SAND;
                g.put(bx, j, bz, block);
            }
        }
}

void buildRidges(Grid &g)
{
    for (int bx = kMinBX; bx < kMaxBX; ++bx)
        for (int bz = kMinBZ; bz < kMaxBZ; ++bz)
            for (int j = 0; j <= kMaxY; ++j)
                if (CanyonShape::ridgeAt(bx, j, bz))
                    g.put(bx, j, bz,
                          CanyonShape::ridgeAt(bx, j + 1, bz) ? clayBand(j) : int(RED_SAND));
}

// Cactuses, dead bushes and boulders: on the mesa, the rim and the far land,
// and on the canyon's floor only what is lower than the rails can go.
void plantDesert(Grid &g)
{
    for (int bx = kMinBX + 2; bx < kMaxBX - 2; ++bx)
        for (int bz = kMinBZ + 2; bz < kMaxBZ - 2; ++bz)
        {
            const int top = CanyonShape::groundTop(bx, bz);
            if (top < 1 || g.get(bx, top + 1, bz) != AIR || g.get(bx, top, bz) == AIR)
                continue;
            const float r = hypotf(centerOf(bx), centerOf(bz));
            const bool trackLand = r > CanyonShape::kInnerRadius - 6.0f &&
                                   r < CanyonShape::kOuterRadius + 6.0f &&
                                   WorldShape::inlandMain(centerOf(bx), centerOf(bz)) > 0.0f;
            const unsigned int h = hash(bx, bz, 841u);
            const size_t above = Grid::index(bx, top + 1, bz);
            if (h % 41u == 0)
                g.plant[above] = DEAD_BUSH;
            else if (!trackLand && h % 151u == 1)
                for (int k = 1; k <= 2 + static_cast<int>(h / 151u % 3u); ++k)
                    g.put(bx, top + k, bz, CACTUS);
        }
}

} // namespace

void buildCanyon(Grid &g)
{
    buildRock(g);
    buildHoodoos(g, Clearance()); // (on the high ground only: before the ridges)
    buildRidges(g);
    plantDesert(g);
    spreadSky(g);
    spreadGlow(g);
    fillShoreGaps(g);
}

// When this file was compiled (buildStamps()).
const char *canyonStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
