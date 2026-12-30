/************************************************************************
     File:        JourneyBuild.cpp

     Comment:     Light the Archipelago's building: JourneyPlay's part that
                  lays and takes away rails, shows how they would go, and lets
                  the islands make way for them. See JourneyPlay.h.

*************************************************************************/

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "JourneyMap.h"
#include "JourneyPlay.h"
#include "JourneySound.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "VulkanGame.h"

namespace
{
constexpr float kSight = 700.0f;  // how far the crosshair reaches
constexpr float kAnchors = 0.07f; // how far beside it an anchor may be, as a slope
constexpr float kRails = 0.05f;   // (0.07: 5 % of the picture's height), and rails
constexpr float kRaise = 5.0f, kHighest = 80.0f;
constexpr float kHand = 90.0f; // how far off one on foot sets an anchor
constexpr float kNear = 900.0f, kKept = 1050.0f;

bool beside(const RailNetwork::Rails &a, const RailNetwork::Rails &b)
{
    constexpr float kRoom = 10.0f;
    for (int k = 0; k < 2; ++k)
        if (a.low[k] > b.high[k] + kRoom || b.low[k] > a.high[k] + kRoom)
            return false;
    return true;
}

float awayFrom(const RailNetwork::Rails &rails, const Pnt3f &p)
{
    const float x = (std::max)({0.0f, rails.low[0] - p.x, p.x - rails.high[0]});
    const float z = (std::max)({0.0f, rails.low[1] - p.z, p.z - rails.high[1]});
    return hypotf(x, z);
}

// Where `other` runs well below `path`: there no post of its may stand.
void below(const std::vector<float> &path, const RailNetwork::Rails &other, std::vector<float> &out)
{
    const std::vector<float> all = other.path();
    for (size_t i = 0; i + 2 < all.size(); i += 3)
        for (size_t k = 0; k + 2 < path.size(); k += 3)
            if (path[k + 1] - all[i + 1] > 5.0f && fabsf(path[k] - all[i]) < 8.0f &&
                fabsf(path[k + 2] - all[i + 2]) < 8.0f)
            {
                out.insert(out.end(), {all[i], all[i + 1], all[i + 2]});
                break;
            }
}

constexpr float kWarm[3] = {1.0f, 0.74f, 0.34f}, kCold[3] = {0.55f, 0.68f, 0.82f};
} // namespace

//************************************************************************
//
// * What rails do to the land
//========================================================================
void JourneyPlay::standOn(size_t which)
{
    VulkanScene *const world = scene();
    Stood &stood = m_stood[which];
    const std::vector<float> path = stood.rails->path();
    std::vector<float> others;
    for (const Stood &other : m_stood)
        if (other.rails != stood.rails && beside(*other.rails, *stood.rails))
            below(path, *other.rails, others);
    stood.trestles = BlockMesh::PackedChunk();
    world->archipelago()->supports(path, stood.trestles, others);
    if (stood.slot >= 0)
        world->setExtraPiece(stood.slot, stood.trestles);
}

// The rails that are gone and those that are new. Two of them may have needed
// the same room: what one gives back the other takes again.
void JourneyPlay::standRails()
{
    VulkanScene *const world = scene();
    Archipelago *const isles = world ? world->archipelago() : nullptr;
    if (!isles || !m_begun)
        return;
    // (the old railway has its own bridges and tunnels)
    std::vector<std::shared_ptr<const RailNetwork::Rails>> all = m_game.net().rails();
    all.erase(std::remove_if(all.begin(), all.end(), [](const auto &rails) { return rails->old; }),
              all.end());
    std::vector<std::shared_ptr<const RailNetwork::Rails>> other;
    for (size_t i = m_stood.size(); i-- > 0;)
    {
        Stood &stood = m_stood[i];
        if (std::any_of(all.begin(), all.end(),
                        [&stood](const auto &rails) { return rails->id == stood.rails->id; }))
            continue;
        for (size_t k = stood.cleared.size(); k-- > 0;)
            isles->restore(stood.cleared[k]);
        if (stood.slot >= 0)
            world->setExtraPiece(stood.slot, BlockMesh::PackedChunk());
        other.push_back(stood.rails);
        m_stood.erase(m_stood.begin() + static_cast<std::ptrdiff_t>(i));
    }
    if (!other.empty())
        for (Stood &stood : m_stood)
            if (std::any_of(other.begin(), other.end(),
                            [&stood](const auto &gone) { return beside(*gone, *stood.rails); }))
                if (const int again = isles->carve(stood.rails->path()); again >= 0)
                    stood.cleared.push_back(again);
    const size_t before = m_stood.size();
    for (const std::shared_ptr<const RailNetwork::Rails> &rails : all)
        if (std::none_of(m_stood.begin(), m_stood.end(),
                         [&rails](const Stood &stood) { return stood.rails->id == rails->id; }))
        {
            Stood stood;
            stood.rails = rails;
            if (const int cut = isles->carve(rails->path()); cut >= 0)
                stood.cleared.push_back(cut);
            m_stood.push_back(std::move(stood));
            other.push_back(rails);
        }
    for (size_t i = 0; i < m_stood.size(); ++i)
    {
        std::vector<float> under;
        if (i < before)
            for (const auto &rails : other)
                if (beside(*rails, *m_stood[i].rails))
                    below(m_stood[i].rails->path(), *rails, under);
        if (i >= before || !under.empty())
            standOn(i);
    }
    showTrestles(before == 0);
}

void JourneyPlay::clearLand()
{
    VulkanScene *const world = scene();
    for (size_t i = m_stood.size(); i-- > 0 && world && world->archipelago();)
    {
        for (size_t k = m_stood[i].cleared.size(); k-- > 0;)
            world->archipelago()->restore(m_stood[i].cleared[k]);
        if (m_stood[i].slot >= 0)
            world->setExtraPiece(m_stood[i].slot, BlockMesh::PackedChunk());
    }
    m_stood.clear();
}

void JourneyPlay::railsChanged()
{
    standRails();
    showRails(true);
    m_plan = RailNetwork::Plan();
    m_aimed = -1;
    if (!m_game.net().there(m_from))
        m_from = RailNetwork::Spot();
    m_over = RailNetwork::Spot();
    m_tw.damageMe();
}

// Of a net many islands wide only what is near is worth drawing; and one more
// of it at a time as the train goes on, so that no frame has much to do.
void JourneyPlay::showRails(bool other)
{
    constexpr float kClose = 300.0f, kShown = 800.0f, kGone = 950.0f;
    const std::vector<std::shared_ptr<const RailNetwork::Rails>> all = m_game.net().rails();
    const Pnt3f train = m_game.front().at;
    const auto held = [this](int id) {
        return std::find(m_near.begin(), m_near.end(), id) != m_near.end();
    };
    std::vector<int> now;
    // (the span that is turned away has rails of its own)
    int turned = -1;
    if (const RailNetwork::Edge *const edge = m_game.net().edge(m_game.spanEdge()))
        turned = edge->rails->id;
    int next = -1;
    float nearest = kShown;
    const bool everything = other || m_near.empty();
    for (const auto &rails : all)
    {
        if (rails->id == turned)
            continue;
        const float there = (std::min)(awayFrom(*rails, train), awayFrom(*rails, m_eye));
        if (held(rails->id) ? there < kGone : everything && there < kShown)
            now.push_back(rails->id);
        else if (!held(rails->id) && there < nearest)
        {
            next = rails->id;
            nearest = there;
        }
    }
    if (next >= 0)
        now.push_back(next);
    if (now == m_near)
        return;
    m_near.swap(now);
    m_shown.open = true;
    m_shown.points.clear();
    m_shown.sidings.clear();
    for (const auto &rails : all)
        if (held(rails->id))
            m_shown.sidings.emplace_back(rails->points.begin(), rails->points.end());
    ++m_rails;
    // (gone to somewhere else at once: the rest of what is there, too)
    if (!everything && next >= 0 && nearest < kClose)
        showRails(false);
}

void JourneyPlay::showTrestles(bool all)
{
    VulkanScene *const world = scene();
    if (!world)
        return;
    const Pnt3f train = m_game.front().at;
    const auto there = [&](const Stood &stood) {
        return (std::min)(awayFrom(*stood.rails, train), awayFrom(*stood.rails, m_eye));
    };
    // (those far away first: they make room)
    for (Stood &stood : m_stood)
        if (stood.slot >= 0 && there(stood) > kKept)
        {
            world->setExtraPiece(stood.slot, BlockMesh::PackedChunk());
            stood.slot = -1;
        }
    for (Stood &stood : m_stood)
        if (stood.slot < 0 && there(stood) < kNear &&
            !(stood.trestles.solid.memory.empty() && stood.trestles.plant.memory.empty()))
        {
            std::vector<bool> taken(static_cast<size_t>(VulkanScene::kExtraPieces), false);
            for (const Stood &other : m_stood)
                if (other.slot >= 0)
                    taken[static_cast<size_t>(other.slot)] = true;
            const auto free = std::find(taken.begin(), taken.end(), false);
            if (free == taken.end())
                return;
            stood.slot = static_cast<int>(free - taken.begin());
            world->setExtraPiece(stood.slot, stood.trestles);
            if (!all)
                return; // (one more at a time)
        }
}

//************************************************************************
//
// * Where it points
//========================================================================
// The first block or the sea along the crosshair; negative: only sky.
float JourneyPlay::sight(Pnt3f &at) const
{
    VulkanScene *const world = scene();
    const Archipelago *const isles = world ? world->archipelago() : nullptr;
    for (float t = 6.0f; t < kSight; t += t < 120.0f ? 0.6f : 1.8f)
    {
        at = Pnt3f(m_eye.x + m_forward.x * t, m_eye.y + m_forward.y * t, m_eye.z + m_forward.z * t);
        if (at.y < 0.0f || (isles && isles->solidAt(at.x, at.y, at.z)))
            return t;
    }
    return -1.0f;
}

// Where rails would end that are pointed at `seen`: right at the crosshair, as
// low as rails lie there or in the side of a hill, and straight up from there
// as high as the wheel says: it never moves them sideways.
Pnt3f JourneyPlay::railsAt(const Pnt3f &seen) const
{
    const RailNetwork &net = m_game.net();
    if (m_eye.y > net.rest(m_eye.x, m_eye.z) + 2.0f)
        for (float t = 4.0f; t < kSight; t += 0.6f)
        {
            const Pnt3f at(m_eye.x + m_forward.x * t, m_eye.y + m_forward.y * t,
                           m_eye.z + m_forward.z * t);
            if (at.y > net.rest(at.x, at.z))
                continue;
            // (over water always alike)
            const bool sea = fabsf(at.y - RailNetwork::kSea) < 0.7f;
            return Pnt3f(at.x, (sea ? RailNetwork::kSea : at.y) + m_raise, at.z);
        }
    // from below: over what it points at
    return Pnt3f(
        seen.x,
        (std::min)(net.rest(seen.x, seen.z), (std::max)(0.0f, seen.y) + RailNetwork::kSea) +
            m_raise,
        seen.z);
}

// The anchor or the rails at the crosshair, or not far beside it: nobody has
// to hit a small lamp.
RailNetwork::Spot JourneyPlay::pointedAt(float seen) const
{
    const RailNetwork &net = m_game.net();
    const float furthest = seen < 0.0f ? kSight : seen + 15.0f;
    // how far beside the crosshair, as a slope; what is near may be further
    const auto off = [&](const Pnt3f &p, float &there) {
        const float dx = p.x - m_eye.x, dy = p.y - m_eye.y, dz = p.z - m_eye.z;
        there = dx * m_forward.x + dy * m_forward.y + dz * m_forward.z;
        if (there < 4.0f || there > furthest)
            return 1.0e9f;
        const float all = dx * dx + dy * dy + dz * dz;
        return sqrtf((std::max)(0.0f, all - there * there)) / there;
    };
    RailNetwork::Spot spot;
    float best = 1.0e9f, there = 0.0f;
    for (const RailNetwork::Anchor &anchor : net.anchors())
    {
        const float beside = off(anchor.at, there);
        if (beside < (std::max)(kAnchors, 4.0f / there) && beside < best)
        {
            best = beside;
            spot = RailNetwork::Spot();
            spot.anchor = anchor.id;
        }
    }
    if (!spot.none())
        return spot;
    for (const RailNetwork::Edge &edge : net.edges())
    {
        const RailNetwork::Rails &rails = *edge.rails;
        if (awayFrom(rails, m_eye) > kSight)
            continue;
        const float start = rails.distanceAt(edge.from);
        for (const RailNetwork::Rails::Sample &sample : rails.samples)
        {
            if (sample.u < edge.from || sample.u > edge.to)
                continue;
            const float beside = off(sample.at, there);
            if (beside < (std::max)(kRails, 2.5f / there) && beside < best)
            {
                best = beside;
                spot = net.spotOn(edge, sample.distance - start);
            }
        }
    }
    return spot;
}

// Only for who has asked to build (the drone, or F held): whoever rides, walks or
// looks round sees no rails that are not there.
void JourneyPlay::aim()
{
    if (!chooses())
    {
        m_points = false;
        m_over = RailNetwork::Spot();
        m_plan = RailNetwork::Plan();
        m_aimed = -1;
        return;
    }
    const RailNetwork &net = m_game.net();
    Pnt3f at;
    float seen = sight(at);
    const RailNetwork::Spot from = m_from;
    m_points = seen >= 0.0f;
    if (m_mode == Mode::Foot && (!m_points || seen > kHand))
    {
        // (nothing within reach: a few steps ahead)
        const Pnt3f &feet = m_player.feet();
        const Pnt3f ahead(feet.x + 9.0f * cosf(m_gaze), feet.y, feet.z + 9.0f * sinf(m_gaze));
        at = Pnt3f(
            ahead.x,
            (std::min)(net.rest(ahead.x, ahead.z), (std::max)(0.0f, feet.y) + RailNetwork::kSea) +
                m_raise,
            ahead.z);
        m_points = true;
        seen = kHand;
    }
    else if (m_points)
        at = railsAt(at);
    const RailNetwork::Spot over = pointedAt(seen);
    if (from.none())
    {
        // an anchor by itself: tried on a copy, so that it is known before the click
        const bool same = m_aimed == net.version() && at.x == m_target.x && at.y == m_target.y &&
                          at.z == m_target.z;
        if (!same)
            m_unfit = m_game.expedition() && m_game.anchorsUsed() >= m_game.abilities().anchors
                          ? "No anchors left: take some away elsewhere"
                      : m_mode == Mode::Drone && !m_drone.reaches(at) ? "Out of the drone's signal"
                      : RailNetwork(net).addFlag(at) < 0 ? "No room for an anchor there"
                                                         : nullptr;
        m_aimed = net.version();
        m_target = at;
        m_over = over;
        m_plan = RailNetwork::Plan();
        return;
    }
    const float moved =
        fabsf(at.x - m_target.x) + fabsf(at.y - m_target.y) + fabsf(at.z - m_target.z);
    if (m_aimed == net.version() && over == m_over && m_plan.from == from &&
        (!over.none() || (moved < 0.25f && m_points)))
        return;
    m_target = at;
    m_over = over;
    m_aimed = net.version();
    if (!over.none())
        m_plan = net.plan(from, over);
    else if (m_points)
        m_plan = net.plan(from, at);
    else
        m_plan = RailNetwork::Plan();
    judge();
}

// What the rails allow, and the blueprints and the drone's signal do not.
void JourneyPlay::judge()
{
    if (!m_plan.ok())
        return;
    m_plan = m_game.allowed(m_plan);
    if (Pnt3f where; m_mode == Mode::Drone && m_plan.ok())
        if (const char *const why = m_drone.refuses(m_plan, &where))
        {
            m_plan.why = why;
            m_plan.trouble = where;
        }
}

//************************************************************************
//
// * The mouse's buttons
//========================================================================
void JourneyPlay::raise(int steps)
{
    m_raise = (std::min)(kHighest, (std::max)(0.0f, m_raise + kRaise * static_cast<float>(steps)));
    m_aimed = -1;
}

void JourneyPlay::pick()
{
    if (!chooses() || m_over.none())
        return;
    m_from = m_over;
    m_aimed = -1;
    JourneySound::ring(JourneySound::Bell::Points);
}

void JourneyPlay::build()
{
    if (!m_from.none())
    {
        lay();
        return;
    }
    if (!m_over.none())
    {
        pick();
        return;
    }
    if (!m_points)
        return;
    // one by itself, to be joined later
    const int flag = m_unfit ? -1 : m_game.flag(m_target);
    if (flag < 0)
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        m_hud.say(m_unfit ? m_unfit : "No room for an anchor there");
        return;
    }
    m_ledger.changed(m_game.laidLength());
    railsChanged();
    m_from = RailNetwork::Spot();
    m_from.anchor = flag;
    JourneySound::ring(JourneySound::Bell::Laid);
}

void JourneyPlay::extendFromCab(bool pressed)
{
    // A quick click always buys just one piece, even if it ends close by.
    if (!pressed && m_time < m_nextRail)
        return;
    if (pressed)
        m_nextRail = m_time + 0.25f;
    const float ahead = m_game.route().length() - m_game.distance();
    if (m_game.railsEnd() < 0 || ahead > (pressed ? 330.0f : 135.0f))
    {
        if (pressed)
            m_hud.say("Hold [Left click] to build at the next gap", 2.0f);
        return;
    }
    m_plan = m_game.cabPlan(m_heading + m_turn, fabsf(m_turn) < 0.70f);
    if (!m_plan.ok())
    {
        m_hud.say(m_plan.why ? m_plan.why : "Cannot build here.  [Tab] Drone");
        m_laying = false;
        return;
    }
    if (!pressed)
        m_nextRail = m_time + 0.15f;
    const int before = m_byHand;
    lay();
    if (m_byHand == before)
        m_laying = false;
}

void JourneyPlay::lay()
{
    const bool room = static_cast<int>(m_stood.size()) + m_plan.spans < 2000;
    if (!m_plan.ok() || !room)
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        if (!room) // (what else is wrong stands at the crosshair)
            m_hud.say("That is all the rails there are");
        return;
    }
    const RailNetwork::Plan plan = m_plan;
    const bool joins = !plan.to.none();
    const bool driving = m_mode == Mode::Ride;
    const int end = driving ? m_game.layFromCab(plan) : m_game.lay(plan);
    if (end < 0)
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        m_aimed = -1;
        return;
    }
    if (!driving)
        m_game.stand();
    if (m_call.coming())
        m_hud.say("The train waits.  Hold [R]: it comes on", 4.0f);
    m_call.stop();
    m_ledger.changed(m_game.laidLength());
    railsChanged();
    // on from there; but where it has joined others it is done
    m_from = RailNetwork::Spot();
    if (!driving && !joins)
        m_from.anchor = end;
    ++m_byHand;
    JourneySound::ring(joins ? JourneySound::Bell::Joined : JourneySound::Bell::Laid);
    if (joins)
    {
        m_spark = plan.middle; // a light runs over it
        m_sparked = 0.0f;
        m_hud.say(m_game.net().ports(end).size() > 2 ? "Joined: a new fork" : "Joined");
        m_hud.caption(JourneyHud::PEOPLE);
    }
}

// On foot, F let go: an anchor where it was shown, with rails to it from the
// last one if there is one near.
void JourneyPlay::plant()
{
    if (!m_planting)
        return;
    m_aimed = -1;
    aim(); // (it may have been held for less than a frame)
    build();
    m_planting = false;
    m_planted = m_from.anchor;
}

// What is chosen and pointed at goes; elsewhere the click only lets go of it.
void JourneyPlay::takeAway()
{
    if (m_mode == Mode::Foot) // (on foot it only sets anchors: none after all)
    {
        m_planting = false;
        m_from = RailNetwork::Spot();
        m_planted = -1;
        return;
    }
    if (m_from.none())
    {
        if (!m_over.none())
        {
            JourneySound::ring(JourneySound::Bell::Refused);
            m_hud.say("Left click it first, then right click takes it away");
        }
        return;
    }
    const RailNetwork &net = m_game.net();
    const RailNetwork::Edge *const edge =
        m_from.anchor < 0 ? net.edgeAt(m_from.source, m_from.u) : nullptr;
    const RailNetwork::Edge *const over =
        m_over.anchor < 0 && m_over.source >= 0 ? net.edgeAt(m_over.source, m_over.u) : nullptr;
    if (edge ? edge != over : !(m_from == m_over))
    {
        m_from = RailNetwork::Spot();
        m_aimed = -1;
        return;
    }
    // on from the anchor before it, so that a line can be taken back
    RailNetwork::Spot before;
    if (!edge)
        if (const std::vector<RailNetwork::Port> ports = net.ports(m_from.anchor);
            ports.size() == 1)
        {
            const RailNetwork::Edge &last = *net.edge(ports[0].edge);
            before.anchor = ports[0].atB ? last.a : last.b;
        }
    const char *const why = edge ? m_game.removeEdge(edge->id) : m_game.removeAnchor(m_from.anchor);
    if (why)
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        m_hud.say(why);
        return;
    }
    m_from = before;
    m_ledger.changed(m_game.laidLength());
    railsChanged();
    JourneySound::ring(JourneySound::Bell::TakenAway);
}

void JourneyPlay::again(bool back)
{
    if (const char *const why = back ? m_game.undo() : m_game.redo())
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        m_hud.say(why);
        return;
    }
    if (back)
        m_ledger.undone(m_game.laidLength());
    else
        m_ledger.redone(m_game.laidLength());
    railsChanged();
    JourneySound::ring(back ? JourneySound::Bell::TakenAway : JourneySound::Bell::Laid);
}

//************************************************************************
//
// * The picture
//========================================================================
// An anchor's mark, that hides no more than a little of the picture however close
// it is (in pixels).
float JourneyPlay::dotAt(const Pnt3f &p, float units) const
{
    return (std::min)(view().sizeAt(p, units),
                      units * static_cast<float>(m_tw.trainView->h()) * 0.008f);
}

// The crosshair is still where the rails begin, as right after a piece is laid:
// nothing is wrong with that.
bool JourneyPlay::nowhereYet() const
{
    if (m_plan.from == m_plan.to)
        return true;
    const RailNetwork::Anchor *const from = m_game.net().anchor(m_plan.from.anchor);
    return from && hypotf(m_plan.at.x - from->at.x, m_plan.at.z - from->at.z) < 5.0f;
}

void JourneyPlay::paintEdge(EditOverlay::Painter &painter, const RailNetwork::Edge &edge,
                            float wide, ui::Color colour) const
{
    const float length = edge.length();
    const int count = (std::max)(2, static_cast<int>(length / 6.0f));
    Pnt3f last = edge.along(0.0f).at;
    for (int i = 1; i <= count; ++i)
    {
        const Pnt3f at = edge.along(length * static_cast<float>(i) / static_cast<float>(count)).at;
        const float a[3] = {last.x, last.y + 0.6f, last.z}, b[3] = {at.x, at.y + 0.6f, at.z};
        painter.line(a, b, wide, colour);
        last = at;
    }
}

// Every anchor has a small signal lamp: warm where the train can get to. While
// building, what may be clicked is marked: white what a click would take,
// orange what is chosen.
void JourneyPlay::paintNet(EditOverlay::Painter &painter) const
{
    const RailNetwork &net = m_game.net();
    const std::vector<bool> connected = net.connected();
    const float sees = m_mode == Mode::Drone || m_mode == Mode::Look ? kSight : 420.0f;
    const JourneyHud::View seen = view();
    const float dim = seen.shines();
    for (size_t i = 0; i < net.anchors().size(); ++i)
    {
        const RailNetwork::Anchor &anchor = net.anchors()[i];
        const float there = hypotf(anchor.at.x - m_eye.x, anchor.at.z - m_eye.z);
        if (there > sees)
            continue;
        const float fade = (std::min)(1.0f, 3.0f * (1.0f - there / sees));
        const float *const c = connected[i] ? kWarm : kCold;
        // the lamp on its post, beside the rails
        const float flat = (std::max)(0.05f, hypotf(anchor.way.x, anchor.way.z));
        const float x = anchor.at.x - anchor.way.z / flat * 3.6f;
        const float z = anchor.at.z + anchor.way.x / flat * 3.6f;
        // The pole is outside the sleepers. Tie its foot back under the rail,
        // including on a freshly laid span with no ground beside it.
        const float foot[3] = {x, anchor.at.y - 0.8f, z}, top[3] = {x, anchor.at.y + 4.6f, z};
        const float tie[3] = {anchor.at.x, foot[1], anchor.at.z};
        const auto timber = EditOverlay::colour(0.20f, 0.16f, 0.13f, 0.9f * fade);
        painter.inWorld(0.8f);
        painter.line(tie, foot, (std::max)(1.0f, seen.sizeAt(anchor.at, 0.55f)), timber);
        painter.line(foot, top, (std::max)(1.0f, seen.sizeAt(anchor.at, 0.35f)), timber);
        for (int k = 0; k < 5; ++k)
        {
            const float in = static_cast<float>(k) / 4.0f;
            const float size = (std::min)(0.05f * static_cast<float>(m_tw.trainView->h()),
                                          seen.sizeAt(anchor.at, 4.5f));
            painter.dot(top, size * (1.0f - 0.8f * in) * (connected[i] ? 1.0f : 0.7f),
                        EditOverlay::colour(c[0] + (1.0f - c[0]) * in, c[1] + (1.0f - c[1]) * in,
                                            c[2] + (1.0f - c[2]) * in,
                                            (0.10f + 0.5f * in) * fade * dim),
                        true);
        }
        painter.onTop();
        if (!chooses())
            continue;
        const float at[3] = {anchor.at.x, anchor.at.y + 0.8f, anchor.at.z};
        painter.dot(at, (std::max)(5.0f, dotAt(anchor.at, 1.5f)),
                    EditOverlay::colour(0.0f, 0.0f, 0.0f, 0.45f * fade), true);
        painter.dot(at, (std::max)(3.5f, dotAt(anchor.at, 1.0f)),
                    EditOverlay::colour(c[0], c[1], c[2], 0.85f * fade), true);
    }
    if (!chooses())
        return;
    const auto mark = [&](const RailNetwork::Spot &spot, ui::Color colour, bool whole) {
        if (!net.there(spot))
            return;
        const Pnt3f at = net.at(spot).at;
        const RailNetwork::Edge *const edge =
            spot.anchor < 0 ? net.edgeAt(spot.source, spot.u) : nullptr;
        if (edge && whole)
            paintEdge(painter, *edge, 1.5f, colour);
        const float p[3] = {at.x, at.y + 0.8f, at.z};
        painter.dot(p, (std::max)(10.0f, dotAt(at, 2.8f)), colour, true);
        painter.dot(p, (std::max)(7.5f, dotAt(at, 2.1f)),
                    EditOverlay::colour(0.10f, 0.10f, 0.12f, 0.9f), true);
        painter.dot(p, (std::max)(3.0f, dotAt(at, 0.8f)), colour, true);
    };
    const ui::Color white = EditOverlay::colour(1.0f, 1.0f, 1.0f, 0.85f);
    if (!m_over.none() && !(m_over == m_from))
        mark(m_over, white, true);
    if (!m_from.none())
        mark(m_from, EditOverlay::colour(1.0f, 0.74f, 0.40f, 0.95f), true);
}

// The rails as they would go, as a draughtsman would draw them: two thin lines
// and their sleepers, pale, warmer where the train will be slow up there, and red
// with a ring where it does not work.
void JourneyPlay::paintGhost(EditOverlay::Painter &painter) const
{
    if (!chooses())
        return;
    const auto ring = [&painter](const Pnt3f &at, float round, float wide, ui::Color colour) {
        constexpr int kSides = 24;
        for (int i = 0; i < kSides; ++i)
        {
            const float a = 6.2831853f * static_cast<float>(i) / kSides;
            const float c = 6.2831853f * static_cast<float>(i + 1) / kSides;
            const float from[3] = {at.x + round * cosf(a), at.y, at.z + round * sinf(a)};
            const float to[3] = {at.x + round * cosf(c), at.y, at.z + round * sinf(c)};
            painter.line(from, to, wide, colour);
        }
    };
    using Grade = DroneBuilder::Grade;
    const auto ink = [](Grade grade, float strength) {
        return grade == Grade::Green   ? EditOverlay::colour(0.84f, 0.92f, 1.0f, strength)
               : grade == Grade::Amber ? EditOverlay::colour(1.0f, 0.82f, 0.52f, strength)
                                       : EditOverlay::colour(0.96f, 0.45f, 0.38f, strength);
    };
    // where an anchor will stand
    const auto mark = [&](const Pnt3f &at, Grade grade) {
        ring(at, 2.4f, 1.0f, ink(grade, 0.75f));
        const float p[3] = {at.x, at.y, at.z};
        painter.dot(p, (std::max)(3.5f, dotAt(at, 0.9f)), ink(grade, 0.9f), true);
    };
    if (m_plan.middle.size() < 2)
    {
        // an anchor by itself
        if (m_from.none() && m_over.none() && m_points)
        {
            const float p[3] = {m_target.x, m_target.y, m_target.z};
            const float foot[3] = {m_target.x, m_target.y - m_raise - 5.0f, m_target.z};
            const Grade grade = m_unfit ? Grade::Red : Grade::Green; // (it cannot stand there)
            painter.line(foot, p, 1.0f, ink(grade, 0.4f));
            mark(m_target, grade);
        }
        return;
    }
    if (nowhereYet())
        return;
    const std::vector<Pnt3f> &way = m_plan.middle;
    const std::vector<Grade> grades = DroneBuilder::grades(m_plan);
    constexpr float kHalf = 1.4f, kOver = 0.4f, kSleepers = 5.0f, kPosts = 40.0f; // units
    float gone = 0.0f;
    for (size_t i = 1; i < way.size(); ++i)
    {
        const Grade grade = grades[i - 1];
        const Pnt3f &p = way[i - 1], &q = way[i];
        const float dx = q.x - p.x, dz = q.z - p.z;
        const float across = 1.0f / (std::max)(0.01f, sqrtf(dx * dx + dz * dz));
        const float sx = -dz * across, sz = dx * across;
        for (const float side : {-kHalf, kHalf})
        {
            const float from[3] = {p.x + sx * side, p.y + kOver, p.z + sz * side};
            const float to[3] = {q.x + sx * side, q.y + kOver, q.z + sz * side};
            painter.line(from, to, 1.0f, ink(grade, 0.8f));
        }
        const float before = gone;
        gone += sqrtf(dx * dx + dz * dz + (q.y - p.y) * (q.y - p.y));
        if (floorf(gone / kSleepers) > floorf(before / kSleepers))
        {
            const float left[3] = {q.x - sx * 2.1f, q.y + kOver, q.z - sz * 2.1f};
            const float right[3] = {q.x + sx * 2.1f, q.y + kOver, q.z + sz * 2.1f};
            painter.line(left, right, 1.0f, ink(grade, 0.3f));
        }
        if (floorf(gone / kPosts) > floorf(before / kPosts)) // how high it is over the sea
        {
            const float from[3] = {q.x, q.y, q.z};
            const float to[3] = {q.x, (std::min)(q.y, 0.0f), q.z};
            painter.line(from, to, 1.0f, ink(grade, 0.22f));
        }
    }
    const Grade all = DroneBuilder::gradeOf(m_plan);
    if (m_raise > 0.0f && m_plan.to.none()) // what it is straight above
    {
        const float foot[3] = {m_plan.at.x, m_plan.at.y - m_raise, m_plan.at.z};
        const float head[3] = {m_plan.at.x, m_plan.at.y, m_plan.at.z};
        painter.line(foot, head, 1.0f, ink(all, 0.5f));
    }
    // the anchors there will be: on a long way some between
    for (int i = 1; i <= m_plan.spans; ++i)
    {
        const Pnt3f &p =
            way[(way.size() - 1) * static_cast<size_t>(i) / static_cast<size_t>(m_plan.spans)];
        mark(Pnt3f(p.x, p.y + kOver, p.z), all);
    }
    if (m_plan.ok())
        return;
    const Pnt3f &t = m_plan.trouble;
    ring(Pnt3f(t.x, t.y + 1.0f, t.z),
         (std::max)(4.0f, 11.0f * 5.0f / (std::max)(1.0f, view().sizeAt(t, 5.0f))), 1.5f,
         ink(Grade::Red, 0.9f));
}

// Before a fork an arrow over each way: the one it goes is bright.
void JourneyPlay::paintFork(EditOverlay::Painter &painter) const
{
    if (m_game.fork() < 0.0f || m_mode != Mode::Ride)
        return;
    const RailRoute::Fork &fork = m_game.route().fork();
    const float beat = 0.5f + 0.5f * sinf(m_time * 3.0f);
    for (size_t way = 0; way < fork.ways.size(); ++way)
    {
        const RailNetwork::Port &port = fork.ways[way];
        const RailNetwork::Edge *const edge = m_game.net().edge(port.edge);
        if (!edge)
            continue;
        const bool goes = fork.chosen == static_cast<int>(way);
        const float strength = goes ? 0.95f : fork.chosen >= 0 ? 0.35f : 0.55f + 0.35f * beat;
        for (int i = 0; i < 3; ++i)
        {
            const float step = remainderf(m_time * 0.8f, 1.0f) * (goes ? 4.0f : 0.0f);
            const float s = 26.0f + 10.6f * static_cast<float>(i) + step;
            const RailNetwork::Place place = edge->along(port.atB ? edge->length() - s : s);
            const float back = port.atB ? -1.0f : 1.0f;
            const Pnt3f on(place.forward.x * back, place.forward.y * back, place.forward.z * back);
            const Pnt3f at(place.at.x, place.at.y + 6.0f, place.at.z);
            const float flat = (std::max)(0.05f, hypotf(on.x, on.z));
            const float sx = -on.z / flat, sz = on.x / flat;
            const float shape[2][4][2] = {
                {{4.6f, 0.0f}, {0.2f, 5.0f}, {-2.4f, 5.0f}, {2.0f, 0.0f}},
                {{4.6f, 0.0f}, {2.0f, 0.0f}, {-2.4f, -5.0f}, {0.2f, -5.0f}}};
            for (const float (&half)[4][2] : shape)
            {
                // (tipped up towards its point, to be seen from behind)
                float corners[4][3];
                for (int k = 0; k < 4; ++k)
                {
                    const float ahead = half[k][0], side = half[k][1];
                    corners[k][0] = at.x + on.x * ahead + sx * side;
                    corners[k][1] = at.y + (on.y + 0.7f) * ahead;
                    corners[k][2] = at.z + on.z * ahead + sz * side;
                }
                painter.polygon(corners, 4,
                                goes ? EditOverlay::colour(1.0f, 0.80f, 0.30f, strength)
                                     : EditOverlay::colour(0.85f, 0.90f, 1.0f, strength));
            }
        }
    }
}
