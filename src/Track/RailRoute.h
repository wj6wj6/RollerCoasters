/************************************************************************
     File:        RailRoute.h

     Comment:     The way a train goes over a RailNetwork: the edges it is on,
                  a little of those behind it, and those ahead as far as it is
                  clear where it will go. Everything along it is measured from
                  the route's own beginning, which moves on with the train.

                  At an anchor with several ways on (a fork) it takes the one
                  it was told, and remembers it for the next time it comes by;
                  where it has not been told, the straightest. Where the rails
                  end it ends as well.

                  It is also a track (CTrack) that the train is drawn on.

*************************************************************************/
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "RailNetwork.h"
#include "Track.H"

class RailRoute
{
  public:
    static constexpr float kAhead = 520.0f, kBehind = 110.0f;

    // On `edge`, `distance` from its first anchor (`on`: going from it, else
    // towards it), a train `train` long.
    void start(const RailNetwork &net, int edge, bool on, float distance, float train);
    // What somebody on foot has set beside the rails (HandWorks). No way leads
    // over the rails between two anchors that are `shut`; and into a siding only
    // one: backwards, at an anchor where its points are thrown to it.
    struct Points
    {
        int shut[2] = {-1, -1};
        struct Siding
        {
            int ends[2] = {-1, -1};   // anchors on the line
            std::vector<int> sources; // Rails::source of its rails
            bool thrown = false;
        };
        std::vector<Siding> sidings;
    };
    // Before start(), and again whenever it is another.
    void setPoints(const Points &points);
    // The train has gone on, or the net is another: the route round it again.
    void follow(const RailNetwork &net);

    float front() const // of the train
    {
        return m_front;
    }
    void setFront(float distance)
    {
        m_front = distance;
    }
    // The train is longer or shorter than it was: what counts as under it.
    void setTrain(float train)
    {
        m_train = train;
    }
    float length() const
    {
        return m_samples.empty() ? 0.0f : m_samples.back().distance;
    }
    struct Place
    {
        Pnt3f at, forward;
        float u = 0.0f; // in track()
    };
    Place place(float distance) const;
    const CTrack &track() const
    {
        return m_track;
    }
    // Goes up when that is another.
    int laid() const
    {
        return m_laid;
    }

    // The next fork ahead of the train: its ways from left to right.
    struct Fork
    {
        int anchor = -1;
        float at = 0.0f; // along the route
        std::vector<RailNetwork::Port> ways;
        int chosen = 0;
        bool there() const
        {
            return anchor >= 0;
        }
    };
    const Fork &fork() const
    {
        return m_fork;
    }
    // One of its ways.
    bool choose(const RailNetwork &net, int way);
    // What it was told, as text (a line for each fork).
    std::string told() const;
    void tell(const std::string &line);
    // The anchor it ends at.
    int end() const
    {
        return m_end;
    }
    // Is there more of it than is in it by now?
    bool goesOn() const
    {
        return m_more;
    }
    // Where on it an anchor is, not further back than `from`; negative: it is
    // not.
    float find(int anchor, float from) const;
    // Where between those two it comes by a place on its rails, no further than
    // `off` from it; negative: nowhere.
    float nearest(const Pnt3f &at, float from, float to, float off = 1.5f) const;
    // Is any of these rails under the train?
    bool under(int source, float from, float to) const;
    bool standsOn(const RailNetwork::State &state) const;
    // Round, where it stands: its rear goes first.
    void turnRound(const RailNetwork &net);

    // The place of the train's front, and which way it goes, for keeping.
    void where(int &source, float &u, bool &on) const;

  private:
    struct Leg
    {
        RailNetwork::Edge edge;
        bool on = true;     // from a to b
        size_t steps = 1;   // points of the track it has
        float first = 0.0f; // the u of its first
        float starts = 0.0f, ends = 0.0f;

        int before() const
        {
            return on ? edge.a : edge.b;
        }
        int after() const
        {
            return on ? edge.b : edge.a;
        }
    };
    struct Sample
    {
        float u = 0.0f, distance = 0.0f;
    };
    // A place of a curve, wherever it has been cut into edges.
    struct Mark
    {
        int source = 0;
        float u = 0.0f;
    };
    // The ways on from a leg's end (or, `back`, from its beginning).
    // `came`: as for lay(), when it is back.
    std::vector<RailNetwork::Port> ways(const RailNetwork &net, const Leg &leg,
                                        const std::vector<int> *came) const;
    // The route again from its leg with the front, `gone` along that; `came`:
    // the sources of the curves behind it, the nearest first.
    void lay(const RailNetwork &net, Leg leg, float gone, const std::vector<int> &came);
    // Which of them it takes: what it was told the last time, else the
    // straightest.
    int wayAt(const RailNetwork &net, const Leg &leg,
              const std::vector<RailNetwork::Port> &ways) const;
    void build();
    size_t legAt(float distance) const;
    float along(const Leg &leg, float distance) const; // that leg, as it is ridden
    float distanceAt(float u) const;
    float parameterAt(float distance) const;
    // The stretches of the curves under the train.
    struct Stretch
    {
        int source;
        float from, to;
    };
    std::vector<Stretch> covered() const;

    std::vector<Leg> m_legs;
    std::map<std::pair<int, bool>, Mark> m_told; // by the fork and its side
    Points m_points;
    CTrack m_track;
    std::vector<Sample> m_samples;
    Fork m_fork;
    size_t m_forkLeg = 0;  // the one that ends there
    size_t m_frontLeg = 0; // the one the train's front was on when it was laid
    int m_end = -1, m_version = -1, m_laid = 0;
    bool m_more = false, m_moreBehind = false; // than is in it
    float m_front = 0.0f, m_train = 0.0f;
};
