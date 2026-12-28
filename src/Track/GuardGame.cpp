/************************************************************************
     File:        GuardGame.cpp

     Comment:     See GuardGame.h.

*************************************************************************/

#include "GuardGame.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"

using namespace GameProps;

namespace
{
constexpr float kPiece = 4.0f;      // units of rail in one box
constexpr float kPadAside = 9.0f;   // of a tower's place from the rails
constexpr float kTrainFast = 62.0f; // units a second
constexpr int kTrainCars = 4;
constexpr float kCarLong = 7.4f;
constexpr int kStartCoins = 130;

struct Kind
{
    float health, speed, bite; // bite: of a wall, a second
    int hearts, coins;
};
Kind kindOf(Monster which)
{
    switch (which)
    {
    case Monster::Spider:
        return {15.0f, 13.0f, 10.0f, 1, 3};
    case Monster::Creeper:
        return {30.0f, 8.0f, 0.0f, 2, 4};
    case Monster::Brute:
        return {320.0f, 5.0f, 40.0f, 5, 25};
    case Monster::Zombie:
        break;
    }
    return {24.0f, 7.5f, 14.0f, 1, 3};
}

// How many of each come in a night.
constexpr int kWaves[GuardGame::kNights][4] = {{8, 0, 0, 0},   {10, 6, 0, 0},   {14, 6, 5, 0},
                                               {16, 12, 6, 1}, {22, 14, 10, 2}, {26, 20, 14, 4}};

float flat(const Pnt3f &a, const Pnt3f &b)
{
    return hypotf(a.x - b.x, a.z - b.z);
}
} // namespace

const char *GuardGame::name(Tool tool)
{
    static const char *const names[] = {"Arrow Tower", "TNT", "Wall"};
    return names[static_cast<int>(tool)];
}

int GuardGame::price(Tool tool)
{
    constexpr int kPrices[] = {40, 20, 15};
    return kPrices[static_cast<int>(tool)];
}

GuardGame::GuardGame()
{
    // from the island's western edge, back and forth, to the station in the
    // east; the rest of the round is out at sea and never seen
    const float points[][2] = {{-150, -30}, {-120, -34}, {-94, -40}, {-62, -50}, {-26, -46},
                               {-14, -20},  {-40, -4},   {-62, 14},  {-58, 44},  {-24, 56},
                               {6, 44},     {12, 14},    {20, -20},  {44, -44},  {66, -28},
                               {60, 4},     {50, 30},    {48, 60},   {50, 130},  {-60, 190},
                               {-190, 120}, {-210, 0}};
    CTrack track;
    track.points.clear();
    for (const auto &point : points)
        track.points.push_back(ControlPoint(Pnt3f(point[0], 1.0f, point[1])));
    m_path.build(track);
    float last = 1000.0f, first = 1000.0f;
    for (float s = 0.0f; s < m_path.length(); s += 1.0f)
    {
        const Pnt3f at = m_path.place(s).at;
        if (flat(at, Pnt3f(-96.0f, 0.0f, -39.0f)) < first)
        {
            first = flat(at, Pnt3f(-96.0f, 0.0f, -39.0f));
            m_from = s;
        }
        if (flat(at, Pnt3f(50.0f, 0.0f, 34.0f)) < last)
        {
            last = flat(at, Pnt3f(50.0f, 0.0f, 34.0f));
            m_to = s;
        }
    }
    const Prop wood = paint({116, 82, 50}), stone = paint({138, 140, 148});
    const Prop iron = paint({196, 200, 208}, 0.12f, Materials::Steel);
    int piece = 0;
    for (float s = m_from; s < m_to + 22.0f; s += kPiece, ++piece)
    {
        rails(m_ground, wood, iron, on(s), on(s + kPiece));
        // a place for a tower now to one side, now to the other, where no
        // other piece of the rails is near
        if (piece % 4 != 3 || s > m_to - 12.0f)
            continue;
        for (const float side :
             {piece % 8 == 3 ? kPadAside : -kPadAside, piece % 8 == 3 ? -kPadAside : kPadAside})
        {
            const Pnt3f at = on(s).point(side, -1.0f, 0.0f);
            bool room = true;
            for (float t = m_from; t < m_to + 20.0f; t += 2.0f)
                room = room && flat(m_path.place(t).at, at) > kPadAside - 1.5f;
            for (const Pnt3f &pad : m_pads)
                room = room && flat(pad, at) > 10.0f;
            if (!room)
                continue;
            m_pads.push_back(at);
            box(m_ground, stone, facing(at, 0.0f, 1.0f), 0.0f, 0.2f, 0.0f, 6.4f, 0.5f, 6.4f);
            break;
        }
    }
    // the station: platforms, a roof on posts and a clock
    const Frame station = on(m_to + 8.0f);
    const Prop plank = paint({176, 134, 84}), post = paint({150, 112, 70});
    const Prop roof = paint({206, 62, 52}), white = paint({246, 242, 232});
    for (const float s : {-1.0f, 1.0f})
    {
        box(m_ground, plank, station, s * 6.2f, 0.2f, 0.0f, 6.0f, 1.8f, 26.0f);
        for (const float z : {-11.0f, 0.0f, 11.0f})
            box(m_ground, post, station, s * 8.2f, 5.0f, z, 0.7f, 9.0f, 0.7f);
        box(m_ground, roof, station.moved(s * 4.8f, 10.6f, 0.0f).rolled(-s * 24.0f), 0.0f, 0.0f,
            0.0f, 11.6f, 0.6f, 28.0f);
        box(m_ground, paint({255, 214, 130}, 1.3f), station, s * 5.0f, 8.2f, -12.0f, 1.0f, 1.2f,
            1.0f);
    }
    box(m_ground, white, station, 0.0f, 11.0f, -14.2f, 4.0f, 4.0f, 0.4f);
    box(m_ground, paint({30, 32, 40}), station, 0.0f, 11.6f, -14.5f, 0.35f, 1.5f, 0.2f);
    box(m_ground, paint({30, 32, 40}), station, 0.5f, 11.0f, -14.5f, 1.2f, 0.35f, 0.2f);
    start();
}

Frame GuardGame::on(float along) const
{
    return frameOf(m_path.place(along));
}

void GuardGame::start()
{
    m_state = State::Day;
    m_foes.clear();
    m_towers.clear();
    m_traps.clear();
    m_shots.clear();
    m_blasts.clear();
    m_wave.clear();
    m_night = m_nextId = 1;
    m_hearts = kHearts;
    m_coins = kStartCoins;
    m_kills = 0;
    m_seconds = m_inState = m_dark = 0.0f;
    m_hurtAt = -9.0f;
    m_train = -1.0f;
    m_rested = kTrainEvery;
}

void GuardGame::fillWave()
{
    m_wave.clear();
    const int *const counts = kWaves[m_night - 1];
    // each kind spread over the night, the later kinds later
    const float lasts = 20.0f + 4.0f * static_cast<float>(m_night);
    for (int kind = 0; kind < 4; ++kind)
        for (int i = 0; i < counts[kind]; ++i)
        {
            Coming one;
            one.kind = static_cast<Monster>(kind);
            const float begins = 1.0f + 4.0f * static_cast<float>(kind);
            one.at = begins + (lasts - begins) * (static_cast<float>(i) + 0.5f) /
                                  static_cast<float>(counts[kind]);
            m_wave.push_back(one);
        }
    std::sort(m_wave.begin(), m_wave.end(),
              [](const Coming &a, const Coming &b) { return a.at < b.at; });
}

void GuardGame::begin()
{
    if (m_state != State::Day)
        return;
    m_state = State::Night;
    m_inState = 0.0f;
    m_rested = kTrainEvery;
    fillWave();
}

float GuardGame::rangeOf(int level) const
{
    return 22.0f + 3.0f * static_cast<float>(level);
}

Pnt3f GuardGame::placeOf(const Foe &foe) const
{
    return on(foe.along).point(foe.aside, -0.9f, 0.0f);
}

GuardGame::Aim GuardGame::aim(Tool tool, const Pnt3f &ground) const
{
    Aim aim;
    aim.tool = tool;
    // a tower that stands there is made better, whatever is in hand
    float least = tool == Tool::Tower ? 8.0f : 4.0f;
    for (size_t i = 0; i < m_pads.size(); ++i)
    {
        const float away = flat(m_pads[i], ground);
        if (away >= least)
            continue;
        const Tower *here = nullptr;
        for (const Tower &tower : m_towers)
            if (tower.pad == static_cast<int>(i))
                here = &tower;
        if (!here && tool != Tool::Tower)
            continue;
        least = away;
        aim.pad = static_cast<int>(i);
        aim.at = m_pads[i];
        aim.tool = Tool::Tower;
        aim.what = !here                        ? Aim::What::Build
                   : here->level < kTowerLevels ? Aim::What::Upgrade
                                                : Aim::What::Nothing;
        aim.price = here ? 30 + 25 * here->level : price(Tool::Tower);
    }
    if (aim.pad < 0 && tool != Tool::Tower)
    {
        least = 7.0f;
        for (float s = m_from + 6.0f; s < m_to - 6.0f; s += 1.0f)
        {
            const Pnt3f at = m_path.place(s).at;
            if (flat(at, ground) >= least)
                continue;
            least = flat(at, ground);
            aim.along = s;
            aim.at = at;
            aim.what = Aim::What::Build;
            aim.price = price(tool);
        }
        for (const Trap &trap : m_traps)
            if (aim.what == Aim::What::Build && fabsf(trap.along - aim.along) < 5.0f)
                aim.what = Aim::What::Nothing;
    }
    aim.can = aim.what != Aim::What::Nothing && m_coins >= aim.price;
    return aim;
}

bool GuardGame::build(const Aim &aim)
{
    if (!aim.can || (m_state != State::Day && m_state != State::Night))
        return false;
    m_coins -= aim.price;
    if (aim.what == Aim::What::Upgrade)
    {
        for (Tower &tower : m_towers)
            if (tower.pad == aim.pad)
                ++tower.level;
    }
    else if (aim.tool == Tool::Tower)
    {
        Tower tower;
        tower.pad = aim.pad;
        m_towers.push_back(tower);
    }
    else
    {
        Trap trap;
        trap.tool = aim.tool;
        trap.along = aim.along;
        trap.health = 90.0f;
        m_traps.push_back(trap);
    }
    return true;
}

void GuardGame::sendTrain()
{
    if (m_state != State::Night || trainReady() < 1.0f)
        return;
    m_train = 0.0f;
    for (Foe &foe : m_foes)
        foe.run = false;
}

void GuardGame::pilot()
{
    // towers where they see the most of the rails, then better ones, and a
    // wall and TNT with what is left
    for (int tries = 0; tries < 8 && m_state == State::Day; ++tries)
    {
        Aim best;
        float most = 0.0f;
        for (size_t i = 0; i < m_pads.size(); ++i)
        {
            const Aim here = aim(Tool::Tower, m_pads[i]);
            if (here.what == Aim::What::Nothing)
                continue;
            float sees = 0.0f;
            for (float s = m_from; s < m_to; s += 3.0f)
                sees += flat(m_path.place(s).at, m_pads[i]) < rangeOf(1) ? 1.0f : 0.0f;
            sees *= here.what == Aim::What::Upgrade ? 0.62f : 1.0f;
            if (sees > most)
            {
                most = sees;
                best = here;
            }
        }
        if (!build(best))
            break;
    }
    if (m_state == State::Day && m_night >= 3)
        build(aim(Tool::Tnt,
                  m_path.place(0.5f * (m_from + m_to) + 9.0f * static_cast<float>(m_night)).at));
    int out = 0;
    for (const Foe &foe : m_foes)
        out += foe.along > m_from + 0.3f * (m_to - m_from) ? 1 : 0;
    if (out >= 4)
        sendTrain();
}

void GuardGame::hurt(Foe &foe, float damage)
{
    foe.health -= damage;
    foe.hurtAt = m_seconds;
}

void GuardGame::blast(const Pnt3f &at, float radius, float damage)
{
    Blast seen;
    seen.at = at;
    seen.since = m_seconds;
    seen.size = radius;
    m_blasts.push_back(seen);
    for (Foe &foe : m_foes)
        if (flat(placeOf(foe), at) < radius)
            hurt(foe, damage);
}

void GuardGame::advance(float seconds)
{
    m_seconds += seconds;
    m_inState += seconds;
    const float wanted = m_state == State::Night || m_state == State::Lost ? 1.0f : 0.0f;
    m_dark += (std::max)(-0.8f * seconds, (std::min)(0.8f * seconds, wanted - m_dark));
    m_blasts.erase(std::remove_if(m_blasts.begin(), m_blasts.end(),
                                  [this](const Blast &b) { return m_seconds - b.since > 1.0f; }),
                   m_blasts.end());
    if (m_state != State::Night)
        return;
    while (!m_wave.empty() && m_wave.front().at <= m_inState)
    {
        Foe foe;
        foe.kind = m_wave.front().kind;
        foe.id = m_nextId++;
        foe.along = m_from;
        foe.aside = 1.3f * static_cast<float>(foe.id % 3 - 1);
        foe.health = kindOf(foe.kind).health * (1.0f + 0.35f * static_cast<float>(m_night - 1));
        m_foes.push_back(foe);
        m_wave.erase(m_wave.begin());
    }
    // they walk; a wall holds them until it is bitten through
    for (Foe &foe : m_foes)
    {
        const Kind kind = kindOf(foe.kind);
        Trap *wall = nullptr;
        for (Trap &trap : m_traps)
        {
            const float ahead = trap.along - foe.along;
            if (trap.tool == Tool::Wall && trap.health > 0.0f && ahead > 0.0f && ahead < 2.6f)
                wall = &trap;
            if (trap.tool == Tool::Tnt && trap.lit < 0.0f && fabsf(ahead) < 2.0f)
                trap.lit = 0.0f;
        }
        if (!wall)
            foe.along += kind.speed * seconds;
        else if (foe.kind == Monster::Creeper)
        {
            wall->health = 0.0f;
            foe.health = 0.0f;
            blast(placeOf(foe), 6.0f, 0.0f);
        }
        else
            wall->health -= kind.bite * seconds;
        if (foe.along < m_to || foe.health <= 0.0f)
            continue;
        m_hearts -= kind.hearts;
        m_hurtAt = m_seconds;
        foe.health = -1000.0f; // (no coins for it)
    }
    for (Trap &trap : m_traps)
        if (trap.lit >= 0.0f)
        {
            trap.lit += seconds;
            if (trap.lit > 0.35f)
            {
                trap.health = 0.0f;
                blast(m_path.place(trap.along).at, 10.0f, 85.0f);
            }
        }
    m_traps.erase(std::remove_if(m_traps.begin(), m_traps.end(),
                                 [](const Trap &trap) { return trap.health <= 0.0f; }),
                  m_traps.end());
    // the towers shoot at the one that has come furthest
    for (Tower &tower : m_towers)
    {
        tower.since += seconds;
        const float level = static_cast<float>(tower.level);
        if (tower.since < 0.95f - 0.15f * level)
            continue;
        const Pnt3f &at = m_pads[static_cast<size_t>(tower.pad)];
        const Foe *best = nullptr;
        for (const Foe &foe : m_foes)
            if (foe.health > 0.0f && flat(placeOf(foe), at) < rangeOf(tower.level) &&
                (!best || foe.along > best->along))
                best = &foe;
        if (!best)
            continue;
        tower.since = 0.0f;
        Shot shot;
        shot.from = Pnt3f(at.x, 9.0f + 1.5f * level, at.z);
        shot.target = best->id;
        shot.lasts = 0.05f + flat(placeOf(*best), at) / 110.0f;
        shot.damage = 3.5f + 4.5f * level;
        m_shots.push_back(shot);
    }
    for (Shot &shot : m_shots)
    {
        shot.since += seconds;
        for (Foe &foe : m_foes)
            if (foe.id == shot.target)
            {
                shot.to = placeOf(foe);
                shot.to.y += 2.4f;
                if (shot.since >= shot.lasts)
                    hurt(foe, shot.damage);
            }
    }
    m_shots.erase(std::remove_if(m_shots.begin(), m_shots.end(),
                                 [](const Shot &shot) { return shot.since >= shot.lasts; }),
                  m_shots.end());
    // the train goes out to the island's edge, and is home again a little later
    if (m_train >= 0.0f)
    {
        m_train += kTrainFast * seconds;
        const float front = m_to - m_train;
        for (Foe &foe : m_foes)
            if (!foe.run && foe.along > front - 3.0f && foe.along < front + kCarLong * kTrainCars)
            {
                foe.run = true;
                hurt(foe, 45.0f + 12.0f * static_cast<float>(m_night));
            }
        if (front < m_from - kCarLong * kTrainCars)
        {
            m_train = -1.0f;
            m_rested = 0.0f;
        }
    }
    else
        m_rested += seconds;
    for (const Foe &foe : m_foes)
        if (foe.health <= 0.0f && foe.health > -900.0f)
        {
            ++m_kills;
            m_coins += kindOf(foe.kind).coins;
        }
    m_foes.erase(std::remove_if(m_foes.begin(), m_foes.end(),
                                [](const Foe &foe) { return foe.health <= 0.0f; }),
                 m_foes.end());
    if (m_hearts <= 0)
    {
        m_hearts = 0;
        m_state = State::Lost;
        m_inState = 0.0f;
    }
    else if (m_foes.empty() && m_wave.empty())
    {
        m_state = m_night >= kNights ? State::Won : State::Day;
        m_inState = 0.0f;
        m_train = -1.0f;
        m_shots.clear();
        if (m_state == State::Day)
        {
            m_coins += 30 + 10 * m_night;
            ++m_night;
        }
    }
}

std::vector<Prop> GuardGame::boxes(const Aim *aim) const
{
    std::vector<Prop> out = m_ground;
    const auto tower = [&](const Pnt3f &at, int level, float glow) {
        const Colour caps[] = {{120, 200, 110}, {90, 160, 240}, {250, 190, 60}};
        const float tall = 6.0f + 1.8f * static_cast<float>(level);
        const Frame f = facing(at, 0.0f, 1.0f);
        box(out, paint({142, 146, 156}, glow), f, 0.0f, 0.5f * tall, 0.0f, 4.2f, tall, 4.2f);
        box(out, paint({112, 116, 126}, glow), f, 0.0f, tall + 0.4f, 0.0f, 5.6f, 0.9f, 5.6f);
        for (const float x : {-2.2f, 2.2f})
            for (const float z : {-2.2f, 2.2f})
                box(out, paint({142, 146, 156}, glow), f, x, tall + 1.6f, z, 1.1f, 1.6f, 1.1f);
        box(out, paint(caps[level - 1], 0.5f), f, 0.0f, tall + 1.6f, 0.0f, 1.8f, 1.8f, 1.8f);
    };
    for (const Tower &t : m_towers)
        tower(m_pads[static_cast<size_t>(t.pad)], t.level, 0.22f);
    const auto trap = [&](Tool tool, float along, float health, bool lit) {
        const Frame f = on(along);
        if (tool == Tool::Tnt)
        {
            box(out, paint({216, 48, 40}, lit ? 1.4f : 0.15f), f, 0.0f, 1.7f, 0.0f, 2.8f, 2.8f,
                2.8f);
            box(out, paint({244, 240, 230}, 0.1f), f, 0.0f, 1.7f, 0.0f, 2.86f, 0.9f, 2.86f);
            return;
        }
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < 2; ++k)
                if (health > 15.0f * static_cast<float>(i + 3 * k))
                    box(out, paint({static_cast<unsigned char>(136 + 9 * i), 136, 144}), f,
                        2.3f * static_cast<float>(i - 1), 1.3f + 2.2f * static_cast<float>(k), 0.0f,
                        2.2f, 2.1f, 1.8f);
    };
    for (const Trap &t : m_traps)
        trap(t.tool, t.along, t.health, t.lit >= 0.0f);
    // free places shine by day, and what a click would do is shown
    if (m_state == State::Day)
        for (size_t i = 0; i < m_pads.size(); ++i)
        {
            const bool taken = std::any_of(m_towers.begin(), m_towers.end(), [i](const Tower &t) {
                return t.pad == static_cast<int>(i);
            });
            if (!taken)
                box(out, paint({120, 235, 130}, 0.6f + 0.3f * sinf(3.0f * m_seconds)),
                    facing(m_pads[i], 0.0f, 1.0f), 0.0f, 0.5f, 0.0f, 2.4f, 0.4f, 2.4f);
        }
    if (aim && aim->what != Aim::What::Nothing)
    {
        const Colour colour = aim->can ? Colour{120, 255, 140} : Colour{255, 90, 70};
        if (aim->what == Aim::What::Build && aim->tool == Tool::Tower)
            tower(aim->at, 1, 0.35f);
        else if (aim->what == Aim::What::Build)
            trap(aim->tool, aim->along, 90.0f, false);
        const float reach = aim->tool == Tool::Tower ? rangeOf(1) : 5.0f;
        for (int i = 0; i < 24; ++i)
            box(out, paint(colour, 1.0f),
                facing(Pnt3f(aim->at.x, 0.5f, aim->at.z), 0.0f, 1.0f)
                    .turned(15.0f * static_cast<float>(i)),
                0.0f, 0.0f, reach, 0.24f * reach, 0.3f, 0.5f);
    }
    for (const Foe &foe : m_foes)
    {
        Frame f = on(foe.along);
        f = facing(placeOf(foe), f.forward.x, f.forward.z);
        monster(out, foe.kind, f, m_seconds + 0.37f * static_cast<float>(foe.id),
                (std::max)(0.0f, 1.0f - (m_seconds - foe.hurtAt) / 0.15f));
    }
    for (const Shot &shot : m_shots)
    {
        const float part = (std::min)(1.0f, shot.since / shot.lasts);
        const Pnt3f way(shot.to.x - shot.from.x, shot.to.y - shot.from.y, shot.to.z - shot.from.z);
        const Pnt3f at(shot.from.x + way.x * part, shot.from.y + way.y * part,
                       shot.from.z + way.z * part);
        const size_t first = out.size();
        arrow(out, at, way);
        enlarge(out, first, at, 1.6f);
    }
    for (const Blast &b : m_blasts)
    {
        const Colour bits[] = {{255, 214, 90}, {255, 120, 40}, {110, 110, 116}};
        burst(out, Pnt3f(b.at.x, 2.0f, b.at.z), m_seconds - b.since, 0.9f, 24, 4.0f * b.size, 2.6f,
              static_cast<int>(b.since * 90.0f), bits, 3, 1.2f);
    }
    // the train, in its station or out, engine first
    for (int i = 0; i < kTrainCars; ++i)
    {
        const float along =
            m_to + 2.0f - (std::max)(0.0f, m_train) + kCarLong * static_cast<float>(i);
        if (along < m_from || along > m_to + 26.0f)
            continue;
        const Frame f = on(along).moved(0.0f, 0.4f, 0.0f).turned(180.0f);
        const size_t first = out.size();
        if (i == 0)
            engine(out, f, {200, 46, 40});
        else
        {
            const Colour bodies[] = {{246, 184, 60}, {70, 140, 230}, {120, 190, 90}};
            cart(out, f, bodies[i - 1], {250, 246, 236});
            enlarge(out, first, f.at, 1.35f);
        }
        light(out, first, 0.3f * m_dark);
    }
    return out;
}
