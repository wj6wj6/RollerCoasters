/************************************************************************
     File:        RidePath.h

     Comment:     A closed track measured along its length, for the mini
                  games (MiniGames.h): where it is so many units from its
                  start, which way it goes there, how sharply it bends, and
                  the track parameter to give the train. No OpenGL.

*************************************************************************/
#pragma once

#include <vector>

#include "Track.H"

class RidePath
{
  public:
    // A place on the track and the frame there: side is to the rider's left
    // (makeTrackFrame()).
    struct Place
    {
        Pnt3f at, forward, side, up;
        float bend = 0.0f; // 1 / radius, seen from above
    };

    void build(const CTrack &track, TrackSplineType spline = TRACK_SPLINE_BSPLINE);
    float length() const
    {
        return m_length;
    }
    bool empty() const
    {
        return m_places.empty();
    }
    // `distance` may be anything: it goes round.
    Place place(float distance) const;
    float parameter(float distance) const;
    float distanceAt(float parameter) const;
    float wrapped(float distance) const;

  private:
    static constexpr float kEvery = 1.5f; // units between the places kept
    std::vector<Place> m_places;
    std::vector<float> m_parameters;
    float m_length = 0.0f;
};
