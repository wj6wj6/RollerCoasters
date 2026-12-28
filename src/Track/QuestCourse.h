/************************************************************************
     File:        QuestCourse.h

     Comment:     The five rides of Dragon Express (QuestGame.h): where each
                  one goes, the forks on its way with the other way round,
                  what there is to photograph, the time of day and the
                  stars. Each ride is a closed track of the usual control
                  points. A fork's other way is the same points with a few of
                  them elsewhere, so a place on the track before and after it
                  keeps its parameter whichever way is taken.

                  The tracks were laid out against the blocks of the two
                  islands: nothing solid is within the train's reach on any
                  way (tests/QuestCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "Track.H"
#include "WorldShape.h"

namespace QuestCourse
{
constexpr int kStages = 5;
constexpr int kLast = kStages - 1; // the one with the dragon
constexpr int kPages = 3;          // of the album, for each ride

// What there is to photograph, the album's pages in order.
enum class Subject
{
    Balloon,
    Raft,
    Chicken,
    Eagle,
    Engine,
    Miner,
    Turtle,
    Chest,
    Whale,
    Yeti,
    Nest,
    Shadow, // the dragon, still far away
    Lighthouse,
    Ship,
    Leap, // a whale out of the water
    Count
};
const char *name(Subject subject);

struct Sight
{
    Subject subject = Subject::Balloon;
    Pnt3f at;
    float towardX = 0.0f, towardZ = 1.0f; // where its front is turned
    float radius = 6.0f;                  // of the ball round it
    float u = 0.0f;                       // the track passes it about there
};

// What a way has that the other has not (Danger: something is in the way of
// one of the two, another one each time).
enum class Sign
{
    Danger,
    Bow,    // more boards
    Camera, // something to photograph
    Speed   // the steeper way
};
struct Fork
{
    int first = 0; // the control point the other way begins with
    std::vector<Pnt3f> other;
    bool otherLeft = false;
    Sign left = Sign::Danger, right = Sign::Danger;

    // The parameters between which the two ways are apart.
    float from() const
    {
        return static_cast<float>(first) - 2.0f;
    }
    float to() const
    {
        return static_cast<float>(first) + static_cast<float>(other.size()) + 1.0f;
    }
    bool danger() const
    {
        return left == Sign::Danger;
    }
};

struct Course
{
    const char *name = "", *line = ""; // its name, and what is said as it starts
    WorldKind world = WorldKind::GrandTour;
    float hour = 12.0f;
    std::vector<Pnt3f> points;
    float from = 0.0f, to = 0.0f; // the stations, as parameters
    float slowest = 22.0f;        // units a second: the lift's chain, or the current
    std::vector<Fork> forks;
    std::vector<Sight> sights;
    int stars[2] = {0, 0};   // points for the second and the third star
    unsigned int layout = 1; // which of the many ways to lay out the boards
};
const Course &course(int stage);

// The track with the forks set: bit i of `ways` is 1 for the right way of
// fork i.
std::vector<ControlPoint> points(int stage, unsigned int ways);
} // namespace QuestCourse
