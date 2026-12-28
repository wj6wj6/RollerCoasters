/************************************************************************
     File:        StopGame.h

     Comment:     On the Mark: a goods train goes round the island by itself,
                  and one key brakes it to a stand. A line on the rails
                  shows where that would be. The nearer the engine stops to
                  the mark at a station, the more is loaded. A
                  perfect stop couples on a wagon, which makes the train
                  heavier: it brakes later. The clock runs; good stops give
                  some of it back.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"

class StopGame
{
  public:
    static constexpr int kStations = 5, kMostWagons = 7;
    static constexpr float kPerfect = 1.8f, kGood = 4.5f, kFair = 9.0f; // units off the mark

    enum class State
    {
        Rolling,
        Braking,
        Loading, // stands at a station
        Waiting  // stands anywhere else, and goes on in a moment
    };
    enum class Mark
    {
        None,
        Missed,
        Fair,
        Good,
        Perfect
    };

    StopGame();
    void start();
    void advance(float seconds);
    void brake();
    bool pilot() const; // would a perfect player brake now?

    State state() const
    {
        return m_state;
    }
    bool over() const
    {
        return m_left <= 0.0f;
    }
    float sinceOver() const
    {
        return over() ? m_seconds - m_overAt : 0.0f;
    }
    float left() const // seconds
    {
        return m_left;
    }
    float seconds() const
    {
        return m_seconds;
    }
    int loaded() const // crates
    {
        return m_loaded;
    }
    int wagons() const
    {
        return m_wagons;
    }
    int stations() const // passed or served
    {
        return m_done;
    }
    int perfects() const
    {
        return m_perfects;
    }
    Mark last() const
    {
        return m_last;
    }
    float sinceLast() const
    {
        return m_seconds - m_lastAt;
    }
    float off() const // of the last stop from its mark, + beyond it
    {
        return m_off;
    }
    float speed() const
    {
        return m_speed;
    }
    float toMark() const; // units to the next station's mark
    float needed() const; // units it takes to stop from this speed
    const RidePath &path() const
    {
        return m_path;
    }
    float distance() const // of the engine's front
    {
        return m_distance;
    }
    std::vector<TrainModel::Prop> boxes() const;

  private:
    float markAt(int number) const;
    float cruise() const;
    float force() const; // of the brakes
    void stopped();
    void leave();

    RidePath m_path;
    State m_state = State::Rolling;
    Mark m_last = Mark::None;
    int m_loaded = 0, m_wagons = 1, m_done = 0, m_perfects = 0, m_loading = 0;
    float m_seconds = 0.0f, m_left = 0.0f, m_distance = 0.0f, m_speed = 0.0f, m_stood = 0.0f;
    float m_lastAt = -10.0f, m_off = 0.0f, m_overAt = 0.0f;
    std::vector<TrainModel::Prop> m_ground; // rails and stations, once
};
