/************************************************************************
     File:        JourneyWorks.cpp

     Comment:     JourneyPlay's hands: what is before them on the old railway
                  (HandWorks), E held on it, the points of the yards and the car
                  that is let go; what of all that is drawn and solid
                  (MachineShapes); what is heard; and the jolt and the steam as a
                  car is taken on. The rules are JourneyGame's.

*************************************************************************/
#include <algorithm>
#include <math.h>
#include <string>
#include <utility>

#include "JourneyPlay.h"
#include "MachineShapes.h"
#include "RelicShapes.h"
#include "TrainWindow.H"
#include "WorkPlaces.h"

namespace
{
using namespace WorkPlaces;
using Bell = JourneySound::Bell;

constexpr float kArm = 3.6f;       // so near is something to be taken hold of
constexpr float kThrows = 0.55f;   // seconds, for the points
constexpr float kLetsGo = 1.1f;    // ... and for a coupling
constexpr float kNoticed = 150.0f; // from so far one has seen what is shut
constexpr float kComesUp = 55.0f;  // ... and what opens it
constexpr float kPuffLasts = 1.9f;
constexpr float kPullFor = 0.75f, kPullEvery = 2.4f; // seconds, the bell's rope
constexpr float kBellTurns = 2.62f;                  // radians a second, as it swings

const char *const kDo[WORKS] = {
    "Hold [E]  Pull the signal lever", "Hold [E]  Push the capstan round",
    "Hold [E]  Turn the valve",        "Hold [E]  Pull the three levers",
    "Hold [E]  Kindle the beacon",     "Hold [E]  Pull out the chocks",
    "Hold [E]  Roll the trunk aside",  "Hold [E]  Tear the ivy off"};
// As the train comes to a stand before it, the first time
const char *const kShut[OBSTACLES] = {
    "The signal is at red.  Its lever is in the cabin with the lantern",
    "The bridge stands open.  The pier under it has a capstan",
    "The sea gate is shut.  Its pipe runs down into the bay",
    "Shut from the signal box, back over the station's tracks",
    "This gate waits for the fire on the crag.  Only the air leads there"};
const char *const kOpened[OBSTACLES] = {
    "The boom is up, the signal green", "The span lies on both banks again", "The sea gate is up",
    "The harbour gates stand open", "The gate has seen the fires"};
const char *const kCars[HandWorks::CARS] = {"The works car", "The heavy tender",
                                            "The observation car"};
const char *const kGood[HandWorks::CARS] = {"The drone flies much further from here",
                                            "More steam, and it lasts: hills are easier",
                                            "[V]  A seat under the glass"};

float flat(const Pnt3f &a, const Point &b)
{
    return hypotf(a.x - b.x, a.z - b.z);
}
} // namespace

// What is before the hands: the nearest thing one looks at, or stands right at.
void JourneyPlay::reachOut()
{
    // (what one's hands are on stays there though it moves, and pushes one back)
    constexpr float kGives = 3.4f;
    const Reach held = m_grips ? m_reach : Reach();
    m_reach = Reach();
    const HandWorks &works = m_game.works();
    if (!works.any() || !m_afoot || m_mode != Mode::Foot || m_planting || m_player.gliding() ||
        m_cutscene.playing())
        return;
    const Pnt3f feet = m_player.feet();
    float nearest = kArm;
    const auto offer = [&](Grip what, int which, const Point &at, float reach) {
        const float off = flat(feet, at);
        if (held.what == what && held.which == which && off < reach + kGives &&
            fabsf(at.y - feet.y) < 5.5f)
        {
            nearest = -1.0f;
            m_reach = held;
            return;
        }
        const float ahead = (at.x - feet.x) * cosf(m_gaze) + (at.z - feet.z) * sinf(m_gaze);
        if (off >= (std::min)(reach, nearest) || fabsf(at.y - feet.y) > 4.5f ||
            (off > 1.6f && ahead < 0.25f * off))
            return;
        nearest = off;
        m_reach = {what, which};
    };
    for (int work = 0; work < WORKS; ++work)
        if (!works.done(work) && !(work < OBSTACLES && works.openAll()))
            offer(Grip::Work, work, control(work).at, kArm);
    for (int yard = 0; yard < YARDS; ++yard)
        offer(Grip::Points, yard, pointsLever(yard).at, kArm);
    const Pnt3f rope = RelicShapes::rope();
    offer(Grip::Bell, 0, {rope.x, rope.y, rope.z}, kArm);
    if (const int yard = m_game.leavesIn(); yard >= 0)
    {
        // the coupling, in front of the last car
        const Pnt3f at =
            m_game.route().place(m_game.distance() - m_game.train() + TrainModel::kGrandCoach).at;
        nearest = (std::max)(nearest, 5.2f);
        if (m_reach.what == Grip::None)
            offer(Grip::Coupling, yard, {at.x, at.y, at.z}, 5.2f);
    }
}

// What is still to do for the car that waits in a yard.
void JourneyPlay::sayNext(int yard)
{
    const HandWorks &works = m_game.works();
    const int kind = works.standing(yard), gate = gateBeyond(yard);
    if (kind < 0)
        return;
    if (works.held(kind))
        m_hud.say("Its car is still held: look at the wheels", 6.0f);
    else if (gate >= 0 && !works.open(gate))
        m_hud.say("The gate past the points must open first, for the train to have room", 7.0f);
    else if (!works.thrown(yard))
        m_hud.say("It is free.  Now the points at the end of its siding", 7.0f);
    else
        m_hud.say("Drive past the points, then back on to the car", 7.0f);
}

std::string JourneyPlay::handsLine() const
{
    switch (m_reach.what)
    {
    case Grip::Work:
        return kDo[m_reach.which];
    case Grip::Points:
        return m_game.works().thrown(m_reach.which) ? "Hold [E]  Points back to the line"
                                                    : "Hold [E]  Points to the siding";
    case Grip::Bell:
        return "Hold [E]  Ring the great bell";
    case Grip::Coupling:
        return "Hold [E]  Leave the last car here";
    default:
        return std::string();
    }
}

float JourneyPlay::gripped() const
{
    if (!m_grips)
        return -1.0f;
    switch (m_reach.what)
    {
    case Grip::Work:
        return m_game.works().wound(m_reach.which);
    case Grip::Points:
        return (std::min)(1.0f, m_gripFor / kThrows);
    case Grip::Bell:
        return m_pull;
    case Grip::Coupling:
        return (std::min)(1.0f, m_gripFor / kLetsGo);
    default:
        return -1.0f;
    }
}

// E, down on whatever that is. False: there is nothing.
bool JourneyPlay::grip()
{
    reachOut();
    if (m_reach.what == Grip::None)
        return false;
    m_grips = true;
    m_gripFor = 0.0f;
    m_clicks = -1;
    return true;
}

Pnt3f JourneyPlay::gripAt() const
{
    if (m_reach.what == Grip::Bell)
        return RelicShapes::rope();
    const Point at =
        m_reach.what == Grip::Work ? control(m_reach.which).at : pointsLever(m_reach.which).at;
    return Pnt3f(at.x, at.y, at.z);
}

void JourneyPlay::hands(float seconds)
{
    const Reach before = m_reach;
    reachOut();
    if (m_reach.what != before.what || m_reach.which != before.which)
        m_grips = false; // (it is done, or one has gone away)
    if (!m_grips || seconds <= 0.0f)
        return;
    m_gripFor += seconds;
    // (one looks at what one's hands are on; a moment later the eyes are free)
    if (m_gripFor < 0.7f && m_reach.what != Grip::Coupling)
    {
        const Pnt3f to = gripAt();
        const Point at = {to.x, to.y, to.z};
        const Pnt3f feet = m_player.feet();
        const float off = (std::max)(0.8f, flat(feet, at));
        const float follows = 1.0f - expf(-6.0f * seconds);
        if (off > 1.0f)
            m_gaze +=
                remainderf(atan2f(at.z - feet.z, at.x - feet.x) - m_gaze, 6.2831853f) * follows;
        const float eyes = m_player.eye().y;
        // (up the rope, to what it swings)
        const float high = m_reach.what == Grip::Bell ? 8.6f : 2.4f;
        m_gazeUp += (atan2f(at.y + high - eyes, off + 0.6f) - m_gazeUp) * follows;
    }
    switch (m_reach.what)
    {
    case Grip::Work: {
        const int work = m_reach.which;
        const HandWorks::Turn turned = m_game.work(work, seconds);
        // a pawl clicks, a stroke falls: so often altogether
        constexpr int kClicks[WORKS] = {2, 20, 12, 3, 6, 2, 3, 5};
        if (const int now =
                static_cast<int>(m_game.works().wound(work) * static_cast<float>(kClicks[work]));
            now != m_clicks)
        {
            m_clicks = now;
            JourneySound::ring(work == BEACON_GATE   ? Bell::Points
                               : work == SPRINGS_CAR ? Bell::TakenAway
                                                     : Bell::Clank);
        }
        if (turned != HandWorks::Turn::Done)
            return;
        m_grips = false;
        JourneySound::ring(work == BEACON_GATE ? Bell::Blaze : Bell::Gate);
        if (work >= OBSTACLES)
            sayNext(work - OBSTACLES);
        m_keptAt = -1.0e3f; // (and kept)
        return;
    }
    case Grip::Points:
        if (m_gripFor < kThrows)
            return;
        m_grips = false;
        if (m_game.throwPoints(m_reach.which))
        {
            JourneySound::ring(Bell::Gate);
            if (m_game.works().thrown(m_reach.which))
                sayNext(m_reach.which);
        }
        else
        {
            JourneySound::ring(Bell::Refused);
            m_hud.say("The train stands on them");
        }
        return;
    case Grip::Bell: {
        // down with both hands, and up again with it, as long as one holds on
        const float at = fmodf(m_gripFor, kPullEvery);
        if (at >= kPullFor && at - seconds < kPullFor)
            strike();
        m_pull = at < kPullFor
                     ? at / kPullFor
                     : (std::max)(0.0f, 1.0f - (at - kPullFor) / (kPullEvery - 1.4f * kPullFor));
        return;
    }
    case Grip::Coupling:
        if (m_gripFor < kLetsGo)
            return;
        m_grips = false;
        if (m_game.uncouple())
        {
            JourneySound::ring(Bell::Couple);
            const Pnt3f end = m_game.route().place(m_game.distance() - m_game.train()).at;
            puff(end, 5);
            m_dome = m_dome && m_game.works().with(HandWorks::VIEW_CAR);
            m_hud.say("It stays here.  Back on to it again to fetch it", 5.0f);
            m_keptAt = -1.0e3f;
        }
        return;
    default:
        return;
    }
}

// The islands remember what it used to call to: Expedition::Echoes.
void JourneyPlay::strike()
{
    Expedition::Echoes &echoes = m_game.progress().echoes;
    if (echoes.rung() <= 0.0f)
        m_hud.announceNow("The great bell sounds again",
                          "While it is remembered, the old days walk about");
    echoes.ring();
    m_swings = (std::min)(1.75f, m_swings + 1.35f);
    JourneySound::ring(Bell::Toll);
}

// It swings on, and strikes, until it has come to rest.
void JourneyPlay::bellSwings(float seconds)
{
    if (!m_grips || m_reach.what != Grip::Bell)
        m_pull = (std::max)(0.0f, m_pull - 1.6f * seconds);
    const float was = m_swing;
    m_swings += (-kBellTurns * kBellTurns * m_swing - 0.22f * m_swings) * seconds;
    m_swing += m_swings * seconds;
    // (over the town one hears it, not over the sea)
    if (const Pnt3f tower = RelicShapes::rope();
        was < 0.0f && m_swing >= 0.0f && m_swings > 0.6f && m_pull <= 0.0f &&
        hypotf(m_eye.x - tower.x, m_eye.z - tower.z) < 450.0f)
        JourneySound::ring(Bell::Toll);
    m_sawRope = m_sawRope || m_game.progress().echoes.rung() > 0.0f;
    if (m_game.works().any() && !m_sawRope && m_afoot && m_mode == Mode::Foot &&
        !m_cutscene.playing())
    {
        const Pnt3f rope = RelicShapes::rope(), feet = m_player.feet();
        if (hypotf(rope.x - feet.x, rope.z - feet.z) < 34.0f && fabsf(rope.y - feet.y) < 12.0f)
        {
            m_sawRope = true;
            m_hud.say("The great bell still hangs in the clock tower, and its rope", 6.0f);
        }
    }
    if (m_fireWarms != (m_game.works().any() && m_game.works().done(BEACON_GATE)))
        warmAir();
}

void JourneyPlay::puff(const Pnt3f &at, int many)
{
    for (int i = 0; i < many; ++i)
    {
        const float a = 2.4f * static_cast<float>(i) + m_time;
        const float wide = 1.2f + 0.5f * static_cast<float>(i % 3);
        m_puffs.push_back(
            {Pnt3f(at.x + cosf(a), at.y + 1.0f + 0.3f * static_cast<float>(i % 4), at.z + sinf(a)),
             Pnt3f(3.2f * cosf(a), 2.0f + 0.6f * static_cast<float>(i % 3), 3.2f * sinf(a)),
             -0.03f * static_cast<float>(i), wide});
    }
}

// What there is news of, and what moves by itself.
void JourneyPlay::worksGoOn(float seconds)
{
    const HandWorks &works = m_game.works();
    for (JourneyHud::Puff &puff : m_puffs)
    {
        puff.age += seconds / kPuffLasts;
        if (puff.age > 0.0f)
            puff.at = puff.at + puff.drift * (seconds * (1.0f - puff.age));
    }
    m_puffs.erase(std::remove_if(m_puffs.begin(), m_puffs.end(),
                                 [](const JourneyHud::Puff &puff) { return puff.age >= 1.0f; }),
                  m_puffs.end());
    m_jolt = (std::max)(0.0f, m_jolt - seconds / 0.9f);
    if (!works.any())
        return;
    for (int yard = 0; yard < YARDS; ++yard)
    {
        float &over = m_throws[static_cast<size_t>(yard)];
        const float to = works.thrown(yard) ? 1.0f : 0.0f, step = 3.0f * seconds;
        over += (std::min)(step, (std::max)(-step, to - over));
    }
    // each lamp on the way is heard as it comes on, and the gate as it moves
    for (int work = 0; work < OBSTACLES; ++work)
    {
        const int now = static_cast<int>(works.answers(work) * 8.0f);
        int &was = m_answered[static_cast<size_t>(work)];
        if (now > was && works.answers(work) < 1.0f && was >= 0 &&
            flat(m_eye, obstacle(work).at) < 420.0f)
            JourneySound::ring(work == BEACON_GATE && now < 6 ? Bell::Blaze
                               : now < 5                      ? Bell::SeaLamp
                                                              : Bell::Clank);
        was = now;
    }
    if (const int work = m_game.newlyOpen(); work >= 0 && work < OBSTACLES)
    {
        JourneySound::ring(Bell::Gate);
        JourneySound::ring(Bell::Joined);
        m_hud.card(kOpened[work], obstacle(work).name);
        m_keptAt = -1.0e3f;
    }
    if (const int kind = m_game.newlyCoupled(); kind >= 0)
    {
        JourneySound::ring(Bell::Couple);
        JourneySound::ring(Bell::Rush);
        m_jolt = 1.0f;
        const float behind = m_game.train() - TrainModel::kGrandCoach;
        puff(m_game.route().place(m_game.distance() - behind).at, 12);
        puff(m_game.route().place(m_game.distance() - 4.0f).at, 6);
        m_hud.announceNow(kCars[kind], kGood[kind]);
        m_keptAt = -1.0e3f;
    }
    if (m_game.newBump())
    {
        JourneySound::ring(Bell::Clank);
        m_jolt = 0.5f;
        m_hud.say("Something still holds that car: look at its wheels, on foot", 5.0f);
    }
    if (m_cutscene.playing())
        return;
    // Seen once it is in sight of the train or of who walks: the map has it.
    const Pnt3f body = m_afoot ? m_player.feet() : m_game.front().at;
    for (int work = 0; work < WORKS; ++work)
    {
        if (works.seen(work))
            continue;
        const bool stands = work < OBSTACLES && flat(body, obstacle(work).at) < kNoticed;
        const bool lies = flat(body, control(work).at) < (work < OBSTACLES ? kComesUp : kNoticed);
        if (!stands && !lies)
            continue;
        // (one thing at a time: not while the hands are at something else)
        const bool here = m_reach.what == Grip::Work && m_reach.which == work;
        if (work >= OBSTACLES && m_afoot && m_reach.what != Grip::None && !here)
            continue;
        m_game.seeWork(work);
        // (what the first of those cars is)
        if (work >= OBSTACLES && works.standing(work - OBSTACLES) == work - OBSTACLES)
            m_hud.say("A car still stands in this yard.  Something holds its wheels", 6.0f);
    }
    const int shut = m_afoot ? -1 : m_game.stoppedBy();
    if (shut >= 0 && shut != m_stoppedBy)
    {
        m_hud.say(kShut[shut], 8.0f);
        m_glance = shut;
        m_glanceFor = 3.6f;
    }
    if (shut >= 0 || m_afoot)
        m_stoppedBy = shut >= 0 ? shut : m_stoppedBy;
    else if (fabsf(m_game.speed()) > 8.0f)
        m_stoppedBy = -1;
}

void JourneyPlay::machines(std::vector<TrainModel::Part> &parts) const
{
    const HandWorks &works = m_game.works();
    if (!m_game.expedition())
        return;
    RelicShapes::State relics;
    relics.album = works.any() ? &m_game.progress().album : nullptr;
    relics.time = m_time;
    relics.swing = m_swing;
    relics.pull = m_pull;
    relics.eye = m_eye;
    RelicShapes::parts(relics, parts);
    if (!works.any())
        return;
    MachineShapes::State state;
    state.works = &works;
    state.points = m_throws;
    state.time = m_time;
    state.eye = m_eye;
    MachineShapes::parts(state, parts);
    for (int yard = 0; yard < YARDS; ++yard)
        if (const int kind = works.standing(yard); kind >= 0)
        {
            const float along = works.car(kind).along;
            const Point a = onSpur(yard, along + 3.0f), b = onSpur(yard, along - 3.0f);
            if (flat(m_eye, a) < 900.0f)
                TrainModel::waitingCar(kind, Pnt3f(a.x, a.y, a.z), Pnt3f(b.x, b.y, b.z), parts);
        }
}

void JourneyPlay::machineBoxes(std::vector<TrainModel::CarBox> &boxes) const
{
    const HandWorks &works = m_game.works();
    if (!works.any())
        return;
    MachineShapes::State state;
    state.works = &works;
    state.points = m_throws;
    MachineShapes::boxes(state, boxes);
    for (int yard = 0; yard < YARDS; ++yard)
    {
        const int kind = works.standing(yard);
        const float along = kind >= 0 ? works.car(kind).along : 0.0f;
        // (as many as ever: one that is not there is deep down)
        const float down = kind >= 0 ? 0.0f : 900.0f;
        const Point a = onSpur(yard, along + 3.0f), b = onSpur(yard, along - 3.0f);
        boxes.push_back(
            TrainModel::waitingBox(Pnt3f(a.x, a.y - down, a.z), Pnt3f(b.x, b.y - down, b.z)));
    }
}

// Is it in the gap the span leaves while it stands open? No rails are there.
bool JourneyPlay::offSpan(float x, float z) const
{
    if (m_game.spanLies())
        return false;
    const Span &s = span();
    const float dx = x - s.middle.x, dz = z - s.middle.z;
    const float along = dx * cosf(s.way) + dz * sinf(s.way);
    return fabsf(along) < s.half - 0.5f && fabsf(dz * cosf(s.way) - dx * sinf(s.way)) < 6.0f;
}
