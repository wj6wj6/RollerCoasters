/************************************************************************
     File:        CanyonShape.h

     Comment:     The lie of Coaster Canyon, the world of the track trials
                  (TrackTrials.h): a red rock island with the same coast as
                  the scenery's. Six stations stand on a ring round a mesa in
                  the middle; between each two of them a ridge, a gate or a
                  row of pinnacles is in the track's way.

                  Which block of the island is rock is worked out here from
                  numbers alone, so the island that is built (LandCanyon.cpp)
                  and what a track or a derailed car runs into (RidePhysics.h)
                  are the same rock, and a trial can be tested without
                  building an island.

*************************************************************************/
#pragma once

namespace CanyonShape
{

constexpr int kSections = 6;           // stations on the ring, and stretches between them
constexpr float kRingRadius = 165.0f;  // from the middle of the island to the stations
constexpr float kInnerRadius = 108.0f; // the canyon floor lies between these two:
constexpr float kOuterRadius = 218.0f; // the mesa inside it, the rim outside

// The angle (radians) of the station that section `section` leaves from; the
// ring runs from +x towards +z. A place along the section is a fraction of
// the way to the next station.
float stationAngle(int section);
float angleAlong(int section, float fraction);

// How high the rails are at that station (a whole number of blocks).
float stationHeight(int section);

// The highest layer of blocks of the ground at a column, the ridges and the
// pinnacles left out; under the lowest layer when it is sea.
int groundTop(int bx, int bz);

// Is the block (bx, j, bz) of a ridge, a gate or a pinnacle?
bool ridgeAt(int bx, int j, int bz);

// Is there rock at (x, y, z), of either kind?
bool rockAt(float x, float y, float z);

// When its code was compiled, for the key of the saved island.
const char *buildStamp();

} // namespace CanyonShape
