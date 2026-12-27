/************************************************************************
     File:        PointEditor.h

     Comment:     Editing the control points with the mouse and the
                  keyboard: which point is selected, the move handles on
                  it, moving (G) and tilting (R), adding a point on the
                  track, building in Fly as in Minecraft and carrying a
                  point along with the view. It also lays out the aids
                  drawn over the scene (EditOverlay) and the status line.

                  TrainView gives it the events in this order: an edit in
                  progress first (editInProgress), then, when no camera
                  took them, a mouse button (pushEvent), the mouse moving
                  (hover) and a key (editKey). What it needs of the view
                  goes through SceneView, so it runs without a window
                  (tests/PointEditorCheck.cpp). No OpenGL here.

*************************************************************************/
#pragma once

#include <string>

#include "ControlPoint.H"
#include "EditOverlay.h"
#include "SceneCameras.h"
#include "SceneView.h"
#include "TrackHistory.h"
#include "TransformGizmo.h"
#include "Utilities/Pnt3f.H"

class PointEditor
{
  public:
    PointEditor(SceneView &view, SceneCameras &cameras) : m_view(view), m_cameras(cameras)
    {
    }

    int selectedCube = -1; // simple - just remember which cube is selected

    bool canEdit() const;
    bool hasSelection() const;
    // May this point be edited (SceneView::rules())? The others are not shown.
    bool allowed(int point) const;
    // May it be taken away? Says why not, when not.
    bool removable(int point) const;
    // Is a move, tilt, point placing or carrying in progress (Esc cancels it)?
    bool editing() const
    {
        return m_editMode != EDIT_IDLE || m_placing || m_carrying;
    }

    // Events for a move, tilt, point placing or carrying in progress. True if
    // the event was used; the rest go on to the cameras.
    bool editInProgress(const InputEvent &e);
    // A mouse button pressed that no camera took: left picks and drags, middle
    // selects. True when used; a left press on empty space is not.
    bool pushEvent(const InputEvent &e);
    void hover(int mouseX, int mouseY); // highlights the handle under the mouse
    bool editKey(const InputEvent &e);  // a KeyDown with no edit in progress
    void printSelected() const;         // to the console (P)
    // ends a move, tilt or point placing in progress, keeping what was done
    void finishEdits();

    // Adding a point (hotbar slot 7, Shift + D, Alt + D in Fly): the mouse shows
    // where on the track the new point would go, a left click puts it there
    // and picks it up to drag, Esc or a right click gives up. See TrackInsert.h.
    void beginPlacePoint();

    // Building in Fly (mouse captured, Edit on), as in Minecraft: left click
    // removes the point at the crosshair, right places one at the crosshair
    // the wheel's distance ahead, middle selects.
    bool flyBuilding() const;
    void flyBuildClick(int button); // Mouse::Left, Middle or Right
    bool wheelSetsDepth() const;    // building, or carrying a point (G)
    void adjustPlaceDepth(float wheelDy);
    // Before a frame: a carried point goes where the Fly camera has flown.
    void followCamera();
    // the control point at the Fly crosshair, or -1
    int crosshairPoint() const;

    // What is drawn over the scene, with the last frame's camera: the selected
    // point's handles; then the aids for placing a point (building: in Fly,
    // with `aimed` the point at the crosshair or -1).
    void paintHandles(EditOverlay::Painter &painter);
    void paintPlacing(EditOverlay::Painter &painter, bool building, int aimed);
    // One line about what the view is doing.
    std::string statusLine(bool building, int aimed) const;

  private:
    // The move handles on the selected point, moving (G) and tilting (R)
    // from the keyboard.
    enum EditMode
    {
        EDIT_IDLE = 0,
        EDIT_DRAG,  // a handle, or the point itself, held with the mouse
        EDIT_GRAB,  // moving after G: ends with a click, Enter or Esc
        EDIT_ROTATE // tilting after R
    };
    void beginEdit(EditMode mode, TransformGizmo::Handle handle, int mouseX, int mouseY);
    void updateEdit(int mouseX, int mouseY, bool snap); // snap: Ctrl, whole units or 5 degrees
    void endEdit(bool keep);
    bool editEvent(const InputEvent &e);
    // the selected point's handles, for the mouse (handleAt: only while shown)
    bool handlesShown() const;
    TransformGizmo::Handle handleAt(int mouseX, int mouseY) const;
    // pick a point (for when the mouse goes down at window pixel mx, my)
    void doPick(int mx, int my);

    // `at` as the rules let a point stand there
    Pnt3f held(const Pnt3f &at) const;
    // puts `grown` (the track with a new point, its number `index`) in place
    // of the track, one undo step, if the rules let it: says whether
    bool takeInserted(const CTrack &grown, int index);
    void endPlacePoint();
    void updatePlaceHover(int mouseX, int mouseY);
    bool placeEvent(const InputEvent &e);
    void updateFlyPlace();
    void layOutPlaceMarker(EditOverlay::Painter &painter, bool building) const;

    // G in Fly picks up the point at the crosshair (or the selected one) to
    // carry along with the view until G again or a left click; the wheel sets
    // its distance, Esc puts it back.
    void beginCarry();
    void updateCarry();
    void endCarry(bool keep);
    bool carryEvent(const InputEvent &e);
    void flyAxes(float right[3], float up[3], float forward[3]) const;
    // the point the middle button or C selects (crosshair in Fly, else the
    // mouse at window pixel mouseX, mouseY)
    int pointUnderMouse(int mouseX, int mouseY) const;
    static constexpr float kCrosshairReach = 18.0f; // pixels

    SceneSettings &settings() const
    {
        return m_view.settings();
    }
    CTrack &track() const
    {
        return m_view.track();
    }
    const TransformGizmo::Camera *lastCamera() const
    {
        return m_cameras.lastCamera();
    }

    SceneView &m_view;
    SceneCameras &m_cameras;
    float m_gizmoSize = 1.0f; // length of the handles in world units
    EditMode m_editMode = EDIT_IDLE;
    TransformGizmo::Handle m_editHandle = TransformGizmo::NONE;
    TransformGizmo::Handle m_hoverHandle = TransformGizmo::NONE;
    int m_editStartX = 0, m_editStartY = 0;      // mouse when the edit began
    ControlPoint m_editStart;                    // the point when the edit began
    TrackHistory::Snapshot m_editBefore;         // the track when the edit began (undo)
    bool m_editJoinsInsert = false;              // dragging a point just added: one undo step
    bool m_placing = false;                      // adding a point: waiting for a click on the track
    bool m_placeHit = false;                     // ... and the mouse is over the track
    float m_placeU = 0.0f;                       // where on the track (track parameter)
    Pnt3f m_placeSpot;                           // ... and where that is in the world
    float m_placeDepth = 30.0f;                  // Fly: a new point goes this far ahead of the eye
    bool m_carrying = false;                     // a point picked up with G in Fly
    float m_carryOffset[3] = {0.0f, 0.0f, 0.0f}; // ... where in the view (right, up, ahead)
    TrackHistory::Snapshot m_carryBefore;        // ... and the track before (undo)
    static constexpr float kPlaceDepthMin = 2.0f;
    static constexpr float kPlaceDepthMax = 1500.0f;
};
