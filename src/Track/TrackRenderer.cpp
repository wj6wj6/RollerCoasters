/************************************************************************
     File:        TrackRenderer.cpp

     Comment:     Blocky pixel-art rails, tie plates and sleepers. See
                  TrackRenderer.H.
*************************************************************************/

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX // keep std::min / std::max usable
#endif
#include <windows.h>
#endif
#include <glad/glad.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <math.h>

#include "TrackRenderer.H"
#include "EditOverlay.h"
#include "Materials.h"
#include "RailNetwork.h"
#include "TourShow.h"
#include "GrandTour.h"
#include "TexturePack.h"

namespace
{

// A track across, in world units: across from its middle and up from the line
// it is laid along. A rail has a head the wheels run on, a thin web and a wide
// foot, as a real one.
struct Section
{
    float gauge;                       // from the centre line to each rail
    float railTop, headBottom;         // the head
    float footTop, railBottom;         // the foot, on a tie plate on the sleeper
    float headHalf, webHalf, footHalf; // each across the rail
    float plateHalfWidth;              // tie plates: across the rail
    float plateHalfDepth;              // and along it
    float spikeHalf;                   // a spike's square head beside the foot
    float sleeperHalfLength, sleeperHalfDepth;
    float sleeperBottom, sleeperTop; // the tie plates and rails sit on it
    float spacing;                   // target centre-to-centre spacing along the track
};
// The minecarts' (a loop, about 100 units across at first): as a block game's
// rails sit inside its carts' width, they are a little wider than the rails'
// outer edges, and the rails stay just below their bottoms.
const Section kLight = {1.1f,  0.46f, 0.34f, 0.21f, 0.15f, 0.13f,  0.05f, 0.19f,
                        0.27f, 0.32f, 0.05f, 1.85f, 0.45f, -0.18f, 0.12f, 1.5f};
// The grand train's (a track with two ends): wide and heavy, in ballast.
using Bed = RailNetwork::Bed;
const Section kHeavy = {Bed::kGauge, Bed::kRailTop, 0.52f,
                        0.28f,       0.17f,         0.17f,
                        0.065f,      0.30f,         0.44f,
                        0.36f,       0.07f,         Bed::kSleeperHalf,
                        0.50f,       -0.40f,        Bed::kSleeperTop,
                        2.0f};

const Section &sectionOf(const CTrack &track)
{
    return track.open ? kHeavy : kLight;
}

const int kArcSamplesPerSegment =
    TrackMesh::kUniformSamplesPerSegment; // density of the arc-length table

// Pixel-art texture setup: 16x16 texels, about 4 texels per world unit.
const int kTextureSize = 16;
const float kTexelsPerUnit = 4.0f;

Pnt3f subtract(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

float length(const Pnt3f &v)
{
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

// Small integer hash so the textures look hand-dithered but stay identical every run.
unsigned int hash2(int x, int y, unsigned int seed)
{
    unsigned int h = seed;
    h ^= static_cast<unsigned int>(x) * 0x27d4eb2du;
    h = (h ^ (h >> 15)) * 0x85ebca6bu;
    h ^= static_cast<unsigned int>(y) * 0x165667b1u;
    h = (h ^ (h >> 13)) * 0xc2b2ae35u;
    return h ^ (h >> 16);
}

unsigned char clampByte(int value)
{
    return static_cast<unsigned char>(std::min(255, std::max(0, value)));
}

void setTexel(std::vector<unsigned char> &pixels, int x, int y, int r, int g, int b, int noise)
{
    const size_t index = (static_cast<size_t>(y) * kTextureSize + static_cast<size_t>(x)) * 4;
    pixels[index + 0] = clampByte(r + noise);
    pixels[index + 1] = clampByte(g + noise);
    pixels[index + 2] = clampByte(b + noise);
    pixels[index + 3] = 255;
}

// Weathered sleepers. Keep the warm highlights sparse so the grain
// still reads as brown in full sun. Each sleeper uses one four-row band.
std::vector<unsigned char> makeWoodPixels()
{
    std::vector<unsigned char> pixels(static_cast<size_t>(kTextureSize) * kTextureSize * 4);
    for (int y = 0; y < kTextureSize; ++y)
    {
        const int row = y % 4;
        for (int x = 0; x < kTextureSize; ++x)
        {
            const unsigned int h = hash2(x, y, 7u);
            const int noise = static_cast<int>(h % 7) - 3;
            if (row == 0 || x == 0 || x == kTextureSize - 1)
                setTexel(pixels, x, y, 81, 61, 36, noise);
            else if (row == 3 || (x + y * 5) % 7 == 0 || h % 11 == 0)
                setTexel(pixels, x, y, 103, 80, 44, noise);
            else if (h % 8 == 0)
                setTexel(pixels, x, y, 150, 116, 65, noise);
            else
                setTexel(pixels, x, y, 126, 98, 55, noise);
        }
    }
    return pixels;
}

// Crushed stone: lighter lumps, each a few texels, in the dark between them.
std::vector<unsigned char> makeGravelPixels()
{
    std::vector<unsigned char> pixels(static_cast<size_t>(kTextureSize) * kTextureSize * 4);
    for (int y = 0; y < kTextureSize; ++y)
        for (int x = 0; x < kTextureSize; ++x)
        {
            // (each stone two by two, every other row of them half a stone on)
            const int row = y / 2, column = ((x + row % 2) % kTextureSize) / 2;
            const unsigned int stone = hash2(column, row, 11u), h = hash2(x, y, 13u);
            int grey = 92 + static_cast<int>(stone % 5) * 13;
            if (y % 2 == 1) // (its lower edge in shade)
                grey -= 15;
            if (h % 7 == 0)
                grey = 66;
            const int noise = static_cast<int>(h % 9) - 4;
            const int warm = stone % 4 == 0 ? 9 : 0; // some of it brown
            setTexel(pixels, x, y, grey + warm, grey, grey - 4 - warm, noise);
        }
    return pixels;
}

// Neutral grey running surface with darker sides. Leave glints to the lighting.
std::vector<unsigned char> makeIronPixels()
{
    std::vector<unsigned char> pixels(static_cast<size_t>(kTextureSize) * kTextureSize * 4);
    for (int y = 0; y < kTextureSize; ++y)
    {
        const bool worn = y >= 5 && y < 11;
        for (int x = 0; x < kTextureSize; ++x)
        {
            const unsigned int h = hash2(x, y, 3u);
            int grey = worn ? 156 : 104;
            if (h % 9 == 0)
                grey = worn ? 171 : 92;
            if (x == 0)
                grey = 72;
            setTexel(pixels, x, y, grey, grey, grey, static_cast<int>(h % 5) - 2);
        }
    }
    return pixels;
}

// Upload an RGBA texture with box-filtered mip levels. Magnification stays nearest,
// so the texels look like crisp blocks up close and do not shimmer far away.
unsigned int uploadPixelTexture(std::vector<unsigned char> pixels)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    // square, a power of two on a side (a texture pack's may be larger)
    int size = 1;
    while (static_cast<size_t>(size) * static_cast<size_t>(size) * 4 < pixels.size())
        size *= 2;
    int level = 0;
    while (true)
    {
        glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     pixels.data());
        if (size == 1)
            break;
        const int half = size / 2;
        const size_t source = static_cast<size_t>(size);
        const size_t target = static_cast<size_t>(half);
        std::vector<unsigned char> smaller(target * target * 4);
        for (size_t y = 0; y < target; ++y)
            for (size_t x = 0; x < target; ++x)
                for (size_t c = 0; c < 4; ++c)
                {
                    const int sum = pixels[((2 * y) * source + 2 * x) * 4 + c] +
                                    pixels[((2 * y) * source + 2 * x + 1) * 4 + c] +
                                    pixels[((2 * y + 1) * source + 2 * x) * 4 + c] +
                                    pixels[((2 * y + 1) * source + 2 * x + 1) * 4 + c];
                    smaller[(y * target + x) * 4 + c] = static_cast<unsigned char>(sum / 4);
                }
        pixels.swap(smaller);
        size = half;
        ++level;
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    return texture;
}

// Where a sleeper or rail vertex goes: the frame along the track.
struct Frame
{
    Pnt3f position;
    Pnt3f side;
    Pnt3f up;
    Pnt3f forward;
};

TrackVertex makeVertex(const Pnt3f &position, const Pnt3f &normal, float s, float t)
{
    TrackVertex v;
    v.position[0] = position.x;
    v.position[1] = position.y;
    v.position[2] = position.z;
    v.normal[0] = normal.x;
    v.normal[1] = normal.y;
    v.normal[2] = normal.z;
    v.texCoord[0] = s;
    v.texCoord[1] = t;
    return v;
}

// Axis-aligned box in the sleeper's local frame (x = side, y = up, z = forward),
// put into the world with the frame. s0..s1 / t0..t1 pick the part of the wood
// texture shown on the large faces. Six quads, in the order they were once
// drawn one by one.
void appendSleeperBox(std::vector<TrackVertex> &out, const Section &section, const Frame &f,
                      float s0, float s1, float t0, float t1, float tHeight)
{
    const float x0 = -section.sleeperHalfLength, x1 = section.sleeperHalfLength;
    const float y0 = section.sleeperBottom, y1 = section.sleeperTop;
    const float z0 = -section.sleeperHalfDepth, z1 = section.sleeperHalfDepth;
    const float sEnd = (z1 - z0) * kTexelsPerUnit / kTextureSize;

    Pnt3f normal;
    auto setNormal = [&](float x, float y, float z) {
        normal = f.side * x + f.up * y + f.forward * z;
    };
    auto add = [&](float s, float t, float x, float y, float z) {
        out.push_back(makeVertex(f.position + f.side * x + f.up * y + f.forward * z, normal, s, t));
    };
    // top
    setNormal(0, 1, 0);
    add(s0, t0, x0, y1, z0);
    add(s0, t1, x0, y1, z1);
    add(s1, t1, x1, y1, z1);
    add(s1, t0, x1, y1, z0);
    // bottom
    setNormal(0, -1, 0);
    add(s0, t0, x0, y0, z0);
    add(s1, t0, x1, y0, z0);
    add(s1, t1, x1, y0, z1);
    add(s0, t1, x0, y0, z1);
    // front (+z) and back (-z): the side grain
    setNormal(0, 0, 1);
    add(s0, t1, x0, y0, z1);
    add(s1, t1, x1, y0, z1);
    add(s1, t1 - tHeight, x1, y1, z1);
    add(s0, t1 - tHeight, x0, y1, z1);
    setNormal(0, 0, -1);
    add(s1, t0 + tHeight, x1, y0, z0);
    add(s0, t0 + tHeight, x0, y0, z0);
    add(s0, t0, x0, y1, z0);
    add(s1, t0, x1, y1, z0);
    // ends: dark end grain column
    setNormal(1, 0, 0);
    add(0, t0, x1, y0, z1);
    add(sEnd, t0, x1, y0, z0);
    add(sEnd, t0 + tHeight, x1, y1, z0);
    add(0, t0 + tHeight, x1, y1, z1);
    setNormal(-1, 0, 0);
    add(0, t0, x0, y0, z0);
    add(sEnd, t0, x0, y0, z1);
    add(sEnd, t0 + tHeight, x0, y1, z1);
    add(0, t0 + tHeight, x0, y1, z0);
}

// A box from lo to hi in the sleeper's local frame (x = side, y = up,
// z = forward), every face showing the texture's band t0..t1 across it and
// s0..s1 along: the tie plates and spikes, in iron.
void appendIronBox(std::vector<TrackVertex> &out, const Frame &f, const float lo[3],
                   const float hi[3], float t0, float t1)
{
    Pnt3f normal;
    auto setNormal = [&](float x, float y, float z) {
        normal = f.side * x + f.up * y + f.forward * z;
    };
    auto add = [&](float s, float t, float x, float y, float z) {
        out.push_back(makeVertex(f.position + f.side * x + f.up * y + f.forward * z, normal, s, t));
    };
    const float x0 = lo[0], y0 = lo[1], z0 = lo[2], x1 = hi[0], y1 = hi[1], z1 = hi[2];
    const float s1 = (z1 - z0) * kTexelsPerUnit / kTextureSize;
    setNormal(0, 1, 0);
    add(0, t0, x0, y1, z0);
    add(s1, t0, x0, y1, z1);
    add(s1, t1, x1, y1, z1);
    add(0, t1, x1, y1, z0);
    setNormal(0, -1, 0);
    add(0, t0, x0, y0, z0);
    add(0, t1, x1, y0, z0);
    add(s1, t1, x1, y0, z1);
    add(s1, t0, x0, y0, z1);
    setNormal(0, 0, 1);
    add(0, t0, x0, y0, z1);
    add(0, t1, x1, y0, z1);
    add(s1, t1, x1, y1, z1);
    add(s1, t0, x0, y1, z1);
    setNormal(0, 0, -1);
    add(0, t1, x1, y0, z0);
    add(0, t0, x0, y0, z0);
    add(s1, t0, x0, y1, z0);
    add(s1, t1, x1, y1, z0);
    setNormal(1, 0, 0);
    add(0, t0, x1, y0, z1);
    add(s1, t0, x1, y0, z0);
    add(s1, t1, x1, y1, z0);
    add(0, t1, x1, y1, z1);
    setNormal(-1, 0, 0);
    add(0, t0, x0, y0, z0);
    add(s1, t0, x0, y0, z1);
    add(s1, t1, x0, y1, z1);
    add(0, t1, x0, y1, z0);
}

// The texture's dull grey edge band, for the iron that is not worn bright.
const float kDullT0 = 0.0f, kDullT1 = 0.28f;

struct RailFrame
{
    Pnt3f position;
    Pnt3f side;
    Pnt3f up;
    float s; // texture coordinate along the rail
};

// One face of what the heavy track lies in, swept along it: its two edges in
// the section (clockwise round it, seen along the track).
struct BedFace
{
    float x0, y0, x1, y1;
};
// The timber deck: its two edges and sides, and its underside.
const BedFace kDeckFaces[] = {
    {Bed::kBallastFootHalf, Bed::kBallastFoot, Bed::kDeckHalf, Bed::kBallastFoot},
    {Bed::kDeckHalf, Bed::kBallastFoot, Bed::kDeckHalf, Bed::kDeckBottom},
    {Bed::kDeckHalf, Bed::kDeckBottom, -Bed::kDeckHalf, Bed::kDeckBottom},
    {-Bed::kDeckHalf, Bed::kDeckBottom, -Bed::kDeckHalf, Bed::kBallastFoot},
    {-Bed::kDeckHalf, Bed::kBallastFoot, -Bed::kBallastFootHalf, Bed::kBallastFoot},
};
// The ballast on it: a slope, the top, a slope.
const BedFace kBallastFaces[] = {
    {-Bed::kBallastFootHalf, Bed::kBallastFoot, -Bed::kBallastTopHalf, Bed::kBallastTop},
    {-Bed::kBallastTopHalf, Bed::kBallastTop, Bed::kBallastTopHalf, Bed::kBallastTop},
    {Bed::kBallastTopHalf, Bed::kBallastTop, Bed::kBallastFootHalf, Bed::kBallastFoot},
};

void appendBed(std::vector<TrackVertex> &out, const std::vector<RailFrame> &frames,
               const BedFace *faces, int count)
{
    float t = 0.0f; // on across the section, so that the texture goes round it
    for (int k = 0; k < count; ++k)
    {
        const BedFace &face = faces[k];
        const float dx = face.x1 - face.x0, dy = face.y1 - face.y0;
        const float wide = sqrtf(dx * dx + dy * dy);
        const float t1 = t + wide * kTexelsPerUnit / kTextureSize;
        const auto corner = [&](const RailFrame &f, float x, float y, float at) {
            const Pnt3f normal = f.side * (-dy / wide) + f.up * (dx / wide);
            out.push_back(makeVertex(f.position + f.side * x + f.up * y, normal, f.s, at));
        };
        for (size_t i = 0; i + 1 < frames.size(); ++i)
        {
            const RailFrame &a = frames[i], &b = frames[i + 1];
            corner(a, face.x0, face.y0, t);
            corner(b, face.x0, face.y0, t);
            corner(b, face.x1, face.y1, t1);
            corner(a, face.x1, face.y1, t1);
        }
        t = t1;
    }
}

// Where the rails end: the section's outline, from the narrower edge above to
// the wider one below, across the track.
void appendEnd(std::vector<TrackVertex> &out, const RailFrame &f, float along, float topHalf,
               float top, float bottomHalf, float bottom)
{
    const Pnt3f normal = f.side * f.up * along; // (side x up: on along the track)
    const auto corner = [&](float x, float y) {
        out.push_back(makeVertex(f.position + f.side * x + f.up * y, normal,
                                 x * kTexelsPerUnit / kTextureSize,
                                 y * kTexelsPerUnit / kTextureSize));
    };
    corner(-bottomHalf * along, bottom);
    corner(bottomHalf * along, bottom);
    corner(topHalf * along, top);
    corner(-topHalf * along, top);
}

} // namespace

//************************************************************************
//
// * Frame helpers
//========================================================================
void makeTrackFrame(const Pnt3f &forwardInput, Pnt3f &side, Pnt3f &up)
{
    Pnt3f forward = forwardInput;
    forward.normalize();

    side.x = forward.z;
    side.y = 0.0f;
    side.z = -forward.x;
    float sideLength = length(side);
    if (sideLength < 0.0001f)
    {
        side.x = -forward.y;
        side.y = forward.x;
        side.z = 0.0f;
        sideLength = length(side);
    }
    if (sideLength > 0.0001f)
    {
        side.x /= sideLength;
        side.y /= sideLength;
        side.z /= sideLength;
    }

    up.x = forward.y * side.z - forward.z * side.y;
    up.y = forward.z * side.x - forward.x * side.z;
    up.z = forward.x * side.y - forward.y * side.x;
    up.normalize();
}

//************************************************************************
//
// * Arc-length table
//========================================================================
void TrackArcTable::build(const CTrack &track, TrackSplineType splineType, int samplesPerSegment)
{
    // Kept dense and even in u whatever the rails use: looking up a distance
    // interpolates u linearly between two entries, which needs short ones.
    m_samples = sampleTrackUniform(track, splineType, samplesPerSegment);
}

float TrackArcTable::totalLength() const
{
    return m_samples.empty() ? 0.0f : m_samples.back().distance;
}

float TrackArcTable::parameterAtDistance(float distance) const
{
    const float total = totalLength();
    if (m_samples.size() < 2 || total <= 0.0f)
        return 0.0f;

    distance -= floorf(distance / total) * total;

    // First sample whose distance is past the target; interpolate from the one before it.
    auto next =
        std::upper_bound(m_samples.begin(), m_samples.end(), distance,
                         [](float d, const TrackArcSample &sample) { return d < sample.distance; });
    if (next == m_samples.begin())
        return m_samples.front().u;
    if (next == m_samples.end())
        return m_samples.back().u;
    const TrackArcSample &a = *(next - 1);
    const TrackArcSample &b = *next;
    const float span = b.distance - a.distance;
    const float t = span > 0.0f ? (distance - a.distance) / span : 0.0f;
    return a.u + (b.u - a.u) * t;
}

//************************************************************************
//
// * Mesh
//========================================================================
bool TrackMesh::update(const CTrack &track, TrackSplineType splineType, bool adaptive)
{
    bool same = m_built && splineType == m_splineType && adaptive == m_adaptive &&
                track.open == m_open && track.points.size() == m_points.size();
    for (size_t i = 0; same && i < m_points.size(); ++i)
    {
        const Pnt3f &a = track.points[i].pos, &b = m_points[i];
        same = a.x == b.x && a.y == b.y && a.z == b.z;
    }
    if (same)
        return false;

    m_built = true;
    m_splineType = splineType;
    m_adaptive = adaptive;
    m_open = track.open;
    m_points.clear();
    for (const ControlPoint &p : track.points)
        m_points.push_back(p.pos);
    build(track, splineType);
    return true;
}

void TrackMesh::build(const CTrack &track, TrackSplineType splineType)
{
    m_vertices.clear();
    m_railSamples.clear();
    m_opening = {};
    m_sleeperVertices = 0;
    m_plateVertices = 0;
    m_railStripVertices = 0;
    m_deckVertices = 0;
    m_gravelVertices = 0;
    const Section &section = sectionOf(track);
    if (track.points.size() < 4)
        return;
    m_arcTable.build(track, splineType, kArcSamplesPerSegment);
    const float total = m_arcTable.totalLength();
    if (total <= 0.0f)
        return;

    // Sleepers. Round to a whole number of them so the spacing is identical
    // all the way round, including across the seam where the loop closes.
    const int count = std::max(1, static_cast<int>(floorf(total / section.spacing + 0.5f)));
    const float spacing = total / static_cast<float>(count);
    // The rails: adaptive subdivision, or the arc-length table's even steps.
    m_railSamples = m_adaptive ? sampleTrackAdaptive(track, splineType) : m_arcTable.samples();
    bool tour = splineType == TRACK_SPLINE_BSPLINE &&
                track.points.size() == static_cast<size_t>(GrandTour::kDemoCount);
    for (int i = 0; tour && i < GrandTour::kDemoCount; ++i)
    {
        const auto &p = track.points[static_cast<size_t>(i)].pos;
        tour = p.x == GrandTour::trackPoint(i, 0) && p.y == GrandTour::trackPoint(i, 1) &&
               p.z == GrandTour::trackPoint(i, 2);
    }
    // A single straight adaptive segment can span the entire opening.
    // Give the builder a cut at least once per tie while keeping UV distance.
    if (tour && m_adaptive && !m_railSamples.empty())
    {
        std::vector<TrackArcSample> refined;
        const float first = TourShow::position(0), last = TourShow::position(6);
        for (const auto &sample : m_railSamples)
        {
            if (!refined.empty() && sample.u >= first && refined.back().u <= last)
            {
                const auto a = refined.back();
                const float length = sample.distance - a.distance;
                const int parts = static_cast<int>(ceilf(length / spacing));
                for (int j = 1; j < parts; ++j)
                {
                    const float f = static_cast<float>(j) / static_cast<float>(parts);
                    const float u = a.u + f * (sample.u - a.u);
                    refined.push_back(
                        {u, a.distance + f * length, track.evaluatePosition(u, splineType)});
                }
            }
            refined.push_back(sample);
        }
        m_railSamples.swap(refined);
    }
    const std::vector<TrackArcSample> &samples = m_railSamples;
    m_vertices.reserve(static_cast<size_t>(count) * 24 * (1 + kPlateBoxes) +
                       samples.size() * 2 * kRailStrips);

    if (tour)
        for (const auto &sample : samples)
            m_opening.rails.push_back(sample.u);
    std::vector<Frame> sleeperFrames;
    sleeperFrames.reserve(static_cast<size_t>(count));
    const float depthTexels = 2.0f * section.sleeperHalfDepth * kTexelsPerUnit;
    const float heightTexels = (section.sleeperTop - section.sleeperBottom) * kTexelsPerUnit;
    for (int i = 0; i < count; ++i)
    {
        const float u = m_arcTable.parameterAtDistance(spacing * static_cast<float>(i));
        Frame frame;
        frame.position = track.evaluatePosition(u, splineType);
        frame.forward = track.evaluateTangent(u, splineType);
        makeTrackFrame(frame.forward, frame.side, frame.up);

        // Each sleeper shows a different plank band and may be flipped end to end,
        // so neighbouring sleepers do not look copy-pasted.
        const int band = static_cast<int>(hash2(i, 0, 5u) % 4);
        const bool flip = (hash2(i, 1, 5u) & 1u) != 0;
        const float t0 = static_cast<float>(band * 4) / kTextureSize;
        const float t1 = t0 + depthTexels / kTextureSize;
        appendSleeperBox(m_vertices, section, frame, flip ? 1.0f : 0.0f, flip ? 0.0f : 1.0f, t0, t1,
                         heightTexels / kTextureSize);
        if (tour)
            m_opening.ties.push_back({u, frame.side.x, frame.side.z, frame.position.x,
                                      frame.position.y, frame.position.z});
        sleeperFrames.push_back(frame);
    }
    m_sleeperVertices = static_cast<int>(m_vertices.size());

    // On each sleeper, under each rail, an iron tie plate with a spike on
    // either side of the rail's foot.
    for (const Frame &frame : sleeperFrames)
        for (int rail = -1; rail <= 1; rail += 2)
        {
            const float c = section.gauge * static_cast<float>(rail);
            const float plateLo[3] = {c - section.plateHalfWidth, section.sleeperTop,
                                      -section.plateHalfDepth};
            const float plateHi[3] = {c + section.plateHalfWidth, section.railBottom,
                                      section.plateHalfDepth};
            appendIronBox(m_vertices, frame, plateLo, plateHi, kDullT0, kDullT1);
            for (int spike = -1; spike <= 1; spike += 2)
            {
                const float x =
                    c + static_cast<float>(spike) * (section.footHalf + section.spikeHalf);
                const float z = static_cast<float>(spike) * 0.12f; // staggered
                const float lo[3] = {x - section.spikeHalf, section.railBottom,
                                     z - section.spikeHalf};
                const float hi[3] = {x + section.spikeHalf, section.railBottom + 0.05f,
                                     z + section.spikeHalf};
                appendIronBox(m_vertices, frame, lo, hi, kDullT0, kDullT1);
            }
        }
    m_plateVertices = static_cast<int>(m_vertices.size()) - m_sleeperVertices;

    // Rails: a frame at every rail sample.
    std::vector<RailFrame> frames;
    frames.reserve(samples.size());
    for (const TrackArcSample &sample : samples)
    {
        RailFrame frame;
        frame.position = sample.position;
        makeTrackFrame(track.evaluateTangent(sample.u, splineType), frame.side, frame.up);
        frame.s = sample.distance * kTexelsPerUnit / kTextureSize;
        frames.push_back(frame);
    }

    // Each rail is its cross-section swept along the curve: one quad strip
    // per face of the head, web and foot, going round the section clockwise
    // (seen along the track). Only the head's top, where the wheels wear it,
    // shows the texture's bright polished band; the rest is dull grey.
    struct Face
    {
        float x0, y0, x1, y1; // its two edges in the section
        float normalSide, normalUp;
        float t0, t1;
    };
    const float h = section.headHalf, w = section.webHalf, f = section.footHalf;
    const float top = section.railTop, head = section.headBottom, foot = section.footTop,
                low = section.railBottom;
    const Face faces[kRailStrips / 2] = {
        {-h, top, h, top, 0, 1, 0.0f, 1.0f},           // head: top
        {h, top, h, head, 1, 0, kDullT0, kDullT1},     // right
        {h, head, w, head, 0, -1, kDullT0, kDullT1},   // under, right
        {w, head, w, foot, 1, 0, kDullT0, kDullT1},    // web: right
        {w, foot, f, foot, 0, 1, kDullT0, kDullT1},    // foot: top, right
        {f, foot, f, low, 1, 0, kDullT0, kDullT1},     // right
        {f, low, -f, low, 0, -1, kDullT0, kDullT1},    // bottom
        {-f, low, -f, foot, -1, 0, kDullT0, kDullT1},  // left
        {-f, foot, -w, foot, 0, 1, kDullT0, kDullT1},  // top, left
        {-w, foot, -w, head, -1, 0, kDullT0, kDullT1}, // web: left
        {-w, head, -h, head, 0, -1, kDullT0, kDullT1}, // head: under, left
        {-h, head, -h, top, -1, 0, kDullT0, kDullT1},  // left
    };
    for (int rail = -1; rail <= 1; rail += 2)
        for (const Face &face : faces)
            for (const RailFrame &fr : frames)
            {
                const float c = section.gauge * static_cast<float>(rail);
                const Pnt3f normal = fr.side * face.normalSide + fr.up * face.normalUp;
                m_vertices.push_back(
                    makeVertex(fr.position + fr.side * (c + face.x0) + fr.up * face.y0, normal,
                               fr.s, face.t0));
                m_vertices.push_back(
                    makeVertex(fr.position + fr.side * (c + face.x1) + fr.up * face.y1, normal,
                               fr.s, face.t1));
            }
    m_railStripVertices = static_cast<int>(frames.size()) * 2;
    if (!heavy() || frames.size() < 2)
        return;

    // What the heavy track lies in: the deck, and the ballast on it.
    const size_t beforeDeck = m_vertices.size();
    appendBed(m_vertices, frames, kDeckFaces, static_cast<int>(std::size(kDeckFaces)));
    for (const bool last : {false, true})
        appendEnd(m_vertices, last ? frames.back() : frames.front(), last ? 1.0f : -1.0f,
                  Bed::kDeckHalf, Bed::kBallastFoot, Bed::kDeckHalf, Bed::kDeckBottom);
    const size_t beforeGravel = m_vertices.size();
    appendBed(m_vertices, frames, kBallastFaces, static_cast<int>(std::size(kBallastFaces)));
    for (const bool last : {false, true})
        appendEnd(m_vertices, last ? frames.back() : frames.front(), last ? 1.0f : -1.0f,
                  Bed::kBallastTopHalf, Bed::kBallastTop, Bed::kBallastFootHalf, Bed::kBallastFoot);
    m_deckVertices = static_cast<int>(beforeGravel - beforeDeck);
    m_gravelVertices = static_cast<int>(m_vertices.size() - beforeGravel);
}

//************************************************************************
//
// * Renderer
//========================================================================
std::vector<unsigned char> trackWoodPixels()
{
    return makeWoodPixels();
}

std::vector<unsigned char> trackIronPixels()
{
    return makeIronPixels();
}

std::vector<unsigned char> trackGravelPixels()
{
    return makeGravelPixels();
}

void trackPictures(const TexturePack::Pack *pack, std::vector<unsigned char> &wood,
                   std::vector<unsigned char> &iron)
{
    if (pack && pack->railPictures(wood, iron))
        return;
    using Use = TexturePack::Pack::Use;
    if (!pack ||
        !pack->standIn("spruce_planks|planks_spruce|oak_planks|planks_oak", Use::SOLID, wood))
        wood = makeWoodPixels();
    if (!pack || !pack->standIn("iron_block", Use::SOLID, iron))
        iron = makeIronPixels();
}

std::vector<TrackOpening::Range> TrackOpening::ranges(float show) const
{
    if (!(show >= 0 && show < 6) || ties.empty() || rails.size() < 2)
        return {};
    const auto at = [&](float u) {
        return static_cast<int>(
            std::lower_bound(ties.begin(), ties.end(), u,
                             [](const Tie &tie, float target) { return tie.u < target; }) -
            ties.begin());
    };
    // Measure the lead in evenly spaced sleepers. Keep a solid runway
    // under the engine and hand back to the static track before the orchard.
    const int count = static_cast<int>(ties.size());
    const int end = at(TourShow::position(6));
    const float trainU = TourShow::position(show);
    const int next = at(trainU);
    if (next <= 0 || next >= count || next + 7 > end || end >= count)
        return {};
    const float step = ties[next].u - ties[next - 1].u;
    if (!(step > 0))
        return {};
    const float train = static_cast<float>(next - 1) + (trainU - ties[next - 1].u) / step;
    const int fixed = static_cast<int>(train) + 8;
    if (fixed >= end)
        return {};
    // Position, timing and yaw belong to a sleeper, never to a frame.
    // Keep its hardware attached even when seeking backwards through the build.
    const auto sample = [](int i, int channel) {
        return static_cast<float>(hash2(i, channel, 73u) & 65535u) / 65535.f;
    };
    const int flyingEnd = std::min(end, fixed + 22);
    std::vector<Range> out;
    out.reserve(208);
    for (bool iron : {false, true})
    {
        const int size = iron ? 24 * TrackMesh::kPlateBoxes : 24;
        const int base = iron ? count * 24 : 0;
        const auto group = [&](int start, int n) {
            const int v = base + size * start;
            out.push_back({v, n * size, v / 4 * 6, n * size / 4 * 6, iron, false, 0, 0, 0});
        };
        group(0, fixed);
        for (int i = fixed; i < flyingEnd; ++i)
        {
            const float ahead = static_cast<float>(i) - train;
            const float loose =
                TourShow::fade(ahead, 10 + 1.6f * sample(i, 0), 21 + 3 * sample(i, 1));
            const float sizeFactor = 1 - TourShow::fade(ahead, 24, 29);
            if (sizeFactor <= 0)
                break;
            const Tie &tie = ties[i];
            // Randomize each pair's order while keeping both sides populated.
            const bool left = (i % 2 == 0) != (sample(i / 2, 2) < 0.5f);
            const float side = (left ? -1.f : 1.f) * (4.6f + 5.0f * sample(i, 3)) * loose;
            const float along = (sample(i, 4) - 0.5f) * 1.2f * loose;
            const float lift = (1.3f + 1.6f * sample(i, 5)) * sinf(3.141593f * loose) -
                               (0.8f + 3.6f * sample(i, 6)) * loose * loose;
            group(i, 1);
            Range &r = out.back();
            r.x = side * tie.sideX - along * tie.sideZ;
            r.z = side * tie.sideZ + along * tie.sideX;
            r.y = lift;
            r.yaw = (sample(i, 7) - 0.5f) * 68 * loose;
            r.size = sizeFactor;
            r.pivotX = tie.x;
            r.pivotY = tie.y;
            r.pivotZ = tie.z;
        }
        group(end, count - end);
    }
    // Use fixed three-tie sections so a moving rail never changes its endpoints.
    const auto rail = [&](int i) {
        return static_cast<int>(std::lower_bound(rails.begin(), rails.end(), ties[i].u) -
                                rails.begin());
    };
    const int segments = static_cast<int>(rails.size()) - 1;
    const auto cut = [&](int i) { return std::max(0, rail(i) - 1); };
    const int first = fixed - fixed % 3;
    const int tail = std::min(segments, rail(end));
    const int base = count * 24 * (1 + TrackMesh::kPlateBoxes);
    for (int s = 0; s < TrackMesh::kRailStrips; ++s)
    {
        const auto strip = [&](int start, int n) {
            out.push_back({base + 2 * (s * (segments + 1) + start), 2 * (n + 1),
                           base / 4 * 6 + 6 * (s * segments + start), 6 * n, true, true, 0, 0, 0});
        };
        if (cut(first) > 0)
            strip(0, cut(first));
        const bool left = s < TrackMesh::kRailStrips / 2;
        for (int i = first; i < end; i += 3)
        {
            const float ahead = static_cast<float>(i) - train;
            const float sizeFactor = 1 - TourShow::fade(ahead, 13, 17);
            if (sizeFactor <= 0)
                break;
            const int start = cut(i);
            const int stop = i + 3 >= end ? tail : cut(i + 3);
            if (start >= stop)
                continue;
            strip(start, stop - start);
            const float loose = TourShow::fade(ahead, 7, 15 + sample(i, left ? 8 : 9));
            if (loose == 0)
                continue;
            const Tie &tie = ties[std::min(i + 1, end - 1)];
            const float side = (left ? -1.f : 1.f) * (2.4f + sample(i, 10)) * loose;
            Range &r = out.back();
            r.x = side * tie.sideX;
            r.z = side * tie.sideZ;
            r.y = 1.1f * loose + 0.8f * sinf(3.141593f * loose);
            r.yaw = (sample(i, left ? 11 : 12) - 0.5f) * 24 * loose;
            r.size = sizeFactor;
            r.pivotX = tie.x;
            r.pivotY = tie.y;
            r.pivotZ = tie.z;
        }
        if (tail < segments)
            strip(tail, segments - tail);
    }
    return out;
}

void TrackMesh::triangles(std::vector<uint32_t> &indices, int &woodCount) const
{
    indices.clear();
    auto quad = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        indices.insert(indices.end(), {a, b, c, a, c, d});
    };
    const uint32_t sleepers = static_cast<uint32_t>(m_sleeperVertices);
    const uint32_t plates = static_cast<uint32_t>(m_plateVertices);
    for (uint32_t v = 0; v + 3 < sleepers; v += 4)
        quad(v, v + 1, v + 2, v + 3);
    const uint32_t strip = static_cast<uint32_t>(m_railStripVertices);
    const uint32_t deck = sleepers + plates + static_cast<uint32_t>(kRailStrips) * strip;
    const uint32_t gravel = deck + static_cast<uint32_t>(m_deckVertices);
    for (uint32_t v = deck; v + 3 < gravel; v += 4)
        quad(v, v + 1, v + 2, v + 3);
    woodCount = static_cast<int>(indices.size());
    for (uint32_t v = sleepers; v + 3 < sleepers + plates; v += 4)
        quad(v, v + 1, v + 2, v + 3);
    for (int s = 0; s < kRailStrips && strip >= 4; ++s)
    {
        const uint32_t first = sleepers + plates + static_cast<uint32_t>(s) * strip;
        for (uint32_t i = 0; 2 * i + 3 < strip; ++i)
            quad(first + 2 * i, first + 2 * i + 1, first + 2 * i + 3, first + 2 * i + 2);
    }
    for (uint32_t v = gravel; v + 3 < gravel + static_cast<uint32_t>(m_gravelVertices); v += 4)
        quad(v, v + 1, v + 2, v + 3);
}

TrackRenderer::TrackRenderer() : m_woodTexture(0), m_ironTexture(0), m_gravelTexture(0)
{
}

void TrackRenderer::releaseResources()
{
    m_woodTexture = 0;
    m_ironTexture = 0;
    m_gravelTexture = 0;
    m_buffer = 0;
    m_bufferStale = true;
}

void TrackRenderer::setPictures(std::vector<unsigned char> wood, std::vector<unsigned char> iron)
{
    m_woodPicture.swap(wood);
    m_ironPicture.swap(iron);
    m_picturesChanged = true;
}

void TrackRenderer::ensureTextures()
{
    if (m_picturesChanged)
    {
        // new pictures (a texture pack's, or back to the built-in ones):
        // the old textures go, the new ones are made below
        const GLuint old[2] = {m_woodTexture, m_ironTexture};
        if (old[0] != 0 || old[1] != 0)
            glDeleteTextures(2, old);
        m_woodTexture = 0;
        m_ironTexture = 0;
        m_picturesChanged = false;
    }
    if (m_woodTexture == 0)
        m_woodTexture =
            uploadPixelTexture(m_woodPicture.empty() ? makeWoodPixels() : m_woodPicture);
    if (m_ironTexture == 0)
        m_ironTexture =
            uploadPixelTexture(m_ironPicture.empty() ? makeIronPixels() : m_ironPicture);
    if (m_gravelTexture == 0 && m_mesh.heavy())
        m_gravelTexture = uploadPixelTexture(makeGravelPixels());
}

bool TrackRenderer::bindMesh()
{
    const std::vector<TrackVertex> &vertices = m_mesh.vertices();
    if (vertices.empty())
        return false;

    // Without vertex buffers (OpenGL before 1.5) the arrays are read from memory.
    const char *base = reinterpret_cast<const char *>(vertices.data());
    if (GLAD_GL_VERSION_1_5)
    {
        if (m_buffer == 0)
        {
            GLuint buffer = 0;
            glGenBuffers(1, &buffer);
            m_buffer = buffer;
            m_bufferStale = true;
        }
        glBindBuffer(GL_ARRAY_BUFFER, m_buffer);
        if (m_bufferStale)
        {
            glBufferData(GL_ARRAY_BUFFER,
                         static_cast<GLsizeiptr>(vertices.size() * sizeof(TrackVertex)),
                         vertices.data(), GL_STATIC_DRAW);
            m_bufferStale = false;
        }
        base = nullptr; // offsets into the buffer
    }

    const GLsizei stride = static_cast<GLsizei>(sizeof(TrackVertex));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, stride, base + offsetof(TrackVertex, position));
    glNormalPointer(GL_FLOAT, stride, base + offsetof(TrackVertex, normal));
    glTexCoordPointer(2, GL_FLOAT, stride, base + offsetof(TrackVertex, texCoord));
    return true;
}

void TrackRenderer::draw(const CTrack &track, TrackSplineType splineType, bool doingShadows,
                         bool adaptive, float show)
{
    if (track.points.size() < 4)
        return;
    if (m_mesh.update(track, splineType, adaptive))
        m_bufferStale = true;
    if (m_mesh.vertices().empty())
        return;

    // GL_CURRENT_BIT: the current normal and texture coordinate are left
    // undefined by drawing from arrays, so they are put back afterwards.
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT | GL_LIGHTING_BIT);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    if (!doingShadows)
    {
        ensureTextures();
        glEnable(GL_LIGHTING);
        glEnable(GL_NORMALIZE);
        glEnable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glColor3f(1.0f, 1.0f, 1.0f); // the texture provides the colour
    }

    if (bindMesh())
    {
        if (!doingShadows)
            glBindTexture(GL_TEXTURE_2D, m_woodTexture);
        const auto ranges = m_mesh.opening().ranges(show);
        if (ranges.empty())
        {
            const int strip = m_mesh.railStripVertexCount();
            const int rails = m_mesh.sleeperVertexCount() + m_mesh.plateVertexCount();
            const int deck = rails + TrackMesh::kRailStrips * strip;
            glDrawArrays(GL_QUADS, 0, m_mesh.sleeperVertexCount());
            if (m_mesh.heavy())
            {
                glDrawArrays(GL_QUADS, deck, m_mesh.deckVertexCount());
                if (!doingShadows)
                    glBindTexture(GL_TEXTURE_2D, m_gravelTexture);
                glDrawArrays(GL_QUADS, deck + m_mesh.deckVertexCount(), m_mesh.gravelVertexCount());
            }

            if (!doingShadows)
            {
                glBindTexture(GL_TEXTURE_2D, m_ironTexture);
                // brushed steel, for the light shader (put back by glPopAttrib)
                glMultiTexCoord1f(GL_TEXTURE2, Materials::tag(Materials::Steel));
            }
            glDrawArrays(GL_QUADS, m_mesh.sleeperVertexCount(), m_mesh.plateVertexCount());
            for (int i = 0; i < TrackMesh::kRailStrips; ++i)
                glDrawArrays(GL_QUAD_STRIP, rails + i * strip, strip);
        }
        else
        {
            bool metal = false;
            for (const auto &r : ranges)
            {
                if (r.iron && !metal && !doingShadows)
                {
                    glBindTexture(GL_TEXTURE_2D, m_ironTexture);
                    glMultiTexCoord1f(GL_TEXTURE2, Materials::tag(Materials::Steel));
                    metal = true;
                }
                const bool moving = r.x != 0 || r.y != 0 || r.z != 0;
                if (moving)
                {
                    glPushMatrix();
                    glTranslatef(r.x + r.pivotX, r.y + r.pivotY, r.z + r.pivotZ);
                    glRotatef(r.yaw, 0, 1, 0);
                    glScalef(r.size, r.size, r.size);
                    glTranslatef(-r.pivotX, -r.pivotY, -r.pivotZ);
                }
                glDrawArrays(r.strip ? GL_QUAD_STRIP : GL_QUADS, r.vertex, r.vertices);
                if (moving)
                    glPopMatrix();
            }
        }
        if (m_buffer != 0)
            glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    glPopClientAttrib();
    glPopAttrib();
}

void TrackRenderer::paintSamples(const CTrack &track, TrackSplineType splineType, bool adaptive,
                                 EditOverlay::Painter &painter)
{
    if (track.points.size() < 4)
        return;
    // (the mesh draw() worked out; Vulkan does not call draw())
    if (m_mesh.update(track, splineType, adaptive))
        m_bufferStale = true;
    const std::vector<TrackArcSample> &samples = m_mesh.railSamples();
    if (samples.size() < 2)
        return;
    const Section &section = sectionOf(track);

    // The frame at each sample, as the rails are built from it. The track's
    // direction there is the average of the pieces on either side, which is
    // what the rails' own frames come close to.
    const size_t n = samples.size();
    std::vector<Pnt3f> line, ribs;
    line.reserve(n);
    ribs.reserve(n * 2);
    for (size_t i = 0; i < n; ++i)
    {
        const Pnt3f &here = samples[i].position;
        // the last sample is the first one again: its neighbours wrap round
        const Pnt3f &before = samples[i > 0 ? i - 1 : n - 2].position;
        const Pnt3f &after = samples[i + 1 < n ? i + 1 : 1].position;
        Pnt3f side, up;
        makeTrackFrame(subtract(after, before), side, up);
        const Pnt3f centre = here + up * (section.railTop + 0.02f);
        line.push_back(centre);
        const float reach = section.gauge + section.footHalf + 0.25f;
        const Pnt3f a = centre + side * -reach, b = centre + side * reach;
        ribs.push_back(a);
        ribs.push_back(b);
    }

    // seen through the ground and tunnels too. As a block game's debug
    // lines: a dark outline under bright ones, so they read on snow and on
    // grass alike.
    const auto at = [](const Pnt3f &p, float out[3]) {
        out[0] = p.x;
        out[1] = p.y;
        out[2] = p.z;
    };
    float a[3], b[3];
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool outline = pass == 0;
        const float width = outline ? 4.0f : 2.0f;
        const ui::Color black = EditOverlay::colour(0.0f, 0.0f, 0.0f);
        const ui::Color rib = outline ? black : EditOverlay::colour(1.0f, 0.85f, 0.1f);    // yellow
        const ui::Color centre = outline ? black : EditOverlay::colour(0.25f, 0.9f, 1.0f); // cyan
        const ui::Color sample = outline ? black : EditOverlay::colour(1.0f, 0.3f, 0.2f);  // red
        for (size_t i = 0; i + 1 < ribs.size(); i += 2)
        {
            at(ribs[i], a);
            at(ribs[i + 1], b);
            painter.line(a, b, width, rib);
        }
        for (size_t i = 0; i + 1 < line.size(); ++i)
        {
            at(line[i], a);
            at(line[i + 1], b);
            painter.line(a, b, width, centre);
        }
        for (const Pnt3f &p : line)
        {
            at(p, a);
            painter.dot(a, outline ? 8.0f : 5.0f, sample, false);
        }
    }
}
