/************************************************************************
     File:        RailNetwork.cpp

     Comment:     See RailNetwork.h.

*************************************************************************/

#include "RailNetwork.h"

#include <math.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <sstream>

namespace
{
constexpr float kPi = 3.14159265f;
constexpr float kStep = 5.0f;      // between the points a way is worked out at
constexpr float kLead = 10.0f;     // straight on at each anchor; between control points
constexpr float kClimb = 0.36f;    // how it goes over what is in the way
constexpr float kThrough = 14.0f;  // higher over it than this, it goes through
constexpr float kOverRails = 9.5f; // over other rails, and what must be free over them
constexpr float kFreeOver = 7.0f, kBeside = 6.0f;
constexpr float kRamp = 17.0f;    // before and after them it is as high already
constexpr float kPartsIn = 62.0f; // from a fork on, two ways may still be close
constexpr float kSeaLevel = -1.0f;
constexpr int kSamples = 12; // between two control points
constexpr const char *kFormat = "rails 1";
constexpr float kCell = 16.0f;   // a square of the grid
constexpr int kPiece = 3;        // samples to a piece: about two and a half units
constexpr float kOverrun = 0.4f; // where the rails end, the last sleeper
constexpr float kJoint = 0.45f;  // each piece over the next: a bend's outer side is whole
constexpr float kStepUp = 2.6f;  // PlayerController's

Pnt3f plus(const Pnt3f &a, const Pnt3f &b, float t)
{
    return Pnt3f(a.x + b.x * t, a.y + b.y * t, a.z + b.z * t);
}

Pnt3f minus(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

float size(const Pnt3f &v)
{
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

float across(const Pnt3f &a, const Pnt3f &b)
{
    return hypotf(a.x - b.x, a.z - b.z);
}

Pnt3f unit(const Pnt3f &v)
{
    const float s = (std::max)(1.0e-6f, size(v));
    return Pnt3f(v.x / s, v.y / s, v.z / s);
}

float turned(float angle) // 0 to a whole turn
{
    angle -= floorf(angle / (2.0f * kPi)) * 2.0f * kPi;
    return angle > 2.0f * kPi - 1.0e-3f ? 0.0f : angle;
}

// A bend (`side` 1: towards +z of +x), straight on, and another bend.
struct Bends
{
    Pnt3f from;
    float heading = 0.0f, radius = 1.0f;
    float first = 0.0f, straight = 0.0f, second = 0.0f; // the bends in radians
    float side[2] = {1.0f, 1.0f};

    float length() const
    {
        return radius * (first + second) + straight;
    }
    Pnt3f at(float s) const
    {
        Pnt3f p = from;
        float h = heading;
        const auto bend = [&](float which, float angle) {
            const float to = h + which * angle;
            p.x += which * radius * (sinf(to) - sinf(h));
            p.z -= which * radius * (cosf(to) - cosf(h));
            h = to;
        };
        bend(side[0], (std::min)(first, s / radius));
        s -= first * radius;
        if (s <= 0.0f)
            return p;
        const float on = (std::min)(s, straight);
        p.x += cosf(h) * on;
        p.z += sinf(h) * on;
        s -= straight;
        if (s > 0.0f)
            bend(side[1], (std::min)(second, s / radius));
        return p;
    }
};

float headingOf(const Pnt3f &way)
{
    return atan2f(way.z, way.x);
}
} // namespace

//************************************************************************
//
// * Along a curve
//========================================================================
Pnt3f RailNetwork::Rails::position(float u) const
{
    const int most = static_cast<int>(points.size()) - 3;
    const int i = (std::min)(most, (std::max)(1, static_cast<int>(floorf(u))));
    const float t = u - static_cast<float>(i), t2 = t * t, t3 = t2 * t;
    const float w[4] = {(1.0f - 3.0f * t + 3.0f * t2 - t3) / 6.0f,
                        (4.0f - 6.0f * t2 + 3.0f * t3) / 6.0f,
                        (1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3) / 6.0f, t3 / 6.0f};
    Pnt3f at(0.0f, 0.0f, 0.0f);
    for (int k = 0; k < 4; ++k)
        at = plus(at, points[static_cast<size_t>(i + k - 1)], w[k]);
    return at;
}

Pnt3f RailNetwork::Rails::tangent(float u) const
{
    const int most = static_cast<int>(points.size()) - 3;
    const int i = (std::min)(most, (std::max)(1, static_cast<int>(floorf(u))));
    const float t = u - static_cast<float>(i), t2 = t * t;
    const float w[4] = {-0.5f * (1.0f - 2.0f * t + t2), 0.5f * (3.0f * t2 - 4.0f * t),
                        0.5f * (1.0f + 2.0f * t - 3.0f * t2), 0.5f * t2};
    Pnt3f on(0.0f, 0.0f, 0.0f);
    for (int k = 0; k < 4; ++k)
        on = plus(on, points[static_cast<size_t>(i + k - 1)], w[k]);
    return unit(on);
}

float RailNetwork::Rails::distanceAt(float u) const
{
    const auto next = std::upper_bound(samples.begin() + 1, samples.end() - 1, u,
                                       [](float v, const Sample &s) { return v < s.u; });
    const Sample &a = *(next - 1), &b = *next;
    const float t = (std::min)(1.0f, (std::max)(0.0f, (u - a.u) / (b.u - a.u)));
    return a.distance + (b.distance - a.distance) * t;
}

float RailNetwork::Rails::parameterAt(float distance) const
{
    const auto next = std::upper_bound(samples.begin() + 1, samples.end() - 1, distance,
                                       [](float d, const Sample &s) { return d < s.distance; });
    const Sample &a = *(next - 1), &b = *next;
    const float span = (std::max)(1.0e-4f, b.distance - a.distance);
    const float t = (std::min)(1.0f, (std::max)(0.0f, (distance - a.distance) / span));
    return a.u + (b.u - a.u) * t;
}

std::vector<float> RailNetwork::Rails::path() const
{
    std::vector<float> path;
    float last = -10.0f;
    for (const Sample &s : samples)
        if (s.distance - last >= 0.9f)
        {
            last = s.distance;
            path.insert(path.end(), {s.at.x, s.at.y, s.at.z});
        }
    return path;
}

void RailNetwork::measure(Rails &rails)
{
    const int count = static_cast<int>(rails.points.size() - 3) * kSamples;
    rails.samples.clear();
    rails.samples.reserve(static_cast<size_t>(count) + 1);
    for (int i = 0; i <= count; ++i)
    {
        Rails::Sample s;
        s.u = 1.0f + static_cast<float>(i) / static_cast<float>(kSamples);
        s.at = rails.position(s.u);
        if (i > 0)
            s.distance = rails.samples.back().distance + size(minus(s.at, rails.samples.back().at));
        for (int k = 0; k < 2; ++k)
        {
            const float v = k == 0 ? s.at.x : s.at.z;
            rails.low[k] = i == 0 ? v : (std::min)(rails.low[k], v);
            rails.high[k] = i == 0 ? v : (std::max)(rails.high[k], v);
        }
        rails.samples.push_back(s);
    }
}

RailNetwork::Place RailNetwork::Edge::along(float distance) const
{
    const float u = rails->parameterAt(rails->distanceAt(from) + distance);
    return {rails->position(u), rails->tangent(u)};
}

//************************************************************************
//
// * What there is
//========================================================================
void RailNetwork::start(Land land)
{
    *this = RailNetwork();
    m_land = std::move(land);
}

RailNetwork::Anchor *RailNetwork::find(int id)
{
    for (Anchor &anchor : m_anchors)
        if (anchor.id == id)
            return &anchor;
    return nullptr;
}

const RailNetwork::Anchor *RailNetwork::anchor(int id) const
{
    return const_cast<RailNetwork *>(this)->find(id);
}

const RailNetwork::Edge *RailNetwork::edge(int id) const
{
    for (const Edge &edge : m_edges)
        if (edge.id == id)
            return &edge;
    return nullptr;
}

const RailNetwork::Edge *RailNetwork::edgeAt(int source, float u) const
{
    for (const Edge &edge : m_edges)
        if (edge.rails->source == source && u >= edge.from + edge.rails->shift - 1.0e-3f &&
            u <= edge.to + edge.rails->shift + 1.0e-3f)
            return &edge;
    return nullptr;
}

std::vector<RailNetwork::Port> RailNetwork::ports(int anchor) const
{
    std::vector<Port> ports;
    for (const Edge &edge : m_edges)
    {
        if (edge.a == anchor)
            ports.push_back({edge.id, false, edge.sideA});
        if (edge.b == anchor)
            ports.push_back({edge.id, true, edge.sideB});
    }
    return ports;
}

std::vector<std::shared_ptr<const RailNetwork::Rails>> RailNetwork::rails() const
{
    std::vector<std::shared_ptr<const Rails>> all;
    for (const Edge &edge : m_edges)
        if (std::none_of(all.begin(), all.end(),
                         [&edge](const auto &other) { return other->id == edge.rails->id; }))
            all.push_back(edge.rails);
    return all;
}

//************************************************************************
//
// * What of it is solid
//========================================================================
float RailNetwork::Bed::top(float aside)
{
    aside = fabsf(aside);
    if (aside > kDeckHalf)
        return kNoRails;
    if (fabsf(aside - kGauge) <= kRailHalf)
        return kRailTop;
    if (aside <= kSleeperHalf)
        return kSleeperTop;
    const float t = (aside - kBallastTopHalf) / (kBallastFootHalf - kBallastTopHalf);
    return kBallastTop + (kBallastFoot - kBallastTop) * (std::min)(1.0f, t);
}

// The pieces of all rails, and for each square of the map those that come near
// it. The squares are found by a number made of both their places (hash()), so
// only those with rails take any room; two that share a number share a list.
struct RailNetwork::Grid
{
    struct Piece
    {
        Pnt3f a, b;
        float length = 0.0f; // over the ground
        float tall = 1.0f;   // its section, up and down: more on a slope
        bool first = false, last = false;
    };
    std::vector<Piece> pieces;
    std::vector<uint32_t> start; // of each list in `lists`, and the end of the last
    std::vector<uint32_t> lists;
    uint32_t mask = 0;

    uint32_t hash(int cx, int cz) const
    {
        return (static_cast<uint32_t>(cx) * 73856093u ^ static_cast<uint32_t>(cz) * 19349663u) &
               mask;
    }
    explicit Grid(const std::vector<std::shared_ptr<const Rails>> &all)
    {
        for (const std::shared_ptr<const Rails> &rails : all)
        {
            const std::vector<Rails::Sample> &samples = rails->samples;
            for (size_t i = 0; i + 1 < samples.size(); i += kPiece)
            {
                const size_t to = (std::min)(i + kPiece, samples.size() - 1);
                Piece piece;
                piece.a = samples[i].at;
                piece.b = samples[to].at;
                piece.length = (std::max)(1.0e-3f, across(piece.a, piece.b));
                piece.tall = size(minus(piece.b, piece.a)) / piece.length;
                piece.first = i == 0;
                piece.last = to + 1 == samples.size();
                pieces.push_back(piece);
            }
        }
        struct Near
        {
            int cx, cz;
            uint32_t piece;
        };
        std::vector<Near> near;
        const auto cell = [](float v) { return static_cast<int>(floorf(v / kCell)); };
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            const Piece &p = pieces[i];
            const float wide = Bed::kDeckHalf + kJoint;
            for (int cx = cell((std::min)(p.a.x, p.b.x) - wide);
                 cx <= cell((std::max)(p.a.x, p.b.x) + wide); ++cx)
                for (int cz = cell((std::min)(p.a.z, p.b.z) - wide);
                     cz <= cell((std::max)(p.a.z, p.b.z) + wide); ++cz)
                    near.push_back({cx, cz, static_cast<uint32_t>(i)});
        }
        uint32_t lots = 16;
        while (lots < near.size())
            lots *= 2;
        mask = lots - 1;
        start.assign(static_cast<size_t>(lots) + 1, 0);
        for (const Near &n : near)
            ++start[hash(n.cx, n.cz) + 1];
        for (size_t i = 1; i < start.size(); ++i)
            start[i] += start[i - 1];
        lists.resize(near.size());
        std::vector<uint32_t> next(start.begin(), start.end() - 1);
        for (const Near &n : near)
            lists[next[hash(n.cx, n.cz)]++] = n.piece;
    }
};

const RailNetwork::Grid &RailNetwork::grid() const
{
    if (!m_grid || m_gridVersion != m_version)
    {
        m_grid = std::make_shared<const Grid>(rails());
        m_gridVersion = m_version;
    }
    return *m_grid;
}

template <class Hit> void RailNetwork::tracksAt(float x, float z, Hit hit) const
{
    if (m_edges.empty())
        return;
    const Grid &grid = this->grid();
    const uint32_t list =
        grid.hash(static_cast<int>(floorf(x / kCell)), static_cast<int>(floorf(z / kCell)));
    for (uint32_t i = grid.start[list]; i < grid.start[list + 1]; ++i)
    {
        const Grid::Piece &p = grid.pieces[grid.lists[i]];
        const float wx = (p.b.x - p.a.x) / p.length, wz = (p.b.z - p.a.z) / p.length;
        const float along = (x - p.a.x) * wx + (z - p.a.z) * wz;
        if (along < (p.first ? -kOverrun : -kJoint) ||
            along > p.length + (p.last ? kOverrun : kJoint))
            continue;
        const float on = (std::min)(p.length, (std::max)(0.0f, along));
        const float top = Bed::top((z - p.a.z) * wx - (x - p.a.x) * wz);
        if (top == kNoRails)
            continue;
        const float line = p.a.y + (p.b.y - p.a.y) * on / p.length;
        if (hit(line + Bed::kDeckBottom * p.tall, line + top * p.tall))
            return;
    }
}

float RailNetwork::railSurfaceAt(float x, float y, float z) const
{
    float highest = kNoRails;
    tracksAt(x, z, [&](float, float top) {
        if (top <= y + kStepUp)
            highest = (std::max)(highest, top);
        return false;
    });
    return highest;
}

bool RailNetwork::railSolidAt(float x, float y, float z) const
{
    return railBlocks(x, y, y, z);
}

bool RailNetwork::railBlocks(float x, float low, float high, float z) const
{
    bool blocks = false;
    tracksAt(x, z, [&](float bottom, float top) {
        blocks = low < top && high > bottom;
        return blocks;
    });
    return blocks;
}

std::vector<bool> RailNetwork::connected() const
{
    std::map<int, size_t> number;
    for (size_t i = 0; i < m_anchors.size(); ++i)
        number[m_anchors[i].id] = i;
    std::vector<std::vector<size_t>> beside(m_anchors.size());
    for (const Edge &edge : m_edges)
    {
        beside[number[edge.a]].push_back(number[edge.b]);
        beside[number[edge.b]].push_back(number[edge.a]);
    }
    std::vector<bool> reached(m_anchors.size(), false);
    std::vector<size_t> next;
    if (const auto main = number.find(m_main); main != number.end())
    {
        reached[main->second] = true;
        next.push_back(main->second);
    }
    for (size_t i = 0; i < next.size(); ++i)
        for (size_t other : beside[next[i]])
            if (!reached[other])
            {
                reached[other] = true;
                next.push_back(other);
            }
    return reached;
}

RailNetwork::Spot RailNetwork::spotOn(const Edge &edge, float distance) const
{
    Spot spot;
    const float u = roundf(edge.rails->parameterAt(edge.rails->distanceAt(edge.from) + distance));
    // (room for a train's bend between two anchors, and to aim at either)
    if (u < edge.from + 2.5f)
        spot.anchor = edge.a;
    else if (u > edge.to - 2.5f)
        spot.anchor = edge.b;
    else
    {
        spot.source = edge.rails->source;
        spot.u = u + edge.rails->shift;
    }
    return spot;
}

bool RailNetwork::there(const Spot &spot) const
{
    return spot.anchor >= 0 ? anchor(spot.anchor) != nullptr
                            : spot.source >= 0 && edgeAt(spot.source, spot.u) != nullptr;
}

RailNetwork::Place RailNetwork::at(const Spot &spot) const
{
    if (const Anchor *const on = spot.anchor >= 0 ? anchor(spot.anchor) : nullptr)
        return {on->at, on->way};
    if (const Edge *const on = spot.source >= 0 ? edgeAt(spot.source, spot.u) : nullptr)
        return {on->rails->position(spot.u - on->rails->shift),
                on->rails->tangent(spot.u - on->rails->shift)};
    return {};
}

float RailNetwork::rest(float x, float z) const
{
    const float ground = m_land.ground(x, z);
    return ground > kSeaLevel ? (std::max)(kSea * 0.7f, ground + kOverLand) : kSea;
}

//************************************************************************
//
// * The way from one place to another, on the ground
//========================================================================
RailNetwork::End RailNetwork::endAt(const Spot &spot) const
{
    End end;
    const Place place = at(spot);
    end.at = place.at;
    end.way = place.forward;
    end.known = true;
    end.sides[0] = end.sides[1] = true;
    if (const Anchor *const on = spot.anchor >= 0 ? anchor(spot.anchor) : nullptr)
    {
        end.known = !on->free;
        int used[2] = {0, 0};
        for (const Port &port : ports(on->id))
            ++used[port.side > 0.0f ? 0 : 1];
        // (where rails end they go on, not back beside themselves)
        const bool full = used[0] + used[1] >= kMostWays;
        end.sides[0] = !full && (used[0] == 0 || used[1] > 0);
        end.sides[1] = !full && (used[1] == 0 || used[0] > 0);
    }
    return end;
}

RailNetwork::Way RailNetwork::between(const End &from, const End &to)
{
    Way best;
    if (!from.known && to.known)
    {
        best = between(to, from);
        std::reverse(best.points.begin(), best.points.end());
        std::swap(best.side[0], best.side[1]);
        return best;
    }
    const auto sampled = [](const Bends &bends, float length) {
        std::vector<Pnt3f> points;
        const int count = (std::max)(2, static_cast<int>(lroundf(length / kStep)));
        for (int i = 0; i <= count; ++i)
            points.push_back(bends.at(length * static_cast<float>(i) / static_cast<float>(count)));
        return points;
    };
    if (!from.known)
    {
        const float away = across(from.at, to.at);
        if (away < kShortest)
            return best;
        Bends straight;
        straight.heading = headingOf(minus(to.at, from.at));
        straight.from =
            plus(from.at, Pnt3f(cosf(straight.heading), 0, sinf(straight.heading)), kLead);
        straight.straight = away - 2.0f * kLead;
        best.points = sampled(straight, straight.straight);
        best.cost = away;
        return best;
    }
    Bends chosen;
    float length = 0.0f;
    const auto consider = [&](const Bends &bends, float cut, float sideA, float sideB) {
        // (a wide bend is worth some way round)
        const float all = bends.length();
        const float cost = all * (1.0f + 12.0f / bends.radius);
        if (cost >= best.cost)
            return;
        best.cost = cost;
        best.side[0] = sideA;
        best.side[1] = sideB;
        chosen = bends;
        length = all - cut;
    };
    for (int a = 0; a < 2; ++a)
    {
        if (!from.sides[a])
            continue;
        const float sideA = a == 0 ? 1.0f : -1.0f;
        Bends bends;
        bends.from = plus(from.at, from.way, sideA * kLead);
        bends.heading = headingOf(Pnt3f(from.way.x * sideA, 0.0f, from.way.z * sideA));
        // the middle of the circle to a place's side, going that way
        const auto middle = [&bends](const Pnt3f &p, float heading, float side) {
            return Pnt3f(p.x - side * bends.radius * sinf(heading), 0.0f,
                         p.z + side * bends.radius * cosf(heading));
        };
        for (float radius :
             {200.0f, 160.0f, 130.0f, 100.0f, 80.0f, 65.0f, 52.0f, 42.0f, 34.0f, kTightest})
        {
            bends.radius = radius;
            for (float first : {1.0f, -1.0f})
            {
                bends.side[0] = first;
                const Pnt3f here = middle(bends.from, bends.heading, first);
                if (!to.known)
                {
                    const Pnt3f d = minus(to.at, here);
                    const float away = hypotf(d.x, d.z);
                    if (away < radius)
                        continue;
                    bends.straight = sqrtf(away * away - radius * radius);
                    const float heading = headingOf(d) + atan2f(first * radius, bends.straight);
                    bends.first = turned(first * (heading - bends.heading));
                    bends.second = 0.0f;
                    if (bends.straight > kLead + 0.5f * kStep && bends.first < 1.5f * kPi)
                        consider(bends, kLead, sideA, 1.0f);
                    continue;
                }
                for (int b = 0; b < 2; ++b)
                {
                    if (!to.sides[b])
                        continue;
                    const float sideB = b == 0 ? 1.0f : -1.0f;
                    const Pnt3f end = plus(to.at, to.way, sideB * kLead);
                    const float arrives = headingOf(Pnt3f(-to.way.x * sideB, 0, -to.way.z * sideB));
                    for (float second : {1.0f, -1.0f})
                    {
                        const Pnt3f d = minus(middle(end, arrives, second), here);
                        const float away = hypotf(d.x, d.z);
                        float heading = headingOf(d);
                        bends.straight = away;
                        if (second != first)
                        {
                            if (away < 2.0f * radius)
                                continue;
                            bends.straight = sqrtf(away * away - 4.0f * radius * radius);
                            heading += atan2f(2.0f * first * radius, bends.straight);
                        }
                        bends.side[1] = second;
                        bends.first = turned(first * (heading - bends.heading));
                        bends.second = turned(second * (arrives - heading));
                        if (bends.first < 1.4f * kPi && bends.second < 1.4f * kPi)
                            consider(bends, 0.0f, sideA, sideB);
                    }
                }
            }
        }
    }
    if (length > 1.0f)
        best.points = sampled(chosen, length);
    return best;
}

//************************************************************************
//
// * How high, and what is in the way
//========================================================================
// Evenly from the one end to the other; over what is a little higher, through
// what is much higher; and over other rails.
void RailNetwork::heights(std::vector<Pnt3f> &points, const Pnt3f &a, const Pnt3f &b, float slopeA,
                          float slopeB, const std::vector<float> &over) const
{
    const size_t count = points.size();
    std::vector<float> along(count, 0.0f), even(count), least(count, -1.0e9f), high(count);
    for (size_t i = 1; i < count; ++i)
        along[i] = along[i - 1] + across(points[i], points[i - 1]);
    const float total = (std::max)(1.0f, along.back());
    for (size_t i = 0; i < count; ++i)
    {
        const float t = along[i] / total, t2 = t * t, t3 = t2 * t;
        even[i] = a.y * (2.0f * t3 - 3.0f * t2 + 1.0f) + total * slopeA * (t3 - 2.0f * t2 + t) +
                  b.y * (3.0f * t2 - 2.0f * t3) + total * slopeB * (t3 - t2);
    }
    for (size_t i = 0; i < count;)
    {
        size_t end = i;
        float most = 0.0f;
        for (; end < count; ++end)
        {
            least[end] = rest(points[end].x, points[end].z);
            if (least[end] <= even[end])
                break;
            most = (std::max)(most, least[end] - even[end]);
        }
        if (most > kThrough)
            std::fill(least.begin() + static_cast<std::ptrdiff_t>(i),
                      least.begin() + static_cast<std::ptrdiff_t>(end), -1.0e9f);
        i = end + 1;
    }
    for (size_t i = 0; i < count; ++i)
        least[i] = (std::max)(least[i], over[i]);
    for (size_t i = 0; i < count; ++i)
    {
        float y = -1.0e9f;
        for (size_t k = 0; k < count; ++k)
            y = (std::max)(y, least[k] - kClimb * fabsf(along[i] - along[k]));
        y = (std::min)({y, a.y + kClimb * along[i], b.y + kClimb * (total - along[i])});
        high[i] = (std::max)(even[i], y);
    }
    // rounded off, on from the slopes at its ends
    const auto last = static_cast<int>(count) - 1;
    high.front() = a.y;
    high.back() = b.y;
    for (int pass = 0; pass < 6; ++pass)
    {
        std::vector<float> next = high;
        const auto at = [&](int i) {
            return i < 0      ? a.y + slopeA * kStep * static_cast<float>(i)
                   : i > last ? b.y + slopeB * kStep * static_cast<float>(i - last)
                              : high[static_cast<size_t>(i)];
        };
        for (int i = 1; i < last; ++i)
            next[static_cast<size_t>(i)] =
                (at(i - 2) + at(i - 1) + at(i) + at(i + 1) + at(i + 2)) / 5.0f;
        high.swap(next);
    }
    for (size_t i = 0; i < count; ++i)
        points[i].y = high[i];
}

bool RailNetwork::railsAt(const Pnt3f &p, const Plan &plan, const Pnt3f &a, const Pnt3f &b,
                          float radius, Pnt3f &at, Pnt3f &on) const
{
    // (round where they meet, two ways are close to each other)
    const bool atA = across(p, a) < kPartsIn, atB = !plan.to.none() && across(p, b) < kPartsIn;
    float best = 1.0e9f;
    for (const Edge &edge : m_edges)
    {
        const Rails &rails = *edge.rails;
        if (p.x < rails.low[0] - radius || p.x > rails.high[0] + radius ||
            p.z < rails.low[1] - radius || p.z > rails.high[1] + radius)
            continue;
        const auto first = static_cast<size_t>((edge.from - 1.0f) * static_cast<float>(kSamples));
        const auto last = static_cast<size_t>((edge.to - 1.0f) * static_cast<float>(kSamples));
        for (size_t i = first; i <= last; i += 2)
        {
            const Pnt3f &rail = rails.samples[i].at;
            if (fabsf(rail.x - p.x) > radius || fabsf(rail.z - p.z) > radius ||
                fabsf(rail.y - p.y) >= best || across(rail, p) > radius ||
                (atA && across(rail, a) < kPartsIn) || (atB && across(rail, b) < kPartsIn))
                continue;
            best = fabsf(rail.y - p.y);
            at = rail;
            on = minus(rails.samples[(std::min)(i + 1, rails.samples.size() - 1)].at,
                       rails.samples[i == 0 ? 0 : i - 1].at);
        }
    }
    return best < 1.0e9f;
}

// The edge of the map, or a building.
const char *RailNetwork::outside(const Pnt3f &p, const Pnt3f &before, float inside) const
{
    if (p.x < kWest + inside || p.x > kEast - inside || p.z < kNorth + inside ||
        p.z > kSouth - inside)
        return "There is only open sea out there";
    const Pnt3f d = minus(p, before);
    const float flat = (std::max)(0.01f, hypotf(d.x, d.z));
    for (float side : {-2.4f, 0.0f, 2.4f})
        for (float up : {1.0f, 4.0f})
            if (m_land.builtUp(p.x - d.z / flat * side, p.y + up, p.z + d.x / flat * side))
                return "A building is in the way";
    return nullptr;
}

//************************************************************************
//
// * Rails not laid yet
//========================================================================
RailNetwork::Plan RailNetwork::plan(const Spot &from, const Spot &to) const
{
    Plan plan;
    plan.from = from;
    plan.to = to;
    const End a = endAt(from), b = endAt(to);
    plan.at = b.at;
    if (from == to)
    {
        plan.why = "Point at where it should go";
        plan.trouble = b.at;
        return plan;
    }
    return this->plan(a, b, std::move(plan));
}

RailNetwork::Plan RailNetwork::plan(const Spot &from, const Pnt3f &at) const
{
    Plan plan;
    plan.from = from;
    plan.at = at;
    End b;
    b.at = at;
    b.sides[0] = b.sides[1] = true;
    return this->plan(endAt(from), b, std::move(plan));
}

RailNetwork::Plan RailNetwork::plan(const End &a, const End &b, Plan plan) const
{
    plan.trouble = b.at;
    plan.middle = {a.at, b.at};
    for (const End *end : {&a, &b})
        if (!end->sides[0] && !end->sides[1])
        {
            plan.why = "Four ways are enough for one place";
            plan.trouble = end->at;
            return plan;
        }
    const float away = across(a.at, b.at);
    if (away < kShortest)
    {
        plan.why = "Point a little further away";
        return plan;
    }
    Way way = between(a, b);
    if (way.points.size() < 2)
    {
        plan.why = b.known ? "Too sharp a bend to join from here"
                           : "Too sharp a bend: point further away, or start elsewhere";
        return plan;
    }
    // straight on at both ends, along their ways
    const auto level = [](const Pnt3f &from, const Pnt3f &to) {
        return unit(Pnt3f(to.x - from.x, 0.0f, to.z - from.z));
    };
    const Pnt3f out =
        a.known ? plus(Pnt3f(0, 0, 0), a.way, way.side[0]) : level(a.at, way.points[1]);
    const Pnt3f in = b.known ? plus(Pnt3f(0, 0, 0), b.way, -way.side[1])
                             : level(way.points[way.points.size() - 2], b.at);
    const Pnt3f first = plus(a.at, out, kLead), last = plus(b.at, in, -kLead);
    const auto slope = [](const Pnt3f &on) { return on.y / (std::max)(0.2f, hypotf(on.x, on.z)); };
    const std::vector<Pnt3f> flat = way.points;
    std::vector<float> over(flat.size(), -1.0e9f);
    std::vector<Pnt3f> &points = way.points;
    heights(points, first, last, slope(out), slope(in), over);
    // over the other rails in its way (once more: higher up it may meet others)
    for (int again = 0; again < 2; ++again)
    {
        bool lift = false;
        for (size_t i = 0; i < points.size(); ++i)
        {
            Pnt3f at, on;
            if (!railsAt(points[i], plan, a.at, b.at, kRamp, at, on) ||
                fabsf(at.y - points[i].y) >= kFreeOver + 1.0f)
                continue;
            over[i] = (std::max)(over[i], at.y + kOverRails);
            lift = true;
        }
        if (!lift)
            break;
        std::vector<Pnt3f> higher = flat;
        heights(higher, first, last, slope(out), slope(in), over);
        points.swap(higher);
    }
    const auto measured = [](const std::vector<Pnt3f> &all) {
        float sum = 0.0f;
        for (size_t i = 1; i < all.size(); ++i)
            sum += size(minus(all[i], all[i - 1]));
        return sum;
    };
    plan.middle = points;
    plan.middle.insert(plan.middle.begin(), a.at);
    plan.middle.push_back(b.at);
    plan.length = measured(plan.middle);
    plan.spans = (std::max)(1, static_cast<int>(ceilf(plan.length / kReach - 0.05f)));

    // its control points: those at the ends, and evenly between
    plan.points = {plus(a.at, out, -kLead), a.at, first};
    const float inner = measured(points);
    const int count = (std::max)(1, static_cast<int>(lroundf(inner / kLead)));
    float gone = 0.0f;
    size_t at = 1;
    for (int i = 1; i < count; ++i)
    {
        const float wanted = inner * static_cast<float>(i) / static_cast<float>(count);
        while (at + 1 < points.size() && gone + size(minus(points[at], points[at - 1])) < wanted)
        {
            gone += size(minus(points[at], points[at - 1]));
            ++at;
        }
        const Pnt3f d = minus(points[at], points[at - 1]);
        plan.points.push_back(plus(points[at - 1], d,
                                   (std::min)(1.0f, (wanted - gone) / (std::max)(0.01f, size(d)))));
    }
    plan.points.push_back(last);
    plan.points.push_back(b.at);
    plan.points.push_back(plus(b.at, in, kLead));

    // what is in its way
    const auto refuse = [&plan](const char *why, const Pnt3f &where) {
        if (!plan.why)
        {
            plan.why = why;
            plan.trouble = where;
        }
    };
    if (plan.length > kFurthest)
        refuse("Too far for one go", b.at);
    else if (plan.length > 5.0f * away + 300.0f)
        refuse("Too sharp a bend to join from here", b.at);
    const std::vector<Pnt3f> &all = plan.middle;
    float worst = 0.0f;
    Pnt3f steepAt = b.at;
    bool alone = false;
    for (size_t i = 1; i < all.size(); ++i)
    {
        const Pnt3f d = minus(all[i], all[i - 1]);
        const float steep = fabsf(d.y) / (std::max)(0.1f, hypotf(d.x, d.z));
        if (steep > worst)
        {
            worst = steep;
            steepAt = all[i];
        }
        if (const char *const why = outside(all[i], all[i - 1], 0.0f))
            refuse(why, all[i]);
        Pnt3f rail, on;
        if (railsAt(all[i], plan, a.at, b.at, kBeside, rail, on) &&
            fabsf(rail.y - all[i].y) < kFreeOver)
        {
            // (across them on the level is as good as over them)
            const float turn = fabsf(on.x * d.z - on.z * d.x) /
                               (std::max)(1.0e-3f, hypotf(on.x, on.z) * hypotf(d.x, d.z));
            if (turn < 0.5f || fabsf(rail.y - all[i].y) > 1.2f)
                refuse("Other rails are in the way: higher, or join them", all[i]);
        }
        // two rails on one and the same way?
        if (plan.to.none() ? i + 1 == all.size() : !alone)
        {
            Plan nowhere;
            const Pnt3f beyond(1.0e9f, 0.0f, 1.0e9f);
            alone = !railsAt(all[i], nowhere, beyond, beyond, 0.8f * kBeside, rail, on) ||
                    fabsf(rail.y - all[i].y) >= kFreeOver;
        }
    }
    if (!alone)
        refuse("There are rails there already", b.at);
    plan.steepest = worst;
    if (worst > kSteepest)
        refuse("Too steep: point further away, or [Wheel] another height", steepAt);
    return plan;
}

// Is there a way on from its end? (Not right in front of a tower, say.)
bool RailNetwork::leadsOn(const Plan &plan) const
{
    if (!plan.to.none() || plan.middle.size() < 2)
        return true;
    End end;
    end.at = plan.middle.back();
    end.way = unit(minus(end.at, plan.middle[plan.middle.size() - 2]));
    end.known = true;
    end.sides[0] = true;
    const float heading = headingOf(end.way);
    for (float turn : {0.0f, 0.7f, -0.7f, 1.4f, -1.4f})
    {
        End next;
        next.at = plus(end.at, Pnt3f(cosf(heading + turn), 0.0f, sinf(heading + turn)), 130.0f);
        const Way on = between(end, next);
        bool open = on.points.size() > 1;
        for (size_t i = 1; open && i < on.points.size(); ++i)
            open =
                !outside(Pnt3f(on.points[i].x, end.at.y, on.points[i].z), on.points[i - 1], 40.0f);
        if (open)
            return true;
    }
    return false;
}

RailNetwork::Plan RailNetwork::planAbout(const Spot &from, const Pnt3f &wish, float raise) const
{
    // (along the edge of the map rather than up to it)
    constexpr float kInside = 130.0f;
    const Pnt3f to((std::min)(kEast - kInside, (std::max)(kWest + kInside, wish.x)), 0.0f,
                   (std::min)(kSouth - kInside, (std::max)(kNorth + kInside, wish.z)));
    const Pnt3f start = at(from).at;
    const auto towards = [&](float x, float z) {
        const float reach = 0.42f * (std::max)(0.0f, hypotf(x - start.x, z - start.z) - 25.0f);
        const float y = (std::min)(rest(x, z), 125.0f) + raise;
        return plan(from, Pnt3f(x, (std::min)(start.y + reach, (std::max)(start.y - reach, y)), z));
    };
    Plan wanted = towards(to.x, to.z);
    if (wanted.ok() && leadsOn(wanted))
        return wanted;
    const float dx = to.x - start.x, dz = to.z - start.z;
    for (float shorter : {1.0f, 0.6f})
        for (float turn : {0.0f, 0.2f, -0.2f, 0.42f, -0.42f, 0.7f, -0.7f, 1.1f, -1.1f, 1.6f, -1.6f})
        {
            const float c = cosf(turn) * shorter, s = sinf(turn) * shorter;
            Plan other = towards(start.x + dx * c - dz * s, start.z + dx * s + dz * c);
            if (!other.ok())
                continue;
            if (leadsOn(other))
                return other;
            if (!wanted.ok()) // (better than nothing)
                wanted = std::move(other);
        }
    return wanted;
}

//************************************************************************
//
// * Laying and taking away
//========================================================================
int RailNetwork::newAnchor(const Pnt3f &at, const Pnt3f &way)
{
    Anchor anchor;
    anchor.id = m_next++;
    anchor.at = at;
    anchor.way = unit(way);
    m_anchors.push_back(anchor);
    return anchor.id;
}

std::shared_ptr<const RailNetwork::Rails> RailNetwork::makeRails(std::vector<Pnt3f> points,
                                                                 bool old)
{
    const auto rails = std::make_shared<Rails>();
    rails->id = rails->source = m_next++;
    rails->old = old;
    rails->points = std::move(points);
    measure(*rails);
    return rails;
}

void RailNetwork::newEdge(std::shared_ptr<const Rails> rails, float from, float to, int a, int b)
{
    Edge edge;
    edge.id = m_next++;
    edge.from = from;
    edge.to = to;
    edge.a = a;
    edge.b = b;
    const auto side = [&](int id, const Pnt3f &leaves) {
        const Pnt3f &way = anchor(id)->way;
        return leaves.x * way.x + leaves.y * way.y + leaves.z * way.z < 0.0f ? -1.0f : 1.0f;
    };
    const Pnt3f back = rails->tangent(to);
    edge.sideA = side(a, rails->tangent(from));
    edge.sideB = side(b, Pnt3f(-back.x, -back.y, -back.z));
    edge.rails = std::move(rails);
    m_edges.push_back(std::move(edge));
}

int RailNetwork::addOld(const Pnt3f &at, const Pnt3f &way, bool free)
{
    const int id = newAnchor(at, way);
    m_anchors.back().old = true;
    m_anchors.back().free = free;
    ++m_version;
    return id;
}

int RailNetwork::addOld(int a, int b, const std::vector<Pnt3f> &points)
{
    std::shared_ptr<const Rails> rails = makeRails(points, true);
    const float last = rails->last();
    newEdge(std::move(rails), 1.0f, last, a, b);
    ++m_version;
    return m_edges.back().id;
}

int RailNetwork::anchorOnOld(const Pnt3f &at)
{
    constexpr float kOn = 0.5f;
    const auto off = [&at](const Pnt3f &p) {
        return sqrtf((p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y) +
                     (p.z - at.z) * (p.z - at.z));
    };
    for (const Anchor &anchor : m_anchors)
        if (anchor.old && off(anchor.at) < kOn)
            return anchor.id;
    Spot spot;
    float least = kOn;
    for (const Edge &edge : m_edges)
    {
        const Rails &rails = *edge.rails;
        if (!rails.old || at.x < rails.low[0] - kOn || at.x > rails.high[0] + kOn ||
            at.z < rails.low[1] - kOn || at.z > rails.high[1] + kOn)
            continue;
        for (float u = edge.from; u <= edge.to; u += 1.0f)
            if (const float d = off(rails.position(u)); d < least)
            {
                least = d;
                spot.source = rails.source;
                spot.u = u + rails.shift;
            }
    }
    if (spot.none())
        return -1;
    const int id = anchorFor(spot);
    find(id)->old = true;
    ++m_version;
    return id;
}

int RailNetwork::anchorFor(const Spot &spot)
{
    if (spot.anchor >= 0)
        return spot.anchor;
    const Edge *const on = edgeAt(spot.source, spot.u);
    const Edge whole = *on;
    const float u = spot.u - whole.rails->shift;
    const int id = newAnchor(whole.rails->position(u), whole.rails->tangent(u));
    m_edges.erase(m_edges.begin() + (on - m_edges.data()));
    newEdge(whole.rails, whole.from, u, whole.a, id);
    newEdge(whole.rails, u, whole.to, id, whole.b);
    return id;
}

int RailNetwork::add(const Plan &plan)
{
    if (!plan.ok() || !there(plan.from) || (!plan.to.none() && !there(plan.to)))
        return -1;
    const int a = anchorFor(plan.from);
    const size_t knots = plan.points.size() - 3;
    const auto on = [](const Pnt3f &p, const Pnt3f &q) { return unit(minus(q, p)); };
    const Pnt3f in = on(plan.points[knots], plan.points[knots + 1]);
    const int b = plan.to.none() ? newAnchor(plan.at, in) : anchorFor(plan.to);
    if (Anchor *const free = find(a); free->free)
    {
        free->way = on(plan.points[0], plan.points[1]);
        free->free = false;
    }
    if (Anchor *const free = find(b); free->free)
    {
        free->way = in;
        free->free = false;
    }
    // with anchors on a long way (the curve is the same one: three of its
    // control points are in both pieces)
    const auto spans = static_cast<size_t>(plan.spans);
    int before = a;
    for (size_t i = 0; i < spans; ++i)
    {
        const size_t first = knots * i / spans, last = knots * (i + 1) / spans;
        std::shared_ptr<const Rails> rails =
            makeRails({plan.points.begin() + static_cast<std::ptrdiff_t>(first),
                       plan.points.begin() + static_cast<std::ptrdiff_t>(last) + 3},
                      false);
        const float end = rails->last();
        const int after = i + 1 == spans ? b : newAnchor(rails->position(end), rails->tangent(end));
        newEdge(std::move(rails), 1.0f, end, before, after);
        before = after;
    }
    ++m_version;
    return b;
}

int RailNetwork::addFlag(const Pnt3f &at)
{
    if (outside(at, at, 10.0f))
        return -1;
    const int id = newAnchor(at, Pnt3f(1.0f, 0.0f, 0.0f));
    m_anchors.back().free = m_anchors.back().flag = true;
    ++m_version;
    return id;
}

const char *RailNetwork::removeEdge(int id)
{
    const Edge *const gone = edge(id);
    if (!gone)
        return "There is nothing there";
    if (gone->rails->old)
        return "The old line stays: build on from it";
    m_edges.erase(m_edges.begin() + (gone - m_edges.data()));
    tidy();
    return nullptr;
}

const char *RailNetwork::removeAnchor(int id)
{
    Anchor *const gone = find(id);
    if (!gone)
        return "There is nothing there";
    const auto own = [id](const Edge &edge) {
        return (edge.a == id || edge.b == id) && !edge.rails->old;
    };
    if (gone->old && std::none_of(m_edges.begin(), m_edges.end(), own))
        return "The old line stays: build on from it";
    gone->flag = false;
    m_edges.erase(std::remove_if(m_edges.begin(), m_edges.end(), own), m_edges.end());
    tidy();
    return nullptr;
}

void RailNetwork::tidy()
{
    for (size_t i = m_anchors.size(); i-- > 0;)
    {
        Anchor &anchor = m_anchors[i];
        const std::vector<Port> at = ports(anchor.id);
        if (at.empty())
        {
            if (anchor.old || anchor.flag)
                anchor.free = true; // (it may be left any way again)
            else
                m_anchors.erase(m_anchors.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        if (anchor.old || at.size() != 2 || at[0].edge == at[1].edge)
            continue;
        // no fork any more: one edge again
        const Edge *first = edge(at[0].edge), *second = edge(at[1].edge);
        if (first->b != anchor.id)
            std::swap(first, second);
        if (first->rails != second->rails || first->b != anchor.id || first->to != second->from)
            continue;
        const Edge a = *first, b = *second;
        const int dead = anchor.id;
        m_edges.erase(std::remove_if(m_edges.begin(), m_edges.end(),
                                     [&](const Edge &e) { return e.id == a.id || e.id == b.id; }),
                      m_edges.end());
        newEdge(a.rails, a.from, b.to, a.a, b.b);
        m_anchors.erase(std::find_if(m_anchors.begin(), m_anchors.end(),
                                     [dead](const Anchor &other) { return other.id == dead; }));
    }
    // rails whose edges are not all there any more: only as much as those need
    for (const std::shared_ptr<const Rails> &whole : rails())
    {
        std::vector<Edge *> on;
        for (Edge &edge : m_edges)
            if (edge.rails == whole)
                on.push_back(&edge);
        std::sort(on.begin(), on.end(),
                  [](const Edge *a, const Edge *b) { return a->from < b->from; });
        for (size_t i = 0; i < on.size();)
        {
            size_t end = i + 1;
            while (end < on.size() && on[end]->from == on[end - 1]->to)
                ++end;
            const float from = on[i]->from, to = on[end - 1]->to;
            if (from > 1.0f || to < whole->last())
            {
                const auto part = std::make_shared<Rails>();
                part->id = m_next++;
                part->source = whole->source;
                part->old = whole->old;
                part->shift = whole->shift + from - 1.0f;
                part->points.assign(whole->points.begin() + static_cast<std::ptrdiff_t>(from) - 1,
                                    whole->points.begin() + static_cast<std::ptrdiff_t>(to) + 2);
                measure(*part);
                for (size_t k = i; k < end; ++k)
                {
                    on[k]->rails = part;
                    on[k]->from -= from - 1.0f;
                    on[k]->to -= from - 1.0f;
                }
            }
            i = end;
        }
    }
    ++m_version;
}

bool RailNetwork::State::covers(int source, float from, float to) const
{
    for (float u = from; u < to + 0.25f; u += 0.25f)
        if (std::none_of(edges.begin(), edges.end(), [&](const Edge &edge) {
                const float at = (std::min)(u, to) - edge.rails->shift;
                return edge.rails->source == source && at >= edge.from - 1.0e-3f &&
                       at <= edge.to + 1.0e-3f;
            }))
            return false;
    return true;
}

void RailNetwork::restore(const State &state)
{
    m_anchors = state.anchors;
    m_edges = state.edges;
    ++m_version;
}

//************************************************************************
//
// * As text
//========================================================================
std::string RailNetwork::save() const
{
    std::ostringstream text;
    text.precision(9);
    text << kFormat << ' ' << m_main << '\n';
    for (const Anchor &a : m_anchors)
        text << "anchor " << a.id << ' ' << a.at.x << ' ' << a.at.y << ' ' << a.at.z << ' '
             << a.way.x << ' ' << a.way.y << ' ' << a.way.z << ' ' << (a.free ? 1 : 0) << ' '
             << (a.old ? 1 : 0) << ' ' << (a.flag ? 1 : 0) << '\n';
    for (const std::shared_ptr<const Rails> &r : rails())
    {
        text << "curve " << r->id << ' ' << r->source << ' ' << r->shift << ' ' << (r->old ? 1 : 0)
             << ' ' << r->points.size();
        for (const Pnt3f &p : r->points)
            text << ' ' << p.x << ' ' << p.y << ' ' << p.z;
        text << '\n';
    }
    for (const Edge &e : m_edges)
        text << "edge " << e.id << ' ' << e.rails->id << ' ' << e.from << ' ' << e.to << ' ' << e.a
             << ' ' << e.b << ' ' << e.sideA << ' ' << e.sideB << '\n';
    return text.str();
}

bool RailNetwork::load(const std::string &text)
{
    RailNetwork read;
    std::map<int, std::shared_ptr<const Rails>> curves;
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line.rfind(kFormat, 0) != 0)
        return false;
    std::istringstream(line.substr(std::string(kFormat).size())) >> read.m_main;
    const auto sound = [](const Pnt3f &p) {
        return p.x > kWest - 200.0f && p.x < kEast + 200.0f && p.z > kNorth - 200.0f &&
               p.z < kSouth + 200.0f && fabsf(p.y) < 1000.0f;
    };
    const auto taken = [&read](int id) {
        read.m_next = (std::max)(read.m_next, id + 1);
        return id > 0 && id < 1 << 30;
    };
    while (std::getline(lines, line))
    {
        std::istringstream words(line);
        std::string what;
        words >> what;
        if (what == "anchor")
        {
            Anchor a;
            words >> a.id >> a.at.x >> a.at.y >> a.at.z >> a.way.x >> a.way.y >> a.way.z >>
                a.free >> a.old >> a.flag;
            if (!words || !taken(a.id) || read.find(a.id) || !sound(a.at) ||
                !(fabsf(size(a.way) - 1.0f) <= 0.01f))
                return false;
            read.m_anchors.push_back(a);
        }
        else if (what == "curve")
        {
            const auto r = std::make_shared<Rails>();
            size_t count = 0;
            words >> r->id >> r->source >> r->shift >> r->old >> count;
            if (!words || !std::isfinite(r->shift) || !taken(r->id) || !taken(r->source) ||
                count < 4 || count > 200 || curves.count(r->id) != 0)
                return false;
            r->points.resize(count);
            for (Pnt3f &p : r->points)
            {
                words >> p.x >> p.y >> p.z;
                if (!words || !sound(p))
                    return false;
            }
            measure(*r);
            curves[r->id] = r;
        }
        else if (what == "edge")
        {
            Edge e;
            int rails = 0;
            words >> e.id >> rails >> e.from >> e.to >> e.a >> e.b >> e.sideA >> e.sideB;
            const auto curve = curves.find(rails);
            if (!words || !taken(e.id) || read.edge(e.id) || curve == curves.end() ||
                !read.find(e.a) || !read.find(e.b) || e.from < 1.0f || e.to <= e.from ||
                e.to > curve->second->last() || fabsf(e.sideA) != 1.0f || fabsf(e.sideB) != 1.0f ||
                e.from != floorf(e.from) || e.to != floorf(e.to))
                return false;
            e.rails = curve->second;
            read.m_edges.push_back(std::move(e));
        }
    }
    if (!read.find(read.m_main) || read.m_edges.empty())
        return false;
    m_anchors = std::move(read.m_anchors);
    m_edges = std::move(read.m_edges);
    m_main = read.m_main;
    m_next = (std::max)(m_next, read.m_next);
    ++m_version;
    return true;
}
