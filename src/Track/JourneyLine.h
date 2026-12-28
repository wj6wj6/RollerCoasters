/************************************************************************
     File:        JourneyLine.h

     Comment:     The player's own railway in Light the Archipelago: a line
                  with two ends (CTrack::open) that grows a piece at a time
                  towards wherever they point. The way there is worked out
                  here: one bend, then straight on; the rails follow the
                  land and the sea's surface with gentle slopes, and go
                  straight through what is too high for that (the land makes
                  way: Archipelago::carve()). A Hill climbs first and then
                  drops, which is what makes the train fast.

                  No window and no OpenGL: tests/JourneyLineCheck.cpp.

*************************************************************************/
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Track.H"

class JourneyLine
{
  public:
    // What the line is laid over.
    struct Land
    {
        std::function<float(float x, float z)> ground; // the sea bed too
        // a building, not for rails to go through
        std::function<bool(float x, float y, float z)> builtUp;
    };
    enum class Part
    {
        Rails,
        Hill,
        Count
    };
    static constexpr float kReach = 260.0f; // the furthest one piece goes
    static constexpr float kHillLength = 190.0f, kHillHigh = 42.0f;
    // How much of a Hill's height it has, `t` of the way along it.
    static float hill(float t);
    static constexpr float kSlope = 0.36f; // the steepest, but for a Hill
    static constexpr float kSea = 7.0f;    // how high it runs over the sea
    static constexpr float kStationReach = 45.0f;

    // An old station: pointed at near it, a piece ends in it.
    struct Station
    {
        Pnt3f at;
        std::string name;
    };

    // A line of its own `length` long from `from`, going `heading` (radians,
    // 0 towards +x, a quarter turn towards +z), down to the sea's height.
    // Never taken away.
    void start(const Land &land, const Pnt3f &from, float heading, float length,
               std::vector<Station> stations);

    // Rails still standing out there, broken off at both ends: control points
    // from the first rail to the last, going by the right (0) or the left (1)
    // between the points `fork` and `join`. As many in each, and the same
    // ones but for that. A piece that joins them makes them part of the line.
    struct Old
    {
        std::vector<Pnt3f> ways[2];
        int fork = 0, join = 0;
    };
    void setOld(Old old); // after start()
    bool hasOld() const
    {
        return !m_old.ways[0].empty();
    }
    const Old &old() const
    {
        return m_old;
    }
    bool joined() const
    {
        return m_oldFirst > 0;
    }
    // Which way the line goes, and to let it go the other one.
    int way() const
    {
        return m_way;
    }
    void setWay(int way);
    // Where the two ways part and are one again, along the line, once it is
    // joined; and where one of the old line's points is.
    float forkAt() const
    {
        return distanceAt(static_cast<float>(m_oldFirst + m_old.fork) - 1.0f);
    }
    float joinAt() const
    {
        return distanceAt(static_cast<float>(m_oldFirst + m_old.join) + 1.0f);
    }
    float oldPointAt(int point) const
    {
        return distanceAt(static_cast<float>(m_oldFirst + point));
    }
    // The rails that are there but not in the line: tracks with two ends.
    std::vector<std::vector<ControlPoint>> sidings() const;
    // As lastPath(), of one way of the old line, or only of where it is not
    // the other one.
    std::vector<float> oldPath(int way, bool whole) const;

    // A piece not laid yet.
    struct Plan
    {
        Part part = Part::Rails;
        Pnt3f target;              // where it was pointed
        bool level = false;        // may cross its own rails
        std::vector<Pnt3f> points; // its control points
        std::vector<Pnt3f> middle; // the way it goes, for the picture
        float length = 0.0f;
        int station = -1;          // ends there
        bool joins = false;        // ends where the old line begins
        const char *why = nullptr; // why it cannot be laid (null: it can)
        bool ok() const
        {
            return !why && !points.empty();
        }
    };
    // (`level`: it may go across the line's own rails where it cannot get over
    // them)
    Plan plan(Part part, const Pnt3f &target, bool level = false) const;
    // The same for one who only says about where to: when it cannot go there,
    // the nearest way beside it that can; and rather one that can be laid on
    // from than one that ends in front of a wall.
    Plan planAbout(Part part, const Pnt3f &target) const;
    // The edge of the map: nothing is laid past it.
    static constexpr float kWest = -2560.0f, kEast = 680.0f, kNorth = -630.0f, kSouth = 2610.0f;
    void add(const Plan &plan);
    // The last piece away again; false when only the first line is left.
    bool removeLast();

    int pieces() const // laid by the player
    {
        return static_cast<int>(m_pieces.size()) - 1;
    }
    // Where the last piece begins (the train must be off it to remove it).
    float lastPieceStart() const;
    // What the player's pieces were and where they were pointed, to lay them
    // again.
    Part partOf(int piece) const
    {
        return m_pieces[static_cast<size_t>(piece) + 1].part;
    }
    bool levelOf(int piece) const
    {
        return m_pieces[static_cast<size_t>(piece) + 1].level;
    }
    const Pnt3f &targetOf(int piece) const
    {
        return m_pieces[static_cast<size_t>(piece) + 1].target;
    }
    // Is its end in a station (else -1)?
    int endStation() const
    {
        return m_pieces.back().station;
    }
    bool hasHill() const
    {
        for (const Piece &piece : m_pieces)
            if (piece.part == Part::Hill)
                return true;
        return false;
    }
    const std::vector<Station> &stations() const
    {
        return m_stations;
    }
    // The path of the last piece, a point every unit or so (x, y, z), from a
    // little before it: what the land must make way for and the trestles
    // stand under.
    std::vector<float> lastPath() const;
    std::vector<float> wholePath() const;

    // The rails as a track, for the renderer and the train.
    const CTrack &track() const
    {
        return m_track;
    }
    float length() const
    {
        return m_samples.empty() ? 0.0f : m_samples.back().distance;
    }
    struct Place
    {
        Pnt3f at, forward;
        float u = 0.0f;
    };
    Place place(float distance) const;
    float distanceAt(float u) const;
    // Where the line ends, and which way it goes there.
    Pnt3f end() const
    {
        return m_samples.back().at;
    }
    Pnt3f endForward() const;

  private:
    struct Sample
    {
        float u = 0.0f, distance = 0.0f;
        Pnt3f at;
    };
    struct Piece
    {
        Part part = Part::Rails;
        Pnt3f target;
        bool level = false;
        size_t firstPoint = 0; // in m_track, the point past its end not counted
        int station = -1;
        bool joins = false;
        float from = 0.0f; // distance along the line
    };
    // The highest of the line's own rails under (or over) a place, those just
    // before its end left out; -1e9 when there are none.
    float ownRails(float x, float z, float gone) const;
    // One bend and straight on, a point every kStep; empty when it cannot.
    std::vector<Pnt3f> way(const Pnt3f &from, float heading, float tx, float tz, float least,
                           bool wide) const;
    void heights(Plan &plan, std::vector<Pnt3f> &way, float slope, int station) const;
    // (`joining`: on its way into the old rails)
    const char *blocked(const std::vector<Pnt3f> &way, bool joining, bool level) const;
    const char *outside(const Pnt3f &p, const Pnt3f &before, float inside) const;
    bool leadsOn(const Plan &plan) const;
    bool meansOld(const Pnt3f &target) const;
    void planJoin(Plan &plan) const;
    static void spaced(Plan &plan, const std::vector<Pnt3f> &way);
    void append(const std::vector<Pnt3f> &points);
    void measure(float fromU); // m_samples again from there on

    Land m_land;
    CTrack m_track;
    std::vector<Piece> m_pieces;
    std::vector<Station> m_stations;
    std::vector<Sample> m_samples;
    Old m_old;
    std::vector<Pnt3f> m_oldRails[2]; // points along each way, between fork and join
    std::vector<Pnt3f> m_oldWhole;    // and all along the right one
    int m_way = 0;
    size_t m_oldFirst = 0; // its first point in m_track; 0: not joined
};
