/************************************************************************
     File:        ExpeditionCutscene.cpp

     Comment:     See ExpeditionCutscene.h.

*************************************************************************/

#include "ExpeditionCutscene.h"

#include <math.h>

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <queue>
#include <utility>

#include "JourneyMap.h"
#include "JourneySound.h"
#include "Realm.h"
#include "RealmRails.h"

namespace
{
constexpr float kPi = 3.14159265f;
constexpr float kTick = 1.0f / 60.0f; // the longest step, seconds

// The opening's (seconds, unless they are units)
constexpr float kFrom = 24.0f;     // units: the train's front at first, past the platform's middle
constexpr float kMouth = 13670.0f; // units: the tunnel's mouth towards home, along the ring
constexpr float kDarkens = 50.0f;  // it gets dark in there; the ages turn 1.2 after that
constexpr float kLongDark = 2.0f;
constexpr float kHomeAt = 59.7f; // from the mist over the strait to the ruined station
constexpr float kDip = 0.55f;    // ... half of the dark between them
constexpr float kLast = 78.0f;   // the last shot, over the engine
constexpr float kStands = 85.0f; // ... and there it comes to its stand
// The coaches empty from the last one on, and with each an instrument is gone.
constexpr float kPeels[] = {45.8f, 47.1f, 48.4f, 49.6f, 50.8f};
constexpr float kNight = 21.6f, kMorning = 7.6f; // hours

float kept(float v, float low, float high)
{
    return (std::min)(high, (std::max)(low, v));
}

float smooth(float a, float b, float v)
{
    const float t = kept((v - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float mix(float a, float b, float t)
{
    return a + (b - a) * t;
}

Pnt3f mix(const Pnt3f &a, const Pnt3f &b, float t)
{
    return Pnt3f(mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.z, b.z, t));
}

float eased(float seconds, float rate)
{
    return 1.0f - expf(-rate * seconds);
}

Pnt3f along(float heading, float pitch)
{
    return Pnt3f(cosf(heading) * cosf(pitch), sinf(pitch), sinf(heading) * cosf(pitch));
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

int endOf(const RailNetwork::Edge &edge, bool on)
{
    return on ? edge.b : edge.a;
}

// The ways on for a train that comes to the end of an edge.
std::vector<RailNetwork::Port> onFrom(const RailNetwork &net, const RailNetwork::Edge &edge,
                                      bool on)
{
    const float side = on ? edge.sideB : edge.sideA;
    std::vector<RailNetwork::Port> ports = net.ports(endOf(edge, on));
    ports.erase(
        std::remove_if(ports.begin(), ports.end(),
                       [side](const RailNetwork::Port &port) { return port.side * side > 0.0f; }),
        ports.end());
    return ports;
}

int station(const RailNetwork &net, const char *name)
{
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    for (size_t i = 0; i < all.size(); ++i)
        if (std::string(all[i].name) == name)
            return JourneyMap::stationAnchor(net, static_cast<int>(i));
    return -1;
}

// The ring's samples, in order; and a place beside it, so far along from the
// middle of Glimmer Central (negative: before it, all the way round).
const std::vector<RealmRails::Sample> &ringSamples()
{
    static const std::vector<RealmRails::Sample> all = [] {
        std::vector<RealmRails::Sample> ring;
        for (const RealmRails::Sample &sample : RealmRails::samples())
            if (sample.line == RealmRails::RING)
                ring.push_back(sample);
        return ring;
    }();
    return all;
}

Pnt3f besideRing(float distance, float side, float up)
{
    const std::vector<RealmRails::Sample> &ring = ringSamples();
    const float whole = ring.back().along + ring[1].along - ring[0].along;
    distance += whole * (distance < 0.0f ? 1.0f : 0.0f);
    const auto on =
        std::upper_bound(ring.begin(), ring.end(), distance,
                         [](float d, const RealmRails::Sample &s) { return d < s.along; });
    const RealmRails::Sample &b = on == ring.end() ? ring.front() : *on;
    const RealmRails::Sample &a = on == ring.begin() ? ring.front() : *(on - 1);
    const float step = (on == ring.end() ? whole : b.along) - a.along;
    const float t = step > 0.0f ? kept((distance - a.along) / step, 0.0f, 1.0f) : 0.0f;
    return Pnt3f(mix(a.x, b.x, t) - mix(a.wayZ, b.wayZ, t) * side, mix(a.y, b.y, t) + up,
                 mix(a.z, b.z, t) + mix(a.wayX, b.wayX, t) * side);
}
} // namespace

//************************************************************************
//
// * A way over rails
//========================================================================
void RailWay::add(const RailNetwork::Edge &edge, bool on)
{
    m_steps.push_back({edge, on, m_length});
    m_length += edge.length();
}

// Without so much of its beginning.
void RailWay::cutStart(float units)
{
    m_skips += units;
    m_length -= units;
    for (Step &step : m_steps)
        step.starts -= units;
}

// On from its last edge, the shortest way to where the train comes to `to`.
bool RailWay::goOn(const RailNetwork &net, int to)
{
    using State = std::pair<int, bool>;
    using Next = std::pair<float, State>;
    if (m_steps.empty())
        return false;
    const State first{m_steps.back().edge.id, m_steps.back().on};
    std::map<State, float> least{{first, 0.0f}};
    std::map<State, State> came;
    std::priority_queue<Next, std::vector<Next>, std::greater<Next>> open;
    open.push({0.0f, first});
    while (!open.empty())
    {
        const auto [length, state] = open.top();
        open.pop();
        if (length > least[state])
            continue;
        const RailNetwork::Edge &edge = *net.edge(state.first);
        if (endOf(edge, state.second) == to)
        {
            std::vector<State> way;
            for (State at = state; at != first; at = came[at])
                way.push_back(at);
            for (size_t i = way.size(); i-- > 0;)
                add(*net.edge(way[i].first), way[i].second);
            return true;
        }
        for (const RailNetwork::Port &port : onFrom(net, edge, state.second))
        {
            const State next{port.edge, !port.atB};
            const float all = length + net.edge(port.edge)->length();
            if (const auto it = least.find(next); it != least.end() && it->second <= all)
                continue;
            least[next] = all;
            came[next] = state;
            open.push({all, next});
        }
    }
    return false;
}

RailWay RailWay::ride(const RailNetwork &net, int edge, bool on, float along,
                      const std::vector<int> &through)
{
    RailWay way;
    const RailNetwork::Edge *const first = net.edge(edge);
    if (!first)
        return way;
    way.add(*first, on);
    for (const int anchor : through)
        if (!way.goOn(net, anchor))
            return RailWay();
    way.cutStart(on ? along : first->length() - along);
    return way;
}

RailWay RailWay::ride(const RailNetwork &net, int from, const std::vector<int> &through)
{
    RailWay best;
    for (const RailNetwork::Port &port : net.ports(from))
    {
        const RailNetwork::Edge &edge = *net.edge(port.edge);
        RailWay way = ride(net, port.edge, !port.atB, port.atB ? edge.length() : 0.0f, through);
        if (!way.empty() && (best.empty() || way.length() < best.length()))
            best = std::move(way);
    }
    return best;
}

RailWay RailWay::shortest(const RailNetwork &net, int from, int to)
{
    using Next = std::pair<float, int>;
    std::map<int, float> least{{from, 0.0f}};
    std::map<int, RailNetwork::Port> came; // by the anchor it led to
    std::priority_queue<Next, std::vector<Next>, std::greater<Next>> open;
    open.push({0.0f, from});
    while (!open.empty() && open.top().second != to)
    {
        const auto [length, here] = open.top();
        open.pop();
        if (length > least[here])
            continue;
        for (const RailNetwork::Port &port : net.ports(here))
        {
            const RailNetwork::Edge &edge = *net.edge(port.edge);
            const int next = port.atB ? edge.a : edge.b;
            const float all = length + edge.length();
            if (const auto it = least.find(next); it != least.end() && it->second <= all)
                continue;
            least[next] = all;
            came[next] = port;
            open.push({all, next});
        }
    }
    RailWay way;
    std::vector<RailNetwork::Port> ports;
    for (int at = to; at != from;)
    {
        const auto it = came.find(at);
        if (it == came.end())
            return way;
        ports.push_back(it->second);
        const RailNetwork::Edge &edge = *net.edge(it->second.edge);
        at = it->second.atB ? edge.b : edge.a;
    }
    for (size_t i = ports.size(); i-- > 0;)
        way.add(*net.edge(ports[i].edge), !ports[i].atB);
    return way;
}

RailWay RailWay::past(const RailNetwork &net, int anchor, float before, float after, float &middle)
{
    // straight on from a port, as far as wanted or as there is
    const auto walk = [&net](const RailNetwork::Port &port, float units) {
        std::vector<std::pair<int, bool>> steps;
        float length = 0.0f;
        for (RailNetwork::Port at = port; length < units && steps.size() < 200;)
        {
            const RailNetwork::Edge &edge = *net.edge(at.edge);
            const bool on = !at.atB;
            steps.push_back({edge.id, on});
            length += edge.length();
            const std::vector<RailNetwork::Port> ways = onFrom(net, edge, on);
            if (ways.empty())
                break;
            // (the player's own, else the straightest)
            const float back = on ? edge.length() : 0.0f;
            const Pnt3f way = edge.along(back).forward * (on ? 1.0f : -1.0f);
            float best = -1.0e9f;
            for (const RailNetwork::Port &next : ways)
            {
                const RailNetwork::Edge &to = *net.edge(next.edge);
                const float in = (std::min)(20.0f, to.length());
                const Pnt3f there =
                    to.along(next.atB ? to.length() - in : in).forward * (next.atB ? -1.0f : 1.0f);
                const float likes = way.x * there.x + way.y * there.y + way.z * there.z +
                                    (to.rails->old ? 0.0f : 2.0f);
                if (likes > best)
                {
                    best = likes;
                    at = next;
                }
            }
        }
        return std::make_pair(steps, length);
    };
    RailWay best;
    float most = -1.0f;
    middle = 0.0f;
    const std::vector<RailNetwork::Port> ports = net.ports(anchor);
    for (const RailNetwork::Port &from : ports)
    {
        const auto [there, came] = walk(from, before);
        std::vector<std::pair<int, bool>> on;
        float goes = 0.0f;
        for (const RailNetwork::Port &to : ports)
            if (to.side * from.side < 0.0f)
                if (const auto [steps, length] = walk(to, after); length > goes)
                {
                    on = steps;
                    goes = length;
                }
        const float worth = (std::min)(came, before) + (std::min)(goes, after);
        if (worth <= most)
            continue;
        most = worth;
        best = RailWay();
        for (size_t i = there.size(); i-- > 0;)
            best.add(*net.edge(there[i].first), !there[i].second);
        middle = best.length();
        for (const auto &[edge, forward] : on)
            best.add(*net.edge(edge), forward);
        if (came > before)
        {
            best.cutStart(came - before);
            middle -= came - before;
        }
    }
    return best;
}

RailNetwork::Place RailWay::at(float distance) const
{
    if (m_steps.empty())
        return {};
    distance = kept(distance, 0.0f, m_length);
    size_t i = 0;
    while (i + 1 < m_steps.size() && m_steps[i + 1].starts <= distance)
        ++i;
    const Step &step = m_steps[i];
    const float gone = distance - step.starts, length = step.edge.length();
    RailNetwork::Place place = step.edge.along(step.on ? gone : length - gone);
    if (!step.on)
        place.forward = place.forward * -1.0f;
    return place;
}

const RailWay::Step *RailWay::after(int anchor, float from) const
{
    for (size_t i = 0; i + 1 < m_steps.size(); ++i)
        if (m_steps[i + 1].starts > from && endOf(m_steps[i].edge, m_steps[i].on) == anchor)
            return &m_steps[i + 1];
    return nullptr;
}

bool RailWay::put(JourneyGame &game, float distance) const
{
    if (m_steps.empty())
        return false;
    distance = kept(distance, 0.0f, m_length);
    size_t i = 0;
    while (i + 1 < m_steps.size() && m_steps[i + 1].starts <= distance)
        ++i;
    const Step &step = m_steps[i];
    const float gone = distance - step.starts, length = step.edge.length();
    return game.place(step.edge.id, step.on ? gone : length - gone, step.on);
}

//************************************************************************
//
// * What it looks like
//========================================================================
const std::vector<ExpeditionCutscene::Take> &ExpeditionCutscene::introTakes()
{
    using By = Spot::By;
    constexpr By kTrain = By::Train, kRing = By::Ring, kLand = By::Land;
    static const std::vector<Take> all = {
        // 1: down from under the roof of Glimmer Central to the engine in steam
        {0.0f,
         {kRing, -12.0f, -15.0f, 25.0f},
         {kRing, -42.0f, -8.0f, 9.0f},
         {kRing, 62.0f, 8.0f, 13.0f},
         {kRing, -12.0f, 0.0f, 5.5f},
         74.0f,
         62.0f},
        // 2: by the wheels as they begin to turn, past those who wave
        {9.0f,
         {kTrain, 3.0f, 5.2f, 1.9f},
         {kTrain, -9.0f, 6.0f, 2.8f},
         {kTrain, 12.0f, 2.2f, 2.6f},
         {kTrain, 16.0f, 1.0f, 4.0f},
         70.0f,
         62.0f},
        // 3: beside the rails out of town, and up over its roofs
        {16.0f,
         {kLand, 152.0f, 122.0f, 66.0f},
         {kLand, 92.0f, 118.0f, 124.0f},
         {kTrain, 24.0f, 0.0f, 4.0f},
         {kTrain, 60.0f, 0.0f, 4.0f},
         60.0f,
         58.0f},
        {23.5f,
         {kRing, -735.0f, 12.0f, 5.0f},
         {kRing, -742.0f, 13.0f, 6.5f},
         {kTrain, 10.0f, 0.0f, 4.0f},
         {kTrain, 30.0f, 0.0f, 4.0f},
         64.0f,
         58.0f},
        // 4: along the coast, and over the strait to the mountain
        {30.0f,
         {kTrain, 10.0f, 84.0f, 42.0f},
         {kTrain, 56.0f, 112.0f, 44.0f},
         {kTrain, 30.0f, 0.0f, 6.0f},
         {kTrain, 34.0f, 0.0f, 8.0f},
         62.0f,
         62.0f},
        {37.5f,
         {kTrain, 150.0f, -60.0f, 58.0f},
         {kTrain, 92.0f, -12.0f, 20.0f},
         {kTrain, -40.0f, 0.0f, 12.0f},
         {kTrain, -60.0f, 0.0f, 12.0f},
         62.0f,
         56.0f},
        // 5: into it, seen from the engine; and the engine, lamp by lamp
        {kYears,
         {kTrain, 4.6f, 0.0f, 7.4f},
         {kTrain, 4.6f, 0.0f, 7.0f},
         {kTrain, -40.0f, 0.0f, 6.0f},
         {kTrain, -40.0f, 0.0f, 6.0f},
         74.0f,
         68.0f},
        {48.6f,
         {kTrain, -13.0f, 2.2f, 4.6f},
         {kTrain, -17.0f, 1.2f, 5.4f},
         {kTrain, 6.0f, 0.0f, 4.6f},
         {kTrain, 6.0f, 0.0f, 4.6f},
         66.0f,
         58.0f},
        // 6: out of the same mouth, into the mist
        {kAlone,
         {kRing, kMouth + 74.0f, 10.0f, 6.0f},
         {kRing, kMouth + 96.0f, 17.0f, 14.0f},
         {kTrain, -2.0f, 0.0f, 5.0f},
         {kTrain, 0.0f, 0.0f, 4.0f},
         58.0f,
         64.0f},
        // the very picture it began with; and away from all that is left of it
        {kHomeAt,
         {kRing, 26.0f, -8.0f, 21.0f},
         {kRing, 42.0f, -5.5f, 8.0f},
         {kRing, -62.0f, 6.0f, 15.0f},
         {kTrain, 0.0f, 0.0f, 5.5f},
         72.0f,
         62.0f},
        {67.5f,
         {kRing, 142.0f, 5.0f, 7.0f},
         {kRing, 304.0f, 5.0f, 47.0f},
         {kTrain, 0.0f, 0.0f, 7.0f},
         {kRing, 160.0f, 0.0f, 12.0f},
         60.0f,
         62.0f},
        // (it ends in the driving camera's own place: JourneyPlay)
        {kLast,
         {kTrain, 62.0f, 8.0f, 30.0f},
         {kTrain, 32.2f, 0.0f, 12.42f},
         {kTrain, -12.0f, 0.0f, 5.0f},
         {kTrain, 6.0f, 0.0f, 6.0f},
         66.0f,
         70.0f},
    };
    return all;
}

size_t ExpeditionCutscene::takeAt(float time)
{
    const std::vector<Take> &all = introTakes();
    size_t i = 0;
    while (i + 1 < all.size() && all[i + 1].at <= time)
        ++i;
    return i;
}

Pnt3f ExpeditionCutscene::spotAt(const JourneyGame &game, const Spot &spot)
{
    if (spot.by == Spot::By::Land)
        return Pnt3f(spot.along, spot.up, spot.side);
    if (spot.by == Spot::By::Ring)
        return besideRing(spot.along, spot.side, spot.up);
    const RailRoute &route = game.route();
    // (further than there are rails: straight on)
    const float at = game.distance() - spot.along;
    const float on = kept(at, 1.0f, (std::max)(1.0f, route.length() - 1.0f));
    const RailRoute::Place place = route.place(on);
    const float heading = atan2f(place.forward.z, place.forward.x);
    return Pnt3f(place.at.x + place.forward.x * (at - on) - sinf(heading) * spot.side,
                 place.at.y + spot.up,
                 place.at.z + place.forward.z * (at - on) + cosf(heading) * spot.side);
}

void ExpeditionCutscene::film(const JourneyGame &game)
{
    const std::vector<Take> &all = introTakes();
    const size_t i = takeAt(m_time);
    const Take &take = all[i];
    const float ends = i + 1 < all.size() ? all[i + 1].at : kIntro - 1.6f;
    // (gently off and gently to its stand, and never quite still in between)
    const float t = kept((m_time - take.at) / (ends - take.at), 0.0f, 1.0f);
    const float eased =
        i + 1 < all.size() ? mix(t, smooth(0.0f, 1.0f, t), 0.7f) : smooth(0.0f, 1.0f, t);
    m_camera.eye = mix(spotAt(game, take.eye), spotAt(game, take.eyeTo), eased);
    const Pnt3f to = mix(spotAt(game, take.looks), spotAt(game, take.looksTo), eased);
    Pnt3f way(to.x - m_camera.eye.x, to.y - m_camera.eye.y, to.z - m_camera.eye.z);
    way.normalize();
    m_camera.forward =
        along(atan2f(way.z, way.x) + m_yaw, asinf(kept(way.y, -1.0f, 1.0f)) + m_pitch);
    m_camera.fov = mix(take.fov, take.fovTo, eased);
}

ExpeditionCutscene::Shot ExpeditionCutscene::between(const Shot &a, const Shot &b, float t)
{
    return {b.at,
            mix(a.back, b.back, t),
            mix(a.side, b.side, t),
            mix(a.up, b.up, t),
            mix(a.yaw, b.yaw, t),
            mix(a.pitch, b.pitch, t),
            mix(a.fov, b.fov, t)};
}

ExpeditionCutscene::Shot ExpeditionCutscene::shotAt(const std::vector<Shot> &shots, float time,
                                                    float blend)
{
    size_t i = 0;
    while (i + 1 < shots.size() && shots[i + 1].at <= time)
        ++i;
    if (i == 0)
        return shots[0];
    // (half round takes its time)
    const float turns = 1.1f * fabsf(shots[i].yaw - shots[i - 1].yaw);
    return between(shots[i - 1], shots[i], smooth(0.0f, blend + turns, time - shots[i].at));
}

// Not through a hill or a wall: as near to `from` as there is room.
void ExpeditionCutscene::keepOut(const Pnt3f &from, Pnt3f &eye, float seconds, bool cut)
{
    float reach = 1.0f;
    const float length = apart(from, eye);
    if (m_world.solid && length > 1.0f)
        for (float d = 0.6f; d < length + 1.2f; d += 0.6f)
        {
            const Pnt3f at = mix(from, eye, d / length);
            if (!m_world.solid(at.x, at.y, at.z))
                continue;
            reach = kept((d - 1.8f) / length, 0.0f, 1.0f);
            break;
        }
    m_reach = cut || reach < m_reach ? reach : m_reach + (reach - m_reach) * eased(seconds, 1.6f);
    eye = mix(from, eye, m_reach);
}

void ExpeditionCutscene::show(const JourneyGame &game, const Shot &shot, float seconds, bool cut)
{
    const RailRoute &route = game.route();
    const RailRoute::Place place = route.place(
        kept(game.distance() - shot.back, 1.0f, (std::max)(1.0f, route.length() - 1.0f)));
    const float heading = atan2f(place.forward.z, place.forward.x);
    const Pnt3f over(place.at.x, place.at.y + 5.0f, place.at.z);
    Pnt3f eye(place.at.x - sinf(heading) * shot.side, place.at.y + shot.up,
              place.at.z + cosf(heading) * shot.side);
    keepOut(over, eye, seconds, cut);
    m_camera.eye = eye;
    // (it tips with the rails half as much as they do)
    const float rises = 0.5f * asinf(kept(place.forward.y, -1.0f, 1.0f)) * cosf(shot.yaw);
    m_camera.forward = along(heading + shot.yaw + m_yaw, shot.pitch + rises + m_pitch);
    m_camera.fov = shot.fov;
}

float ExpeditionCutscene::hour() const
{
    struct Key
    {
        float at, hour;
    };
    if (m_kind == Kind::Finale)
        return mix(m_hourFrom, kNight, smooth(0.0f, 9.0f, m_time));
    if (m_years)
        return kMorning;
    // a day in two minutes
    // The last of the old days, hour by hour: later with every cut, or the sun
    // would be seen to run.
    constexpr Key kDay[] = {{0.0f, 7.5f},   {16.0f, 7.9f},   {16.0f, 8.6f},
                            {30.0f, 9.2f},  {30.0f, 16.4f},  {37.5f, 16.8f},
                            {37.5f, 17.0f}, {kYears, 17.5f}, {52.0f, 19.0f}};
    size_t i = 1;
    while (i + 1 < std::size(kDay) && kDay[i].at <= m_time)
        ++i;
    const float all = kDay[i].at - kDay[i - 1].at;
    const float t = all > 0.0f ? kept((m_time - kDay[i - 1].at) / all, 0.0f, 1.0f) : 1.0f;
    return mix(kDay[i - 1].hour, kDay[i].hour, t);
}

Expedition::Weather ExpeditionCutscene::weather(const JourneyGame &game) const
{
    if (m_kind == Kind::Finale)
        return Expedition::weatherWith(6.0f);
    if (m_kind == Kind::Intro && !m_years)
    {
        Expedition::Weather clear;
        clear.clouds = 0.2f + 0.6f * smooth(kYears, kYears + 5.0f, m_time);
        return clear;
    }
    return game.weather();
}

float ExpeditionCutscene::title() const
{
    return m_kind == Kind::Intro
               ? smooth(70.0f, 72.0f, m_time) * (1.0f - smooth(kLast - 1.6f, kLast - 0.2f, m_time))
               : 0.0f;
}

const char *ExpeditionCutscene::subtitle(float &strength) const
{
    struct Line
    {
        float from, to;
        const char *text;
    };
    constexpr Line kLines[] = {{2.0f, 7.4f, "Glimmer Central, in the old days"},
                               {24.4f, 29.4f, "Every island was a day's ride away"},
                               {46.4f, 50.2f, "Then, one by one, the lamps went out"},
                               {55.4f, 59.0f, "Many years later"}};
    strength = 0.0f;
    if (m_kind != Kind::Intro)
        return nullptr;
    for (const Line &line : kLines)
        if (m_time > line.from && m_time < line.to)
        {
            strength = smooth(line.from, line.from + 0.8f, m_time) *
                       (1.0f - smooth(line.to - 0.8f, line.to, m_time));
            return line.text;
        }
    return nullptr;
}

unsigned int ExpeditionCutscene::seated() const
{
    if (m_kind != Kind::Intro)
        return ~0u;
    if (m_years)
        return 0u;
    // (bit 1: the first coach)
    int gone = 0;
    for (const float peel : kPeels)
        gone += m_time > peel ? 1 : 0;
    return gone == 0 ? ~0u : (1u << (static_cast<int>(std::size(kPeels)) + 1 - gone)) - 2u;
}

int ExpeditionCutscene::cars() const
{
    return m_kind == Kind::Intro && m_years ? 1 : 6;
}

// Beside the train in the station: one comes in as it leaves. And over the Long
// Bridge, far across the water, another goes east while it follows the coast.
ExpeditionCutscene::Companion ExpeditionCutscene::companion() const
{
    using Way = std::vector<Pnt3f>;
    constexpr float kTown = 16.0f, kCoast = 30.0f; // seconds: until and from then
    if (m_kind != Kind::Intro || m_time >= kYears || (m_time >= kTown && m_time < kCoast))
        return {};
    static const Way kIn = [] {
        Way way;
        int home = 0;
        const std::vector<RealmRails::Station> &all = RealmRails::stations();
        for (size_t i = 0; i < all.size(); ++i)
            if (std::string(all[i].name) == "Glimmer Central")
                home = static_cast<int>(i);
        for (const RealmRails::Siding &siding : RealmRails::sidings())
            if (siding.station == home && siding.loop && siding.side > 0.0f)
                for (float at = -240.0f; at <= 20.0f; at += Companion::kStep)
                {
                    float side = 0.0f;
                    RealmRails::sidingAt(siding, at, side);
                    const RealmRails::Point p = RealmRails::placeBeside(home, at, side);
                    way.push_back(Pnt3f(p.x, p.y, p.z));
                }
        return way;
    }();
    static const Way kOut = [] {
        Way way;
        for (const RealmRails::Sample &sample : RealmRails::samples())
            if (sample.line == RealmRails::STRAIT && sample.along < 1500.0f &&
                sample.along >= Companion::kStep * static_cast<float>(way.size()))
                way.push_back(Pnt3f(sample.x, sample.y, sample.z));
        return way;
    }();
    Companion other;
    if (m_time < kTown)
    {
        // (gently to its stand)
        constexpr float kStops = 230.0f, kBefore = 104.0f, kLong = 9.5f;
        const float left = 1.0f - kept(m_time / kLong, 0.0f, 1.0f);
        other.way = &kIn;
        other.cars = 4;
        other.along = kStops - kBefore * left * left;
        other.speed = 2.0f * kBefore * left / kLong;
    }
    else
    {
        constexpr float kFast = 38.0f;
        other.way = &kOut;
        other.cars = 5;
        other.along = 600.0f + kFast * (m_time - kCoast);
        other.speed = kFast;
    }
    return other;
}

Pnt3f ExpeditionCutscene::guide(float part)
{
    const RealmRails::Gap &gap = RealmRails::crossings()[RealmRails::BROOK_BRIDGE];
    const RealmRails::Line &line = RealmRails::lines()[static_cast<size_t>(gap.line)];
    const float at = mix(static_cast<float>(gap.from), static_cast<float>(gap.to) + 2.0f,
                         kept(part, 0.0f, 1.0f));
    const int i = static_cast<int>(at);
    const RealmRails::Point p = RealmRails::at(line, i), q = RealmRails::at(line, i + 1);
    const float t = at - static_cast<float>(i);
    return Pnt3f(mix(p.x, q.x, t), mix(p.y, q.y, t) + 6.0f, mix(p.z, q.z, t));
}

//************************************************************************
//
// * As time goes by
//========================================================================
void ExpeditionCutscene::stop()
{
    World world = std::move(m_world);
    *this = ExpeditionCutscene();
    m_world = std::move(world);
}

void ExpeditionCutscene::hold(bool down)
{
    m_down = down;
    if (!down)
        m_held = 0.0f;
}

void ExpeditionCutscene::lookBy(float yaw, float pitch)
{
    m_yaw = kept(m_yaw + yaw, -1.3f, 1.3f);
    m_pitch = kept(m_pitch + pitch, -0.5f, 0.7f);
}

bool ExpeditionCutscene::takeCut()
{
    return std::exchange(m_cut, false);
}

ExpeditionCutscene::Act ExpeditionCutscene::act() const
{
    switch (m_kind)
    {
    case Kind::Intro:
        return m_time < kYears ? Act::Days : m_time < kAlone ? Act::Years : Act::Alone;
    case Kind::Finale:
        return m_time < kParade ? Act::Lights : m_time < kHome ? Act::Parade : Act::Home;
    default:
        return Act::None;
    }
}

bool ExpeditionCutscene::advance(JourneyGame &game, float seconds)
{
    if (!playing() || !(seconds > 0.0f))
        return false;
    if (m_down)
    {
        m_held += seconds;
        if (m_held >= kHold)
        {
            skip(game);
            return true;
        }
    }
    const int steps = (std::max)(1, static_cast<int>(ceilf(seconds / kTick)));
    const float tick = seconds / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i)
    {
        m_yaw -= m_yaw * eased(tick, 0.35f);
        m_pitch -= m_pitch * eased(tick, 0.35f);
        const Kind kind = m_kind;
        if (kind == Kind::Intro)
            tickIntro(game, tick);
        else
            tickFinale(game, tick);
        if (!playing())
            return true;
    }
    return false;
}

void ExpeditionCutscene::seek(JourneyGame &game, float time)
{
    constexpr float kPiece = 1.0f / 30.0f;
    m_quiet = true;
    while (m_kind == Kind::Intro && m_time < time)
        tickIntro(game, kPiece);
    m_quiet = false;
    m_cut = true;
}

void ExpeditionCutscene::skip(JourneyGame &game)
{
    if (m_kind == Kind::Intro)
        endIntro(game);
    else if (m_kind == Kind::Finale)
        endFinale(game);
}

// The forks ahead as the way wants them.
void ExpeditionCutscene::steer(JourneyGame &game) const
{
    const RailRoute::Fork &fork = game.route().fork();
    if (!fork.there())
        return;
    const RailWay::Step *const next = m_way.after(fork.anchor, m_gone);
    if (!next)
        return;
    for (size_t i = 0; i < fork.ways.size(); ++i)
        if (fork.ways[i].edge == next->edge.id && fork.ways[i].atB != next->on)
            for (size_t k = 0; k < fork.ways.size() && fork.chosen != static_cast<int>(i); ++k)
                if (!game.turn(fork.chosen < static_cast<int>(i) ? 1 : -1))
                    return;
}

void ExpeditionCutscene::go(JourneyGame &game, float to, float seconds)
{
    steer(game);
    game.lead((std::max)(0.0f, to - m_gone), seconds);
    m_gone += game.speed() * seconds; // (as far as there were rails)
}

//************************************************************************
//
// * The opening ride
//========================================================================
// From one place along m_way to another, as fast at each moment as `paces` have
// it against the rest: the table of where it is.
void ExpeditionCutscene::drive(float from, float to, const std::vector<Pace> &paces)
{
    constexpr float kEach = 0.05f; // seconds
    m_starts = paces.front().at;
    m_ends = paces.back().at;
    const int steps = (std::max)(1, static_cast<int>(lroundf((m_ends - m_starts) / kEach)));
    m_table.assign(1, 0.0f);
    for (int i = 0; i < steps; ++i)
    {
        const float t = m_starts + (static_cast<float>(i) + 0.5f) * kEach;
        size_t k = 1;
        while (k + 1 < paces.size() && paces[k].at <= t)
            ++k;
        const Pace &a = paces[k - 1], &b = paces[k];
        m_table.push_back(m_table.back() + mix(a.speed, b.speed, smooth(a.at, b.at, t)));
    }
    const float all = (std::max)(1.0e-3f, m_table.back());
    for (float &each : m_table)
        each = mix(from, to, each / all);
}

float ExpeditionCutscene::driven() const
{
    const int steps = static_cast<int>(m_table.size()) - 1;
    const float at =
        kept((m_time - m_starts) / (m_ends - m_starts), 0.0f, 1.0f) * static_cast<float>(steps);
    const int i = (std::min)(steps - 1, static_cast<int>(at));
    return mix(m_table[static_cast<size_t>(i)], m_table[static_cast<size_t>(i) + 1],
               at - static_cast<float>(i));
}

float ExpeditionCutscene::wayTo(const Pnt3f &at) const
{
    float least = 1.0e9f, there = 0.0f;
    for (float d = 0.0f; d < m_way.length(); d += 2.0f)
        if (const float off = apart(m_way.at(d).at, at); off < least)
        {
            least = off;
            there = d;
        }
    return there;
}

bool ExpeditionCutscene::intro(JourneyGame &game, const RailNetwork::Land &land)
{
    stop();
    m_land = land;
    JourneyMap::begin(game, land, RealmRails::INTACT);
    game.era().begin(RegionEra::Past);
    const RailNetwork &net = game.net();
    m_kind = Kind::Intro;
    m_cut = true;
    // (the way round that is short: along the coast and over the strait)
    m_way = RailWay::ride(net, station(net, "Glimmer Central"), {station(net, "Red Mine Town")});
    if (m_way.empty() || !m_way.put(game, kFrom))
    {
        endIntro(game);
        return false;
    }
    m_gone = kFrom;
    drive(kFrom, wayTo(besideRing(kMouth, 0.0f, 0.0f)) + 140.0f,
          {{0.0f, 0.0f},
           {4.6f, 0.0f},
           {9.0f, 13.0f},
           {16.0f, 36.0f},
           {23.0f, 52.0f},
           {kYears, 56.0f},
           {46.6f, 50.0f},
           {48.6f, 34.0f},
           {52.0f, 34.0f}});
    m_aboard = JourneySound::kEverybody;
    JourneySound::setAboard(m_aboard, 0.0f);
    film(game);
    return true;
}

// It is darkest: other rails under the train, and home on those, out of the
// mouth it went in by.
bool ExpeditionCutscene::turnAges(JourneyGame &game)
{
    if (!JourneyMap::change(game, RealmRails::WEATHERED))
        return false;
    m_years = true;
    game.progress().watch.set(kMorning);
    const RailNetwork &net = game.net();
    m_way = RailWay::ride(net, station(net, "Red Mine Town"),
                          {station(net, "Glimmer Central"),
                           JourneyMap::crossingEnd(net, RealmRails::BROOK_BRIDGE, false)});
    const float mouth = wayTo(besideRing(kMouth, 0.0f, 0.0f));
    m_gone = mouth - 96.0f;
    if (m_way.empty() || !m_way.put(game, m_gone))
        return false;
    drive(m_gone, mouth + 190.0f,
          {{m_time, 28.0f}, {55.0f, 28.0f}, {kHomeAt, 42.0f}, {kHomeAt + 0.1f, 42.0f}});
    return true;
}

// Out of the mist over the strait, to the station it set out from: through it,
// and to where the rails end.
bool ExpeditionCutscene::comeHome(JourneyGame &game)
{
    m_home = m_cut = true;
    m_gone = m_way.length() - RealmRails::crossings()[RealmRails::BROOK_BRIDGE].begins - 150.0f;
    if (!m_way.put(game, m_gone))
        return false;
    drive(m_gone, m_way.length() - kShort,
          {{kHomeAt, 22.0f}, {68.0f, 20.0f}, {76.0f, 19.0f}, {kStands, 0.0f}, {kIntro, 0.0f}});
    return true;
}

void ExpeditionCutscene::tickIntro(JourneyGame &game, float seconds)
{
    m_time += seconds;
    if (m_time >= kIntro)
    {
        // (the train already stands there)
        endIntro(game);
        return;
    }
    if (m_years && !m_home && m_time >= kHomeAt && !comeHome(game))
    {
        endIntro(game);
        return;
    }
    go(game, driven(), seconds);
    if (!m_years && m_time > kDarkens)
        game.era().beginTunnelTransition(kLongDark);
    if (game.era().takeFlip() && !turnAges(game))
    {
        endIntro(game);
        return;
    }
    // whose instruments still play: theirs who sit there; in the end only the
    // rain, and the piano
    const unsigned int aboard = seated() >> 1 & JourneySound::kEverybody;
    if (aboard != m_aboard)
    {
        m_aboard = aboard;
        JourneySound::setAboard(aboard, 1.8f);
    }
    constexpr std::pair<float, JourneySound::Bell> kBells[] = {
        {0.8f, JourneySound::Bell::Clock},
        {3.6f, JourneySound::Bell::Whistle},
        {25.4f, JourneySound::Bell::Whistle},
        {45.0f, JourneySound::Bell::Whistle}};
    if (m_rung < static_cast<int>(std::size(kBells)) && m_time >= kBells[m_rung].first)
    {
        if (!m_quiet)
            JourneySound::ring(kBells[m_rung].second);
        ++m_rung;
    }

    m_shade =
        (std::max)(game.era().look().shade, 1.0f - smooth(0.1f, kDip, fabsf(m_time - kHomeAt)));
    m_shade = (std::max)(m_shade, 1.0f - smooth(0.0f, 1.2f, m_time));
    m_lights.clear();
    if (!m_years && m_time > kYears)
        // the lamps under the tunnel's roof, one after the other
        for (float in = 10.0f; in < 180.0f; in += 15.0f)
        {
            const Pnt3f lamp = besideRing(kMouth - in, 0.0f, 10.5f);
            if (apart(lamp, m_camera.eye) < 130.0f)
                m_lights.push_back({lamp, 0.7f, 0.9f});
        }
    if (m_time > kStands - 1.0f)
    {
        // from the lamp of the engine over to the other side
        const RailRoute::Place lamp = game.front();
        const Pnt3f from(lamp.at.x - lamp.forward.x * 1.7f, lamp.at.y + 4.78f,
                         lamp.at.z - lamp.forward.z * 1.7f);
        const float t = smooth(kStands - 1.0f, kIntro - 0.2f, m_time);
        Pnt3f at = mix(from, guide(0.0f), kept(3.0f * t, 0.0f, 1.0f));
        if (t > 1.0f / 3.0f)
            at = guide(1.5f * t - 0.5f);
        at.y += 0.7f * sinf(2.2f * m_time);
        m_lights.push_back({at, 1.0f, smooth(kStands - 1.0f, kStands, m_time)});
    }
    film(game);
}

// As after it: one engine in the rain, before the bridge.
void ExpeditionCutscene::endIntro(JourneyGame &game)
{
    const bool watched = m_time >= kIntro && m_years;
    if (!watched)
    {
        JourneyMap::begin(game, m_land, RealmRails::WEATHERED);
        const RailNetwork &net = game.net();
        const RailWay way =
            RailWay::ride(net, station(net, "Glimmer Central"),
                          {JourneyMap::crossingEnd(net, RealmRails::BROOK_BRIDGE, false)});
        way.put(game, way.length() - kShort);
    }
    game.stand();
    game.era().skipTunnel();
    game.era().takeFlip();
    game.progress().watch.set(kMorning);
    JourneySound::setAboard(0, watched ? 4.0f : 1.5f);
    stop();
    m_cut = !watched;
}

//************************************************************************
//
// * The finale
//========================================================================
// How far everything is over the rails from an anchor: for a light that runs
// over all of them at once.
void ExpeditionCutscene::runLights(const RailNetwork &net, int from)
{
    using Next = std::pair<float, int>;
    std::map<int, float> least{{from, 0.0f}};
    std::priority_queue<Next, std::vector<Next>, std::greater<Next>> open;
    open.push({0.0f, from});
    while (!open.empty())
    {
        const auto [length, here] = open.top();
        open.pop();
        if (length > least[here])
            continue;
        for (const RailNetwork::Port &port : net.ports(here))
        {
            const RailNetwork::Edge &edge = *net.edge(port.edge);
            const int next = port.atB ? edge.a : edge.b;
            const float all = length + edge.length();
            if (const auto it = least.find(next); it != least.end() && it->second <= all)
                continue;
            least[next] = all;
            open.push({all, next});
        }
    }
    m_runs.clear();
    m_furthest = 0.0f;
    for (const RailNetwork::Edge &edge : net.edges())
        if (const auto a = least.find(edge.a), b = least.find(edge.b);
            a != least.end() && b != least.end())
        {
            m_runs.push_back({edge, a->second, b->second});
            m_furthest = (std::max)(m_furthest, 0.5f * (a->second + b->second + edge.length()));
        }
}

bool ExpeditionCutscene::finale(JourneyGame &game)
{
    if (!game.expedition())
        return false;
    int peak = -1;
    for (const JourneyGame::Station &stop : game.stations())
        if (stop.region == Realm::PEAK)
            peak = stop.anchor;
    if (peak < 0)
        return false;
    stop();
    m_kind = Kind::Finale;
    m_hourFrom = game.hour();
    // (over midnight rather than back through the day)
    if (m_hourFrom > kNight + 0.5f)
        m_hourFrom -= 24.0f;
    m_land = game.land();
    runLights(game.net(), peak);
    // (whoever is aboard: past every grand station that has its rails back)
    const int home = station(game.net(), "Glimmer Central");
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    for (size_t i = 0; i < all.size(); ++i)
        if (const int anchor = JourneyMap::stationAnchor(game.net(), static_cast<int>(i));
            all[i].tracks > 1 && anchor >= 0 && anchor != home &&
            !RailWay::shortest(game.net(), home, anchor).empty())
            m_towns.push_back(anchor);
    if (m_towns.empty())
        m_towns.push_back(home);
    // into the station, gently
    const float speed = (std::max)(0.0f, game.speed());
    const float halt = game.route().find(peak, game.distance() - 0.5f);
    m_stopsAfter = halt >= 0.0f ? halt - game.distance() : speed * speed / 72.0f;
    m_stopsIn = speed > 4.0f ? kept(2.0f * m_stopsAfter / speed, 0.5f, 8.0f)
                             : kept(m_stopsAfter / 6.0f, 0.5f, 8.0f);
    const Realm::Site &dome = Realm::site(Realm::OBSERVATORY);
    const Pnt3f at = game.front().at;
    m_around = atan2f(at.z - dome.z, at.x - dome.x) + 0.6f;
    JourneySound::setAboard(JourneySound::kEverybody, 3.0f);
    JourneySound::ring(JourneySound::Bell::Lit);
    tickFinale(game, 1.0e-3f);
    return true;
}

void ExpeditionCutscene::tickFinale(JourneyGame &game, float seconds)
{
    m_time += seconds;
    m_lights.clear();
    m_beam.strength = 0.0f;
    m_shade = 0.0f;
    if (m_time >= kFinale)
    {
        endFinale(game);
        return;
    }
    if (m_time < kParade)
    {
        const float t = kept(m_time / m_stopsIn, 0.0f, 1.0f);
        const float to = m_stopsAfter * (1.0f - (1.0f - t) * (1.0f - t));
        const float units = (std::max)(0.0f, to - m_gone);
        game.lead(units, seconds);
        m_gone += game.speed() * seconds;
        // round the dome, up and out
        const Realm::Site &dome = Realm::site(Realm::OBSERVATORY);
        const float out = smooth(0.0f, kParade, m_time);
        const float turn = m_around + 0.075f * m_time, away = mix(120.0f, 330.0f, out);
        Pnt3f eye(dome.x + away * cosf(turn), dome.level + mix(38.0f, 105.0f, out),
                  dome.z + away * sinf(turn));
        const Pnt3f to3(dome.x, dome.level + mix(34.0f, 52.0f, out), dome.z);
        if (m_world.ground)
            eye.y = (std::max)(eye.y, m_world.ground(eye.x, eye.z) + 14.0f);
        m_camera.eye = eye;
        m_camera.forward = Pnt3f(to3.x - eye.x, to3.y - eye.y, to3.z - eye.z);
        m_camera.forward.normalize();
        m_camera.forward = along(atan2f(m_camera.forward.z, m_camera.forward.x) + m_yaw,
                                 asinf(kept(m_camera.forward.y, -1.0f, 1.0f)) + m_pitch);
        m_camera.fov = 66.0f;
        // the light: slowly down the mountain, then over all there is
        m_beam.at = Pnt3f(dome.x, dome.level + dome.top, dome.z);
        m_beam.heading = m_around + 0.9f + 0.42f * m_time;
        m_beam.strength = smooth(1.0f, 5.0f, m_time);
        const float run = smooth(3.0f, kParade, m_time);
        const float front = m_furthest * run * run;
        for (const Run &each : m_runs)
            for (int i = 0; i < 4 && m_time > 3.0f; ++i)
            {
                const float d = front - 22.0f * static_cast<float>(i);
                const float length = each.edge.length(),
                            fades = 1.0f - 0.22f * static_cast<float>(i);
                for (const bool fromA : {true, false})
                {
                    const float in = d - (fromA ? each.a : each.b);
                    // (where the two meet neither goes on)
                    const float meets =
                        0.5f * (length + (fromA ? each.b - each.a : each.a - each.b));
                    if (in < 0.0f || in > (std::min)(length, meets))
                        continue;
                    Pnt3f at = each.edge.along(fromA ? in : length - in).at;
                    at.y += 3.0f;
                    m_lights.push_back({at, 1.4f * fades, fades});
                }
            }
        return;
    }
    if (m_time < kHome)
    {
        const float each =
            (kHome - kParade) / static_cast<float>((std::max)(size_t{1}, m_towns.size()));
        const int town = (std::min)(static_cast<int>(m_towns.size()) - 1,
                                    static_cast<int>((m_time - kParade) / each));
        const float in = m_time - kParade - each * static_cast<float>((std::max)(0, town));
        bool cut = false;
        if (town != m_town)
        {
            m_town = town;
            cut = m_cut = true;
            float middle = 0.0f;
            m_way = RailWay::past(game.net(), m_towns[static_cast<size_t>(town)], 430.0f, 460.0f,
                                  middle);
            m_gone = (std::min)(JourneyGame::kTrain + 4.0f, m_way.length());
            m_whole = (std::min)(m_way.length() - 6.0f, m_gone + 94.0f * each);
            m_way.put(game, m_gone);
            if (town == 0 || town == 3)
                JourneySound::ring(JourneySound::Bell::Whistle);
        }
        const float start = (std::min)(JourneyGame::kTrain + 4.0f, m_way.length());
        go(game, mix(start, m_whole, kept(in / each, 0.0f, 1.0f)), seconds);
        // the same looks as in the opening ride
        static const Shot kLooks[] = {{0.0f, 4.6f, 0.0f, 7.0f, 0.25f, -0.03f, 74.0f},
                                      {0.0f, 40.0f, 0.0f, 13.0f, 0.0f, -0.08f, 70.0f},
                                      {0.0f, -17.0f, 5.5f, 7.5f, kPi + 0.26f, -0.06f, 64.0f},
                                      {0.0f, 34.0f, 7.0f, 10.0f, -0.16f, 0.0f, 68.0f},
                                      {0.0f, 36.0f, -7.0f, 11.0f, 0.14f, -0.04f, 72.0f}};
        show(game, kLooks[(std::max)(0, town) % 5], seconds, cut);
        m_shade = (std::max)(1.0f - smooth(0.0f, 0.55f, in), smooth(each - 0.45f, each, in));
        return;
    }
    // home
    bool cut = false;
    if (m_town != -2)
    {
        m_town = -2;
        cut = m_cut = true;
        float middle = 0.0f;
        m_way = RailWay::past(game.net(), station(game.net(), "Glimmer Central"), 780.0f, 60.0f,
                              middle);
        m_whole = middle + 17.0f;
        m_gone = (std::min)(JourneyGame::kTrain + 4.0f, m_whole);
        m_before = m_gone;
        m_way.put(game, m_gone);
        JourneySound::ring(JourneySound::Bell::Clock);
    }
    const float t = kept((m_time - kHome) / 15.0f, 0.0f, 1.0f);
    go(game, mix(m_before, m_whole, 1.0f - (1.0f - t) * (1.0f - t)), seconds);
    static const std::vector<Shot> kClosing = {{0.0f, 26.0f, 13.0f, 12.0f, -0.34f, -0.14f, 68.0f},
                                               {82.0f, 32.2f, 0.0f, 12.42f, 0.0f, -0.24f, 70.0f}};
    show(game, shotAt(kClosing, m_time, 6.0f), seconds, cut);
    m_shade = 1.0f - smooth(kHome, kHome + 0.8f, m_time);
}

// Home, and everything there is to build with.
void ExpeditionCutscene::endFinale(JourneyGame &game)
{
    const bool watched = m_time >= kFinale;
    if (!watched)
    {
        float middle = 0.0f;
        const RailWay way = RailWay::past(game.net(), station(game.net(), "Glimmer Central"),
                                          780.0f, 60.0f, middle);
        way.put(game, middle + 17.0f);
    }
    game.stand();
    if (!game.finaleSeen()) // (watched again it changes nothing)
        game.progress().blueprints.setSandbox(true);
    game.setFinaleSeen();
    game.progress().watch.set(kNight);
    JourneySound::setAboard(JourneySound::kEverybody, 2.0f);
    stop();
    m_cut = !watched;
}

//************************************************************************
//
// * Outside of them
//========================================================================
// Where one gets on nothing is played: they are aboard, and the train is the
// player's all the while.
bool ExpeditionCutscene::watch(JourneyGame &game, float)
{
    if (playing())
        return false;
    m_lights.clear();
    if (game.meeting())
        game.endReunion();
    if (const unsigned int aboard = game.progress().blueprints.mask();
        game.expedition() && aboard != m_aboard)
    {
        m_aboard = aboard; // (what is known of the towns is heard)
        JourneySound::setAboard(aboard, 5.0f);
    }
    return false;
}

bool ExpeditionCutscene::landmarksDone(const JourneyGame &game)
{
    if (!game.expedition() || game.finaleSeen() || !game.manned() || game.meeting())
        return false;
    const Pnt3f at = game.front().at;
    bool there = false;
    for (size_t i = 0; i < game.stations().size(); ++i)
    {
        const JourneyGame::Station &stop = game.stations()[i];
        if (stop.region == Realm::PEAK)
            there = there || apart(stop.rails, at) < 40.0f;
        else if (stop.traveler >= 0 && !game.joined(static_cast<int>(i)))
            return false; // (its town has no rails yet)
    }
    return there;
}
