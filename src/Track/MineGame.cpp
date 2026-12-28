/************************************************************************
     File:        MineGame.cpp

     Comment:     See MineGame.h.

*************************************************************************/

#include "MineGame.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"

using namespace GameProps;

namespace
{
constexpr float kTop = 170.0f;  // the grass, high over the open sea
constexpr int kSeen = 13;       // rows above and below the train that are drawn
constexpr float kDrive = 0.13f; // seconds a square
constexpr float kLavaTakes = 9.0f;
constexpr int kX[] = {0, 1, 0, -1, 0}, kZ[] = {0, 0, 1, 0, -1}; // by Way
constexpr float kNever = 1.0e6f;

int node(int x, int z)
{
    return (z + 1) * MineGame::kWide + x;
}
} // namespace

const char *MineGame::name(Part part)
{
    static const char *const names[] = {"Drill", "Fuel tank", "Hold"};
    return names[static_cast<int>(part)];
}

int MineGame::price(Part part) const
{
    constexpr int kPrices[kParts][kMost - 1] = {
        {50, 180, 480, 1100}, {40, 140, 360, 800}, {40, 140, 360, 800}};
    const int so = level(part);
    return so >= kMost ? 0 : kPrices[static_cast<int>(part)][so - 1];
}

int MineGame::worthOf(Stuff stuff)
{
    switch (stuff)
    {
    case Stuff::Coal:
        return 5;
    case Stuff::Iron:
        return 12;
    case Stuff::Gold:
        return 30;
    case Stuff::Emerald:
        return 60;
    case Stuff::Diamond:
        return 110;
    default:
        return 0;
    }
}

int MineGame::roll(int sides)
{
    m_random = m_random * 1103515245u + 12345u;
    return static_cast<int>((m_random >> 16) % static_cast<unsigned int>(sides));
}

Pnt3f MineGame::place(float x, float z)
{
    return Pnt3f(kRingX + kCell * (x - 0.5f * static_cast<float>(kWide - 1)),
                 kTop - kCell * (z + 0.5f), kRingZ);
}

void MineGame::start(unsigned int seed)
{
    m_random = seed * 7919u + 17u;
    m_blocks.assign(static_cast<size_t>(kWide * kDeep), Stuff::Ground);
    for (int z = 0; z < kDeep; ++z)
        for (int x = 0; x < kWide; ++x)
        {
            Stuff &block = m_blocks[static_cast<size_t>(z * kWide + x)];
            if (z >= 10 && z < kDeep - 2 && roll(100) < 5)
            {
                block = Stuff::Lava;
                continue;
            }
            if (z < 1 || roll(100) >= 17)
                continue;
            // the deeper, the better
            const int luck = z + roll(12);
            block = luck < 10   ? Stuff::Coal
                    : luck < 18 ? Stuff::Iron
                    : luck < 28 ? Stuff::Gold
                    : luck < 37 ? Stuff::Emerald
                                : Stuff::Diamond;
        }
    for (int x = kWide / 2 - 1; x <= kWide / 2 + 1; ++x)
        for (int z = kDeep - 2; z < kDeep; ++z)
            m_blocks[static_cast<size_t>(z * kWide + x)] = Stuff::Heart;
    std::fill(m_levels, m_levels + kParts, 1);
    m_x = kWide / 2 - 2;
    m_z = -1;
    m_held = m_tapped = Way::None;
    m_facing = Way::Right;
    m_part = m_turn = m_seconds = m_sinceWon = 0.0f;
    m_coins = m_load = m_worth = m_newsAmount = 0;
    m_newsAt = -9.0f;
    m_news = News::None;
    m_home = m_won = m_moving = false;
    m_fuel = tank();
}

void MineGame::say(News news, int amount)
{
    m_news = news;
    m_newsAmount = amount;
    m_newsAt = m_seconds;
}

float MineGame::timeFor(int x, int z) const
{
    if (at(x, z) == Stuff::Open || at(x, z) == Stuff::Lava)
        return kDrive;
    const float hard = z < 8 ? 0.4f : z < 20 ? 1.1f : 2.6f;
    return kDrive + hard / (1.0f + 0.55f * static_cast<float>(level(Part::Drill) - 1));
}

void MineGame::go(Way way)
{
    if (way != Way::None && way != m_held)
        m_tapped = way;
    m_held = way;
    if (way != Way::None)
        m_home = false;
}

void MineGame::goHome()
{
    if (m_z >= 0 && !m_won)
        m_home = !m_home;
    m_tapped = Way::None;
}

bool MineGame::buy(Part part)
{
    const int cost = price(part);
    if (!atTop() || cost == 0 || m_coins < cost)
        return false;
    m_coins -= cost;
    ++m_levels[static_cast<size_t>(part)];
    m_fuel = tank();
    say(News::Bought, cost);
    return true;
}

void MineGame::reach(int fromX, int fromZ, bool digs, std::vector<float> &time,
                     std::vector<int> &from) const
{
    const auto size = static_cast<size_t>(kWide * (kDeep + 1));
    time.assign(size, kNever);
    from.assign(size, -1);
    time[static_cast<size_t>(node(fromX, fromZ))] = 0.0f;
    std::vector<bool> done(size, false);
    for (;;)
    {
        int best = -1;
        for (size_t i = 0; i < size; ++i)
            if (!done[i] && time[i] < kNever &&
                (best < 0 || time[i] < time[static_cast<size_t>(best)]))
                best = static_cast<int>(i);
        if (best < 0)
            return;
        done[static_cast<size_t>(best)] = true;
        const int x = best % kWide, z = best / kWide - 1;
        for (int k = 1; k <= 4; ++k)
        {
            const int nx = x + kX[k], nz = z + kZ[k];
            if (!on(nx, nz) || (!digs && at(nx, nz) != Stuff::Open) || at(nx, nz) == Stuff::Lava ||
                (m_load >= room() && ore(at(nx, nz))))
                continue;
            const auto next = static_cast<size_t>(node(nx, nz));
            const float so = time[static_cast<size_t>(best)] + timeFor(nx, nz);
            if (so < time[next])
            {
                time[next] = so;
                from[next] = best;
            }
        }
    }
}

MineGame::Way MineGame::wayTo(int x, int z, const std::vector<int> &from) const
{
    int here = node(x, z);
    const int start = node(m_x, m_z);
    while (here >= 0 && from[static_cast<size_t>(here)] != start)
        here = from[static_cast<size_t>(here)];
    if (here < 0)
        return Way::None;
    for (int k = 1; k <= 4; ++k)
        if (on(m_x + kX[k], m_z + kZ[k]) && node(m_x + kX[k], m_z + kZ[k]) == here)
            return static_cast<Way>(k);
    return Way::None;
}

void MineGame::pilot()
{
    if (m_won || m_home)
        return;
    if (m_moving) // (thinks again at every square)
    {
        go(Way::None);
        return;
    }
    if (atTop())
        for (const Part part : {Part::Drill, Part::Tank, Part::Hold})
            if (level(part) <= level(Part::Drill) || part == Part::Drill)
                buy(part);
    std::vector<float> time, back;
    std::vector<int> from, home;
    reach(m_x, m_z, true, time, from);
    const float up = static_cast<float>(m_z + 1) * kDrive * 1.6f + 3.0f;
    if (m_z >= 0 && (m_load >= room() || m_fuel < up))
    {
        go(Way::None);
        m_home = true;
        return;
    }
    // with a good drill and tank, for the crystal; else what pays best
    if (level(Part::Drill) >= 4 && level(Part::Tank) >= 3)
    {
        go(wayTo(kWide / 2, kDeep - 2, from));
        return;
    }
    float best = 0.0f;
    int goalX = m_x, goalZ = m_z;
    for (int z = 0; z < kDeep; ++z)
        for (int x = 0; x < kWide; ++x)
        {
            const float takes = time[static_cast<size_t>(node(x, z))];
            const float needs = takes + static_cast<float>(z) * kDrive * 1.6f + 3.0f;
            if (!ore(at(x, z)) || needs > m_fuel)
                continue;
            const float pays = static_cast<float>(worthOf(at(x, z))) / (takes + 1.0f);
            if (pays > best)
            {
                best = pays;
                goalX = x;
                goalZ = z;
            }
        }
    if (best <= 0.0f && m_z >= 0)
    {
        go(Way::None);
        m_home = true;
        return;
    }
    go(best > 0.0f ? wayTo(goalX, goalZ, from) : Way::Down);
}

void MineGame::arrive()
{
    m_x = m_toX;
    m_z = m_toZ;
    m_moving = false;
    m_part = 0.0f;
    if (m_z >= 0)
    {
        Stuff &block = m_blocks[static_cast<size_t>(m_z * kWide + m_x)];
        const Stuff was = block;
        block = Stuff::Open;
        if (ore(was))
        {
            ++m_load;
            m_worth += worthOf(was);
            say(News::Found, worthOf(was));
        }
        else if (was == Stuff::Lava)
        {
            m_fuel -= kLavaTakes;
            say(News::Lava, 0);
        }
        else if (was == Stuff::Heart)
        {
            m_won = true;
            m_home = false;
        }
        return;
    }
    m_home = false;
    m_facing = Way::Right;
    if (m_load > 0)
    {
        m_coins += m_worth;
        say(News::Sold, m_worth);
        m_load = m_worth = 0;
    }
}

void MineGame::advance(float seconds)
{
    if (m_won)
    {
        m_sinceWon += seconds;
        return;
    }
    m_seconds += seconds;
    if (m_z < 0 && (!m_moving || m_toZ < 0))
        m_fuel = tank();
    else if (m_moving) // (standing still costs nothing)
        m_fuel -= seconds;
    // the train swings round to the way it goes
    constexpr float kTurns[] = {0.0f, 0.0f, -90.0f, 180.0f, 90.0f};
    float off = kTurns[static_cast<int>(m_facing)] - m_turn;
    off -= 360.0f * floorf(off / 360.0f + 0.5f);
    m_turn += off * (1.0f - expf(-18.0f * seconds));
    if (m_fuel <= 0.0f)
    {
        // towed home; half of what it had is gone
        const int kept = m_worth / 2;
        m_coins += kept;
        m_load = m_worth = 0;
        m_toX = m_x;
        m_toZ = -1;
        arrive();
        m_held = m_tapped = Way::None;
        m_facing = Way::Right;
        m_fuel = tank();
        say(News::Towed, kept);
        return;
    }
    if (m_moving)
    {
        m_part += seconds / m_takes;
        if (m_part < 1.0f)
            return;
        arrive();
        if (m_won)
            return;
    }
    Way way = m_held != Way::None ? m_held : m_tapped;
    m_tapped = Way::None;
    if (m_home)
    {
        std::vector<float> time;
        std::vector<int> from;
        reach(m_x, m_z, false, time, from);
        int top = 0;
        for (int x = 1; x < kWide; ++x)
            if (time[static_cast<size_t>(node(x, -1))] < time[static_cast<size_t>(node(top, -1))])
                top = x;
        way = wayTo(top, -1, from);
    }
    if (way == Way::None)
        return;
    m_facing = way;
    const int x = m_x + kX[static_cast<int>(way)], z = m_z + kZ[static_cast<int>(way)];
    if (!on(x, z))
        return;
    if (ore(at(x, z)) && m_load >= room())
    {
        if (m_news != News::Full || sinceNews() > 1.5f)
            say(News::Full, 0);
        return;
    }
    m_toX = x;
    m_toZ = z;
    m_takes = timeFor(x, z);
    m_part = 0.0f;
    m_moving = true;
}

Pnt3f MineGame::at() const
{
    // it digs first, then moves in
    const bool digs = m_moving && at(m_toX, m_toZ) != Stuff::Open;
    const float part = !m_moving ? 0.0f : digs ? (std::max)(0.0f, 2.0f * m_part - 1.0f) : m_part;
    return place(static_cast<float>(m_x) + part * static_cast<float>(m_toX - m_x),
                 static_cast<float>(m_z) + part * static_cast<float>(m_toZ - m_z));
}

std::vector<Prop> MineGame::boxes() const
{
    std::vector<Prop> out;
    const auto depth = static_cast<float>(kDeep), wide = kCell * static_cast<float>(kWide);
    const auto ground = [](int z, int shade) {
        const Colour base = z < 8    ? Colour{150, 106, 70}
                            : z < 20 ? Colour{132, 134, 144}
                                     : Colour{84, 82, 104};
        const auto by = [shade](int value) { return static_cast<unsigned char>(value + shade); };
        return Colour{by(base.r), by(base.g), by(base.b)};
    };
    const Frame flat = facing(place(0.5f * static_cast<float>(kWide - 1), -0.5f), 0.0f, 1.0f);
    // the grass, the town, and the rock under it all
    box(out, paint({104, 176, 78}), flat, 0.0f, 0.0f, -5.0f, wide + 10.0f, 0.7f, 14.5f);
    box(out, paint({150, 106, 70}), flat, 0.0f, -2.2f, -9.0f, wide + 9.0f, 4.0f, 6.0f);
    const auto middle = static_cast<int>(floorf((kTop - at().y) / kCell));
    const int firstRow = (std::max)(0, middle - kSeen),
              lastRow = (std::min)(kDeep - 1, middle + kSeen);
    for (int z = firstRow; z <= lastRow; ++z)
    {
        const Frame f =
            facing(place(0.5f * static_cast<float>(kWide - 1), static_cast<float>(z)), 0.0f, 1.0f);
        // what is seen through what is dug, and the walls at both ends
        box(out, paint(ground(z, -46)), f, 0.0f, 0.0f, -kCell, wide, kCell, 2.0f);
        for (const float s : {-1.0f, 1.0f})
            box(out, paint(ground(z, -14)), f, s * (0.5f * wide + 2.2f), 0.0f, -2.0f, 4.4f, kCell,
                8.0f);
        for (int x = 0; x < kWide; ++x)
        {
            const Stuff stuff = at(x, z);
            const Frame b = facing(place(static_cast<float>(x), static_cast<float>(z)), 0.0f, 1.0f);
            const int mix = (x * 7 + z * 13 + (x * z) % 5) % 4;
            if (stuff == Stuff::Open)
            {
                if ((x * 5 + z * 3) % 7 == 0) // a torch on the wall behind
                {
                    box(out, paint({120, 84, 50}), b, 0.0f, 0.0f, -2.6f, 0.4f, 1.6f, 0.4f);
                    box(out, paint({255, 200, 90}, 1.5f), b, 0.0f, 1.0f, -2.6f, 0.6f, 0.6f, 0.6f);
                }
                continue;
            }
            const bool digging = m_moving && x == m_toX && z == m_toZ;
            const float size = digging ? 1.0f - 0.85f * m_part : 1.0f;
            const float shake = digging ? 0.12f * sinf(80.0f * m_seconds) : 0.0f;
            if (stuff == Stuff::Lava)
            {
                box(out, paint({232, 52, 16}, 0.8f + 0.2f * sinf(3.0f * m_seconds + b.at.x)), b,
                    0.0f, 0.0f, 0.0f, kCell * size, kCell * size, kCell);
                continue;
            }
            if (stuff == Stuff::Heart)
            {
                box(out, paint({110, 236, 255}, 0.9f + 0.3f * sinf(2.5f * m_seconds)), b, 0.0f,
                    0.0f, 0.0f, kCell * size, kCell * size, kCell);
                continue;
            }
            box(out, paint(ground(z, 5 * mix - 8)), b, shake, 0.0f, 0.0f, kCell * size,
                kCell * size, kCell);
            if (!ore(stuff))
                continue;
            constexpr Colour kOres[] = {
                {34, 34, 40}, {232, 176, 140}, {255, 210, 60}, {60, 230, 120}, {120, 240, 255}};
            const int which = static_cast<int>(stuff) - static_cast<int>(Stuff::Coal);
            const Prop nugget = paint(kOres[which], which < 2 ? 0.1f : 0.45f);
            constexpr float kSpots[][3] = {
                {-0.9f, 0.8f, 1.1f}, {0.8f, 0.2f, 1.3f}, {-0.4f, -1.0f, 1.2f}};
            for (const auto &spot : kSpots)
                box(out, nugget, b, spot[0] * size + shake, spot[1] * size, 0.5f * kCell,
                    spot[2] * size, spot[2] * size, 0.5f);
        }
    }
    if (lastRow == kDeep - 1)
    {
        const Frame f = facing(place(0.5f * static_cast<float>(kWide - 1), depth), 0.0f, 1.0f);
        for (int i = 0; i < 4; ++i)
            box(out, paint(ground(kDeep, -16 - 5 * i)), f, 0.0f, -kCell * static_cast<float>(i),
                -2.0f, wide + 8.0f - 15.0f * static_cast<float>(i), kCell, 9.0f);
    }
    if (firstRow == 0)
    {
        // a shop, a tree, a lamp
        const Frame shop = flat.moved(15.0f, 0.4f, -7.0f);
        thing(out, Thing::Stall, shop, m_seconds);
        thing(out, Thing::Tree, flat.moved(-24.0f, 0.4f, -7.0f), m_seconds);
        thing(out, Thing::Tree, flat.moved(27.0f, 0.4f, -8.5f), m_seconds);
        thing(out, Thing::Lamp, flat.moved(-12.0f, 0.4f, -6.0f), m_seconds);
    }
    // the train with its drill, on its side as it goes
    Frame f = facing(at(), 1.0f, 0.0f).pitched(m_turn);
    if (m_facing == Way::Left && fabsf(fabsf(m_turn) - 180.0f) < 60.0f)
        f = f.rolled(180.0f); // (not on its roof)
    const bool digs = m_moving && at(m_toX, m_toZ) != Stuff::Open;
    const float hum = digs ? 0.1f * sinf(90.0f * m_seconds) : 0.0f;
    const Frame body = f.moved(hum, -1.6f, -0.5f);
    const size_t first = out.size();
    engine(out, body, {236, 160, 40});
    enlarge(out, first, body.at, 0.5f);
    light(out, first, 0.3f);
    constexpr Colour kDrills[] = {
        {170, 174, 184}, {222, 170, 120}, {255, 210, 70}, {90, 230, 130}, {130, 240, 255}};
    const Colour metal = kDrills[level(Part::Drill) - 1];
    for (int i = 0; i < 4; ++i)
    {
        const float w = 2.6f - 0.6f * static_cast<float>(i);
        box(out, paint(metal, 0.25f, Materials::Steel),
            f.moved(hum, -0.2f, 1.9f + 0.45f * static_cast<float>(i))
                .rolled((m_moving ? 900.0f : 0.0f) * m_seconds + 22.0f * static_cast<float>(i)),
            0.0f, 0.0f, 0.0f, w, w, 0.5f);
    }
    box(out, paint({255, 246, 200}, 1.6f), f, 0.0f, 0.9f, 1.6f, 0.7f, 0.5f, 0.3f);
    if (sinceNews() < 0.7f && (m_news == News::Found || m_news == News::Lava))
    {
        const Colour good[] = {{255, 230, 110}, {255, 255, 255}, {255, 196, 60}};
        const Colour bad[] = {{255, 120, 30}, {255, 200, 60}, {90, 60, 50}};
        burst(out, at(), sinceNews(), 0.7f, 14, 12.0f, 0.8f, static_cast<int>(m_newsAt * 60.0f),
              m_news == News::Found ? good : bad, 3, 1.0f);
    }
    if (m_won && m_sinceWon < 2.5f)
    {
        const Colour bits[] = {{120, 240, 255}, {255, 255, 255}, {255, 220, 90}, {255, 120, 190}};
        burst(out, at(), m_sinceWon, 2.5f, 60, 26.0f, 1.4f, 9, bits, 4, 1.1f);
    }
    return out;
}
