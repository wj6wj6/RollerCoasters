/************************************************************************
     File:        SceneSettings.h

     Comment:     What the controls are set to: the ride, the camera, the
                  track's spline, editing, how finely the picture is drawn
                  (GraphicsSettings) and the world. The view, the
                  callbacks and the menu (GameMenu) read and change these.

*************************************************************************/
#pragma once

#include "GraphicsSettings.h"
#include "WorldShape.h"

enum class CameraView
{
    World, // orbit around the scene (ArcBallCam)
    Train, // ride the train and turn your head
    Chase, // behind the train, looking over it
    Top,   // straight down, orthographic
    Fly    // free-moving observer (FlyCam)
};

struct SceneSettings
{
    // Ride
    bool run = false;      // is the train moving?
    float speed = 2.0f;    // how fast, 0 to 10
    bool arcLength = true; // move by distance along the track, not by parameter

    // the train's boxes made round by Catmull-Clark subdivision (off: the
    // block game's boxes), so many times (1 to TrainModel::kMaxSubdivision)
    bool smoothTrain = false;
    int smoothLevel = 2;
    bool showCage = false; // draw its control cages and mesh over the scene

    CameraView camera = CameraView::World;

    // Track
    int spline = 3;    // TrackSplineType: 1 linear, 2 cardinal, 3 B-spline
    bool edit = false; // show the control points and their handles
    // rails from adaptive subdivision (many pieces in bends, few on
    // straights), or a fixed 48 pieces per control-point segment
    bool adaptiveTrack = true;
    bool laying = false;      // Track Rush (RunPlay): it draws its rails itself
    bool showSamples = false; // draw the rails' sample points over the scene

    // How finely the picture is drawn: Options > Video Settings (the
    // preset and its details, kept in data/options.txt)
    GraphicsSettings graphics;
    // the picture's style (Video Settings > Style, not set by the presets):
    // 0 none, 1 toon, 2 sketch, 3 painterly
    int style = 0;

    // World
    // everything that moves by itself stands still (the train, the sea, the
    // clouds, the rain...), the cameras do not: SceneClock.h
    bool frozen = false;
    bool water = true; // reflective ocean
    int waves = 3;     // WaveModel: 0 Gerstner, 1 height maps, 2 wave equation, 3 Blend
    int reflect = 0;   // the water's optics: 0 the scene in passes, 1 the sky map alone
    bool rain = false; // wet ground, streaks and ripples
    WorldKind world = WorldKind::GrandTour; // which island
    bool scenery() const                    // not the editor's level grass
    {
        return world != WorldKind::Flat;
    }
    float timeOfDay = 15.0f; // hours, 0 to 24
};
