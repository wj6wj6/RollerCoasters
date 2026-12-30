/************************************************************************
     File:        JourneyGame.cpp

     Comment:     See JourneyGame.h.

*************************************************************************/

#include "JourneyGame.h"

#include "TrainModel.h"

#include <math.h>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <utility>

namespace
{
constexpr float kLongest = 1.0f / 120.0f; // step, seconds
constexpr float kEngine = 16.0f, kBrakes = 36.0f, kDrag = 0.16f;
constexpr float kGentle = 18.0f;    // brakes, to a stop nobody asked for
constexpr float kSideways = 130.0f; // as hard as it takes a bend: slower before it
constexpr float kFades = 0.11f;     // a second, with nobody minding it
constexpr float kForkSight = 5.0f;  // seconds
constexpr float kHardBrakes = 78.0f;
constexpr float kRolls = 1.2f, kAir = 4.0e-4f; // what slows it rolling freely
// Steam, of all there is, a second; and the least a rush starts with.
constexpr float kRushTakes = 0.24f, kFullTakes = 0.035f, kGathers = 0.05f, kSaves = 0.13f;
constexpr float kLeast = 0.15f;
// With the tender steam lasts so many times as long, and pulls so much harder;
// the mast of the works car carries the drone's signal further.
constexpr float kLasts = 2.4f, kStokes = 1.5f, kMast = 1.75f;
constexpr float kAtRest = 0.1f;  // units a second: no faster it stands
constexpr float kHeard = 280.0f; // how far its whistle wakes what sleeps
// On foot: how far the lantern reaches, and from how far a place is found.
constexpr float kLantern = 26.0f, kSeenOnFoot = 95.0f, kSeenGliding = 190.0f;
constexpr float kDim = 30.0f, kBright = 95.0f; // the speeds its light is out and full at
constexpr float kAhead = 45.0f;                // of its front, where its light is brightest
constexpr float kMiddle = 14.0f;               // behind it, where its light is round
constexpr float kWeighs = 34.0f;               // no less of the slope than this pulls at it
constexpr float kWakes = 760.0f;               // round a great lamp
constexpr float kDawn = 16.0f;                 // seconds, from the last of them to all the world
constexpr float kPourRate = 0.80f;             // of the lamp a second, at full light
// The expedition.
constexpr float kSeaLevel = -1.0f;
constexpr float kCutting = 14.0f; // rails lie this deep in the ground without a tunnel
constexpr float kClouds = 420.0f; // where they begin
constexpr float kSlips = 14.0f;   // units a second, rolling back
constexpr float kStation = 30.0f; // a train this near is there
constexpr float kDawns = 0.12f;   // chief stations a second, for the weather to follow

float smooth(float a, float b, float v)
{
    const float t = (std::min)(1.0f, (std::max)(0.0f, (v - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

float paced(const JourneyGame::Pace &pace, float power)
{
    return pace.first + (pace.most - pace.first) * power;
}

float towards(float v, float target, float step)
{
    return v < target ? (std::min)(target, v + step) : (std::max)(target, v - step);
}
static_assert(JourneyGame::kTrain >= TrainModel::grandLength(1 + Expedition::TRAVELERS),
              "the longest train there is");
} // namespace

void JourneyGame::start(const RailNetwork::Land &land,
                        const std::function<Begin(RailNetwork &)> &lay,
                        std::function<void(RailNetwork &)> later)
{
    *this = JourneyGame();
    m_land = land;
    m_net.start(land);
    Begin begin = lay(m_net);
    m_later = std::move(later);
    if (m_later)
    {
        // (what is laid later may divide the edge it begins on: found again by
        // where on the rails that is)
        int source = 0;
        float u = 0.0f;
        const RailNetwork::Edge *const first = m_net.edge(begin.edge);
        if (first)
        {
            const RailNetwork::Rails &rails = *first->rails;
            source = rails.source;
            u = rails.parameterAt(rails.distanceAt(first->from) +
                                  (begin.on ? begin.front : first->length() - begin.front)) +
                rails.shift;
        }
        m_later(m_net);
        if (const RailNetwork::Edge *const now = first ? m_net.edgeAt(source, u) : nullptr;
            now && !m_net.edge(begin.edge))
        {
            const float gone =
                now->rails->distanceAt(u - now->rails->shift) - now->rails->distanceAt(now->from);
            begin.edge = now->id;
            begin.front = begin.on ? gone : now->length() - gone;
        }
    }
    const RailNetwork::Edge *const edge = m_net.edge(begin.edge);
    if (!edge)
        return;
    if (m_net.main() < 0)
        m_net.setMain(edge->a);
    m_route.start(m_net, begin.edge, begin.on, begin.front, train());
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

void JourneyGame::setSeaLamps(std::vector<SeaLamp> lamps)
{
    m_seaLamps = std::move(lamps);
}

void JourneyGame::setBody(const Body &body)
{
    const bool left = manned() && body.state != Body::Riding;
    m_body = body;
    if (!manned())
        m_goOn = m_turning = false;
    if (left) // (it waits where it comes to a stop)
        brake();
    if (manned())
    {
        if (m_called) // (it was coming: the lever is theirs now, and at none)
            brake();
        m_called = false;
    }
}

Expedition::Moment JourneyGame::moment(float whaleAway) const
{
    Expedition::Moment moment;
    moment.at = whereabouts();
    moment.riding = manned();
    moment.gliding = m_body.state == Body::Gliding;
    moment.whaleAway = whaleAway;
    return moment;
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
    if (meeting() || !m_begun || m_slipping || !manned())
        return false;
    if (!standing()) // (it brakes, turns and drives on by itself: move())
    {
        m_turning = true;
        m_drive = 0;
        m_coasts = m_rushes = m_hard = false;
        return true;
    }
    m_route.turnRound(m_net);
    return true;
}

int JourneyGame::seaLampsStanding() const
{
    return static_cast<int>(std::count_if(m_seaLamps.begin(), m_seaLamps.end(),
                                          [this](const SeaLamp &lamp) { return stands(lamp); }));
}

int JourneyGame::seaLampsLit() const
{
    return static_cast<int>(
        std::count_if(m_seaLamps.begin(), m_seaLamps.end(),
                      [this](const SeaLamp &lamp) { return lamp.since >= 0.0f && stands(lamp); }));
}

void JourneyGame::wakeSeaLamps(float seconds)
{
    // (its lamp shines ahead: they wake before the train is past them)
    const RailRoute::Place head = front();
    const Pnt3f at(head.at.x + head.forward.x * kAhead, 0.0f, head.at.z + head.forward.z * kAhead);
    for (SeaLamp &lamp : m_seaLamps)
        if (lamp.since >= 0.0f)
            lamp.since += seconds;
        else if (m_light > 0.1f && stands(lamp) &&
                 (lamp.at.x - at.x) * (lamp.at.x - at.x) + (lamp.at.z - at.z) * (lamp.at.z - at.z) <
                     reach() * reach())
            lamp.since = 0.0f;
}

// A place is found by coming past it: from further off with a bright light, or
// from the air.
void JourneyGame::find(float seconds)
{
    const Pnt3f at = whereabouts();
    m_sinceTraveler += seconds;
    const float sees = manned()                        ? (std::max)(190.0f, reach() + 90.0f)
                       : m_body.state == Body::Gliding ? kSeenGliding
                                                       : kSeenOnFoot;
    const bool looks = m_begun || !manned();
    for (size_t i = 0; i < m_finds.size(); ++i)
    {
        Find &find = m_finds[i];
        if (find.since >= 0.0f)
            find.since += seconds;
        else if (looks && hypotf(find.at.x - at.x, find.at.z - at.z) < sees)
        {
            find.since = 0.0f;
            m_newFind = static_cast<int>(i);
            m_steam = (std::min)(1.0f, m_steam + 0.3f);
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
    const Pnt3f at = m_route.place(distance() - kMiddle).at;
    if (m_begun)
        m_map.paint(at.x, at.z, reach(), 14.0f + 26.0f * m_light);
    if (!manned())
        m_map.paint(m_body.feet.x, m_body.feet.z, kLantern, 18.0f);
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
}

bool JourneyGame::autoRide()
{
    if (!manned() || m_slipping || m_turning || m_speed < 0 || m_drive < 0)
        return false;
    if (meeting())
        return true; // let the normal reunion and departure finish
    // as far as it can go: to the end of the rails, to what is shut by hand, or
    // to a car that stands there
    const float ends = m_route.length() - 1.0f;
    float last = ends, rear = 0.0f, brakes = 0.0f;
    minds(last, rear, brakes);
    const float remaining = last - distance();
    if (remaining <= 0.1f && standing())
        return false;
    if (m_drive == 0 || m_coasts)
        go();
    m_rushes = false;
    // Fixed look-ahead distances avoid hunting between notches as speed changes.
    const float junction = fork();
    const bool approach = (junction >= 0 && junction < 115.f) ||
                          ((railsEnd() >= 0 || last < ends) && remaining < 140.f);
    m_notch = approach ? Slow : Cruise;
    return true;
}

void JourneyGame::go()
{
    if (!manned())
        return;
    if (meeting())
    {
        m_goOn = true;
        return;
    }
    if (m_drive <= 0)
        m_notch = Cruise;
    m_drive = 1;
    m_turning = m_coasts = m_hard = m_slipping = false;
    m_begun = true;
}

// Once they sit: as fast as it came.
void JourneyGame::goOn()
{
    if (!m_goOn || !manned())
        return;
    const int notch = m_notch;
    go();
    m_notch = notch;
    m_goOn = false;
}

void JourneyGame::faster()
{
    if (!manned())
        return;
    if (meeting())
    {
        if (!m_goOn) // (one that stood before it)
            m_notch = Slow;
        m_goOn = true;
        return;
    }
    if (m_drive < 0) // (off the reverse first: only from none does it go on)
    {
        m_drive = 0;
        m_turning = m_coasts = m_rushes = m_hard = false;
        return;
    }
    const bool stood = m_drive == 0, rolled = m_coasts;
    go();
    if (stood) // (a notch at a time, from the first)
        m_notch = Slow;
    else if (!rolled)
        m_notch = (std::min)(static_cast<int>(Full), m_notch + 1);
}

void JourneyGame::slower()
{
    if (meeting() || m_slipping || !manned())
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
    m_goOn = false; // (nor on by itself, once they sit)
    if (meeting() || m_slipping)
        return;
    m_drive = 0;
    m_hard = !standing();
    m_turning = m_coasts = m_rushes = m_called = false;
}

void JourneyGame::rollIn()
{
    if (manned() || meeting())
        return;
    m_notch = Cruise;
    m_drive = 1;
    m_turning = m_coasts = m_rushes = m_hard = m_slipping = false;
    m_begun = m_called = true;
}

void JourneyGame::stand()
{
    m_speed = m_grinds = 0.0f;
    m_drive = 0;
    m_goOn = m_turning = m_coasts = m_rushes = m_hard = false;
    m_slipping = m_called = false;
}

void JourneyGame::lead(float units, float seconds)
{
    if (!(seconds > 0.0f))
        return;
    stand();
    const float before = distance();
    m_route.setFront((std::min)(m_route.length() - 1.0f, before + (std::max)(0.0f, units)));
    m_speed = (distance() - before) / seconds;
    m_route.follow(m_net);
    m_light = towards(m_light, smooth(kDim, kBright, m_speed), 0.9f * seconds);
    m_whistled += seconds;
    m_sinceTraveler += seconds;
    if (m_expedition)
        stir(seconds);
    else
        m_era.advance(seconds);
}

void JourneyGame::coast()
{
    if (meeting() || !m_begun || !manned())
        return;
    if (m_drive <= 0) // (and it picks up the cruise from there)
        m_notch = Cruise;
    m_drive = 1;
    m_coasts = !m_coasts;
    m_turning = m_rushes = m_hard = m_slipping = false;
    m_rests = 0.0f;
}

bool JourneyGame::rush()
{
    if (m_rushes)
    {
        m_rushes = false;
        return true;
    }
    if (meeting() || m_steam < kLeast || !manned())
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
        if (lamp.since < 0.0f && stands(lamp) &&
            hypotf(lamp.at.x - at.x, lamp.at.z - at.z) < kHeard)
            lamp.since = 0.0f;
    return true;
}

//************************************************************************
//
// * To try things out
//========================================================================
void JourneyGame::setTowns(bool awake)
{
    if (!m_expedition)
        return;
    for (int region = 0; region < EraLayer::kRegions; ++region)
        if (awake)
            revive(region);
        else if (m_era.era(region) == RegionEra::Revived)
            m_era.set(region, RegionEra::Reclaimed, 1.0f);
    // (the train stays as long as it is, unless its cars are the travelers')
    m_progress.blueprints.setAboard(awake ? (1u << Expedition::TRAVELERS) - 1u : 0u);
    m_newTraveler = -1;
    if (awake)
        return;
    for (Beacon &beacon : m_beacons)
        beacon.full = beacon.since = 0.0f;
    m_finaleSeen = false;
}

void JourneyGame::setCars(int cars)
{
    if (!m_expedition)
        return;
    m_cars = (std::min)(kMostCars, (std::max)(1, cars));
    if (!m_travelers)
        return;
    m_progress.blueprints.setAboard((1u << (m_cars - 1)) - 1u);
    m_newTraveler = -1;
}

bool JourneyGame::mend(int crossing, const std::vector<Pnt3f> &points)
{
    if (crossing < 0 || crossing >= static_cast<int>(m_crossings.size()) || mended(crossing) ||
        points.size() < 4)
        return false;
    const Crossing &ends = m_crossings[static_cast<size_t>(crossing)];
    if (!m_net.anchor(ends.from) || !m_net.anchor(ends.to))
        return false;
    const int edge = m_net.addOld(ends.from, ends.to, points);
    m_mendedRails[static_cast<size_t>(crossing)] = m_net.edge(edge)->rails->source;
    m_mended |= 1u << crossing;
    m_undo.clear();
    m_redo.clear();
    changed();
    m_newCrossing = -1; // (nobody has laid anything)
    return true;
}

bool JourneyGame::breakUp(int crossing)
{
    if (!mended(crossing))
        return false;
    // (whatever it has been cut into since)
    const int source = m_mendedRails[static_cast<size_t>(crossing)];
    RailNetwork::State state = m_net.state();
    state.edges.erase(std::remove_if(state.edges.begin(), state.edges.end(),
                                     [source](const RailNetwork::Edge &edge) {
                                         return edge.rails->source == source;
                                     }),
                      state.edges.end());
    if (!m_route.standsOn(state))
        return false;
    m_net.restore(state);
    m_mended &= ~(1u << crossing);
    m_undo.clear();
    m_redo.clear();
    changed();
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
    survey(true);
    m_route.follow(m_net); // (a train that stands goes on standing: see lay())
}

int JourneyGame::addRails(const RailNetwork::Plan &wanted)
{
    const RailNetwork::Plan plan = allowed(wanted);
    if (!plan.ok())
        return -1;
    remember();
    const int end = m_net.add(plan);
    if (end < 0)
        m_undo.pop_back();
    changed();
    return end;
}

int JourneyGame::lay(const RailNetwork::Plan &wanted)
{
    const int end = addRails(wanted);
    // Whatever it was about to do, a train at rest or with nobody on it does
    // not set off because there are rails: it waits for its driver's lever.
    if (end >= 0 && (!manned() || fabsf(m_speed) <= kAtRest))
        stand();
    return end;
}

RailNetwork::Plan JourneyGame::cabPlan(float heading, bool straight) const
{
    RailNetwork::Spot from;
    from.anchor = railsEnd();
    if (!manned() || meeting() || from.none() || stoppedBy() >= 0)
        return {};
    // Looking ahead snaps to the matching abutment, even over open water.
    if (straight)
        for (const Crossing &bridge : m_crossings)
            if (from.anchor == bridge.from || from.anchor == bridge.to)
            {
                RailNetwork::Spot to;
                to.anchor = from.anchor == bridge.from ? bridge.to : bridge.from;
                if (m_net.there(to))
                    return allowed(m_net.plan(from, to));
            }
    const Pnt3f end = m_net.at(from).at;
    constexpr float reach = 120.0f;
    return allowed(m_net.planAbout(
        from, Pnt3f(end.x + reach * cosf(heading), 0.0f, end.z + reach * sinf(heading))));
}

int JourneyGame::layFromCab(const RailNetwork::Plan &plan)
{
    if (!manned() || meeting() || !plan.ok() || plan.from.anchor < 0 ||
        plan.from.anchor != railsEnd() || stoppedBy() >= 0)
        return -1;
    const bool waiting = standing() && m_route.length() - distance() <= 1.2f;
    // W may have opened the throttle in this very frame, before any movement.
    // Only construction away from the cab has the automatic parking rule.
    const int end = addRails(plan);
    if (end >= 0 && waiting && m_route.length() - distance() > 1.2f)
        go();
    return end;
}

int JourneyGame::flag(const Pnt3f &at)
{
    if (m_expedition && anchorsUsed() >= abilities().anchors)
        return -1;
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
        sum +=
            m_route.place(distance() - 0.3f * (std::max)(kWeighs, train()) * static_cast<float>(i))
                .forward.y;
    return sum * 0.25f;
}

// As fast as it takes the tightest bend a little way ahead.
float JourneyGame::bend() const
{
    constexpr float kPart = 16.0f;
    const float way = m_speed < 0.0f ? -1.0f : 1.0f;
    const float ahead = (std::max)(kPart, 0.6f * fabsf(m_speed));
    const float all = train();
    float most = 1.0e9f;
    Pnt3f last = m_route.place(distance() - 0.5f * all).forward;
    for (float d = kPart - 0.5f * all; d <= ahead; d += kPart)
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
    // (nobody on it, and nobody called it)
    if (!manned() && !m_called && m_drive != 0)
        brake();
    const float way = static_cast<float>(m_drive);
    const float fast = fabsf(m_speed);
    float grinds = 0.0f;
    if (m_slipping)
        slip(dt);
    else if (m_drive == 0)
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
            const float wants = m_rushes ? speedOf(Full) + kRush : speedOf(notch);
            const float pulls =
                (m_expedition ? abilities().thrust : 1.0f) * (m_rushes        ? 3.0f * kEngine
                                                              : notch == Full ? 1.5f * kEngine
                                                                              : kEngine);
            const float level = (std::min)(bends, wants);
            const float creeps = (std::min)(kCreep, 0.8f * wants);
            // Up a slope the engine carries some of the weight itself: the more,
            // the harder it works. So each notch is faster there too.
            const float weight = kGravity * (std::max)(0.0f, slope() * way);
            const bool tooSteep = m_drive > 0 && slope() > holds();
            if (on < level)
            {
                const float carries = m_rushes                          ? 1.0f
                                      : tooSteep                        ? 0.0f
                                      : m_works.with(HandWorks::TENDER) ? 0.95f
                                      : notch == Full                   ? 0.7f
                                                                        : 0.35f;
                m_speed += way * (pulls + carries * weight) * dt;
            }
            else // (slow holds it back downhill as well)
                m_speed -= way *
                           (on > bends       ? 0.8f
                            : notch < Cruise ? 0.6f
                                             : kDrag) *
                           (on - level) * dt;
            // (and the small light pushes it up any slope; on the expedition
            // only up those its furnace is made for)
            if (tooSteep && m_speed < 0.5f)
            {
                m_slipping = true;
                m_slipsTo = -1;
                m_drive = 0;
                m_rushes = false;
            }
            else if (!tooSteep && m_speed * way < creeps)
                m_speed = towards(m_speed, creeps * way, 2.0f * kBrakes * dt);
        }
        grinds = smooth(1.0f, 1.25f, fast * dares / (std::max)(1.0f, bends));
    }
    m_grinds = towards(m_grinds, grinds, 4.0f * dt);
    // Steam gathers while less of it is used, the soonest while it rolls.
    const float lasts = (m_works.with(HandWorks::TENDER) ? kLasts : 1.0f) *
                        (m_progress.album.took(Expedition::GAUGE) ? abilities().steam : 1.0f);
    m_steam += (m_rushes                         ? -kRushTakes / lasts
                : m_coasts                       ? kSaves * lasts
                : m_drive > 0 && m_notch == Full ? -kFullTakes / lasts
                                                 : kGathers * lasts) *
               dt;
    if (m_steam <= 0.0f)
    {
        m_rushes = false;
        m_notch = (std::min)(m_notch, static_cast<int>(Cruise));
    }
    m_steam = (std::min)(1.0f, (std::max)(0.0f, m_steam));
    // It stops by itself where the rails end, and for whoever waits beside
    // them.
    const float at = distance();
    float last = m_route.length() - 1.0f, brakes = kBrakes;
    bool stops = false;
    if (const float stop = waitsAt(at - 0.1f); stop >= 0.0f && stop < last)
    {
        last = stop;
        brakes = kGentle;
        stops = true;
    }
    float rear = 0.0f; // (as far back as its last car may go)
    minds(last, rear, brakes);
    const float left = m_speed >= 0.0f ? last - at : at - train() - rear;
    // (backwards on to a car: at a walk, but it is felt)
    const float touch = m_speed < 0.0f && rear > 0.0f && left > 0.05f ? 2.5f : 0.0f;
    const float most = (std::max)(touch, sqrtf(2.0f * brakes * (std::max)(0.0f, left)));
    m_speed = (std::min)(most, (std::max)(-most, m_speed));
    // (no further back than its last car has rails; a car more does not push
    // it on)
    m_route.setTrain(train());
    m_route.setFront(
        (std::min)(last, (std::max)((std::min)(at, rear + train()), at + m_speed * dt)));
    const bool backs = m_drive < 0 || m_speed < 0.0f;
    if (left < 0.05f && m_drive != 0 && way * m_speed >= 0.0f)
    {
        // (where the rails end the lever falls back to none, and stays there)
        m_goOn = m_drive > 0 && stops; // once they sit
        m_drive = 0;
        m_speed = 0.0f;
        m_coasts = m_rushes = false;
    }
    if (rear > 0.0f && distance() - train() - rear < 0.05f)
        meetCar(backs);
    else
        m_touches = false;
    if (m_turning && standing() && !meeting())
    {
        m_route.turnRound(m_net);
        m_turning = false;
        m_drive = 1;
    }
    m_route.follow(m_net);
}

//************************************************************************
//
// * The expedition
//========================================================================
void JourneyGame::setExpedition(std::vector<Station> stops, std::vector<Crossing> crossings)
{
    m_expedition = true;
    m_stations = std::move(stops);
    m_crossings = std::move(crossings);
    m_mended = 0;
    m_progress = Expedition::Progress();
    if (m_era.intactOldBridges())
        m_era.begin(RegionEra::Reclaimed);
    m_awake = 0.0f;
    m_finaleSeen = false;
    m_reuniting = -1;
    m_newJoined = m_newCrossing = m_newTraveler = -1;
    m_slipping = m_newSlip = false;
    survey(false);
}

bool JourneyGame::joined(int stop) const
{
    return stop >= 0 && stop < static_cast<int>(m_stations.size()) && (m_joined >> stop & 1u) != 0;
}

int JourneyGame::newJoined()
{
    return std::exchange(m_newJoined, -1);
}

int JourneyGame::newCrossing()
{
    return std::exchange(m_newCrossing, -1);
}

int JourneyGame::newTraveler()
{
    return std::exchange(m_newTraveler, -1);
}

bool JourneyGame::newSlip()
{
    return std::exchange(m_newSlip, false);
}

int JourneyGame::cars() const
{
    if (!m_expedition)
        return 1 + Expedition::TRAVELERS;
    // (a car for each who gets on; with nobody to get on none ever comes by
    // itself, whatever the train passes)
    return m_travelers ? 1 + m_progress.blueprints.reunited()
                       : (std::min)(kMostCars, m_cars + static_cast<int>(m_works.coupled().size()));
}

float JourneyGame::train() const
{
    return TrainModel::grandLength(cars());
}

float JourneyGame::power() const
{
    const Expedition::Abilities first;
    const float is = m_expedition ? (abilities().cruise - first.cruise) / (115.0f - first.cruise)
                                  : 0.2f * static_cast<float>(beaconsLit());
    return (std::min)(1.0f, (std::max)(0.0f, is));
}

float JourneyGame::speedOf(int lever) const
{
    switch (lever)
    {
    case Back:
        return kBack;
    case Slow:
        return paced(kSlow, power());
    case Leisure:
        return paced(kLeisure, power());
    case Cruise:
        return paced(kCruise, power());
    case Full:
        return paced(kFull, power());
    default:
        return 0.0f;
    }
}

void JourneyGame::setTravelersEnabled(bool enabled)
{
    m_travelers = enabled;
    if (!enabled && meeting()) // (who gets on this moment is there at once)
        endReunion();
}

bool JourneyGame::finaleDue() const
{
    if (!m_expedition || m_finaleSeen || !manned() || meeting() ||
        m_progress.blueprints.reunited() < Expedition::TRAVELERS)
        return false;
    const Pnt3f at = front().at;
    return std::any_of(m_stations.begin(), m_stations.end(), [&at](const Station &stop) {
        return stop.region == Realm::PEAK &&
               hypotf(stop.rails.x - at.x, stop.rails.z - at.z) < kStation &&
               fabsf(stop.rails.y - at.y) < kStation;
    });
}

int JourneyGame::anchorsUsed() const
{
    return static_cast<int>(
        std::count_if(m_net.anchors().begin(), m_net.anchors().end(),
                      [](const RailNetwork::Anchor &anchor) { return !anchor.old; }));
}

bool JourneyGame::waits(const Station &stop) const
{
    return m_travelers && stop.traveler >= 0 && !m_progress.blueprints.aboard(stop.traveler);
}

// Where along its way the next one waits for the train; negative: nobody.
// What is worked by hand: no train goes through before it is done, from
// whichever side it comes, whoever drives it; nor through a car that stands
// there.
void JourneyGame::minds(float &last, float &rear, float &brakes) const
{
    using namespace WorkPlaces;
    if (!m_works.any())
        return;
    const float at = distance(), back = at - train();
    constexpr float kLooks = 260.0f; // (longer than it brakes from its fastest)
    const auto stops = [&](float where) {
        if (where < last)
        {
            last = where;
            brakes = kGentle;
        }
    };
    const auto near = [&](const Point &p, float reach) {
        const Pnt3f front = m_route.place(at).at;
        return hypotf(p.x - front.x, p.z - front.z) < reach;
    };
    for (int work = 0; work < OBSTACLES; ++work)
    {
        const Obstacle &it = obstacle(work);
        if (m_works.open(work) || !near(it.at, kLooks + 60.0f))
            continue;
        // (the span's own rails are not on the way: it ends at the bank)
        const Pnt3f middle(it.at.x, it.at.y, it.at.z);
        float here = m_route.nearest(middle, back - 60.0f, at + kLooks), half = 0.0f;
        bool on = false;
        if (work == SWING_BRIDGE)
        {
            const Span &s = span();
            for (const float end : {-1.0f, 1.0f})
            {
                const Pnt3f bank(s.middle.x + cosf(s.way) * s.half * end, s.middle.y,
                                 s.middle.z + sinf(s.way) * s.half * end);
                const float there = m_route.nearest(bank, back - 60.0f, at + kLooks, 3.0f);
                if (there < 0.0f)
                    continue;
                here = there;
                half = s.half;
                on = end < 0.0f;
            }
        }
        else if (here >= 0.0f)
        {
            const Pnt3f way = m_route.place(here).forward;
            on = way.x * it.wayX + way.z * it.wayZ > 0.0f;
        }
        if (here < 0.0f)
            continue;
        const float before = (on ? it.before : it.after) - half,
                    after = (on ? it.after : it.before) - half;
        if (here > at)
            stops((std::max)(at, here - before));
        else if (here < back)
            rear = (std::max)(rear, (std::min)(back, here + after));
    }
    for (int yard = 0; yard < YARDS; ++yard)
    {
        const int kind = m_works.standing(yard);
        if (kind < 0)
            continue;
        const Point p = onSpur(yard, m_works.car(kind).along);
        if (!near(p, 200.0f))
            continue;
        const float here = m_route.nearest(Pnt3f(p.x, p.y, p.z), back - 120.0f, at + 120.0f);
        if (here < 0.0f)
            continue;
        const float half = 0.5f * TrainModel::kGrandCoach;
        if (here > at - 0.5f * train())
            stops((std::max)(at, here - half - 0.6f));
        else
            rear = (std::max)(rear, (std::min)(back, here + half));
    }
}

// Back against a car that waits: what is free comes along.
void JourneyGame::meetCar(bool backs)
{
    using namespace WorkPlaces;
    const float back = distance() - train();
    bool touches = false;
    for (int yard = 0; m_works.any() && yard < YARDS; ++yard)
    {
        const int kind = m_works.standing(yard);
        if (kind < 0)
            continue;
        const Point p = onSpur(yard, m_works.car(kind).along);
        const Pnt3f there = m_route.place(back - 0.5f * TrainModel::kGrandCoach).at;
        if (hypotf(there.x - p.x, there.z - p.z) > 1.2f)
            continue;
        touches = true;
        // (one that was just left stands against it as well: it takes a push)
        if (backs && !m_works.held(kind) && cars() < kMostCars && m_works.couple(kind))
        {
            m_sinceCoupled = 0.0f;
            m_newlyCoupled = kind;
            m_steam = 1.0f;
            // (it is felt: the weight takes its speed, and the lever is at rest)
            m_speed *= 0.3f;
            m_drive = 0;
        }
        else if (!m_touches)
            m_newBump = true;
    }
    m_touches = touches;
}

void JourneyGame::tellRoute()
{
    RailRoute::Points points = m_points;
    if (spanLies())
        points.shut[0] = points.shut[1] = -1;
    for (size_t yard = 0; yard < points.sidings.size(); ++yard)
        points.sidings[yard].thrown = m_works.thrown(static_cast<int>(yard));
    m_route.setPoints(points);
}

void JourneyGame::setWorks(std::function<RailRoute::Points(const RailNetwork &)> find)
{
    m_findWorks = std::move(find);
    m_points = RailRoute::Points();
    m_works.end();
    if (m_findWorks)
    {
        m_works.begin();
        m_points = m_findWorks(m_net);
    }
    tellRoute();
    m_route.follow(m_net);
}

HandWorks::Turn JourneyGame::work(int which, float seconds)
{
    const HandWorks::Turn turned = m_works.turn(which, seconds);
    // (the wheel winds the spring of the gate the waves used to; whoever still
    // holds it then does not stop the gate rising)
    if (which == WorkPlaces::SEA_GATE && m_works.any() && turned != HandWorks::Turn::Nothing)
        m_progress.gates[Expedition::HARBOUR_GATE].set(m_works.wound(which), false);
    return turned;
}

int JourneyGame::stoppedBy() const
{
    if (!m_works.any() || fabsf(m_speed) > 0.1f)
        return -1;
    const Pnt3f front = this->front().at, forward = this->front().forward;
    for (int work = 0; work < WorkPlaces::OBSTACLES; ++work)
    {
        const WorkPlaces::Obstacle &it = WorkPlaces::obstacle(work);
        const float x = it.at.x - front.x, z = it.at.z - front.z;
        const float reach = (std::max)(it.before, it.after) + 6.0f;
        if (!m_works.open(work) && hypotf(x, z) < reach && x * forward.x + z * forward.z > 0.0f &&
            fabsf(it.at.y - front.y) < 8.0f)
            return work;
    }
    return -1;
}

bool JourneyGame::setWork(int which, bool done)
{
    if (!m_works.any() || which < 0 || which >= WorkPlaces::WORKS)
        return false;
    if (which < WorkPlaces::OBSTACLES && !done)
    {
        // (nothing shuts on a train)
        const WorkPlaces::Point at = WorkPlaces::obstacle(which).at;
        const float clear = which == WorkPlaces::SWING_BRIDGE ? WorkPlaces::span().half : 4.0f;
        for (float d = distance() - train(); d <= distance() + 2.0f; d += 4.0f)
            if (const Pnt3f p = m_route.place((std::max)(0.0f, d)).at;
                hypotf(p.x - at.x, p.z - at.z) < clear + 2.0f)
                return false;
    }
    m_works.set(which, done);
    if (which == WorkPlaces::SEA_GATE)
        m_progress.gates[Expedition::HARBOUR_GATE].set(done ? 1.0f : 0.0f, done);
    tellRoute();
    m_route.setTrain(train());
    m_route.follow(m_net);
    return true;
}

// A journey from before there was anything to work by hand: whatever lies on
// the way it has come is done, so that it is cut off from nothing.
void JourneyGame::pastWorks(const std::string &saved)
{
    using namespace RealmRails;
    const Line &ring = lines()[RING];
    const int last = static_cast<int>(ring.points.size()) - 2;
    int furthest = 0;
    const auto been = [&](const Pnt3f &p, float reach) {
        int best = 0;
        for (int i = 1; i <= last; i += 2)
            if (const Point &q = ring.points[static_cast<size_t>(i)];
                hypotf(q.x - p.x, q.z - p.z) < reach)
            {
                reach = hypotf(q.x - p.x, q.z - p.z);
                best = i;
            }
        // (a little before the first station is where it began, not all round)
        if (best < last - 60)
            furthest = (std::max)(furthest, best);
    };
    std::istringstream all(saved);
    EraLayer era;
    for (std::string each; std::getline(all, each);)
    {
        std::istringstream words(each);
        std::string what;
        words >> what;
        int source = 0;
        float u = 0.0f;
        if (what == "train" && words >> source >> u)
        {
            if (const RailNetwork::Edge *const edge = m_net.edgeAt(source, u))
                been(edge->rails->position(u - edge->rails->shift), 60.0f);
        }
        else if (what == "era" && era.load(each))
            for (const Station &stop : m_stations)
                if (era.era(stop.region) == RegionEra::Revived)
                    // (the harbour's towns wake together: at the first of them)
                    been(stop.region == Realm::HARBOUR ? Pnt3f(-1056.0f, 14.0f, -20.0f)
                                                       : stop.rails,
                         1.0e6f);
    }
    for (const RailNetwork::Anchor &anchor : m_net.anchors())
        if (!anchor.old)
            been(anchor.at, 120.0f);
    for (int work = 0; work < WorkPlaces::OBSTACLES; ++work)
        if (WorkPlaces::obstacle(work).point <= furthest)
        {
            m_works.set(work, true);
            if (work == WorkPlaces::SEA_GATE)
                m_progress.gates[Expedition::HARBOUR_GATE].set(1.0f, true);
        }
}

void JourneyGame::openAll(bool on)
{
    m_works.setOpenAll(on);
    tellRoute();
    m_route.follow(m_net);
}

int JourneyGame::spanEdge() const
{
    if (spanLies() || m_points.shut[0] < 0)
        return -1;
    for (const RailNetwork::Edge &edge : m_net.edges())
        if (edge.rails->old &&
            (std::min)(edge.a, edge.b) == (std::min)(m_points.shut[0], m_points.shut[1]) &&
            (std::max)(edge.a, edge.b) == (std::max)(m_points.shut[0], m_points.shut[1]))
            return edge.id;
    return -1;
}

std::function<bool(int, float)> JourneyGame::trainReach() const
{
    if (!m_works.any())
        return {};
    // each edge in the pieces that what is shut leaves of it
    struct Piece
    {
        float from, to;
        bool reached = false;
    };
    const auto pieces = std::make_shared<std::map<int, std::vector<Piece>>>();
    std::set<int> shut; // (the anchors that something shut stands on)
    const int turned = spanEdge();
    const auto siding = [this](const RailNetwork::Edge &edge) {
        for (const RailRoute::Points::Siding &each : m_points.sidings)
            if (std::find(each.sources.begin(), each.sources.end(), edge.rails->source) !=
                each.sources.end())
                return true;
        return false;
    };
    for (const RailNetwork::Edge &edge : m_net.edges())
    {
        if (edge.id == turned || siding(edge))
            continue;
        const RailNetwork::Rails &rails = *edge.rails;
        std::vector<float> cuts = {0.0f, edge.length()};
        for (int work = 0; work < WorkPlaces::OBSTACLES; ++work)
        {
            const WorkPlaces::Point at = WorkPlaces::obstacle(work).at;
            if (work == WorkPlaces::SWING_BRIDGE || m_works.open(work) || at.x < rails.low[0] ||
                at.x > rails.high[0] || at.z < rails.low[1] || at.z > rails.high[1])
                continue;
            float nearest = 1.5f, where = -1.0f;
            for (const RailNetwork::Rails::Sample &sample : rails.samples)
                if (const float off = hypotf(sample.at.x - at.x, sample.at.z - at.z);
                    off < nearest && fabsf(sample.at.y - at.y) < 3.0f && sample.u >= edge.from &&
                    sample.u <= edge.to)
                {
                    nearest = off;
                    where = sample.distance - rails.distanceAt(edge.from);
                }
            constexpr float kAtEnd = 3.0f;
            if (where < 0.0f)
                continue;
            if (where < kAtEnd)
                shut.insert(edge.a);
            else if (where > edge.length() - kAtEnd)
                shut.insert(edge.b);
            else
                cuts.push_back(where);
        }
        std::sort(cuts.begin(), cuts.end());
        for (size_t i = 0; i + 1 < cuts.size(); ++i)
            (*pieces)[edge.id].push_back({cuts[i], cuts[i + 1]});
    }
    // from where the train stands on, over every anchor
    std::vector<std::pair<int, size_t>> next;
    const auto reached = [&](int edge, size_t which) {
        const auto it = pieces->find(edge);
        if (it == pieces->end() || it->second[which].reached)
            return;
        it->second[which].reached = true;
        next.push_back({edge, which});
    };
    const auto round = [&](int anchor) {
        if (shut.count(anchor) != 0)
            return;
        for (const RailNetwork::Port &port : m_net.ports(anchor))
            if (const auto it = pieces->find(port.edge); it != pieces->end())
                reached(port.edge, port.atB ? it->second.size() - 1 : 0);
    };
    int source = 0;
    float u = 0.0f;
    bool on = true;
    m_route.where(source, u, on);
    if (const RailNetwork::Edge *const edge = m_net.edgeAt(source, u))
    {
        const float distance =
            edge->rails->distanceAt(u - edge->rails->shift) - edge->rails->distanceAt(edge->from);
        if (const auto it = pieces->find(edge->id); it != pieces->end())
        {
            for (size_t i = 0; i < it->second.size(); ++i)
                if (distance <= it->second[i].to || i + 1 == it->second.size())
                {
                    reached(edge->id, i);
                    break;
                }
        }
        else // (in a yard)
        {
            round(edge->a);
            round(edge->b);
            if (next.empty()) // (halfway along its siding)
                for (const int anchor : {edge->a, edge->b})
                    for (const RailNetwork::Port &port : m_net.ports(anchor))
                        if (const RailNetwork::Edge *const other = m_net.edge(port.edge))
                        {
                            round(other->a);
                            round(other->b);
                        }
        }
    }
    while (!next.empty())
    {
        const auto [id, which] = next.back();
        next.pop_back();
        const RailNetwork::Edge *const edge = m_net.edge(id);
        if (which == 0)
            round(edge->a);
        if (which + 1 == pieces->at(id).size())
            round(edge->b);
    }
    return [pieces](int edge, float distance) {
        const auto it = pieces->find(edge);
        return it != pieces->end() &&
               std::any_of(it->second.begin(), it->second.end(), [distance](const Piece &piece) {
                   return piece.reached && distance > piece.from - 0.5f &&
                          distance < piece.to + 0.5f;
               });
    };
}

bool JourneyGame::throwPoints(int yard)
{
    if (!m_works.any() || yard < 0 || yard >= WorkPlaces::YARDS ||
        static_cast<size_t>(yard) >= m_points.sidings.size())
        return false;
    // (not under a train)
    for (const int end : m_points.sidings[static_cast<size_t>(yard)].ends)
        if (const RailNetwork::Anchor *const anchor = m_net.anchor(end))
            for (float d = distance() - train(); d <= distance(); d += 4.0f)
                if (const Pnt3f p = m_route.place((std::max)(0.0f, d)).at;
                    hypotf(p.x - anchor->at.x, p.z - anchor->at.z) < 5.0f)
                    return false;
    m_works.throwPoints(yard, !m_works.thrown(yard));
    tellRoute();
    m_route.follow(m_net);
    return true;
}

int JourneyGame::leavesIn() const
{
    using namespace WorkPlaces;
    if (!m_works.any() || m_works.coupled().empty() || !standing())
        return -1;
    // (behind those of the yards there is no other)
    if (static_cast<int>(m_works.coupled().size()) + 1 != cars())
        return -1;
    const Pnt3f last = m_route.place(distance() - train() + 0.5f * TrainModel::kGrandCoach).at;
    for (int yard = 0; yard < YARDS; ++yard)
        for (float along = -72.0f; along <= 72.0f; along += 1.0f)
        {
            const Point p = onSpur(yard, along);
            if (fabsf(p.x - last.x) + fabsf(p.z - last.z) < 1.5f && fabsf(p.y - last.y) < 3.0f)
                return m_works.standing(yard) < 0 ? yard : -1;
        }
    return -1;
}

bool JourneyGame::uncouple()
{
    const int yard = leavesIn();
    if (yard < 0)
        return false;
    const Pnt3f last = m_route.place(distance() - train() + 0.5f * TrainModel::kGrandCoach).at;
    float best = 0.0f, least = 1.0e9f;
    for (float along = -74.0f; along <= 74.0f; along += 0.1f)
    {
        const WorkPlaces::Point p = WorkPlaces::onSpur(yard, along);
        if (const float off = hypotf(p.x - last.x, p.z - last.z); off < least)
        {
            least = off;
            best = along;
        }
    }
    if (m_works.uncouple(yard, best) < 0)
        return false;
    m_touches = true; // (it is not taken again before the train has left it)
    m_route.setTrain(train());
    m_sinceCoupled = 1.0e3f;
    return true;
}

void JourneyGame::setSpecial(int kind, bool with)
{
    if (with && cars() >= kMostCars && !m_works.with(kind))
        setCars(m_cars - 1);
    m_works.setCar(kind, with);
    m_route.setTrain(train());
    tellRoute();
    m_route.follow(m_net);
}

std::vector<int> JourneyGame::kinds() const
{
    std::vector<int> all(static_cast<size_t>(cars()), 0);
    for (size_t i = 0; i < m_works.coupled().size() && i + 1 < all.size(); ++i)
        all[i + 1] = m_works.coupled()[i] + 1;
    return all;
}

int JourneyGame::newlyCoupled()
{
    const int kind = m_newlyCoupled;
    m_newlyCoupled = -1;
    return kind;
}

bool JourneyGame::newBump()
{
    const bool did = m_newBump;
    m_newBump = false;
    return did;
}

Expedition::Abilities JourneyGame::abilities() const
{
    Expedition::Abilities can = m_progress.abilities();
    if (m_works.with(HandWorks::WORKS_CAR))
        can.droneRadius *= kMast;
    if (m_works.with(HandWorks::TENDER))
        can.thrust *= kStokes;
    return can;
}

float JourneyGame::waitsAt(float from) const
{
    float first = -1.0f;
    if (!manned()) // (they get on with the player)
        return first;
    for (const Station &stop : m_stations)
        if (waits(stop))
            if (const float at = m_route.find(stop.anchor, from);
                at >= 0.0f && (first < 0.0f || at < first))
                first = at;
    return first;
}

// What the rails reach now, and which of the old crossings are whole again.
void JourneyGame::survey(bool tell)
{
    if (!m_expedition)
        return;
    const std::vector<bool> connected = m_net.connected();
    const unsigned int before = m_joined;
    m_joined = 0;
    for (size_t i = 0; i < m_stations.size(); ++i)
        for (size_t k = 0; k < connected.size(); ++k)
            if (connected[k] && m_net.anchors()[k].id == m_stations[i].anchor)
                m_joined |= 1u << i;
    for (size_t i = 0; i < m_stations.size(); ++i)
        if (tell && ((m_joined & ~before) >> i & 1u) != 0)
            m_newJoined = static_cast<int>(i);
    for (size_t i = 0; i < m_crossings.size(); ++i)
    {
        // a way from the one side to the other that does not go far from it
        // (round half the map there may always be one)
        constexpr float kAround = 400.0f;
        const RailNetwork::Anchor *const a = m_net.anchor(m_crossings[i].from),
                                         *const b = m_net.anchor(m_crossings[i].to);
        if (!a || !b)
            continue;
        const Pnt3f middle((a->at.x + b->at.x) * 0.5f, 0.0f, (a->at.z + b->at.z) * 0.5f);
        const float reach = 0.5f * hypotf(a->at.x - b->at.x, a->at.z - b->at.z) + kAround;
        std::set<int> seen{a->id};
        std::vector<int> open{a->id};
        while (!open.empty() && seen.count(b->id) == 0)
        {
            const int here = open.back();
            open.pop_back();
            for (const RailNetwork::Port &port : m_net.ports(here))
            {
                const RailNetwork::Edge &edge = *m_net.edge(port.edge);
                const int next = port.atB ? edge.a : edge.b;
                const Pnt3f &at = m_net.anchor(next)->at;
                if (hypotf(at.x - middle.x, at.z - middle.z) < reach && seen.insert(next).second)
                    open.push_back(next);
            }
        }
        const int which = static_cast<int>(i);
        const bool whole = seen.count(b->id) != 0;
        if (tell && whole && !m_era.repaired(which))
            m_newCrossing = which;
        m_era.setRepaired(which, whole);
    }
}

RailNetwork::Plan JourneyGame::allowed(RailNetwork::Plan plan) const
{
    if (!m_expedition || !plan.ok())
        return plan;
    const Expedition::Abilities can = abilities();
    const auto refuse = [&plan](const char *why, const Pnt3f &where) {
        plan.why = why;
        plan.trouble = where;
    };
    // its pieces: whole numbers of its control points
    const int knots = static_cast<int>(plan.points.size()) - 3;
    const float each = plan.length / static_cast<float>((std::max)(1, knots));
    const int most = (std::max)(1, static_cast<int>((can.span + 2.0f) / (std::max)(1.0f, each)));
    plan.spans = (std::max)(1, (knots + most - 1) / most);
    const int wants =
        plan.spans - 1 + (plan.to.anchor < 0 ? 1 : 0) + (plan.from.anchor < 0 ? 1 : 0);
    if (anchorsUsed() + wants > can.anchors)
    {
        refuse("No anchors left: take some away elsewhere", plan.at);
        return plan;
    }
    for (const Pnt3f &p : plan.middle)
    {
        const float ground = m_land.ground(p.x, p.z);
        if (ground < kSeaLevel && p.y < kSeaLevel)
        {
            if (!can.underSea)
                refuse("Under the sea: Lv.2 Watertight Subsea rails", p);
            for (int i = 0; i < Expedition::GATES && plan.ok(); ++i)
            {
                const Expedition::GatePlace &gate = Expedition::gatePlace(i);
                if (!m_progress.gateOpen(i) &&
                    hypotf(p.x - gate.x, p.z - gate.z) < Expedition::TideGate::kShuts)
                    refuse("A tide gate is shut here: waves lift it", p);
            }
        }
        if (plan.ok() && ground - p.y > kCutting && !can.throughRock)
            refuse("Solid rock: go round, or Lv.4 Tunneling", p);
        if (plan.ok() && p.y > kClouds && !can.cloudRail)
            refuse("Over the clouds: Lv.5 Cloud Cog Rail", p);
        if (!plan.ok())
            break;
    }
    return plan;
}

// The steepest slope (forward.y) it starts on by itself.
float JourneyGame::holds() const
{
    if (!m_expedition)
        return 1.0f;
    const float climbs = abilities().climbs;
    return climbs / sqrtf(1.0f + climbs * climbs);
}

// Gently back, off the steep part and to the anchor before it.
void JourneyGame::slip(float dt)
{
    m_speed = towards(m_speed, -kSlips, kGentle * dt);
    if (m_slipsTo < 0 && slope() < 0.6f * holds())
    {
        int source = 0;
        float u = 0.0f;
        bool on = true;
        m_route.where(source, u, on);
        if (const RailNetwork::Edge *const edge = m_net.edgeAt(source, u))
            m_slipsTo = on ? edge->a : edge->b;
    }
    const float to = m_slipsTo < 0 ? -1.0f : m_route.find(m_slipsTo, 0.0f);
    // (or as far back as there are rails)
    if (distance() <= (std::max)(to, train()) + 0.5f)
    {
        m_speed = 0.0f;
        m_slipping = false;
        m_newSlip = true;
    }
}

void JourneyGame::reunite(float dt)
{
    if (m_era.intactOldBridges()) // (nobody has to be woken in the old days)
        return;
    const Pnt3f at = front().at;
    for (size_t i = 0; i < m_stations.size(); ++i)
    {
        const Station &stop = m_stations[i];
        if (stop.traveler < 0 || !m_travelers)
        {
            // (nobody there: the town wakes as the train comes by)
            if (m_begun && manned() &&
                hypotf(stop.rails.x - at.x, stop.rails.z - at.z) < kStation &&
                fabsf(stop.rails.y - at.y) < kStation)
                takeAboard(stop);
        }
        else if (m_reuniting < 0 && m_begun && manned() && standing() && waits(stop))
        {
            const float halt = m_route.find(stop.anchor, distance() - 1.0f);
            if (halt >= 0.0f && halt < distance() + 1.0f)
            {
                m_reuniting = static_cast<int>(i);
                m_reunitingFor = 0.0f;
            }
        }
    }
    if (m_reuniting < 0)
        return;
    m_reunitingFor += dt;
    if (m_reunitingFor >= kSits)
        sitDown();
    if (m_reunitingFor >= kMet)
    {
        m_reuniting = -1;
        goOn();
    }
}

// The one who gets on is in their seat, and their town wakes.
void JourneyGame::sitDown()
{
    takeAboard(m_stations[static_cast<size_t>(m_reuniting)]);
}

// What a stop gives, once: its town, and the blueprint of whoever is from there;
// and their car, if they get on themselves.
void JourneyGame::takeAboard(const Station &stop)
{
    if (stop.traveler < 0)
    {
        revive(stop.region);
        return;
    }
    if (!m_progress.blueprints.reunite(stop.traveler))
    {
        if (!m_travelers) // (known already: setTowns())
            revive(stop.region);
        return;
    }
    revive(stop.region);
    m_newTraveler = stop.traveler;
    m_sinceTraveler = 0.0f;
    m_steam = 1.0f;
}

void JourneyGame::endReunion()
{
    if (m_reuniting < 0)
        return;
    sitDown();
    m_reuniting = -1;
    goOn();
}

// A town, and with it the great lamp of its region.
void JourneyGame::revive(int region)
{
    if (!m_era.revive(region))
        return;
    for (Beacon &beacon : m_beacons)
        if (beacon.isle == region + 1)
            beacon.full = 1.0f;
}

// A frame of what is not the train: the towns, the watch and the weather, and
// the waves the train makes.
void JourneyGame::stir(float seconds)
{
    const Pnt3f at = front().at;
    const bool dry = at.y > kSeaLevel;
    if (dry != m_dry && m_land.ground && m_land.ground(at.x, at.z) < kSeaLevel)
        m_progress.splash({at.x, at.z, 4.0f, -0.3f * (std::min)(1.6f, fabsf(m_speed) / 8.0f)});
    m_dry = dry;
    m_progress.advance(seconds);
    if (m_works.any())
    {
        m_works.answer(WorkPlaces::SEA_GATE, m_progress.gates[Expedition::HARBOUR_GATE].lift());
        const bool lay = spanLies();
        m_works.advance(seconds);
        if (lay != spanLies())
        {
            tellRoute();
            m_route.follow(m_net);
        }
    }
    m_era.advance(seconds);
    m_awake = towards(m_awake, stationsAwake(), kDawns * seconds);
}

float JourneyGame::stationsAwake() const
{
    return static_cast<float>(m_progress.blueprints.reunited()) +
           (m_era.era(Realm::PEAK) == RegionEra::Revived ? 1.0f : 0.0f);
}

bool JourneyGame::exchange(const std::function<Begin(RailNetwork &)> &lay,
                           std::function<void(RailNetwork &)> later)
{
    RailNetwork net;
    net.start(m_land);
    const Begin begin = lay(net);
    if (later)
        later(net);
    if (const RailNetwork::Edge *const first = net.edge(begin.edge); first && net.main() < 0)
        net.setMain(first->a);
    // the same place on the same curve, whatever it is cut into there
    const auto under = [&net](const RailRoute::Place &place, float &along) {
        const RailNetwork::Edge *best = nullptr;
        float least = 0.5f;
        for (const RailNetwork::Edge &edge : net.edges())
        {
            const RailNetwork::Rails &rails = *edge.rails;
            if (place.at.x < rails.low[0] - 1.0f || place.at.x > rails.high[0] + 1.0f ||
                place.at.z < rails.low[1] - 1.0f || place.at.z > rails.high[1] + 1.0f)
                continue;
            for (const RailNetwork::Rails::Sample &sample : rails.samples)
            {
                if (sample.u < edge.from || sample.u > edge.to)
                    continue;
                const Pnt3f way = rails.tangent(sample.u);
                const float x = place.at.x - sample.at.x, y = place.at.y - sample.at.y,
                            z = place.at.z - sample.at.z;
                const float on = x * way.x + y * way.y + z * way.z;
                const float off = sqrtf((std::max)(0.0f, x * x + y * y + z * z - on * on));
                // (a fork's ways lie on each other at first: the straightest)
                const float turns = 1.0f - fabsf(way.x * place.forward.x + way.y * place.forward.y +
                                                 way.z * place.forward.z);
                if (fabsf(on) < 1.0f && off + 4.0f * turns < least)
                {
                    least = off + 4.0f * turns;
                    best = &edge;
                    along = sample.distance + on - rails.distanceAt(edge.from);
                }
            }
        }
        return best;
    };
    float along = 0.0f, behind = 0.0f;
    const RailRoute::Place head = front();
    const RailNetwork::Edge *const edge = under(head, along);
    if (!edge || !under(m_route.place(distance() - train()), behind))
        return false;
    const Pnt3f way = edge->along(along).forward;
    const bool on = way.x * head.forward.x + way.y * head.forward.y + way.z * head.forward.z > 0.0f;
    const int id = edge->id;
    m_net = std::move(net);
    m_later = std::move(later);
    m_route = RailRoute();
    m_route.start(m_net, id, on, along, train());
    m_undo.clear();
    m_redo.clear();
    m_reuniting = -1;
    m_expedition = m_slipping = m_goOn = false;
    m_stations.clear();
    m_crossings.clear();
    m_mended = 0;
    m_works.end();
    m_findWorks = nullptr;
    m_points = RailRoute::Points();
    return true;
}

bool JourneyGame::place(int edge, float along, bool on)
{
    if (meeting() || !m_net.edge(edge))
        return false;
    m_route.start(m_net, edge, on, along, train());
    stand();
    return true;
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
        if (m_expedition)
            reunite(tick);
        const float target = smooth(kDim, kBright, fabsf(m_speed));
        const float fades = kFades / (1.0f + 0.5f * static_cast<float>(cars() - 1));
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
        m_sinceCoupled += tick;
    }
    if (m_expedition)
        stir(seconds);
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
// What only an expedition has: a line of its own, so whoever does not know it
// reads the rest, and what was saved before there was one reads as before.
constexpr const char *kExpedition = "expedition";
constexpr int kExpeditionFormat = 1;
constexpr float kLongAgo = 1.0e3f; // seconds: what began then is long over
// (its own line too, only while one is off the train)
constexpr const char *kBody = "body";
constexpr const char *kFinale = "finale";
constexpr const char *kCars = "cars";
constexpr const char *kTaught = "taught";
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
    if (!manned())
        text << kBody << ' ' << static_cast<int>(m_body.state) << ' ' << m_body.feet.x << ' '
             << m_body.feet.y << ' ' << m_body.feet.z << ' ' << m_body.heading << ' '
             << m_body.pitch << '\n';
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
    if (m_expedition)
        text << kExpedition << ' ' << kExpeditionFormat << '\n'
             << m_era.save() << m_progress.save() << kFinale << ' ' << (m_finaleSeen ? 1 : 0)
             << '\n';
    if (m_expedition && m_cars > 1)
        text << kCars << ' ' << m_cars << '\n';
    if (m_expedition)
        text << m_works.save();
    if (m_expedition && m_taught >= 0)
        text << kTaught << ' ' << m_taught << '\n';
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

bool JourneyGame::isExpedition(const std::string &text)
{
    return text.rfind(kFormat, 0) == 0 &&
           text.find(std::string("\n") + kExpedition + ' ') != std::string::npos;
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
        // (nothing of this journey is left in the other)
        for (Beacon &beacon : m_beacons)
            beacon.full = beacon.since = 0.0f;
        for (Find &find : m_finds)
            find.since = -1.0f;
        for (SeaLamp &lamp : m_seaLamps)
            lamp.since = -1.0f;
        m_newFind = -1;
        m_newIsle = 0;
        m_body = Body();
        stand();
        m_light = 0.0f;
        m_steam = 1.0f;
        m_undo.clear();
        m_redo.clear();
        if (m_expedition)
        {
            m_era.begin(RegionEra::Reclaimed);
            setExpedition(std::move(m_stations), std::move(m_crossings));
            if (m_findWorks)
            {
                m_works.begin();
                m_points = m_findWorks(m_net);
                // (its train may stand on any of them, and is as long as it says)
                bool known = false;
                std::istringstream all(text);
                for (std::string each; std::getline(all, each);)
                    if (each.rfind("works", 0) == 0 || each.rfind("coupled", 0) == 0 ||
                        each.rfind("waits", 0) == 0 || each.rfind("points", 0) == 0 ||
                        each.rfind("openall", 0) == 0)
                        known = m_works.read(each) || known;
                if (!known)
                    pastWorks(text);
            }
        }
        m_cars = 1;
        m_taught = -1;
        const RailNetwork::Edge *edge = m_startsOver ? nullptr : m_net.edgeAt(source, u);
        if (edge)
        {
            m_route = RailRoute();
            tellRoute();
            const RailNetwork::Rails &curve = *edge->rails;
            std::istringstream each(told);
            while (std::getline(each, line))
                m_route.tell(line);
            m_route.start(m_net, edge->id, on,
                          curve.distanceAt(u - curve.shift) - curve.distanceAt(edge->from),
                          this->train());
        }
        m_seconds = (std::max)(0.0f, seconds);
        m_begun = begun && !m_startsOver;
        survey(false);
        m_route.follow(m_net);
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
        if (what == kBody)
        {
            Body body;
            int state = 0;
            words >> state >> body.feet.x >> body.feet.y >> body.feet.z >> body.heading >>
                body.pitch;
            const auto within = [](float v) { return fabsf(v) <= RailNetwork::kEast + 100.0f; };
            // (off the map, or no number at all: on the train)
            if (words && state > Body::Riding && state <= Body::Gliding && within(body.feet.x) &&
                within(body.feet.y) && within(body.feet.z) && fabsf(body.heading) < 100.0f &&
                fabsf(body.pitch) < 2.0f)
            {
                body.state = static_cast<Body::State>(state);
                m_body = body;
            }
        }
        else if (what == "isles")
        {
            unsigned int visited = 0;
            if (words >> visited)
                m_visited = visited;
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
                    find.since = kLongAgo;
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
        else if (m_expedition && what == "era")
            m_era.load(line);
        else if (m_expedition && what == kFinale)
        {
            int seen = 0;
            m_finaleSeen = (words >> seen) && seen != 0;
        }
        else if (m_expedition && what == kCars)
        {
            int cars = 0;
            if (words >> cars)
                m_cars = (std::min)(1 + Expedition::TRAVELERS, (std::max)(1, cars));
        }
        else if (m_expedition && what == kTaught)
        {
            int steps = 0;
            if (words >> steps)
                m_taught = (std::max)(0, steps);
        }
        else if (m_expedition && !m_works.read(line))
            m_progress.read(line);
    }
    if (m_expedition)
    {
        survey(false); // (which crossings are whole the rails say)
        m_awake = stationsAwake();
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
        return m_net.anchor(railsEnd())->old && !m_expedition ? Step::Turn : Step::Lay;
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
    const Pnt3f at = m_route.place(distance() - kMiddle).at;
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
    // the place found last
    const Find *last = nullptr;
    for (const Find &find : m_finds)
        if (find.since >= 0.0f && find.since < 4.0f && (!last || find.since < last->since))
            last = &find;
    if (last)
    {
        circle(3, last->at.x, last->at.z, 95.0f * smooth(0.0f, 2.5f, last->since), 24.0f);
        rim(3, 1.0f, 0.80f, 0.42f, 0.45f * (1.0f - smooth(1.6f, 4.0f, last->since)));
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
    if (m_expedition)
        return m_progress.watch.hour();
    float past = 0.0f;
    for (const Beacon &beacon : m_beacons)
        past += smooth(1.0f, 22.0f, beacon.since) / static_cast<float>(m_beacons.size());
    return 5.55f + (m_beacons.size() > 1 ? 3.0f * powf(past, 0.7f) : 1.45f * past);
}
