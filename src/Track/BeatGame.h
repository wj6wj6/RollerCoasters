/************************************************************************
     File:        BeatGame.h

     Comment:     The Beat Coaster: a ride at night over the sea on rails
                  that rise and fall with a song (BeatSong.h). Its notes come
                  along the rails, left and right, and are pressed as they
                  reach the two frames in front of the train. A row of them
                  is worth more and lights the sky; a missed one costs only
                  the row.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "BeatSong.h"
#include "GameProps.h"

class BeatGame
{
  public:
    static constexpr float kPerfect = 0.075f, kGood = 0.17f; // seconds off

    enum class Hit
    {
        None, // nothing to press there now: it costs nothing
        Good,
        Perfect
    };
    struct State // of BeatSong::notes(), one each
    {
        Hit hit = Hit::None;
        float hitAt = -1.0f;
        bool missed = false;
    };

    BeatGame();
    void start();
    void advance(float seconds);
    Hit press(int key);
    int wanted() const; // the key a perfect player presses now, or -1

    float seconds() const
    {
        return m_seconds;
    }
    bool over() const
    {
        return m_seconds >= BeatSong::kLength;
    }
    int score() const
    {
        return m_score;
    }
    int row() const
    {
        return m_row;
    }
    int longestRow() const
    {
        return m_longest;
    }
    int times() const; // what a note is worth now: 1 to 4
    int count(Hit hit) const;
    int missed() const;
    int stars() const; // 0 to 3
    Hit last() const
    {
        return m_last;
    }
    float sinceLast() const // the last press that hit, or the last miss
    {
        return m_seconds - m_lastAt;
    }
    const RidePath &path() const
    {
        return m_path;
    }
    float distance() const // of the train
    {
        return distanceAt(m_seconds);
    }
    const std::vector<State> &states() const
    {
        return m_states;
    }
    std::vector<TrainModel::Prop> boxes() const;

  private:
    float distanceAt(float seconds) const;

    RidePath m_path;
    std::vector<float> m_distances; // every kEvery seconds of the song
    std::vector<State> m_states;
    float m_seconds = 0.0f, m_lastAt = -10.0f;
    float m_pressedAt[2] = {-10.0f, -10.0f};
    int m_score = 0, m_row = 0, m_longest = 0;
    Hit m_last = Hit::None;
};
