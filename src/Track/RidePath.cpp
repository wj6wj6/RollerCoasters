/************************************************************************
     File:        RidePath.cpp

     Comment:     See RidePath.h.

*************************************************************************/

#include "RidePath.h"

#include <math.h>

#include <algorithm>

#include "TrackRenderer.H"

namespace
{
float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

Pnt3f between(const Pnt3f &a, const Pnt3f &b, float t)
{
    return Pnt3f(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}
} // namespace

void RidePath::build(const CTrack &track, TrackSplineType spline)
{
    m_places.clear();
    m_parameters.clear();
    m_length = 0.0f;
    if (track.points.size() < 4)
        return;
    // finely first, to know how long it is
    constexpr int kFine = 64;
    const size_t count = track.points.size() * kFine;
    std::vector<float> away(count + 1, 0.0f);
    Pnt3f last = track.evaluatePosition(0.0f, spline);
    for (size_t i = 1; i <= count; ++i)
    {
        const Pnt3f at = track.evaluatePosition(static_cast<float>(i) / kFine, spline);
        away[i] = away[i - 1] + apart(at, last);
        last = at;
    }
    m_length = away[count];
    if (m_length <= 0.0f) // (every point in one place)
        return;
    const size_t places = static_cast<size_t>((std::max)(8.0f, floorf(m_length / kEvery)));
    size_t i = 0;
    for (size_t n = 0; n < places; ++n)
    {
        const float wanted = m_length * static_cast<float>(n) / static_cast<float>(places);
        while (i + 1 < count && away[i + 1] < wanted)
            ++i;
        const float piece = (std::max)(1e-6f, away[i + 1] - away[i]);
        const float u = (static_cast<float>(i) + (wanted - away[i]) / piece) / kFine;
        Place p;
        p.at = track.evaluatePosition(u, spline);
        p.forward = track.evaluateTangent(u, spline);
        makeTrackFrame(p.forward, p.side, p.up);
        m_places.push_back(p);
        m_parameters.push_back(u);
    }
    const float step = m_length / static_cast<float>(places);
    for (size_t n = 0; n < places; ++n)
    {
        // over a few units either way: a spline's own wiggles are no bend
        const Pnt3f &a = m_places[(n + places - 3) % places].forward;
        const Pnt3f &b = m_places[(n + 3) % places].forward;
        float turn = atan2f(b.z, b.x) - atan2f(a.z, a.x);
        turn -= 6.2831853f * floorf(turn / 6.2831853f + 0.5f);
        m_places[n].bend = fabsf(turn) / (6.0f * step);
    }
}

float RidePath::wrapped(float distance) const
{
    if (m_length <= 0.0f)
        return 0.0f;
    return distance - m_length * floorf(distance / m_length);
}

RidePath::Place RidePath::place(float distance) const
{
    if (m_places.empty())
        return Place();
    const size_t count = m_places.size();
    const float at = wrapped(distance) / m_length * static_cast<float>(count);
    const size_t i = static_cast<size_t>(at) % count;
    const float t = at - floorf(at);
    const Place &a = m_places[i], &b = m_places[(i + 1) % count];
    Place p;
    p.at = between(a.at, b.at, t);
    p.forward = between(a.forward, b.forward, t);
    p.forward.normalize();
    makeTrackFrame(p.forward, p.side, p.up);
    p.bend = a.bend + (b.bend - a.bend) * t;
    return p;
}

float RidePath::parameter(float distance) const
{
    if (m_places.empty())
        return 0.0f;
    const size_t count = m_parameters.size();
    const float at = wrapped(distance) / m_length * static_cast<float>(count);
    const size_t i = static_cast<size_t>(at) % count;
    const float t = at - floorf(at);
    const float from = m_parameters[i];
    // (the last one goes on to the track's end, one unit of u for a point)
    const float to = i + 1 < count ? m_parameters[i + 1] : from + (from - m_parameters[i - 1]);
    return from + (to - from) * t;
}

float RidePath::distanceAt(float parameter) const
{
    const auto after = std::upper_bound(m_parameters.begin(), m_parameters.end(), parameter);
    if (after == m_parameters.begin())
        return 0.0f;
    return m_length * static_cast<float>(after - m_parameters.begin() - 1) /
           static_cast<float>(m_parameters.size());
}
