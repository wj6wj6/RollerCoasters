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
#pragma once

#include "3DUtils.h"
#include "Input.H"
#include "Pnt3f.H"
#include "../Render/Common/MatrixMath.h"
#include <chrono>

//***************************************************************************
//
// * if you need to pass that to OpenGL, try...
//===========================================================================
inline float *asGlMatrix(HMatrix m)
//===========================================================================
{
    return (float *)m;
};

//**************************************************************************
//
// We need a quick and dirty Quaternion class - for ArcBall
// Note1 : If you're a 559 student, don't worry about how this works
// Note2 : If you know what a quaternion is and want to use it, you
//         probably don't want this one! it's a simple version only for the
//         simple arcball
//
//**************************************************************************
class Quat
{
  public:
    enum QuatPart
    {
        X = 0,
        Y = 1,
        Z = 2,
        W = 3,
        QuatLen
    };

  public:
    Quat(); /* gives the identity */
    Quat(float x, float y, float z, float w);
    Quat(const Quat &); /* copy constructor */

  public:
    // conversions
    void toMatrix(HMatrix) const;

    // operations
    Quat conjugate() const;
    // make multiply look like multiply
    Quat operator*(const Quat &) const;
    // Normalize the quaternion back to length 1
    void renorm();

  public:
    // the data
    float x, y, z, w;
};

//**************************************************************************
//
// The arcball implementation
//
//**************************************************************************
class ArcBallCam
{
  public:
    // we now must connect the ArcBall to a view
    // note: this initializes things to a bad state (since the window might
    // not be available when we instantiate this - be sure to use setup!
    ArcBallCam();
    ~ArcBallCam();
    ArcBallCam(const ArcBallCam &) = delete;
    ArcBallCam &operator=(const ArcBallCam &) = delete;

  public:
    // Change the field of view (degrees) without moving the camera.
    void setFieldOfView(float degrees)
    {
        fieldOfView = degrees;
    }
    float fieldOfViewDegrees() const
    {
        return fieldOfView;
    }

    // Orbits round `target` (the middle of the world without it), seen from
    // `distance` away in the direction (x, z) from it, looking down by
    // `pitchDegrees`; a double click comes back to this. forgetTarget() before
    // setup(): the middle of the world again.
    void lookFrom(const float at[3], float x, float z, float pitchDegrees, float distance);
    void lookFrom(const Pnt3f &eye, const Pnt3f &at); // the same, from a place
    void forgetTarget();

    // Where it is and what it orbits, to come back to later: not the field of
    // view, nor a drag or a zoom going on (the timer of those is this
    // object's own, so the camera itself is not copied).
    struct Place
    {
        Quat turn;
        float eye[3] = {0.0f, 0.0f, 0.0f};
        float homeDistance = 0.0f;
        bool aimed = false;
        float target[3] = {0.0f, 0.0f, 0.0f};
        float homeYaw = 0.0f, homePitch = 0.0f;
    };
    Place place() const;
    void comeBack(const Place &to);

    // you must call setup before doing anything!
    void setup(Viewport *wind,
               float fieldOfView = 40.0, // field of view, in degrees
               float eyeZ = 20.0,        // how far away camera is from the center of the world
               float isx = 0, float isy = 0, float isz = 0 // initial rotation
    );

    //*********************************************************************
    //
    //	all you really need is: handle and setProjection
    //
    //*********************************************************************

    // handle mimics a widget event handler - have your view call this
    // if the arcball takes the event, it will return 1, otherwise it will
    // return 0 (and something else has to take the event)
    int handle(const InputEvent &e);

    // Positive wheel steps zoom in; Windows pinch gestures use this too.
    // Precise steps (touchpad) apply at once; whole mouse-wheel notches are smoothed.
    void zoomByWheel(float steps, bool precise = false);

    // Scroll in wheel notches (+dx right, +dy down; state holds Mod:: bits): the wheel
    // zooms, a sideways tilt orbits, Alt or Shift pans. Precise (sub-notch)
    // deltas apply at once; whole mouse-wheel notches are spread over frames.
    void scroll(float dx, float dy, int state, bool precise);

    // Start a camera drag at mouse (x, y) for a button the caller already took,
    // such as a left drag on empty space. Later Drag/Release events go through handle().
    void beginDrag(int mouseX, int mouseY, bool pan);

    // Apply one touchpad update where the fingers moved (dx, dy) window pixels
    // and spread apart by scale, so orbit (or pan) and zoom happen together.
    void touchpadGesture(float dx, float dy, float scale, bool pan);
    float cameraDistance() const
    {
        return eyeZ;
    }

    // this sets the projection for viewing. it clears (and sets) the
    // projection and modelview matrices
    // note: we might not want to clear out the projection matrix
    // (for example, if there is a pick matrix), so we give the option
    // of not doing the load identity
    void setProjection(bool doClear = true);
    // The same camera as plain matrices, for code that hands them to a
    // shader itself (no OpenGL here).
    void matrices(CameraMatrices &out) const;

    // Reset to a basic configuration
    void reset();

    //*********************************************************************
    //
    // Simplified user interface
    //
    //*********************************************************************
    // call this when the mouse goes down
    void down(const float x, const float y);

    // this updates the cached positions - call it when the mouse is dragged
    void computeNow(const float nowX, const float nowY);

    // this gets the global matrix (start and now)
    void getMatrix(HMatrix) const;

    // Spin the ball by some vector - if you don't understand
    // how an arcball works, you probably don't care about this
    // but: basically you give it a vector to rotate the world around
    // - the length of the vector is how much to rotate around that
    //   axis
    void spin(float x, float y, float z);

    // Internal routine
    // this gets the position of the mouse in "normalized device coordinates"
    // that is X & Y go from -1 to 1 (with zero at the center)
    // this really goes with the window, but its handy here, and we can't
    // assume the window does it
    void getMouseNDC(int mouseX, int mouseY, float &x, float &y);

  private:
    static void animateGesture(void *data);
    void stopGesture();
    void startGesture();
    void orbit(float yawDelta, float pitchDelta);
    void applyZoom(float steps);
    float pendingGestureX = 0;
    float pendingGestureY = 0;
    float pendingZoom = 0;
    bool gestureActive = false;
    std::chrono::steady_clock::time_point gestureTime;

    // This keeps track of the rotation - the current rotation is
    // start*now
    Quat start; // orientation at the start of drag
    Quat now;   // quaternion "now" (while dragging)

    float downX; // where the mouse went down
    float downY;

    // are we panning or rotating (or not tracking)
    enum
    {
        None,
        Rotate,
        Pan
    } mode;

    float eyeX; // in eyeX, eyeY, but this is the displacement for undoing the last
    float eyeY; // addition
    float eyeZ;

    float initEyeZ;
    float fieldOfView; // View of field

    float isx; // save a preferred rotation to return to
    float isy;
    float isz;

    // lookFrom(): what it orbits, and the turn it began with
    bool aimed = false;
    float target[3] = {0.0f, 0.0f, 0.0f};
    float homeYaw = 0.0f, homePitch = 0.0f;

    Viewport *wind; // Draw window
};
