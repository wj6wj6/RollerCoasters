/************************************************************************
     File:        RealmRails.cpp

     Comment:     See RealmRails.h.

*************************************************************************/
#include "RealmRails.h"

#include <algorithm>
#include <cmath>

#include "Realm.h"

namespace RealmRails
{
namespace
{
constexpr float kEach = 10.0f;   // between control points
constexpr float kSample = 2.5f;  // between samples
constexpr float kBucket = 80.0f; // the samples are kept by squares of the map

// A place a line goes through. `stop`: a station's number, plus one.
struct Way
{
    float x, z, y;
    int carrier = STONE;
    int stop = 0;
};

enum Stops
{
    CENTRAL = 1,
    SEA_STATION,
    HARBOUR,
    SPRINGS,
    CLOUD_FOOT,
    BAMBOO,
    TEA_VILLAGE,
    CANYON_HEAD,
    MINE,
    CLOUD_STOP,
    OBSERVATORY,
    SUNKEN_BEACH
};

struct Stop
{
    const char *name;
    bool alongX;
    int region;
    int town, tracks;
};
constexpr Stop kStops[] = {{"Glimmer Central", true, Realm::GLIMMER, 1, 5},
                           {"The Sea Station", true, Realm::HARBOUR, 1, 3},
                           {"Tide Harbour", false, Realm::HARBOUR, -1, 5},
                           {"Misty Springs", true, Realm::RIDGE, 1, 4},
                           {"Cloud Foot", true, Realm::PEAK, 1, 1},
                           {"Bamboo Halt", false, Realm::TEA, 1, 1},
                           {"Tea Terraces", false, Realm::TEA, -1, 4},
                           {"Canyon Head", false, Realm::CANYON, 1, 5},
                           {"Red Mine Town", true, Realm::CANYON, -1, 3},
                           {"Station in the Clouds", true, Realm::PEAK, 1, 1},
                           {"The Observatory", true, Realm::PEAK, 1, 1},
                           {"The Sunken Beach", true, Realm::SUNKEN, 1, 1}};
// Beside the main line comes a platform (6 to 15 units off, where people wait),
// then one track or two, then the platform along the wall.
constexpr float kInner = 21.0f, kOuter = 31.0f;
constexpr float kLoop = 128.0f, kStub = 66.0f;

// Round the map, from Glimmer Central to the west.
const Way kRing[] = {
    {60, 170, 24, STONE, CENTRAL},
    {-60, 170, 24},
    {-190, 168, 25},
    {-330, 150, 28},
    {-470, 112, 27},
    {-610, 40, 20},
    {-760, -14, 15},
    {-930, -20, 14},
    {-1060, -20, 14, STONE, SEA_STATION},
    {-1180, -20, 14},
    {-1330, 6, 14},
    {-1500, 10, 15},
    {-1670, -30, 17},
    {-1800, -130, 19},
    {-1850, -270, 21, STONE, HARBOUR},
    {-1850, -390, 23},
    {-1868, -540, 26},
    {-1930, -700, 27},
    {-1990, -870, 27},
    {-2010, -1040, 28},
    {-2030, -1200, 40},
    {-2075, -1370, 62},
    {-2060, -1540, 86},
    {-1950, -1660, 104},
    {-1800, -1690, 112, STONE, SPRINGS},
    {-1680, -1690, 114},
    {-1540, -1720, 117},
    {-1420, -1800, 116},
    {-1330, -1920, 104},
    {-1210, -2010, 82},
    {-1060, -2030, 56},
    {-900, -2010, 36},
    {-740, -1975, 26},
    {-590, -1950, 26},
    {-440, -1940, 28, STONE, CLOUD_FOOT},
    {-320, -1940, 29},
    {-120, -1915, 30},
    {110, -1905, 30},
    {340, -1925, 28},
    {560, -1960, 25},
    {760, -1970, 24},
    {980, -1910, 24},
    {1190, -1780, 24},
    {1390, -1620, 25},
    {1570, -1460, 28},
    {1760, -1310, 42},
    {1950, -1170, 58},
    {2085, -1010, 68},
    {2130, -830, 72, TIMBER, BAMBOO},
    {2130, -710, 72, TIMBER},
    {2165, -560, 68, TIMBER},
    {2175, -410, 60, TIMBER},
    {2120, -270, 54, TIMBER},
    {2080, -130, 50, TIMBER, TEA_VILLAGE},
    {2080, -10, 48, TIMBER},
    {2110, 130, 40, TIMBER},
    {2120, 280, 30, TIMBER},
    {2060, 440, 23, TIMBER},
    {1930, 590, 20},
    {1770, 750, 22},
    {1600, 920, 26},
    {1430, 1090, 32},
    {1260, 1240, 42},
    {1110, 1370, 56},
    {960, 1470, 72},
    {800, 1540, 84},
    {660, 1600, 92},
    {590, 1700, 95, TIMBER, CANYON_HEAD},
    {590, 1820, 95, TIMBER},
    {578, 1960, 95, TIMBER},
    {520, 2110, 94, TIMBER},
    {400, 2230, 92, TIMBER},
    {250, 2290, 90, TIMBER},
    {80, 2300, 88, TIMBER, MINE},
    {-40, 2300, 87, TIMBER},
    {-190, 2270, 85, TIMBER},
    {-310, 2170, 82, TIMBER},
    {-352, 2020, 76, TIMBER},
    {-350, 1860, 68, TIMBER},
    {-330, 1700, 58, TIMBER},
    {-300, 1540, 46},
    {-280, 1380, 34},
    {-270, 1220, 24},
    {-255, 1050, 18},
    {-215, 890, 16},
    {-120, 740, 16},
    {40, 645, 17},
    {210, 580, 19},
    {350, 480, 22},
    {410, 350, 24},
    {360, 225, 25},
    {230, 172, 24},
};

// From the ring east of Glimmer Central over the long bridge to the tea
// country. (Its first and last places are the ring's own.)
const Way kStrait[] = {
    {560, 300, 24},          {700, 210, 21},          {860, 140, 20},
    {1040, 95, 22},          {1230, 60, 26},          {1420, 45, 29},
    {1590, 70, 32, TIMBER},  {1750, 130, 37, TIMBER}, {1890, 190, 40, TIMBER},
    {2005, 185, 43, TIMBER}, {2066, 112, 45, TIMBER},
};

// What is gone of it, by control points: first the five crossings, then what
// is overgrown (but for the platforms at a station in between).
struct Lost
{
    const char *name;
    int region, line, from, to;
    int piers[3]; // 0: none
};
constexpr Lost kLost[] = {
    {"The Glimmer Brook Bridge", Realm::GLIMMER, RING, 36, 45, {}},
    {"The Half-Sunken Bridge", Realm::HARBOUR, RING, 123, 173, {148}},
    {"The Waterfall Arch", Realm::RIDGE, RING, 402, 422, {}},
    {"The Red Canyon Trestle", Realm::CANYON, RING, 1176, 1201, {}},
    {"The Long Bridge", Realm::TEA, STRAIT, 58, 142, {79, 100, 121}},

    {"The North-East Coast", Realm::TEA, RING, 646, 790, {}},
    {"The South-East Coast", Realm::CANYON, RING, 955, 1125, {}},
    {"The Climb", Realm::PEAK, SUMMIT, 80, 383, {}},
    {"The Snow Bridge", Realm::PEAK, SUMMIT, 399, 446, {}},
    {"The Harbour Tunnel", Realm::SUNKEN, SUNKEN, 30, 159, {}},
    {"The Glass Gallery", Realm::SUNKEN, SUNKEN, 175, 255, {}},
};

// Where nothing carries the line but the span that turns there (WorkPlaces::span()).
constexpr int kSwings[2] = {103, 109};

struct Knot
{
    Point p;
    float carrier;
};

float apart(const Point &a, const Point &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

// Through all of `way` smoothly (a Catmull-Rom curve by distance), a place
// every kEach units; `from` and `to`, if given, are the directions at its
// ends.
std::vector<Knot> through(const std::vector<Way> &way, bool closed, std::vector<int> *stops)
{
    const int n = static_cast<int>(way.size());
    const auto get = [&](int i) -> const Way & {
        return way[static_cast<size_t>(closed ? (i + n) % n : (std::min)(n - 1, (std::max)(0, i)))];
    };
    std::vector<Knot> fine;
    std::vector<int> marks; // of `fine`, at each place
    const int spans = closed ? n : n - 1;
    for (int i = 0; i < spans; ++i)
    {
        const Way &a = get(i - 1), &b = get(i), &c = get(i + 1), &d = get(i + 2);
        const float ab = fmaxf(1.0f, std::hypot(b.x - a.x, b.z - a.z));
        const float bc = fmaxf(1.0f, std::hypot(c.x - b.x, c.z - b.z));
        const float cd = fmaxf(1.0f, std::hypot(d.x - c.x, d.z - c.z));
        // the slope at b and at c, by distance
        const auto slopes = [&](float pa, float pb, float pc, float pd, float &sb, float &sc) {
            const float in = (pb - pa) / ab, on = (pc - pb) / bc, out = (pd - pc) / cd;
            sb = !closed && i == 0 ? on : (in * bc + on * ab) / (ab + bc);
            sc = !closed && i + 1 == spans ? on : (on * cd + out * bc) / (bc + cd);
        };
        float sx[2], sz[2], sy[2];
        slopes(a.x, b.x, c.x, d.x, sx[0], sx[1]);
        slopes(a.z, b.z, c.z, d.z, sz[0], sz[1]);
        slopes(a.y, b.y, c.y, d.y, sy[0], sy[1]);
        const int parts = static_cast<int>(bc) + 1;
        marks.push_back(static_cast<int>(fine.size()));
        for (int k = 0; k < parts; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(parts);
            const float t2 = t * t, t3 = t2 * t;
            const float h0 = 2 * t3 - 3 * t2 + 1, h1 = t3 - 2 * t2 + t, h2 = 3 * t2 - 2 * t3,
                        h3 = t3 - t2;
            const auto mix = [&](float pb, float pc, const float (&s)[2]) {
                return h0 * pb + h1 * bc * s[0] + h2 * pc + h3 * bc * s[1];
            };
            fine.push_back({{mix(b.x, c.x, sx), mix(b.y, c.y, sy), mix(b.z, c.z, sz)},
                            static_cast<float>(t < 0.5f ? b.carrier : c.carrier)});
        }
    }
    if (closed)
        fine.push_back(fine.front());
    else
        fine.push_back(
            {{way.back().x, way.back().y, way.back().z}, static_cast<float>(way.back().carrier)});
    marks.push_back(static_cast<int>(fine.size()) - 1);

    // evenly by distance
    std::vector<float> run(fine.size(), 0.0f);
    for (size_t i = 1; i < fine.size(); ++i)
        run[i] = run[i - 1] + apart(fine[i - 1].p, fine[i].p);
    const int count = (std::max)(4, static_cast<int>(lroundf(run.back() / kEach)));
    const float each = run.back() / static_cast<float>(count);
    std::vector<Knot> even;
    size_t at = 0;
    for (int i = 0; i <= count; ++i)
    {
        const float want = each * static_cast<float>(i);
        while (at + 2 < fine.size() && run[at + 1] < want)
            ++at;
        const float t = fminf(1.0f, (want - run[at]) / fmaxf(0.001f, run[at + 1] - run[at]));
        const Point &p = fine[at].p, &q = fine[at + 1].p;
        even.push_back({{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t},
                        fine[at].carrier});
    }
    if (stops)
        for (int mark : marks)
            stops->push_back(static_cast<int>(lroundf(run[static_cast<size_t>(mark)] / each)));
    return even;
}

struct Built
{
    std::vector<Line> lines;
    std::vector<Station> stations;
    std::vector<Siding> sidings;
    // The samples of each station's own line about it, and how far along from
    // its platforms' middle each is.
    std::vector<std::vector<std::pair<int, float>>> about;
    std::vector<Gap> crossings, overgrown;
    float swings[2] = {};
    Join joins[LINES][2];
    std::vector<Sample> samples;
    std::vector<std::vector<int>> buckets;
    int across = 0;
};

constexpr float kFrom = -Realm::kHalf - 160.0f;

void addStation(Built &built, int stop, int line, int point)
{
    const Stop &s = kStops[stop - 1];
    const int number = static_cast<int>(built.stations.size());
    built.stations.push_back({s.name, line, point, s.alongX, s.region, s.town, s.tracks});
    // (three: a loop on each side; then the stubs, the one away from the town
    // first. The Sea Station's island is too short for loops.)
    for (int k = 0; k + 1 < s.tracks; ++k)
    {
        const bool loop = k < 2 && stop != SEA_STATION;
        built.sidings.push_back(
            {number, static_cast<float>(k % 2 == 0 ? -s.town : s.town) * (k < 2 ? kInner : kOuter),
             loop ? kLoop : kStub, loop});
    }
}

// Of its rails from one control point to another.
float lengthOf(const Line &line, int from, int to)
{
    float length = 0.0f;
    for (int i = from; i < to; ++i)
    {
        const Point a = at(line, i), b = at(line, i + 1);
        length += std::hypot(apart(a, b), a.y - b.y);
    }
    return length;
}

// The point of `line` nearest to (x, z).
int nearest(const Line &line, float x, float z)
{
    int best = 1;
    float least = 1.0e9f;
    for (int i = 1; i + 1 < static_cast<int>(line.points.size()); ++i)
    {
        const Point p = at(line, i);
        const float off = std::hypot(p.x - x, p.z - z);
        if (off < least)
        {
            least = off;
            best = i;
        }
    }
    return best;
}

// A line from (or, `end`, to) the rails of `other` near a place, leaving them
// the way `towards` lies: three control points of theirs, then its own.
struct Leave
{
    int point = 0;
    std::vector<Knot> knots; // the first is the one beyond the anchor
};
Leave leave(const Line &other, float x, float z, float towardsX, float towardsZ)
{
    Leave out;
    out.point = nearest(other, x, z);
    const Point &on = other.points[static_cast<size_t>(out.point) + 1];
    const Point &back = other.points[static_cast<size_t>(out.point) - 1];
    const bool forward = (on.x - back.x) * towardsX + (on.z - back.z) * towardsZ > 0.0f;
    for (int k = -1; k <= 1; ++k)
        out.knots.push_back({other.points[static_cast<size_t>(out.point + (forward ? k : -k))],
                             static_cast<float>(other.carriers[static_cast<size_t>(out.point)])});
    return out;
}

// From one line's rails to another's (or to a stop of its own), through `way`.
void branch(Built &built, int number, const char *name, const Leave &from, const Leave *to,
            std::vector<Way> way)
{
    const auto asWay = [](const Knot &k) {
        return Way{k.p.x, k.p.z, k.p.y, static_cast<int>(k.carrier)};
    };
    // (its curve begins where theirs is left, already in their direction)
    const std::vector<Way> own = way;
    way.insert(way.begin(), {asWay(from.knots[1]), asWay(from.knots[2])});
    if (to)
    {
        way.push_back(asWay(to->knots[2]));
        way.push_back(asWay(to->knots[1]));
    }
    std::vector<int> marks;
    std::vector<Knot> even = through(way, false, &marks);
    Line line;
    line.name = name;
    // the first and the last three are the others' own, to the last bit, so
    // both curves are at the anchor and go the same way there
    even.insert(even.begin(), from.knots[0]);
    even[1] = from.knots[1];
    even[2] = from.knots[2];
    const size_t last = even.size();
    if (to)
    {
        even.push_back(to->knots[0]);
        even[last - 1] = to->knots[1];
        even[last - 2] = to->knots[2];
    }
    else
    {
        const Point &p = even[last - 1].p, &q = even[last - 2].p;
        even.push_back({{2 * p.x - q.x, 2 * p.y - q.y, 2 * p.z - q.z}, even[last - 1].carrier});
    }
    for (const Knot &k : even)
    {
        line.points.push_back(k.p);
        line.carriers.push_back(static_cast<unsigned char>(k.carrier));
    }
    line.anchors.push_back(1);
    for (size_t i = 0; i < own.size(); ++i)
        if (own[i].stop)
        {
            const int point =
                (std::min)(static_cast<int>(line.points.size()) - 2, marks[i + 2] + 1);
            line.anchors.push_back(point);
            addStation(built, own[i].stop, number, point);
        }
    line.anchors.push_back(static_cast<int>(line.points.size()) - 2);
    built.lines.push_back(std::move(line));
}

// The third side of a triangle: from the ring, `along` control points beyond
// where a line leaves it, back against the ring and round to that line `out`
// points from there; `pull` makes it rounder.
struct Leg
{
    const char *name;
    int line;
    bool end; // that line's
    int along, out;
    float pull;
};
constexpr Leg kLegs[LINES - LEGS] = {
    {"The Strait Line, west curve", STRAIT, false, 12, 12, 1.2f},
    {"The Strait Line, east curve", STRAIT, true, 30, 22, 1.2f},
    {"The Summit Line, east curve", SUMMIT, false, 74, 68, 1.0f},
    {"The Sunken Line, harbour curve", SUNKEN, false, 14, 14, 1.2f},
    {"The Sunken Line, canyon curve", SUNKEN, true, 28, 24, 1.2f},
};

void layLeg(Built &built, int number, const Leg &leg)
{
    const Line &line = built.lines[static_cast<size_t>(leg.line)];
    const Line &ring = built.lines[RING];
    const int around = static_cast<int>(ring.points.size()) - 3;
    const int first = built.joins[leg.line][leg.end ? 1 : 0].point;
    const int last = static_cast<int>(line.points.size()) - 2;
    const auto onRing = [&](int i) { return (i - 1 + around) % around + 1; };
    const auto onLine = [&](int k) { return leg.end ? last - k : 1 + k; };
    // which way round the line leaves the ring
    const Point a0 = at(ring, onRing(first)), a1 = at(ring, onRing(first + 2));
    const Point b0 = at(line, onLine(0)), b1 = at(line, onLine(2));
    const bool with = (b1.x - b0.x) * (a1.x - a0.x) + (b1.z - b0.z) * (a1.z - a0.z) > 0.0f;
    const int way = with ? 1 : -1;
    const int from = onRing(first + way * leg.along), to = onLine(leg.out);
    const Point a = at(ring, from), b = at(line, to);
    const Point aOn = at(ring, onRing(from - way)), bOn = at(line, onLine(leg.out + 1));
    const float pull = apart(a, b) * leg.pull;
    const float pullA = pull / apart(a, aOn), pullB = pull / apart(b, bOn);
    const int carrier = line.carriers[static_cast<size_t>(to)];
    std::vector<Way> middle;
    const int parts = (std::max)(4, static_cast<int>(apart(a, b) / 30.0f));
    for (int i = 1; i < parts; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(parts);
        const float t2 = t * t, t3 = t2 * t;
        const float h0 = 2 * t3 - 3 * t2 + 1, h1 = (t3 - 2 * t2 + t) * pullA, h2 = 3 * t2 - 2 * t3,
                    h3 = (t3 - t2) * pullB;
        const auto mix = [&](float Point::*k) {
            return h0 * a.*k + h1 * (aOn.*k - a.*k) + h2 * b.*k + h3 * (bOn.*k - b.*k);
        };
        middle.push_back({mix(&Point::x), mix(&Point::z), mix(&Point::y), carrier});
    }
    const Leave leaves = leave(ring, a.x, a.z, aOn.x - a.x, aOn.z - a.z);
    const Leave joins = leave(line, b.x, b.z, b.x - bOn.x, b.z - bOn.z);
    branch(built, number, leg.name, leaves, &joins, middle);
    built.joins[number][0] = {RING, leaves.point};
    built.joins[number][1] = {leg.line, joins.point};
}

// Up the great mountain: round it, a little over twice, always climbing.
std::vector<Way> spiral()
{
    std::vector<Way> way;
    constexpr int kParts = 34;
    constexpr float kTurns = 2.0f * 6.2831853f;
    for (int i = 1; i <= kParts; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(kParts);
        // (from the south foot, by the east; the last of it straight in)
        const float angle = 1.35f - kTurns * t;
        const float y = 40.0f + 582.0f * powf(t, 1.12f);
        const float r = Realm::peakRadius(y - 3.0f) + 5.0f;
        Way at;
        at.x = Realm::kPeakX + r * cosf(angle);
        at.z = Realm::kPeakZ + r * sinf(angle);
        at.y = y;
        way.push_back(at);
    }
    return way;
}

Built build()
{
    Built built;
    {
        std::vector<int> marks;
        const std::vector<Way> way(std::begin(kRing), std::end(kRing));
        const std::vector<Knot> even = through(way, true, &marks);
        Line line;
        line.name = "The Ring Line";
        line.closed = true;
        // (even's last is its first; the curve at a control point is that of
        // it and the two beside it)
        const int n = static_cast<int>(even.size()) - 1;
        for (int i = -1; i <= n + 1; ++i)
        {
            const Knot &k = even[static_cast<size_t>((i + n) % n)];
            line.points.push_back(k.p);
            line.carriers.push_back(static_cast<unsigned char>(k.carrier));
        }
        line.anchors.push_back(1);
        for (size_t i = 0; i < way.size(); ++i)
            if (way[i].stop)
            {
                const int point = marks[i] + 1;
                if (point > 1)
                    line.anchors.push_back(point);
                addStation(built, way[i].stop, RING, point);
            }
        line.anchors.push_back(static_cast<int>(line.points.size()) - 2);
        built.lines.push_back(std::move(line));
    }
    const auto joined = [&](int number, const Leave &from, const Leave *to) {
        built.joins[number][0] = {RING, from.point};
        built.lines[RING].anchors.push_back(from.point);
        if (to)
        {
            built.joins[number][1] = {RING, to->point};
            built.lines[RING].anchors.push_back(to->point);
        }
    };
    {
        const Leave from = leave(built.lines[RING], 404, 385, -0.3f, -1.0f);
        const Leave to = leave(built.lines[RING], 2080, 10, 0.0f, 1.0f);
        std::vector<Way> way(std::begin(kStrait), std::end(kStrait));
        branch(built, STRAIT, "The Strait Line", from, &to, way);
        joined(STRAIT, from, &to);
    }
    {
        const Leave from = leave(built.lines[RING], -20, -1910, 1.0f, 0.0f);
        std::vector<Way> way = spiral();
        // the station in the clouds is where it is about two thirds up, the
        // observatory at its end
        size_t clouds = 0;
        for (size_t i = 0; i < way.size(); ++i)
            if (way[i].y < 468.0f)
                clouds = i;
        way[clouds].stop = CLOUD_STOP;
        way.back().stop = OBSERVATORY;
        branch(built, SUMMIT, "The Summit Line", from, nullptr, way);
        joined(SUMMIT, from, nullptr);
    }
    {
        // from the harbour under the sea to the red canyon
        const Leave from = leave(built.lines[RING], -1715, -55, -1.0f, -0.3f);
        const Leave to = leave(built.lines[RING], -312, 1590, 0.0f, 1.0f);
        const std::vector<Way> way = {
            {-1870, 10, 17},
            {-1980, 170, 14},
            {-2010, 360, 9},
            {-2010, 540, -8, GLASS},
            {-1985, 720, -34, GLASS},
            {-1940, 900, -62, GLASS},
            {-1880, 1080, -84, GLASS},
            {-1790, 1240, -92, GLASS},
            {-1660, 1330, -94, GLASS, SUNKEN_BEACH},
            {-1540, 1330, -94, GLASS},
            {-1400, 1370, -84, GLASS},
            {-1260, 1450, -58, GLASS},
            {-1130, 1550, -26, GLASS},
            {-1000, 1640, 6},
            {-860, 1690, 26},
            {-700, 1710, 42},
            {-550, 1745, 52},
            {-430, 1750, 55},
            {-352, 1690, 53},
        };
        branch(built, SUNKEN, "The Sunken Line", from, &to, way);
        joined(SUNKEN, from, &to);
    }
    for (int i = LEGS; i < LINES; ++i)
        layLeg(built, i, kLegs[i - LEGS]);
    for (Line &line : built.lines)
    {
        // anchors no further apart than rails may reach
        std::sort(line.anchors.begin(), line.anchors.end());
        line.anchors.erase(std::unique(line.anchors.begin(), line.anchors.end()),
                           line.anchors.end());
        std::vector<int> all;
        for (size_t i = 0; i + 1 < line.anchors.size(); ++i)
        {
            const int a = line.anchors[i], b = line.anchors[i + 1];
            const int parts = (b - a + 21) / 22;
            for (int k = 0; k < parts; ++k)
                all.push_back(a + (b - a) * k / parts);
        }
        all.push_back(line.anchors.back());
        line.anchors = std::move(all);
    }

    // the samples, and which of them are near which square
    built.across = static_cast<int>((2.0f * -kFrom) / kBucket) + 1;
    built.buckets.resize(static_cast<size_t>(built.across) * static_cast<size_t>(built.across));
    for (int l = 0; l < LINES; ++l)
    {
        const Line &line = built.lines[static_cast<size_t>(l)];
        float along = 0.0f, since = kSample;
        Point before = at(line, 1);
        std::vector<float> reached(line.points.size(), 0.0f); // each control point
        for (size_t i = 1; i + 2 < line.points.size(); ++i)
            for (int k = 0; k < 10; ++k)
            {
                const float t = static_cast<float>(k) / 10.0f;
                const float b0 = (1 - t) * (1 - t) * (1 - t) / 6.0f,
                            b1 = (3 * t * t * t - 6 * t * t + 4) / 6.0f,
                            b2 = (-3 * t * t * t + 3 * t * t + 3 * t + 1) / 6.0f,
                            b3 = t * t * t / 6.0f;
                const Point *p = &line.points[i - 1];
                const Point here = {b0 * p[0].x + b1 * p[1].x + b2 * p[2].x + b3 * p[3].x,
                                    b0 * p[0].y + b1 * p[1].y + b2 * p[2].y + b3 * p[3].y,
                                    b0 * p[0].z + b1 * p[1].z + b2 * p[2].z + b3 * p[3].z};
                const float step = apart(before, here);
                along += step;
                since += step;
                if (k == 0)
                    reached[i] = along;
                if (since < kSample)
                {
                    before = here;
                    continue;
                }
                since = 0.0f;
                Sample s;
                s.x = here.x;
                s.y = here.y;
                s.z = here.z;
                const float d0 = -(1 - t) * (1 - t), d1 = 3 * t * t - 4 * t,
                            d2 = -3 * t * t + 2 * t + 1, d3 = t * t;
                const float wx = d0 * p[0].x + d1 * p[1].x + d2 * p[2].x + d3 * p[3].x;
                const float wz = d0 * p[0].z + d1 * p[1].z + d2 * p[2].z + d3 * p[3].z;
                const float length = fmaxf(1.0e-4f, std::hypot(wx, wz));
                s.wayX = wx / length;
                s.wayZ = wz / length;
                s.along = along;
                s.line = static_cast<unsigned char>(l);
                s.carrier = line.carriers[i];
                before = here;
                const int number = static_cast<int>(built.samples.size());
                built.samples.push_back(s);
                const auto square = [](float v) {
                    return static_cast<int>(floorf((v - kFrom) / kBucket));
                };
                for (int bx = square(s.x - kNear); bx <= square(s.x + kNear); ++bx)
                    for (int bz = square(s.z - kNear); bz <= square(s.z + kNear); ++bz)
                        if (bx >= 0 && bz >= 0 && bx < built.across && bz < built.across)
                            built
                                .buckets[static_cast<size_t>(bx) *
                                             static_cast<size_t>(built.across) +
                                         static_cast<size_t>(bz)]
                                .push_back(number);
            }
        for (size_t i = 0; i < built.stations.size(); ++i)
            if (const Station &station = built.stations[i]; station.line == l)
            {
                built.about.resize(built.stations.size());
                const Sample *const last = &built.samples.back();
                // (the control point where the line ends has none of its own)
                const float middle =
                    station.point > 1 && reached[static_cast<size_t>(station.point)] <= 0.0f
                        ? last->along
                        : reached[static_cast<size_t>(station.point)];
                const float whole = last->along + kSample;
                for (int k = static_cast<int>(built.samples.size()) - 1;
                     k >= 0 && built.samples[static_cast<size_t>(k)].line == l; --k)
                {
                    float off = built.samples[static_cast<size_t>(k)].along - middle;
                    if (line.closed) // (its first station is where it begins)
                        off -= whole * floorf(off / whole + 0.5f);
                    if (fabsf(off) < kBeside + kSample)
                        built.about[i].push_back({k, off});
                }
            }
        if (l == RING)
            for (int k = 0; k < 2; ++k)
                built.swings[k] = reached[static_cast<size_t>(kSwings[k])];
        for (const Lost &lost : kLost)
            if (lost.line == l)
            {
                Gap gap{lost.name, lost.region, l, lost.from, lost.to, {}, 0.0f, 0.0f, 0.0f};
                for (int pier : lost.piers)
                    if (pier > 0)
                        gap.piers.push_back(pier);
                gap.length = lengthOf(line, lost.from, lost.to);
                gap.begins = reached[static_cast<size_t>(lost.from)];
                gap.ends = reached[static_cast<size_t>(lost.to)];
                (&lost - kLost < CROSSINGS ? built.crossings : built.overgrown)
                    .push_back(std::move(gap));
            }
    }
    return built;
}

const Built &all()
{
    static const Built built = build();
    return built;
}
} // namespace

Point at(const Line &line, int i)
{
    const Point &a = line.points[static_cast<size_t>(i) - 1],
                &b = line.points[static_cast<size_t>(i)],
                &c = line.points[static_cast<size_t>(i) + 1];
    return {(a.x + 4 * b.x + c.x) / 6.0f, (a.y + 4 * b.y + c.y) / 6.0f,
            (a.z + 4 * b.z + c.z) / 6.0f};
}

const std::vector<Line> &lines()
{
    return all().lines;
}

Join joinOf(int line, bool end)
{
    return all().joins[line][end ? 1 : 0];
}

const std::vector<Sample> &samples()
{
    return all().samples;
}

void samplesNear(float x, float z, float side, std::vector<int> &out)
{
    out.clear();
    const Built &built = all();
    const auto square = [](float v) { return static_cast<int>(floorf((v - kFrom) / kBucket)); };
    // (the squares of the map a chunk asks about are one of these each)
    const int x0 = square(x + 0.01f), z0 = square(z + 0.01f);
    const int x1 = square(x + side - 0.01f), z1 = square(z + side - 0.01f);
    for (int bx = (std::max)(0, x0); bx <= (std::min)(built.across - 1, x1); ++bx)
        for (int bz = (std::max)(0, z0); bz <= (std::min)(built.across - 1, z1); ++bz)
        {
            const std::vector<int> &there =
                built.buckets[static_cast<size_t>(bx) * static_cast<size_t>(built.across) +
                              static_cast<size_t>(bz)];
            out.insert(out.end(), there.begin(), there.end());
        }
    if (x1 > x0 || z1 > z0)
    {
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
}

const std::vector<Station> &stations()
{
    return all().stations;
}

const std::vector<Siding> &sidings()
{
    return all().sidings;
}

bool sidingAt(const Siding &siding, float along, float &side)
{
    const float off = fabsf(along);
    if (off > siding.half)
        return false;
    // (a loop is beside the platforms until these end, then runs together with
    // the main line in one long bend each way)
    const float from = kLoop - 52.0f;
    const float t = siding.loop ? fminf(1.0f, fmaxf(0.0f, (off - from) / (kLoop - from))) : 0.0f;
    side = siding.side * (1.0f - t * t * (3.0f - 2.0f * t));
    return true;
}

bool besideStation(int station, float x, float z, Beside &out)
{
    const Built &built = all();
    float best = 1.0e9f;
    const Sample *on = nullptr;
    float along = 0.0f;
    for (const auto &[number, off] : built.about[static_cast<size_t>(station)])
    {
        const Sample &s = built.samples[static_cast<size_t>(number)];
        const float dx = x - s.x, dz = z - s.z, d = dx * dx + dz * dz;
        if (d >= best)
            continue;
        best = d;
        on = &s;
        along = off;
    }
    if (!on)
        return false;
    const float dx = x - on->x, dz = z - on->z;
    const float ahead = dx * on->wayX + dz * on->wayZ;
    if (fabsf(ahead) > 4.0f) // (beyond its last sample)
        return false;
    out.along = along + ahead;
    out.side = copysignf(sqrtf(best), dz * on->wayX - dx * on->wayZ);
    out.y = on->y;
    return true;
}

Point placeBeside(int station, float along, float side)
{
    const Built &built = all();
    const Sample *on = nullptr;
    float best = 1.0e9f;
    for (const auto &[number, off] : built.about[static_cast<size_t>(station)])
        if (fabsf(off - along) < best)
        {
            best = fabsf(off - along);
            on = &built.samples[static_cast<size_t>(number)];
        }
    if (!on)
        return {0.0f, 0.0f, 0.0f};
    return {on->x - on->wayZ * side, on->y, on->z + on->wayX * side};
}

float halfWidth(const Station &station, float side)
{
    if (station.tracks < 2)
        return 14.8f;
    const bool townward = side * static_cast<float>(station.town) > 0.0f;
    return (station.tracks > (townward ? 4 : 3) ? kOuter : kInner) + 16.0f;
}

float halfLength(const Station &station)
{
    return station.tracks > 1 ? 72.0f : 47.0f;
}

const std::vector<Gap> &crossings()
{
    return all().crossings;
}

const std::vector<Gap> &overgrown()
{
    return all().overgrown;
}

int gapAt(const Sample &sample)
{
    int number = 0;
    for (const std::vector<Gap> *gaps : {&crossings(), &overgrown()})
        for (const Gap &gap : *gaps)
        {
            if (gap.line == sample.line && sample.along > gap.begins && sample.along < gap.ends)
                return number;
            ++number;
        }
    const float (&swings)[2] = all().swings;
    return sample.line == RING && sample.along > swings[0] && sample.along < swings[1] ? number
                                                                                       : -1;
}

std::vector<int> anchorsOf(int line, Network network)
{
    std::vector<int> anchors = lines()[static_cast<size_t>(line)].anchors;
    if (network == INTACT)
        return anchors;
    for (const std::vector<Gap> *gaps : {&crossings(), &overgrown()})
        for (const Gap &gap : *gaps)
            if (gap.line == line)
            {
                anchors.erase(
                    std::remove_if(anchors.begin(), anchors.end(),
                                   [&gap](int i) { return i >= gap.from && i <= gap.to; }),
                    anchors.end());
                anchors.insert(anchors.end(), {gap.from, gap.to});
            }
    std::sort(anchors.begin(), anchors.end());
    return anchors;
}

bool railsBetween(int line, int from, int to, Network network)
{
    if (network == INTACT)
        return true;
    for (const std::vector<Gap> *gaps : {&crossings(), &overgrown()})
        for (const Gap &gap : *gaps)
            if (gap.line == line && from < gap.to && to > gap.from)
                return false;
    return true;
}

float share(Network network)
{
    float whole = 0.0f, gone = 0.0f;
    for (const Line &line : lines())
        whole += lengthOf(line, 1, static_cast<int>(line.points.size()) - 2);
    if (network == WEATHERED)
        for (const std::vector<Gap> *gaps : {&crossings(), &overgrown()})
            for (const Gap &gap : *gaps)
                gone += gap.length;
    return 1.0f - gone / whole;
}

bool keepsSeaOut(float x, float y, float z, Network network)
{
    // (by the blocks' middles, as the land has them: Land::kBlock, kCarveBelow)
    static constexpr float kBlock = 2.5f;
    constexpr float kUnder = 1.9f;
    const auto middle = [](float v) { return (floorf(v / kBlock) + 0.5f) * kBlock; };
    x = middle(x);
    y = middle(y);
    z = middle(z);
    thread_local std::vector<int> close;
    samplesNear(x, z, 0.1f, close);
    const Sample *by = nullptr;
    float best = kHallWide * kHallWide;
    for (int i : close)
    {
        const Sample &s = samples()[static_cast<size_t>(i)];
        const float dx = x - s.x, dz = z - s.z, d = dx * dx + dz * dz;
        if (d < best)
        {
            best = d;
            by = &s;
        }
    }
    if (!by || by->carrier != GLASS)
        return false;
    const float side = sqrtf(best);
    const float deck = (floorf((by->y - kUnder) / kBlock - 0.5f) + 0.5f) * kBlock;
    if (y < deck + 0.5f * kBlock)
        return false;
    for (const Station &station : stations())
        if (station.region == Realm::SUNKEN)
        {
            const Point p = at(lines()[static_cast<size_t>(station.line)], station.point);
            if (fabsf(station.alongX ? x - p.x : z - p.z) <= kHallLong &&
                hypotf(side, y - deck) < kHallWide)
                return true;
        }
    return (network == INTACT || gapAt(*by) < 0) &&
           hypotf(side, y - by->y - kTubeOver) <= kTubeInner;
}

const char *buildStamp()
{
    return __DATE__ " " __TIME__;
}
} // namespace RealmRails
