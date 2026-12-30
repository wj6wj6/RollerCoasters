/************************************************************************
     File:        SceneCameras.h

     Comment:     The cameras to choose from (CameraView) and what each of
                  them sees: the World camera (ArcBallCam), the Train
                  camera and its rider's head, the Chase camera following
                  the train (ChaseRig), the Top view and the Fly observer
                  (FlyCam). It works the selected one's matrices out as
                  plain numbers, without OpenGL, for both renderers, and
                  keeps the camera of the last frame drawn, for picking
                  and for Fly to take over from.

                  TrainView hands it the events of the ride's cameras
                  (handleTrainLook) and owns what needs the window: the
                  captured mouse, the wheel messages and the touchpad.
                  What it needs of the view goes through SceneView.

*************************************************************************/
#pragma once

#include <vector>

#include "ChaseRig.h"
#include "MatrixMath.h"
#include "SceneView.h"
#include "Track.H"
#include "TransformGizmo.h"
#include "Utilities/ArcBallCam.H"
#include "Utilities/FlyCam.H"
#include "Utilities/HeadLook.H"
#include "Utilities/Pnt3f.H"

class SceneCameras
{
  public:
    explicit SceneCameras(SceneView &view) : m_view(view)
    {
    }
    // Puts the World and Fly cameras at their start; call once, before
    // anything else (the view need not have its settings yet).
    void setup();

    ArcBallCam arcball; // keep an ArcBall for the UI
    FlyCam flyCam;      // free-moving observer camera
    HeadLook headLook;  // where the rider looks in the Train camera
    HeadLook chaseLook; // how far the Chase camera is turned round the train

    // Reset the Arc ball control
    void resetArcball();

    // The FOV slider: the field of view of every perspective camera.
    void setFieldOfView(float degrees);
    float fieldOfView() const
    {
        return m_fieldOfView;
    }

    // Call when settings().camera changed: entering the observer (fly) camera
    // places it where the last frame was seen from; leaving it stops any motion.
    void cameraChanged();
    // Move the observer camera to where the world camera is looking from (Home).
    void placeFlyCamAtWorldView();

    // Train and Chase cameras: mouse drags that turn the rider's head or
    // swing the Chase camera round the train (returns 1 when the event was
    // used).
    int handleTrainLook(const InputEvent &e);
    // What dragging turns in the current camera: the rider's head (Train),
    // the Chase camera round the train (Chase), or nothing.
    HeadLook *turningLook();
    // is a mouse drag turning the rider's head?
    bool headDragging() const
    {
        return m_headDragging;
    }

    // The selected camera's matrices (the Chase camera also moves its
    // smoothed rig a step: once a frame).
    void cameraMatrices(CameraMatrices &result);
    // A game's own camera (ADR 0045), whatever the settings say: the eye, the
    // way it looks (never straight up or down) and its field of view in
    // degrees. Until noHold().
    void hold(const Pnt3f &eye, const Pnt3f &forward, float fovDegrees);
    void noHold()
    {
        m_held = false;
    }
    // Something covers this share of the window on its right (0 none): what a
    // camera looks at stands in the middle of the rest, as a shifted lens
    // does it, so nothing is seen from another side. Not the Top view.
    void coverRight(float share)
    {
        m_covered = share;
    }
    // The frame is drawn with these: remembered as the last camera.
    void frameDrawn(const double view[16], const double projection[16]);
    // The camera the last frame was drawn with; null before the first one.
    const TransformGizmo::Camera *lastCamera() const
    {
        return m_lastValid ? &m_last : nullptr;
    }

    // Where the train is now (the track centre without a train).
    Pnt3f trainPosition() const;

  private:
    void placeArcball(float start); // this far away, for a 40 degree view
    // Move the observer camera to where the last frame not drawn by Fly was
    // seen from (World, Train or Chase).
    void placeFlyCamAtCurrentView();
    void recenterHead(); // look straight ahead again

    float topViewHalf() const;                    // half the shorter side of the Top view
    void topViewCentre(float &x, float &z) const; // the ground it centres on
    // cameraMatrices() for the Top view, and for the Train and Chase cameras
    void topMatrices(float aspect, CameraMatrices &result) const;
    void rideMatrices(float aspect, CameraMatrices &result);
    // The rider at the front of the train: where the train is, the eye, and
    // which way they face (these where there is no track).
    struct RiderFrame
    {
        Pnt3f position;
        Pnt3f eye = Pnt3f(0.0f, 2.0f, 0.0f);
        Pnt3f forward = Pnt3f(0.0f, 0.0f, 1.0f);
        Pnt3f side;
        Pnt3f up = Pnt3f(0.0f, 1.0f, 0.0f);
    };
    void leanIntoTurn(RiderFrame &rider) const;
    void chaseMatrices(float aspect, RiderFrame rider, CameraMatrices &result);
    Pnt3f followTrain(const ChaseRig::Train &train, const ChaseRig::Placement &open, float fovY,
                      const Pnt3f &front);
    void swingChase(const ChaseRig::Train &train, Pnt3f &eye, Pnt3f &look) const;
    void sampleTrack(const CTrack &track, TrackSplineType splineType, float u, float ahead,
                     float back, float step, std::vector<ChaseRig::TrackSample> &out);

    SceneSettings &settings() const
    {
        return m_view.settings();
    }
    CTrack &track() const
    {
        return m_view.track();
    }

    SceneView &m_view;
    float m_fieldOfView = 70.0f; // degrees, the World, Train, Chase and Fly cameras
    bool m_headDragging = false;
    int m_headDragX = 0; // last mouse position of that drag
    int m_headDragY = 0;

    // the Chase camera, followed smoothly (cameraMatrices()), the track it
    // looks along (further ahead and sparser the faster the train goes), and
    // when it last moved
    ChaseRig::Follower m_chase;
    std::vector<ChaseRig::TrackSample> m_chaseTrack;
    std::vector<float> m_chaseForward;
    std::vector<float> m_chaseBackward;
    float m_chaseTime = 0.0f;
    // how fast the train went (units a second, smoothed) and where its front
    // was, for how far ahead the Chase camera looks
    float m_chaseSpeed = 0.0f;
    Pnt3f m_chaseFront;
    bool m_chaseFrontKnown = false;

    float m_covered = 0.0f; // coverRight()
    bool m_held = false;    // hold()
    Pnt3f m_heldEye, m_heldForward;
    float m_heldFov = 70.0f;

    TransformGizmo::Camera m_last = {}; // the camera of the last frame drawn
    bool m_lastValid = false;
    // The last frame drawn by a camera other than Fly, where Fly takes over.
    double m_flyHandover[16] = {};
    bool m_flyHandoverTop = false; // ... and it was the Top view
    bool m_flyHandoverValid = false;
};
