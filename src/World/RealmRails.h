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
// The tube: round a line so far over its rails, dry inside the inner radius, with
// a shell of glass blocks and iron ribs from there to the outer one (by the
// blocks' middles), down to the deck.
constexpr float kTubeOver = 2.6f, kTubeInner = 7.5f, kTubeOuter = 9.9f;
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
    int town = 1;   // 1: right of the line's way, -1: left of it; its hall is there
    int tracks = 1; // side by side: the main line, and its sidings() (built of
                    // blocks, RealmSites.cpp; a train of the player's goes only
                    // where one has rails, WorkPlaces::spur())
};
const std::vector<Station> &stations();

// The grand stations' other tracks. A loop leaves the main line before the
// platforms and joins it again after them; the others end at buffer stops.
struct Siding
{
    int station; // stations()' index
    float side;  // of its middle from the main line's, to the right of its way
    float half;  // how far it goes each way from the platforms' middle
    bool loop;
};
const std::vector<Siding> &sidings();
// How far to the side it is at `along`; false: beyond its ends.
bool sidingAt(const Siding &siding, float along, float &side);

// A place by a station, along and across its line, which may bend: from the
// middle of the platforms, and to the right of the line's way.
struct Beside
{
    float along = 0.0f, side = 0.0f;
    float y = 0.0f; // of the rails there
};
constexpr float kBeside = 300.0f; // so far each way along it
bool besideStation(int station, float x, float z, Beside &out);
Point placeBeside(int station, float along, float side); // and back
// From the main line to the wall round its platforms and sidings on that side
// (the sign of `side`); to its platforms' far edge where it has no more than
// the one track.
float halfWidth(const Station &station, float side);
// Half the length of its platforms.
float halfLength(const Station &station);

// What the years left of it. INTACT is the old era's railway, whole.
// WEATHERED is what the journey finds: the main line broken where it crossed
// five waters and gorges, and the ways past them (the sea bed, the great
// mountain, the two outer coasts) overgrown, for the player to lay as they
// like. Nearly three fifths of it, and every station, still stands. Neither
// moves a rail of the lines above, so what the land makes room for is the same.
enum Network
{
    INTACT,
    WEATHERED
};
// The five, each the one way on to another part of the map.
enum Crossing
{
    BROOK_BRIDGE,   // Glimmer Town's, a single span: the first to be mended
    HARBOUR_BRIDGE, // half sunken, from the Sea Station to the harbour's shore
    FALLS_ARCH,     // over the gorge under the Great Fall
    CANYON_TRESTLE, // over the red canyon
    STRAIT_BRIDGE,  // to the tea country; a few of its piers still stand
    CROSSINGS
};
struct Gap
{
    const char *name;
    int region; // Realm::Region
    int line;
    int from, to;           // control points: the last with rails, the first with them again
    std::vector<int> piers; // control points between them where one still stands
    float length;           // of the rails that are gone
    float begins, ends;     // the same as Sample::along
};
const std::vector<Gap> &crossings(); // CROSSINGS of them, in that order
const std::vector<Gap> &overgrown();
// The gap a sample of the rails is in: a Crossing, CROSSINGS and up one of
// overgrown(), one more: the swing bridge, whose rails lie on no blocks in
// those days (WorkPlaces::span()); -1: its rails still lie.
int gapAt(const Sample &sample);
// The control points of a line at which there is an anchor, in order, and
// whether there are rails from one of them to the next.
std::vector<int> anchorsOf(int line, Network network);
bool railsBetween(int line, int from, int to, Network network);
// How much of all the rails there still is, 0 to 1.
float share(Network network);

constexpr float kHallLong = 47.0f, kHallWide = 22.0f;
// Is it dry at (x, y, z), below the sea? In the glass tube on its bed, where
// `network` has it, and in the hall of the Sunken Beach: to the very block
// (RealmLand.cpp, RealmSites.cpp build them so).
bool keepsSeaOut(float x, float y, float z, Network network);

const char *buildStamp();
} // namespace RealmRails
