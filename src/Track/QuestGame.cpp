/************************************************************************
     File:        QuestGame.cpp

     Comment:     See QuestGame.h.

*************************************************************************/

#include "QuestGame.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <sstream>

#include "Materials.h"
#include "QuestProps.h"

using namespace GameProps;
using QuestCourse::Fork;
using QuestCourse::Sight;
using QuestCourse::Sign;
using QuestCourse::Subject;

namespace
{
// The train: as steep as the track is, so fast it goes.
constexpr float kPull = 20.0f;    // units a second, each second, straight down
constexpr float kDrag = 0.0011f;  // of the square of its speed
constexpr float kFastest = 74.0f; // units a second
constexpr float kStep = 1.0f / 120.0f;
constexpr float kBrakes = 13.0f; // on the way into the station
constexpr float kBoost = 24.0f, kBoostTime = 0.8f, kBoosted = 3.0f;

// Shooting and taking pictures
constexpr float kReach = 280.0f, kArrowSpeed = 420.0f;
constexpr float kForgive = 0.05f;     // radians a shot may be off
constexpr float kPictureCone = 0.24f; // ... a picture
constexpr float kPictureReach = 170.0f;
constexpr float kRowHolds = 5.0f; // seconds without a hit
constexpr int kPoints[] = {10, 20, 50, 30, 30};
constexpr int kPicturePoints[] = {0, 40, 80, 150};

// The dragon
constexpr float kDragonComes = 9.0f, kDragonRadius = 7.5f;
constexpr float kFlight = 2.5f; // seconds a ball of fire takes
constexpr float kGlows = 1.2f;  // ... its throat glows before
constexpr float kOutro = 17.0f; // ... the ride goes on after it is beaten

constexpr Colour kFireColours[] = {{255, 214, 90}, {255, 120, 40}, {255, 70, 40}};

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

float apart(const Pnt3f &a, const Pnt3f &b)
{
    return lengthOf(sum(a, b, -1.0f));
}

float held(float v, float low, float high)
{
    return (std::max)(low, (std::min)(high, v));
}

float eased(float v)
{
    v = held(v, 0.0f, 1.0f);
    return v * v * (3.0f - 2.0f * v);
}

// Nothing in the way from a to a little before b?
bool clear(const Pnt3f &a, const Pnt3f &b, const QuestGame::Solid &solid, float before)
{
    const Pnt3f way = sum(b, a, -1.0f);
    const float away = lengthOf(way);
    for (float at = 3.0f; at < away - before; at += 1.5f)
        if (solid(sum(a, way, at / away)))
            return false;
    return true;
}

// How far off (radians) a line of sight passes a ball's middle; 10 behind.
float offBy(const Pnt3f &eye, const Pnt3f &way, const Pnt3f &ball, float &away)
{
    const Pnt3f to = sum(ball, eye, -1.0f);
    away = lengthOf(to);
    if (away < 0.5f || dot(to, way) <= 0.0f)
        return 10.0f;
    return acosf((std::min)(1.0f, dot(to, way) / away));
}

Pnt3f eyeAt(const RidePath::Place &place)
{
    return sum(sum(place.at, place.up, 3.0f), place.forward, 3.0f);
}

// Level, so far to the left of the track and above it.
Pnt3f beside(const RidePath::Place &place, float left, float up)
{
    const float flat = (std::max)(0.05f, hypotf(place.side.x, place.side.z));
    return Pnt3f(place.at.x + place.side.x / flat * left, place.at.y + up,
                 place.at.z + place.side.z / flat * left);
}

constexpr float kEveryPlace = 6.0f; // units between the speeds worked out ahead
} // namespace

//************************************************************************
//
// * Chance, and what is told of it all
//========================================================================
int QuestGame::roll(int sides)
{
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return static_cast<int>((m_random >> 8) % static_cast<unsigned int>(sides));
}

float QuestGame::rolled(float from, float to)
{
    return from + (to - from) * static_cast<float>(roll(1000)) / 999.0f;
}

void QuestGame::say(const std::string &text, bool good)
{
    m_say = {text, m_seconds, good};
}

void QuestGame::won(const Pnt3f &at, int points, bool timesRow)
{
    const int worth = timesRow ? points * times() : points;
    m_score += worth;
    m_marks.push_back({at, "+" + std::to_string(worth), m_seconds});
}

std::vector<QuestGame::Event> QuestGame::takeEvents()
{
    std::vector<Event> out;
    out.swap(m_events);
    return out;
}

int QuestGame::times() const
{
    return (std::min)(5, 1 + m_row / 4);
}

float QuestGame::rowLeft() const
{
    return m_row > 0 ? held(1.0f - (m_seconds - m_rowAt) / kRowHolds, 0.0f, 1.0f) : 0.0f;
}

float QuestGame::boosted() const
{
    return held(1.0f - (m_seconds - m_boostAt) / kBoosted, 0.0f, 1.0f);
}

float QuestGame::fireLeft() const
{
    return (std::max)(0.0f, m_fireUntil - m_seconds);
}

float QuestGame::sinceBlow() const
{
    return m_seconds - m_blowAt;
}

float QuestGame::fightLeft() const
{
    return dragonHere() ? (std::max)(0.0f, m_dragonFrom + kFight - m_seconds) : 0.0f;
}

bool QuestGame::open() const
{
    return dragonHere() && !flown() && m_spitAt - m_seconds < kGlows;
}

int QuestGame::stars() const
{
    if (!m_over || (m_stage == QuestCourse::kLast && !beaten()))
        return 0;
    return 1 + (m_score >= m_course->stars[0] ? 1 : 0) + (m_score >= m_course->stars[1] ? 1 : 0);
}

float QuestGame::part() const
{
    if (m_stage == QuestCourse::kLast)
        return beaten() ? 1.0f : 1.0f - static_cast<float>(m_hearts) / kDragonHearts;
    const float to = m_path.distanceAt(m_course->to);
    return held((m_along - m_from) / (std::max)(1.0f, to - m_from), 0.0f, 1.0f);
}

float QuestGame::hour() const
{
    if (!beaten())
        return m_course->hour;
    const float at = m_course->hour + (30.2f - m_course->hour) * eased(sinceBeaten() / 9.0f);
    return at >= 24.0f ? at - 24.0f : at;
}

//************************************************************************
//
// * The way: the track as the points are set, and how fast it is ridden
//========================================================================
void QuestGame::route()
{
    CTrack track;
    track.points = QuestCourse::points(m_stage, m_ways);
    m_path.build(track);
    // the great drops of it
    m_drops.clear();
    const float from = m_path.distanceAt(m_course->from), to = m_path.distanceAt(m_course->to);
    float top = from, high = m_path.place(from).at.y, bottom = from, low = high;
    for (float at = from; at <= to; at += kEveryPlace)
    {
        const float y = m_path.place(at).at.y;
        if (y < low)
        {
            low = y;
            bottom = at;
        }
        // (over when it climbs again)
        if (y > low + 6.0f || at + kEveryPlace > to)
        {
            if (high - low >= 32.0f)
                m_drops.push_back({top, bottom, high - low});
            top = bottom = at;
            high = low = y;
        }
        else if (y >= high)
        {
            high = low = y;
            top = bottom = at;
        }
    }
}

// How fast the train will be along a path, every kEveryPlace units.
std::vector<float> QuestGame::speedsOn(const RidePath &path, float from, float to, float slowest)
{
    std::vector<float> out;
    float v = slowest;
    for (float at = 0.0f; at <= path.length() + kEveryPlace; at += kEveryPlace)
    {
        out.push_back(v);
        if (at < from || at > to)
            continue;
        const float slope = path.place(at).forward.y;
        const float square = v * v - 2.0f * kEveryPlace * (kPull * slope + kDrag * v * v);
        v = held(sqrtf((std::max)(0.0f, square)), slowest, kFastest);
    }
    return out;
}

void QuestGame::start(int stage, unsigned int seed, const Solid &solid, int tired)
{
    *this = QuestGame();
    m_stage = stage;
    m_course = &QuestCourse::course(stage);
    m_over = false;
    // the boards are always the same ones; what is in the way is not
    m_random = 7919u * m_course->layout + 1u;
    const size_t forks = m_course->forks.size();
    for (int side = 0; side < 2; ++side)
    {
        CTrack track;
        track.points = QuestCourse::points(stage, side == 0 ? 0u : ~0u);
        m_sides[side].build(track);
    }
    plan(solid);
    m_random = seed * 2654435761u + 1u;
    for (size_t i = 0; i < forks; ++i)
    {
        ForkState f;
        f.blocked = roll(2);
        f.danger = stage == QuestCourse::kLast ? QuestProps::kBurning : roll(QuestProps::kDangers);
        f.shown = stage != QuestCourse::kLast;
        m_forks.push_back(f);
        if (roll(2) == 1)
            m_ways |= 1u << i;
    }
    // the very first one has to be changed: that is how it is learnt
    if (stage == 0)
        m_ways = (m_ways & ~1u) | static_cast<unsigned int>(m_forks[0].blocked);
    route();
    m_from = m_along = m_path.distanceAt(m_course->from);
    m_toldTo = m_from - 10.0f;
    m_hearts = (std::max)(kDragonHearts / 4, kDragonHearts - tired);
    say(m_course->line);
}

//************************************************************************
//
// * Where the boards stand
//========================================================================
void QuestGame::plan(const Solid &solid)
{
    // the ride in pieces: up to a fork, its two ways, on to the next
    std::vector<Piece> pieces;
    float from = m_course->from;
    const bool last = m_stage == QuestCourse::kLast;
    const float usual = last ? 5.5f : 2.5f - 0.15f * static_cast<float>(m_stage);
    for (size_t i = 0; i <= m_course->forks.size(); ++i)
    {
        Piece before;
        before.from = from;
        before.to = i < m_course->forks.size() ? m_course->forks[i].from() + 0.5f : m_course->to;
        before.every = usual;
        pieces.push_back(before);
        if (i == m_course->forks.size())
            break;
        const Fork &fork = m_course->forks[i];
        for (int side = 0; side < 2; ++side)
        {
            const Sign sign = side == 0 ? fork.left : fork.right;
            Piece way;
            way.fork = static_cast<int>(i);
            way.side = side;
            way.from = fork.from() + 1.4f;
            way.to = fork.to();
            way.every = sign == Sign::Bow ? 1.7f : (sign == Sign::Camera ? 3.2f : usual);
            way.gold = sign == Sign::Bow;
            way.fast = sign == Sign::Speed;
            pieces.push_back(way);
        }
        from = fork.to();
    }
    for (int side = 0; side < 2; ++side)
    {
        const RidePath &path = m_sides[side];
        const std::vector<float> speeds =
            speedsOn(path, path.distanceAt(m_course->from), path.distanceAt(m_course->to),
                     m_course->slowest);
        for (const Piece &piece : pieces)
        {
            if (piece.fork < 0 ? side == 1 : piece.side != side)
                continue;
            float at = path.distanceAt(piece.from) + (piece.from == m_course->from ? 85.0f : 12.0f);
            const float to = path.distanceAt(piece.to) - 25.0f;
            while (at < to)
            {
                const float speed = speeds[static_cast<size_t>(at / kEveryPlace)];
                // (nothing to shoot where there is a picture to take)
                bool busy = false;
                for (const Sight &sight : m_course->sights)
                {
                    const float ahead = path.distanceAt(sight.u) - at;
                    busy = busy || (ahead > -0.2f * speed && ahead < 1.3f * speed);
                }
                const size_t before = m_targets.size();
                if (!busy)
                    layGroup(path, speeds, piece, at, solid);
                // (hardly room for any there: soon again)
                const bool any = m_targets.size() > before + 1;
                at += (any ? piece.every : 0.4f) * speed * rolled(0.85f, 1.15f);
            }
        }
    }
    // how close the train comes to what there is to photograph
    for (const Sight &sight : m_course->sights)
    {
        float closest = 1000.0f;
        for (const RidePath &path : m_sides)
        {
            const float middle = path.distanceAt(sight.u);
            for (float at = middle - 130.0f; at < middle + 60.0f; at += 4.0f)
            {
                const RidePath::Place place = path.place(at);
                const Pnt3f eye = eyeAt(place), to = sum(sight.at, eye, -1.0f);
                const float away = lengthOf(to);
                if (dot(to, place.forward) > 0.35f * away)
                    closest = (std::min)(closest, away);
            }
        }
        m_closest.push_back(closest);
    }
}

// A handful of boards that belong together, about there.
void QuestGame::layGroup(const RidePath &path, const std::vector<float> &speeds, const Piece &piece,
                         float along, const Solid &solid)
{
    const float speed = speeds[static_cast<size_t>(along / kEveryPlace)];
    const float s = roll(2) == 0 ? -1.0f : 1.0f;
    const float slope = path.place(along).forward.y;
    // on the way up a crystal, now and then
    // (the current under the sea has them everywhere, but fewer)
    const bool climbs = slope > 0.1f || piece.fast, current = m_course->slowest > 30.0f;
    if ((climbs || current) && roll(current ? 8 : 4) == 0 &&
        lay(path, piece, along, speed, 0.0f, 13.0f, Board::Boost, solid))
        return;
    const int kind = roll(10);
    if (piece.gold && kind < 4)
    {
        for (int i = 0; i < 3; ++i)
            lay(path, piece, along + 0.45f * speed * static_cast<float>(i), speed,
                s * (13.0f + 2.0f * static_cast<float>(i)), 4.0f + 3.0f * static_cast<float>(i),
                Board::Gold, solid);
        return;
    }
    if (m_stage > 0 && kind < 3)
    {
        // a crate among boards: one shot for them all
        if (lay(path, piece, along, speed, s * 19.0f, 6.0f, Board::Tnt, solid))
        {
            lay(path, piece, along, speed, s * 13.0f, 9.0f, Board::Plain, solid);
            lay(path, piece, along, speed, s * 25.0f, 9.0f, Board::Plain, solid);
            lay(path, piece, along, speed, s * 19.0f, 13.0f, Board::Plain, solid);
        }
        return;
    }
    if (kind < 5)
    {
        // an arch the train goes through
        lay(path, piece, along, speed, 11.0f, 5.0f, Board::Plain, solid);
        lay(path, piece, along, speed, 0.0f, 14.0f, m_stage > 1 ? Board::Gold : Board::Plain,
            solid);
        lay(path, piece, along, speed, -11.0f, 5.0f, Board::Plain, solid);
        return;
    }
    if (kind < 7)
    {
        const float out = rolled(15.0f, 20.0f);
        lay(path, piece, along, speed, s * out, rolled(4.0f, 10.0f), Board::Moving, solid);
        if (m_stage > 1)
            lay(path, piece, along + 0.5f * speed, speed, -s * out, rolled(4.0f, 10.0f),
                Board::Moving, solid);
        return;
    }
    // a row of them, each a little higher, or from side to side
    const bool sides = kind == 9;
    for (int i = 0; i < 3; ++i)
    {
        const float n = static_cast<float>(i);
        const float side = sides && i % 2 == 1 ? -s : s;
        lay(path, piece, along + (sides ? 0.6f : 0.4f) * speed * n, speed, side * (12.0f + n),
            4.0f + 2.5f * n, i == 2 && roll(3) == 0 ? Board::Gold : Board::Plain, solid);
    }
}

// One board, if it can be seen for a while before the train passes it.
bool QuestGame::lay(const RidePath &path, const Piece &piece, float along, float speed, float left,
                    float up, Board board, const Solid &solid)
{
    if (along > path.distanceAt(piece.to) - 8.0f)
        return false;
    Target t;
    t.board = board;
    t.radius = board == Board::Gold ? 2.5f : (board == Board::Plain ? 3.1f : 3.3f);
    t.u = path.parameter(along);
    t.fork = piece.fork;
    t.side = piece.side;
    const RidePath::Place here = path.place(along);
    const Pnt3f from = path.place(along - 1.3f * speed).at;
    bool free = false;
    // (higher where it would stand in something)
    for (int attempt = 0; attempt < 6 && !free; ++attempt)
    {
        t.middle = beside(here, left, up + 5.0f * static_cast<float>(attempt));
        t.frame = facing(t.middle, from.x - t.middle.x, from.z - t.middle.z);
        free = true;
        for (const float x : {-1.2f, 0.0f, 1.2f})
            for (const float y : {-1.2f, 0.0f, 1.2f})
                free = free && !solid(t.frame.point(x * t.radius, y * t.radius, 0.0f));
        for (const float before : {0.7f, 1.4f, 2.0f})
            free = free && clear(eyeAt(path.place(along - before * speed)), t.middle, solid, 2.5f);
        // not in the way of any track
        for (const RidePath &side : m_sides)
            for (float at = -30.0f; free && at <= 30.0f; at += 3.0f)
            {
                const Pnt3f p = side.place(side.distanceAt(t.u) + at).at;
                free = apart(Pnt3f(p.x, p.y + 3.0f, p.z), t.middle) > t.radius + 4.0f;
            }
    }
    if (!free)
        return false;
    t.at = t.middle;
    m_targets.push_back(t);
    return true;
}

bool QuestGame::standing(const Target &t) const
{
    return t.hitAt < 0.0f && (t.fork < 0 || side(t.fork) == t.side);
}

//************************************************************************
//
// * The forks
//========================================================================
int QuestGame::nextFork() const
{
    const float u = m_path.parameter(m_along);
    for (size_t i = 0; i < m_forks.size(); ++i)
        if (m_forks[i].taken < 0 && u < m_course->forks[i].from())
            return static_cast<int>(i);
    return -1;
}

float QuestGame::untilFork() const
{
    const int i = nextFork();
    if (i < 0)
        return 1000.0f;
    const float at = m_path.distanceAt(m_course->forks[static_cast<size_t>(i)].from());
    return (at - m_along) / (std::max)(10.0f, m_speed);
}

void QuestGame::steer(int wanted)
{
    const int i = nextFork();
    if (i < 0 || m_over || side(i) == wanted)
        return;
    m_ways ^= 1u << i;
    m_events.push_back(Event::Steer);
    route(); // (as long as before up to where the train is)
}

void QuestGame::pilot()
{
    const int i = nextFork();
    if (i < 0 || untilFork() > 2.5f)
        return;
    const Fork &fork = m_course->forks[static_cast<size_t>(i)];
    if (fork.danger())
        steer(1 - m_forks[static_cast<size_t>(i)].blocked);
    else
        steer(fork.left == Sign::Camera ? 0 : 1);
}

void QuestGame::meetForks()
{
    const float u = m_path.parameter(m_along);
    for (size_t i = 0; i < m_forks.size(); ++i)
    {
        const Fork &fork = m_course->forks[i];
        ForkState &f = m_forks[i];
        if (u < fork.from() || u > fork.to() + 1.0f)
            continue;
        if (f.taken < 0)
            f.taken = side(static_cast<int>(i));
        if (f.met || u < 0.5f * (fork.from() + fork.to()))
            continue;
        f.met = true;
        f.metAt = m_seconds;
        if (!fork.danger())
            continue;
        if (f.taken == f.blocked)
        {
            ++m_wrongWays;
            m_speed *= 0.5f;
            blow(m_stage == QuestCourse::kLast ? "BURNT!" : "CRASH!", Event::Crash);
            continue;
        }
        ++m_rightWays;
        ++m_row;
        m_rowAt = m_seconds;
        won(sum(m_path.place(m_along + 14.0f).at, Pnt3f(0.0f, 7.0f, 0.0f), 1.0f), 50);
        m_events.push_back(Event::RightWay);
        if (dragonHere())
        {
            m_fireUntil = m_seconds + 8.0f;
            say("FIRE ARROWS! x2");
        }
        else
            say("RIGHT WAY!");
    }
}

void QuestGame::blow(const char *text, Event event)
{
    m_row = 0;
    m_blowAt = m_seconds;
    say(text, false);
    m_events.push_back(event);
}

//************************************************************************
//
// * The ride
//========================================================================
void QuestGame::move(float seconds)
{
    const float whole = m_path.length();
    const float end = m_path.distanceAt(m_course->to);
    const bool round = m_stage == QuestCourse::kLast;
    const float since = m_seconds - kWaits;
    // out of the station, and pushed for a moment by a crystal
    const float chain = held(9.0f * since, 0.0f, m_course->slowest);
    const bool pushed = m_seconds - m_boostAt < kBoostTime;
    for (float done = 0.0f; done < seconds; done += kStep)
    {
        const float dt = (std::min)(kStep, seconds - done);
        const float slope = m_path.place(m_along).forward.y;
        m_speed -= (kPull * slope + kDrag * m_speed * m_speed) * dt;
        if (pushed)
            m_speed += kBoost / kBoostTime * dt;
        m_speed = held(m_speed, chain, kFastest);
        const float left = end - m_along;
        if (!round && left < 160.0f)
            m_speed = (std::min)(m_speed, 2.5f + sqrtf(2.0f * kBrakes * (std::max)(0.0f, left)));
        // home: the last ride rolls out where it is
        if (beaten())
            m_speed = (std::min)(m_speed, 3.0f + 5.0f * (std::max)(0.0f, kOutro - sinceBeaten()));
        if (m_over)
            m_speed = 0.0f;
        m_along += m_speed * dt;
        if (round && m_along >= whole)
        {
            m_along -= whole;
            lapDone();
        }
        if (!round && m_along >= end)
        {
            m_along = end;
            m_speed = 0.0f;
            break;
        }
    }
    m_topSpeed = (std::max)(m_topSpeed, m_speed);
    for (const Drop &drop : m_drops)
    {
        const float now = m_along;
        if (drop.top > m_toldTo + 6.0f && now > drop.top && now < drop.top + 40.0f)
        {
            char text[32];
            snprintf(text, sizeof text, "DROP  %.0f m", static_cast<double>(drop.height) * 0.5);
            say(text);
            m_events.push_back(Event::Drop);
            m_biggestDrop = (std::max)(m_biggestDrop, drop.height);
            won(sum(m_path.place(now + 30.0f).at, Pnt3f(0.0f, 6.0f, 0.0f), 1.0f),
                10 * static_cast<int>(drop.height * 0.1f), false);
            m_toldTo = drop.top;
        }
    }
}

// The last ride goes round until it is decided: all is as at first again.
void QuestGame::lapDone()
{
    for (Target &t : m_targets)
        t.hitAt = -1.0f;
    for (size_t i = 0; i < m_forks.size(); ++i)
    {
        m_forks[i] = ForkState();
        m_forks[i].blocked = roll(2);
        m_forks[i].danger = QuestProps::kBurning;
    }
    m_toldTo = -10.0f;
}

void QuestGame::advance(float seconds, const Solid &solid)
{
    if (m_path.empty())
        return;
    m_seconds += seconds;
    if (m_seconds > kWaits)
    {
        move(seconds);
        meetForks();
    }
    if (m_row > 0 && m_seconds - m_rowAt > kRowHolds)
        m_row = 0;
    for (Target &t : m_targets)
        if (t.board == Board::Moving && t.hitAt < 0.0f)
        {
            t.at = sum(t.middle, t.frame.side, 5.0f * sinf(1.6f * m_seconds + 3.0f * t.u));
            t.frame.at = t.at;
        }
    m_arrows.erase(
        std::remove_if(m_arrows.begin(), m_arrows.end(),
                       [&](const Arrow &a) { return m_seconds > a.shotAt + a.takes + 0.4f; }),
        m_arrows.end());
    m_marks.erase(std::remove_if(m_marks.begin(), m_marks.end(),
                                 [&](const Mark &m) { return m_seconds > m.since + 1.0f; }),
                  m_marks.end());
    if (m_stage == QuestCourse::kLast)
        fight(seconds, solid);
    if (m_over)
        return;
    const bool home = m_stage == QuestCourse::kLast ? sinceBeaten() > kOutro
                                                    : m_along >= m_path.distanceAt(m_course->to);
    if (home)
    {
        m_over = true;
        m_overAt = m_seconds;
        m_events.push_back(Event::Arrived);
    }
}

//************************************************************************
//
// * The dragon
//========================================================================
void QuestGame::fight(float seconds, const Solid &solid)
{
    if (m_dragonFrom < 0.0f)
    {
        if (m_seconds < kDragonComes)
            return;
        m_dragonFrom = m_seconds;
        m_spitAt = m_seconds + 5.0f;
        m_dragon.at = sum(m_path.place(m_along + 230.0f).at, Pnt3f(0.0f, 90.0f, 0.0f), 1.0f);
        m_dragonHigh = m_dragon.at.y;
        say("THE DRAGON!", false);
        m_events.push_back(Event::Roar);
    }
    // the way it burns is seen some time before the train is there
    const int next = nextFork();
    if (dragonHere() && next >= 0 && untilFork() < 6.5f &&
        !m_forks[static_cast<size_t>(next)].shown)
    {
        m_forks[static_cast<size_t>(next)].shown = true;
        m_events.push_back(Event::Roar);
    }
    // ahead of the train, then beside it, ahead, on the other side
    const float t = m_seconds - m_dragonFrom;
    const int turn = static_cast<int>(t / 9.0f) % 4;
    const float ahead = flown() ? 120.0f : (turn % 2 == 0 ? 56.0f : 36.0f);
    const float aside = turn % 2 == 0 ? 17.0f * sinf(0.8f * t) : (turn == 1 ? 30.0f : -30.0f);
    const RidePath::Place there = m_path.place(m_along + ahead);
    Pnt3f wanted = beside(there, aside, 0.0f);
    float high = there.at.y + 13.0f + 4.0f * sinf(1.3f * t);
    for (int i = 0; i < 14 && solid(Pnt3f(wanted.x, high - 5.0f, wanted.z)); ++i)
        high += 5.0f;
    const bool leaves = m_over && !beaten();
    if (leaves)
        high += 260.0f;
    m_dragonHigh += (high - m_dragonHigh) * (1.0f - expf(-(leaves ? 0.5f : 2.6f) * seconds));
    wanted.y = m_dragonHigh;
    const float close = 1.0f - expf(-(beaten() ? 0.2f : 2.4f) * seconds);
    m_dragon.at = sum(m_dragon.at, sum(wanted, m_dragon.at, -1.0f), close);
    if (beaten())
        m_dragon.at.y -= 16.0f * seconds;
    const Pnt3f train = m_path.place(m_along).at, at = m_dragon.at;
    m_dragon = facing(at, train.x - at.x, train.z - at.z);
    m_dragon = m_dragon.turned(24.0f * cosf(0.8f * t))
                   .pitched(held(train.y + 3.0f - at.y, -30.0f, 30.0f) * 0.5f);
    if (beaten())
        m_dragon = m_dragon.rolled(240.0f * sinceBeaten());
    // its fire: more of it the more it is hurt
    if (dragonHere() && !flown() && m_seconds >= m_spitAt)
        spit();
    const Frame front = frameOf(m_path.place(m_along + 5.0f));
    for (Ball &ball : m_balls)
    {
        if (ball.hitAt >= 0.0f)
            continue;
        const float part = (m_seconds - ball.since) / kFlight;
        const Pnt3f to = front.point(ball.x, ball.y, 0.0f);
        ball.at = sum(ball.from, sum(to, ball.from, -1.0f), held(part, 0.0f, 1.0f));
        ball.at.y += 14.0f * part * (1.0f - part);
        if (part >= 1.0f)
        {
            ball.hitAt = m_seconds;
            if (dragonHere())
                blow("OUCH!", Event::Burn);
        }
    }
    m_balls.erase(std::remove_if(
                      m_balls.begin(), m_balls.end(),
                      [&](const Ball &b) { return b.hitAt >= 0.0f && m_seconds > b.hitAt + 0.8f; }),
                  m_balls.end());
    if (dragonHere() && m_seconds - m_dragonFrom > kFight)
    {
        say("IT GOT AWAY", false);
        m_over = true;
        m_overAt = m_seconds;
    }
}

void QuestGame::spit()
{
    const bool furious = m_hearts * 3 < kDragonHearts, hurt = m_hearts * 3 < 2 * kDragonHearts;
    Ball ball;
    ball.from = ball.at = m_dragon.point(0.0f, 1.5f, 9.0f);
    ball.x = rolled(-2.5f, 2.5f);
    ball.y = rolled(2.5f, 5.0f);
    ball.since = m_seconds;
    m_balls.push_back(ball);
    if (--m_toSpit > 0)
    {
        m_spitAt = m_seconds + 0.5f;
        return;
    }
    m_toSpit = furious ? 3 : (hurt ? 2 : 1);
    m_spitAt = m_seconds + (furious ? 3.6f : 4.6f);
}

void QuestGame::hurt(int hearts)
{
    if (!dragonHere() || flown())
        return;
    const int before = m_hearts;
    m_hearts -= hearts;
    m_hurtAt = m_seconds;
    if (m_hearts > 0)
    {
        for (const int third : {kDragonHearts / 3, 2 * kDragonHearts / 3})
            if (before > third && m_hearts <= third)
            {
                m_awayUntil = m_seconds + 6.0f;
                m_spitAt = m_awayUntil + 2.0f;
                say(third == kDragonHearts / 3 ? "NOW IT IS FURIOUS!" : "IT FLIES AHEAD!", false);
                m_events.push_back(Event::Roar);
            }
        return;
    }
    m_hearts = 0;
    m_beatenAt = m_seconds;
    // the sooner the better
    won(m_dragon.at,
        500 + 70 * static_cast<int>((std::max)(0.0f, m_dragonFrom + kFight - m_seconds)), false);
    say("THE DRAGON IS BEATEN!");
    m_events.push_back(Event::Beaten);
}

//************************************************************************
//
// * The button
//========================================================================
Pnt3f QuestGame::sightAt(int sight) const
{
    return sightFrame(sight).at;
}

Frame QuestGame::sightFrame(int sight) const
{
    const Sight &s = m_course->sights[static_cast<size_t>(sight)];
    Frame f = facing(s.at, s.towardX, s.towardZ);
    const float t = m_seconds;
    switch (s.subject)
    {
    case Subject::Balloon:
        f.at.y += 2.5f * sinf(0.7f * t);
        break;
    case Subject::Raft:
    case Subject::Ship:
        f.at.y += 0.5f * sinf(1.3f * t);
        f = f.rolled(4.0f * sinf(0.9f * t));
        break;
    case Subject::Eagle:
        // round and round
        f = facing(Pnt3f(s.at.x + 11.0f * cosf(0.8f * t), s.at.y + 2.0f * sinf(1.1f * t),
                         s.at.z + 11.0f * sinf(0.8f * t)),
                   -sinf(0.8f * t), cosf(0.8f * t))
                .rolled(-18.0f);
        break;
    case Subject::Turtle:
    case Subject::Whale:
        f = f.moved(0.0f, 1.5f * sinf(0.6f * t), 6.0f * sinf(0.25f * t));
        break;
    case Subject::Shadow:
        f = f.moved(14.0f * sinf(0.5f * t), 5.0f * sinf(0.9f * t), 0.0f)
                .turned(20.0f * cosf(0.5f * t));
        break;
    case Subject::Leap: {
        // up, over and in again, all the while
        const float leap = 0.2f * t - floorf(0.2f * t);
        f = f.moved(0.0f, 92.0f * leap * (1.0f - leap) - 6.0f, 34.0f * (leap - 0.5f))
                .pitched(48.0f - 96.0f * leap);
        break;
    }
    default:
        break;
    }
    return f;
}

QuestGame::Sighted QuestGame::sighted(const Pnt3f &eye, const Pnt3f &way, const Solid &solid) const
{
    Sighted found;
    float least = kForgive, away = 0.0f;
    const auto nearest = [&](const Pnt3f &at, float radius) {
        const float off = offBy(eye, way, at, away) - atanf(radius / (std::max)(1.0f, away));
        if (off >= least || away > kReach || !clear(eye, at, solid, radius + 0.5f))
            return false;
        least = off;
        return true;
    };
    for (size_t i = 0; i < m_balls.size(); ++i)
        if (m_balls[i].hitAt < 0.0f && nearest(m_balls[i].at, 2.6f))
        {
            found = Sighted();
            found.ball = static_cast<int>(i);
            found.away = away;
        }
    if (found.ball >= 0)
        return found; // (what comes at one is the first to go)
    for (size_t i = 0; i < m_targets.size(); ++i)
        if (standing(m_targets[i]) && nearest(m_targets[i].at, m_targets[i].radius))
        {
            found = Sighted();
            found.target = static_cast<int>(i);
            found.away = away;
        }
    if (dragonHere() && !flown() && nearest(m_dragon.at, kDragonRadius))
    {
        found = Sighted();
        found.dragon = true;
        found.away = away;
    }
    if (found.shot())
        return found;
    float best = 0.0f;
    for (size_t i = 0; i < m_course->sights.size(); ++i)
    {
        const float radius = m_course->sights[i].radius;
        const Pnt3f at = sightAt(static_cast<int>(i));
        const float off = offBy(eye, way, at, away);
        if (away > kPictureReach || off > kPictureCone + atanf(radius / (std::max)(1.0f, away)) ||
            !clear(eye, at, solid, radius))
            continue;
        // as large as it can get, and in the middle
        const float large = held(1.2f * m_closest[i] / away, 0.0f, 1.0f);
        const float middle = 1.0f - held(off / 0.4f, 0.0f, 1.0f);
        const float quality = 0.62f * large + 0.38f * middle;
        if (quality <= best)
            continue;
        best = quality;
        found.sight = static_cast<int>(i);
        found.stars = quality > 0.8f ? 3 : (quality > 0.6f ? 2 : 1);
        found.away = away;
    }
    return found;
}

void QuestGame::hitTarget(size_t which, float after)
{
    Target &t = m_targets[which];
    t.hitAt = m_seconds + after;
    ++m_row;
    ++m_hits;
    m_rowAt = m_seconds;
    won(t.at, kPoints[static_cast<int>(t.board)]);
    hurt(1); // (whatever is hit in the fight does)
    if (t.board == Board::Boost)
    {
        m_boostAt = m_seconds;
        say("BOOST!");
        m_events.push_back(Event::Boost);
        return;
    }
    if (t.board != Board::Tnt)
    {
        m_events.push_back(Event::Hit);
        return;
    }
    m_events.push_back(Event::Boom);
    const Pnt3f middle = t.at;
    for (size_t i = 0; i < m_targets.size(); ++i)
        if (i != which && standing(m_targets[i]) && apart(m_targets[i].at, middle) < 15.0f)
            hitTarget(i, after + 0.15f);
}

bool QuestGame::press(const Pnt3f &eye, const Pnt3f &way, const Solid &solid, bool holding)
{
    if (m_over)
        return false;
    Sighted on = sighted(eye, way, solid);
    if (on.sight >= 0)
    {
        if (holding)
            return false;
        m_events.push_back(Event::Picture);
        int &kept = m_pictures[on.sight];
        if (on.stars > kept)
        {
            won(sightAt(on.sight), kPicturePoints[on.stars] - kPicturePoints[kept], false);
            kept = on.stars;
        }
        ++m_row;
        m_rowAt = m_seconds;
        say(on.stars == 3 ? "PERFECT PICTURE!" : (on.stars == 2 ? "GOOD PICTURE" : "GOT IT"));
        return true;
    }
    Pnt3f to;
    if (on.ball >= 0)
        to = m_balls[static_cast<size_t>(on.ball)].at;
    else if (on.dragon)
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
    a.from = Pnt3f(eye.x, eye.y - 0.9f, eye.z);
    a.to = to;
    a.shotAt = m_seconds;
    a.takes = (std::max)(0.05f, on.away / kArrowSpeed);
    a.fire = fireLeft() > 0.0f;
    m_arrows.push_back(a);
    m_events.push_back(Event::Shot);
    if (!on.shot())
        return false;
    if (on.target >= 0)
    {
        hitTarget(static_cast<size_t>(on.target), a.takes);
        return true;
    }
    ++m_row;
    ++m_hits;
    m_rowAt = m_seconds;
    m_events.push_back(Event::Hit);
    if (on.ball >= 0)
    {
        m_balls[static_cast<size_t>(on.ball)].hitAt = m_seconds;
        won(to, 15);
        hurt(2); // (its own fire)
    }
    else
    {
        won(to, 5, false);
        hurt(open() || fireLeft() > 0.0f ? 2 : 1);
    }
    return true;
}

bool QuestGame::wish(const Pnt3f &eye, const Pnt3f &forward, const Solid &solid, Pnt3f &way) const
{
    float best = 0.0f;
    const auto want = [&](const Pnt3f &at, float weight, float radius, float reach) {
        const Pnt3f to = sum(at, eye, -1.0f);
        const float away = lengthOf(to);
        if (away > reach || away < 4.0f || dot(to, forward) < 0.3f * away)
            return;
        const float good = weight * (0.4f + dot(to, forward) / away) / (30.0f + away);
        if (good <= best || !clear(eye, at, solid, radius))
            return;
        best = good;
        way = to;
        way.normalize();
    };
    for (const Ball &ball : m_balls)
        if (ball.hitAt < 0.0f)
            want(ball.at, 9.0f, 3.0f, 60.0f);
    for (size_t i = 0; i < m_course->sights.size(); ++i)
        if (m_pictures[i] < 3)
            want(sightAt(static_cast<int>(i)), 8.0f, m_course->sights[i].radius,
                 1.6f * m_closest[i]);
    for (const Target &t : m_targets)
        if (standing(t))
            want(t.at, t.board == Board::Tnt || t.board == Board::Gold ? 1.5f : 1.0f, 3.0f, 130.0f);
    if (dragonHere() && !flown())
        want(m_dragon.at, 3.0f, 8.0f, 200.0f);
    return best > 0.0f;
}

//************************************************************************
//
// * What all this looks like
//========================================================================
// The ways not taken: the window's own track is the one the points are set
// to, these are the rails beside it.
void QuestGame::layRails(std::vector<Prop> &out) const
{
    const Prop wood = paint({116, 82, 50}), post = paint({134, 98, 62});
    const Prop iron = paint({204, 208, 216}, 0.0f, Materials::Steel);
    constexpr float kPiece = 4.0f;
    const Pnt3f train = m_path.place(m_along).at;
    for (size_t i = 0; i < m_forks.size(); ++i)
    {
        const Fork &fork = m_course->forks[i];
        const int here = side(static_cast<int>(i));
        const RidePath &other = m_sides[1 - here], &own = m_sides[here];
        const float from = other.distanceAt(fork.from()), to = other.distanceAt(fork.to());
        if (apart(other.place(0.5f * (from + to)).at, train) > 420.0f)
            continue;
        Frame last;
        bool drawn = false;
        const int pieces = static_cast<int>((to - from) / kPiece);
        for (int k = 0; k <= pieces; ++k)
        {
            const float at = from + kPiece * static_cast<float>(k);
            const Frame f = frameOf(other.place(at));
            // where the two are one, it is the other's
            const float beyond = apart(own.place(own.distanceAt(other.parameter(at))).at, f.at);
            const bool now = beyond > 3.0f;
            if (now && drawn)
                rails(out, wood, iron, last, f);
            if (now && k % 5 == 0 && f.at.y > 0.0f)
                box(out, post, facing(f.at, f.forward.x, f.forward.z), 0.0f,
                    -0.5f * (std::min)(f.at.y + 6.0f, 34.0f) - 0.3f, 0.0f, 1.0f,
                    (std::min)(f.at.y + 6.0f, 34.0f), 1.0f);
            last = f;
            drawn = now;
        }
    }
}

void QuestGame::layForks(std::vector<Prop> &out) const
{
    using QuestProps::Board;
    const Pnt3f train = m_path.place(m_along).at;
    for (size_t i = 0; i < m_forks.size(); ++i)
    {
        const Fork &fork = m_course->forks[i];
        const ForkState &f = m_forks[i];
        const float from = m_path.distanceAt(fork.from()) + 4.0f;
        if (apart(m_path.place(from).at, train) > 430.0f)
            continue;
        if (f.shown && f.taken < 0)
        {
            const auto board = [&](int side_) {
                switch (side_ == 0 ? fork.left : fork.right)
                {
                case Sign::Bow:
                    return Board::Bow;
                case Sign::Camera:
                    return Board::Camera;
                case Sign::Speed:
                    return Board::Speed;
                default:
                    return f.blocked == side_ ? Board::Stop : Board::Go;
                }
            };
            QuestProps::gate(out, frameOf(m_path.place(from)), board(0), board(1), m_seconds);
        }
        if (!fork.danger() || !f.shown)
            continue;
        const RidePath &blocked = m_sides[f.blocked == 0 ? 0 : 1];
        const float middle = blocked.distanceAt(0.5f * (fork.from() + fork.to()));
        const Frame there = frameOf(blocked.place(middle + 3.0f));
        const float since = m_seconds - f.metAt;
        if (f.met && f.taken == f.blocked)
            burst(out, there.moved(0.0f, 3.0f, 0.0f).at, since, 1.2f, 40, 40.0f, 2.4f,
                  static_cast<int>(i) + 40, kFireColours, 3, 1.1f);
        else
        {
            QuestProps::danger(out, f.danger, there, m_seconds);
            if (f.danger == QuestProps::kBurning)
                for (const float at : {-16.0f, 14.0f, 28.0f})
                    QuestProps::danger(out, f.danger, frameOf(blocked.place(middle + at)),
                                       m_seconds + at);
        }
    }
}

// What flies past: the wind, the fire works.
void QuestGame::laySparks(std::vector<Prop> &out) const
{
    if (m_speed > 42.0f)
    {
        const Prop white = paint({240, 246, 255}, 0.7f);
        const float strong = held((m_speed - 42.0f) / 20.0f, 0.2f, 1.0f);
        for (int i = 0; i < 10; ++i)
        {
            const float n = static_cast<float>(i);
            const float gone = m_along * 0.011f + 0.37f * n;
            const float ahead = 70.0f * (1.0f - (gone - floorf(gone)));
            const float a = 2.4f * n + floorf(gone);
            const Frame f = frameOf(m_path.place(m_along + 6.0f + ahead));
            box(out, white, f, 10.0f * cosf(a), 5.0f + 7.0f * sinf(a), 0.0f, 0.07f, 0.07f,
                9.0f * strong);
        }
    }
    if (!beaten())
        return;
    const Colour colours[][3] = {{{255, 220, 120}, {255, 160, 60}, {255, 255, 255}},
                                 {{120, 200, 255}, {90, 120, 255}, {255, 255, 255}},
                                 {{255, 120, 190}, {220, 90, 255}, {255, 255, 255}},
                                 {{130, 255, 150}, {60, 220, 160}, {255, 255, 255}}};
    const float t = sinceBeaten();
    for (int i = 0; i < 5; ++i)
    {
        const float n = static_cast<float>(i);
        burst(out, m_dragon.point(7.0f * sinf(2.4f * n), 4.0f * n - 6.0f, 7.0f * cosf(2.4f * n)),
              t - 0.25f * n, 1.6f, 30, 60.0f, 2.6f, 900 + i, colours[i % 4], 3, 1.3f);
    }
    // over the sea on both sides, all the way home
    for (int i = 0; i < 26; ++i)
    {
        const float n = static_cast<float>(i), since = t - 1.6f - 0.6f * n;
        if (since < 0.0f || since > 2.0f)
            continue;
        const float along = m_along + 95.0f - m_speed * since;
        const float left = (i % 2 == 0 ? 1.0f : -1.0f) * (26.0f + 9.0f * static_cast<float>(i % 4));
        burst(out, beside(m_path.place(along), left, 34.0f + 5.0f * static_cast<float>(i % 5)),
              since, 2.0f, 34, 48.0f, 2.2f, 500 + i, colours[i % 4], 3, 1.4f);
    }
}

std::vector<Prop> QuestGame::boxes() const
{
    std::vector<Prop> out;
    if (m_path.empty())
        return out;
    const RidePath::Place here = m_path.place(m_along);
    layRails(out);
    layForks(out);
    const Colour splinters[3][3] = {{{226, 52, 44}, {250, 246, 236}, {96, 66, 40}},
                                    {{44, 116, 226}, {250, 246, 236}, {96, 66, 40}},
                                    {{255, 196, 40}, {255, 240, 170}, {255, 255, 255}}};
    const Colour ice[] = {{120, 240, 255}, {220, 252, 255}, {70, 150, 255}};
    for (const Target &t : m_targets)
    {
        if (apart(t.at, here.at) > 230.0f)
            continue;
        const bool there = t.hitAt < 0.0f || m_seconds < t.hitAt;
        if (there && t.fork >= 0 && side(t.fork) != t.side &&
            m_forks[static_cast<size_t>(t.fork)].taken >= 0)
            continue; // (out of reach now)
        const int seed = static_cast<int>(20.0f * t.u) + t.side;
        const float since = m_seconds - t.hitAt;
        switch (t.board)
        {
        case Board::Boost:
            if (there)
                QuestProps::crystal(out, t.frame, m_seconds);
            else
                burst(out, t.at, since, 0.9f, 26, 34.0f, 1.5f, seed, ice, 3, 1.2f);
            break;
        case Board::Tnt:
            if (there)
                QuestProps::tnt(out, t.frame, t.radius, m_seconds);
            else
                burst(out, t.at, since, 1.1f, 44, 60.0f, 3.0f, seed, kFireColours, 3, 1.2f);
            break;
        default: {
            const int look = static_cast<int>(t.board);
            if (there)
                target(out, t.frame, t.radius, static_cast<GameProps::Board>(look));
            else
                burst(out, t.at, since, 0.8f, 18, 26.0f, 1.4f, seed, splinters[look], 3, 0.8f);
        }
        }
    }
    for (size_t i = 0; i < m_course->sights.size(); ++i)
    {
        const Frame f = sightFrame(static_cast<int>(i));
        if (apart(f.at, here.at) < 420.0f)
            QuestProps::subject(out, m_course->sights[i].subject, f, m_seconds);
    }
    for (const float at : {m_course->from, m_course->to})
    {
        const Frame f = frameOf(m_path.place(m_path.distanceAt(at)));
        const bool home = at == m_course->to;
        // (the two are one where the ride goes all the way round)
        if (apart(f.at, here.at) < 420.0f && (home || m_course->to - m_course->from < 30.0f))
            QuestProps::station(out, facing(f.at, f.forward.x, f.forward.z), m_seconds, home);
    }
    for (const Arrow &a : m_arrows)
    {
        const float t = (std::min)(1.0f, (m_seconds - a.shotAt) / a.takes);
        const Pnt3f way = sum(a.to, a.from, -1.0f);
        // (not so near that it hides what is aimed at)
        const float least = (std::min)(1.0f, 14.0f / (std::max)(1.0f, lengthOf(way)));
        const Pnt3f tip = sum(a.from, way, least + (1.0f - least) * t);
        arrow(out, tip, way);
        if (a.fire)
        {
            Frame f;
            f.at = tip;
            box(out, paint({255, 150, 40}, 1.4f), f, 0.0f, 0.0f, 0.0f, 1.1f, 1.1f, 1.1f);
        }
    }
    for (const Ball &ball : m_balls)
    {
        Frame f;
        f.at = ball.at;
        if (ball.hitAt < 0.0f)
            QuestProps::fireball(out, f, 2.2f, m_seconds + ball.x);
        else
            burst(out, ball.at, m_seconds - ball.hitAt, 0.8f, 24, 30.0f, 1.7f,
                  static_cast<int>(10.0f * ball.since), kFireColours, 3, 1.2f);
    }
    if (m_dragonFrom >= 0.0f && (!beaten() || sinceBeaten() < 1.4f))
    {
        const size_t first = out.size();
        const float hurt = held(1.0f - (m_seconds - m_hurtAt) / 0.2f, 0.0f, 1.0f);
        dragon(out, m_dragon, m_seconds, hurt);
        light(out, first, 0.16f); // (or it is not seen against the night)
        if (open())
        {
            const float glows = 1.0f - (std::max)(0.0f, m_spitAt - m_seconds) / kGlows;
            QuestProps::fireball(out, m_dragon.moved(0.0f, 1.6f, 11.0f), 0.8f + 1.5f * glows,
                                 m_seconds);
        }
        enlarge(out, first, m_dragon.at, 1.25f);
    }
    laySparks(out);
    if (!m_over)
        QuestProps::nose(out, frameOf(here), boosted(), m_seconds);
    return out;
}

//************************************************************************
//
// * What is kept
//========================================================================
int QuestRecord::open() const
{
    int count = 1;
    while (count < QuestCourse::kStages && stars[count - 1] > 0)
        ++count;
    return count;
}

int QuestRecord::allStars() const
{
    int all = 0;
    for (const int n : stars)
        all += n;
    return all;
}

int QuestRecord::pages() const
{
    int all = 0;
    for (const int n : pictures)
        all += n > 0 ? 1 : 0;
    return all;
}

bool QuestRecord::add(const QuestGame &game)
{
    const int stage = game.stage();
    // (what was photographed is kept, however the ride went)
    for (int i = 0; i < QuestCourse::kPages; ++i)
    {
        int &page = pictures[stage * QuestCourse::kPages + i];
        page = (std::max)(page, game.pictureStars(i));
    }
    if (game.stars() == 0)
        return false;
    stars[stage] = (std::max)(stars[stage], game.stars());
    ended = ended || game.beaten();
    if (game.score() <= best[stage])
        return false;
    best[stage] = game.score();
    return true;
}

std::string QuestRecord::write() const
{
    std::ostringstream out;
    out << "quest 1\n";
    for (int i = 0; i < QuestCourse::kStages; ++i)
    {
        out << "ride " << i + 1 << ' ' << stars[i] << ' ' << best[i];
        for (int k = 0; k < QuestCourse::kPages; ++k)
            out << ' ' << pictures[i * QuestCourse::kPages + k];
        out << '\n';
    }
    if (ended)
        out << "ended\n";
    return out.str();
}

void QuestRecord::read(const std::string &text)
{
    *this = QuestRecord();
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line))
    {
        std::istringstream in(line);
        std::string word;
        in >> word;
        if (word == "ended")
            ended = true;
        int ride = 0, star = 0, points = 0;
        if (word != "ride" || !(in >> ride >> star >> points) || ride < 1 ||
            ride > QuestCourse::kStages)
            continue;
        stars[ride - 1] = (std::max)(0, (std::min)(3, star));
        best[ride - 1] = (std::max)(0, points);
        for (int k = 0; k < QuestCourse::kPages; ++k)
        {
            int page = 0;
            if (in >> page)
                pictures[(ride - 1) * QuestCourse::kPages + k] = (std::max)(0, (std::min)(3, page));
        }
    }
}
