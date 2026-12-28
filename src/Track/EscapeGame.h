/************************************************************************
     File:        EscapeGame.h

     Comment:     Dragon Escape: the train runs over the sea with the dragon
                  behind it, and the way parts in two again and again. One way
                  is whole, the other has a hole, rocks, lava or TNT in it. The
                  player sets the points, left or right, until the train is
                  there. A wrong way costs time and the dragon comes a step
                  nearer; five right ones in a row shake it off a step.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"

class EscapeGame
{
  public:
    static constexpr int kSteps = 3; // the dragon is this far behind at first

    enum class Danger
    {
        Hole,
        Rocks,
        Lava,
        Tnt,
        Count
    };
    struct Fork
    {
        float at = 0.0f; // where the ways part, along the course
        int good = 0;    // the whole way: 0 left, 1 right
        Danger danger = Danger::Hole;
        bool sign = true; // boards over the ways say which
        int taken = -1;   // the way the train took
        bool met = false; // it has come to the danger, or passed it
    };

    EscapeGame();
    void start(unsigned int seed);
    void advance(float seconds);
    void steer(int side); // sets the points of the next fork
    int points() const
    {
        return m_points;
    }
    void pilot(); // steers right, for checks and pictures

    bool over() const
    {
        return m_steps <= 0;
    }
    float seconds() const
    {
        return m_seconds;
    }
    float sinceOver() const
    {
        return over() ? m_seconds - m_caughtAt : 0.0f;
    }
    int metres() const
    {
        return static_cast<int>(m_along / 4.0f);
    }
    int passed() const // forks taken rightly
    {
        return m_right;
    }
    int coins() const
    {
        return m_coins;
    }
    int score() const
    {
        return metres() + 10 * m_coins;
    }
    int steps() const // of the dragon behind the train
    {
        return m_steps;
    }
    int row() const // right ways since the last step it was shaken off
    {
        return m_row;
    }
    float speed() const
    {
        return m_speed;
    }
    float sinceHit() const
    {
        return m_seconds - m_hitAt;
    }
    const Fork *next() const; // the fork whose points can still be set
    float untilNext() const;  // seconds
    const std::vector<Fork> &forks() const
    {
        return m_forks;
    }
    // On the course: so far along it, so far to the left of its middle.
    GameProps::Frame place(float along, float left, float up) const;
    float along() const
    {
        return m_along;
    }
    float trainLeft() const; // of the middle, now
    std::vector<TrainModel::Prop> boxes() const;

  private:
    void plan();
    int roll(int sides);
    // How far a way is from the middle there: 0 where there is one track.
    static float apart(const Fork &fork, float along);
    float leftAt(float along) const; // of the train's own way
    void layDanger(std::vector<TrainModel::Prop> &out, const Fork &fork) const;

    RidePath m_path;
    std::vector<Fork> m_forks;
    unsigned int m_random = 1;
    int m_points = 0, m_steps = kSteps, m_row = 0, m_right = 0, m_coins = 0;
    float m_seconds = 0.0f, m_along = 0.0f, m_speed = 0.0f;
    float m_hitAt = -10.0f, m_steerAt = -10.0f, m_caughtAt = 0.0f, m_behind = 60.0f;
    Danger m_hit = Danger::Hole;
};
