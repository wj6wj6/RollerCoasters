/************************************************************************
     File:        CoasterLine.h

     Comment:     A coaster put together from parts, for My Theme Park: a
                  closed way over the ground is cut into stretches of one
                  length; the first is the station, the next three the lift
                  hill, and each of the others can hold a part (a hill, a
                  loop, a corkscrew...). The train runs on what height the
                  lift gives it: each part needs so much of it, friction takes
                  some, a launch gives some back. So the order counts, and
                  where a part cannot be passed it cannot be built.

                  Unlike the program's own track it knows which way is up for
                  the train, upside down in a loop as well.

                  No OpenGL and no window (tests/ParkGameCheck.cpp).

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "Utilities/Pnt3f.H"

class CoasterLine
{
  public:
    enum class Part
    {
        None,
        Hill,
        Hops,
        Splash,
        Loop,
        Helix,
        Screw,
        Launch,
        BigLoop,
        DoubleScrew,
        Count
    };
    static constexpr int kParts = static_cast<int>(Part::Count);
    struct Kind
    {
        const char *name;
        float needs;  // height the train must still have in it
        float thrill; // to the ride's excitement
        int over;     // how often the riders are upside down
    };
    static const Kind &kind(Part part);

    static constexpr int kPlots = 3, kLifts = 4;
    static constexpr int kFirst = 4;         // the first stretch for a part
    static constexpr float kStretch = 38.0f; // units over the ground
    static constexpr float kStop = 31.0f;    // where the train's front stands in the station
    static int stretches(int plot);
    static float liftHeight(int lift);

    struct Place
    {
        Pnt3f at, forward, side, up; // side is to the rider's left
        float speed = 0.0f;
        int stretch = 0;
    };
    struct Facts
    {
        float length = 0.0f, seconds = 0.0f; // once round
        float topSpeed = 0.0f, high = 0.0f;
        float floating = 0.0f; // seconds nearly without weight
        int over = 0;          // times upside down
        int kinds = 0;         // different parts
        int inARow = 0;        // different parts one after the other, at most
        float thrill = 0.0f;   // of all parts and the lift
    };

    // `parts`: one for each stretch from kFirst on; missing ones are None.
    // `judge`: only whether it runs and how it thrills, much sooner.
    void build(int plot, int lift, const std::vector<Part> &parts, bool judge = false);
    // Does the train get round? If not: at which stretch it is too slow, and
    // how much height it has there.
    bool runs() const
    {
        return m_stuck < 0;
    }
    int stuck() const
    {
        return m_stuck;
    }
    float stuckWith() const
    {
        return m_stuckWith;
    }
    const Facts &facts() const
    {
        return m_facts;
    }
    // The height left in the train where a stretch begins.
    float energy(int stretch) const;

    bool empty() const
    {
        return m_places.empty();
    }
    float length() const
    {
        return m_facts.length;
    }
    float wrapped(float distance) const;
    // `distance` may be anything: it goes round. 0 is where the station's
    // stretch begins.
    Place place(float distance) const;
    // Where a stretch begins, along the line.
    float begins(int stretch) const;
    // The middle of a stretch on the ground.
    Pnt3f middle(int stretch) const;
    // Which stretch from kFirst on is nearest to a place on the ground, or
    // -1 when none is within `most`.
    int nearest(const Pnt3f &ground, float most) const;

  private:
    struct Spot // before it is measured: where, and which way up is wanted
    {
        Pnt3f at, hint;
        float bend = 0.0f; // of the way over the ground, to the left
        bool upright = true;
        int stretch = 0;
    };
    struct Ground // the way over the ground
    {
        Pnt3f at, forward, left;
        float bend = 0.0f;
    };
    void layGround(int plot);
    Ground ground(float along) const;
    void shape(int stretch, Part part, int lift, float height, std::vector<Spot> &out) const;
    void run(int lift, const std::vector<Part> &parts);
    void measure();
    void thrills(const std::vector<Part> &parts, int lift);

    std::vector<Ground> m_ground; // a unit apart
    int m_plot = -1;
    std::vector<Place> m_places; // about a unit apart
    std::vector<float> m_begins, m_energy;
    Facts m_facts;
    int m_stuck = -1;
    float m_stuckWith = 0.0f;
};
