/************************************************************************
     File:        SurviveGame.cpp

     Comment:     See SurviveGame.h.

*************************************************************************/

#include "SurviveGame.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"

using namespace GameProps;

namespace
{
constexpr int kCars = 4;
constexpr float kCarLong = 7.4f; // from one car to the next
constexpr float kPiece = 4.0f;   // units of rail in one box
constexpr float kReach = 82.0f;  // they come from this far from the middle
constexpr size_t kCrowd = 70;    // no more of them at once
constexpr float kBladeRound = 10.0f;

float flat(const Pnt3f &a, const Pnt3f &b)
{
    return hypotf(a.x - b.x, a.z - b.z);
}

struct Kind
{
    float health, speed, bite; // bite: health a second, or at once for a creeper
    int xp;
    float size;
};
Kind kindOf(Monster which)
{
    switch (which)
    {
    case Monster::Spider:
        return {7.0f, 12.0f, 4.0f, 1, 1.6f};
    case Monster::Creeper:
        return {16.0f, 7.5f, 11.0f, 2, 1.4f};
    case Monster::Brute:
        return {230.0f, 5.5f, 16.0f, 12, 3.2f};
    case Monster::Zombie:
        break;
    }
    return {12.0f, 6.5f, 5.0f, 1, 1.4f};
}
} // namespace

const char *SurviveGame::name(Gift gift)
{
    static const char *const names[] = {"Arrows", "Lightning", "Fire Trail", "TNT Thrower",
                                        "Blades", "Iron Ram",  "Armour"};
    return names[static_cast<int>(gift)];
}

const char *SurviveGame::about(Gift gift)
{
    static const char *const lines[] = {"Shoots more, faster",    "Strikes a few at random",
                                        "Burns behind the train", "Blows up the crowd",
                                        "Swords round the cars",  "Faster, runs them over",
                                        "Heals 50, holds more"};
    return lines[static_cast<int>(gift)];
}

SurviveGame::SurviveGame()
{
    CTrack track;
    track.points.clear();
    constexpr int kPoints = 16;
    for (int i = 0; i < kPoints; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / kPoints;
        const float wide = 1.0f + 0.12f * cosf(2.0f * a);
        track.points.push_back(
            ControlPoint(Pnt3f(46.0f * wide * cosf(a), 1.0f, 36.0f * wide * sinf(a))));
    }
    m_path.build(track);
    const Prop wood = paint({116, 82, 50});
    const Prop iron = paint({196, 200, 208}, 0.12f, Materials::Steel);
    const int pieces = static_cast<int>(m_path.length() / kPiece);
    const float each = m_path.length() / static_cast<float>(pieces);
    for (int i = 0; i < pieces; ++i)
    {
        const Frame from = frameOf(m_path.place(each * static_cast<float>(i)));
        rails(m_ground, wood, iron, from, frameOf(m_path.place(each * static_cast<float>(i + 1))));
        if (i % 9 == 0)
            thing(m_ground, Thing::Lamp, from.moved(5.0f, -1.0f, 0.0f), 0.0f);
    }
    start(1);
}

int SurviveGame::roll(int sides)
{
    m_random = m_random * 1103515245u + 12345u;
    return static_cast<int>((m_random >> 16) % static_cast<unsigned int>(sides));
}

void SurviveGame::start(unsigned int seed)
{
    m_random = seed * 7919u + 31u;
    m_state = State::Playing;
    m_foes.clear();
    m_shots.clear();
    m_sparks.clear();
    m_flames.clear();
    m_cards.clear();
    std::fill(m_levels, m_levels + kGifts, 0);
    m_levels[static_cast<size_t>(Gift::Arrows)] = 1;
    m_nextId = 1;
    m_level = m_xp = m_kills = m_brutes = 0;
    m_seconds = m_after = m_distance = m_due = m_arrow = m_bolt = m_tnt = m_flameAt = 0.0f;
    m_whistle = kWhistleEvery;
    m_health = mostHealth();
    m_bitten = -9.0f;
}

Pnt3f SurviveGame::carAt(int car) const
{
    return m_path.place(m_distance - kCarLong * static_cast<float>(car)).at;
}

Pnt3f SurviveGame::bladeAt(int blade) const
{
    const int count = 1 + level(Gift::Blades);
    const float a =
        2.6f * m_seconds + 6.2831853f * static_cast<float>(blade) / static_cast<float>(count);
    const Pnt3f middle = carAt(kCars / 2);
    return Pnt3f(middle.x + kBladeRound * cosf(a), 2.6f, middle.z + kBladeRound * sinf(a));
}

void SurviveGame::spawn(Monster kind)
{
    Foe foe;
    foe.kind = kind;
    foe.id = m_nextId++;
    const float a = 6.2831853f * static_cast<float>(roll(1000)) / 1000.0f;
    foe.at = Pnt3f(kReach * cosf(a), 0.0f, kReach * sinf(a));
    foe.health = kindOf(kind).health * (1.0f + m_seconds / 85.0f);
    m_foes.push_back(foe);
}

// More of them, and other ones, as the night goes on.
void SurviveGame::spawnAll(float seconds)
{
    m_due += seconds * (0.9f + 0.0185f * m_seconds);
    while (m_due >= 1.0f)
    {
        m_due -= 1.0f;
        if (m_foes.size() >= kCrowd)
            continue;
        const int which = roll(100);
        const int spiders = m_seconds > 30.0f ? 28 : 0, creepers = m_seconds > 60.0f ? 16 : 0;
        spawn(which < spiders              ? Monster::Spider
              : which < spiders + creepers ? Monster::Creeper
                                           : Monster::Zombie);
    }
    if (m_seconds > 75.0f * static_cast<float>(m_brutes + 1))
    {
        ++m_brutes;
        for (int i = 0; i < m_brutes; ++i)
            spawn(Monster::Brute);
    }
}

void SurviveGame::hurt(Foe &foe, float damage)
{
    foe.health -= damage;
    foe.hurtAt = m_seconds;
}

void SurviveGame::bite(float damage)
{
    m_health -= damage;
    m_bitten = m_seconds;
}

void SurviveGame::blast(const Pnt3f &at, float radius, float damage)
{
    Spark spark;
    spark.at = at;
    spark.since = m_seconds;
    spark.size = radius;
    m_sparks.push_back(spark);
    for (Foe &foe : m_foes)
        if (flat(foe.at, at) < radius + kindOf(foe.kind).size)
            hurt(foe, damage);
}

void SurviveGame::walk(float seconds)
{
    Pnt3f cars[kCars];
    for (int i = 0; i < kCars; ++i)
        cars[i] = carAt(i);
    const float ram = 24.0f + 34.0f * static_cast<float>(level(Gift::Ram));
    for (Foe &foe : m_foes)
    {
        const Kind kind = kindOf(foe.kind);
        int nearest = 0;
        for (int i = 1; i < kCars; ++i)
            if (flat(cars[i], foe.at) < flat(cars[nearest], foe.at))
                nearest = i;
        const float x = cars[nearest].x - foe.at.x, z = cars[nearest].z - foe.at.z;
        const float away = (std::max)(0.01f, hypotf(x, z));
        foe.wayX = x / away;
        foe.wayZ = z / away;
        if (foe.thrown > 0.0f)
        {
            foe.thrown -= seconds;
            foe.at.x += foe.throwX * seconds;
            foe.at.z += foe.throwZ * seconds;
            continue;
        }
        if (away > 2.2f + kind.size)
        {
            foe.at.x += foe.wayX * kind.speed * seconds;
            foe.at.z += foe.wayZ * kind.speed * seconds;
            continue;
        }
        // the engine runs it over; at the other cars it bites
        if (nearest == 0)
        {
            hurt(foe, ram);
            const bool heavy = foe.kind == Monster::Brute;
            foe.thrown = heavy ? 0.25f : 0.5f;
            foe.throwX = -foe.wayX * (heavy ? 14.0f : 40.0f);
            foe.throwZ = -foe.wayZ * (heavy ? 14.0f : 40.0f);
            // (the ram takes the blow instead)
            bite((heavy ? 5.0f : 0.6f) / (1.0f + 2.0f * static_cast<float>(level(Gift::Ram))));
        }
        else if (foe.kind == Monster::Creeper)
        {
            foe.health = 0.0f;
            bite(kind.bite);
            Spark spark;
            spark.at = foe.at;
            spark.since = m_seconds;
            spark.size = 6.0f;
            m_sparks.push_back(spark);
        }
        else
            bite(kind.bite * seconds);
    }
    // they do not stand in one another
    for (size_t i = 0; i < m_foes.size(); ++i)
        for (size_t j = i + 1; j < m_foes.size(); ++j)
        {
            Foe &a = m_foes[i], &b = m_foes[j];
            const float room = kindOf(a.kind).size + kindOf(b.kind).size;
            const float x = b.at.x - a.at.x, z = b.at.z - a.at.z, away = hypotf(x, z);
            if (away >= room || away < 0.001f)
                continue;
            const float push = 0.25f * (room - away) / away;
            a.at.x -= x * push;
            a.at.z -= z * push;
            b.at.x += x * push;
            b.at.z += z * push;
        }
}

void SurviveGame::fight(float seconds)
{
    const Pnt3f engine = carAt(0);
    const auto strength = [this](Gift gift) { return static_cast<float>(level(gift)); };
    // arrows, at the nearest ones
    m_arrow += seconds;
    const int arrows = 1 + level(Gift::Arrows) / 2;
    if (m_arrow > 0.85f - 0.07f * strength(Gift::Arrows) && !m_foes.empty())
    {
        m_arrow = 0.0f;
        std::vector<const Foe *> order;
        for (const Foe &foe : m_foes)
            order.push_back(&foe);
        const size_t count = (std::min)(static_cast<size_t>(arrows), order.size());
        std::partial_sort(
            order.begin(), order.begin() + static_cast<std::ptrdiff_t>(count), order.end(),
            [&](const Foe *a, const Foe *b) { return flat(a->at, engine) < flat(b->at, engine); });
        for (size_t i = 0; i < count; ++i)
        {
            const float away = flat(order[i]->at, engine);
            if (away > 48.0f)
                break;
            Shot shot;
            shot.from = Pnt3f(engine.x, 6.0f, engine.z);
            shot.target = order[i]->id;
            shot.lasts = 0.08f + away / 95.0f;
            m_shots.push_back(shot);
        }
    }
    // lightning
    m_bolt += seconds;
    if (level(Gift::Lightning) > 0 && m_bolt > 3.2f - 0.3f * strength(Gift::Lightning) &&
        !m_foes.empty())
    {
        m_bolt = 0.0f;
        for (int i = 0; i < 1 + level(Gift::Lightning); ++i)
        {
            Foe &foe = m_foes[static_cast<size_t>(roll(static_cast<int>(m_foes.size())))];
            hurt(foe, 26.0f + 8.0f * strength(Gift::Lightning));
            Spark spark;
            spark.kind = Spark::Kind::Bolt;
            spark.at = foe.at;
            spark.since = m_seconds;
            m_sparks.push_back(spark);
        }
    }
    // TNT, where the most of them are
    m_tnt += seconds;
    if (level(Gift::Tnt) > 0 && m_tnt > 3.4f - 0.35f * strength(Gift::Tnt) && !m_foes.empty())
    {
        m_tnt = 0.0f;
        const Foe *best = &m_foes[0];
        int most = -1;
        for (const Foe &foe : m_foes)
        {
            int count = 0;
            for (const Foe &other : m_foes)
                count += flat(foe.at, other.at) < 9.0f ? 1 : 0;
            if (count > most && flat(foe.at, engine) < 70.0f)
            {
                most = count;
                best = &foe;
            }
        }
        Shot shot;
        shot.from = carAt(1);
        shot.to = best->at;
        shot.lasts = 0.8f;
        m_shots.push_back(shot);
    }
    for (Shot &shot : m_shots)
    {
        shot.since += seconds;
        Foe *hit = nullptr;
        for (Foe &foe : m_foes)
            if (foe.id == shot.target)
                hit = &foe;
        if (hit)
            shot.to = Pnt3f(hit->at.x, 2.4f, hit->at.z);
        if (shot.since < shot.lasts)
            continue;
        if (shot.target == 0)
            blast(shot.to, 7.0f + strength(Gift::Tnt), 24.0f + 15.0f * strength(Gift::Tnt));
        else if (hit)
            hurt(*hit, 9.0f + 2.2f * strength(Gift::Arrows));
    }
    m_shots.erase(std::remove_if(m_shots.begin(), m_shots.end(),
                                 [](const Shot &shot) { return shot.since >= shot.lasts; }),
                  m_shots.end());
    // fire on the rails behind
    if (level(Gift::Fire) > 0 && m_distance > m_flameAt + 4.0f)
    {
        m_flameAt = m_distance;
        Flame flame;
        flame.at = carAt(kCars);
        flame.until = m_seconds + 2.0f + 0.9f * strength(Gift::Fire);
        m_flames.push_back(flame);
    }
    m_flames.erase(std::remove_if(m_flames.begin(), m_flames.end(),
                                  [this](const Flame &flame) { return flame.until < m_seconds; }),
                   m_flames.end());
    for (Foe &foe : m_foes)
    {
        for (const Flame &flame : m_flames)
            if (flat(flame.at, foe.at) < 4.0f)
            {
                hurt(foe, (14.0f + 9.0f * strength(Gift::Fire)) * seconds);
                break;
            }
        if (level(Gift::Blades) > 0)
            for (int i = 0; i < 1 + level(Gift::Blades); ++i)
                if (flat(bladeAt(i), foe.at) < 2.2f + kindOf(foe.kind).size)
                    hurt(foe, (54.0f + 20.0f * strength(Gift::Blades)) * seconds);
    }
}

void SurviveGame::clearDead()
{
    for (const Foe &foe : m_foes)
    {
        if (foe.health > 0.0f)
            continue;
        ++m_kills;
        m_xp += kindOf(foe.kind).xp;
        Spark gem;
        gem.kind = Spark::Kind::Gem;
        gem.at = foe.at;
        gem.since = m_seconds;
        gem.size = foe.kind == Monster::Brute ? 2.4f : 1.0f;
        m_sparks.push_back(gem);
    }
    m_foes.erase(std::remove_if(m_foes.begin(), m_foes.end(),
                                [](const Foe &foe) { return foe.health <= 0.0f; }),
                 m_foes.end());
    m_sparks.erase(std::remove_if(m_sparks.begin(), m_sparks.end(),
                                  [this](const Spark &s) { return m_seconds - s.since > 0.9f; }),
                   m_sparks.end());
}

void SurviveGame::offer()
{
    m_xp -= needed();
    ++m_level;
    std::vector<Gift> all;
    for (int i = 0; i < kGifts; ++i)
        if (m_levels[i] < kMost)
            all.push_back(static_cast<Gift>(i));
    m_cards.clear();
    while (!all.empty() && m_cards.size() < 3)
    {
        const int i = roll(static_cast<int>(all.size()));
        m_cards.push_back(all[static_cast<size_t>(i)]);
        all.erase(all.begin() + i);
    }
    if (!m_cards.empty())
        m_state = State::Choosing;
}

void SurviveGame::choose(int card)
{
    if (m_state != State::Choosing || card < 0 || card >= static_cast<int>(m_cards.size()))
        return;
    const Gift gift = m_cards[static_cast<size_t>(card)];
    ++m_levels[static_cast<size_t>(gift)];
    if (gift == Gift::Hull)
        m_health = (std::min)(mostHealth(), m_health + 50.0f);
    m_cards.clear();
    m_state = State::Playing;
}

void SurviveGame::whistle()
{
    if (m_state != State::Playing || m_whistle < kWhistleEvery)
        return;
    m_whistle = 0.0f;
    for (int car = 0; car < kCars; car += kCars - 1)
    {
        Spark ring;
        ring.kind = Spark::Kind::Ring;
        ring.at = carAt(car);
        ring.since = m_seconds;
        m_sparks.push_back(ring);
    }
    for (Foe &foe : m_foes)
    {
        float away = 1000.0f;
        for (int car = 0; car < kCars; ++car)
            away = (std::min)(away, flat(carAt(car), foe.at));
        if (away > 26.0f)
            continue;
        foe.thrown = 0.6f;
        foe.throwX = -46.0f * foe.wayX;
        foe.throwZ = -46.0f * foe.wayZ;
        hurt(foe, 8.0f);
    }
}

void SurviveGame::advance(float seconds)
{
    if (m_state == State::Choosing)
        return;
    if (m_state != State::Playing)
    {
        m_after += seconds;
        return;
    }
    m_seconds += seconds;
    m_whistle += seconds;
    m_distance += (19.0f + 3.5f * static_cast<float>(level(Gift::Ram))) * seconds;
    spawnAll(seconds);
    walk(seconds);
    fight(seconds);
    clearDead();
    if (m_health <= 0.0f)
        m_state = State::Lost;
    else if (m_seconds >= kDawn)
        m_state = State::Won;
    else if (m_xp >= needed())
        offer();
}

std::vector<Prop> SurviveGame::boxes() const
{
    std::vector<Prop> out = m_ground;
    const float now = m_seconds + m_after;
    const bool lost = m_state == State::Lost;
    // the train, red for a moment when it is bitten
    for (int i = 0; i < kCars; ++i)
    {
        Frame f = frameOf(m_path.place(m_distance - kCarLong * static_cast<float>(i)))
                      .moved(0.0f, 0.4f, 0.0f);
        if (lost)
            f = f.moved(i % 2 == 0 ? 3.0f : -3.0f, 0.0f, 0.0f)
                    .turned(24.0f * static_cast<float>(i) - 30.0f)
                    .rolled((i % 2 == 0 ? 70.0f : -70.0f) * (std::min)(1.0f, 2.0f * m_after));
        const bool red = sinceBite() < 0.12f;
        const size_t car = out.size();
        if (i == 0)
            engine(out, f, red ? Colour{255, 120, 100} : Colour{200, 46, 40});
        else
        {
            const Colour bodies[] = {{246, 184, 60}, {70, 140, 230}, {120, 190, 90}};
            const Colour shirts[] = {{110, 210, 130}, {240, 130, 190}, {250, 246, 236}};
            cart(out, f, red ? Colour{255, 120, 100} : bodies[i - 1], shirts[i - 1]);
            enlarge(out, car, f.at, 1.35f);
        }
        light(out, car, 0.3f);
        if (i == 0 && level(Gift::Ram) > 0)
            for (int k = 0; k < level(Gift::Ram); ++k)
                box(out, paint({206, 212, 222}, 0.2f, Materials::Steel), f, 0.0f,
                    0.9f + 0.55f * static_cast<float>(k), 4.6f - 0.25f * static_cast<float>(k),
                    3.4f - 0.4f * static_cast<float>(k), 0.4f, 1.6f);
    }
    for (const Foe &foe : m_foes)
    {
        Frame f = facing(foe.at, foe.wayX, foe.wayZ);
        if (foe.thrown > 0.0f)
            f = f.moved(0.0f, 5.0f * foe.thrown, 0.0f).pitched(-60.0f * foe.thrown);
        monster(out, foe.kind, f, now + 0.37f * static_cast<float>(foe.id),
                (std::max)(0.0f, 1.0f - (m_seconds - foe.hurtAt) / 0.15f));
    }
    for (const Shot &shot : m_shots)
    {
        const float part = (std::min)(1.0f, shot.since / shot.lasts);
        const Pnt3f way(shot.to.x - shot.from.x, shot.to.y - shot.from.y, shot.to.z - shot.from.z);
        Pnt3f at(shot.from.x + way.x * part, shot.from.y + way.y * part,
                 shot.from.z + way.z * part);
        if (shot.target != 0)
        {
            const size_t first = out.size();
            arrow(out, at, way);
            enlarge(out, first, at, 1.5f);
            continue;
        }
        at.y += 40.0f * part * (1.0f - part) + 2.0f;
        const Frame f = facing(at, 1.0f, 0.0f).turned(300.0f * shot.since).pitched(200.0f * part);
        box(out, paint({220, 50, 40}, 0.6f), f, 0.0f, 0.0f, 0.0f, 2.2f, 2.2f, 2.2f);
        box(out, paint({244, 240, 230}, 0.4f), f, 0.0f, 0.0f, 0.0f, 2.26f, 0.7f, 2.26f);
    }
    for (const Flame &flame : m_flames)
    {
        const float left = (std::min)(1.0f, flame.until - m_seconds);
        const float dance = sinf(11.0f * now + flame.at.x);
        const Frame f = facing(flame.at, flame.at.z, -flame.at.x);
        box(out, paint({255, 110, 24}, 1.2f), f, 0.7f * dance, 1.0f * left, 0.0f, 2.2f, 2.4f * left,
            2.0f);
        box(out, paint({255, 214, 70}, 1.4f), f, -0.6f * dance, 1.6f * left, 0.6f, 1.1f,
            2.8f * left, 1.1f);
    }
    if (level(Gift::Blades) > 0)
        for (int i = 0; i < 1 + level(Gift::Blades); ++i)
        {
            const Pnt3f at = bladeAt(i), middle = carAt(kCars / 2);
            const Frame f = facing(at, at.x - middle.x, at.z - middle.z);
            box(out, paint({130, 240, 255}, 1.0f), f, 0.0f, 0.0f, 0.9f, 0.3f, 0.9f, 4.2f);
            box(out, paint({120, 84, 50}, 0.2f), f, 0.0f, 0.0f, -1.8f, 0.5f, 0.5f, 1.4f);
            box(out, paint({130, 240, 255}, 0.6f), f, 0.0f, 0.0f, -1.1f, 2.0f, 0.5f, 0.4f);
        }
    const Pnt3f train = carAt(0);
    for (const Spark &spark : m_sparks)
    {
        const float age = m_seconds - spark.since;
        const Frame f = facing(spark.at, 0.0f, 1.0f);
        const int seed = static_cast<int>(spark.since * 60.0f) + static_cast<int>(spark.at.x);
        switch (spark.kind)
        {
        case Spark::Kind::Bolt:
            for (int i = 0; age < 0.22f && i < 6; ++i)
                box(out, paint({206, 226, 255}, 1.6f), f, i % 2 == 0 ? 0.9f : -0.9f,
                    3.0f + 6.0f * static_cast<float>(i), 0.0f, 0.9f, 6.4f, 0.9f);
            break;
        case Spark::Kind::Blast: {
            const Colour bits[] = {{255, 214, 90}, {255, 120, 40}, {120, 120, 126}};
            burst(out, f.point(0.0f, 1.5f, 0.0f), age, 0.7f, 20, 4.0f * spark.size, 2.2f, seed,
                  bits, 3, 1.2f);
            break;
        }
        case Spark::Kind::Gem: {
            const float part = age / 0.9f, s = spark.size * (1.0f - 0.5f * part);
            const Pnt3f at(spark.at.x + (train.x - spark.at.x) * part * part,
                           2.0f + 14.0f * part * (1.0f - part),
                           spark.at.z + (train.z - spark.at.z) * part * part);
            box(out, paint({120, 255, 130}, 1.2f),
                facing(at, 0.0f, 1.0f).turned(400.0f * age).rolled(45.0f), 0.0f, 0.0f, 0.0f, s, s,
                s);
            break;
        }
        case Spark::Kind::Ring:
            for (int i = 0; age < 0.5f && i < 20; ++i)
                box(out, paint({250, 250, 255}, 1.2f), f.turned(18.0f * static_cast<float>(i)),
                    0.0f, 2.0f, 4.0f + 46.0f * age, 3.0f, 0.5f, 0.5f);
            break;
        }
    }
    return out;
}
