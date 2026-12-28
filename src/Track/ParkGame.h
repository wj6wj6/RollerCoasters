/************************************************************************
     File:        ParkGame.h

     Comment:     My Theme Park: a park round one coaster. Parts for the
                  coaster (CoasterLine) are bought and put on a stretch of
                  it; where they stand counts, for the train must still be
                  fast enough. The more exciting the ride, the more guests
                  come and the more they pay; their wishes and a list of
                  jobs say what to try next. One can ride in the front seat
                  and shoot balloons for more. Five stars open the park for
                  good, and that is the end, with a medal for the time.

                  No OpenGL and no window (tests/ParkGameCheck.cpp).

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "CoasterLine.h"
#include "GameProps.h"
#include "Track.H"

class ParkGame
{
  public:
    static constexpr int kStars = 5;
    static constexpr int kColours = 6; // the coaster can be painted in
    static constexpr int kJobs = 18;

    // What the shop has: a part for a stretch (CoasterLine::Part's order,
    // from Hill on), what changes the whole coaster, what is put on the
    // ground (GameProps::Thing's order).
    enum class Buy
    {
        Hill,
        Hops,
        Splash,
        Loop,
        Helix,
        Screw,
        Launch,
        BigLoop,
        DoubleScrew,
        Taller,
        Longer,
        Seats,
        Tree,
        Flowers,
        Lamp,
        Stall,
        Fountain,
        Wheel,
        Count
    };
    struct Offer
    {
        const char *name;
        const char *about;
        int price;
        int stars; // the park needs
    };
    static const Offer &offer(Buy what);
    static bool part(Buy what) // goes on a stretch of the coaster
    {
        return what < Buy::Taller;
    }
    static bool placed(Buy what) // on the ground, where one clicks
    {
        return what >= Buy::Tree && what < Buy::Count;
    }

    struct Item
    {
        GameProps::Thing thing;
        Pnt3f at;
        float turn = 0.0f; // degrees
    };
    struct Balloon
    {
        Pnt3f at;
        bool gold = false;
        float popped = -1.0f; // when, by seconds()
    };

    // The oval the other games ride on when there is no track of one's own.
    static std::vector<ControlPoint> firstTrack();

    void start(); // a new park
    void advance(float seconds);

    int price(Buy what) const; // (of the next lift, plot or carts)
    // Can it be had at all now? For a part: on some stretch.
    bool canBuy(Buy what, std::string &why) const;
    bool buy(Buy what); // Taller, Longer, Seats
    // A part on a stretch. try_ says what would come of it, build does it.
    struct Trial
    {
        bool fine = false;
        std::string why;         // not
        float excitement = 0.0f; // of the whole ride with it
    };
    Trial tryPart(Buy what, int stretch) const;
    bool couldGo(Buy what, int stretch) const; // the same, worked out once for all stretches
    bool build(Buy what, int stretch);
    bool sell(int stretch); // the whole price back
    CoasterLine::Part partAt(int stretch) const;
    bool fits(const Pnt3f &at) const;
    bool place(Buy what, const Pnt3f &at);
    void paint(int colour);
    int colour() const
    {
        return m_colour;
    }

    // The front seat. The train starts at once.
    void ride();
    void leave();
    bool riding() const
    {
        return m_riding;
    }
    // A shot from the eye: pops the balloon it passes nearest to, if near.
    bool shoot(const Pnt3f &eye, const Pnt3f &way);
    const std::vector<Balloon> &balloons() const
    {
        return m_balloons;
    }
    int popped() const
    {
        return m_popped;
    }
    int rideCoins() const
    {
        return m_rideCoins;
    }
    // What the ride does to the riders just now, and since when.
    const std::string &cry() const
    {
        return m_cry;
    }
    float sinceCry() const
    {
        return m_seconds - m_cryAt;
    }
    float sinceRide() const // that the last own ride ended
    {
        return m_seconds - m_rideEnded;
    }

    float seconds() const
    {
        return m_seconds;
    }
    const CoasterLine &line() const
    {
        return m_line;
    }
    float excitement() const
    {
        return m_excitement;
    }
    int scenery() const
    {
        return m_scenery;
    }
    int coins() const
    {
        return m_coins;
    }
    int guests() const // carried so far
    {
        return m_guests;
    }
    int waiting() const
    {
        return static_cast<int>(m_waiting);
    }
    int seats() const
    {
        return 2 * m_carts;
    }
    int plot() const
    {
        return m_plot;
    }
    int lift() const
    {
        return m_lift;
    }
    int stars() const
    {
        return m_stars;
    }
    bool finished() const
    {
        return m_stars >= kStars;
    }
    // 3 gold, 2 silver, 1 bronze: how soon the fifth star came.
    int medal() const;
    float finishedAt() const
    {
        return m_finishedAt;
    }
    // What the next star asks: guests and excitement (0, 0 at the last).
    void nextStar(int &guests, float &excitement) const;
    float sinceStar() const
    {
        return m_seconds - m_starAt;
    }

    // Buys one thing as a player might who tries what is new: a part where it
    // thrills most, a taller lift, a tree. `spot` counts where trees were tried.
    void demoBuy(int &spot);

    struct Job
    {
        const char *text;
        int coins;
        int stars; // shown from
    };
    static const Job &job(int which);
    bool done(int which) const
    {
        return m_done[static_cast<size_t>(which)];
    }
    std::vector<int> jobs(size_t most) const; // to do now
    int lastJob() const                       // done, -1 for none
    {
        return m_lastJob;
    }
    float sinceJob() const
    {
        return m_seconds - m_jobAt;
    }

    // The first steps, one after the other, as long as each is not done: a hill,
    // a ride of one's own, the second star, upside down. 0 after them.
    static constexpr int kSteps = 4;
    int step() const;
    // What that step says to do now, and what in the shop it is about (Count:
    // nothing there).
    std::string stepText(Buy &about) const;

    // What the last guest said, how long ago, and what the train paid.
    const std::string &said() const
    {
        return m_said;
    }
    float sinceSaid() const
    {
        return m_seconds - m_saidAt;
    }
    int lastPaid() const
    {
        return m_paid;
    }
    float distance() const
    {
        return m_distance;
    }
    float speed() const
    {
        return m_speed;
    }
    bool boarding() const
    {
        return m_stop > 0.0f;
    }

    // `ghost`: something about to be put down there; `what` on `stretch`: a
    // part about to be built (Buy::Count: none, but the stretch is marked).
    struct Pointed
    {
        const Item *ghost = nullptr;
        Buy what = Buy::Count;
        int stretch = -1;
        bool open = false;  // mark every stretch where it could go
        bool night = false; // the lights are on
    };
    std::vector<TrainModel::Prop> boxes(const Pointed &pointed) const;

    // data/park.txt. read() takes nothing it does not understand; false
    // when there is no park in it.
    std::string write() const;
    bool read(const std::string &text);

  private:
    void rebuild();
    float excites(const CoasterLine &line, int scenery) const;
    int countScenery() const;
    void arrive();
    void depart();
    void hangBalloons();
    void cryOut();
    void checkJobs();
    void rails(std::vector<TrainModel::Prop> &out, const CoasterLine &line, int stretch,
               float glow) const;

    CoasterLine m_line;
    mutable Buy m_triedFor = Buy::Count;
    mutable std::vector<bool> m_tried;
    std::vector<CoasterLine::Part> m_parts;
    std::vector<TrainModel::Prop> m_standing; // the coaster and the station
    std::vector<size_t> m_from;               // ... where each stretch's boxes begin
    std::vector<Item> m_items;
    int m_plot = 0, m_lift = 0, m_carts = 3, m_colour = 0;
    float m_excitement = 0.0f;
    int m_scenery = 0;
    int m_coins = 0, m_guests = 0, m_aboard = 0, m_stars = 1, m_paid = 0;
    float m_waiting = 0.0f, m_seconds = 0.0f, m_distance = 0.0f, m_speed = 0.0f, m_stop = 2.0f;
    float m_starAt = -100.0f, m_saidAt = -100.0f, m_finishedAt = 0.0f;
    std::string m_said;
    int m_talk = 0;
    bool m_riding = false;
    std::vector<Balloon> m_balloons;
    int m_popped = 0, m_rideCoins = 0, m_rides = 0, m_mostPopped = 0, m_cryStretch = -1;
    std::string m_cry;
    float m_cryAt = -100.0f, m_rideEnded = -100.0f;
    std::vector<bool> m_done = std::vector<bool>(static_cast<size_t>(kJobs), false);
    int m_lastJob = -1;
    float m_jobAt = -100.0f;
};
