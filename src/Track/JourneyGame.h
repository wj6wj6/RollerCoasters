/************************************************************************
     File:        JourneyGame.h

     Comment:     Light the Archipelago, the first journey, without a
                  window: the train on the player's own line (JourneyLine),
                  what it carries and what that wakes. Started, the train
                  goes by itself; the slopes make it fast or slow. How fast
                  it goes is how bright the small light on it burns, and
                  near the old lighthouse the light goes over into its lamp,
                  which keeps what it got. Nothing here can be lost.

                  JourneyPlay (src/App) has its keys, cameras and picture.

*************************************************************************/
#pragma once

#include "JourneyLine.h"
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

    // `lamp`: the middle of the lighthouse's lamp room.
    void start(const JourneyLine::Land &land, const Pnt3f &from, float heading, float length,
               std::vector<JourneyLine::Station> stations, const Pnt3f &lamp);
    // The old line, and its halt beside the left way, near its point
    // `haltPoint`, where someone waits (after start()).
    void setOld(JourneyLine::Old old, const Pnt3f &halt, int haltPoint);
    void advance(float seconds);

    // W; S: brakes, and once it stands, back
    void go();
    void brake();

    const JourneyLine &line() const
    {
        return m_line;
    }
    JourneyLine::Plan plan(JourneyLine::Part part, const Pnt3f &target) const
    {
        return m_line.plan(part, target);
    }
    // Which way at the fork: 0 right, 1 left. False when the train is on it.
    // The first time the train waits there until it is told; after that it
    // goes the way it was told last.
    bool choose(int way);
    bool chosen() const
    {
        return m_chosen;
    }
    // How far ahead the fork is while it can still be asked for, a few
    // seconds before it and until the train is there; negative: not now.
    float fork() const;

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
        return m_haltPoint > 0;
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

    void lay(const JourneyLine::Plan &plan);
    // Why the last piece cannot be taken away; null: it can.
    const char *keeps() const;
    void takeAway();

    float distance() const // of the train's front, along the line
    {
        return m_distance;
    }
    JourneyLine::Place front() const
    {
        return m_line.place(m_distance);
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
    float landmark() const // how full the lighthouse's lamp is, 0 to 1
    {
        return m_landmark;
    }
    bool pouring() const // light is going over this moment
    {
        return m_pouring;
    }
    bool lit() const
    {
        return m_landmark >= 1.0f;
    }
    float sinceLit() const // seconds; 0 before
    {
        return m_sinceLit;
    }
    float seconds() const // from the first W to the lighthouse lit
    {
        return m_seconds;
    }
    const Pnt3f &lamp() const
    {
        return m_lamp;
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
    // Does the line come near enough for the light to go over?
    bool reaches() const
    {
        return m_reaches;
    }

    // The one thing to do next, for the line of help on the screen.
    enum class Step
    {
        Start,   // the train stands in its first station: W
        Broken,  // the old bridge is gone: B
        Bridge,  // laying: left click at the old rails
        Go,      // it stands, and the line goes on: W
        Fork,    // A or D
        Meet,    // someone gets on: nothing asked
        Lay,     // the rails end: B
        Point,   // laying: left click
        Hill,    // laying, nearly there: a Hill
        Ride,    // the line gets there: back to the train
        Drive,   // on its way
        Faster,  // been there too slowly: a Hill
        Resting, // lit: nothing asked
    };
    Step step(bool laying) const;

    // What is awake (the picture's grey, SeaPlan::Wake), and the hour.
    SeaPlan::Wake wake() const;
    float hour() const;

  private:
    void move(float dt);
    void meet(float dt);
    float slope() const;
    void findReach();
    void wakeSeaLamps(float seconds);

    JourneyLine m_line;
    Pnt3f m_from, m_lamp;
    std::vector<SeaLamp> m_seaLamps;
    float m_distance = kTrain, m_speed = 0.0f;
    int m_drive = 0; // 1 on, -1 back, 0 brakes
    Pnt3f m_halt, m_haltRails;
    int m_haltPoint = 0;
    float m_haltAwake = -1.0f, m_met = 0.0f;
    bool m_chosen = false, m_goOn = false; // (W while someone gets on)
    float m_light = 0.0f, m_landmark = 0.0f;
    float m_sinceLit = 0.0f, m_seconds = 0.0f, m_time = 0.0f;
    bool m_pouring = false, m_reaches = false, m_begun = false;
};
