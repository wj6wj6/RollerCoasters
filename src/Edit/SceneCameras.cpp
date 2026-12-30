/************************************************************************
     File:        SceneCameras.cpp

     Comment:     See SceneCameras.h.

*************************************************************************/
#include "SceneCameras.h"

#include <algorithm>
#include <cmath>

#include "KeyBinds.h"
#include "SceneSettings.h"
#include "TourShow.h"
#include "TrackRenderer.H"
#include "TrainModel.h"
#include "Utilities/Platform.H"
#include "WorldShape.h"

// The World camera's start: this far away with a 40 degree view frames the
// editor's island; a wider view starts as much closer. The scenery island is
// WorldShape::kScale times wider, so the camera starts that much further out
// (a little more, for the mountains in front).
static const float worldStartDistance = 250.0f;
static const float sceneryStartDistance = 750.0f;
static const float worldStartFieldOfView = 40.0f;
// The lowest the observer camera can fly. Tracks may dive below the floor at
// y = 0 (into the sea, say), so the camera can follow them well under it.
static const float flyLowest = -200.0f;

// The Top view frames the whole scenery, both the main island and the
// north-east land across the strait, or the editor's island. The scenery
// spans the same range along x as along -z (the north-east land is on the
// diagonal), from the main island's far shore to the land grid's edge.
static const float kSceneryLow = -WorldShape::kIslandReach;
static const float kSceneryHigh = WorldShape::kNorthEastX + WorldShape::kNorthEastRadius + 20.0f;

void SceneCameras::setup()
{
    placeArcball(worldStartDistance);
    flyCam.setup(&m_view, m_fieldOfView);
    flyCam.setGround(flyLowest - FlyCam::minHeight); // the eye stays minHeight above it
}

//************************************************************************
//
// * Reset the camera to look at the world
//========================================================================
void SceneCameras::resetArcball()
{
    placeArcball(settings().scenery ? sceneryStartDistance : worldStartDistance);
}

void SceneCameras::placeArcball(float start)
{
    // Set up the camera to look at the world
    // these parameters might seem magical, and they kindof are
    // a little trial and error goes a long way
    const float halfAngle = 3.14159265f / 360.0f;
    const float distance =
        start * tanf(worldStartFieldOfView * halfAngle) / tanf(m_fieldOfView * halfAngle);
    arcball.setup(&m_view, m_fieldOfView, distance, .2f, .4f, 0);
}

//************************************************************************
//
// * The FOV slider: one field of view for every perspective camera (the Top
//   camera is orthographic)
//========================================================================
void SceneCameras::setFieldOfView(float degrees)
//========================================================================
{
    m_fieldOfView = degrees;
    arcball.setFieldOfView(degrees);
    flyCam.setFieldOfView(degrees);
    m_view.requestRedraw();
}

//************************************************************************
//
// * Start the observer camera exactly where the last frame not drawn by Fly
//   was seen from (World, Train or Chase), so switching to Fly does not
//   jump. The view keeps its direction; only a banked train view loses its
//   roll, since Fly keeps the horizon level.
//========================================================================
void SceneCameras::placeFlyCamAtCurrentView()
//========================================================================
{
    if (!m_flyHandoverValid)
    {
        placeFlyCamAtWorldView();
        return;
    }
    if (m_flyHandoverTop)
    {
        // The Top view has no eye point: look straight down from the height
        // at which the same width of ground fills the view.
        const int w = m_view.viewWidth(), h = m_view.viewHeight();
        const float aspect = h > 0 ? static_cast<float>(w) / static_cast<float>(h) : 1.0f;
        const float half = topViewHalf();
        const float halfHeight = aspect >= 1.0f ? half : half / aspect;
        const float height = halfHeight / tanf(m_fieldOfView * 3.14159265f / 360.0f);
        float centreX, centreZ;
        topViewCentre(centreX, centreZ);
        flyCam.setPose(centreX, height, centreZ, 0.0f, -89.0f);
    }
    else
    {
        float view[16];
        for (int i = 0; i < 16; ++i)
            view[i] = static_cast<float>(m_flyHandover[i]);
        flyCam.setFromViewMatrix(view);
    }
    m_view.requestRedraw();
}

//************************************************************************
//
// * Start the observer camera where the world camera currently looks from
//========================================================================
void SceneCameras::placeFlyCamAtWorldView()
//========================================================================
{
    CameraMatrices world;
    arcball.matrices(world);
    flyCam.setFromViewMatrix(world.view); // the same field of view: no correction
    m_view.requestRedraw();
}

//========================================================================
void SceneCameras::cameraChanged()
//========================================================================
{
    // Each ride starts looking ahead, and the Chase camera from behind.
    m_headDragging = false;
    headLook.reset();
    chaseLook.reset();
    if (settings().camera == CameraView::Chase)
    {
        m_chase.reset();
        m_chaseFrontKnown = false;
        m_chaseSpeed = 0;
    }
    if (settings().camera != CameraView::Fly)
    {
        m_view.setMouseCaptured(false);
        flyCam.stop();
        return;
    }
    placeFlyCamAtCurrentView();
}

//========================================================================
void SceneCameras::recenterHead()
//========================================================================
{
    headLook.reset();
    chaseLook.reset();
    m_view.requestRedraw();
}

//========================================================================
HeadLook *SceneCameras::turningLook()
//========================================================================
{
    if (settings().camera == CameraView::Train)
        return &headLook;
    if (settings().camera == CameraView::Chase)
        return &chaseLook;
    return nullptr;
}

//************************************************************************
//
// * Mouse input for the Train and Chase cameras: any drag turns the
//   rider's head, or swings the Chase camera round the train as a block
//   game's third person view (F5) turns round the player; a double click,
//   R or Home looks ahead from behind again. Control points are hidden
//   while riding, so clicks never pick them. Returns 1 when the event was
//   used.
//========================================================================
int SceneCameras::handleTrainLook(const InputEvent &e)
//========================================================================
{
    switch (e.type)
    {
    case InputType::Push:
        if (e.button == Mouse::Middle)
            break;
        if (e.clicks)
        {
            recenterHead();
            m_headDragging = false;
            // The next press starts a new drag rather than counting as a third click.
            platform::forgetClick();
            return 1;
        }
        m_headDragging = true;
        m_headDragX = e.x;
        m_headDragY = e.y;
        return 1;
    case InputType::Drag:
        if (!m_headDragging)
            break;
        if (HeadLook *look = turningLook())
            look->drag((float)(e.x - m_headDragX), (float)(e.y - m_headDragY));
        m_headDragX = e.x;
        m_headDragY = e.y;
        m_view.requestRedraw();
        return 1;
    case InputType::Release:
        if (!m_headDragging)
            break;
        m_headDragging = false;
        return 1;
    case InputType::KeyDown:
        // R (or Home) looks ahead again, or the keys set in Controls
        if (m_view.keys().matches(KeyBinds::Action::LookAhead, e))
        {
            recenterHead();
            return 1;
        }
        break;
    default:
        break;
    }
    return 0;
}

//========================================================================
Pnt3f SceneCameras::trainPosition() const
//========================================================================
{
    if (track().points.size() < 4)
        return Pnt3f(0, 0, 0);
    const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
    return track().evaluatePosition(track().trainU, splineType);
}

// With either renderer, once the frame's camera is worked out.
void SceneCameras::frameDrawn(const double view[16], const double projection[16])
{
    std::copy(view, view + 16, m_last.view);
    std::copy(projection, projection + 16, m_last.projection);
    m_last.viewport[0] = 0;
    m_last.viewport[1] = 0;
    m_last.viewport[2] = m_view.viewWidth();
    m_last.viewport[3] = m_view.viewHeight();
    m_lastValid = true;

    // Remember the last frame a camera other than Fly drew, for switching to
    // Fly.
    if (settings().camera != CameraView::Fly)
    {
        std::copy(view, view + 16, m_flyHandover);
        m_flyHandoverTop = settings().camera == CameraView::Top;
        m_flyHandoverValid = true;
    }
}

// Half the shorter side of the Top view.
float SceneCameras::topViewHalf() const
{
    return settings().scenery ? (kSceneryHigh - kSceneryLow) * 0.5f : 110.0f;
}

// The ground the Top view centres on.
void SceneCameras::topViewCentre(float &x, float &z) const
{
    const float middle = settings().scenery ? (kSceneryHigh + kSceneryLow) * 0.5f : 0.0f;
    x = middle;
    z = -middle;
}

// The Auto Ride's rider glances aside and tips their head, by the show's time.
static float showGlance(float story)
{
    const float chase =
        TourShow::fade(story, 33.95f, 34.65f) - TourShow::fade(story, 35.1f, 35.85f);
    const float blast = TourShow::fade(story, 35.85f, 36.5f) - TourShow::fade(story, 36.5f, 37.35f);
    return -3.6f * chase - 5.6f * blast +
           7.5f * (TourShow::fade(story, 39.3f, 40.3f) - TourShow::fade(story, 40.42f, 41.55f));
}

static float showPitch(float story)
{
    return (-3.6f +
            7.5f * (TourShow::fade(story, 89.4f, 90.65f) - TourShow::fade(story, 94.1f, 95.5f)) +
            6 * TourShow::fade(story, 103, 109) +
            5 * (TourShow::fade(story, 39.6f, 41.4f) - TourShow::fade(story, 41.55f, 42.9f)) +
            5 * (TourShow::fade(story, 75, 78) - TourShow::fade(story, 81, 84)));
}

// The view matrix from eye towards at.
static void lookFrom(const Pnt3f &eye, const Pnt3f &at, const Pnt3f &up, float director,
                     float view[16])
{
    const float from[3] = {eye.x, eye.y, eye.z};
    Pnt3f target = at;
    const auto offset = TourShow::framing(director);
    if (offset.right != 0 || offset.up != 0)
    {
        const Pnt3f forward = at + eye * -1.f;
        Pnt3f right = forward * up;
        right.normalize();
        const Pnt3f vertical = right * forward;
        target = at + (forward * up) * offset.right + vertical * offset.up;
    }
    const float to[3] = {target.x, target.y, target.z};
    const float skyUp[3] = {up.x, up.y, up.z};
    lookAt(from, to, skyUp, view);
}

//************************************************************************
//
// * The selected camera's projection and view matrices
//========================================================================
void SceneCameras::cameraMatrices(CameraMatrices &result)
//========================================================================
{
    // Compute the aspect ratio (we'll need it)
    const float aspect =
        static_cast<float>(m_view.viewWidth()) / static_cast<float>(m_view.viewHeight());

    if (m_held)
    {
        perspective(m_heldFov, aspect, 0.5f, kFarPlane, result.projection);
        lookFrom(m_heldEye, m_heldEye + m_heldForward, Pnt3f(0.0f, 1.0f, 0.0f), -1.0f, result.view);
        return;
    }
    // Check whether we use the world camp
    if (settings().camera == CameraView::World)
        arcball.matrices(result);
    // The free-moving observer camera
    else if (settings().camera == CameraView::Fly)
        flyCam.matrices(result);
    // Or we use the top cam
    else if (settings().camera == CameraView::Top)
        topMatrices(aspect, result);
    else
        rideMatrices(aspect, result);
    // the eye looks along -z: a share of the depth moves the picture sideways
    if (m_covered > 0.0f && settings().camera != CameraView::Top)
        result.projection[8] += static_cast<double>(m_covered);
}

void SceneCameras::hold(const Pnt3f &eye, const Pnt3f &forward, float fovDegrees)
{
    m_held = true;
    m_heldEye = eye;
    m_heldForward = forward;
    m_heldFov = fovDegrees;
}

//************************************************************************
//
// * The Top view's matrices
//========================================================================
void SceneCameras::topMatrices(float aspect, CameraMatrices &result) const
{
    // The shorter side of the window shows the whole island, so none of
    // it is cut off whatever the window's shape.
    float wi, he;
    if (aspect >= 1)
    {
        he = topViewHalf();
        wi = he * aspect;
    }
    else
    {
        wi = topViewHalf();
        he = wi / aspect;
    }

    // Set up the top camera drop mode to be orthogonal and set
    // up proper projection matrix
    // The view looks down from y = 230, just under the block clouds
    // (LandWorld draws them from y = 235), which would hide the map;
    // the snow peak and the balloons are lower.
    ortho(-wi, wi, -he, he, 230, -400, result.projection);
    // Look straight down: turn the world -90 degrees round x, so -y
    // (down) becomes the -z the camera looks along, after moving the
    // centre under the camera. Centred on the scenery, which reaches
    // further to the north-east.
    float centreX, centreZ;
    topViewCentre(centreX, centreZ);
    float turn[16], move[16];
    rotationX(-90.0f, turn);
    translation(-centreX, 0.0f, -centreZ, move);
    multiply(turn, move, result.view);
}

//************************************************************************
//
// * The Train and Chase cameras' matrices
//========================================================================
void SceneCameras::rideMatrices(float aspect, CameraMatrices &result)
{
    RiderFrame rider;
    if (track().points.size() >= 4)
    {
        const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
        rider.position = track().evaluatePosition(track().trainU, splineType);
        rider.forward = track().evaluateTangent(track().trainU, splineType);
        makeTrackFrame(rider.forward, rider.side, rider.up);
        rider.eye = rider.position + rider.up * 3.0f + rider.forward * 3.0f;
        if (settings().camera == CameraView::Chase)
        {
            chaseMatrices(aspect, rider, result);
            return;
        }
        m_chase.reset();
        m_chaseFrontKnown = false;
        m_chaseSpeed = 0.0f;
        // The rider may turn their head; the view still moves with the train.
        Pnt3f viewForward, viewUp;
        if (m_view.show().clock >= 0)
            leanIntoTurn(rider);
        headLook.apply(rider.forward, rider.side, rider.up, viewForward, viewUp);
        rider.forward = viewForward;
        rider.up = viewUp;
    }

    const float story = static_cast<float>(m_view.show().clock);
    perspective(story < 0 ? m_fieldOfView : TourShow::fov(story), aspect, 0.5f, kFarPlane,
                result.projection);
    // tipped down a little: on a climb the rider still sees the land
    // below and not only the sky
    // Lead the bend just enough to frame the trees before the dragon breaks cover.
    const Pnt3f target = rider.eye + rider.forward * 15.0f +
                         (rider.forward * rider.up) * showGlance(story) +
                         rider.up * showPitch(story);
    lookFrom(rider.eye, target, rider.up, m_view.show().autoShot ? story : -1.f, result.view);
}

// The Auto Ride's rider looks and leans a little into the turn ahead. Both
// sides of its blend of the two cameras must start with the same rider frame:
// compute it after placing the eye and after any chase rig calculations.
void SceneCameras::leanIntoTurn(RiderFrame &rider) const
{
    // Sample the same path on seeks and playback. Keep the eye on
    // the car, but anticipate the turn and bank into it slightly.
    const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
    const float now = static_cast<float>(m_view.show().clock);
    const auto direction = [&](float offset) {
        float t = std::clamp(now + offset, 0.0f, TourShow::duration);
        Pnt3f v = track().evaluateTangent(TourShow::position(t), splineType);
        v.normalize();
        return v;
    };
    const Pnt3f before = direction(-0.32f), after = direction(0.42f);
    rider.forward =
        before + direction(-0.12f) * 2.0f + rider.forward * 2.0f + direction(0.22f) * 2.0f + after;
    rider.forward.normalize();
    makeTrackFrame(rider.forward, rider.side, rider.up);
    const float turn = (after.x - before.x) * rider.side.x + (after.z - before.z) * rider.side.z;
    rider.up = rider.up + rider.side * std::clamp(turn * 0.085f, -0.105f, 0.105f);
    rider.up.normalize();
}

// The Chase camera follows the train from behind and above, like a
// third person view: the whole train and the track ahead in view,
// the last rider low in the picture (ChaseRig works out where
// from the train's length and the riders' height). It stays over
// the track behind the last cart, so it keeps to the room carved
// for the ride. ChaseRig::Follower looks along the track it is
// about to pass over and comes down and nearer before a tunnel's
// roof or an overhang, so nothing pushes it down at once; it
// moves without jumps.
void SceneCameras::chaseMatrices(float aspect, RiderFrame rider, CameraMatrices &result)
{
    const ChaseRig::Train train = {TrainModel::length(), TrainModel::riderTop()};
    // The trailing camera reaches the arch and the whale after the front car.
    const float t = static_cast<float>(m_view.show().clock);
    const float reef = TourShow::fade(t, 79, 81) - TourShow::fade(t, 82.6f, 84.5f);
    const float finale = TourShow::fade(t, 104, 109);
    const float arch = TourShow::fade(t, 40.35f, 41.9f) - TourShow::fade(t, 42.4f, 43.65f);
    const float fovY = t < 0 ? m_fieldOfView : TourShow::fov(t) + 8 * (reef + finale + arch);
    const ChaseRig::Placement open = ChaseRig::plan(train, fovY);
    Pnt3f eye = followTrain(train, open, fovY, rider.position);
    Pnt3f ahead = rider.forward;
    ahead.normalize();
    Pnt3f look = rider.position + ahead * (open.lookAhead - train.length) +
                 rider.up * (open.lookHeight + 4 * reef + 3 * finale + 16 * arch);
    if (!chaseLook.centered())
        swingChase(train, eye, look);
    // Carry the glance through the pull-back so the dragon enters in frame.
    if (m_view.show().autoShot)
        look = look + (rider.forward * rider.up) * (1.35f * showGlance(t));
    const float blend = t < 0 ? 1.0f : m_view.show().chaseBlend;
    Pnt3f cameraUp(0, 1, 0);
    float fov = fovY;
    if (blend < 1)
    {
        // Arc over the passengers instead of cutting through the cars.
        leanIntoTurn(rider);
        const float front = 1 - blend;
        const Pnt3f frontLook = rider.eye + rider.forward * 15.0f +
                                (rider.forward * rider.up) * showGlance(t) +
                                rider.up * showPitch(t);
        eye = rider.eye * front + eye * blend + rider.up * (20 * front * blend);
        look = frontLook * front + look * blend;
        cameraUp = rider.up * front + cameraUp * blend;
        fov = TourShow::fov(t) * front + fovY * blend;
    }
    perspective(fov, aspect, 0.5f, kFarPlane, result.projection);
    lookFrom(eye, look, cameraUp, m_view.show().autoShot ? t : -1.f, result.view);
}

// The Chase camera's rig moved on to this frame: where its eye is now, the
// front of the train being at `front`.
Pnt3f SceneCameras::followTrain(const ChaseRig::Train &train, const ChaseRig::Placement &open,
                                float fovY, const Pnt3f &front)
{
    const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
    const float uLast =
        TrainModel::parameterBehind(track(), track().trainU, train.length, splineType);
    Pnt3f lastForward = track().evaluateTangent(uLast, splineType);
    Pnt3f lastSide, lastUp;
    makeTrackFrame(lastForward, lastSide, lastUp);
    const Pnt3f lastHead = track().evaluatePosition(uLast, splineType) + lastUp * train.riderTop;
    // (the real time: the camera settles, also with time frozen)
    const float now = m_view.realTime();
    const float dt = now - m_chaseTime;
    m_chaseTime = now;
    // How fast the train goes: the faster, the further ahead the
    // camera looks for a roof (ChaseRig::Follower). Smoothed over
    // about a quarter of a second, as frames come unevenly.
    if (m_chaseFrontKnown && dt > 0.0f && dt < 1.0f)
    {
        const Pnt3f moved = front + m_chaseFront * -1.0f;
        // (a jump, as when the track is edited, counts as fast,
        // not as a thousand units a second)
        const float measured =
            std::min(400.0f, sqrtf(moved.x * moved.x + moved.y * moved.y + moved.z * moved.z) / dt);
        m_chaseSpeed += (measured - m_chaseSpeed) * std::min(1.0f, dt / 0.25f);
    }
    m_chaseFront = front;
    m_chaseFrontKnown = true;
    sampleTrack(track(), splineType, track().trainU, ChaseRig::Follower::aheadFor(m_chaseSpeed),
                train.length + open.behind + 1.0f, ChaseRig::Follower::spacingFor(m_chaseSpeed),
                m_chaseTrack);
    const ChaseRig::Follow follow = m_chase.update(
        m_chaseTrack,
        [this](const ChaseRig::Point &p) { return m_view.chaseBlocked(Pnt3f(p.x, p.y, p.z)); },
        train, fovY, dt, {lastHead.x, lastHead.y, lastHead.z}, m_chaseSpeed);
    return Pnt3f(follow.eye.x, follow.eye.y, follow.eye.z);
}

// Dragged round (chaseLook): the view swings round the middle of the
// train, and where blocks stand between the train and the
// camera it comes in front of them, as a block game's third
// person camera does.
void SceneCameras::swingChase(const ChaseRig::Train &train, Pnt3f &eye, Pnt3f &look) const
{
    const TrackSplineType splineType = static_cast<TrackSplineType>(settings().spline);
    const float uMid =
        TrainModel::parameterBehind(track(), track().trainU, 0.5f * train.length, splineType);
    Pnt3f midForward = track().evaluateTangent(uMid, splineType);
    Pnt3f midSide, midUp;
    makeTrackFrame(midForward, midSide, midUp);
    const Pnt3f pivot =
        track().evaluatePosition(uMid, splineType) + midUp * (0.6f * train.riderTop);
    ChaseRig::Point e = {eye.x, eye.y, eye.z};
    ChaseRig::Point l = {look.x, look.y, look.z};
    ChaseRig::orbit({pivot.x, pivot.y, pivot.z}, e, l, chaseLook.yaw(), chaseLook.pitch());
    eye = Pnt3f(e.x, e.y, e.z);
    look = Pnt3f(l.x, l.y, l.z);
    Pnt3f out = eye + pivot * -1.0f;
    const float reach = sqrtf(out.x * out.x + out.y * out.y + out.z * out.z);
    if (reach <= 1e-3f)
        return;
    out = out * (1.0f / reach);
    const float margin = 1.0f;
    for (float d = 0.5f; d <= reach + margin; d += 0.5f)
        if (m_view.chaseBlocked(pivot + out * d))
        {
            const float nearer = std::max(0.5f, d - margin);
            if (nearer < reach)
                eye = pivot + out * nearer;
            break;
        }
}

//************************************************************************
//
// * Points of the track every `step` units along it, from `ahead` ahead of
//   the train's front (at u) to `back` behind it, nearest the front first,
//   for the Chase camera (ChaseRig::TrackSample)
//========================================================================
void SceneCameras::sampleTrack(const CTrack &track, TrackSplineType splineType, float u,
                               float ahead, float back, float step,
                               std::vector<ChaseRig::TrackSample> &out)
{
    out.clear();
    const float period = static_cast<float>(track.points.size());
    auto wrap = [period](float v) {
        v = fmodf(v, period);
        return v < 0.0f ? v + period : v;
    };
    auto sample = [&](float at, float distanceBack) {
        Pnt3f forward = track.evaluateTangent(at, splineType), side, up;
        makeTrackFrame(forward, side, up);
        const Pnt3f p = track.evaluatePosition(at, splineType);
        out.push_back({distanceBack, {p.x, p.y, p.z}, {up.x, up.y, up.z}});
    };
    // the parameter every `step` units from u, one way along the track
    auto walk = [&](float direction, float reach, std::vector<float> &marks) {
        // (coarser steps when the samples are further apart: a fast train)
        const float du = 0.002f * std::max(1.0f, step / 0.25f);
        float here = u, travelled = 0.0f, next = step;
        Pnt3f at = track.evaluatePosition(here, splineType);
        for (int i = 0; i < 200000 && next <= reach; ++i)
        {
            const float there = wrap(here + direction * du);
            const Pnt3f p = track.evaluatePosition(there, splineType);
            const float dx = p.x - at.x, dy = p.y - at.y, dz = p.z - at.z;
            const float length = sqrtf(dx * dx + dy * dy + dz * dz);
            while (length > 1e-6f && travelled + length >= next && next <= reach)
            {
                marks.push_back(wrap(here + direction * du * ((next - travelled) / length)));
                next += step;
            }
            travelled += length;
            here = there;
            at = p;
        }
    };
    m_chaseForward.clear();
    m_chaseBackward.clear();
    walk(1.0f, ahead, m_chaseForward);
    walk(-1.0f, back, m_chaseBackward);
    for (size_t i = m_chaseForward.size(); i-- > 0;)
        sample(m_chaseForward[i], -step * static_cast<float>(i + 1));
    sample(u, 0.0f);
    for (size_t i = 0; i < m_chaseBackward.size(); ++i)
        sample(m_chaseBackward[i], step * static_cast<float>(i + 1));
}
