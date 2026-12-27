/************************************************************************
     File:        RidePhysics.h

     Comment:     A train that really has to make it: gravity, friction and
                  what its wheels can hold, for the track trials
                  (TrialGame.h). The rest of the program drives the train at a
                  given speed; here it is launched once and then left to the
                  track. It rolls back when a hill is too high for its speed,
                  jumps the rails over a crest taken too fast, is crushed at
                  the bottom of a dip that is too sharp, tips over in a bend
                  that is too tight, and runs into rock. The cars of a train
                  that left the rails then tumble on their own (Wreck).

                  A world unit is about 40 cm (a block is a metre and the
                  world's is 2.5 units), so gravity is 20 rather than 24.5: a
                  little gentler than real, which gives one time to see it.

                  No OpenGL and no clock here: fixed steps, so the same track
                  always ends the same way (tests/TrackTrialCheck.cpp).

*************************************************************************/
#pragma once

#include <array>
#include <functional>
#include <vector>

#include "Track.H"

namespace RidePhysics
{

constexpr float kGravity = 20.0f;
constexpr float kRolling = 0.012f; // of the weight
constexpr float kDrag = 0.0006f;   // times the speed squared
constexpr float kStep = 1.0f / 120.0f;

// What the wheels hold and the riders bear, in g: the force of the seat
// (1 at rest, 0 in free fall), and the one to the side.
constexpr float kLightest = -0.6f;
constexpr float kHeaviest = 4.5f;
constexpr float kSideways = 2.2f;

// Is there rock at (x, y, z)?
using Rock = std::function<bool(float, float, float)>;

// A stretch of track, a sample every kSpacing along it.
struct Sample
{
    float u = 0.0f; // the track's parameter (it goes on past the loop's end)
    Pnt3f position, forward, side, up;
    Pnt3f bend; // how the direction changes along the track (curvature), 1/unit
    bool blocked = false;
};

struct Course
{
    static constexpr float kSpacing = 0.5f;
    std::vector<Sample> samples;
    // where along it the train's front is launched from and let go, and where
    // it has arrived (the next station's brakes have it from there on)
    float start = 0.0f, launched = 0.0f, finish = 0.0f;
    float period = 0.0f; // the track's number of points
    float length() const;
    // the sample at `distance` along it, between two of them (held at its ends)
    Sample at(float distance) const;
};

// The track from parameter `from` to `to` (which may pass the end of the
// loop), as `spline` draws it. rock: marks the samples the train does not
// fit through; none marked without it.
Course courseOf(const CTrack &track, TrackSplineType spline, float from, float to,
                const Rock &rock = Rock());

enum class Outcome
{
    Riding,
    Arrived,
    RolledBack, // too slow for the hill
    Flew,       // over a crest too fast
    Crushed,    // a dip too sharp
    Tipped,     // a bend too tight
    HitRock
};

// How the ride went at one sample of the course (the front car's).
struct Trace
{
    float speed = -1.0f; // not there yet
    float vertical = 1.0f, lateral = 0.0f;
};

class Ride
{
  public:
    // The train (`cars` of them, `spacing` apart, the first at the course's
    // start) launched at `speed`.
    // entry: how fast it comes into the station it is launched from.
    void begin(Course course, float speed, int cars, float spacing, float entry = 0.0f);
    // Goes on for `seconds`, in fixed steps; what is left of a step is kept
    // for the next call. Stops where the ride is decided.
    void advance(float seconds);
    // Once it has arrived: goes on to the course's end, slowing down to stop
    // there (or not). True when it is there.
    bool glide(float seconds, bool stop);

    Outcome outcome() const
    {
        return m_outcome;
    }
    const Course &course() const
    {
        return m_course;
    }
    const std::vector<Trace> &trace() const
    {
        return m_trace;
    }
    float distance() const // of the front car
    {
        return m_distance;
    }
    float speed() const
    {
        return m_speed;
    }
    float seconds() const
    {
        return m_seconds;
    }
    float parameter() const; // the front car's u
    // where it was decided, and the car it happened to
    float failedAt() const
    {
        return m_failedAt;
    }
    int failedCar() const
    {
        return m_failedCar;
    }
    // the force on the front car now, and the worst on any car
    float vertical() const
    {
        return m_vertical;
    }
    float lateral() const
    {
        return m_lateral;
    }
    float topSpeed() const
    {
        return m_topSpeed;
    }
    float heaviest() const
    {
        return m_heaviest;
    }
    float airtime() const // seconds the front car spent under a quarter g
    {
        return m_airtime;
    }

  private:
    void step();
    Course m_course;
    std::vector<Trace> m_trace;
    Outcome m_outcome = Outcome::Riding;
    int m_cars = 1;
    float m_spacing = 1.0f, m_launch = 0.0f, m_entry = 0.0f;
    float m_distance = 0.0f, m_speed = 0.0f, m_seconds = 0.0f, m_left = 0.0f;
    float m_failedAt = 0.0f, m_vertical = 1.0f, m_lateral = 0.0f;
    float m_topSpeed = 0.0f, m_heaviest = 1.0f, m_airtime = 0.0f, m_back = 0.0f;
    int m_failedCar = 0;
};

// The cars after the train has left the rails: each a body of its own that
// flies, tumbles and bounces off the rock until it lies still.
class Wreck
{
  public:
    using Frame = std::array<float, 16>; // column major: side, up, forward, position

    // cars: where each was on the rails; speed: along its forward (from
    // backwards: less than 0); outcome: which way they are thrown.
    void begin(const std::vector<Frame> &cars, float speed, Outcome outcome, float bendSide);
    void advance(float seconds, const Rock &rock);
    bool active() const
    {
        return !m_bodies.empty();
    }
    void clear()
    {
        m_bodies.clear();
    }
    std::vector<Frame> frames() const;

  private:
    struct Body
    {
        Frame frame{};
        Pnt3f velocity, spin; // spin: radians a second round the world's axes
        bool still = false;
    };
    void step(Body &body, const Rock &rock) const;
    std::vector<Body> m_bodies;
    float m_left = 0.0f;
};

} // namespace RidePhysics
