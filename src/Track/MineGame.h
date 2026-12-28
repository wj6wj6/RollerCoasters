/************************************************************************
     File:        MineGame.h

     Comment:     Deep Miner: a train with a drill digs down through an
                  island in the sky, seen from its side. What it finds is
                  sold at the top, and buys a better drill, a larger tank and
                  more room; without fuel it is towed home and loses half its
                  load. A great crystal lies at the bottom.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"

class MineGame
{
  public:
    static constexpr int kWide = 15, kDeep = 36, kMost = 5;
    static constexpr float kCell = 4.0f;

    enum class Way
    {
        None,
        Right,
        Down,
        Left,
        Up
    };
    enum class Part
    {
        Drill,
        Tank,
        Hold,
        Count
    };
    static constexpr int kParts = static_cast<int>(Part::Count);
    enum class News
    {
        None,
        Found,
        Sold,
        Bought,
        Full,
        Towed,
        Lava
    };

    void start(unsigned int seed);
    void advance(float seconds);
    void go(Way way); // held: it keeps on until None; a tap is one square
    void goHome();    // up through what is dug, by itself
    bool buy(Part part);
    void pilot(); // digs and buys as a fair player would

    static const char *name(Part part);
    int level(Part part) const
    {
        return m_levels[static_cast<size_t>(part)];
    }
    int price(Part part) const; // of the next level; 0 when there is none
    bool atTop() const
    {
        return m_z < 0 && m_part <= 0.0f;
    }
    bool goingHome() const
    {
        return m_home;
    }
    int coins() const
    {
        return m_coins;
    }
    int load() const
    {
        return m_load;
    }
    int room() const
    {
        return 8 + 5 * (level(Part::Hold) - 1);
    }
    int worth() const // of the load
    {
        return m_worth;
    }
    float fuel() const // 0 to 1
    {
        return m_fuel / tank();
    }
    int depth() const // in squares, 0 at the top
    {
        return m_z + 1;
    }
    bool won() const
    {
        return m_won;
    }
    float sinceWon() const
    {
        return m_sinceWon;
    }
    float seconds() const
    {
        return m_seconds;
    }
    News news() const
    {
        return m_news;
    }
    int newsAmount() const // coins
    {
        return m_newsAmount;
    }
    float sinceNews() const
    {
        return m_seconds - m_newsAt;
    }
    Pnt3f at() const; // the train
    std::vector<TrainModel::Prop> boxes() const;

  private:
    enum class Stuff : unsigned char
    {
        Open,
        Ground,
        Coal,
        Iron,
        Gold,
        Emerald,
        Diamond,
        Lava,
        Heart
    };
    int roll(int sides);
    static bool on(int x, int z)
    {
        return x >= 0 && x < kWide && z >= -1 && z < kDeep;
    }
    Stuff at(int x, int z) const // z counts down from the grass
    {
        return z < 0 ? Stuff::Open : m_blocks[static_cast<size_t>(z * kWide + x)];
    }
    static int worthOf(Stuff stuff);
    static bool ore(Stuff stuff)
    {
        return stuff >= Stuff::Coal && stuff <= Stuff::Diamond;
    }
    float timeFor(int x, int z) const; // to dig there, or to move there
    float tank() const
    {
        return 26.0f + 16.0f * static_cast<float>(level(Part::Tank) - 1);
    }
    void say(News news, int amount);
    void arrive();
    // How long it takes from where it is to everywhere; digging or not.
    void reach(int fromX, int fromZ, bool digs, std::vector<float> &time,
               std::vector<int> &from) const;
    Way wayTo(int x, int z, const std::vector<int> &from) const; // the first step
    static Pnt3f place(float x, float z);

    std::vector<Stuff> m_blocks;
    unsigned int m_random = 1;
    int m_levels[kParts] = {1, 1, 1};
    int m_x = 0, m_z = -1, m_toX = 0, m_toZ = 0;
    Way m_held = Way::None, m_facing = Way::Right;
    Way m_tapped = Way::None; // pressed since the last square: one square, even if let go
    float m_part = 0.0f, m_takes = 1.0f, m_fuel = 1.0f, m_turn = 0.0f;
    int m_coins = 0, m_load = 0, m_worth = 0, m_newsAmount = 0;
    float m_seconds = 0.0f, m_sinceWon = 0.0f, m_newsAt = -9.0f;
    News m_news = News::None;
    bool m_home = false, m_won = false, m_moving = false;
};
