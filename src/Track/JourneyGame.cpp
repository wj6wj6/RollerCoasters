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

void JourneyGame::start(const JourneyLine::Land &land, const Pnt3f &from, float heading,
                        float length, std::vector<JourneyLine::Station> stations, const Pnt3f &lamp)
{
    *this = JourneyGame();
    m_from = from;
    m_beacons[0].lamp = lamp;
    m_line.start(land, from, heading, length, std::move(stations));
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
    findReach();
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
    const Pnt3f at = m_line.place(m_distance - kTrain * 0.4f).at;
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
    if (m_ranOut && standing())
        go();
}

void JourneyGame::findReach()
{
    m_reaches = false;
    for (float s = 0.0f; s < m_line.length() && !m_reaches; s += 10.0f)
    {
        const Pnt3f at = m_line.place(s).at;
        const float dx = at.x - lamp().x, dz = at.z - lamp().z;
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
    return hypotf(at.x - lamp().x, at.z - lamp().z);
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
        m_ranOut = m_drive > 0 && last > m_line.length() - 1.5f;
        m_drive = 0;
        m_speed = 0.0f;
    }
    if (m_drive != 0)
        m_ranOut = false;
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
constexpr const char *kFormat = "archipelago 1";
constexpr float kLongAgo = 1.0e3f; // seconds: what began then is long over
} // namespace

std::string JourneyGame::save() const
{
    std::ostringstream text;
    text.precision(9);
    text << kFormat << '\n';
    for (int i = 0; i < m_line.pieces(); ++i)
    {
        const Pnt3f &to = m_line.targetOf(i);
        text << "piece " << static_cast<int>(m_line.partOf(i)) << ' ' << to.x << ' ' << to.y << ' '
             << to.z << (m_line.levelOf(i) ? " 1" : " 0") << '\n';
    }
    text << "train " << m_distance << ' ' << m_seconds << ' ' << (m_begun ? 1 : 0) << '\n';
    text << "way " << m_line.way() << ' ' << (m_chosen ? 1 : 0) << '\n';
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

bool JourneyGame::load(const std::string &text, const std::function<void()> &laid)
{
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line.rfind(kFormat, 0) != 0)
        return false;
    bool whole = true; // each piece could be laid as it was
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
        if (what == "piece" && whole)
        {
            int part = 0, level = 0;
            Pnt3f to;
            words >> part >> to.x >> to.y >> to.z >> level;
            if (!words || part < 0 || part >= static_cast<int>(JourneyLine::Part::Count))
                continue;
            const JourneyLine::Plan next =
                m_line.plan(static_cast<JourneyLine::Part>(part), to, level != 0);
            whole = next.ok();
            if (!whole)
                continue;
            m_line.add(next);
            laid();
        }
        else if (what == "train")
        {
            int begun = 0;
            float at = 0.0f, seconds = 0.0f;
            words >> at >> seconds >> begun;
            if (!words)
                continue;
            m_distance = (std::min)((std::max)(at, kTrain), m_line.length() - 1.0f);
            m_seconds = (std::max)(0.0f, seconds);
            m_begun = begun != 0;
        }
        else if (what == "way")
        {
            int way = 0, chosen = 0;
            words >> way >> chosen;
            if (!words || !m_line.joined())
                continue;
            m_line.setWay(way == 1 ? 1 : 0);
            m_chosen = chosen != 0;
        }
        else if (what == "halt")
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
    findReach();
    askWhich();
    return true;
}

JourneyGame::Step JourneyGame::step(bool laying) const
{
    if (!m_begun && !laying)
        return Step::Start;
    if (meeting())
        return Step::Meet;
    if (!laying && fork() >= 0.0f)
        return Step::Fork;
    const float ahead = m_line.length() - m_distance;
    const bool broken = m_line.hasOld() && m_line.pieces() == 0;
    if (laying)
    {
        if (broken)
            return Step::Bridge;
        const Pnt3f end = m_line.end();
        const float left = hypotf(end.x - lamp().x, end.z - lamp().z);
        if (lit() || left > 420.0f)
            return Step::Point;
        return m_reaches ? Step::Ride : m_line.hasHill() ? Step::Point : Step::Hill;
    }
    if (m_pouring && m_speed > 0.0f && m_light > 0.35f)
        return Step::Drive; // (something happens: look)
    if (m_pouring && m_speed > 0.0f && ahead > 60.0f)
        return Step::Faster;
    // (in time to lay on without stopping)
    if (ahead < 40.0f + 3.0f * (std::max)(0.0f, m_speed))
        return broken ? Step::Broken : Step::Lay;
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
    const Pnt3f at = m_line.place(m_distance - kTrain * 0.4f).at;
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
