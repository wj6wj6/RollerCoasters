/************************************************************************
     File:        DroneBuilder.cpp

     Comment:     See DroneBuilder.h.

*************************************************************************/

#include "DroneBuilder.h"

#include <math.h>

#include <algorithm>
#include <set>

namespace
{
constexpr float kTick = 1.0f / 120.0f; // the longest step, seconds
constexpr float kEager = 7.0f;         // how soon it flies as fast as it is told to
constexpr float kCloses = 2.6f;        // of the way left to the edge, a second at most
constexpr float kFetched = 90.0f;      // units a second, back into the signal
constexpr float kStroke = 8.0f;        // of the outline, long
constexpr float kRunUp = 70.0f;        // the train's, to an anchor
constexpr float kStops = 60.0f;        // its brakes (JourneyGame's take 78)
constexpr float kPatience = 25.0f;     // seconds

float eased(float seconds, float rate)
{
    return 1.0f - expf(-rate * seconds);
}

// The anchors with a way to the main line that have rails.
std::set<int> reachable(const RailNetwork &net)
{
    std::set<int> railed, all;
    for (const RailNetwork::Edge &edge : net.edges())
        railed.insert({edge.a, edge.b});
    const std::vector<bool> connected = net.connected();
    for (size_t i = 0; i < connected.size(); ++i)
        if (connected[i] && railed.count(net.anchors()[i].id) != 0)
            all.insert(net.anchors()[i].id);
    return all;
}
} // namespace

//************************************************************************
//
// * The signal
//========================================================================
float DroneBuilder::radiusAfter(int upgrades)
{
    const int done = (std::min)(kUpgrades, (std::max)(0, upgrades));
    return kRadius + (kWidest - kRadius) * static_cast<float>(done) / kUpgrades;
}

void DroneBuilder::setRadius(float radius, float widest)
{
    m_radius = (std::min)(widest, (std::max)(kRadius, radius));
}

void DroneBuilder::survey(const RailNetwork &net)
{
    if (m_surveyed == net.version())
        return;
    m_surveyed = net.version();
    m_anchors.clear();
    for (const int id : reachable(net))
        m_anchors.push_back(net.anchor(id)->at);
}

DroneBuilder::Circle DroneBuilder::circle(size_t which) const
{
    return {which == 0 ? m_body : m_anchors[which - 1], m_radius};
}

size_t DroneBuilder::nearest(float x, float z) const
{
    size_t best = 0;
    float least = hypotf(x - m_body.x, z - m_body.z);
    for (size_t i = 0; i < m_anchors.size(); ++i)
        if (const float off = hypotf(x - m_anchors[i].x, z - m_anchors[i].z); off < least)
        {
            least = off;
            best = i + 1;
        }
    return best;
}

float DroneBuilder::margin(float x, float z) const
{
    const Pnt3f at = circle(nearest(x, z)).at;
    return m_radius - hypotf(x - at.x, z - at.z);
}

// As high over the highest place whose circle one is in as that is wide.
float DroneBuilder::ceiling(float x, float z) const
{
    float highest = circle(nearest(x, z)).at.y;
    for (size_t i = 0; i < circles(); ++i)
        if (const Pnt3f at = circle(i).at; hypotf(x - at.x, z - at.z) < m_radius)
            highest = (std::max)(highest, at.y);
    return highest + m_radius;
}

float DroneBuilder::atEdge() const
{
    const float left = (std::min)(margin(m_at.x, m_at.z), ceiling(m_at.x, m_at.z) - m_at.y);
    return (std::min)(1.0f, (std::max)(0.0f, 1.0f - left / (2.0f * kSoft)));
}

std::vector<DroneBuilder::Stroke> DroneBuilder::outline(const Pnt3f &round, float within) const
{
    std::vector<Pnt3f> near;
    for (size_t i = 0; i < circles(); ++i)
        if (const Pnt3f at = circle(i).at;
            hypotf(at.x - round.x, at.z - round.z) < within + 2.0f * m_radius)
            near.push_back(at);
    std::vector<Stroke> all;
    const int steps = static_cast<int>(ceilf(6.2831853f * m_radius / kStroke));
    for (size_t i = 0; i < near.size(); ++i)
    {
        const auto on = [&](int step) {
            const float a = 6.2831853f * static_cast<float>(step) / static_cast<float>(steps);
            return Pnt3f(near[i].x + m_radius * cosf(a), 0.0f, near[i].z + m_radius * sinf(a));
        };
        for (int step = 0; step < steps; ++step)
        {
            const Stroke stroke{on(step), on(step + 1)};
            const float x = 0.5f * (stroke.a.x + stroke.b.x), z = 0.5f * (stroke.a.z + stroke.b.z);
            if (hypotf(x - round.x, z - round.z) > within)
                continue;
            // (inside another circle there is no edge; of two at the same place
            // the first one's counts)
            const bool inside = [&] {
                for (size_t k = 0; k < near.size(); ++k)
                {
                    const float off = hypotf(x - near[k].x, z - near[k].z);
                    if (k != i && (off < m_radius - 0.2f || (k < i && off < m_radius + 0.2f)))
                        return true;
                }
                return false;
            }();
            if (!inside)
                all.push_back(stroke);
        }
    }
    return all;
}

//************************************************************************
//
// * Flying
//========================================================================
void DroneBuilder::launch(const Pnt3f &from)
{
    m_out = true;
    m_at = from;
    m_velocity = Pnt3f(0.0f, 0.0f, 0.0f);
}

void DroneBuilder::advance(float seconds, const Input &input,
                           const std::function<float(float x, float z)> &ground)
{
    if (!m_out || !(seconds > 0.0f))
        return;
    const int steps = (std::max)(1, static_cast<int>(ceilf(seconds / kTick)));
    for (int i = 0; i < steps; ++i)
        tick(seconds / static_cast<float>(steps), input, ground);
}

void DroneBuilder::tick(float dt, const Input &input,
                        const std::function<float(float, float)> &ground)
{
    const float c = cosf(input.heading), s = sinf(input.heading);
    Pnt3f way(c * input.ahead - s * input.aside, input.up, s * input.ahead + c * input.aside);
    if (const float size = sqrtf(way.x * way.x + way.y * way.y + way.z * way.z); size > 1.0f)
        way = way * (1.0f / size);
    const float pace = kSpeed * (input.fast ? kFaster : 1.0f), grip = eased(dt, kEager);
    m_velocity.x += (way.x * pace - m_velocity.x) * grip;
    m_velocity.y += (way.y * pace - m_velocity.y) * grip;
    m_velocity.z += (way.z * pace - m_velocity.z) * grip;

    // Near the edge only what leads out gets less, the less room is left: along
    // it and back it flies as ever. Where another circle goes on there is no
    // edge.
    const float left = margin(m_at.x, m_at.z);
    const Pnt3f middle = circle(nearest(m_at.x, m_at.z)).at;
    const float off = hypotf(m_at.x - middle.x, m_at.z - middle.z);
    const float nx = (m_at.x - middle.x) / (std::max)(0.01f, off);
    const float nz = (m_at.z - middle.z) / (std::max)(0.01f, off);
    const float out = m_velocity.x * nx + m_velocity.z * nz;
    const float most = kCloses * (std::max)(0.0f, left);
    if (const float sees = (std::max)(kSoft, left);
        out > most && margin(m_at.x + nx * sees, m_at.z + nz * sees) < left)
    {
        m_velocity.x -= nx * (out - most);
        m_velocity.z -= nz * (out - most);
    }
    const float over = ceiling(m_at.x, m_at.z) - m_at.y;
    m_velocity.y = (std::min)(m_velocity.y, kCloses * (std::max)(0.0f, over));
    const float low = ground ? (std::max)(ground(m_at.x, m_at.z), 0.0f) + kLow : kLow;
    m_velocity.y = (std::max)(m_velocity.y, -2.0f * kCloses * (std::max)(0.0f, m_at.y - low));

    m_at.x += m_velocity.x * dt;
    m_at.y += m_velocity.y * dt;
    m_at.z += m_velocity.z * dt;

    // Outside after all (the rails there are gone, the body has moved, a hill
    // is in the way): fetched back, but not at once.
    if (const float gone = -margin(m_at.x, m_at.z); gone > 0.0f)
    {
        const Pnt3f to = circle(nearest(m_at.x, m_at.z)).at;
        const float away = (std::max)(0.01f, hypotf(m_at.x - to.x, m_at.z - to.z));
        const float back = (std::min)(gone, (std::min)(kFetched, 2.0f + 3.0f * gone) * dt);
        m_at.x -= (m_at.x - to.x) / away * back;
        m_at.z -= (m_at.z - to.z) / away * back;
    }
    if (const float gone = m_at.y - ceiling(m_at.x, m_at.z); gone > 0.0f)
        m_at.y -= (std::min)(gone, (std::min)(kFetched, 2.0f + 3.0f * gone) * dt);
    if (const float under = low - m_at.y; under > 0.0f)
        m_at.y += under * eased(dt, 8.0f);
}

//************************************************************************
//
// * Rails
//========================================================================
DroneBuilder::Grade DroneBuilder::gradeOf(float slope)
{
    slope = fabsf(slope);
    return slope > RailNetwork::kSteepest ? Grade::Red
           : slope > RailNetwork::kSlope  ? Grade::Amber
                                          : Grade::Green;
}

DroneBuilder::Grade DroneBuilder::gradeOf(const RailNetwork::Plan &plan)
{
    return plan.ok() ? gradeOf(plan.steepest) : Grade::Red;
}

std::vector<DroneBuilder::Grade> DroneBuilder::grades(const RailNetwork::Plan &plan)
{
    std::vector<Grade> all;
    for (size_t i = 1; i < plan.middle.size(); ++i)
    {
        const Pnt3f &a = plan.middle[i - 1], &b = plan.middle[i];
        const float flat = (std::max)(0.01f, hypotf(b.x - a.x, b.z - a.z));
        // (what can be laid is nowhere red)
        const Grade grade = gradeOf((b.y - a.y) / flat);
        all.push_back(!plan.ok() ? Grade::Red : grade == Grade::Red ? Grade::Amber : grade);
    }
    return all;
}

const char *DroneBuilder::refuses(const RailNetwork::Plan &plan, Pnt3f *where) const
{
    const auto cannot = [where](const Pnt3f &at, const char *why) {
        if (where)
            *where = at;
        return why;
    };
    if (plan.why)
        return cannot(plan.trouble, plan.why);
    if (plan.points.empty())
        return nullptr;
    // (not through a gap between two circles either)
    for (const Pnt3f &at : plan.middle)
        if (!reaches(at))
            return cannot(at, "Out of the drone's signal: lay it in shorter pieces");
    return reaches(plan.at)
               ? nullptr
               : cannot(plan.at, "Out of the drone's signal: lay it in shorter pieces");
}

//************************************************************************
//
// * What was laid and came back
//========================================================================
void RailLedger::start(float laid)
{
    *this = RailLedger();
    m_laid = m_spent = laid;
}

void RailLedger::book(float laid)
{
    (laid > m_laid ? m_spent : m_returned) += fabsf(laid - m_laid);
    m_laid = laid;
}

void RailLedger::changed(float laid)
{
    constexpr int kMost = 100; // (as many as JourneyGame remembers)
    book(laid);
    m_done = (std::min)(kMost, m_done + 1);
    m_undone = 0;
}

void RailLedger::undone(float laid)
{
    book(laid);
    m_done = (std::max)(0, m_done - 1);
    ++m_undone;
}

void RailLedger::redone(float laid)
{
    book(laid);
    ++m_done;
    m_undone = (std::max)(0, m_undone - 1);
}

//************************************************************************
//
// * The train, when it is called
//========================================================================
TrainCall::Stop TrainCall::nearestRails(const RailNetwork &net, const Pnt3f &at, float within,
                                        bool reached, const May &may)
{
    Stop best;
    best.away = within;
    std::set<int> there; // (worked out only when some rails are near)
    for (const RailNetwork::Edge &edge : net.edges())
    {
        const RailNetwork::Rails &rails = *edge.rails;
        if (at.x < rails.low[0] - within || at.x > rails.high[0] + within ||
            at.z < rails.low[1] - within || at.z > rails.high[1] + within)
            continue;
        const float start = rails.distanceAt(edge.from);
        for (const RailNetwork::Rails::Sample &sample : rails.samples)
        {
            if (sample.u < edge.from || sample.u > edge.to)
                continue;
            const float dx = sample.at.x - at.x, dy = sample.at.y - at.y, dz = sample.at.z - at.z;
            const float away = sqrtf(dx * dx + dy * dy + dz * dz);
            if (away >= best.away)
                continue;
            if (may && !may(edge.id, sample.distance - start))
                continue;
            if (reached && there.empty())
                there = reachable(net);
            if (reached && there.count(edge.a) == 0)
                break;
            best.edge = edge.id;
            best.away = away;
            best.distance = sample.distance - start;
        }
    }
    if (!best.none())
        best.place = net.edge(best.edge)->along(best.distance);
    return best;
}

int TrainCall::nearestAnchor(const RailNetwork &net, const Pnt3f &at, const May &may)
{
    int best = -1;
    float least = 1.0e9f;
    const auto open = [&](int id) {
        for (const RailNetwork::Port &port : net.ports(id))
            if (may(port.edge, port.atB ? net.edge(port.edge)->length() : 0.0f))
                return true;
        return false;
    };
    for (const int id : reachable(net))
    {
        if (may && !open(id))
            continue;
        const Pnt3f &there = net.anchor(id)->at;
        const float dx = there.x - at.x, dy = there.y - at.y, dz = there.z - at.z;
        if (const float away = sqrtf(dx * dx + dy * dy + dz * dz); away < least)
        {
            least = away;
            best = id;
        }
    }
    return best;
}

bool TrainCall::put(JourneyGame &game, const Stop &stop, const Pnt3f &faces)
{
    const RailNetwork::Edge *const edge = game.net().edge(stop.edge);
    if (!edge)
        return false;
    // (a little inside it, so that it is this edge and not the next)
    const float length = edge->length(), inside = (std::min)(1.0f, 0.25f * length);
    const float at = (std::min)(length - inside, (std::max)(inside, stop.distance));
    const Pnt3f on = edge->along(at).forward;
    const bool forward = on.x * faces.x + on.z * faces.z >= 0.0f;
    return game.place(stop.edge, at, forward);
}

bool TrainCall::start(JourneyGame &game, int anchor)
{
    m_anchor = -1;
    if (game.manned()) // (it goes as they drive it)
        return false;
    // on the longest of its rails, towards it
    const RailNetwork::Edge *best = nullptr;
    bool toB = false;
    const May may = game.trainReach();
    const auto before = [](const RailNetwork::Edge &edge, bool atB) {
        const float back = (std::min)(kRunUp, edge.length() - 1.0f);
        return atB ? edge.length() - back : back;
    };
    for (const RailNetwork::Port &port : game.net().ports(anchor))
        if (const RailNetwork::Edge *const edge = game.net().edge(port.edge);
            (!best || edge->length() > best->length()) &&
            (!may || (may(port.edge, port.atB ? edge->length() : 0.0f) &&
                      may(port.edge, before(*edge, port.atB)))))
        {
            best = edge;
            toB = port.atB;
        }
    if (!best || reachable(game.net()).count(anchor) == 0)
        return false;
    Stop from;
    from.edge = best->id;
    from.distance = before(*best, toB);
    const Pnt3f way = best->along(from.distance).forward;
    if (!put(game, from, toB ? way : way * -1.0f))
        return false;
    game.rollIn();
    m_anchor = anchor;
    m_seconds = 0.0f;
    return true;
}

bool TrainCall::advance(JourneyGame &game, float seconds)
{
    if (m_anchor < 0)
        return false;
    m_seconds += seconds;
    const float front = game.distance(), at = game.route().find(m_anchor, front - 0.5f);
    const float speed = game.speed(), left = at - front;
    if (at < 0.0f || m_seconds > kPatience || speed * speed / (2.0f * kStops) + 1.0f >= left)
        game.brake();
    if (!game.standing())
        return false;
    m_anchor = -1;
    return true;
}
