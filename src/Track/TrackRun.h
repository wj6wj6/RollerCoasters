/************************************************************************
     File:        TrackRun.h

     Comment:     Laying track in front of a train that does not stop: the
                  rails grow from their open end while the train comes after
                  them, and the player only says which way they go. Height
                  is speed: climbing slows the train down, diving makes it
                  fast. The run ends when the train hits rock or stands
                  still. The canyon's ridges are gates round a ring; lap by
                  lap it goes faster and pillars stand in the way.

                  A line of crystals shows a way through, and gives a push.

                  No OpenGL and no clock here: fixed steps, and the same
                  steering gives the same run (tests/TrackRunCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "RidePhysics.h"
#include "Track.H"

class TrackRun
{
  public:
    // What the player holds down: -1 to 1 each. turn: right is positive.
    struct Steering
    {
        float turn = 0.0f, climb = 0.0f;
    };
    enum class End
    {
        Running,
        HitRock,
        Stalled
    };
    struct Crystal
    {
        Pnt3f position;
        int section = 0;
        float takenAt = -1.0f; // seconds() then
    };
    struct Pillar
    {
        Pnt3f foot;
        float half, height;
        int section;
    };
    static constexpr float kSpacing = 5.0f; // between the points laid

    explicit TrackRun(unsigned int seed = 1);

    void advance(float seconds, const Steering &steering);

    // How it steers itself along the crystals, for pictures and the checks.
    Steering pilot() const;

    End end() const
    {
        return m_end;
    }
    float seconds() const
    {
        return m_seconds;
    }
    // Since the end: the wreck goes on tumbling.
    float since() const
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
    int crystalsTaken() const
    {
        return m_taken;
    }
    int score() const;

    // The open end of the rails: where, and which way it goes.
    const Pnt3f &head() const
    {
        return m_head;
    }
    Pnt3f heading() const;
    bool headBlocked() const // it ran into rock: the train will too
    {
        return m_headBlocked;
    }
    // The curve as laid, at a parameter of one per point.
    Pnt3f at(float place) const;
    Pnt3f directionAt(float place) const;
    float trainPlace() const // of the train's front
    {
        return m_train;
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
    const std::vector<Pillar> &pillars() const
    {
        return m_pillars;
    }
    std::vector<RidePhysics::Wreck::Frame> wreck() const
    {
        return m_wreck.frames();
    }
    bool solid(float x, float y, float z) const; // rock or a pillar

  private:
    void step(const Steering &steering);
    void lay(const Steering &steering);
    void moveTrain();
    void plan(int section); // the crystals and pillars of a section ahead
    void crash();

    unsigned int m_seed;
    std::vector<Pnt3f> m_points;
    Pnt3f m_head;
    float m_yaw = 0.0f, m_pitch = 0.0f, m_yawRate = 0.0f, m_pitchRate = 0.0f; // of the head
    float m_sinceLaid = 0.0f; // units since the last point
    bool m_headBlocked = false;
    float m_train = 0.0f, m_speed = 0.0f, m_distance = 0.0f, m_push = 0.0f;
    float m_seconds = 0.0f, m_left = 0.0f, m_since = 0.0f;
    End m_end = End::Running;
    int m_taken = 0;
    int m_planned = 0;        // sections planned
    float m_headAngle = 0.0f; // round the ring, all laps together
    std::vector<Crystal> m_crystals;
    std::vector<Pillar> m_pillars;
    RidePhysics::Wreck m_wreck;
};
