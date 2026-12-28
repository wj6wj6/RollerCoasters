/************************************************************************
     File:        Isles.h

     Comment:     The large islands of Light the Archipelago round the Grand
                  Tour's own one: where in the sea each lies, its outline, how
                  high its ground is, and the places on it worth finding. Each
                  fills most of a Land::Grid, some 750 units across.

                  An island's own coordinates are those of its grid, whose
                  middle is not at 0, 0; what is told apart here as (u, v) is
                  measured from the middle of the island instead.
                  LandIsles.cpp and LandStorm.cpp build the blocks.

*************************************************************************/
#pragma once

namespace Isles
{

enum Which
{
    HOME, // the Grand Tour's island (WorldShape.h)
    STORM,
    FROST,
    EMBER,
    CANYON,
    ELDER,
    COUNT
};

// Where (0, 0) of an island's own coordinates lies in the sea, in whole
// blocks from the first; and its middle in its own.
float originX(int isle);
float originZ(int isle);
const float kMiddleX = 125.0f, kMiddleZ = -125.0f;

const char *nameOf(int isle);

// Distance from the shore, positive on land; how high the ground is before it
// is cut into blocks (what stands on it and what is dug into it aside); and
// how high the sea bed is round the island, 0 under it. In its own
// coordinates.
float inland(int isle, float x, float z);
float ground(int isle, float x, float z);
float bed(int isle, float x, float z);

// A place with a name, to be found by riding past it. Level ground of `flat`
// units round it, `level` high (none when flat is 0).
struct Site
{
    int isle;
    const char *name;
    float u, v;
    float level, flat;
    float top;   // how high above `level` its middle is, for its mark
    bool beacon; // the island's great lamp
};
enum SiteName
{
    LIGHTHOUSE,
    OLD_STATION,
    HAMLET,
    STONE_CIRCLE,
    LOCH,
    KEEP,
    FROST_SPIRE,
    FROZEN_LAKE,
    ICE_SPIKES,
    WOODCUTTERS,
    SUMMIT,
    FORGE,
    CRATER,
    HOT_SPRINGS,
    CAUSEWAY,
    ASH_WOOD,
    SUN_TOWER,
    GREAT_ARCH,
    HOODOOS,
    OLD_MINE,
    CANYON_CAMP,
    ELDER_TREE,
    CHERRY_VALLEY,
    MUSHROOMS,
    LOST_TEMPLE,
    FLOWER_FIELDS,
    SHIPWRECK,
    WHALE_BONES,
    SEA_ARCH,
    LONE_ISLET,
    SUNKEN_GATE,
    SITES
};
const Site &site(int which);
inline float siteX(int which)
{
    return site(which).u + kMiddleX;
}
inline float siteZ(int which)
{
    return site(which).v + kMiddleZ;
}

// The canyon's middle line: its v at u; and how far (u, v) is from it.
float canyonLine(float u);
float canyonAway(float u, float v);
// The volcano: its crater's rim and the lake of lava in it; how far a place
// is from the middle of the nearest river of lava (and how high that runs).
const float kCraterRadius = 46.0f, kLavaLake = 117.0f;
float lavaAway(float u, float v, float &surface);

const char *buildStamp();
} // namespace Isles
