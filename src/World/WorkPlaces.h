/************************************************************************
     File:        WorkPlaces.h

     Comment:     Where on the old railway something is worked by hand
                  (HandWorks): the five places where it is shut, each with the
                  lever, crank, wheel or fire that opens it somewhere near, and
                  the three yards in which a car waits on a siding with rails.
                  Worked out from the rails (RealmRails), once.

                  What of it is built of blocks, build() puts there
                  (RealmWorks.cpp, for RealmSites.cpp); what moves is drawn with
                  the train (MachineShapes).

                  No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <vector>

#include "RealmRails.h"

namespace Land
{
struct Grid;
}

namespace WorkPlaces
{
enum Work
{
    BROOK_SIGNAL, // a boom, and its lever in the signal cabin beside it
    SWING_BRIDGE, // a span that stands open; its crank is on the pier under it
    SEA_GATE,     // an iron gate; the wheel is in a valve house on the sea bed
    HARBOUR_BOX,  // two leaves; the levers are over the ruined station's tracks
    BEACON_GATE,  // a grating; it rises when the fire on a lone crag burns
    OBSTACLES,
    // What holds the car of each yard
    GLIMMER_CAR = OBSTACLES,
    HARBOUR_CAR,
    SPRINGS_CAR,
    WORKS
};
enum Yard
{
    GLIMMER_YARD,
    HARBOUR_YARD,
    SPRINGS_YARD,
    YARDS
};
using RealmRails::Point;

// Where the line is shut: at a control point of the ring.
struct Obstacle
{
    const char *name;
    int point;
    Point at;            // of the rails
    float wayX, wayZ;    // on along the line
    float before, after; // so far from there a train stops, coming that way or the other
};
const Obstacle &obstacle(int work); // < OBSTACLES
// Where a train that comes along the line (or, `back`, the other way) has its
// signal: beside the rails to its right.
Point signalAt(int work, bool back);

// Something for the hands: its foot, and which way one looks who works it
// (radians, 0 towards +x and on to +z).
struct Control
{
    Point at;
    float way;
};
const Control &control(int work); // < WORKS
const Control &pointsLever(int yard);
// What must be open before a train has room to stand clear of a yard's points;
// -1: nothing.
int gateBeyond(int yard);

// The span between two control points of the ring that stands open: on its
// pier, half as long as that.
struct Span
{
    int from, to;
    Point middle;
    float way, half;
};
const Span &span();
constexpr float kPierTop = 5.0f;

// A siding with rails on it: beside the platforms from one end of its yard to
// the other, leaving the ring at `from` and back on it at `to`.
struct Spur
{
    int station, from, to;
    std::vector<Point> points; // control points, as RealmRails::Line has them
    float side;                // of its straight part, from the main line
};
const Spur &spur(int yard);
constexpr float kStands = 66.0f;   // so far along from the platforms' middle its car waits
constexpr float kTurnout = 128.0f; // and so far each way it leaves the line
// The rails there, `along` from the platforms' middle.
Point onSpur(int yard, float along);
// Is it on the station's siding of that kind (its index among the station's)?
int spurOf(int station); // the yard; -1: none
bool besideSpur(int station, float along, float side, float &off);

// The top of the ground there, as the blocks have it.
float groundTop(float x, float z);
// Not a work: the last stretch before the first signal, where the woods keep
// back and whoever drives sees it (they grow in no column that build() touched).
constexpr int BROOK_LANE = WORKS;
// The blocks round one of the first WORKS (nothing at the cars'), or in the
// lane, in a grid that has the place; `old`: as the years have left it.
void build(Land::Grid &g, int work, bool old);
struct Extent
{
    float x, z;
    int half, up; // blocks; 0: nothing by itself
};
Extent extentOf(int work);
// When these places and their blocks were compiled, for the key of the saved
// far land.
const char *placesStamp();
const char *blocksStamp();

// The signal box of the harbour, over the station's tracks.
struct Box
{
    int x, z, floor;    // its middle block, the layer over its floor
    int towerX, towerZ; // the stairs
    int ground;         // the layer over the platforms
};
const Box &harbourBox();
// The crag with the fire: its middle and the layer over its top; and the fires
// from there down to the gate.
struct Crag
{
    int x, z, foot, floor;
};
const Crag &crag();
const std::vector<Point> &beacons();
} // namespace WorkPlaces
