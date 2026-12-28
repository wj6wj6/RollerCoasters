/************************************************************************
     File:        JourneyLine.cpp

     Comment:     See JourneyLine.h.

*************************************************************************/

#include "JourneyLine.h"

#include <math.h>

#include <algorithm>
#include <limits>

namespace
{
constexpr float kPi = 3.14159265f;
constexpr float kStep = 5.0f;     // between the points a piece is worked out at
constexpr float kSpacing = 10.0f; // about, between its control points
constexpr float kShortest = 30.0f;
constexpr float kOverLand = 3.0f;  // rails over the ground
constexpr float kHighest = 125.0f; // the land higher than this is gone through
constexpr float kOverRails = 9.0f; // the line crosses itself so high
constexpr float kSeaLevel = -1.0f;
constexpr int kSamples = 12; // a control point's stretch

Pnt3f minus(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

float size(const Pnt3f &v)
{
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

float across(float ax, float az, float bx, float bz)
{
    return sqrtf((ax - bx) * (ax - bx) + (az - bz) * (az - bz));
}

float smooth(float t)
{
    t = (std::min)(1.0f, (std::max)(0.0f, t));
    return t * t * (3.0f - 2.0f * t);
}
} // namespace

// Up for a little over half, down much steeper, and level to run on.
float JourneyLine::hill(float t)
{
    return t < 0.54f ? smooth(t / 0.54f) : 1.0f - smooth((t - 0.54f) / 0.32f);
}

//************************************************************************
//
// * Along the line
//========================================================================
void JourneyLine::measure(float fromU)
{
    while (!m_samples.empty() && m_samples.back().u > fromU - 1.0e-3f)
        m_samples.pop_back();
    const float step = 1.0f / static_cast<float>(kSamples);
    const float from = m_samples.empty() ? m_track.firstU() : m_samples.back().u + step;
    const int count = static_cast<int>(lroundf((m_track.lastU() - from) / step));
    for (int i = 0; i <= count; ++i)
    {
        Sample s;
        s.u = from + static_cast<float>(i) * step;
        s.at = m_track.evaluatePosition(s.u);
        if (!m_samples.empty())
            s.distance = m_samples.back().distance + size(minus(s.at, m_samples.back().at));
        m_samples.push_back(s);
    }
}

JourneyLine::Place JourneyLine::place(float distance) const
{
    Place place;
    if (m_samples.size() < 2)
        return place;
    const auto next = std::upper_bound(m_samples.begin() + 1, m_samples.end() - 1, distance,
                                       [](float d, const Sample &s) { return d < s.distance; });
    const Sample &a = *(next - 1), &b = *next;
    const float span = (std::max)(1.0e-4f, b.distance - a.distance);
    const float t = (std::min)(1.0f, (std::max)(0.0f, (distance - a.distance) / span));
    place.u = a.u + (b.u - a.u) * t;
    place.at = m_track.evaluatePosition(place.u);
    place.forward = m_track.evaluateTangent(
        (std::min)(m_track.lastU() - 0.002f, (std::max)(m_track.firstU() + 0.002f, place.u)));
    return place;
}

float JourneyLine::distanceAt(float u) const
{
    if (m_samples.size() < 2)
        return 0.0f;
    const auto next = std::upper_bound(m_samples.begin() + 1, m_samples.end() - 1, u,
                                       [](float v, const Sample &s) { return v < s.u; });
    const Sample &a = *(next - 1), &b = *next;
    const float t = (std::min)(1.0f, (std::max)(0.0f, (u - a.u) / (b.u - a.u)));
    return a.distance + (b.distance - a.distance) * t;
}

Pnt3f JourneyLine::endForward() const
{
    return place(length()).forward;
}

float JourneyLine::lastPieceStart() const
{
    return m_pieces.back().from;
}

std::vector<float> JourneyLine::lastPath() const
{
    std::vector<float> path;
    const float from = pieces() > 0 ? m_pieces.back().from - 6.0f : 0.0f;
    // (the old rails it joins have trestles of their own)
    const float to = m_pieces.back().joins ? oldPointAt(0) : length();
    float last = -10.0f;
    for (const Sample &s : m_samples)
        if (s.distance >= from && s.distance <= to && s.distance - last >= 0.9f)
        {
            last = s.distance;
            path.insert(path.end(), {s.at.x, s.at.y, s.at.z});
        }
    return path;
}

std::vector<float> JourneyLine::wholePath() const
{
    std::vector<float> path;
    path.reserve(m_samples.size() * 3);
    for (const Sample &s : m_samples)
        path.insert(path.end(), {s.at.x, s.at.y, s.at.z});
    return path;
}

//************************************************************************
//
// * Laying and taking away
//========================================================================
// The last control point only says which way the line ends: it makes room
// for the new ones, and there is a new one after them.
void JourneyLine::append(const std::vector<Pnt3f> &points)
{
    std::vector<ControlPoint> &all = m_track.points;
    if (!all.empty())
        all.pop_back();
    for (const Pnt3f &p : points)
        all.push_back(ControlPoint(p));
    const Pnt3f &a = all[all.size() - 2].pos, &b = all.back().pos;
    all.push_back(ControlPoint(Pnt3f(2.0f * b.x - a.x, 2.0f * b.y - a.y, 2.0f * b.z - a.z)));
}

void JourneyLine::start(const Land &land, const Pnt3f &from, float heading, float howLong,
                        std::vector<Station> stations)
{
    m_land = land;
    m_stations = std::move(stations);
    m_track.points.clear();
    m_track.open = true;
    m_track.trainU = 1.0f;
    m_pieces.clear();
    m_samples.clear();
    const int count = static_cast<int>(howLong / kSpacing);
    std::vector<Pnt3f> points;
    for (int i = -1; i <= count; ++i)
    {
        const float s = static_cast<float>(i) * kSpacing;
        const float down = smooth((s - 30.0f) / (howLong - 40.0f));
        points.push_back(Pnt3f(from.x + cosf(heading) * s, from.y + (kSea - from.y) * down,
                               from.z + sinf(heading) * s));
    }
    append(points);
    m_pieces.push_back(Piece());
    measure(0.0f);
    m_old = Old();
    m_oldRails[0].clear();
    m_oldRails[1].clear();
    m_oldWhole.clear();
    m_way = 0;
    m_oldFirst = 0;
}

void JourneyLine::add(const Plan &plan)
{
    if (!plan.ok())
        return;
    Piece piece;
    piece.part = plan.part;
    piece.target = plan.target;
    piece.level = plan.level;
    piece.firstPoint = m_track.points.size() - 1;
    piece.station = plan.station;
    piece.joins = plan.joins;
    piece.from = length();
    // (the point past the end moves: the last stretch a little with it)
    const float from = m_track.lastU() - 1.0f;
    append(plan.points);
    if (plan.joins)
    {
        // (the piece ends in its first point)
        const std::vector<Pnt3f> &old = m_old.ways[m_way];
        m_oldFirst = m_track.points.size() - 2;
        append(std::vector<Pnt3f>(old.begin() + 1, old.end()));
    }
    measure(from);
    m_pieces.push_back(piece);
}

bool JourneyLine::removeLast()
{
    if (pieces() < 1)
        return false;
    std::vector<ControlPoint> &all = m_track.points;
    all.resize(m_pieces.back().firstPoint);
    if (m_pieces.back().joins)
    {
        m_oldFirst = 0;
        m_way = 0; // (straight on, until it is said again)
    }
    m_pieces.pop_back();
    const Pnt3f last = all.back().pos;
    all.pop_back();
    all.push_back(ControlPoint()); // (append() takes it away)
    append({last});
    measure(m_track.lastU() - 1.0f);
    return true;
}

//************************************************************************
//
// * The old line
//========================================================================
namespace
{
// Points with the two that only say which way it goes at its ends.
std::vector<ControlPoint> withEnds(const std::vector<Pnt3f> &points, size_t from, size_t to)
{
    std::vector<ControlPoint> all;
    const auto past = [](const Pnt3f &end, const Pnt3f &before) {
        return ControlPoint(
            Pnt3f(2.0f * end.x - before.x, 2.0f * end.y - before.y, 2.0f * end.z - before.z));
    };
    all.push_back(past(points[from], points[from + 1]));
    for (size_t i = from; i <= to; ++i)
        all.push_back(ControlPoint(points[i]));
    all.push_back(past(points[to], points[to - 1]));
    return all;
}
} // namespace

void JourneyLine::setOld(Old old)
{
    m_old = std::move(old);
    m_way = 0;
    m_oldFirst = 0;
    const auto points = [this](int way, bool whole) {
        const std::vector<float> path = oldPath(way, whole);
        std::vector<Pnt3f> at;
        for (size_t i = 0; i + 2 < path.size(); i += 12) // (every four units or so)
            at.emplace_back(path[i], path[i + 1], path[i + 2]);
        return at;
    };
    m_oldRails[0] = points(0, false);
    m_oldRails[1] = points(1, false);
    m_oldWhole = points(0, true);
}

std::vector<float> JourneyLine::oldPath(int way, bool whole) const
{
    CTrack track;
    track.open = true;
    const std::vector<Pnt3f> &points = m_old.ways[way];
    track.points = whole ? withEnds(points, 0, points.size() - 1)
                         : withEnds(points, static_cast<size_t>(m_old.fork) - 1,
                                    static_cast<size_t>(m_old.join) + 1);
    std::vector<float> path;
    Pnt3f last;
    for (float u = track.firstU(); u < track.lastU(); u += 1.0f / kSamples)
    {
        const Pnt3f at = track.evaluatePosition(u);
        if (!path.empty() && size(minus(at, last)) < 0.9f)
            continue;
        last = at;
        path.insert(path.end(), {at.x, at.y, at.z});
    }
    return path;
}

std::vector<std::vector<ControlPoint>> JourneyLine::sidings() const
{
    std::vector<std::vector<ControlPoint>> out;
    if (!hasOld())
        return out;
    if (!joined())
        out.push_back(withEnds(m_old.ways[m_way], 0, m_old.ways[m_way].size() - 1));
    // The way not gone, from a little before the two part: a hair lower, so
    // that where they are one the sleepers do not flicker through each other.
    std::vector<ControlPoint> other =
        withEnds(m_old.ways[1 - m_way], static_cast<size_t>(m_old.fork) - 1,
                 static_cast<size_t>(m_old.join) + 1);
    for (ControlPoint &point : other)
        point.pos.y -= 0.03f;
    out.push_back(std::move(other));
    return out;
}

void JourneyLine::setWay(int way)
{
    if (way < 0 || way > 1 || way == m_way || !hasOld())
        return;
    m_way = way;
    if (!joined())
        return;
    const float before = length();
    for (size_t i = 0; i < m_old.ways[way].size(); ++i)
        m_track.points[m_oldFirst + i].pos = m_old.ways[way][i];
    measure(static_cast<float>(m_oldFirst + m_old.fork) - 2.0f);
    for (Piece &piece : m_pieces)
        if (piece.firstPoint > m_oldFirst)
            piece.from += length() - before;
}

// Pointed at the old rails, or past where they begin in about their
// direction, that is where it goes: nobody has to aim at their very end.
bool JourneyLine::meansOld(const Pnt3f &target) const
{
    if (!hasOld() || joined())
        return false;
    const Pnt3f from = end(), &first = m_old.ways[0].front();
    const float away = across(first.x, first.z, from.x, from.z);
    if (away > kReach || away < kShortest)
        return false;
    for (const std::vector<Pnt3f> *rails : {&m_oldWhole, &m_oldRails[1]})
        for (const Pnt3f &at : *rails)
            if (across(at.x, at.z, target.x, target.z) < 24.0f)
                return true;
    const float tx = target.x - from.x, tz = target.z - from.z;
    const float reach = sqrtf(tx * tx + tz * tz);
    const float same =
        (tx * (first.x - from.x) + tz * (first.z - from.z)) / (std::max)(1.0f, reach * away);
    return reach > away - kStationReach && same > 0.88f;
}

// From the line's end into the old rails, along both: a cubic (Hermite).
void JourneyLine::planJoin(Plan &plan) const
{
    plan.part = Part::Rails;
    plan.joins = true;
    const Pnt3f a = end(), b = m_old.ways[0][0], on = endForward();
    const Pnt3f to = minus(m_old.ways[0][1], b);
    const float away = size(minus(b, a)), each = size(to);
    const int count = (std::max)(4, static_cast<int>(lroundf(away / kStep)));
    std::vector<Pnt3f> points;
    for (int i = 0; i <= count; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        const float t2 = t * t, t3 = t2 * t;
        const float h1 = 2.0f * t3 - 3.0f * t2 + 1.0f, h2 = away * (t3 - 2.0f * t2 + t);
        const float h3 = 1.0f - h1, h4 = away * (t3 - t2) / each;
        points.push_back(Pnt3f(a.x * h1 + on.x * h2 + b.x * h3 + to.x * h4,
                               a.y * h1 + on.y * h2 + b.y * h3 + to.y * h4,
                               a.z * h1 + on.z * h2 + b.z * h3 + to.z * h4));
    }
    bool sharp = false, steep = false;
    for (size_t i = 1; i < points.size(); ++i)
    {
        const Pnt3f d = minus(points[i], points[i - 1]);
        steep = steep || fabsf(d.y) > 1.3f * kSlope * size(d);
        if (i < 2)
            continue;
        const Pnt3f c = minus(points[i - 1], points[i - 2]);
        const float turn = fabsf(atan2f(c.x * d.z - c.z * d.x, c.x * d.x + c.z * d.z));
        sharp = sharp || turn * 30.0f > size(d);
    }
    spaced(plan, points);
    plan.why = sharp   ? "Too sharp a bend into the old rails"
               : steep ? "Too steep into the old rails"
                       : blocked(points, true, false);
}

//************************************************************************
//
// * The way to a place
//========================================================================
std::vector<Pnt3f> JourneyLine::way(const Pnt3f &from, float heading, float tx, float tz,
                                    float least, bool wide) const
{
    std::vector<Pnt3f> points;
    const float fx = cosf(heading), fz = sinf(heading);
    const float ahead = (tx - from.x) * fx + (tz - from.z) * fz;
    const float beside = (tz - from.z) * fx - (tx - from.x) * fz; // + towards +z of +x
    const float distance = sqrtf(ahead * ahead + beside * beside);
    if (distance < 1.0f)
        return points;
    const float side = beside < 0.0f ? -1.0f : 1.0f;
    float turn = 0.0f, straight = distance, radius = 1.0f;
    if (fabsf(beside) > 0.4f || ahead < 0.0f)
    {
        // As wide a bend as leaves some straight after it.
        const float widest = (std::min)(130.0f, (std::max)(40.0f, distance * 0.55f));
        const float narrowest = wide ? 60.0f : 34.0f;
        bool found = false;
        for (radius = (std::max)(widest, narrowest); radius >= narrowest && !found; radius -= 3.0f)
        {
            // from the bend's middle to the target, in the frame of the start
            const float mx = ahead, mz = fabsf(beside) - radius;
            const float away = sqrtf(mx * mx + mz * mz);
            if (away < radius * 1.02f)
                continue;
            straight = sqrtf(away * away - radius * radius);
            turn = atan2f(mz, mx) + kPi * 0.5f - acosf(radius / away);
            turn -= floorf(turn / (2.0f * kPi)) * 2.0f * kPi;
            found = turn < 1.2f * kPi || turn > 2.0f * kPi - 0.01f;
            if (found)
                break;
        }
        if (!found)
        {
            // Behind, or beside and near: a third of the way round towards
            // it, from where the next piece gets there.
            if (distance < 25.0f)
                return points;
            radius = narrowest + 6.0f;
            turn = 0.67f * kPi;
            straight = 0.0f;
        }
        if (turn > 1.5f * kPi)
            turn = 0.0f;
    }
    const float bend = turn * radius;
    const float total = (std::min)(kReach, (std::max)(least, bend + straight));
    const int count = (std::max)(2, static_cast<int>(lroundf(total / kStep)));
    for (int i = 0; i <= count; ++i)
    {
        const float s = total * static_cast<float>(i) / static_cast<float>(count);
        const float a = (std::min)(s, bend) / radius;
        const float on = (std::max)(0.0f, s - bend);
        const float x = radius * sinf(a) + on * cosf(a);
        const float z = side * (radius * (1.0f - cosf(a)) + on * sinf(a));
        points.push_back(Pnt3f(from.x + x * fx - z * fz, from.y, from.z + x * fz + z * fx));
    }
    return points;
}

float JourneyLine::ownRails(float x, float z, float gone) const
{
    float highest = -1.0e9f;
    for (size_t i = 0; i < m_samples.size(); i += 5) // (four units or so)
    {
        const Sample &s = m_samples[i];
        if (length() - s.distance + gone < 45.0f)
            break;
        if (fabsf(s.at.x - x) < 9.0f && fabsf(s.at.z - z) < 9.0f)
            highest = (std::max)(highest, s.at.y);
    }
    return highest;
}

// The lowest line with gentle slopes over the land and the sea that starts
// as high as the line ends; where it cannot get over the land in time, or the
// land is a mountain, it goes through.
void JourneyLine::heights(Plan &plan, std::vector<Pnt3f> &points, float slope, int station) const
{
    const int count = static_cast<int>(points.size());
    std::vector<float> least(points.size()), high(points.size());
    std::vector<float> along(points.size(), 0.0f);
    for (int i = 1; i < count; ++i)
        along[i] =
            along[i - 1] + across(points[i].x, points[i].z, points[i - 1].x, points[i - 1].z);
    const float total = along.back(), from = points.front().y;
    for (int i = 0; i < count; ++i)
    {
        const float ground = m_land.ground(points[i].x, points[i].z);
        least[i] = ground > kSeaLevel ? (std::max)(kSea * 0.7f, ground + kOverLand) : kSea;
        least[i] = (std::max)(least[i], ownRails(points[i].x, points[i].z, along[i]) + kOverRails);
    }
    // (pointed at the top of something, it may go up there)
    const float cap = (std::max)({kHighest, from, (std::min)(least.back(), 90.0f)});
    const float to = station >= 0 ? m_stations[static_cast<size_t>(station)].at.y : 0.0f;
    for (int i = 0; i < count; ++i)
    {
        float y = 0.0f;
        for (int k = 0; k < count; ++k)
            y = (std::max)(y, (std::min)(cap, least[k]) - kSlope * fabsf(along[i] - along[k]));
        y = (std::min)(y, from + kSlope * along[i]);
        y = (std::max)(y, from - kSlope * along[i]);
        if (station >= 0)
        {
            const float left = total - along[i];
            y = (std::min)(y, to + kSlope * left);
            y = (std::max)(y, to - kSlope * left);
        }
        high[i] = y;
    }
    // Rounded off: on from the slope the line ends with, level at a station.
    for (int pass = 0; pass < 6; ++pass)
    {
        std::vector<float> next = high;
        const auto at = [&](int i) {
            if (i < 0)
                return from + slope * kStep * static_cast<float>(i);
            if (i >= count)
                return station >= 0 ? to : high[count - 1];
            return high[i];
        };
        for (int i = 1; i < count - (station >= 0 ? 1 : 0); ++i)
            next[i] = (at(i - 2) + at(i - 1) + at(i) + at(i + 1) + at(i + 2)) / 5.0f;
        high.swap(next);
    }
    for (int i = 0; i < count; ++i)
        points[i].y =
            high[i] + (plan.part == Part::Hill ? kHillHigh * hill(along[i] / total) : 0.0f);
}

// The edge of the map, or a building.
const char *JourneyLine::outside(const Pnt3f &p, const Pnt3f &before, float inside) const
{
    if (p.x < kWest + inside || p.x > kEast - inside || p.z < kNorth + inside ||
        p.z > kSouth - inside)
        return "There is only open sea out there";
    const Pnt3f d = minus(p, before);
    const float flat = (std::max)(0.01f, sqrtf(d.x * d.x + d.z * d.z));
    for (float side : {-2.4f, 0.0f, 2.4f})
        for (float up : {1.0f, 4.0f})
            if (m_land.builtUp(p.x - d.z / flat * side, p.y + up, p.z + d.x / flat * side))
                return "A building is in the way";
    return nullptr;
}

// Is there a way on from its end? (Not right in front of a tower, say.)
bool JourneyLine::leadsOn(const Plan &plan) const
{
    if (plan.joins || plan.middle.size() < 2)
        return true;
    const Pnt3f &from = plan.middle.back();
    const Pnt3f on = minus(from, plan.middle[plan.middle.size() - 2]);
    const float heading = atan2f(on.z, on.x);
    for (float turn : {0.0f, 0.7f, -0.7f, 1.4f, -1.4f})
    {
        const std::vector<Pnt3f> next =
            way(from, heading, from.x + 120.0f * cosf(heading + turn),
                from.z + 120.0f * sinf(heading + turn), kShortest, false);
        bool open = next.size() > 1;
        for (size_t i = 1; open && i < next.size(); ++i)
            open = !outside(next[i], next[i - 1], 40.0f);
        if (open)
            return true;
    }
    return false;
}

const char *JourneyLine::blocked(const std::vector<Pnt3f> &points, bool joining, bool level) const
{
    const auto crosses = [&points](const std::vector<Pnt3f> &rails) {
        for (const Pnt3f &rail : rails)
            for (const Pnt3f &p : points)
                if (fabsf(rail.y - p.y) < 7.0f && across(rail.x, rail.z, p.x, p.z) < 6.0f)
                    return true;
        return false;
    };
    if (joined() && crosses(m_oldRails[1 - m_way]))
        return "The old rails are in the way";
    if (!joined() && !joining && (crosses(m_oldWhole) || crosses(m_oldRails[1])))
        return "Old rails are in the way: join them where they begin";
    for (size_t i = 1; i < points.size(); ++i)
    {
        const Pnt3f &p = points[i];
        if (const char *const why = outside(p, points[i - 1], 0.0f))
            return why;
        // (not the rails it goes on from: 45 units along them, there and back)
        const float gone = static_cast<float>(i) * kStep;
        for (const Sample &s : m_samples)
        {
            if (length() - s.distance + gone < 45.0f)
                break;
            if (fabsf(s.at.y - p.y) >= 7.0f || across(s.at.x, s.at.z, p.x, p.z) >= 6.0f)
                continue;
            const Pnt3f &next = (&s == &m_samples.back() ? *(&s - 1) : *(&s + 1)).at;
            const Pnt3f a = minus(next, s.at), b = minus(p, points[i - 1]);
            const float turned = fabsf(a.x * b.z - a.z * b.x) /
                                 (std::max)(1.0e-3f, hypotf(a.x, a.z) * hypotf(b.x, b.z));
            if (!level || turned < 0.5f)
                return "Your own rails are in the way";
        }
    }
    return nullptr;
}

JourneyLine::Plan JourneyLine::plan(Part part, const Pnt3f &target, bool level) const
{
    Plan plan;
    plan.part = part;
    plan.level = level;
    plan.target = target;
    if (m_samples.empty())
        return plan;
    if (meansOld(target))
    {
        planJoin(plan);
        return plan;
    }
    const Pnt3f from = end(), forward = endForward();
    const float heading = atan2f(forward.z, forward.x);
    const float slope =
        forward.y / (std::max)(0.2f, sqrtf(forward.x * forward.x + forward.z * forward.z));

    float tx = target.x, tz = target.z;
    float best = kStationReach;
    for (size_t i = 0; i < m_stations.size(); ++i)
    {
        const Pnt3f &at = m_stations[i].at;
        const float away = across(at.x, at.z, target.x, target.z);
        if (away < best && across(at.x, at.z, from.x, from.z) > kStationReach)
        {
            best = away;
            plan.station = static_cast<int>(i);
            tx = at.x;
            tz = at.z;
        }
    }
    const bool climbs = part == Part::Hill;
    std::vector<Pnt3f> points =
        way(from, heading, tx, tz, climbs ? kHillLength : kShortest, climbs);
    if (points.empty())
    {
        // (its picture: straight to where they point)
        plan.why = "Point a little further away";
        plan.middle = {from, Pnt3f(tx, (std::max)(from.y, target.y), tz)};
        plan.station = -1;
        return plan;
    }
    if (plan.station >= 0 && across(points.back().x, points.back().z, tx, tz) > 2.0f)
        plan.station = -1; // it does not get there yet, or a Hill needs more room
    float ahead = 0.0f;    // over the ground
    for (size_t i = 1; i < points.size(); ++i)
        ahead += across(points[i].x, points[i].z, points[i - 1].x, points[i - 1].z);
    const bool steep =
        plan.station >= 0 &&
        fabsf(m_stations[static_cast<size_t>(plan.station)].at.y - from.y) > kSlope * ahead;
    if (steep)
        plan.station = -1;
    heights(plan, points, slope, plan.station);
    spaced(plan, points);
    plan.why = steep ? "Too steep into the station from here" : blocked(points, false, level);
    return plan;
}

JourneyLine::Plan JourneyLine::planAbout(Part part, const Pnt3f &wish) const
{
    // (along the edge of the map rather than up to it)
    constexpr float kInside = 130.0f;
    const Pnt3f target((std::min)(kEast - kInside, (std::max)(kWest + kInside, wish.x)), wish.y,
                       (std::min)(kSouth - kInside, (std::max)(kNorth + kInside, wish.z)));
    Plan wanted = plan(part, target);
    if (m_samples.empty() || (wanted.ok() && leadsOn(wanted)))
        return wanted;
    const Pnt3f from = end();
    const float dx = target.x - from.x, dz = target.z - from.z;
    struct Try
    {
        float size;
        bool level;
    };
    for (const Try &with : {Try{1.0f, false}, Try{0.6f, false}, Try{1.0f, true}, Try{0.6f, true}})
        for (float turn : {0.0f, 0.2f, -0.2f, 0.42f, -0.42f, 0.7f, -0.7f, 1.1f, -1.1f})
        {
            if (with.level && wanted.ok()) // (the one that leads nowhere, before a crossing)
                return wanted;
            const float c = cosf(turn) * with.size, s = sinf(turn) * with.size;
            Plan other =
                plan(part, Pnt3f(from.x + dx * c - dz * s, target.y, from.z + dx * s + dz * c),
                     with.level);
            if (!other.ok())
                continue;
            if (leadsOn(other))
                return other;
            if (!wanted.ok()) // (better than nothing)
                wanted = other;
        }
    return wanted;
}

// Its control points: even steps along the way worked out.
void JourneyLine::spaced(Plan &plan, const std::vector<Pnt3f> &points)
{
    plan.length = 0.0f;
    for (size_t i = 1; i < points.size(); ++i)
        plan.length += size(minus(points[i], points[i - 1]));
    plan.middle = points;
    const int count = (std::max)(2, static_cast<int>(lroundf(plan.length / kSpacing)));
    float along = 0.0f;
    size_t at = 1;
    for (int i = 1; i <= count; ++i)
    {
        const float wanted = plan.length * static_cast<float>(i) / static_cast<float>(count);
        while (at + 1 < points.size() && along + size(minus(points[at], points[at - 1])) < wanted)
        {
            along += size(minus(points[at], points[at - 1]));
            ++at;
        }
        const Pnt3f &a = points[at - 1], &b = points[at];
        const float t = (std::min)(1.0f, (wanted - along) / (std::max)(0.01f, size(minus(b, a))));
        plan.points.push_back(
            Pnt3f(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t));
    }
}
