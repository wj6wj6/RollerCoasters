/************************************************************************
     File:        RailRoute.cpp

     Comment:     See RailRoute.h.

*************************************************************************/

#include "RailRoute.h"

#include <math.h>

#include <algorithm>
#include <sstream>

namespace
{
constexpr float kEach = 4.0f; // between the track's points: near enough to the rails
constexpr int kSamples = 8;   // between two of them
constexpr size_t kMostLegs = 64;

Pnt3f minus(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

float size(const Pnt3f &v)
{
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

// A little into an edge from one of its ends: which it is, even once it is cut.
float into(const RailNetwork::Edge &edge, bool atB)
{
    return edge.rails->shift + (atB ? edge.to - 0.5f : edge.from + 0.5f);
}

// How far to the right a way on from an anchor leads, as a slope, a little
// further on.
float aside(const RailNetwork &net, int anchor, const RailNetwork::Port &port)
{
    const RailNetwork::Anchor &at = *net.anchor(anchor);
    const RailNetwork::Edge &edge = *net.edge(port.edge);
    const float side = port.side > 0.0f ? 1.0f : -1.0f;
    const float reach = (std::min)(60.0f, edge.length());
    const Pnt3f to = minus(edge.along(port.atB ? edge.length() - reach : reach).at, at.at);
    return side * (at.way.x * to.z - at.way.z * to.x) / reach;
}
} // namespace

//************************************************************************
//
// * Along it
//========================================================================
float RailRoute::parameterAt(float distance) const
{
    const auto next = std::upper_bound(m_samples.begin() + 1, m_samples.end() - 1, distance,
                                       [](float d, const Sample &s) { return d < s.distance; });
    const Sample &a = *(next - 1), &b = *next;
    const float t = (distance - a.distance) / (std::max)(1.0e-4f, b.distance - a.distance);
    return a.u + (b.u - a.u) * (std::min)(1.0f, (std::max)(0.0f, t));
}

float RailRoute::distanceAt(float u) const
{
    const auto next = std::upper_bound(m_samples.begin() + 1, m_samples.end() - 1, u,
                                       [](float v, const Sample &s) { return v < s.u; });
    const Sample &a = *(next - 1), &b = *next;
    const float t = (u - a.u) / (b.u - a.u);
    return a.distance + (b.distance - a.distance) * (std::min)(1.0f, (std::max)(0.0f, t));
}

RailRoute::Place RailRoute::place(float distance) const
{
    Place place;
    if (m_samples.size() < 2)
        return place;
    place.u = parameterAt(distance);
    place.at = m_track.evaluatePosition(place.u);
    place.forward = m_track.evaluateTangent(
        (std::min)(m_track.lastU() - 0.002f, (std::max)(m_track.firstU() + 0.002f, place.u)));
    return place;
}

size_t RailRoute::legAt(float distance) const
{
    size_t i = 0;
    while (i + 1 < m_legs.size() && distance >= m_legs[i].ends)
        ++i;
    return i;
}

float RailRoute::along(const Leg &leg, float distance) const
{
    const float part = (parameterAt(distance) - leg.first) / static_cast<float>(leg.steps);
    return leg.edge.length() * (std::min)(1.0f, (std::max)(0.0f, part));
}

float RailRoute::find(int anchor, float from) const
{
    for (const Leg &leg : m_legs)
    {
        if (leg.before() == anchor && leg.starts >= from)
            return leg.starts;
        if (leg.after() == anchor && leg.ends >= from)
            return leg.ends;
    }
    return -1.0f;
}

float RailRoute::nearest(const Pnt3f &at, float from, float to, float off) const
{
    if (m_samples.size() < 2)
        return -1.0f;
    float best = -1.0f, least = off;
    from = (std::max)(0.0f, from);
    to = (std::min)(length(), to);
    for (float d = from; d < to + 4.0f; d += 4.0f) // (to the very end of it)
        if (const Pnt3f p = m_track.evaluatePosition(parameterAt((std::min)(d, to)));
            fabsf(p.x - at.x) < 6.0f && fabsf(p.z - at.z) < 6.0f)
            // (near it: to a tenth of a unit)
            for (float e = (std::max)(from, d - 2.5f); e <= (std::min)(to, d + 2.5f); e += 0.1f)
                if (const float away = size(minus(m_track.evaluatePosition(parameterAt(e)), at));
                    away < least)
                {
                    least = away;
                    best = e;
                }
    return best;
}

//************************************************************************
//
// * Which way
//========================================================================
void RailRoute::setPoints(const Points &points)
{
    const auto same = [](const Points &a, const Points &b) {
        if (a.shut[0] != b.shut[0] || a.shut[1] != b.shut[1] ||
            a.sidings.size() != b.sidings.size())
            return false;
        for (size_t i = 0; i < a.sidings.size(); ++i)
            if (a.sidings[i].ends[0] != b.sidings[i].ends[0] ||
                a.sidings[i].ends[1] != b.sidings[i].ends[1] ||
                a.sidings[i].sources != b.sidings[i].sources ||
                a.sidings[i].thrown != b.sidings[i].thrown)
                return false;
        return true;
    };
    if (same(m_points, points))
        return;
    m_points = points;
    m_version = -1; // (laid again with the next follow())
}

std::vector<RailNetwork::Port> RailRoute::ways(const RailNetwork &net, const Leg &leg,
                                               const std::vector<int> *came) const
{
    const bool back = came != nullptr;
    const bool atB = leg.on != back;
    const int here = atB ? leg.edge.b : leg.edge.a;
    const float side = atB ? leg.edge.sideB : leg.edge.sideA;
    std::vector<RailNetwork::Port> on;
    for (const RailNetwork::Port &port : net.ports(here))
        if (port.side != side)
            on.push_back(port);
    // what is shut is no way at all; and of a siding's points one or the other is
    const auto sidingOf = [this](int source) -> const Points::Siding * {
        for (const Points::Siding &siding : m_points.sidings)
            if (std::find(siding.sources.begin(), siding.sources.end(), source) !=
                siding.sources.end())
                return &siding;
        return nullptr;
    };
    if (m_points.shut[0] >= 0)
        on.erase(std::remove_if(on.begin(), on.end(),
                                [&](const RailNetwork::Port &port) {
                                    const RailNetwork::Edge &edge = *net.edge(port.edge);
                                    const int *const shut = m_points.shut;
                                    return edge.rails->old &&
                                           ((edge.a == shut[0] && edge.b == shut[1]) ||
                                            (edge.a == shut[1] && edge.b == shut[0]));
                                }),
                 on.end());
    if (!m_points.sidings.empty() && !sidingOf(leg.edge.rails->source))
    {
        bool into = false;
        const auto leads = [&](const RailNetwork::Port &port) {
            const int source = net.edge(port.edge)->rails->source;
            const Points::Siding *const siding = sidingOf(source);
            if (!siding || !back)
                return false;
            // (a train that has just come out of it is still on it)
            return siding->thrown || std::find(came->begin(), came->end(), source) != came->end();
        };
        for (const RailNetwork::Port &port : on)
            into = into || leads(port);
        on.erase(std::remove_if(on.begin(), on.end(),
                                [&](const RailNetwork::Port &port) {
                                    return into ? !leads(port)
                                                : sidingOf(net.edge(port.edge)->rails->source) !=
                                                      nullptr;
                                }),
                 on.end());
    }
    if (on.size() < 2)
        return on;
    // the leftmost first, by where they are a little further on
    std::sort(on.begin(), on.end(), [&](const RailNetwork::Port &a, const RailNetwork::Port &b) {
        return aside(net, here, a) < aside(net, here, b);
    });
    return on;
}

int RailRoute::wayAt(const RailNetwork &net, const Leg &leg,
                     const std::vector<RailNetwork::Port> &ways) const
{
    if (const auto known = m_told.find({leg.after(), ways[0].side > 0.0f}); known != m_told.end())
    {
        const RailNetwork::Edge *const edge = net.edgeAt(known->second.source, known->second.u);
        for (size_t i = 0; edge && i < ways.size(); ++i)
            if (ways[i].edge == edge->id)
                return static_cast<int>(i);
    }
    size_t best = 0;
    for (size_t i = 1; i < ways.size(); ++i)
        if (fabsf(aside(net, leg.after(), ways[i])) < fabsf(aside(net, leg.after(), ways[best])))
            best = i;
    return static_cast<int>(best);
}

void RailRoute::lay(const RailNetwork &net, Leg leg, float gone, const std::vector<int> &came)
{
    const auto legOf = [&net](const RailNetwork::Port &port, bool back) {
        Leg next;
        next.edge = *net.edge(port.edge);
        next.on = port.atB == back;
        return next;
    };
    std::vector<Leg> behind;
    float length = gone;
    size_t nearest = 0;
    const float share = gone / (std::max)(0.01f, leg.edge.length());
    m_moreBehind = false;
    for (Leg last = leg; behind.size() < kMostLegs;)
    {
        static const std::vector<int> kNone;
        const std::vector<RailNetwork::Port> before =
            ways(net, last, length <= m_train + 2.0f ? &came : &kNone);
        if (before.empty())
            break;
        if (length > m_train + kBehind)
        {
            m_moreBehind = true;
            break;
        }
        // the way it came, else whichever is straightest
        size_t which = before.size() / 2, best = came.size();
        for (size_t i = 0; i < before.size(); ++i)
        {
            const int source = net.edge(before[i].edge)->rails->source;
            const auto at = static_cast<size_t>(
                std::find(came.begin() + static_cast<std::ptrdiff_t>(nearest), came.end(), source) -
                came.begin());
            if (at < best)
            {
                best = at;
                which = i;
            }
        }
        if (best < came.size())
            nearest = best;
        last = legOf(before[which], true);
        length += last.edge.length();
        behind.push_back(last);
    }
    m_legs.assign(behind.rbegin(), behind.rend());
    const size_t front = m_frontLeg = m_legs.size();
    m_legs.push_back(leg);
    m_fork = Fork();
    m_more = false;
    for (length = leg.edge.length() - gone; m_legs.size() < front + kMostLegs;)
    {
        const std::vector<RailNetwork::Port> after = ways(net, m_legs.back(), nullptr);
        if (after.empty())
            break;
        int which = 0;
        if (after.size() > 1)
        {
            which = wayAt(net, m_legs.back(), after);
            if (!m_fork.there())
            {
                m_fork.anchor = m_legs.back().after();
                m_fork.ways = after;
                m_fork.chosen = which;
                m_forkLeg = m_legs.size() - 1;
            }
        }
        if (length > kAhead)
        {
            m_more = true;
            break;
        }
        m_legs.push_back(legOf(after[static_cast<size_t>(which)], false));
        length += m_legs.back().edge.length();
    }
    m_end = m_legs.back().after();
    build();
    m_front = distanceAt(m_legs[front].first + share * static_cast<float>(m_legs[front].steps));
    if (m_fork.there())
        m_fork.at = m_legs[m_forkLeg].ends;
    m_version = net.version();
    ++m_laid;
}

// The track: points on the rails, close enough together that a curve through
// them is the same.
void RailRoute::build()
{
    std::vector<Pnt3f> points;
    for (Leg &leg : m_legs)
    {
        const float length = leg.edge.length();
        leg.steps = static_cast<size_t>((std::max)(1L, lroundf(length / kEach)));
        leg.first = static_cast<float>(points.size() + 1);
        for (size_t i = 0; i < leg.steps; ++i)
        {
            const float s = length * static_cast<float>(i) / static_cast<float>(leg.steps);
            points.push_back(leg.edge.along(leg.on ? s : length - s).at);
        }
    }
    const Leg &last = m_legs.back();
    points.push_back(last.edge.along(last.on ? last.edge.length() : 0.0f).at);
    const auto past = [](const Pnt3f &end, const Pnt3f &before) {
        return ControlPoint(
            Pnt3f(2.0f * end.x - before.x, 2.0f * end.y - before.y, 2.0f * end.z - before.z));
    };
    m_track.open = true;
    m_track.points.clear();
    m_track.points.push_back(past(points[0], points[1]));
    for (const Pnt3f &p : points)
        m_track.points.push_back(ControlPoint(p));
    m_track.points.push_back(past(points.back(), points[points.size() - 2]));
    m_samples.clear();
    Pnt3f before;
    const int count = static_cast<int>(points.size() - 1) * kSamples;
    for (int i = 0; i <= count; ++i)
    {
        Sample s;
        s.u = 1.0f + static_cast<float>(i) / static_cast<float>(kSamples);
        const Pnt3f at = m_track.evaluatePosition(s.u);
        if (i > 0)
            s.distance = m_samples.back().distance + size(minus(at, before));
        before = at;
        m_samples.push_back(s);
    }
    for (Leg &leg : m_legs)
    {
        leg.starts = distanceAt(leg.first);
        leg.ends = distanceAt(leg.first + static_cast<float>(leg.steps));
    }
}

//************************************************************************
//
// * As the train goes
//========================================================================
void RailRoute::start(const RailNetwork &net, int edge, bool on, float distance, float train)
{
    m_train = train;
    Leg leg;
    leg.edge = *net.edge(edge);
    leg.on = on;
    const float length = leg.edge.length();
    distance = (std::min)(length, (std::max)(0.0f, distance));
    lay(net, leg, on ? distance : length - distance, {});
}

void RailRoute::follow(const RailNetwork &net)
{
    // (back over a fork it has another before it again: that one)
    if (m_legs.empty() || (m_version == net.version() && legAt(m_front) >= m_frontLeg &&
                           !(m_fork.there() && m_front >= m_fork.at) &&
                           !(m_more && length() - m_front < 0.7f * kAhead) &&
                           !(m_moreBehind && m_front < m_train + 0.6f * kBehind) &&
                           !(m_front - m_legs.front().ends > m_train + 2.0f * kBehind)))
        return;
    const size_t front = legAt(m_front);
    std::vector<int> came;
    for (size_t i = front + 1; i-- > 0;)
        came.push_back(m_legs[i].edge.rails->source);
    Leg leg = m_legs[front];
    float gone = along(leg, m_front);
    if (m_version != net.version())
    {
        // (its edge may be cut, or longer again)
        const RailNetwork::Rails &rails = *leg.edge.rails;
        const float start = rails.distanceAt(leg.edge.from);
        const float u =
            rails.parameterAt(start + (leg.on ? gone : leg.edge.length() - gone)) + rails.shift;
        const RailNetwork::Edge *const now = net.edgeAt(rails.source, u);
        if (!now)
            return; // (never taken from under it: JourneyGame)
        leg.edge = *now;
        const float from =
            now->rails->distanceAt(u - now->rails->shift) - now->rails->distanceAt(now->from);
        gone = leg.on ? from : now->length() - from;
    }
    lay(net, leg, gone, came);
}

bool RailRoute::choose(const RailNetwork &net, int way)
{
    if (!m_fork.there() || way < 0 || way >= static_cast<int>(m_fork.ways.size()))
        return false;
    const RailNetwork::Port port = m_fork.ways[static_cast<size_t>(way)];
    const RailNetwork::Edge *const edge = net.edge(port.edge);
    if (!edge)
        return false;
    m_told[{m_fork.anchor, port.side > 0.0f}] = {edge->rails->source, into(*edge, port.atB)};
    m_version = -1;
    follow(net);
    return true;
}

std::vector<RailRoute::Stretch> RailRoute::covered() const
{
    std::vector<Stretch> all;
    const float rear = (std::max)(0.0f, m_front - m_train);
    for (const Leg &leg : m_legs)
    {
        if (leg.ends <= rear || leg.starts > m_front)
            continue;
        const RailNetwork::Rails &rails = *leg.edge.rails;
        const float start = rails.distanceAt(leg.edge.from), length = leg.edge.length();
        float a = along(leg, (std::max)(rear, leg.starts));
        float b = along(leg, (std::min)(m_front, leg.ends));
        if (!leg.on)
        {
            const float was = a;
            a = length - b;
            b = length - was;
        }
        all.push_back({rails.source, rails.parameterAt(start + a) + rails.shift,
                       rails.parameterAt(start + b) + rails.shift});
    }
    return all;
}

bool RailRoute::under(int source, float from, float to) const
{
    const std::vector<Stretch> all = covered();
    return std::any_of(all.begin(), all.end(), [&](const Stretch &s) {
        return s.source == source && s.from < to && s.to > from;
    });
}

bool RailRoute::standsOn(const RailNetwork::State &state) const
{
    const std::vector<Stretch> all = covered();
    return std::all_of(all.begin(), all.end(),
                       [&](const Stretch &s) { return state.covers(s.source, s.from, s.to); });
}

void RailRoute::turnRound(const RailNetwork &net)
{
    if (m_legs.empty())
        return;
    const float rear = (std::max)(0.0f, m_front - m_train);
    const size_t first = legAt(rear), last = legAt(m_front);
    std::vector<int> came;
    for (size_t i = first; i <= last; ++i)
        came.push_back(m_legs[i].edge.rails->source);
    Leg leg = m_legs[first];
    const float gone = leg.edge.length() - along(leg, rear);
    leg.on = !leg.on;
    lay(net, leg, gone, came);
}

void RailRoute::where(int &source, float &u, bool &on) const
{
    const Leg &leg = m_legs[legAt(m_front)];
    const RailNetwork::Rails &rails = *leg.edge.rails;
    const float gone = along(leg, m_front);
    source = rails.source;
    on = leg.on;
    u = rails.parameterAt(rails.distanceAt(leg.edge.from) +
                          (on ? gone : leg.edge.length() - gone)) +
        rails.shift;
}

std::string RailRoute::told() const
{
    std::ostringstream text;
    text.precision(9);
    for (const auto &each : m_told)
        text << "told " << each.first.first << ' ' << each.first.second << ' ' << each.second.source
             << ' ' << each.second.u << '\n';
    return text.str();
}

void RailRoute::tell(const std::string &line)
{
    std::istringstream words(line);
    std::string what;
    std::pair<int, bool> fork;
    Mark mark;
    if (words >> what >> fork.first >> fork.second >> mark.source >> mark.u)
        m_told[fork] = mark;
}
