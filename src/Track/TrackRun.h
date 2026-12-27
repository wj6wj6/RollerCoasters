/************************************************************************
     File:        TrackRun.h

     Comment:     Track Rush: laying track in front of a train that does not
                  stop. The rails find their own way round the canyon, over
                  its walls and through its holes; the player only says which
                  of three lanes they take, and whether low or high. Rows of
                  blocks stand in some of the lanes, and a line of crystals
                  shows a way that is open. A block costs a heart, a lap gives
                  one back; the run is over when none is left. It goes faster
                  and the rows come closer all the time.

                  No OpenGL and no clock here: fixed steps, and the same
                  moves give the same run (tests/TrackRunCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "RidePhysics.h"
#include "Track.H"

class TrackRun
{
  public:
    static constexpr int kLanes = 3, kLevels = 2, kHearts = 3;
    static constexpr float kLaneWide = 7.0f, kLevelHigh = 6.0f;
    static constexpr float kSpacing = 4.0f; // between the points laid

    struct Cell
    {
        int lane = 1, level = 0; // lane 0 is the left one, level 0 the low one
    };
    // A row of blocks across the lanes.
    struct Row
    {
        float along = 0.0f; // sections of the ring from the start
        bool blocked[kLanes][kLevels] = {};
        Cell open;           // one that is, and can be reached from the row before
        float hitAt = -1.0f; // seconds() when the train went into it,
        Cell hit;            // and where
        bool passed = false;
    };
    struct Crystal
    {
        Pnt3f position;
        float along = 0.0f;
        float takenAt = -1.0f; // seconds() then
    };

    explicit TrackRun(unsigned int seed = 1);

    // One lane to the side (-1 left, 1 right), up (1) or down (-1).
    void turn(int by);
    void climb(int by);
    void advance(float seconds);
    // The move it would make itself now, for pictures and the checks.
    void pilot();

    bool over() const
    {
        return m_hearts <= 0;
    }
    int hearts() const
    {
        return m_hearts;
    }
    // Seconds since the last block was hit (a large number: none yet).
    float sinceHit() const
    {
        return m_seconds - m_hitAt;
    }
    float seconds() const
    {
        return m_seconds;
    }
    float since() const // the end: the wreck goes on tumbling
    {
        return m_since;
    }
    float speed() const
    {
        return m_speed;
    }
    float distance() const // of the train, from the start
    {
        return m_distance;
    }
    int laps() const
    {
        return m_laps;
    }
    int crystalsTaken() const
    {
        return m_taken;
    }
    int score() const;
    Cell cell() const // where the rails are being led
    {
        return m_cell;
    }

    // The way round, without the lanes: a place on it, `along` sections from
    // the start, `side` to the right and `up` from its middle and low level.
    static Pnt3f route(float along, float side = 0.0f, float up = 0.0f);
    static Pnt3f middleOf(float along, const Cell &cell);
    float headAlong() const // where the rails end
    {
        return m_headAlong;
    }

    // The curve as laid, at a parameter of one per point.
    Pnt3f at(float place) const;
    Pnt3f directionAt(float place) const;
    float trainPlace() const // of the train's front
    {
        return m_train;
    }
    float trainAlong() const // on the route
    {
        return markAt(m_train).along;
    }
    float lastPlace() const // the end of the curve
    {
        return static_cast<float>(m_points.size()) - 2.0f;
    }
    // The part round the train as a track for TrainModel (its loop's closing
    // stretch is not to be drawn), trainU set.
    void window(CTrack &track) const;

    const std::vector<Crystal> &crystals() const
    {
        return m_crystals;
    }
    const std::vector<Row> &rows() const
    {
        return m_rows;
    }
    std::vector<RidePhysics::Wreck::Frame> wreck() const
    {
        return m_wreck.frames();
    }

  private:
    // Where a point was laid: along the route, and off its middle.
    struct Mark
    {
        float along, side, up;
    };
    void step();
    void lay();
    void moveTrain();
    void plan(); // one more row, and the crystals up to it
    void crash();
    Mark markAt(float place) const;
    unsigned int roll(unsigned int sides);

    unsigned int m_random;
    std::vector<Pnt3f> m_points;
    std::vector<Mark> m_marks; // of m_points
    Cell m_cell;
    float m_headAlong = 0.0f, m_side = 0.0f, m_up = 0.0f; // of the rails' end
    float m_sideSpeed = 0.0f, m_upSpeed = 0.0f;
    float m_sinceLaid = 0.0f; // units since the last point
    float m_train = 0.0f, m_speed = 0.0f, m_distance = 0.0f, m_push = 0.0f;
    float m_seconds = 0.0f, m_left = 0.0f, m_since = 0.0f, m_hitAt = -1000.0f;
    int m_hearts = kHearts, m_taken = 0, m_laps = 0;
    std::vector<Row> m_rows;
    std::vector<Crystal> m_crystals;
    RidePhysics::Wreck m_wreck;
};
