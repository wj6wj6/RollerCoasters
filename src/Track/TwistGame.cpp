/************************************************************************
     File:        TwistGame.cpp

     Comment:     See TwistGame.h.

*************************************************************************/

#include "TwistGame.h"

#include <math.h>

#include <algorithm>

using namespace GameProps;

namespace
{
constexpr int kX[] = {1, 0, -1, 0}, kZ[] = {0, 1, 0, -1};
constexpr int kLeadIn = 3; // squares of rail before the board
constexpr int kCars = 3;
constexpr float kCarEvery = 0.6f; // squares
constexpr float kLeft = -0.5f * TwistGame::kCell * static_cast<float>(TwistGame::kWide - 1);
constexpr float kBack = -0.5f * TwistGame::kCell * static_cast<float>(TwistGame::kHigh - 1);

Pnt3f place(float x, float z, float y)
{
    return Pnt3f(kLeft + TwistGame::kCell * x, y, kBack + TwistGame::kCell * z);
}

// On a piece at the origin, one square large, from one side to another: where
// (x, z) and which way after `part` of it.
void curve(int in, int leaves, float part, float &x, float &z, float &wayX, float &wayZ)
{
    const auto ix = static_cast<float>(kX[in]), iz = static_cast<float>(kZ[in]);
    const auto ox = static_cast<float>(kX[leaves]), oz = static_cast<float>(kZ[leaves]);
    if ((in + 2) % 4 == leaves)
    {
        x = ix * (0.5f - part);
        z = iz * (0.5f - part);
        wayX = -ix;
        wayZ = -iz;
        return;
    }
    // a quarter of a circle about the corner between them
    const float angle = part * 1.5707963f, c = cosf(angle), s = sinf(angle);
    x = 0.5f * (ix + ox) - 0.5f * (ox * c + ix * s);
    z = 0.5f * (iz + oz) - 0.5f * (oz * c + iz * s);
    wayX = ox * s - ix * c;
    wayZ = oz * s - iz * c;
}
} // namespace

int TwistGame::roll(int sides)
{
    m_random = m_random * 1103515245u + 12345u;
    return static_cast<int>((m_random >> 16) % static_cast<unsigned int>(sides));
}

float TwistGame::speed() const
{
    return (std::min)(0.75f, 0.24f + 0.035f * static_cast<float>(m_board - 1));
}

void TwistGame::start(unsigned int seed)
{
    m_random = seed * 7919u + 17u;
    m_board = 1;
    m_hearts = kHearts;
    m_seconds = 0.0f;
    lay();
}

void TwistGame::lay()
{
    m_state = State::Rolling;
    m_inState = 0.0f;
    m_wait = m_board == 1 ? 5.0f : 2.0f;
    m_along = 0.6f + kCarEvery * static_cast<float>(kCars - 1);
    // a way across that wanders about as much as this board asks
    const int least = (std::min)(kWide + 1 + 2 * m_board, 28), most = least + 5;
    std::vector<Step> way;
    for (int tries = 0; tries < 4000; ++tries)
    {
        way.clear();
        std::vector<bool> taken(static_cast<size_t>(kWide * kHigh), false);
        m_from = roll(kHigh);
        Step at{0, m_from, 2, 0};
        bool there = false;
        while (static_cast<int>(way.size()) < most)
        {
            taken[static_cast<size_t>(at.z * kWide + at.x)] = true;
            if (at.x == kWide - 1 && static_cast<int>(way.size()) + 1 >= least)
            {
                at.out = 0;
                way.push_back(at);
                there = at.in != 0;
                break;
            }
            int sides[4], count = 0;
            for (int k = 0; k < 4; ++k)
            {
                const int x = at.x + kX[k], z = at.z + kZ[k];
                if (k != at.in && on(x, z) && !taken[static_cast<size_t>(z * kWide + x)])
                    sides[count++] = k;
            }
            if (count == 0)
                break;
            at.out = sides[roll(count)];
            way.push_back(at);
            at = {at.x + kX[at.out], at.z + kZ[at.out], (at.out + 2) % 4, 0};
        }
        if (there)
            break;
    }
    m_to = way.back().z;
    m_pieces.assign(static_cast<size_t>(kWide * kHigh), Piece());
    const int rocks = (std::min)(3 * (m_board - 2), 12);
    for (Piece &p : m_pieces)
    {
        const int what = roll(10);
        p.kind = what < 4 ? Kind::Straight : what < 9 ? Kind::Curve : Kind::Cross;
        p.turn = roll(4);
    }
    for (int i = 0; i < rocks; ++i)
        m_pieces[static_cast<size_t>(roll(kWide * kHigh))].kind = Kind::Rock;
    int wrong = 0;
    for (const Step &s : way)
    {
        Piece &p = piece(s.x, s.z);
        p.kind = (s.in + 2) % 4 == s.out ? Kind::Straight : Kind::Curve;
        for (int turn = 0; turn < 4; ++turn)
        {
            p.turn = turn;
            if (through(p, s.in) == s.out)
                p.needed = turn;
        }
        // most of them wrong, the first one always
        p.turn = p.needed;
        if (wrong == 0 || roll(6) != 0)
        {
            p.turn = (p.needed + 1 + (p.kind == Kind::Curve ? roll(3) : 0)) % 4;
            ++wrong;
        }
    }
    for (Piece &p : m_pieces)
        p.shown = static_cast<float>(p.turn);
    m_steps.clear();
    for (int i = 0; i < kLeadIn; ++i)
        m_steps.push_back({i - kLeadIn, m_from, 2, 0});
    light();
}

int TwistGame::through(const Piece &piece, int in)
{
    switch (piece.kind)
    {
    case Kind::Straight:
        return in % 2 == piece.turn % 2 ? (in + 2) % 4 : -1;
    case Kind::Curve:
        if (in == piece.turn % 4)
            return (in + 1) % 4;
        return in == (piece.turn + 1) % 4 ? piece.turn % 4 : -1;
    case Kind::Cross:
        return (in + 2) % 4;
    case Kind::Rock:
        break;
    }
    return -1;
}

void TwistGame::light()
{
    for (Piece &p : m_pieces)
        p.lit = false;
    m_joined = false;
    m_ahead = 0;
    Step at = m_steps.back();
    // (a cross may be passed twice; no way is longer than this)
    for (int i = 0; i < 2 * kWide * kHigh; ++i)
    {
        const int x = at.x + kX[at.out], z = at.z + kZ[at.out], in = (at.out + 2) % 4;
        if (x == kWide && z == m_to && in == 2)
        {
            m_joined = true;
            return;
        }
        const int leaves = on(x, z) ? through(piece(x, z), in) : -1;
        if (leaves < 0)
            return;
        piece(x, z).lit = true;
        ++m_ahead;
        at = {x, z, in, leaves};
    }
}

float TwistGame::left() const
{
    return (static_cast<float>(m_steps.size()) + static_cast<float>(m_ahead) - m_along) / speed() +
           m_wait;
}

bool TwistGame::pieceAt(const Pnt3f &ground, int &x, int &z)
{
    x = static_cast<int>(floorf((ground.x - kLeft) / kCell + 0.5f));
    z = static_cast<int>(floorf((ground.z - kBack) / kCell + 0.5f));
    return on(x, z);
}

bool TwistGame::twist(int x, int z, int quarters)
{
    if (m_state != State::Rolling || !on(x, z))
        return false;
    Piece &p = piece(x, z);
    if (p.used || p.kind == Kind::Rock)
        return false;
    p.turn = ((p.turn + quarters) % 4 + 4) % 4;
    light();
    return true;
}

void TwistGame::pilot()
{
    if (m_state != State::Rolling || m_joined)
        return;
    // the first piece on the way that was laid which is not as it was; the
    // train has kept to that way so far
    Step at = m_steps.back();
    for (int i = 0; i < kWide * kHigh; ++i)
    {
        const int x = at.x + kX[at.out], z = at.z + kZ[at.out], in = (at.out + 2) % 4;
        if (!on(x, z) || piece(x, z).needed < 0)
            return;
        Piece right = piece(x, z);
        const int leaves = through(right, in);
        right.turn = right.needed;
        const int wanted = through(right, in);
        if (leaves != wanted)
        {
            twist(x, z, 1);
            return;
        }
        at = {x, z, in, wanted};
    }
}

void TwistGame::advance(float seconds)
{
    m_seconds += seconds;
    m_inState += seconds;
    for (Piece &p : m_pieces)
    {
        float off = static_cast<float>(p.turn) - p.shown;
        off -= 4.0f * floorf(off / 4.0f + 0.5f);
        p.shown += off * (1.0f - expf(-20.0f * seconds));
    }
    if (m_state == State::Over)
        return;
    if (m_state != State::Rolling)
    {
        if (m_state == State::Arrived)
            m_along = (std::min)(m_along + 2.2f * seconds, static_cast<float>(m_steps.size()));
        if (m_inState < 2.2f)
            return;
        if (m_state == State::Arrived)
            ++m_board;
        lay();
        return;
    }
    m_wait -= seconds;
    if (m_wait > 0.0f && !m_joined)
        return;
    m_wait = 0.0f;
    // once all is joined it need not dawdle
    m_along += seconds * (m_joined ? 3.6f : speed());
    while (m_along >= static_cast<float>(m_steps.size()))
    {
        const Step last = m_steps.back();
        const Step next{last.x + kX[last.out], last.z + kZ[last.out], (last.out + 2) % 4, 0};
        if (next.x == kWide && next.z == m_to && next.in == 2)
        {
            for (int i = 0; i < kLeadIn; ++i)
                m_steps.push_back({kWide + i, m_to, 2, 0});
            m_state = State::Arrived;
            m_inState = 0.0f;
            return;
        }
        const int leaves = on(next.x, next.z) ? through(piece(next.x, next.z), next.in) : -1;
        if (leaves < 0)
        {
            m_along = static_cast<float>(m_steps.size());
            --m_hearts;
            m_state = m_hearts > 0 ? State::Crashed : State::Over;
            m_inState = 0.0f;
            return;
        }
        piece(next.x, next.z).used = true;
        m_steps.push_back({next.x, next.z, next.in, leaves});
        light();
    }
}

Frame TwistGame::along(float squares) const
{
    const float most = static_cast<float>(m_steps.size());
    const float at = (std::max)(0.0f, (std::min)(most - 0.001f, squares));
    const Step &s = m_steps[static_cast<size_t>(at)];
    float x = 0.0f, z = 0.0f, wayX = 1.0f, wayZ = 0.0f;
    curve(s.in, s.out, at - floorf(at), x, z, wayX, wayZ);
    return facing(place(static_cast<float>(s.x) + x, static_cast<float>(s.z) + z, 1.6f), wayX,
                  wayZ);
}

std::vector<Prop> TwistGame::boxes(int hoverX, int hoverZ) const
{
    std::vector<Prop> out;
    const Prop wood = paint({122, 86, 54}), iron = paint({220, 224, 232}, 0.05f);
    const Prop bright = paint({120, 255, 150}, 0.9f);
    const Frame flat = facing(Pnt3f(0.0f, 0.0f, 0.0f), 0.0f, 1.0f);
    const float wide = kCell * static_cast<float>(kWide), high = kCell * static_cast<float>(kHigh);
    box(out, paint({94, 74, 58}), flat, 0.0f, 0.3f, 0.0f, wide + 3.0f, 0.5f, high + 3.0f);
    // rails from one side of a square to another, about a middle
    const auto track = [&](const Frame &middle, int in, int leaves, const Prop &rail) {
        const int pieces = (in + 2) % 4 == leaves ? 2 : 5;
        const auto at = [&](float part) {
            float x = 0.0f, z = 0.0f, wayX = 0.0f, wayZ = 0.0f;
            curve(in, leaves, part, x, z, wayX, wayZ);
            const Pnt3f where = middle.point(kCell * x, 0.0f, kCell * z);
            return facing(where, middle.side.x * wayX + middle.forward.x * wayZ,
                          middle.side.z * wayX + middle.forward.z * wayZ);
        };
        const float every = 1.0f / static_cast<float>(pieces);
        for (int i = 0; i < pieces; ++i)
        {
            const Frame a = at(every * static_cast<float>(i)),
                        b = at(every * static_cast<float>(i + 1));
            for (const float s : {-1.15f, 1.15f})
                beam(out, rail, a, a.point(s, 0.3f, 0.0f), b.point(s, 0.3f, 0.0f), 0.5f, 0.4f);
            for (const float part : {0.25f, 0.75f})
                box(out, wood, at(every * (static_cast<float>(i) + part)), 0.0f, 0.0f, 0.0f, 4.2f,
                    0.35f, 1.0f);
        }
    };
    for (int z = 0; z < kHigh; ++z)
        for (int x = 0; x < kWide; ++x)
        {
            const Piece &p = piece(x, z);
            const bool over = x == hoverX && z == hoverZ && !p.used && p.kind != Kind::Rock &&
                              m_state == State::Rolling;
            const Pnt3f at =
                place(static_cast<float>(x), static_cast<float>(z), over ? 1.1f : 0.8f);
            // (to the right as seen from above)
            Frame f;
            const float angle = 1.5707963f * p.shown;
            f.at = at;
            f.side = Pnt3f(cosf(angle), 0.0f, sinf(angle));
            f.forward = Pnt3f(-sinf(angle), 0.0f, cosf(angle));
            const Colour grass = p.used  ? Colour{150, 146, 128}
                                 : over  ? Colour{196, 232, 140}
                                 : p.lit ? Colour{150, 214, 120}
                                         : Colour{118, 178, 88};
            box(out, paint(grass, over ? 0.15f : 0.0f), f, 0.0f, 0.0f, 0.0f, kCell - 0.7f, 0.9f,
                kCell - 0.7f);
            Frame raised = f;
            raised.at.y += 0.6f;
            const Prop &rail = p.lit ? bright : iron;
            switch (p.kind)
            {
            case Kind::Straight:
                track(raised, 0, 2, rail);
                break;
            case Kind::Curve:
                track(raised, 0, 1, rail);
                break;
            case Kind::Cross:
                track(raised, 0, 2, rail);
                track(raised, 1, 3, rail);
                break;
            case Kind::Rock:
                box(out, paint({128, 132, 142}), f, 0.6f, 2.0f, 0.4f, 7.0f, 4.0f, 6.4f);
                box(out, paint({148, 152, 162}), f, -1.2f, 3.0f, -0.8f, 4.6f, 5.4f, 4.4f);
                break;
            }
        }
    // the rails before and behind the board, and the two stations
    const Prop plank = paint({176, 134, 84}), post = paint({150, 112, 70});
    for (int end = 0; end < 2; ++end)
    {
        const int z = end == 0 ? m_from : m_to;
        for (int i = 0; i < kLeadIn; ++i)
        {
            const int x = end == 0 ? i - kLeadIn : kWide + i;
            track(facing(place(static_cast<float>(x), static_cast<float>(z), 1.2f), 0.0f, 1.0f), 2,
                  0, end == 0 || m_joined ? bright : iron);
        }
        const float x = end == 0 ? -1.6f : static_cast<float>(kWide) + 0.4f;
        const Frame f = facing(place(x, static_cast<float>(z), 0.4f), 0.0f, 1.0f);
        const Prop roof = paint(end == 0 ? Colour{70, 130, 220} : Colour{214, 60, 50}, 0.1f);
        box(out, plank, f, 0.0f, 0.8f, -5.6f, 20.0f, 1.8f, 5.4f);
        for (const float s : {-8.0f, 8.0f})
            box(out, post, f, s, 4.6f, -7.0f, 0.8f, 7.0f, 0.8f);
        box(out, roof, f.moved(0.0f, 8.4f, -6.0f).pitched(-14.0f), 0.0f, 0.0f, 0.0f, 22.0f, 0.7f,
            7.0f);
    }
    // the train
    const bool crashed = m_state == State::Crashed || m_state == State::Over;
    const float off = crashed ? (std::min)(1.0f, 3.0f * m_inState) : 0.0f;
    for (int i = 0; i < kCars; ++i)
    {
        Frame f = along(m_along - kCarEvery * static_cast<float>(i));
        f = f.moved((i % 2 == 0 ? 1.0f : -1.0f) * off, 0.8f * off, 0.0f)
                .rolled((i % 2 == 0 ? 60.0f : -50.0f) * off);
        const size_t first = out.size();
        const Colour bodies[] = {{246, 184, 60}, {70, 140, 230}};
        if (i == 0)
            engine(out, f, {216, 52, 44});
        else
            cart(out, f, bodies[i - 1], {250, 246, 236});
        enlarge(out, first, f.at, i == 0 ? 0.95f : 1.3f);
    }
    if (crashed && m_inState < 1.2f)
    {
        const Colour bits[] = {{255, 214, 90}, {255, 120, 40}, {120, 120, 126}};
        burst(out, along(m_along).at, m_inState, 1.2f, 26, 24.0f, 2.0f, m_board, bits, 3, 1.0f);
    }
    if (m_state == State::Arrived)
    {
        const Colour bits[] = {{255, 90, 90}, {255, 220, 80}, {90, 200, 255}, {140, 240, 130}};
        burst(out, place(static_cast<float>(kWide), static_cast<float>(m_to), 8.0f), m_inState,
              1.8f, 36, 26.0f, 1.4f, m_board, bits, 4, 0.9f);
    }
    return out;
}
