/************************************************************************
     File:        EscapeGame.cpp

     Comment:     See EscapeGame.h.

*************************************************************************/

#include "EscapeGame.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"

using namespace GameProps;

namespace
{
constexpr float kSlowest = 34.0f, kFastest = 66.0f; // units a second
constexpr float kFork = 96.0f;                      // from where the ways part to where they meet
constexpr float kApart = 11.0f;                     // each way from the middle, in its middle
constexpr float kSeen = 210.0f, kPiece = 4.0f;
constexpr float kRadius = 420.0f;                   // of the ring
constexpr int kShakeOff = 5;                        // right ways in a row
constexpr float kHoleFrom = 0.44f, kHoleTo = 0.60f; // of a fork
constexpr Colour kGreen = {80, 240, 120}, kRed = {255, 70, 60};

float eased(float v)
{
    v = (std::max)(0.0f, (std::min)(1.0f, v));
    return v * v * (3.0f - 2.0f * v);
}
} // namespace

EscapeGame::EscapeGame()
{
    // a ring over the sea
    CTrack track;
    track.points.clear();
    constexpr int kCount = 132;
    for (int i = 0; i < kCount; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / kCount;
        const float high = 15.0f + 5.0f * sinf(7.0f * a) + 3.0f * sinf(19.0f * a);
        const float out = kRadius + 9.0f * sinf(11.0f * a);
        track.points.push_back(
            ControlPoint(Pnt3f(kRingX + out * cosf(a), high, kRingZ + out * sinf(a))));
    }
    m_path.build(track);
}

int EscapeGame::roll(int sides)
{
    m_random = m_random * 1103515245u + 12345u;
    return static_cast<int>((m_random >> 16) % static_cast<unsigned int>(sides));
}

void EscapeGame::start(unsigned int seed)
{
    m_random = seed * 7919u + 17u;
    m_forks.clear();
    m_points = 0;
    m_steps = kSteps;
    m_row = m_right = m_coins = 0;
    m_seconds = m_along = 0.0f;
    m_speed = kSlowest;
    m_hitAt = m_steerAt = -10.0f;
    m_behind = 60.0f;
    plan();
}

// Forks as far ahead as is seen. The first few have boards over them; later
// it is the tracks one has to look at.
void EscapeGame::plan()
{
    while (m_forks.empty() || m_forks.back().at < m_along + kSeen + 60.0f)
    {
        Fork fork;
        const int number = static_cast<int>(m_forks.size());
        const float before = m_forks.empty() ? 40.0f : m_forks.back().at + kFork;
        fork.at = floorf((before + 52.0f + static_cast<float>(roll(26))) / kPiece) * kPiece;
        fork.good = roll(2);
        // never the same side more than three times
        if (number >= 3 && m_forks[m_forks.size() - 1].good == fork.good &&
            m_forks[m_forks.size() - 2].good == fork.good &&
            m_forks[m_forks.size() - 3].good == fork.good)
            fork.good = 1 - fork.good;
        fork.danger = static_cast<Danger>(roll(static_cast<int>(Danger::Count)));
        fork.sign = number < 6 || roll(3) == 0;
        m_forks.push_back(fork);
    }
}

float EscapeGame::apart(const Fork &fork, float along)
{
    const float part = (along - fork.at) / kFork;
    if (part <= 0.0f || part >= 1.0f)
        return 0.0f;
    return kApart * eased((std::min)(part, 1.0f - part) / 0.34f);
}

float EscapeGame::leftAt(float along) const
{
    for (const Fork &fork : m_forks)
        if (along > fork.at && along < fork.at + kFork && fork.taken >= 0)
            return (fork.taken == 0 ? 1.0f : -1.0f) * apart(fork, along);
    return 0.0f;
}

float EscapeGame::trainLeft() const
{
    return leftAt(m_along);
}

Frame EscapeGame::place(float along, float left, float up) const
{
    return frameOf(m_path.place(along)).moved(left, up, 0.0f);
}

const EscapeGame::Fork *EscapeGame::next() const
{
    for (const Fork &fork : m_forks)
        if (fork.taken < 0)
            return &fork;
    return nullptr;
}

float EscapeGame::untilNext() const
{
    const Fork *const fork = next();
    return fork ? (fork->at - m_along) / (std::max)(1.0f, m_speed) : 100.0f;
}

void EscapeGame::steer(int side)
{
    if (m_points != side)
        m_steerAt = m_seconds;
    m_points = side;
}

void EscapeGame::pilot()
{
    if (const Fork *const fork = next())
        steer(fork->good);
}

void EscapeGame::advance(float seconds)
{
    m_seconds += seconds;
    // the dragon keeps its distance for so many steps, and flies in at first
    const float wanted = over() ? 2.0f : 12.0f + 14.0f * static_cast<float>(m_steps);
    m_behind += (wanted - m_behind) * (1.0f - expf(-1.6f * seconds));
    if (over())
    {
        m_speed *= expf(-1.2f * seconds);
        m_along += m_speed * seconds;
        return;
    }
    const float cruise = (std::min)(kFastest, kSlowest + 1.3f * static_cast<float>(m_right));
    // back to full speed two seconds after a wrong way
    const float held = 1.0f - 0.45f * (1.0f - eased(sinceHit() / 2.0f));
    m_speed = cruise * held;
    m_along += m_speed * seconds;
    for (Fork &fork : m_forks)
    {
        if (fork.taken < 0 && m_along >= fork.at)
            fork.taken = m_points;
        if (fork.taken < 0 || fork.met || m_along < fork.at + 0.5f * kFork)
            continue;
        fork.met = true;
        if (fork.taken == fork.good)
        {
            ++m_right;
            m_coins += 3;
            if (++m_row >= kShakeOff)
            {
                m_row = 0;
                m_steps = (std::min)(kSteps, m_steps + 1);
            }
            continue;
        }
        m_row = 0;
        m_hitAt = m_seconds;
        m_hit = fork.danger;
        if (--m_steps <= 0)
            m_caughtAt = m_seconds;
    }
    plan();
}

void EscapeGame::layDanger(std::vector<Prop> &out, const Fork &fork) const
{
    const float left = fork.good == 0 ? -1.0f : 1.0f;
    const auto on = [&](float part, float up) {
        const float along = fork.at + part * kFork;
        return place(along, left * apart(fork, along), up);
    };
    const bool gone = fork.met && fork.taken != fork.good;
    const Frame middle = on(0.5f, 0.0f);
    switch (fork.danger)
    {
    case Danger::Rocks: {
        const Prop stone = paint({122, 122, 130}), dark = paint({86, 86, 94});
        if (gone)
            break;
        for (int i = 0; i < 9; ++i)
        {
            const float n = static_cast<float>(i);
            box(out, i % 2 == 0 ? stone : dark,
                middle.moved(2.6f * sinf(2.4f * n), 1.2f + 0.5f * n, 2.5f * cosf(2.1f * n))
                    .turned(37.0f * n),
                0.0f, 0.0f, 0.0f, 3.6f - 0.2f * n, 3.0f, 3.4f - 0.2f * n);
        }
        break;
    }
    case Danger::Lava: {
        // falling over the rails out of a block of rock above
        const Prop hot = paint({255, 116, 24}, 1.0f), bright = paint({255, 214, 70}, 1.3f);
        const Prop rock = paint({62, 46, 48});
        for (int i = 0; i < 6; ++i)
        {
            const float drop = 3.0f * m_seconds + 0.37f * static_cast<float>(i);
            box(out, i % 2 == 0 ? hot : bright, middle, -2.5f + static_cast<float>(i),
                6.5f - 1.5f * (drop - floorf(drop)), 0.3f * static_cast<float>(i % 3), 1.0f, 18.0f,
                1.2f);
        }
        box(out, hot, middle, 0.0f, 0.5f, 0.0f, 6.4f, 0.6f, 9.0f);
        box(out, rock, middle, 0.0f, 17.0f, 0.0f, 8.0f, 4.0f, 6.0f);
        break;
    }
    case Danger::Tnt: {
        if (gone)
            break;
        const Prop red = paint({214, 48, 40}, sinf(9.0f * m_seconds) > 0.0f ? 0.7f : 0.05f);
        const Prop white = paint({240, 236, 226});
        for (int i = 0; i < 5; ++i)
        {
            const float x = i < 3 ? -2.7f + 2.7f * static_cast<float>(i)
                                  : -1.35f + 2.7f * static_cast<float>(i - 3);
            const float y = i < 3 ? 1.7f : 4.3f;
            box(out, red, middle, x, y, 0.0f, 2.5f, 2.5f, 2.5f);
            box(out, white, middle, x, y, 0.0f, 2.56f, 0.8f, 2.56f);
        }
        break;
    }
    case Danger::Hole:
    case Danger::Count: {
        // broken ends, and a barrier before them
        const Prop wood = paint({134, 98, 62}), stripe = paint({255, 206, 40}, 0.2f);
        for (const float part : {kHoleFrom, kHoleTo})
            for (const float x : {-1.2f, 0.3f, 1.4f})
                box(out, wood, on(part, -0.6f).pitched(part < 0.5f ? 34.0f : -34.0f), x, 0.0f,
                    part < 0.5f ? 1.0f : -1.0f, 0.5f, 0.5f, 3.2f + x);
        if (!gone)
            for (int i = 0; i < 4; ++i)
                box(out, i % 2 == 0 ? stripe : paint({30, 30, 34}), on(kHoleFrom - 0.06f, 1.9f),
                    -2.4f + 1.6f * static_cast<float>(i), 0.0f, 0.0f, 1.6f, 0.9f, 0.4f);
        break;
    }
    }
}

std::vector<Prop> EscapeGame::boxes() const
{
    std::vector<Prop> out;
    const Prop wood = paint({116, 82, 50}), post = paint({134, 98, 62});
    const Prop iron = paint({204, 208, 216}, 0.0f, Materials::Steel);
    const Prop chosen = paint({255, 226, 90}, 0.7f);
    const Fork *const coming = next();
    const float first = floorf(m_along / kPiece - 8.0f) * kPiece;
    for (float at = first; at < m_along + kSeen; at += kPiece)
    {
        const Fork *in = nullptr;
        for (const Fork &fork : m_forks)
            if (at + kPiece > fork.at && at < fork.at + kFork)
                in = &fork;
        const int piece = static_cast<int>(floorf(at / kPiece + 0.5f));
        for (int way = 0; way < (in ? 2 : 1); ++way)
        {
            const float side = way == 0 ? 1.0f : -1.0f;
            const float a = in ? side * apart(*in, at) : 0.0f;
            const float b = in ? side * apart(*in, at + kPiece) : 0.0f;
            if (in && way != in->good && in->danger == Danger::Hole &&
                at > in->at + kHoleFrom * kFork && at + kPiece < in->at + kHoleTo * kFork)
                continue;
            // the way the points are set to shines
            const bool shines = in && in == coming && way == m_points && at < in->at + 0.4f * kFork;
            const Frame from = place(at, a, 0.0f), to = place(at + kPiece, b, 0.0f);
            rails(out, wood, shines ? chosen : iron, from, to);
            if (piece % 4 == 0)
                box(out, post, facing(from.at, from.forward.x, from.forward.z), 0.0f,
                    -0.5f * from.at.y - 2.0f, 0.0f, 1.0f, from.at.y + 3.0f, 1.0f);
        }
    }
    for (const Fork &fork : m_forks)
    {
        if (fork.at + kFork < m_along - 20.0f || fork.at > m_along + kSeen)
            continue;
        layDanger(out, fork);
        if (fork.sign && fork.taken < 0)
        {
            // a board over each way: an arrow for the whole one, else a cross
            const Frame gate = place(fork.at + 6.0f, 0.0f, 0.0f);
            for (const float x : {-10.5f, 10.5f})
                box(out, post, gate, x, 5.0f, 0.0f, 0.8f, 13.0f, 0.8f);
            box(out, post, gate, 0.0f, 11.0f, 0.0f, 21.8f, 0.7f, 0.7f);
            for (int way = 0; way < 2; ++way)
            {
                const Frame board = gate.moved(way == 0 ? 5.4f : -5.4f, 8.4f, -0.4f);
                box(out, paint({34, 36, 44}), board, 0.0f, 0.0f, 0.0f, 7.0f, 4.4f, 0.3f);
                if (way == fork.good)
                {
                    const Prop green = paint(kGreen, 1.0f);
                    box(out, green, board, 0.0f, -0.4f, -0.3f, 0.8f, 2.8f, 0.3f);
                    for (const float s : {-1.0f, 1.0f})
                        box(out, green, board.moved(s * 0.65f, 0.75f, -0.3f).rolled(s * 45.0f),
                            0.0f, 0.0f, 0.0f, 0.8f, 2.2f, 0.3f);
                }
                else
                    for (const float turn : {-45.0f, 45.0f})
                        box(out, paint(kRed, 1.0f), board.moved(0.0f, 0.0f, -0.3f).rolled(turn),
                            0.0f, 0.0f, 0.0f, 0.8f, 4.2f, 0.3f);
            }
        }
        // coins on the whole way
        for (int i = 0; i < 3; ++i)
        {
            const float along = fork.at + (0.4f + 0.07f * static_cast<float>(i)) * kFork;
            if (fork.taken == fork.good && along < m_along + 1.0f)
                continue;
            const Frame coin =
                place(along, (fork.good == 0 ? 1.0f : -1.0f) * apart(fork, along), 2.6f)
                    .turned(160.0f * m_seconds + 40.0f * static_cast<float>(i));
            box(out, paint({255, 206, 50}, 0.5f), coin, 0.0f, 0.0f, 0.0f, 1.5f, 1.5f, 0.35f);
        }
    }
    // the train: over a hole it hops, else what it hit shakes it
    const float since = sinceHit(), left = trainLeft();
    float hop = 0.0f, shake = 0.0f;
    if (since < 0.9f && m_hit == Danger::Hole)
        hop = 10.0f * since * (0.9f - since) / 0.81f * 2.0f;
    else if (since < 0.8f)
        shake = 14.0f * sinf(40.0f * since) * (0.8f - since);
    for (int i = 0; i < 3; ++i)
    {
        const float along = m_along - 7.2f * static_cast<float>(i);
        const Frame f = place(along, i == 0 ? left : leftAt(along), 0.4f + hop).rolled(shake);
        const size_t start = out.size();
        const Colour bodies[] = {{222, 60, 50}, {246, 184, 60}, {70, 140, 230}};
        const Colour shirts[] = {{250, 246, 236}, {110, 210, 130}, {240, 130, 190}};
        cart(out, f, bodies[i], shirts[i]);
        enlarge(out, start, f.at, 1.35f);
    }
    if (since < 1.0f)
    {
        const Colour hot[] = {{255, 214, 90}, {255, 120, 40}, {90, 90, 96}};
        const Colour grey[] = {{122, 122, 130}, {86, 86, 94}, {160, 160, 168}};
        const bool stone = m_hit == Danger::Rocks || m_hit == Danger::Hole;
        burst(out, place(m_along - 18.0f * since, left, 2.0f).at, since, 1.0f, 34, 34.0f, 2.2f,
              static_cast<int>(m_hitAt * 10.0f), stone ? grey : hot, 3, stone ? 0.0f : 1.1f);
    }
    // the dragon, a little to one side so that the train is seen
    const float sway = sinf(0.9f * m_seconds);
    const float aside = over() ? left : 9.0f * sway + 0.4f * left;
    const float up = over() ? 5.0f : 11.0f + 2.0f * sinf(1.7f * m_seconds);
    const Frame flying = place(m_along - m_behind, aside, up)
                             .turned(-14.0f * cosf(0.9f * m_seconds))
                             .rolled(-16.0f * cosf(0.9f * m_seconds));
    dragon(out, flying, m_seconds, 0.0f);
    return out;
}
