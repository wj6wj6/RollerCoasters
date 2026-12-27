/************************************************************************
     File:        TrackRun.cpp

     Comment:     See TrackRun.h.

*************************************************************************/

#include "TrackRun.h"

#include <math.h>

#include <algorithm>

#include "CanyonShape.h"
#include "LandGrid.h"
#include "PixelArt.h"
#include "TrackRenderer.H"
#include "TrainModel.h"

namespace
{

constexpr float kPi = 3.14159265f;
constexpr float kStep = 1.0f / 120.0f;

// The feel of it, all in one place. Rates in radians a second.
constexpr float kTurnRate = 1.35f, kClimbRate = 1.5f, kEase = 9.0f;
constexpr float kSteepest = 0.8f;
constexpr float kCruise = 32.0f, kFaster = 20.0f, kFasterOver = 4500.0f;
constexpr float kWeight = 11.0f; // what a slope takes and gives
constexpr float kMotor = 0.5f;
constexpr float kStall = 7.0f;
constexpr float kLeadUnits = 17.0f, kLeadSeconds = 0.52f; // the rails ahead of the train
constexpr float kCeiling = 60.0f;
constexpr float kReach = 5.0f; // of a crystal, from the train's front
constexpr float kPushEach = 5.0f;

// A place to go through on the way round: the gate each ridge leaves open.
struct Way
{
    float along, radius, height; // along: sections
};
const Way kWays[] = {
    {0.50f, 196.0f, 36.0f}, {1.50f, 165.0f, 52.0f}, {2.34f, 184.0f, 42.0f},
    {2.68f, 147.0f, 42.0f}, {3.52f, 165.0f, 10.0f}, {4.36f, 166.0f, 48.0f},
    {4.72f, 165.0f, 23.0f}, {5.30f, 165.0f, 55.0f}, {5.62f, 134.0f, 44.0f},
};
constexpr int kWayCount = static_cast<int>(sizeof(kWays) / sizeof(kWays[0]));

float sectionAngle()
{
    return CanyonShape::stationAngle(1);
}

Way wayAt(int index) // on and on, lap after lap
{
    const int lap = index / kWayCount;
    Way way = kWays[index % kWayCount];
    if (index % kWayCount == 0 && lap % 2 == 1)
        way.radius = 134.0f; // the butte's other side
    way.along += static_cast<float>(lap * CanyonShape::kSections);
    return way;
}

// The crystals' line: where it is `along` sections from the start.
void lineAt(float along, float &radius, float &height)
{
    int next = 0;
    while (wayAt(next).along < along)
        ++next;
    const Way to = wayAt(next);
    const Way from = next > 0 ? wayAt(next - 1) : Way{-0.2f, 165.0f, 50.0f};
    const float t = (std::max)(0.0f, (along - from.along) / (to.along - from.along));
    const float s = t * t * (3.0f - 2.0f * t);
    radius = from.radius + (to.radius - from.radius) * s;
    height = from.height + (to.height - from.height) * s;
}

Pnt3f onRing(float along, float radius, float height)
{
    const float a = along * sectionAngle();
    return Pnt3f(cosf(a) * radius, height, sinf(a) * radius);
}

float groundAt(float x, float z)
{
    const int top = CanyonShape::groundTop(Land::blockOf(x), Land::blockOf(z));
    return (std::max)(0.0f, static_cast<float>(top + 1) * Land::kBlock);
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

} // namespace

TrackRun::TrackRun(unsigned int seed) : m_seed(seed)
{
    // a straight run up to the first ridge, the train at its beginning
    float radius = 0.0f, height = 0.0f;
    const float start = 1.58f; // just past the wall
    lineAt(start, radius, height);
    m_head = onRing(start, radius, height);
    m_headAngle = start * sectionAngle();
    m_yaw = m_headAngle + 0.5f * kPi;
    m_speed = 14.0f;
    m_planned = 1;
    for (int i = 0; i < 3; ++i)
        plan(m_planned++);
    m_points.push_back(m_head);
    m_train = 6.0f; // (its cars behind it on rails too)
    while (lastPlace() < m_train + 6.0f)
        lay(Steering());
}

Pnt3f TrackRun::heading() const
{
    return Pnt3f(cosf(m_yaw) * cosf(m_pitch), sinf(m_pitch), sinf(m_yaw) * cosf(m_pitch));
}

int TrackRun::score() const
{
    return static_cast<int>(m_distance) + 50 * m_taken;
}

bool TrackRun::solid(float x, float y, float z) const
{
    for (const Pillar &p : m_pillars)
        if (fabsf(x - p.foot.x) < p.half && fabsf(z - p.foot.z) < p.half && y < p.height)
            return true;
    return CanyonShape::rockAt(x, y, z);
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

void TrackRun::plan(int section)
{
    const float from = static_cast<float>(section);
    constexpr int kEach = 6;
    for (int i = 0; i < kEach; ++i)
    {
        const float along = from + (static_cast<float>(i) + 0.5f) / static_cast<float>(kEach);
        float radius = 0.0f, height = 0.0f;
        lineAt(along, radius, height);
        m_crystals.push_back({onRing(along, radius, height + 2.0f), -1.0f});
    }
    const int lap = section / CanyonShape::kSections;
    const int count = (std::min)(5, lap * 2);
    for (int i = 0; i < count; ++i)
    {
        const auto roll = [&](unsigned int which) {
            return static_cast<float>(
                       PixelArt::hash(section * 16 + i, static_cast<int>(which), m_seed) % 1000u) /
                   1000.0f;
        };
        const float along = from + roll(0);
        float radius = 0.0f, height = 0.0f;
        lineAt(along, radius, height);
        const float off = (11.0f + 22.0f * roll(1)) * (roll(2) < 0.5f ? -1.0f : 1.0f);
        const Pnt3f foot = onRing(along, radius + off, 0.0f);
        m_pillars.push_back({foot, 2.5f + 1.5f * roll(3), height + 8.0f + 14.0f * roll(4)});
    }
}

void TrackRun::lay(const Steering &steering)
{
    if (m_headBlocked)
        return;
    const float lead = (static_cast<float>(m_points.size()) - 2.0f - m_train) * kSpacing;
    const float wanted = kLeadUnits + kLeadSeconds * m_speed;
    const float fast = (std::max)(0.0f, m_speed + (wanted - lead) * 1.5f);
    const float radius = sqrtf(m_head.x * m_head.x + m_head.z * m_head.z);

    // the ends of the world turn it back by themselves
    float turn = (std::max)(-1.0f, (std::min)(1.0f, steering.turn));
    float climb = (std::max)(-1.0f, (std::min)(1.0f, steering.climb));
    const float outward = (cosf(m_yaw) * m_head.x + sinf(m_yaw) * m_head.z) / radius;
    if (radius > 236.0f && outward > -0.2f)
        turn = 1.0f; // (the middle is on the right)
    if (radius < 96.0f && outward < 0.2f)
        turn = -1.0f;
    const float ease = 1.0f - expf(-kEase * kStep);
    // left alone it follows the ring and goes level
    m_yawRate += (turn * kTurnRate + fast / radius - m_yawRate) * ease;
    float slope = climb * kSteepest;
    if (m_head.y > kCeiling - 8.0f)
        slope = (std::min)(slope, (kCeiling - m_head.y) * 0.1f);
    const float floor = groundAt(m_head.x, m_head.z) + 2.0f;
    const Pnt3f way = heading();
    const float ahead = groundAt(m_head.x + way.x * 10.0f, m_head.z + way.z * 10.0f) + 2.0f;
    const float low = (std::max)(floor, ahead);
    if (m_head.y < low + 7.0f)
        slope = (std::max)(slope, (low - m_head.y) * 0.14f);
    const float rate = (std::max)(-kClimbRate, (std::min)(kClimbRate, (slope - m_pitch) * 5.0f));
    m_pitchRate += (rate - m_pitchRate) * ease;
    m_yaw += m_yawRate * kStep;
    m_pitch += m_pitchRate * kStep;

    const float piece = fast * kStep;
    const Pnt3f go = heading();
    const float before = atan2f(m_head.z, m_head.x);
    m_head = Pnt3f(m_head.x + go.x * piece, (std::max)(m_head.y + go.y * piece, 1.0f),
                   m_head.z + go.z * piece);
    float round = atan2f(m_head.z, m_head.x) - before;
    round -= 2.0f * kPi * floorf(round / (2.0f * kPi) + 0.5f);
    m_headAngle += round;
    m_sinceLaid += piece;
    if (m_sinceLaid >= kSpacing)
    {
        m_sinceLaid -= kSpacing;
        m_points.push_back(m_head);
    }
    Pnt3f side, up;
    makeTrackFrame(go, side, up);
    for (const float across : {-1.7f, 0.0f, 1.7f})
        for (const float high : {0.8f, 2.6f, 4.4f})
            if (solid(m_head.x + side.x * across + up.x * high,
                      m_head.y + side.y * across + up.y * high,
                      m_head.z + side.z * across + up.z * high))
                m_headBlocked = true;
    if (m_headBlocked) // the rails end in the rock
        for (int i = 0; i < 2; ++i)
            m_points.push_back(Pnt3f(m_head.x + go.x * kSpacing * static_cast<float>(i),
                                     m_head.y + go.y * kSpacing * static_cast<float>(i),
                                     m_head.z + go.z * kSpacing * static_cast<float>(i)));
}

void TrackRun::moveTrain()
{
    const Pnt3f way = directionAt(m_train);
    const float fuller = 1.0f - expf(-m_distance / kFasterOver);
    const float cruise = kCruise + kFaster * fuller + m_push;
    m_push -= m_push * 0.8f * kStep;
    m_speed += ((cruise - m_speed) * kMotor - kWeight * way.y) * kStep;
    const float d = 0.05f;
    const float perPlace = (std::max)(1.0f, apart(at(m_train - d), at(m_train + d)) / (2.0f * d));
    m_train += m_speed * kStep / perPlace;
    m_distance += m_speed * kStep;
    const Pnt3f front = at(m_train);
    const Pnt3f middle(front.x, front.y + 2.0f, front.z);
    for (Crystal &crystal : m_crystals)
        if (crystal.takenAt < 0.0f && apart(crystal.position, middle) < kReach)
        {
            crystal.takenAt = m_seconds;
            ++m_taken;
            m_push += kPushEach;
        }
    if (m_headBlocked && m_train >= lastPlace() - 0.8f)
        m_end = End::HitRock;
    else if (m_speed < kStall)
        m_end = End::Stalled;
    if (m_end == End::HitRock)
        crash();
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

void TrackRun::step(const Steering &steering)
{
    m_seconds += kStep;
    if (m_end == End::Running)
    {
        lay(steering);
        moveTrain();
    }
    else
        m_since += kStep;
    // the sections ahead are planned, what is behind forgotten
    const float along = m_headAngle / sectionAngle();
    if (along + 2.5f > static_cast<float>(m_planned))
    {
        plan(m_planned++);
        const Pnt3f front = at(m_train);
        const auto past = [&](const Pnt3f &p) {
            const Pnt3f way = directionAt(m_train);
            return (p.x - front.x) * way.x + (p.z - front.z) * way.z < -60.0f &&
                   apart(p, front) < 260.0f;
        };
        m_crystals.erase(std::remove_if(m_crystals.begin(), m_crystals.end(),
                                        [&](const Crystal &c) { return past(c.position); }),
                         m_crystals.end());
        m_pillars.erase(std::remove_if(m_pillars.begin(), m_pillars.end(),
                                       [&](const Pillar &p) { return past(p.foot); }),
                        m_pillars.end());
    }
}

void TrackRun::advance(float seconds, const Steering &steering)
{
    m_left += (std::min)(seconds, 0.1f);
    while (m_left >= kStep)
    {
        m_left -= kStep;
        step(steering);
    }
    if (m_end != End::Running && m_wreck.active() && m_since < 12.0f)
        m_wreck.advance((std::min)(seconds, 0.1f),
                        [this](float x, float y, float z) { return solid(x, y, z); });
}

TrackRun::Steering TrackRun::pilot() const
{
    const Pnt3f way = heading();
    const Pnt3f *next = nullptr;
    float nearest = 1.0e9f;
    for (const Crystal &c : m_crystals)
    {
        const float x = c.position.x - m_head.x, z = c.position.z - m_head.z;
        const float away = sqrtf(x * x + z * z);
        if (x * way.x + z * way.z > 14.0f && away < nearest)
        {
            nearest = away;
            next = &c.position;
        }
    }
    Steering steering;
    if (!next)
        return steering;
    float off = atan2f(next->z - m_head.z, next->x - m_head.x) - m_yaw;
    off -= 2.0f * kPi * floorf(off / (2.0f * kPi) + 0.5f);
    steering.turn = (std::max)(-1.0f, (std::min)(1.0f, off * 3.0f));
    const float slope = atan2f(next->y - 2.0f - m_head.y, nearest);
    steering.climb = (std::max)(-1.0f, (std::min)(1.0f, slope * 1.6f));
    return steering;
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
