/************************************************************************
     File:        JourneyGame.cpp

     Comment:     See JourneyGame.h.

*************************************************************************/

#include "JourneyGame.h"

#include <math.h>

#include <algorithm>
#include <sstream>

namespace
{
constexpr float kTick = 1.0f / 120.0f;
constexpr float kEngine = 9.0f, kBrakes = 18.0f, kDrag = 0.10f;
constexpr float kGentle = 9.0f;                // brakes, to a stop nobody asked for
constexpr float kFades = 0.11f, kKept = 0.05f; // a second; with someone minding it
constexpr float kForkSight = 3.6f;             // seconds
constexpr float kForkStop = 7.0f;              // before the ways part
constexpr float kHaltSight = 70.0f;
constexpr float kDim = 22.0f, kBright = 43.0f; // the speeds its light is out and full at
constexpr float kAhead = 45.0f;                // of its front, where its light is brightest
constexpr float kPourRate = 0.42f;             // of the lamp a second, at full light

float smooth(float a, float b, float v)
{
    const float t = (std::min)(1.0f, (std::max)(0.0f, (v - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

float towards(float v, float target, float step)
{
    return v < target ? (std::min)(target, v + step) : (std::max)(target, v - step);
}
} // namespace

void JourneyGame::start(const RailNetwork::Land &land, const Pnt3f &from, float heading,
                        float length, const Pnt3f &lamp)
{
    *this = JourneyGame();
    m_from = from;
    m_beacons[0].lamp = lamp;
    m_net.start(land);
    constexpr float kEach = 10.0f;
    const int count = static_cast<int>(length / kEach);
    std::vector<Pnt3f> points;
    for (int i = -1; i <= count + 1; ++i)
    {
        const float s = static_cast<float>(i) * kEach;
        const float down = smooth(30.0f, length - 10.0f, s);
        points.emplace_back(from.x + cosf(heading) * s,
                            from.y + (RailNetwork::kSea - from.y) * down,
                            from.z + sinf(heading) * s);
    }
    const Pnt3f way(cosf(heading), 0.0f, sinf(heading));
    const int first = m_net.addOld(points[1], way);
    const int last = m_net.addOld(points[points.size() - 2], way);
    const int edge = m_net.addOld(first, last, points);
    m_net.setMain(first);
    m_route.start(m_net, edge, true, kTrain, kTrain);
}

void JourneyGame::setBeacons(std::vector<Beacon> beacons)
{
    if (beacons.empty())
        return;
    m_beacons = std::move(beacons);
    m_at = 0;
    askWhich();
}

int JourneyGame::beaconsLit() const
{
    return static_cast<int>(std::count_if(m_beacons.begin(), m_beacons.end(),
                                          [](const Beacon &beacon) { return beacon.lit(); }));
}

void JourneyGame::setFinds(std::vector<Find> finds)
{
    m_finds = std::move(finds);
}

int JourneyGame::found() const
{
    return static_cast<int>(std::count_if(m_finds.begin(), m_finds.end(),
                                          [](const Find &find) { return find.since >= 0.0f; }));
}

int JourneyGame::newFind()
{
    const int which = m_newFind;
    m_newFind = -1;
    return which;
}

int JourneyGame::newIsle()
{
    const int which = m_newIsle;
    m_newIsle = 0;
    return which;
}

void JourneyGame::setIsles(const std::function<int(float x, float z)> &isle)
{
    m_map.start(isle);
    m_visited = 1u << isle(m_from.x, m_from.z) % 32;
    // home never quite went out
    m_map.paint(0.0f, 0.0f, 300.0f, 90.0f);
}

// The great lamp the train is about: see beacon().
void JourneyGame::askWhich()
{
    const Beacon &now = m_beacons[m_at];
    if (now.lit() ? now.since < 14.0f : m_pouring)
        return;
    const Pnt3f at = front().at;
    float best = 1.0e9f;
    size_t which = m_at;
    for (size_t i = 0; i < m_beacons.size(); ++i)
    {
        // (a little to spare, not to change back and forth between two)
        const float off = hypotf(m_beacons[i].lamp.x - at.x, m_beacons[i].lamp.z - at.z) -
                          (i == m_at ? 60.0f : 0.0f);
        if (!m_beacons[i].lit() && off < best)
        {
            best = off;
            which = i;
        }
    }
    if (which == m_at)
        return;
    m_at = which;
}

void JourneyGame::setSeaLamps(const std::vector<Pnt3f> &places)
{
    m_seaLamps.clear();
    for (const Pnt3f &at : places)
        m_seaLamps.push_back({at});
}

void JourneyGame::setOld(const Old &old, const Pnt3f &halt, int haltPoint)
{
    // (a curve goes near its points, and ends in one of them if the next is as
    // far off on the other side)
    std::vector<Pnt3f> ways[2];
    for (int way = 0; way < 2; ++way)
    {
        const std::vector<Pnt3f> &all = old.ways[way];
        const auto past = [](const Pnt3f &end, const Pnt3f &before) {
            return Pnt3f(2.0f * end.x - before.x, 2.0f * end.y - before.y, 2.0f * end.z - before.z);
        };
        ways[way] = all;
        ways[way].insert(ways[way].begin(), past(all[0], all[1]));
        ways[way].push_back(past(all.back(), all[all.size() - 2]));
    }
    // the anchor where a way is at one of its points
    const auto anchorAt = [&](int way, size_t i) {
        RailNetwork::Rails here;
        here.points.assign(ways[way].begin() + static_cast<std::ptrdiff_t>(i) - 1,
                           ways[way].begin() + static_cast<std::ptrdiff_t>(i) + 3);
        return m_net.addOld(here.position(1.0f), here.tangent(1.0f));
    };
    const auto rails = [&](int way, int a, int b, size_t from, size_t to) {
        m_net.addOld(a, b,
                     {ways[way].begin() + static_cast<std::ptrdiff_t>(from) - 1,
                      ways[way].begin() + static_cast<std::ptrdiff_t>(to) + 2});
    };
    const auto fork = static_cast<size_t>(old.fork), join = static_cast<size_t>(old.join) + 2;
    const size_t end = ways[0].size() - 2;
    m_oldBegins = anchorAt(0, 1);
    const int parts = anchorAt(0, fork), meets = anchorAt(0, join);
    // (the last point has none after the one past it)
    const Pnt3f &a = ways[0][end - 1], &b = ways[0][end];
    const int ends = m_net.addOld(b, Pnt3f(b.x - a.x, b.y - a.y, b.z - a.z));
    rails(0, m_oldBegins, parts, 1, fork);
    rails(0, parts, meets, fork, join);
    rails(0, meets, ends, join, end);
    if (haltPoint > 0)
    {
        const auto stop = static_cast<size_t>(haltPoint) + 1;
        m_haltAnchor = anchorAt(1, stop);
        rails(1, parts, m_haltAnchor, fork, stop);
        rails(1, m_haltAnchor, meets, stop, join);
        m_halt = halt;
        // the rails beside it: the left way's point nearest to it
        const auto off = [&halt](const Pnt3f &p) { return hypotf(p.x - halt.x, p.z - halt.z); };
        m_haltRails =
            *std::min_element(old.ways[1].begin(), old.ways[1].end(),
                              [&off](const Pnt3f &p, const Pnt3f &q) { return off(p) < off(q); });
    }
    else
        rails(1, parts, meets, fork, join);
    changed();
}

float JourneyGame::fork() const
{
    if (!m_route.fork().there())
        return -1.0f;
    const float left = m_route.fork().at - distance();
    const float seen = (std::max)(75.0f, kForkSight * m_speed);
    return left > 0.5f && left < seen && m_drive >= 0 && m_speed >= 0.0f ? left : -1.0f;
}

bool JourneyGame::turn(int side)
{
    const RailRoute::Fork &fork = m_route.fork();
    if (!fork.there())
        return false;
    // (waiting for this answer, not just standing somewhere before it)
    const bool waits = fork.chosen < 0 && standing() && fork.at - distance() < 2.0f * kForkStop;
    const int last = static_cast<int>(fork.ways.size()) - 1;
    const int way = fork.chosen < 0 ? (side < 0 ? 0 : last)
                                    : (std::min)(last, (std::max)(0, fork.chosen + side));
    if (!m_route.choose(m_net, way))
        return false;
    if (waits)
        go();
    return true;
}

bool JourneyGame::turnRound()
{
    if (meeting() || !m_begun)
        return false;
    if (!standing()) // (it brakes, turns and drives on by itself: move())
    {
        m_turning = true;
        m_drive = 0;
        return true;
    }
    m_route.turnRound(m_net);
    m_ranOut = false;
    return true;
}

int JourneyGame::seaLampsLit() const
{
    return static_cast<int>(std::count_if(m_seaLamps.begin(), m_seaLamps.end(),
                                          [](const SeaLamp &lamp) { return lamp.since >= 0.0f; }));
}

void JourneyGame::wakeSeaLamps(float seconds)
{
    // (its lamp shines ahead: they wake before the train is past them)
    const RailRoute::Place head = front();
    const Pnt3f at(head.at.x + head.forward.x * kAhead, 0.0f, head.at.z + head.forward.z * kAhead);
    for (SeaLamp &lamp : m_seaLamps)
        if (lamp.since >= 0.0f)
            lamp.since += seconds;
        else if (m_light > 0.1f &&
                 (lamp.at.x - at.x) * (lamp.at.x - at.x) + (lamp.at.z - at.z) * (lamp.at.z - at.z) <
                     reach() * reach())
            lamp.since = 0.0f;
}

// A place is found by riding past it, from further off with a bright light.
void JourneyGame::find(float seconds)
{
    const Pnt3f at = front().at;
    m_sinceFriend += seconds;
    const float sees = (std::max)(85.0f, reach() + 20.0f);
    for (size_t i = 0; i < m_finds.size(); ++i)
    {
        Find &find = m_finds[i];
        if (find.since >= 0.0f)
            find.since += seconds;
        else if (m_begun && hypotf(find.at.x - at.x, find.at.z - at.z) < sees)
        {
            find.since = 0.0f;
            m_newFind = static_cast<int>(i);
            if (find.friendly)
            {
                ++m_friends;
                m_sinceFriend = 0.0f;
            }
        }
    }
    const int isle = m_map.isleAt(at.x, at.z);
    if (isle > 0 && !visited(isle))
    {
        m_visited |= 1u << isle % 32;
        m_newIsle = isle;
    }
}

// What its light has touched stays awake.
void JourneyGame::wakeMap()
{
    const Pnt3f at = m_route.place(distance() - kTrain * 0.4f).at;
    if (m_begun)
        m_map.paint(at.x, at.z, reach(), 14.0f + 26.0f * m_light);
    for (const Beacon &beacon : m_beacons)
        if (beacon.full > 0.0f && beacon.since < 15.0f)
        {
            const float whole = smooth(0.0f, 14.0f, beacon.since);
            m_map.paint(beacon.lamp.x, beacon.lamp.z, 18.0f + 60.0f * beacon.full + 420.0f * whole,
                        22.0f + 120.0f * whole);
        }
    for (const Find &find : m_finds)
        if (find.since >= 0.0f && find.since < 2.6f)
            m_map.paint(find.at.x, find.at.z, 95.0f * smooth(0.0f, 2.5f, find.since), 24.0f);
    if (hasHalt() && m_haltAwake >= 0.0f && m_haltAwake < 4.0f)
        m_map.paint(m_halt.x, m_halt.z, 62.0f * smooth(0.0f, 3.5f, m_haltAwake), 26.0f);
}

void JourneyGame::go()
{
    if (meeting())
    {
        m_goOn = true;
        return;
    }
    if (m_route.asks() && standing() && fork() >= 0.0f && fork() < 2.0f * kForkStop)
    {
        // straight on
        const RailRoute::Fork &fork = m_route.fork();
        const RailNetwork::Anchor &at = *m_net.anchor(fork.anchor);
        size_t best = 0;
        float least = 1.0e9f;
        for (size_t i = 0; i < fork.ways.size(); ++i)
        {
            const RailNetwork::Edge &edge = *m_net.edge(fork.ways[i].edge);
            const float reach = (std::min)(60.0f, edge.length());
            const Pnt3f to = edge.along(fork.ways[i].atB ? edge.length() - reach : reach).at;
            const float off =
                fabsf(at.way.x * (to.z - at.at.z) - at.way.z * (to.x - at.at.x)) / reach;
            if (off < least)
            {
                least = off;
                best = i;
            }
        }
        m_route.choose(m_net, static_cast<int>(best));
    }
    m_drive = 1;
    m_turning = false;
    m_begun = true;
}

void JourneyGame::brake()
{
    if (meeting())
        return;
    m_turning = false;
    if (m_drive == 0 && fabsf(m_speed) < 0.5f)
    {
        m_drive = -1;
        m_begun = true;
    }
    else
        m_drive = 0;
}

//************************************************************************
//
// * Building
//========================================================================
void JourneyGame::remember()
{
    constexpr size_t kMost = 100;
    m_undo.push_back(m_net.state());
    if (m_undo.size() > kMost)
        m_undo.erase(m_undo.begin());
    m_redo.clear();
}

void JourneyGame::changed()
{
    m_route.follow(m_net);
    m_joined = false;
    const std::vector<bool> reached = m_net.connected();
    for (size_t i = 0; i < reached.size(); ++i)
        if (m_net.anchors()[i].id == m_oldBegins)
            m_joined = reached[i];
    if (m_ranOut && standing() && m_route.length() - distance() > 5.0f)
        go();
}

int JourneyGame::lay(const RailNetwork::Plan &plan)
{
    if (!plan.ok())
        return -1;
    remember();
    const int end = m_net.add(plan);
    if (end < 0)
        m_undo.pop_back();
    changed();
    return end;
}

int JourneyGame::flag(const Pnt3f &at)
{
    remember();
    const int id = m_net.addFlag(at);
    if (id < 0)
        m_undo.pop_back();
    return id;
}

const char *JourneyGame::removeEdge(int id)
{
    const RailNetwork::Edge *const edge = m_net.edge(id);
    if (edge && m_route.under(edge->rails->source, edge->from + edge->rails->shift,
                              edge->to + edge->rails->shift))
        return "The train is on it";
    remember();
    const char *const why = m_net.removeEdge(id);
    if (why)
        m_undo.pop_back();
    changed();
    return why;
}

const char *JourneyGame::removeAnchor(int id)
{
    for (const RailNetwork::Port &port : m_net.ports(id))
    {
        const RailNetwork::Edge &edge = *m_net.edge(port.edge);
        if (!edge.rails->old && m_route.under(edge.rails->source, edge.from + edge.rails->shift,
                                              edge.to + edge.rails->shift))
            return "The train is on it";
    }
    remember();
    const char *const why = m_net.removeAnchor(id);
    if (why)
        m_undo.pop_back();
    changed();
    return why;
}

const char *JourneyGame::goBack(std::vector<RailNetwork::State> &from,
                                std::vector<RailNetwork::State> &to)
{
    if (from.empty())
        return &from == &m_undo ? "Nothing to undo" : "Nothing to do again";
    if (!m_route.standsOn(from.back()))
        return "The train is on it";
    to.push_back(m_net.state());
    m_net.restore(from.back());
    from.pop_back();
    changed();
    return nullptr;
}

const char *JourneyGame::undo()
{
    return goBack(m_undo, m_redo);
}

const char *JourneyGame::redo()
{
    return goBack(m_redo, m_undo);
}

int JourneyGame::pieces() const
{
    return static_cast<int>(
        std::count_if(m_net.edges().begin(), m_net.edges().end(),
                      [](const RailNetwork::Edge &edge) { return !edge.rails->old; }));
}

float JourneyGame::laidLength() const
{
    float sum = 0.0f;
    for (const RailNetwork::Edge &edge : m_net.edges())
        sum += edge.rails->old ? 0.0f : edge.length();
    return sum;
}

int JourneyGame::railsEnd() const
{
    return m_route.asks() || m_route.goesOn() ? -1 : m_route.end();
}

float JourneyGame::away() const
{
    const Pnt3f at = front().at;
    return hypotf(at.x - lamp().x, at.z - lamp().z);
}

// The mean slope under the train.
float JourneyGame::slope() const
{
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i)
        sum += m_route.place(distance() - kTrain * 0.3f * static_cast<float>(i)).forward.y;
    return sum * 0.25f;
}

void JourneyGame::move(float dt)
{
    const float way = static_cast<float>(m_drive);
    if (m_drive == 0)
        m_speed = towards(m_speed, 0.0f, kBrakes * dt);
    else
    {
        const float level = m_drive > 0 ? cruise() : kBack;
        m_speed -= kGravity * slope() * dt;
        const float on = m_speed * way;
        if (on < kCreep) // (the small light pushes it up any slope)
            m_speed = towards(m_speed, kCreep * way, 2.0f * kBrakes * dt);
        else if (on < level)
            m_speed += way * kEngine * dt;
        else
            m_speed -= way * kDrag * (on - level) * dt;
    }
    // It stops by itself where the rails end. It waits before a fork until it
    // is told where, and at the halt for the one there.
    const float at = distance();
    float last = m_route.length() - 1.0f, brakes = kBrakes;
    const bool ends = !m_route.asks();
    if (m_route.asks())
    {
        const float parts = m_route.fork().at - kForkStop;
        last = at <= parts + 0.1f ? parts : (std::max)(at, m_route.fork().at - 1.0f);
        brakes = kGentle;
    }
    bool stops = false;
    if (hasHalt() && !aboard())
        if (const float halt = m_route.find(m_haltAnchor, at - 0.1f); halt >= 0.0f && halt < last)
        {
            last = halt;
            brakes = kGentle;
            stops = true;
        }
    const float left = m_speed >= 0.0f ? last - at : at - kTrain;
    const float most = sqrtf(2.0f * brakes * (std::max)(0.0f, left));
    m_speed = (std::min)(most, (std::max)(-most, m_speed));
    m_route.setFront((std::min)(last, (std::max)(kTrain, at + m_speed * dt)));
    if (left < 0.05f && m_drive != 0 && way * m_speed >= 0.0f)
    {
        m_ranOut = m_drive > 0 && ends && !stops;
        m_drive = 0;
        m_speed = 0.0f;
    }
    if (m_turning && standing() && !meeting())
    {
        m_route.turnRound(m_net);
        m_turning = false;
        m_drive = 1;
    }
    if (m_drive != 0)
        m_ranOut = false;
    m_route.follow(m_net);
}

void JourneyGame::meet(float dt)
{
    if (!hasHalt())
        return;
    const Pnt3f at = front().at;
    const float x = at.x - m_halt.x, z = at.z - m_halt.z;
    if (m_haltAwake >= 0.0f)
        m_haltAwake += dt;
    else if (x * x + z * z < kHaltSight * kHaltSight)
        m_haltAwake = 0.0f;
    if (m_met >= kMet)
        return;
    const float halt = m_route.find(m_haltAnchor, distance() - 1.0f);
    if (m_met > 0.0f || (standing() && halt >= 0.0f && halt < distance() + 1.0f))
    {
        if (m_met <= 0.0f)
            m_before = m_friends;
        m_met += dt;
    }
    if (m_met >= kMet && m_goOn)
        go();
}

void JourneyGame::advance(float seconds)
{
    for (m_time += seconds; m_time >= kTick; m_time -= kTick)
    {
        move(kTick);
        meet(kTick);
        const float target = smooth(kDim, kBright, fabsf(m_speed));
        const float fades =
            (aboard() ? kKept : kFades) / (1.0f + 0.5f * static_cast<float>(m_friends));
        m_light = towards(m_light, target, kTick * (target > m_light ? 0.9f : fades));
        m_pouring = !lit() && m_light > 0.02f && away() < kPour;
        if (m_pouring)
            m_beacons[m_at].full =
                (std::min)(1.0f, m_beacons[m_at].full + kPourRate * m_light * kTick);
        for (Beacon &beacon : m_beacons)
            if (beacon.lit())
                beacon.since += kTick;
        if (m_begun && !allLit())
            m_seconds += kTick;
    }
    askWhich();
    wakeSeaLamps(seconds);
    find(seconds);
    wakeMap();
}

//************************************************************************
//
// * Kept from one day to the next: a word and its numbers on each line
//========================================================================
namespace
{
constexpr const char *kFormat = "archipelago 2", *kBefore = "archipelago 1";
constexpr float kLongAgo = 1.0e3f; // seconds: what began then is long over
} // namespace

std::string JourneyGame::save() const
{
    std::ostringstream text;
    text.precision(9);
    text << kFormat << '\n';
    text << m_net.save();
    int source = 0;
    float u = 0.0f;
    bool on = true;
    m_route.where(source, u, on);
    text << "train " << source << ' ' << u << ' ' << on << ' ' << m_seconds << ' ' << m_begun
         << '\n';
    text << m_route.told();
    text << "halt " << (m_haltAwake >= 0.0f ? 1 : 0) << ' ' << (aboard() ? 1 : 0) << ' ' << m_before
         << '\n';
    text << "isles " << m_visited << '\n';
    for (const Beacon &beacon : m_beacons)
        if (beacon.full > 0.0f)
            text << "lamp " << beacon.full << ' ' << beacon.name << '\n';
    for (const Find &find : m_finds)
        if (find.since >= 0.0f)
            text << "found " << find.name << '\n';
    for (size_t i = 0; i < m_seaLamps.size(); ++i)
        if (m_seaLamps[i].since >= 0.0f)
            text << "sealamp " << i << '\n';
    // the map: how many alike, and how bright (0 to 15), again and again
    text << "awake";
    const std::vector<unsigned char> &texels = m_map.texels();
    for (size_t i = 0; i < texels.size();)
    {
        const int shade = texels[i] >> 4;
        size_t n = i;
        while (n < texels.size() && texels[n] >> 4 == shade)
            ++n;
        text << ' ' << n - i << ' ' << shade;
        i = n;
    }
    text << '\n';
    return text.str();
}

bool JourneyGame::load(const std::string &text)
{
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line))
        return false;
    const bool older = line.rfind(kBefore, 0) == 0;
    if (!older && line.rfind(kFormat, 0) != 0)
        return false;
    m_startsOver = older;
    if (!older)
    {
        std::string rails, told;
        std::istringstream train;
        for (std::string each; std::getline(lines, each);)
            if (const std::string what = each.substr(0, each.find(' ')); what == "told")
                told += each + '\n';
            else if (what == "train")
                train.str(each.substr(what.size()));
            else if (what == "rails" || what == "anchor" || what == "curve" || what == "edge")
                rails += each + '\n';
        int source = 0;
        float u = 0.0f, seconds = 0.0f;
        bool on = true, begun = false;
        train >> source >> u >> on >> seconds >> begun;
        if (!train || !m_net.load(rails))
            return false;
        const RailNetwork::Edge *edge = m_net.edgeAt(source, u);
        if (!edge)
            edge = &m_net.edges().front();
        const RailNetwork::Rails &curve = *edge->rails;
        std::istringstream each(told);
        while (std::getline(each, line))
            m_route.tell(line);
        m_route.start(m_net, edge->id, on,
                      curve.distanceAt(u - curve.shift) - curve.distanceAt(edge->from), kTrain);
        m_seconds = (std::max)(0.0f, seconds);
        m_begun = begun;
        changed();
        lines.clear();
        lines.seekg(0);
    }
    while (std::getline(lines, line))
    {
        std::istringstream words(line);
        std::string what;
        words >> what;
        const auto name = [&words] {
            std::string rest;
            std::getline(words >> std::ws, rest);
            while (!rest.empty() && rest.back() == '\r')
                rest.pop_back();
            return rest;
        };
        if (what == "halt")
        {
            int awake = 0, aboard = 0, before = 0;
            words >> awake >> aboard >> before;
            if (awake != 0)
                m_haltAwake = kLongAgo;
            if (aboard != 0)
                m_met = kMet;
            m_before = (std::min)((std::max)(before, 0), 4);
        }
        else if (what == "isles")
        {
            unsigned int visited = 0;
            words >> visited;
            m_visited |= visited;
        }
        else if (what == "lamp")
        {
            float full = 0.0f;
            words >> full;
            const std::string which = name();
            for (Beacon &beacon : m_beacons)
                if (beacon.name == which && full > 0.0f)
                {
                    beacon.full = (std::min)(1.0f, full);
                    beacon.since = beacon.lit() ? kLongAgo : 0.0f;
                }
        }
        else if (what == "found")
        {
            const std::string which = name();
            for (Find &find : m_finds)
                if (find.name == which && find.since < 0.0f)
                {
                    find.since = kLongAgo;
                    m_friends += find.friendly ? 1 : 0;
                }
        }
        else if (what == "sealamp")
        {
            size_t which = 0;
            if (words >> which && which < m_seaLamps.size())
                m_seaLamps[which].since = kLongAgo;
        }
        else if (what == "awake")
        {
            std::vector<unsigned char> texels;
            size_t many = 0;
            int shade = 0;
            constexpr size_t kAll = static_cast<size_t>(JourneyWake::kSize) * JourneyWake::kSize;
            while (words >> many >> shade && many <= kAll - texels.size())
                texels.insert(
                    texels.end(), many,
                    static_cast<unsigned char>((std::min)((std::max)(shade, 0), 15) * 17));
            if (texels.size() == kAll)
                m_map.set(std::move(texels));
        }
    }
    askWhich();
    return true;
}

JourneyGame::Step JourneyGame::step() const
{
    if (!m_begun)
        return Step::Start;
    if (meeting())
        return Step::Meet;
    if (fork() >= 0.0f)
        return Step::Fork;
    const float ahead = m_route.length() - distance();
    if (m_pouring && m_speed > 0.0f && m_light > 0.35f)
        return Step::Drive; // (something happens: look)
    if (m_pouring && m_speed > 0.0f && ahead > 60.0f)
        return Step::Faster;
    // (in time to lay on without stopping)
    if (railsEnd() >= 0 && ahead < 40.0f + 3.0f * (std::max)(0.0f, m_speed))
        return hasOld() && !m_joined && pieces() == 0 ? Step::Broken : Step::Lay;
    if (standing())
        return Step::Go;
    if (m_pouring)
        return Step::Faster;
    return lit() ? Step::Resting : Step::Drive;
}

SeaPlan::Wake JourneyGame::wake() const
{
    SeaPlan::Wake wake;
    wake.on = true;
    if (!m_map.texels().empty())
    {
        wake.painted = m_map.texels().data();
        wake.size = JourneyWake::kSize;
        wake.version = m_map.version();
        wake.area[0] = JourneyWake::kX;
        wake.area[1] = JourneyWake::kZ;
        wake.area[2] = JourneyWake::kSpan;
    }
    const auto circle = [&](int i, float x, float z, float radius, float soft) {
        wake.circles[i][0] = x;
        wake.circles[i][1] = z;
        wake.circles[i][2] = radius;
        wake.circles[i][3] = soft;
    };
    const auto rim = [&](int i, float r, float g, float b, float strength) {
        wake.rims[i][0] = r;
        wake.rims[i][1] = g;
        wake.rims[i][2] = b;
        wake.rims[i][3] = strength;
    };
    // (the map keeps them all: these are for the light at their edge)
    const Pnt3f at = m_route.place(distance() - kTrain * 0.4f).at;
    circle(1, at.x, at.z, reach(), 14.0f + 26.0f * m_light);
    rim(1, 1.0f, 0.62f, 0.24f, 0.16f * m_light);
    const Beacon &now = beacon();
    const float whole = smooth(0.0f, 14.0f, now.since);
    circle(2, now.lamp.x, now.lamp.z,
           now.full > 0.0f ? 18.0f + 60.0f * now.full + 420.0f * whole : 0.0f,
           22.0f + 120.0f * whole);
    rim(2, 0.20f, 0.62f, 0.86f,
        now.full > 0.0f ? (now.lit() ? 0.75f * (1.0f - whole) : 0.25f + 0.3f * now.full) : 0.0f);
    // the place found last, or the halt
    const Find *last = nullptr;
    for (const Find &find : m_finds)
        if (find.since >= 0.0f && find.since < 4.0f && (!last || find.since < last->since))
            last = &find;
    if (last)
    {
        circle(3, last->at.x, last->at.z, 95.0f * smooth(0.0f, 2.5f, last->since), 24.0f);
        rim(3, 1.0f, 0.80f, 0.42f, 0.45f * (1.0f - smooth(1.6f, 4.0f, last->since)));
    }
    else if (hasHalt())
    {
        const float halt = smooth(0.0f, 3.5f, m_haltAwake);
        circle(3, m_halt.x, m_halt.z, 62.0f * halt, 26.0f);
        rim(3, 1.0f, 0.70f, 0.34f, 0.35f * halt * (1.0f - smooth(3.0f, 9.0f, m_haltAwake)));
    }
    float sky = 0.0f;
    for (const Beacon &beacon : m_beacons)
        sky += smooth(2.0f, 16.0f, beacon.since) / static_cast<float>(m_beacons.size());
    wake.sky = sky;
    return wake;
}

// The night ends a little with each of the great lamps.
float JourneyGame::hour() const
{
    float past = 0.0f;
    for (const Beacon &beacon : m_beacons)
        past += smooth(1.0f, 22.0f, beacon.since) / static_cast<float>(m_beacons.size());
    return 5.55f + (m_beacons.size() > 1 ? 3.0f * powf(past, 0.7f) : 1.45f * past);
}
