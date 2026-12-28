/************************************************************************
     File:        SnakeGame.h

     Comment:     Snake Train: a train runs over a board of squares and only
                  ever turns; every wagon it finds is hung on behind. The
                  board's edges are tunnels to the other side. Running into
                  its own wagons ends it, after a moment to turn away.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <deque>
#include <vector>

#include "GameProps.h"

class SnakeGame
{
  public:
    static constexpr int kWide = 17, kHigh = 11;
    static constexpr float kCell = 8.0f;
    static constexpr float kGoldStays = 9.0f; // seconds

    enum class Way // as seen on the screen
    {
        Right,
        Down,
        Left,
        Up
    };

    void start(unsigned int seed);
    void advance(float seconds);
    void turn(Way way); // at the next square; two can wait
    void pilot();       // turns as a careful player would

    int wagons() const
    {
        return m_wagons;
    }
    int score() const
    {
        return m_score;
    }
    float speed() const; // squares a second
    bool over() const
    {
        return m_over;
    }
    float sinceOver() const
    {
        return m_sinceOver;
    }
    float seconds() const
    {
        return m_seconds;
    }
    float goldLeft() const // 0 to 1; 0 when there is none
    {
        return m_goldLeft / kGoldStays;
    }
    bool blocked() const // its own wagons are right before it
    {
        return m_blocked > 0.0f;
    }
    float sincePicked() const
    {
        return m_seconds - m_pickedAt;
    }
    std::vector<TrainModel::Prop> boxes() const;

  private:
    struct Square // (not wrapped: a tunnel goes on past the edge)
    {
        int x = 0, z = 0;
    };
    struct Spot
    {
        float x = 0.0f, z = 0.0f;
    };

    int roll(int sides);
    static Square step(const Square &from, Way way);
    static int index(const Square &square); // on the board, wrapped
    int waits(int which) const;             // squares to go until the train has left it
    Square freeSquare();
    Spot behind(float squares) const; // the head, of the train's own way

    std::deque<Square> m_cells; // the centres passed, newest first
    std::deque<Way> m_turns;
    Way m_way = Way::Right;
    Square m_food, m_gold;
    unsigned int m_random = 1;
    int m_wagons = 0, m_score = 0;
    float m_part = 0.0f, m_blocked = 0.0f, m_yaw = 0.0f;
    float m_seconds = 0.0f, m_sinceOver = 0.0f, m_pickedAt = -9.0f, m_goldLeft = 0.0f;
    bool m_over = false;
};
