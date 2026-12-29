/************************************************************************
     File:        JourneyGame.cpp

     Comment:     See JourneyGame.h.

*************************************************************************/

#include "JourneyGame.h"

#include <math.h>

#include <algorithm>
#include <map>
#include <memory>
#include <sstream>

namespace
{
constexpr float kLongest = 1.0f / 120.0f; // step, seconds
constexpr float kEngine = 16.0f, kBrakes = 36.0f, kDrag = 0.16f;
constexpr float kGentle = 18.0f;               // brakes, to a stop nobody asked for
constexpr float kSideways = 130.0f;            // as hard as it takes a bend: slower before it
constexpr float kFades = 0.11f, kKept = 0.05f; // a second; with someone minding it
constexpr float kForkSight = 5.0f;             // seconds
constexpr float kHardBrakes = 78.0f;
constexpr float kRolls = 1.2f, kAir = 4.0e-4f; // what slows it rolling freely
// Steam, of all there is, a second; and the least a rush starts with.
constexpr float kRushTakes = 0.24f, kFullTakes = 0.035f, kGathers = 0.05f, kSaves = 0.13f;
constexpr float kLeast = 0.15f;
constexpr float kHeard = 280.0f; // how far its whistle wakes what sleeps
constexpr float kHaltSight = 150.0f;
constexpr float kDim = 50.0f, kBright = 104.0f; // the speeds its light is out and full at
constexpr float kAhead = 45.0f;                 // of its front, where its light is brightest
constexpr float kWakes = 760.0f;                // round a great lamp
constexpr float kDawn = 16.0f;                  // seconds, from the last of them to all the world
constexpr float kPourRate = 0.80f;              // of the lamp a second, at full light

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

void JourneyGame::start(const RailNetwork::Land &land,
                        const std::function<Begin(RailNetwork &)> &lay,
                        std::function<void(RailNetwork &)> later)
{
    *this = JourneyGame();
    m_net.start(land);
    const Begin begin = lay(m_net);
    m_later = std::move(later);
    if (m_later)
        m_later(m_net);
    const RailNetwork::Edge *const edge = m_net.edge(begin.edge);
    if (!edge)
        return;
    if (m_net.main() < 0)
        m_net.setMain(edge->a);
    m_route.start(m_net, begin.edge, begin.on, begin.front, kTrain);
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
    const Pnt3f at = front().at;
    m_visited = 1u << isle(at.x, at.z) % 32;
    // where it starts it never quite went out
    m_map.paint(at.x, at.z, 330.0f, 120.0f);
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

void JourneyGame::setHalt(int anchor, const Pnt3f &halt, const Pnt3f &rails)
{
    m_haltAnchor = anchor;
    m_halt = halt;
    m_haltRails = rails;
}

float JourneyGame::fork() const
{
    if (!m_route.fork().there())
        return -1.0f;
    const float left = m_route.fork().at - distance();
    const float seen = (std::max)(120.0f, kForkSight * m_speed);
    return left > 0.5f && left < seen ? left : -1.0f;
}

bool JourneyGame::turn(int side)
{
    const RailRoute::Fork &fork = m_route.fork();
    if (JourneyGame::fork() < 0.0f)
        return false;
    const int last = static_cast<int>(fork.ways.size()) - 1;
    return m_route.choose(m_net, (std::min)(last, (std::max)(0, fork.chosen + side)));
}

bool JourneyGame::turnRound()
{
    if (meeting() || !m_begun)
        return false;
    if (!standing()) // (it brakes, turns and drives on by itself: move())
    {
        m_turning = true;
        m_drive = 0;
        m_coasts = m_rushes = m_hard = false;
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
    const float sees = (std::max)(190.0f, reach() + 90.0f);
    for (size_t i = 0; i < m_finds.size(); ++i)
    {
        Find &find = m_finds[i];
        if (find.since >= 0.0f)
            find.since += seconds;
        else if (m_begun && hypotf(find.at.x - at.x, find.at.z - at.z) < sees)
        {
            find.since = 0.0f;
            m_newFind = static_cast<int>(i);
            m_steam = (std::min)(1.0f, m_steam + 0.3f);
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

// 0 until every great lamp burns, 1 once the light of the last has gone over
// all the world.
float JourneyGame::dawn() const
{
    float least = 1.0e9f;
    for (const Beacon &beacon : m_beacons)
        least = (std::min)(least, beacon.lit() ? beacon.since : 0.0f);
    return (std::min)(1.0f, least / kDawn);
}

// What its light has touched stays awake.
void JourneyGame::wakeMap()
{
    const Pnt3f at = m_route.place(distance() - kTrain * 0.4f).at;
    if (m_begun)
        m_map.paint(at.x, at.z, reach(), 14.0f + 26.0f * m_light);
    if (m_whistled < 1.6f)
        m_map.paint(at.x, at.z, kHeard * smooth(0.0f, 1.5f, m_whistled), 60.0f);
    for (const Beacon &beacon : m_beacons)
        if (beacon.full > 0.0f && beacon.since < 15.0f)
        {
            const float whole = smooth(0.0f, 14.0f, beacon.since);
            m_map.paint(beacon.lamp.x, beacon.lamp.z, 18.0f + 60.0f * beacon.full + kWakes * whole,
                        22.0f + 120.0f * whole);
        }
    for (const Find &find : m_finds)
        if (find.since >= 0.0f && find.since < 2.6f)
            m_map.paint(find.at.x, find.at.z, 95.0f * smooth(0.0f, 2.5f, find.since), 24.0f);
    // the last of the great lamps: all the world (its light runs out over it
    // first, wake())
    if (const float all = dawn(); all >= 1.0f && m_map.share(-1) < 0.9999f)
        m_map.paint(0.0f, 0.0f, 3.0f * JourneyWake::kSpan, 1.0f);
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
    if (m_drive <= 0)
        m_notch = Cruise;
    m_drive = 1;
    m_turning = m_coasts = m_hard = false;
    m_begun = true;
}

void JourneyGame::faster()
{
    if (meeting())
    {
        if (!m_goOn) // (one that stood before it)
            m_notch = Slow;
        m_goOn = true;
        return;
    }
    const bool stood = m_drive <= 0, rolled = m_coasts;
    go();
    if (stood) // (a notch at a time, from the first)
        m_notch = Slow;
    else if (!rolled)
        m_notch = (std::min)(static_cast<int>(Full), m_notch + 1);
}

void JourneyGame::slower()
{
    if (meeting())
        return;
    m_turning = m_rushes = false;
    if (m_coasts) // (from rolling: it brakes)
        m_drive = 0;
    else if (m_drive > 0 && m_notch > Slow)
        --m_notch;
    else if (m_drive != 0)
        m_drive = 0;
    else if (fabsf(m_speed) > 0.5f)
        m_hard = true;
    else
    {
        m_drive = -1;
        m_begun = true;
    }
    m_coasts = false;
}

void JourneyGame::brake()
{
    if (meeting())
        return;
    m_drive = 0;
    m_hard = !standing();
    m_turning = m_coasts = m_rushes = false;
}

void JourneyGame::coast()
{
    if (meeting() || !m_begun)
        return;
    if (m_drive <= 0) // (and it picks up the cruise from there)
        m_notch = Cruise;
    m_drive = 1;
    m_coasts = !m_coasts;
    m_turning = m_rushes = m_hard = false;
    m_rests = 0.0f;
}

bool JourneyGame::rush()
{
    if (m_rushes)
    {
        m_rushes = false;
        return true;
    }
    if (meeting() || m_steam < kLeast)
        return false;
    go();
    m_rushes = true;
    return true;
}

bool JourneyGame::whistle()
{
    if (m_whistled < 1.6f || !m_begun)
        return false;
    m_whistled = 0.0f;
    const Pnt3f at = front().at;
    for (SeaLamp &lamp : m_seaLamps)
        if (lamp.since < 0.0f && hypotf(lamp.at.x - at.x, lamp.at.z - at.z) < kHeard)
            lamp.since = 0.0f;
    return true;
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
    return m_route.goesOn() ? -1 : m_route.end();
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

// As fast as it takes the tightest bend a little way ahead.
float JourneyGame::bend() const
{
    constexpr float kPart = 16.0f;
    const float way = m_speed < 0.0f ? -1.0f : 1.0f;
    const float ahead = (std::max)(kPart, 0.6f * fabsf(m_speed));
    float most = 1.0e9f;
    Pnt3f last = m_route.place(distance() - 0.5f * kTrain).forward;
    for (float d = kPart - 0.5f * kTrain; d <= ahead; d += kPart)
    {
        const Pnt3f next = m_route.place(distance() + way * d).forward;
        const float dx = next.x - last.x, dy = next.y - last.y, dz = next.z - last.z;
        const float turns = sqrtf(dx * dx + dy * dy + dz * dz) / kPart;
        if (turns > 1.0e-4f)
            most = (std::min)(most, sqrtf(kSideways / turns));
        last = next;
    }
    return most;
}

void JourneyGame::move(float dt)
{
    const float way = static_cast<float>(m_drive);
    const float fast = fabsf(m_speed);
    float grinds = 0.0f;
    if (m_drive == 0)
    {
        m_speed = towards(m_speed, 0.0f, (m_hard ? kHardBrakes : kBrakes) * dt);
        grinds = m_hard ? smooth(4.0f, 40.0f, fast) : 0.0f;
        m_hard = m_hard && m_speed != 0.0f;
    }
    else
    {
        // (rolling or in a rush it takes the bends harder)
        const float dares = m_coasts || m_rushes ? 1.4f : lever() == Full ? 1.2f : 1.0f;
        const float bends = dares * bend();
        m_speed -= kGravity * slope() * dt;
        const float on = m_speed * way;
        if (m_coasts)
        {
            m_speed = towards(m_speed, 0.0f, (kRolls + kAir * m_speed * m_speed) * dt);
            if (fast > bends)
                m_speed = towards(m_speed, 0.0f, 0.8f * (fast - bends) * dt);
            // (at rest in a dip, or on the level)
            m_rests = fast < 0.6f && fabsf(slope()) < 0.035f ? m_rests + dt : 0.0f;
            if (m_rests > 0.8f)
            {
                m_drive = 0;
                m_coasts = false;
            }
        }
        else
        {
            const int notch = lever();
            const float wants = notch == Back   ? kBack
                                : notch == Slow ? kSlow * cruise()
                                : m_rushes      ? kFull * cruise() + kRush
                                : notch == Full ? kFull * cruise()
                                                : cruise();
            const float pulls = m_rushes        ? 3.0f * kEngine
                                : notch == Full ? 1.5f * kEngine
                                                : kEngine;
            const float level = (std::min)(bends, wants);
            const float creeps = (std::min)(kCreep, 0.8f * wants);
            // Up a slope the engine carries some of the weight itself: the more,
            // the harder it works. So each notch is faster there too.
            const float weight = kGravity * (std::max)(0.0f, slope() * way);
            if (on < level)
            {
                const float carries = m_rushes ? 1.0f : notch == Full ? 0.7f : 0.35f;
                m_speed += way * (pulls + carries * weight) * dt;
            }
            else // (slow holds it back downhill as well)
                m_speed -= way *
                           (on > bends      ? 0.8f
                            : notch == Slow ? 0.6f
                                            : kDrag) *
                           (on - level) * dt;
            // (and the small light pushes it up any slope)
            if (m_speed * way < creeps)
                m_speed = towards(m_speed, creeps * way, 2.0f * kBrakes * dt);
        }
        grinds = smooth(1.0f, 1.25f, fast * dares / (std::max)(1.0f, bends));
    }
    m_grinds = towards(m_grinds, grinds, 4.0f * dt);
    // Steam gathers while less of it is used, the soonest while it rolls.
    m_steam += (m_rushes                         ? -kRushTakes
                : m_coasts                       ? kSaves
                : m_drive > 0 && m_notch == Full ? -kFullTakes
                                                 : kGathers) *
               dt;
    if (m_steam <= 0.0f)
    {
        m_rushes = false;
        m_notch = (std::min)(m_notch, static_cast<int>(Cruise));
    }
    m_steam = (std::min)(1.0f, (std::max)(0.0f, m_steam));
    // It stops by itself where the rails end, and at the halt for the one
    // there.
    const float at = distance();
    float last = m_route.length() - 1.0f, brakes = kBrakes;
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
        m_ranOut = m_drive > 0 && !stops;
        m_goOn = m_drive > 0 && stops; // once they sit
        m_drive = 0;
        m_speed = 0.0f;
        m_coasts = m_rushes = false;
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
    {
        const int notch = m_notch; // (as fast as it came)
        go();
        m_notch = notch;
    }
}

void JourneyGame::advance(float seconds)
{
    // (in steps that end with the frame: whole ones of a fixed length would
    // make the train go further in one frame than in the next)
    const int steps = (std::max)(1, static_cast<int>(ceilf(seconds / kLongest)));
    const float tick = (std::max)(0.0f, seconds) / static_cast<float>(steps);
    for (int i = 0; i < steps && seconds > 0.0f; ++i)
    {
        move(tick);
        meet(tick);
        const float target = smooth(kDim, kBright, fabsf(m_speed));
        const float fades =
            (aboard() ? kKept : kFades) / (1.0f + 0.5f * static_cast<float>(m_friends));
        m_light = towards(m_light, target, tick * (target > m_light ? 0.9f : fades));
        m_pouring = !lit() && m_light > 0.02f && away() < kPour;
        if (m_pouring)
            m_beacons[m_at].full =
                (std::min)(1.0f, m_beacons[m_at].full + kPourRate * m_light * tick);
        if (m_pouring && lit())
            m_steam = 1.0f;
        for (Beacon &beacon : m_beacons)
            if (beacon.lit())
                beacon.since += tick;
        if (m_begun && !allLit())
            m_seconds += tick;
        m_whistled += tick;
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
constexpr const char *kFormat = "archipelago 3";
constexpr float kLongAgo = 1.0e3f; // seconds: what began then is long over
} // namespace

namespace
{
// Are the rails that always were there the same ones in both?
// (by what they are: those laid later() have other numbers in a net that was
// saved before)
bool sameOld(const RailNetwork &a, const RailNetwork &b)
{
    const auto olds = [](const RailNetwork &net) {
        std::vector<std::shared_ptr<const RailNetwork::Rails>> rails = net.rails();
        rails.erase(
            std::remove_if(rails.begin(), rails.end(), [](const auto &each) { return !each->old; }),
            rails.end());
        return rails;
    };
    const auto same = [](const RailNetwork::Rails &one, const RailNetwork::Rails &other) {
        return one.points.size() == other.points.size() &&
               std::equal(one.points.begin(), one.points.end(), other.points.begin(),
                          [](const Pnt3f &p, const Pnt3f &q) {
                              return fabsf(p.x - q.x) + fabsf(p.y - q.y) + fabsf(p.z - q.z) <=
                                     0.05f;
                          });
    };
    auto left = olds(a);
    for (const auto &rails : olds(b))
    {
        const auto it = std::find_if(left.begin(), left.end(),
                                     [&](const auto &each) { return same(*each, *rails); });
        if (it == left.end())
            return false;
        left.erase(it);
    }
    return left.empty();
}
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
    if (line.rfind(kFormat, 0) != 0)
        return false;
    m_startsOver = false;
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
        const RailNetwork before = m_net;
        if (!train || !m_net.load(rails))
            return false;
        if (m_later)
            m_later(m_net);
        if (!sameOld(before, m_net))
        {
            m_net = before;
            m_startsOver = true;
        }
        const RailNetwork::Edge *edge = m_startsOver ? nullptr : m_net.edgeAt(source, u);
        if (edge)
        {
            const RailNetwork::Rails &curve = *edge->rails;
            std::istringstream each(told);
            while (std::getline(each, line))
                m_route.tell(line);
            m_route.start(m_net, edge->id, on,
                          curve.distanceAt(u - curve.shift) - curve.distanceAt(edge->from), kTrain);
        }
        m_seconds = (std::max)(0.0f, seconds);
        m_begun = begun && !m_startsOver;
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
    if (railsEnd() >= 0 && ahead < 60.0f + 3.0f * (std::max)(0.0f, m_speed))
        return m_net.anchor(railsEnd())->old ? Step::Turn : Step::Lay;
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
    const Beacon &now = beacon();
    if (const float all = dawn(); all > 0.0f)
        circle(0, now.lamp.x, now.lamp.z, 60000.0f * all * all * all, 260.0f);
    circle(1, at.x, at.z, reach(), 14.0f + 26.0f * m_light);
    rim(1, 1.0f, 0.62f, 0.24f, 0.16f * m_light);
    const float whole = smooth(0.0f, 14.0f, now.since);
    circle(2, now.lamp.x, now.lamp.z,
           now.full > 0.0f ? 18.0f + 60.0f * now.full + kWakes * whole : 0.0f,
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
