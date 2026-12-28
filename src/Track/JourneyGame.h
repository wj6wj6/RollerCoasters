/************************************************************************
     File:        JourneyGame.h

     Comment:     Light the Archipelago without a window: the train on the
                  player's own rails (RailNetwork, RailRoute), what it carries
                  and what that wakes. Started, the train goes by itself; the slopes
                  make it fast or slow. How fast it goes is how bright the
                  small light on it burns, and how wide a way of the grey map
                  it wakes for good (JourneyWake). Near one of the great lamps
                  the light goes over into it, and it keeps what it got; places
                  with a name are found by riding past. Nothing here can be
                  lost, and nothing has to be done in any order.

                  JourneyPlay (src/App) has its keys, cameras and picture.

*************************************************************************/
#pragma once

#include "JourneyWake.h"
#include "RailNetwork.h"
#include "RailRoute.h"
#include "SeaPlan.h"

class JourneyGame
{
  public:
    static constexpr float kCruise = 30.0f; // on the level, units a second
    static constexpr float kCreep = 12.0f;  // the slowest up a slope
    static constexpr float kBack = 16.0f;   // reversing
    static constexpr float kGravity = 20.0f;
    static constexpr float kTrain = 34.0f; // the train's length, and a little
    static constexpr float kPour = 95.0f;  // how near the tower light goes over

    // Rails `length` long from `from`, going `heading` (radians, 0 towards
    // +x, a quarter turn towards +z), down to the sea's height, with the train
    // on them. `lamp`: the middle of the lighthouse's lamp room.
    void start(const RailNetwork::Land &land, const Pnt3f &from, float heading, float length,
               const Pnt3f &lamp);
    // An old station without rails: a place to lay them to.
    void addStation(const Pnt3f &at)
    {
        m_net.addOld(at, Pnt3f(1.0f, 0.0f, 0.0f), true);
    }
    // The great lamps, instead of start()'s one, each on its island (as
    // setIsles() numbers them); and the places to find. After start().
    struct Beacon
    {
        Pnt3f lamp;
        std::string name;
        int isle = 0;
        float full = 0.0f;  // 0 to 1
        float since = 0.0f; // seconds it has burnt
        bool lit() const
        {
            return full >= 1.0f;
        }
    };
    void setBeacons(std::vector<Beacon> beacons);
    const std::vector<Beacon> &beacons() const
    {
        return m_beacons;
    }
    int beaconsLit() const;
    bool allLit() const
    {
        return beaconsLit() == static_cast<int>(m_beacons.size());
    }
    struct Find
    {
        Pnt3f at;   // on the ground
        Pnt3f mark; // over it
        std::string name;
        int isle = 0;
        bool friendly = false; // someone there gets on
        float since = -1.0f;   // seconds since it was found; negative: not yet
    };
    void setFinds(std::vector<Find> finds);
    const std::vector<Find> &finds() const
    {
        return m_finds;
    }
    int found() const;
    // The one found since this was last asked; -1: none.
    int newFind();
    // The island the train came to for the first time since then; 0: none.
    int newIsle();
    bool visited(int isle) const
    {
        return isle >= 0 && isle < 32 && (m_visited >> isle & 1u) != 0;
    }
    int friends() const // who got on at the places found
    {
        return m_friends;
    }
    float sinceFriend() const // seconds since the last of them did
    {
        return m_sinceFriend;
    }
    int haltCart() const // the one who waited sits in: 1 is the first
    {
        return 1 + m_before;
    }
    // Which island lies where (0: the sea): the map to wake.
    void setIsles(const std::function<int(float x, float z)> &isle);
    const JourneyWake &map() const
    {
        return m_map;
    }

    // Rails still standing out there, broken off at both ends: points from the
    // first rail to the last, going by the right (0) or the left (1) between
    // the points `fork` and `join`. As many in each, and the same ones but for
    // that. Beside the left way, at its point `haltPoint`, someone waits at a
    // halt (0: nobody). After start().
    struct Old
    {
        std::vector<Pnt3f> ways[2];
        int fork = 0, join = 0;
    };
    void setOld(const Old &old, const Pnt3f &halt, int haltPoint);
    bool hasOld() const
    {
        return m_oldBegins >= 0;
    }
    int oldBegins() const // its first anchor
    {
        return m_oldBegins;
    }
    bool joined() const // to the rails the train came from
    {
        return m_joined;
    }
    void advance(float seconds);

    // The journey so far as text, and from there on again: after everything
    // above has been set. False when it is none of this map's. From before
    // there were anchors: all but its rails and the train (startsOver()).
    std::string save() const;
    bool load(const std::string &text);
    bool startsOver() const
    {
        return m_startsOver;
    }

    bool begun() const // it has started once
    {
        return m_begun;
    }
    // W; S: brakes, and once it stands, back
    void go();
    void brake();

    const RailNetwork &net() const
    {
        return m_net;
    }
    const RailRoute &route() const
    {
        return m_route;
    }
    // A or D (-1, 1) at the next fork: the leftmost or the rightmost way,
    // then one further to that side. The first time the train waits there
    // until it is told; after that it goes the way it was told last. False
    // when there is no fork ahead.
    bool turn(int side);
    // How far ahead the fork is while it is about to come, a few seconds
    // before it; negative: not now.
    float fork() const;
    // The other way round, where it stands; one that moves stops first, turns
    // and drives on. False while someone gets on.
    bool turnRound();

    // The one who waits at the halt. Its lantern wakes with a train near by;
    // when one stops there they get on, in a cart of their own.
    const Pnt3f &halt() const
    {
        return m_halt;
    }
    const Pnt3f &haltRails() const // (the rails beside it)
    {
        return m_haltRails;
    }
    bool hasHalt() const
    {
        return m_haltAnchor >= 0;
    }
    int haltAnchor() const
    {
        return m_haltAnchor;
    }
    float haltAwake() const // seconds; negative: asleep
    {
        return m_haltAwake;
    }
    static constexpr float kCartComes = 1.5f, kHops = 2.3f, kSits = 3.2f, kMet = 3.8f;
    float met() const // seconds the train has stood there; kMet: long gone on
    {
        return m_met;
    }
    bool meeting() const
    {
        return m_met > 0.0f && m_met < kMet;
    }
    bool aboard() const
    {
        return m_met >= kSits;
    }

    // Building: each can be undone and done again. (A train that waits where
    // the rails ended goes on by itself.) lay() gives the anchor at the far
    // end; the others say why not, or null: done.
    int lay(const RailNetwork::Plan &plan);
    int flag(const Pnt3f &at);
    const char *removeEdge(int edge);
    const char *removeAnchor(int anchor);
    const char *undo();
    const char *redo();
    // How many stretches of rails the player has laid, and how long they are.
    int pieces() const;
    float laidLength() const;
    // The anchor the train's rails end at; -1: they do not, as far as one
    // sees, or there is a fork first.
    int railsEnd() const;

    float distance() const // of the train's front, along its route
    {
        return m_route.front();
    }
    RailRoute::Place front() const
    {
        return m_route.place(m_route.front());
    }
    float speed() const // backwards: negative
    {
        return m_speed;
    }
    bool going() const
    {
        return m_drive != 0;
    }
    bool standing() const
    {
        return m_drive == 0 && m_speed == 0.0f;
    }
    float light() const // of the train, 0 to 1
    {
        return m_light;
    }
    // The great lamp in question: the one its light goes over to or has just
    // lit, else the nearest that is dark.
    const Beacon &beacon() const
    {
        return m_beacons[m_at];
    }
    float landmark() const // how full its lamp is, 0 to 1
    {
        return beacon().full;
    }
    bool pouring() const // light is going over this moment
    {
        return m_pouring;
    }
    bool lit() const
    {
        return beacon().lit();
    }
    float sinceLit() const // seconds; 0 before
    {
        return beacon().since;
    }
    float seconds() const // from the first W to the last lamp lit
    {
        return m_seconds;
    }
    const Pnt3f &lamp() const
    {
        return beacon().lamp;
    }
    // On the level, units a second: more with each great lamp that burns.
    float cruise() const
    {
        return kCruise + 3.5f * static_cast<float>(beaconsLit());
    }
    // The small lamps on the way: each wakes when the train's own light
    // reaches it, and a bright one reaches much further than a dim one.
    struct SeaLamp
    {
        Pnt3f at;
        float since = -1.0f; // seconds it has burnt; negative: dark
    };
    void setSeaLamps(const std::vector<Pnt3f> &places); // after start()
    const std::vector<SeaLamp> &seaLamps() const
    {
        return m_seaLamps;
    }
    int seaLampsLit() const;
    // How far the train's light reaches over the sea.
    float reach() const
    {
        return 26.0f + 74.0f * m_light;
    }
    // From the train to the tower, over the sea.
    float away() const;
    // The one thing to do next, for the line of help on the screen.
    enum class Step
    {
        Start,   // the train stands in its first station: W
        Broken,  // the old bridge is gone
        Go,      // it stands, and the rails go on: W
        Fork,    // A or D
        Meet,    // someone gets on: nothing asked
        Lay,     // the rails end
        Drive,   // on its way
        Faster,  // it gives too little: downhill
        Resting, // lit: nothing asked
    };
    Step step() const;

    // What is awake (the picture's grey, SeaPlan::Wake), and the hour.
    SeaPlan::Wake wake() const;
    float hour() const;

  private:
    void move(float dt);
    void meet(float dt);
    float slope() const;
    void changed(); // the rails
    void remember();
    const char *goBack(std::vector<RailNetwork::State> &from, std::vector<RailNetwork::State> &to);
    void wakeSeaLamps(float seconds);
    void askWhich(); // m_at
    void find(float seconds);
    void wakeMap();

    RailNetwork m_net;
    RailRoute m_route;
    std::vector<RailNetwork::State> m_undo, m_redo;
    Pnt3f m_from;
    std::vector<Beacon> m_beacons{Beacon()};
    size_t m_at = 0;
    std::vector<Find> m_finds;
    int m_newFind = -1, m_newIsle = 0, m_friends = 0;
    int m_before = 0; // of them, before the one at the halt
    float m_sinceFriend = 1.0e3f;
    unsigned int m_visited = 0;
    JourneyWake m_map;
    bool m_ranOut = false; // it stands where the rails ended
    std::vector<SeaLamp> m_seaLamps;
    float m_speed = 0.0f;
    int m_drive = 0;        // 1 on, -1 back, 0 brakes
    bool m_turning = false; // round, once it stands
    Pnt3f m_halt, m_haltRails;
    int m_haltAnchor = -1, m_oldBegins = -1;
    bool m_joined = false, m_startsOver = false;
    float m_haltAwake = -1.0f, m_met = 0.0f;
    bool m_goOn = false; // (W while someone gets on)
    float m_light = 0.0f, m_seconds = 0.0f, m_time = 0.0f;
    bool m_pouring = false, m_begun = false;
};
