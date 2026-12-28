/************************************************************************
     File:        ArcBallCam.h

     Author:     
                  Michael Gleicher, gleicher@cs.wisc.edu
     Modifier
                  Yu-Chi Lai, yu-chi@cs.wisc.edu

     Comment:    
						This is a camera UI for OpenGL views (Input.H).

	 
						An arcball is a user interface for rotating an object 
						around its very useful for looking around the world.

						The actual mathematics to implement it are elegant, 
						but beyond the scope of CS559. This example code is 
						provided for you to use
						without having to worry about the details of 
						how it works.

     Note:
						1.	A quickly hacked together implementation of ArcBall, 
							with lots of bits lifted from Ken Shoemake's original 
							source in Graphics Gems	made into a nice C++ thing
						2.	It is simplified a lot - the controller is always 
						   at the origin,
						3.	It has a fixed radius, it doesn't have constraints

						4.	Added the double right click and the mousewheel - 
							to make a much	better UI.

					   5. the "ball" also stores all of the other camera 
							parameters (position, FoV)

						6. We take over the right mouse button - pass us your 
							events, and we'll take the ones we want.
						7. the ALT button lets you do panning
							double right click resets the arcball if you get lost

						To use it:
						1) instantiate it in your view class (a Viewport)
						2) call setup in the constructor of your window class
						3) call its handle method inside of your handle method
						4) use its SetProjection method when you need to set the 
							camera (like when drawing)

     Platform:    Visio Studio.Net 2003 (converted to 2005)

*************************************************************************/

#include "ArcBallCam.H"

#include <math.h>

#include <algorithm>

#include "SystemGL.h"

#include "Platform.H"

#include "stdio.h"

//**************************************************************************
//
// * Constructor
//==========================================================================
ArcBallCam::ArcBallCam()
    : mode(None), eyeX(0), eyeY(0), eyeZ(20), initEyeZ(20), fieldOfView(40), isx(0), isy(0), isz(0),
      wind(0)
//==========================================================================
{
}

ArcBallCam::~ArcBallCam()
{
    stopGesture();
}

void ArcBallCam::stopGesture()
{
    platform::removeTimeout(animateGesture, this);
    gestureActive = false;
    pendingGestureX = pendingGestureY = 0;
    pendingZoom = 0;
}

void ArcBallCam::startGesture()
{
    if (!gestureActive)
    {
        gestureActive = true;
        gestureTime = std::chrono::steady_clock::now();
        platform::addTimeout(1.0 / 60.0, animateGesture, this);
    }
}

void ArcBallCam::zoomByWheel(float steps, bool precise)
{
    // Zoom only changes the distance, so it may run during a drag or an orbit.
    if (steps == 0)
        return;
    if (precise)
    {
        applyZoom(steps);
        wind->requestRedraw();
        return;
    }
    pendingZoom += steps;
    startGesture();
}

void ArcBallCam::applyZoom(float steps)
{
    eyeZ *= (float)pow(1.1, -steps);
    if (eyeZ < 1.0f)
        eyeZ = 1.0f;
    if (eyeZ > 900.0f)
        eyeZ = 900.0f;
}

void ArcBallCam::scroll(float dx, float dy, int state, bool precise)
{
    if (state & Mod::Ctrl)
    {
        zoomByWheel(-dy, precise);
    }
    else if (mode != None)
    {
        // Zooming during a drag is fine; turning or panning would fight the
        // drag's coordinate frame, so a sideways tilt is ignored until it ends.
        zoomByWheel(-dy, precise);
        return;
    }
    else if (state & (Mod::Alt | Mod::Shift))
    {
        stopGesture();
        eyeX += dx * eyeZ * .02f;
        eyeY -= dy * eyeZ * .02f;
    }
    else
    {
        // The wheel zooms (wheel up moves closer); tilting it sideways orbits.
        if (dy != 0)
            zoomByWheel(-dy, precise);
        if (dx != 0 && precise)
        {
            // Follow the input directly; extra smoothing only adds lag.
            orbit(-dx * .035f, 0);
        }
        else if (dx != 0)
        {
            // Limit large scroll bursts to keep rotation controllable.
            if (dx > 10)
                dx = 10;
            if (dx < -10)
                dx = -10;
            pendingGestureX += dx;
            startGesture();
        }
    }
    wind->requestRedraw();
}

void ArcBallCam::touchpadGesture(float dx, float dy, float scale, bool pan)
{
    if (scale > 0 && scale != 1)
        applyZoom((float)(log(scale) / log(1.1)));
    // A mouse drag owns the view direction until it ends.
    if (mode == None && (dx != 0 || dy != 0))
    {
        // Same feel as dragging: the scene follows the fingers.
        const float ndcX = dx * 2.0f / (float)wind->viewWidth();
        const float ndcY = -dy * 2.0f / (float)wind->viewHeight();
        if (pan)
        {
            eyeX -= ndcX * eyeZ;
            eyeY -= ndcY * eyeZ;
        }
        else
        {
            orbit(ndcX * 1.5f, -ndcY * 1.5f);
        }
    }
    wind->requestRedraw();
}

void ArcBallCam::beginDrag(int mouseX, int mouseY, bool pan)
{
    stopGesture();
    float x, y;
    getMouseNDC(mouseX, mouseY, x, y);
    down(x, y);
    mode = pan ? Pan : Rotate;
    wind->requestRedraw();
}

void ArcBallCam::orbit(float yawDelta, float pitchDelta)
{
    HMatrix matrix;
    getMatrix(matrix);
    // Extract the viewing direction, then rebuild with world Y as up.
    float yaw = (float)atan2(-matrix[0][2], matrix[2][2]) + yawDelta;
    float pitch = (float)atan2(matrix[1][2],
                               sqrt(matrix[0][2] * matrix[0][2] + matrix[2][2] * matrix[2][2])) +
                  pitchDelta;
    const float limit = 1.48352986f; // 85 degrees: never flip over the poles.
    if (pitch > limit)
        pitch = limit;
    if (pitch < -limit)
        pitch = -limit;
    Quat yawRotation(0, (float)sin(yaw * .5f), 0, (float)cos(yaw * .5f));
    Quat pitchRotation((float)sin(pitch * .5f), 0, 0, (float)cos(pitch * .5f));
    start = pitchRotation * yawRotation;
    start.renorm();
    now = Quat();
}

void ArcBallCam::animateGesture(void *data)
{
    ArcBallCam *camera = static_cast<ArcBallCam *>(data);
    const auto currentTime = std::chrono::steady_clock::now();
    double dt = std::chrono::duration<double>(currentTime - camera->gestureTime).count();
    camera->gestureTime = currentTime;
    // Keep a delayed frame from consuming the entire remaining motion.
    if (dt > 1.0 / 60.0)
        dt = 1.0 / 60.0;
    float blend = (float)(1.0 - exp(-dt / .060));
    if (fabs(camera->pendingGestureX) + fabs(camera->pendingGestureY) + fabs(camera->pendingZoom) <
        .001f)
        blend = 1;
    const float dx = camera->pendingGestureX * blend;
    const float dy = camera->pendingGestureY * blend;
    camera->pendingGestureX -= dx;
    camera->pendingGestureY -= dy;
    if (dx != 0 || dy != 0)
        camera->orbit(-dx * .035f, -dy * .035f);
    const float zoom = camera->pendingZoom * blend;
    camera->pendingZoom -= zoom;
    camera->applyZoom(zoom);
    camera->wind->requestRedraw();
    if (blend == 1)
    {
        camera->gestureActive = false;
    }
    else
    {
        platform::repeatTimeout(1.0 / 60.0, animateGesture, camera);
    }
}

//**************************************************************************
//
// * really do the setup stuff, once you have the window
//==========================================================================
void ArcBallCam::setup(Viewport *_wind, float _fieldOfView, float _eyeZ, float _isx, float _isy,
                       float _isz)
//==========================================================================
{
    // set up the basic information
    stopGesture();
    wind = _wind;
    fieldOfView = _fieldOfView;
    eyeZ = _eyeZ;
    initEyeZ = _eyeZ;
    eyeX = 0;
    eyeY = 0;
    isx = _isx;
    isy = _isy;
    isz = _isz;

    reset();
    if (aimed)
    {
        orbit(homeYaw, homePitch);
        return;
    }
    spin(isx, isy, isz);
    orbit(0, 0);
}

//**************************************************************************
//
// * Orbit a place of the world instead of its middle
//==========================================================================
void ArcBallCam::lookFrom(const float at[3], float x, float z, float pitchDegrees, float distance)
//==========================================================================
{
    for (int k = 0; k < 3; ++k)
        target[k] = at[k];
    homeYaw = atan2f(-x, z);
    homePitch = pitchDegrees * 3.14159265f / 180.0f;
    aimed = true;
    setup(wind, fieldOfView, distance, isx, isy, isz);
}

void ArcBallCam::lookFrom(const Pnt3f &eye, const Pnt3f &at)
{
    const float x = eye.x - at.x, y = eye.y - at.y, z = eye.z - at.z;
    const float flat = (std::max)(0.01f, sqrtf(x * x + z * z));
    const float to[3] = {at.x, at.y, at.z};
    lookFrom(to, x / flat, z / flat, atan2f(y, flat) * 57.29578f, sqrtf(flat * flat + y * y));
}

void ArcBallCam::forgetTarget()
{
    aimed = false;
    target[0] = target[1] = target[2] = 0.0f;
}

ArcBallCam::Place ArcBallCam::place() const
{
    Place at;
    at.turn = now * start; // (as getMatrix())
    at.eye[0] = eyeX;
    at.eye[1] = eyeY;
    at.eye[2] = eyeZ;
    at.homeDistance = initEyeZ;
    at.aimed = aimed;
    for (int k = 0; k < 3; ++k)
        at.target[k] = target[k];
    at.homeYaw = homeYaw;
    at.homePitch = homePitch;
    return at;
}

void ArcBallCam::comeBack(const Place &to)
{
    stopGesture();
    mode = None;
    start = to.turn;
    now = Quat();
    eyeX = to.eye[0];
    eyeY = to.eye[1];
    eyeZ = to.eye[2];
    initEyeZ = to.homeDistance;
    aimed = to.aimed;
    for (int k = 0; k < 3; ++k)
        target[k] = to.target[k];
    homeYaw = to.homeYaw;
    homePitch = to.homePitch;
}

//**************************************************************************
//
// * Set up the camera projection
//==========================================================================
void ArcBallCam::setProjection(bool doClear)
//==========================================================================
{
    // The matrices are worked out here (matrices()); OpenGL only takes them.
    CameraMatrices camera;
    matrices(camera);
    glMatrixMode(GL_PROJECTION);
    if (doClear)
        glLoadIdentity();
    glMultMatrixf(camera.projection);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(camera.view);
}

//**************************************************************************
//
// * The camera's projection and view, as plain numbers
//==========================================================================
void ArcBallCam::matrices(CameraMatrices &out) const
//==========================================================================
{
    // Compute the aspect ratio so we don't distort things
    const float aspect =
        static_cast<float>(wind->viewWidth()) / static_cast<float>(wind->viewHeight());
    // The near plane moves out with the camera to keep the depth buffer
    // precise.
    const float distance = eyeZ > 1.0f ? eyeZ : 1.0f;
    const float nearPlane = distance * 0.005f > 0.1f ? distance * 0.005f : 0.1f;
    perspective(fieldOfView, aspect, nearPlane, kFarPlane, out.projection);

    // The view: first the ball's turn (round the point it orbits), then back
    // off to the eye: view = move(-eye) * turn.
    HMatrix turn;
    getMatrix(turn);
    float back[16];
    translation(-eyeX, -eyeY, -eyeZ, back);
    multiply(back, asGlMatrix(turn), out.view);
    if (aimed)
        translate(out.view, -target[0], -target[1], -target[2]);
}

//**************************************************************************
//
// * Handle the event happen to this camera
//==========================================================================
int ArcBallCam::handle(const InputEvent &e)
//==========================================================================
{
    switch (e.type)
    {
    case InputType::Push:
        stopGesture();
        mode = None;
        // Shift-left drag also controls the camera on touchpads.
        if (e.button == Mouse::Right || (e.button == Mouse::Left && (e.state & Mod::Shift)))
        {
            // double click? do a reset
            if (e.clicks)
            {
                setup(wind, fieldOfView, initEyeZ, isx, isy, isz);
                wind->requestRedraw();
                return 1;
            }

            // Get the mouse position
            float x, y;
            getMouseNDC(e.x, e.y, x, y);

            // Compute the mouse position
            down(x, y);

            // Tell window to refresh
            wind->requestRedraw();

            // Set up the mode
            mode = (e.state & Mod::Alt) ? Pan : Rotate;
            return 1;
        };
        break;

    case InputType::Release:
        if (mode != None)
        {
            wind->requestRedraw();
            mode = None;
            return 1;
        }
        break;

    case InputType::Drag: // if the user drags the mouse
        if (mode != None)
        { // we're taking the drags
            float x, y;
            getMouseNDC(e.x, e.y, x, y);
            computeNow(x, y);
            wind->requestRedraw();
            return 1;
        };
        break;
    case InputType::Wheel:
        // Wheel events come in whole notches; Windows touchpads reach
        // scroll() with their exact deltas through TrainView's system handler.
        scroll(e.dx, e.dy, e.state, false);
        return 1;
    default:
        break;
    }
    return 0;
}

//**************************************************************************
//
// * Get the mouse in NDC
//==========================================================================
void ArcBallCam::getMouseNDC(int mouseX, int mouseY, float &x, float &y)
//==========================================================================
{
    // notice, we put everything into doubles so we can do the math
    float mx = (float)mouseX; // remeber where the mouse went down
    float my = (float)mouseY;

    // we will assume that the viewport is the same as the window size
    float wd = (float)wind->viewWidth();
    float hd = (float)wind->viewHeight();

    // remember that window Y goes down, the wrong way for OpenGL!
    my = hd - my;

    x = (mx / wd) * 2.0f - 1.f;
    y = (my / hd) * 2.0f - 1.f;
}

//**************************************************************************
//
// * When the mouse goes down, remember where. also, clear out the now
//   position by putting it into start
//==========================================================================
void ArcBallCam::down(const float x, const float y)
//==========================================================================
{
    start = now * start;
    now = Quat(); // identity

    downX = x;
    downY = y;
}

//**************************************************************************
//
// * Get the whole matrix!
//==========================================================================
void ArcBallCam::getMatrix(HMatrix m) const
//==========================================================================
{
    Quat qAll = now * start;
    qAll = qAll.conjugate(); // since Ken does everything transposed
    qAll.toMatrix(m);
}

//**************************************************************************
//
// * Reset the camera's control related parameters
//==========================================================================
void ArcBallCam::reset()
//==========================================================================
{
    start.x = 0;
    start.y = 0;
    start.z = 0;
    start.w = 1;

    now.x = now.y = now.z = 0;
    now.w = 1;
}

//**************************************************************************
//
// *
//==========================================================================
void ArcBallCam::spin(float x, float y, float z)
//==========================================================================
{
    // first, get rid of anything cached
    start = now * start;
    now = Quat();

    float iw = x * x + y * y + z * z;
    if (iw < 1)
        iw = sqrtf(1 - iw);
    else
        iw = 0;
    Quat newq(x, y, z, iw);

    newq.renorm();
    start = newq * start;

    start.renorm();
}

//**************************************************************************
//
// *
//==========================================================================
void ArcBallCam::computeNow(const float nowX, const float nowY)
//==========================================================================
{
    if (mode == Rotate)
    {
        orbit((nowX - downX) * 1.5f, -(nowY - downY) * 1.5f);
        downX = nowX;
        downY = nowY;
    }
    else if (mode == Pan)
    {
        // Pan step by step so zooming mid-drag does not make the view jump.
        eyeX -= (nowX - downX) * eyeZ;
        eyeY -= (nowY - downY) * eyeZ;
        downX = nowX;
        downY = nowY;
    }
}

//*****************************************************************************
//
// Minimal Quaternion Class - if you don't know what a quaternion is, don't
// worry. if you do know what a quaternion is, you probably want a more complete
// implementation
//
//*****************************************************************************

//**************************************************************************
//
// * Set up constructor
//==========================================================================
Quat::Quat(float ix, float iy, float iz, float iw) : x(ix), y(iy), z(iz), w(iw)
//==========================================================================
{
}

//**************************************************************************
//
// * Default constructor
//==========================================================================
Quat::Quat() : x(0), y(0), z(0), w(1)
//==========================================================================
{
}

//**************************************************************************
//
// * Copy constructor
//==========================================================================
Quat::Quat(const Quat &q) : x(q.x), y(q.y), z(q.z), w(q.w)
//==========================================================================
{
}

//**************************************************************************
//
// * Renormalize, in case things got messed up
//==========================================================================
void Quat::renorm()
//==========================================================================
{
    float Nq = 1.f / (float)sqrt(x * x + y * y + z * z + w * w);
    x *= Nq;
    y *= Nq;
    z *= Nq;
    w *= Nq;
}

//**************************************************************************
//
// * Conversions to a 4x4 matrix
//==========================================================================
void Quat::toMatrix(HMatrix out) const
//==========================================================================
{
    float Nq = x * x + y * y + z * z + w * w;
    float s = (Nq > 0.f) ? (2.0f / Nq) : 0.f;
    float xs = x * s, ys = y * s, zs = z * s;
    float wx = w * xs, wy = w * ys, wz = w * zs;
    float xx = x * xs, xy = x * ys, xz = x * zs;
    float yy = y * ys, yz = y * zs, zz = z * zs;
    out[X][X] = 1.0f - (yy + zz);
    out[Y][X] = xy + wz;
    out[Z][X] = xz - wy;
    out[X][Y] = xy - wz;
    out[Y][Y] = 1.0f - (xx + zz);
    out[Z][Y] = yz + wx;
    out[X][Z] = xz + wy;
    out[Y][Z] = yz - wx;
    out[Z][Z] = 1.0f - (xx + yy);
    out[X][W] = out[Y][W] = out[Z][W] = out[W][X] = out[W][Y] = out[W][Z] = 0.0f;
    out[W][W] = 1.0f;
}

//**************************************************************************
//
// * Find the conjugate of the quaternion
//==========================================================================
Quat Quat::conjugate() const
//==========================================================================
{
    return Quat(-x, -y, -z, w);
}

//**************************************************************************
//
// *
//==========================================================================
Quat Quat::operator*(const Quat &qR) const
//==========================================================================
{
    Quat qq;
    qq.w = w * qR.w - x * qR.x - y * qR.y - z * qR.z;
    qq.x = w * qR.x + x * qR.w + y * qR.z - z * qR.y;
    qq.y = w * qR.y + y * qR.w + z * qR.x - x * qR.z;
    qq.z = w * qR.z + z * qR.w + x * qR.y - y * qR.x;
    return (qq);
}
