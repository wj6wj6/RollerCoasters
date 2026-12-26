/************************************************************************
     File:        GrandTour.h

     Comment:     The demo ride, the "Grand Tour": its control points, the curves
                  through them, and the points on it the scenery is placed
                  around. LandWorld and OceanWorld are both carved round it.

*************************************************************************/
#pragma once

#include <vector>

namespace GrandTour
{

// The demo ride, the "Grand Tour". The first 25 points are the underwater
// part: it leaves the island to the east and dives through ring gates into
// the reef, turns south through the kelp forest and a rock arch, runs west
// through the ruins, past the glow squid and the wreck, north through a
// lamp-lit portal into the crystal tunnel, and climbs out through more rings
// back onto the island. It stays a few units above the sea bed; everything in
// its way is carved out, whichever spline type draws it.
//
// The rest is the land part (LandWorld builds the island around it): a
// spiral up the snow mountain on a ledge, a dive past the floating island
// into the badlands canyon, low over the water past the waterfall, out
// through the canyon wall, over a lava river and up across the volcano's
// crater, over a bridge above the outgoing track, through the mine tunnel
// in the crags and down into the meadow, then out to the north-east land
// (WorldShape.h) and back.
const float kDemoTrack[][3] = {{30, 6, -20},
                               {72, 6, -8},
                               {108, 2, 4},
                               {140, -12, 14},
                               {172, -27, 2},
                               {204, -33, -14},
                               {232, -34, 22},
                               {236, -34, 78},
                               {214, -34, 128},
                               {170, -33, 166},
                               {112, -34, 188},
                               {50, -35, 188},
                               {-12, -35, 188},
                               {-74, -34, 190},
                               {-132, -33, 196},
                               {-180, -32, 168},
                               {-205, -31, 112},
                               {-208, -30, 48},
                               {-206, -30, -18},
                               {-196, -25, -78},
                               {-168, -14, -134},
                               {-126, -1, -146},
                               {-84, 10, -152},
                               {-44, 12, -112},
                               {-10, 9, -62},
                               // land
                               {-20, 14, -34},
                               {-50, 24, -18},
                               {-84, 32, -2},
                               {-91, 42, 28},
                               {-73, 52, 47},
                               {-52, 62, 48},
                               {-37, 70, 32},
                               {-28, 74, 6},
                               {-2, 70, -12},
                               {20, 52, 4},
                               {22, 26, 30},
                               {14, 9, 58},
                               {8, 6, 82},
                               {32, 9, 93},
                               {62, 14, 95},
                               {92, 34, 86},
                               {86, 56, 64},
                               // the crater's turn spread over two points,
                               // so no bend is sharper than a right angle
                               {62, 58, 62},
                               {52, 54, 44},
                               {72, 46, 24},
                               {90, 34, -8},
                               {84, 30, -46},
                               {56, 26, -88},
                               // the north-east land: on from the crags out
                               // over the main island's north coast and across
                               // the sea to its far side, over the bamboo
                               // hills, low over the mangrove swamp, back over
                               // the strait on a long trestle and down through
                               // the crags
                               {44, 14.7f, -110},
                               {68, 13.3f, -136},
                               {94, 13.3f, -164},
                               {120, 16, -182},
                               {148, 21.3f, -188},
                               {176, 20, -172},
                               {184, 13.3f, -144},
                               {168, 6.7f, -116},
                               {144, 4, -102},
                               {120, 5.3f, -106},
                               {96, 12, -98},
                               {72, 14.7f, -82},
                               {44, 12, -48},
                               {28, 8, -34}};
const int kDemoCount = static_cast<int>(sizeof(kDemoTrack) / sizeof(kDemoTrack[0]));

// A control point of the ride in the world: the first layout's, scaled out
// and lifted (WorldShape.h).
float trackPoint(int i, int k);

const int kLandStart = 24; // the control point where the ride comes back ashore

// Control points the scenery is placed around.
const int kReefArchPoint = 5;
const int kArchPoint = 9;
const float kDiveGates[3] = {2.0f, 2.4f, 2.8f};
const float kPortalGate = 15.55f;
const float kExitGates[3] = {20.55f, 21.0f, 21.45f};

// Position on the demo ride at parameter u (one unit per control point).
void ridePoint(float u, int type, float out[3]);

// Closely spaced points along the ride for all three spline types: x, y, z.
std::vector<float> sampleRide();

// Direction of travel (unit, cardinal spline) and the horizontal direction
// to the left of it.
void rideFrame(float u, float forward[3], float left[3]);

// When GrandTour.cpp was compiled: both saved worlds are carved round the
// ride, so their keys hold it (Sea::buildStamps()).
const char *buildStamp();

} // namespace GrandTour
