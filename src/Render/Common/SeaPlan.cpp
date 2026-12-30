/************************************************************************
     File:        SeaPlan.cpp

     Comment:     See SeaPlan.h. The sums are PostEffects' as they were.

*************************************************************************/
#include "SeaPlan.h"

#include "Materials.h"
#include "MatrixMath.h"
#include "Realm.h"
#include "RealmRails.h"
#include "WorldShape.h"

#include <math.h>

namespace SeaPlan
{
namespace
{
// x+z increases along the entire tube. Resample at a uniform step in that
// coordinate so even the longest intact tube takes two fetches per query.
Tunnel makeTunnel(RealmRails::Network network)
{
    using namespace RealmRails;
    const Sample *first = nullptr, *last = nullptr, *begin = nullptr, *end = nullptr;
    for (const Sample &s : samples())
        if (s.line == SUNKEN && s.carrier == GLASS)
        {
            if (!first)
                first = &s;
            last = &s;
            if (network == INTACT || gapAt(s) < 0)
            {
                if (!begin)
                    begin = &s;
                end = &s;
            }
        }
    Tunnel tube;
    if (!begin)
        return tube;
    const auto diagonal = [](const Sample &s) { return s.x + s.z; };
    const float step = (diagonal(*last) - diagonal(*first)) / (Tunnel::kNodes - 1);
    tube.data[0][0] = 1.0f / step;
    for (const Station &station : stations())
        if (station.region == Realm::SUNKEN)
            tube.data[0][1] = at(lines()[static_cast<size_t>(station.line)], station.point).x;
    // End halfway to the first missing sample. A rounded cap here would
    // carve a pocket of air in the sea beyond each broken end.
    tube.data[0][2] = begin->along - 1.25f;
    tube.data[0][3] = end->along + 1.25f;
    tube.data[1][0] = kTubeOver;
    tube.data[1][1] = kTubeOuter;
    tube.data[1][2] = kHallLong;
    tube.data[1][3] = kHallWide;
    const Sample *a = first;
    for (int i = 0; i < Tunnel::kNodes; ++i)
    {
        const float d = diagonal(*first) + step * i;
        while (a + 1 < last && diagonal(a[1]) < d)
            ++a;
        const Sample &b = a[1];
        const float t = (d - diagonal(*a)) / (diagonal(b) - diagonal(*a));
        float *p = tube.data[i + 2];
        p[0] = a->x + t * (b.x - a->x);
        p[1] = a->y + t * (b.y - a->y);
        p[2] = a->z + t * (b.z - a->z);
        p[3] = a->along + t * (b.along - a->along);
    }
    return tube;
}
} // namespace

void setTunnel(LightingFrame &frame, const float eye[3], bool weathered)
{
    static const Tunnel intact = makeTunnel(RealmRails::INTACT);
    static const Tunnel ruined = makeTunnel(RealmRails::WEATHERED);
    frame.tunnel = weathered ? &ruined : &intact;
    frame.dryEye = RealmRails::keepsSeaOut(eye[0], eye[1], eye[2],
                                           weathered ? RealmRails::WEATHERED : RealmRails::INTACT);
}

void gridCentre(const float invView[16], float waterLevel, bool orthographic, float &x, float &z)
{
    const float reach = gridReach();
    x = invView[12];
    z = invView[14];
    if (orthographic)
        return;
    const float fx = -invView[8], fy = -invView[9], fz = -invView[10];
    const float flat = sqrtf(fx * fx + fz * fz);
    float ahead = reach * 0.5f;
    const float height = invView[13] - waterLevel;
    if (height > 0.0f)
    {
        // To where the camera looks, but never so far that the nearest water
        // it sees (about as far off as it is high) is short of the waves at
        // their full height (0.55 of the grid's reach: kWaterVertex). Low
        // over the sea the grid used to go 288 ahead of the camera and only
        // reach 240 back, so the water in front of it was the skirts: flat,
        // and triangles so long that graphics cards place the ripples on
        // them inexactly (AMD's OpenGL and Vulkan each in their own way).
        const float most = fminf(reach * 1.2f, reach * 0.55f + height);
        // (level or up: as far as that)
        ahead = fy < 0.0f && height * flat < most * -fy ? height * flat / -fy : most;
    }
    if (flat > 0.0001f)
    {
        x += fx / flat * ahead;
        z += fz / flat * ahead;
    }
}

void snapCentre(bool fine, float &x, float &z)
{
    const float snap = fine ? kFineSnap : kGridCell;
    x = floorf(x / snap) * snap;
    z = floorf(z / snap) * snap;
}

namespace
{
struct Corner
{
    float x, z;
};

// The skirts' quads round (0, 0), four corners each: two rings of
// kSkirtSides, from the grid's square edge to a circle kSkirtMiddle out, and
// on to kHorizon. A circle, for a level horizon: a square's corners, further
// out, end higher in the picture than its sides. Two rings, for one quad from
// the grid to the horizon is so long that the depth across it is rounded (in
// OpenGL on llvmpipe the shallows seen through it came out in another colour).
std::vector<Corner> skirts()
{
    const float reach = gridReach();
    const int side = kSkirtSides / 4;
    // (the i-th point round the grid's edge, from the corner (-x, -z))
    auto edge = [&](int i) {
        const float along = -reach + 2.0f * reach * static_cast<float>(i % side) / side;
        switch ((i / side) % 4)
        {
        case 0:
            return Corner{along, -reach};
        case 1:
            return Corner{reach, along};
        case 2:
            return Corner{-along, reach};
        default:
            return Corner{-reach, -along};
        }
    };
    auto out = [&](int i, float radius) {
        const Corner c = edge(i);
        const float scale = radius / sqrtf(c.x * c.x + c.z * c.z);
        return Corner{c.x * scale, c.z * scale};
    };
    std::vector<Corner> corners;
    corners.reserve(static_cast<size_t>(kSkirtSides) * 8);
    for (int ring = 0; ring < 2; ++ring)
        for (int i = 0; i < kSkirtSides; ++i)
        {
            const float from = kSkirtMiddle, to = ring == 0 ? kSkirtMiddle : kHorizon;
            corners.push_back(ring == 0 ? edge(i) : out(i, from));
            corners.push_back(ring == 0 ? edge(i + 1) : out(i + 1, from));
            corners.push_back(out(i + 1, to));
            corners.push_back(out(i, to));
        }
    return corners;
}
} // namespace

std::vector<float> surfaceQuads(float waterLevel)
{
    const float reach = gridReach();
    const float y = waterLevel;
    std::vector<float> quads;
    quads.reserve((static_cast<size_t>(kGridCells) * kGridCells + kSkirtSides * 2) * 12);
    auto corner = [&](float x, float z) {
        quads.push_back(x);
        quads.push_back(y);
        quads.push_back(z);
    };
    for (int i = 0; i < kGridCells; ++i)
        for (int k = 0; k < kGridCells; ++k)
        {
            const float x0 = -reach + kGridCell * static_cast<float>(i);
            const float z0 = -reach + kGridCell * static_cast<float>(k);
            corner(x0, z0);
            corner(x0, z0 + kGridCell);
            corner(x0 + kGridCell, z0 + kGridCell);
            corner(x0 + kGridCell, z0);
        }
    for (const Corner &c : skirts())
        corner(c.x, c.z);
    return quads;
}

FineSurface fineSurface(float waterLevel)
{
    const float reach = gridReach();
    const float y = waterLevel;
    const float a = kFineLinear;
    const int n = kFineCells;
    auto along = [&](int i) {
        const float s = static_cast<float>(i) / static_cast<float>(n) * 2.0f - 1.0f;
        return reach * (a * s + (1.0f - a) * s * s * s);
    };
    auto width = [&](int i) {
        const float s = static_cast<float>(i) / static_cast<float>(n) * 2.0f - 1.0f;
        return reach * (a + 3.0f * (1.0f - a) * s * s) * 2.0f / static_cast<float>(n);
    };
    std::vector<float> at(static_cast<size_t>(n) + 1), cell(static_cast<size_t>(n) + 1);
    for (int i = 0; i <= n; ++i)
    {
        at[static_cast<size_t>(i)] = along(i);
        cell[static_cast<size_t>(i)] = width(i);
    }
    FineSurface surface;
    surface.rows = n;
    surface.rowVertices = 2 * (n + 1);
    surface.quads = kSkirtSides * 2;
    std::vector<float> &v = surface.vertices;
    v.reserve((static_cast<size_t>(n) * static_cast<size_t>(surface.rowVertices) +
               static_cast<size_t>(surface.quads) * 4) *
              4);
    auto vertex = [&](float x, float z, float s) {
        v.push_back(x);
        v.push_back(y);
        v.push_back(z);
        v.push_back(s);
    };
    for (int k = 0; k < n; ++k)
        for (int i = 0; i <= n; ++i)
        {
            const size_t ui = static_cast<size_t>(i), uk = static_cast<size_t>(k);
            vertex(at[ui], at[uk + 1], fmaxf(cell[ui], cell[uk + 1]));
            vertex(at[ui], at[uk], fmaxf(cell[ui], cell[uk]));
        }
    for (const Corner &c : skirts())
        vertex(c.x, c.z, cell[0]);
    return surface;
}

std::vector<float> coastField(const CoastArea &area)
{
    const int size = area.size;
    const float span = area.span;
    float (*const inland)(float, float) = area.inland ? area.inland : WorldShape::inland;
    std::vector<float> data(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u, 0.0f);
    for (int z = 0; z < size; ++z)
    {
        const float wz =
            area.z + ((static_cast<float>(z) + 0.5f) / static_cast<float>(size) - 0.5f) * span;
        for (int x = 0; x < size; ++x)
        {
            const float wx =
                area.x + ((static_cast<float>(x) + 0.5f) / static_cast<float>(size) - 0.5f) * span;
            const size_t idx =
                (static_cast<size_t>(z) * static_cast<size_t>(size) + static_cast<size_t>(x)) * 4u;
            data[idx] = -inland(wx, wz);
            data[idx + 3u] = 1.0f;
        }
    }
    // Green: how much the shore faces open water, from the farthest offshore
    // point within about 40 units. A beach facing the sea has open water 40
    // units out (1); a narrow channel or a closed bay only shore all round
    // (0), so no rollers break there.
    const int reach = 8; // texels, 5 units each
    for (int z = 0; z < size; ++z)
        for (int x = 0; x < size; ++x)
        {
            // (what that comes to where the shore is far off, without looking)
            const float here =
                data[(static_cast<size_t>(z) * static_cast<size_t>(size) + static_cast<size_t>(x)) *
                     4u];
            if (here >= 26.0f || here < -120.0f)
            {
                data[(static_cast<size_t>(z) * static_cast<size_t>(size) + static_cast<size_t>(x)) *
                         4u +
                     1u] = here > 0.0f ? 1.0f : 0.0f;
                continue;
            }
            float farthest = -1e9f;
            for (int dz = -reach; dz <= reach; ++dz)
                for (int dx = -reach; dx <= reach; ++dx)
                {
                    const int sx = x + dx, sz = z + dz;
                    if (dx * dx + dz * dz > reach * reach || sx < 0 || sz < 0 || sx >= size ||
                        sz >= size)
                        continue;
                    const size_t at = (static_cast<size_t>(sz) * static_cast<size_t>(size) +
                                       static_cast<size_t>(sx)) *
                                      4u;
                    farthest = fmaxf(farthest, data[at]); // (<windows.h>: no std::max)
                }
            const float open = (farthest - 6.0f) / 20.0f;
            data[(static_cast<size_t>(z) * static_cast<size_t>(size) + static_cast<size_t>(x)) *
                     4u +
                 1u] = open < 0.0f ? 0.0f : (open > 1.0f ? 1.0f : open);
        }
    return data;
}

void sunColour(const SkyState &sky, float rgb[3])
{
    for (int i = 0; i < 3; ++i)
        rgb[i] = sky.sunUp ? sky.lightColor[i] : 0.0f;
}

float fogDensity(bool orthographic, float sunHeight, float rain)
{
    return orthographic ? 0.0f : SunLight::haze(sunHeight, rain);
}

void waterColours(float waterLevel, const float camera[3], const SkyState &sky, float shallow[3],
                  float deep[3])
{
    // The water around the camera: turquoise towards the surface and deep
    // blue below by day, a little darker the deeper the camera is, nearly
    // black at night.
    const float depth = fmaxf(waterLevel - camera[1], 0.0f);
    // (a deeper turquoise: the paler one made the water milky; a little
    // greener than a pool's clear blue)
    const float shallowDay[3] = {0.016f, 0.130f, 0.215f};
    const float deepDay[3] = {0.003f, 0.036f, 0.135f};
    const float absorb[3] = {0.020f, 0.0070f, 0.0045f};
    const float light = (0.06f + 0.94f * sky.day) * (1.0f - 0.35f * sky.overcast);
    // Near sunrise and sunset the water takes on the colour of the light
    // coming into it: a greener, golden turquoise instead of the noon blue.
    // Only while the sun is the light, faded in with it: at the moment the
    // light passes from the sun to the moon it is black for an instant, and
    // the water went half as bright and then jumped to blue.
    const float *c = sky.lightColor;
    const float lum = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    // (from a little above sky.sunUp's -0.035, where what is left of the
    // sun's light is a tiny fraction of noon's, so the tint starts from
    // none at all)
    const float tinted = sky.sunDir[1] > -0.02f && lum > 1e-3f ? 1.0f : 0.0f;
    const float rise = fminf(fmaxf((sky.sunDir[1] + 0.02f) / 0.05f, 0.0f), 1.0f);
    const float tint = 0.5f * sky.dusk * tinted * rise * rise * (3.0f - 2.0f * rise);
    for (int i = 0; i < 3; ++i)
    {
        const float hue = 1.0f + (tinted > 0.0f ? c[i] / lum - 1.0f : 0.0f) * tint;
        const float fade = light * hue * expf(-absorb[i] * depth * 0.5f);
        shallow[i] = shallowDay[i] * fade;
        deep[i] = deepDay[i] * fade;
    }
}

namespace
{
// 1 round sunrise and sunset with the sun's square up in a clear sky; 0 by
// day, once the square (half height 0.035, as in SunLight.cpp) is under
// the horizon, and in the rain
float lowSunGlare(const SkyState &sky)
{
    const float t = fminf(fmaxf((sky.sunDir[1] + 0.035f) / 0.07f, 0.0f), 1.0f);
    return sky.dusk * t * t * (3.0f - 2.0f * t) * (1.0f - sky.overcast);
}
} // namespace

float exposure(const SkyState &sky, bool underwater, const float view[16])
{
    // a little brighter at night, as eyes adjust to the moonlight
    // (under water brighter by day only: at night the boost on top made
    // the sea bed glow as if lit) (and only a little: a quarter brighter,
    // the sand and the water round it washed out to a milky pale
    // turquoise)
    // (and above it darker round sunrise and sunset, as a camera stopped
    // down for the low sun: the whole picture was a pale, milky peach, the
    // sea as light as the sky, where a sunset is deep orange over a dark
    // sea with one bright road of light on it) (only while the sun's square
    // shows, fading out as it sinks, and not under rain clouds: the
    // twilight after it, and a grey evening, have no low sun to stop down
    // for, and went dark too soon)
    // (and twice as far looking into the sun, as a camera metering on it:
    // the user's sunset reference is a dark red sky and a dark sea round
    // one blazing glow; the whole picture that dark looking away from the
    // sun was a muddy brown) (the view looks along -z: view[2], [6], [10]
    // are the third row, the camera's back)
    const float facing =
        -(view[2] * sky.sunDir[0] + view[6] * sky.sunDir[1] + view[10] * sky.sunDir[2]);
    const float f = fminf(fmaxf((facing - 0.55f) / 0.37f, 0.0f), 1.0f);
    const float intoSun = f * f * (3.0f - 2.0f * f);
    const float lowSun = underwater ? 1.0f : 1.0f - (0.4f + 0.4f * intoSun) * lowSunGlare(sky);
    return (underwater ? 1.0f + 0.08f * sky.day : 1.0f) * (1.0f + 0.35f * (1.0f - sky.day)) *
           lowSun * (0.58f + 0.42f * sky.awakening);
}

float vibrance(const SkyState &sky, bool underwater)
{
    // (round sunrise and sunset the colours a third deeper: the golden
    // hour's orange and rose, not a pastel) (the afterglow too, but not a
    // grey rain sky)
    return underwater
               ? 1.18f
               : (1.0f + 0.3f * sky.dusk * (1.0f - sky.overcast)) * (0.22f + 0.78f * sky.awakening);
}

ShaftMap shaftMap(const float lightDir[3], const float camera[3], float waterLevel)
{
    ShaftMap map;
    // as refractedLightDir() in UnderwaterOptics.h
    const float *l = lightDir;
    const float inv = 1.0f / fmaxf(sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]), 1e-6f);
    const float hx = l[0] * inv * 0.75f;
    const float hz = l[2] * inv * 0.75f;
    const float vy = sqrtf(fmaxf(1.0f - hx * hx - hz * hz, 0.16f));
    const float depth = fmaxf(waterLevel - camera[1], 0.0f) + 15.0f;
    const float texel = kShaftMapSize / static_cast<float>(kShaftTexels);
    map.centre[0] = floorf((camera[0] + hx / vy * depth) / texel) * texel;
    map.centre[1] = floorf((camera[2] + hz / vy * depth) / texel) * texel;
    return map;
}

namespace
{
// A number 0..1 from an integer (a multiplicative hash, the same one on
// every machine).
float seedOf(unsigned int i)
{
    unsigned int h = i * 2654435761u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return static_cast<float>(h % 10000u) / 10000.0f;
}
} // namespace

std::vector<float> specks()
{
    std::vector<float> seeds;
    seeds.reserve(3 * kSpecks);
    for (int i = 0; i < kSpecks; ++i)
        for (int k = 0; k < 3; ++k)
            seeds.push_back(seedOf(static_cast<unsigned int>(i * 3 + k)));
    return seeds;
}

std::vector<float> bubbles(const std::vector<float> &sources)
{
    // (each source's first bubble, then each one's second, ...: the first
    // of them, as many as Particles draws, rise from every source; drawn
    // added up, their order changes nothing else)
    std::vector<float> out;
    for (int i = 0; i < kBubblesPerSource; ++i)
        for (size_t s = 0; s + 2 < sources.size(); s += 3)
        {
            const float seed =
                static_cast<float>((s / 3) * kBubblesPerSource + static_cast<size_t>(i)) * 0.137f;
            out.insert(out.end(),
                       {sources[s], sources[s + 1], sources[s + 2], seed - floorf(seed)});
        }
    return out;
}

void particleColours(float day, float specks[3], float bubbles[3])
{
    const float light = 0.1f + 0.9f * day;
    specks[0] = 0.06f * light;
    specks[1] = 0.11f * light;
    specks[2] = 0.12f * light;
    bubbles[0] = 0.25f * light + 0.03f;
    bubbles[1] = 0.42f * light + 0.05f;
    bubbles[2] = 0.5f * light + 0.06f;
}

float pointScale(const float projection[16], int height)
{
    return projection[5] * 0.5f * static_cast<float>(height);
}

namespace
{
float smooth01(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}
} // namespace

bool murkWanted(const SkyState &sky, bool underwater)
{
    return !underwater && sky.night > 0.0f;
}

void worldHeightRow(const float view[16], float row[4])
{
    float invView[16];
    if (!invert(view, invView))
        identity(invView);
    row[0] = invView[1];
    row[1] = invView[5];
    row[2] = invView[9];
    row[3] = invView[13];
}

GodRays godRays(const SkyState &sky, const float projection[16], const float view[16],
                bool underwater, int width, int height)
{
    GodRays rays;
    rays.aspect = static_cast<float>(width) / static_cast<float>(height);
    // where the sun's direction (a point at infinity, w 0) lands in clip space
    float viewProj[16];
    multiply(projection, view, viewProj);
    const float d[4] = {sky.sunDir[0], sky.sunDir[1], sky.sunDir[2], 0.0f};
    float clip[4];
    for (int r = 0; r < 4; ++r)
        clip[r] = viewProj[r] * d[0] + viewProj[4 + r] * d[1] + viewProj[8 + r] * d[2] +
                  viewProj[12 + r] * d[3];
    if (!(clip[3] > 0.0f && sky.sunUp && !underwater))
        return rays;
    const float u = clip[0] / clip[3] * 0.5f + 0.5f;
    const float v = clip[1] / clip[3] * 0.5f + 0.5f;
    const float off = fmaxf(fabsf(u - 0.5f), fabsf(v - 0.5f));
    const float visible = 1.0f - smooth01(0.6f, 1.2f, off);
    if (!(visible > 0.0f))
        return rays;
    rays.drawn = true;
    rays.sunUv[0] = u;
    rays.sunUv[1] = v;
    // (soft shafts through the trees by day too, not only at dusk, as in
    // the user's reference pictures)
    const float strength = 0.85f * visible * (0.65f + 0.5f * sky.dusk);
    for (int i = 0; i < 3; ++i)
        rays.colour[i] = sky.lightColor[i] * strength;
    return rays;
}

bool wetWanted(float wetness, bool underwater, bool orthographic)
{
    return wetness > 0.01f && !underwater && !orthographic;
}

bool materialsTraced(const LightingFrame &frame, bool underwater)
{
    return frame.materials != nullptr &&
           frame.materialReflections == static_cast<int>(Materials::Reflections::Screen) &&
           !underwater && !frame.orthographic;
}

std::vector<float> rainSeeds()
{
    std::vector<float> vertices;
    vertices.reserve(static_cast<size_t>(kRainStreaks) * 8);
    for (int i = 0; i < kRainStreaks; ++i)
    {
        float seed[3];
        for (int k = 0; k < 3; ++k)
            seed[k] = seedOf(static_cast<unsigned int>(i * 3 + k + 7919));
        for (float end : {0.0f, 1.0f})
            vertices.insert(vertices.end(), {seed[0], seed[1], seed[2], end});
    }
    return vertices;
}

int rainStreaks(float rain)
{
    // (never more than the streaks made, nor fewer than none; NaN: none)
    const float share = rain > 0.0f ? (rain < 1.0f ? rain : 1.0f) : 0.0f;
    return static_cast<int>(static_cast<float>(kRainStreaks) * share);
}

void rainColour(float day, float colour[3])
{
    const float light = 0.03f + 0.10f * day;
    colour[0] = light;
    colour[1] = light * 1.05f;
    colour[2] = light * 1.15f;
}

bool rainWanted(float rain, bool underwater, bool orthographic)
{
    return rain > 0.01f && !underwater && !orthographic;
}
} // namespace SeaPlan
