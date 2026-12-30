// The cameras to choose from (SceneCameras) without a window: Fly takes over where the last
// camera saw from, the Top view looks straight down, the rider's head and the Chase camera turn
// with a drag and look ahead again with R, and the Chase camera follows behind the train and
// stays out of the blocks.
#include "SceneCameras.h"

#include <cmath>
#include <cstdio>

#include "Expect.h"
#include "TestSceneView.h"
#include "TestViewport.h"

namespace
{
// Where a view is seen from, and which way it looks.
struct Seen
{
    Pnt3f eye;
    Pnt3f forward;
};

Seen seenFrom(const CameraMatrices &camera)
{
    float inverse[16];
    if (!invert(camera.view, inverse))
        identity(inverse);
    return {Pnt3f(inverse[12], inverse[13], inverse[14]),
            Pnt3f(-inverse[8], -inverse[9], -inverse[10])};
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

Seen choose(TestSceneView &view, CameraView camera)
{
    view.m_settings.camera = camera;
    view.cameraChanged();
    return seenFrom(view.drawFrame());
}

void checkFlyTakesOver()
{
    TestSceneView view;
    expect(view.cameras.lastCamera() == nullptr, "no last camera before the first frame");
    const Seen world = choose(view, CameraView::World);
    expect(view.cameras.lastCamera() != nullptr, "the frame's camera is remembered");
    const Seen fly = choose(view, CameraView::Fly);
    expect(apart(world.eye, fly.eye) < 0.05f && apart(world.forward, fly.forward) < 0.01f,
           "World to Fly: the view does not jump");

    view.captured = true;
    choose(view, CameraView::Top);
    expect(!view.captured, "leaving Fly frees the mouse");
    const TransformGizmo::Camera &top = *view.cameras.lastCamera();
    const float low[3] = {20.0f, 0.0f, 10.0f}, high[3] = {20.0f, 50.0f, 10.0f};
    const float east[3] = {60.0f, 0.0f, 10.0f}, south[3] = {20.0f, 0.0f, 50.0f};
    float x[4] = {}, y[4] = {};
    TransformGizmo::project(top, low, x[0], y[0]);
    TransformGizmo::project(top, high, x[1], y[1]);
    TransformGizmo::project(top, east, x[2], y[2]);
    TransformGizmo::project(top, south, x[3], y[3]);
    expect(std::fabs(x[0] - x[1]) < 0.01f && std::fabs(y[0] - y[1]) < 0.01f && x[2] > x[0] + 1.0f &&
               std::fabs(y[3] - y[0]) > 1.0f,
           "Top is a map: height does not show, x across and z up the window");
    const Seen above = choose(view, CameraView::Fly);
    expect(above.eye.y > 50.0f && above.forward.y < -0.99f, "Top to Fly: from above, looking down");

    view.cameras.setFieldOfView(100.0f);
    const CameraMatrices wide = view.drawFrame();
    expect(std::fabs(wide.projection[5] - 1.0f / std::tan(50.0f * 3.14159265f / 180.0f)) < 1.0e-3f,
           "the FOV slider reaches the Fly camera");

    // a panel over the right two fifths: what was in the middle of the window is in the middle
    // of the rest, a tenth to the left for each fifth, as high and as large as before
    view.cameras.setFieldOfView(70.0f);
    const Seen now = seenFrom(view.drawFrame());
    const float ahead[3] = {now.eye.x + now.forward.x * 40.0f, now.eye.y + now.forward.y * 40.0f,
                            now.eye.z + now.forward.z * 40.0f};
    float beforeX = 0.0f, beforeY = 0.0f, afterX = 0.0f, afterY = 0.0f;
    TransformGizmo::project(*view.cameras.lastCamera(), ahead, beforeX, beforeY);
    view.cameras.coverRight(0.4f);
    const Seen covered = seenFrom(view.drawFrame());
    TransformGizmo::project(*view.cameras.lastCamera(), ahead, afterX, afterY);
    const auto width = static_cast<float>(view.viewWidth());
    expect(std::fabs(beforeX - width * 0.5f) < 1.0f && std::fabs(afterX - width * 0.3f) < 1.0f &&
               std::fabs(afterY - beforeY) < 0.5f && apart(now.eye, covered.eye) < 1.0e-4f,
           "covered on the right, the view moves over without being seen from elsewhere");
    view.cameras.coverRight(0.0f);
}

void checkRide()
{
    TestSceneView view;
    SceneCameras &cameras = view.cameras;
    const Seen ahead = choose(view, CameraView::Train);
    expect(apart(ahead.eye, cameras.trainPosition()) < 6.0f, "Train rides at the front");
    expect(cameras.turningLook() == &cameras.headLook, "a drag turns the rider's head");
    cameras.handleTrainLook(mouseEvent(InputType::Push, 400, 300, Mouse::Left));
    expect(cameras.headDragging(), "the drag has begun");
    cameras.handleTrainLook(mouseEvent(InputType::Drag, 600, 300));
    cameras.handleTrainLook(mouseEvent(InputType::Release, 600, 300, Mouse::Left));
    const Seen aside = seenFrom(view.drawFrame());
    expect(!cameras.headDragging() && apart(ahead.forward, aside.forward) > 0.3f &&
               apart(ahead.eye, aside.eye) < 1.0e-3f,
           "dragged: another way from the same seat");
    expect(cameras.handleTrainLook(keyEvent(InputType::KeyDown, 'r')) == 1, "R is taken");
    expect(apart(ahead.forward, seenFrom(view.drawFrame()).forward) < 1.0e-3f,
           "and looks ahead again");

    const Seen behind = choose(view, CameraView::Chase);
    expect(cameras.turningLook() == &cameras.chaseLook, "Chase: a drag swings the camera");
    const Pnt3f train = cameras.trainPosition();
    expect(apart(behind.eye, train) > 6.0f && behind.eye.y > train.y,
           "Chase is behind and above the train");
    view.blocked = [&train](const Pnt3f &p) { return p.y > train.y + 7.0f; };
    Seen under = behind;
    for (int frame = 0; frame < 300; ++frame)
    {
        view.seconds += 1.0f / 60.0f;
        under = seenFrom(view.drawFrame());
    }
    expect(under.eye.y < behind.eye.y - 0.5f && under.eye.y < train.y + 7.0f,
           "a roof over the track brings it down under it");
}
} // namespace

int main()
{
    checkFlyTakesOver();
    checkRide();
    if (failures > 0)
        std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
