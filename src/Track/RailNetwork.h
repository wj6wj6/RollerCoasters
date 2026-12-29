/************************************************************************
     File:        RailNetwork.h

     Comment:     Light the Archipelago's rails (ADR 0045): places the player
                  sets (anchors) and the rails between any two of them
                  (edges), with up to four ways from each: a line, a fork, a
                  loop, or a way back into the old rails.

                  All rails at an anchor share its direction and leave it to
                  one side or the other, as at a railway's points: a train
                  that comes in on one side goes out on the other, and there
                  is no kink. From one place to the next the way is a bend,
                  straight on, and another bend if the far end has a direction
                  of its own already; its heights go up and down gently, over
                  the land where they can and through it where not.

                  Rails are shared pieces of curve that never change once they
                  are laid (Rails), and an edge is a stretch of one. A new fork
                  in the middle of an edge therefore moves no rail, and whoever
                  draws them only has to look at which are new and which gone.

                  What is laid is solid (Bed, railSurfaceAt(), railBlocks()):
                  its section is the one TrackMesh draws, and a grid of the
                  rails finds it at once wherever it is asked for.

                  No window and no graphics here: tests/RailNetworkCheck.cpp.

*************************************************************************/
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Utilities/Pnt3f.H"

class RailNetwork
{
  public:
    // What the rails are laid over.
    struct Land
    {
        std::function<float(float x, float z)> ground; // the sea bed too
        // a building, not for rails to go through
        std::function<bool(float x, float y, float z)> builtUp;
    };
    static constexpr float kReach = 240.0f;    // between two anchors
    static constexpr float kFurthest = 960.0f; // laid at once, with anchors on the way
    static constexpr float kShortest = 24.0f;
    static constexpr float kTightest = 24.0f; // a bend's radius
    static constexpr float kSlope = 0.42f;    // steeper than this is a steep one
    static constexpr float kSteepest = 0.82f;
    static constexpr float kSea = 7.0f; // how high rails run over the sea
    static constexpr float kOverLand = 3.0f;
    static constexpr int kMostWays = 4;
    // The edge of the map: nothing is laid past it.
    static constexpr float kWest = -3150.0f, kEast = 3150.0f, kNorth = -3150.0f, kSouth = 3150.0f;

    // A track across: how far from its middle, and how high over the line the
    // rails are laid along. The rails lie on sleepers, these in ballast, and it
    // on a deck of timber that carries it over a valley.
    struct Bed
    {
        static constexpr float kGauge = 1.6f; // from the middle to a rail's
        static constexpr float kRailTop = 0.70f;
        static constexpr float kRailHalf = 0.36f; // to the foot: what one steps on
        static constexpr float kSleeperTop = 0.10f, kSleeperHalf = 2.45f;
        static constexpr float kBallastTop = -0.22f, kBallastTopHalf = 2.35f;
        static constexpr float kBallastFoot = -1.30f, kBallastFootHalf = 3.0f;
        static constexpr float kDeckBottom = -1.62f, kDeckHalf = 3.1f;
        // How high it is `aside` from the middle; kNoRails past the deck.
        static float top(float aside);
    };
    static constexpr float kNoRails = -1.0e6f;

    struct Place
    {
        Pnt3f at, forward;
    };
    // A curve once laid: a B-spline of control points about ten units apart,
    // from the second to the last but one; `u` counts them.
    struct Rails
    {
        struct Sample
        {
            float u = 0.0f, distance = 0.0f;
            Pnt3f at;
        };
        int id = 0;
        // Where it was cut from: what was at `u` here is at u + shift there.
        int source = 0;
        float shift = 0.0f;
        bool old = false; // always there: not the player's to take away
        std::vector<Pnt3f> points;
        std::vector<Sample> samples;
        float low[2] = {}, high[2] = {}; // the box round it, x and z

        float last() const
        {
            return static_cast<float>(points.size()) - 2.0f;
        }
        Pnt3f position(float u) const;
        Pnt3f tangent(float u) const;
        float distanceAt(float u) const;
        float parameterAt(float distance) const;
        // A point every unit or so (x, y, z): what the land must make way for
        // and the trestles stand under.
        std::vector<float> path() const;
    };
    struct Anchor
    {
        int id = 0;
        Pnt3f at;
        Pnt3f way;         // along its rails; which of the two ways is no matter
        bool free = false; // no rails yet, so any direction
        bool old = false;
        bool flag = false; // set by itself: it stays without rails
    };
    // Rails from anchor `a` to anchor `b`, leaving each along its way (1) or
    // against it (-1).
    struct Edge
    {
        int id = 0;
        std::shared_ptr<const Rails> rails;
        float from = 0.0f, to = 0.0f; // u in them
        int a = 0, b = 0;
        float sideA = 1.0f, sideB = 1.0f;

        float length() const
        {
            return rails->distanceAt(to) - rails->distanceAt(from);
        }
        Place along(float distance) const; // from a towards b
    };
    // One end of an edge, at an anchor.
    struct Port
    {
        int edge = 0;
        bool atB = false;
        float side = 1.0f;
    };
    // A place on the rails to build from or to: an anchor, or else a place in
    // the middle of an edge, which becomes one (a fork) once it is used.
    struct Spot
    {
        int anchor = -1;
        int source = -1;
        float u = 0.0f; // in the source
        bool none() const
        {
            return anchor < 0 && source < 0;
        }
        bool operator==(const Spot &o) const
        {
            return anchor == o.anchor && source == o.source && u == o.u;
        }
    };

    void start(Land land);
    // The rails there from the first: an anchor; a gentle curve through
    // `points`, whose first and last only say which way it goes there.
    int addOld(const Pnt3f &at, const Pnt3f &way, bool free = false);
    int addOld(int a, int b, const std::vector<Pnt3f> &points);
    // The anchor on the old rails there, at one of their control points: made
    // there if it is in the middle of an edge (-1: no such place).
    int anchorOnOld(const Pnt3f &at);
    // The first anchor: what has rails to it is part of the net (connected()).
    void setMain(int anchor)
    {
        m_main = anchor;
    }
    int main() const
    {
        return m_main;
    }

    const std::vector<Anchor> &anchors() const
    {
        return m_anchors;
    }
    const std::vector<Edge> &edges() const
    {
        return m_edges;
    }
    const Anchor *anchor(int id) const;
    const Edge *edge(int id) const;
    // The edge a place of a curve is on now, whatever it has been cut into.
    const Edge *edgeAt(int source, float u) const;
    std::vector<Port> ports(int anchor) const;
    std::vector<std::shared_ptr<const Rails>> rails() const;
    // Goes up with every change.
    int version() const
    {
        return m_version;
    }
    // The top of the track at (x, z): ballast, sleeper or rail. The highest
    // there no more than a step over `y`, as rails may cross over others;
    // kNoRails where there is none. These three look only at the rails close
    // by, however many there are.
    float railSurfaceAt(float x, float y, float z) const;
    // Is that point in a track?
    bool railSolidAt(float x, float y, float z) const;
    // Is any of a track between those two heights there?
    // (PlayerController::World::rails)
    bool railBlocks(float x, float low, float high, float z) const;
    // Is there a way over rails from the first anchor, for each of anchors()?
    std::vector<bool> connected() const;

    // The spot at `distance` along an edge: its anchor when that is near.
    Spot spotOn(const Edge &edge, float distance) const;
    bool there(const Spot &spot) const;
    Place at(const Spot &spot) const;

    // How high rails lie there by themselves: over the sea or the ground.
    float rest(float x, float z) const;

    // Rails not laid yet, from a spot to another or to a new anchor at `at`
    // (where the rails go, so already over the ground).
    struct Plan
    {
        Spot from, to;
        Pnt3f at;
        std::vector<Pnt3f> points; // the control points, those past both ends too
        std::vector<Pnt3f> middle; // the way it goes, for the picture
        float length = 0.0f, steepest = 0.0f;
        int spans = 1;             // anchors on the way: one less
        const char *why = nullptr; // why it cannot be laid (null: it can)
        Pnt3f trouble;             // and where
        bool ok() const
        {
            return !why && !points.empty();
        }
        bool steep() const
        {
            return steepest > kSlope;
        }
    };
    Plan plan(const Spot &from, const Spot &to) const;
    Plan plan(const Spot &from, const Pnt3f &at) const;
    // For one who only says about where to: `raise` over the ground there, or
    // as high as the slope lets it; when it cannot go there the nearest way
    // beside it, and rather one that can be laid on from than one that ends in
    // front of a wall.
    Plan planAbout(const Spot &from, const Pnt3f &to, float raise = 0.0f) const;

    // Lays it. The anchor at its far end.
    int add(const Plan &plan);
    // One by itself, to be joined later.
    int addFlag(const Pnt3f &at); // -1: a building, or the edge of the map
    // Takes rails, or all the player's at an anchor and the anchor, away.
    // Why not, or null: done.
    const char *removeEdge(int id);
    const char *removeAnchor(int id);

    // What there is, to go back to (undo).
    struct State
    {
        std::vector<Anchor> anchors;
        std::vector<Edge> edges;
        bool covers(int source, float from, float to) const;
    };
    State state() const
    {
        return {m_anchors, m_edges};
    }
    void restore(const State &state);

    // As text, a word and its numbers on each line; false when it makes no
    // sense, and then nothing has changed.
    std::string save() const;
    bool load(const std::string &text);

  private:
    struct End
    {
        Pnt3f at, way;
        bool known = false; // has a direction
        bool sides[2] = {}; // may be left along its way, against it
    };
    // On the ground: x and z only, a point every five units.
    struct Way
    {
        std::vector<Pnt3f> points;
        float cost = 1.0e9f;
        float side[2] = {1.0f, 1.0f};
    };
    End endAt(const Spot &spot) const;
    static Way between(const End &from, const End &to);
    Plan plan(const End &from, const End &to, Plan plan) const;
    void heights(std::vector<Pnt3f> &points, const Pnt3f &a, const Pnt3f &b, float slopeA,
                 float slopeB, const std::vector<float> &over) const;
    // The rails there nearest in height to y; false when there are none.
    bool railsAt(const Pnt3f &p, const Plan &plan, const Pnt3f &a, const Pnt3f &b, float radius,
                 Pnt3f &at, Pnt3f &on) const;
    const char *outside(const Pnt3f &p, const Pnt3f &before, float inside) const;
    bool leadsOn(const Plan &plan) const;
    int anchorFor(const Spot &spot);
    int newAnchor(const Pnt3f &at, const Pnt3f &way);
    void newEdge(std::shared_ptr<const Rails> rails, float from, float to, int a, int b);
    std::shared_ptr<const Rails> makeRails(std::vector<Pnt3f> points, bool old);
    static void measure(Rails &rails);
    Anchor *find(int id);
    void tidy(); // after something went

    // Where the rails are, as short straight pieces in squares of the map.
    struct Grid;
    const Grid &grid() const;
    // Calls hit(bottom, top) for each track at (x, z), until it returns true.
    template <class Hit> void tracksAt(float x, float z, Hit hit) const;

    Land m_land;
    std::vector<Anchor> m_anchors;
    std::vector<Edge> m_edges;
    int m_main = -1;
    int m_next = 1; // for all ids
    int m_version = 0;
    // (made when it is first asked for after a change; a copy shares it)
    mutable std::shared_ptr<const Grid> m_grid;
    mutable int m_gridVersion = -1;
};
