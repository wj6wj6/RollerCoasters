/************************************************************************
     File:        DroneBuilder.h

     Comment:     The engineering drone of Light the Archipelago (ADR 0045):
                  who builds on foot sends it up to see from above where rails
                  go. It flies freely, but only as far as the signal reaches:
                  in a circle round whoever sent it and in one round every
                  anchor the train can get to. So each new piece of line takes
                  it further, and nobody builds where they have not been.

                  Towards the edge it slows down softly and stops; nothing ever
                  puts it somewhere else at once. outline() is where that edge
                  runs, for the picture.

                  With it what goes with building that way: how steep rails are
                  in green, amber and red; how much has been laid and come back
                  (RailLedger: all of it does); and the train that comes when it
                  is called (TrainCall).

                  No window and no graphics here: tests/DroneBuilderCheck.cpp.

*************************************************************************/
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "JourneyGame.h"
#include "RailNetwork.h"
#include "Utilities/Pnt3f.H"

class DroneBuilder
{
  public:
    static constexpr float kRadius = 160.0f, kWidest = 280.0f; // of the signal
    static constexpr int kUpgrades = 4;                        // from one to the other
    static constexpr float kSoft = 26.0f; // from its edge, where the drone gets slower
    static constexpr float kSpeed = 62.0f, kFaster = 2.2f; // units a second
    static constexpr float kLow = 2.0f;                    // over the ground at least

    //************************************************************************
    // The signal: circles over the ground, each as high as it is wide.
    //========================================================================
    struct Circle
    {
        Pnt3f at;
        float radius = 0.0f;
    };
    static float radiusAfter(int upgrades); // 0 to kUpgrades
    void setUpgrades(int upgrades)
    {
        m_radius = radiusAfter(upgrades);
    }
    // As far as whoever sends it has the signal for (Expedition::Abilities):
    // kept between kRadius and kWidest.
    void setRadius(float radius, float widest = kWidest);
    float radius() const
    {
        return m_radius;
    }
    // Who sent it is there.
    void setBody(const Pnt3f &at)
    {
        m_body = at;
    }
    // The anchors the train can get to; does nothing while the net is the same.
    void survey(const RailNetwork &net);
    // One round the body first, then one round each of those.
    size_t circles() const
    {
        return 1 + m_anchors.size();
    }
    Circle circle(size_t which) const;
    // How far inside the signal's edge a place is; negative: outside.
    float margin(float x, float z) const;
    bool reaches(const Pnt3f &at) const
    {
        return margin(at.x, at.z) >= 0.0f;
    }

    //************************************************************************
    // Flying
    //========================================================================
    struct Input
    {
        float ahead = 0.0f, aside = 0.0f, up = 0.0f; // -1 to 1
        bool fast = false;
        float heading = 0.0f; // radians, 0 towards +x, on to +z
    };
    void launch(const Pnt3f &from);
    void recall()
    {
        m_out = false;
    }
    bool out() const
    {
        return m_out;
    }
    // `ground`: how high it is there. May be empty.
    void advance(float seconds, const Input &input,
                 const std::function<float(float x, float z)> &ground = {});
    const Pnt3f &at() const
    {
        return m_at;
    }
    const Pnt3f &velocity() const
    {
        return m_velocity;
    }
    // For the picture: 0 well inside, 1 at the edge.
    float atEdge() const;
    // The edge of all circles together, as far as it is `within` units of a
    // place: short pieces, at height 0.
    struct Stroke
    {
        Pnt3f a, b;
    };
    std::vector<Stroke> outline(const Pnt3f &round, float within) const;

    //************************************************************************
    // Rails
    //========================================================================
    enum class Grade
    {
        Green, // the train takes it easily
        Amber, // slow up there
        Red    // it cannot be laid
    };
    static Grade gradeOf(float slope);
    static Grade gradeOf(const RailNetwork::Plan &plan);
    // Of each stretch between two points of plan.middle.
    static std::vector<Grade> grades(const RailNetwork::Plan &plan);
    // Why the drone cannot lay this, and where; or null: it can. Rails go only
    // where the signal reaches, all the way.
    const char *refuses(const RailNetwork::Plan &plan, Pnt3f *where = nullptr) const;

  private:
    size_t nearest(float x, float z) const; // the circle one is deepest in
    float ceiling(float x, float z) const;
    void tick(float dt, const Input &input, const std::function<float(float, float)> &ground);

    float m_radius = kRadius;
    Pnt3f m_body = Pnt3f(0.0f, 0.0f, 0.0f);
    std::vector<Pnt3f> m_anchors;
    int m_surveyed = -1;
    bool m_out = false;
    Pnt3f m_at = Pnt3f(0.0f, 0.0f, 0.0f), m_velocity = Pnt3f(0.0f, 0.0f, 0.0f);
};

// How many units of rails were laid and came back. It goes along with
// JourneyGame's own undo and redo: tell it after each what is laid now
// (JourneyGame::laidLength()). What is taken away comes back whole, so
// spent() - returned() is always what stands.
class RailLedger
{
  public:
    void start(float laid);   // nothing done yet, that much there
    void changed(float laid); // laid or taken away: what was undone is gone
    void undone(float laid);  // one step back
    void redone(float laid);  // ... and forward
    float spent() const       // on all that was ever laid
    {
        return m_spent;
    }
    float returned() const
    {
        return m_returned;
    }
    float standing() const
    {
        return m_laid;
    }
    int undoable() const
    {
        return m_done;
    }
    int redoable() const
    {
        return m_undone;
    }

  private:
    void book(float laid);

    float m_laid = 0.0f, m_spent = 0.0f, m_returned = 0.0f;
    int m_done = 0, m_undone = 0;
};

// The train, called by someone on foot: put on other rails
// (JourneyGame::place()), from where it rolls in to an anchor.
class TrainCall
{
  public:
    // A place on rails the train can get to.
    struct Stop
    {
        int edge = -1;
        float distance = 0.0f; // from its a
        float away = 0.0f;     // from who asked
        RailNetwork::Place place;
        bool none() const
        {
            return edge < 0;
        }
    };
    // (`reached` false: on any rails, whether a train could get there or not)
    // `may`: the only places where it may be put (JourneyGame::trainReach()); empty: any.
    using May = std::function<bool(int edge, float distance)>;
    static Stop nearestRails(const RailNetwork &net, const Pnt3f &at, float within,
                             bool reached = true, const May &may = {});
    // The nearest anchor with such rails; -1: none.
    static int nearestAnchor(const RailNetwork &net, const Pnt3f &at, const May &may = {});
    // The train stands there with its front, looking about the way of `faces`.
    static bool put(JourneyGame &game, const Stop &stop, const Pnt3f &faces);

    // From a little way before the anchor it comes and stops there. False: no
    // rails there.
    bool start(JourneyGame &game, int anchor);
    // After each JourneyGame::advance(). True once: it has arrived.
    bool advance(JourneyGame &game, float seconds);
    bool coming() const
    {
        return m_anchor >= 0;
    }
    void stop()
    {
        m_anchor = -1;
    }

  private:
    int m_anchor = -1;
    float m_seconds = 0.0f;
};
