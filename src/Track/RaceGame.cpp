/************************************************************************
     File:        RaceGame.cpp

     Comment:     See RaceGame.h.

*************************************************************************/

#include "RaceGame.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <sstream>

namespace
{
constexpr float kStep = 1.0f / 120.0f;
constexpr float kBackAfter = 1.5f, kBackSpeed = 36.0f; // off the track
constexpr float kFullCharge = 0.65f;                   // seconds in the orange
constexpr float kPerfect = 0.30f;                      // seconds after its end
constexpr float kLeak = 0.8f;                          // ... and then it is lost in so many
constexpr float kWait = 9.0f;                          // for the others to finish, seconds
constexpr int kLane[RaceGame::kCarts] = {1, 2, 0, 3};  // from the left

struct Skill
{
    float power, turbo, late;
    unsigned int slips; // bends in a hundred
    float held, chased; // by how much slower it goes far ahead, faster far behind
    float early;        // ... faster at first, and slower at the end: to be caught
};
constexpr Skill kSkills[RaceGame::kLevels] = {{0.89f, 0.40f, 0.45f, 12, 0.07f, 0.13f, 0.12f},
                                              {0.95f, 0.70f, 0.25f, 5, 0.05f, 0.09f, 0.07f},
                                              {1.00f, 0.95f, 0.06f, 1, 0.02f, 0.04f, 0.03f}};

float clamped(float v, float least, float most)
{
    return (std::max)(least, (std::min)(most, v));
}
} // namespace

unsigned int RaceGame::roll(unsigned int sides)
{
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return (m_random >> 8) % sides;
}

void RaceGame::start(const RaceTrack &track, const Rules &rules)
{
    m_track = &track;
    m_rules = rules;
    m_carts = {};
    m_drivers = {};
    for (std::vector<float> &way : m_ways)
        way.clear();
    m_clock = -kCount;
    m_left = 0.0f;
    m_overAt = -1.0f;
    m_random = rules.seed * 2654435761u + 1u;
    const int level = (std::min)(kLevels - 1, static_cast<int>(rules.level));
    for (int i = 0; i < kCarts; ++i)
    {
        Driver &d = m_drivers[static_cast<size_t>(i)];
        const bool player = i < rules.players;
        // (one computer a little better than the next)
        const Skill &skill = kSkills[player ? kLevels - 1 : level];
        d.power = player ? 1.0f : skill.power + 0.012f * static_cast<float>(2 - i);
        d.skill = player ? 1.0f : skill.turbo;
    }
}

void RaceGame::hold(int player, bool down)
{
    Cart &c = m_carts[static_cast<size_t>(player)];
    if (down && !c.held && !m_itself)
        press(c);
    c.held = down;
}

void RaceGame::letGo()
{
    for (Cart &cart : m_carts)
        cart.held = false;
}

// The key goes down: the turbo gathered goes off.
void RaceGame::press(Cart &c)
{
    if (c.out >= 0.0f || c.finish >= 0.0f)
        return;
    if (m_clock < 0.35f && c.distance < 20.0f)
    {
        // the start: on GO, not long before
        if (m_clock >= -0.3f)
        {
            c.charge = 1.0f;
            c.news = News::Start;
        }
        else
            return;
    }
    else if (c.charge < 0.2f)
    {
        c.charge = 0.0f;
        return;
    }
    else
    {
        c.news = c.charge > 0.97f ? News::Perfect : News::Good;
        c.perfects += c.news == News::Perfect ? 1 : 0;
    }
    c.newsAt = m_clock;
    c.turbo = RaceDrive::kTurboTime * c.charge;
    c.charge = 0.0f;
}

int RaceGame::lap(int cart) const
{
    const Cart &c = m_carts[static_cast<size_t>(cart)];
    return (std::min)(m_track->is().laps,
                      1 + static_cast<int>(c.distance / (std::max)(1.0f, m_track->length())));
}

float RaceGame::time(int cart) const
{
    const Cart &c = m_carts[static_cast<size_t>(cart)];
    if (c.finish >= 0.0f || c.distance < 1.0f || m_clock <= 0.0f)
        return c.finish;
    return m_clock * m_track->raceLength() / c.distance;
}

int RaceGame::place(int cart) const
{
    const Cart &c = m_carts[static_cast<size_t>(cart)];
    int place = 1;
    for (int i = 0; i < carts(); ++i)
    {
        const Cart &other = m_carts[static_cast<size_t>(i)];
        if (i == cart)
            continue;
        if (c.finish >= 0.0f || other.finish >= 0.0f)
        {
            const bool before =
                other.finish >= 0.0f && (c.finish < 0.0f || other.finish < c.finish ||
                                         (other.finish == c.finish && i < cart));
            place += before ? 1 : 0;
        }
        else if (over())
            place += time(i) < time(cart) ? 1 : 0;
        else
            place += other.distance > c.distance || (other.distance == c.distance && i < cart);
    }
    return place;
}

float RaceGame::lane(int cart) const
{
    if (carts() == 1)
        return 0.0f;
    return (1.5f - static_cast<float>(kLane[cart])) * m_track->is().laneGap;
}

// How hard the motor pushes: the computers wait a little for the players and
// hurry after them, and of two players the one behind is helped.
float RaceGame::power(int cart) const
{
    const Driver &d = m_drivers[static_cast<size_t>(cart)];
    const float here = m_carts[static_cast<size_t>(cart)].distance;
    if (cart < m_rules.players)
    {
        if (m_rules.players < 2 || m_rules.level == Level::Alone)
            return d.power;
        const float behind = m_carts[static_cast<size_t>(1 - cart)].distance - here;
        return d.power + clamped((behind - 15.0f) / 500.0f, 0.0f, 0.14f);
    }
    float best = m_carts[0].distance;
    if (m_rules.players > 1)
        best = (std::max)(best, m_carts[1].distance);
    const Skill &skill = kSkills[(std::min)(kLevels - 1, static_cast<int>(m_rules.level))];
    const float done = clamped(here / m_track->raceLength(), 0.0f, 1.0f);
    return d.power + skill.early * (1.0f - 2.0f * done) +
           clamped((best - here) / (best > here ? 450.0f : 900.0f), -skill.held, skill.chased);
}

// The computer: it pushes but in the orange, lets go and pushes again a
// little late, and now and then forgets to let go for a while.
bool RaceGame::wantsPush(int cart)
{
    Driver &d = m_drivers[static_cast<size_t>(cart)];
    const Cart &c = m_carts[static_cast<size_t>(cart)];
    const int zone = m_track->zoneAt(c.distance);
    if (zone >= 0)
    {
        if (d.zone != zone)
        {
            const bool player = cart < m_rules.players;
            const Skill &skill =
                kSkills[player ? kLevels - 1
                               : (std::min)(kLevels - 1, static_cast<int>(m_rules.level))];
            d.zone = zone;
            d.slips = !player && roll(100) < skill.slips;
            d.late = d.slips ? 0.9f : 0.12f + 0.001f * static_cast<float>(roll(100));
            d.slow = skill.late * (0.4f + 0.012f * static_cast<float>(roll(100)));
        }
        d.late -= kStep;
        return d.late > 0.0f;
    }
    if (d.zone < 0)
        return true;
    d.slow -= kStep;
    if (d.slow > 0.0f)
        return false;
    d.zone = -1;
    return true;
}

void RaceGame::drive(int cart, float seconds)
{
    Cart &c = m_carts[static_cast<size_t>(cart)];
    if (c.out >= 0.0f)
    {
        c.out += seconds;
        if (c.out < kBackAfter)
            return;
        c.out = -1.0f;
        c.speed = kBackSpeed;
        c.over = c.strain = c.charge = c.turbo = 0.0f;
        c.safe = 1.2f;
    }
    c.safe = (std::max)(0.0f, c.safe - seconds);
    const bool player = cart < m_rules.players;
    if (!player || m_itself)
    {
        const bool push = wantsPush(cart);
        if (push && !c.held)
        {
            // (a computer's turbo is as good as it is)
            c.charge *= m_drivers[static_cast<size_t>(cart)].skill;
            press(c);
        }
        c.held = push;
    }
    const RaceTrack::Place here = m_track->place(c.distance);
    const int zone = m_track->zoneAt(c.distance);
    const bool push = c.held && c.finish < 0.0f;
    const bool kind = m_rules.level == Level::Easy && player;
    // the turbo gathers in the orange, keeps a moment after it, then leaks
    if (!push && c.finish < 0.0f)
    {
        if (zone >= 0)
            c.charge = (std::min)(1.0f, c.charge + seconds / kFullCharge);
        else if (m_track->sinceEnd(c.distance) > kPerfect * c.speed)
            c.charge = (std::max)(0.0f, c.charge - seconds / kLeak);
    }
    float more = 0.0f;
    if (c.turbo > 0.0f && push)
    {
        c.turbo = (std::max)(0.0f, c.turbo - seconds);
        more += RaceDrive::kTurboPush;
    }
    else if (!push)
        c.turbo = 0.0f;
    c.strain = c.speed * c.speed / (here.limit * here.limit);
    if (c.strain > 1.0f) // the wheels screech, which takes speed away too
        more -= (kind ? 150.0f : 34.0f) * (c.strain - 1.0f);
    // nobody flies off on Easy, so holding on through the orange costs speed
    if (kind && push && zone >= 0 && c.turbo <= 0.0f &&
        m_track->wrapped(c.distance - m_track->zones()[static_cast<size_t>(zone)].from) >
            0.6f * c.speed)
        more -= 60.0f;
    c.speed = RaceDrive::after(c.speed, here.forward.y, push, power(cart), more, seconds);
    if (!push && (zone >= 0 || c.speed > here.safe))
    {
        // let go before a bend, it takes it as fast as it safely can
        const float wanted = 0.97f * here.safe;
        if (c.speed > wanted)
            c.speed = (std::max)(wanted, c.speed - 95.0f * seconds);
        else if (c.finish < 0.0f)
            c.speed = (std::min)(wanted, c.speed + 26.0f * seconds);
    }
    if (c.finish >= 0.0f && m_track->raceLength() < m_track->length())
    {
        // the rails end some way after a finish of its own: it stops before
        const float left =
            m_track->raceLength() + 200.0f - 14.0f * static_cast<float>(place(cart)) - c.distance;
        c.speed = (std::min)(c.speed, sqrtf(80.0f * (std::max)(0.0f, left)));
    }
    c.distance += c.speed * seconds;
    // held in the orange, too fast for too long: the more the sooner. (Who
    // lets go is safe, and so is everybody where it is not orange.)
    c.over = clamped(c.over + (push && zone >= 0 && c.strain > 1.04f
                                   ? (std::min)(1.7f, 2.2f * (c.strain - 1.0f) + 0.3f)
                                   : -2.0f) *
                                  seconds,
                     0.0f, 1.0f);
    if (c.safe > 0.0f || c.finish >= 0.0f || kind)
        c.over = (std::min)(c.over, 0.9f);
    if (c.over >= 1.0f)
    {
        c.out = c.over = c.turbo = c.charge = 0.0f;
        ++c.crashes;
        c.news = News::Off;
        c.newsAt = m_clock;
    }
    if (c.finish < 0.0f && c.distance >= m_track->raceLength())
        c.finish = m_clock - (c.distance - m_track->raceLength()) / (std::max)(1.0f, c.speed);
}

void RaceGame::step(float seconds)
{
    const float before = m_clock;
    m_clock += seconds;
    if (m_clock < 0.0f)
        return;
    if (before < 0.0f && m_itself)
        for (int i = 0; i < m_rules.players; ++i)
            press(m_carts[static_cast<size_t>(i)]);
    if (before < 0.0f && m_rules.level == Level::Hard)
        for (int i = m_rules.players; i < kCarts; ++i)
            press(m_carts[static_cast<size_t>(i)]);
    bool players = true, all = true;
    float last = 0.0f;
    for (int i = 0; i < carts(); ++i)
    {
        drive(i, seconds);
        const Cart &c = m_carts[static_cast<size_t>(i)];
        all = all && c.finish >= 0.0f;
        if (i >= m_rules.players)
            continue;
        players = players && c.finish >= 0.0f;
        last = (std::max)(last, c.finish);
        std::vector<float> &way = m_ways[static_cast<size_t>(i)];
        if (c.finish < 0.0f && static_cast<float>(way.size()) * kGhostEvery <= m_clock)
            way.push_back(c.distance);
    }
    if (!over() && players && (all || m_clock > last + kWait))
        m_overAt = m_clock;
}

void RaceGame::advance(float seconds)
{
    if (!m_track || m_track->empty())
        return;
    m_left += (std::min)(seconds, 0.25f);
    while (m_left >= kStep)
    {
        m_left -= kStep;
        step(kStep);
    }
}

GameProps::Frame RaceGame::frame(int cart) const
{
    const Cart &c = m_carts[static_cast<size_t>(cart)];
    const RaceTrack::Place here = m_track->place(c.distance);
    GameProps::Frame f;
    f.at = here.at;
    f.side = here.side;
    f.up = here.up;
    f.forward = here.forward;
    f = f.moved(lane(cart), 0.35f, 0.0f);
    if (c.out < 0.0f)
        return f;
    // straight on, off the bend, turning over
    const float t = c.out, fast = 0.8f * (std::min)(60.0f, c.speed);
    f.at = Pnt3f(f.at.x + here.forward.x * fast * t, f.at.y + 16.0f * t - 24.0f * t * t,
                 f.at.z + here.forward.z * fast * t);
    return f.turned(260.0f * t).rolled(420.0f * t);
}

float RaceGame::along(const std::vector<float> &way, float clock)
{
    if (way.size() < 2)
        return -1.0f;
    const float at = (std::max)(0.0f, clock) / kGhostEvery;
    const size_t i = static_cast<size_t>(at);
    if (i + 1 >= way.size())
        return -1.0f;
    return way[i] + (way[i + 1] - way[i]) * (at - floorf(at));
}

int RaceCup::pointsFor(int place)
{
    constexpr int kPoints[] = {10, 7, 5, 3};
    return place >= 1 && place <= 4 ? kPoints[place - 1] : 0;
}

void RaceCup::count(const RaceGame &game)
{
    if (over())
        return;
    for (int i = 0; i < RaceGame::kCarts; ++i)
    {
        m_last[static_cast<size_t>(i)] = game.place(i);
        m_points[static_cast<size_t>(i)] += pointsFor(game.place(i));
    }
    ++m_race;
}

int RaceCup::place(int cart) const
{
    int place = 1;
    const size_t me = static_cast<size_t>(cart);
    for (size_t i = 0; i < m_points.size(); ++i)
        if (i != me && (m_points[i] > m_points[me] ||
                        (m_points[i] == m_points[me] &&
                         (m_last[i] < m_last[me] || (m_last[i] == m_last[me] && i < me)))))
            ++place;
    return place;
}

bool RaceRecords::beat(Best &best, float time, const std::vector<float> &way)
{
    if (time <= 0.0f || (best.time > 0.0f && time >= best.time))
        return false;
    best.time = time;
    best.way = way;
    return true;
}

int RaceRecords::medal(const RaceTrack::Course &course, float time)
{
    if (time <= 0.0f)
        return 0;
    for (int i = 0; i < 3; ++i)
        if (time <= course.medals[i])
            return 3 - i;
    return 0;
}

std::string RaceRecords::write() const
{
    std::string out = "last " + std::to_string(level) + " " + std::to_string(players) + " " +
                      std::to_string(course) + "\ncup";
    for (const int place : cup)
        out += " " + std::to_string(place);
    out += "\n";
    char part[32];
    for (size_t i = 0; i < best.size(); ++i)
    {
        if (best[i].time <= 0.0f)
            continue;
        snprintf(part, sizeof(part), "best %d %.3f", static_cast<int>(i),
                 static_cast<double>(best[i].time));
        out += part;
        for (const float at : best[i].way)
        {
            snprintf(part, sizeof(part), " %.1f", static_cast<double>(at));
            out += part;
        }
        out += "\n";
    }
    return out;
}

void RaceRecords::read(const std::string &text)
{
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line))
    {
        std::istringstream words(line);
        std::string what;
        words >> what;
        if (what == "last")
        {
            int a = 0, b = 0, c = 0;
            if (words >> a >> b >> c)
            {
                level = (std::max)(0, (std::min)(static_cast<int>(RaceGame::Level::Count) - 1, a));
                players = b == 2 ? 2 : 1;
                course = (std::max)(0, (std::min)(RaceTrack::kCourses, c));
            }
        }
        else if (what == "cup")
        {
            for (int &place : cup)
            {
                int value = 0;
                if (words >> value && value >= 0 && value <= RaceGame::kCarts)
                    place = value;
            }
        }
        else if (what == "best")
        {
            int which = -1;
            Best read;
            if (!(words >> which >> read.time) || which < 0 || which >= RaceTrack::kCourses ||
                !(read.time > 5.0f && read.time < 3600.0f))
                continue;
            float at = 0.0f, last = 0.0f;
            while (words >> at && at >= last && at < 1e6f && read.way.size() < 36000)
            {
                read.way.push_back(at);
                last = at;
            }
            best[static_cast<size_t>(which)] = read;
        }
    }
}
