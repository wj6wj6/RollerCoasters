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
    static constexpr float kSlope = 0.28f; // the steepest, but for a Hill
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

    // A piece not laid yet.
    struct Plan
    {
        Part part = Part::Rails;
        std::vector<Pnt3f> points; // its control points
        std::vector<Pnt3f> middle; // the way it goes, for the picture
        float length = 0.0f;
        int station = -1;          // ends there
        const char *why = nullptr; // why it cannot be laid (null: it can)
        bool ok() const
        {
            return !why && !points.empty();
        }
    };
    Plan plan(Part part, const Pnt3f &target) const;
    void add(const Plan &plan);
    // The last piece away again; false when only the first line is left.
    bool removeLast();

    int pieces() const // laid by the player
    {
        return static_cast<int>(m_pieces.size()) - 1;
    }
    // Where the last piece begins (the train must be off it to remove it).
    float lastPieceStart() const;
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
        size_t firstPoint = 0; // in m_track, the point past its end not counted
        int station = -1;
        float from = 0.0f; // distance along the line
    };
    // One bend and straight on, a point every kStep; empty when it cannot.
    std::vector<Pnt3f> way(const Pnt3f &from, float heading, float tx, float tz, float least,
                           bool wide) const;
    void heights(Plan &plan, std::vector<Pnt3f> &way, float slope, int station) const;
    const char *blocked(const std::vector<Pnt3f> &way) const;
    void append(const std::vector<Pnt3f> &points);
    void measure(float fromU); // m_samples again from there on

    Land m_land;
    CTrack m_track;
    std::vector<Piece> m_pieces;
    std::vector<Station> m_stations;
    std::vector<Sample> m_samples;
};
