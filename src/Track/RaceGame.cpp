/************************************************************************
     File:        RaceGame.cpp

     Comment:     See RaceGame.h.

*************************************************************************/

#include "RaceGame.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"

using namespace GameProps;

namespace
{
constexpr float kStep = 1.0f / 120.0f;
constexpr float kFastest = 88.0f, kGas = 34.0f, kBrake = 58.0f; // units a second (a second)
constexpr float kGrip = 95.0f; // speed squared times the bend it can take
constexpr float kRolling = 34.0f;
constexpr float kTooLong = 0.35f;  // seconds of more than that, and it is off
constexpr float kBackAfter = 1.7f; // seconds off the track
constexpr float kLane = 2.9f;      // from the middle
constexpr float kPiece = 5.0f;     // units of rail in one box
constexpr Colour kBodies[2] = {{222, 48, 42}, {42, 104, 226}};
constexpr Colour kShirts[2] = {{255, 214, 70}, {120, 240, 170}};
} // namespace

RaceGame::RaceGame()
{
    // a figure of eight, one way over the other: both lanes are as long
    CTrack track;
    track.points.clear();
    constexpr int kPoints = 20;
    for (int i = 0; i < kPoints; ++i)
    {
        const float t = 6.2831853f * (static_cast<float>(i) + 0.5f) / kPoints;
        const float x = 78.0f * sinf(t), z = 47.0f * sinf(2.0f * t);
        const float high = 9.0f + 7.5f * cosf(t) + 2.5f * cosf(3.0f * t);
        track.points.push_back(ControlPoint(Pnt3f(x, high, z)));
    }
    m_path.build(track);
    lay();
    m_carts[1].itself = true;
}

void RaceGame::start()
{
    for (Cart &cart : m_carts)
    {
        const bool itself = cart.itself;
        cart = Cart();
        cart.itself = itself;
    }
    m_clock = -kCount;
    m_left = 0.0f;
    m_winner = -1;
}

void RaceGame::hold(int cart, bool down)
{
    m_carts[cart].held = down;
    if (down)
        m_carts[cart].itself = false;
}

void RaceGame::letGo()
{
    for (Cart &cart : m_carts)
        cart.held = false;
}

bool RaceGame::letGoAt(float distance) const
{
    // the bends to slow down for, and as far before them as that takes
    for (float ahead = 0.0f; ahead <= 24.0f; ahead += 3.0f)
        if (kGrip < 52.0f * 52.0f * m_path.place(distance + ahead).bend)
            return true;
    return false;
}

int RaceGame::lap(int cart) const
{
    return (std::min)(kLaps, 1 + static_cast<int>(m_carts[cart].distance / m_path.length()));
}

int RaceGame::ahead() const
{
    return m_carts[0].distance >= m_carts[1].distance ? 0 : 1;
}

// The computer looks as far ahead as it needs to slow down, and is a little
// careful, so a person who is not can win.
bool RaceGame::wantsGas(int cart) const
{
    const Cart &c = m_carts[cart];
    const float care = cart == 0 ? 0.90f : 0.62f;
    for (float ahead = 0.0f; ahead < c.speed * c.speed / (2.0f * kBrake) + 3.0f; ahead += 3.0f)
    {
        const float bend = (std::max)(1e-4f, m_path.place(c.distance + ahead).bend);
        const float most = care * sqrtf(kGrip / bend);
        if (c.speed * c.speed - 2.0f * kBrake * ahead > most * most)
            return false;
    }
    return true;
}

void RaceGame::step(float seconds)
{
    m_clock += seconds;
    if (m_clock < 0.0f)
        return;
    for (int i = 0; i < kCarts; ++i)
    {
        Cart &c = m_carts[i];
        if (c.out >= 0.0f)
        {
            c.out += seconds;
            if (c.out < kBackAfter)
                continue;
            c.out = -1.0f;
            c.speed = c.over = c.strain = 0.0f;
        }
        const bool gas = c.finish < 0.0f && (c.itself ? wantsGas(i) : c.held);
        // (the faster it goes, the slower it gets faster)
        if (gas)
            c.speed += kGas * (1.0f - c.speed / kFastest * 0.75f) * seconds;
        else
            c.speed -= kBrake * seconds;
        // (let go, it still rolls as fast as any bend takes)
        const float least =
            c.finish < 0.0f ? (std::min)(kRolling, c.speed + 80.0f * seconds) : 0.0f;
        c.speed = (std::max)(least, (std::min)(kFastest, c.speed));
        c.distance += c.speed * seconds;
        const float bend = m_path.place(c.distance).bend;
        c.strain = c.speed * c.speed * bend / kGrip;
        c.over = c.strain > 1.0f ? c.over + seconds * (std::min)(2.5f, c.strain)
                                 : (std::max)(0.0f, c.over - seconds);
        if (c.over > kTooLong && c.finish < 0.0f)
        {
            c.out = 0.0f;
            ++c.crashes;
        }
        if (c.finish < 0.0f && c.distance >= m_path.length() * kLaps)
        {
            c.finish = m_clock;
            if (m_winner < 0)
                m_winner = i;
        }
    }
}

void RaceGame::advance(float seconds)
{
    m_left += (std::min)(seconds, 0.25f);
    while (m_left >= kStep)
    {
        m_left -= kStep;
        step(kStep);
    }
}

Frame RaceGame::frame(int cart) const
{
    const Cart &c = m_carts[cart];
    const RidePath::Place here = m_path.place(c.distance);
    Frame f;
    f.at = here.at;
    f.side = here.side;
    f.up = here.up;
    f.forward = here.forward;
    f = f.moved(cart == 0 ? kLane : -kLane, 0.35f, 0.0f);
    if (c.out < 0.0f)
        return f;
    // straight on, off the bend, turning over
    const float t = c.out, fast = c.speed;
    f.at = Pnt3f(f.at.x + here.forward.x * fast * 0.8f * t,
                 (std::max)(1.2f, f.at.y + 14.0f * t - 24.0f * t * t),
                 f.at.z + here.forward.z * fast * 0.8f * t);
    return f.turned(260.0f * t).rolled(420.0f * t);
}

void RaceGame::lay()
{
    const Prop wood = paint({116, 82, 50}), post = paint({150, 112, 70});
    const Prop iron = paint({196, 200, 208}, 0.0f, Materials::Steel);
    const Prop hot = paint({255, 118, 48}, 0.35f);
    const int pieces = static_cast<int>(m_path.length() / kPiece);
    const float each = m_path.length() / static_cast<float>(pieces);
    for (int i = 0; i < pieces; ++i)
    {
        const float at = each * static_cast<float>(i);
        const RidePath::Place here = m_path.place(at), next = m_path.place(at + each);
        Frame f;
        f.at = here.at;
        f.side = here.side;
        f.up = here.up;
        f.forward = here.forward;
        box(m_rails, wood, f, 0.0f, 0.0f, 0.0f, 9.6f, 0.4f, 1.3f);
        // orange rails: let go here
        const bool slow = letGoAt(at);
        for (const float x : {-kLane - 1.15f, -kLane + 1.15f, kLane - 1.15f, kLane + 1.15f})
        {
            Frame to = f;
            to.at = next.at;
            to.side = next.side;
            to.up = next.up;
            const Pnt3f a = f.point(x, 0.35f, 0.0f), b = to.point(x, 0.35f, 0.0f);
            Frame rail = f;
            rail.at = Pnt3f((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f);
            rail.forward = Pnt3f(b.x - a.x, b.y - a.y, b.z - a.z);
            const float length =
                sqrtf(rail.forward.x * rail.forward.x + rail.forward.y * rail.forward.y +
                      rail.forward.z * rail.forward.z);
            rail.forward.normalize();
            box(m_rails, slow ? hot : iron, rail, 0.0f, 0.0f, 0.0f, 0.4f, 0.4f, length + 0.15f);
        }
        if (i % 3 == 0 && here.at.y > 2.0f)
            box(m_rails, post, facing(here.at, here.forward.x, here.forward.z), 0.0f,
                -0.5f * here.at.y, 0.0f, 1.2f, here.at.y, 1.2f);
    }
    // the line they start from, and a gate over it
    const RidePath::Place line = m_path.place(0.0f);
    const Frame gate = facing(line.at, line.forward.x, line.forward.z);
    for (int i = 0; i < 12; ++i)
        for (int row = 0; row < 2; ++row)
            box(m_rails, paint((i + row) % 2 == 0 ? Colour{250, 250, 250} : Colour{24, 24, 28}),
                gate, -5.5f + static_cast<float>(i), 8.3f + static_cast<float>(row), 0.0f, 1.0f,
                1.0f, 0.6f);
    for (const float x : {-6.2f, 6.2f})
        box(m_rails, post, gate, x, 4.5f, 0.0f, 0.8f, 10.0f, 0.8f);
}

std::vector<Prop> RaceGame::boxes() const
{
    std::vector<Prop> out = m_rails;
    for (int i = 0; i < kCarts; ++i)
    {
        const Cart &c = m_carts[i];
        const Frame f = frame(i);
        const size_t first = out.size();
        GameProps::cart(out, f, kBodies[i], kShirts[i]);
        enlarge(out, first, f.at, 1.45f); // (the whole track is in the picture)
        // sparks from the wheels when it is about to go
        if (c.out < 0.0f && c.strain > 0.8f && c.speed > 10.0f)
        {
            const Colour sparks[] = {{255, 230, 140}, {255, 150, 50}};
            const float t = m_clock * 5.0f + static_cast<float>(i);
            burst(out, f.point(0.0f, 0.3f, -2.0f), 0.3f * (t - floorf(t)), 0.35f, 10,
                  16.0f * (std::min)(1.6f, c.strain), 0.7f, 40 + i * 7 + static_cast<int>(t) % 5,
                  sparks, 2, 1.2f);
        }
        if (c.out >= 0.0f)
        {
            const Colour dust[] = {{226, 210, 170}, {255, 160, 70}, {120, 120, 120}};
            burst(out, m_path.place(c.distance).at, c.out, 1.0f, 24, 24.0f, 1.6f, 80 + i, dust, 3,
                  0.4f);
        }
    }
    if (m_winner >= 0)
    {
        const Colour paper[] = {{255, 90, 90}, {255, 214, 70}, {110, 220, 130}, {110, 170, 255}};
        const Pnt3f at = m_path.place(0.0f).at;
        for (int i = 0; i < 3; ++i)
        {
            const float n = static_cast<float>(i), t = sinceWon() / 1.8f + n / 3.0f;
            burst(out, Pnt3f(at.x + 14.0f * (n - 1.0f), at.y + 20.0f, at.z), 1.8f * (t - floorf(t)),
                  1.8f, 24, 30.0f, 1.3f, 120 + i, paper, 4, 0.6f);
        }
    }
    return out;
}
