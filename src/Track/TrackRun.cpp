/************************************************************************
     File:        TrackRun.cpp

     Comment:     See TrackRun.h.

*************************************************************************/

#include "TrackRun.h"

#include <math.h>

#include <algorithm>

#include "CanyonShape.h"
#include "TrackRenderer.H"
#include "TrainModel.h"

namespace
{

constexpr float kStep = 1.0f / 120.0f;

// The feel of it, all in one place.
constexpr float kStart = 1.6f; // sections: just past the wall
constexpr float kCruise = 25.0f, kFaster = 25.0f, kFasterOver = 5000.0f;
constexpr float kSlowest = 16.0f;
constexpr float kWeight = 8.0f; // what a slope takes and gives
constexpr float kMotor = 0.7f;
constexpr float kLeadUnits = 9.0f, kLeadSeconds = 0.28f; // the rails ahead of the train
constexpr float kSpring = 11.0f;                         // how fast a lane is changed
constexpr float kFirstRow = 75.0f, kWideGap = 58.0f, kNarrowGap = 34.0f; // units
constexpr float kHitSide = 3.3f, kHitUp = 3.0f; // from a block's middle: a little less than it is
constexpr float kReach = 3.6f;                  // of a crystal
constexpr float kPushEach = 2.0f;
constexpr float kSafeSeconds = 1.4f; // after a hit nothing more is lost

// A place to go through on the way round: the gate each ridge leaves open.
struct Way
{
    float along, radius, height; // along: sections
};
const Way kWays[] = {
    {0.50f, 197.0f, 34.0f}, {1.50f, 165.0f, 48.0f}, {2.34f, 185.0f, 36.0f},
    {2.68f, 145.0f, 36.0f}, {3.52f, 164.5f, 9.0f},  {4.36f, 166.0f, 44.0f},
    {4.72f, 165.0f, 22.0f}, {5.30f, 165.0f, 53.0f}, {5.62f, 134.0f, 44.0f},
};
constexpr int kWayCount = static_cast<int>(sizeof(kWays) / sizeof(kWays[0]));

Way wayAt(int index) // on and on, lap after lap
{
    const int lap = index / kWayCount;
    Way way = kWays[index % kWayCount];
    way.along += static_cast<float>(lap * CanyonShape::kSections);
    return way;
}

// The way between the gates: where it is `along` sections from the start.
void lineAt(float along, float &radius, float &height)
{
    const int lap = static_cast<int>(floorf(along / static_cast<float>(CanyonShape::kSections)));
    int next = (std::max)(0, lap * kWayCount);
    while (wayAt(next).along < along)
        ++next;
    const Way to = wayAt(next);
    const Way from = next > 0 ? wayAt(next - 1) : Way{-0.38f, 134.0f, 44.0f};
    const float t = (std::max)(0.0f, (along - from.along) / (to.along - from.along));
    const float s = t * t * (3.0f - 2.0f * t);
    radius = from.radius + (to.radius - from.radius) * s;
    height = from.height + (to.height - from.height) * s;
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

float sideOf(int lane)
{
    return static_cast<float>(lane - 1) * TrackRun::kLaneWide;
}

float upOf(int level)
{
    return static_cast<float>(level) * TrackRun::kLevelHigh;
}

// Units of the route in a section, there.
float unitsAt(float along)
{
    constexpr float kPiece = 0.002f;
    return (std::max)(20.0f,
                      apart(TrackRun::route(along), TrackRun::route(along + kPiece)) / kPiece);
}

} // namespace

Pnt3f TrackRun::route(float along, float side, float up)
{
    float radius = 0.0f, height = 0.0f;
    lineAt(along, radius, height);
    const float a = along * CanyonShape::stationAngle(1);
    // (the island's middle is on the right)
    return Pnt3f(cosf(a) * (radius - side), height + up, sinf(a) * (radius - side));
}

Pnt3f TrackRun::middleOf(float along, const Cell &cell)
{
    return route(along, sideOf(cell.lane), upOf(cell.level) + 2.2f);
}

TrackRun::TrackRun(unsigned int seed) : m_random(seed * 2654435761u + 1u)
{
    m_headAlong = kStart;
    m_speed = kSlowest;
    m_points.push_back(route(kStart));
    m_marks.push_back({kStart, 0.0f, 0.0f});
    m_train = 8.0f; // (its cars behind it on rails too)
    while (lastPlace() < m_train + 2.0f)
        lay();
    Row first;
    first.along = m_headAlong + (kFirstRow - kWideGap) / unitsAt(m_headAlong);
    first.passed = true; // (nothing in it: the ones after it are planned from it)
    m_rows.push_back(first);
    for (int i = 0; i < 8; ++i)
        plan();
}

unsigned int TrackRun::roll(unsigned int sides)
{
    m_random ^= m_random << 13; // (xorshift)
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return (m_random >> 8) % sides;
}

int TrackRun::score() const
{
    return static_cast<int>(m_distance) + 25 * m_taken;
}

void TrackRun::turn(int by)
{
    if (!over())
        m_cell.lane = (std::max)(0, (std::min)(kLanes - 1, m_cell.lane + by));
}

void TrackRun::climb(int by)
{
    if (!over())
        m_cell.level = (std::max)(0, (std::min)(kLevels - 1, m_cell.level + by));
}

void TrackRun::pilot()
{
    // to the open place of the next row its rails have not reached
    for (const Row &row : m_rows)
    {
        if (row.passed || row.along < m_headAlong + 2.0f / unitsAt(m_headAlong))
            continue;
        m_cell = row.open;
        return;
    }
}

Pnt3f TrackRun::at(float place) const
{
    const float last = lastPlace();
    place = (std::max)(1.0f, (std::min)(last, place));
    const size_t i = (std::min)(static_cast<size_t>(place), m_points.size() - 3);
    const float t = place - static_cast<float>(i);
    const float w[4] = {(1 - t) * (1 - t) * (1 - t) / 6, (3 * t * t * t - 6 * t * t + 4) / 6,
                        (-3 * t * t * t + 3 * t * t + 3 * t + 1) / 6, t * t * t / 6};
    Pnt3f p(0.0f, 0.0f, 0.0f);
    for (size_t k = 0; k < 4; ++k)
    {
        const Pnt3f &q = m_points[i + k - 1];
        p = Pnt3f(p.x + q.x * w[k], p.y + q.y * w[k], p.z + q.z * w[k]);
    }
    return p;
}

Pnt3f TrackRun::directionAt(float place) const
{
    const Pnt3f a = at(place - 0.1f), b = at(place + 0.1f);
    Pnt3f way(b.x - a.x, b.y - a.y, b.z - a.z);
    way.normalize();
    return way;
}

// The rows get harder from one in the way to all but one.
void TrackRun::plan()
{
    const Row &before = m_rows.back();
    const float done = (before.along - kStart) / static_cast<float>(CanyonShape::kSections);
    const float hard = 1.0f - expf(-done * 0.45f); // done: laps
    Row row;
    row.along = before.along + (kWideGap + (kNarrowGap - kWideGap) * hard) / unitsAt(before.along);
    // (not in a gate: what stands there is hard to see)
    for (int i = 0; i < kWayCount; ++i)
    {
        const float lap = static_cast<float>(CanyonShape::kSections);
        float off = row.along - kWays[i].along;
        off -= lap * floorf(off / lap + 0.5f);
        const float units = off * unitsAt(row.along);
        if (fabsf(units) < 12.0f)
            row.along += (12.0f - units) / unitsAt(row.along);
    }
    // from the open place before, one lane over at the most
    row.open = before.open;
    const unsigned int way = roll(4);
    if (way < 2)
        row.open.lane = before.open.lane == 1 ? (way == 0 ? 0 : 2) : 1;
    if (way == 2 || (way < 2 && hard > 0.35f && roll(3) == 0))
        row.open.level = 1 - before.open.level;
    // (staying where it is, there is still something beside it)
    if (way == 3)
        row.blocked[row.open.lane == 1 ? roll(2) * 2 : 1][row.open.level] = true;
    if (row.open.level != before.open.level && way == 2)
    {
        // low blocks right across, to be climbed over, or high ones to go under
        for (auto &lane : row.blocked)
            lane[1 - row.open.level] = true;
        if (hard > 0.3f)
            for (int lane = 0; lane < kLanes; ++lane)
                if (lane != row.open.lane && roll(100) < static_cast<unsigned int>(90.0f * hard))
                    row.blocked[lane][row.open.level] = true;
    }
    else
    {
        // towers in the other lanes; the one it came from always has one
        for (int lane = 0; lane < kLanes; ++lane)
            if (lane != row.open.lane &&
                (lane == before.open.lane ||
                 roll(100) < 25u + static_cast<unsigned int>(65.0f * hard)))
                row.blocked[lane][0] = row.blocked[lane][1] = true;
        if (row.open.level != before.open.level)
            row.blocked[row.open.lane][before.open.level] = true;
    }
    // crystals lead there: from half way on, and through it
    constexpr int kEach = 3;
    for (int i = 0; i < kEach; ++i)
    {
        const float t = 0.55f + 0.225f * static_cast<float>(i);
        Crystal crystal;
        crystal.along = before.along + (row.along - before.along) * t;
        crystal.position = middleOf(crystal.along, row.open);
        m_crystals.push_back(crystal);
    }
    m_rows.push_back(row);
}

void TrackRun::lay()
{
    const float lead = (lastPlace() - m_train) * kSpacing;
    const float wanted = kLeadUnits + kLeadSeconds * m_speed;
    const float fast = (std::max)(0.0f, m_speed + (wanted - lead) * 3.0f);
    // to the middle of its lane like a spring that does not swing over
    const auto toward = [](float &place, float &speed, float to) {
        speed += (kSpring * kSpring * (to - place) - 2.0f * kSpring * speed) * kStep;
        place += speed * kStep;
    };
    toward(m_side, m_sideSpeed, sideOf(m_cell.lane));
    toward(m_up, m_upSpeed, upOf(m_cell.level));
    const float piece = fast * kStep;
    m_headAlong += piece / unitsAt(m_headAlong);
    m_sinceLaid += piece;
    if (m_sinceLaid >= kSpacing)
    {
        m_sinceLaid -= kSpacing;
        m_points.push_back(route(m_headAlong, m_side, m_up));
        m_marks.push_back({m_headAlong, m_side, m_up});
    }
}

TrackRun::Mark TrackRun::markAt(float place) const
{
    const size_t i = (std::min)(static_cast<size_t>((std::max)(0.0f, place)), m_marks.size() - 2);
    const float t = (std::min)(1.0f, place - static_cast<float>(i));
    const Mark &a = m_marks[i], &b = m_marks[i + 1];
    return {a.along + (b.along - a.along) * t, a.side + (b.side - a.side) * t,
            a.up + (b.up - a.up) * t};
}

void TrackRun::moveTrain()
{
    const Pnt3f way = directionAt(m_train);
    const float fuller = 1.0f - expf(-m_distance / kFasterOver);
    const float cruise = kCruise + kFaster * fuller + m_push;
    m_push -= m_push * 0.8f * kStep;
    m_speed += ((cruise - m_speed) * kMotor - kWeight * way.y) * kStep;
    m_speed = (std::max)(kSlowest * 0.6f, m_speed);
    const float d = 0.05f;
    const float perPlace = (std::max)(1.0f, apart(at(m_train - d), at(m_train + d)) / (2.0f * d));
    m_train = (std::min)(m_train + m_speed * kStep / perPlace, lastPlace());
    m_distance += m_speed * kStep;
    const Mark here = markAt(m_train);
    const float laps = (here.along - kStart) / static_cast<float>(CanyonShape::kSections);
    if (static_cast<int>(laps) > m_laps)
    {
        ++m_laps;
        m_hearts = (std::min)(kHearts, m_hearts + 1);
    }
    const Pnt3f front = at(m_train);
    const Pnt3f middle(front.x, front.y + 2.0f, front.z);
    for (Crystal &crystal : m_crystals)
        if (crystal.takenAt < 0.0f && apart(crystal.position, middle) < kReach)
        {
            crystal.takenAt = m_seconds;
            ++m_taken;
            m_push += kPushEach;
        }
    for (Row &row : m_rows)
    {
        if (row.passed || row.along > here.along)
            continue;
        row.passed = true;
        for (int lane = 0; lane < kLanes; ++lane)
            for (int level = 0; level < kLevels; ++level)
                if (row.blocked[lane][level] && fabsf(here.side - sideOf(lane)) < kHitSide &&
                    fabsf(here.up - upOf(level)) < kHitUp && sinceHit() > kSafeSeconds)
                {
                    row.hitAt = m_hitAt = m_seconds;
                    row.hit = {lane, level};
                    m_speed *= 0.6f;
                    m_push = 0.0f;
                    if (--m_hearts <= 0)
                    {
                        crash();
                        return;
                    }
                }
    }
}

void TrackRun::crash()
{
    std::vector<RidePhysics::Wreck::Frame> cars;
    const int count = TrainModel::PlacementCache::kVehicleCount;
    const float spacing = TrainModel::length() / static_cast<float>(count - 1) / kSpacing;
    for (int car = 0; car < count; ++car)
    {
        const float place = m_train - static_cast<float>(car) * spacing;
        const Pnt3f p = at(place), f = directionAt(place);
        Pnt3f side, up;
        makeTrackFrame(f, side, up);
        cars.push_back({side.x, side.y, side.z, 0.0f, up.x, up.y, up.z, 0.0f, f.x, f.y, f.z, 0.0f,
                        p.x, p.y, p.z, 1.0f});
    }
    m_wreck.begin(cars, m_speed, RidePhysics::Outcome::HitRock, 0.0f);
}

void TrackRun::step()
{
    m_seconds += kStep;
    if (over())
    {
        m_since += kStep;
        return;
    }
    lay();
    moveTrain();
    // ahead there is always enough to see, and what is behind is forgotten
    if (m_rows.back().along < m_headAlong + 2.6f)
        plan();
    const float behind = markAt(m_train).along - 0.5f;
    const auto past = [behind](const auto &thing) { return thing.along < behind; };
    m_rows.erase(std::remove_if(m_rows.begin(), m_rows.end(), past), m_rows.end());
    m_crystals.erase(std::remove_if(m_crystals.begin(), m_crystals.end(), past), m_crystals.end());
}

void TrackRun::advance(float seconds)
{
    seconds = (std::min)(seconds, 0.1f); // (a hitch is no reason to jump)
    m_left += seconds;
    while (m_left >= kStep)
    {
        m_left -= kStep;
        step();
    }
    if (over() && m_since < 12.0f)
        m_wreck.advance(seconds, CanyonShape::rockAt);
}

void TrackRun::window(CTrack &track) const
{
    const int first = (std::max)(0, static_cast<int>(m_train) - 9);
    const int last = (std::min)(static_cast<int>(m_points.size()), first + 24);
    track.points.clear();
    for (int i = first; i < last; ++i)
        track.points.emplace_back(m_points[static_cast<size_t>(i)]);
    track.trainU = m_train - static_cast<float>(first);
}
