/************************************************************************
     File:        SceneSettings.h

     Comment:     What the controls are set to: the ride, the camera, the
                  track's spline, editing, lighting and the world. The
                  view, the callbacks and the menu (GameMenu) read and
                  change these.

*************************************************************************/
#pragma once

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

    CameraView camera = CameraView::World;

    // Track
    int spline = 3;    // TrackSplineType: 1 linear, 2 cardinal, 3 B-spline
    bool edit = false; // show the control points and their handles
    // rails from adaptive subdivision (many pieces in bends, few on
    // straights), or a fixed 48 pieces per control-point segment
    bool adaptiveTrack = true;
    bool showSamples = false; // draw the rails' sample points over the scene

    // Lighting
    bool lighting = true; // shader lighting, shadow maps, sky and fog
    bool shadows = true;
    bool headlight = true;   // spotlight on the train's nose
    bool bloom = true;       // bloom and god rays
    bool ssao = true;        // screen space ambient occlusion
    float timeOfDay = 15.0f; // hours, 0 to 24
    // special materials (Materials.h): each lit and mirroring its own way
    bool materials = true;
    int materialReflections = 2; // Materials::Reflections: 0 off, 1 sky, 2 screen

    // World
    bool water = true;   // reflective ocean
    int waves = 3;       // WaveModel: 0 Gerstner, 1 height maps, 2 wave equation, 3 Blend
    int reflect = 0;     // the water's optics: 0 the scene in passes, 1 the sky map alone
    bool rain = false;   // wet ground, streaks and ripples
    bool scenery = true; // the island's scenery, or level grass
};
