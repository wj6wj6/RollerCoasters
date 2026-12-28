/************************************************************************
     File:        JourneyGame.cpp

     Comment:     See JourneyGame.h.

*************************************************************************/

#include "JourneyGame.h"

#include <math.h>

#include <algorithm>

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

void JourneyGame::start(const JourneyLine::Land &land, const Pnt3f &from, float heading,
                        float length, std::vector<JourneyLine::Station> stations, const Pnt3f &lamp)
{
    *this = JourneyGame();
    m_from = from;
    m_lamp = lamp;
    m_line.start(land, from, heading, length, std::move(stations));
}

void JourneyGame::setSeaLamps(const std::vector<Pnt3f> &places)
{
    m_seaLamps.clear();
    for (const Pnt3f &at : places)
        m_seaLamps.push_back({at});
}

void JourneyGame::setOld(JourneyLine::Old old, const Pnt3f &halt, int haltPoint)
{
    m_line.setOld(std::move(old));
    m_halt = halt;
    m_haltPoint = haltPoint;
    // the rails beside it: the left way's point nearest to it
    const auto off = [&halt](const Pnt3f &p) { return hypotf(p.x - halt.x, p.z - halt.z); };
    const std::vector<Pnt3f> &left = m_line.old().ways[1];
    const auto beside =
        std::min_element(left.begin(), left.end(),
                         [&off](const Pnt3f &a, const Pnt3f &b) { return off(a) < off(b); });
    m_haltRails = beside == left.end() ? halt : *beside;
}

float JourneyGame::fork() const
{
    if (!m_line.joined())
        return -1.0f;
    const float left = m_line.forkAt() - m_distance;
    const float seen = (std::max)(75.0f, kForkSight * m_speed);
    return left > 0.5f && left < seen && m_drive >= 0 && m_speed >= 0.0f ? left : -1.0f;
}

bool JourneyGame::choose(int way)
{
    if (!m_line.joined())
        return false;
    const float parts = m_line.forkAt(), meets = m_line.joinAt();
    if (m_distance > parts - 0.5f && m_distance - kTrain < meets)
        return false;
    // (waiting for this answer, not just standing somewhere before it)
    const bool waits =
        !m_chosen && standing() && m_distance < parts && parts - m_distance < 2.0f * kForkStop;
    const float u = front().u;
    m_line.setWay(way);
    if (m_distance > parts)
        m_distance = m_line.distanceAt(u); // (the ways are not as long)
    m_chosen = true;
    if (waits)
        go();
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
    const JourneyLine::Place head = front();
    const Pnt3f at(head.at.x + head.forward.x * kAhead, 0.0f, head.at.z + head.forward.z * kAhead);
    for (SeaLamp &lamp : m_seaLamps)
        if (lamp.since >= 0.0f)
            lamp.since += seconds;
        else if (m_light > 0.1f &&
                 (lamp.at.x - at.x) * (lamp.at.x - at.x) + (lamp.at.z - at.z) * (lamp.at.z - at.z) <
                     reach() * reach())
            lamp.since = 0.0f;
}

void JourneyGame::go()
{
    if (meeting())
    {
        m_goOn = true;
        return;
    }
    if (!m_chosen && standing() && fork() >= 0.0f && fork() < 2.0f * kForkStop)
    {
        choose(0); // (straight on)
        return;
    }
    m_drive = 1;
    m_begun = true;
}

void JourneyGame::brake()
{
    if (meeting())
        return;
    if (m_drive == 0 && fabsf(m_speed) < 0.5f)
    {
        m_drive = -1;
        m_begun = true;
    }
    else
        m_drive = 0;
}

void JourneyGame::lay(const JourneyLine::Plan &plan)
{
    if (!plan.ok())
        return;
    m_line.add(plan);
    findReach();
}

void JourneyGame::findReach()
{
    m_reaches = false;
    for (float s = 0.0f; s < m_line.length() && !m_reaches; s += 10.0f)
    {
        const Pnt3f at = m_line.place(s).at;
        const float dx = at.x - m_lamp.x, dz = at.z - m_lamp.z;
        m_reaches = dx * dx + dz * dz < kPour * kPour;
    }
}

const char *JourneyGame::keeps() const
{
    if (m_line.pieces() < 1)
        return "This is where the old line begins";
    if (m_distance > m_line.lastPieceStart() + 0.5f)
        return "The train is on it";
    return nullptr;
}

void JourneyGame::takeAway()
{
    if (keeps())
        return;
    m_line.removeLast();
    if (!m_line.joined())
        m_chosen = false; // (a new bridge asks again)
    findReach();
}

float JourneyGame::away() const
{
    const Pnt3f at = front().at;
    return sqrtf((at.x - m_lamp.x) * (at.x - m_lamp.x) + (at.z - m_lamp.z) * (at.z - m_lamp.z));
}

// The mean slope under the train.
float JourneyGame::slope() const
{
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i)
        sum += m_line.place(m_distance - kTrain * 0.3f * static_cast<float>(i)).forward.y;
    return sum * 0.25f;
}

void JourneyGame::move(float dt)
{
    const float way = static_cast<float>(m_drive);
    if (m_drive == 0)
        m_speed = towards(m_speed, 0.0f, kBrakes * dt);
    else
    {
        const float cruise = m_drive > 0 ? kCruise : kBack;
        m_speed -= kGravity * slope() * dt;
        const float on = m_speed * way;
        if (on < kCreep) // (the small light pushes it up any slope)
            m_speed = towards(m_speed, kCreep * way, 2.0f * kBrakes * dt);
        else if (on < cruise)
            m_speed += way * kEngine * dt;
        else
            m_speed -= way * kDrag * (on - cruise) * dt;
    }
    // It stops by itself where the rails end.
    // It waits before the fork until it is told where, and at the halt for
    // the one there.
    float last = m_line.length() - 1.0f, brakes = kBrakes;
    if (m_line.joined())
    {
        const float parts = m_line.forkAt() - kForkStop;
        if (!m_chosen && m_distance <= parts + 0.1f)
        {
            last = parts;
            brakes = kGentle;
        }
        else if (hasHalt() && m_line.way() == 1 && !aboard())
        {
            const float halt = m_line.oldPointAt(m_haltPoint);
            if (m_distance <= halt + 0.1f)
            {
                last = halt;
                brakes = kGentle;
            }
        }
    }
    const float left = m_speed >= 0.0f ? last - m_distance : m_distance - kTrain;
    const float most = sqrtf(2.0f * brakes * (std::max)(0.0f, left));
    m_speed = (std::min)(most, (std::max)(-most, m_speed));
    m_distance = (std::min)(last, (std::max)(kTrain, m_distance + m_speed * dt));
    if (left < 0.05f && m_drive != 0 && way * m_speed >= 0.0f)
    {
        m_drive = 0;
        m_speed = 0.0f;
    }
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
    if (m_met > 0.0f || (m_line.joined() && m_line.way() == 1 && standing() &&
                         fabsf(m_distance - m_line.oldPointAt(m_haltPoint)) < 1.0f))
        m_met += dt;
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
        const float fades = aboard() ? kKept : kFades;
        m_light = towards(m_light, target, kTick * (target > m_light ? 0.9f : fades));
        m_pouring = !lit() && m_light > 0.02f && away() < kPour;
        if (m_pouring)
            m_landmark = (std::min)(1.0f, m_landmark + kPourRate * m_light * kTick);
        if (lit())
            m_sinceLit += kTick;
        else if (m_begun)
            m_seconds += kTick;
    }
    wakeSeaLamps(seconds);
}

JourneyGame::Step JourneyGame::step(bool laying) const
{
    if (lit())
        return Step::Resting;
    if (!m_begun && !laying)
        return Step::Start;
    if (meeting())
        return Step::Meet;
    if (!laying && fork() >= 0.0f)
        return Step::Fork;
    const bool atEnd = m_distance > m_line.length() - 40.0f;
    const bool broken = m_line.hasOld() && m_line.pieces() == 0;
    if (m_reaches)
    {
        if (m_pouring && !laying) // (something happens: look)
            return Step::Drive;
        if (m_landmark > 0.05f && !m_pouring && (standing() || atEnd || laying))
            return Step::Faster;
        return standing() || laying ? Step::Ride : Step::Drive;
    }
    if (laying && broken)
        return Step::Bridge;
    if (laying)
    {
        const Pnt3f end = m_line.end();
        const float left = sqrtf((end.x - m_lamp.x) * (end.x - m_lamp.x) +
                                 (end.z - m_lamp.z) * (end.z - m_lamp.z));
        return left < 420.0f && !m_line.hasHill() ? Step::Hill : Step::Point;
    }
    if (atEnd)
        return broken ? Step::Broken : Step::Lay;
    return standing() ? Step::Go : Step::Drive;
}

SeaPlan::Wake JourneyGame::wake() const
{
    SeaPlan::Wake wake;
    wake.on = true;
    const float whole = smooth(0.0f, 14.0f, m_sinceLit); // the lighthouse's own light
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
    // home never quite went out
    circle(0, 0.0f, 0.0f, 300.0f, 90.0f);
    const Pnt3f at = m_line.place(m_distance - kTrain * 0.4f).at;
    circle(1, at.x, at.z, reach(), 14.0f + 26.0f * m_light);
    rim(1, 1.0f, 0.62f, 0.24f, 0.16f * m_light);
    const float reach = 18.0f + 60.0f * m_landmark + 420.0f * whole;
    circle(2, m_lamp.x, m_lamp.z, m_landmark > 0.0f ? reach : 0.0f, 22.0f + 120.0f * whole);
    rim(2, 0.20f, 0.62f, 0.86f,
        m_landmark > 0.0f ? (lit() ? 0.75f * (1.0f - whole) : 0.25f + 0.3f * m_landmark) : 0.0f);
    const float halt = hasHalt() ? smooth(0.0f, 3.5f, m_haltAwake) : 0.0f;
    circle(3, m_halt.x, m_halt.z, 62.0f * halt, 26.0f);
    rim(3, 1.0f, 0.70f, 0.34f, 0.35f * halt * (1.0f - smooth(3.0f, 9.0f, m_haltAwake)));
    wake.sky = smooth(2.0f, 16.0f, m_sinceLit);
    return wake;
}

float JourneyGame::hour() const
{
    return 5.55f + 1.45f * smooth(1.0f, 22.0f, m_sinceLit);
}
