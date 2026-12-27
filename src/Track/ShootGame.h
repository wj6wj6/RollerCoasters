/************************************************************************
     File:        ShootGame.h

     Comment:     Shoot from the train: boards stand beside the track the
                  train goes along, and what is under the crosshair is hit
                  when the mouse is clicked. A shot that is only a little off
                  still counts. Hits in a row are worth more, up to five
                  times; a miss only ends the row. At the end a dragon flies
                  ahead of the train.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "GameProps.h"
#include "RidePath.h"

class ShootGame
{
  public:
    static constexpr float kRide = 75.0f, kDragon = 35.0f; // seconds of each
    static constexpr int kDragonHearts = 15;

    enum class Phase
    {
        Ride,
        Dragon,
        Over
    };
    struct Target
    {
        Pnt3f middle, at; // where it stands, and is now
        Pnt3f across;     // which way a moving one goes
        GameProps::Frame frame;
        GameProps::Board board = GameProps::Board::Plain;
        float along = 0.0f, radius = 3.0f;
        float hitAt = -1.0f; // seconds()
    };
    struct Arrow
    {
        Pnt3f from, to;
        float shotAt = 0.0f, takes = 0.1f;
    };
    // Points won, shown where they were
    struct Mark
    {
        Pnt3f at;
        std::string text;
        float since = 0.0f; // seconds() then
    };
    // Is there rock at a place?
    using Solid = std::function<bool(const Pnt3f &)>;

    void start(const RidePath &path, float from, unsigned int seed);
    void advance(float seconds, const RidePath &path, const Solid &solid);
    // What a shot from the eye along a unit direction would hit.
    struct Sighted
    {
        int target = -1; // of targets(), or
        bool dragon = false;
        float away = 0.0f;

        bool any() const
        {
            return target >= 0 || dragon;
        }
    };
    Sighted sighted(const Pnt3f &eye, const Pnt3f &way, const Solid &solid) const;
    // Shoots so; true when something was hit.
    bool shoot(const Pnt3f &eye, const Pnt3f &way, const Solid &solid);
    // The direction to shoot in next (a check's or a picture's player);
    // false when nothing is to be seen.
    bool aim(const Pnt3f &eye, const Pnt3f &forward, const Solid &solid, Pnt3f &way) const;

    Phase phase() const
    {
        return m_phase;
    }
    float distance() const // of the train along the path
    {
        return m_distance;
    }
    float seconds() const
    {
        return m_seconds;
    }
    float left() const; // seconds of this phase
    int score() const
    {
        return m_score;
    }
    int row() const // hits in a row
    {
        return m_row;
    }
    int times() const; // what a hit is worth now
    int hits() const
    {
        return m_hits;
    }
    int shots() const
    {
        return m_shots;
    }
    int dragonHearts() const
    {
        return m_hearts;
    }
    const char *rank() const;
    const std::vector<Target> &targets() const
    {
        return m_targets;
    }
    const std::vector<Mark> &marks() const
    {
        return m_marks;
    }
    std::vector<TrainModel::Prop> boxes() const;

  private:
    void plan(const RidePath &path, const Solid &solid);
    void flyDragon(const RidePath &path, const Solid &solid, float seconds);
    void won(const Pnt3f &at, int points);
    unsigned int roll(unsigned int sides);

    Phase m_phase = Phase::Over;
    unsigned int m_random = 1;
    float m_seconds = 0.0f, m_distance = 0.0f, m_planned = 0.0f;
    int m_score = 0, m_row = 0, m_hits = 0, m_shots = 0, m_hearts = 0;
    GameProps::Frame m_dragon;
    float m_dragonHigh = 14.0f, m_dragonHitAt = -10.0f, m_dragonFrom = 0.0f, m_overAt = 0.0f;
    std::vector<Target> m_targets;
    std::vector<Arrow> m_arrows;
    std::vector<Mark> m_marks;
};
