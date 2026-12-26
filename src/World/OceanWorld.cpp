/************************************************************************
     File:        OceanWorld.cpp

     Comment:     Voxel sea floor, scenery and lighting for the underwater
                  ride. See OceanWorld.h.

*************************************************************************/

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <math.h>
#include <stdlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "OceanWorld.h"
#include "TourShow.h"

#include "CellQueue.h"
#include "Frustum.h"

#include "LandTextures.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "WorldSave.h"
#include "TrainModel.h"
#include "WorldShape.h"
#include "PixelArt.h"
#include "TexturePack.h"

namespace
{

using PixelArt::hash;
using PixelArt::Image;
using PixelArt::set;

const int S = PixelArt::kSize;

// ---------------------------------------------------------------------
// World layout
// ---------------------------------------------------------------------
const float kBlock = 5.0f;
const float kWaterLevel = -1.0f;
// The ride circles the island at kScale times its first distance
// (WorldShape.h); the layout below is given in the first units where noted.
const float kScale = WorldShape::kScale;
const int kHalf = 136; // blocks each side of the origin: +-680 units
const int kSizeXZ = 2 * kHalf;
const int kMinY = -10; // block layer j spans y = 5j .. 5j + 5
const int kMaxY = 10;  // the islet's hills rise to y = 55
const int kSizeY = kMaxY - kMinY + 1;
const int kDeepestTop = -9; // top layer of the deep sea bed (y = -40)

// Nothing that grows or is built on the sea bed reaches above this layer
// (y = -15), so the dolphins and the turtles can roam above it.
const int kSceneryTop = -4;

// Room kept free around the ride. Blocks are carved out of a tube around it;
// plants keep out of a slightly different one because they are thinner but
// sway. OceanWorld::rideObstructions() checks both against the real track.
const float kCarveRadius = 8.5f;
const float kCarveBelow = 3.0f;
const float kCarveAbove = 10.0f;
const float kPlantRadius = 8.0f;
const float kPlantBelow = 1.0f;
const float kPlantAbove = 9.0f;

enum Block
{
    AIR = 0,
    ISLAND, // under the island: solid but drawn by LandWorld
    SAND,
    STONE,
    CAVE_ROCK,
    BRICK,
    PILLAR,
    PLANKS,
    LOG,
    CORAL_PINK,
    CORAL_ORANGE,
    CORAL_VIOLET,
    CORAL_YELLOW,
    CORAL_RED,
    CRYSTAL,
    LANTERN, // a sea lantern: the lamps under water
    GOLD,
    PRISMARINE, // the ring gates, as an ocean monument's
    DARK_PRISMARINE,
    GRASS,     // on the islet above the sea
    GRASS_TOP, // only its top face's texture, never a block
    BLOCK_COUNT
};

enum Plant
{
    NO_PLANT = 0,
    SEAGRASS,
    KELP,
    FAN_CORAL,
    FAN_CORAL_GOLD,
    FAN_CORAL_VIOLET,
    TUBE_CORAL,
    ANEMONE,
    GLOW_BUD,
    CRYSTAL_SPIKE,
    PLANT_COUNT
};

// Texture slots: one per block (index = Block) then one per plant.
int plantTexture(int plant)
{
    return BLOCK_COUNT + plant;
}
const int kTextureCount = BLOCK_COUNT + PLANT_COUNT;

// What each texture slot is made of, for the light shader (Materials.h).
const std::vector<float> &oceanMaterials()
{
    static const std::vector<float> tags = [] {
        using namespace Materials;
        std::vector<float> t(kTextureCount, 0.0f);
        t[GOLD] = tag(Gold);
        t[CRYSTAL] = tag(Gem);
        t[LANTERN] = tag(Glass);
        t[PRISMARINE] = tag(Prismarine);
        t[DARK_PRISMARINE] = tag(Prismarine);
        t[static_cast<size_t>(plantTexture(CRYSTAL_SPIKE))] = tag(Gem);
        return t;
    }();
    return tags;
}

bool isCoral(int block)
{
    return block >= CORAL_PINK && block <= CORAL_RED;
}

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
float trackPoint(int i, int k)
{
    const float v = kDemoTrack[((i % kDemoCount) + kDemoCount) % kDemoCount][k];
    return k == 1 ? WorldShape::lifted(v) : WorldShape::scaled(v);
}
const int kLandStart = 24; // the control point where the ride comes back ashore

// Control points the scenery is placed around.
const int kReefArchPoint = 5;
const int kArchPoint = 9;
const float kDiveGates[3] = {2.0f, 2.4f, 2.8f};
const float kPortalGate = 15.55f;
const float kExitGates[3] = {20.55f, 21.0f, 21.45f};

// ---------------------------------------------------------------------
// Pixel art. The blocks share the island's 32 x 32 textures (LandTextures);
// the plants are 16 x 16 and drawn here, texel by texel.
// ---------------------------------------------------------------------
int shadeOf(int x, int y, unsigned int seed, int range)
{
    return static_cast<int>(hash(x, y, seed) % static_cast<unsigned int>(2 * range + 1)) - range;
}

// Line of texels, for the plant shapes.
void line(Image &p, int x0, int y0, int x1, int y1, int r, int g, int b)
{
    const int steps = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0);
    for (int i = 0; i <= steps; ++i)
    {
        const float t = steps == 0 ? 0.0f : static_cast<float>(i) / static_cast<float>(steps);
        const int x = x0 + static_cast<int>(floorf(static_cast<float>(x1 - x0) * t + 0.5f));
        const int y = y0 + static_cast<int>(floorf(static_cast<float>(y1 - y0) * t + 0.5f));
        set(p, x, y, r, g, b);
    }
}

Image makeSeagrass()
{
    Image p = PixelArt::blank();
    for (int k = 0; k < 5; ++k)
    {
        const int x0 = 1 + k * 3 + static_cast<int>(hash(k, 0, 101u) % 2u);
        const int height = 7 + static_cast<int>(hash(k, 1, 101u) % 8u);
        for (int i = 0; i < height; ++i)
        {
            const int y = S - 1 - i;
            const int x = x0 + ((i / 4) % 2 == 0 ? 0 : (k % 2 == 0 ? 1 : -1));
            const int s = shadeOf(x, y, 102u, 10);
            if (i >= height - 2)
                set(p, x, y, 120 + s, 196 + s, 110 + s); // lighter tip
            else
                set(p, x, y, 62 + s, 146 + s, 78 + s);
        }
    }
    return p;
}

Image makeKelp()
{
    // Tiles vertically: the stalk runs the full height, leaves alternate.
    Image p = PixelArt::blank();
    for (int y = 0; y < S; ++y)
    {
        const int s = shadeOf(7, y, 111u, 6);
        set(p, 7, y, 84 + s, 116 + s, 44 + s);
        set(p, 8, y, 96 + s, 128 + s, 50 + s);
    }
    for (int k = 0; k < 4; ++k)
    {
        const bool right = k % 2 == 0;
        const int y = k * 4;
        for (int i = 0; i < 4; ++i)
        {
            const int x = right ? 9 + i : 6 - i;
            const int s = shadeOf(x, y, 112u, 8);
            set(p, x, y + (i > 1 ? 1 : 0), 112 + s, 156 + s, 62 + s);
            set(p, x, y + 1 + (i > 1 ? 1 : 0), 98 + s, 140 + s, 54 + s);
        }
    }
    return p;
}

Image makeFanCoral(int r, int g, int b)
{
    Image p = PixelArt::blank();
    for (int k = 0; k < 7; ++k)
    {
        const float a = (-55.0f + 18.0f * static_cast<float>(k)) * 3.14159265f / 180.0f;
        const int x1 = 8 + static_cast<int>(floorf(sinf(a) * 7.0f + 0.5f));
        const int y1 = 15 - static_cast<int>(floorf(cosf(a) * 13.0f + 0.5f));
        line(p, 8, 15, x1, y1, r, g, b);
        set(p, x1, y1, r + 60, g + 70, b + 60); // tip
        // A side twig half way up.
        const int xm = (8 + x1) / 2;
        const int ym = (15 + y1) / 2;
        line(p, xm, ym, xm + (k < 3 ? -2 : 2), ym - 2, r + 16, g + 24, b + 20);
    }
    return p;
}

Image makeTubeCoral()
{
    Image p = PixelArt::blank();
    const int xs[4] = {1, 5, 9, 12};
    for (int k = 0; k < 4; ++k)
    {
        const int height = 7 + static_cast<int>(hash(k, 0, 121u) % 7u);
        for (int i = 0; i < height; ++i)
        {
            const int y = S - 1 - i;
            for (int dx = 0; dx < 3; ++dx)
            {
                const int s = shadeOf(xs[k] + dx, y, 122u, 8);
                if (i >= height - 2)
                    set(p, xs[k] + dx, y, 150, 210, 255); // pale rim
                else if (dx == 1 && i >= height - 4)
                    set(p, xs[k] + dx, y, 20, 40, 90); // dark opening
                else
                    set(p, xs[k] + dx, y, 52 + s, 108 + s, 214 + s);
            }
        }
    }
    return p;
}

Image makeCrystalSpike()
{
    Image p = PixelArt::blank();
    const int centers[3] = {8, 4, 12};
    const int heights[3] = {15, 9, 11};
    const int widths[3] = {3, 2, 2};
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < heights[k]; ++i)
        {
            const int y = S - 1 - i;
            const int w = widths[k] * (heights[k] - i) / heights[k];
            for (int dx = -w; dx <= w; ++dx)
            {
                const bool edge = dx == -w || dx == w;
                if (edge)
                    set(p, centers[k] + dx, y, 200, 250, 255);
                else
                    set(p, centers[k] + dx, y, 80, 210, 240);
            }
        }
    return p;
}

// A short stalk with a ring of pale tentacles.
Image makeAnemone()
{
    Image p = PixelArt::blank();
    for (int y = 11; y < S; ++y)
        for (int x = 5; x <= 10; ++x)
        {
            const int s = shadeOf(x, y, 181u, 8);
            set(p, x, y, 208 + s, 84 + s, 122 + s);
        }
    for (int k = 0; k < 8; ++k)
    {
        const int x0 = 4 + k;
        const int lean = k < 4 ? k - 4 : k - 3;
        const int height = 6 + static_cast<int>(hash(k, 0, 182u) % 4u);
        const int x1 = x0 + lean;
        const int y1 = 11 - height;
        line(p, x0, 11, x1, y1, 250, 150, 176);
        set(p, x1, y1, 255, 236, 200); // glowing tip
    }
    return p;
}

// A sea pickle's skin, laid out as a block game lays it out so a texture
// pack's sea_pickle fits the same model: the top of a pickle at columns
// 4-7 and the bottom at 8-11 of rows 1-4, the glowing sprouts at columns
// 0-3 and 12-15 of rows 0-4, and the sides in a band from row 5 down, four
// columns to a side.
Image makeGlowBud()
{
    Image p = PixelArt::blank();
    for (int y = 5; y < S; ++y)
        for (int x = 0; x < S; ++x)
        {
            const bool spot = hash(x, y, 431u) % 7u == 0u;
            const bool rim = x % 4 == 0 || x % 4 == 3;
            const int shade = y == 5 ? 30 : (spot ? -26 : (rim ? -12 : 0));
            set(p, x, y, 96 + shade, 132 + shade, 52 + shade / 2);
        }
    for (int y = 1; y < 5; ++y)
        for (int x = 0; x < 4; ++x)
        {
            const bool edge = x == 0 || x == 3 || y == 1 || y == 4;
            set(p, 4 + x, y, edge ? 104 : 140, edge ? 142 : 176, edge ? 58 : 82); // top
            set(p, 8 + x, y, 70, 98, 40);                                         // bottom
        }
    const int sprout[2][5] = {{1, 2, 1, 2, 1}, {2, 1, 2, 1, 2}};
    for (int k = 0; k < 2; ++k)
        for (int y = 0; y < 5; ++y)
        {
            const int x = (k == 0 ? 0 : 12) + sprout[k][y];
            set(p, x, y, 236, 250, 196);
            if (y < 2)
                set(p, x + (k == 0 ? 1 : -1), y, 200, 240, 150);
        }
    return p;
}

// ---------------------------------------------------------------------
// Noise and splines (CPU side)
// ---------------------------------------------------------------------
float lattice(int x, int z, unsigned int seed)
{
    return static_cast<float>(hash(x, z, seed) & 0xffffu) / 65535.0f;
}

float valueNoise(float x, float z, unsigned int seed)
{
    const float fx = floorf(x);
    const float fz = floorf(z);
    const int ix = static_cast<int>(fx);
    const int iz = static_cast<int>(fz);
    float tx = x - fx;
    float tz = z - fz;
    tx = tx * tx * (3.0f - 2.0f * tx);
    tz = tz * tz * (3.0f - 2.0f * tz);
    const float a =
        lattice(ix, iz, seed) + (lattice(ix + 1, iz, seed) - lattice(ix, iz, seed)) * tx;
    const float b = lattice(ix, iz + 1, seed) +
                    (lattice(ix + 1, iz + 1, seed) - lattice(ix, iz + 1, seed)) * tx;
    return a + (b - a) * tz;
}

// Same curves as CTrack (Track.cpp): 1 linear, 2 cardinal, 3 B-spline.
float splineComponent(float p0, float p1, float p2, float p3, float t, int type)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    if (type == 1)
        return p1 + (p2 - p1) * t;
    if (type == 2)
        return 0.5f * (2.0f * p1 + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                       (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
    return ((1.0f - 3.0f * t + 3.0f * t2 - t3) * p0 + (4.0f - 6.0f * t2 + 3.0f * t3) * p1 +
            (1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3) * p2 + t3 * p3) /
           6.0f;
}

// ---------------------------------------------------------------------
// The voxel grid
// ---------------------------------------------------------------------
struct Grid
{
    std::vector<unsigned char> block;
    std::vector<unsigned char> plant;
    std::vector<unsigned char> sky;  // 0..15
    std::vector<unsigned char> glow; // 0..14: cool light of crystals and lamps
    std::vector<unsigned char> warm; // 0..14: the sea pickles' light (its own layer; shaded cool)

    Grid()
        : block(static_cast<size_t>(kSizeXZ * kSizeY * kSizeXZ), AIR),
          plant(block.size(), NO_PLANT), sky(block.size(), 0), glow(block.size(), 0),
          warm(block.size(), 0)
    {
    }

    static bool inside(int bx, int j, int bz)
    {
        return bx >= -kHalf && bx < kHalf && bz >= -kHalf && bz < kHalf && j >= kMinY && j <= kMaxY;
    }
    static size_t index(int bx, int j, int bz)
    {
        return (static_cast<size_t>(bx + kHalf) * kSizeY + static_cast<size_t>(j - kMinY)) *
                   kSizeXZ +
               static_cast<size_t>(bz + kHalf);
    }
    int get(int bx, int j, int bz) const
    {
        if (!inside(bx, j, bz))
            return (j <= kDeepestTop) ? STONE : AIR;
        return block[index(bx, j, bz)];
    }
    void put(int bx, int j, int bz, int b)
    {
        if (inside(bx, j, bz))
            block[index(bx, j, bz)] = static_cast<unsigned char>(b);
    }
    bool solid(int bx, int j, int bz) const
    {
        return get(bx, j, bz) != AIR;
    }
    int skyAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? sky[index(bx, j, bz)] : 15;
    }
    int glowAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? glow[index(bx, j, bz)] : 0;
    }
    int warmAt(int bx, int j, int bz) const
    {
        return inside(bx, j, bz) ? warm[index(bx, j, bz)] : 0;
    }
    // Highest solid layer of a column, or kMinY - 1.
    int top(int bx, int bz) const
    {
        for (int j = kMaxY; j >= kMinY; --j)
            if (solid(bx, j, bz))
                return j;
        return kMinY - 1;
    }
};

float centerOf(int b)
{
    return (static_cast<float>(b) + 0.5f) * kBlock;
}

int blockOf(float v)
{
    return static_cast<int>(floorf(v / kBlock));
}

// Position on the demo ride at parameter u (one unit per control point).
void ridePoint(float u, int type, float out[3])
{
    const float whole = floorf(u);
    const int seg = static_cast<int>(whole);
    const float t = u - whole;
    for (int k = 0; k < 3; ++k)
        out[k] = splineComponent(trackPoint(seg - 1, k), trackPoint(seg, k), trackPoint(seg + 1, k),
                                 trackPoint(seg + 2, k), t, type);
}

// Closely spaced points along the ride for all three spline types: x, y, z.
std::vector<float> sampleRide()
{
    const int steps = 160;
    std::vector<float> xyz;
    xyz.reserve(static_cast<size_t>(3 * kDemoCount * steps * 3));
    for (int type = 1; type <= 3; ++type)
        for (int i = 0; i < kDemoCount * steps; ++i)
        {
            float q[3];
            ridePoint(static_cast<float>(i) / static_cast<float>(steps), type, q);
            xyz.push_back(q[0]);
            xyz.push_back(q[1]);
            xyz.push_back(q[2]);
        }
    return xyz;
}

// Direction of travel (unit, cardinal spline) and the horizontal direction
// to the left of it.
void rideFrame(float u, float forward[3], float left[3])
{
    float a[3], b[3];
    ridePoint(u - 0.05f, 2, a);
    ridePoint(u + 0.05f, 2, b);
    float length = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        forward[k] = b[k] - a[k];
        length += forward[k] * forward[k];
    }
    length = sqrtf(length);
    for (int k = 0; k < 3; ++k)
        forward[k] /= length;
    const float flat = sqrtf(forward[0] * forward[0] + forward[2] * forward[2]);
    left[0] = forward[2] / flat;
    left[1] = 0.0f;
    left[2] = -forward[0] / flat;
}

// For every column of the grid: the lowest and highest the ride passes
// within reach of it. Plants stay out of that band.
struct Clearance
{
    std::vector<float> low, high;

    Clearance()
        : low(static_cast<size_t>(kSizeXZ * kSizeXZ), 1.0e9f),
          high(static_cast<size_t>(kSizeXZ * kSizeXZ), -1.0e9f)
    {
    }
    static size_t at(int bx, int bz)
    {
        return static_cast<size_t>(bx + kHalf) * kSizeXZ + static_cast<size_t>(bz + kHalf);
    }
    void add(const std::vector<float> &ride)
    {
        for (size_t i = 0; i + 2 < ride.size(); i += 3)
        {
            const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
            for (int bx = blockOf(x - kPlantRadius); bx <= blockOf(x + kPlantRadius); ++bx)
                for (int bz = blockOf(z - kPlantRadius); bz <= blockOf(z + kPlantRadius); ++bz)
                {
                    if (bx < -kHalf || bx >= kHalf || bz < -kHalf || bz >= kHalf)
                        continue;
                    const float dx = centerOf(bx) - x;
                    const float dz = centerOf(bz) - z;
                    if (dx * dx + dz * dz > kPlantRadius * kPlantRadius)
                        continue;
                    const size_t c = at(bx, bz);
                    low[c] = fminf(low[c], y);
                    high[c] = fmaxf(high[c], y);
                }
        }
    }
    // Would a plant in this cell reach into the room the train needs?
    bool blocks(int bx, int j, int bz) const
    {
        if (bx < -kHalf || bx >= kHalf || bz < -kHalf || bz >= kHalf)
            return false;
        const size_t c = at(bx, bz);
        const float bottom = static_cast<float>(j) * kBlock;
        return bottom + kBlock > low[c] - kPlantBelow && bottom < high[c] + kPlantAbove;
    }
};

// The ruins, the wreck and the glow squid over them need level ground: no outcrops here.
bool keptFlat(float cx, float cz)
{
    cx /= kScale; // the first layout's units
    cz /= kScale;
    return cx > -150.0f && cx < 100.0f && cz > 150.0f && cz < 285.0f;
}

// Where the shallow reef west of the island is, towards the sunset: coral on
// the terraces one block under the surface layer, which shows through the
// water from the shore and the ride. Its outline wanders with noise.
bool onShelf(float cx, float cz)
{
    cx /= kScale; // the first layout's units
    cz /= kScale;
    const float ex = (cx + 130.0f) / 28.0f;
    const float ez = (cz - 25.0f) / 96.0f;
    const float wobble = (valueNoise(cx * 0.05f, cz * 0.05f, 37u) - 0.5f) * 0.7f;
    return ex * ex + ez * ez < 1.0f + wobble && cx < -108.0f;
}

bool inReef(float cx, float cz)
{
    if (onShelf(cx, cz))
        return true;
    cx /= kScale; // the first layout's units
    cz /= kScale;
    return (cx > 112.0f && cx < 262.0f && cz > -72.0f && cz < 62.0f) ||
           (cx > -215.0f && cx < -105.0f && cz > -190.0f && cz < -92.0f);
}

// The top layer of the terraced sea bed at a column centre, `edge` units out
// from the island's edge (before outcrops, the islet and the carving).
int seaBedTop(float cx, float cz, float edge)
{
    cx /= kScale; // the first layout's units
    cz /= kScale;
    edge /= kScale;
    float depth =
        1.0f + (edge - 6.0f) / 11.0f + (valueNoise(cx * 0.025f, cz * 0.025f, 7u) - 0.5f) * 2.5f;
    depth = fmaxf(1.0f, fminf(8.0f, depth));
    // (The shallow reef has no shelf of its own: it grows where the terraces
    // are high enough. A shelf raised here asked onShelf() with the first
    // layout's units, which it divides by kScale again, and stood as a wall
    // of sand along the grid's west edge, a pale line on the sea from high up.)
    return -static_cast<int>(floorf(depth + 0.5f)) - 1;
}

// How many blocks (0 to 2) under the scenery limit something tall stops
// here: changing slowly from place to place, with a block's jitter now and
// then, so the tops of what reaches the limit roll up and down instead of
// ending in one flat plane.
int underLimit(int bx, int bz, unsigned int seed)
{
    const float n = valueNoise(centerOf(bx) * 0.07f, centerOf(bz) * 0.07f, seed);
    return (std::min)(2,
                      static_cast<int>(n * 2.6f) + static_cast<int>(hash(bx, bz, seed) % 5u == 0));
}

// Sand and stone terraces that step down away from the island, rocky
// outcrops on the deep bed, and the rocky islet (its tunnel is carved later).
void buildTerrain(Grid &g)
{
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx);
            const float cz = centerOf(bz);
            const float edge = -WorldShape::inland(cx, cz);
            if (edge < 0.0f)
            {
                for (int j = kMinY; j <= -2; ++j)
                    g.put(bx, j, bz, SAND);
                g.put(bx, -1, bz, ISLAND);
                continue;
            }
            int top = seaBedTop(cx, cz, edge);

            // The islet: a rough dome west of the island that breaks the surface.
            const float ex = (cx / kScale + 205.0f) / 58.0f;
            const float ez = (cz / kScale - 25.0f) / 118.0f;
            const float e2 = ex * ex + ez * ez;
            bool islet = false;
            if (e2 < 1.0f)
            {
                // a dome with hills and hollows on it, not a flat table
                const float hills = valueNoise(cx * 0.012f, cz * 0.012f, 12u) * 0.65f +
                                    valueNoise(cx * 0.03f, cz * 0.03f, 14u) * 0.35f;
                const float h = WorldShape::lifted(
                    -40.0f + (1.0f - e2) * 50.0f +
                    (valueNoise(cx * 0.06f / kScale, cz * 0.06f / kScale, 9u) - 0.5f) * 14.0f +
                    (hills - 0.45f) * (16.0f + 22.0f * (1.0f - e2)) +
                    (valueNoise(cx * 0.08f, cz * 0.08f, 10u) - 0.5f) * 4.0f);
                const int hillTop = blockOf(h);
                if (hillTop > top)
                {
                    top = hillTop > kMaxY ? kMaxY : hillTop;
                    islet = true;
                }
            }

            // On the reefs the bed is sand down through the terraces'
            // steps, with no grey gravel, so the coral grows out of sand as
            // on a block game's warm ocean floor, not out of grey stone (the
            // steps' sides were dark rock under two blocks of sand)
            const bool reef = inReef(cx, cz);
            const bool gravel = !reef && valueNoise(cx * 0.04f, cz * 0.04f, 13u) > 0.64f;
            for (int j = kMinY; j <= top; ++j)
            {
                int b = CAVE_ROCK;
                if (islet)
                {
                    // mostly sand: all of it near and above the sea, with
                    // grass on the higher tops (all of them: one top in
                    // seven left as sand speckled the grass); rock only
                    // deep under water, so no dark stone shows at or above
                    // the waterline
                    b = (j >= -3) ? SAND : CAVE_ROCK;
                    if (j == top && top >= 2)
                        b = GRASS;
                }
                else if (j == top)
                    b = gravel ? STONE : SAND;
                else if (j == top - 1 || (reef && j >= top - 5))
                    b = SAND;
                g.put(bx, j, bz, b);
            }
            if (islet)
                continue;

            // Outcrops and low mesas: something to see in the distance and
            // for the ride to cut through.
            const float rock = valueNoise(cx * 0.021f / kScale, cz * 0.021f / kScale, 23u) * 0.7f +
                               valueNoise(cx * 0.07f / kScale, cz * 0.07f / kScale, 29u) * 0.3f;
            if (edge > 50.0f * kScale && rock > 0.62f && !keptFlat(cx, cz))
            {
                int extra = 1 + static_cast<int>((rock - 0.62f) * 30.0f);
                // Under the limit, lower in places (underLimit()), so a tall
                // outcrop is not cut off into a flat table at one height.
                const int cap = kSceneryTop - 1 - underLimit(bx, bz, 26u);
                if (top + extra > cap)
                    extra = cap - top;
                for (int k = 1; k <= extra; ++k)
                    g.put(bx, top + k, bz,
                          (k == extra || hash(bx + k, bz, 24u) % 3u == 0) ? STONE : CAVE_ROCK);
            }
            else if (hash(bx, bz, 15u) % 53u == 0 && top < -3)
                // a lone boulder; on the reefs a lone coral block instead
                g.put(bx, top + 1, bz,
                      reef ? CORAL_PINK + static_cast<int>(hash(bx, bz, 16u) % 5u) : STONE);
        }
}

// A rough rock rising from the sea bed to about topY, radiusA long in the
// direction of angle and radiusB across it.
void rockBlob(Grid &g, float cx, float cz, float radiusA, float radiusB, float angle, float topY,
              unsigned int seed)
{
    const float ca = cosf(angle);
    const float sa = sinf(angle);
    const float reach = (radiusA > radiusB ? radiusA : radiusB) + kBlock;
    for (int bx = blockOf(cx - reach); bx <= blockOf(cx + reach); ++bx)
        for (int bz = blockOf(cz - reach); bz <= blockOf(cz + reach); ++bz)
        {
            const float dx = centerOf(bx) - cx;
            const float dz = centerOf(bz) - cz;
            const float a = (dx * ca + dz * sa) / radiusA;
            const float b = (dz * ca - dx * sa) / radiusB;
            const float d2 = a * a + b * b;
            if (d2 >= 1.0f)
                continue;
            const int base = g.top(bx, bz);
            if (base < kMinY || g.get(bx, base, bz) == ISLAND)
                continue;
            const float baseY = static_cast<float>(base + 1) * kBlock;
            const float n = valueNoise(centerOf(bx) * 0.11f, centerOf(bz) * 0.11f, seed);
            const float height = (topY - baseY) * powf(1.0f - d2, 0.4f) + (n - 0.5f) * 7.0f;
            int top = base + static_cast<int>(floorf(height / kBlock + 0.5f));
            // (rolling under the limit, as the outcrops)
            const int cap = kSceneryTop - underLimit(bx, bz, seed + 7u);
            if (top > cap)
                top = cap;
            for (int j = base + 1; j <= top; ++j)
                g.put(bx, j, bz,
                      (j == top || hash(bx * 5 + j, bz, seed) % 3u != 0) ? STONE : CAVE_ROCK);
        }
}

// Rock arches across the ride (the ride is carved through them afterwards)
// and spires beside it.
void buildRocks(Grid &g)
{
    const int arches[2] = {kReefArchPoint, kArchPoint};
    for (int k = 0; k < 2; ++k)
    {
        float forward[3], left[3];
        rideFrame(static_cast<float>(arches[k]), forward, left);
        const float c[3] = {trackPoint(arches[k], 0), trackPoint(arches[k], 1),
                            trackPoint(arches[k], 2)};
        rockBlob(g, c[0], c[2], 13.0f, 44.0f, atan2f(forward[2], forward[0]), -16.0f,
                 static_cast<unsigned int>(61 + k));
    }

    struct Spire
    {
        float u, side, radius, topY;
    };
    const Spire spires[] = {
        {4.4f, 21.0f, 8.0f, -20.0f},  {5.6f, -22.0f, 9.0f, -18.0f},  {6.5f, 24.0f, 10.0f, -17.0f},
        {7.5f, -24.0f, 8.0f, -22.0f}, {8.4f, 22.0f, 7.0f, -24.0f},   {9.6f, -30.0f, 10.0f, -18.0f},
        {10.4f, 23.0f, 9.0f, -17.0f}, {14.5f, -24.0f, 9.0f, -18.0f}, {15.1f, 24.0f, 10.0f, -17.0f},
        {19.4f, 21.0f, 8.0f, -22.0f}, {19.8f, -22.0f, 9.0f, -20.0f}, {20.3f, 23.0f, 7.0f, -24.0f}};
    unsigned int seed = 71u;
    for (const Spire &s : spires)
    {
        float c[3], forward[3], left[3];
        ridePoint(s.u, 2, c);
        rideFrame(s.u, forward, left);
        rockBlob(g, c[0] + left[0] * s.side, c[2] + left[2] * s.side, s.radius, s.radius * 0.8f,
                 atan2f(forward[2], forward[0]), s.topY, seed++);
    }
}

// A gate across the ride at parameter u: a round ring of marble and lapis,
// or a square stone portal with a lamp in each upper corner. It stands
// upright in the grid plane closest to square-on to the ride, one block
// thick, so it reads as a clean blocky ring.
void buildGate(Grid &g, float u, bool portal)
{
    float c[3], forward[3], left[3];
    ridePoint(u, 2, c);
    rideFrame(u, forward, left);
    const bool acrossZ = fabsf(forward[0]) > fabsf(forward[2]); // the ring spans y and z
    const int plane = blockOf(acrossZ ? c[0] : c[2]);
    const float inner = 11.0f;
    const float outer = 17.0f;
    const int reach = static_cast<int>(outer / kBlock) + 1;
    const int centre = blockOf(acrossZ ? c[2] : c[0]);
    for (int a = centre - reach; a <= centre + reach; ++a)
        for (int j = blockOf(c[1]) - reach; j <= blockOf(c[1]) + reach; ++j)
        {
            const int bx = acrossZ ? plane : a;
            const int bz = acrossZ ? a : plane;
            if (!Grid::inside(bx, j, bz) || g.get(bx, j, bz) == ISLAND)
                continue;
            const float s = centerOf(a) - (acrossZ ? c[2] : c[0]);
            const float v = centerOf(j) - c[1];
            if (portal)
            {
                const float m = fmaxf(fabsf(s), fabsf(v));
                if (m < inner || m >= outer)
                    continue;
                const bool corner = fabsf(s) >= inner && fabsf(v) >= inner;
                g.put(bx, j, bz,
                      corner ? (v > 0.0f ? LANTERN : BRICK)
                             : (fabsf(s) > fabsf(v) ? PILLAR : BRICK));
            }
            else
            {
                const float radius = sqrtf(s * s + v * v);
                if (radius < inner || radius >= outer)
                    continue;
                const float turn = (atan2f(v, s) + 3.14159265f) / 6.2831853f;
                g.put(bx, j, bz,
                      static_cast<int>(turn * 12.0f) % 2 == 0 ? PRISMARINE : DARK_PRISMARINE);
            }
        }
}

void putCoral(Grid &g, int bx, int j, int bz, int coral)
{
    if (j <= kSceneryTop - 1 && Grid::inside(bx, j, bz) && g.get(bx, j, bz) == AIR)
        g.put(bx, j, bz, coral);
}

// The colour of the reef's coral at a column: mostly one colour to a mound,
// from a slowly changing field, with patches of a second colour in it (a
// finer field) and a block of another kind now and then, so the reef is
// colourful but not a chequered carpet (a colour picked afresh for every
// block made it one). h: the column's hash.
int reefColour(int bx, int bz, unsigned int h)
{
    const float cx = centerOf(bx), cz = centerOf(bz);
    const float pick = valueNoise(cx * 0.05f, cz * 0.05f, 19u);
    int coral = CORAL_PINK + static_cast<int>(pick * 5.0f) % 5;
    if (valueNoise(cx * 0.16f, cz * 0.16f, 23u) > 0.64f)
        coral = CORAL_PINK + (coral - CORAL_PINK + 2) % 5;
    if (h % 9u == 0)
        coral = CORAL_PINK + (coral - CORAL_PINK + 1 + static_cast<int>((h >> 4) % 4u)) % 5;
    return coral;
}

// On the reefs the rocks are reef rock: the faces of stone that the water
// touches crusted over with coral in the reef's colours, a few blocks of
// rock showing through on the sides, so the coral grows out of the rock and
// the reef has no bare grey stone in it. Before the ride is carved, so the
// tunnels through it keep their rock.
void crustReefRocks(Grid &g)
{
    // (straight into the grid: a crusted block is no longer stone, but no
    // block's test looks for stone round it, only for open water)
    for (int bx = -kHalf + 1; bx < kHalf - 1; ++bx)
        for (int bz = -kHalf + 1; bz < kHalf - 1; ++bz)
        {
            if (!inReef(centerOf(bx), centerOf(bz)))
                continue;
            for (int j = kMinY; j <= kSceneryTop; ++j)
            {
                const int b = g.get(bx, j, bz);
                if (b != STONE && b != CAVE_ROCK)
                    continue;
                const bool top = g.get(bx, j + 1, bz) == AIR;
                const bool side = g.get(bx + 1, j, bz) == AIR || g.get(bx - 1, j, bz) == AIR ||
                                  g.get(bx, j, bz + 1) == AIR || g.get(bx, j, bz - 1) == AIR;
                const unsigned int h = hash(bx * 3 + j, bz, 311u);
                if (top || (side && h % 4u != 0))
                    g.put(bx, j, bz, reefColour(bx, bz, hash(bx, bz, 301u)));
            }
        }
}

// Coral mounds and branching coral trees in five colours. Built before the
// ride is carved, so none of it ends up on the rails.
void buildReefs(Grid &g)
{
    const int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx);
            const float cz = centerOf(bz);
            if (!inReef(cx, cz))
                continue;
            const int top = g.top(bx, bz);
            if (top < kMinY || top > -3 || g.get(bx, top, bz) == ISLAND ||
                isCoral(g.get(bx, top, bz)))
                continue;
            const unsigned int h = hash(bx, bz, 301u);
            const int coral = reefColour(bx, bz, h);

            const float mound = valueNoise(cx * 0.08f, cz * 0.08f, 17u);
            // the room up to the limit coral keeps under (putCoral()); a
            // block less now and then (underLimit() would take a block or
            // two off most of it, and the reef was half the coral it had)
            const int room = kSceneryTop - 1 - top - (underLimit(bx, bz, 61u) == 2 ? 1 : 0);
            if (mound > 0.54f)
            {
                // how tall the heads grow about here: low mounds in some
                // places, heads up to the scenery limit in others
                const float grow = valueNoise(cx * 0.025f, cz * 0.025f, 57u);
                // Mounds rise steeply towards their middles, so they read as
                // heads of coral and not as a flat floor of it; round their
                // feet only every other block or so, the sand showing
                // between. Each head as tall as the reef grows there (a
                // share of the room over it), a block more or less on each
                // column, so the heads' tops are not one plane (most were
                // one or two blocks high, or cut off at the limit).
                const float peak = fmaxf(2.0f, (0.6f + 0.6f * grow) * static_cast<float>(room));
                const float rise = fminf((mound - 0.54f) / 0.12f, 1.0f);
                int height = 1 + static_cast<int>(rise * (peak - 1.0f) + 0.5f) +
                             static_cast<int>(h % 3u) - 1;
                height = (std::min)((std::max)(height, 1), room);
                if (height == 1 && rise < 0.25f && h % 3u == 0)
                    continue;
                for (int k = 1; k <= height; ++k)
                    putCoral(g, bx, top + k, bz, coral);
            }
            else if (h % 31u == 0)
            {
                // A tree: a trunk with short arms, some of them turning up.
                const int trunk = (std::min)(2 + static_cast<int>((h >> 8) % 5u), room - 1);
                for (int k = 1; k <= trunk; ++k)
                {
                    putCoral(g, bx, top + k, bz, coral);
                    if (k < 2)
                        continue;
                    for (int d = 0; d < 4; ++d)
                    {
                        const unsigned int arm = hash(bx * 7 + d, bz * 3 + k, 303u);
                        if (arm % 3u != 0)
                            continue;
                        putCoral(g, bx + dirs[d][0], top + k, bz + dirs[d][1], coral);
                        if (arm % 2u == 0)
                            putCoral(g, bx + dirs[d][0], top + k + 1, bz + dirs[d][1], coral);
                    }
                }
            }
        }
}

// The coral of the shallow reef: patches of one colour each, mostly the
// warm pinks, reds and oranges that glow at sunset, with sand showing
// between them. One layer only (y = -10 .. -5), so it stays four units
// under the surface and the ride passes well above it.
void buildShallowReef(Grid &g)
{
    // no yellow here: under the night's blue light it turns lime green
    const int warm[5] = {CORAL_PINK, CORAL_RED, CORAL_ORANGE, CORAL_VIOLET, CORAL_RED};
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx), cz = centerOf(bz);
            if (!onShelf(cx, cz) || g.get(bx, -3, bz) == AIR || g.get(bx, -2, bz) != AIR)
                continue;
            // Patches of coral with plenty of sand between and inside them,
            // their edges broken up, so from the ride, close to it, the reef
            // is not one chequered carpet.
            const float patch = valueNoise(cx * 0.09f, cz * 0.09f, 43u) +
                                (valueNoise(cx * 0.31f, cz * 0.31f, 45u) - 0.5f) * 0.25f;
            const unsigned int h = hash(bx, bz, 307u);
            if (patch < 0.46f || h % 4u == 0)
                continue; // sand between the patches
            const float colour = valueNoise(cx * 0.04f, cz * 0.04f, 47u);
            // the warm colours twice as often as violet and yellow
            const int pick = colour < 0.28f   ? 0
                             : colour < 0.5f  ? 1
                             : colour < 0.68f ? 2
                             : colour < 0.84f ? 3
                                              : 4;
            g.put(bx, -2, bz, warm[(pick + static_cast<int>(h % 23u == 0)) % 5]);
            if (g.get(bx, -3, bz) == SAND && h % 4u == 0)
                g.put(bx, -3, bz, STONE); // rock under the coral here and there
        }
}

// A coral head by the ride: a mound of coral blocks of two kinds, a few
// fans growing on it and sea pickles glowing on top (as a block game's
// reefs have them), so the ride passes small lit spots.
void buildCoralHead(Grid &g, int bx, int bz, int hx, int hz)
{
    const int base = g.top(bx, bz);
    if (base < kMinY || base > kSceneryTop - 4 || g.get(bx, base, bz) == ISLAND)
        return;
    const unsigned int h = hash(bx, bz, 241u);
    const int kinds[5] = {CORAL_PINK, CORAL_ORANGE, CORAL_VIOLET, CORAL_YELLOW, CORAL_RED};
    const int a = kinds[h % 5u], b = kinds[(h / 5u + 1u + h % 5u) % 5u];
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
        {
            if (abs(dx) + abs(dz) == 2 && hash(bx + dx, bz + dz, 243u) % 2u == 0)
                continue; // a ragged edge
            g.put(bx + dx, base + 1, bz + dz, (dx + dz + 2) % 2 == 0 ? a : b);
        }
    // a higher crown, leaning away from the ride
    g.put(bx, base + 2, bz, a);
    g.put(bx - hx, base + 2, bz - hz, b);
    const size_t top = Grid::index(bx, base + 3, bz);
    if (Grid::inside(bx, base + 3, bz) && g.get(bx, base + 3, bz) == AIR)
        g.plant[top] = GLOW_BUD;
}

void buildCoralHeads(Grid &g)
{
    struct Spot
    {
        float u, side;
    };
    const Spot spots[] = {{3.7f, -19.0f}, {4.8f, 19.0f},  {5.3f, -30.0f},
                          {6.2f, -20.0f}, {19.6f, 34.0f}, {20.1f, -19.0f}};
    for (const Spot &s : spots)
    {
        float c[3], forward[3], left[3];
        ridePoint(s.u, 2, c);
        rideFrame(s.u, forward, left);
        // Open towards the ride.
        const int toRide = s.side > 0.0f ? -1 : 1;
        const bool alongX = fabsf(left[0]) > fabsf(left[2]);
        const int hx = alongX ? (left[0] * static_cast<float>(toRide) > 0.0f ? -1 : 1) : 0;
        const int hz = alongX ? 0 : (left[2] * static_cast<float>(toRide) > 0.0f ? -1 : 1);
        buildCoralHead(g, blockOf(c[0] + left[0] * s.side), blockOf(c[2] + left[2] * s.side), hx,
                       hz);
    }
}

// A column standing on whatever is there, at most up to the scenery limit.
void buildColumn(Grid &g, int bx, int bz, int height, int block, int cap)
{
    const int base = g.top(bx, bz);
    for (int k = 1; k <= height; ++k)
    {
        const int j = base + k;
        if (j > kSceneryTop)
            break;
        g.put(bx, j, bz, (k == height && cap != AIR) ? cap : block);
    }
}

// A sunken colonnade the ride runs through, with a lamp-lit gate at each
// end and a stepped temple behind it.
// The first layout's block x scaled out (blocks of the ruins along the ride).
int scaledColumn(int b)
{
    return static_cast<int>(floorf((static_cast<float>(b) + 0.5f) * kScale - 0.5f + 0.5f));
}

// The ride runs west through the ruins along z = 470 (block 94); the first
// layout had it at block 37, so the ruins move out by this many blocks.
const int kRuinsShift = 57;

void buildRuins(Grid &g)
{
    const int z = kRuinsShift;
    // Paved floor with some slabs missing.
    for (int bx = scaledColumn(-10); bx <= scaledColumn(18); ++bx)
        for (int bz = 32 + z; bz <= 42 + z; ++bz)
            if (hash(bx, bz, 201u) % 7u != 0)
                g.put(bx, g.top(bx, bz), bz, BRICK);

    // Gates: two tall pillars and a lintel across the ride, lamps at its ends.
    const int gates[3] = {scaledColumn(17), scaledColumn(4), scaledColumn(-9)};
    for (int gate = 0; gate < 3; ++gate)
    {
        const int bx = gates[gate];
        buildColumn(g, bx, 34 + z, 4, PILLAR, AIR);
        buildColumn(g, bx, 40 + z, 4, PILLAR, AIR);
        const int lintel = kDeepestTop + 5;
        for (int bz = 33 + z; bz <= 41 + z; ++bz)
            g.put(bx, lintel, bz, (bz == 33 + z || bz == 41 + z) ? LANTERN : BRICK);
    }

    // Two rows of columns, some broken off with their drums lying nearby,
    // the whole ones carrying a lamp.
    for (int bx = scaledColumn(13); bx >= scaledColumn(-5); bx -= 4)
        for (int side = 0; side < 2; ++side)
        {
            if (bx == gates[1] || bx == gates[1] + 1 || bx == gates[1] - 1)
                continue;
            const int bz = (side == 0 ? 33 : 41) + z;
            const unsigned int h = hash(bx, side, 202u);
            const int height = 2 + static_cast<int>(h % 4u);
            buildColumn(g, bx, bz, height, PILLAR, (height == 5 && h % 3u != 0) ? LANTERN : AIR);
            if (height < 4)
            {
                const int fx = bx + (hash(bx, side, 203u) % 2u == 0 ? 1 : -1);
                const int fz = bz + (side == 0 ? -1 : 1);
                buildColumn(g, fx, fz, 1, PILLAR, AIR);
                buildColumn(g, fx + 1, fz, 1, PILLAR, AIR);
            }
        }

    // A low broken wall behind the south row.
    for (int bx = scaledColumn(-7); bx <= scaledColumn(15); ++bx)
        buildColumn(g, bx, 43 + z, 1 + static_cast<int>(hash(bx, 0, 204u) % 3u), BRICK, AIR);

    // The stepped temple, a lamp and gold on top: larger now.
    const int cx = scaledColumn(4), cz = 52 + z;
    for (int tier = 0; tier < 5; ++tier)
    {
        const int half = 6 - tier;
        for (int bx = cx - half; bx <= cx + half; ++bx)
            for (int bz = cz - half; bz <= cz + half; ++bz)
            {
                const bool corner = abs(bx - cx) == half && abs(bz - cz) == half;
                g.put(bx, kDeepestTop + 1 + tier, bz, corner ? PILLAR : BRICK);
            }
    }
    g.put(cx, kDeepestTop + 6, cz, LANTERN);
    g.put(cx + 1, kDeepestTop + 5, cz + 1, GOLD);
    g.put(cx - 1, kDeepestTop + 5, cz - 1, GOLD);
}

// A wrecked ship lying beside the ride, as a block game's shipwrecks are
// built: a hull of planks with a pointed bow, sides that flare out from a
// narrower bottom, a main deck broken open over the hold, a raised stern
// castle with a railing of posts, the sides rotted to different heights,
// the stump of the snapped main mast, and sand drifted against one side
// and into the hold. A breach in the side shows the lamp-lit gold inside.
void buildWreck(Grid &g)
{
    const int x0 = scaledColumn(-21) - 6, x1 = x0 + 13; // bow to stern
    const int z0 = 43 + kRuinsShift, zc = z0 + 3;       // the ship's middle line
    const int keel = kDeepestTop + 1;
    for (int bx = x0; bx <= x1; ++bx)
    {
        const int fromBow = bx - x0, fromStern = x1 - bx;
        // half the width at the gunwale: to a point at the bow, a little
        // narrower at the stern
        const int half = fromBow == 0     ? 0
                         : fromBow == 1   ? 1
                         : fromBow == 2   ? 2
                         : fromStern == 0 ? 2
                                          : 3;
        const bool castle = fromStern <= 3, bow = fromBow <= 1;
        // where the side ends: level with the castle's deck, rotted lower
        // here and there amidships (the castle's railing reaches
        // kSceneryTop)
        int top = keel + 3;
        if (!castle && !bow && hash(bx, z0, 211u) % 3u == 0)
            --top;
        for (int dz = -half; dz <= half; ++dz)
        {
            const int bz = zc + dz;
            const int reach = dz < 0 ? -dz : dz;
            // the bottom, a block narrower: the sides flare out above it
            if (reach < half || half == 0)
                g.put(bx, keel, bz, PLANKS);
            const bool side = reach == half || fromStern == 0;
            const bool breach = dz == -half && (fromBow == 6 || fromBow == 7);
            if (side && !breach)
                for (int j = keel + 1; j <= top; ++j)
                    if (j > keel + 1 || reach < half || half == 0)
                        g.put(bx, j, bz, PLANKS);
            if (side && reach == half && half > 0)
                g.put(bx, keel + 1, bz, PLANKS); // the turn of the bilge
            if (side)
                continue;
            // the decks: the main deck, broken open over the hold; the
            // stern castle's raised deck, with its railing of posts
            const bool hole = fromBow >= 5 && fromBow <= 8 && reach <= 1;
            if (castle)
            {
                g.put(bx, keel + 3, bz, PLANKS);
                if (fromStern == 3 && dz != 0)
                    for (int j = keel + 1; j <= keel + 2; ++j)
                        g.put(bx, j, bz, PLANKS); // the castle's front wall, a door in it
            }
            else if (!hole && fromBow >= 2)
                g.put(bx, keel + 2, bz, PLANKS);
        }
        if (castle)
            for (int dz = -half; dz <= half; dz += half > 0 ? half * 2 : 1)
                if ((bx + dz) % 2 == 0)
                    g.put(bx, keel + 4, zc + dz, PLANKS); // railing posts
    }
    // sand drifted against the side away from the breach, and into the hold
    for (int bx = x0 + 2; bx <= x1 - 1; ++bx)
    {
        if (hash(bx, z0, 223u) % 4u != 0)
            g.put(bx, keel + 1, zc + 4, SAND);
        g.put(bx, keel, zc + 4, SAND);
    }
    for (int bx = x0 + 5; bx <= x0 + 8; ++bx)
        if (hash(bx, z0, 227u) % 2u == 0)
            g.put(bx, keel + 1, zc + 1, SAND);
    // the hold, seen through the breach and the broken deck
    g.put(x0 + 6, keel + 1, zc - 2, GOLD);
    g.put(x0 + 7, keel + 1, zc - 2, GOLD);
    g.put(x0 + 7, keel + 2, zc - 2, GOLD);
    g.put(x0 + 6, keel + 1, zc - 1, LANTERN);
    // the main mast, snapped off above the deck, and a piece of it on the
    // sea bed beside the ship
    for (int j = keel + 1; j <= keel + 4; ++j)
        g.put(x0 + 4, j, zc, LOG);
    g.put(x0 + 3, keel, zc - 5, LOG);
    g.put(x0 + 2, keel, zc - 5, LOG);
}

// Removes every block the train could touch, for all three spline types:
// this is what makes the tunnel, the arches and the gaps in the gates.
void carveRide(Grid &g, const std::vector<float> &ride)
{
    for (size_t i = 0; i + 2 < ride.size(); i += 3)
    {
        const float x = ride[i], y = ride[i + 1], z = ride[i + 2];
        const int jLow = blockOf(y - kCarveBelow);
        const int jHigh = blockOf(y + kCarveAbove);
        for (int bx = blockOf(x - kCarveRadius); bx <= blockOf(x + kCarveRadius); ++bx)
            for (int bz = blockOf(z - kCarveRadius); bz <= blockOf(z + kCarveRadius); ++bz)
            {
                const float dx = centerOf(bx) - x;
                const float dz = centerOf(bz) - z;
                if (dx * dx + dz * dz > kCarveRadius * kCarveRadius)
                    continue;
                for (int j = jLow; j <= jHigh; ++j)
                {
                    const float cy = centerOf(j);
                    if (cy > y - kCarveBelow && cy <= y + kCarveAbove && g.get(bx, j, bz) != ISLAND)
                        g.put(bx, j, bz, AIR);
                }
                // Coral the cut went through goes down to its foot, so beside
                // the rails there is sand, not a mound sliced off into a
                // flat floor of coral.
                int j = jHigh;
                while (j >= kMinY && g.get(bx, j, bz) == AIR)
                    --j;
                for (; j >= kMinY && isCoral(g.get(bx, j, bz)); --j)
                    g.put(bx, j, bz, AIR);
            }
    }
}

// A flooded hall midway down the northbound bore. Leave the roof and
// foundation intact, and run the normal clearance pass after the masonry.
constexpr float hallX = -517.5f, hallZ = 127.5f;
void buildSunkenHall(Grid &g)
{
    for (int x = -14; x <= 14; ++x)
        for (int z = -26; z <= 17; ++z)
        {
            const int bx = blockOf(hallX) + x, bz = blockOf(hallZ) + z;
            const int ceiling = -3;
            for (int y = -8; y <= ceiling; ++y)
            {
                const int block = g.get(bx, y, bz);
                if (block == CAVE_ROCK || block == STONE || (block == SAND && y < g.top(bx, bz)))
                    g.put(bx, y, bz, AIR);
            }
            if (std::abs(x) != 10 || z < -14 || (z + (x > 0 ? 2 : 0)) % 6 != 0)
                continue;
            const int height =
                (std::min)(ceiling + 8, 2 + static_cast<int>(hash(bx, bz, 391u) % 4u));
            for (int j = 0; j < height; ++j)
                g.put(bx, -8 + j, bz, j == 0 ? DARK_PRISMARINE : PILLAR);
            g.put(bx, -8 + height, bz, height == 5 ? LANTERN : BRICK);
            if (height <= 3)
                g.put(bx, -8, bz + 1, BRICK);
        }
}

// Crystals in the tunnel walls.
void embedCrystals(Grid &g)
{
    for (int bx = scaledColumn(-52); bx <= scaledColumn(-28); ++bx)
        for (int bz = scaledColumn(-24); bz <= scaledColumn(30); ++bz)
            for (int j = -8; j <= -2; ++j)
            {
                if (g.get(bx, j, bz) != CAVE_ROCK)
                    continue;
                const bool open = !g.solid(bx + 1, j, bz) || !g.solid(bx - 1, j, bz) ||
                                  !g.solid(bx, j, bz + 1) || !g.solid(bx, j, bz - 1) ||
                                  !g.solid(bx, j - 1, bz);
                if (open && hash(bx * 31 + j, bz, 311u) % 26u == 0)
                    g.put(bx, j, bz, CRYSTAL);
            }
}

// Everything that grows: on every surface under water, picked by what it
// stands on and how much light gets there, and never where the ride runs.
void decorate(Grid &g, const Clearance &clear)
{
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const float cx = centerOf(bx);
            const float cz = centerOf(bz);
            if (WorldShape::inland(cx, cz) > 0.0f)
                continue;
            const float fx = cx / kScale, fz = cz / kScale; // the first layout's units
            const bool kelpForest = fx > 135.0f && fx < 265.0f && fz > 40.0f && fz < 185.0f;
            const bool reef = inReef(cx, cz);
            float meadow = (valueNoise(cx * 0.03f, cz * 0.03f, 27u) - 0.5f) / 0.3f;
            meadow = fmaxf(0.0f, fminf(1.0f, meadow));

            for (int j = kMinY; j <= -3; ++j)
            {
                const int ground = g.get(bx, j, bz);
                const int above = j + 1;
                if (ground == AIR || ground == ISLAND || ground == LOG || ground == LANTERN ||
                    ground == GOLD || ground == CRYSTAL || ground == PRISMARINE ||
                    ground == DARK_PRISMARINE)
                    continue;
                if (g.solid(bx, above, bz) || clear.blocks(bx, above, bz))
                    continue;
                const size_t at = Grid::index(bx, above, bz);
                if (g.plant[at] != NO_PLANT)
                    continue;
                const unsigned int h = hash(bx * 131 + j * 17, bz, 305u);
                const float r = static_cast<float>(h % 1000u) / 1000.0f;
                const bool rock = ground == STONE || ground == CAVE_ROCK;

                int plant = NO_PLANT;
                if (g.sky[at] < 9)
                {
                    // Caves and deep overhangs: only things that glow.
                    if (rock)
                        plant = r < 0.05f ? CRYSTAL_SPIKE : (r < 0.12f ? GLOW_BUD : NO_PLANT);
                }
                else if (isCoral(ground))
                    plant = r < 0.15f   ? FAN_CORAL
                            : r < 0.29f ? FAN_CORAL_GOLD
                            : r < 0.42f ? FAN_CORAL_VIOLET
                            : r < 0.54f ? TUBE_CORAL
                            : r < 0.66f ? ANEMONE
                            : r < 0.71f ? GLOW_BUD // (their light shows the reef at night)
                                        : NO_PLANT;
                else if (kelpForest && (rock || ground == SAND) && r < 0.42f &&
                         kSceneryTop - above >= 2)
                    plant = KELP; // (not where only a block or two is left
                                  // under the limit: the tops there all ended
                                  // on it in one flat plane; sea grass grows
                                  // on the shallows instead)
                else if (ground == SAND)
                {
                    const float grass = 0.04f + 0.42f * meadow;
                    plant = r < grass            ? SEAGRASS
                            : r < grass + 0.030f ? TUBE_CORAL
                            : r < grass + 0.044f ? GLOW_BUD
                                                 : NO_PLANT;
                    if (plant == NO_PLANT && reef && r < grass + 0.16f)
                        plant = (h >> 12) % 3u == 0   ? FAN_CORAL
                                : (h >> 12) % 3u == 1 ? FAN_CORAL_GOLD
                                                      : ANEMONE;
                    else if (plant == NO_PLANT && reef && r < grass + 0.19f)
                        plant = GLOW_BUD;
                }
                else if (rock)
                {
                    const float scale = reef ? 2.0f : 1.0f;
                    plant = r < 0.05f * scale   ? FAN_CORAL_VIOLET
                            : r < 0.10f * scale ? ANEMONE
                            : r < 0.15f * scale ? TUBE_CORAL
                            : r < 0.19f * scale ? FAN_CORAL_GOLD
                            : r < 0.44f         ? (r < 0.40f ? NO_PLANT : GLOW_BUD)
                            : r < 0.52f         ? SEAGRASS
                                                : NO_PLANT;
                }
                else if (ground == BRICK || ground == PILLAR)
                    plant = r < 0.07f   ? SEAGRASS
                            : r < 0.11f ? GLOW_BUD
                            : r < 0.14f ? CRYSTAL_SPIKE
                            : r < 0.17f ? ANEMONE
                                        : NO_PLANT;
                else if (ground == PLANKS)
                    plant = r < 0.06f ? SEAGRASS
                                      : (r < 0.10f ? ANEMONE : (r < 0.13f ? GLOW_BUD : NO_PLANT));

                if (plant == KELP)
                {
                    // As tall as a stalk grows, somewhere in the water over
                    // it: groves of tall stalks, most of them reaching up
                    // near the scenery limit, between meadows of short
                    // young ones a block or two high (a slow field picks
                    // which), each stalk its own height in them. (A height
                    // of 3 to 7 blocks was cut off there for most stalks,
                    // and the forest's top was one flat plane; a share
                    // mixed evenly from the field and the stalk then left
                    // most of them middling, still much alike.)
                    const int room = kSceneryTop - above + 1;
                    const float tall = valueNoise(cx * 0.05f, cz * 0.05f, 53u);
                    const float grove = fmaxf(0.0f, fminf(1.0f, (tall - 0.35f) / 0.3f));
                    const float own = static_cast<float>((h >> 10) % 1000u) / 1000.0f;
                    const float share =
                        fmaxf(0.1f, powf(own, 2.6f - 2.2f * grove * grove * (3.0f - 2.0f * grove)));
                    const int height =
                        (std::max)(1, static_cast<int>(share * static_cast<float>(room) + 0.5f));
                    for (int k = 0; k < height; ++k)
                    {
                        const int cell = above + k;
                        if (cell > kSceneryTop || g.solid(bx, cell, bz) ||
                            clear.blocks(bx, cell, bz))
                            break;
                        g.plant[Grid::index(bx, cell, bz)] = KELP;
                    }
                }
                else if (plant != NO_PLANT)
                    g.plant[at] = static_cast<unsigned char>(plant);
            }
        }
}

// Minecraft-style light, part 1: sky light pours straight down open columns
// and spreads sideways losing one level per block.
struct Cell
{
    int bx, j, bz;
};
const int kDirs[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

void flood(const Grid &g, std::vector<unsigned char> &light, CellQueue<Cell> &queue)
{
    while (!queue.empty())
    {
        const Cell c = queue.pop_front();
        const int level = light[Grid::index(c.bx, c.j, c.bz)] - 1;
        if (level <= 0)
            continue;
        for (const int *d : kDirs)
        {
            const int x = c.bx + d[0], j = c.j + d[1], z = c.bz + d[2];
            if (!Grid::inside(x, j, z) || g.solid(x, j, z))
                continue;
            unsigned char &s = light[Grid::index(x, j, z)];
            if (s < level)
            {
                s = static_cast<unsigned char>(level);
                queue.push_back(Cell{x, j, z});
            }
        }
    }
}

void spreadSky(Grid &g)
{
    CellQueue<Cell> queue;
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
            for (int j = kMaxY; j >= kMinY && !g.solid(bx, j, bz); --j)
            {
                g.sky[Grid::index(bx, j, bz)] = 15;
                queue.push_back(Cell{bx, j, bz});
            }
    flood(g, g.sky, queue);
}

// Part 2: crystals, lamps and glowing plants light their surroundings the
// same way: crystals and lamps in the cool layer (glow), the sea pickles in
// a layer of their own (warm), which the lighting shader colours as their
// cool white-to-teal light, so it shows as the pickles' own light at night.
void spreadGlow(Grid &g)
{
    CellQueue<Cell> queue;
    CellQueue<Cell> warmQueue;
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
            for (int j = kMinY; j <= kMaxY; ++j)
            {
                const size_t i = Grid::index(bx, j, bz);
                const int block = g.block[i];
                if (block == CRYSTAL || block == LANTERN)
                {
                    const unsigned char level = block == LANTERN ? 14 : 13;
                    for (const int *d : kDirs)
                    {
                        const int x = bx + d[0], y = j + d[1], z = bz + d[2];
                        if (Grid::inside(x, y, z) && !g.solid(x, y, z) &&
                            g.glow[Grid::index(x, y, z)] < level)
                        {
                            g.glow[Grid::index(x, y, z)] = level;
                            queue.push_back(Cell{x, y, z});
                        }
                    }
                }
                else if (block == AIR)
                {
                    const int plant = g.plant[i];
                    if (plant == CRYSTAL_SPIKE && g.glow[i] < 11)
                    {
                        g.glow[i] = 11;
                        queue.push_back(Cell{bx, j, bz});
                    }
                    else if (plant == GLOW_BUD)
                    {
                        // more pickles, more light, but not in proportion:
                        // one or two 12, three or four 13 (twice as bright,
                        // about as the square root of how many, and reaching
                        // only a block further; in the block game's steps,
                        // 6 to 15, four pickles burnt the sand white near by
                        // and lit it far off); as many as addSeaPickle() draws
                        static const unsigned char kPickleLight[4] = {12, 12, 13, 13};
                        const unsigned char level = kPickleLight[hash(bx, bz * 13 + j, 433u) % 4u];
                        if (g.warm[i] < level)
                        {
                            g.warm[i] = level;
                            warmQueue.push_back(Cell{bx, j, bz});
                        }
                    }
                }
            }
    flood(g, g.glow, queue);
    flood(g, g.warm, warmQueue);
}

float skyFactor(float level)
{
    return powf(0.8f, 15.0f - level);
}

float glowFactor(float level)
{
    return level <= 0.0f ? 0.0f : powf(0.62f, 13.0f - level);
}

// The block light of a plant (one value for all its corners): the cool
// light, or the warm light where that is the stronger, as a negative
// (AdvancedLighting reads the sign).
float blockLight(float cool, float warm)
{
    const float c = glowFactor(cool), w = glowFactor(warm);
    return w > c ? -w : c;
}

// How strongly a block or plant shines by itself.
// Coral glows very softly, so the reef is just seen in its colours under
// the night sky (by day the sun drowns it out); what shows it at night is
// the light of the sea pickles among it.
float blockGlow(int block)
{
    if (isCoral(block))
        return 0.03f;
    return block == CRYSTAL ? 1.0f : (block == LANTERN ? 1.3f : (block == GOLD ? 0.18f : 0.0f));
}

float plantGlow(int plant)
{
    switch (plant)
    {
    case CRYSTAL_SPIKE:
        return 1.0f;
    case ANEMONE:
        return 0.07f;
    case TUBE_CORAL:
        return 0.06f;
    case FAN_CORAL:
    case FAN_CORAL_GOLD:
    case FAN_CORAL_VIOLET:
        return 0.04f;
    default:
        return 0.0f;
    }
}

// The solid sea bed, its reefs, ruins and gates, the ride carved through:
// what buildWorld() and findReef() both start from, so the reef the fish
// are placed on is the one drawn.
void buildSeaBed(Grid &g, const std::vector<float> &ride)
{
    buildTerrain(g);
    buildRocks(g);
    buildReefs(g);
    crustReefRocks(g);
    buildShallowReef(g);
    buildCoralHeads(g);
    buildRuins(g);
    buildWreck(g);
    for (float u : kDiveGates)
        buildGate(g, u, false);
    for (float u : kExitGates)
        buildGate(g, u, false);
    buildGate(g, kPortalGate, true);
    buildSunkenHall(g);
    carveRide(g, ride);
}

// Builds the whole world into the grid: no OpenGL here, so tests can use it.
void buildWorld(Grid &g)
{
    const std::vector<float> ride = sampleRide();
    Clearance clear;
    clear.add(ride);

    buildSeaBed(g, ride);
    embedCrystals(g);
    spreadSky(g);
    decorate(g, clear);
    spreadGlow(g);
}

// ---------------------------------------------------------------------
// Meshing
// ---------------------------------------------------------------------
typedef BlockMesh::Vertex Vertex;   // glow, sway, crystal light, sky light in extra
typedef BlockMesh::Batches Batches; // one batch per texture

// Six faces: normal axis, sign, and the corners as unit cube offsets.
struct Face
{
    int normal[3];
    int corner[4][3];
    float uv[4][2];
};
const Face kFaces[6] = {
    {{1, 0, 0}, {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{-1, 0, 0}, {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 1, 0}, {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, -1, 0}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 0, 1}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    {{0, 0, -1}, {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}}};

void addBlockFaces(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const int b = g.get(bx, j, bz);
    const float tint = 0.9f + 0.1f * static_cast<float>(hash(bx * 7 + j, bz, 401u) % 100u) / 100.0f;
    for (const Face &f : kFaces)
    {
        const int ox = bx + f.normal[0], oy = j + f.normal[1], oz = bz + f.normal[2];
        if (g.solid(ox, oy, oz))
            continue;
        // The two axes in the plane of the face.
        int axisA = 0, axisB = 0;
        if (f.normal[0] != 0)
        {
            axisA = 1;
            axisB = 2;
        }
        else if (f.normal[1] != 0)
        {
            axisA = 0;
            axisB = 2;
        }
        else
        {
            axisA = 0;
            axisB = 1;
        }
        // The face's four corners, and their cool and warm block light: the
        // whole face takes the one that is stronger over it, as a corner
        // keeps only one (the sign of extra[2]), and corners of both signs
        // would pass through no light at all across the middle of the face.
        Vertex quad[4];
        float cool[4], warmth[4], coolSum = 0.0f, warmSum = 0.0f;
        for (int c = 0; c < 4; ++c)
        {
            int da[3] = {0, 0, 0};
            int db[3] = {0, 0, 0};
            da[axisA] = f.corner[c][axisA] == 1 ? 1 : -1;
            db[axisB] = f.corner[c][axisB] == 1 ? 1 : -1;
            const bool sideA = g.solid(ox + da[0], oy + da[1], oz + da[2]);
            const bool sideB = g.solid(ox + db[0], oy + db[1], oz + db[2]);
            const bool corner = g.solid(ox + da[0] + db[0], oy + da[1] + db[1], oz + da[2] + db[2]);
            const int open =
                (sideA && sideB) ? 0 : 3 - (sideA ? 1 : 0) - (sideB ? 1 : 0) - (corner ? 1 : 0);
            const float ao[4] = {0.45f, 0.62f, 0.8f, 1.0f};

            // Smooth light: average the open cells around this corner.
            float sky = static_cast<float>(g.skyAt(ox, oy, oz));
            float glow = static_cast<float>(g.glowAt(ox, oy, oz));
            float warm = static_cast<float>(g.warmAt(ox, oy, oz));
            float count = 1.0f;
            const int samples[3][3] = {
                {ox + da[0], oy + da[1], oz + da[2]},
                {ox + db[0], oy + db[1], oz + db[2]},
                {ox + da[0] + db[0], oy + da[1] + db[1], oz + da[2] + db[2]}};
            const bool blocked[3] = {sideA, sideB, corner || (sideA && sideB)};
            for (int s = 0; s < 3; ++s)
                if (!blocked[s])
                {
                    sky += static_cast<float>(g.skyAt(samples[s][0], samples[s][1], samples[s][2]));
                    glow +=
                        static_cast<float>(g.glowAt(samples[s][0], samples[s][1], samples[s][2]));
                    warm +=
                        static_cast<float>(g.warmAt(samples[s][0], samples[s][1], samples[s][2]));
                    count += 1.0f;
                }

            Vertex &v = quad[c]; // (written in place: extra[2] is set below)
            v.pos[0] = static_cast<float>(bx + f.corner[c][0]) * kBlock;
            v.pos[1] = static_cast<float>(j + f.corner[c][1]) * kBlock;
            v.pos[2] = static_cast<float>(bz + f.corner[c][2]) * kBlock;
            for (int k = 0; k < 3; ++k)
            {
                v.normal[k] = static_cast<float>(f.normal[k]);
                v.color[k] = tint;
            }
            v.uv[0] = f.uv[c][0];
            v.uv[1] = f.uv[c][1];
            // (only about one coral in five glows at night: all of them
            // together drew a dense field of bright blue specks that took
            // the eye from the lit shore; lamps, crystals and gold all shine)
            const bool dimCoral = isCoral(b) && hash(bx, bz, 1907u) % 5u != 0;
            v.extra[0] = blockGlow(b) * (dimCoral ? 0.05f : 1.0f);
            v.extra[1] = 0.0f;
            v.extra[3] = skyFactor(sky / count) * ao[open];
            cool[c] = glowFactor(glow / count);
            warmth[c] = glowFactor(warm / count);
            coolSum += cool[c];
            warmSum += warmth[c];
        }
        const int texture = (b == GRASS && f.normal[1] == 1) ? GRASS_TOP : b;
        for (int c = 0; c < 4; ++c)
        {
            quad[c].extra[2] = warmSum > coolSum ? -warmth[c] : cool[c];
            batches[static_cast<size_t>(texture)].push_back(quad[c]);
        }
    }
}

void addPlant(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    const size_t i = Grid::index(bx, j, bz);
    const int plant = g.plant[i];
    const float sky = skyFactor(static_cast<float>(g.sky[i]));
    const float glow = blockLight(static_cast<float>(g.glow[i]), static_cast<float>(g.warm[i]));
    const unsigned int h = hash(bx, bz * 13 + j, 411u);
    const float tint = 0.85f + 0.15f * static_cast<float>(h % 100u) / 100.0f;
    std::vector<Vertex> &out = batches[static_cast<size_t>(plantTexture(plant))];

    Vertex v;
    v.normal[0] = 0.0f;
    v.normal[1] = 1.0f;
    v.normal[2] = 0.0f;
    v.color[0] = v.color[1] = v.color[2] = tint;
    // (as the corals in addBlockFaces(): one in five; crystal spikes all shine)
    const bool dimCoral = plant != CRYSTAL_SPIKE && h % 5u != 0;
    v.extra[0] = plantGlow(plant) * (dimCoral ? 0.05f : 1.0f);
    v.extra[2] = glow;
    v.extra[3] = sky;

    const float x0 = static_cast<float>(bx) * kBlock;
    const float y0 = static_cast<float>(j) * kBlock;
    const float z0 = static_cast<float>(bz) * kBlock;

    // How far up a kelp stalk this cell is, for the sway.
    float swayBottom = 0.0f, swayTop = 0.0f;
    if (plant == KELP)
    {
        int level = 0;
        while (g.get(bx, j - 1 - level, bz) == AIR && Grid::inside(bx, j - 1 - level, bz) &&
               g.plant[Grid::index(bx, j - 1 - level, bz)] == KELP)
            ++level;
        swayBottom = 0.22f * static_cast<float>(level);
        swayTop = 0.22f * static_cast<float>(level + 1);
    }
    else if (plant == SEAGRASS)
        swayTop = 0.18f;
    else if (plant == ANEMONE)
        swayTop = 0.08f;
    else if (plant == FAN_CORAL || plant == FAN_CORAL_GOLD || plant == FAN_CORAL_VIOLET)
        swayTop = 0.04f;

    // Two quads crossing diagonally through the cell.
    const float inset = 0.6f;
    const float diag[2][4] = {{x0 + inset, z0 + inset, x0 + kBlock - inset, z0 + kBlock - inset},
                              {x0 + inset, z0 + kBlock - inset, x0 + kBlock - inset, z0 + inset}};
    for (int q = 0; q < 2; ++q)
    {
        const float corners[4][4] = {{diag[q][0], y0, diag[q][1], 1.0f},
                                     {diag[q][2], y0, diag[q][3], 1.0f},
                                     {diag[q][2], y0 + kBlock, diag[q][3], 0.0f},
                                     {diag[q][0], y0 + kBlock, diag[q][1], 0.0f}};
        for (int c = 0; c < 4; ++c)
        {
            v.pos[0] = corners[c][0];
            v.pos[1] = corners[c][1];
            v.pos[2] = corners[c][2];
            v.uv[0] = (c == 0 || c == 3) ? 0.0f : 1.0f;
            v.uv[1] = corners[c][3];
            v.extra[1] = corners[c][3] > 0.5f ? swayBottom : swayTop;
            out.push_back(v);
        }
    }
}

// A clump of one to four sea pickles as a block game models them: small
// boxes four pixels square and four to seven tall, each with two crossed
// sprouts on top that glow brighter than the body. The boxes sit where the
// game puts them for that count, so a clump of three is not a row.
void addSeaPickle(const Grid &g, int bx, int j, int bz, Batches &batches)
{
    struct Pickle
    {
        int x, z, height; // in sixteenths of the block
    };
    static const Pickle kClumps[4][4] = {{{6, 6, 6}},
                                         {{3, 3, 6}, {8, 8, 4}},
                                         {{6, 9, 6}, {2, 2, 4}, {8, 2, 6}},
                                         {{2, 2, 6}, {9, 10, 4}, {9, 2, 6}, {2, 8, 7}}};
    const size_t i = Grid::index(bx, j, bz);
    const int count = 1 + static_cast<int>(hash(bx, bz * 13 + j, 433u) % 4u);
    std::vector<Vertex> &out = batches[static_cast<size_t>(plantTexture(GLOW_BUD))];
    const float px = kBlock / 16.0f;
    const float x0 = static_cast<float>(bx) * kBlock;
    const float y0 = static_cast<float>(j) * kBlock;
    const float z0 = static_cast<float>(bz) * kBlock;

    Vertex v;
    v.color[0] = v.color[1] = v.color[2] = 1.0f;
    v.extra[1] = 0.0f;
    // (a sea pickle is not lit by its own light, which would have burnt
    // it white: only by the crystals' and lamps' light round it)
    v.extra[2] = glowFactor(static_cast<float>(g.glow[i]));
    v.extra[3] = skyFactor(static_cast<float>(g.sky[i]));
    // One quad: corners in pixels from the cell's corner, the normal, the
    // texture rectangle (u0, v0, u1, v1 in pixels) and how much it glows.
    auto quad = [&](const float (&c)[4][3], float nx, float ny, float nz, const float (&r)[4],
                    float glow) {
        const float uv[4][2] = {{r[0], r[3]}, {r[2], r[3]}, {r[2], r[1]}, {r[0], r[1]}};
        v.normal[0] = nx;
        v.normal[1] = ny;
        v.normal[2] = nz;
        v.extra[0] = glow;
        for (int k = 0; k < 4; ++k)
        {
            v.pos[0] = x0 + c[k][0] * px;
            v.pos[1] = y0 + c[k][1] * px;
            v.pos[2] = z0 + c[k][2] * px;
            v.uv[0] = uv[k][0] / 16.0f;
            v.uv[1] = uv[k][1] / 16.0f;
            out.push_back(v);
        }
    };
    // The body glows faintly and the sprouts brightly, enough to bloom, so
    // the light is seen to come from them; the sprouts are small, so even
    // bright they don't read as white blobs on the sea bed.
    const float body = 0.45f, sprout = 1.3f;
    for (int k = 0; k < count; ++k)
    {
        const Pickle &p = kClumps[count - 1][k];
        const float a = static_cast<float>(p.x), b = static_cast<float>(p.z);
        const float h = static_cast<float>(p.height), a1 = a + 4.0f, b1 = b + 4.0f;
        const float top[4] = {4.0f, 1.0f, 8.0f, 5.0f}, under[4] = {8.0f, 1.0f, 12.0f, 5.0f};
        quad({{a, h, b1}, {a1, h, b1}, {a1, h, b}, {a, h, b}}, 0.0f, 1.0f, 0.0f, top, body);
        quad({{a, 0.0f, b}, {a1, 0.0f, b}, {a1, 0.0f, b1}, {a, 0.0f, b1}}, 0.0f, -1.0f, 0.0f, under,
             body);
        // The sides, each from its own four columns of the band under row 5.
        const float sides[4][4][3] = {{{a, 0.0f, b1}, {a1, 0.0f, b1}, {a1, h, b1}, {a, h, b1}},
                                      {{a1, 0.0f, b1}, {a1, 0.0f, b}, {a1, h, b}, {a1, h, b1}},
                                      {{a1, 0.0f, b}, {a, 0.0f, b}, {a, h, b}, {a1, h, b}},
                                      {{a, 0.0f, b}, {a, 0.0f, b1}, {a, h, b1}, {a, h, b}}};
        const float normals[4][3] = {{0, 0, 1}, {1, 0, 0}, {0, 0, -1}, {-1, 0, 0}};
        for (int s = 0; s < 4; ++s)
        {
            const float u = 4.0f * static_cast<float>(s);
            const float r[4] = {u, 5.0f, u + 4.0f, 5.0f + h};
            quad(sides[s], normals[s][0], normals[s][1], normals[s][2], r, body);
        }
        // Two sprouts crossing over the middle of the top, five pixels tall.
        const float sprouts[2][4][3] = {
            {{a, h, b}, {a1, h, b1}, {a1, h + 5.0f, b1}, {a, h + 5.0f, b}},
            {{a, h, b1}, {a1, h, b}, {a1, h + 5.0f, b}, {a, h + 5.0f, b1}}};
        const float sproutUv[2][4] = {{0.0f, 0.0f, 4.0f, 5.0f}, {12.0f, 0.0f, 16.0f, 5.0f}};
        for (int s = 0; s < 2; ++s)
            quad(sprouts[s], 0.0f, 1.0f, 0.0f, sproutUv[s], sprout);
    }
}

// The flat far sea bed beyond the grid, out to the horizon.
void addFarFloor(Batches &batches)
{
    const float inner = static_cast<float>(kHalf) * kBlock;
    const float outer = 3500.0f;
    const float y = static_cast<float>(kDeepestTop + 1) * kBlock;
    const float rects[4][4] = {{-outer, -outer, outer, -inner},
                               {-outer, inner, outer, outer},
                               {-outer, -inner, -inner, inner},
                               {inner, -inner, outer, inner}};
    for (const float *r : rects)
    {
        const float xs[4] = {r[0], r[0], r[2], r[2]};
        const float zs[4] = {r[1], r[3], r[3], r[1]};
        for (int c = 0; c < 4; ++c)
        {
            Vertex v;
            v.pos[0] = xs[c];
            v.pos[1] = y;
            v.pos[2] = zs[c];
            v.normal[0] = 0.0f;
            v.normal[1] = 1.0f;
            v.normal[2] = 0.0f;
            v.uv[0] = xs[c] / kBlock;
            v.uv[1] = zs[c] / kBlock;
            v.color[0] = v.color[1] = v.color[2] = 0.95f;
            v.extra[0] = v.extra[1] = v.extra[2] = 0.0f;
            v.extra[3] = 1.0f;
            batches[SAND].push_back(v);
        }
    }
}

// ---------------------------------------------------------------------
// Boxes
// ---------------------------------------------------------------------
void cross3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

// One box's 24 corners (SeaCreatures::kCube's faces: the order and winding
// OpenGL draws them as quads, VulkanSeaLife's cube) in the world's
// coordinates (fishBox() drew them once with OpenGL's matrix stack doing
// this), where each lies in its picture, its colour and glow on each.
// Returns the highest corner's height.
float fishBox(const OceanWorld::Box &box, OceanWorld::LifeVertex out[24])
{
    const float *m = box.model; // column major
    // the 8 corners
    float corners[8][3];
    float top = -1e30f;
    for (int c = 0; c < 8; ++c)
    {
        const float p[3] = {(c & 1) ? box.hi[0] : box.lo[0], (c & 2) ? box.hi[1] : box.lo[1],
                            (c & 4) ? box.hi[2] : box.lo[2]};
        for (int k = 0; k < 3; ++k)
            corners[c][k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
        top = fmaxf(top, corners[c][1]);
    }
    // The normals of the +x, +y and +z faces: the columns of the inverse
    // transpose of the matrix's 3 x 3 corner (OpenGL's normal matrix, with
    // the camera's turn taken off again by the light shader), which are
    // the cross products of its columns over its determinant.
    const float a[3] = {m[0], m[1], m[2]}, b[3] = {m[4], m[5], m[6]}, c[3] = {m[8], m[9], m[10]};
    float axes[3][3];
    cross3(b, c, axes[0]);
    cross3(c, a, axes[1]);
    cross3(a, b, axes[2]);
    const float det = a[0] * axes[0][0] + a[1] * axes[0][1] + a[2] * axes[0][2];
    for (int k = 0; k < 3; ++k)
    {
        const float length =
            sqrtf(axes[k][0] * axes[k][0] + axes[k][1] * axes[k][1] + axes[k][2] * axes[k][2]);
        // (a box squashed flat has no inverse: its face keeps its own axis)
        const float s = length > 0.0f ? (det < 0.0f ? -1.0f : 1.0f) / length : 0.0f;
        for (int i = 0; i < 3; ++i)
            axes[k][i] = s != 0.0f ? axes[k][i] * s : (i == k ? 1.0f : 0.0f);
    }
    for (int v = 0; v < 24; ++v)
    {
        OceanWorld::LifeVertex &vertex = out[v];
        const SeaCreatures::Corner &k = SeaCreatures::kCube[v];
        const float *p = corners[(k.corner[0] > 0.5f ? 1 : 0) | (k.corner[1] > 0.5f ? 2 : 0) |
                                 (k.corner[2] > 0.5f ? 4 : 0)];
        for (int i = 0; i < 3; ++i)
        {
            vertex.pos[i] = p[i];
            vertex.normal[i] =
                axes[0][i] * k.normal[0] + axes[1][i] * k.normal[1] + axes[2][i] * k.normal[2];
            vertex.colour[i] = box.colour[i];
        }
        vertex.colour[3] = 255; // glColor3ub's alpha
        vertex.uv[0] =
            box.netU[0] + k.du[0] * box.netU[1] + k.du[1] * box.netU[2] + k.du[2] * box.netU[3];
        vertex.uv[1] =
            box.netV[0] + k.dv[0] * box.netV[1] + k.dv[1] * box.netV[2] + k.dv[2] * box.netV[3];
        vertex.glow = box.glow;
    }
    return top;
}

// ---------------------------------------------------------------------
// Sea life. Everything is built from boxes and animated by moving them.
// All the models face +z.
// ---------------------------------------------------------------------
// Extra lighting data for what follows: glow, no sway, no crystal light,
// full sky light.
void setGlow(float glow)
{
    glMultiTexCoord4f(GL_TEXTURE1, glow, 0.0f, 0.0f, 1.0f);
}

// Four 64x32 unfolded cube nets. The first three modulate the original
// colour. The muzzle has a dark lip and nostrils.
enum class Surface
{
    Scales,
    Stone,
    Skin,
    Crystal
};

// Use the creature cube net for one solid block. The game world is Y-up,
// so +Y (the third tile on row zero) is the lid. Side labels face out.
SeaCreatures::Picture tntPicture(const TexturePack::Pack *pack)
{
    PixelArt::Image side = PixelArt::blank(16), top = PixelArt::blank(16),
                    bottom = PixelArt::blank(16);
    constexpr const char *label[] = {"1110100010111", "0100110010010", "0100101010010",
                                     "0100100110010", "0100100010010"};
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
        {
            int red = x % 4 == 0 ? 145 : 212 + (y * 11 + x * 7) % 34;
            PixelArt::set(side, x, y, red, 38, 24);
            if (y >= 4 && y <= 10)
            {
                const int ink =
                    y >= 5 && y <= 9 && x >= 1 && x <= 13 && label[y - 5][x - 1] == '1' ? 26 : 235;
                PixelArt::set(side, x, y, ink, ink, ink);
            }
            PixelArt::set(bottom, x, y, y % 4 == 0 ? 142 : red, 32, 21);
        }
    top = bottom;
    for (int y = 6; y < 10; ++y)
        for (int x = 6; x < 10; ++x)
            PixelArt::set(top, x, y, 48, 42, 39);
    if (pack)
    {
        pack->standIn("tnt_side", TexturePack::Pack::Use::SOLID, side);
        pack->standIn("tnt_top", TexturePack::Pack::Use::SOLID, top);
        pack->standIn("tnt_bottom", TexturePack::Pack::Use::SOLID, bottom);
    }
    const int n = (std::min)(256, (std::max)({PixelArt::sizeOf(side), PixelArt::sizeOf(top),
                                              PixelArt::sizeOf(bottom)}));
    SeaCreatures::Picture net;
    net.width = 4 * n;
    net.height = 2 * n;
    net.rgba.resize(static_cast<size_t>(net.width * net.height * 4));
    const auto tile = [&](const PixelArt::Image &image, int col, int row) {
        const int size = PixelArt::sizeOf(image);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                const int u = (n - 1 - x) * size / n, v = (row == 1 ? n - 1 - y : y) * size / n;
                const int dst = ((row * n + y) * net.width + col * n + x) * 4;
                std::memcpy(&net.rgba[dst], &image[(v * size + u) * 4], 4);
            }
    };
    tile(bottom, 1, 0);
    tile(top, 2, 0);
    for (int col = 0; col < 4; ++col)
        tile(side, col, 1);
    return net;
}

// Keep the existing three cube nets in the first 64 columns. The rest
// holds cutout art for the two sides of the wings, jaws and feet.
constexpr int tourWidth = 256;
void dragonArt(SeaCreatures::Picture &pic)
{
    const auto put = [&](int x, int y, int r, int g, int b) {
        const size_t at = static_cast<size_t>((y * tourWidth + x) * 4);
        pic.rgba[at] = static_cast<unsigned char>(r);
        pic.rgba[at + 1] = static_cast<unsigned char>(g);
        pic.rgba[at + 2] = static_cast<unsigned char>(b);
        pic.rgba[at + 3] = 255;
    };
    // One scalloped silhouette. The ribs radiate from the wrist, and
    // fade from charcoal to slate along the translucent-looking web.
    constexpr float depth[] = {50, 45, 47, 34, 0};
    for (int x = 0; x < 80; ++x)
    {
        constexpr int ends[] = {0, 44, 69, 75, 79};
        const int panel = x < ends[1] ? 0 : x < ends[2] ? 1 : x < ends[3] ? 2 : 3;
        const float t =
            static_cast<float>(x - ends[panel]) / static_cast<float>(ends[panel + 1] - ends[panel]);
        const float edge =
            depth[panel] * (1 - t) + depth[panel + 1] * t - (panel == 0 ? 6.f : 16.f) * t * (1 - t);
        for (int z = 0; z < 64; ++z)
        {
            float d = static_cast<float>(z);
            bool spur = false;
            for (int i = 1; i < 4; ++i)
            {
                const float tip = static_cast<float>(ends[i]);
                const float length = std::hypot(tip, depth[i]);
                const float distance = fabsf(z * tip - x * depth[i]) / length;
                d = fminf(d, distance);
                // Three fingers extend past the scallops, on the same cutout.
                if (distance < 2.05f && x * x + z * z < (length + 6) * (length + 6))
                    spur = true;
            }
            if (z > edge && !spur)
                continue;
            // Quantise both light and mottling on a four-texel grid.
            const int bx = x / 4, bz = z / 4;
            const int shade = (d < 3   ? 0
                               : d < 7 ? 15
                                       : 30) +
                              ((bx * 11 + bz * 7 + bx * bz * 3) % 5) * 7;
            const bool rib = d < 1.9f - 0.009f * (x + z);
            // Guard columns prevent the opposite face from bleeding into
            // the tip even when a sampler rounds a boundary coordinate.
            if (x == 0 || x >= 79)
                continue;
            const int grey = z < 5 ? 27 : (rib || spur) ? 36 : 57 + shade / 2;
            for (int u : {64 + x, 144 + x})
                put(u, 63 - z, grey, grey + 2, grey + 8);
        }
    }
    // Teeth are inked into two transparent strips. The canine pair and
    // gaps are symmetric so a mirrored side reads the same from either side.
    for (int row = 0; row < 2; ++row)
    {
        const int n = row ? 5 : 6;
        for (int i = 0; i < n; ++i)
        {
            const int centre = (2 * i + 1) * 32 / n;
            const bool fang = i == 1 || i == n - 2;
            const int length = fang ? 13 : 10;
            for (int v = 0; v < length; ++v)
            {
                const int width = fang ? 3 : 2;
                for (int u = centre - width; u < centre + width; ++u)
                    for (int x : {64 + u, 191 - u})
                        put(x, 64 + row * 16 + 15 - v, u == centre - width ? 172 : 254,
                            u == centre - width ? 142 : 245, u == centre - width ? 132 : 222);
            }
        }
    }
    // The two cheek faces of the head net have opposite U directions.
    // A dark vertical slit divides two stepped amber highlights.
    constexpr const char *eye[] = {"...g", "..ay", ".#yy", "g#yy", "y#ya",
                                   "y#yg", "y#g.", "a#..", "g..."};
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x)
        {
            const int cheek = x < 16 ? 15 - x : x - 32;
            const int u = cheek - 7;
            const int v = 30 - y;
            const char pixel = (u >= 0 && u < 4 && v >= 0 && v < 9) ? eye[v][u] : '.';
            const int scale = (x / 3 + y / 2) % 4 * 6;
            if (cheek >= 1 && cheek <= 2 && y >= 22 && y <= 26)
                put(128 + x, 96 + y, 14, 13, 14);
            else if (y >= 16 && y < 18)
                put(128 + x, 96 + y, 21, 15, 17);
            else if (pixel == 'a')
                put(128 + x, 96 + y, 241, 179, 23);
            else if (pixel == 'g')
                put(128 + x, 96 + y, 177, 108, 10);
            else if (pixel == 'y')
                put(128 + x, 96 + y, 255, 222, 41);
            else if (pixel == '#')
                put(128 + x, 96 + y, 13, 9, 9);
            else
                put(128 + x, 96 + y, 40 + scale, 42 + scale, 49 + scale);
        }
    // Broad colour blocks wrap from the flanks onto the plated underside.
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x)
        {
            const bool belly = (y < 16 && x >= 16 && x < 32) || (y >= 16 && y < 19);
            const int band = (y < 16 ? y : x) / 4;
            const int light = ((x / 4 + y / 4 * 3) % 4) * 4;
            if (belly)
                put(192 + x, 64 + y, 77 + 9 * (band % 2), 78 + 9 * (band % 2), 84 + 9 * (band % 2));
            else
                put(192 + x, 64 + y, 38 + light, 40 + light, 46 + light);
        }
    // The mandible has its own dark lip, without the nostrils of the snout.
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x)
            put(192 + x, 96 + y, (y >= 16 && y < 20) ? 28 : 48, 45, 52);
    // Heel scales and a mirrored throat cutout in the last free columns.
    for (int y = 0; y < 32; ++y)
    {
        for (int x = 0; x < 64; ++x)
            put(64 + x, 96 + y, 43 + (x / 4 + y / 4) % 3 * 4, 44, 50);
        for (int u = 0; u < 16; ++u)
            if (std::abs(2 * y - 31) <= 2 * u + 1)
                for (int x : {224 + u, 255 - u})
                    put(x, y, 42 + 3 * u, 4, 14);
    }
}

SeaCreatures::Picture tourAtlas()
{
    SeaCreatures::Picture pic;
    pic.width = tourWidth;
    pic.height = 128;
    pic.rgba.resize(tourWidth * 128 * 4);
    for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 64; ++x)
        {
            int row = y % 32;
            int noise = (x * 47 + y * 73 + x * y * 17) % 29;
            int value = 255 - noise;
            if (y < 32)
            {
                int stagger = (x + ((row / 4) % 2) * 2) % 4;
                if (row % 4 == (stagger == 0 ? 2 : 3))
                    value -= 44;
            }
            else if (y < 64)
            {
                value -= ((x / 3 + y / 3 * 5) % 4) * 12;
            }
            else if (y < 96)
            {
                value = 255 - noise / 2 - ((x / 4 + y / 3) % 3) * 9;
            }
            int r = value, g = value, b = value;
            size_t at = static_cast<size_t>((y * tourWidth + x) * 4);
            for (int channel : {r, g, b, 255})
                pic.rgba[at++] = static_cast<unsigned char>(channel);
        }
    dragonArt(pic);
    return pic;
}

void mapSurface(OceanWorld::Box &box, int atlas, Surface surface)
{
    box.picture = atlas;
    box.netV[0] =
        static_cast<float>(surface == Surface::Crystal ? Surface::Stone : surface) * 0.25f;
    for (int axis = 1; axis <= 3; ++axis)
    {
        box.netU[axis] = 15.99f / tourWidth;
        // Keep the top and bottom texel centres inside this band without moving V1.
        box.netV[axis] = 0.125f - (axis == 2 ? 0.5f / 128 : 0.0f);
    }
}

// The sea life as boxes (OceanWorld::seaLife), with OpenGL's matrix stack,
// current colour and glow kept by hand: each call does to `matrix` what the
// OpenGL call of the same name did to the top of the stack (MatrixMath.h's
// translate, rotate and scale multiply on the right as they do), and box()
// is a box drawn with the matrix, colour and glow as they are now.
struct Life
{
    explicit Life(std::vector<OceanWorld::Box> &boxes) : out(boxes)
    {
        identity(matrix);
    }
    void push()
    {
        saved.emplace_back();
        std::memcpy(saved.back().data(), matrix, sizeof(matrix));
    }
    void pop()
    {
        std::memcpy(matrix, saved.back().data(), sizeof(matrix));
        saved.pop_back();
    }
    void translate(float x, float y, float z)
    {
        ::translate(matrix, x, y, z);
    }
    void rotate(float degrees, float x, float y, float z)
    {
        ::rotate(matrix, degrees, x, y, z);
    }
    void scale(float x, float y, float z)
    {
        ::scale(matrix, x, y, z);
    }
    void colour(const unsigned char rgb[3])
    {
        colour(rgb[0], rgb[1], rgb[2]);
    }
    void colour(int r, int g, int b)
    {
        current[0] = static_cast<unsigned char>(r);
        current[1] = static_cast<unsigned char>(g);
        current[2] = static_cast<unsigned char>(b);
    }
    void box(float x0, float y0, float z0, float x1, float y1, float z1)
    {
        OceanWorld::Box b;
        std::memcpy(b.model, matrix, sizeof(matrix));
        b.lo[0] = x0;
        b.lo[1] = y0;
        b.lo[2] = z0;
        b.hi[0] = x1;
        b.hi[1] = y1;
        b.hi[2] = z1;
        for (int k = 0; k < 3; ++k)
            b.colour[k] = current[k];
        b.glow = glow;
        if (atlas >= 0 && (glow == 0 || surface == Surface::Crystal))
            mapSurface(b, atlas, surface);
        out.push_back(b);
    }
    // A box of a block game's model (SeaCreatures.h) on a part whose matrix
    // is `part`, wearing `picture`: white, so the picture shows as it is;
    // with none (-1), in the colour as it is now.
    void box(const float part[16], int kind, const SeaCreatures::Box &from, int picture)
    {
        OceanWorld::Box b;
        multiply(matrix, part, b.model);
        // A fin (no depth in the game) is given a hair's thickness, its two
        // faces a little apart: the one nearer the eye is in front, and
        // where its texels are see-through the other shows through from
        // behind, as the game shows it, without the two fighting over the
        // depth.
        const float hair = 0.05f; // game pixels either side
        for (int k = 0; k < 3; ++k)
        {
            const bool flat = from.size[k] == 0.0f;
            b.lo[k] = from.origin[k] - (flat ? hair : 0.0f);
            b.hi[k] = from.origin[k] + from.size[k] + (flat ? hair : 0.0f);
            b.colour[k] = picture >= 0 ? 255 : current[k];
        }
        b.glow = glow;
        b.picture = picture;
        if (picture < 0)
        {
            out.push_back(b);
            return;
        }
        const float across = 1.0f / static_cast<float>(SeaCreatures::layoutWidth(kind));
        const float down = 1.0f / static_cast<float>(SeaCreatures::layoutHeight(kind));
        b.netU[0] = static_cast<float>(from.u) * across;
        b.netV[0] = static_cast<float>(from.v) * down;
        for (int k = 0; k < 3; ++k)
        {
            b.netU[k + 1] = from.size[k] * across;
            b.netV[k + 1] = from.size[k] * down;
        }
        out.push_back(b);
    }

    std::vector<OceanWorld::Box> &out;
    int atlas = -1;
    Surface surface = Surface::Stone;
    float matrix[16];
    std::vector<std::array<float, 16>> saved;
    unsigned char current[3] = {255, 255, 255};
    float glow = 0.0f;
    std::vector<float> parts; // a model's part matrices, kept with their memory
};

// The show uses the same instanced, depth-tested boxes as the sea life.
// Times are local to the show, never the wall clock or the frame number.
// A flat cutout can use the same cube batch as the moving body. Set only
// the two UV axes of its broad faces; no separate geometry per pixel.
void dragonTile(Life &life, float x, float y, int u, float w, int v, float h)
{
    if (life.atlas < 0)
        return;
    auto &b = life.out.back();
    b.picture = life.atlas;
    b.colour[0] = b.colour[1] = b.colour[2] = 255;
    for (int i = 1; i <= 3; ++i)
        b.netU[i] = b.netV[i] = 0;
    b.netU[0] = (x + 0.5f) / tourWidth;
    b.netV[0] = (y + 0.5f) / 128;
    b.netU[u] = w / tourWidth;
    b.netV[v] = h / 128;
}

void dragonCube(Life &life, int column, int row = 96)
{
    if (life.atlas < 0)
        return;
    auto &b = life.out.back();
    b.colour[0] = b.colour[1] = b.colour[2] = 255;
    b.netU[0] = static_cast<float>(column) / tourWidth;
    b.netV[0] = static_cast<float>(row) / 128;
    for (int axis = 1; axis <= 3; ++axis)
    {
        b.netU[axis] = 15.99f / tourWidth;
        b.netV[axis] = 15.99f / 128;
    }
}
void dragonTeeth(Life &life, bool lower)
{
    if (life.atlas < 0)
        return;
    // Each lateral face carries a row. The top, bottom and ends
    // sample the clear border of the strip.
    life.push();
    if (lower)
        life.rotate(180, 0, 0, 1);
    const float root = lower ? -0.18f : -0.75f;
    const float half = lower ? 1.25f : 1.31f;
    life.box(-half, root - (lower ? 0.48f : 0.5f), lower ? -5.1f : -5.91f, half, root,
             lower ? -2.f : -2.25f);
    dragonTile(life, 64, lower ? 80.f : 64.f, 3, 63.5f, 2, 15);
    life.pop();
}

// Local -Z faces the train. The head leads the dive, then banks past the rider.
void flyDragon(Life &life, float age)
{
    // Dimensions in the neutral pose, before applying the uniform world scale.
    constexpr int tailSegments = 5, neckSegments = 3;
    // Match the neck to the first three tail segments, from the torso outward.
    constexpr auto spineRadius = [](int segment) {
        return 1.29f - 0.184f * static_cast<float>(segment);
    };
    constexpr float torso = 8.5f, tailStep = 4.25f, reach = 18.6f;
    constexpr float shoulder = 1.6f, upperArm = 8.4f, forearm = 8.6f, wingTip = 23;
    static_assert(2 * (shoulder + upperArm + forearm + wingTip) >
                  reach + torso - 3 + tailSegments * tailStep);
    // Integrate a unit tangent backwards from the arch. The climb and dive
    // share one speed budget with forward travel, including on replay.
    constexpr float speed = 27.f, turnRate = -0.14f;
    constexpr float crest = 1.04f;
    const float before = std::fmax(0.f, -age);
    const float approach = TourShow::fade(before, 0.f, 1.6f);
    float forestX = 0, forestY = 0, forestZ = 0;
    if (before > 0)
    {
        // Fixed midpoint intervals keep the same arc on every sample. Beyond
        // 1.6 the tangent is constant, so the last step covers the straight leg.
        constexpr int samples = 40;
        constexpr float step = 1.6f / samples;
        for (int i = 0; i <= samples; ++i)
        {
            const float start = static_cast<float>(i) * step;
            if (start >= before)
                break;
            const float dt = i == samples ? before - start : std::fmin(step, before - start);
            const float t = start + 0.5f * dt;
            const float yaw = 0.56f * TourShow::fade(t, 0.f, 1.6f);
            const float pitch = t < crest ? 0.82f * sinf(3.14159f * t / crest)
                                          : -0.94f * TourShow::fade(t, crest, crest + 0.4f);
            const float horizontal = speed * dt * cosf(pitch);
            forestX -= horizontal * sinf(yaw);
            forestY += speed * dt * sinf(pitch);
            forestZ += horizontal * cosf(yaw);
        }
    }
    constexpr float turnDuration = 1.25f;
    const float turnTime = std::clamp(age, 0.f, turnDuration);
    // Ramp angular velocity at both ends. The centre follows the same
    // constant-speed arc while the long wings ease into and out of the turn.
    constexpr float ramp = 0.26f;
    const float edge = std::fmin(turnTime, turnDuration - turnTime);
    const float eased = edge < ramp ? edge * edge / (2 * ramp) : edge - ramp / 2;
    const float halfTurn = eased * turnDuration / (turnDuration - ramp);
    const float heading =
        turnRate * (turnTime < turnDuration / 2 ? halfTurn : turnDuration - halfTurn);
    const float angle = turnRate * turnTime;
    const float straight = speed * (std::fmax(age, 0.f) - turnTime);
    const float dx = speed / turnRate * (cosf(angle) - 1) - straight * sinf(angle);
    const float dz = -speed / turnRate * sinf(angle) - straight * cosf(angle);
    const float bank = TourShow::fade(age, 0.f, 1.05f);
    life.push();
    // Recover from the dive on the first downstroke. No sustained climb.
    const float stroke = 2.95f * age + 1.68f;
    // The head leads the escape. The pelvis and tail follow later.
    const float pullUp = TourShow::fade(age, 0.62f, 1.84f);
    const float glide = TourShow::fade(age, -0.32f, 0.65f);
    const float level = TourShow::fade(age, 0.18f, 0.94f);
    const float rise = 0.44f * (1 - cosf(2.65f * std::fmax(age, 0.f))) * glide;
    // The wings cycle faster than the body, with the outer joints following.
    const float phase = 5.7f * age + 4.25f;
    // Spend more time lifting and folding the wings than driving them down.
    const float flap = phase - 0.13f * sinf(phase);
    const float recovery = 0.5f + 0.5f * cosf(flap - 0.42f);
    const float turn = sinf(3.14159f * bank);
    const float roll = 14 * approach - 10 * turn + 3 * sinf(stroke) * glide;
    // The shoulder dips under the raised wings. Counter the pitch at the neck
    // so the snout stays aimed at the arch through the last approach stroke.
    const float heavePitch = -2.1f * sinf(flap - 0.18f);
    // Carry the final downstroke over the chase camera, then release it out at sea.
    const float clearance = TourShow::fade(age, 1.52f, 2.28f) - TourShow::fade(age, 2.6f, 3.4f);
    const float drive = sinf(flap);
    const float elbow = sinf(flap - 0.48f);
    const float wrist = sinf(flap - 0.95f);
    life.translate(forestX + dx, 14 + forestY + rise, 1.68f + reach * 1.28f + dz + forestZ);
    life.rotate(57.29578f * (heading - 0.56f * approach), 0, 1, 0);
    life.rotate(roll, 0, 0, 1);
    const float dip = sinf(3.14159f * std::fmin(before / crest, 1.f));
    life.rotate(5 * pullUp - 8 * dip * dip + heavePitch, 1, 0, 0);
    life.scale(1.28f, 1.28f, 1.28f);
    life.colour(42, 44, 49);
    life.box(-1.95f, -1.62f, -3, 1.95f, 1.84f, 1.75f);
    dragonCube(life, 192, 64);
    for (int i = 0; i < 2; ++i)
    {
        const float z = static_cast<float>(i) * 2.f - 1.8f;
        life.colour(76, 78, 83);
        life.box(-0.25f, 1.84f, z, 0.25f, 2.59f, z + 0.9f);
    }
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.translate(shoulder, 1.02f, -2.15f);
        // Open the outside shoulder into the turn, retaining the wrist sweep.
        const float outside = side > 0 ? 0.34f * turn : 0;
        life.rotate(-12 * outside, 1, 0, 0);
        // The elbow sweeps back, then the wrist folds towards the head.
        const float beat = 12 * drive + 17 * clearance;
        life.rotate(-5 * (1 - glide) + beat, 0, 0, 1);
        for (int bone = 0; bone < 2; ++bone)
        {
            const float span = bone ? forearm : upperArm;
            life.push();
            life.rotate(bone ? 39.f - 19 * glide + 8 * elbow : 45.f - 11 * glide, 0, 0, 1);
            life.rotate(bone ? 12.f + 7 * elbow + 12 * recovery
                             : -37.f + 10 * glide - 10 * recovery,
                        0, 1, 0);
            life.colour(36, 38, 43);
            life.box(-0.24f, -0.55f, -0.6f, span + 0.24f, 0.55f, 0.6f);
            life.colour(71, 73, 78);
            life.box(0, -0.12f, 0, span, 0.12f, 7.88f);
            auto &web = life.out.back();
            const auto &root = life.saved.back();
            for (int a = 0; a < 3; ++a)
                web.model[8 + a] = root[8 + a] * 0.54f - root[4 + a] * 0.09f;
            life.pop();
            // Advance to the transformed endpoint without accumulating the bone rotation.
            for (int axis = 0; axis < 3; ++axis)
                life.matrix[12 + axis] += span * web.model[axis];
        }
        // Sweep the outer panel back on recovery, then open it for the power stroke.
        life.rotate(-29 - 3 * outside - 23 * recovery, 0, 1, 0);
        life.rotate(36 - 19 * glide - 12 * outside + 8 * cosf(flap - 0.95f), 1, 0, 0);
        life.rotate(5 + 12 * outside + 14 * wrist - 6 * drive, 0, 0, 1);
        // A single moving wing tip replaces forty strips and separate ribs.
        const float curl = sinf(flap - 1.34f);
        life.colour(71, 73, 78);
        life.box(-0.34f, 0, 0, wingTip, 0, 16.4f + curl);
        // Keep the wrist seam fixed while sweeping the tip behind the arm.
        auto sweep = [&]() {
            auto &wing = life.out.back();
            for (int axis = 0; axis < 3; ++axis)
                wing.model[axis] += (-0.01f + 0.04f * outside) * wing.model[8 + axis];
        };
        sweep();
        // A whole 80 texels per face, with no half-texel overrun into the
        // next wing root at the tip.
        dragonTile(life, 63.5f, 0, 1, 80, 3, 63);
        // The leading spar shares the web transform, including when seen edge-on.
        life.colour(36, 38, 45);
        life.box(0, -0.47f, -0.28f, wingTip * 0.99f, 0.47f, 0.54f);
        sweep();
        // A thumb on the wrist keeps its silhouette when viewed edge on.
        life.rotate(-23 + 11 * curl, 0, 1, 0);
        life.colour(108, 99, 85);
        life.box(-0.4f, -0.44f, -1.18f, 0.4f, 0.44f, 0.24f);
        life.pop();
    }
    life.push();
    // The waist follows the bank before the motion reaches the tail.
    life.translate(0, 0, 1.36f);
    life.rotate(-6 * bank + 3 * sinf(stroke - 0.5f), 0, 1, 0);
    life.rotate(9 * glide * (1 - level) + 5 * pullUp + (4 - 2 * level) * cosf(stroke - 0.5f), 1, 0,
                0);
    constexpr float waist = torso - 3 - 1.36f;
    life.colour(42, 44, 49);
    life.box(-1.72f, -1.46f, -0.32f, 1.72f, 1.57f, waist);
    dragonCube(life, 192, 64);
    life.colour(76, 78, 83);
    life.box(-0.25f, 1.57f, 1.2f, 0.25f, 2.27f, 2.1f);
    // Hips ride on the pelvis. Knees fold forward while the hocks travel aft.
    // Angles are relative to the waist. Convert to joint rotations down the chain.
    const float tuck = TourShow::fade(age, 0.f, 0.66f);
    const float fold = TourShow::fade(age, 0.1f, 0.79f);
    const float trail = TourShow::fade(age, 0.19f, 1.28f);
    const float sway = (1 - 0.8f * tuck) * sinf(stroke - 0.7f);
    const float thigh = 24 + 18 * tuck + 4 * sway;
    const float shin = -43 - 49 * fold + 3 * sway;
    const float foot = 65 - 56 * trail + 2 * sway;
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.translate(1.77f, -0.74f, waist - 1.2f);
        life.rotate(thigh, 1, 0, 0);
        life.colour(48, 50, 55);
        life.box(-0.7f, -2.65f, -0.88f, 1, 0.6f, 0.88f);
        life.translate(0, -2.25f, 0);
        life.rotate(shin - thigh, 1, 0, 0);
        life.colour(57, 59, 64);
        life.box(-0.52f, -2.82f, -0.65f, 0.84f, 0.48f, 0.65f);
        life.translate(0.12f, -2.65f, 0);
        life.rotate(foot - shin, 1, 0, 0);
        // Point the textured foot and its toes along local +Z, toward the tail.
        life.scale(1, 1, -1);
        life.colour(48, 50, 55);
        life.box(-0.68f, -1.16f, -1.32f, 0.92f, 0.25f, 0.36f);
        dragonCube(life, 64);
        for (int toe = -1; toe <= 1; ++toe)
        {
            life.push();
            life.translate(0.12f + toe * 0.53f, -0.58f, -1.16f);
            life.rotate((-15 + 10 * trail) * toe, 0, 1, 0);
            life.rotate(14 - 20 * trail, 1, 0, 0);
            life.colour(114, 105, 91);
            life.box(-0.19f, -0.26f, toe == 0 ? -1.65f : -1.26f, 0.19f, 0.26f, 0.23f);
            life.pop();
        }
        life.pop();
    }
    life.translate(0, 0, waist);
    for (int i = 0; i < tailSegments; ++i)
    {
        float k = static_cast<float>(i);
        const float r = spineRadius(i);
        life.rotate((7 - 4 * glide) * sinf(2.1f * age - k * 0.72f) - (7 - 2 * glide) * bank, 0, 1,
                    0);
        // Let the stroke travel down the tail without accumulating an upward bend.
        const float delay = age - 0.32f - 0.16f * k;
        const float ripple =
            TourShow::fade(delay, 0.f, 0.27f) - TourShow::fade(delay, 0.27f, 0.76f);
        const float wave = cosf(stroke - 1.3f - k * 0.75f);
        life.rotate((4 - bank) * wave + 3 * ripple - bank * (1 - level) * (2.1f + 0.4f * k) -
                        (2 + 2 * k) * TourShow::fade(age - k * 0.16f, 0.35f, 1.56f),
                    1, 0, 0);
        life.colour(42, 44, 49);
        life.box(-r, -r, -0.38f, r, r, tailStep);
        dragonCube(life, 192, 64);
        life.colour(80, 82, 87);
        for (float z : {0.f, tailStep / 2})
        {
            life.push();
            life.translate(0, r - 0.12f, z);
            life.rotate(32, 1, 0, 0);
            life.box(-0.21f, -0.15f, -0.31f, 0.21f, 0.88f - 0.025f * k, 0.31f);
            life.pop();
        }
        life.translate(0, 0, tailStep);
    }
    life.pop();
    // Distribute the remaining reach across the neck, preserving contact.
    const float arch = TourShow::fade(age, 0.02f, 0.84f);
    life.translate(0, 0, -2);
    life.rotate(18 * arch + 8 * pullUp - heavePitch * 0.88f, 1, 0, 0);
    const float look = TourShow::fade(age, -1.5f, -0.8f) - TourShow::fade(age, -0.8f, 0.f);
    life.rotate(6 * look - 4 * turn, 0, 1, 0);
    constexpr float headScale = 0.91f;
    constexpr float neckStep = (reach - 2 - 6.9f * headScale) / neckSegments;
    for (int i = 0; i < neckSegments; ++i)
    {
        life.translate(0, 0, -neckStep);
        // The impulse reaches the skull first, then the joints towards the chest.
        const float lag = age - 0.065f * static_cast<float>(neckSegments - i);
        const float flex = TourShow::fade(lag, 0.f, 0.17f) - TourShow::fade(lag, 0.17f, 0.52f);
        life.rotate(-3.3f * (1 - level) - (6 + 2 * pullUp) * arch - 1.8f * flex +
                        (3 - 2.15f * level) * sinf(2.65f * age + static_cast<float>(i)),
                    1, 0, 0);
        life.push();
        const float r = spineRadius(i);
        life.colour(49, 51, 56);
        life.box(-r, -r, -0.55f, r, r, neckStep + 0.25f);
        dragonCube(life, 192, 64);
        life.colour(42, 43, 47);
        life.rotate(4, 1, 0, 0);
        life.box(-0.21f, r - 0.12f, -0.2f, 0.21f, r + 0.84f, neckStep * 0.54f);
        life.pop();
    }
    life.rotate(-0.75f * roll, 0, 0, 1);
    life.rotate(-4 * bank + 5 * look - 5 * turn, 0, 1, 0);
    // Briefly compress the neck on impact, then let the head lead the exit.
    const float recoil = TourShow::fade(age, 0.f, 0.15f) - TourShow::fade(age, 0.15f, 0.48f);
    life.rotate(-14 * arch + 6 * pullUp - 8 * recoil, 1, 0, 0);
    life.scale(headScale * 1.06f, headScale * 1.04f, headScale * 1.15f);
    life.colour(46, 48, 53);
    // One uninterrupted plane from the skull to the end of the upper jaw.
    life.box(-1.36f, -0.76f, -6, 1.36f, 1.65f, 1);
    dragonCube(life, 128);
    dragonTeeth(life, false);
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        // Keep the short horn tips behind the eyes and swept back over the neck.
        life.translate(1.02f, 1.48f, 0.36f);
        life.rotate(58, 1, 0, 0);
        life.colour(58, 56, 54);
        life.box(-0.26f, -0.22f, -0.28f, 0.26f, 1.32f, 0.28f);
        life.pop();
    }
    life.push();
    // Half-angle bisects the open jaw so the throat meets both lips.
    life.translate(0, -0.78f, -0.48f);
    const float gape = 31 + 6 * TourShow::fade(age, -0.12f, 0.44f) + 9 * pullUp;
    life.rotate(-gape / 2, 1, 0, 0);
    if (life.atlas >= 0)
    {
        // Limit the throat to the hinge so the space between the teeth stays open.
        constexpr float depth = 0.84f;
        const float h = depth * tanf(gape * 0.00872664626f);
        life.box(-1.08f, -h, -depth, 1.08f, h, 0);
        dragonTile(life, 224, 0, 3, 15.5f, 2, 31);
    }
    life.rotate(-gape / 2, 1, 0, 0);
    // Turn the lip toward the upper jaw and anchor the teeth on its rim.
    life.push();
    life.rotate(180, 0, 0, 1);
    if (life.atlas >= 0)
        life.colour(255, 255, 255);
    else
        life.colour(41, 43, 48);
    life.box(-1.31f, -0.18f, -5.26f, 1.31f, 0.74f, 0.62f);
    dragonCube(life, 192);
    life.surface = Surface::Scales;
    life.pop();
    dragonTeeth(life, true);
    life.colour(115, 24, 42);
    life.box(-0.96f, 0.17f, -5.08f, 0.96f, 0.22f, -0.1f);
    life.pop();
    life.pop();
}

using ScenePoint = std::array<float, 3>;
// A timber siding on the cliff side. Cart and rails use the same path,
// parameterised by the time the front car passes each landmark.
ScenePoint siding(float s)
{
    float p[3], q[3];
    TourShow::railPoint(s, p);
    TourShow::railPoint(s + 0.01f, q);
    const float dx = q[0] - p[0], dz = q[2] - p[2];
    const float offset = 6.4f + 7 * TourShow::fade(s, 35.75f, 37.15f);
    const float k = offset / std::hypot(dx, dz);
    return {p[0] + dz * k, p[1], p[2] - dx * k};
}

void pathFrame(Life &life, const ScenePoint &p, const ScenePoint &q, bool pitch)
{
    life.push();
    life.translate(p[0], p[1], p[2]);
    const float x = q[0] - p[0], z = q[2] - p[2];
    life.rotate(57.29578f * atan2f(x, z), 0, 1, 0);
    if (pitch)
        life.rotate(-57.29578f * atan2f(q[1] - p[1], std::hypot(x, z)), 1, 0, 0);
}

// Keep the 12 pixel opening one land block wide. Reuse the engine cart's
// panels and skin, but batch the moving prop with the other tour boxes.
constexpr float cartPixel = WorldShape::kLandBlock / 12.f;
void mineChase(Life &life, float t, int tnt, int cart)
{
    if (t < 29 || t > 39)
        return;
    constexpr float end = 37.15f, hit = 36.12f;
    const float age = t - hit;
    auto p = siding(33.45f);
    // A loading platform and a stop at the start of the siding.
    pathFrame(life, p, siding(33.5f), false);
    life.colour(107, 67, 39);
    life.box(-2.5f, -0.8f, -1, 4.4f, -0.35f, 4);
    life.box(-2.2f, 0, -0.8f, 2.2f, 1.4f, -0.15f);
    for (float x : {-2.1f, 3.9f})
    {
        life.box(x - 0.22f, -1, 0, x + 0.22f, 6.4f, 0.6f);
        life.box(x - 0.22f, -1, 3, x + 0.22f, 6.4f, 3.6f);
    }
    life.colour(80, 54, 41);
    life.box(-2.6f, 6.2f, -1, 4.5f, 6.9f, 4.3f);
    life.pop();
    for (int i = 1; i <= 74; ++i)
    {
        const auto q = siding(33.45f + 0.05f * static_cast<float>(i));
        const float length = std::hypot(q[0] - p[0], q[1] - p[1], q[2] - p[2]);
        pathFrame(life, p, q, true);
        life.colour(137, 88, 46);
        life.box(-2.2f, -0.55f, -0.08f, 2.2f, -0.18f, length + 0.08f);
        life.colour(188, 134, 72);
        life.box(-2.35f, -0.18f, -0.4f, 2.35f, 0.06f, 0.4f);
        life.colour(146, 144, 135);
        for (float x : {-1.3f, 1.3f})
            life.box(x - 0.14f, 0, -0.08f, x + 0.14f, 0.24f, length + 0.08f);
        life.pop();
        if (i % 6 == 1)
        {
            pathFrame(life, p, q, false);
            life.colour(92, 56, 32);
            for (float x : {-1.6f, 1.6f})
                life.box(x - 0.38f, -92, -0.38f, x + 0.38f, -0.3f, 0.38f);
            life.pop();
        }
        p = q;
    }
    pathFrame(life, p, siding(end + 0.02f), false);
    // Local flash on the tunnel frame. No extra light pass or full-screen flash.
    const float flashAge = static_cast<float>(TourShow::elapsedAt(t) - TourShow::elapsedAt(hit));
    const float heat = flashAge < 0 ? 0.f : 1 - TourShow::fade(flashAge, 0.04f, 0.42f);
    life.glow = 0.86f * heat;
    life.colour(33 + static_cast<int>(218 * heat), 27 + static_cast<int>(129 * heat), 29);
    life.box(-3, -1, 1, 3, 6, 2);
    for (int sign : {-1, 1})
    {
        const float x = 3.4f * static_cast<float>(sign);
        life.colour(123 + static_cast<int>(121 * heat), 75 + static_cast<int>(83 * heat), 41);
        life.box(x - 0.6f, -2, -1, x + 0.6f, 6, 2);
        life.colour(91 + static_cast<int>(125 * heat), 87 + static_cast<int>(58 * heat), 85);
        life.box(x - 1, -12, 2, x + 1, 8, 5);
    }
    // Break the lintel at the centre. Each half pivots about its outer post.
    life.colour(163 + static_cast<int>(90 * heat), 104 + static_cast<int>(72 * heat), 54);
    for (int sign : {-1, 1})
    {
        const float side = static_cast<float>(sign);
        const float fall = TourShow::fade(flashAge, sign < 0 ? 0.08f : 0.15f, 0.73f);
        life.push();
        life.translate(3.4f * side, 6.2f, 0.4f);
        life.rotate(69 * side * fall, 0, 0, 1);
        life.translate(-1.2f * side, 0, 0);
        life.box(-2.2f, -0.6f, -1.6f, 2.2f, 0.6f, 1.6f);
        life.pop();
    }
    life.glow = 0;
    // Hot splinters shoot out ahead of the slower smoke, then arc down.
    if (flashAge > 0 && flashAge < 0.85f)
    {
        for (int i = 0; i < 26; ++i)
        {
            const float a = static_cast<float>(i) * 2.4f;
            const float dt = flashAge - 0.012f * static_cast<float>(i % 6);
            if (dt <= 0 || dt >= 0.77f)
                continue;
            const float speed = 16 + static_cast<float>(i % 7) * 2;
            const float r = 0.16f * (1 - TourShow::fade(dt, 0.24f, 0.77f));
            for (int j = 0; j < 3; ++j)
            {
                const float u = dt - 0.019f * static_cast<float>(j);
                if (u <= 0)
                    continue;
                const float x = speed * cosf(a) * u;
                const float y = 3 + u * (9 + speed * sinf(a) - 19 * u);
                const float z = -1 - u * (10 + static_cast<float>(i % 9));
                const float half = r * (1 - 0.25f * static_cast<float>(j));
                life.colour(255, 221 - 45 * j, 105 - 30 * j);
                life.glow = (2.4f - 0.6f * static_cast<float>(j)) * r / 0.16f;
                life.box(x - half, y - half, z - half, x + half, y + half, z + half);
            }
        }
        life.glow = 0;
    }
    if (age >= 0 && age < 1.6f)
    {
        // A short hot centre, then pale expanding smoke and tumbling rock.
        for (int i = 0; i < 66; ++i)
        {
            const float a = static_cast<float>(i) * 2.4f;
            const bool rock = i >= 42;
            const float dt = age - 0.025f * static_cast<float>(i % 7);
            if (dt < 0)
                continue;
            const float duration = rock ? 1.2f : 0.65f + 0.08f * static_cast<float>(i % 9);
            if (dt >= duration)
                continue;
            const float u = dt / duration;
            const float reach = (1 - (1 - u) * (1 - u)) * (4 + static_cast<float>(i % 6));
            life.push();
            life.translate(reach * cosf(a),
                           3 + reach * sinf(a) + (rock ? dt * (10 - 20 * dt) : 5 * dt),
                           -2 - reach * (0.45f + 0.15f * static_cast<float>(i % 5)));
            if (rock)
                life.rotate(a * 78 + dt * 350, 1, 1, 0);
            const float r = (rock ? 0.54f : 1.28f) * TourShow::fade(u, 0, 0.16f) *
                            (1 - TourShow::fade(u, 0.38f, 1));
            const int grey = 172 + i % 5 * 19;
            bool puff = false;
            if (rock)
                life.colour(92, 78, 68);
            else if (dt < 0.18f || (i % 3 == 0 && dt < 0.46f))
            {
                life.glow = 2.3f * (1 - TourShow::fade(dt, 0.13f, 0.46f));
                life.colour(255, 105 + i % 6 * 23, 49);
            }
            else
            {
                // Thin stepped puffs break up the silhouette of the blast.
                life.colour(grey, grey, grey);
                puff = true;
                life.glow = 0.18f;
                life.box(-r, -0.53f * r, -0.12f * r, r, 0.53f * r, 0.12f * r);
                life.box(-0.57f * r, -r, -0.1f * r, 0.57f * r, r, 0.1f * r);
            }
            if (!puff)
            {
                // Late embers cool and contract instead of hanging as oversized solid cubes.
                const float size = rock ? r : r * (1 - 0.86f * TourShow::fade(dt, 0.16f, 0.39f));
                life.box(-size, -size, -size, size, size, size);
            }
            life.glow = 0;
            life.pop();
        }
    }
    life.pop();
    if (age >= 0)
        return;
    // Park under the loading roof until the train reaches the siding.
    const float launch = std::clamp(t - 33.5f, 0.f, 0.4f);
    const float s = 33.55f + 1.25f * launch * launch + fmaxf(0, t - 33.9f) +
                    0.36f * TourShow::fade(t, 33.9f, 34.65f) +
                    (end - hit - 0.21f) * TourShow::fade(t, 35.1f, hit);
    pathFrame(life, siding(s), siding(s + 0.01f), true);
    life.push();
    life.translate(0, 0.24f, 0);
    life.scale(cartPixel, cartPixel, cartPixel);
    if (cart >= 0)
        life.colour(255, 255, 255);
    else
        life.colour(150, 154, 160);
    const auto skin = [&](float v, float height) {
        if (cart < 0)
            return;
        auto &b = life.out.back();
        b.picture = cart;
        b.netU[0] = 0;
        b.netV[0] = v / 32;
        b.netU[1] = 16.f / 64;
        b.netU[2] = height / 64;
        b.netU[3] = 2.f / 64;
        b.netV[1] = 16.f / 32;
        b.netV[2] = height / 32;
        b.netV[3] = 2.f / 32;
    };
    // Turn the floor's 16x16 inner and outer faces upwards and downwards.
    life.push();
    life.translate(0, 1, 0);
    life.rotate(-90, 1, 0, 0);
    life.box(-8, -10, -1, 8, 10, 1);
    skin(10, 16);
    life.pop();
    for (const auto &panel : TrainModel::cartPanels)
    {
        life.push();
        life.rotate(90.f * panel.turns, 0, 1, 0);
        life.translate(0, 6, panel.z + 1);
        life.rotate(180, 0, 0, 1);
        life.box(-8, -4, -1, 8, 4, 1);
        skin(0, 8);
        life.pop();
    }
    life.pop();
    const float fuse = TourShow::fade(t, 34.55f, hit);
    const float flash = fuse * (0.5f + 0.5f * cosf(24 * age + 3 * age * age));
    life.glow = flash * 1.5f;
    constexpr float half = WorldShape::kLandBlock * 0.5f;
    // Recess the charge three pixels below the lip, keeping its band visible.
    constexpr float deck = 0.24f + 7 * cartPixel;
    if (tnt >= 0)
        life.colour(255, 255, 255);
    else
        life.colour(218, 36, 21);
    life.box(-half, deck, -half, half, deck + WorldShape::kLandBlock, half);
    if (tnt >= 0)
    {
        auto &cube = life.out.back();
        cube.picture = tnt;
        cube.netU[0] = cube.netV[0] = 0;
        for (int axis = 1; axis <= 3; ++axis)
        {
            cube.netU[axis] = 0.25f;
            cube.netV[axis] = 0.5f;
        }
    }
    life.glow = 0;
    life.pop();
}

// An expanding flock clears the flight path before the dragon dives.
// Use seconds from impact so changes to rail speed cannot stall a wingbeat.
void startledFlock(Life &life, float seconds)
{
    if (seconds < -2.65f || seconds > 1.1f)
        return;
    for (int i = 0; i < 12; ++i)
    {
        const float k = static_cast<float>(i);
        const float age = seconds + 2.65f - 0.056f * k;
        if (age < 0 || age > 3.1f)
            continue;
        const float phase = 4.7f * k;
        const float size = (0.85f + 0.14f * sinf(phase)) * TourShow::fade(age, 0, 0.18f) *
                           (1 - TourShow::fade(age, 2.4f, 3.1f));
        const float speed = 11 + 5 * cosf(k * 2.3f);
        life.push();
        life.translate(-36 + 6 * sinf(phase) + speed * age,
                       15 + 3 * cosf(phase) + (18 + 4 * sinf(k * 2)) * age - 2 * age * age,
                       16 + 5 * sinf(k * 1.8f) + (6 + 6 * cosf(k)) * age);
        life.rotate(54 + 18 * sinf(phase), 0, 1, 0);
        life.rotate(-23 + 8 * age, 1, 0, 0);
        life.scale(size, size, size);
        life.colour(41, 55, 73);
        life.box(-0.28f, -0.24f, -0.94f, 0.28f, 0.24f, 0.74f);
        life.colour(220, 201, 145);
        life.box(-0.17f, -0.07f, 0.73f, 0.17f, 0.11f, 1.06f);
        const float beat = phase + (20 + 1.5f * cosf(k)) * age;
        for (int sign : {-1, 1})
        {
            life.push();
            const float side = static_cast<float>(sign);
            life.rotate(side * (8 + 44 * sinf(beat)), 0, 0, 1);
            life.colour(58, 78, 97);
            life.box(side < 0 ? -1.22f : 0, -0.10f, -0.35f, side < 0 ? 0 : 1.22f, 0.10f, 0.4f);
            life.translate(1.2f * side, 0, 0);
            life.rotate(side * (-14 + 21 * sinf(beat - 1)), 0, 0, 1);
            life.colour(33, 44, 62);
            life.box(side < 0 ? -0.91f : 0, -0.07f, -0.58f, side < 0 ? 0 : 0.91f, 0.07f, 0.13f);
            life.pop();
        }
        life.pop();
    }
}

void tourArch(Life &life, float t)
{
    if (t < 35 || t > 45)
        return;
    float a[3], b[3];
    float u = TourShow::position(42.3f);
    ridePoint(u, 3, a);
    ridePoint(u + 0.01f, 3, b);
    life.push();
    life.translate(a[0], a[1], a[2]);
    life.rotate(57.29578f * atan2f(b[0] - a[0], b[2] - a[2]), 0, 1, 0);
    // Anchor the dive to the arch, but keep the dragon independent of train braking.
    constexpr float impactCue = 41.1f;
    const float age = t - impactCue;
    const float seconds =
        static_cast<float>(TourShow::elapsedAt(t) - TourShow::elapsedAt(impactCue));
    const float flight = 1.62f * seconds;
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        for (int j = 0; j < 5; ++j)
        {
            float k = static_cast<float>(j);

            float top = 11 - k * k * 0.65f;
            for (int h = 0; h < 9; ++h)
            {
                float y = top - 3 * static_cast<float>(h);
                float r = sinf(k * 44 + y * 5) * 0.55f;
                life.colour(60 + 5 * j + 2 * h, 52 + 5 * j + 2 * h, 57 + 4 * j + 2 * h);
                life.box(7 + 2 * k, h == 8 ? -80 : y - 3, -3 + r, 9 + 2 * k, y, 2 + k * 0.65f);
                if (h == 0)
                {
                    life.colour(81, 126 + 9 * j, 39);
                    life.box(6.9f + 2 * k, y, -3.1f + r, 9.1f + 2 * k, y + 0.5f, 2.1f + k * 0.65f);
                }
            }
        }
        for (int i = 0; i < 16; ++i)
        {
            float x = static_cast<float>(i % 4);
            float y = static_cast<float>(i / 4);
            float dt = fmaxf(0, age - 0.035f * x);
            if (dt > 2.3f)
                continue;
            life.push();
            life.translate(0.875f + 1.75f * x + dt * (9 + 2 * y + 1.5f * sinf(x * 8 + y)),
                           8 + y * 1.75f + dt * (2 + 3 * y - 18 * dt), -dt * (3 + 2 * x));
            life.rotate(dt * (83 + 29 * x + 21 * y), 1, x, y);
            life.colour(69 + i % 5 * 9, 56 + i % 5 * 8, 67 + i % 5 * 7);
            life.box(-0.875f, -0.875f, -2, 0.875f, 0.875f, 2);
            life.pop();
        }
        life.pop();
    }
    if (age > 0 && age < 0.85f)
    {
        // Granite chips eject from the fractured edges, away from the muzzle.
        for (int j = 0; j < 48; ++j)
        {
            float k = static_cast<float>(j);
            float x = (j % 2 != 0 ? 1.f : -1.f) * (1.5f + age * (14 + 8 * sinf(k * 8)));
            float y = 11 + age * (14 * cosf(k * 8) - 16 * age);
            float z = -2 - age * (3 + static_cast<float>(j % 7));
            float r = (0.85f - age) * 0.28f;
            int grey = 111 + j % 7 * 9;
            life.colour(grey, grey - 6, grey - 3);
            life.box(x - r, y - r, z - r, x + r, y + r, z + r);
        }
    }
    life.surface = Surface::Skin;
    startledFlock(life, seconds);
    // The first downstroke kicks leaves off the forest edge, in arch coordinates.
    if (flight > -1.58f && flight < 0.42f)
    {
        for (int i = 0; i < 48; ++i)
        {
            float k = static_cast<float>(i);
            // Stagger the wake from the canopy towards the gap in the trees.
            const float wave = static_cast<float>(i % 12) / 11;
            float dt = flight + 1.58f - wave;
            if (dt <= 0 || dt >= 1)
                continue;
            float r = 0.56f * (1 - TourShow::fade(dt, 0.52f, 1));
            life.push();
            life.translate(-43 + 24 * wave + 7 * sinf(k * 4) + dt * (6 + 8 * cosf(k)),
                           18 + 3 * cosf(k * 7) + dt * (22 + 7 * sinf(k) - 21 * dt),
                           20 + 6 * cosf(k * 3) - dt * 14);
            life.rotate(71 * k + 330 * dt, 1, 1, 0);
            life.colour(94 + i % 5 * 24, 154 + i % 4 * 22, 39);
            life.box(-r, -0.08f * r, -0.6f * r, r, 0.08f * r, 0.6f * r);
            life.pop();
        }
    }
    life.surface = Surface::Scales;
    // Aim across the tracks towards open water, pivoting about the breach.
    life.rotate(-34, 0, 1, 0);
    flyDragon(life, flight);
    life.pop();
}

void tourWhale(Life &life, float t)
{
    if (t < 74 || t > 86)
        return;
    life.push();
    life.translate(-152, -17 + 1.1f * sinf(t * 1.5f), 476 + (t - 81.2f) * 15);
    life.rotate(5 * cosf(t * 1.5f), 1, 0, 0);
    life.colour(29, 63, 92);
    life.box(-6, -3, -9, 6, 4, 11);
    life.box(-5, -2, 11, 5, 3, 16);
    life.box(-4, 4, -6, 4, 5, 9);
    life.box(-1, 4, -8, 1, 7, -5);
    life.colour(165, 213, 215);
    life.box(-5, -4, -7, 5, -3, 11);
    life.box(-4, -3, 11, 4, -2, 16);
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.colour(9, 22, 41);
        life.box(5.9f, -1, 7, 6.2f, 0.3f, 8.5f);
        life.colour(225, 255, 255);
        life.box(6.2f, -0.3f, 7.8f, 6.3f, 0.2f, 8.3f);
        life.translate(5, -1, 3);
        life.rotate(-16 + 12 * sinf(t * 2), 0, 0, 1);
        life.rotate(31, 0, 1, 0);
        life.colour(44, 94, 128);
        life.box(0, -0.7f, -2, 10, 0.7f, 2);
        life.box(10, -0.4f, -1.7f, 14, 0.4f, 0.8f);
        life.pop();
    }
    life.translate(0, 0, -8);
    for (int j = 0; j < 4; ++j)
    {
        float f = static_cast<float>(j);
        life.rotate(9 * sinf(t * 2.5f - f * 0.6f), 1, 0, 0);
        life.colour(36, 77, 111);
        float r = 4.5f - f;
        life.box(-r, -r * 0.6f, -5, r, r * 0.6f, 0.5f);
        life.translate(0, 0, -4.5f);
    }
    life.box(-9, -0.6f, -3, 9, 0.6f, 1);
    life.box(-11, -0.4f, -5, -5, 0.4f, -2);
    life.box(5, -0.4f, -5, 11, 0.4f, -2);
    life.pop();
}

// Survey the carved grid while findReef still owns it. A column's highest
// solid voxel is often the ceiling, so probe outwards from inside the cave.
struct CaveLayout
{
    struct Geode
    {
        float x, y, z, yaw, side, foot;
    };
    std::array<Geode, 14> geodes{};
    static constexpr int bays = 22;
    struct Frame
    {
        float z, foot[2], wall[2], roof;
    };
    std::array<Frame, bays + 1> frames{};
    float seamFloor = 0;
};

float caveFloor(const Grid &g, float x, float y, float z)
{
    int j = blockOf(y);
    while (j > kMinY && !g.solid(blockOf(x), j, blockOf(z)))
        --j;
    return static_cast<float>(j + 1) * kBlock;
}

constexpr float seamU = 18.04f;
constexpr float firstGeode = 16.95f, geodeStep = 0.155f;
CaveLayout surveyCave(const Grid &g)
{
    CaveLayout cave;
    float seam[3];
    ridePoint(seamU, 3, seam);
    cave.seamFloor = caveFloor(g, seam[0], seam[1], seam[2]);

    // The hall is cut from columns -26 through 17, relative to hallZ.
    // Locate both lips where the tunnel roof drops, not at the last lamp.
    const auto lip = [&](int dir) {
        int bz = blockOf(hallZ);
        for (int i = 0; i < 32 && !g.solid(blockOf(hallX), -4, bz); ++i)
            bz += dir;
        return static_cast<float>(bz + (dir < 0 ? 1 : 0)) * kBlock;
    };
    const float start = lip(-1), end = lip(1);
    for (int i = 0; i <= CaveLayout::bays; ++i)
    {
        auto &frame = cave.frames[i];
        frame.z = start + (end - start) * static_cast<float>(i) / CaveLayout::bays;
        const bool portal = i == 0 || i == CaveLayout::bays;
        const float rockZ = frame.z + (i == 0 ? -1.f : 1.f);
        for (int k = 0; k < 2; ++k)
        {
            const float side = k == 0 ? -1.f : 1.f;
            frame.foot[k] = caveFloor(g, hallX + side * 8, -31,
                                      frame.z + (i == CaveLayout::bays ? -0.1f : 0.1f));
            if (!portal)
                continue;
            float reach = 8;
            while (reach < 24 && !g.solid(blockOf(hallX + side * reach), -6, blockOf(rockZ)))
                reach += 0.5f;
            frame.wall[k] = reach + 0.5f;
        }
        if (portal)
        {
            int j = -5;
            while (j < 0 && !g.solid(blockOf(hallX), j, blockOf(rockZ)))
                ++j;
            frame.roof = static_cast<float>(j) * kBlock;
        }
    }

    for (size_t i = 0; i < cave.geodes.size(); ++i)
    {
        const float u = firstGeode + geodeStep * static_cast<float>(i);
        float p[3], q[3];
        ridePoint(u, 3, p);
        ridePoint(u + 0.01f, 3, q);
        const float side = i % 2 == 0 ? 1.f : -1.f;
        const float yaw = atan2f(q[0] - p[0], q[2] - p[2]);
        const float dx = side * cosf(yaw), dz = -side * sinf(yaw);
        const float y = p[1] + 0.15f + static_cast<float>(i % 3) * 0.4f;
        float reach = 6;
        while (reach < 17 &&
               !g.solid(blockOf(p[0] + dx * reach), blockOf(y - 1), blockOf(p[2] + dz * reach)))
            reach += 0.25f;
        // In the open hall the glass occupies the first eight units. Grow
        // a floor outcrop beyond it instead of bridging empty water to a wall.
        const bool hall = p[2] >= start && p[2] <= end;
        const float distance = reach < 17 ? reach - 1 : 8;
        const float x = hall ? hallX - side * 12 : p[0] + dx * distance;
        const float z = hall ? p[2] : p[2] + dz * distance;
        cave.geodes[i] = {x, y, z, hall ? 180.f : yaw * 57.29578f, side, caveFloor(g, x, y - 1, z)};
    }
    return cave;
}

// The front car mines one seam. Each chunk carries its own crystal fleck.
void tourOre(Life &life, float t, float floorY)
{
    float a[3], b[3];
    constexpr float seam = seamU;
    ridePoint(seam, 3, a);
    ridePoint(seam + 0.01f, 3, b);
    life.push();
    life.translate(a[0], a[1] + 3, a[2]);
    life.rotate(57.29578f * atan2f(b[0] - a[0], b[2] - a[2]), 0, 1, 0);
    for (int i = 0; i < 36; ++i)
    {
        float x = static_cast<float>(i % 6) - 2.5f;
        float y = static_cast<float>(i / 6) - 2.5f;
        const float hit = 95.72f + 0.022f * (fabsf(x) + fabsf(y));
        const float age =
            static_cast<float>(fmax(0.0, TourShow::elapsedAt(t) - TourShow::elapsedAt(hit)));
        // Drag limits the outward throw. The initial kick decays into a
        // slow terminal sink, evaluated from impact time even after seeking.
        const float drift = 1 - expf(-2.8f * age);
        const float kick = (1.25f + 0.38f * y) * (1 - expf(-3 * age));
        const float bottom = floorY + 0.55f - a[1] - 3;
        const float height = y * 0.86f + kick - 2.1f * age;
        if (height <= bottom)
            continue;
        life.push();
        life.translate(x * 0.86f + copysignf(drift * 4.25f, x), height,
                       drift * static_cast<float>(i % 5 - 2));
        life.rotate((125 + 21 * static_cast<float>(i % 7)) * (1 - expf(-1.4f * age)) + 36 * age, x,
                    y, 1);
        int shade = 60 + ((17 * i) % 47);
        life.glow = 0.2f;
        life.colour(shade, shade + 8, shade + 19);
        life.box(-0.43f, -0.43f, -0.43f, 0.43f, 0.43f, 0.43f);
        if ((i * i + 3 * i) % 11 < 3)
        {
            life.glow = (1 + TourShow::fade(t, 95.1f, 95.72f)) * expf(-1.2f * age);
            life.colour(22, 235, 201);
            life.box(-0.34f, -0.21f, -0.46f, 0.06f, 0.12f, -0.42f);
            life.box(0.06f, 0.12f, -0.46f, 0.32f, 0.36f, -0.42f);
        }
        life.pop();
    }
    life.glow = 0;
    life.pop();
}

// The bell contracts before the trailing filaments follow through.
void tourJelly(Life &life, float phase, bool violet)
{
    float pulse = sinf(phase);
    life.push();
    life.scale(1 - 0.12f * pulse, 1 + 0.18f * pulse, 1 - 0.12f * pulse);
    life.glow = 0.55f + 0.2f * pulse;
    life.colour(violet ? 164 : 34, violet ? 97 : 193, 240);
    life.box(-1.25f, 0, -1.25f, 1.25f, 1.1f, 1.25f);
    life.colour(violet ? 229 : 118, violet ? 155 : 244, 255);
    life.box(-0.87f, 1.1f, -0.87f, 0.87f, 1.58f, 0.87f);
    life.glow = 0.92f;
    life.box(-1.36f, -0.18f, -1.36f, 1.36f, 0, 1.36f);
    life.pop();
    for (int k = 0; k < 5; ++k)
    {
        float f = static_cast<float>(k);
        life.push();
        life.translate((f - 2) * 0.48f, -0.16f, k % 2 != 0 ? 0.55f : -0.55f);
        life.colour(violet ? 201 : 74, violet ? 119 : 214, 255);
        for (int j = 0; j < 3; ++j)
        {
            life.rotate(14 * sinf(phase + f - 0.8f * static_cast<float>(j)), 0, 0, 1);
            life.glow = j == 2 ? 0.85f : 0.38f;
            float h = k % 2 != 0 ? 1.2f : 0.84f;
            life.box(-0.09f, -h, -0.09f, 0.09f, 0, 0.09f);
            life.translate(0, -h, 0);
        }
        life.pop();
    }
    life.glow = 0;
}

// A manta glides against the train's direction, showing its pale underside.
void tourManta(Life &life, float t)
{
    life.push();
    float beat = (t - 92) * 2.8f;
    life.translate(hallX + 2 * sinf(beat * 0.4f), -18.5f + 0.6f * sinf(beat),
                   hallZ + 48 * tanhf((t - 92.3f) * 0.55f));
    life.scale(1, 0.58f, 1);
    life.colour(17, 35, 61);
    life.box(-3, -0.9f, -4, 3, 1, 4);
    life.colour(122, 177, 189);
    life.box(-2.6f, -1.11f, -3, 2.6f, -0.9f, 3.9f);
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.colour(28, 61, 84);
        life.box(1.65f, -0.6f, 4, 2.65f, 0.45f, 6.4f);
        life.colour(99, 239, 251);
        life.glow = 0.8f;
        life.box(2.66f, -0.22f, 3.98f, 2.96f, 0.12f, 4.1f);
        life.glow = 0;
        life.translate(3, 0, 0);
        for (int j = 0; j < 5; ++j)
        {
            float f = static_cast<float>(j);
            life.rotate(4 * sinf(beat - f * 0.65f), 0, 0, 1);
            life.colour(22, 52 + j * 6, 82 + j * 6);
            life.box(-0.1f, -0.58f, -4, 2.08f, 0.58f, 3.6f - f * 1.42f);
            life.glow = 0.52f;
            life.colour(71, 207, 233);
            life.box(0.6f, -0.64f, 3 - f * 1.42f, 1.18f, -0.19f, 3.65f - f * 1.42f);
            life.glow = 0;
            life.translate(2, 0, 0);
        }
        life.pop();
    }
    life.colour(23, 46, 68);
    life.translate(0, 0, -4);
    for (int j = 0; j < 6; ++j)
    {
        life.rotate(6 * sinf(beat - 0.6f * static_cast<float>(j)), 0, 1, 0);
        float r = 0.65f / (1 + static_cast<float>(j));
        life.box(-r, -r, -2.5f, r, r, 0.1f);
        life.translate(0, 0, -2.5f);
    }
    life.pop();
}

void tourHall(Life &life, float t)
{
    life.surface = Surface::Skin;
    tourManta(life, t);
    for (int i = 0; i < 12; ++i)
    {
        float f = static_cast<float>(i), phase = t * 2.5f + f * 4.7f;
        float side = i % 2 != 0 ? 1.0f : -1.0f;
        life.push();
        // A contracted bell drives the upward stroke. Lean into the current.
        const float drift = 0.58f * t + 2.3f * f;
        life.translate(hallX + side * 19 + 1.8f * sinf(drift),
                       -29 + 1.4f * sinf(drift) - 0.65f * cosf(phase),
                       hallZ + 61 - f * 11 + 4 * cosf(drift));
        life.rotate(-16 * sinf(drift), 1, 0, 0);
        life.rotate(-9 * cosf(drift), 0, 0, 1);
        float size = 0.8f + 0.35f * cosf(f * 2.1f);
        life.scale(size, size, size);
        tourJelly(life, phase, i % 3 == 0);
        life.pop();
    }
}

// Asymmetric geodes along the tunnel walls lead into the breakable seam.
void tourTunnel(Life &life, float t, const CaveLayout &cave)
{
    tourOre(life, t, cave.seamFloor);
    life.surface = Surface::Crystal;
    float u = TourShow::position(t);
    for (int i = 0; i < static_cast<int>(cave.geodes.size()); ++i)
    {
        const auto &rock = cave.geodes[static_cast<size_t>(i)];
        const float v = firstGeode + geodeStep * static_cast<float>(i);
        const float power = TourShow::fade(u - v, -0.55f, -0.18f);
        life.push();
        life.translate(rock.x, rock.y, rock.z);
        life.rotate(rock.yaw, 0, 1, 0);
        life.scale(rock.side, 1, 1);
        const float foot = fminf(-1.5f, rock.foot - rock.y - 0.55f);
        life.glow = 0;
        life.colour(47, 67, 91);
        life.box(-1.6f, foot, -2, 2.2f, -0.85f, 2);
        life.colour(60, 80, 100);
        life.box(-1.15f, -1.2f, -1.65f, 1.6f, 0.12f, 1.65f);
        for (int j = 0; j < 5; ++j)
        {
            life.push();
            float f = static_cast<float>(j);
            life.translate(-0.76f + 0.22f * f, 0, 0.64f * (f - 2));
            life.rotate(9 + f * 6, 0, 0, 1);
            life.rotate((f - 2) * 17, 1, 0, 0);
            float h = 1.35f + 0.45f * static_cast<float>((i * 7 + j * 3) % 5);
            int red = (i % 3 == 0 ? 133 : 20) + j * 7;
            life.glow = 0.42f * power;
            life.colour(red, 116 + 13 * j, 218);
            life.box(-0.28f, -1.25f, -0.28f, 0.28f, h, 0.28f);
            life.glow = 0.85f * power;
            life.colour(red + 48, 195, 255);
            life.box(-0.21f, h, -0.21f, 0.21f, h + 0.36f, 0.21f);
            life.pop();
        }
        life.pop();
    }
    life.glow = 0;
}

// White spray thrown out from both rails and bubbles left behind below
// the surface. Each droplet has its own launch time in world space.
void tourSpray(Life &life, float t)
{
    if (t < 61 || t > 65)
        return;
    for (int i = 0; i < 240; ++i)
    {
        float launch = 61.45f + static_cast<float>(i % 60) * 0.017f;
        float age = t - launch;
        if (age < 0 || age > 0.6f)
            continue;
        float p[3];
        ridePoint(TourShow::position(launch), 3, p);
        float a = static_cast<float>(i) * 2.4f;
        float front[3];
        ridePoint(TourShow::position(launch + 0.05f), 3, front);
        const float yaw = atan2f(front[2] - p[2], front[0] - p[0]);
        const float along = 9 + age * (98 + 10 * cosf(a));
        const float across = ((i % 2) != 0 ? 1.0f : -1.0f) * (2.6f + age * (12 + 7 * sinf(a)));
        float x = p[0] + along * cosf(yaw) - across * sinf(yaw);
        float z = p[2] + along * sinf(yaw) + across * cosf(yaw);
        float y = p[1] + age * (14 + 8 * cosf(2 * a) - 18 * age);
        if (p[1] < -2)
            y = p[1] + age * (6 + 3 * sinf(a));
        float r = (0.035f + 0.012f * static_cast<float>(i % 6)) * (1 - age / 0.6f);
        life.colour(144 + i % 112, 230, 255);
        life.glow = 0.18f;
        life.box(x - r, y - r, z - r, x + r, y + 2 * r, z + r);
    }
    life.glow = 0;
}

// World-space droplets, sampled from launch time so a seek reproduces
// the same plume. Keep the large clots on the lake side of the trestle.
void craterBurst(Life &life, float age, float x, float z, float strength)
{
    if (age <= 0 || age >= 4)
        return;
    constexpr float lake = 72.5f;
    constexpr float gravity = 44;
    life.surface = Surface::Crystal;
    for (int i = 0; i < 340; ++i)
    {
        auto noise = [i](int channel) {
            return static_cast<float>(hash(i, channel, 837u) & 65535u) / 65535;
        };
        // The first low boil breaks into a short jet, then dwindles.
        float launch = 1.46f * noise(0);
        float t = age - launch;
        if (t <= 0)
            continue;
        float pressure =
            TourShow::fade(launch, 0, 0.32f) * (1 - TourShow::fade(launch, 0.45f, 1.46f));
        float a = 6.2831853f * noise(1);
        float spread = 2 + 9 * noise(2);
        float vx = 0.6f * spread * cosf(a) - 4, vz = spread * sinf(a);
        float vy = strength * (6 + pressure * (14 + 24 * noise(3)));
        float flight = 2 * vy / gravity;
        float r = (0.13f + 0.78f * noise(4) * noise(4)) * strength;
        float baseX = x + 5 * noise(5) - 2.5f, baseZ = z + 6 * noise(6) - 3;
        float px = baseX + vx * t, pz = baseZ + vz * t;
        if (t >= flight)
        {
            // A small secondary splash only where a heavy drop hits lava.
            float dt = t - flight;
            float hitX = baseX + vx * flight, hitZ = baseZ + vz * flight;
            if (dt >= 0.32f || r < 0.48f ||
                (hitX - 145) * (hitX - 145) + (hitZ - 145) * (hitZ - 145) > 400)
                continue;
            r *= 0.45f * (1 - dt / 0.32f);
            life.glow = 0.85f;
            life.colour(255, 146, 17);
            float y = lake + 22 * dt * (0.32f - dt);
            life.box(px - r, y - r, pz - r, px + r, y + r, pz + r);
            continue;
        }
        float y = lake + t * (vy - 0.5f * gravity * t);
        float heat = 1 - TourShow::fade(t / flight, 0.28f, 1);
        r *= 1.0f - 0.48f * TourShow::fade(y - lake, 3, 18);
        float stretch = 1 + fabsf(vy - gravity * t) * 0.023f;
        // Short hot cores separate into tumbling, darker crusts at the apex.
        life.push();
        life.translate(px, y, pz);
        life.rotate(360 * noise(7) + 90 * t, 0, 1, 0);
        life.rotate(heat * 12 * sinf(a) + (1 - heat) * t * 92, 1, 0, 0);
        life.glow = 0.22f + 0.65f * heat;
        life.colour(163 + static_cast<int>(92 * heat),
                    26 + static_cast<int>((65 + 97 * noise(8)) * heat), 8);
        life.box(-r, -stretch * r, -r, r, stretch * r, r);
        life.pop();
    }
    life.glow = 0;
    life.surface = Surface::Stone;
}

enum class BurstShape
{
    Ball,
    Star,
    Fan
};

// World-space cues keep the reflections and the passenger view in sync.
// The last two pairs frame the train in the final chase shot.
struct Shell
{
    float time, x, y, z, radius;
    int colour;
    BurstShape shape;
};

constexpr Shell finale[] = {
    {116.45f, 17, 71, -261, 24, 1, BurstShape::Ball},
    {116.68f, -80, 70, -132, 24, 2, BurstShape::Ball},
    {117.12f, -20, 78, -180, 32, 0, BurstShape::Star},
    {117.71f, 15, 53, -263, 30, 3, BurstShape::Fan},
    {117.79f, -95, 53, -141, 30, 0, BurstShape::Fan},
    {118.49f, 10, 72, -249, 29, 2, BurstShape::Ball},
    {118.62f, -83, 72, -149, 29, 1, BurstShape::Ball},
    {119.16f, -17, 76, -186, 41, 0, BurstShape::Ball},
    {119.32f, -17, 76, -186, 21, 4, BurstShape::Star},
};

// Let the two flanking shells shed golden willow trails as the star opens.
// All samples follow the same drag and gravity curve as their leading ember.
void willowCurtain(Life &life, const Shell &shell, float age)
{
    if (age < 0.48f || age >= 2.4f)
        return;
    for (int i = 0; i < 17; ++i)
    {
        const float k = static_cast<float>(i);
        const float a = 2.399963f * k;
        const float radius = shell.radius * (0.72f + 0.23f * cosf(3.2f * k));
        const float height = 0.28f + 0.48f * sinf(k * 4.3f);
        const float lifetime = 1.83f + 0.22f * sinf(a);
        const float light = TourShow::fade(age, 0.48f, 0.82f) *
                            (1 - TourShow::fade(age, lifetime - 0.5f, lifetime));
        if (light <= 0)
            continue;
        for (int j = 0; j < 10; ++j)
        {
            const float trail = static_cast<float>(j);
            const float u = age - 0.045f * trail;
            if (u < 0.33f)
                continue;
            const float drift = (u - 0.48f) * (5.5f + 2.5f * sinf(k));
            const float reach = radius * (1 - expf(-2.15f * u)) + drift;
            const float x = shell.x + reach * cosf(a);
            const float z = shell.z + reach * sinf(a);
            const float y = shell.y + radius * height * (1 - expf(-2.15f * u)) - 13 * u * u;
            const float r = (0.92f - 0.065f * trail) * sqrtf(light);
            life.colour(255, 214 - 9 * j, 105 - 8 * j);
            life.glow = light * (1.78f - 0.12f * trail) * (0.92f + 0.08f * sinf(19 * u + k));
            life.box(x - r, y - r * 1.35f, z - r, x + r, y + r * 1.35f, z + r);
        }
    }
    life.glow = 0;
}

void tourSparks(Life &life, float t)
{
    if (t >= 29 && t < 37)
    {
        craterBurst(life, t - 30.26f, 135, 155, 0.78f);
        craterBurst(life, t - 31.55f, 132, 139, 1.0f);
        for (int i = 0; i < 85; ++i)
        {
            float a = static_cast<float>(i) * 2.4f;
            float age = t - 29 - static_cast<float>(i % 50) * 0.08f;
            if (age < 0 || age > 3)
                continue;
            float v = 8 + static_cast<float>(i % 15);
            float x = 136 + cosf(a) * v * age;
            float z = 146 + sinf(a) * v * age;
            float y = 72 + age * (39 + static_cast<float>(i % 18) - 18 * age);
            if (y < 72 || (x > 141 && x < 166 && z > 134 && z < 164 && y < 96))
                continue;
            float r = (1 - age / 3) * 0.22f;
            life.colour(255, 28 + i % 110, 7);
            life.glow = 1.8f;
            life.box(x - r, y - r, z - r, x + r, y + r, z + r);
        }
    }
    if (t >= 104)
    {
        const int lead = 10;
        const int total = lead + static_cast<int>(sizeof(finale) / sizeof(finale[0]));
        for (int k = 0; k < total; ++k)
        {
            const Shell shell = k < lead ? Shell{105.7f + 1.19f * static_cast<float>(k),
                                                 -114 + static_cast<float>((k * 67) % 160),
                                                 69 + static_cast<float>((k * 17) % 44),
                                                 -195 + static_cast<float>(k % 3) * 19,
                                                 k % 3 == 0 ? 23.0f : 32.0f,
                                                 k % 4,
                                                 k % 4 == 2 ? BurstShape::Star : BurstShape::Ball}
                                         : finale[k - lead];
            float age = t - shell.time;
            if (age < -1 || age >= 2.4f)
                continue;
            float cx = shell.x, cy = shell.y, cz = shell.z;
            constexpr int colors[][3] = {
                {255, 151, 38}, {47, 232, 255}, {255, 52, 139}, {166, 101, 255}, {255, 250, 211}};
            const auto &c = colors[shell.colour];
            if (age < 0)
            {
                life.colour(255, 215, 135);
                for (int j = 0; j < 14; ++j)
                {
                    float u = age + 1 - 0.023f * static_cast<float>(j);
                    if (u < 0)
                        continue;
                    float y = 6 + (cy - 6) * u * (1.45f - 0.45f * u);
                    float r = 0.65f - 0.037f * static_cast<float>(j);
                    life.glow = 3 * r;
                    life.box(cx - r, y - r, cz - r, cx + r, y + r, cz + r);
                }
                continue;
            }
            if (age < 0.13f)
            {
                float r = 4 * (1 - age / 0.13f);
                life.glow = 3;
                life.colour(255, 246, 209);
                life.box(cx - r, cy - r, cz - r, cx + r, cy + r, cz + r);
            }
            if (k >= lead && shell.shape == BurstShape::Ball && shell.time >= 118 &&
                shell.time < 119)
                willowCurtain(life, shell, age);
            // Stable per-spark lifetimes avoid synchronized blinking on seek.
            bool star = shell.shape == BurstShape::Star;
            bool fan = shell.shape == BurstShape::Fan;
            int count = star ? 80 : (fan ? 54 : (shell.radius > 35 ? 156 : 96));
            for (int i = 0; i < count; ++i)
            {
                unsigned seed = hash(k, i, 553u);
                float lifetime = 1.75f + 0.01f * static_cast<float>(seed % 66u);
                if (age >= lifetime ||
                    (age > lifetime * 0.55f && (static_cast<unsigned>(age * 20) + seed) % 4u < 2u))
                    continue;
                float h, dx, dz;
                if (fan)
                {
                    float a = static_cast<float>(i % 9 - 4) * 0.30f;
                    float speed = 1 - 0.095f * static_cast<float>(i / 9);
                    dx = sinf(a) * speed;
                    h = cosf(a) * speed;
                    dz = 0;
                }
                else if (star)
                {
                    int edge = i / 8;
                    float f = static_cast<float>(i % 8) / 8;
                    float angle = 0.62831853f * static_cast<float>(edge);
                    float r = edge % 2 == 0 ? 1.0f : 0.44f;
                    float next = angle + 0.62831853f;
                    dx = (1 - f) * r * sinf(angle) + f * (1.44f - r) * sinf(next);
                    h = (1 - f) * r * cosf(angle) + f * (1.44f - r) * cosf(next);
                    dz = 0;
                }
                else
                {
                    float a = static_cast<float>(i) * 2.39996f;
                    h = (2 * static_cast<float>(i) + 1) / static_cast<float>(count) - 1;
                    float d = sqrtf(1 - h * h);
                    dx = cosf(a) * d;
                    dz = sinf(a) * d;
                }
                // Turn the flat patterns towards the diagonal bay approach.
                if ((star || fan) && k >= lead)
                {
                    dx *= 0.70710678f;
                    dz = -dx;
                }
                const int samples = star ? 1 : (k >= lead ? 5 : 3);
                for (int j = 0; j < samples; ++j)
                {
                    float u = age - 0.066f * static_cast<float>(j);
                    if (u < 0)
                        continue;
                    float s = shell.radius * (1 - expf(-3.5f * u));
                    float x = cx + dx * s, z = cz + dz * s, y = cy + h * s - 4 * u * u;
                    float r = (1 - TourShow::fade(age, 0.95f, lifetime)) *
                              (0.93f - 0.15f * static_cast<float>(j));
                    // Keep the two flanking colours distinct even in the stopped frame.
                    constexpr int fades[][3] = {{255, 215, 113},
                                                {50, 120, 255},
                                                {214, 62, 247},
                                                {255, 116, 204},
                                                {255, 226, 152}};
                    const auto &end = fades[shell.colour];
                    float fade = TourShow::fade(age, 0.7f, lifetime * 0.85f);
                    life.colour(c[0] + static_cast<int>((end[0] - c[0]) * fade),
                                c[1] + static_cast<int>((end[1] - c[1]) * fade),
                                c[2] + static_cast<int>((end[2] - c[2]) * fade));
                    life.glow = 1.7f * r;
                    if (j == 0 && (star || i % 5 == 0))
                    {
                        float arm = 1.6f * r;
                        life.box(x - arm, y - r * 0.45f, z - r * 0.45f, x + arm, y + r * 0.45f,
                                 z + r * 0.45f);
                        if (k >= lead)
                            life.box(x - r * 0.45f, y - r * 0.45f, z - arm, x + r * 0.45f,
                                     y + r * 0.45f, z + arm);
                        life.box(x - r * 0.45f, y - arm, z - r * 0.45f, x + r * 0.45f, y + arm,
                                 z + r * 0.45f);
                    }
                    else
                        life.box(x - r, y - r, z - r, x + r, y + r, z + r);
                }
            }
        }
    }
    life.glow = 0;
}

// The pictures seaLife() can put on its creatures (OceanWorld::lifePictures):
// the cod, the salmon, the pufferfish and the turtle, then one for each
// variety of tropical fish (kTropical), then the squid, the glow squid and
// the dolphin (after the fish, so the numbers the fish had stay theirs).
enum LifePicture
{
    COD_PICTURE,
    SALMON_PICTURE,
    PUFFERFISH_PICTURE,
    TURTLE_PICTURE,
    TROPICAL_PICTURES, // the first of kTropicalCount
};

// The varieties of tropical fish on the reefs. With a texture pack each is
// one of the two shapes with one of the six patterns, the base tinted with
// its body colour and the pattern with its second colour, as the game
// tints the two layers; without one, a plain fish in the same two colours.
struct Tropical
{
    int shape;   // 0: the long one (tropical_a), 1: the tall one (tropical_b)
    int pattern; // 1..6
    unsigned char body[3], stripes[3];
};
const Tropical kTropical[] = {
    {0, 1, {250, 200, 60}, {40, 60, 120}},    {1, 2, {235, 120, 45}, {250, 250, 250}},
    {0, 3, {90, 150, 230}, {250, 220, 80}},   {1, 4, {240, 110, 150}, {250, 240, 200}},
    {0, 5, {60, 200, 190}, {30, 90, 110}},    {1, 6, {250, 170, 60}, {60, 60, 70}},
    {0, 2, {170, 110, 230}, {250, 230, 120}}, {1, 1, {250, 220, 90}, {230, 90, 60}},
    {0, 4, {245, 245, 240}, {240, 130, 40}},  {1, 3, {50, 80, 200}, {255, 210, 60}},
    {0, 6, {150, 210, 60}, {120, 60, 160}},   {1, 5, {210, 50, 50}, {250, 250, 250}},
    {0, 1, {60, 190, 230}, {30, 30, 36}},     {1, 2, {210, 80, 190}, {140, 200, 250}},
    {0, 3, {150, 155, 160}, {220, 60, 50}},   {1, 4, {245, 245, 245}, {35, 35, 40}},
    {0, 5, {245, 140, 40}, {40, 90, 200}},    {1, 6, {150, 210, 240}, {240, 140, 170}},
    {0, 2, {200, 40, 45}, {250, 210, 70}},    {1, 3, {70, 150, 70}, {200, 230, 90}},
    {0, 6, {130, 70, 190}, {250, 250, 250}},  {1, 1, {90, 60, 40}, {240, 150, 50}}};
const int kTropicalCount = static_cast<int>(sizeof(kTropical) / sizeof(kTropical[0]));
const int SQUID_PICTURE = TROPICAL_PICTURES + kTropicalCount;
const int GLOW_SQUID_PICTURE = SQUID_PICTURE + 1;
const int DOLPHIN_PICTURE = SQUID_PICTURE + 2;
const int kLifePictures = DOLPHIN_PICTURE + 1;
const int kTntPicture = kLifePictures;
const int kCartPicture = kTntPicture + 1;
const int kGlassPicture = kCartPicture + 1;
const int kTourAtlas = kGlassPicture + 1;
int tropicalKind(int variety)
{
    return kTropical[variety].shape == 0 ? SeaCreatures::TROPICAL_A : SeaCreatures::TROPICAL_B;
}

// What a reef fish (seaLife()) is: a variety of tropical fish (0 ..
// kTropicalCount - 1), or one of these after them.
enum OtherFish
{
    COD_FISH = kTropicalCount,
    SALMON_FISH,
    PUFFER_FISH,
};
struct FishLook
{
    int kind, picture;
    const unsigned char *body, *fin; // the plain fish's colours
    // how much larger than as built: dressed, about the size the game
    // draws them beside its blocks; plain, a box fish about as long
    float dressed, plain;
};
FishLook fishLook(int what)
{
    static const unsigned char cod[2][3] = {{150, 190, 230}, {70, 100, 150}};
    static const unsigned char salmon[2][3] = {{240, 130, 150}, {250, 240, 220}};
    static const unsigned char puffer[2][3] = {{250, 210, 90}, {230, 120, 40}};
    switch (what)
    {
    case COD_FISH:
        return {SeaCreatures::COD, COD_PICTURE, cod[0], cod[1], 1.9f, 1.6f};
    case SALMON_FISH:
        return {SeaCreatures::SALMON, SALMON_PICTURE, salmon[0], salmon[1], 1.9f, 1.7f};
    case PUFFER_FISH:
        return {SeaCreatures::PUFFERFISH, PUFFERFISH_PICTURE, puffer[0], puffer[1], 1.8f, 1.2f};
    default:
        return {tropicalKind(what),
                TROPICAL_PICTURES + what,
                kTropical[what].body,
                kTropical[what].stripes,
                2.2f,
                1.1f};
    }
}
// The game's pixel in the sea's units: a cod is 15 of them long, about as
// long as the plain fish.
const float kGamePixel = 0.125f;

// Does `pictures` have picture n?
bool wears(const std::vector<SeaCreatures::Picture> *pictures, int n)
{
    return pictures && n >= 0 && static_cast<size_t>(n) < pictures->size() &&
           (*pictures)[static_cast<size_t>(n)].width > 0;
}

// A block game's creature where the plain one would be (facing +z, its
// middle at the origin), wearing `picture`. motion: degrees its tail wags
// or its flippers beat. Without a picture (-1) its boxes are given
// `plain`'s colours, one for each box (the last for the rest), and `eyes`,
// a box on one of its parts, is drawn dark.
struct PlainLook
{
    std::vector<std::array<unsigned char, 3>> colours;
    SeaCreatures::Box eyes;
};
void addCreature(Life &life, int kind, int picture, float motion, const PlainLook *plain = nullptr)
{
    const SeaCreatures::Model &model = SeaCreatures::model(kind);
    SeaCreatures::partMatrices(model, motion, life.parts);
    life.push();
    // the game's model space has y down and the head to -z: turned half
    // round about x, to the sea's y up and head to +z
    life.scale(kGamePixel, -kGamePixel, -kGamePixel);
    life.translate(-model.centre[0], -model.centre[1], -model.centre[2]);
    for (size_t i = 0; i < model.boxes.size(); ++i)
    {
        const SeaCreatures::Box &b = model.boxes[i];
        if (picture < 0 && plain && !plain->colours.empty())
            life.colour(plain->colours[(std::min)(i, plain->colours.size() - 1)].data());
        life.box(&life.parts[static_cast<size_t>(b.part) * 16], kind, b, picture);
    }
    if (picture < 0 && plain)
    {
        // (dark, and not glowing with the rest)
        const float glow = life.glow;
        life.glow = 0.0f;
        life.colour(16, 16, 20);
        life.box(&life.parts[static_cast<size_t>(plain->eyes.part) * 16], kind, plain->eyes, -1);
        life.glow = glow;
    }
    life.pop();
}

// The patch of water a creature keeps to: it wanders about inside the
// ellipse (radiusX, radiusZ) around (x, y, z) and never leaves it. `speed`
// sets how briskly, `phase` makes each creature's path its own.
struct Lap
{
    float x, y, z, radiusX, radiusZ, speed, phase, scale;
};

// A smooth path that keeps within -1..1 on each axis and takes a long time
// to repeat: a few sine waves whose periods do not line up. With `nimble`
// a quicker, smaller wave is added, for small fish that dart about.
void wanderAt(float a, float phase, bool nimble, float out[3])
{
    const float p = phase * 7.31f;
    float x = 0.62f * sinf(a + p) + 0.38f * sinf(a * 2.31f + p * 1.7f + 1.3f);
    float z = 0.62f * cosf(a * 0.83f + p * 0.6f) + 0.38f * sinf(a * 1.87f + p * 2.3f + 4.1f);
    float y = 0.6f * sinf(a * 1.31f + p * 1.1f + 2.0f) + 0.4f * sinf(a * 2.9f + p * 0.7f);
    if (nimble)
    {
        x = 0.85f * x + 0.15f * sinf(a * 4.13f + p * 3.1f);
        z = 0.85f * z + 0.15f * cosf(a * 3.7f + p * 2.9f);
    }
    out[0] = x;
    out[1] = y;
    out[2] = z;
}

// Moves to where the creature is now, nose pointing the way it is swimming
// (tilting up and down a little as it climbs and dives). `offset` moves the
// whole patch, which is how a school drifts about together.
void enterLap(Life &life, const Lap &lap, float time, float bob, bool nimble = false,
              const float *offset = nullptr)
{
    // laps are given in the first layout's units: scaled out, at the same
    // speed through the water
    const float a = time * fabsf(lap.speed) / kScale + lap.phase;
    float here[3], ahead[3];
    wanderAt(a, lap.phase, nimble, here);
    wanderAt(a + 0.05f, lap.phase, nimble, ahead);
    const float scaleAxis[3] = {lap.radiusX * kScale, bob, lap.radiusZ * kScale};
    float position[3], heading[3];
    for (int k = 0; k < 3; ++k)
    {
        position[k] = here[k] * scaleAxis[k];
        heading[k] = (ahead[k] - here[k]) * scaleAxis[k];
    }
    const float flat = sqrtf(heading[0] * heading[0] + heading[2] * heading[2]);
    const float turn = flat > 1.0e-5f ? atan2f(heading[0], heading[2]) : 0.0f;
    float pitch = flat > 1.0e-5f ? atan2f(heading[1], flat) : 0.0f;
    pitch = fmaxf(-0.6f, fminf(0.6f, pitch));
    life.push();
    life.translate(lap.x * kScale + position[0] + (offset ? offset[0] : 0.0f),
                   lap.y + position[1] + (offset ? offset[1] : 0.0f),
                   lap.z * kScale + position[2] + (offset ? offset[2] : 0.0f));
    life.rotate(turn * 57.29578f, 0.0f, 1.0f, 0.0f);
    life.rotate(-pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
    life.scale(lap.scale, lap.scale, lap.scale);
}

// A fish on the reef (seaLife()), swimming alone its own way round the
// reef: a long closed path that wanders about (Reef::path), so it takes a
// minute or more to come round again.
// The path is kept as points one step apart along it (kStep), each with
// the height to swim at and the room to either side, worked out once from
// the reef (findReef()), so the fish glide along it at an even pace and
// rise and sink gently, whatever the reef does under them.
const float kStep = 1.0f; // units along a path between its points, about
// No higher than a block under the surface do the reef's fish swim (the
// middle of a fish): just under it they look as if they could not dive.
const float kFishCeiling = kWaterLevel - 5.0f;
// How far to either side of its way a fish sways, at most (units).
const float kFishSway = 0.5f;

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

// The reef the fish swim over: for each column, the height they keep
// above (the top of what is there, the train's room where the ride
// passes, the highest of the column and its eight neighbours, so a fish
// over the edge of a coral head does not clip it), and the fish.
// A squid (seaLife()): it keeps alone to a patch of open water round
// (x, z), `radius` out, at about height y, wandering about in it a stroke
// at a time.
struct SquidSpot
{
    float x, y, z, radius, phase;
    int id;    // its own strokes (addSquid())
    bool glow; // a glow squid
};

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

float unit(int a, int b, unsigned int seed)
{
    return static_cast<float>(hash(a, b, seed) % 1000u) * 0.001f;
}

// How far along its path a fish is at time t (units): the pace rises
// and falls a little (0.7 .. 1.3 times the average), so a fish hurries
// and slows without darting.
float fishAlong(const ReefFish &fish, float t)
{
    return fish.start + fish.speed * (t + 0.6f * sinf(0.5f * t + fish.phase * 3.0f));
}

// A Catmull-Rom spline's value between b and c (t from 0 to 1).
float catmullRom(float a, float b, float c, float d, float t)
{
    const float t2 = t * t, t3 = t2 * t;
    return 0.5f * (2.0f * b + (c - a) * t + (2.0f * a - 5.0f * b + 4.0f * c - d) * t2 +
                   (3.0f * b - a - 3.0f * c + d) * t3);
}

// The point `along` units round a fish's path: x, z, the height and the
// room to the sides, smoothly between its evenly spaced points.
void fishWay(const Reef &reef, const ReefFish &fish, float along, float out[4])
{
    const int n = fish.points;
    float at = along / fish.length * static_cast<float>(n);
    at -= floorf(at / static_cast<float>(n)) * static_cast<float>(n);
    const int k = (std::min)(static_cast<int>(at), n - 1);
    const float t = at - static_cast<float>(k);
    const std::array<float, 4> *w = &reef.path[static_cast<size_t>(fish.first)];
    const std::array<float, 4> &p0 = w[(k + n - 1) % n], &p1 = w[k], &p2 = w[(k + 1) % n],
                               &p3 = w[(k + 2) % n];
    for (int c = 0; c < 4; ++c)
        out[c] = catmullRom(p0[c], p1[c], p2[c], p3[c], t);
}

// Where `fish` is at `time`; returns how far round its path it has come
// (its tail beats by that, so it beats faster as the fish hurries). It
// keeps to its path, swaying slowly a little to the sides and bobbing up
// and down, less where the reef leaves less room (the path says so, a few
// strides ahead).
float fishAt(const Reef &reef, const ReefFish &fish, float time, float out[3])
{
    const float along = fishAlong(fish, time);
    // its place on the way, and the way's direction there (over a few
    // strides, so a bend does not swing the fish about)
    float way[4], back[4], front[4];
    fishWay(reef, fish, along, way);
    fishWay(reef, fish, along - 2.0f, back);
    fishWay(reef, fish, along + 2.0f, front);
    float tx = front[0] - back[0], tz = front[1] - back[1];
    const float t = sqrtf(tx * tx + tz * tz);
    tx = t > 1.0e-4f ? tx / t : 0.0f;
    tz = t > 1.0e-4f ? tz / t : 1.0f;
    const float room = fminf(fmaxf(way[3], 0.0f), 1.0f);
    const float own = fish.phase * 5.0f;
    const float side = kFishSway * room *
                       (0.7f * sinf(time * 0.23f + own) + 0.3f * sinf(time * 0.61f + own * 1.7f));
    out[0] = way[0] - tz * side;
    out[2] = way[1] + tx * side;
    const float bob = 0.5f * sinf(along * 0.11f + fish.phase) + 0.3f * sinf(along * 0.29f + own);
    out[1] = fminf(way[2] + bob * room, kFishCeiling);
    return along;
}

// A fish's path from its waypoints, as Reef::path keeps it: the spline
// through them (Catmull-Rom, by the length of each leg), its corners
// rounded off and cut into even steps, so the pace along it is even; at each point
// the height to swim at (hover over the reef under it, and clear of the
// highest reef anywhere the fish might be, as far as it sways to
// either side, rising and sinking no steeper than 1 in 3 so the fish see
// a coral head coming and ease over it) and the room to the sides (less
// where even that height would break the surface, changing slowly).
std::vector<std::array<float, 4>> fishPath(const Reef &reef, const ReefFish &fish,
                                           const std::vector<std::array<float, 3>> &way,
                                           float length, float &evenLength)
{
    const int legs = static_cast<int>(way.size());
    auto onWay = [&](float along, float out[2]) {
        int lo = 0, hi = legs;
        while (hi - lo > 1)
        {
            const int mid = (lo + hi) / 2;
            (way[static_cast<size_t>(mid)][2] <= along ? lo : hi) = mid;
        }
        const std::array<float, 3> &p0 = way[static_cast<size_t>((lo + legs - 1) % legs)],
                                   &p1 = way[static_cast<size_t>(lo)],
                                   &p2 = way[static_cast<size_t>((lo + 1) % legs)],
                                   &p3 = way[static_cast<size_t>((lo + 2) % legs)];
        const float end = lo + 1 < legs ? p2[2] : length;
        const float t = (along - p1[2]) / fmaxf(end - p1[2], 1.0e-3f);
        for (int k = 0; k < 2; ++k)
            out[k] = catmullRom(p0[k], p1[k], p2[k], p3[k], t);
    };
    // A closed line cut into even steps about kStep long (its length in
    // `arc`).
    auto evenly = [](const std::vector<std::array<float, 2>> &line, float &arc) {
        const size_t m = line.size();
        std::vector<float> at(m + 1, 0.0f);
        for (size_t k = 0; k < m; ++k)
        {
            const std::array<float, 2> &a = line[k], &b = line[(k + 1) % m];
            at[k + 1] =
                at[k] + sqrtf((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]));
        }
        arc = at[m];
        const int n = (std::max)(24, static_cast<int>(arc / kStep + 0.5f));
        std::vector<std::array<float, 2>> out(static_cast<size_t>(n));
        size_t f = 0;
        for (int k = 0; k < n; ++k)
        {
            const float s = static_cast<float>(k) * arc / static_cast<float>(n);
            while (f + 1 < m && at[f + 1] <= s)
                ++f;
            const std::array<float, 2> &a = line[f], &b = line[(f + 1) % m];
            const float span = at[f + 1] - at[f];
            const float t = span > 1.0e-4f ? (s - at[f]) / span : 0.0f;
            out[static_cast<size_t>(k)] = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t};
        }
        return out;
    };
    // the spline every quarter unit, in even steps
    std::vector<std::array<float, 2>> fine;
    for (float along = 0.0f; along < length; along += 0.25f)
    {
        float p[2];
        onWay(along, p);
        fine.push_back({p[0], p[1]});
    }
    float arc = 0.0f;
    std::vector<std::array<float, 2>> line = evenly(fine, arc);
    // its corners rounded off (a waypoint may turn sharply, even back on
    // itself, where the reef boxed the walk in): averaged with its
    // neighbours again and again, so no bend is tighter than a few
    // units round, then in even steps again
    for (int pass = 0; pass < 60; ++pass)
    {
        const std::vector<std::array<float, 2>> before = line;
        const size_t m = line.size();
        for (size_t k = 0; k < m; ++k)
            for (int c = 0; c < 2; ++c)
                line[k][static_cast<size_t>(c)] =
                    0.25f * before[(k + m - 1) % m][static_cast<size_t>(c)] +
                    0.5f * before[k][static_cast<size_t>(c)] +
                    0.25f * before[(k + 1) % m][static_cast<size_t>(c)];
    }
    line = evenly(line, arc);
    const int n = static_cast<int>(line.size());
    const float step = arc / static_cast<float>(n);
    evenLength = arc;
    std::vector<std::array<float, 4>> path(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k)
        path[static_cast<size_t>(k)] = {line[static_cast<size_t>(k)][0],
                                        line[static_cast<size_t>(k)][1], 0.0f, 1.0f};
    // the highest reef under the way and round it, as far out as the
    // fish goes (its sway, and a fish length)
    const float reach = kFishSway + 1.2f;
    std::vector<float> wanted(static_cast<size_t>(n)), side(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k)
    {
        const std::array<float, 4> &p = path[static_cast<size_t>(k)];
        float around = reef.floorAt(p[0], p[1]);
        for (int r = 0; r < 12; ++r)
        {
            const float a = static_cast<float>(r) * 0.5236f;
            const float ring = r % 2 == 0 ? reach : reach * 0.5f;
            around = fmaxf(around, reef.floorAt(p[0] + cosf(a) * ring, p[1] + sinf(a) * ring));
        }
        side[static_cast<size_t>(k)] = around;
        // hover over what is under it; 1.7 over the highest round it (0.9
        // for a fish's half height, the rest for the smoothing below)
        wanted[static_cast<size_t>(k)] =
            fmaxf(reef.floorAt(p[0], p[1]) + fish.hover, around + 1.7f);
    }
    // no steeper than 1 in 3, going round the loop twice each way
    const float slope = step / 3.0f;
    std::vector<float> y = wanted;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int k = 0; k < 2 * n; ++k)
        {
            const size_t c = static_cast<size_t>(k % n), b = static_cast<size_t>((k + n - 1) % n);
            y[c] = fmaxf(y[c], y[b] - slope);
        }
        for (int k = 2 * n - 1; k >= 0; --k)
        {
            const size_t c = static_cast<size_t>(k % n), a = static_cast<size_t>((k + 1) % n);
            y[c] = fmaxf(y[c], y[a] - slope);
        }
    }
    // rounded off (an average over five points: at most 0.7 lower than
    // the line it rounds, inside the 0.8 left for it above)
    for (int k = 0; k < n; ++k)
    {
        float sum = 0.0f;
        for (int d = -2; d <= 2; ++d)
            sum += y[static_cast<size_t>((k + d + n) % n)];
        path[static_cast<size_t>(k)][2] = fminf(sum / 5.0f, kFishCeiling);
    }
    // The room to the sides: none where the highest reef round it comes
    // within a fish's half height of the height it swims at (the surface
    // keeps it down), all of it a unit clear of that; easing in over a
    // few strides before such a place and out after it.
    std::vector<float> room(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k)
        room[static_cast<size_t>(k)] = fminf(
            fmaxf(path[static_cast<size_t>(k)][2] - 0.9f - side[static_cast<size_t>(k)], 0.0f),
            1.0f);
    const float ease = step / 16.0f;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int k = 0; k < 2 * n; ++k)
        {
            const size_t c = static_cast<size_t>(k % n), b = static_cast<size_t>((k + n - 1) % n);
            room[c] = fminf(room[c], room[b] + ease);
        }
        for (int k = 2 * n - 1; k >= 0; --k)
        {
            const size_t c = static_cast<size_t>(k % n), a = static_cast<size_t>((k + 1) % n);
            room[c] = fminf(room[c], room[a] + ease);
        }
    }
    for (int k = 0; k < n; ++k)
        path[static_cast<size_t>(k)][3] = room[static_cast<size_t>(k)];
    return path;
}

// The reef, built once from the sea as built (no OpenGL, the same for
// every renderer).
Reef findReef()
{
    Grid g;
    buildSeaBed(g, sampleRide());

    // For every column: how far it is from the underwater ride (across),
    // and the top of the room the train needs near it.
    const size_t columns = static_cast<size_t>(kSizeXZ * kSizeXZ);
    std::vector<float> away(columns, 1.0e9f), room(columns, -1.0e9f);
    const float sight = 100.0f, wide = 5.0f;
    for (int type = 1; type <= 3; ++type)
        for (float u = 0.0f; u <= static_cast<float>(kLandStart) + 1.0f; u += 1.0f / 64.0f)
        {
            float p[3];
            ridePoint(u, type, p);
            const float reach = type == 2 ? sight : wide;
            for (int bx = blockOf(p[0] - reach); bx <= blockOf(p[0] + reach); ++bx)
                for (int bz = blockOf(p[2] - reach); bz <= blockOf(p[2] + reach); ++bz)
                {
                    if (bx < -kHalf || bx >= kHalf || bz < -kHalf || bz >= kHalf)
                        continue;
                    const float dx = centerOf(bx) - p[0], dz = centerOf(bz) - p[2];
                    const float d = sqrtf(dx * dx + dz * dz);
                    const size_t c = Reef::at(bx, bz);
                    away[c] = fminf(away[c], d);
                    if (d < wide)
                        room[c] = fmaxf(room[c], p[1] + 4.0f);
                }
        }

    // What the fish keep over, column by column, then the highest of each
    // column and its neighbours.
    std::vector<float> top(columns);
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const size_t c = Reef::at(bx, bz);
            top[c] = fmaxf(static_cast<float>(g.top(bx, bz) + 1) * kBlock, room[c]);
        }
    Reef reef;
    reef.cave = surveyCave(g);
    reef.floor.assign(columns, 0.0f);
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            float highest = -1.0e9f;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dz = -1; dz <= 1; ++dz)
                {
                    const int nx = (std::min)((std::max)(bx + dx, -kHalf), kHalf - 1);
                    const int nz = (std::min)((std::max)(bz + dz, -kHalf), kHalf - 1);
                    highest = fmaxf(highest, top[Reef::at(nx, nz)]);
                }
            reef.floor[Reef::at(bx, bz)] = highest;
        }

    // Can a fish go here? Water deep enough to swim over the reef at
    // least `hover` high and keep a block under the surface (kFishCeiling).
    auto open = [&](float x, float z, float hover) {
        const int bx = blockOf(x), bz = blockOf(z);
        if (bx < -kHalf + 2 || bx >= kHalf - 2 || bz < -kHalf + 2 || bz >= kHalf - 2)
            return false;
        return reef.floorAt(x, z) <= kFishCeiling - 0.7f - hover;
    };

    int tropicalTurn = 0;
    for (int bx = -kHalf; bx < kHalf; bx += 2)
        for (int bz = -kHalf; bz < kHalf; bz += 2)
        {
            const float x = centerOf(bx) + (unit(bx, bz, 651u) - 0.5f) * kBlock * 2.0f;
            const float z = centerOf(bz) + (unit(bx, bz, 652u) - 0.5f) * kBlock * 2.0f;
            const int cbx = blockOf(x), cbz = blockOf(z);
            if (cbx < -kHalf || cbx >= kHalf || cbz < -kHalf || cbz >= kHalf)
                continue;
            const int columnTop = g.top(cbx, cbz);
            if (columnTop >= -1)
                continue;
            const float d = away[Reef::at(cbx, cbz)];
            // denser near the ride, a few further off
            const float nearby = d < 40.0f ? 1.0f : d < 70.0f ? 0.6f : d < sight ? 0.2f : 0.03f;
            const bool coral = isCoral(g.get(cbx, columnTop, cbz));
            const bool reefy = coral || inReef(x, z);
            const float roll = unit(bx, bz, 653u);
            const float pick = unit(bx, bz, 655u);
            const float stretchOf = unit(bx, bz, 657u);
            float reachX = 0.0f; // how far from (x, z) its way goes, at most
            // what swims here and how many, each alone on its own way (fish
            // in schools, or following one another, looked unnatural): its
            // pace and its height over the reef somewhere in these ranges
            ReefFish kind{};
            int count = 0;
            bool tropical = false;
            float speedLo = 0.0f, speedRange = 0.0f, hoverLo = 0.0f, hoverRange = 0.0f;
            if (reefy && roll < (coral ? 0.55f : 0.3f) * nearby)
            {
                tropical = true;
                // tropical fish over the coral: one to five about here;
                // every variety in turn, so all of them are about
                // (bz steps by 2, so its low bit would always give four)
                count = pick < 0.45f  ? 1
                        : pick < 0.7f ? 2
                        : pick < 0.9f ? 3
                                      : 4 + static_cast<int>(unit(bx, bz, 662u) * 1.999f);
                reachX = 20.0f + stretchOf * 25.0f;
                speedLo = 2.0f;
                speedRange = 1.4f;
                hoverLo = 1.4f;
                hoverRange = 3.0f;
            }
            else if (reefy && roll > 0.97f && d < 70.0f)
            {
                kind.what = PUFFER_FISH;
                count = 1;
                reachX = 10.0f + stretchOf * 8.0f;
                speedLo = 0.9f;
                hoverLo = 1.2f;
                hoverRange = 1.5f;
            }
            else if (!reefy && roll < 0.14f * nearby && d > 8.0f)
            {
                // cod and salmon over the sand and the kelp, one to three
                // about here, so no stretch of the ride is without a fish
                kind.what = pick < 0.6f ? COD_FISH : SALMON_FISH;
                count = 1 + static_cast<int>(unit(bx, bz, 656u) * 2.999f);
                reachX = 30.0f + stretchOf * 25.0f;
                speedLo = 3.4f;
                speedRange = 1.4f;
                hoverLo = 3.0f;
                hoverRange = 4.0f;
            }
            else
                continue;
            for (int one = 0; one < count; ++one)
            {
                const int seed = (bx * 977 + bz) * 8 + one;
                ReefFish s = kind;
                if (tropical)
                    s.what = tropicalTurn % kTropicalCount;
                s.phase = unit(seed, 1, 654u) * 6.2832f;
                s.speed = speedLo + unit(seed, 2, 658u) * speedRange;
                s.hover = hoverLo + unit(seed, 3, 659u) * hoverRange;
                if (!open(x, z, s.hover))
                    continue;
                // Its way: a walk of waypoints a few fish lengths apart, each
                // turning a little left or right of the last, turning more
                // where the reef is too shallow ahead, and back towards (x, z)
                // when it has gone far; the last joins the first. So the way
                // wanders and crosses itself, and comes round again only
                // after a few minutes.
                const float reachZ = reachX * (0.6f + 0.8f * unit(seed, 0, 660u));
                std::vector<std::array<float, 3>> way;
                float px = x, pz = z, heading = s.phase;
                const int wanted = 48;
                way.push_back({px, pz, 0.0f});
                for (int k = 1; k < wanted; ++k)
                {
                    const float step = 6.0f + 6.0f * unit(seed, k, 671u);
                    const float ex = (px - x) / reachX, ez = (pz - z) / reachZ;
                    const float home = atan2f(z - pz, x - px);
                    float turn = (unit(seed, k, 672u) - 0.5f) * 1.6f;
                    if (ex * ex + ez * ez > 0.6f)
                    {
                        // far out: lean round towards the middle
                        float back = home - heading;
                        back -= 6.2832f * floorf((back + 3.1416f) / 6.2832f);
                        turn = 0.5f * turn + 0.6f * back;
                    }
                    bool moved = false;
                    for (int tries = 0; tries < 9 && !moved; ++tries)
                    {
                        // the turn it wanted, then more and more either way
                        const float swing = static_cast<float>((tries + 1) / 2) * 0.5f;
                        const float h = heading + turn + (tries % 2 == 0 ? swing : -swing);
                        // never more than about 100 degrees from the last step,
                        // so it does not double back
                        float bend = h - heading;
                        bend -= 6.2832f * floorf((bend + 3.1416f) / 6.2832f);
                        if (fabsf(bend) > 1.8f)
                            continue;
                        const float nx = px + cosf(h) * step, nz = pz + sinf(h) * step;
                        const float fx = (nx - x) / reachX, fz = (nz - z) / reachZ;
                        if (fx * fx + fz * fz <= 1.0f && open(nx, nz, s.hover) &&
                            open(0.5f * (px + nx), 0.5f * (pz + nz), s.hover))
                        {
                            heading = h;
                            px = nx;
                            pz = nz;
                            moved = true;
                        }
                    }
                    if (!moved)
                        break; // boxed in: its way ends here
                    way.push_back({px, pz, 0.0f});
                }
                // The whole way, the leg back to the start too, over water
                // deep enough (checked at every point of the even path); where
                // it is not, or the leg back is too short to turn smoothly
                // into, the way ends a waypoint sooner.
                bool clear = false;
                std::vector<std::array<float, 4>> path;
                while (!clear && way.size() >= 24)
                {
                    // the leg back: long enough, and not turning more than
                    // 120 degrees into it or out of it (rounded off after)
                    const std::array<float, 3> &end = way.back(), &before = way[way.size() - 2];
                    const float bx0 = end[0] - before[0], bz0 = end[1] - before[1];
                    const float cx = way[0][0] - end[0], cz = way[0][1] - end[1];
                    const float ax = way[1][0] - way[0][0], az = way[1][1] - way[0][1];
                    const float cl = sqrtf(cx * cx + cz * cz);
                    const bool sharp =
                        bx0 * cx + bz0 * cz < -0.5f * sqrtf(bx0 * bx0 + bz0 * bz0) * cl ||
                        cx * ax + cz * az < -0.5f * cl * sqrtf(ax * ax + az * az);
                    if (cl < 4.0f || sharp)
                    {
                        way.pop_back();
                        continue;
                    }
                    float along = 0.0f;
                    for (size_t k = 0; k < way.size(); ++k)
                    {
                        way[k][2] = along;
                        const std::array<float, 3> &next = way[(k + 1) % way.size()];
                        along += sqrtf((next[0] - way[k][0]) * (next[0] - way[k][0]) +
                                       (next[1] - way[k][1]) * (next[1] - way[k][1]));
                    }
                    path = fishPath(reef, s, way, along, s.length);
                    clear = true;
                    for (size_t k = 0; clear && k < path.size(); ++k)
                        clear = open(path[k][0], path[k][1], 0.9f);
                    if (!clear)
                        way.pop_back();
                }
                // not round again within a minute
                if (!clear || s.length < 60.0f * s.speed)
                    continue;
                s.first = static_cast<int>(reef.path.size());
                s.points = static_cast<int>(path.size());
                reef.path.insert(reef.path.end(), path.begin(), path.end());
                // where on its way it is at the start, so the fish that start
                // from the same place are not together then
                s.start = unit(seed, 4, 663u) * s.length;
                tropicalTurn += tropical ? 1 : 0;
                reef.fish.push_back(s);
            }
        }

    // Squid, each alone in the open water beside the ride (16 to 50 units
    // from it), well over the reef and the kelp and under the fish's
    // ceiling, here and there; between the ruins and the wreck, where it is
    // darkest, glow squid instead, a few more of them.
    for (int bx = -kHalf + 4; bx < kHalf - 4; bx += 5)
        for (int bz = -kHalf + 4; bz < kHalf - 4; bz += 5)
        {
            SquidSpot q{};
            q.x = centerOf(bx) + (unit(bx, bz, 681u) - 0.5f) * kBlock * 4.0f;
            q.z = centerOf(bz) + (unit(bx, bz, 682u) - 0.5f) * kBlock * 4.0f;
            const int cbx = blockOf(q.x), cbz = blockOf(q.z);
            const float d = away[Reef::at(cbx, cbz)];
            if (d < 16.0f || d > 50.0f)
                continue;
            // the first layout's region of the ruins and the wreck, scaled out
            q.glow = q.x > -122.0f * kScale && q.x < -34.0f * kScale && q.z > 168.0f * kScale &&
                     q.z < 208.0f * kScale;
            if (unit(bx, bz, 683u) > (q.glow ? 0.4f : 0.2f))
                continue;
            q.radius = 5.0f + 5.0f * unit(bx, bz, 684u);
            // the highest reef in its patch, a squid length past it, and no
            // nearer the ride than 12 anywhere in it
            float high = -1.0e9f;
            bool clear = true;
            for (int r = 0; r < 16 && clear; ++r)
            {
                const float a = static_cast<float>(r) * 0.3927f;
                for (float out : {0.0f, q.radius * 0.5f, q.radius - 4.0f, q.radius + 4.0f})
                {
                    const float px = q.x + cosf(a) * out, pz = q.z + sinf(a) * out;
                    const int pbx = blockOf(px), pbz = blockOf(pz);
                    if (pbx < -kHalf || pbx >= kHalf || pbz < -kHalf || pbz >= kHalf ||
                        away[Reef::at(pbx, pbz)] < 12.0f)
                        clear = false;
                    else
                        high = fmaxf(high, reef.floorAt(px, pz));
                }
            }
            q.y = fminf(high + 8.0f + 6.0f * unit(bx, bz, 685u), kFishCeiling - 3.0f);
            if (!clear || q.y < high + 7.0f)
                continue;
            q.phase = unit(bx, bz, 686u) * 6.2832f;
            q.id = static_cast<int>(reef.squid.size());
            reef.squid.push_back(q);
        }
    return reef;
}

const Reef &theReef()
{
    static const Reef reef = findReef();
    return reef;
}

void addFishShape(Life &life, const unsigned char body[3], const unsigned char fin[3], float wag)
{
    life.colour(body);
    life.box(-0.22f, -0.35f, -0.55f, 0.22f, 0.35f, 0.6f);
    life.box(-0.16f, -0.24f, 0.6f, 0.16f, 0.2f, 0.85f);
    // a black dot of an eye on each side of the head
    life.colour(16, 16, 20);
    life.box(-0.235f, 0.06f, 0.34f, 0.235f, 0.2f, 0.48f);
    life.colour(fin);
    life.box(-0.24f, -0.37f, -0.05f, 0.24f, 0.37f, 0.15f); // stripe
    life.box(-0.05f, 0.35f, -0.35f, 0.05f, 0.6f, 0.2f);    // dorsal fin
    life.push();
    life.translate(0.0f, 0.0f, -0.55f);
    life.rotate(wag, 0.0f, 1.0f, 0.0f);
    life.box(-0.06f, -0.38f, -0.5f, 0.06f, 0.38f, 0.0f);
    life.pop();
}

// Cutout glass uses the same two-sided alpha test as fish fins. Repeat the
// glints on each tile of the unfolded box, leaving most texels transparent.
SeaCreatures::Picture galleryGlass()
{
    SeaCreatures::Picture p;
    p.width = 256;
    p.height = 128;
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
        {
            const int u = x % 64, v = y % 64;
            const bool shine =
                (u + v >= 28 && u + v <= 29 && u > 7 && u < 24) || (u + v == 36 && u > 9 && u < 19);
            const bool edge = u == 0 || v == 0;
            for (int c :
                 {shine ? 185 : 70, shine ? 246 : 156, shine ? 255 : 179, shine || edge ? 255 : 0})
                p.rgba.push_back(static_cast<unsigned char>(c));
        }
    return p;
}

void viewingTube(Life &life, const CaveLayout &cave)
{
    life.push();
    life.translate(hallX, -30, 0);
    for (int i = 0; i < CaveLayout::bays; ++i)
    {
        const float z = cave.frames[i].z, next = cave.frames[i + 1].z;
        if (life.atlas >= 0)
        {
            const auto pane = [&](float x0, float y0, float x1, float y1) {
                life.colour(240, 255, 255);
                life.box(x0, y0, z, x1, y1, next);
                auto &b = life.out.back();
                b.picture = kGlassPicture;
                // Glass has its own 4 x 2 net of 64-pixel tiles, independent of the tour atlas.
                b.netU[0] = b.netV[0] = 0;
                for (int j = 1; j <= 3; ++j)
                {
                    b.netU[j] = 0.25f;
                    b.netV[j] = 0.5f;
                }
            };
            pane(-8, -4, -7.96f, 7);
            pane(7.96f, -4, 8, 7);
            pane(-8, 7, 8, 7.04f);
        }
        life.colour(31, 75, 89);
        for (float x : {-8.f, 8.f})
        {
            life.box(x - 0.18f, 6.8f, z, x + 0.18f, 7.22f, next);
            life.box(x - 0.38f, -4, z, x + 0.38f, -2, next);
        }
    }
    for (int i = 0; i <= CaveLayout::bays; i += 2)
    {
        const auto &frame = cave.frames[i];
        const float z = frame.z;
        const bool portal = i == 0 || i == CaveLayout::bays;
        life.colour(44, 93, 108);
        // Leave headroom for Chase at both portals and a clear view of the eye.
        if (!portal && fabsf(z - 29) > 10)
            life.box(-8.4f, 6.6f, z - 0.32f, 8.4f, 7.4f, z + 0.32f);
        else
            for (float x : {-7.f, 7.f})
                life.box(x - 1.4f, 6.6f, z - 0.32f, x + 1.4f, 7.4f, z + 0.32f);
        for (int k = 0; k < 2; ++k)
        {
            const float x = k == 0 ? -8.f : 8.f;
            const float foot = frame.foot[k] + 29.5f;
            life.colour(47, 67, 91);
            life.box(x - 0.86f, foot, z - 0.86f, x + 0.86f, foot + 1.6f, z + 0.86f);
            if (portal)
            {
                life.box(x - 1, 7.1f, z - 1, x + 1, frame.roof + 30.5f, z + 1);
                const float wall = copysignf(frame.wall[k], x);
                life.box(fminf(x, wall), foot, z - 1, fmaxf(x, wall), frame.roof + 30.5f, z + 1);
            }
            life.colour(44, 93, 108);
            life.box(x - 0.34f, foot, z - 0.36f, x + 0.34f, 7.3f, z + 0.36f);
            life.colour(112, 194, 190);
            life.box(x - 0.51f, 5.8f, z - 0.48f, x + 0.51f, 7.22f, z + 0.48f);
            life.colour(44, 93, 108);
        }
    }
    life.pop();
}

// A lantern-eyed squid travels head first. A delayed wave moves down each arm.
void deepVisitor(Life &life, float t)
{
    const float age = t - 93.75f;
    life.push();
    life.translate(hallX + 30 * tanhf(age * 0.9f), -16.9f + 0.4f * sinf(age * 3), 29);
    life.colour(19, 27, 57);
    life.box(-6, -3.7f, -4, 7, 3.7f, 4);
    life.box(7, -3, -3, 12, 3, 3);
    life.box(12, -2, -2, 15, 2, 2);
    life.colour(55, 42, 90);
    life.box(-5, -4.1f, -4.6f, 3, 4.1f, 4.6f);
    for (float side : {-1.f, 1.f})
    {
        life.push();
        life.scale(1, 1, side);
        life.colour(9, 18, 32);
        life.box(-4, -2.6f, 4.5f, 1, 2.4f, 5);
        // Open the eyelids only after the second shoal has passed.
        const float open =
            TourShow::fade(t, 93.06f, 93.42f) * (1 - TourShow::fade(t, 94.18f, 94.55f));
        if (open > 0)
        {
            life.glow = 1.15f * open;
            life.colour(255, 145, 38);
            life.box(-3.4f, -1.86f * open, 5, 0.4f, 1.86f * open, 5.1f);
            life.glow = 0;
            life.colour(5, 12, 24);
            const float pupil = -1.5f - 0.62f * tanhf(4 * age);
            life.box(pupil - 0.55f, -1.73f * open, 5.1f, pupil + 0.55f, 1.73f * open, 5.2f);
        }
        life.pop();
    }
    for (int arm = 0; arm < 8; ++arm)
    {
        const float a = static_cast<float>(arm) * 0.785398f;
        life.push();
        life.translate(-5, 2.5f * sinf(a), 3.3f * cosf(a));
        ScenePoint joint = {0, 0, 0};
        for (int j = 1; j <= 8; ++j)
        {
            const float f = static_cast<float>(j);
            const ScenePoint tip = {-3 * f, 1.3f * sinf(3 * age + a - f * 0.68f),
                                    f * cosf(a) + 2 * sinf(2 * age - f * 0.6f)};
            const float length =
                std::hypot(tip[0] - joint[0], tip[1] - joint[1], tip[2] - joint[2]);
            pathFrame(life, joint, tip, true);
            const float r = 1.14f - 0.09f * f;
            life.colour(52, 37 + 3 * j, 95 + 4 * j);
            life.box(-r, -r, -0.28f, r, r, length + 0.28f);
            // A dim pulse follows the eye down the trailing arms.
            const float pulse = t - 93.12f - f * 0.055f;
            if (pulse > 0 && pulse < 1.f)
            {
                life.glow = 0.62f * sinf(3.14159265f * pulse);
                life.colour(49, 183, 205);
                life.box(-0.37f * r, -r - 0.09f, 0.8f, 0.37f * r, -r + 0.02f, 1.45f);
                life.glow = 0;
            }
            life.pop();
            joint = tip;
        }
        life.pop();
    }
    life.pop();
}

// Keep the return arc in open water. Across the glass, even the lowest
// swimmer clears the crossbeams. Only dive outside the side posts.
void schoolPoint(int school, float phase, float t, float p[3])
{
    const float angle = 0.45f * (t - (school == 0 ? 90.85f : 92.65f)) + 0.25f * sinf(phase);
    p[0] = (school == 0 ? 34.f : -34.f) * sinf(angle);
    p[1] = -18.4f + 1.2f * cosf(phase) + 0.6f * sinf(phase + 3 * t) -
           10 * TourShow::fade(fabsf(p[0]), 12.f, 26.f);
    p[2] = (school == 0 ? 164.f : 72.f) + 7 * sinf(phase * 1.7f) + 9 * (1 - cosf(angle));
}

void gallery(Life &life, float t, const std::vector<SeaCreatures::Picture> *pictures,
             const CaveLayout &cave)
{
    life.surface = Surface::Stone;
    viewingTube(life, cave);
    life.surface = Surface::Skin;
    deepVisitor(life, t);
    for (int school = 0; school < 2; ++school)
        for (int i = 0; i < 26; ++i)
        {
            const float phase = static_cast<float>(i) * 2.4f;
            float p[3], a[3], b[3];
            schoolPoint(school, phase, t, p);
            schoolPoint(school, phase, t - 0.01f, a);
            schoolPoint(school, phase, t + 0.01f, b);
            const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
            const FishLook look = fishLook((i % 3) + school * 5);
            const float wag = 22 * sinf(t * 13 + phase);
            life.push();
            life.translate(hallX + p[0], p[1], p[2]);
            life.rotate(atan2f(dx, dz) * 57.29578f, 0, 1, 0);
            life.rotate(-atan2f(dy, sqrtf(dx * dx + dz * dz)) * 57.29578f, 1, 0, 0);
            life.scale(1.65f, 1.65f, 1.65f);
            if (wears(pictures, look.picture))
                addCreature(life, look.kind, look.picture, wag);
            else
                addFishShape(life, look.body, look.fin, wag);
            life.pop();
        }
}

void addTurtle(Life &life, float time)
{
    life.colour(58, 112, 70);
    life.box(-1.1f, -0.35f, -1.4f, 1.1f, 0.35f, 1.4f);
    life.colour(96, 150, 84);
    life.box(-0.8f, 0.35f, -1.05f, 0.8f, 0.6f, 1.05f); // top of the shell
    life.colour(206, 196, 140);
    life.box(-0.95f, -0.48f, -1.2f, 0.95f, -0.35f, 1.2f); // plastron
    life.colour(120, 160, 96);
    life.box(-0.35f, -0.2f, 1.4f, 0.35f, 0.3f, 2.1f); // head
    life.colour(16, 16, 20);
    life.box(-0.37f, 0.08f, 1.8f, 0.37f, 0.22f, 1.94f); // eyes
    life.colour(120, 160, 96);
    life.box(-0.75f, -0.1f, -1.9f, -0.3f, 0.05f, -1.3f);
    life.box(0.3f, -0.1f, -1.9f, 0.75f, 0.05f, -1.3f);
    const float flap = sinf(time * 2.0f) * 26.0f;
    for (int side = -1; side <= 1; side += 2)
    {
        life.push();
        life.translate(1.1f * static_cast<float>(side), 0.0f, 0.8f);
        life.rotate(flap * static_cast<float>(side), 0.0f, 0.0f, 1.0f);
        if (side > 0)
            life.box(0.0f, -0.08f, -0.35f, 1.6f, 0.08f, 0.35f);
        else
            life.box(-1.6f, -0.08f, -0.35f, 0.0f, 0.08f, 0.35f);
        life.pop();
    }
}

// The squid and the dolphin without a pack's pictures: their models' boxes
// in plain colours (one for each box, as SeaCreatures builds them) and
// dark eyes.
const PlainLook &plainSquid(bool glow)
{
    static const PlainLook squid = {{{38, 58, 88}, {52, 76, 108}},
                                    {0, {-6.1f, 2.0f, -1.0f}, {12.2f, 2.0f, 2.0f}, 0, 0}};
    static const PlainLook glowing = {{{28, 112, 122}, {70, 180, 172}},
                                      {0, {-6.1f, 2.0f, -1.0f}, {12.2f, 2.0f, 2.0f}, 0, 0}};
    return glow ? glowing : squid;
}
const PlainLook &plainDolphin()
{
    static const PlainLook dolphin = {{{112, 124, 140},
                                       {92, 104, 120},
                                       {92, 104, 120},
                                       {92, 104, 120},
                                       {112, 124, 140},
                                       {92, 104, 120},
                                       {120, 132, 148},
                                       {160, 168, 178}},
                                      {6, {-4.1f, -1.0f, -1.0f}, {8.2f, 1.0f, 1.0f}, 0, 0}};
    return dolphin;
}

// A squid at `time` (Reef::squid), as the game's swims: it spreads its
// tentacles slowly, closes them hard and shoots forward, then coasts and
// drifts a while before the next stroke. No two strokes alike: each its
// own length (0.34 to 1.66 times the squid's own pace, most near it: each
// end moves up to a third of a pace either way), its own push and
// its own spread, so the squid never keep time with one another or with
// themselves. Its way is a wandering path in its patch (wanderAt()), not
// a ring; it turns along it, head first, tipped further over the faster
// it goes.
void addSquid(Life &life, const SquidSpot &q, float time,
              const std::vector<SeaCreatures::Picture> *pictures)
{
    const float pace = 2.4f + 1.4f * (q.phase / 6.2832f); // seconds a stroke, on average
    // a stroke's start: k paces in, moved up to a third of a pace either
    // way, so the strokes are of every length but still in order
    const auto start = [&](float k) {
        return (k + 0.66f * (unit(static_cast<int>(k), q.id, 691u) - 0.5f)) * pace;
    };
    const float t = time + q.phase * pace;
    float k = floorf(t / pace);
    if (t < start(k))
        k -= 1.0f;
    else if (t >= start(k + 1.0f))
        k += 1.0f;
    const float t0 = start(k), t1 = start(k + 1.0f);
    const float f = (t - t0) / (t1 - t0);
    // how far it has come: 2.2 units a stroke on average, each stroke a
    // little more or less (cumulative, but every stroke's own end stays
    // within half a unit of 2.2 k)
    const auto reach = [&](float n) {
        return (n + 0.45f * (unit(static_cast<int>(n), q.id, 692u) - 0.5f)) * 2.2f;
    };
    const float d0 = reach(k), d1 = reach(k + 1.0f);
    const float spread = 26.0f + 22.0f * unit(static_cast<int>(k), q.id, 693u);
    const float rest = 0.35f + 0.25f * unit(static_cast<int>(k), q.id, 694u); // when it closes
    float flare = 0.0f, push = 0.0f, speed = 0.0f;
    if (f < rest)
    {
        // coasting to a stop, then spreading the tentacles slowly
        const float open = f / rest;
        flare = spread * open * open * (3.0f - 2.0f * open);
    }
    else
    {
        const float g = (f - rest) / (1.0f - rest);
        flare = spread * fmaxf(1.0f - g * 4.0f, 0.0f);
        push = 1.0f - (1.0f - g) * (1.0f - g) * (1.0f - g);
        // (eased in over the first eighth, so it tips over smoothly
        // instead of snapping as the stroke starts)
        speed = (1.0f - g) * (1.0f - g) * fminf(g * 8.0f, 1.0f) * (d1 - d0) / 2.2f;
    }
    const float along = (d0 + (d1 - d0) * push) / q.radius;
    float here[3], ahead[3];
    wanderAt(along * 0.5f, q.phase, false, here);
    wanderAt(along * 0.5f + 0.02f, q.phase, false, ahead);
    const float dx = ahead[0] - here[0], dz = ahead[2] - here[2];
    life.push();
    // (0.7 of the radius on each axis: within it all round)
    life.translate(q.x + here[0] * 0.7f * q.radius,
                   q.y + 1.2f * here[1] + 0.5f * sinf(time * 0.37f + q.phase),
                   q.z + here[2] * 0.7f * q.radius);
    life.rotate(atan2f(dx, dz) * 57.29578f, 0.0f, 1.0f, 0.0f);
    life.rotate(45.0f + 8.0f * here[1] + 30.0f * fminf(speed, 1.2f), 1.0f, 0.0f, 0.0f);
    const float size = 1.7f + 0.6f * unit(q.id, 0, 695u);
    life.scale(size, size, size);
    const int kind = q.glow ? SeaCreatures::GLOW_SQUID : SeaCreatures::SQUID;
    const int picture = q.glow ? GLOW_SQUID_PICTURE : SQUID_PICTURE;
    // a glow squid glows, as the game's shines in the dark, dimly enough
    // not to stand out from the reef's own lights
    life.glow = q.glow ? 0.3f : 0.0f;
    addCreature(life, kind, wears(pictures, picture) ? picture : -1, flare + 4.0f,
                &plainSquid(q.glow));
    life.glow = 0.0f;
    life.pop();
}

// A pod of dolphins' patch of water (a Lap) and when each comes up to
// breathe: they swim 4 to 11 under the surface, rising and sinking, and
// every `kBreath` seconds leap clear of the water and dive back in.
const float kBreath = 14.0f;
void dolphinAt(const Lap &lap, float time, float leap, float out[3])
{
    float w[3];
    wanderAt(time * lap.speed / kScale + lap.phase, lap.phase, false, w);
    const float cycle = time / kBreath + leap;
    const float f = cycle - floorf(cycle);
    float y = lap.y + 3.2f * sinf(f * 6.2832f);
    // the leap, at the top of the rise: about a second and a half through
    // the air, on an arch that starts and ends level (sin squared), so the
    // dolphin's pitch, taken from its path, eases up and down instead of
    // snapping at the take-off and the dive
    if (f > 0.16f && f < 0.34f)
    {
        const float s = sinf((f - 0.16f) / 0.18f * 3.1416f);
        y += 11.0f * s * s;
    }
    out[0] = lap.x * kScale + w[0] * lap.radiusX * kScale;
    out[1] = y;
    out[2] = lap.z * kScale + w[2] * lap.radiusZ * kScale;
}

// A dolphin of a pod: one after another on the pod's way, each a little
// to its own side, leaping one after the other.
void addDolphin(Life &life, const Lap &lap, int one, float time,
                const std::vector<SeaCreatures::Picture> *pictures)
{
    const float own = time - 1.1f * static_cast<float>(one);
    const float leap = 0.05f * static_cast<float>(one);
    float here[3], next[3];
    dolphinAt(lap, own, leap, here);
    dolphinAt(lap, own + 0.05f, leap, next);
    const float dx = next[0] - here[0], dy = next[1] - here[1], dz = next[2] - here[2];
    const float flat = sqrtf(dx * dx + dz * dz) + 1.0e-5f;
    const float side = one == 0 ? 0.0f : (one % 2 == 1 ? 2.5f : -2.5f);
    const float pitch = fmaxf(-1.1f, fminf(1.1f, atan2f(dy, flat)));
    life.push();
    life.translate(here[0] + dz / flat * side, here[1], here[2] - dx / flat * side);
    life.rotate(atan2f(dx, dz) * 57.29578f, 0.0f, 1.0f, 0.0f);
    life.rotate(-pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
    life.scale(lap.scale, lap.scale, lap.scale);
    addCreature(life, SeaCreatures::DOLPHIN,
                wears(pictures, DOLPHIN_PICTURE) ? DOLPHIN_PICTURE : -1,
                sinf(own * 6.0f + lap.phase) * 10.0f, &plainDolphin());
    life.pop();
}

} // namespace

// The blocks and their meshes, made on a thread of their own so the window
// keeps drawing meanwhile; prepare() turns them into vertex buffers.
struct OceanWorld::Build
{
    std::thread worker;
    std::atomic<bool> done{false};
    std::atomic<int> permille{0};
    std::vector<Chunk> chunks; // the boxes; the lists are made from the meshes below
    std::vector<Batches> solids, plants;
    Batches beyond = Batches(kTextureCount);
    std::vector<unsigned char> solid; // per block: kept for solidAt()

    ~Build()
    {
        if (worker.joinable())
            worker.join();
    }
    void run();
};

// The sea life's corners in the world, as one vertex buffer: each box's 24
// (SeaCreatures::kCube) drawn as quads, a run of them for each picture
// (seaLife() sorts them so; the glow is each vertex's).
struct OceanWorld::LifeMesh
{
    struct Run
    {
        int picture;
        GLint first;
        GLsizei count;
    };
    std::vector<LifeVertex> vertices; // lifeVertices()
    std::vector<Run> runs;
    float top = 0.0f; // the highest of them
    GLuint buffer = 0;
    size_t capacity = 0;          // bytes the buffer holds
    std::vector<GLuint> textures; // one for each life picture, 0 for none
    float show = -1;
    float time = 0.0f;     // when the vertices were made
    bool fresh = false;    // they are, for `time` and the pictures
    bool uploaded = false; // ... and in `buffer`
    void forget()
    {
        buffer = 0;
        capacity = 0;
        textures.clear();
        fresh = false;
        uploaded = false;
    }
    void release()
    {
        if (buffer != 0)
            glDeleteBuffers(1, &buffer);
        for (GLuint texture : textures)
            if (texture != 0)
                glDeleteTextures(1, &texture);
        forget();
    }
};

OceanWorld::OceanWorld() : m_built(false)
{
}

OceanWorld::~OceanWorld()
{
}

float OceanWorld::seaFloor(float x, float z)
{
    const int bx = blockOf(x), bz = blockOf(z);
    const float cx = centerOf(bx), cz = centerOf(bz);
    const float edge = -WorldShape::inland(cx, cz);
    if (edge < 0.0f)
        return 0.0f; // under the island
    return static_cast<float>(seaBedTop(cx, cz, edge) + 1) * kBlock;
}

bool OceanWorld::solidAt(float x, float y, float z) const
{
    const int bx = blockOf(x), j = blockOf(y), bz = blockOf(z);
    if (m_solid.empty() || !Grid::inside(bx, j, bz))
        return false;
    return m_solid[Grid::index(bx, j, bz)] != 0;
}

bool OceanWorld::leftToIsland(float x, float z)
{
    // as buildTerrain decides it, for the block holding (x, z)
    return WorldShape::inland(centerOf(blockOf(x)), centerOf(blockOf(z))) > 0.0f;
}

float OceanWorld::waterLevel()
{
    return kWaterLevel;
}

void OceanWorld::releaseResources()
{
    BlockMesh::forgetShader();
    m_build.reset(); // the meshes are made again with the lists
    m_built = false;
    m_chunks.clear();
    m_far = BlockMesh::Mesh();
    m_arena.forget();
    m_textures.clear();
    if (m_lifeMesh)
        m_lifeMesh->forget();
    m_lifeUploadStale = true; // uploaded again into the new context
}

void OceanWorld::unload()
{
    m_build.reset(); // waits for a build under way
    m_arena.release();
    m_chunks.clear();
    m_far = BlockMesh::Mesh();
    std::vector<unsigned char>().swap(m_solid);
    m_built = false;
    if (m_lifeMesh)
        m_lifeMesh->release();
    m_lifeMesh.reset();
    std::vector<Box>().swap(m_life); // give the memory back, not only the size
}

// Integrate travel time along the actual B-spline once. Speed relaxes over
// distance so momentum carries out of dips even when seeking backwards.
namespace
{
constexpr int paceHz = 60;
constexpr int lastTick = static_cast<int>(TourShow::duration) * paceHz;
std::vector<float> ridePace()
{
    using TourShow::Cue;
    using TourShow::fade;
    constexpr Cue cues[] = {{0, 22.7f},      {5, 24},     {12, 28},  {25, 37},    {32, 41.5f},
                            {41, 48},        {48, 53},    {58, 61},  {61, 63.5f}, {64, 66.55f},
                            {66.5f, 67.65f}, {73, 70.6f}, {80, 74},  {84, 75.4f}, {89, 78},
                            {96, 80},        {102, 82},   {105, 83}, {112, 84},   {120, 84.7f}};

    constexpr int count = static_cast<int>(sizeof(cues) / sizeof(cues[0]));
    constexpr int resolution = 100;
    std::vector<float> cost(85 * resolution + 1), arc(cost.size());
    float prev[3];
    ridePoint(0, 3, prev);
    float speed = 1;
    for (int j = 1; j <= 85 * resolution; ++j)
    {
        float p[3];
        float u = static_cast<float>(j) / resolution;
        ridePoint(u, 3, p);
        float ds = std::hypot(p[0] - prev[0], p[1] - prev[1], p[2] - prev[2]);
        float grade = (p[1] - prev[1]) / fmaxf(ds, 0.001f);
        float drag = fade(u, 63.8f, 65.7f) * (1 - fade(u, 67.5f, 69.5f));
        float target = expf(-1.15f * grade) * (1 - 0.32f * drag);
        speed += (target - speed) * (1 - expf(-ds / 27));
        cost[j] = cost[j - 1] + ds / speed;
        arc[j] = arc[j - 1] + ds;
        for (int axis = 0; axis < 3; ++axis)
            prev[axis] = p[axis];
    }

    Cue keys[count];
    for (int j = 0; j < count; ++j)
        keys[j] = {cues[j].seconds, cost[static_cast<size_t>(lroundf(cues[j].u * resolution))]};
    const auto slope = [&](int i) {
        return (keys[i + 1].u - keys[i].u) / (keys[i + 1].seconds - keys[i].seconds);
    };
    // Harmonic mean tangents keep the climb, crest and braking monotone.
    const auto tangent = [&](int i) {
        if (i == 0 || i == count - 1)
            return 0.0f;
        return 2.0f / (1.0f / slope(i - 1) + 1.0f / slope(i));
    };
    // Filter physical distance, not the spline parameter: adjacent control
    // points are very unevenly spaced. Interpolate the same table on seeks.
    std::vector<float> distance(lastTick + 1);
    int i = 0;
    for (int frame = 0; frame <= lastTick; ++frame)
    {
        float t = static_cast<float>(frame) / paceHz;
        while (i < count - 2 && keys[i + 1].seconds < t)
            ++i;
        float h = keys[i + 1].seconds - keys[i].seconds;
        float x = (t - keys[i].seconds) / h;
        float y = 1 - x;
        float travel = keys[i].u + (keys[i + 1].u - keys[i].u) * x * x * (3 - 2 * x) +
                       h * x * y * (y * tangent(i) - x * tangent(i + 1));
        auto hi = std::lower_bound(cost.begin(), cost.end(), travel);
        size_t j = static_cast<size_t>(hi - cost.begin());
        float fraction = (travel - cost[j - 1]) / (cost[j] - cost[j - 1]);
        distance[frame] = arc[j - 1] + fraction * (arc[j] - arc[j - 1]);
    }

    // Symmetric Hann window avoids delaying the impact and splash. Narrow
    // it at both ends to preserve the stopped station and the full lap.
    constexpr int radius = 192;
    double weights[radius + 1];
    for (int k = 0; k <= radius; ++k)
        weights[k] = 1 + std::cos(3.141592653589793 * k / radius);
    std::vector<float> result(lastTick + 1);
    for (int frame = 0; frame <= lastTick; ++frame)
    {
        double sum = distance[frame] * weights[0], total = weights[0];
        int width = (std::min)(radius, (std::min)(frame, lastTick - frame));
        for (int k = 1; k <= width; ++k)
        {
            double w = weights[k * radius / width];
            sum += w * (static_cast<double>(distance[frame - k]) + distance[frame + k]);
            total += 2 * w;
        }
        double d = sum / total;
        auto hi = std::lower_bound(arc.begin(), arc.end(), d);
        size_t j = static_cast<size_t>(hi - arc.begin());
        result[frame] = static_cast<float>(
            (static_cast<double>(j - 1) + (d - arc[j - 1]) / (arc[j] - arc[j - 1])) / resolution);
    }
    // Find isolated sharp bends from horizontal chords on the paced route.
    // Stretch time around each apex and recover it locally, without moving
    // the apex itself or shifting any later show cues.
    constexpr int step = paceHz / 5;
    constexpr int span = 2 * paceHz;
    std::vector<float> bend(lastTick + 1);
    for (int f = step; f <= lastTick - step; ++f)
    {
        float a[3], b[3], c[3];
        ridePoint(result[f - step], 3, a);
        ridePoint(result[f], 3, b);
        ridePoint(result[f + step], 3, c);
        float x = b[0] - a[0], z = b[2] - a[2], dx = c[0] - b[0], dz = c[2] - b[2];
        bend[f] = atan2f(fabsf(x * dz - z * dx), x * dx + z * dz);
    }
    const auto original = result;
    for (int f = span; f <= lastTick - span; ++f)
    {
        const float brake = 0.21f * fade(bend[f], 0.22f, 0.49f);
        if (brake <= 0 || bend[f] < bend[f - 1] || bend[f] <= bend[f + 1])
            continue;
        for (int k = 1 - span; k < span; ++k)
        {
            const float x = static_cast<float>(k) / span;
            const float w = 1 - x * x;
            const float index =
                static_cast<float>(f + k) - brake * static_cast<float>(k) * w * w * w;
            const int j = static_cast<int>(index);
            result[f + k] =
                original[j] + (index - static_cast<float>(j)) * (original[j + 1] - original[j]);
        }
        f += 2 * span - 1;
    }
    return result;
}

// Integrate kinetic energy over distance, independently of the cue spacing.
// The return value maps authored scene ticks to real seconds for the whole lap.
std::vector<double> railTime()
{
    using TourShow::fade;
    std::vector<double> distance(lastTick + 1), speed(lastTick + 1), clock(lastTick + 1);
    float prev[3];
    TourShow::railPoint(0, prev);
    // A gentler pull out of bends leaves time to look around between the drops.
    constexpr double gravity = 15, relaxation = 110;
    static constexpr double topSpeed = 48;
    double energy = 0;
    for (int i = 1; i <= lastTick; ++i)
    {
        const float cue = static_cast<float>(i) / paceHz;
        float p[3];
        TourShow::railPoint(cue, p);
        const double ds = std::hypot(p[0] - prev[0], p[1] - prev[1], p[2] - prev[2]);
        distance[i] = ds;
        // On level track, drag and traction relax v^2 towards cruise.
        const float water = fade(cue, 61, 65) - fade(cue, 98, 105);
        const double cruise = 40 - 7 * water;
        energy += (cruise * cruise - energy) * (1 - std::exp(-ds / relaxation)) -
                  2 * gravity * (p[1] - prev[1]);
        energy = std::clamp(energy, 20.0 * 20, topSpeed * topSpeed);
        const auto zone = [cue](float start, float end, double cap) {
            const float weight = fade(cue, start - 1.6f, start) - fade(cue, end, end + 1.6f);
            return topSpeed - (topSpeed - cap) * weight;
        };
        // Anticipate wildlife and the dive. These are speed limits, not deadlines.
        const double limit =
            (std::min)({zone(4, 5, 29), zone(13.7f, 15.3f, 22), zone(31.6f, 32.5f, 25),
                        zone(45.8f, 47, 28), zone(50.7f, 51.7f, 28), zone(57.3f, 58.1f, 28),
                        zone(64.4f, 66.3f, 27), zone(78, 84, 24)});
        energy = (std::min)(energy, limit * limit);
        speed[i] = std::sqrt(energy);
        std::copy_n(p, 3, prev);
    }
    // Lateral acceleration limit from a horizontal chord on either side.
    constexpr int span = paceHz / 4;
    for (int i = span; i <= lastTick - span; ++i)
    {
        float a[3], b[3], c[3];
        TourShow::railPoint(static_cast<float>(i - span) / paceHz, a);
        TourShow::railPoint(static_cast<float>(i) / paceHz, b);
        TourShow::railPoint(static_cast<float>(i + span) / paceHz, c);
        const double x = b[0] - a[0], z = b[2] - a[2], dx = c[0] - b[0], dz = c[2] - b[2];
        const double angle = std::atan2(std::abs(x * dz - z * dx), x * dx + z * dz);
        const double length = (std::hypot(x, z) + std::hypot(dx, dz)) / 2;
        if (angle > 0.01)
            speed[i] = (std::min)(speed[i], (std::max)(22.0, std::sqrt(23 * length / angle)));
    }
    // Bound braking before each cap and acceleration after it. Feeding the
    // constrained speed forward prevents an immediate jump back to cruise.
    for (int i = lastTick - 1; i > 0; --i)
        speed[i] =
            (std::min)(speed[i], std::sqrt(speed[i + 1] * speed[i + 1] + 2 * 7 * distance[i + 1]));
    for (int i = 1; i <= lastTick; ++i)
    {
        speed[i] =
            (std::min)(speed[i], std::sqrt(speed[i - 1] * speed[i - 1] + 2 * 7 * distance[i]));
    }
    // Round the transitions between braking, coasting and traction.
    const auto raw = speed;
    constexpr int radius = 3 * paceHz / 4;
    for (int i = radius; i <= lastTick - radius; ++i)
    {
        double sum = 0;
        for (int k = 1 - radius; k < radius; ++k)
            sum += raw[i + k] * (radius - std::abs(k));
        speed[i] = sum / (radius * radius);
    }
    for (int i = 1; i <= lastTick; ++i)
    {
        const float cue = static_cast<float>(i) / paceHz;
        // Preserve the fireworks and the final coast to rest at the station.
        const double coast = fade(cue, 100, 106);
        const double dt = 2 * distance[i] / (std::max)(0.01, speed[i] + speed[i - 1]);
        clock[i] = clock[i - 1] + coast / paceHz + (1 - coast) * (std::max)(dt, 0.0001);
    }
    return clock;
}
const std::vector<double> &timeline()
{
    static const auto times = railTime();
    return times;
}
} // namespace

double TourShow::elapsedAt(double cue)
{
    const auto &times = timeline();
    if (!(cue > 0))
        return 0;
    if (cue >= duration)
        return times.back();
    const double index = cue * paceHz;
    const auto i = static_cast<size_t>(index);
    return times[i] + (times[i + 1] - times[i]) * (index - static_cast<double>(i));
}

double TourShow::advance(double cue, double seconds)
{
    const auto &times = timeline();
    const double target = elapsedAt(cue) + seconds;
    if (!(target > 0))
        return 0;
    if (target >= times.back())
        return duration;
    const auto i =
        static_cast<size_t>(std::lower_bound(times.begin(), times.end(), target) - times.begin());
    const double fraction = (target - times[i - 1]) / (times[i] - times[i - 1]);
    return (static_cast<double>(i - 1) + fraction) / paceHz;
}

void TourShow::railPoint(float t, float xyz[3])
{
    ridePoint(position(t), 3, xyz);
}

float TourShow::position(float t)
{
    static const auto pace = ridePace();
    if (!(t > 0 && t < duration))
        return pace.front();
    float index = t * paceHz;
    int i = static_cast<int>(index);
    if (i >= lastTick)
        return pace.front();
    float u = pace[i] + (index - static_cast<float>(i)) * (pace[i + 1] - pace[i]);
    return u >= 62 ? u - 62 : u;
}

std::vector<float> OceanWorld::demoTrack()
{
    std::vector<float> xyz;
    for (int i = 0; i < kDemoCount; ++i)
        for (int k = 0; k < 3; ++k)
            xyz.push_back(trackPoint(i, k));
    return xyz;
}

std::vector<float> OceanWorld::rideSamples()
{
    return sampleRide();
}

int OceanWorld::landStart()
{
    return kLandStart;
}

void OceanWorld::shadowBounds(float lo[3], float hi[3])
{
    lo[0] = -275.0f * kScale;
    lo[1] = -45.0f;
    lo[2] = -200.0f * kScale;
    hi[0] = 270.0f * kScale;
    hi[1] = 45.0f;
    hi[2] = 285.0f * kScale;
}

const std::vector<float> &OceanWorld::bubbleSources()
{
    static const float sources[][3] = {
        {-98.0f, -38.0f, 228.0f},  {-84.0f, -38.0f, 224.0f},   {190.0f, -37.0f, -30.0f},
        {222.0f, -38.0f, 40.0f},   {160.0f, -24.0f, 30.0f},    {20.0f, -38.0f, 172.0f},
        {60.0f, -38.0f, 206.0f},   {22.0f, -18.0f, 252.0f},    {-190.0f, -36.0f, 150.0f},
        {-200.0f, -28.0f, -70.0f}, {-150.0f, -22.0f, -150.0f}, {245.0f, -38.0f, 110.0f},
        {-60.0f, -38.0f, 176.0f},  {-100.0f, -38.0f, 204.0f}};
    // in the first layout's units: scaled out, the depths kept
    static std::vector<float> list;
    if (list.empty())
        for (const float *p : sources)
        {
            list.push_back(p[0] * kScale);
            list.push_back(p[1]);
            list.push_back(p[2] * kScale);
        }
    return list;
}

int OceanWorld::rideObstructions(const std::vector<float> &path)
{
    Grid g;
    buildWorld(g);

    // The room the train takes: 3 units either side of the centre line, from
    // just under the sleepers to above the rider's head. Plants are thinner
    // than their cell but sway, and may not come within reach of a sleeper.
    const float trainReach = 3.0f;
    const float plantReach = 2.2f;
    const float plantInset = 0.6f - 2.0f;
    int count = 0;
    for (size_t i = 0; i + 2 < path.size(); i += 3)
    {
        const float x = path[i], y = path[i + 1], z = path[i + 2];
        bool hit = false;
        for (int bx = blockOf(x - 6.0f); bx <= blockOf(x + 6.0f) && !hit; ++bx)
            for (int bz = blockOf(z - 6.0f); bz <= blockOf(z + 6.0f) && !hit; ++bz)
                for (int j = blockOf(y - 0.3f); j <= blockOf(y + 5.0f) && !hit; ++j)
                {
                    if (!Grid::inside(bx, j, bz))
                        continue;
                    const size_t cell = Grid::index(bx, j, bz);
                    const int block = g.block[cell];
                    const bool plant = block == AIR && g.plant[cell] != NO_PLANT;
                    if (block == ISLAND || (block == AIR && !plant))
                        continue;
                    const float inset = plant ? plantInset : 0.0f;
                    const float x0 = static_cast<float>(bx) * kBlock + inset;
                    const float z0 = static_cast<float>(bz) * kBlock + inset;
                    const float nx = fmaxf(x0, fminf(x, x0 + kBlock - 2.0f * inset));
                    const float nz = fmaxf(z0, fminf(z, z0 + kBlock - 2.0f * inset));
                    const float reach = plant ? plantReach : trainReach;
                    if ((x - nx) * (x - nx) + (z - nz) * (z - nz) < reach * reach)
                        hit = true;
                }
        if (hit)
            ++count;
    }
    return count;
}

// Prismarine, as an ocean monument's stone: mottled teal and sea green;
// dark prismarine in dark teal panels with a lighter grid between them.
Image makePrismarine(bool dark)
{
    const int side = PixelArt::kFineSize;
    Image p = PixelArt::blank(side);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            const int s = shadeOf(x / 2, y / 2, dark ? 613u : 617u, 18);
            if (dark)
            {
                const bool seam = x % 16 == 0 || y % 16 == 0;
                if (seam)
                    set(p, x, y, 60 + s / 2, 110 + s / 2, 96 + s / 2);
                else
                    set(p, x, y, 36 + s, 78 + s, 70 + s);
            }
            else
            {
                const unsigned int h = hash(x / 3, y / 3, 619u) % 5u;
                const int green = h == 0 ? 20 : (h == 1 ? -14 : 0);
                set(p, x, y, 92 + s - green, 156 + s + green, 140 + s);
            }
        }
    return p;
}

// A sea lantern: a pale glowing core in four quarters, a frame of sea
// green stone round it.
Image makeSeaLantern()
{
    const int side = PixelArt::kFineSize;
    Image p = PixelArt::blank(side);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            const bool frame = x < 3 || x > 28 || y < 3 || y > 28;
            const bool cross = x == 15 || x == 16 || y == 15 || y == 16;
            const int s = shadeOf(x, y, 621u, 10);
            if (frame)
                set(p, x, y, 104 + s, 164 + s, 152 + s);
            else if (cross)
                set(p, x, y, 196 + s, 232 + s, 226 + s);
            else
            {
                const int cx = x < 16 ? 9 : 22, cy = y < 16 ? 9 : 22;
                const int d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
                set(p, x, y, 236 - d * 2, 250 - d, 246 - d);
            }
        }
    return p;
}

// Chiseled stone bricks: a carved ring in the middle of a block of stone
// bricks, for the ruins' columns and gate posts.
Image makeChiseledBricks()
{
    Image p = LandTextures::stoneBricks(140, 146, 138, true, 623u);
    for (int y = 4; y < 28; ++y)
        for (int x = 4; x < 28; ++x)
        {
            const int dx = x - 16, dy = y - 16, d = dx * dx + dy * dy;
            const int s = shadeOf(x, y, 627u, 8);
            if (d >= 64 && d < 121)
                set(p, x, y, 92 + s, 98 + s, 92 + s); // the carved ring
            else if (d < 64 || (x > 5 && x < 26 && y > 5 && y < 26))
                set(p, x, y, 150 + s, 156 + s, 148 + s);
        }
    return p;
}

namespace
{
// The built-in picture of each texture slot.
Image builtInPicture(int t)
{
    switch (t)
    {
    case SAND:
        return LandTextures::sand(226, 216, 180, 21u);
    case STONE:
        return LandTextures::stone(122, 127, 134, 31u);
    case CAVE_ROCK:
        return LandTextures::stone(68, 75, 90, 41u);
    case BRICK:
        return LandTextures::stoneBricks(146, 154, 144, true, 51u);
    case PILLAR:
        return makeChiseledBricks();
    case PLANKS:
        return LandTextures::planks(116, 82, 50, true); // wet, nailed
    case LOG:
        return LandTextures::bark(92, 66, 44, 81u);
    case CORAL_PINK:
        return LandTextures::coral(226, 96, 140, 501u);
    case CORAL_ORANGE:
        return LandTextures::coral(236, 142, 62, 511u);
    case CORAL_VIOLET:
        return LandTextures::coral(146, 92, 204, 521u);
    case CORAL_YELLOW:
        return LandTextures::coral(232, 204, 70, 531u);
    case CORAL_RED:
        return LandTextures::coral(214, 62, 58, 541u);
    case CRYSTAL:
        return LandTextures::crystal();
    case LANTERN:
        return makeSeaLantern();
    case GOLD:
        return LandTextures::gold();
    case PRISMARINE:
        return makePrismarine(false);
    case DARK_PRISMARINE:
        return makePrismarine(true);
    case GRASS:
        return LandTextures::make(LandTextures::GRASS_SIDE);
    case GRASS_TOP:
        return LandTextures::make(LandTextures::GRASS_TOP);
    default:
        break;
    }
    switch (t - BLOCK_COUNT)
    {
    case SEAGRASS:
        return makeSeagrass();
    case KELP:
        return makeKelp();
    case FAN_CORAL:
        return makeFanCoral(214, 72, 104);
    case FAN_CORAL_GOLD:
        return makeFanCoral(226, 170, 52);
    case FAN_CORAL_VIOLET:
        return makeFanCoral(150, 96, 214);
    case TUBE_CORAL:
        return makeTubeCoral();
    case ANEMONE:
        return makeAnemone();
    case GLOW_BUD:
        return makeGlowBud();
    case CRYSTAL_SPIKE:
        return makeCrystalSpike();
    default:
        return PixelArt::blank();
    }
}

// The block pictures of a texture pack that stand for each texture slot,
// best first, as in TexturePack.cpp's table ("name@colour" for a block that
// stands in, tinted). Empty: the built-in picture stays.
const char *packBlocks(int t, TexturePack::Pack::Use &use)
{
    using Use = TexturePack::Pack::Use;
    use = Use::SOLID;
    switch (t)
    {
    case SAND:
        return "sand";
    case STONE:
        return "stone";
    case CAVE_ROCK:
        return "deepslate|cobbled_deepslate|andesite|stone_andesite";
    case BRICK:
        return "mossy_stone_bricks|stonebrick_mossy|stone_bricks|stonebrick";
    case PILLAR:
        return "chiseled_stone_bricks|stonebrick_carved|stone_bricks|stonebrick";
    case PLANKS:
        return "dark_oak_planks|planks_big_oak|oak_planks|planks_oak";
    case LOG:
        return "oak_log|log_oak";
    case CORAL_PINK:
        return "brain_coral_block";
    case CORAL_ORANGE:
        return "horn_coral_block@autumn|fire_coral_block@autumn";
    case CORAL_VIOLET:
        return "bubble_coral_block";
    case CORAL_YELLOW:
        return "horn_coral_block";
    case CORAL_RED:
        return "fire_coral_block";
    case CRYSTAL:
        return "amethyst_block|sea_lantern";
    case LANTERN:
        return "sea_lantern|glowstone";
    case GOLD:
        return "gold_block";
    case PRISMARINE:
        return "prismarine|prismarine_rough";
    case DARK_PRISMARINE:
        return "dark_prismarine|prismarine_dark";
    case GRASS:
        return "grass_block_side|grass_side";
    case GRASS_TOP:
        use = Use::GRASS;
        return "grass_block_top|grass_top";
    default:
        break;
    }
    use = Use::PLANT;
    switch (t - BLOCK_COUNT)
    {
    case SEAGRASS:
        return "seagrass|tall_seagrass_bottom";
    case KELP:
        return "kelp_plant|kelp";
    case FAN_CORAL:
        return "brain_coral_fan|brain_coral";
    case FAN_CORAL_GOLD:
        return "horn_coral_fan|horn_coral";
    case FAN_CORAL_VIOLET:
        return "bubble_coral_fan|bubble_coral";
    case TUBE_CORAL:
        return "tube_coral|tube_coral_fan";
    case ANEMONE:
        return "fire_coral|fire_coral_fan";
    case GLOW_BUD:
        return "sea_pickle";
    case CRYSTAL_SPIKE:
        return "amethyst_cluster|large_amethyst_bud";
    default:
        return "";
    }
}
} // namespace

void OceanWorld::setTexturePack(std::shared_ptr<const TexturePack::Pack> pack)
{
    m_pack = std::move(pack);
    m_texturesStale = true;
    m_lifeStale = true;       // the fish and turtles too: read again,
    m_lifeUploadStale = true; // and uploaded at the next draw()
}

std::vector<OceanWorld::Picture> OceanWorld::pictures() const
{
    std::vector<Picture> list(kTextureCount);
    for (int t = 0; t < kTextureCount; ++t)
    {
        Picture &picture = list[static_cast<size_t>(t)];
        if (t == AIR || t == ISLAND || t == plantTexture(NO_PLANT))
        {
            picture.pixels = PixelArt::blank();
            picture.used = false;
            continue;
        }
        TexturePack::Pack::Use use;
        const char *blocks = packBlocks(t, use);
        if (!(m_pack && *blocks != '\0' && m_pack->standIn(blocks, use, picture.pixels)))
            picture.pixels = builtInPicture(t);
        picture.repeat = t == plantTexture(KELP) || t == SAND;
    }
    return list;
}

// Puts each slot's picture (pictures()) into its texture: new names when
// fresh, otherwise into the names the display lists already bind, so
// nothing has to be built again.
void OceanWorld::uploadTextures(bool fresh)
{
    if (fresh)
        m_textures.assign(kTextureCount, 0);
    const std::vector<Picture> list = pictures();
    for (int t = 0; t < kTextureCount; ++t)
    {
        const Picture &picture = list[static_cast<size_t>(t)];
        if (!picture.used)
            continue;
        if (fresh)
            m_textures[static_cast<size_t>(t)] = PixelArt::upload(picture.pixels, picture.repeat);
        else
            PixelArt::uploadInto(m_textures[static_cast<size_t>(t)], picture.pixels,
                                 picture.repeat);
    }
    m_texturesStale = false;
}

namespace
{
// What the sea floor's save must have been made by (WorldSave.h).
std::string saveKey()
{
    return std::string("ocean ") + OceanWorld::buildStamp() + " | " + WorldShape::buildStamp() +
           " | " + PixelArt::buildStamp() + " | " + std::to_string(kSizeXZ) + "x" +
           std::to_string(kSizeY);
}

bool loadGrid(Grid &g)
{
    WorldSave::Reader save;
    return save.open("ocean", saveKey()) && save.layer(g.block) && save.layer(g.plant) &&
           save.layer(g.sky) && save.layer(g.glow) && save.layer(g.warm) && save.done();
}

void saveGrid(const Grid &g)
{
    WorldSave::Writer save(saveKey());
    save.layer(g.block);
    save.layer(g.plant);
    save.layer(g.sky);
    save.layer(g.glow);
    save.layer(g.warm);
    save.finish("ocean");
}
} // namespace

const char *OceanWorld::buildStamp()
{
    return __DATE__ " " __TIME__;
}

void OceanWorld::Build::run()
{
    // Read the sea floor from its save; make it (and save it) only when
    // there is none from this build.
    Grid g;
    if (!loadGrid(g))
    {
        g = Grid();
        buildWorld(g);
        saveGrid(g);
    }
    permille = 700;

    // In chunks of 16 x 16 columns, each with the box round its blocks, so
    // only the chunks in view are drawn.
    const int chunkSize = 16;
    for (int cx = -kHalf; cx < kHalf; cx += chunkSize)
        for (int cz = -kHalf; cz < kHalf; cz += chunkSize)
        {
            Batches chunkSolid(kTextureCount);
            Batches chunkPlant(kTextureCount);
            int low = kMaxY + 1, high = kMinY - 1;
            for (int bx = cx; bx < cx + chunkSize && bx < kHalf; ++bx)
                for (int bz = cz; bz < cz + chunkSize && bz < kHalf; ++bz)
                    for (int j = kMinY; j <= kMaxY; ++j)
                    {
                        const int b = g.get(bx, j, bz);
                        const bool isPlant =
                            b == AIR && g.plant[Grid::index(bx, j, bz)] != NO_PLANT;
                        if ((b == AIR || b == ISLAND) && !isPlant)
                            continue;
                        low = j < low ? j : low;
                        high = j > high ? j : high;
                        if (isPlant && g.plant[Grid::index(bx, j, bz)] == GLOW_BUD)
                            addSeaPickle(g, bx, j, bz, chunkPlant);
                        else if (isPlant)
                            addPlant(g, bx, j, bz, chunkPlant);
                        else
                            addBlockFaces(g, bx, j, bz, chunkSolid);
                    }
            if (high < low)
                continue;
            Chunk chunk;
            chunk.lo[0] = static_cast<float>(cx) * kBlock;
            chunk.lo[1] = static_cast<float>(low) * kBlock;
            chunk.lo[2] = static_cast<float>(cz) * kBlock;
            chunk.hi[0] = static_cast<float>(cx + chunkSize) * kBlock;
            chunk.hi[1] = static_cast<float>(high + 1) * kBlock + 2.0f; // kelp sways
            chunk.hi[2] = static_cast<float>(cz + chunkSize) * kBlock;
            chunks.push_back(chunk);
            solids.push_back(std::move(chunkSolid));
            plants.push_back(std::move(chunkPlant));
        }
    addFarFloor(beyond);
    solid.resize(g.block.size());
    for (size_t i = 0; i < g.block.size(); ++i)
        solid[i] = g.block[i] != AIR ? 1 : 0;
    // The reef's fish paths too, here behind the loading screen: worked out
    // on the first frame that drew the sea life they held it up a moment
    // (about 0.15 s on Windows) just after the loading screen went.
    theReef();
    permille = 1000;
    done = true;
}

void OceanWorld::packBuild(std::vector<BlockMesh::PackedChunk> &chunks)
{
    // the textures by number: each range keeps its batch's slot
    std::vector<unsigned int> numbers(kTextureCount);
    for (int t = 0; t < kTextureCount; ++t)
        numbers[static_cast<size_t>(t)] = static_cast<unsigned int>(t);
    BlockMesh::PackedChunk beyond;
    beyond.solid = BlockMesh::pack(m_build->beyond, numbers, oceanMaterials());
    // its box: round its vertices (OpenGL draws it without asking)
    for (int k = 0; k < 3; ++k)
    {
        beyond.lo[k] = 1e30f;
        beyond.hi[k] = -1e30f;
    }
    for (const BlockMesh::PackedVertex &v : beyond.solid.memory)
        for (int k = 0; k < 3; ++k)
        {
            beyond.lo[k] = fminf(beyond.lo[k], v.pos[k]);
            beyond.hi[k] = fmaxf(beyond.hi[k], v.pos[k]);
        }
    chunks.push_back(std::move(beyond));
    for (size_t i = 0; i < m_build->chunks.size(); ++i)
    {
        BlockMesh::PackedChunk chunk;
        for (int k = 0; k < 3; ++k)
        {
            chunk.lo[k] = m_build->chunks[i].lo[k];
            chunk.hi[k] = m_build->chunks[i].hi[k];
        }
        chunk.solid = BlockMesh::pack(m_build->solids[i], numbers, oceanMaterials());
        chunk.plant = BlockMesh::pack(m_build->plants[i], numbers, oceanMaterials());
        chunks.push_back(std::move(chunk));
    }
    if (!m_build->solid.empty())
        m_solid = std::move(m_build->solid);
    m_build.reset(); // the meshes are packed now
    m_built = true;
}

void OceanWorld::begin()
{
    if (m_built || m_build)
        return;
    m_build.reset(new Build);
    m_build->worker = std::thread(&Build::run, m_build.get());
}

bool OceanWorld::takePacked(std::vector<BlockMesh::PackedChunk> &chunks)
{
    begin();
    if (m_built)
        return true;
    if (!m_build->done)
        return false;
    m_build->worker.join();
    packBuild(chunks);
    return true;
}

bool OceanWorld::prepare()
{
    if (m_built)
        return true;
    std::vector<BlockMesh::PackedChunk> packed;
    if (!takePacked(packed))
        return false;

    // The packed meshes into the arena, each range's texture number
    // turned into its OpenGL name: the vertices VulkanTerrain is given.
    uploadTextures(true);
    for (BlockMesh::PackedChunk &chunk : packed)
        for (BlockMesh::Mesh *mesh : {&chunk.solid, &chunk.plant})
            for (BlockMesh::Range &range : mesh->ranges)
                range.texture = m_textures[range.texture];
    m_chunks.resize(packed.size() - 1);
    for (size_t i = 1; i < packed.size(); ++i)
    {
        Chunk &chunk = m_chunks[i - 1];
        for (int k = 0; k < 3; ++k)
        {
            chunk.lo[k] = packed[i].lo[k];
            chunk.hi[k] = packed[i].hi[k];
        }
        chunk.solid = m_arena.add(std::move(packed[i].solid));
        chunk.plant = m_arena.add(std::move(packed[i].plant));
    }
    m_farTop = packed[0].hi[1];
    m_far = m_arena.add(std::move(packed[0].solid)); // last, as before
    m_arena.compact();                               // one buffer: one bind a pass
    return true;
}

float OceanWorld::progress() const
{
    if (m_built)
        return 1.0f;
    return m_build ? static_cast<float>(m_build->permille.load()) / 1000.0f : 0.0f;
}

void OceanWorld::draw(bool shadowPass, float time, float clipBelowY, bool life, float show)
{
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT);
    while (!prepare())
        std::this_thread::sleep_for(std::chrono::milliseconds(1)); // a caller that cannot wait
    if (m_texturesStale)
        uploadTextures(false);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    // the fixed pipeline (the classic sea floor, ADR 0032) cuts the plants
    // out here, as LandWorld::draw() does; the shader does it itself
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program == 0)
    {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f);
    }
    // In view, and not wholly below what the pass clips away (a chunk's box
    // reaches 2 units over its highest block: the kelp sways sideways only).
    const Frustum view = Frustum::current();
    auto shows = [&](const Chunk &c) { return c.hi[1] >= clipBelowY && view.sees(c.lo, c.hi); };
    m_visible.clear();
    if (m_farTop >= clipBelowY)
        m_visible.push_back(&m_far);
    for (const Chunk &c : m_chunks)
        if (shows(c))
            m_visible.push_back(&c.solid);
    // The blocks' backs are not drawn where their texture is solid, as on
    // the island (ADR 0029; LandWindingCheck checks the sea floor's faces
    // too). The shadow maps still take both sides.
    m_arena.draw(m_visible, BlockMesh::drawWindow(),
                 shadowPass ? BlockMesh::Faces::Both : BlockMesh::Faces::CullSolidBacks);
    if (!shadowPass)
    {
        m_visible.clear();
        for (const Chunk &c : m_chunks)
            if (shows(c))
                m_visible.push_back(&c.plant);
        m_arena.draw(m_visible, BlockMesh::drawWindow());
        glBindTexture(GL_TEXTURE_2D, 0);
        glDisable(GL_TEXTURE_2D);
        if (life)
            drawSeaLife(time, clipBelowY, show);
    }
    glPopAttrib();
}

// Each picture the sea life wears into a texture of its own (nearest
// texel, no mip levels, as the game draws its creatures).
void OceanWorld::uploadLifePictures()
{
    if (!m_lifeMesh)
        m_lifeMesh.reset(new LifeMesh);
    LifeMesh &mesh = *m_lifeMesh;
    const std::vector<SeaCreatures::Picture> &pictures = lifePictures();
    mesh.textures.resize(pictures.size(), 0);
    for (size_t i = 0; i < pictures.size(); ++i)
    {
        const SeaCreatures::Picture &picture = pictures[i];
        GLuint &texture = mesh.textures[i];
        if (picture.width == 0)
        {
            if (texture != 0)
                glDeleteTextures(1, &texture);
            texture = 0;
            continue;
        }
        if (texture == 0)
            glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, picture.width, picture.height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, picture.rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    mesh.fresh = false;
    m_lifeUploadStale = false;
}

float OceanWorld::lifeVertices(const std::vector<Box> &boxes, std::vector<LifeVertex> &out)
{
    out.resize(boxes.size() * 24);
    float top = -1e30f;
    for (size_t i = 0; i < boxes.size(); ++i)
        top = fmaxf(top, fishBox(boxes[i], &out[i * 24]));
    return top;
}

// OpenGL draws the sea life from seaLife()'s boxes, worked out once for a
// time (the passes of a frame share it), put in the world's coordinates
// into one vertex buffer (lifeVertices), then one draw for each picture:
// some 6000 boxes each with its own glMultMatrixf and glBegin cost several
// milliseconds of the processor's time a pass. Not into the shadow maps;
// not at all in a pass that clips away everything below clipBelowY while
// every box is under it (the mirrored picture, but for the seconds a
// dolphin leaps clear of the water).
void OceanWorld::drawSeaLife(float time, float clipBelowY, float show)
{
    if (m_lifeUploadStale || !m_lifeMesh)
        uploadLifePictures();
    LifeMesh &mesh = *m_lifeMesh;
    if (!mesh.fresh || mesh.time != time || mesh.show != show)
    {
        mesh.show = show;
        seaLife(time, m_life, &m_lifePictures, show);
        mesh.top = lifeVertices(m_life, mesh.vertices);
        mesh.runs.clear();
        for (size_t i = 0; i < m_life.size(); ++i)
        {
            if (mesh.runs.empty() || mesh.runs.back().picture != m_life[i].picture)
                mesh.runs.push_back({m_life[i].picture, static_cast<GLint>(i * 24), 0});
            mesh.runs.back().count += 24;
        }
        mesh.time = time;
        mesh.fresh = true;
        mesh.uploaded = false;
    }
    if (mesh.runs.empty() || mesh.top < clipBelowY)
        return;
    if (mesh.buffer == 0)
        glGenBuffers(1, &mesh.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    if (!mesh.uploaded)
    {
        // a fresh store each time (the card may still be drawing the last)
        const size_t bytes = mesh.vertices.size() * sizeof(LifeVertex);
        if (bytes > mesh.capacity)
            mesh.capacity = bytes;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.capacity), nullptr,
                     GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), mesh.vertices.data());
        mesh.uploaded = true;
    }

    // Fixed lights (no shader): the pictures' see-through texels cut away
    // as the light shader cuts them; with a shader its alpha is the sky's
    // openness, not to be tested.
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program == 0)
        glAlphaFunc(GL_GREATER, 0.5f);
    glDisable(GL_CULL_FACE);
    auto at = [](size_t offset) {
        return reinterpret_cast<const void *>(static_cast<std::uintptr_t>(offset));
    };
    const GLsizei stride = static_cast<GLsizei>(sizeof(LifeVertex));
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, stride, at(offsetof(LifeVertex, pos)));
    glNormalPointer(GL_FLOAT, stride, at(offsetof(LifeVertex, normal)));
    glColorPointer(4, GL_UNSIGNED_BYTE, stride, at(offsetof(LifeVertex, colour)));
    // texture unit 1 gets (glow, 0, 0, 1), as setGlow() gave it
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(1, GL_FLOAT, stride, at(offsetof(LifeVertex, glow)));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, stride, at(offsetof(LifeVertex, uv)));
    for (const LifeMesh::Run &run : mesh.runs)
    {
        const GLuint texture =
            run.picture >= 0 && static_cast<size_t>(run.picture) < mesh.textures.size()
                ? mesh.textures[static_cast<size_t>(run.picture)]
                : 0;
        // Every face is drawn, as the game draws its creatures: a fin (a
        // box a hair thick, Life::box) whose picture is on one face only
        // shows it from the other side too, through that side's
        // see-through face.
        if (texture != 0)
        {
            glEnable(GL_TEXTURE_2D);
            if (program == 0)
                glEnable(GL_ALPHA_TEST);
        }
        else
        {
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_ALPHA_TEST);
        }
        glBindTexture(GL_TEXTURE_2D, texture);
        glDrawArrays(GL_QUADS, run.first, run.count);
    }
    glPopClientAttrib();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    setGlow(0.0f); // drawing from arrays leaves the current value undefined
}

void OceanWorld::seaLife(float time, std::vector<Box> &out,
                         const std::vector<SeaCreatures::Picture> *pictures, float show)
{
    out.clear();
    Life life(out);

    // Fish on the reefs (theReef()): each roams its own way alone,
    // turned the way it is swimming at the moment, tilting as it climbs
    // or dives, its tail beating faster when it hurries.
    const float ahead = 0.12f; // seconds: where a fish is about to be
    const Reef &reef = theReef();
    for (size_t i = 0; i < reef.fish.size(); ++i)
    {
        const ReefFish &fish = reef.fish[i];
        const FishLook look = fishLook(fish.what);
        const bool dressed = wears(pictures, look.picture);
        float here[3], next[3];
        const float along = fishAt(reef, fish, time, here);
        fishAt(reef, fish, time + ahead, next);
        const float dx = next[0] - here[0], dy = next[1] - here[1], dz = next[2] - here[2];
        const float flat = sqrtf(dx * dx + dz * dz);
        const float heading = atan2f(dx, dz);
        const float pitch = fmaxf(-0.5f, fminf(0.5f, atan2f(dy, flat + 1.0e-4f)));
        const float pace = flat / ahead; // units a second
        const float seed = fish.phase * 3.0f;
        const float size = (dressed ? look.dressed : look.plain) *
                           (0.85f + 0.3f * unit(static_cast<int>(i), 0, 661u));
        // A beat of the tail for every 0.7 of its length the fish swims
        // (its models are about 1.65 long before scaling): by the way it
        // has come, not the time, so it beats faster as it hurries and
        // slower as it eases off, never jumping in phase, and it does not
        // seem to swim on the spot. Harder when hurrying.
        const float stroke = 0.7f * 1.65f * size;
        const float wag =
            sinf(along / stroke * 6.2832f + seed) * (14.0f + 8.0f * fminf(pace / fish.speed, 1.6f));
        life.push();
        life.translate(here[0], here[1], here[2]);
        life.rotate(heading * 57.29578f, 0.0f, 1.0f, 0.0f);
        life.rotate(-pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
        life.scale(size, size, size);
        if (dressed)
            addCreature(life, look.kind, look.picture, wag);
        else
            addFishShape(life, look.body, look.fin, wag);
        life.pop();
    }

    // Squid in the open water beside the ride, each alone on its ring
    // (theReef()), and glow squid between the ruins and the wreck.
    for (const SquidSpot &q : reef.squid)
        addSquid(life, q, time, pictures);

    // Everything large keeps above the scenery limit (y = -15) and roams its
    // own patch of open water.
    const Lap turtles[] = {{196.0f, -12.0f, -6.0f, 40.0f, 46.0f, 0.07f, 0.5f, 1.5f},
                           {-66.0f, -11.0f, 176.0f, 55.0f, 17.0f, 0.06f, 2.0f, 1.3f},
                           {-185.0f, -10.0f, -165.0f, 16.0f, 16.0f, 0.16f, 4.0f, 1.4f}};
    for (const Lap &lap : turtles)
    {
        enterLap(life, lap, time, 1.0f);
        if (wears(pictures, TURTLE_PICTURE))
            addCreature(life, SeaCreatures::TURTLE, TURTLE_PICTURE,
                        sinf((time + lap.phase) * 2.0f) * 26.0f);
        else
            addTurtle(life, time + lap.phase);
        life.pop();
    }

    // Dolphins, two or one to a pod, over the reef, the kelp and the
    // ruins: under the surface, over the ride, leaping now and then.
    struct Pod
    {
        Lap lap;
        int count;
    };
    const Pod pods[] = {{{236.0f, -8.0f, 70.0f, 30.0f, 70.0f, 0.09f, 0.0f, 2.0f}, 2},
                        {{100.0f, -8.0f, 200.0f, 100.0f, 20.0f, 0.08f, 2.6f, 2.0f}, 2},
                        {{-150.0f, -8.0f, 170.0f, 40.0f, 25.0f, 0.1f, 1.2f, 1.9f}, 1}};
    for (const Pod &pod : pods)
        for (int one = 0; one < pod.count; ++one)
            addDolphin(life, pod.lap, one, time, pictures);

    if (show >= 0)
    {
        Life effects(out);
        if (pictures && pictures->size() > static_cast<size_t>(kTourAtlas) &&
            (*pictures)[kGlassPicture].width == 256 && (*pictures)[kGlassPicture].height == 128 &&
            (*pictures)[kTourAtlas].width == tourWidth && (*pictures)[kTourAtlas].height == 128)
        {
            effects.atlas = kTourAtlas;
            // Keep pack-provided fish skins and their UVs intact.
            for (auto &box : out)
                if (box.picture < 0 && box.glow == 0)
                    mapSurface(box, kTourAtlas, Surface::Skin);
        }
        mineChase(effects, show, wears(pictures, kTntPicture) ? kTntPicture : -1,
                  wears(pictures, kCartPicture) ? kCartPicture : -1);
        tourArch(effects, show);
        effects.surface = Surface::Skin;
        tourWhale(effects, show);
        effects.surface = Surface::Stone;
        tourSparks(effects, show);
        tourSpray(effects, show);
        // Load the whole cave on approach and keep it through the ascent.
        const float u = TourShow::position(show);
        if (u >= 13.5f && u <= 21.5f)
        {
            tourTunnel(effects, show, reef.cave);
            tourHall(effects, show);
            gallery(effects, show, pictures, reef.cave);
        }
    }
    // One run of boxes for each picture, plain ones first (OpenGL binds each
    // picture once, Vulkan draws each run with its own set); among the plain
    // ones the glow squid, which glow, last.
    std::stable_sort(out.begin(), out.end(), [](const Box &a, const Box &b) {
        return a.picture != b.picture ? a.picture < b.picture : a.glow < b.glow;
    });
}

std::vector<SeaCreatures::Picture> OceanWorld::lifePictures(const TexturePack::Pack *pack)
{
    using SeaCreatures::Picture;
    std::vector<Picture> list(static_cast<size_t>(kLifePictures));
    if (!pack)
        return list;
    auto read = [pack](const std::string &name, bool (*fits)(int, int), Picture &out) {
        if (!pack->entityPicture(name, fits, out.width, out.height, out.rgba))
            out = Picture();
        return out.width > 0;
    };
    read(SeaCreatures::packName(SeaCreatures::COD), SeaCreatures::fitsFish, list[COD_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::SALMON), SeaCreatures::fitsFish,
         list[SALMON_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::PUFFERFISH), SeaCreatures::fitsFish,
         list[PUFFERFISH_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::TURTLE), SeaCreatures::fitsTurtle,
         list[TURTLE_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::SQUID), SeaCreatures::fitsSquid,
         list[static_cast<size_t>(SQUID_PICTURE)]);
    read(SeaCreatures::packName(SeaCreatures::GLOW_SQUID), SeaCreatures::fitsSquid,
         list[static_cast<size_t>(GLOW_SQUID_PICTURE)]);
    read(SeaCreatures::packName(SeaCreatures::DOLPHIN), SeaCreatures::fitsDolphin,
         list[static_cast<size_t>(DOLPHIN_PICTURE)]);
    Picture bases[2];
    for (int shape = 0; shape < 2; ++shape)
        read(SeaCreatures::packName(SeaCreatures::TROPICAL_A + shape), SeaCreatures::fitsFish,
             bases[shape]);
    for (int variety = 0; variety < kTropicalCount; ++variety)
    {
        const int kind = tropicalKind(variety);
        const Picture &base = bases[kind - SeaCreatures::TROPICAL_A];
        if (base.width == 0)
            continue; // a plain fish
        Picture pattern;
        const bool striped = read(SeaCreatures::patternName(kind, kTropical[variety].pattern),
                                  SeaCreatures::fitsFish, pattern);
        list[static_cast<size_t>(TROPICAL_PICTURES + variety)] =
            SeaCreatures::tropical(base, striped ? &pattern : nullptr, kTropical[variety].body,
                                   kTropical[variety].stripes);
    }
    return list;
}

const std::vector<SeaCreatures::Picture> &OceanWorld::lifePictures()
{
    if (m_lifeStale)
    {
        m_lifePictures = lifePictures(m_pack.get());
        m_lifePictures.push_back(tntPicture(m_pack.get()));
        auto cart = TrainModel::cartPicture(m_pack.get());
        m_lifePictures.push_back({cart.width, cart.height, std::move(cart.rgba)});
        m_lifePictures.push_back(galleryGlass());
        m_lifePictures.push_back(tourAtlas());
        m_lifeStale = false;
    }
    return m_lifePictures;
}

bool OceanWorld::castsShadow(const Box &box)
{
    bool flat = false;
    for (int k = 0; k < 3; ++k)
    {
        // (such a fin is drawn a tenth of the game's pixels thick)
        const float *axis = box.model + k * 4;
        const float size = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        flat = flat || size * std::fabs(box.hi[k] - box.lo[k]) < 0.02f;
    }
    return box.glow < 0.5f && box.picture != kGlassPicture && !(flat && box.picture >= 0);
}

void OceanWorld::boxCorner(const Box &box, int c, float position[3], float uv[2])
{
    const SeaCreatures::Corner &k = SeaCreatures::kCube[c];
    float p[3];
    for (int a = 0; a < 3; ++a)
        p[a] = k.corner[a] > 0.5f ? box.hi[a] : box.lo[a];
    const float *m = box.model;
    for (int a = 0; a < 3; ++a)
        position[a] = m[a] * p[0] + m[4 + a] * p[1] + m[8 + a] * p[2] + m[12 + a];
    uv[0] = box.netU[0] + k.du[0] * box.netU[1] + k.du[1] * box.netU[2] + k.du[2] * box.netU[3];
    uv[1] = box.netV[0] + k.dv[0] * box.netV[1] + k.dv[1] * box.netV[2] + k.dv[2] * box.netV[3];
}
