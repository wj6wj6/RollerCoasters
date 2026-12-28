/************************************************************************
     File:        SnakeGame.cpp

     Comment:     See SnakeGame.h.

*************************************************************************/

#include "SnakeGame.h"

#include <math.h>

#include <algorithm>

using namespace GameProps;

namespace
{
constexpr int kSquares = SnakeGame::kWide * SnakeGame::kHigh;
constexpr int kFirstWagons = 2, kGoldWorth = 5, kGoldEvery = 4;
constexpr float kMercy = 0.45f; // seconds it stands before it hits itself

int wrapped(int value, int size)
{
    return ((value % size) + size) % size;
}

Colour wagonColour(int which)
{
    constexpr Colour kColours[] = {{246, 184, 60},  {70, 140, 230},  {120, 190, 90},
                                   {232, 110, 160}, {150, 110, 220}, {90, 200, 200}};
    return kColours[which % 6];
}
} // namespace

int SnakeGame::roll(int sides)
{
    m_random = m_random * 1103515245u + 12345u;
    return static_cast<int>((m_random >> 16) % static_cast<unsigned int>(sides));
}

SnakeGame::Square SnakeGame::step(const Square &from, Way way)
{
    constexpr int kX[] = {1, 0, -1, 0}, kZ[] = {0, 1, 0, -1};
    const int i = static_cast<int>(way);
    return {from.x + kX[i], from.z + kZ[i]};
}

int SnakeGame::index(const Square &square)
{
    return wrapped(square.z, kHigh) * kWide + wrapped(square.x, kWide);
}

float SnakeGame::speed() const
{
    return (std::min)(7.5f, 4.0f + 0.09f * static_cast<float>(m_wagons));
}

void SnakeGame::start(unsigned int seed)
{
    m_random = seed * 7919u + 17u;
    m_cells.clear();
    m_turns.clear();
    m_wagons = kFirstWagons;
    for (int i = 0; i < kFirstWagons + 3; ++i)
        m_cells.push_back({5 - i, kHigh / 2});
    m_way = Way::Right;
    m_score = 0;
    m_part = m_blocked = m_yaw = m_seconds = m_sinceOver = m_goldLeft = 0.0f;
    m_pickedAt = -9.0f;
    m_over = false;
    m_food = {11, kHigh / 2 - 2};
}

int SnakeGame::waits(int which) const
{
    // the engine is over m_cells[0], each wagon one square further back
    for (int i = 0; i <= m_wagons; ++i)
        if (index(m_cells[static_cast<size_t>(i)]) == which)
            return m_wagons - i + 1;
    return 0;
}

SnakeGame::Square SnakeGame::freeSquare()
{
    Square found{0, 0};
    for (int tries = 0; tries < 400; ++tries)
    {
        found = {roll(kWide), roll(kHigh)};
        const int away = abs(found.x - wrapped(m_cells[0].x, kWide)) +
                         abs(found.z - wrapped(m_cells[0].z, kHigh));
        if (waits(index(found)) == 0 && index(found) != index(m_food) &&
            (m_goldLeft <= 0.0f || index(found) != index(m_gold)) && away > 3)
            break;
    }
    return found;
}

void SnakeGame::turn(Way way)
{
    const Way last = m_turns.empty() ? m_way : m_turns.back();
    // neither the way it goes already nor straight back
    if (m_over || m_turns.size() >= 2 || (static_cast<int>(way) + static_cast<int>(last)) % 2 == 0)
        return;
    m_turns.push_back(way);
}

void SnakeGame::advance(float seconds)
{
    m_seconds += seconds;
    if (m_over)
    {
        m_sinceOver += seconds;
        return;
    }
    m_goldLeft = (std::max)(0.0f, m_goldLeft - seconds);
    // the engine swings round rather than jumping
    const float wanted = 90.0f * static_cast<float>(static_cast<int>(m_way));
    float off = wanted - m_yaw;
    off -= 360.0f * floorf(off / 360.0f + 0.5f);
    m_yaw += off * (1.0f - expf(-16.0f * seconds));
    m_part += speed() * seconds;
    if (m_blocked > 0.0f)
        m_part = 0.0f;
    while (m_part >= 1.0f || m_blocked > 0.0f)
    {
        if (m_blocked <= 0.0f)
        {
            m_part -= 1.0f;
            m_cells.push_front(step(m_cells[0], m_way));
            const int here = index(m_cells[0]);
            if (here == index(m_food))
            {
                ++m_wagons;
                ++m_score;
                m_pickedAt = m_seconds;
                m_food = freeSquare();
                if ((m_wagons - kFirstWagons) % kGoldEvery == 0)
                {
                    m_gold = freeSquare();
                    m_goldLeft = kGoldStays;
                }
            }
            if (m_goldLeft > 0.0f && here == index(m_gold))
            {
                m_score += kGoldWorth;
                m_goldLeft = 0.0f;
                m_pickedAt = m_seconds;
            }
            while (static_cast<int>(m_cells.size()) > m_wagons + 4)
                m_cells.pop_back();
        }
        if (!m_turns.empty())
        {
            m_way = m_turns.front();
            m_turns.pop_front();
        }
        // (the last wagon will have moved on by the time it gets there)
        if (waits(index(step(m_cells[0], m_way))) <= 1)
        {
            m_blocked = 0.0f;
            continue;
        }
        m_part = 0.0f;
        m_blocked += (std::max)(seconds, 0.001f);
        if (m_blocked > kMercy)
        {
            m_over = true;
            m_blocked = 0.0f;
        }
        break;
    }
}

void SnakeGame::pilot()
{
    if (m_over || !m_turns.empty())
        return;
    const Square from = m_part > 0.0f ? step(m_cells[0], m_way) : m_cells[0];
    // the fewest squares to what it wants, not through a wagon that will
    // still be there; when there is no way, where the most room is
    const int goal = index(m_goldLeft > 2.0f ? m_gold : m_food);
    int bestWay = static_cast<int>(m_way), bestScore = -1000000;
    for (int way = 0; way < 4; ++way)
    {
        if ((way + 2) % 4 == static_cast<int>(m_way))
            continue;
        const Square first = step(from, static_cast<Way>(way));
        if (waits(index(first)) > 2)
            continue;
        std::vector<int> steps(kSquares, -1);
        std::vector<Square> open{first};
        steps[static_cast<size_t>(index(first))] = 2;
        int toGoal = -1;
        for (size_t i = 0; i < open.size(); ++i)
        {
            const int here = index(open[i]), so = steps[static_cast<size_t>(here)];
            if (here == goal)
                toGoal = so;
            for (int k = 0; k < 4; ++k)
            {
                const Square next = step(open[i], static_cast<Way>(k));
                const auto at = static_cast<size_t>(index(next));
                if (steps[at] >= 0 || waits(index(next)) > so)
                    continue;
                steps[at] = so + 1;
                open.push_back(next);
            }
        }
        const int room = static_cast<int>(open.size());
        int score = toGoal >= 0 ? 10000 - toGoal : 0;
        if (room < m_wagons + 4)
            score = room - 20000;
        if (score > bestScore)
        {
            bestScore = score;
            bestWay = way;
        }
    }
    turn(static_cast<Way>(bestWay));
}

SnakeGame::Spot SnakeGame::behind(float squares) const
{
    const Square ahead = step(m_cells[0], m_way);
    const float back = squares - m_part;
    const Square *a = &ahead, *b = &m_cells[0];
    float part = back + 1.0f;
    if (back > 0.0f)
    {
        const size_t i = (std::min)(static_cast<size_t>(back), m_cells.size() - 2);
        a = &m_cells[i];
        b = &m_cells[i + 1];
        part = back - static_cast<float>(i);
    }
    return {static_cast<float>(a->x) + part * static_cast<float>(b->x - a->x),
            static_cast<float>(a->z) + part * static_cast<float>(b->z - a->z)};
}

std::vector<Prop> SnakeGame::boxes() const
{
    std::vector<Prop> out;
    constexpr float kLeft = -0.5f * kCell * static_cast<float>(kWide - 1);
    constexpr float kBack = -0.5f * kCell * static_cast<float>(kHigh - 1);
    const auto place = [&](float x, float z, float y) {
        return Pnt3f(kLeft + kCell * x, y, kBack + kCell * z);
    };
    const Frame flat = facing(Pnt3f(0.0f, 0.0f, 0.0f), 0.0f, 1.0f);
    const float wide = kCell * static_cast<float>(kWide), high = kCell * static_cast<float>(kHigh);
    box(out, paint({150, 206, 104}), flat, 0.0f, 0.35f, 0.0f, wide, 0.5f, high);
    for (int z = 0; z < kHigh; ++z)
        for (int x = z % 2; x < kWide; x += 2)
            box(out, paint({128, 188, 88}),
                facing(place(static_cast<float>(x), static_cast<float>(z), 0.4f), 0.0f, 1.0f), 0.0f,
                0.0f, 0.0f, kCell, 0.5f, kCell);
    // the hill round it, which the tunnels go through
    const Prop rock = paint({122, 126, 138}), top = paint({104, 164, 84});
    for (const float s : {-1.0f, 1.0f})
    {
        const float x = s * (0.5f * wide + 4.2f), z = s * (0.5f * high + 4.2f);
        box(out, rock, flat, x, 3.0f, 0.0f, 8.4f, 6.2f, high + 16.8f);
        box(out, top, flat, x, 6.5f, 0.0f, 8.6f, 0.9f, high + 17.0f);
        box(out, rock, flat, 0.0f, 3.0f, z, wide, 6.2f, 8.4f);
        box(out, top, flat, 0.0f, 6.5f, z, wide, 0.9f, 8.6f);
    }
    // what is on the board, rising and sinking
    const float bob = 0.5f + 0.5f * sinf(4.0f * m_seconds);
    const auto shownAt = [&](const Square &s) {
        return place(static_cast<float>(wrapped(s.x, kWide)),
                     static_cast<float>(wrapped(s.z, kHigh)), 1.0f + 0.8f * bob);
    };
    {
        const Frame f = facing(shownAt(m_food), 0.0f, 1.0f).turned(70.0f * m_seconds);
        const size_t first = out.size();
        cart(out, f, wagonColour(m_wagons), {250, 246, 236});
        enlarge(out, first, f.at, 1.25f);
        light(out, first, 0.25f);
    }
    if (m_goldLeft > 0.0f && (m_goldLeft > 2.5f || sinf(18.0f * m_goldLeft) > -0.3f))
    {
        const Frame f = facing(shownAt(m_gold), 0.0f, 1.0f).turned(120.0f * m_seconds);
        box(out, paint({255, 206, 60}, 0.9f), f.rolled(45.0f), 0.8f, 1.6f, 0.0f, 3.2f, 3.2f, 3.2f);
    }
    // rails under the train, then the train, twice where it is in a tunnel
    const Prop sleeper = paint({116, 82, 50}), iron = paint({226, 230, 238}, 0.1f);
    const auto twice = [&](const Spot &at, auto &&draw) {
        const float x = at.x - static_cast<float>(kWide) * floorf((at.x + 0.5f) / kWide);
        const float z = at.z - static_cast<float>(kHigh) * floorf((at.z + 0.5f) / kHigh);
        const float w = static_cast<float>(kWide), h = static_cast<float>(kHigh);
        draw(x, z);
        if (x < 0.0f)
            draw(x + w, z);
        else if (x > w - 1.0f)
            draw(x - w, z);
        if (z < 0.0f)
            draw(x, z + h);
        else if (z > h - 1.0f)
            draw(x, z - h);
    };
    for (float back = 0.0f; back < static_cast<float>(m_wagons) + 0.9f; back += 0.5f)
    {
        const Spot at = behind(back), next = behind(back + 0.2f);
        const float x = at.x - next.x, z = at.z - next.z;
        twice(at, [&](float px, float pz) {
            const Frame f = facing(place(px, pz, 0.8f), x, z);
            box(out, sleeper, f, 0.0f, 0.0f, 0.0f, 3.6f, 0.3f, 0.8f);
            for (const float s : {-1.0f, 1.0f})
                box(out, iron, f, s, 0.25f, 0.0f, 0.4f, 0.3f, 4.3f);
        });
    }
    for (int i = 0; i <= m_wagons; ++i)
    {
        const float back = static_cast<float>(i);
        Spot at = behind(back);
        float wayX = cosf(m_yaw / 57.29578f), wayZ = sinf(m_yaw / 57.29578f);
        if (i > 0) // cuts its corners a little, as wagons do
        {
            const Spot a = behind(back - 0.32f), b = behind(back + 0.32f);
            at = {0.5f * (a.x + b.x), 0.5f * (a.z + b.z)};
            wayX = a.x - b.x;
            wayZ = a.z - b.z;
        }
        const float off = m_over ? (std::min)(1.0f, 3.0f * m_sinceOver) : 0.0f;
        const float shake = m_blocked > 0.0f && i == 0 ? 0.15f * sinf(70.0f * m_seconds) : 0.0f;
        twice(at, [&](float x, float z) {
            Frame f = facing(place(x + shake, z, 1.0f), wayX, wayZ);
            f = f.moved((i % 2 == 0 ? 1.2f : -1.2f) * off, 0.8f * off, 0.0f)
                    .rolled((i % 2 == 0 ? 55.0f : -55.0f) * off);
            const size_t first = out.size();
            if (i == 0)
                engine(out, f, {216, 52, 44});
            else
            {
                cart(out, f, wagonColour(i - 1), {250, 246, 236});
                enlarge(out, first, f.at, 1.3f);
            }
        });
    }
    if (m_over && m_sinceOver < 1.2f)
    {
        const Colour bits[] = {{255, 214, 90}, {255, 120, 40}, {120, 120, 126}};
        const Spot at = behind(0.0f);
        twice(at, [&](float x, float z) {
            burst(out, place(x, z, 3.0f), m_sinceOver, 1.2f, 30, 26.0f, 2.2f, 5, bits, 3, 1.0f);
        });
    }
    else if (sincePicked() < 0.7f)
    {
        const Colour bits[] = {{255, 236, 120}, {255, 255, 255}, wagonColour(m_wagons - 1)};
        const Spot at = behind(0.0f);
        burst(out,
              place(at.x - static_cast<float>(kWide) * floorf((at.x + 0.5f) / kWide),
                    at.z - static_cast<float>(kHigh) * floorf((at.z + 0.5f) / kHigh), 3.0f),
              sincePicked(), 0.7f, 14, 16.0f, 1.1f, m_wagons, bits, 3, 0.9f);
    }
    return out;
}
