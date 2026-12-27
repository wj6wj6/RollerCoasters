/************************************************************************
     File:        StopGame.cpp

     Comment:     See StopGame.h.

*************************************************************************/

#include "StopGame.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"
#include "PixelArt.h"

using namespace GameProps;

namespace
{
constexpr float kTime = 75.0f;    // seconds to begin with
constexpr float kGas = 20.0f;     // units a second a second
constexpr float kPiece = 4.0f;    // units of rail in one box
constexpr float kWagon = 7.6f;    // from one coupling to the next
constexpr float kLoads = 1.5f;    // seconds at a station
constexpr float kWaits = 0.7f;    // seconds anywhere else
constexpr float kPlatform = 7.0f; // of its middle from the rails, to the outside
constexpr Colour kCrates[] = {{214, 150, 78}, {92, 170, 220}, {226, 96, 82}, {120, 196, 110}};
} // namespace

StopGame::StopGame()
{
    // a level oval on the island
    CTrack track;
    track.points.clear();
    constexpr int kPoints = 20;
    for (int i = 0; i < kPoints; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / kPoints;
        const float wide = 1.0f + 0.05f * cosf(4.0f * a);
        track.points.push_back(
            ControlPoint(Pnt3f(72.0f * wide * cosf(a), 1.2f, 62.0f * wide * sinf(a))));
    }
    m_path.build(track);
    const Prop wood = paint({116, 82, 50}), plank = paint({176, 134, 84});
    const Prop iron = paint({196, 200, 208}, 0.0f, Materials::Steel);
    const Prop post = paint({150, 112, 70}), white = paint({246, 242, 232});
    const int pieces = static_cast<int>(m_path.length() / kPiece);
    const float each = m_path.length() / static_cast<float>(pieces);
    for (int i = 0; i < pieces; ++i)
        rails(m_ground, wood, iron, frameOf(m_path.place(each * static_cast<float>(i))),
              frameOf(m_path.place(each * static_cast<float>(i + 1))));
    // stations on the outside, where the picture is not taken from, each with a roof of its own colour
    static const Colour roofs[kStations] = {
        {206, 62, 52}, {62, 130, 206}, {236, 176, 52}, {92, 170, 92}, {160, 96, 200}};
    const RidePath::Place middle = m_path.place(0.0f);
    const float outward =
        middle.side.x * middle.at.x + middle.side.z * middle.at.z > 0.0f ? 1.0f : -1.0f;
    for (int i = 0; i < kStations; ++i)
    {
        const Frame at = frameOf(m_path.place(markAt(i) - 8.0f));
        box(m_ground, plank, at, outward * kPlatform, 0.4f, 0.0f, 7.0f, 1.2f, 26.0f);
        for (const float z : {-11.0f, 11.0f})
            box(m_ground, post, at, outward * (kPlatform + 2.4f), 4.4f, z, 0.6f, 8.0f, 0.6f);
        box(m_ground, paint(roofs[i]), at, outward * (kPlatform + 1.2f), 8.6f, 0.0f, 6.0f, 0.6f,
            25.0f);
        // the mark: a flag beside the rails and stripes across them
        const Frame mark = frameOf(m_path.place(markAt(i)));
        box(m_ground, white, mark, -outward * 4.0f, 3.4f, 0.0f, 0.35f, 7.0f, 0.35f);
        box(m_ground, paint(roofs[i], 0.4f), mark, -outward * 5.6f, 5.8f, 0.0f, 3.0f, 1.9f, 0.3f);
        const auto stripe = [&](float reach, const Colour &colour, float up) {
            box(m_ground, paint(colour, 0.35f), mark, 0.0f, up, 0.0f, 5.6f, 0.12f, 2.0f * reach);
        };
        stripe(kFair, {214, 214, 220}, 0.02f);
        stripe(kGood, {255, 206, 60}, 0.06f);
        stripe(kPerfect, {70, 230, 110}, 0.10f);
    }
    start();
}

// The mark of the station so many after the first, along the path from its
// start: laps go on counting.
float StopGame::markAt(int number) const
{
    return m_path.length() * (0.13f + static_cast<float>(number) / kStations);
}

void StopGame::start()
{
    m_state = State::Rolling;
    m_last = Mark::None;
    m_loaded = m_done = m_perfects = m_loading = 0;
    m_wagons = 1;
    m_seconds = m_distance = m_speed = m_stood = m_off = 0.0f;
    m_left = kTime;
    m_lastAt = -10.0f;
}

float StopGame::cruise() const
{
    return (std::min)(38.0f, 26.0f + 0.7f * static_cast<float>(m_done));
}

float StopGame::force() const
{
    return 24.0f - 1.2f * static_cast<float>(m_wagons - 1);
}

float StopGame::needed() const
{
    return m_speed * m_speed / (2.0f * force());
}

float StopGame::toMark() const
{
    return markAt(m_done) - m_distance;
}

void StopGame::brake()
{
    if (m_state == State::Rolling && m_speed > 3.0f && !over())
        m_state = State::Braking;
}

bool StopGame::pilot() const
{
    return m_state == State::Rolling && toMark() <= needed();
}

// It stands: how far off the mark?
void StopGame::stopped()
{
    m_speed = m_stood = 0.0f;
    const float off = -toMark(), away = fabsf(off);
    if (away > kFair)
    {
        m_state = State::Waiting;
        return;
    }
    m_state = State::Loading;
    m_off = off;
    m_last = away <= kPerfect ? Mark::Perfect : (away <= kGood ? Mark::Good : Mark::Fair);
    m_lastAt = m_seconds;
    const int each = m_last == Mark::Perfect ? 3 : (m_last == Mark::Good ? 2 : 1);
    m_loading = each * m_wagons;
    if (m_last == Mark::Perfect)
    {
        ++m_perfects;
        m_left += 3.0f;
    }
    else if (m_last == Mark::Good)
        m_left += 1.0f;
}

void StopGame::leave()
{
    if (m_state == State::Loading)
    {
        m_loaded += m_loading;
        m_loading = 0;
        if (m_last == Mark::Perfect)
            m_wagons = (std::min)(kMostWagons, m_wagons + 1);
        ++m_done;
    }
    m_state = State::Rolling;
}

void StopGame::advance(float seconds)
{
    m_seconds += seconds;
    if (over())
        return;
    m_left -= seconds;
    if (over())
    {
        // (what is being loaded comes along)
        m_loaded += m_loading;
        m_loading = 0;
        m_left = 0.0f;
        m_overAt = m_seconds;
        return;
    }
    if (m_state == State::Loading || m_state == State::Waiting)
    {
        m_stood += seconds;
        if (m_stood >= (m_state == State::Loading ? kLoads : kWaits))
            leave();
        return;
    }
    if (m_state == State::Rolling)
        m_speed = (std::min)(cruise(), m_speed + kGas * seconds);
    else
    {
        // (exactly as far as needed() says, whatever the frame rate)
        const float before = m_speed;
        m_speed = (std::max)(0.0f, m_speed - force() * seconds);
        m_distance += (before * before - m_speed * m_speed) / (2.0f * force());
        if (m_speed <= 0.0f)
            stopped();
        return;
    }
    m_distance += m_speed * seconds;
    if (-toMark() > kFair)
    {
        m_last = Mark::Missed;
        m_lastAt = m_seconds;
        ++m_done;
    }
}

std::vector<Prop> StopGame::boxes() const
{
    std::vector<Prop> out = m_ground;
    const RidePath::Place middle = m_path.place(0.0f);
    const float outward =
        middle.side.x * middle.at.x + middle.side.z * middle.at.z > 0.0f ? 1.0f : -1.0f;
    // what waits at the stations; at this one it goes over, crate by crate
    const float part =
        m_state == State::Loading ? (std::min)(1.0f, m_stood / (0.8f * kLoads)) : 0.0f;
    for (int i = 0; i < kStations; ++i)
    {
        const bool here = m_state == State::Loading && m_done % kStations == i;
        const Frame at = frameOf(m_path.place(markAt(i) - 8.0f));
        for (int k = 0; k < 9; ++k)
        {
            if (here && static_cast<float>(k) < 9.0f * part)
                continue;
            const float z = -9.0f + 4.2f * static_cast<float>(k % 5);
            box(out, paint(kCrates[(k + i) % 4]), at, outward * (kPlatform + (k < 5 ? 0.6f : 0.4f)),
                k < 5 ? 2.2f : 4.5f, z, 2.3f, 2.3f, 2.3f);
        }
        const Colour shirt = kCrates[(i + 2) % 4];
        const bool cheers = here && m_last == Mark::Perfect;
        person(out, at.moved(outward * (kPlatform - 2.2f), 1.0f, 10.5f).turned(-outward * 90.0f),
               shirt, cheers ? 0.6f + 0.4f * sinf(14.0f * m_seconds) : 0.1f);
    }
    // the next mark has a light over it
    const Frame mark = frameOf(m_path.place(markAt(m_done)));
    box(out, paint({90, 255, 130}, 1.0f),
        mark.moved(0.0f, 11.0f + sinf(4.0f * m_seconds), 0.0f)
            .turned(120.0f * m_seconds)
            .rolled(45.0f),
        0.0f, 0.0f, 0.0f, 1.8f, 1.8f, 1.8f);
    // where it would stand if it braked now
    if (!over() && (m_state == State::Rolling || m_state == State::Braking))
    {
        const float at = m_distance + needed();
        const bool good = fabsf(markAt(m_done) - at) <= kPerfect;
        const Frame line = frameOf(m_path.place(at));
        const Prop shines = paint(good ? Colour{70, 255, 120} : Colour{255, 255, 255}, 1.1f);
        box(out, shines, line, 0.0f, 0.9f, 0.0f, 7.4f, 0.8f, 0.9f);
        for (const float x : {-3.4f, 3.4f})
            box(out, shines, line, x, 3.4f, 0.0f, 0.9f, 5.6f, 0.9f);
    }
    // the engine, its front at m_distance
    const Prop red = paint({200, 46, 40}), black = paint({44, 46, 54});
    const Prop brass = paint({240, 196, 80}, 0.0f, Materials::Gold);
    const Frame engine = frameOf(m_path.place(m_distance - 4.0f)).moved(0.0f, 0.4f, 0.0f);
    box(out, black, engine, 0.0f, 0.8f, 0.0f, 3.2f, 0.8f, 7.6f);
    box(out, red, engine, 0.0f, 2.5f, 1.0f, 2.6f, 2.6f, 5.4f);
    box(out, red, engine, 0.0f, 3.4f, -2.4f, 3.4f, 4.6f, 2.8f);
    box(out, black, engine, 0.0f, 5.9f, -2.4f, 4.0f, 0.4f, 3.6f);
    box(out, black, engine, 0.0f, 4.6f, 2.6f, 0.9f, 1.8f, 0.9f);
    box(out, brass, engine, 0.0f, 5.6f, 2.6f, 1.3f, 0.4f, 1.3f);
    box(out, brass, engine, 0.0f, 2.6f, 3.8f, 1.2f, 1.2f, 0.3f);
    for (const float x : {-1.6f, 1.6f})
        for (const float z : {-2.6f, 0.0f, 2.6f})
            box(out, brass, engine, x, 0.5f, z, 0.3f, 1.4f, 1.4f);
    // steam, more of it when it pulls, and sparks when it brakes
    for (int i = 0; i < 6 && m_state != State::Loading; ++i)
    {
        const float t = 1.4f * m_seconds + static_cast<float>(i) / 6.0f, age = t - floorf(t);
        const float size = 0.6f + 2.2f * age;
        box(out, paint({236, 238, 242}),
            engine.moved(0.6f * sinf(9.0f * t), 6.0f + 6.0f * age, 2.6f - 0.25f * m_speed * age)
                .turned(90.0f * t),
            0.0f, 0.0f, 0.0f, size, size, size);
    }
    if (m_state == State::Braking)
    {
        const Colour sparks[] = {{255, 230, 140}, {255, 150, 50}};
        for (const float x : {-1.6f, 1.6f})
        {
            const float t = 5.0f * m_seconds + x;
            burst(out, engine.point(x, 0.2f, -2.6f), 0.3f * (t - floorf(t)), 0.35f, 9, 15.0f, 0.6f,
                  static_cast<int>(floorf(t)) % 9, sparks, 2, 1.2f);
        }
    }
    // the wagons and what they carry: the newest crates on the last ones
    for (int i = 0; i < m_wagons; ++i)
    {
        const Frame f = frameOf(m_path.place(m_distance - 11.6f - kWagon * static_cast<float>(i)))
                            .moved(0.0f, 0.4f, 0.0f);
        const Prop side = paint(kCrates[(i + 1) % 4]);
        box(out, black, f, 0.0f, 0.7f, 0.0f, 3.0f, 0.6f, 6.8f);
        for (const float s : {-1.0f, 1.0f})
        {
            box(out, side, f, s * 1.6f, 1.7f, 0.0f, 0.3f, 1.5f, 6.8f);
            box(out, side, f, 0.0f, 1.7f, s * 3.3f, 3.0f, 1.5f, 0.3f);
            for (const float z : {-2.0f, 2.0f})
                box(out, brass, f, s * 1.5f, 0.4f, z, 0.3f, 1.1f, 1.1f);
        }
        const int all = m_loaded + static_cast<int>(part * static_cast<float>(m_loading));
        const int on = (std::min)(6, (all + m_wagons - 1 - i) / m_wagons);
        for (int k = 0; k < on; ++k)
            box(out, paint(kCrates[(k + i) % 4]), f, 0.0f, k < 3 ? 2.2f : 4.2f,
                -2.1f + 2.1f * static_cast<float>(k % 3), 1.9f, 1.9f, 1.9f);
    }
    if (m_last == Mark::Perfect && sinceLast() < 1.3f)
    {
        const Colour bits[] = {{255, 214, 80}, {90, 230, 130}, {250, 120, 170}};
        burst(out, engine.point(0.0f, 9.0f, 0.0f), sinceLast(), 1.3f, 40, 26.0f, 1.2f, m_done * 7,
              bits, 3, 0.6f);
    }
    return out;
}
