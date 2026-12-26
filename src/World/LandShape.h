/************************************************************************
     File:        LandShape.h

     Comment:     The lie of the island's land: where the mountains, the volcano,
                  the crags, the canyon, the rivers, the village and the ponds
                  are, and how high the ground stands at any point (siteAt()).

*************************************************************************/
#pragma once

#include <vector>

namespace Land
{

// The mountains, the volcano, the crags, the canyon and the lava rivers are
// given in the units of the first layout (WorldShape.h): siteAt() looks
// them up at the world position divided by kScale, and lifts the heights.
const float kAlpineX = -56.0f, kAlpineZ = 24.0f, kAlpineRadius = 56.0f, kAlpineHeight = 112.0f;
const float kVolcanoX = 58.0f, kVolcanoZ = 58.0f, kVolcanoRadius = 44.0f, kVolcanoHeight = 66.0f;
const float kCraterRadius = 9.5f;
const int kLavaLakeTop = 28; // the lava lake fills the crater up to this layer (y = 72.5)

// Lava rivers from the lava lake to the shore: each starts in the crater and
// cuts a notch through its rim at the lake's level (traceLava()).
const float kLavaSouth[] = {58.0f, 61.0f, 58.0f, 67.5f, 61.0f, 80.0f, 57.0f, 92.0f, 58.0f, 103.0f};
const float kLavaEast[] = {61.0f, 58.0f, 67.5f, 58.0f, 82.0f, 63.0f, 93.0f, 57.0f, 103.0f, 58.0f};
const int kLavaPoints = static_cast<int>(sizeof(kLavaSouth) / sizeof(kLavaSouth[0]) / 2);

// The rest is in world units and blocks.
// The waterfall on the north side of the snow mountain, where no track runs:
// the blocks of the lip (x from kFallX0 to kFallX1, z = kFallLipZ), the
// height it falls and the river from its pool to the north shore (x, z,
// in the first layout's units).
const int kFallX0 = -52, kFallX1 = -44, kFallLipZ = 61;
const int kFallDrop = 14;
const float kRiver[] = {-47.0f, 80.0f, -51.0f, 90.0f, -48.0f, 101.0f};

// The village green in the north west, the meadow ponds and the island
// that floats above the first one.
const float kVillageX = -160.0f, kVillageZ = -165.0f, kVillageRadius = 55.0f;
const int kVillageTop = 2; // the green's top layer (y = 7.5)
const float kPondX = 127.5f, kPondZ = -90.0f, kPondRadius = 11.0f;
const int kFloatX = 41, kFloatZ = -37, kFloatTop = 38; // blocks; top at y = 97.5

// A line of the first layout (x, z pairs), in world units.
std::vector<float> scaledLine(const float *points, int count);

struct Site
{
    float height;
    int biome;
};

// What the shore at (x, z) of the first layout is like, so the coast is not
// one thin strip of sand all round: rocky (0..1) where the land rises
// straight out of the sea in rock, dunes (0..1) where a wider beach rolls
// in low hills of sand, and a plain beach between them.
void shoreKind(float x, float z, float &rocky, float &dunes);

// The land at world position (x, z): the first layout scaled up, with finer
// knolls and hollows on the meadows, mountains and crags that the first
// layout was too small to hold (the badlands keep their level steps, the
// volcano its smooth cone).
Site siteAt(float x, float z);

} // namespace Land
