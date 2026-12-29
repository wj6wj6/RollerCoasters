/************************************************************************
     File:        RealmShape.cpp

     Comment:     The lie of the land of Light the Archipelago: see Realm.h.

*************************************************************************/
#include "Realm.h"

#include <algorithm>
#include <cmath>

#include "LandGrid.h"
#include "RealmRails.h"

namespace Realm
{
namespace
{
using Land::fbm;
using Land::ramp;
using Land::valueNoise;

constexpr Site kSites[SITES] = {
    {GLIMMER, "The Clock Tower", 60, 60, 22, 118, 72, true, false, 126},
    {GLIMMER, "Windmill Hill", -420, -400, 64, 46, 20, false, false, 54},
    {GLIMMER, "The Wheat Fields", -120, -400, 27, 96, 4, false, false, 104},
    {GLIMMER, "The River Mill", -236, 6, 20, 17, 10, false, false, 24},
    {GLIMMER, "The Cherry Canal", 90, -116, 22, 0, 8, false, false, 0},
    {GLIMMER, "Beacon Hill", 440, -400, 120, 18, 12, false, false, 26},
    {GLIMMER, "The Broken Keep", 560, 400, 60, 26, 18, false, false, 34},

    {HARBOUR, "The Harbour Light", -2430, -500, 48, 16, 67, true, false, 30},
    {HARBOUR, "Tide Town", -1960, -90, 17, 84, 12, false, false, 96},
    {HARBOUR, "The Fish Piers", -1850, 130, 4, 0, 8, false, false, 60},
    {HARBOUR, "The Sea Station", -1060, -20, 11, 36, 12, false, false, 60},
    {HARBOUR, "The Shipwreck", -1470, 470, -5, 0, 14, false, false, 44},
    {HARBOUR, "The Whale's Bones", -2850, 500, 0, 0, 10, false, false, 74},
    {HARBOUR, "The Sea Gate", -2560, 760, 0, 0, 30, false, false, 0},
    {HARBOUR, "The Lone Tree", -2960, -340, 9, 0, 14, false, false, 70},

    {RIDGE, "The Fire Pagoda", -1930, -1850, 176, 20, 64, true, false, 32},
    {RIDGE, "Misty Springs", -1800, -1610, 109, 66, 20, false, true, 84},
    {RIDGE, "Woodcutters' Camp", -2330, -1290, 58, 36, 8, false, false, 42},
    {RIDGE, "The Great Fall", -1500, -1880, 146, 0, 4, false, false, 0},
    {RIDGE, "The Water Wheel", -1316, -1622, 14, 15, 12, false, false, 22},
    {RIDGE, "The Frozen Lake", -2060, -2380, 226, 64, 3, false, false, 72},
    {RIDGE, "The Stone Circle", -2540, -1740, 150, 26, 8, false, false, 34},

    {CANYON, "The Forge", 300, 2440, 88, 26, 60, true, false, 40},
    {CANYON, "Red Mine Town", 70, 2392, 85, 62, 16, false, true, 74},
    {CANYON, "The Rail Works", 486, 1640, 92, 48, 16, false, false, 60},
    {CANYON, "The Great Arch", -90, 0, 88, 0, 6, false, false, 0},
    {CANYON, "The Stone Crowd", 900, 1840, 88, 54, 16, false, false, 60},
    {CANYON, "The Old Mine", -620, 2260, 72, 26, 10, false, false, 40},
    {CANYON, "Canyon Camp", 150, 0, 6, 0, 12, false, false, 0},
    {CANYON, "The Fire Mountain", 780, 2440, 262, 0, 60, false, false, 0},
    {CANYON, "The Painted Springs", -640, 2520, 40, 54, 4, false, false, 60},

    {TEA, "The Tea Pagoda", 2360, -330, 112, 22, 66, true, false, 34},
    {TEA, "Tea Village", 2170, -130, 47, 52, 12, false, true, 64},
    {TEA, "Bamboo Houses", 2050, -800, 69, 40, 10, false, false, 50},
    {TEA, "The Water Terraces", 2380, -640, 90, 0, 6, false, false, 0},
    {TEA, "Balloon Valley", 2380, 330, 14, 92, 6, false, false, 80},
    {TEA, "The Lost Temple", 2500, -1370, 128, 30, 24, false, false, 42},
    {TEA, "Mushroom Hollow", 1900, -1420, 40, 40, 12, false, false, 58},
    {TEA, "The Elder Tree", 2560, 60, 66, 34, 60, false, false, 74},

    {SUNKEN, "The Drowned Light", -1660, 1490, -98, 22, 136, true, false, 30},
    {SUNKEN, "The Drowned Gate", -1790, 1400, -98, 34, 30, false, false, 40},

    {PEAK, "The Observatory", 0, -2480, 676, 70, 88, true, false, 100},
    {PEAK, "Foot of the Clouds", -470, -2010, 28, 42, 10, false, true, 50},
    {PEAK, "The Cloud Camp", 0, 0, 462, 0, 10, false, false, 20},
    {PEAK, "The Ice Teeth", 430, -2130, 90, 44, 18, false, false, 52},
};

float away(float x, float z, float ax, float az)
{
    return sqrtf((x - ax) * (x - ax) + (z - az) * (z - az));
}

// -1 to 1, in lumps `size` units wide.
float lumps(float x, float z, float size, unsigned int seed)
{
    return 2.0f * valueNoise(x / size, z / size, seed) - 1.0f;
}

// 0 in the folds, 1 along the crests.
float ridges(float x, float z, float size, unsigned int seed)
{
    const float a = 1.0f - fabsf(lumps(x, z, size, seed));
    const float b = 1.0f - fabsf(lumps(x, z, size / 2.3f, seed + 1));
    const float c = 1.0f - fabsf(lumps(x, z, size / 5.1f, seed + 2));
    return 0.6f * a + 0.28f * b + 0.12f * c;
}

// Distance inside a rounded square, about.
float block(float x, float z, float mx, float mz, float halfX, float halfZ, float power)
{
    const float u = fabsf(x - mx) / halfX, v = fabsf(z - mz) / halfZ;
    const float r = powf(powf(u, power) + powf(v, power), 1.0f / power);
    return (1.0f - r) * fminf(halfX, halfZ);
}

struct Round
{
    float x, z, r;
};
constexpr Round kIslets[] = {
    {-1060, -20, 58},  {-1490, -330, 62}, {-1400, 470, 0},   {-1580, 640, 58}, {-2560, 760, 26},
    {-2850, 500, 92},  {-2960, -340, 64}, {-1190, -230, 34}, {-900, 190, 30},  {-1270, 170, 26},
    {-1330, -110, 24}, {-940, -190, 18},  {-2700, 730, 44},  {-2360, 720, 52}, {-3020, 120, 38},
};

struct Shores
{
    float d[REGIONS];
};

// How far from each region's shore, positive inside: the names' order.
Shores shores(float x, float z)
{
    Shores s;
    // (all of them drawn in and out by the same bays and headlands)
    const float wx = x + 105.0f * lumps(x, z, 390.0f, 2001u) + 46.0f * lumps(x, z, 150.0f, 2003u) +
                     15.0f * lumps(x, z, 62.0f, 2013u);
    const float wz = z + 105.0f * lumps(x, z, 390.0f, 2005u) + 46.0f * lumps(x, z, 150.0f, 2007u) +
                     15.0f * lumps(x, z, 62.0f, 2015u);
    const float fine = 5.0f * lumps(x, z, 34.0f, 2009u) + 2.0f * lumps(x, z, 13.0f, 2011u);
    s.d[GLIMMER] = block(wx, wz, 10, -20, 800, 720, 2.7f);
    // the canal's mouth
    s.d[GLIMMER] = fminf(s.d[GLIMMER], away(wx, wz, -560, 800) - 210.0f);
    float harbour = block(wx, wz, -2160, -60, 610, 560, 2.4f);
    harbour = fminf(harbour, away(wx, wz, -1660, 215) - 215.0f); // the harbour itself
    harbour = fminf(harbour, away(wx, wz, -2700, 330) - 150.0f);
    for (const Round &islet : kIslets)
        harbour =
            fmaxf(harbour, islet.r + 0.35f * fine -
                               away(0.7f * x + 0.3f * wx, 0.7f * z + 0.3f * wz, islet.x, islet.z));
    s.d[HARBOUR] = harbour;
    s.d[RIDGE] = block(wx, wz, -1930, -1950, 860, 800, 2.3f);
    s.d[RIDGE] = fminf(s.d[RIDGE], away(wx, wz, -2560, -1010) - 210.0f);
    s.d[RIDGE] = fminf(s.d[RIDGE], away(wx, wz, -1330, -2700) - 190.0f);
    s.d[CANYON] = block(wx, wz, 60, 2130, 1120, 850, 2.7f);
    s.d[CANYON] = fminf(s.d[CANYON], away(wx, wz, 260, 1240) - 170.0f);
    s.d[CANYON] = fminf(s.d[CANYON], away(wx, wz, -330, 3010) - 200.0f);
    s.d[TEA] = block(wx, wz, 2240, -560, 640, 1260, 2.3f);
    s.d[TEA] = fminf(s.d[TEA], away(wx, wz, 1560, -260) - 190.0f);
    s.d[TEA] = fminf(s.d[TEA], away(wx, wz, 2960, -560) - 240.0f);
    s.d[TEA] =
        fmaxf(s.d[TEA], fmaxf(70.0f - away(wx, wz, 1480, -760), 90.0f - away(wx, wz, 2860, 900)));
    s.d[SUNKEN] = -1.0e6f;
    s.d[PEAK] = 660.0f - away(wx, wz, kPeakX, kPeakZ + 30.0f) + 60.0f * ramp(-2500, -2050, wz);
    // (never to the map's edge)
    const float edge = kHalf - 60.0f - fmaxf(fabsf(x), fabsf(z));
    for (float &d : s.d)
        d = fminf(d + fine, edge);
    return s;
}

int nearestOf(const Shores &s)
{
    int best = 0;
    for (int i = 1; i < REGIONS; ++i)
        if (s.d[i] > s.d[best])
            best = i;
    return best;
}

// A river: its middle line, how high its water stands (each fall a step), how
// wide it is to one side, and how steep the sides of its valley are.
struct Bend
{
    float x, z, level, half;
};
struct River
{
    const Bend *bends;
    int count;
    float sides;
    float falls; // and the hill's below it, where the ground is lower than its bed
    bool lava;
    float box[4]; // x0, z0, x1, z1, with room
};
constexpr Bend kCherry[] = {
    {520, -330, 60, 5}, {430, -250, 47.5f, 6}, {330, -170, 37.5f, 7}, {230, -126, 25, 8},
    {90, -116, 20, 9},  {-70, -96, 20, 9},     {-190, -30, 17.5f, 9}, {-280, 70, 10, 9},
    {-334, 152, 5, 10}, {-392, 280, 2.5f, 12}, {-440, 440, 0, 15},    {-500, 620, 0, 24},
    {-540, 780, 0, 40},
};
constexpr Bend kFall[] = {
    {-1980, -2240, 262, 6},  {-1850, -2140, 252, 8},  {-1740, -2050, 245, 9},
    {-1668, -1988, 242, 10}, {-1650, -1972, 152, 13}, {-1590, -1930, 150, 12},
    {-1512, -1892, 147, 11}, {-1494, -1870, 32, 20},  {-1430, -1795, 27, 13},
    {-1330, -1680, 15, 12},  {-1230, -1580, 5, 13},   {-1130, -1480, 0, 18},
    {-1000, -1380, 0, 34},
};
constexpr Bend kTeaRiver[] = {
    {2470, -760, 150, 5}, {2400, -560, 105, 6},  {2310, -430, 72, 7},
    {2260, -250, 45, 8},  {2240, -60, 38, 8},    {2230, 130, 20, 9},
    {2260, 300, 9, 10},   {2280, 480, 2.5f, 13}, {2280, 700, 0, 26},
};
constexpr Bend kLava[] = {
    {760, 2400, 258, 7}, {700, 2330, 170, 8}, {650, 2260, 105, 9}, {610, 2170, 60, 10},
    {585, 2100, 12, 12}, {520, 2040, 7, 13},  {400, 0, 7, 12},     {330, 0, 7, 8},
};
constexpr River kRivers[] = {
    {kCherry, 13, 0.42f, 0.35f, false, {-840, -640, 820, 900}},
    {kFall, 13, 1.15f, 0.85f, false, {-2100, -2360, -900, -1300}},
    {kTeaRiver, 9, 0.5f, 0.42f, false, {1980, -1010, 2720, 800}},
    {kLava, 8, 0.8f, 0.7f, true, {60, 1700, 1010, 2650}},
};

struct Stream
{
    float away = 1.0e9f, half = 0.0f;
    float level = 0.0f, slope = 0.0f; // in steps, and without them
};
Stream streamAt(const River &river, float x, float z)
{
    Stream best;
    // (the banks wander a little)
    const float px = x + 4.0f * lumps(x, z, 40.0f, 2021u) + 15.0f * lumps(x, z, 105.0f, 2025u);
    const float pz = z + 4.0f * lumps(x, z, 40.0f, 2023u) + 15.0f * lumps(x, z, 105.0f, 2027u);
    for (int i = 0; i + 1 < river.count; ++i)
    {
        Bend a = river.bends[i], b = river.bends[i + 1];
        if (a.z == 0.0f)
            a.z = canyonLine(a.x);
        if (b.z == 0.0f)
            b.z = canyonLine(b.x);
        const float dx = b.x - a.x, dz = b.z - a.z;
        const float t =
            fminf(1.0f, fmaxf(0.0f, ((px - a.x) * dx + (pz - a.z) * dz) / (dx * dx + dz * dz)));
        const float off = away(px, pz, a.x + dx * t, a.z + dz * t);
        const float half = a.half + (b.half - a.half) * t;
        if (off - half < best.away - best.half)
        {
            best.away = off;
            best.half = half;
            // (in steps of a block: each a little fall)
            const float level = a.level + (b.level - a.level) * t;
            best.level = a.level - b.level > 60.0f ? (t < 0.5f ? a.level : b.level) : level;
        }
    }
    best.slope = best.level;
    best.level = floorf(best.level / Land::kBlock + 0.02f) * Land::kBlock;
    return best;
}

struct Hill
{
    float x, z, r, high, sharp;
};
float hills(const Hill *all, int count, float x, float z, float crest)
{
    float y = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        const float t = ramp(all[i].r, 0.0f, away(x, z, all[i].x, all[i].z));
        y = fmaxf(y, 0.0f) + all[i].high * powf(t, all[i].sharp) * crest;
    }
    return y;
}

float glimmer(float x, float z, float d, Ground &kind)
{
    float y = 3.0f + 0.13f * fminf(d, 110.0f);
    y += 20.0f * ramp(40.0f, 260.0f, d) * powf(fbm(x / 210.0f, z / 210.0f, 2031u), 1.4f);
    constexpr Hill kHills[] = {{440, -420, 430, 118, 1.3f},
                               {-440, -440, 330, 62, 1.2f},
                               {560, 390, 280, 58, 1.2f},
                               {60, -640, 260, 34, 1.2f}};
    y += hills(kHills, 4, x, z, 0.72f + 0.4f * ridges(x, z, 230.0f, 2033u)) * ramp(0.0f, 130.0f, d);
    kind = valueNoise(x / 95.0f, z / 95.0f, 2037u) > 0.5f ? Ground::Wood : Ground::Meadow;
    return y;
}

float harbour(float x, float z, float d, Ground &kind)
{
    float y = 2.5f + 0.16f * fminf(d, 90.0f);
    y += 9.0f * ramp(20.0f, 140.0f, d) * fbm(x / 130.0f, z / 130.0f, 2041u);
    constexpr Hill kHills[] = {
        {-2500, -130, 360, 128, 1.25f}, {-2440, -470, 230, 46, 0.8f}, {-2330, 230, 260, 54, 1.2f}};
    y += hills(kHills, 3, x, z, 0.72f + 0.4f * ridges(x, z, 200.0f, 2043u)) * ramp(0.0f, 70.0f, d);
    kind = valueNoise(x / 80.0f, z / 80.0f, 2045u) > 0.62f ? Ground::Wood : Ground::Meadow;
    return y;
}

float ridge(float x, float z, float d, Ground &kind)
{
    const float crest = ridges(x, z, 300.0f, 2051u);
    float y = 3.0f + 0.26f * fminf(d, 260.0f);
    y += 18.0f * ramp(20.0f, 160.0f, d) * fbm(x / 120.0f, z / 120.0f, 2053u);
    constexpr Hill kHills[] = {{-2360, -2180, 640, 330, 1.35f},
                               {-1820, -2420, 470, 262, 1.3f},
                               {-2480, -1600, 400, 150, 1.2f},
                               {-2000, -1880, 380, 88, 1.1f}};
    y += hills(kHills, 4, x, z, 0.55f + 0.55f * crest) * ramp(0.0f, 170.0f, d);
    y += 9.0f * ramp(90.0f, 220.0f, y) * lumps(x, z, 27.0f, 2057u);
    kind = Ground::Highland;
    return y;
}

float peak(float x, float z, float d, Ground &kind)
{
    float y = 3.0f + 0.14f * fminf(d, 90.0f);
    y += 13.0f * ramp(20.0f, 140.0f, d) * fbm(x / 120.0f, z / 120.0f, 2061u);
    const float r = away(x, z, kPeakX, kPeakZ);
    // (its sides folded, more so the lower they are)
    const float fold = (ridges(x, z, 260.0f, 2063u) - 0.62f) * 230.0f * ramp(165.0f, 460.0f, r);
    const float at = r - fold;
    float side = 0.0f;
    if (at < peakRadius(0.0f))
        side = at < 150.0f ? 622.0f : 622.0f - 580.0f * powf((at - 150.0f) / 410.0f, 1.0f / 1.3f);
    y = fmaxf(y, side + 5.0f * lumps(x, z, 24.0f, 2067u) * ramp(150.0f, 210.0f, r));
    // the horn behind the observatory
    y = fmaxf(y, 622.0f +
                     176.0f * powf(ramp(130.0f, 0.0f, away(x, z, kPeakX - 92, kPeakZ - 92)), 0.8f) -
                     (r > 150.0f ? 4.0f * (r - 150.0f) : 0.0f));
    // lesser tops round its foot
    constexpr Hill kHills[] = {
        {-450, -2560, 260, 190, 1.2f}, {470, -2620, 280, 230, 1.2f}, {520, -2230, 230, 110, 1.2f}};
    y = fmaxf(y, hills(kHills, 3, x, z, 0.62f + 0.5f * ridges(x, z, 150.0f, 2069u)) *
                     ramp(0.0f, 90.0f, d));
    kind = Ground::Highland;
    return y;
}

float canyon(float x, float z, float d, Ground &kind)
{
    const float rough = 12.0f * (fbm(x / 52.0f, z / 52.0f, 2071u) - 0.5f);
    const auto steps = [](float in, float each, int count, float high) {
        float y = 0.0f;
        for (int i = 0; i < count; ++i)
            y += high * ramp(each * static_cast<float>(i), each * static_cast<float>(i) + 5.0f, in);
        return y;
    };
    // the high plain, in steps from the beach up
    float y = 3.0f + 0.1f * fminf(d, 20.0f) + steps(d + 2.0f * rough - 22.0f, 26.0f, 5, 15.0f);
    y += 9.0f * ramp(110.0f, 220.0f, d) * fbm(x / 90.0f, z / 90.0f, 2073u);
    // tables of rock standing on it
    const float table = valueNoise(x / 105.0f, z / 105.0f, 2075u);
    y += (34.0f + 18.0f * ramp(0.8f, 0.83f, table)) * ramp(0.70f, 0.73f, table) *
         ramp(150.0f, 200.0f, d);
    // the canyon, open to the sea in the west
    const float slope = (canyonLine(x + 3.0f) - canyonLine(x - 3.0f)) / 6.0f;
    const float in =
        fabsf(z - canyonLine(x)) / sqrtf(1.0f + slope * slope) + 60.0f * ramp(820.0f, 1010.0f, x);
    const float bottom = 4.5f + 3.0f * fbm(x / 30.0f, z / 30.0f, 2077u);
    y = fminf(y, bottom + steps(in + rough - 40.0f, 13.0f, 6, 17.0f) + 80.0f * ramp(118, 135, in));
    // the volcano
    const float r = away(x, z, kFireX, kFireZ);
    const float gully = ridges(x, z, 90.0f, 2079u);
    const float cone = ramp(350.0f, kCrater - 16.0f, r);
    if (cone > 0.0f)
        y += 205.0f * powf(cone, 1.35f) * (0.88f + 0.18f * gully);
    if (r < kCrater)
        y = fminf(y, kLavaLake - 14.0f + 30.0f * ramp(kCrater - 17.0f, kCrater, r));
    kind = cone > 0.22f ? Ground::Ash : Ground::Mesa;
    return y;
}

float tea(float x, float z, float d, Ground &kind)
{
    float y = 3.0f + 0.15f * fminf(d, 120.0f);
    y += 20.0f * ramp(20.0f, 180.0f, d) * powf(fbm(x / 160.0f, z / 160.0f, 2081u), 1.3f);
    constexpr Hill kHills[] = {{2500, -960, 470, 205, 1.25f},
                               {2450, -300, 380, 120, 1.15f},
                               {2480, -1430, 330, 112, 1.2f},
                               {1950, -900, 300, 40, 1.1f},
                               {2560, 80, 230, 40, 1.0f}};
    y += hills(kHills, 5, x, z, 0.8f + 0.28f * ridges(x, z, 260.0f, 2083u)) * ramp(0.0f, 110.0f, d);
    const float wood = valueNoise(x / 150.0f, z / 150.0f, 2087u);
    kind = wood > 0.56f ? Ground::Bamboo : (wood > 0.40f ? Ground::Wood : Ground::Meadow);
    // the hillsides cut in steps, tea on some and water on others
    const float cut = ramp(0.60f, 0.50f, wood) * ramp(16.0f, 26.0f, y) * ramp(190.0f, 160.0f, y);
    if (cut > 0.0f && z < 190.0f)
    {
        constexpr float kStep = 5.0f;
        const float level = floorf(y / kStep), over = y / kStep - level;
        y += ((level + ramp(0.86f, 1.0f, over)) * kStep - y) * cut;
        if (cut > 0.8f)
            kind = valueNoise(x / 120.0f + 7.0f, z / 120.0f, 2089u) > 0.5f ? Ground::Paddy
                                                                           : Ground::Terrace;
    }
    return y;
}

float seabed(float x, float z, float out)
{
    const float rough = fbm(x / 70.0f, z / 70.0f, 2091u) - 0.5f;
    float y = -(3.5f + 82.0f * (1.0f - expf(-out / 150.0f)) + 134.0f * ramp(300.0f, 760.0f, out));
    y += 16.0f * rough * ramp(10.0f, 90.0f, out);
    // hills down there too
    y += 60.0f * ramp(0.62f, 0.9f, valueNoise(x / 260.0f, z / 260.0f, 2093u)) *
         ramp(300.0f, 700.0f, out);
    return fmaxf(y, -219.0f);
}

// Where the sites are that have a line of their own to stand on.
float siteX(int which)
{
    return which == CLOUD_CAMP ? kPeakX - 40.0f : kSites[which].x;
}
float siteZ(int which)
{
    return kSites[which].region == CANYON && kSites[which].z == 0.0f ? canyonLine(kSites[which].x)
                                                                     : kSites[which].z;
}
} // namespace

float canyonLine(float x)
{
    return 2010.0f + 84.0f * sinf(x / 236.0f + 0.4f) + 30.0f * sinf(x / 97.0f + 1.0f);
}

float peakRadius(float y)
{
    const float s = fminf(1.0f, fmaxf(0.0f, (622.0f - y) / 580.0f));
    return 150.0f + 410.0f * powf(s, 1.3f);
}

const Site &site(int which)
{
    // (a table with the canyon's and the cloud camp's places worked out)
    static const std::vector<Site> sites = [] {
        std::vector<Site> all(std::begin(kSites), std::end(kSites));
        for (int i = 0; i < SITES; ++i)
        {
            all[static_cast<size_t>(i)].x = siteX(i);
            all[static_cast<size_t>(i)].z = siteZ(i);
        }
        for (const RealmRails::Station &station : RealmRails::stations())
        {
            const RealmRails::Line &line = RealmRails::lines()[static_cast<size_t>(station.line)];
            const RealmRails::Point p = RealmRails::at(line, station.point);
            // the camp is beside its station, on the side of the mountain
            if (station.line == RealmRails::SUMMIT && p.y < 560.0f)
            {
                const float r = away(p.x, p.z, kPeakX, kPeakZ);
                const float in = (r - 30.0f) / r;
                all[CLOUD_CAMP].x = kPeakX + (p.x - kPeakX) * in;
                all[CLOUD_CAMP].z = kPeakZ + (p.z - kPeakZ) * in;
                all[CLOUD_CAMP].level = p.y - 3.0f;
                all[CLOUD_CAMP].flat = 24.0f;
            }
        }
        return all;
    }();
    return sites[static_cast<size_t>(which)];
}

const char *nameOf(int region)
{
    constexpr const char *kNames[REGIONS] = {"Glimmer Town", "Tide Harbour",  "Misty Ridge",
                                             "Red Canyon",   "The Tea Coast", "The Sunken Beach",
                                             "Cloud Peak"};
    return kNames[region];
}

void middleOf(int region, float &x, float &z)
{
    constexpr float kMiddles[REGIONS][2] = {{0, -30},     {-2170, -60},  {-1930, -1960}, {60, 2130},
                                            {2250, -560}, {-1660, 1360}, {0, -2480}};
    x = kMiddles[region][0];
    z = kMiddles[region][1];
}

float inland(float x, float z)
{
    const Shores s = shores(x, z);
    return s.d[nearestOf(s)];
}

int landAt(float x, float z)
{
    const Shores s = shores(x, z);
    const int region = nearestOf(s);
    return s.d[region] > 0.0f ? region : -1;
}

int regionAt(float x, float z)
{
    const Shores s = shores(x, z);
    const int region = nearestOf(s);
    if (s.d[region] > -90.0f)
        return region;
    return away(x, z, -1660.0f, 1360.0f) < 420.0f ? SUNKEN : -1;
}

Column shape(float x, float z, const std::vector<int> &rails)
{
    Column out;
    const Shores s = shores(x, z);
    const int region = nearestOf(s);
    const float d = s.d[region];
    const bool land = d > 0.0f;
    if (land)
    {
        switch (region)
        {
        case GLIMMER:
            out.height = glimmer(x, z, d, out.kind);
            break;
        case HARBOUR:
            out.height = harbour(x, z, d, out.kind);
            break;
        case RIDGE:
            out.height = ridge(x, z, d, out.kind);
            break;
        case CANYON:
            out.height = canyon(x, z, d, out.kind);
            break;
        case TEA:
            out.height = tea(x, z, d, out.kind);
            break;
        default:
            out.height = peak(x, z, d, out.kind);
        }
        out.region = static_cast<unsigned char>(region);
        const float beach = 9.0f + 9.0f * valueNoise(x / 60.0f, z / 60.0f, 2095u);
        if (d < beach && out.height < 9.0f)
            out.kind = region == RIDGE || region == PEAK ? Ground::Pebbles : Ground::Beach;
    }
    else
    {
        out.height = seabed(x, z, -d);
        out.kind = out.height > -70.0f && valueNoise(x / 48.0f, z / 48.0f, 2097u) > 0.55f
                       ? Ground::Reef
                       : Ground::Seabed;
    }

    for (int i = 0; i < SITES; ++i)
    {
        const Site &at = site(i);
        if (at.flat <= 0.0f || (land ? region != at.region : at.region != SUNKEN))
            continue;
        const float off = away(x, z, at.x, at.z);
        const float skirt = at.flat * 1.2f + 26.0f;
        if (off > skirt)
            continue;
        const float in = ramp(skirt, at.flat, off) * (land ? ramp(0.0f, 14.0f, d) : 1.0f);
        out.height += (at.level - 0.4f - out.height) * in;
        if (i == WHEAT_FIELDS && off < at.flat)
            out.kind = Ground::Wheat;
        else if (i == BALLOON_VALLEY && in > 0.4f)
            out.kind = Ground::Flowers;
        else if (in > 0.7f && (out.kind == Ground::Terrace || out.kind == Ground::Paddy))
            out.kind = Ground::Meadow;
    }
    for (const RealmRails::Station &station : RealmRails::stations())
    {
        if (land ? region != station.region : station.region != SUNKEN)
            continue;
        const RealmRails::Point p =
            RealmRails::at(RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
        // (longer along its tracks than across them)
        const float off =
            away(x, z, p.x, p.z) - 0.5f * fminf(60.0f, fabsf(station.alongX ? x - p.x : z - p.z));
        if (off > 74.0f)
            continue;
        const float in = ramp(74.0f, 40.0f, off) * (land ? ramp(0.0f, 10.0f, d) : 1.0f);
        const float level = p.y - (land ? 3.0f : 5.0f);
        out.height += (level - out.height) * in;
        if (in > 0.7f && (out.kind == Ground::Terrace || out.kind == Ground::Paddy))
            out.kind = Ground::Meadow;
    }
    if (land && region == GLIMMER)
    {
        // cherry trees on both sides of the canal, by the town
        const Stream canal = streamAt(kRivers[0], x, z);
        if (canal.away < 62.0f && canal.away > canal.half && x < 400.0f && z < 300.0f &&
            out.kind != Ground::Wheat)
            out.kind = Ground::Cherry;
    }

    bool wet = false;
    for (const River &river : kRivers)
    {
        if (x < river.box[0] || x > river.box[2] || z < river.box[1] || z > river.box[3])
            continue;
        const Stream at = streamAt(river, x, z);
        const float off = at.away - at.half;
        if (off > 260.0f)
            continue;
        out.bank = fminf(out.bank, off);
        if (off <= 0.0f)
        {
            if (!land && at.level < 1.0f)
                continue; // (the sea itself)
            out.height = river.lava ? at.level : fminf(out.height, at.level - 5.0f);
            if (river.lava)
                out.kind = Ground::Lava;
            else
            {
                out.water = at.level;
                out.kind = Ground::Bank;
            }
            wet = true;
            continue;
        }
        const float side = at.slope + 2.6f + fmaxf(0.0f, off - 5.0f) * river.sides;
        if (!land)
            continue;
        if (out.height > side)
            out.height = side + (out.height - side) * 0.12f * ramp(0.0f, 60.0f, off);
        // it runs over a back of the hill, not over a wall
        out.height =
            fmaxf(out.height, at.slope + 1.0f - fmaxf(0.0f, off - 9.0f) * river.falls -
                                  5.0f * fbm(x / 34.0f, z / 34.0f, 2099u) * ramp(9.0f, 40.0f, off));
        if (off < 9.0f)
        {
            out.height = fmaxf(out.height, at.level + 2.4f); // (it stays in its bed)
            wet = true;
            if (river.lava)
                out.kind = Ground::Ash;
            else if (out.kind != Ground::Cherry && off < 6.0f)
                out.kind = Ground::Bank;
        }
    }

    // the old railway's bed: banks and cuttings where the ground is not far
    // from it, else it stands on something or goes through the rock
    if (!rails.empty())
    {
        const std::vector<RealmRails::Sample> &all = RealmRails::samples();
        float fill = -1.0e9f, cut = 1.0e9f, bed = 0.0f, tube = 1.0e9f;
        for (int i : rails)
        {
            const RealmRails::Sample &on = all[static_cast<size_t>(i)];
            const float off = away(x, z, on.x, on.z);
            if (off > RealmRails::kNear)
                continue;
            const float rest = on.y - 3.0f;
            if (on.carrier == RealmRails::GLASS)
            {
                if (off < tube)
                {
                    tube = off;
                    bed = on.y - 5.0f;
                }
                continue;
            }
            fill = fmaxf(fill, rest - fmaxf(0.0f, off - 8.0f) * 0.75f);
            cut = fminf(cut, rest + fmaxf(0.0f, off - 9.0f) * 1.5f);
        }
        if (tube < 1.0e8f && !land)
            out.height += (bed - out.height) * ramp(42.0f, 12.0f, tube);
        if (fill > out.height && !wet && land)
            out.height += (fill - out.height) * ramp(15.0f, 8.0f, fill - out.height);
        if (cut < out.height && !wet)
        {
            const float over = out.height - cut;
            out.height -= over * ramp(46.0f, 34.0f, over);
        }
    }
    if (land)
        out.height = fmaxf(out.height, out.water > Column::kNoWater ? -4.0f : 0.8f);
    return out;
}

const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}
} // namespace Realm
