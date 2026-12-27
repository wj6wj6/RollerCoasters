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

// A station: a deck of planks either side of the track on dark posts, under
// awnings in red and white stripes with lanterns below them.
void buildStation(Grid &g, int number)
{
    const float a = CanyonShape::stationAngle(number);
    const float out[2] = {cosf(a), sinf(a)}, way[2] = {-sinf(a), cosf(a)};
    const int deck = blockOf(CanyonShape::stationHeight(number)) - 1; // its top is at the rails
    // most of the train's length: further back the track may still come down
    const float back = -21.0f, front = 12.0f;
    const int cx = blockOf(out[0] * CanyonShape::kRingRadius),
              cz = blockOf(out[1] * CanyonShape::kRingRadius);
    for (int bx = cx - 18; bx <= cx + 18; ++bx)
        for (int bz = cz - 18; bz <= cz + 18; ++bz)
        {
            const float x = centerOf(bx) - out[0] * CanyonShape::kRingRadius,
                        z = centerOf(bz) - out[1] * CanyonShape::kRingRadius;
            const float along = x * way[0] + z * way[1], across = fabsf(x * out[0] + z * out[1]);
            if (along < back || along > front || across < 5.4f || across > 12.5f)
                continue;
            const bool edge = across > 10.2f;
            g.put(bx, deck, bz, edge ? SPRUCE_PLANKS : PLANKS);
            // a post under the edge every five blocks or so, and one up to
            // the awning over it
            const int step = static_cast<int>(floorf((along - back) / kBlock));
            const bool post = edge && step % 6 == 1;
            if (post)
                for (int j = deck - 1; j >= kMinY && g.get(bx, j, bz) == AIR; --j)
                    g.put(bx, j, bz, DARK_OAK_LOG);
            if (edge)
                for (int j = deck + 1; j <= deck + (post ? 4 : 1); ++j)
                    putFence(g, bx, j, bz);
            g.put(bx, deck + 5, bz, step % 4 < 2 ? CLAY_RED : CLAY_WHITE);
            if (!edge && across > 7.7f && step % 6 == 4)
                putLamp(g, bx, deck + 4, bz);
        }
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
            const float r = std::hypot(centerOf(bx), centerOf(bz));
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
    for (int station = 0; station < CanyonShape::kSections; ++station)
        buildStation(g, station);
    plantDesert(g);
    spreadSky(g);
    spreadGlow(g);
    fillShoreGaps(g);
}

// When this file and the shape it builds were compiled (buildStamps()).
const char *canyonStamp()
{
    static const std::string both =
        std::string(__DATE__ " " __TIME__ " ") + CanyonShape::buildStamp();
    return both.c_str();
}

} // namespace Land
