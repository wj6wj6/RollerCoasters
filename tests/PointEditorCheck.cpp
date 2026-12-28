// Drives the control point editing (PointEditor) with the events the window sends, in a view
// without a window: selecting and dragging a point, G and Esc, tilting, one undo step for each
// change, adding a point on the track, and in Fly building at the crosshair and carrying a
// point along with the view.
#include "EditRules.h"
#include "PointEditor.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Expect.h"
#include "TestSceneView.h"
#include "TestViewport.h"

namespace
{
class TestView final : public TestSceneView
{
  public:
    TestView()
    {
        m_settings.edit = true;
        m_settings.camera = CameraView::World;
        // near enough to click the starter track's points
        cameras.arcball.setup(this, 60.0f, 150.0f, 0.2f, 0.4f, 0.0f);
    }
    void undoEdit() override
    {
        history.undo(m_track, editor.selectedCube);
    }
    void redoEdit() override
    {
        history.redo(m_track, editor.selectedCube);
    }

    // A frame: the camera is remembered and the handles laid out.
    void frame()
    {
        drawFrame();
        aids.clear();
        EditOverlay::Painter painter(*cameras.lastCamera(), aids);
        editor.paintHandles(painter);
    }
    // As TrainView hands an event on: an edit in progress first.
    bool send(const InputEvent &e)
    {
        if (editor.editInProgress(e))
            return true;
        if (e.type == InputType::Push)
            return editor.pushEvent(e);
        return e.type == InputType::KeyDown && editor.editKey(e);
    }
    // The window pixel a world position is drawn at.
    void pixelOf(const Pnt3f &p, int &x, int &y) const
    {
        const float at[3] = {p.x, p.y, p.z};
        float sx = 0.0f, sy = 0.0f;
        expect(TransformGizmo::project(*cameras.lastCamera(), at, sx, sy),
               "the point is in front of the camera");
        x = static_cast<int>(std::lround(sx));
        y = static_cast<int>(std::lround(sy));
    }

    EditRules *rules() const override
    {
        return m_rules;
    }

    std::vector<ui::Vertex> aids;
    PointEditor editor{*this, cameras};
    EditRules *m_rules = nullptr; // (none: everything may be edited)
};

// Only one point may be moved, none lower than `floor`, and none put in
// (without `room`) or taken away.
class TestRules final : public EditRules
{
  public:
    bool movable(int point) const override
    {
        return point == only;
    }
    bool mayInsert(int, std::string &why) const override
    {
        why = "no more points";
        return room;
    }
    bool mayRemove(int, std::string &why) const override
    {
        why = "it is needed";
        return false;
    }
    Pnt3f held(const Pnt3f &position) const override
    {
        return Pnt3f(position.x, std::fmax(position.y, floor), position.z);
    }
    void refused(const std::string &why) override
    {
        said = why;
    }
    int only = 1;
    bool room = false;
    float floor = 0.0f;
    std::string said;
};

bool samePlace(const Pnt3f &a, const Pnt3f &b, float within = 1.0e-4f)
{
    return std::fabs(a.x - b.x) <= within && std::fabs(a.y - b.y) <= within &&
           std::fabs(a.z - b.z) <= within;
}

void checkWorld()
{
    TestView view;
    PointEditor &editor = view.editor;
    expect(!view.send(mouseEvent(InputType::Push, 400, 300, Mouse::Left)),
           "before the first frame a click selects nothing");
    view.frame();
    const Pnt3f start = view.m_track.points[0].pos;
    int x = 0, y = 0;
    view.pixelOf(start, x, y);

    // drag the point itself, parallel to the screen
    expect(view.send(mouseEvent(InputType::Push, x, y, Mouse::Left)) && editor.selectedCube == 0,
           "a click on a point selects it");
    expect(view.send(mouseEvent(InputType::Drag, x + 40, y)), "the drag belongs to the point");
    view.send(mouseEvent(InputType::Release, x + 40, y, Mouse::Left));
    int movedX = 0, movedY = 0;
    view.pixelOf(view.m_track.points[0].pos, movedX, movedY);
    expect(std::abs(movedX - (x + 40)) <= 1 && std::abs(movedY - y) <= 1,
           "a dragged point stays under the mouse");
    expect(!editor.editing() && view.steps == 1, "the drag is one undo step");
    view.send(keyEvent(InputType::KeyDown, 'z', Mod::Ctrl));
    expect(samePlace(view.m_track.points[0].pos, start), "Ctrl + Z puts it back");

    // a click that moves nothing is no step
    view.frame();
    view.send(mouseEvent(InputType::Push, x, y, Mouse::Left));
    view.send(mouseEvent(InputType::Release, x, y, Mouse::Left));
    expect(view.steps == 1, "selecting alone is not an undo step");
    view.frame();
    expect(!view.aids.empty(), "the selected point has its handles");

    // G follows the mouse without a button; Esc puts the point back
    InputEvent grab = keyEvent(InputType::KeyDown, 'g');
    grab.x = x;
    grab.y = y;
    expect(view.send(grab) && editor.editing(), "G starts moving");
    view.send(mouseEvent(InputType::Move, x + 60, y + 20));
    expect(!samePlace(view.m_track.points[0].pos, start), "G: the point follows the mouse");
    view.send(keyEvent(InputType::KeyDown, Key::Escape));
    expect(!editor.editing() && samePlace(view.m_track.points[0].pos, start) && view.steps == 1,
           "Esc puts it back, no undo step");

    // held to the x axis, then accepted
    view.send(grab);
    InputEvent axis = keyEvent(InputType::KeyDown, 'x');
    axis.x = x;
    axis.y = y;
    view.send(axis);
    view.send(mouseEvent(InputType::Move, x + 60, y + 20));
    view.send(keyEvent(InputType::KeyDown, Key::Enter));
    const Pnt3f along = view.m_track.points[0].pos;
    expect(std::fabs(along.x - start.x) > 0.5f && std::fabs(along.y - start.y) < 1.0e-3f &&
               std::fabs(along.z - start.z) < 1.0e-3f && view.steps == 2,
           "G then X moves along x alone; Enter keeps it, one undo step");

    // R turns it with the mouse going round it, where it is
    view.frame();
    view.pixelOf(along, x, y);
    const Pnt3f upright = view.m_track.points[0].orient;
    InputEvent tilt = keyEvent(InputType::KeyDown, 'r');
    tilt.x = x + 60;
    tilt.y = y;
    expect(view.send(tilt) && editor.editing(), "R starts tilting");
    view.send(mouseEvent(InputType::Move, x + 40, y + 40));
    expect(!samePlace(view.m_track.points[0].orient, upright, 0.1f) &&
               samePlace(view.m_track.points[0].pos, along),
           "R: the point turns and stays where it is");
    view.send(keyEvent(InputType::KeyDown, Key::Escape));
    expect(!editor.editing() && samePlace(view.m_track.points[0].orient, upright) &&
               view.steps == 2,
           "Esc turns it back, no undo step");
    view.send(tilt);
    view.send(mouseEvent(InputType::Move, x + 40, y + 40));
    view.send(keyEvent(InputType::KeyDown, Key::Enter));
    expect(!samePlace(view.m_track.points[0].orient, upright, 0.1f) && view.steps == 3,
           "Enter keeps the tilt, one undo step");

    // Shift + D, then a click on the track
    const size_t count = view.m_track.points.size();
    view.send(keyEvent(InputType::KeyDown, 'd', Mod::Shift));
    expect(editor.editing(), "Shift + D waits for a click on the track");
    view.pixelOf(view.m_track.evaluatePosition(1.5f), x, y);
    view.send(mouseEvent(InputType::Push, x, y, Mouse::Left));
    expect(view.m_track.points.size() == count + 1 && editor.hasSelection(),
           "the click adds a point and selects it");
    view.send(mouseEvent(InputType::Drag, x + 10, y));
    view.send(mouseEvent(InputType::Release, x + 10, y, Mouse::Left));
    expect(view.steps == 4, "adding and dragging the new point is one undo step");

    view.send(keyEvent(InputType::KeyDown, Key::Delete));
    expect(view.removed == 1, "Delete removes the selected point");
    view.m_settings.camera = CameraView::Train;
    expect(!editor.canEdit() && !view.send(grab), "no editing from the train");
}

void checkFly()
{
    TestView view;
    PointEditor &editor = view.editor;
    view.m_settings.camera = CameraView::Fly;
    view.captured = true;
    const Pnt3f target = view.m_track.points[0].pos;
    // 40 in front of the point, looking straight at it (yaw 0 looks down -z)
    view.cameras.flyCam.setPose(target.x, target.y, target.z + 40.0f, 0.0f, 0.0f);
    view.frame();
    expect(editor.flyBuilding() && editor.wheelSetsDepth(), "Fly with Edit on builds");
    expect(editor.crosshairPoint() == 0, "the point ahead is at the crosshair");

    editor.flyBuildClick(Mouse::Middle);
    expect(editor.selectedCube == 0, "middle selects it");
    const size_t count = view.m_track.points.size();
    editor.flyBuildClick(Mouse::Right);
    expect(view.m_track.points.size() == count + 1 && view.steps == 1,
           "right places a point, one undo step");
    expect(samePlace(view.m_track.points[static_cast<size_t>(editor.selectedCube)].pos,
                     Pnt3f(target.x, target.y, target.z + 10.0f), 1.0e-2f),
           "30 ahead of the eye, and selected");
    view.undoEdit();

    // G carries the point along with the view
    view.frame();
    view.send(keyEvent(InputType::KeyDown, 'g'));
    const int carried = editor.selectedCube;
    expect(editor.editing() && !editor.flyBuilding() && carried >= 0, "G picks it up");
    view.cameras.flyCam.setPose(target.x + 25.0f, target.y, target.z + 40.0f, 0.0f, 0.0f);
    editor.followCamera();
    expect(samePlace(view.m_track.points[static_cast<size_t>(carried)].pos,
                     Pnt3f(target.x + 25.0f, target.y, target.z), 1.0e-2f),
           "it goes where the view goes");
    view.send(wheelEvent(0.0f, -2.0f));
    expect(view.m_track.points[static_cast<size_t>(carried)].pos.z < target.z - 1.0f,
           "the wheel pushes it further away");
    view.send(keyEvent(InputType::KeyDown, Key::Escape));
    expect(!editor.editing() &&
               samePlace(view.m_track.points[static_cast<size_t>(carried)].pos, target) &&
               view.steps == 1,
           "Esc puts it back, no undo step");
    view.frame();
    view.cameras.flyCam.setPose(target.x, target.y, target.z + 40.0f, 0.0f, 0.0f);
    view.frame();
    view.send(keyEvent(InputType::KeyDown, 'g'));
    view.cameras.flyCam.setPose(target.x, target.y + 5.0f, target.z + 40.0f, 0.0f, 0.0f);
    editor.followCamera();
    view.send(mouseEvent(InputType::Push, 400, 300, Mouse::Left));
    expect(!editor.editing() && view.steps == 2, "a left click puts it down, one undo step");

    // left removes the point at the crosshair, but not one of the last four
    view.frame();
    editor.flyBuildClick(Mouse::Left);
    expect(view.m_track.points.size() == count && view.steps == 2, "a track keeps four points");
    editor.flyBuildClick(Mouse::Right);
    view.frame();
    editor.flyBuildClick(Mouse::Left);
    expect(view.m_track.points.size() == count && view.steps == 4,
           "left removes the point at the crosshair, one undo step");
}

// The track trials' rules (EditRules): what they do not allow does not
// happen, and is no undo step.
void checkRules()
{
    TestView view;
    TestRules rules;
    view.m_rules = &rules;
    PointEditor &editor = view.editor;
    view.frame();
    int x = 0, y = 0;
    view.pixelOf(view.m_track.points[0].pos, x, y);
    view.send(mouseEvent(InputType::Push, x, y, Mouse::Left));
    view.send(mouseEvent(InputType::Release, x, y, Mouse::Left));
    expect(editor.selectedCube < 0 && !editor.allowed(0), "a fixed point is not picked");
    view.pixelOf(view.m_track.points[1].pos, x, y);
    rules.floor = view.m_track.points[1].pos.y - 1.0f;
    view.send(mouseEvent(InputType::Push, x, y, Mouse::Left));
    expect(editor.selectedCube == 1, "one that may be moved is");
    view.send(mouseEvent(InputType::Drag, x, y + 120));
    view.send(mouseEvent(InputType::Release, x, y + 120, Mouse::Left));
    expect(std::fabs(view.m_track.points[1].pos.y - rules.floor) < 1.0e-4f && view.steps == 1,
           "and is held where the rules let it go");
    expect(!editor.removable(1) && rules.said == "it is needed", "why it may not be removed");

    // building in Fly: the click is refused, the track as it was
    const size_t count = view.m_track.points.size();
    editor.selectedCube = -1;
    view.m_settings.camera = CameraView::Fly;
    view.cameraChanged();
    view.frame();
    editor.flyBuildClick(Mouse::Right);
    expect(view.m_track.points.size() == count && view.steps == 1 && rules.said == "no more points",
           "no point is added, and it says why");
    rules.room = true;
    rules.floor = 400.0f;
    editor.flyBuildClick(Mouse::Right);
    expect(view.m_track.points.size() == count + 1 && editor.selectedCube >= 0 &&
               view.m_track.points[static_cast<size_t>(editor.selectedCube)].pos.y == rules.floor,
           "a new point is put where the rules let it be");
}
} // namespace

int main()
{
    checkWorld();
    checkFly();
    checkRules();
    if (failures > 0)
        std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
