/************************************************************************
     File:        PlayerController.h

     Comment:     Someone on foot among blocks (Light the Archipelago, ADR
                  0045): walking, running, jumping, swimming, and gliding
                  under a paraglider.

                  A block is 2.5 units, the player 4.2 high. Whatever is one
                  block higher or lower is walked up and down without a jump,
                  and the eye goes there smoothly (shown()), so stairs and
                  cobbles are as good as level. A jump reaches a block and a
                  bit, and a ledge a block over the feet is climbed from the
                  air. jump() in the air opens the paraglider or puts it away:
                  it goes where the player looks, sinks slowly, keeps the
                  speed it was opened with for a while, and is carried up in a
                  Thermal. In water one floats; nobody drowns, and no fall
                  hurts.

                  Rails are asked about by the column (World::rails), as they
                  are too thin to be found by points a block apart; and the
                  cars of a train are boxes that turn and move (setBoxes()):
                  one walks round them, is pushed aside by them, and stands on
                  their roofs and rides along.

                  For whoever draws it: how far it is into its stride, by the
                  way it has really gone (stridePhase()), and how much of a
                  run that is (poseSpeed()).

                  It knows the world only by what it asks of it (World), so
                  no window and no graphics here:
                  tests/PlayerControllerCheck.cpp.

*************************************************************************/
#pragma once

#include <functional>
#include <vector>

#include "Utilities/Pnt3f.H"

class PlayerController
{
  public:
    static constexpr float kBlock = 2.5f;
    static constexpr float kHeight = 4.2f, kHalfWidth = 0.7f, kEyes = 3.8f;
    static constexpr float kStep = kBlock + 0.1f; // as high as it goes without a jump
    // units a second
    static constexpr float kWalk = 14.0f, kRun = 24.0f, kSwim = 10.0f, kSwimFast = 15.0f;
    static constexpr float kGravity = 60.0f, kJump = 20.5f; // (3.5 units high)
    static constexpr float kFastestFall = 90.0f;
    // The paraglider's own speeds: diving, hands off, braking; how fast it
    // sinks then.
    static constexpr float kDive = 38.0f, kGlide = 27.0f, kSlowGlide = 16.0f;
    static constexpr float kDiveSinks = 8.0f, kSinks = 4.5f, kSlowSinks = 3.2f;
    static constexpr float kThrow = 26.0f; // upwards, off a moving train
    static constexpr float kSea = -1.0f;   // its surface
    static constexpr float kDry = -1.0e6f; // World::water: there is none
    static constexpr float kFloats = 3.0f; // the feet under the surface, at rest
    static constexpr float kStirs = 3.0f;  // the eyes no deeper, or the surface stays still

    struct World
    {
        // Is there something to stand on or to run into?
        std::function<bool(float x, float y, float z)> solid;
        // The top of the ground, for how high up one is. May be left out.
        std::function<float(float x, float z)> ground;
        // The surface of the water that (x, y, z) is in, or kDry. Left out:
        // the sea, everywhere below kSea.
        std::function<float(float x, float y, float z)> water;
        // The water is stirred there, 0 to 1: going in, swimming, coming out.
        // May be left out.
        std::function<void(float x, float z, float strength)> ripple;
        float reach = 1.0e6f; // how far from the middle one gets, x and z
        // Is there any of the tracks (RailNetwork::railBlocks()) at (x, z)
        // between those two heights? May be left out.
        std::function<bool(float x, float low, float high, float z)> rails;
    };
    // Air that rises: over hot springs, burners, a volcano. The strongest in
    // its middle third.
    struct Thermal
    {
        float x = 0.0f, z = 0.0f, radius = 0.0f;
        float top = 0.0f;      // it is gone there
        float strength = 0.0f; // how fast it rises
    };
    // Something solid that turns and moves: a car of the train. `side`, `up`
    // and `forward` are its own directions, each of length 1, and `half` how
    // far it reaches along them (x: to the side, y: up, z: forward).
    struct Box
    {
        Pnt3f at = Pnt3f(0.0f, 0.0f, 0.0f); // its middle
        Pnt3f side = Pnt3f(0.0f, 0.0f, 1.0f), up = Pnt3f(0.0f, 1.0f, 0.0f),
              forward = Pnt3f(1.0f, 0.0f, 0.0f);
        Pnt3f half = Pnt3f(1.0f, 1.0f, 1.0f);
        Pnt3f velocity = Pnt3f(0.0f, 0.0f, 0.0f);
    };
    // What is held down.
    struct Input
    {
        float ahead = 0.0f, aside = 0.0f; // -1 to 1; aside: to the right
        bool fast = false;
        bool rise = false;    // the jump key still down; in the water: up
        bool sink = false;    // in the water: down
        float heading = 0.0f; // where it looks: radians, 0 towards +x, on to +z
        float pitch = 0.0f;   // ... and how far up; a swimmer goes that way
    };
    enum class Mode
    {
        Ground,
        Air,
        Glide,
        Swim
    };
    enum class Did // jump()
    {
        Nothing,
        Jumped,
        Opened,
        Stowed
    };

    void setWorld(World world)
    {
        m_world = std::move(world);
    }
    void setThermals(std::vector<Thermal> thermals)
    {
        m_thermals = std::move(thermals);
    }
    // The cars, as they are now: to be told again whenever they have moved, in
    // the same order. Who stands on one goes along with it, and jumps off as
    // fast as it goes.
    void setBoxes(std::vector<Box> boxes);
    // The paraglider one has: how much faster it flies and slower it sinks than
    // the first, and whether it is made for warm air (else a thermal does not
    // carry it).
    void setGlider(float speed, float fall, bool thermals);
    // How much faster one swims, and off the ground at a jump, than at first.
    void setLimbs(float swims, float leaps);
    // The feet there, at rest: on what is just below, and out of what is in
    // the way there.
    void place(const Pnt3f &feet);
    // Off a train that goes `speed` along `forward`: up, and on as fast as it
    // went. The paraglider can be opened at once; with the jump key still held
    // down it opens by itself at the top.
    void eject(const Pnt3f &feet, const Pnt3f &forward, float speed);
    // Under the open paraglider there, the way it looks: where someone left off.
    void glideFrom(const Pnt3f &feet, float heading);
    // Everything as new.
    void reset();

    void advance(float seconds, const Input &input);
    // The jump key goes down.
    Did jump();

    Mode mode() const
    {
        return m_mode;
    }
    // Under water, where it neither rises nor sinks by itself; else a swimmer
    // floats, eyes over the surface.
    bool diving() const
    {
        return m_mode == Mode::Swim && m_dives;
    }
    // How far the feet are under the surface of the water they are in; 0: none.
    float depth() const;
    bool gliding() const
    {
        return m_mode == Mode::Glide;
    }
    const Pnt3f &feet() const
    {
        return m_at;
    }
    // The feet as they are seen: smoothly up and down steps.
    Pnt3f shown() const
    {
        return Pnt3f(m_at.x, m_at.y - m_lag, m_at.z);
    }
    Pnt3f eye() const
    {
        return Pnt3f(m_at.x, m_at.y - m_lag + kEyes, m_at.z);
    }
    const Pnt3f &velocity() const
    {
        return m_velocity;
    }
    float speed() const; // over the ground
    // Over the ground or the water below.
    float altitude() const;
    // How fast the air there lifts the paraglider.
    float updraft(const Pnt3f &at) const;
    float opened() const // the paraglider, 0 to 1
    {
        return m_opened;
    }
    float lean() const // into its turn, -1 to 1 (right)
    {
        return m_lean;
    }
    // How far into its stride it is, 0 to 2 pi: a step with the right foot and
    // one with the left. It goes on with the way over the ground, so the feet
    // do not slide, and stays as it is when that ends. Swimming it is the
    // kicks, which go on slowly at rest.
    float stridePhase() const
    {
        return m_stride;
    }
    // How much of a stride: 0 standing, about 0.6 at a walk, 1 at a run.
    float poseSpeed() const
    {
        return m_pace;
    }
    // Would a body fit there?
    bool fits(const Pnt3f &feet) const;

  private:
    void tick(float dt, const Input &input);
    void walk(float dt, const Input &input, float depth);
    void fall(float dt, const Input &input);
    void glide(float dt, const Input &input);
    void swim(float dt, const Input &input, float surface);
    bool nearSurface() const; // its eyes over the water, or nearly
    void across(float dx, float dz, bool wants);
    bool climb(const Pnt3f &to, float most);
    void upDown(float dy);
    bool standsOn(float below) const;
    // How far it can go down from here, no further than `most`.
    float drop(float most) const;
    float waterAt(const Pnt3f &at) const;
    void stir(float strength);
    void land();
    void getOut();
    void pushedOut();
    // The box a body there is in, or -1.
    int boxAt(const Pnt3f &feet) const;
    int boxBelow() const; // the one it stands on
    void strides(const Pnt3f &from, float dt);

    World m_world;
    std::vector<Thermal> m_thermals;
    std::vector<Box> m_boxes;
    struct Glider
    {
        float speed = 1.0f, fall = 1.0f;
        bool thermals = true;
    };
    Glider m_glider;
    float m_swims = 1.0f, m_leaps = 1.0f;
    Pnt3f m_at = Pnt3f(0.0f, 0.0f, 0.0f), m_velocity = Pnt3f(0.0f, 0.0f, 0.0f);
    Mode m_mode = Mode::Air;
    float m_lag = 0.0f;     // how far the feet are above where they are seen
    float m_late = 0.0f;    // seconds in which one who just walked off may jump
    float m_soon = 0.0f;    // ... for which a jump just before landing is kept
    float m_dry = 0.0f;     // ... after a leap out of the water
    float m_stirred = 0.0f; // ... since the water was
    float m_opened = 0.0f, m_lean = 0.0f;
    float m_stride = 0.0f, m_pace = 0.0f;
    bool m_thrown = false; // off a train, the paraglider not opened yet
    bool m_dives = false;  // swimming: under water, not at the surface
};
