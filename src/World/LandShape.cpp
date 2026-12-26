/************************************************************************
     File:        LandShape.cpp

     Comment:     How high the land stands and what it is made of, everywhere on
                  the island. See LandShape.h.

*************************************************************************/

#include <math.h>
#include <vector>

#include "LandShape.h"
#include "LandGrid.h"
#include "WorldShape.h"

namespace Land
{

namespace
{
// Distance from (x, z) to a line of points (x, z pairs).
float distanceToLine(float x, float z, const float *points, int count)
{
    float best = 1.0e9f;
    for (int i = 0; i + 1 < count; ++i)
    {
        const float ax = points[2 * i], az = points[2 * i + 1];
        const float bx = points[2 * i + 2], bz = points[2 * i + 3];
        const float ex = bx - ax, ez = bz - az;
        float t = ((x - ax) * ex + (z - az) * ez) / (ex * ex + ez * ez);
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        const float dx = x - (ax + ex * t), dz = z - (az + ez * t);
        const float d = sqrtf(dx * dx + dz * dz);
        if (d < best)
            best = d;
    }
    return best;
}

// The crags in the north east: x, z, radius, height.
const float kCrags[2][4] = {{48.0f, -72.0f, 27.0f, 54.0f}, {78.0f, -50.0f, 27.0f, 64.0f}};

// The canyon runs from the south shore north into the badlands.
const float kCanyon[] = {8.0f, 112.0f, 9.0f, 84.0f, 14.0f, 64.0f, 20.0f, 44.0f, 19.0f, 27.0f};
const int kCanyonPoints = 5;
} // namespace

std::vector<float> scaledLine(const float *points, int count)
{
    std::vector<float> out(points, points + 2 * count);
    for (float &v : out)
        v *= kScale;
    return out;
}

void shoreKind(float x, float z, float &rocky, float &dunes)
{
    const float n = valueNoise(x * 0.028f + 3.1f, z * 0.028f - 1.7f, 93u);
    rocky = ramp(0.53f, 0.63f, n);
    dunes = ramp(0.45f, 0.35f, n);
}

namespace
{
// The land at (x, z) of the first layout, coast units from the shore.
Site firstSite(float x, float z, float coast)
{
    Site site;
    const float inland = ramp(2.0f, 24.0f, coast);
    site.height = 1.0f + inland * 4.2f + (fbm(x * 0.035f, z * 0.035f, 3u) - 0.5f) * 6.0f * inland +
                  (valueNoise(x * 0.09f, z * 0.09f, 5u) - 0.5f) * 1.5f * inland;
    site.biome = MEADOW;
    // the shore: rock rising steeply from the water on the headlands, low
    // dunes on the wide beaches
    float rocky, dunes;
    shoreKind(x, z, rocky, dunes);
    if (rocky > 0.0f)
        site.height =
            fmaxf(site.height, 1.0f + rocky * ramp(0.3f, 3.0f, coast) *
                                          (7.0f + 5.0f * valueNoise(x * 0.12f, z * 0.12f, 95u)));
    if (dunes > 0.0f && coast < 16.0f)
    {
        // a wide beach: the land keeps low further in, rolling in dunes
        const float beach = dunes * ramp(16.0f, 9.0f, coast);
        const float rolls =
            1.0f + ramp(1.0f, 3.5f, coast) * valueNoise(x * 0.16f, z * 0.16f, 97u) * 2.6f;
        site.height += (rolls - site.height) * beach;
    }

    // the snow mountain
    {
        const float dx = x - kAlpineX, dz = z - kAlpineZ;
        const float warp = 1.0f + (valueNoise(x * 0.045f, z * 0.045f, 11u) - 0.5f) * 0.3f;
        const float r = sqrtf(dx * dx + dz * dz) / kAlpineRadius * warp;
        if (r < 1.0f)
        {
            // Jagged peaks, as a block game grows them: spurs running out
            // from the summit (ridges round it, by the direction from the
            // top, with gullies between them) and broader ridges across
            // them, so it is a massif with shoulders rather than one cone;
            // the small crags only roughen it a little, as too many of them
            // made every slope a staircase of grey steps.
            const float ax = dx / (sqrtf(dx * dx + dz * dz) + 1e-3f),
                        az = dz / (sqrtf(dx * dx + dz * dz) + 1e-3f);
            const float spur =
                1.0f -
                fabsf(valueNoise(ax * 2.4f + 7.0f, az * 2.4f + 3.0f + r * 1.2f, 14u) * 2.0f - 1.0f);
            const float ridge = 1.0f - fabsf(valueNoise(x * 0.045f, z * 0.045f, 15u) * 2.0f - 1.0f);
            const float crags = valueNoise(x * 0.16f, z * 0.16f, 16u) - 0.5f;
            const float h = kAlpineHeight * (1.0f - r) *
                                (0.58f + 0.12f * valueNoise(x * 0.035f, z * 0.035f, 13u) +
                                 0.35f * spur * spur + 0.3f * ridge * ridge) +
                            crags * 3.5f * (1.0f - r);
            if (h > site.height)
            {
                site.height = h;
                site.biome = ALPINE;
            }
        }
    }

    // the volcano, with its crater
    {
        const float dx = x - kVolcanoX, dz = z - kVolcanoZ;
        const float d = sqrtf(dx * dx + dz * dz);
        const float warp = 1.0f + (valueNoise(x * 0.05f, z * 0.05f, 17u) - 0.5f) * 0.2f;
        const float r = d / kVolcanoRadius * warp;
        if (r < 1.0f)
        {
            float h = kVolcanoHeight * powf(1.0f - r, 0.95f);
            if (d < kCraterRadius)
            {
                const float t = d / kCraterRadius;
                h = fminf(h, 42.5f + t * t * t * 9.0f);
            }
            if (h > site.height)
            {
                site.height = h;
                site.biome = VOLCANO;
            }
        }
    }

    // the crags
    for (const float *crag : kCrags)
    {
        const float dx = x - crag[0], dz = z - crag[1];
        const float warp = 1.0f + (valueNoise(x * 0.07f, z * 0.07f, 19u) - 0.5f) * 0.4f;
        const float r = sqrtf(dx * dx + dz * dz) / crag[2] * warp;
        if (r < 1.0f)
        {
            const float h = crag[3] * powf(1.0f - r, 0.85f) *
                            (0.8f + 0.4f * valueNoise(x * 0.11f, z * 0.11f, 23u));
            if (h > site.height)
            {
                site.height = h;
                site.biome = CRAG;
            }
        }
    }

    // the badlands: a stepped plateau around the canyon
    const float canyon = distanceToLine(x, z, kCanyon, kCanyonPoints);
    {
        float h =
            (27.0f + 7.0f * valueNoise(x * 0.05f, z * 0.05f, 31u)) * ramp(34.0f, 18.0f, canyon);
        if (h > 4.0f)
            h = floorf(h / 5.0f + 0.5f) * 5.0f;
        if (h > site.height)
        {
            site.height = h;
            site.biome = MESA;
        }
    }
    // ... and the canyon itself, down to below sea level
    if (canyon < 13.5f)
    {
        const float bed = -3.2f;
        site.height = bed + (site.height - bed) * ramp(6.5f, 13.0f, canyon);
        site.biome = MESA;
    }
    return site;
}

// The north-east land at world position (x, z): mangrove swamp at sea
// level on the side facing the strait, rising to bamboo-clad hills to the
// north-east.
Site northEastSite(float x, float z)
{
    Site site;
    const float coast = WorldShape::inlandNorthEast(x, z);
    const float dx = x - WorldShape::kNorthEastX, dz = z - WorldShape::kNorthEastZ;
    // how far towards the north-east: -1 at the strait, +1 on the far shore
    const float along = (dx - dz) * 0.7071f / WorldShape::kNorthEastRadius;
    const float hills =
        fbm(x * 0.012f, z * 0.012f, 711u) * 0.7f + valueNoise(x * 0.045f, z * 0.045f, 713u) * 0.3f;
    const float swamp = 0.4f + (valueNoise(x * 0.05f, z * 0.05f, 715u) - 0.5f) * 3.0f;
    const float high = 4.0f + ramp(4.0f, 45.0f, coast) * (10.0f + hills * 42.0f);
    const float t = ramp(-0.35f, 0.05f, along); // 0 swamp, 1 hills
    site.height = swamp + (high - swamp) * t;
    site.biome = t < 0.5f ? MANGROVE : BAMBOO_JUNGLE;
    if (coast < 6.0f)
        site.height = fminf(site.height, 1.5f + coast * 0.3f); // a low shore
    return site;
}
} // namespace

Site siteAt(float x, float z)
{
    if (WorldShape::inlandNorthEast(x, z) > WorldShape::inlandMain(x, z))
        return northEastSite(x, z);
    const float coast = WorldShape::inland(x, z) / kScale;
    Site site = firstSite(x / kScale, z / kScale, coast);
    site.height = WorldShape::lifted(site.height);
    if (site.height > 3.0f && (site.biome == MEADOW || site.biome == ALPINE || site.biome == CRAG))
        site.height += (fbm(x * 0.05f, z * 0.05f, 81u) - 0.5f) * (3.0f + site.height * 0.06f) +
                       (valueNoise(x * 0.16f, z * 0.16f, 83u) - 0.5f) * 1.6f;
    return site;
}

// When this file was compiled, for the key of a saved world (buildStamps()).
const char *shapeStamp()
{
    return __DATE__ " " __TIME__;
}

} // namespace Land
