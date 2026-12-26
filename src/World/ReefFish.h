/************************************************************************
     File:        ReefFish.h

     Comment:     The fish of the reefs and the squid: which there are, and the way
                  each swims round the coral, clear of the ride.

*************************************************************************/
#pragma once

#include <array>
#include <math.h>
#include <vector>

#include "CaveLayout.h"
#include "SeaGrid.h"

namespace Sea
{

struct ReefFish
{
    float speed; // units a second, on average
    float hover; // how high over the reef
    float phase;
    int what;          // what fish (fishLook)
    int first, points; // its points in Reef::path
    float length;      // round the whole path
    float start;       // where on it the fish is at time 0
};

// A squid (seaLife()): it keeps alone to a patch of open water round
// (x, z), `radius` out, at about height y, wandering about in it a stroke
// at a time.
struct SquidSpot
{
    float x, y, z, radius, phase;
    int id;    // its own strokes (addSquid())
    bool glow; // a glow squid
};

// The reef the fish swim over: for each column, the height they keep
// above (the top of what is there, the train's room where the ride
// passes, the highest of the column and its eight neighbours, so a fish
// over the edge of a coral head does not clip it), and the fish.
struct Reef
{
    CaveLayout cave;
    std::vector<float> floor;
    std::vector<ReefFish> fish;
    std::vector<SquidSpot> squid;
    // every fish's path, one point after another: x, z, the height (y)
    // and how much room it has to sway there (0 .. 1)
    std::vector<std::array<float, 4>> path;

    static size_t at(int bx, int bz)
    {
        return static_cast<size_t>(bx + kHalf) * kSizeXZ + static_cast<size_t>(bz + kHalf);
    }
    // Between the columns' middles, smoothly (bilinear).
    float floorAt(float x, float z) const
    {
        const float fx = x / kBlock - 0.5f, fz = z / kBlock - 0.5f;
        const int bx = static_cast<int>(floorf(fx)), bz = static_cast<int>(floorf(fz));
        if (bx < -kHalf || bx + 1 >= kHalf || bz < -kHalf || bz + 1 >= kHalf)
            return static_cast<float>(kDeepestTop + 1) * kBlock;
        const float tx = fx - static_cast<float>(bx), tz = fz - static_cast<float>(bz);
        const float a = floor[at(bx, bz)] + (floor[at(bx + 1, bz)] - floor[at(bx, bz)]) * tx;
        const float b =
            floor[at(bx, bz + 1)] + (floor[at(bx + 1, bz + 1)] - floor[at(bx, bz + 1)]) * tx;
        return a + (b - a) * tz;
    }
};

float unit(int a, int b, unsigned int seed);

// Where `fish` is at `time`; returns how far round its path it has come
// (its tail beats by that, so it beats faster as the fish hurries). It
// keeps to its path, swaying slowly a little to the sides and bobbing up
// and down, less where the reef leaves less room (the path says so, a few
// strides ahead).
float fishAt(const Reef &reef, const ReefFish &fish, float time, float out[3]);

const Reef &theReef();

} // namespace Sea
