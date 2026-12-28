/************************************************************************
     File:        DispatchGame.cpp

     Comment:     See DispatchGame.h.

*************************************************************************/

#include "DispatchGame.h"

#include <math.h>

#include <algorithm>

using namespace GameProps;

namespace
{
constexpr int kStation = DispatchGame::kSwitches; // the first station's node
constexpr int kCars = 3;
constexpr float kCarEvery = 7.4f, kTrainLong = kCarEvery * static_cast<float>(kCars);
constexpr float kPiece = 4.0f;
constexpr int kOpensAt[] = {0, 0, 5, 14, 26}; // delivered trains
constexpr int kOrder[] = {1, 3, 0, 4, 2};     // which station opens when
constexpr int kSeen = 4;                      // trains known beforehand

Pnt3f bent(const Pnt3f &a, const Pnt3f &b, float part)
{
    // out of a and into b along x
    const float reach = 0.5f * (b.x - a.x), q = 1.0f - part;
    const float w0 = q * q * q, w1 = 3.0f * q * q * part, w2 = 3.0f * q * part * part,
                w3 = part * part * part;
    return Pnt3f(w0 * a.x + w1 * (a.x + reach) + w2 * (b.x - reach) + w3 * b.x, a.y,
                 (w0 + w1) * a.z + (w2 + w3) * b.z);
}
} // namespace

Colour DispatchGame::colour(int station)
{
    constexpr Colour kColours[] = {
        {246, 196, 50}, {222, 56, 48}, {176, 88, 220}, {58, 120, 232}, {74, 190, 84}};
    return kColours[station];
}

DispatchGame::DispatchGame()
{
    constexpr float kPlaces[][2] = {{-52.0f, 2.0f}, {-10.0f, -26.0f}, {-14.0f, 30.0f},
                                    {24.0f, 18.0f}, {62.0f, -48.0f},  {62.0f, -23.0f},
                                    {62.0f, 2.0f},  {62.0f, 27.0f},   {62.0f, 52.0f}};
    for (const auto &p : kPlaces)
    {
        Node node;
        node.at = Pnt3f(p[0], 0.8f, p[1]);
        m_nodes.push_back(node);
    }
    const auto line = [this](const Pnt3f &from, int to) {
        const Pnt3f &b = m_nodes[static_cast<size_t>(to)].at;
        Line made;
        made.to = to;
        // points of the same distance from one another
        Pnt3f last = from;
        made.points.push_back(from);
        for (int i = 1; i <= 2000; ++i)
        {
            const Pnt3f at = bent(from, b, static_cast<float>(i) / 2000.0f);
            if (hypotf(at.x - last.x, at.z - last.z) < 1.0f)
                continue;
            made.points.push_back(at);
            last = at;
        }
        m_lines.push_back(made);
        return static_cast<int>(m_lines.size()) - 1;
    };
    line(Pnt3f(-112.0f, 0.8f, 2.0f), 0);
    const auto split = [&](int node, int up, int down) {
        Node &n = m_nodes[static_cast<size_t>(node)];
        const Pnt3f from = n.at;
        const int a = line(from, up), b = line(from, down);
        n.lines[0] = a;
        n.lines[1] = b;
    };
    split(0, 1, 2);
    split(1, kStation, kStation + 1);
    split(2, 3, kStation + 4);
    split(3, kStation + 2, kStation + 3);
    start(1);
}

int DispatchGame::roll(int sides)
{
    m_random = m_random * 1103515245u + 12345u;
    return static_cast<int>((m_random >> 16) % static_cast<unsigned int>(sides));
}

bool DispatchGame::reaches(int line, int station) const
{
    const int to = m_lines[static_cast<size_t>(line)].to;
    if (to >= kStation)
        return to == kStation + station;
    const Node &node = m_nodes[static_cast<size_t>(to)];
    return reaches(node.lines[0], station) || reaches(node.lines[1], station);
}

bool DispatchGame::leads(int line) const
{
    for (int i = 0; i < m_open; ++i)
        if (reaches(line, kOrder[i]))
            return true;
    return false;
}

bool DispatchGame::open(int which) const
{
    const Node &node = m_nodes[static_cast<size_t>(which)];
    return leads(node.lines[0]) && leads(node.lines[1]);
}

void DispatchGame::setLocked()
{
    for (int i = 0; i < kSwitches; ++i)
        if (!open(i))
            m_nodes[static_cast<size_t>(i)].second =
                leads(m_nodes[static_cast<size_t>(i)].lines[1]);
}

void DispatchGame::start(unsigned int seed)
{
    m_random = seed * 7919u + 17u;
    m_trains.clear();
    m_puffs.clear();
    m_coming.clear();
    m_open = 2;
    m_delivered = m_score = m_streak = 0;
    m_hearts = kHearts;
    m_seconds = m_sinceOver = 0.0f;
    m_due = 1.0f;
    m_openedAt = m_arrivedAt = -9.0f;
    for (Node &node : m_nodes)
    {
        node.second = false;
        node.shown = 0.0f;
    }
    setLocked();
    while (static_cast<int>(m_coming.size()) < kSeen)
        m_coming.push_back(kOrder[roll(m_open)]);
}

float DispatchGame::every() const
{
    return (std::max)(2.1f, 5.6f - 0.075f * static_cast<float>(m_delivered));
}

bool DispatchGame::flip(int which)
{
    if (over() || which < 0 || which >= kSwitches || !open(which))
        return false;
    Node &node = m_nodes[static_cast<size_t>(which)];
    node.second = !node.second;
    return true;
}

int DispatchGame::switchAt(const Pnt3f &ground) const
{
    int found = -1;
    float least = 20.0f;
    for (int i = 0; i < kSwitches; ++i)
    {
        const Pnt3f &at = placeOf(i);
        // (the arrow is a little ahead of where the rails part)
        const float away = hypotf(ground.x - at.x - 5.0f, ground.z - at.z);
        if (open(i) && away < least)
        {
            least = away;
            found = i;
        }
    }
    return found;
}

void DispatchGame::pilot()
{
    for (int i = 0; i < kSwitches; ++i)
    {
        const Train *first = nullptr;
        float left = 60.0f;
        for (const Train &train : m_trains)
            if (!train.in && m_lines[static_cast<size_t>(train.way.back())].to == i &&
                lengthOf(train) - train.front < left)
            {
                left = lengthOf(train) - train.front;
                first = &train;
            }
        if (!first || !open(i))
            continue;
        const Node &node = m_nodes[static_cast<size_t>(i)];
        const bool second = reaches(node.lines[1], first->station);
        if (second != reaches(node.lines[0], first->station) && second != node.second)
            flip(i);
    }
}

float DispatchGame::lengthOf(const Train &train) const
{
    float length = 0.0f;
    for (const int line : train.way)
        length += static_cast<float>(m_lines[static_cast<size_t>(line)].points.size() - 1);
    return length;
}

Frame DispatchGame::along(const Train &train, float at) const
{
    const Pnt3f *a = nullptr, *b = nullptr;
    float rest = (std::max)(0.0f, at);
    for (const int which : train.way)
    {
        const std::vector<Pnt3f> &points = m_lines[static_cast<size_t>(which)].points;
        const auto last = static_cast<float>(points.size() - 1);
        const size_t i = (std::min)(static_cast<size_t>(rest), points.size() - 2);
        a = &points[i];
        b = &points[i + 1];
        if (rest <= last)
        {
            rest -= static_cast<float>(i);
            break;
        }
        rest -= last;
        if (which == train.way.back())
            rest += 1.0f; // straight on, into the shed
    }
    const float dx = b->x - a->x, dz = b->z - a->z;
    return facing(Pnt3f(a->x + dx * rest, a->y, a->z + dz * rest), dx, dz);
}

void DispatchGame::advance(float seconds)
{
    m_seconds += seconds;
    for (Node &node : m_nodes)
        node.shown += ((node.second ? 1.0f : 0.0f) - node.shown) * (1.0f - expf(-18.0f * seconds));
    m_puffs.erase(std::remove_if(m_puffs.begin(), m_puffs.end(),
                                 [this](const Puff &p) { return m_seconds - p.since > 1.2f; }),
                  m_puffs.end());
    if (over())
    {
        m_sinceOver += seconds;
        return;
    }
    m_due -= seconds;
    if (m_due <= 0.0f)
    {
        Train train;
        train.station = m_coming.front();
        train.way.push_back(0);
        train.speed = 17.0f; // (all alike: none catches another up)
        m_trains.push_back(train);
        m_coming.pop_front();
        m_coming.push_back(kOrder[roll(m_open)]);
        m_due = every();
    }
    for (Train &train : m_trains)
    {
        train.front += train.speed * seconds;
        while (!train.in && train.front >= lengthOf(train))
        {
            const int to = m_lines[static_cast<size_t>(train.way.back())].to;
            if (to < kStation)
            {
                const Node &node = m_nodes[static_cast<size_t>(to)];
                train.way.push_back(node.lines[node.second ? 1 : 0]);
                continue;
            }
            train.in = true;
            m_right = to - kStation == train.station;
            m_arrivedAt = m_seconds;
            Puff puff;
            puff.at = m_nodes[static_cast<size_t>(to)].at;
            puff.since = m_seconds;
            puff.right = m_right;
            puff.station = train.station;
            m_puffs.push_back(puff);
            if (!m_right)
            {
                --m_hearts;
                m_streak = 0;
                continue;
            }
            ++m_delivered;
            ++m_streak;
            m_score += 1 + (std::min)(m_streak / 5, 4);
            if (m_open < kStations && m_delivered >= kOpensAt[m_open])
            {
                ++m_open;
                m_openedAt = m_seconds;
                setLocked();
                m_coming.back() = kOrder[m_open - 1]; // one of its own comes soon
            }
        }
    }
    m_trains.erase(std::remove_if(m_trains.begin(), m_trains.end(),
                                  [this](const Train &train) {
                                      return train.in &&
                                             train.front > lengthOf(train) + kTrainLong + 10.0f;
                                  }),
                   m_trains.end());
}

std::vector<Prop> DispatchGame::boxes(int hover) const
{
    std::vector<Prop> out;
    const Prop wood = paint({116, 82, 50}), iron = paint({96, 98, 108});
    const Prop bright = paint({255, 244, 170}, 0.7f);
    for (size_t i = 0; i < m_lines.size(); ++i)
    {
        const Line &line = m_lines[i];
        if (!leads(static_cast<int>(i)))
            continue;
        // the way the switches make now shines from where it parts
        const Node *from = nullptr;
        for (int k = 0; k < kSwitches; ++k)
            if (m_nodes[static_cast<size_t>(k)].lines[0] == static_cast<int>(i) ||
                m_nodes[static_cast<size_t>(k)].lines[1] == static_cast<int>(i))
                from = &m_nodes[static_cast<size_t>(k)];
        const bool chosen = !from || from->lines[from->second ? 1 : 0] == static_cast<int>(i);
        const auto every = static_cast<size_t>(kPiece);
        for (size_t p = 0; p + 1 < line.points.size(); p += every)
        {
            const Pnt3f &a = line.points[p];
            const Pnt3f &b = line.points[(std::min)(p + every, line.points.size() - 1)];
            const Frame f = facing(a, b.x - a.x, b.z - a.z);
            box(out, wood, f, 0.0f, 0.0f, 0.0f, 4.2f, 0.4f, 1.3f);
            for (const float s : {-1.15f, 1.15f})
                beam(out, chosen && from ? bright : iron, f, f.point(s, 0.35f, 0.0f),
                     Pnt3f(b.x + f.side.x * s, b.y + 0.35f, b.z + f.side.z * s), 0.5f, 0.4f);
        }
    }
    // the switches: a plate with an arrow, along the way they make
    for (int i = 0; i < kSwitches; ++i)
    {
        const Node &node = m_nodes[static_cast<size_t>(i)];
        if (!open(i))
            continue;
        const Pnt3f &up =
            m_nodes[static_cast<size_t>(m_lines[static_cast<size_t>(node.lines[0])].to)].at;
        const Pnt3f &down =
            m_nodes[static_cast<size_t>(m_lines[static_cast<size_t>(node.lines[1])].to)].at;
        const float slope =
            (up.z - node.at.z) * (1.0f - node.shown) + (down.z - node.at.z) * node.shown;
        const float ahead = up.x - node.at.x;
        const bool over = i == hover;
        const Frame f = facing(Pnt3f(node.at.x + 5.0f, 5.4f, node.at.z), ahead, 1.5f * slope);
        const Prop plate =
            paint(over ? Colour{90, 96, 120} : Colour{52, 56, 74}, over ? 0.3f : 0.1f);
        const Prop white = paint({255, 250, 220}, 1.0f);
        box(out, paint({80, 84, 96}), facing(f.at, 0.0f, 1.0f), 0.0f, -2.8f, 0.0f, 1.2f, 5.0f,
            1.2f);
        for (int k = 0; k < 2; ++k) // (a plate with its corners cut)
            box(out, plate, f, 0.0f, 0.0f, 0.0f, k == 0 ? 12.0f : 9.0f, 0.8f,
                k == 0 ? 9.0f : 12.0f);
        box(out, white, f, 0.0f, 0.55f, -1.4f, 1.7f, 0.4f, 6.0f);
        for (const float s : {-1.0f, 1.0f})
            box(out, white, f.moved(s * 1.4f, 0.55f, 2.6f).turned(-s * 45.0f), 0.0f, 0.0f, 0.0f,
                1.7f, 0.4f, 5.0f);
    }
    // the stations: a shed the train goes into
    for (int i = 0; i < kStations; ++i)
    {
        const int at = static_cast<int>(std::find(kOrder, kOrder + kStations, i) - kOrder);
        if (at >= m_open)
            continue;
        const float rises = at == m_open - 1 ? (std::min)(1.0f, sinceOpened() / 0.6f) : 1.0f;
        const Pnt3f &where = m_nodes[static_cast<size_t>(kStation + i)].at;
        const Frame f = facing(Pnt3f(where.x, 0.3f - 12.0f * (1.0f - rises), where.z), 1.0f, 0.0f);
        const Prop walls = paint(colour(i), 0.12f), roof = paint({246, 242, 232}, 0.05f);
        for (const float s : {-1.0f, 1.0f})
            box(out, walls, f, s * 5.0f, 4.0f, 14.0f, 1.6f, 8.0f, 27.0f);
        box(out, walls, f, 0.0f, 4.0f, 28.0f, 11.6f, 8.0f, 1.4f);
        box(out, walls, f, 0.0f, 8.6f, 14.0f, 13.0f, 1.6f, 29.0f);
        box(out, roof, f, 0.0f, 9.7f, 14.0f, 8.0f, 0.8f, 25.0f);
        box(out, walls, f, 0.0f, 10.4f, 14.0f, 4.0f, 0.8f, 21.0f);
    }
    // the hill they come out of
    const Frame hill = facing(Pnt3f(-104.0f, 0.0f, 2.0f), 1.0f, 0.0f);
    box(out, paint({122, 126, 138}), hill, 0.0f, 5.0f, 0.0f, 20.0f, 10.0f, 16.0f);
    box(out, paint({104, 164, 84}), hill, 0.0f, 10.4f, 0.0f, 22.0f, 1.2f, 17.0f);
    box(out, paint({24, 24, 30}), hill, 0.0f, 3.4f, 7.8f, 6.4f, 6.6f, 0.8f);
    for (const Train &train : m_trains)
        for (int i = 0; i < kCars; ++i)
        {
            const float at = train.front - 3.0f - kCarEvery * static_cast<float>(i);
            // not before it is out of the hill, nor behind the shed
            if (at < 8.0f || at > lengthOf(train) + 22.0f)
                continue;
            const Frame f = along(train, at).moved(0.0f, 0.4f, 0.0f);
            const size_t first = out.size();
            if (i == 0)
                engine(out, f, colour(train.station));
            else
                cart(out, f, colour(train.station), colour(train.station));
            enlarge(out, first, f.at, i == 0 ? 1.1f : 1.5f);
            light(out, first, 0.12f);
        }
    for (const Puff &p : m_puffs)
    {
        const Colour good[] = {{255, 236, 120}, {255, 255, 255}, colour(p.station)};
        const Colour bad[] = {{255, 90, 50}, {90, 90, 96}, {60, 60, 66}};
        burst(out, Pnt3f(p.at.x, 6.0f, p.at.z), m_seconds - p.since, 1.2f, p.right ? 18 : 34,
              p.right ? 18.0f : 26.0f, p.right ? 1.3f : 2.2f, p.station + 3, p.right ? good : bad,
              3, 0.9f);
    }
    return out;
}
