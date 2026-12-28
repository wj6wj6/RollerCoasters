/************************************************************************
     File:        Isles.cpp

     Comment:     See Isles.h.

*************************************************************************/
#include "Isles.h"

#include <cmath>

#include "LandGrid.h"
#include "SeaGrid.h"
#include "StormIsle.h"

namespace Isles
{
namespace
{
using Land::fbm;
using Land::ramp;
using Land::valueNoise;

// (origins: the middles are these and (125, -125) further)
constexpr float kOrigins[COUNT][2] = {{0.0f, 0.0f},       {-1240.0f, 1240.0f}, {-1275.0f, 275.0f},
                                      {-2125.0f, 925.0f}, {-275.0f, 1375.0f},  {-1025.0f, 2225.0f}};

constexpr Site kSites[SITES] = {
    {STORM, "The Old Lighthouse", -161.25f, 163.75f, 39.5f, 0.0f, 67.0f, true},
    {STORM, "The Old Station", -106.25f, 108.75f, 15.0f, 0.0f, 6.0f, false},
    {STORM, "Shepherds' Hamlet", 112.0f, 158.0f, 22.0f, 48.0f, 10.0f, false},
    {STORM, "The Stone Circle", 196.0f, -24.0f, 46.0f, 26.0f, 8.0f, false},
    {STORM, "The Still Loch", -66.0f, -176.0f, 24.0f, 62.0f, 3.0f, false},
    {STORM, "The Broken Keep", -236.0f, -46.0f, 52.0f, 24.0f, 18.0f, false},

    {FROST, "The Frost Spire", 116.0f, -96.0f, 62.0f, 22.0f, 58.0f, true},
    {FROST, "The Frozen Lake", 176.0f, -226.0f, 14.0f, 62.0f, 3.0f, false},
    {FROST, "The Ice Teeth", 214.0f, 128.0f, 24.0f, 54.0f, 18.0f, false},
    {FROST, "Woodcutters' Camp", -216.0f, -112.0f, 22.0f, 34.0f, 8.0f, false},
    {FROST, "The Roof of the World", -34.0f, 40.0f, 0.0f, 0.0f, 180.0f, false},

    {EMBER, "The Forge", -152.0f, -118.0f, 44.0f, 24.0f, 60.0f, true},
    {EMBER, "The Burning Lake", 0.0f, 0.0f, 0.0f, 0.0f, 124.0f, false},
    {EMBER, "The Painted Springs", 206.0f, -166.0f, 17.0f, 58.0f, 4.0f, false},
    {EMBER, "The Giant's Steps", 88.0f, 292.0f, 0.0f, 0.0f, 16.0f, false},
    {EMBER, "The Ashen Wood", -198.0f, 172.0f, 24.0f, 40.0f, 10.0f, false},

    {CANYON, "The Sun Tower", 64.0f, 176.0f, 74.0f, 24.0f, 60.0f, true},
    {CANYON, "The Great Arch", -128.0f, 0.0f, 0.0f, 0.0f, 48.0f, false},
    {CANYON, "The Stone Crowd", 212.0f, 118.0f, 54.0f, 56.0f, 16.0f, false},
    {CANYON, "The Old Mine", -186.0f, -186.0f, 40.0f, 26.0f, 8.0f, false},
    {CANYON, "Canyon Camp", 128.0f, 0.0f, 0.0f, 0.0f, 12.0f, false},

    {ELDER, "The Elder Tree", 0.0f, 0.0f, 36.0f, 40.0f, 96.0f, true},
    {ELDER, "Cherry Valley", -206.0f, 126.0f, 16.0f, 66.0f, 10.0f, false},
    {ELDER, "Mushroom Hollow", 186.0f, 168.0f, 13.0f, 58.0f, 12.0f, false},
    {ELDER, "The Lost Temple", 178.0f, -176.0f, 28.0f, 30.0f, 20.0f, false},
    {ELDER, "The Flower Fields", -156.0f, -196.0f, 20.0f, 70.0f, 3.0f, false},

    {STORM, "The Shipwreck", 338.0f, -338.0f, 0.0f, 0.0f, 10.0f, false},
    {FROST, "The Whale's Bones", 340.0f, 330.0f, 0.0f, 0.0f, 10.0f, false},
    {CANYON, "The Sea Gate", -330.0f, -335.0f, 0.0f, 0.0f, 26.0f, false},
    {EMBER, "The Lone Tree", 330.0f, -340.0f, 0.0f, 0.0f, 16.0f, false},
    {ELDER, "The Drowned Gate", 335.0f, -335.0f, 0.0f, 0.0f, 18.0f, false},
};

float away(float u, float v, float cu, float cv)
{
    return sqrtf((u - cu) * (u - cu) + (v - cv) * (v - cv));
}

// 0 in the folds, 1 along the crests.
float ridges(float u, float v, float size, unsigned int seed)
{
    const float a = 1.0f - fabsf(2.0f * valueNoise(u / size, v / size, seed) - 1.0f);
    const float b = 1.0f - fabsf(2.0f * valueNoise(u * 2.3f / size, v * 2.3f / size, seed + 1) - 1);
    return 0.68f * a + 0.32f * b;
}

// The shore: a round island drawn in and out by bays and headlands.
float shore(float u, float v, float radius, float wide, unsigned int seed)
{
    float d = radius - sqrtf(u * u + v * v);
    d += (valueNoise(u * 0.0075f, v * 0.0075f, seed) - 0.5f) * 2.0f * wide;
    d += (valueNoise(u * 0.022f, v * 0.022f, seed + 1) - 0.5f) * 2.0f * 13.0f;
    d += (valueNoise(u * 0.06f, v * 0.06f, seed + 2) - 0.5f) * 2.0f * 4.0f;
    // (never to the grid's edge)
    const float edge = 392.0f - fmaxf(fabsf(u), fabsf(v));
    return fminf(d, edge);
}

float frost(float u, float v, float d)
{
    float y = 2.6f + 0.17f * fminf(d, 70.0f);
    y += 12.0f * ramp(20.0f, 80.0f, d) * fbm(u * 0.013f, v * 0.013f, 1011u);
    // one great mountain, a lesser one beside it, their ridges running out
    const float crest = ridges(u, v, 150.0f, 1013u);
    const float great = ramp(265.0f, 0.0f, away(u, v, -34.0f, 40.0f));
    const float less = ramp(150.0f, 0.0f, away(u, v, -176.0f, 176.0f));
    y += 176.0f * powf(great, 1.45f) * (0.62f + 0.42f * crest);
    y += 82.0f * less * (0.6f + 0.5f * crest);
    y += 9.0f * great * (valueNoise(u * 0.09f, v * 0.09f, 1017u) - 0.5f);
    return y;
}

float ember(float u, float v, float d)
{
    float y = 2.4f + 0.15f * fminf(d, 70.0f);
    y += 10.0f * ramp(15.0f, 80.0f, d) * fbm(u * 0.014f, v * 0.014f, 1031u);
    const float r = away(u, v, 0.0f, 0.0f);
    const float gully = ridges(u, v, 70.0f, 1033u);
    const float cone = ramp(245.0f, kCraterRadius - 14.0f, r);
    y += 122.0f * powf(cone, 1.35f) * (0.9f + 0.13f * gully);
    if (r < kCraterRadius)
        y = fminf(y, kLavaLake - 14.0f + 26.0f * ramp(kCraterRadius - 15.0f, kCraterRadius, r));
    float surface = 0.0f;
    const float beside = lavaAway(u, v, surface);
    if (r > kCraterRadius - 12.0f)
        y += (surface - y) * ramp(24.0f, 7.0f, beside);
    // the black columns going down into the sea
    const Site &steps = kSites[CAUSEWAY];
    const float there = ramp(70.0f, 40.0f, away(u, v, steps.u, steps.v));
    if (there > 0.0f)
    {
        const float cu = floorf(u / 5.0f),
                    cv = floorf((v + (fmodf(cu, 2.0f) != 0.0f ? 2.5f : 0)) / 5);
        const float column =
            2.5f + 20.0f * ramp(0.0f, 60.0f, d) +
            11.0f * Land::lattice(static_cast<int>(cu), static_cast<int>(cv), 1037u);
        y += (column - y) * there;
    }
    return y;
}

float canyon(float u, float v, float d)
{
    // the high plain, in terraces from the beach up
    const float rough = 10.0f * (fbm(u * 0.02f, v * 0.02f, 1051u) - 0.5f);
    const auto terraces = [&](float in, float step) {
        // each a steep wall and a ledge
        float y = 0.0f;
        for (int i = 0; i < 4; ++i)
            y +=
                12.5f * ramp(step * static_cast<float>(i), step * static_cast<float>(i) + 4.0f, in);
        return y;
    };
    float y = 3.0f + 0.1f * fminf(d, 20.0f) + terraces(d + rough - 18.0f, 14.0f);
    y += 9.0f * ramp(80.0f, 160.0f, d) * fbm(u * 0.015f, v * 0.015f, 1053u);
    // tables of rock standing on it
    const float table = valueNoise(u * 0.021f, v * 0.021f, 1055u);
    y += 26.0f * ramp(0.70f, 0.74f, table) * ramp(80.0f, 110.0f, d);
    const float in = canyonAway(u, v);
    const float floorY = 5.5f;
    y = fminf(y,
              floorY + terraces(in + rough * 0.8f - 25.0f, 9.0f) + 60.0f * ramp(70.0f, 90.0f, in));
    return y;
}

float elder(float u, float v, float d)
{
    float y = 2.4f + 0.13f * fminf(d, 80.0f);
    y += 34.0f * ramp(20.0f, 110.0f, d) * powf(fbm(u * 0.0095f, v * 0.0095f, 1071u), 1.5f);
    y += 5.0f * ramp(20.0f, 60.0f, d) * fbm(u * 0.03f, v * 0.03f, 1073u);
    return y;
}

} // namespace

float originX(int isle)
{
    return kOrigins[isle][0];
}
float originZ(int isle)
{
    return kOrigins[isle][1];
}

const char *nameOf(int isle)
{
    constexpr const char *kNames[COUNT] = {"Home",       "Storm Highland", "Frost Isle",
                                           "Ember Isle", "Red Canyon",     "Elder Wood"};
    return kNames[isle];
}

const Site &site(int which)
{
    return kSites[which];
}

float canyonLine(float u)
{
    return 58.0f * sinf(u / 84.0f) + 26.0f * sinf(u / 39.0f + 1.0f);
}

float canyonAway(float u, float v)
{
    // (across the line, which runs askew: near enough to the distance)
    const float slope = (canyonLine(u + 2.0f) - canyonLine(u - 2.0f)) / 4.0f;
    return fabsf(v - canyonLine(u)) / sqrtf(1.0f + slope * slope);
}

float lavaAway(float u, float v, float &surface)
{
    const float r = sqrtf(u * u + v * v);
    const float angle = atan2f(v, u);
    float best = 1.0e9f;
    for (int i = 0; i < 3; ++i)
    {
        constexpr float kWay[3] = {0.35f, 2.1f, 4.5f};
        const float way =
            kWay[i] + 0.9f * (valueNoise(r * 0.011f, static_cast<float>(i) * 9.0f, 1039u) - 0.5f);
        best = fminf(best, fabsf(remainderf(angle - way, 6.2831853f)) * r);
    }
    // down from the notch in the rim to the shore
    const float cone = ramp(245.0f, kCraterRadius - 14.0f, r);
    surface = fminf(kLavaLake - 2.5f, 7.0f + 118.0f * powf(cone, 1.35f));
    return best;
}

float inland(int isle, float x, float z)
{
    const float u = x - kMiddleX, v = z - kMiddleZ;
    switch (isle)
    {
    case HOME:
        return WorldShape::inland(x, z);
    case STORM:
        return StormIsle::inland(x, z);
    case FROST:
        return shore(u, v, 326.0f, 46.0f, 1001u);
    case EMBER:
        return fmaxf(shore(u, v, 318.0f, 44.0f, 1021u),
                     22.0f - away(u, v, kSites[LONE_ISLET].u, kSites[LONE_ISLET].v) +
                         7.0f * (valueNoise(u * 0.08f, v * 0.08f, 1025u) - 0.5f));
    case CANYON:
        return shore(u, v, 332.0f, 38.0f, 1041u);
    default:
        return shore(u, v, 322.0f, 52.0f, 1061u);
    }
}

float ground(int isle, float x, float z)
{
    const float d = inland(isle, x, z);
    if (d <= 0.0f)
        return -1.0f;
    if (isle == STORM)
        return StormIsle::ground(x, z);
    const float u = x - kMiddleX, v = z - kMiddleZ;
    float y = isle == FROST    ? frost(u, v, d)
              : isle == EMBER  ? ember(u, v, d)
              : isle == CANYON ? canyon(u, v, d)
                               : elder(u, v, d);
    for (const Site &at : kSites)
        if (at.isle == isle && at.flat > 0.0f)
            y += (at.level - 0.5f - y) *
                 ramp(at.flat * 1.25f + 26.0f, at.flat, away(u, v, at.u, at.v)) *
                 ramp(0.0f, 14.0f, d);
    return fminf(fmaxf(y, 1.0f), static_cast<float>(Land::kMaxY - 3) * Land::kBlock);
}

float bed(int isle, float x, float z)
{
    const float cx = Sea::centerOf(Sea::blockOf(x)), cz = Sea::centerOf(Sea::blockOf(z));
    float edge = -inland(isle, cx, cz);
    if (edge < 0.0f)
        return 0.0f;
    // (a shoal under what lies out in the sea)
    for (int i = SHIPWRECK; i < SITES; ++i)
        if (kSites[i].isle == isle)
            edge = fminf(edge, fmaxf(3.0f, 1.1f * (away(cx - kMiddleX, cz - kMiddleZ, kSites[i].u,
                                                        kSites[i].v) -
                                                   34.0f)));
    return static_cast<float>(Sea::seaBedTop(cx, cz, edge) + 1) * Sea::kBlock;
}

const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Isles
