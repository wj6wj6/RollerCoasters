/************************************************************************
     File:        RealmRails.h

     Comment:     The old era's railway of Light the Archipelago, as it was
                  when it still joined all seven regions (Realm.h): a ring
                  round the map, a line straight over the eastern strait, one
                  up the great mountain to the observatory and one through a
                  tunnel under the sea. Its control points are worked out here
                  once; the land makes room for them (RealmShape.cpp), what
                  carries them is built of blocks (RealmLand.cpp), and
                  JourneyMap makes them the first rails of the player's net.

                  No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <vector>

namespace RealmRails
{
struct Point
{
    float x, y, z;
};
// What carries a stretch where the ground is far below it.
enum Carrier
{
    STONE,  // piers and arches
    TIMBER, // dark posts and cross beams
    GLASS,  // a tube on the sea bed
};
// A line: a B-spline of control points about ten units apart, as
// RailNetwork::Rails has them. Its rails run from the second to the last but
// one. A closed one's last three are its first three again.
struct Line
{
    const char *name;
    bool closed = false;
    std::vector<Point> points;
    std::vector<unsigned char> carriers; // of each point
    // Control points at which another line leaves or a station stands, or an
    // anchor is wanted for another reason, in order; the first and the last
    // that can have one among them.
    std::vector<int> anchors;
};
enum Lines
{
    RING,
    STRAIT,
    SUMMIT,
    SUNKEN,
    // The third side of the triangle at each place where one of those leaves
    // the ring, so a train may go either way whichever it comes from.
    LEGS,
    LINES = LEGS + 5
};
const std::vector<Line> &lines();

// Where a line begins or ends on another: its anchor (Line::anchors' index
// there), or -1: at a buffer stop of its own.
struct Join
{
    int line = -1, point = -1; // that line's control point
};
// (A leg's ends are not among the anchors of the lines it joins.)
Join joinOf(int line, bool end);

// The curve at control point `i` (where an anchor can be).
Point at(const Line &line, int i);

// Samples of all the lines, 2.5 units apart.
struct Sample
{
    float x, y, z;
    float wayX, wayZ; // along it, over the ground
    float along;      // from the line's beginning
    unsigned char line, carrier;
};
const std::vector<Sample> &samples();
// Those within kNear units of the square of the map (its corner and side),
// as indices.
constexpr float kNear = 46.0f;
void samplesNear(float x, float z, float side, std::vector<int> &out);

// The stations, the old era's: on their line, at a control point.
struct Station
{
    const char *name;
    int line, point;
    bool alongX; // its tracks run along x, else along z
    int region;
};
const std::vector<Station> &stations();

const char *buildStamp();
} // namespace RealmRails
