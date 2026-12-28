/************************************************************************
     File:        QuestGame.h

     Comment:     Dragon Express: five rides on a roller coaster after the
                  dragon that wants the sun. The train goes by itself, as fast
                  as the slopes make it. The rider aims and has one button:
                  on a board, a crystal or the dragon it shoots, on something
                  worth a picture it takes one. Before a fork left or right is
                  chosen. Nothing that goes wrong ends a ride; it only ends
                  the row of hits, which make the next ones worth more.

                  Every ride that comes to its end has a star, and more for
                  points; the last one ends when the dragon is beaten.

                  No OpenGL and no window (tests/QuestCheck.cpp).

*************************************************************************/
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "GameProps.h"
#include "QuestCourse.h"
#include "RidePath.h"

class QuestGame
{
  public:
    static constexpr int kDragonHearts = 100;
    static constexpr float kFight = 180.0f; // seconds until it gets away
    static constexpr float kWaits = 2.2f;   // seconds in the station

    enum class Board
    {
        Plain,
        Moving,
        Gold,
        Boost, // a crystal: the train is off like a shot
        Tnt    // takes what is round it along
    };
    struct Target
    {
        float u = 0.0f;          // the track passes it there
        int fork = -1, side = 0; // on that way of that fork only
        Pnt3f middle, at;        // where it stands, and is now
        GameProps::Frame frame;
        Board board = Board::Plain;
        float radius = 3.0f;
        float hitAt = -1.0f; // seconds()
    };
    // What came of a fork this time round
    struct ForkState
    {
        int blocked = 0; // the way with something on it: 0 left, 1 right
        int danger = 0;  // what it is
        int taken = -1;  // the way the train took
        bool shown = false, met = false;
        float metAt = -10.0f;
    };
    struct Ball // of fire
    {
        Pnt3f from, at;
        float x = 0.0f, y = 0.0f; // of the train's front, where it is aimed
        float since = 0.0f, hitAt = -1.0f;
    };
    struct Arrow
    {
        Pnt3f from, to;
        float shotAt = 0.0f, takes = 0.1f;
        bool fire = false;
    };
    struct Mark // points, shown where they were won
    {
        Pnt3f at;
        std::string text;
        float since = 0.0f;
    };
    // What is said in large letters
    struct Say
    {
        std::string text;
        float since = -10.0f;
        bool good = true;
    };
    enum class Event // for the sounds
    {
        Shot,
        Hit,
        Boom,
        Boost,
        Picture,
        Steer,
        RightWay,
        Crash,
        Burn,
        Roar,
        Drop,
        Beaten,
        Arrived
    };
    using Solid = std::function<bool(const Pnt3f &)>; // is there rock?

    // tired: hearts the dragon has less than it had at first.
    void start(int stage, unsigned int seed, const Solid &solid, int tired = 0);
    void advance(float seconds, const Solid &solid);

    // What the button would do now, looking from the eye along a unit
    // direction.
    struct Sighted
    {
        int target = -1, ball = -1;
        bool dragon = false;
        int sight = -1, stars = 0; // a picture of this one, that good
        float away = 0.0f;

        bool shot() const
        {
            return target >= 0 || ball >= 0 || dragon;
        }
    };
    Sighted sighted(const Pnt3f &eye, const Pnt3f &way, const Solid &solid) const;
    // Presses the button; holding: it is held down, which only shoots.
    // True when it came to something.
    bool press(const Pnt3f &eye, const Pnt3f &way, const Solid &solid, bool holding = false);
    // Sets the points of the next fork.
    void steer(int side);
    // For checks and pictures: the direction to look in next, false when
    // there is nothing; and the points set right.
    bool wish(const Pnt3f &eye, const Pnt3f &forward, const Solid &solid, Pnt3f &way) const;
    void pilot();

    int stage() const
    {
        return m_stage;
    }
    bool over() const
    {
        return m_over;
    }
    float seconds() const
    {
        return m_seconds;
    }
    float sinceOver() const
    {
        return m_over ? m_seconds - m_overAt : 0.0f;
    }
    // The track as it is set now changes with this (QuestCourse::points).
    unsigned int ways() const
    {
        return m_ways;
    }
    float parameter() const
    {
        return m_path.parameter(m_along);
    }
    const RidePath &path() const
    {
        return m_path;
    }
    float along() const
    {
        return m_along;
    }
    float speed() const
    {
        return m_speed;
    }
    float part() const; // of the ride done, 0 to 1
    float hour() const; // the time of day: the last ride ends at dawn

    int score() const
    {
        return m_score;
    }
    int stars() const;
    int row() const
    {
        return m_row;
    }
    int times() const;       // what a hit is worth now
    float rowLeft() const;   // 0 to 1: how long the row still holds
    float boosted() const;   // 0 to 1
    float fireLeft() const;  // seconds of burning arrows
    float sinceBlow() const; // since a crash or a burn
    int hits() const
    {
        return m_hits;
    }
    int rightWays() const
    {
        return m_rightWays;
    }
    int wrongWays() const
    {
        return m_wrongWays;
    }
    float topSpeed() const
    {
        return m_topSpeed;
    }
    float biggestDrop() const
    {
        return m_biggestDrop;
    }
    int pictureStars(int sight) const // of the ride's album pages, 0: none
    {
        return m_pictures[sight];
    }

    int nextFork() const;    // whose points can still be set, or -1
    float untilFork() const; // seconds
    int side(int fork) const // as the points are set
    {
        return static_cast<int>(m_ways >> fork & 1u);
    }
    const ForkState &fork(int i) const
    {
        return m_forks[static_cast<size_t>(i)];
    }

    bool dragonHere() const // to be fought
    {
        return m_dragonFrom >= 0.0f && !m_over && !beaten();
    }
    bool beaten() const
    {
        return m_beatenAt >= 0.0f;
    }
    float sinceBeaten() const
    {
        return beaten() ? m_seconds - m_beatenAt : 0.0f;
    }
    int hearts() const
    {
        return m_hearts;
    }
    float fightLeft() const;
    Pnt3f dragonAt() const
    {
        return m_dragon.at;
    }
    // Its throat glows before it spits: a hit counts double.
    bool open() const;
    // Twice, when it has had enough, it flies ahead for some seconds and
    // cannot be hit.
    bool flown() const
    {
        return m_seconds < m_awayUntil;
    }

    const Say &said() const
    {
        return m_say;
    }
    const std::vector<Mark> &marks() const
    {
        return m_marks;
    }
    const std::vector<Target> &targets() const
    {
        return m_targets;
    }
    const std::vector<Ball> &balls() const
    {
        return m_balls;
    }
    Pnt3f sightAt(int sight) const;
    // What happened since it was last asked.
    std::vector<Event> takeEvents();
    std::vector<TrainModel::Prop> boxes() const;

  private:
    struct Drop
    {
        float top = 0.0f, bottom = 0.0f, height = 0.0f; // along the path
    };
    struct Piece // of the ride, with boards laid out along it
    {
        float from = 0.0f, to = 0.0f; // parameters
        int fork = -1, side = 0;
        float every = 2.4f; // seconds from one group of boards to the next
        bool gold = false, fast = false;
    };

    void route();
    void plan(const Solid &solid);
    void layGroup(const RidePath &path, const std::vector<float> &speeds, const Piece &piece,
                  float along, const Solid &solid);
    bool lay(const RidePath &path, const Piece &piece, float along, float speed, float left,
             float up, Board board, const Solid &solid);
    static std::vector<float> speedsOn(const RidePath &path, float from, float to, float slowest);
    void move(float seconds);
    void meetForks();
    void lapDone();
    void fight(float seconds, const Solid &solid);
    void spit();
    void blow(const char *text, Event event);
    void won(const Pnt3f &at, int points, bool timesRow = true);
    void hitTarget(size_t which, float after);
    void hurt(int hearts); // the dragon, if it is there
    void say(const std::string &text, bool good = true);
    int roll(int sides);
    float rolled(float from, float to);
    bool standing(const Target &t) const; // there, and to be reached this way
    GameProps::Frame sightFrame(int sight) const;
    void layRails(std::vector<TrainModel::Prop> &out) const;
    void layForks(std::vector<TrainModel::Prop> &out) const;
    void laySparks(std::vector<TrainModel::Prop> &out) const;

    const QuestCourse::Course *m_course = &QuestCourse::course(0);
    int m_stage = 0;
    unsigned int m_random = 1, m_ways = 0;
    RidePath m_path;     // as the points are set
    RidePath m_sides[2]; // with every fork to the left, to the right
    std::vector<Drop> m_drops;
    std::vector<Target> m_targets;
    std::vector<ForkState> m_forks;
    std::vector<Ball> m_balls;
    std::vector<Arrow> m_arrows;
    std::vector<Mark> m_marks;
    std::vector<Event> m_events;
    std::vector<float> m_closest; // for each sight, how close the train comes
    Say m_say;

    bool m_over = true;
    float m_seconds = 0.0f, m_overAt = 0.0f;
    float m_along = 0.0f, m_from = 0.0f, m_speed = 0.0f;
    int m_score = 0, m_row = 0, m_hits = 0, m_rightWays = 0, m_wrongWays = 0;
    int m_pictures[QuestCourse::kPages] = {0, 0, 0};
    float m_rowAt = 0.0f, m_boostAt = -10.0f, m_fireUntil = -1.0f, m_blowAt = -10.0f;
    float m_topSpeed = 0.0f, m_biggestDrop = 0.0f,
          m_toldTo = 0.0f; // (of the drops, along the path)

    GameProps::Frame m_dragon;
    float m_dragonFrom = -1.0f, m_beatenAt = -1.0f, m_hurtAt = -10.0f, m_spitAt = 0.0f;
    float m_dragonHigh = 0.0f, m_awayUntil = -1.0f;
    int m_hearts = 0, m_toSpit = 0;
};

// What is kept of it from one time to the next (data/quest.txt).
struct QuestRecord
{
    int stars[QuestCourse::kStages] = {};
    int best[QuestCourse::kStages] = {};
    int pictures[QuestCourse::kStages * QuestCourse::kPages] = {}; // stars of each page
    bool ended = false;                                            // the dragon was beaten once

    int open() const; // stages that may be ridden, 1 to kStages
    int allStars() const;
    int pages() const; // of the album that have a picture
    // Takes in what a ride came to. True when it is the best one so far.
    bool add(const QuestGame &game);
    std::string write() const;
    void read(const std::string &text); // what it cannot read it leaves out
};
