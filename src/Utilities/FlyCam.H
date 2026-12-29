/************************************************************************
     File:        FlyCam.H

     Comment:     A free-fly observer camera for an OpenGL view (Input.H).

                  Controls follow a block-game spectator camera.

                  Keyboard (hold to move, the view keeps a level horizon):
                    W / A / S / D  fly forward / left / back / right, level
                                   with the ground
                    Space / Shift  rise / sink (also E / Q)
                    Ctrl           fly faster
                    arrow keys     turn and look up / down
                    = / -          change the flying speed (also the
                                   numpad's + / -)

                  These are the defaults; setKeys() changes them (the
                  program's Controls screen, KeyBinds.h).

                  Mouse and touchpad:
                    mouse look     the caller captures the mouse and passes
                                   its movement to mouseLook()
                    drag           look around (the caller starts left drags
                                   with beginDrag; right drags are taken here)
                    mouse wheel    faster / slower
                    two fingers    look around (precise touchpad scroll or
                                   touchpadGesture); spread / pinch or
                                   Ctrl + scroll fly forward / back;
                                   with Alt they slide

                  The camera stays above the ground and within a box around
                  the scene, so it cannot get lost under the floor or in the
                  empty sky. The ground height can be lowered with
                  setGround() for scenes that go below y = 0, such as a ride
                  under the sea. lookAt() turns smoothly toward a point.

                  Held keys move the camera on a timer (Platform.H) using the
                  real elapsed time, so the speed is in world units per
                  second and does not depend on the frame rate.

*************************************************************************/
#pragma once

#include <chrono>

#include "Input.H"
#include "../Render/Common/MatrixMath.h"

class FlyCam
{
  public:
    FlyCam();
    ~FlyCam();
    FlyCam(const FlyCam &) = delete;
    FlyCam &operator=(const FlyCam &) = delete;

    // Attach the camera to a window before using it.
    void setup(Viewport *window, float fieldOfView = 60.0f);

    // Place the camera; yaw 0 looks down -Z, positive yaw turns right, positive
    // pitch looks up. Angles are in degrees.
    void setPose(float x, float y, float z, float yawDegrees, float pitchDegrees);

    // Only elsewhere: the way it looks and the keys held stay.
    void moveTo(float x, float y, float z);

    // Take the pose of an OpenGL column-major modelview matrix, such as the
    // world camera's current view. Roll is dropped so the horizon stays level.
    // If that view used another field of view (degrees), the camera slides along
    // its view direction so the world origin keeps its size on screen.
    void setFromViewMatrix(const float matrix[16], float sourceFieldOfView = 0);

    // What the keys do: the motions (Forward to Fast) while held, SpeedUp
    // and SpeedDown once a press.
    enum Command
    {
        Forward,
        Back,
        Left,
        Right,
        Up,
        Down,
        TurnLeft,
        TurnRight,
        LookUp,
        LookDown,
        Fast,
        KeyCount, // the held motions end here
        SpeedUp = KeyCount,
        SpeedDown,
        CommandCount
    };
    // The two keys (Input.H codes, 0 for none) for a command. Modifiers are
    // not needed: Ctrl + W still flies forward. Releases held keys.
    void setKeys(int command, int first, int second);

    // Returns 1 when the camera used the event.
    int handle(const InputEvent &event);

    // Start a look drag at mouse (x, y) for a button the caller already took (a
    // left drag on empty space). Later Drag/Release events go through handle().
    void beginDrag(int x, int y);

    // Wheel input in notches (+dx right, +dy down); state holds Mod:: bits. Precise
    // touchpad scrolling looks around; mouse wheel notches change the speed.
    void scroll(float dx, float dy, int state, bool precise);

    // Captured-mouse movement in pixels since the last event (+x right, +y down).
    void mouseLook(float dx, float dy);

    // One Direct Manipulation update: finger movement in window pixels and the
    // pinch ratio since the last update. The scene follows the fingers (looking
    // around, or sliding when slide is true) while spreading flies forward.
    void touchpadGesture(float dx, float dy, float scale, bool slide);

    // Set up the projection and modelview matrices. Pass false to keep a pick
    // matrix already on the projection stack.
    void setProjection(bool doClear = true) const;
    // The same camera as plain matrices (no OpenGL here).
    void matrices(CameraMatrices &out) const;

    // Release held keys, end any drag, stop the movement timer and any turn.
    void stop();

    // Turn smoothly (over turnSeconds) to face a point. Any look input, such as
    // a drag or an arrow key, takes over and ends the turn.
    void lookAt(float x, float y, float z);
    bool turning() const
    {
        return turnActive;
    }

    // The lowest ground the camera may reach: the eye stays minHeight above it.
    // Takes effect on the next movement, so raising it never makes the view jump.
    void setGround(float y)
    {
        groundY = y;
    }
    // How far from the middle it may go (|x| and |z|), how fast and how high.
    void setReach(float distance, float speed = maxSpeed, float height = maxHeight)
    {
        reach = distance;
        fastest = speed;
        highest = height;
        setSpeed(moveSpeed);
    }
    float ground() const
    {
        return groundY;
    }

    // Vertical field of view in degrees, kept within min/maxFieldOfView.
    void setFieldOfView(float degrees);
    float fieldOfViewDegrees() const
    {
        return fieldOfView;
    }

    void setSpeed(float unitsPerSecond);
    float speed() const
    {
        return moveSpeed;
    }
    float yaw() const
    {
        return yawDegrees;
    }
    float pitch() const
    {
        return pitchDegrees;
    }
    void position(float &x, float &y, float &z) const;
    void forward(float &x, float &y, float &z) const;
    bool moving() const
    {
        return timerActive;
    }

    static constexpr float minFieldOfView = 30.0f;
    static constexpr float maxFieldOfView = 120.0f;
    static constexpr float minSpeed = 1.0f;
    static constexpr float maxSpeed = 200.0f;
    static constexpr float boost = 2.5f;                // Ctrl multiplier
    static constexpr float mouseDegreesPerPixel = .15f; // captured mouse look
    static constexpr float wheelSpeedStep = 1.25f;      // speed ratio per wheel notch
    static constexpr float dragDegreesPerPixel = .25f;  // mouse look
    static constexpr float scrollDegrees = 3.0f;        // touchpad look per notch
    static constexpr float scrollSeconds = .15f;        // wheel travel per notch, in seconds
    static constexpr float slideSecondsPerPixel = .01f; // touchpad slide per pixel
    static constexpr float turnDegreesPerSecond = 90.0f;
    static constexpr float turnSeconds = .35f;    // lookAt() duration
    static constexpr float minHeight = 1.0f;      // eye height above setGround()
    static constexpr float maxHeight = 600.0f;    // highest the camera can go until setReach()
    static constexpr float maxDistance = 1000.0f; // |x| and |z| limit until setReach()

  private:
    static void tick(void *data);
    static void turnTick(void *data);
    void endTurn();
    void keepInBounds();
    int keyFor(int key) const; // the held motion, or -1
    bool isKey(int command, int key) const;
    bool anyMotionHeld() const;
    void step(float seconds);
    void look(float yawDelta, float pitchDelta);
    // level: forward stays parallel to the ground instead of following the pitch.
    void move(float forwardDistance, float rightDistance, float upDistance, bool level = false);
    void redraw() const;
    float reach = maxDistance;
    float fastest = maxSpeed;
    float highest = maxHeight;

    bool held[KeyCount];
    int keys[CommandCount][2]; // setKeys()
    bool timerActive;
    bool dragging;
    int lastX;
    int lastY;
    std::chrono::steady_clock::time_point lastTick;

    bool turnActive;
    float turnFromYaw;
    float turnFromPitch;
    float turnYaw;   // yaw change over the whole turn
    float turnPitch; // pitch change over the whole turn
    std::chrono::steady_clock::time_point turnStart;

    float eyeX;
    float eyeY;
    float eyeZ;
    float yawDegrees;
    float pitchDegrees;
    float fieldOfView;
    float moveSpeed;
    float groundY;

    Viewport *wind;
};
