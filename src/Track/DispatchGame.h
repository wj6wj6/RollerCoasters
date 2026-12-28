/************************************************************************
     File:        DispatchGame.h

     Comment:     Train Dispatcher: coloured trains come in on one line that
                  splits again and again; the switches decide which station
                  each ends in. In the station of its own colour it is
                  worth points; in another it is a mistake, and the third is
                  the end. More stations open and the trains come faster.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <deque>
#include <vector>

#include "GameProps.h"

class DispatchGame
{
  public:
    static constexpr int kSwitches = 4, kStations = 5, kHearts = 3;

    DispatchGame();
    void start(unsigned int seed);
    void advance(float seconds);
    bool flip(int which); // a switch; false when it has only one way yet
    // The switch nearest to a place on the ground, or -1.
    int switchAt(const Pnt3f &ground) const;
    void pilot(); // sets the switches right for the trains that come to them

    const Pnt3f &placeOf(int which) const // of a switch
    {
        return m_nodes[static_cast<size_t>(which)].at;
    }
    bool open(int which) const;           // has it two ways to choose from?
    const std::deque<int> &coming() const // the next trains' stations
    {
        return m_coming;
    }
    static GameProps::Colour colour(int station);
    int delivered() const
    {
        return m_delivered;
    }
    int score() const
    {
        return m_score;
    }
    int streak() const
    {
        return m_streak;
    }
    int hearts() const
    {
        return m_hearts;
    }
    int stations() const // open now
    {
        return m_open;
    }
    bool over() const
    {
        return m_hearts <= 0;
    }
    float sinceOver() const
    {
        return m_sinceOver;
    }
    float seconds() const
    {
        return m_seconds;
    }
    float sinceOpened() const // the last new station
    {
        return m_seconds - m_openedAt;
    }
    float sinceArrival() const
    {
        return m_seconds - m_arrivedAt;
    }
    bool lastWasRight() const
    {
        return m_right;
    }
    std::vector<TrainModel::Prop> boxes(int hover) const;

  private:
    struct Line
    {
        std::vector<Pnt3f> points; // one a unit
        int to = 0;                // a switch, or kSwitches + a station
    };
    struct Node
    {
        Pnt3f at;
        int lines[2] = {0, 0}; // a switch's two ways, up and down the screen
        bool second = false;
        float shown = 0.0f; // the arrow, 0 to 1
    };
    struct Train
    {
        int station = 0;
        std::vector<int> way; // lines
        float front = 0.0f, speed = 16.0f;
        bool in = false;
    };
    struct Puff
    {
        Pnt3f at;
        float since = 0.0f;
        bool right = true;
        int station = 0;
    };

    int roll(int sides);
    bool reaches(int line, int station) const;
    bool leads(int line) const; // to a station that is open
    void setLocked();
    float lengthOf(const Train &train) const;
    GameProps::Frame along(const Train &train, float at) const;
    float every() const; // seconds between trains

    std::vector<Line> m_lines; // 0: where they come in
    std::vector<Node> m_nodes; // the switches, then the stations
    std::vector<Train> m_trains;
    std::vector<Puff> m_puffs;
    std::deque<int> m_coming;
    unsigned int m_random = 1;
    int m_open = 2, m_delivered = 0, m_score = 0, m_streak = 0, m_hearts = kHearts;
    float m_seconds = 0.0f, m_sinceOver = 0.0f, m_due = 0.0f, m_openedAt = -9.0f;
    float m_arrivedAt = -9.0f;
    bool m_right = true;
};
