/************************************************************************
     File:        RaceGame.h

     Comment:     Coaster Race: four carts, side by side on rails of their
                  own over one course (RaceTrack), one key each. The slope
                  does most of it: a cart is fast down a drop and slow up a
                  hill. Held, the key pushes. Where the rails are orange it
                  is to be let go: the cart then takes the bend as fast as it
                  safely can and gathers a turbo, which goes off when the key
                  is pressed again, the stronger the nearer that is to the
                  end of the orange. Held through a bend, it screeches, and
                  flies off if that goes on (not on Easy). It is put back
                  after a moment.

                  RaceCup counts the points of a race after another, and
                  RaceRecords keeps the best times, each with the way that
                  cart went: the ghost.

                  No OpenGL and no window (tests/RaceCheck.cpp).

*************************************************************************/
#pragma once

#include <array>
#include <string>
#include <vector>

#include "RaceTrack.h"

class RaceGame
{
  public:
    static constexpr int kCarts = 4;      // the players first, then the computers
    static constexpr float kCount = 3.0f; // seconds before the start
    static constexpr float kGhostEvery = 0.1f;

    enum class Level
    {
        Easy,
        Normal,
        Hard,
        Alone, // nobody but the ghost
        Count
    };
    static constexpr int kLevels = 3; // with computers

    struct Rules
    {
        Level level = Level::Normal;
        int players = 1; // 1 or 2
        unsigned int seed = 1;
    };
    enum class News
    {
        None,
        Perfect, // a full turbo, at once at the end of the orange
        Good,    // less of one
        Start,   // the key pressed on GO
        Off      // flew off
    };
    struct Cart
    {
        float distance = 0.0f, speed = 0.0f;
        float strain = 0.0f;  // 1: as fast as this bend can be taken
        float over = 0.0f;    // how long it has been more, up to 1
        float out = -1.0f;    // seconds since it flew off, or -1
        float safe = 0.0f;    // seconds for which it cannot, after that
        float finish = -1.0f; // when it was done, or -1
        float charge = 0.0f;  // the turbo gathered, 0 to 1
        float turbo = 0.0f;   // seconds of it left
        bool held = false;
        int crashes = 0, perfects = 0;
        News news = News::None;
        float newsAt = -100.0f;
    };

    // `track` has to stay where it is.
    void start(const RaceTrack &track, const Rules &rules);
    void hold(int player, bool down);
    void letGo();
    void advance(float seconds);
    // For pictures and checks: the players' carts drive themselves, well.
    void demo(bool itself = true)
    {
        m_itself = itself;
    }

    const RaceTrack &track() const
    {
        return *m_track;
    }
    const Rules &rules() const
    {
        return m_rules;
    }
    int carts() const
    {
        return m_rules.level == Level::Alone ? m_rules.players : kCarts;
    }
    const Cart &cart(int i) const
    {
        return m_carts[static_cast<size_t>(i)];
    }
    float clock() const // less than 0 before the start
    {
        return m_clock;
    }
    int lap(int cart) const;   // from 1
    int place(int cart) const; // 1 is the first
    // Every player is done, and the others too, or they have had time to.
    bool over() const
    {
        return m_overAt >= 0.0f;
    }
    float sinceOver() const
    {
        return over() ? m_clock - m_overAt : 0.0f;
    }
    // A cart's time; one still on its way when it is over is given the time
    // it would take.
    float time(int cart) const;
    // How far from the middle of the track its rails are, to the left.
    float lane(int cart) const;
    GameProps::Frame frame(int cart) const;

    // The way the best player went, every kGhostEvery seconds from the start.
    const std::vector<float> &way(int player) const
    {
        return m_ways[static_cast<size_t>(player)];
    }
    // Where a way like that is now; less than 0 when it is over.
    static float along(const std::vector<float> &way, float clock);

  private:
    struct Driver // what a computer means to do about the next bend
    {
        float power = 1.0f, late = 0.0f, slow = 0.0f, skill = 1.0f;
        int zone = -2;
        bool slips = false;
    };
    void step(float seconds);
    void drive(int cart, float seconds);
    bool wantsPush(int cart);
    float power(int cart) const;
    void press(Cart &cart);
    unsigned int roll(unsigned int sides);

    const RaceTrack *m_track = nullptr;
    Rules m_rules;
    std::array<Cart, kCarts> m_carts;
    std::array<Driver, kCarts> m_drivers;
    std::array<std::vector<float>, 2> m_ways;
    float m_clock = -kCount, m_left = 0.0f, m_overAt = -1.0f;
    unsigned int m_random = 1;
    bool m_itself = false;
};

// One race after another, over every course.
class RaceCup
{
  public:
    static int pointsFor(int place); // 1 is the first
    void start()
    {
        *this = RaceCup();
    }
    int race() const // from 0; RaceTrack::kCourses when it is over
    {
        return m_race;
    }
    bool over() const
    {
        return m_race >= RaceTrack::kCourses;
    }
    void count(const RaceGame &game); // a race that is over
    int points(int cart) const
    {
        return m_points[static_cast<size_t>(cart)];
    }
    int place(int cart) const; // so far; who did better in the last race wins a tie

  private:
    std::array<int, RaceGame::kCarts> m_points = {}, m_last = {};
    int m_race = 0;
};

struct RaceRecords
{
    static constexpr const char *kFile = "data/race.txt";
    struct Best
    {
        float time = -1.0f; // none yet
        std::vector<float> way;
    };
    std::array<Best, RaceTrack::kCourses> best;
    std::array<int, RaceGame::kLevels> cup = {}; // the best place, 0: none
    int level = 0, players = 1, course = 0;      // as last chosen

    // Better than it was? Then it is kept.
    static bool beat(Best &best, float time, const std::vector<float> &way);
    // 3 gold, 2 silver, 1 bronze, 0 none.
    static int medal(const RaceTrack::Course &course, float time);
    std::string write() const;
    void read(const std::string &text); // lines it does not know are left out
};
