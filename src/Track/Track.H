/************************************************************************
     File:        Track.H

     Author:     
                  Michael Gleicher, gleicher@cs.wisc.edu
     Modifier
                  Yu-Chi Lai, yu-chi@cs.wisc.edu
     
     Comment:     Container for the "World"

						This provides a container for all of the "stuff" 
						in the world.

						It could have been all global variables, or it could 
						have just been
						contained in the window. The advantage of doing it 
						this way is that
						we might have multiple windows looking at the same 
						world. But, I don't	think we'll actually do that.

						See the readme for commentary on code style

     Platform:    Visio Studio.Net 2003/2005

*************************************************************************/
#pragma once

#include <string>

#include <vector>

using std::vector; // avoid having to say std::vector all of the time

// make use of other data structures from this project
#include "ControlPoint.H"

enum TrackSplineType
{
    TRACK_SPLINE_LINEAR = 1,
    TRACK_SPLINE_CARDINAL = 2,
    TRACK_SPLINE_BSPLINE = 3
};

class CTrack
{
  public:
    // Constructor
    CTrack();

  public:
    // when we want to clear the control points, we really "reset" them
    // to have 4 default positions (since we should never have fewer
    // than 4 points)
    void resetPoints();

    // read and write to files; false, with what went wrong in `error`, when
    // the file cannot be opened or (reading) is short or malformed. A failed
    // read leaves the track unchanged.
    bool readPoints(const char *filename, std::string &error);
    bool writePoints(const char *filename, std::string &error);

    // Evaluate the selected closed spline at parameter u.
    // One unit of u spans one control-point segment.
    Pnt3f evaluatePosition(float u, TrackSplineType splineType = TRACK_SPLINE_BSPLINE) const;
    Pnt3f evaluateTangent(float u, TrackSplineType splineType = TRACK_SPLINE_BSPLINE) const;

    // A track with two ends (ADR 0045) goes from its second control point to
    // the last but one, as a B-spline: the first and the last only say which
    // way it goes there. The usual one is a loop, from 0 to its number of
    // points. Where the rails begin and end in u:
    bool open = false;
    float firstU() const
    {
        return open ? 1.0f : 0.0f;
    }
    float lastU() const
    {
        return static_cast<float>(points.size()) - (open ? 2.0f : 0.0f);
    }

  public:
    // rather than have generic objects, we make a special case for these few
    // objects that we know that all implementations are going to need and that
    // we're going to have to handle specially
    vector<ControlPoint> points;

    // More rails that are there but that this train is not on (ADR 0045: the
    // other way of a fork, an old line not joined yet), each a track with two
    // ends. Only drawn, with Vulkan.
    vector<vector<ControlPoint>> sidings;

    // the state of the train - basically, all I need to remember is where
    // it is in parameter space
    float trainU;
};
