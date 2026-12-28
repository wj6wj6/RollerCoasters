/************************************************************************
     File:        ShootGame.cpp

     Comment:     See ShootGame.h.

*************************************************************************/

#include "ShootGame.h"

#include <math.h>

#include <algorithm>

using namespace GameProps;

namespace
{
constexpr float kSpeed = 21.0f;  // units a second
constexpr float kAhead = 190.0f; // boards are up this far ahead
constexpr float kFirst = 55.0f;  // the first one
constexpr float kReach = 260.0f; // of an arrow
constexpr float kArrowSpeed = 340.0f;
constexpr float kForgive = 0.03f; // radians a shot may be off
constexpr float kDragonAhead = 58.0f, kDragonRadius = 6.5f;
constexpr int kPoints[] = {10, 20, 50}; // by Board

Pnt3f sum(const Pnt3f &a, const Pnt3f &b, float times)
{
    return Pnt3f(a.x + b.x * times, a.y + b.y * times, a.z + b.z * times);
}

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float lengthOf(const Pnt3f &a)
{
    return sqrtf(dot(a, a));
}

// Nothing in the way from a to a little before b?
bool clear(const Pnt3f &a, const Pnt3f &b, const ShootGame::Solid &solid, float before)
{
    const Pnt3f way = sum(b, a, -1.0f);
    const float away = lengthOf(way);
    for (float at = 3.0f; at < away - before; at += 1.5f)
        if (solid(sum(a, way, at / away)))
            return false;
    return true;
}

// How far off (radians) a line of sight passes a ball's rim; less than 0
// through it.
float missedBy(const Pnt3f &eye, const Pnt3f &way, const Pnt3f &ball, float radius, float &away)
{
    const Pnt3f to = sum(ball, eye, -1.0f);
    away = lengthOf(to);
    if (away < 0.5f || dot(to, way) <= 0.0f)
        return 10.0f;
    const float off = acosf((std::min)(1.0f, dot(to, way) / away));
    return off - atanf(radius / away);
}
} // namespace

unsigned int ShootGame::roll(unsigned int sides)
{
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return (m_random >> 8) % sides;
}

void ShootGame::start(const RidePath &path, float from, unsigned int seed)
{
    *this = ShootGame();
    m_random = seed * 2654435761u + 1u;
    m_phase = Phase::Ride;
    m_distance = from;
    m_planned = from + kFirst;
    m_hearts = kDragonHearts;
    m_dragon.at = path.place(from + 400.0f).at;
    m_dragon.at.y += 90.0f; // (it comes from far off)
}

float ShootGame::left() const
{
    if (m_phase == Phase::Ride)
        return kRide - m_seconds;
    return m_phase == Phase::Dragon ? (std::max)(0.0f, m_dragonFrom + kDragon - m_seconds) : 0.0f;
}

int ShootGame::times() const
{
    return (std::min)(5, 1 + m_row / 3);
}

const char *ShootGame::rank() const
{
    if (m_score >= 3000)
        return "DIAMOND BOW";
    if (m_score >= 1800)
        return "GOLDEN BOW";
    return m_score >= 800 ? "IRON BOW" : "WOODEN BOW";
}

// One more board, where it can be seen from the train for a while before it
// is passed.
void ShootGame::plan(const RidePath &path, const Solid &solid)
{
    for (int attempt = 0; attempt < 10; ++attempt)
    {
        const RidePath::Place here = path.place(m_planned);
        const float s = roll(2) == 0 ? -1.0f : 1.0f;
        const float out = 11.0f + static_cast<float>(roll(14));
        const float high = static_cast<float>(roll(13)) - 1.0f;
        const float flat = (std::max)(0.05f, hypotf(here.side.x, here.side.z));
        Target t;
        t.along = m_planned;
        t.middle = Pnt3f(here.at.x + here.side.x / flat * s * out, here.at.y + high + 3.0f,
                         here.at.z + here.side.z / flat * s * out);
        const unsigned int kind = roll(10);
        t.board = kind < 6 ? Board::Plain : (kind < 9 ? Board::Moving : Board::Gold);
        t.radius = t.board == Board::Gold ? 2.1f : 3.0f;
        // it faces where the train comes from
        const Pnt3f from = path.place(m_planned - 45.0f).at;
        t.frame = facing(t.middle, from.x - t.middle.x, from.z - t.middle.z);
        t.across = t.frame.side;
        bool free = true;
        for (const float x : {-1.3f, 0.0f, 1.3f})
            for (const float y : {-1.2f, 0.0f, 1.2f})
                free = free && !solid(t.frame.point(x * t.radius, y * t.radius, 0.0f));
        for (const float back : {30.0f, 60.0f})
        {
            Pnt3f eye = path.place(m_planned - back).at;
            eye.y += 4.0f;
            free = free && clear(eye, t.middle, solid, 2.0f);
        }
        if (!free)
            continue;
        t.at = t.middle;
        m_targets.push_back(t);
        break;
    }
    m_planned += 15.0f + static_cast<float>(roll(16));
}

void ShootGame::flyDragon(const RidePath &path, const Solid &solid, float seconds)
{
    const float t = m_seconds - m_dragonFrom;
    const RidePath::Place there = path.place(m_distance + kDragonAhead);
    const float flat = (std::max)(0.05f, hypotf(there.side.x, there.side.z));
    const float aside = 20.0f * sinf(0.75f * t);
    Pnt3f wanted(there.at.x + there.side.x / flat * aside, 0.0f,
                 there.at.z + there.side.z / flat * aside);
    // over whatever is in its way
    float high = there.at.y + 12.0f + 5.0f * sinf(1.2f * t);
    for (int i = 0; i < 14 && solid(Pnt3f(wanted.x, high - 4.0f, wanted.z)); ++i)
        high += 5.0f;
    m_dragonHigh += (high - m_dragonHigh) * (1.0f - expf(-3.0f * seconds));
    wanted.y = m_dragonHigh;
    const float close = 1.0f - expf(-(m_hearts > 0 ? 2.6f : 0.2f) * seconds);
    m_dragon.at = sum(m_dragon.at, sum(wanted, m_dragon.at, -1.0f), close);
    if (m_hearts <= 0)
        m_dragon.at.y -= 14.0f * seconds;
    const Pnt3f train = path.place(m_distance).at;
    const Pnt3f at = m_dragon.at;
    m_dragon = facing(at, train.x - at.x, train.z - at.z).turned(38.0f * cosf(0.75f * t));
    if (m_hearts <= 0)
        m_dragon = m_dragon.rolled(200.0f * (m_seconds - m_dragonHitAt));
}

void ShootGame::advance(float seconds, const RidePath &path, const Solid &solid)
{
    if (path.empty())
        return;
    m_seconds += seconds;
    // it rolls out at the end
    const float speed =
        m_phase == Phase::Over ? kSpeed * expf(-0.7f * (m_seconds - m_overAt)) : kSpeed;
    m_distance += speed * seconds;
    const float last = m_distance + (m_phase == Phase::Ride ? kAhead : -1.0f);
    while (m_planned < last)
        plan(path, solid);
    for (Target &t : m_targets)
        if (t.board == Board::Moving && t.hitAt < 0.0f)
        {
            t.at = sum(t.middle, t.across, 4.5f * sinf(1.7f * m_seconds + t.along));
            t.frame.at = t.at;
        }
    const float behind = m_distance - 25.0f;
    m_targets.erase(std::remove_if(m_targets.begin(), m_targets.end(),
                                   [&](const Target &t) {
                                       return t.along < behind ||
                                              (t.hitAt >= 0.0f && m_seconds > t.hitAt + 1.2f);
                                   }),
                    m_targets.end());
    m_arrows.erase(
        std::remove_if(m_arrows.begin(), m_arrows.end(),
                       [&](const Arrow &a) { return m_seconds > a.shotAt + a.takes + 0.5f; }),
        m_arrows.end());
    m_marks.erase(std::remove_if(m_marks.begin(), m_marks.end(),
                                 [&](const Mark &m) { return m_seconds > m.since + 1.0f; }),
                  m_marks.end());
    if (m_phase == Phase::Ride && m_seconds >= kRide)
    {
        m_phase = Phase::Dragon;
        m_dragonFrom = m_seconds;
        m_dragon.at = path.place(m_distance + 190.0f).at;
        m_dragon.at.y += 60.0f;
        m_dragonHigh = m_dragon.at.y;
    }
    if (m_phase != Phase::Ride)
        flyDragon(path, solid, seconds);
    if (m_phase == Phase::Dragon && (m_seconds >= m_dragonFrom + kDragon ||
                                     (m_hearts <= 0 && m_seconds > m_dragonHitAt + 1.6f)))
    {
        m_phase = Phase::Over;
        m_overAt = m_seconds;
    }
}

void ShootGame::won(const Pnt3f &at, int points)
{
    const int worth = points * times();
    m_score += worth;
    ++m_row;
    ++m_hits;
    m_marks.push_back({at, "+" + std::to_string(worth), m_seconds});
}

// What a shot would hit: the one it passes nearest to the middle of.
ShootGame::Sighted ShootGame::sighted(const Pnt3f &eye, const Pnt3f &way, const Solid &solid) const
{
    Sighted found;
    float least = kForgive, away = 0.0f;
    for (size_t i = 0; i < m_targets.size(); ++i)
    {
        const Target &t = m_targets[i];
        const float missed = missedBy(eye, way, t.at, t.radius, away);
        if (t.hitAt >= 0.0f || missed >= least || away > kReach || !clear(eye, t.at, solid, 3.0f))
            continue;
        least = missed;
        found = {static_cast<int>(i), false, away};
    }
    if (m_phase == Phase::Dragon && m_hearts > 0 &&
        missedBy(eye, way, m_dragon.at, kDragonRadius, away) < least &&
        clear(eye, m_dragon.at, solid, kDragonRadius))
        found = {-1, true, away};
    return found;
}

bool ShootGame::shoot(const Pnt3f &eye, const Pnt3f &way, const Solid &solid)
{
    if (m_phase == Phase::Over)
        return false;
    ++m_shots;
    Sighted on = sighted(eye, way, solid);
    Pnt3f to;
    if (on.dragon)
        to = m_dragon.at;
    else if (on.target >= 0)
        to = m_targets[static_cast<size_t>(on.target)].at;
    else
    {
        on.away = 3.0f;
        while (on.away < kReach && !solid(sum(eye, way, on.away)))
            on.away += 1.5f;
        to = sum(eye, way, on.away);
    }
    Arrow a;
    a.from = Pnt3f(eye.x, eye.y - 0.8f, eye.z);
    a.to = to;
    a.shotAt = m_seconds;
    a.takes = (std::max)(0.05f, on.away / kArrowSpeed);
    m_arrows.push_back(a);
    if (on.dragon)
    {
        --m_hearts;
        m_dragonHitAt = m_seconds;
        won(to, m_hearts > 0 ? 20 : 100);
        return true;
    }
    if (on.target >= 0)
    {
        Target &hit = m_targets[static_cast<size_t>(on.target)];
        hit.hitAt = m_seconds + a.takes;
        won(to, kPoints[static_cast<int>(hit.board)]);
        return true;
    }
    m_row = 0;
    return false;
}

bool ShootGame::aim(const Pnt3f &eye, const Pnt3f &forward, const Solid &solid, Pnt3f &way) const
{
    const auto toward = [&](const Pnt3f &at) {
        way = sum(at, eye, -1.0f);
        way.normalize();
        return true;
    };
    if (m_phase == Phase::Dragon && m_hearts > 0 && m_seconds > m_dragonFrom + 1.5f)
        return toward(m_dragon.at);
    for (const Target &t : m_targets)
    {
        Pnt3f to = sum(t.at, eye, -1.0f);
        const float away = lengthOf(to);
        if (t.hitAt < 0.0f && away < 110.0f && away > 12.0f && dot(to, forward) > 0.55f * away &&
            clear(eye, t.at, solid, 3.0f))
            return toward(t.at);
    }
    return false;
}

std::vector<Prop> ShootGame::boxes() const
{
    std::vector<Prop> out;
    const Colour splinters[3][3] = {{{226, 52, 44}, {250, 246, 236}, {96, 66, 40}},
                                    {{44, 116, 226}, {250, 246, 236}, {96, 66, 40}},
                                    {{255, 196, 40}, {255, 240, 170}, {255, 255, 255}}};
    for (const Target &t : m_targets)
    {
        const int board = static_cast<int>(t.board);
        if (t.hitAt < 0.0f || m_seconds < t.hitAt)
            target(out, t.frame, t.radius, t.board);
        else
            burst(out, t.at, m_seconds - t.hitAt, 0.8f, 18, 26.0f, 1.4f, static_cast<int>(t.along),
                  splinters[board], 3, 0.8f);
    }
    for (const Arrow &a : m_arrows)
    {
        const float t = (std::min)(1.0f, (m_seconds - a.shotAt) / a.takes);
        const Pnt3f way = sum(a.to, a.from, -1.0f);
        arrow(out, sum(a.from, way, 0.02f + 0.98f * t), way);
    }
    if (m_phase == Phase::Dragon || (m_phase == Phase::Over && m_hearts > 0))
    {
        const float since = m_seconds - m_dragonHitAt;
        if (m_hearts > 0 || since < 1.0f)
            dragon(out, m_dragon, m_seconds, (std::max)(0.0f, 1.0f - since / 0.25f));
    }
    if (m_hearts <= 0)
    {
        const Colour fire[] = {{255, 220, 120}, {255, 120, 60}, {220, 110, 255}, {255, 255, 255}};
        for (int i = 0; i < 4; ++i)
        {
            const float n = static_cast<float>(i);
            burst(out,
                  Pnt3f(m_dragon.at.x + 9.0f * sinf(2.4f * n), m_dragon.at.y + 5.0f * n - 4.0f,
                        m_dragon.at.z + 9.0f * cosf(2.4f * n)),
                  m_seconds - m_dragonHitAt - 0.25f * n, 1.4f, 26, 52.0f, 2.2f, 900 + i, fire, 4,
                  1.3f);
        }
    }
    return out;
}
