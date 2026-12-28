/************************************************************************
     File:        GuardGame.h

     Comment:     Night Guard: monsters come along the rails to the station,
                  six nights, each worse than the last. By day (and by night)
                  the player puts towers on the places beside the rails, and
                  TNT and walls on the rails themselves. The station's train
                  can be sent out now and then and runs over what is there.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"

class GuardGame
{
  public:
    static constexpr int kNights = 6, kHearts = 12, kTowerLevels = 3;
    static constexpr float kTrainEvery = 22.0f;

    enum class Tool
    {
        Tower,
        Tnt,
        Wall,
        Count
    };
    static constexpr int kTools = static_cast<int>(Tool::Count);
    enum class State
    {
        Day, // waits for the player
        Night,
        Won,
        Lost
    };
    // What a click there would do.
    struct Aim
    {
        enum class What
        {
            Nothing,
            Build,
            Upgrade
        } what = What::Nothing;
        Tool tool = Tool::Tower;
        int pad = -1;       // a tower's place
        float along = 0.0f; // on the rails, for the others
        int price = 0;
        bool can = false; // enough coins
        Pnt3f at;
    };

    GuardGame();
    void start();
    void advance(float seconds);
    void begin(); // the night
    Aim aim(Tool tool, const Pnt3f &ground) const;
    bool build(const Aim &aim);
    void sendTrain();
    void pilot(); // builds and sends the train as a fair player would

    static const char *name(Tool tool);
    static int price(Tool tool);

    State state() const
    {
        return m_state;
    }
    int night() const // from 1
    {
        return m_night;
    }
    int hearts() const
    {
        return m_hearts;
    }
    int coins() const
    {
        return m_coins;
    }
    int kills() const
    {
        return m_kills;
    }
    int coming() const // still to be beaten tonight
    {
        return static_cast<int>(m_foes.size() + m_wave.size());
    }
    float trainReady() const // 0 to 1
    {
        return m_train >= 0.0f ? 0.0f : (m_rested >= kTrainEvery ? 1.0f : m_rested / kTrainEvery);
    }
    float darkness() const // 0 by day, 1 at night
    {
        return m_dark;
    }
    float sinceState() const
    {
        return m_inState;
    }
    float sinceHurt() const
    {
        return m_seconds - m_hurtAt;
    }
    std::vector<TrainModel::Prop> boxes(const Aim *aim) const;

  private:
    struct Foe
    {
        GameProps::Monster kind = GameProps::Monster::Zombie;
        int id = 0;
        float along = 0.0f, aside = 0.0f, health = 1.0f, hurtAt = -9.0f;
        bool run = false; // over, by this train
    };
    struct Tower
    {
        int pad = 0, level = 1;
        float since = 0.0f;
    };
    struct Trap
    {
        Tool tool = Tool::Tnt;
        float along = 0.0f, health = 1.0f, lit = -1.0f;
    };
    struct Shot
    {
        Pnt3f from, to;
        int target = 0;
        float since = 0.0f, lasts = 0.1f, damage = 1.0f;
    };
    struct Blast
    {
        Pnt3f at;
        float since = 0.0f, size = 1.0f;
    };
    struct Coming
    {
        GameProps::Monster kind = GameProps::Monster::Zombie;
        float at = 0.0f; // seconds into the night
    };

    void fillWave();
    void blast(const Pnt3f &at, float radius, float damage);
    float rangeOf(int level) const;
    Pnt3f placeOf(const Foe &foe) const;
    GameProps::Frame on(float along) const;
    void hurt(Foe &foe, float damage);

    RidePath m_path;
    float m_from = 0.0f, m_to = 0.0f; // where the rails come onto the island, and the station
    std::vector<Pnt3f> m_pads;
    std::vector<TrainModel::Prop> m_ground;
    State m_state = State::Day;
    std::vector<Foe> m_foes;
    std::vector<Tower> m_towers;
    std::vector<Trap> m_traps;
    std::vector<Shot> m_shots;
    std::vector<Blast> m_blasts;
    std::vector<Coming> m_wave;
    int m_night = 1, m_hearts = kHearts, m_coins = 0, m_kills = 0, m_nextId = 1;
    float m_seconds = 0.0f, m_inState = 0.0f, m_dark = 0.0f, m_hurtAt = -9.0f;
    float m_train = -1.0f, m_rested = kTrainEvery; // how far it is out, or how long home
};
