/************************************************************************
     File:        TrialGame.h

     Comment:     The track trials of Coaster Canyon: the coaster round the
                  canyon is condemned, and each of its six stretches is a
                  puzzle. The player lays the stretch between two stations,
                  then the train is launched and has to make it by itself
                  (RidePhysics.h). With all six done the whole circuit can be
                  ridden, on the track the player has built.

                  The circuit is one closed B-spline. Each station holds four
                  control points in a straight line, which stay where they
                  are; the points between two stations are the player's.

                  This is the game without its window: what is where, what is
                  allowed, what happened and what was earned.
                  tests/TrackTrialCheck.cpp plays it from a solution of every
                  trial, and from tracks that must fail. No OpenGL.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "RidePhysics.h"
#include "Track.H"

class TrialGame
{
  public:
    static constexpr int kTrials = 6;
    static constexpr int kStationPoints = 4;
    static constexpr int kMinPoints = 2; // the fewest a stretch may be laid with
    static constexpr TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;

    struct Crystal
    {
        Pnt3f position;
        bool taken = false;
    };

    // One trial as it is set.
    struct Trial
    {
        const char *name;
        const char *goal; // one line, what is in the way
        const char *hint; // one line, the idea it teaches
        float launch;     // how fast the train leaves the station
        int maxPoints;    // the most control points to lay it with
        float par;        // the longest the track may be for its star
    };
    static const Trial &trial(int number);

    enum class Phase
    {
        Build,
        Ride,
        Failed, // decided; the train lies there (or rolls back)
        Passed,
        Lap,    // the whole circuit
        LapDone // ... ridden
    };

    // What a trial was solved with.
    struct Record
    {
        bool passed = false, short_ = false, crystals = false; // the three stars
        std::vector<ControlPoint> points;                      // as last laid (empty: not begun)
        int stars() const
        {
            return (passed ? 1 : 0) + (short_ ? 1 : 0) + (crystals ? 1 : 0);
        }
    };

    TrialGame();

    // Goes to a trial (0 to kTrials - 1) to build, with the stretch as it
    // was last laid, and gives the whole circuit into `track`.
    void enter(int number, CTrack &track);
    // The same trial from its first draft.
    void restart(CTrack &track);

    int number() const
    {
        return m_number;
    }
    // The stretch being ridden, or ridden last: this one, or the lap's.
    int section() const
    {
        return m_section;
    }
    Phase phase() const
    {
        return m_phase;
    }
    // Is, or was, the ride one round the whole circuit?
    bool onLap() const
    {
        return m_lap;
    }
    bool building() const
    {
        return m_phase == Phase::Build;
    }
    bool riding() const
    {
        return m_phase == Phase::Ride || m_phase == Phase::Lap;
    }

    // The player's points: from firstPoint() on, pointCount() of them. A
    // point may be put in between the station before it and the one after.
    int firstPoint() const;
    int pointCount(const CTrack &track) const;
    bool movable(const CTrack &track, int point) const;
    // May a point be put in front of point `before`, may `point` be taken
    // away? With why not.
    bool mayInsert(const CTrack &track, int before, std::string &why) const;
    bool mayRemove(const CTrack &track, int point, std::string &why) const;
    // Keeps a point between its two stations and off the ground and the sky.
    Pnt3f held(const Pnt3f &position) const;

    // After the track was edited: works out where it runs into rock and how
    // long it is. Cheap to call every frame (nothing done for the same track).
    void look(const CTrack &track);
    float length() const // of the player's stretch, station to station
    {
        return m_course.length();
    }
    const RidePhysics::Course &course() const
    {
        return m_course;
    }
    bool blocked() const;

    // Launches the train over the stretch; launchLap() round the whole
    // circuit, once every trial is passed.
    void launch(CTrack &track);
    bool lapOpen() const;
    void launchLap(CTrack &track);
    // Back to building, the train in its station.
    void rebuild(CTrack &track);
    // The time goes on: moves the train (track.trainU) or what is left of it.
    void advance(float seconds, CTrack &track);

    const RidePhysics::Ride &ride() const
    {
        return m_ride;
    }
    // The last ride's trace stays on the track until it is changed.
    bool hasTrace() const
    {
        return m_hasTrace;
    }
    // The cars after they have left the rails (none: they are on them).
    std::vector<RidePhysics::Wreck::Frame> wreck() const
    {
        return m_wreck.frames();
    }
    // Seconds since the ride was decided.
    float since() const
    {
        return m_since;
    }
    // What went wrong and what may help, a line each.
    const char *reason() const;
    std::string advice() const;

    const std::vector<Crystal> &crystals() const
    {
        return m_crystals;
    }
    int crystalsTaken() const;

    const Record &record(int number) const
    {
        return m_records[static_cast<size_t>(number)];
    }
    int stars() const;
    // The stars this ride has earned (once Passed).
    bool earnedShort() const
    {
        return m_earnedShort;
    }
    bool earnedCrystals() const
    {
        return m_earnedCrystals;
    }

    // Where the train waits in the station a trial leaves from.
    static float stationParameter(const CTrack &track, int number);
    static Pnt3f stationPosition(int number);
    static Pnt3f stationForward(int number);

    // The records as text, one line a trial: read() ignores what it does not
    // understand and leaves out points that are not allowed.
    std::string write() const;
    void read(const std::string &text);

    // A track that solves the trial with all three stars, for the tests and
    // for showing the whole circuit (--trial <n>:solved).
    static std::vector<ControlPoint> solution(int number);
    static std::vector<ControlPoint> draft(int number);

  private:
    void compose(CTrack &track) const;
    int firstPointOf(int number) const;
    RidePhysics::Course stretch(const CTrack &track, int number) const;
    void startRide(CTrack &track, int number, float entry = 0.0f);
    void decide(CTrack &track);
    void takeCrystals(const CTrack &track);
    void placeCrystals();
    std::vector<ControlPoint> laid(int number) const;

    int m_number = 0;
    int m_section = 0; // the stretch being ridden (the lap goes through them all)
    Phase m_phase = Phase::Build;
    std::vector<Record> m_records;
    std::vector<Crystal> m_crystals;
    RidePhysics::Course m_course;
    std::vector<Pnt3f> m_looked; // the points m_course is of
    RidePhysics::Ride m_ride;
    RidePhysics::Wreck m_wreck;
    float m_since = 0.0f;
    bool m_lap = false, m_hasTrace = false, m_earnedShort = false, m_earnedCrystals = false;
};
