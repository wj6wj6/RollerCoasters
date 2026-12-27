/************************************************************************
     File:        SceneView.h

     Comment:     What the cameras (SceneCameras) and the editing of the
                  control points (PointEditor) ask of the view they work
                  in: the settings, the keys, the track, the blocks and
                  the undo steps. TrainView answers it in the program;
                  the checks have a small one of their own, without a
                  window or OpenGL (tests/TestSceneView.h).

*************************************************************************/
#pragma once

#include "TrackHistory.h"
#include "Utilities/Input.H"
#include "Utilities/Pnt3f.H"

class CTrack;
class KeyBinds;
class EditRules;
struct SceneSettings;

class SceneView : public Viewport
{
  public:
    virtual SceneSettings &settings() const = 0;
    virtual const KeyBinds &keys() const = 0;
    virtual CTrack &track() const = 0;
    // The track or a setting changed: draw it again, and keep the selected
    // point one the track has.
    virtual void sceneChanged() = 0;

    // The Auto Ride (TourShow): its time, negative when it is not on, how far
    // the view is from the front seat (0) to the Chase camera (1), and
    // whether the show itself chooses between them.
    struct Show
    {
        double clock = -1;
        float chaseBlend = 0;
        bool autoShot = false;
    };
    virtual Show show() const = 0;
    // Is there a block of the island or the sea floor at p?
    virtual bool chaseBlocked(const Pnt3f &p) const = 0;
    // Seconds that never stop (World > Freeze Time), for what eases.
    virtual float realTime() const = 0;

    // Call after settings().camera was changed.
    virtual void cameraChanged() = 0;
    // Does the mouse steer the Fly camera, hidden at the view's centre?
    virtual bool mouseIsCaptured() const = 0;
    virtual void setMouseCaptured(bool captured) = 0;

    // Undo and redo: a snapshot from just before a change that has happened,
    // and a step back or forward.
    virtual void pushHistory(const TrackHistory::Snapshot &before) = 0;
    virtual void undoEdit() = 0;
    virtual void redoEdit() = 0;
    // Removes the selected point (one undo step).
    virtual void removePoint() = 0;

    // What may be edited, when not everything may (null: everything).
    virtual EditRules *rules() const
    {
        return nullptr;
    }

  protected:
    ~SceneView() = default;
};
