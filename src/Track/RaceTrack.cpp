/************************************************************************
     File:        RaceTrack.cpp

     Comment:     See RaceTrack.h.

*************************************************************************/

#include "RaceTrack.h"

#include <math.h>

#include <algorithm>

#include "TrackRenderer.H"

namespace
{
constexpr float kTurn = 6.2831853f, kDegree = 0.0174532925f;
constexpr float kLoopShift = 15.0f; // a loop's way out is beside its way in

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Pnt3f cross(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

Pnt3f plus(const Pnt3f &a, const Pnt3f &b, float times)
{
    return Pnt3f(a.x + b.x * times, a.y + b.y * times, a.z + b.z * times);
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const Pnt3f d = plus(a, b, -1.0f);
    return sqrtf(dot(d, d));
}

float smooth(float t)
{
    t = (std::max)(0.0f, (std::min)(1.0f, t));
    return t * t * (3.0f - 2.0f * t);
}

// Side and up from a way and what is about up, all at right angles.
void square(RaceTrack::Place &p)
{
    p.side = cross(p.up, p.forward);
    p.side.normalize();
    p.up = cross(p.forward, p.side);
    p.up.normalize();
}

// A place of the course before it is measured.
struct Raw
{
    Pnt3f at, calm, up = Pnt3f(0.0f, 1.0f, 0.0f);
    float roll = 0.0f, loop = 0.0f, twist = 0.0f;
};

Raw rawAt(const CTrack &track, const std::vector<RaceTrack::Element> &elements, float u)
{
    const float count = static_cast<float>(track.points.size());
    Raw raw;
    raw.calm = track.evaluatePosition(u, TRACK_SPLINE_BSPLINE);
    raw.at = raw.calm;
    for (const RaceTrack::Element &e : elements)
    {
        float in = u - e.from;
        in -= count * floorf((in + 1.0f) / count); // (from -1 on)
        if (in > e.length + 1.0f)
            continue;
        const float t = in / e.length;
        // eased in before it and out after it
        const float ease = smooth((std::min)((in + 1.0f) / 0.9f, (e.length + 1.0f - in) / 0.9f));
        if (e.kind == RaceTrack::Element::Kind::Twist)
        {
            raw.twist = (std::max)(raw.twist, ease);
            raw.roll += e.size * kTurn * smooth(t);
            continue;
        }
        raw.loop = (std::max)(raw.loop, ease);
        Pnt3f ahead = track.evaluateTangent(e.from, TRACK_SPLINE_BSPLINE);
        ahead.y = 0.0f;
        ahead.normalize();
        const Pnt3f side(ahead.z, 0.0f, -ahead.x);
        const float off = kLoopShift * (smooth(t) - 0.5f) *
                          (t < 0.0f ? smooth(in + 1.0f) : smooth(e.length + 1.0f - in));
        raw.calm = plus(raw.calm, side, off);
        raw.at = raw.calm;
        if (t <= 0.0f || t >= 1.0f)
            continue;
        const float a = kTurn * t;
        raw.at = plus(raw.at, ahead, e.size * sinf(a));
        raw.at.y += e.size * (1.0f - cosf(a));
        raw.up = Pnt3f(-ahead.x * sinf(a), cosf(a), -ahead.z * sinf(a));
    }
    return raw;
}
} // namespace

float RaceDrive::after(float speed, float slope, bool push, float power, float more, float seconds)
{
    float faster = more - kGravity * slope;
    if (push)
        faster += kPush * power * (1.0f - speed / (kLevelTop * power));
    else
        faster -= 3.0f + 0.05f * speed;
    faster -= 0.0011f * speed * speed; // the air
    speed += faster * seconds;
    return (std::max)((std::min)(kSlowest, speed + 60.0f * seconds), (std::min)(kFastest, speed));
}

void RaceTrack::build(const Course &course)
{
    m_course = course;
    m_places.clear();
    m_zones.clear();
    m_zoneOf.clear();
    m_length = 0.0f;
    if (course.points.size() < 4)
        return;
    CTrack track;
    track.points.clear();
    for (const Pnt3f &p : course.points)
        track.points.push_back(ControlPoint(p));
    // finely first, to know how long it is
    constexpr int kFine = 96;
    const size_t count = course.points.size() * kFine;
    std::vector<Raw> raws(count + 1);
    std::vector<float> away(count + 1, 0.0f);
    for (size_t i = 0; i <= count; ++i)
    {
        raws[i] = rawAt(track, course.elements, course.start + static_cast<float>(i) / kFine);
        if (i > 0)
            away[i] = away[i - 1] + apart(raws[i].at, raws[i - 1].at);
    }
    m_length = away[count];
    if (m_course.laps <= 0)
        m_course.laps =
            (std::max)(1, (std::min)(9, static_cast<int>(3000.0f / (std::max)(1.0f, m_length) +
                                                         0.5f)));
    m_race = m_length * static_cast<float>(m_course.laps);
    if (course.finish >= 0.0f)
        m_race = away[static_cast<size_t>((course.finish - course.start) * kFine)];
    const size_t places = static_cast<size_t>((std::max)(16.0f, floorf(m_length / kEvery)));
    if (m_length < 40.0f)
        return;
    m_step = m_length / static_cast<float>(places);
    std::vector<float> rolls(places, 0.0f);
    size_t i = 0;
    for (size_t n = 0; n < places; ++n)
    {
        const float wanted = m_step * static_cast<float>(n);
        while (i + 1 < count && away[i + 1] < wanted)
            ++i;
        const float t = (wanted - away[i]) / (std::max)(1e-6f, away[i + 1] - away[i]);
        const Raw &a = raws[i], &b = raws[i + 1];
        Place p;
        p.at = plus(a.at, plus(b.at, a.at, -1.0f), t);
        p.calm = plus(a.calm, plus(b.calm, a.calm, -1.0f), t);
        p.up = plus(a.up, plus(b.up, a.up, -1.0f), t);
        p.loop = a.loop + (b.loop - a.loop) * t;
        p.twist = a.twist + (b.twist - a.twist) * t;
        rolls[n] = a.roll + (b.roll - a.roll) * t;
        m_places.push_back(p);
    }
    m_lowest = m_highest = m_places[0].at.y;
    for (size_t n = 0; n < places; ++n)
    {
        Place &p = m_places[n];
        p.forward =
            plus(m_places[(n + 1) % places].at, m_places[(n + places - 1) % places].at, -1.0f);
        p.forward.normalize();
        square(p);
        m_lowest = (std::min)(m_lowest, p.at.y);
        m_highest = (std::max)(m_highest, p.at.y);
    }
    bends();
    // the twists, on top of the banking
    for (size_t n = 0; n < places; ++n)
    {
        if (rolls[n] == 0.0f)
            continue;
        Place &p = m_places[n];
        const float c = cosf(rolls[n]), s = sinf(rolls[n]);
        p.up = plus(Pnt3f(p.up.x * c, p.up.y * c, p.up.z * c), p.side, s);
        square(p);
    }
    plan();
}

// How sharply it turns, seen from above, and what follows: how it is banked
// and how fast it can be taken.
void RaceTrack::bends()
{
    const size_t count = m_places.size();
    std::vector<float> turns(count, 0.0f), banks(count, 0.0f);
    constexpr size_t kReach = 5; // places either way
    for (size_t n = 0; n < count; ++n)
    {
        const Pnt3f a = plus(m_places[n].calm, m_places[(n + count - kReach) % count].calm, -1.0f);
        const Pnt3f b = plus(m_places[(n + kReach) % count].calm, m_places[n].calm, -1.0f);
        float turn = atan2f(b.x, b.z) - atan2f(a.x, a.z); // (to the left is more)
        turn -= kTurn * floorf(turn / kTurn + 0.5f);
        const float gone = 0.5f * (sqrtf(dot(a, a)) + sqrtf(dot(b, b)));
        turns[n] = turn / (std::max)(1.0f, gone) *
                   (1.0f - (std::max)(m_places[n].loop, m_places[n].twist));
    }
    for (size_t n = 0; n < count; ++n)
    {
        m_places[n].limit = (std::min)(200.0f, sqrtf(RaceDrive::kGrip * m_course.grip /
                                                     (std::max)(1e-5f, fabsf(turns[n]))));
        const float most = m_course.bankMost * kDegree;
        banks[n] = (std::max)(-most, (std::min)(most, atanf(turns[n] * 48.0f)));
    }
    // (rolled into it over some way)
    constexpr int kEase = 9;
    for (size_t n = 0; n < count; ++n)
    {
        float bank = 0.0f;
        for (int k = -kEase; k <= kEase; ++k)
            bank += banks[(n + count + static_cast<size_t>(k + kEase) - kEase) % count];
        bank /= 2.0f * kEase + 1.0f;
        Place &p = m_places[n];
        const float c = cosf(bank), s = sinf(bank);
        p.up = plus(Pnt3f(p.up.x * c, p.up.y * c, p.up.z * c), p.side, s);
        square(p);
    }
}

// The speed to have at each place for the bends after it; then somebody who
// lets go just in time goes round, and where that is the rails are orange.
void RaceTrack::plan()
{
    const int count = static_cast<int>(m_places.size());
    for (Place &p : m_places)
        p.safe = p.limit;
    for (int n = 2 * count - 1; n >= 0; --n)
    {
        const Place &next = m_places[static_cast<size_t>((n + 1) % count)];
        Place &p = m_places[static_cast<size_t>(n % count)];
        p.safe =
            (std::min)(p.safe, sqrtf(next.safe * next.safe + 2.0f * RaceDrive::kBrake * m_step));
    }
    std::vector<char> hot(static_cast<size_t>(count), 0);
    float speed = 40.0f;
    for (int n = 0; n < 3 * count; ++n)
    {
        const size_t i = static_cast<size_t>(n % count);
        const Place &next = m_places[static_cast<size_t>((n + 1) % count)];
        const float seconds = m_step / speed;
        const float faster =
            RaceDrive::after(speed, m_places[i].forward.y, true, 1.0f, 0.0f, seconds);
        const bool slow = faster > next.safe;
        speed = slow ? next.safe : faster;
        hot[i] = slow ? 1 : 0;
    }
    // no crumbs: short breaks are filled, short stretches left out
    const auto runs = [&](char what, float shorter, char instead) {
        int first = 0;
        while (first < count && hot[static_cast<size_t>(first)] == what)
            ++first;
        for (int n = first; n < first + count;)
        {
            int end = n;
            while (end < n + count && hot[static_cast<size_t>(end % count)] == what)
                ++end;
            if (end > n && static_cast<float>(end - n) * m_step < shorter)
                for (int k = n; k < end; ++k)
                    hot[static_cast<size_t>(k % count)] = instead;
            n = (std::max)(end, n + 1);
        }
    };
    runs(0, 26.0f, 1);
    runs(1, 12.0f, 0);
    m_zoneOf.assign(static_cast<size_t>(count), -1);
    int first = 0;
    while (first < count && hot[static_cast<size_t>(first)] != 0)
        ++first;
    if (first == count)
        return;
    // orange a little before it has to be: time to see it and let go
    const int early = static_cast<int>(12.0f / m_step);
    for (int n = first; n < first + count;)
    {
        if (hot[static_cast<size_t>(n % count)] == 0)
        {
            ++n;
            continue;
        }
        const int from = (std::max)(first, n - early);
        while (n < first + count && hot[static_cast<size_t>(n % count)] != 0)
            ++n;
        for (int k = from; k < n; ++k)
            m_zoneOf[static_cast<size_t>(k % count)] = static_cast<int>(m_zones.size());
        m_zones.push_back({static_cast<float>(from) * m_step, static_cast<float>(n) * m_step});
    }
}

float RaceTrack::wrapped(float distance) const
{
    return m_length <= 0.0f ? 0.0f : distance - m_length * floorf(distance / m_length);
}

size_t RaceTrack::indexOf(float distance, float &part) const
{
    const float at = wrapped(distance) / m_step;
    part = at - floorf(at);
    return static_cast<size_t>(at) % m_places.size();
}

RaceTrack::Place RaceTrack::place(float distance) const
{
    if (m_places.empty())
        return Place();
    float t = 0.0f;
    const size_t i = indexOf(distance, t);
    const Place &a = m_places[i], &b = m_places[(i + 1) % m_places.size()];
    const auto mix = [t](const Pnt3f &from, const Pnt3f &to) {
        return plus(from, plus(to, from, -1.0f), t);
    };
    Place p;
    p.at = mix(a.at, b.at);
    p.calm = mix(a.calm, b.calm);
    p.forward = mix(a.forward, b.forward);
    p.forward.normalize();
    p.up = mix(a.up, b.up);
    square(p);
    p.loop = a.loop + (b.loop - a.loop) * t;
    p.twist = a.twist + (b.twist - a.twist) * t;
    p.limit = a.limit + (b.limit - a.limit) * t;
    p.safe = a.safe + (b.safe - a.safe) * t;
    return p;
}

float RaceTrack::slope(float distance) const
{
    if (m_places.empty())
        return 0.0f;
    float t = 0.0f;
    return m_places[indexOf(distance, t)].forward.y;
}

int RaceTrack::zoneAt(float distance) const
{
    if (m_zones.empty())
        return -1;
    float t = 0.0f;
    return m_zoneOf[indexOf(distance, t)];
}

float RaceTrack::untilEnd(float distance) const
{
    float least = m_length;
    for (const Zone &zone : m_zones)
        least = (std::min)(least, wrapped(zone.to - distance));
    return least;
}

float RaceTrack::sinceEnd(float distance) const
{
    float least = m_length;
    for (const Zone &zone : m_zones)
        least = (std::min)(least, wrapped(distance - zone.to));
    return least;
}
