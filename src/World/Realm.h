/************************************************************************
     File:        Realm.h

     Comment:     The map of Light the Archipelago (ADR 0045): seven regions
                  in one sea, 6,400 units across, and the places in them worth
                  finding. How high the ground is anywhere, what it is made of
                  and where water stands on it is worked out from the place
                  alone (shape()), so any part of the map can be made by
                  itself and in any order. RealmLand turns it into blocks,
                  RealmSites.cpp builds what people left on it, RealmRails
                  says where the old railway ran.

                  x grows to the east, z to the south; the sea is at y = -1.
                  No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <cstdint>
#include <vector>

namespace Realm
{
constexpr float kHalf = 3200.0f; // the map: from -kHalf to kHalf, x and z

// The same map twice. Past: full of people, its towns dense, its stations
// halls of glass with trains in every siding. Ruined: the same places,
// centuries after the last of them left. The lie of the land and the old
// railway's lines are alike in both; what stands on them (RealmSites.cpp) and
// what has grown there (RealmLand) is not. EraLayer says which it is.
enum class WorldEra : unsigned char
{
    Past,
    Ruined
};

enum Region
{
    GLIMMER, // the town in the middle, its canal and its fields
    HARBOUR, // the fishing port, its islets and the station out at sea
    RIDGE,   // the hot springs on the misty mountain
    CANYON,  // the red mining country
    TEA,     // terraces and bamboo over the strait
    SUNKEN,  // the beach that went under, and what stood on it
    PEAK,    // the great mountain over the clouds
    REGIONS
};
const char *nameOf(int region);
// About its middle, for its name on the map.
void middleOf(int region, float &x, float &z);

// Distance from the nearest shore, positive on land; near the coast in units,
// further out only how much it is.
float inland(float x, float z);
// The region there, its waters too where they are its own; -1: open sea.
int regionAt(float x, float z);
// The same, on its land only.
int landAt(float x, float z);

// What the ground is, for its blocks and what grows on it.
enum class Ground : unsigned char
{
    Seabed,
    Reef, // coral and kelp
    Beach,
    Pebbles,
    Meadow,
    Wood,   // meadow with trees
    Cherry, // under cherry trees
    Wheat,
    Highland, // spruces; snow the higher the more
    Scree,
    Mesa,
    Ash,
    Lava,
    Terrace, // tea, in steps
    Paddy,   // the same under water
    Bamboo,
    Flowers,
    Bank, // beside a river
    KINDS
};
struct Column
{
    float height = -220.0f; // of the ground
    float water = kNoWater; // the surface of a river or a lake over it
    float bank = 1.0e6f;    // how far it is to a river
    Ground kind = Ground::Seabed;
    unsigned char region = 255; // 255: the sea's
    static constexpr float kNoWater = -1.0e6f;
};
// `near`: the samples of the old railway round there (RealmRails), which the
// ground makes room for.
Column shape(float x, float z, const std::vector<int> &rails);

// The great mountain: its middle, and how far from it its side is `y` high.
constexpr float kPeakX = 0.0f, kPeakZ = -2480.0f;
float peakRadius(float y);
// The red canyon's middle line, its z at x.
float canyonLine(float x);
// The volcano south of it.
constexpr float kFireX = 780.0f, kFireZ = 2440.0f, kCrater = 46.0f, kLavaLake = 262.0f;

// A place with a name. Level ground of `flat` units round it, `level` high
// (none when flat is 0: `level` is then only a guess at the ground).
struct Site
{
    int region;
    const char *name;
    float x, z;
    float level, flat;
    float top;     // how high above `level` its mark is
    bool beacon;   // the region's great lamp
    bool friendly; // someone there gets on
    float keep;    // no trees this near
};
enum SiteName
{
    CLOCK_TOWER,
    MILL_HILL,
    WHEAT_FIELDS,
    RIVER_MILL,
    CHERRY_CANAL,
    BEACON_HILL,
    BROKEN_KEEP,

    HARBOUR_LIGHT,
    TIDE_TOWN,
    FISH_PIERS,
    SEA_PLATFORM,
    SHIPWRECK,
    WHALE_BONES,
    SEA_ARCH,
    LONE_TREE,

    FIRE_PAGODA,
    SPRINGS_TOWN,
    WOODCUTTERS,
    GREAT_FALL,
    WATER_WHEEL,
    FROZEN_LAKE,
    STONE_CIRCLE,

    FORGE,
    MINE_TOWN,
    RAIL_WORKS,
    GREAT_ARCH,
    STONE_CROWD,
    OLD_MINE,
    CANYON_CAMP,
    FIRE_MOUNTAIN,
    PAINTED_SPRINGS,

    TEA_PAGODA,
    TEA_TOWN,
    BAMBOO_HOUSES,
    PADDY_FIELDS,
    BALLOON_VALLEY,
    LOST_TEMPLE,
    MUSHROOMS,
    ELDER_TREE,

    DROWNED_LIGHT,
    DROWNED_GATE,

    OBSERVATORY,
    FOOT_HUTS,
    CLOUD_CAMP,
    ICE_TEETH,
    SITES
};
const Site &site(int which);

const char *buildStamp();
} // namespace Realm
