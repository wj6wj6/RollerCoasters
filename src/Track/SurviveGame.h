/************************************************************************
     File:        SurviveGame.h

     Comment:     Train Survivors: at night, monsters come from every side for
                  a train that goes round the island and fights by itself.
                  What they leave makes it stronger: again and again the
                  player picks one of three upgrades. The whistle, when it is
                  ready, throws back what is near. Dawn is the end of it.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"

class SurviveGame
{
  public:
    static constexpr float kDawn = 240.0f; // seconds
    static constexpr float kWhistleEvery = 14.0f;
    static constexpr int kMost = 5; // levels of an upgrade

    enum class Gift
    {
        Arrows,
        Lightning,
        Fire,
        Tnt,
        Blades,
        Ram,
        Hull,
        Count
    };
    static constexpr int kGifts = static_cast<int>(Gift::Count);
    enum class State
    {
        Playing,
        Choosing, // everything waits
        Won,
        Lost
    };

    SurviveGame();
    void start(unsigned int seed);
    void advance(float seconds);
    void choose(int card); // 0 to cards() - 1, while Choosing
    void whistle();

    static const char *name(Gift gift);
    static const char *about(Gift gift);

    State state() const
    {
        return m_state;
    }
    const std::vector<Gift> &cards() const
    {
        return m_cards;
    }
    int level(Gift gift) const // 0: not had yet
    {
        return m_levels[static_cast<size_t>(gift)];
    }
    int trainLevel() const
    {
        return m_level;
    }
    float toNextLevel() const // 0 to 1
    {
        return static_cast<float>(m_xp) / static_cast<float>(needed());
    }
    float health() const // 0 to 1
    {
        return m_health / mostHealth();
    }
    float whistleReady() const // 0 to 1
    {
        return m_whistle >= kWhistleEvery ? 1.0f : m_whistle / kWhistleEvery;
    }
    float seconds() const // of the night
    {
        return m_seconds;
    }
    float sinceEnd() const // goes on after it
    {
        return m_after;
    }
    float sinceBite() const
    {
        return m_seconds - m_bitten;
    }
    int kills() const
    {
        return m_kills;
    }
    std::vector<TrainModel::Prop> boxes() const;

  private:
    struct Foe
    {
        GameProps::Monster kind = GameProps::Monster::Zombie;
        int id = 0;
        Pnt3f at;
        float wayX = 0.0f, wayZ = 1.0f;
        float health = 1.0f, hurtAt = -9.0f, thrown = 0.0f, throwX = 0.0f, throwZ = 0.0f;
    };
    struct Shot
    {
        Pnt3f from, to;
        float since = 0.0f, lasts = 0.0f;
        int target = 0; // a foe's id; 0: it falls where it falls (TNT)
    };
    struct Spark // what is seen for a moment
    {
        enum class Kind
        {
            Bolt,
            Blast,
            Gem,
            Ring
        } kind = Kind::Blast;
        Pnt3f at;
        float since = 0.0f, size = 1.0f;
    };
    struct Flame
    {
        Pnt3f at;
        float until = 0.0f;
    };

    int roll(int sides);
    float mostHealth() const
    {
        return 100.0f + 40.0f * static_cast<float>(level(Gift::Hull));
    }
    int needed() const
    {
        return 5 + 4 * m_level;
    }
    Pnt3f carAt(int car) const;
    Pnt3f bladeAt(int blade) const;
    void spawn(GameProps::Monster kind);
    void spawnAll(float seconds);
    void walk(float seconds);
    void fight(float seconds);
    void hurt(Foe &foe, float damage);
    void blast(const Pnt3f &at, float radius, float damage);
    void bite(float damage);
    void clearDead();
    void offer();

    RidePath m_path;
    std::vector<TrainModel::Prop> m_ground;
    State m_state = State::Playing;
    std::vector<Foe> m_foes;
    std::vector<Shot> m_shots;
    std::vector<Spark> m_sparks;
    std::vector<Flame> m_flames;
    std::vector<Gift> m_cards;
    int m_levels[kGifts] = {};
    unsigned int m_random = 1;
    int m_nextId = 1, m_level = 0, m_xp = 0, m_kills = 0, m_brutes = 0;
    float m_seconds = 0.0f, m_after = 0.0f, m_distance = 0.0f, m_health = 100.0f;
    float m_due = 0.0f, m_arrow = 0.0f, m_bolt = 0.0f, m_tnt = 0.0f, m_whistle = 0.0f;
    float m_flameAt = 0.0f, m_bitten = -9.0f;
};
