/************************************************************************
     File:        RaceTrack.h

     Comment:     The courses of Coaster Race, and a course worked out for
                  racing on: where its rails are by length, banked in the
                  bends, with loops and twists in it; how fast each bend can
                  be taken; and where the rails are orange, which is where to
                  let go (RaceGame has the rules).

                  No OpenGL and no window (tests/RaceCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"
#include "Track.H"
#include "WorldShape.h"

// What the slope, the key and the wheels do to a cart's speed; the courses'
// orange stretches are worked out with it too.
namespace RaceDrive
{
constexpr float kGravity = 26.0f;                 // units a second, a second
constexpr float kPush = 32.0f, kLevelTop = 80.0f; // the key held, on the level
constexpr float kFastest = 112.0f;
constexpr float kSlowest = 27.0f; // the chain takes a cart up at least so fast
constexpr float kBrake = 46.0f;   // what a bend's speed is planned with
constexpr float kTurboTime = 1.15f, kTurboPush = 46.0f;
constexpr float kGrip = 56.0f; // speed squared times the bend it can take

// The speed after so many seconds on a slope (the rise for each unit gone).
// `more` is on top of the push: the turbo, the wheels' screech.
float after(float speed, float slope, bool push, float power, float more, float seconds);
} // namespace RaceDrive

class RaceTrack
{
  public:
    // A loop, or a roll round the rails, so many control points long.
    struct Element
    {
        enum class Kind
        {
            Loop,
            Twist
        };
        Kind kind = Kind::Loop;
        float from = 0.0f, length = 1.0f; // control points
        float size = 16.0f;               // the loop's radius; the twist's turns
    };
    // What it is built of and what stands round it (RaceScene).
    enum class Look
    {
        Hills,
        Sea,
        Canyon,
        Neon,
        Tour
    };
    struct Course
    {
        const char *name = "", *about = "";
        WorldKind world = WorldKind::Flat;
        Look look = Look::Tour;
        float hour = 12.0f;
        int laps = 0;           // 0: as many as make a race of it
        float start = 0.0f;     // the line, in control points
        float finish = -1.0f;   // ... of its own, before the lap is over
        float laneGap = 3.2f;   // between two carts side by side
        float bankMost = 48.0f; // degrees
        float grip = 1.0f;      // of RaceDrive::kGrip
        float medals[3] = {};   // seconds: gold, silver, bronze
        std::vector<Pnt3f> points;
        std::vector<Element> elements;
    };
    static constexpr int kCourses = 5;
    static Course course(int which);
    // The player's own track as a course.
    static Course own(const CTrack &track, WorldKind world, float hour);

    struct Place
    {
        Pnt3f at, forward, side, up; // side is to the rider's left
        Pnt3f calm;                  // the way without its loops: the camera's
        float loop = 0.0f;           // 1 in a loop, eased
        float twist = 0.0f;          // ... in a roll round the rails
        float limit = 200.0f;        // the speed the bend can be taken at
        float safe = 200.0f;         // ... and to have here, for the bends to come
    };

    void build(const Course &course);
    bool empty() const
    {
        return m_places.empty();
    }
    const Course &is() const
    {
        return m_course;
    }
    float length() const
    {
        return m_length;
    }
    float raceLength() const // from the line to the finish, every lap
    {
        return m_race;
    }
    // From the line; `distance` may be anything, it goes round.
    Place place(float distance) const;
    float slope(float distance) const;
    float wrapped(float distance) const;

    struct Zone
    {
        float from = 0.0f, to = 0.0f; // to > from, maybe over the line
    };
    const std::vector<Zone> &zones() const
    {
        return m_zones;
    }
    // The orange stretch a place is in, or -1.
    int zoneAt(float distance) const;
    // How far it is from there on to the next end of an orange stretch.
    float untilEnd(float distance) const;
    float sinceEnd(float distance) const;

    float lowest() const
    {
        return m_lowest;
    }
    float highest() const
    {
        return m_highest;
    }

  private:
    static constexpr float kEvery = 2.0f;
    void bends();
    void plan();
    size_t indexOf(float distance, float &part) const;

    Course m_course;
    std::vector<Place> m_places;
    std::vector<Zone> m_zones;
    std::vector<int> m_zoneOf; // of each place
    float m_length = 0.0f, m_step = kEvery, m_race = 0.0f;
    float m_lowest = 0.0f, m_highest = 0.0f;
};
