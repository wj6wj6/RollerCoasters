/************************************************************************
     File:        RidePhysics.cpp

     Comment:     See RidePhysics.h.

*************************************************************************/

#include "RidePhysics.h"

#include <algorithm>
#include <math.h>
#include <utility>

#include "TrackRenderer.H"

namespace
{

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Pnt3f plus(const Pnt3f &a, const Pnt3f &b, float times)
{
    return Pnt3f(a.x + b.x * times, a.y + b.y * times, a.z + b.z * times);
}

float distanceOf(const Pnt3f &a, const Pnt3f &b)
{
    const Pnt3f d = plus(b, a, -1.0f);
    return sqrtf(dot(d, d));
}

Pnt3f between(const Pnt3f &a, const Pnt3f &b, float t)
{
    return plus(a, plus(b, a, -1.0f), t);
}

// How long a stretch the bend is taken over, to either side: a cart's
// wheelbase, so a kink in the curve is not a jolt of its own.
const int kBendReach = 4;
// How long the train may roll backwards before the ride is called off.
const float kRollBack = 2.2f;
// The room a cart and its rider need: to the side, and above the rails.
const float kHalfWidth = 1.8f, kLow = 0.6f, kHigh = 4.6f;

bool fits(const RidePhysics::Sample &s, const RidePhysics::Rock &rock)
{
    for (const float across : {-kHalfWidth, 0.0f, kHalfWidth})
        for (const float up : {kLow, 0.5f * (kLow + kHigh), kHigh})
        {
            const Pnt3f p = plus(plus(s.position, s.side, across), s.up, up);
            if (rock(p.x, p.y, p.z))
                return false;
        }
    return true;
}

} // namespace

namespace RidePhysics
{

float Course::length() const
{
    return samples.empty() ? 0.0f : static_cast<float>(samples.size() - 1) * kSpacing;
}

Sample Course::at(float distance) const
{
    if (samples.empty())
        return Sample();
    const float last = static_cast<float>(samples.size() - 1);
    const float place = (std::max)(0.0f, (std::min)(last, distance / kSpacing));
    const size_t i = (std::min)(static_cast<size_t>(place), samples.size() - 1);
    const size_t next = (std::min)(i + 1, samples.size() - 1);
    const float t = place - static_cast<float>(i);
    const Sample &a = samples[i], &b = samples[next];
    Sample s;
    s.u = a.u + (b.u - a.u) * t;
    s.position = between(a.position, b.position, t);
    s.forward = between(a.forward, b.forward, t);
    s.bend = between(a.bend, b.bend, t);
    s.blocked = a.blocked || (b.blocked && t > 0.0f);
    s.forward.normalize();
    makeTrackFrame(s.forward, s.side, s.up);
    return s;
}

Course courseOf(const CTrack &track, TrackSplineType spline, float from, float to, const Rock &rock)
{
    Course course;
    const float period = static_cast<float>(track.points.size());
    course.period = period;
    if (track.points.size() < 4 || to <= from)
        return course;
    const auto wrapped = [&](float u) { return u - period * floorf(u / period); };
    // fine steps in u, and a sample each time another kSpacing is covered
    const int steps = static_cast<int>((to - from) * 160.0f) + 1;
    float covered = 0.0f, wanted = 0.0f, lastU = from;
    Pnt3f last = track.evaluatePosition(wrapped(from), spline);
    const auto add = [&](float u, const Pnt3f &position) {
        Sample s;
        s.u = u; // (not wrapped: at() goes between two of them)
        s.position = position;
        s.forward = track.evaluateTangent(wrapped(u), spline);
        s.forward.normalize();
        makeTrackFrame(s.forward, s.side, s.up);
        course.samples.push_back(s);
        wanted += Course::kSpacing;
    };
    add(from, last);
    for (int i = 1; i <= steps; ++i)
    {
        const float u = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
        const Pnt3f here = track.evaluatePosition(wrapped(u), spline);
        const float piece = distanceOf(last, here);
        while (piece > 0.0f && covered + piece >= wanted)
        {
            const float t = (wanted - covered) / piece;
            add(lastU + (u - lastU) * t, between(last, here, t));
        }
        covered += piece;
        last = here;
        lastU = u;
    }
    const int count = static_cast<int>(course.samples.size());
    for (int i = 0; i < count; ++i)
    {
        const int a = (std::max)(0, i - kBendReach), b = (std::min)(count - 1, i + kBendReach);
        Sample &s = course.samples[static_cast<size_t>(i)];
        if (b > a)
        {
            const Pnt3f turned = plus(course.samples[static_cast<size_t>(b)].forward,
                                      course.samples[static_cast<size_t>(a)].forward, -1.0f);
            const float over = 1.0f / (static_cast<float>(b - a) * Course::kSpacing);
            s.bend = Pnt3f(turned.x * over, turned.y * over, turned.z * over);
        }
        s.blocked = rock && !fits(s, rock);
    }
    return course;
}

//************************************************************************
//
// * The ride
//========================================================================
void Ride::begin(Course course, float speed, int cars, float spacing, float entry)
{
    *this = Ride();
    m_course = std::move(course);
    m_trace.assign(m_course.samples.size(), Trace());
    m_launch = speed;
    m_cars = cars;
    m_spacing = spacing;
    m_distance = m_course.start;
    m_entry = m_speed = entry;
    if (m_course.samples.empty())
        m_outcome = Outcome::RolledBack; // no track to go along
}

float Ride::parameter() const
{
    const float u = m_course.at(m_distance).u, period = m_course.period;
    return period > 0.0f ? u - period * floorf(u / period) : u;
}

void Ride::advance(float seconds)
{
    m_left += seconds;
    while (m_left >= kStep && m_outcome == Outcome::Riding)
    {
        m_left -= kStep;
        step();
    }
}

bool Ride::glide(float seconds, bool stop)
{
    const float left = m_course.length() - m_distance;
    if (stop) // an even brake: the speed goes with the root of what is left
        m_speed = m_entry * sqrtf((std::max)(0.0f, left) /
                                  (std::max)(0.01f, m_course.length() - m_course.finish));
    // (never quite nothing, or the last inch would take for ever)
    m_distance = (std::min)(m_course.length(),
                            m_distance + (std::max)(m_speed, stop ? 0.8f : 5.0f) * seconds);
    const bool there = m_distance >= m_course.length();
    if (there && stop)
        m_speed = 0.0f;
    return there;
}

void Ride::step()
{
    m_seconds += kStep;
    // gravity pulls every car along its own piece of track; the couplings
    // share it out
    float slope = 0.0f;
    for (int car = 0; car < m_cars; ++car)
        slope += m_course.at(m_distance - static_cast<float>(car) * m_spacing).forward.y;
    slope /= static_cast<float>(m_cars);
    float pull = -kGravity * slope;
    const float way = m_speed >= 0.0f ? 1.0f : -1.0f;
    pull -= way * (kRolling * kGravity + kDrag * m_speed * m_speed);
    if (m_distance < m_course.launched && m_back <= 0.0f)
        pull = (m_launch * m_launch - m_entry * m_entry) /
               (2.0f * (m_course.launched - m_course.start));
    m_speed += pull * kStep;
    m_distance += m_speed * kStep;
    m_topSpeed = (std::max)(m_topSpeed, m_speed);
    if (m_speed < 0.0f)
        m_back += kStep;
    if (m_speed < 0.0f && m_back <= kStep)
        m_failedAt = m_distance;

    // what each car feels where it is: the track turns it, and carries it
    for (int car = 0; car < m_cars; ++car)
    {
        const float place = m_distance - static_cast<float>(car) * m_spacing;
        if (place < m_course.launched)
            continue; // still on the station's straight
        const Sample s = m_course.at(place);
        const float square = m_speed * m_speed / kGravity;
        const float vertical = square * dot(s.bend, s.up) + s.up.y;
        const float lateral = square * dot(s.bend, s.side);
        if (car == 0)
        {
            m_vertical = vertical;
            m_lateral = lateral;
            if (vertical < 0.25f)
                m_airtime += kStep;
            const size_t at =
                (std::min)(static_cast<size_t>(place / Course::kSpacing), m_trace.size() - 1);
            if (m_trace[at].speed < 0.0f)
                m_trace[at] = Trace{m_speed, vertical, lateral};
        }
        m_heaviest = (std::max)(m_heaviest, vertical);
        Outcome broke = Outcome::Riding;
        if (car == 0 && s.blocked && m_speed > 0.0f)
            broke = Outcome::HitRock;
        else if (vertical < kLightest)
            broke = Outcome::Flew;
        else if (vertical > kHeaviest)
            broke = Outcome::Crushed;
        else if (fabsf(lateral) > kSideways)
            broke = Outcome::Tipped;
        if (broke != Outcome::Riding)
        {
            m_outcome = broke;
            m_failedAt = place;
            m_failedCar = car;
            m_vertical = vertical;
            m_lateral = lateral;
            return;
        }
    }
    if (m_distance >= m_course.finish)
    {
        m_outcome = Outcome::Arrived;
        m_entry = m_speed;
    }
    else if (m_back > kRollBack || (m_back > 0.0f && m_distance <= m_course.start))
    {
        m_outcome = Outcome::RolledBack;
    }
}

//************************************************************************
//
// * The wreck
//========================================================================
void Wreck::begin(const std::vector<Frame> &cars, float speed, Outcome outcome, float bendSide)
{
    m_bodies.clear();
    m_left = 0.0f;
    for (size_t i = 0; i < cars.size(); ++i)
    {
        Body body;
        body.frame = cars[i];
        const Pnt3f side(cars[i][0], cars[i][1], cars[i][2]);
        const Pnt3f up(cars[i][4], cars[i][5], cars[i][6]);
        const Pnt3f forward(cars[i][8], cars[i][9], cars[i][10]);
        // the front of the train is thrown hardest; every car a little its
        // own way, but always the same way for the same car
        const float n = static_cast<float>(i);
        const float sway = sinf(n * 2.4f + 1.0f);
        const float hard = 1.0f - 0.08f * n;
        Pnt3f v(forward.x * speed, forward.y * speed, forward.z * speed);
        Pnt3f spin(0.0f, 0.0f, 0.0f);
        // (a bend to the left throws them to the right, and the reverse)
        const float out = bendSide > 0.0f ? -1.0f : 1.0f;
        switch (outcome)
        {
        case Outcome::HitRock:
            v = Pnt3f(v.x * (-0.12f - 0.05f * n), v.y * 0.2f, v.z * (-0.12f - 0.05f * n));
            v = plus(plus(v, up, 7.0f * hard), side, 6.0f * sway);
            spin = plus(Pnt3f(side.x * -4.0f, side.y * -4.0f, side.z * -4.0f), up, 3.0f * sway);
            break;
        case Outcome::Tipped:
            v = plus(plus(v, side, out * 5.0f), up, 3.0f);
            spin = Pnt3f(forward.x * -out * 3.5f, forward.y * -out * 3.5f, forward.z * -out * 3.5f);
            spin = plus(spin, up, sway);
            break;
        case Outcome::Crushed:
            v = plus(plus(v, up, 9.0f * hard), side, 4.0f * sway);
            spin = plus(Pnt3f(side.x * 3.0f, side.y * 3.0f, side.z * 3.0f), forward, 2.5f * sway);
            break;
        default: // off the crest of a hill
            v = plus(plus(v, up, 3.0f * hard), side, 2.0f * sway);
            spin = plus(Pnt3f(side.x * 1.6f, side.y * 1.6f, side.z * 1.6f), forward, 1.5f * sway);
            break;
        }
        body.velocity = v;
        body.spin = spin;
        m_bodies.push_back(body);
    }
}

void Wreck::step(Body &body, const Rock &rock) const
{
    if (body.still)
        return;
    const float sea = -1.0f; // (OceanWorld::waterLevel())
    Pnt3f &v = body.velocity;
    const bool wet = body.frame[13] < sea;
    v.y -= kGravity * (wet ? 0.25f : 1.0f) * kStep;
    if (wet)
    {
        const float slow = 1.0f - 2.5f * kStep;
        v = Pnt3f(v.x * slow, v.y * slow, v.z * slow);
        body.spin = Pnt3f(body.spin.x * slow, body.spin.y * slow, body.spin.z * slow);
    }
    // one axis at a time, so a wall stops only what goes into it
    const float reach = 1.5f;
    float *const speeds[3] = {&v.x, &v.y, &v.z};
    bool hit = false;
    for (int k = 0; k < 3; ++k)
    {
        const float move = *speeds[k] * kStep;
        float p[3] = {body.frame[12], body.frame[13] + 0.8f, body.frame[14]};
        p[k] += move + (move > 0.0f ? reach : -reach);
        if (rock && rock(p[0], p[1], p[2]))
        {
            *speeds[k] *= -0.38f;
            hit = true;
        }
        else
        {
            body.frame[static_cast<size_t>(12 + k)] += move;
        }
    }
    if (hit)
    {
        v = Pnt3f(v.x * 0.86f, v.y, v.z * 0.86f);
        body.spin = Pnt3f(body.spin.x * 0.8f, body.spin.y * 0.8f, body.spin.z * 0.8f);
        if (dot(v, v) < 1.2f && dot(body.spin, body.spin) < 0.6f)
            body.still = true;
    }
    if (body.frame[13] < -12.0f)
        body.still = true;
    // turned round the spin's axis (Rodrigues' formula)
    const float rate = sqrtf(dot(body.spin, body.spin));
    if (rate < 1.0e-4f)
        return;
    const Pnt3f axis(body.spin.x / rate, body.spin.y / rate, body.spin.z / rate);
    const float c = cosf(rate * kStep), s = sinf(rate * kStep);
    for (size_t column = 0; column < 3; ++column)
    {
        float *f = &body.frame[column * 4];
        const Pnt3f a(f[0], f[1], f[2]);
        const float along = dot(axis, a) * (1.0f - c);
        f[0] = a.x * c + (axis.y * a.z - axis.z * a.y) * s + axis.x * along;
        f[1] = a.y * c + (axis.z * a.x - axis.x * a.z) * s + axis.y * along;
        f[2] = a.z * c + (axis.x * a.y - axis.y * a.x) * s + axis.z * along;
    }
}

void Wreck::advance(float seconds, const Rock &rock)
{
    m_left += seconds;
    while (m_left >= kStep)
    {
        m_left -= kStep;
        for (Body &body : m_bodies)
            step(body, rock);
    }
}

std::vector<Wreck::Frame> Wreck::frames() const
{
    std::vector<Frame> out;
    for (const Body &body : m_bodies)
        out.push_back(body.frame);
    return out;
}

} // namespace RidePhysics
