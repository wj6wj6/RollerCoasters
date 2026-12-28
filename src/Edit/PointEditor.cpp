/************************************************************************
     File:        PointEditor.cpp

     Comment:     See PointEditor.h.

*************************************************************************/
#include "PointEditor.h"

#include <cmath>
#include <cstdio>

#include "ControlPointShape.h"
#include "EditKeys.h"
#include "EditRules.h"
#include "KeyBinds.h"
#include "SceneSettings.h"
#include "Track.H"
#include "TrackInsert.h"

//************************************************************************
//
// * Control point editing
//
//   Left click selects a point. On the selected point: drag an arrow to
//   move along that axis, a square to move in that plane, the point itself
//   to move parallel to the screen. From the keyboard, as in a 3D modelling
//   program: G moves and R tilts until a left click or Enter accepts, or a
//   right click or Esc puts the point back; X / Y / Z keep to that axis and
//   Shift + X / Y / Z to the other two. Ctrl snaps to whole units (5 degrees
//   when tilting). Shift + D (or Add Pt) adds a point where the track is
//   then clicked, Delete or X removes, Ctrl + Z undoes and Ctrl + Y or
//   Ctrl + Shift + Z redoes (TrackHistory.h).
//   Numpad 1 / 7 / 0 switch to the world, top and train cameras. In Fly,
//   Alt + D adds and only Delete removes, so the flying keys are left alone
//   (EditKeys.h).
//========================================================================
bool PointEditor::canEdit() const
{
    // the control points are shown with Edit on, and hidden while riding the
    // train (with either renderer: step 10g)
    return settings().edit && settings().camera != CameraView::Train &&
           settings().camera != CameraView::Chase;
}

bool PointEditor::hasSelection() const
{
    return selectedCube >= 0 && selectedCube < static_cast<int>(track().points.size());
}

bool PointEditor::allowed(int point) const
{
    const EditRules *const rules = m_view.rules();
    return !rules || rules->movable(point);
}

bool PointEditor::removable(int point) const
{
    EditRules *const rules = m_view.rules();
    std::string why;
    if (!rules || rules->mayRemove(point, why))
        return true;
    rules->refused(why);
    return false;
}

Pnt3f PointEditor::held(const Pnt3f &at) const
{
    const EditRules *const rules = m_view.rules();
    return rules ? rules->held(at) : at;
}

bool PointEditor::takeInserted(const CTrack &grown, int index)
{
    if (index < 0)
        return false;
    EditRules *const rules = m_view.rules();
    std::string why;
    if (rules && !rules->mayInsert(index, why))
    {
        rules->refused(why);
        return false;
    }
    m_view.pushHistory(TrackHistory::capture(track(), selectedCube));
    track() = grown;
    Pnt3f &put = track().points[static_cast<size_t>(index)].pos;
    put = held(put); // (on the curve is not always where a point may be)
    selectedCube = index;
    return true;
}

// Are the selected point's handles on screen, and which one is at window
// pixel (mouseX, mouseY)?
bool PointEditor::handlesShown() const
{
    return canEdit() && hasSelection() && lastCamera() != nullptr;
}

TransformGizmo::Handle PointEditor::handleAt(int mouseX, int mouseY) const
{
    const Pnt3f &p = track().points[static_cast<size_t>(selectedCube)].pos;
    const float position[3] = {p.x, p.y, p.z};
    return TransformGizmo::pick(*lastCamera(), position, m_gizmoSize, mouseX, mouseY);
}

bool PointEditor::editInProgress(const InputEvent &e)
{
    // an edit in progress sees every event before the camera does
    if (m_editMode != EDIT_IDLE && editEvent(e))
        return true;
    // so does adding a point, so a click on the track is not an orbit
    if (m_placing && placeEvent(e))
        return true;
    // and carrying a point along in Fly (G)
    return m_carrying && carryEvent(e);
}

bool PointEditor::pushEvent(const InputEvent &e)
{
    if (e.button == Mouse::Left)
    {
        // a handle of the selected point wins over picking another point
        if (handlesShown())
        {
            const TransformGizmo::Handle handle = handleAt(e.x, e.y);
            if (handle != TransformGizmo::NONE)
            {
                beginEdit(EDIT_DRAG, handle, e.x, e.y);
                return true;
            }
        }
        doPick(e.x, e.y);
        // dragging a point by its body moves it parallel to the screen
        if (!handlesShown())
            return false;
        beginEdit(EDIT_DRAG, TransformGizmo::VIEW, e.x, e.y);
        return true;
    }
    // the middle button selects the point under the mouse (picks it, as
    // in a block game), without moving anything; C does the same
    if (e.button == Mouse::Middle && canEdit())
    {
        selectedCube = pointUnderMouse(e.x, e.y);
        m_view.sceneChanged();
        return true;
    }
    return false;
}

void PointEditor::hover(int mouseX, int mouseY)
{
    if (!handlesShown())
        return;
    const TransformGizmo::Handle handle = handleAt(mouseX, mouseY);
    if (handle != m_hoverHandle)
    {
        m_hoverHandle = handle;
        m_view.requestRedraw();
    }
}

void PointEditor::printSelected() const
{
    if (!hasSelection())
    {
        printf("Nothing Selected\n");
        return;
    }
    const ControlPoint &point = track().points[static_cast<size_t>(selectedCube)];
    printf("Selected(%d) (%g %g %g) (%g %g %g)\n", selectedCube, point.pos.x, point.pos.y,
           point.pos.z, point.orient.x, point.orient.y, point.orient.z);
}

//************************************************************************
//
// * this tries to see which control point is under the mouse
//	  (for when the mouse is clicked)
//========================================================================
void PointEditor::doPick(int mx, int my)
//========================================================================
{
    // The line of sight through the pixel into each point's shape, the
    // nearest one hit winning (step 10g: OpenGL's GL_SELECT drew them all
    // again to see which landed under the mouse; Vulkan has no such thing).
    selectedCube = lastCamera() ? ControlPointShape::pick(track(), *lastCamera(), mx, my) : -1;
    if (!allowed(selectedCube))
        selectedCube = -1;
    printf("Selected Cube %d\n", selectedCube);
}

void PointEditor::beginEdit(EditMode mode, TransformGizmo::Handle handle, int mouseX, int mouseY)
{
    if (!hasSelection())
        return;
    endCarry(true); // R while carrying: put it down first
    m_editStart = track().points[static_cast<size_t>(selectedCube)];
    m_editBefore = TrackHistory::capture(track(), selectedCube);
    m_editMode = mode;
    m_editHandle = handle;
    // In Fly the camera holds still while a point is moved or tilted, so the
    // point follows the mouse and Shift can lock a plane (it sinks the camera
    // otherwise). Keys still held fly again once the edit ends.
    if (settings().camera == CameraView::Fly)
    {
        m_cameras.flyCam.stop();
        m_view.setMouseCaptured(false);
    }
    m_editStartX = mouseX;
    m_editStartY = mouseY;
    m_view.requestRedraw();
}

void PointEditor::updateEdit(int mouseX, int mouseY, bool snap)
{
    if (!hasSelection() || !lastCamera())
        return;
    ControlPoint &point = track().points[static_cast<size_t>(selectedCube)];
    const float start[3] = {m_editStart.pos.x, m_editStart.pos.y, m_editStart.pos.z};

    if (m_editMode == EDIT_ROTATE)
    {
        // The angle the mouse has swept around the point on screen turns the
        // point's up direction about the chosen axis, or about the line of
        // sight when none is chosen.
        float cx = 0.0f, cy = 0.0f;
        if (!TransformGizmo::project(*lastCamera(), start, cx, cy))
            return;
        const float before =
            atan2f(static_cast<float>(m_editStartY) - cy, static_cast<float>(m_editStartX) - cx);
        const float now = atan2f(static_cast<float>(mouseY) - cy, static_cast<float>(mouseX) - cx);
        float angle = now - before;
        if (snap)
        {
            const float step = 5.0f * 3.14159265f / 180.0f;
            angle = floorf(angle / step + 0.5f) * step;
        }
        float axis[3] = {0.0f, 0.0f, 0.0f};
        TransformGizmo::viewDirection(*lastCamera(), start, axis);
        if (m_editHandle >= TransformGizmo::AXIS_X && m_editHandle <= TransformGizmo::AXIS_Z)
        {
            // turn the way the mouse goes whichever side the axis is seen from
            const int index = m_editHandle - TransformGizmo::AXIS_X;
            const float towards = axis[index];
            axis[0] = axis[1] = axis[2] = 0.0f;
            axis[index] = towards >= 0.0f ? 1.0f : -1.0f;
        }
        const float up[3] = {m_editStart.orient.x, m_editStart.orient.y, m_editStart.orient.z};
        float turned[3] = {0.0f, 0.0f, 0.0f};
        TransformGizmo::rotate(up, axis, angle, turned);
        point.orient = Pnt3f(turned[0], turned[1], turned[2]);
        point.orient.normalize();
    }
    else
    {
        float moved[3] = {0.0f, 0.0f, 0.0f};
        if (!TransformGizmo::drag(m_editHandle, *lastCamera(), start, m_editStartX, m_editStartY,
                                  mouseX, mouseY, moved))
            return;
        if (snap)
            for (int k = 0; k < 3; ++k)
                moved[k] = start[k] + floorf(moved[k] - start[k] + 0.5f);
        point.pos = held(Pnt3f(moved[0], moved[1], moved[2]));
    }
    m_view.requestRedraw();
}

void PointEditor::endEdit(bool keep)
{
    if (!keep && hasSelection())
        track().points[static_cast<size_t>(selectedCube)] = m_editStart;
    // a point that really moved or tilted is one step for Ctrl + Z; a click
    // that only selected it is not, nor the drag that places a new point
    // (adding it was the step)
    if (keep && hasSelection() && !m_editJoinsInsert)
    {
        const ControlPoint &now = track().points[static_cast<size_t>(selectedCube)];
        const ControlPoint &was = m_editStart;
        if (now.pos.x != was.pos.x || now.pos.y != was.pos.y || now.pos.z != was.pos.z ||
            now.orient.x != was.orient.x || now.orient.y != was.orient.y ||
            now.orient.z != was.orient.z)
            m_view.pushHistory(m_editBefore);
    }
    m_editJoinsInsert = false;
    m_editMode = EDIT_IDLE;
    m_editHandle = TransformGizmo::NONE;
    m_hoverHandle = TransformGizmo::NONE;
    m_view.requestRedraw();
}

void PointEditor::finishEdits()
{
    if (m_editMode != EDIT_IDLE)
        endEdit(true);
    if (m_placing)
        endPlacePoint();
    endCarry(true);
}

// The Fly camera's right, up and forward directions.
void PointEditor::flyAxes(float right[3], float up[3], float forward[3]) const
{
    m_cameras.flyCam.forward(forward[0], forward[1], forward[2]);
    // right = forward x world up, level; up = right x forward
    right[0] = -forward[2];
    right[1] = 0.0f;
    right[2] = forward[0];
    float length = sqrtf(right[0] * right[0] + right[2] * right[2]);
    if (length < 1.0e-4f)
    {
        const float yaw = m_cameras.flyCam.yaw() * 3.14159265f / 180.0f;
        right[0] = cosf(yaw);
        right[2] = sinf(yaw);
        length = 1.0f;
    }
    right[0] /= length;
    right[2] /= length;
    up[0] = right[1] * forward[2] - right[2] * forward[1];
    up[1] = right[2] * forward[0] - right[0] * forward[2];
    up[2] = right[0] * forward[1] - right[1] * forward[0];
}

// G in Fly: pick up the point at the crosshair (else the selected one) and
// bring it onto the crosshair at the distance it is. The view keeps turning
// and flying and the point goes along, until G again or a left click puts it
// down.
void PointEditor::beginCarry()
{
    const int aimed = crosshairPoint();
    if (aimed >= 0)
        selectedCube = aimed;
    if (!hasSelection())
        return;
    m_carryBefore = TrackHistory::capture(track(), selectedCube);
    const Pnt3f &p = track().points[static_cast<size_t>(selectedCube)].pos;
    float ex = 0.0f, ey = 0.0f, ez = 0.0f;
    m_cameras.flyCam.position(ex, ey, ez);
    // the point jumps onto the crosshair, as far away as it is now
    const float d[3] = {p.x - ex, p.y - ey, p.z - ez};
    float away = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (away < kPlaceDepthMin)
        away = kPlaceDepthMin;
    if (away > kPlaceDepthMax)
        away = kPlaceDepthMax;
    m_carryOffset[0] = 0.0f;
    m_carryOffset[1] = 0.0f;
    m_carryOffset[2] = away;
    updateCarry();
    m_carrying = true;
    m_view.setMouseCaptured(true); // the mouse turns the view, so the point follows the crosshair
    m_view.sceneChanged();
}

// Keeps the carried point where it was in the view.
void PointEditor::updateCarry()
{
    if (!hasSelection())
        return;
    float ex = 0.0f, ey = 0.0f, ez = 0.0f;
    m_cameras.flyCam.position(ex, ey, ez);
    float axes[3][3];
    flyAxes(axes[0], axes[1], axes[2]);
    float world[3] = {ex, ey, ez};
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 3; ++i)
            world[i] += axes[k][i] * m_carryOffset[k];
    track().points[static_cast<size_t>(selectedCube)].pos =
        held(Pnt3f(world[0], world[1], world[2]));
}

void PointEditor::followCamera()
{
    if (m_carrying)
        updateCarry();
}

// G again or a left click puts the point down (one undo step); Esc puts it back.
void PointEditor::endCarry(bool keep)
{
    if (!m_carrying)
        return;
    m_carrying = false;
    const int index = m_carryBefore.selected;
    if (index < 0 || index >= static_cast<int>(track().points.size()) ||
        m_carryBefore.points.size() != track().points.size())
        return;
    ControlPoint &point = track().points[static_cast<size_t>(index)];
    const ControlPoint &was = m_carryBefore.points[static_cast<size_t>(index)];
    if (!keep)
        point = was;
    else if (point.pos.x != was.pos.x || point.pos.y != was.pos.y || point.pos.z != was.pos.z)
        m_view.pushHistory(m_carryBefore);
    m_view.sceneChanged();
}

// Events while carrying a point in Fly. The mouse still looks and the keys
// still fly; the wheel sets the distance, a left click puts it down.
bool PointEditor::carryEvent(const InputEvent &e)
{
    if (!canEdit() || settings().camera != CameraView::Fly || !hasSelection())
    {
        endCarry(true);
        return false;
    }
    switch (e.type)
    {
    case InputType::Wheel:
        adjustPlaceDepth(e.dy);
        return true;
    case InputType::Push:
        if (e.button == Mouse::Left)
            endCarry(true);
        return true; // the other buttons do nothing meanwhile
    case InputType::Release:
        return true;
    case InputType::KeyDown:
        if (e.key == Key::Escape)
        {
            endCarry(false);
            return true;
        }
        return false;
    case InputType::Unfocus:
    case InputType::Hide:
        endCarry(true);
        return false;
    default:
        return false;
    }
}

// The control point the middle button or C selects: at the crosshair while
// Fly holds the mouse, else under the mouse; -1 when none is near.
int PointEditor::pointUnderMouse(int mouseX, int mouseY) const
{
    if (settings().camera == CameraView::Fly && m_view.mouseIsCaptured())
        return crosshairPoint();
    if (!lastCamera())
        return -1;
    const int point =
        TrackInsert::pickPoint(track(), *lastCamera(), mouseX, mouseY, kCrosshairReach);
    return allowed(point) ? point : -1;
}

// The control point at the Fly crosshair, or -1.
int PointEditor::crosshairPoint() const
{
    if (!lastCamera())
        return -1;
    const int point = TrackInsert::pickPoint(track(), *lastCamera(), m_view.viewWidth() / 2,
                                             m_view.viewHeight() / 2, kCrosshairReach);
    return allowed(point) ? point : -1;
}

// Add Pt, Shift + D (Alt + D in Fly): wait for a click on the track.
void PointEditor::beginPlacePoint()
{
    if (track().points.size() < 4)
        return;
    // the points must be showing, and cannot be edited from the train
    settings().edit = true;
    if (settings().camera == CameraView::Train || settings().camera == CameraView::Chase)
    {
        settings().camera = CameraView::World;
        m_view.cameraChanged();
    }
    if (m_editMode != EDIT_IDLE)
        endEdit(true);
    // In Fly, building is on whenever the mouse steers the view: right click
    // places a point at the crosshair, so this only takes the mouse.
    if (settings().camera == CameraView::Fly)
    {
        m_view.setMouseCaptured(true);
        m_view.sceneChanged();
        return;
    }
    m_view.setMouseCaptured(false);
    m_placing = true;
    m_placeHit = false;
    m_view.sceneChanged();
}

// Fly with the mouse captured and Edit on: the mouse buttons build.
bool PointEditor::flyBuilding() const
{
    return (settings().camera == CameraView::Fly) && m_view.mouseIsCaptured() && canEdit() &&
           m_editMode == EDIT_IDLE && !m_placing && !m_carrying;
}

// The wheel sets a distance (not the flying speed) while building or carrying.
bool PointEditor::wheelSetsDepth() const
{
    return flyBuilding() || m_carrying;
}

// A mouse button while building in Fly, as in Minecraft: left removes the
// point at the crosshair, right places a new point at the crosshair (the wheel
// sets how far ahead), middle selects the point at the crosshair.
void PointEditor::flyBuildClick(int button)
{
    const int aimed = crosshairPoint();
    if (button == Mouse::Middle)
        selectedCube = aimed;
    else if (button == Mouse::Left && aimed >= 0 && removable(aimed))
    {
        const TrackHistory::Snapshot before = TrackHistory::capture(track(), selectedCube);
        if (TrackInsert::removeAt(track(), aimed))
        {
            m_view.pushHistory(before);
            if (selectedCube == aimed)
                selectedCube = -1;
            else if (selectedCube > aimed)
                --selectedCube;
        }
    }
    else if (button == Mouse::Right)
    {
        updateFlyPlace();
        const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
        CTrack grown = track();
        const int index = TrackInsert::insertNear(grown, m_placeSpot, splineType);
        takeInserted(grown, index); // selected: G moves it, R tilts it
    }
    m_view.sceneChanged();
}

// The wheel while building or carrying in Fly: up pushes the point further away.
void PointEditor::adjustPlaceDepth(float wheelDy)
{
    if (m_carrying)
    {
        // the carried point slides along the line from the eye through it
        const float length =
            sqrtf(m_carryOffset[0] * m_carryOffset[0] + m_carryOffset[1] * m_carryOffset[1] +
                  m_carryOffset[2] * m_carryOffset[2]);
        float wanted = length * powf(1.15f, -wheelDy);
        if (wanted < kPlaceDepthMin)
            wanted = kPlaceDepthMin;
        if (wanted > kPlaceDepthMax)
            wanted = kPlaceDepthMax;
        if (length > 1.0e-4f)
            for (float &v : m_carryOffset)
                v *= wanted / length;
        updateCarry();
        m_view.requestRedraw();
        return;
    }
    m_placeDepth *= powf(1.15f, -wheelDy);
    if (m_placeDepth < kPlaceDepthMin)
        m_placeDepth = kPlaceDepthMin;
    if (m_placeDepth > kPlaceDepthMax)
        m_placeDepth = kPlaceDepthMax;
    m_view.requestRedraw();
}

// Where a point placed in Fly would go: at the crosshair, m_placeDepth ahead
// of the eye; and the spot on the track it would be linked in at.
void PointEditor::updateFlyPlace()
{
    float ex = 0.0f, ey = 0.0f, ez = 0.0f, fx = 0.0f, fy = 0.0f, fz = 0.0f;
    m_cameras.flyCam.position(ex, ey, ez);
    m_cameras.flyCam.forward(fx, fy, fz);
    m_placeSpot =
        held(Pnt3f(ex + fx * m_placeDepth, ey + fy * m_placeDepth, ez + fz * m_placeDepth));
    const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
    m_placeU = TrackInsert::nearest(track(), m_placeSpot, splineType);
}

void PointEditor::endPlacePoint()
{
    m_placing = false;
    m_placeHit = false;
    m_view.requestRedraw();
}

void PointEditor::updatePlaceHover(int mouseX, int mouseY)
{
    const bool was = m_placeHit;
    m_placeHit = false;
    if (lastCamera())
    {
        const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
        float u = 0.0f;
        if (TrackInsert::pick(track(), splineType, *lastCamera(), mouseX, mouseY, 14.0f, u))
        {
            m_placeHit = true;
            m_placeU = u;
            m_placeSpot = track().evaluatePosition(u, splineType);
        }
    }
    if (m_placeHit || was)
        m_view.requestRedraw();
}

// Events while adding a point. True if the event was used; the rest go on
// as usual, so the camera can still be turned and zoomed.
bool PointEditor::placeEvent(const InputEvent &e)
{
    // gave up when Edit goes off or the camera changes to Fly
    if (!canEdit() || settings().camera == CameraView::Fly)
    {
        endPlacePoint();
        return false;
    }
    switch (e.type)
    {
    case InputType::Move:
        updatePlaceHover(e.x, e.y);
        return false; // the handle highlighting still runs
    case InputType::Push: {
        if (e.button != Mouse::Left)
        {
            endPlacePoint();
            return true;
        }
        const int mx = e.x;
        const int my = e.y;
        updatePlaceHover(mx, my);
        if (!m_placeHit)
            return false; // off the track: orbit or pick a point as usual
        const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
        CTrack grown = track();
        const int index = TrackInsert::insertAt(grown, m_placeU, splineType);
        endPlacePoint();
        if (!takeInserted(grown, index))
            return true;
        // the new point is selected: keep it under the mouse while the button is held
        beginEdit(EDIT_DRAG, TransformGizmo::VIEW, mx, my);
        m_editJoinsInsert = true;
        m_view.sceneChanged();
        return true;
    }
    case InputType::KeyDown:
        if (e.key == Key::Escape)
        {
            endPlacePoint();
            return true;
        }
        return false;
    default:
        return false;
    }
}

// Events while a point is being moved or tilted. True if the event was used.
bool PointEditor::editEvent(const InputEvent &e)
{
    if (!hasSelection() || !canEdit())
    {
        endEdit(false);
        return false;
    }
    const bool held = m_editMode == EDIT_DRAG;
    const bool snap = (e.state & Mod::Ctrl) != 0;
    switch (e.type)
    {
    case InputType::Drag:
    case InputType::Move:
        updateEdit(e.x, e.y, snap);
        return true;
    case InputType::Push:
        if (held)
            return true;
        // left click accepts, any other button puts the point back
        endEdit(e.button == Mouse::Left);
        return true;
    case InputType::Release:
        if (held)
            endEdit(true);
        return true;
    case InputType::KeyDown: {
        const int key = e.key;
        if (key == Key::Escape)
        {
            endEdit(false);
            return true;
        }
        if (key == Key::Enter || key == Key::KeypadEnter)
        {
            endEdit(true);
            return true;
        }
        if (!held && (key == 'x' || key == 'y' || key == 'z'))
        {
            // start over from where the point was, held to the new axis
            const int axis = key - 'x';
            const bool plane = (e.state & Mod::Shift) != 0 && m_editMode == EDIT_GRAB;
            const TransformGizmo::Handle wanted = static_cast<TransformGizmo::Handle>(
                (plane ? TransformGizmo::PLANE_YZ : TransformGizmo::AXIS_X) + axis);
            const TransformGizmo::Handle free =
                m_editMode == EDIT_GRAB ? TransformGizmo::VIEW : TransformGizmo::NONE;
            track().points[static_cast<size_t>(selectedCube)] = m_editStart;
            m_editHandle = m_editHandle == wanted ? free : wanted;
            updateEdit(e.x, e.y, snap);
            m_view.requestRedraw();
        }
        return true; // no other key does anything in the middle of an edit
    }
    default:
        return false;
    }
}

// Keys when no edit is in progress. True if the key was used. Which key is
// which command, in Fly and in the other cameras, is in EditKeys.h.
bool PointEditor::editKey(const InputEvent &e)
{
    const EditKeys::Action action =
        EditKeys::forKey(m_view.keys(), e.key, e.state, settings().camera == CameraView::Fly);
    if (action == EditKeys::CAMERA_WORLD || action == EditKeys::CAMERA_TOP ||
        action == EditKeys::CAMERA_TRAIN)
    {
        settings().camera = action == EditKeys::CAMERA_WORLD ? CameraView::World
                            : action == EditKeys::CAMERA_TOP ? CameraView::Top
                                                             : CameraView::Train;
        m_view.cameraChanged();
        m_view.sceneChanged();
        return true;
    }
    if (action == EditKeys::TOGGLE_EDIT)
    {
        // F4: show or hide the control points and their editing, as the Edit
        // button does; whatever is in progress is kept first
        finishEdits();
        settings().edit = !settings().edit;
        m_view.sceneChanged();
        return true;
    }
    if (action == EditKeys::NONE || !canEdit())
        return false;
    if (action == EditKeys::UNDO)
    {
        m_view.undoEdit();
        return true;
    }
    if (action == EditKeys::REDO)
    {
        m_view.redoEdit();
        return true;
    }
    if (action == EditKeys::PICK_POINT)
    {
        // C: select the point at the crosshair in Fly, else under the mouse
        // (the middle button's job, for a touchpad that has none)
        selectedCube = pointUnderMouse(e.x, e.y);
        m_view.sceneChanged();
        return true;
    }
    if (action == EditKeys::ADD_POINT)
    {
        // no selection needed: the new point goes where the track is clicked
        beginPlacePoint();
        return true;
    }
    // In Fly, G picks up a point to carry along with the view (the view does
    // not stop), and G again puts it down.
    if (action == EditKeys::GRAB && settings().camera == CameraView::Fly)
    {
        if (m_carrying)
            endCarry(true);
        else
            beginCarry();
        return true;
    }
    if (!hasSelection())
        return false;

    switch (action)
    {
    case EditKeys::GRAB:
        if (!lastCamera())
            return false;
        beginEdit(EDIT_GRAB, TransformGizmo::VIEW, e.x, e.y);
        return true;
    case EditKeys::TILT:
        if (!lastCamera())
            return false;
        beginEdit(EDIT_ROTATE, TransformGizmo::NONE, e.x, e.y);
        return true;
    case EditKeys::REMOVE:
        m_view.removePoint();
        return true;
    default:
        return false;
    }
}

void PointEditor::paintHandles(EditOverlay::Painter &painter)
{
    if (!handlesShown())
        return;
    const ControlPoint &point = track().points[static_cast<size_t>(selectedCube)];
    const float position[3] = {point.pos.x, point.pos.y, point.pos.z};
    m_gizmoSize = TransformGizmo::worldSize(*lastCamera(), position, 90.0f);
    const bool modal = m_editMode == EDIT_GRAB || m_editMode == EDIT_ROTATE;
    TransformGizmo::draw(painter, position, m_gizmoSize,
                         m_editMode == EDIT_IDLE ? m_hoverHandle : m_editHandle, modal);
}

// A white box round the control point at p: the one a left click removes.
static void paintPointBox(EditOverlay::Painter &painter, const Pnt3f &p)
{
    const float e = 2.6f; // a little larger than the point's cube
    const ui::Color white = EditOverlay::colour(1.0f, 1.0f, 1.0f);
    const auto corner = [&](int x, int y, int z, float out[3]) {
        out[0] = p.x + static_cast<float>(x) * e;
        out[1] = p.y + static_cast<float>(y) * e;
        out[2] = p.z + static_cast<float>(z) * e;
    };
    // the top and bottom squares, then the four upright edges
    const int round[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    float from[3], to[3];
    for (int y = -1; y <= 1; y += 2)
        for (int i = 0; i < 4; ++i)
        {
            corner(round[i][0], y, round[i][1], from);
            corner(round[(i + 1) % 4][0], y, round[(i + 1) % 4][1], to);
            painter.line(from, to, 2.0f, white);
        }
    for (const int *c : round)
    {
        corner(c[0], -1, c[1], from);
        corner(c[0], 1, c[1], to);
        painter.line(from, to, 2.0f, white);
    }
}

void PointEditor::paintPlacing(EditOverlay::Painter &painter, bool building, int aimed)
{
    // building in Fly: a ghost point where a right click would put one, and a
    // white box on the point a left click would remove
    if (building)
        updateFlyPlace();
    if (aimed >= 0)
        paintPointBox(painter, track().points[static_cast<size_t>(aimed)].pos);
    // adding a point: a marker where it would go, drawn over everything
    if ((m_placing && canEdit() && m_placeHit) || building)
        layOutPlaceMarker(painter, building);
}

// The dot where a new point would go.
void PointEditor::layOutPlaceMarker(EditOverlay::Painter &painter, bool building) const
{
    // In Fly the dot is off the track: a line shows where it joins the
    // track, and a nearer dot is drawn bigger, to judge the distance.
    const ui::Color yellow = EditOverlay::colour(1.0f, 0.85f, 0.1f);
    const float spot[3] = {m_placeSpot.x, m_placeSpot.y, m_placeSpot.z};
    float dotSize = 10.0f;
    if (building)
    {
        const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
        const Pnt3f joint = track().evaluatePosition(m_placeU, splineType);
        const float to[3] = {joint.x, joint.y, joint.z};
        painter.line(spot, to, 2.0f, yellow);
        dotSize = 600.0f / m_placeDepth;
        if (dotSize < 6.0f)
            dotSize = 6.0f;
        if (dotSize > 24.0f)
            dotSize = 24.0f;
    }
    painter.dot(spot, dotSize + 5.0f, EditOverlay::colour(0.05f, 0.05f, 0.05f), false);
    painter.dot(spot, dotSize, yellow, false);
}

static const char *cameraTitle(CameraView camera)
{
    switch (camera)
    {
    case CameraView::Top:
        return "Top Orthographic";
    case CameraView::Train:
        return "Train Camera";
    case CameraView::Chase:
        return "Chase Camera";
    case CameraView::Fly:
        return "Fly Camera";
    default:
        return "User Perspective";
    }
}

// One line about what the view is doing. building: in Fly, with `aimed` the
// point at the crosshair (or -1).
std::string PointEditor::statusLine(bool building, int aimed) const
{
    char text[200] = "";
    const char *camera = cameraTitle(settings().camera);
    // the keys as set in Options > Controls
    const auto keyOf = [this](KeyBinds::Action action) { return m_view.keys().keyText(action); };
    const std::string grabKey = keyOf(KeyBinds::Action::Grab);
    if (m_carrying && hasSelection())
    {
        const float away =
            sqrtf(m_carryOffset[0] * m_carryOffset[0] + m_carryOffset[1] * m_carryOffset[1] +
                  m_carryOffset[2] * m_carryOffset[2]);
        snprintf(text, sizeof(text),
                 "Carry point %d: %.1f away   [Wheel] nearer / farther   [%s] or [Left] put down   "
                 "[Esc] put back",
                 selectedCube, static_cast<double>(away), grabKey.c_str());
    }
    else if (building && aimed >= 0)
        snprintf(text, sizeof(text),
                 "Point %d   [Left] remove   [Middle / %s] select   [%s] carry   "
                 "[Right] place a point %.1f ahead",
                 aimed, keyOf(KeyBinds::Action::Pick).c_str(), grabKey.c_str(),
                 static_cast<double>(m_placeDepth));
    else if (building)
        snprintf(text, sizeof(text),
                 "%s  |  [Right] place a point %.1f ahead   [Wheel] nearer / farther", camera,
                 static_cast<double>(m_placeDepth));
    else if (m_placing && canEdit())
        snprintf(text, sizeof(text), "Add point: %s   [Esc] cancel",
                 m_placeHit ? "click to put it here, hold to drag it"
                            : "point at the track where it should go");
    else if (canEdit() && hasSelection()) // (else the hotbar already shows the camera)
    {
        const ControlPoint &point = track().points[static_cast<size_t>(selectedCube)];
        const char *axes[8] = {"",       " along X", " along Y", " along Z",
                               " in YZ", " in XZ",   " in XY",   ""};
        if (m_editMode == EDIT_GRAB || m_editMode == EDIT_DRAG)
            snprintf(text, sizeof(text), "Move%s   D: %.2f  %.2f  %.2f   [X/Y/Z] axis  [Ctrl] snap",
                     axes[m_editHandle], static_cast<double>(point.pos.x - m_editStart.pos.x),
                     static_cast<double>(point.pos.y - m_editStart.pos.y),
                     static_cast<double>(point.pos.z - m_editStart.pos.z));
        else if (m_editMode == EDIT_ROTATE)
            snprintf(text, sizeof(text),
                     "Tilt%s   up: %.2f  %.2f  %.2f   [X/Y/Z] axis  [Ctrl] snap",
                     axes[m_editHandle], static_cast<double>(point.orient.x),
                     static_cast<double>(point.orient.y), static_cast<double>(point.orient.z));
        else
            snprintf(text, sizeof(text),
                     "%s  |  Point %d   %.1f  %.1f  %.1f   [%s] move  [%s] tilt", camera,
                     selectedCube, static_cast<double>(point.pos.x),
                     static_cast<double>(point.pos.y), static_cast<double>(point.pos.z),
                     grabKey.c_str(), keyOf(KeyBinds::Action::Tilt).c_str());
    }
    return text;
}
