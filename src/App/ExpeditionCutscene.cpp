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
constexpr float kBlend = 3.0f;        // from one shot to the next
// The rock tunnel of the ring: its first control point.
constexpr int kTunnel = 1351;
constexpr float kBeforeTunnel = 0.6f; // seconds: when it begins to get dark
// The two spells of mist before it, in which seats empty.
constexpr float kMists[] = {131.4f, 135.6f};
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

// Where the town's rails end now, along the ring from its station.
float toBrook()
{
    return RealmRails::crossings()[RealmRails::BROOK_BRIDGE].begins;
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
const std::vector<ExpeditionCutscene::Shot> &ExpeditionCutscene::introShots()
{
    // (the last one is the driving camera's own place, JourneyPlay)
    static const std::vector<Shot> all = {
        // the old days: morning at sea, and into the town
        {0.0f, -19.0f, 4.4f, 8.5f, kPi + 0.16f, -0.12f, 62.0f},
        {5.5f, 4.6f, 0.0f, 7.0f, 0.10f, -0.05f, 74.0f},
        {12.5f, 16.0f, -15.0f, 9.0f, 0.62f, -0.10f, 70.0f},
        // over the strait
        {20.0f, 48.0f, 0.0f, 19.0f, 0.0f, -0.22f, 70.0f},
        {28.0f, 4.6f, 0.0f, 7.0f, 0.75f, -0.04f, 74.0f},
        // the tea country
        {35.5f, 10.0f, 17.0f, 8.0f, -0.70f, -0.10f, 68.0f},
        {44.0f, 4.6f, 0.0f, 7.0f, -0.35f, 0.02f, 74.0f},
        {52.0f, 56.0f, 0.0f, 26.0f, 0.0f, -0.28f, 68.0f},
        // under the great mountain, in the evening
        {62.0f, 4.6f, 0.0f, 7.0f, 0.30f, 0.12f, 74.0f},
        {73.0f, -15.0f, -5.0f, 7.5f, kPi - 0.22f, -0.10f, 62.0f},
        {81.0f, 44.0f, 6.0f, 15.0f, -0.10f, -0.14f, 70.0f},
        // the springs, and down to the harbour's lights
        {89.0f, 12.0f, 16.0f, 8.0f, -0.80f, -0.08f, 68.0f},
        {97.5f, 4.6f, 0.0f, 7.0f, 0.25f, -0.02f, 74.0f},
        {105.0f, 14.0f, -17.0f, 9.0f, 0.75f, -0.10f, 68.0f},
        // under the sea
        {113.5f, 4.6f, 0.0f, 6.6f, 0.45f, 0.14f, 76.0f},
        {121.0f, 4.6f, 0.0f, 6.6f, -0.55f, 0.16f, 76.0f},
        // the years: back along the seats
        {128.0f, -11.0f, 0.0f, 6.4f, kPi, -0.12f, 66.0f},
        {136.5f, 4.6f, 0.0f, 6.8f, 0.0f, 0.0f, 72.0f},
        {144.0f, 34.0f, 0.0f, 13.0f, 0.12f, -0.20f, 70.0f},
        // alone
        {152.0f, -13.0f, 4.0f, 6.8f, kPi + 0.22f, -0.12f, 60.0f},
        {161.0f, 4.6f, 0.0f, 6.8f, 0.16f, -0.02f, 72.0f},
        {170.0f, 32.2f, 0.0f, 12.42f, 0.0f, -0.24f, 70.0f},
    };
    return all;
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
    constexpr Key kDay[] = {{0.0f, 6.4f},   {18.0f, 8.0f},   {46.0f, 12.5f}, {74.0f, 17.3f},
                            {92.0f, 18.4f}, {108.0f, 20.6f}, {140.0f, 23.0f}};
    size_t i = 1;
    while (i + 1 < std::size(kDay) && kDay[i].at < m_time)
        ++i;
    const float t = kept((m_time - kDay[i - 1].at) / (kDay[i].at - kDay[i - 1].at), 0.0f, 1.0f);
    return mix(kDay[i - 1].hour, kDay[i].hour, t);
}

Expedition::Weather ExpeditionCutscene::weather(const JourneyGame &game) const
{
    if (m_kind == Kind::Finale)
        return Expedition::weatherWith(6.0f);
    if (m_kind == Kind::Intro && !m_years)
    {
        Expedition::Weather clear;
        clear.clouds = 0.2f + 0.6f * smooth(kYears, kYears + 8.0f, m_time);
        clear.aurora = 1.0f - smooth(kYears - 6.0f, kYears + 4.0f, m_time);
        return clear;
    }
    return game.weather();
}

float ExpeditionCutscene::title() const
{
    return m_kind == Kind::Intro ? smooth(175.0f, 177.5f, m_time) *
                                       (1.0f - smooth(kIntro - 2.6f, kIntro - 0.2f, m_time))
                                 : 0.0f;
}

unsigned int ExpeditionCutscene::seated() const
{
    if (m_kind != Kind::Intro)
        return ~0u;
    if (m_years)
        return 0u;
    // the last two, and the two before them (bit 1: the first cart)
    return m_time > kMists[1] ? 0x02u : m_time > kMists[0] ? 0x0eu : ~0u;
}

int ExpeditionCutscene::cars() const
{
    return m_kind == Kind::Intro && m_years ? 1 : 6;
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
// How much of its way it has gone after so many seconds: it starts, slows for
// the tunnel, and rolls out from the town's edge to the bridge.
float ExpeditionCutscene::driven(float time) const
{
    static constexpr int kSteps = 1850; // (static: not every compiler takes it into the lambda)
    static const std::array<float, kSteps + 1> kGone = [] {
        std::array<float, kSteps + 1> gone = {};
        for (int i = 1; i <= kSteps; ++i)
        {
            const float t = kIntro * (static_cast<float>(i) - 0.5f) / kSteps;
            const float fast = mix(0.38f, 1.0f, smooth(0.0f, 9.0f, t)) *
                               (1.0f - 0.24f * smooth(132.0f, 138.0f, t)) *
                               (1.0f - smooth(156.0f, 178.0f, t));
            gone[static_cast<size_t>(i)] = gone[static_cast<size_t>(i) - 1] + fast;
        }
        for (float &each : gone)
            each /= gone.back() > 0.0f ? gone.back() : 1.0f;
        return gone;
    }();
    const float at = kept(time / kIntro, 0.0f, 1.0f) * kSteps;
    const int i = (std::min)(kSteps - 1, static_cast<int>(at));
    return mix(kGone[static_cast<size_t>(i)], kGone[static_cast<size_t>(i) + 1],
               at - static_cast<float>(i));
}

bool ExpeditionCutscene::intro(JourneyGame &game, const RailNetwork::Land &land)
{
    stop();
    m_land = land;
    JourneyMap::begin(game, land, RealmRails::INTACT);
    game.era().begin(RegionEra::Past);
    const RailNetwork &net = game.net();
    const int home = station(net, "Glimmer Central");
    m_kind = Kind::Intro;
    m_cut = true;
    m_way = RailWay::ride(net, station(net, "The Sea Station"),
                          {home, station(net, "Tea Terraces"), station(net, "Bamboo Halt"),
                           station(net, "Cloud Foot"), station(net, "Misty Springs"),
                           station(net, "Tide Harbour"), station(net, "The Sunken Beach"), home});
    constexpr float kFrom = 24.0f; // of its front, past the platform's middle
    if (m_way.empty() || !m_way.put(game, kFrom))
    {
        endIntro(game);
        return false;
    }
    m_gone = kFrom;
    m_whole = m_way.length() + toBrook() - kShort;
    // where the tunnel is on this way: the nearest it comes to its mouth
    const RealmRails::Point mouth = RealmRails::at(RealmRails::lines()[RealmRails::RING], kTunnel);
    float least = 1.0e9f;
    for (float d = 0.0f; d < m_way.length(); d += 4.0f)
        if (const float off = apart(m_way.at(d).at, Pnt3f(mouth.x, mouth.y, mouth.z)); off < least)
        {
            least = off;
            m_tunnel = d;
        }
    m_aboard = JourneySound::kEverybody;
    JourneySound::setAboard(m_aboard, 0.0f);
    show(game, introShots()[0], 0.0f, true);
    return true;
}

// It is darkest: other rails under the train, and what is left of its way.
bool ExpeditionCutscene::turnAges(JourneyGame &game)
{
    if (!JourneyMap::change(game, RealmRails::WEATHERED))
        return false;
    m_years = true;
    game.progress().watch.set(kMorning);
    int source = 0;
    float u = 0.0f;
    bool on = true;
    game.route().where(source, u, on);
    const RailNetwork &net = game.net();
    const RailNetwork::Edge *const edge = net.edgeAt(source, u);
    if (!edge)
        return false;
    const RailNetwork::Rails &rails = *edge->rails;
    const float along = rails.distanceAt(u - rails.shift) - rails.distanceAt(edge->from);
    m_way = RailWay::ride(net, edge->id, on, along, {station(net, "Glimmer Central")});
    if (m_way.empty())
        return false;
    m_before += m_gone;
    m_gone = 0.0f;
    m_whole = m_before + m_way.length() + toBrook() - kShort;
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
    const float to = 24.0f + (m_whole - 24.0f) * driven(m_time) - m_before;
    go(game, to, seconds);
    const float speed = game.speed();
    if (!m_years && m_before + m_gone > m_tunnel - kBeforeTunnel * speed)
        game.era().beginTunnelTransition();
    if (game.era().takeFlip() && !turnAges(game))
    {
        endIntro(game);
        return;
    }
    // whose instruments still play: theirs who sit there
    const unsigned int aboard = seated() >> 1 & JourneySound::kEverybody;
    if (aboard != m_aboard)
    {
        m_aboard = aboard;
        JourneySound::setAboard(aboard, aboard == 0 ? 7.0f : 3.5f);
    }
    constexpr std::pair<float, JourneySound::Bell> kBells[] = {{1.2f, JourneySound::Bell::Whistle},
                                                               {13.0f, JourneySound::Bell::Clock},
                                                               {76.0f, JourneySound::Bell::Whistle},
                                                               {107.0f, JourneySound::Bell::Clock}};
    if (m_rung < static_cast<int>(std::size(kBells)) && m_time >= kBells[m_rung].first)
        JourneySound::ring(kBells[m_rung++].second);

    m_shade = game.era().look().shade;
    for (const float mist : kMists)
        m_shade = (std::max)(m_shade, 0.86f * smooth(1.3f, 0.2f, fabsf(m_time - mist)));
    m_lights.clear();
    if (m_time > 176.0f)
    {
        // from the lamp of the engine over to the other side
        const RailRoute::Place lamp = game.front();
        const Pnt3f from(lamp.at.x + lamp.forward.x * 3.4f, lamp.at.y + 2.6f,
                         lamp.at.z + lamp.forward.z * 3.4f);
        const float t = smooth(176.0f, kIntro - 0.5f, m_time);
        Pnt3f at = mix(from, guide(0.0f), kept(3.0f * t, 0.0f, 1.0f));
        if (t > 1.0f / 3.0f)
            at = guide(1.5f * t - 0.5f);
        at.y += 0.7f * sinf(2.2f * m_time);
        m_lights.push_back({at, 1.0f, smooth(176.0f, 177.5f, m_time)});
    }
    show(game, shotAt(introShots(), m_time, m_time > 168.0f ? 5.5f : kBlend), seconds, false);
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
    for (size_t i = 0; i < game.stations().size(); ++i)
        if (game.stations()[i].traveler >= 0 && game.joined(static_cast<int>(i)))
            m_towns.push_back(static_cast<int>(i));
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
            const JourneyGame::Station &stop =
                game.stations()[static_cast<size_t>(m_towns[static_cast<size_t>(town)])];
            m_way = RailWay::past(game.net(), stop.anchor, 430.0f, 460.0f, middle);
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
                                      {0.0f, 46.0f, 0.0f, 19.0f, 0.0f, -0.18f, 70.0f},
                                      {0.0f, -17.0f, 5.5f, 7.5f, kPi + 0.26f, -0.06f, 64.0f},
                                      {0.0f, 10.0f, 17.0f, 8.0f, -0.72f, -0.06f, 68.0f},
                                      {0.0f, 40.0f, -8.0f, 15.0f, 0.12f, -0.12f, 72.0f}};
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
    static const std::vector<Shot> kLast = {{0.0f, 26.0f, 13.0f, 12.0f, -0.34f, -0.14f, 68.0f},
                                            {82.0f, 32.2f, 0.0f, 12.42f, 0.0f, -0.24f, 70.0f}};
    show(game, shotAt(kLast, m_time, 6.0f), seconds, cut);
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
// * A reunion
//========================================================================
bool ExpeditionCutscene::clear(const Pnt3f &from, const Pnt3f &to) const
{
    const float length = apart(from, to);
    for (float d = 0.0f; m_world.solid && d < length + 0.8f; d += 0.8f)
    {
        const Pnt3f there = mix(from, to, d / (std::max)(1.0f, length));
        if (m_world.solid(there.x, there.y, there.z))
            return false;
    }
    return true;
}

bool ExpeditionCutscene::watch(JourneyGame &game, float seconds)
{
    if (playing())
        return false;
    m_lights.clear();
    if (m_down && game.meeting())
    {
        m_held += seconds;
        if (m_held >= kHold)
        {
            game.endReunion();
            hold(false);
        }
    }
    if (const unsigned int aboard = game.progress().blueprints.mask();
        game.expedition() && aboard != m_aboard)
    {
        m_aboard = aboard; // (the instrument they bring)
        JourneySound::setAboard(aboard, 5.0f);
    }
    if (!game.meeting())
    {
        m_met = -1;
        m_watching = (std::max)(0.0f, m_watching - seconds / 1.1f);
        return false;
    }
    const JourneyGame::Station &stop = game.stations()[static_cast<size_t>(game.reuniting())];
    const bool begins = m_met != game.reuniting();
    if (begins)
    {
        m_met = game.reuniting();
        m_way = RailWay::shortest(game.net(), stop.anchor, game.net().main());
    }
    const float t = game.reunitingFor();
    m_watching =
        smooth(0.0f, 1.0f, t) * (1.0f - smooth(JourneyGame::kMet - 1.2f, JourneyGame::kMet, t));
    // from the other side of the rails: who comes over, and gets on
    const Pnt3f at = game.route().place(game.distance() - 4.0f).at;
    const Pnt3f on = game.front().forward;
    float sx = at.x - stop.at.x, sz = at.z - stop.at.z;
    const float away = (std::max)(1.0f, hypotf(sx, sz));
    sx /= away;
    sz /= away;
    const Pnt3f them(at.x - sx * 4.0f, at.y + 3.2f, at.z - sz * 4.0f);
    // (across from them, but under some of the roofs only along the rails)
    struct Stand
    {
        float across, along, up;
    };
    constexpr Stand kStands[] = {{15.0f, -9.0f, 8.5f}, {15.0f, 10.0f, 8.5f}, {9.0f, 14.0f, 6.0f},
                                 {5.0f, 20.0f, 5.5f},  {0.0f, 24.0f, 5.0f},  {4.0f, -26.0f, 6.0f}};
    const auto stands = [&](const Stand &stand) {
        return Pnt3f(at.x + sx * stand.across + on.x * stand.along, at.y + stand.up,
                     at.z + sz * stand.across + on.z * stand.along);
    };
    const Pnt3f high(at.x + sx * 34.0f, at.y + 34.0f, at.z + sz * 34.0f);
    if (begins)
    {
        const Pnt3f over(them.x, them.y + 1.5f, them.z);
        m_stands = 0;
        while (m_stands + 1 < std::size(kStands) && !clear(over, stands(kStands[m_stands])))
            ++m_stands;
        m_roofed = !clear(stands(kStands[m_stands]), high) ||
                   !clear(high, Pnt3f(at.x, at.y + 4.0f, at.z)) ||
                   !clear(high, Pnt3f(at.x + on.x * 40.0f, at.y + 6.0f, at.z + on.z * 40.0f)) ||
                   !clear(high, Pnt3f(at.x - on.x * 40.0f, at.y + 6.0f, at.z - on.z * 40.0f));
    }
    const Pnt3f near = stands(kStands[m_stands]);
    // then up, after the light that runs home, where there is a way
    const float rises =
        m_roofed ? 0.0f : smooth(JourneyGame::kSits + 0.4f, JourneyGame::kSits + 3.4f, t);
    const float run = smooth(JourneyGame::kSits + 0.6f, JourneyGame::kMet - 0.8f, t);
    const float gone = m_way.length() * run * run;
    Pnt3f light = m_way.empty() ? them : m_way.at(gone).at;
    light.y += 3.0f;
    // (no further off than one sees: after that only the way it went)
    const Pnt3f to(light.x - at.x, 0.0f, light.z - at.z);
    const float far = (std::max)(1.0f, hypotf(to.x, to.z));
    const Pnt3f seen(at.x + to.x * (std::min)(1.0f, 260.0f / far), at.y + 2.0f,
                     at.z + to.z * (std::min)(1.0f, 260.0f / far));
    Pnt3f eye = mix(near, high, rises);
    const Pnt3f looks = mix(them, seen, rises * smooth(0.0f, 60.0f, far));
    m_camera.eye = eye;
    m_camera.forward = Pnt3f(looks.x - eye.x, looks.y - eye.y, looks.z - eye.z);
    m_camera.forward.normalize();
    m_camera.fov = mix(56.0f, 68.0f, rises);
    for (int i = 0; i < 6 && run > 0.0f; ++i)
        if (const float d = gone - 9.0f * static_cast<float>(i); d >= 0.0f)
        {
            Pnt3f tail = m_way.at(d).at;
            tail.y += 3.0f;
            const float fades = 1.0f - 0.15f * static_cast<float>(i);
            m_lights.push_back({tail, fades, fades});
        }
    return true;
}
