/************************************************************************
     File:        SceneView.h

     Comment:     What the editing of the control points (PointEditor)
                  asks of the view it works in: the settings, the keys,
                  the track, the cameras and the undo steps. TrainView
                  answers it in the program; PointEditorCheck has a small
                  one of its own, without a window or OpenGL.

*************************************************************************/
#pragma once

#include "TrackHistory.h"
#include "TransformGizmo.h"
#include "Utilities/Input.H"

class CTrack;
class FlyCam;
class KeyBinds;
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

    // The camera the last frame was drawn with; null before the first one.
    virtual const TransformGizmo::Camera *lastCamera() const = 0;
    virtual FlyCam &flyCamera() = 0;
    virtual const FlyCam &flyCamera() const = 0;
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

  protected:
    ~SceneView() = default;
};
