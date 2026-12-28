/************************************************************************
     File:        TrainView.cpp

     Author:     
                  Michael Gleicher, gleicher@cs.wisc.edu

     Modifier
                  Yu-Chi Lai, yu-chi@cs.wisc.edu
     
     Comment:     See TrainView.H.

     Platform:    Visio Studio.Net 2003/2005

*************************************************************************/

#include <algorithm>
#include <chrono>
#include <iostream>
#include <math.h>

// we will need OpenGL, and OpenGL on Windows needs windows.h
#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>
#include <glm/glm.hpp>
#include "Utilities/SystemGL.h"

#include "TrainView.H"
#include "TrainWindow.H"
#include "VulkanGame.h"
#include "Utilities/3DUtils.h"
#include "TrackRenderer.H"
#include "CallBacks.H"
#include "TrainModel.h"
#include "PixelArt.h"
#include "ClassicFrame.h"
#include "MatrixMath.h"
#include "ControlPointShape.h"
#include "EditOverlay.h"
#include "Utilities/Platform.H"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

// Touchpads send wheel deltas smaller than one notch. A burst that contains any
// such delta stays precise for a moment, so a stray whole notch is not smoothed.
static bool isPreciseWheel(int delta)
{
    static std::chrono::steady_clock::time_point lastPrecise;
    const auto now = std::chrono::steady_clock::now();
    if (delta % WHEEL_DELTA != 0)
    {
        lastPrecise = now;
        return true;
    }
    return now - lastPrecise < std::chrono::milliseconds(300);
}

// GLFW turns wheel messages into scroll events without the keys held with
// them, so read the exact delta and the modifier flags from the message here:
// the synthetic Ctrl of a touchpad pinch is only in the message.
bool TrainView::systemWheel(unsigned message, unsigned long long wParam, long long lParam)
{
    if (message != WM_MOUSEWHEEL && message != WM_MOUSEHWHEEL)
        return false;
    if (!tw || !m_hwnd)
        return false;
    const bool fly = tw->settings.camera == CameraView::Fly;
    HeadLook *const look = cameras.turningLook();
    const bool train = look != nullptr; // riding, or chasing the train
    if (tw->settings.camera != CameraView::World && !fly && !train)
        return false;
    HWND canvas = static_cast<HWND>(m_hwnd);
    RECT bounds;
    if (!GetClientRect(canvas, &bounds))
        return false;
    POINT corner = {bounds.left, bounds.top};
    POINT opposite = {bounds.right, bounds.bottom};
    ClientToScreen(canvas, &corner);
    ClientToScreen(canvas, &opposite);
    bounds = {corner.x, corner.y, opposite.x, opposite.y};
    POINT position = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
    if (!PtInRect(&bounds, position))
        return false;
    TrainView *view = this;
    const int delta = (short)HIWORD(wParam);
    const WORD keys = LOWORD(wParam);
    int state = 0;
    if (keys & MK_CONTROL)
        state |= Mod::Ctrl;
    if (keys & MK_SHIFT)
        state |= Mod::Shift;
    if (GetKeyState(VK_MENU) < 0)
        state |= Mod::Alt;
    const float steps = (float)delta / WHEEL_DELTA;
    const bool precise = isPreciseWheel(delta);
    // Riding the train, touchpad scrolling turns the head (in Chase, the
    // camera round the train); wheel notches do nothing.
    if (train && (!precise || (state & Mod::Ctrl)))
        return true;
    // Match InputEvent's signs: wheel up is -dy, tilting right is +dx.
    const float dx = message == WM_MOUSEWHEEL ? 0.0f : steps;
    const float dy = message == WM_MOUSEWHEEL ? -steps : 0.0f;
    if (train)
    {
        look->scroll(dx, dy);
        view->damage(1);
    }
    else if (fly && view->editor.wheelSetsDepth())
        view->editor.adjustPlaceDepth(dy); // adding a point: the wheel sets its distance
    else if (fly)
    {
        view->cameras.flyCam.scroll(dx, dy, state, precise);
        // The mouse wheel changes the flying speed (the menu shows it).
        view->damage(1);
    }
    else
        view->cameras.arcball.scroll(dx, dy, state, precise);
    return true;
}

static bool touchpadAccepts(void *data)
{
    TrainView *view = static_cast<TrainView *>(data);
    return view->tw && ((view->tw->settings.camera == CameraView::World) ||
                        (view->tw->settings.camera == CameraView::Fly) ||
                        (view->tw->settings.camera == CameraView::Train) ||
                        (view->tw->settings.camera == CameraView::Chase));
}

// Direct Manipulation reports finger movement and pinch together, so the
// camera orbits (Alt or Shift pans) and zooms in the same gesture.
static void touchpadMoves(void *data, float dx, float dy, float scale)
{
    if (!touchpadAccepts(data))
        return;
    const bool alt = GetKeyState(VK_MENU) < 0;
    const bool pan = alt || GetKeyState(VK_SHIFT) < 0;
    TrainView *view = static_cast<TrainView *>(data);
    // Riding the train, two fingers turn the head (in Chase, the camera
    // round the train); spreading does nothing.
    if (HeadLook *look = view->cameras.turningLook())
    {
        if (!view->cameras.headDragging() && (dx != 0 || dy != 0))
        {
            look->touchpadGesture(dx, dy);
            view->damage(1);
        }
    }
    // In Fly mode Shift sinks the camera, so only Alt slides.
    else if (view->tw->settings.camera == CameraView::Fly)
        view->cameras.flyCam.touchpadGesture(dx, dy, scale, alt);
    else
        view->cameras.arcball.touchpadGesture(dx, dy, scale, pan);
}
#endif // _WIN32: on Linux GLFW's scroll events (whole notches) reach the cameras

// An OpenGL string, empty when there is none.
static std::string glText(GLenum name)
{
    const GLubyte *text = glGetString(name);
    return text ? reinterpret_cast<const char *>(text) : "";
}

//************************************************************************
//
// * Constructor: the cameras; the window comes later (attach())
//========================================================================
TrainView::TrainView()
//========================================================================
{
    tw = 0;
    m_noTrack.points.clear(); // (a new track has four)
    mouseCaptured = false;
    cameras.setup();
    PerfStats::setActive(&perf);
}

TrainView::~TrainView()
{
#ifdef _WIN32
    if (mouseCaptured)
        ClipCursor(nullptr);
    touchpad.detach();
#endif
    platform::removeTimeout(redrawSoon, this);
    if (PerfStats::active() == &perf)
        PerfStats::setActive(nullptr);
}

void TrainView::attach(GLFWwindow *window)
{
    m_window = window;
#ifdef _WIN32
    m_hwnd = window ? glfwGetWin32Window(window) : nullptr;
#endif
    m_contextValid = false;
    damage(1);
}

void TrainView::resize(int width, int height)
{
    m_width = width > 0 ? width : 1;
    m_height = height > 0 ? height : 1;
#ifndef _WIN32
    // The mouse look measures each move from the view's centre (GLFW's
    // unbounded cursor while captured): a new size (F11) moves the centre,
    // so the cursor goes there too, or the next move would turn the view
    // by half the change.
    if (mouseCaptured)
        centerCursor();
#endif
    damage(1);
}

void TrainView::make_current()
{
    // (a Vulkan window has no OpenGL context to make current)
    if (m_window && !(tw && tw->vulkan))
        glfwMakeContextCurrent(m_window);
}

//========================================================================
void TrainView::centerCursor()
//========================================================================
{
    if (m_window)
        glfwSetCursorPos(m_window, w() / 2, h() / 2);
}

//========================================================================
void TrainView::setMouseCaptured(bool captured)
//========================================================================
{
    if (captured == mouseCaptured)
        return;
    mouseCaptured = captured;
#ifndef _WIN32
    // X11 (and Wayland through XWayland): GLFW grabs the pointer and keeps
    // it in the window, the moves still coming as positions; ClipCursor's job.
    if (m_window)
        glfwSetInputMode(m_window, GLFW_CURSOR,
                         captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    if (captured)
        centerCursor();
#else
    HWND canvas = static_cast<HWND>(m_hwnd);
    if (captured)
    {
        if (m_window)
            glfwSetInputMode(m_window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
        // Keep the hidden cursor over the view so no move is lost at an edge.
        RECT bounds;
        if (canvas && GetClientRect(canvas, &bounds))
        {
            POINT corner = {bounds.left, bounds.top};
            POINT opposite = {bounds.right, bounds.bottom};
            ClientToScreen(canvas, &corner);
            ClientToScreen(canvas, &opposite);
            bounds = {corner.x, corner.y, opposite.x, opposite.y};
            ClipCursor(&bounds);
        }
        centerCursor();
    }
    else
    {
        ClipCursor(nullptr);
        if (m_window)
            glfwSetInputMode(m_window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
#endif
    damage(1);
}

//========================================================================
void TrainView::cameraChanged()
//========================================================================
{
#ifdef _WIN32
    // A first-person view that keeps spinning after a flick is disorienting.
    touchpad.inertia = tw->settings.camera != CameraView::Fly &&
                       tw->settings.camera != CameraView::Train &&
                       tw->settings.camera != CameraView::Chase;
#endif
    cameras.cameraChanged();
}

//************************************************************************
//
// * Mouse and keyboard input the interface did not take
//========================================================================
int TrainView::handleInput(const InputEvent &e)
{
    if (tw->games.mouse(e))
        return 1;
    // editing a control point sees every event before the camera does
    if (editor.editInProgress(e))
        return 1;
    // V and B, for the sea's waves, in any camera
    if (e.type == InputType::KeyDown && waterKey(e))
        return 1;

    // see if the ArcBall will handle the event - if it does,
    // then we're done
    // note: the arcball only gets the event if we're in world view
    if (tw->settings.camera == CameraView::World)
        if (cameras.arcball.handle(e))
            return 1;

    // Riding the train, drags turn the rider's head; chasing it, they swing
    // the camera round it.
    if (cameras.turningLook() && cameras.handleTrainLook(e))
        return 1;

    // The observer camera takes held keys, right drags and the wheel.
    if (tw->settings.camera == CameraView::Fly && flyEvent(e))
        return 1;

    switch (e.type)
    {
    // Mouse button being pushed event
    case InputType::Push:
        return pushEvent(e) ? 1 : 0;

        // Mouse button release event
    case InputType::Release: // button release
        damage(1);
        return 1;

    // highlight the handle under the mouse
    case InputType::Move:
        editor.hover(e.x, e.y);
        return 1;

    // in order to get keyboard events, we need to accept focus
    case InputType::Focus:
        return 1;

    case InputType::Enter:
        return 1;

    case InputType::KeyDown:
        if (editor.editKey(e))
            return 1;
        if (e.key == 'p')
        {
            editor.printSelected();
            return 1;
        }
        break;
    default:
        break;
    }

    return 0;
}

// The observer camera's events: the mouse while it steers, the editing
// commands, then flying. True when used.
bool TrainView::flyEvent(const InputEvent &e)
{
    if (mouseCaptured && !tw->games.active() && capturedMouseEvent(e))
        return true;
    // Esc frees the mouse; it must not reach the window, which would close.
    if (e.type == InputType::KeyDown && e.key == Key::Escape)
    {
        setMouseCaptured(false);
        return true;
    }
    // Editing commands first: none of them is a flying key (see
    // EditKeys.h), so G, R, Alt + D, Delete and Ctrl + Z still work here.
    if (e.type == InputType::KeyDown && editor.editKey(e))
        return true;
    // building: the wheel sets how far ahead a new point goes
    if (e.type == InputType::Wheel && editor.flyBuilding())
    {
        editor.adjustPlaceDepth(e.dy);
        return true;
    }
    const float speedBefore = cameras.flyCam.speed();
    const int used = cameras.flyCam.handle(e);
    if (cameras.flyCam.speed() != speedBefore)
        damage(1); // the panel shows the new speed
    if (used)
        return true;
    // Home puts the observer back at the world camera's viewpoint (R
    // tilts the selected control point).
    if (e.type == InputType::KeyDown && tw->keys.matches(KeyBinds::Action::FlyToWorld, e))
    {
        cameras.placeFlyCamAtWorldView();
        return true;
    }
    // F turns to face the train, so it is easy to find again.
    if (e.type == InputType::KeyDown && tw->keys.matches(KeyBinds::Action::FlyFaceTrain, e))
    {
        const Pnt3f target = cameras.trainPosition();
        cameras.flyCam.lookAt(target.x, target.y, target.z);
        return true;
    }
    return false;
}

// The mouse while it steers the observer camera (setMouseCaptured). True
// when used; losing the focus frees it and goes on to the camera.
bool TrainView::capturedMouseEvent(const InputEvent &e)
{
    switch (e.type)
    {
    case InputType::Move:
    case InputType::Drag: {
        // The cursor is hidden and kept at the centre; its offset is the turn.
        const int dx = e.x - w() / 2;
        const int dy = e.y - h() / 2;
        if (dx != 0 || dy != 0)
        {
            cameras.flyCam.mouseLook((float)dx, (float)dy);
            centerCursor();
        }
        return true;
    }
    // With Edit on the mouse buttons build, as in Minecraft: left
    // removes the point at the crosshair, right places a new one,
    // middle selects (picks) it. With Edit off a right click uses
    // what is in hand, as in Minecraft: throws a stone into the
    // sea at the crosshair (seen with World > Waves on Wave
    // Equation); the others do nothing.
    case InputType::Push:
        if (editor.canEdit())
            editor.flyBuildClick(e.button);
        else if (e.button == Mouse::Right)
            dropStone(w() / 2, h() / 2);
        return true;
    case InputType::Release:
        return true;
    case InputType::Unfocus:
    case InputType::Hide:
        setMouseCaptured(false);
        return false;
    default:
        return false;
    }
}

// A mouse button pressed that no camera took: the point editor's, or on empty
// space the start of a drag. True when used.
bool TrainView::pushEvent(const InputEvent &e)
{
    if (editor.pushEvent(e))
        return true;
    if (e.button != Mouse::Left)
        return false;
    // dragging empty space orbits (Alt pans), so one finger is enough on a touchpad
    if (editor.selectedCube < 0 && tw->settings.camera == CameraView::World)
        cameras.arcball.beginDrag(e.x, e.y, (e.state & Mod::Alt) != 0);
    // In the observer camera a click on empty space captures the mouse
    // for spectator-style mouse look (Esc frees it).
    else if (editor.selectedCube < 0 && tw->settings.camera == CameraView::Fly)
        setMouseCaptured(true);
    damage(1);
    return true;
}

//************************************************************************
//
// * What the point editor and the cameras ask of the view (SceneView.h)
//========================================================================
SceneSettings &TrainView::settings() const
{
    return tw->settings;
}

const KeyBinds &TrainView::keys() const
{
    return tw->keys;
}

CTrack &TrainView::track() const
{
    return *m_pTrack;
}

SceneView::Show TrainView::show() const
{
    Show now;
    now.clock = tw->showClock;
    now.chaseBlend = tw->chaseBlend;
    now.autoShot = tw->autoShot();
    return now;
}

void TrainView::sceneChanged()
{
    tw->damageMe();
}

void TrainView::pushHistory(const TrackHistory::Snapshot &before)
{
    tw->pushHistory(before);
}

void TrainView::undoEdit()
{
    tw->undoEdit();
}

void TrainView::redoEdit()
{
    tw->redoEdit();
}

EditRules *TrainView::rules() const
{
    return tw->trials.active() ? &tw->trials : nullptr;
}

void TrainView::removePoint()
{
    deletePointCB(tw);
}

// The Fly camera's crosshair at the centre of a w x h view.
static void paintCrosshair(EditOverlay::Painter &painter, int w, int h)
{
    const float cx = static_cast<float>(w) * .5f, cy = static_cast<float>(h) * .5f;
    const ui::Color mark = EditOverlay::colour(1.0f, 1.0f, 1.0f, 0.7f);
    painter.flatLine(cx - 8, cy, cx - 3, cy, 2.0f, mark);
    painter.flatLine(cx + 3, cy, cx + 8, cy, 2.0f, mark);
    painter.flatLine(cx, cy - 8, cx, cy - 3, 2.0f, mark);
    painter.flatLine(cx, cy + 3, cx, cy + 8, 2.0f, mark);
}

// Lays out the handles on the selected point and the other editing aids
// (into m_editOverlay, which the interface draws: EditOverlay.h) and updates
// the status line, with the camera this frame was drawn with. No OpenGL, so
// both renderers call it (step 10g).
void TrainView::layOutEditOverlay()
{
    m_editOverlay.clear();
    const TransformGizmo::Camera *const camera = cameras.lastCamera();
    if (camera == nullptr)
        return;
    EditOverlay::Painter painter(*camera, m_editOverlay);

    editor.paintHandles(painter);

    // Track > Samples: where the rails were subdivided, over everything
    if (tw->settings.showSamples && m_pTrack->points.size() >= 4)
        m_trackRenderer.paintSamples(*m_pTrack, static_cast<TrackSplineType>(tw->settings.spline),
                                     tw->settings.adaptiveTrack, painter);

    // Ride > Cage: what the smooth train is subdivided from (not in the
    // Train camera, which sits in the train and does not draw it)
    if (tw->settings.showCage && tw->settings.camera != CameraView::Train)
        TrainModel::paintCage(*m_pTrack, static_cast<TrackSplineType>(tw->settings.spline),
                              animationTime(), painter);

    // the track trials: rock in the way, how the last ride went
    if (tw->trials.active())
        tw->trials.paint(painter);

    // placing a point, on the track or building in Fly
    const bool building = editor.flyBuilding();
    const int aimed = building ? editor.crosshairPoint() : -1;
    editor.paintPlacing(painter, building, aimed);
    if (tw->settings.camera == CameraView::Fly)
        paintCrosshair(painter, w(), h());

    // the interface shows it above the hotbar (GameMenu.cpp)
    m_statusText = editor.statusLine(building, aimed);
}

//************************************************************************
//
// * this is the code that actually draws the window
//   it puts a lot of the work into other routines to simplify things
//========================================================================
void TrainView::draw()
{
    // a request made while drawing (a timer, the interface) asks for another frame
    m_needsDraw = false;
    // A new window (or GL context) needs the touchpad's hook again; the
    // window proc is wrapped once the window exists (attach()).
#ifdef _WIN32
    if (m_hwnd)
        touchpad.attach(m_hwnd, touchpadAccepts, touchpadMoves, this);
#endif
    // Ride > Smooth Train: which of the train's shapes both renderers draw
    if (tw)
        TrainModel::setSubdivision(tw->settings.smoothTrain ? tw->settings.smoothLevel : 0);
    // a point carried in Fly follows the camera, which may have flown since
    editor.followCamera();
    // Renderer: Vulkan (step 10f): the same frame without OpenGL
    if (tw && tw->vulkan)
    {
        drawVulkan(*tw->vulkan);
        if (tw->vulkanError.empty()) // (else the window is closing: main says why)
            finishAutomatedFrame();
        return;
    }
    drawFrame();
    // the title and the screens before Play show over the dirt, with no world
    if (tw && (frameShowsScene || !tw->menu.inWorld()))
        tw->drawInterface();
    finishAutomatedFrame();
}

// A new GL context starts without our textures, shaders and frame
// buffers; let the track and the lighting rebuild them.
void TrainView::newContext()
{
    // The OpenGL functions are looked up once per context: looking them
    // up again every frame cost about 7 ms on a laptop.
    if (!gladLoadGL())
        throw std::runtime_error("Could not initialize GLAD!");
    m_contextValid = true;
    m_trackRenderer.releaseResources();
    TrainModel::releaseTextures();
    m_land.releaseResources();
    m_ocean.releaseResources();
    lighting.invalidate();
    effects.invalidate();
    PixelArt::forgetUploads(); // which of the old names were solid
    m_guiRenderer.forget();
    perfGpu.forget();
    glRenderer = glText(GL_RENDERER);
    glVersionText = glText(GL_VERSION);
}

// The fixed pipeline's lights.
static void setClassicLights(bool topView)
{
    // enable the lighting
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);

    // top view only needs one light
    if (topView)
    {
        glDisable(GL_LIGHT1);
        glDisable(GL_LIGHT2);
    }
    else
    {
        glEnable(GL_LIGHT1);
        glEnable(GL_LIGHT2);
    }

    //*********************************************************************
    //
    // * set the light parameters
    //
    //**********************************************************************
    GLfloat lightPosition1[] = {0, 1, 1, 0}; // {50, 200.0, 50, 1.0};
    GLfloat lightPosition2[] = {1, 0, 0, 0};
    GLfloat lightPosition3[] = {0, -1, 0, 0};
    GLfloat yellowLight[] = {0.5f, 0.5f, .1f, 1.0};
    GLfloat whiteLight[] = {1.0f, 1.0f, 1.0f, 1.0};
    GLfloat blueLight[] = {.1f, .1f, .3f, 1.0};
    GLfloat grayLight[] = {.3f, .3f, .3f, 1.0};

    glLightfv(GL_LIGHT0, GL_POSITION, lightPosition1);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, whiteLight);
    glLightfv(GL_LIGHT0, GL_AMBIENT, grayLight);

    glLightfv(GL_LIGHT1, GL_POSITION, lightPosition2);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, yellowLight);

    glLightfv(GL_LIGHT2, GL_POSITION, lightPosition3);
    glLightfv(GL_LIGHT2, GL_DIFFUSE, blueLight);
}

//************************************************************************
//
// * Draw one frame of the scene from the selected camera
//========================================================================
void TrainView::drawFrame()
{
    // Setup's processor time includes loading the OpenGL functions
    const double setupStart = PerfStats::clock();

    if (!m_contextValid)
        newContext();

    // The graphics card's timestamps go into this frame's set of queries
    // (PerfGpu.h); the frame was begun by TrainWindow::drawNow().
    perfGpuOn = perf.enabled() && PerfGpu::available();
    if (perfGpuOn)
    {
        perfGpu.attach(&perf);
        perfGpu.beginFrame(perf, perf.currentId());
    }
    else
        perf.setGpuStamp(nullptr, nullptr);
    perf.begin(PerfStage::Setup, setupStart);

    // The first frames show how far the world is built, instead of a white
    // window that does not answer until it is done.
    frameShowsScene = false;
    if (!worldReady())
    {
        perf.end(PerfStage::Setup, PerfStats::clock());
        return;
    }
    frameShowsScene = true;
    const bool advanced = advancedLightingOn();

    // Set up the view port
    glViewport(0, 0, w(), h());

    // clear the window, be sure to clear the Z-Buffer too
    if (advanced)
    {
        float sky[3];
        AdvancedLighting::skyColor(tw->settings.timeOfDay, sky);
        glClearColor(sky[0], sky[1], sky[2], 0);
    }
    else
        glClearColor(0, 0, .3f, 0); // background should be blue

    // we need to clear out the stencil buffer since we'll use
    // it for shadows
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_DEPTH);

    // Blayne prefers GL_DIFFUSE
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);

    // prepare for projection
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    setProjection(); // put the code to set up matrices here

    // Remember this frame's camera for picking, Fly handover and the edit
    // overlay so layOutEditOverlay() reuses these matrices instead of calling
    // setProjection() again (which would advance Chase twice per frame).
    double drawnView[16], drawnProjection[16];
    glGetDoublev(GL_MODELVIEW_MATRIX, drawnView);
    glGetDoublev(GL_PROJECTION_MATRIX, drawnProjection);
    cameras.frameDrawn(drawnView, drawnProjection);

    setClassicLights(tw->settings.camera == CameraView::Top);

    // Phase 3e of the Video Settings: with Lighting: Classic, the train's
    // headlight, one more fixed light (GL_LIGHT3, a spotlight: ClassicFrame.h);
    // the shader path lights it itself, so off there
    BlockMesh::setSpotLight(classicHeadlight(advanced));

    //*********************************************************************
    // now draw the ground plane
    //*********************************************************************
    // set to opengl fixed pipeline(use opengl 1.x draw function)
    glUseProgram(0);
    perf.end(PerfStage::Setup, PerfStats::clock());

    // Shadow maps, per-pixel lighting, water and post effects
    if (advanced)
        drawAdvanced();
    else
        drawClassic();
    finishGlFrame();
}

// The scene with Lighting: Classic, OpenGL's fixed lights: the ground and
// what stands on it, the planar shadows, then the rain.
void TrainView::drawClassic()
{
    constexpr bool kShaderPath = false; // (for ClassicFrame.h's rules)
    {
        PerfScope scene(PerfStage::Scene);
        if (ClassicFrame::horizonWanted(kShaderPath, tw->settings.camera == CameraView::Fly))
            drawFlyHorizon();

        // the island is lit like everything else: its cliffs need the shading
        setupFloor();
        drawGround();

        //*********************************************************************
        // now draw the object and we need to do it twice
        // once for real, and then once for shadows
        //*********************************************************************
        setupObjects();

        // ADR 0032: the sea is the world's, not the picture's
        const bool sea = ClassicFrame::seaWanted(kShaderPath, tw->settings.water);
        if (sea)
            drawClassicSeaFloor();
        drawStuff();
        if (sea)
            drawClassicSea();
    }

    // this time drawing is for shadows (except for top view). They are
    // flattened onto y = 0, which is only right on the level editor island
    // (ClassicFrame.h: Vulkan draws them by the same rule).
    if (ClassicFrame::shadowsWanted(kShaderPath, tw->settings.graphics.shadowsOn(),
                                    tw->settings.camera == CameraView::Top, sceneryOn()))
    {
        PerfScope shadows(PerfStage::Shadows);
        setupShadows();
        drawStuff(true);
        unsetupShadows();
    }

    // Phase 3e: the rain last, over the planar shadows too (ClassicFrame.h)
    {
        float inverse[16], view[16];
        for (int i = 0; i < 16; ++i)
            view[i] = static_cast<float>(cameras.lastCamera()->view[i]);
        if (!invert(view, inverse))
            identity(inverse);
        const float eye[3] = {inverse[12], inverse[13], inverse[14]};
        classicRain(kShaderPath, eye, m_rainLines);
        if (!m_rainLines.empty())
            drawClassicRain(m_rainLines);
    }
}

// After the scene: the window's own frame buffer again, OpenGL's fixed
// pipeline, the whole window; then the editing aids laid out for the
// interface to draw over it (as with Vulkan).
void TrainView::finishGlFrame()
{
    PerfScope overlay(PerfStage::Overlay);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(0);
    glViewport(0, 0, w(), h());
    layOutEditOverlay();
}

//************************************************************************
//
// * ADR 0032: the sea with Lighting: Classic. Its floor with the fixed
//   lights (BlockMesh's shader for them), without the fish (Vulkan's fixed
//   lights have none); then, after everything else, the sea's plane at its
//   height out to the horizon, half see-through, depth tested, not
//   written, with no planar shadow on it (ClassicFrame.h: Vulkan draws it
//   by the same numbers).
//========================================================================
void TrainView::drawClassicSeaFloor()
{
    PerfScope part(PerfStage::Ocean);
    // (no planar shadow on it, as Vulkan's sea floor; under the island the
    // floor's mark kept for its shadows)
    setupUnder();
    m_ocean.draw(false, animationTime(), -1e9f, false);
    setupObjects();
}

void TrainView::drawClassicSea()
{
    PerfScope part(PerfStage::Water);
    float corners[4][3];
    ClassicFrame::seaCorners(OceanWorld::waterLevel(), corners);
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT |
                 GL_STENCIL_BUFFER_BIT);
    glUseProgram(0);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    // under the island the sea fails the depth test: the floor's mark (its
    // planar shadows) kept there; where the sea shows, no shadow on it
    setupUnder();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glColor4fv(ClassicFrame::kSeaColour);
    glBegin(GL_QUADS);
    for (const float (&corner)[3] : corners)
        glVertex3fv(corner);
    glEnd();
    glPopAttrib();
}

//************************************************************************
//
// * Ground out to the horizon for the observer camera. The checkered floor
//   ends at 100 units; past it the sky colour would fill the whole view, so
//   flying out or looking down far would lose any sense of up and down.
//========================================================================
void TrainView::drawFlyHorizon()
//========================================================================
{
    // (its size, colour and corners shared with Vulkan: ClassicFrame.h)
    float corners[4][3];
    ClassicFrame::horizonCorners(corners);
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_LIGHTING);
    glDisable(GL_STENCIL_TEST); // keep shadows on the checkered floor only
    // Drawn first without writing depth, so the floor and everything else simply
    // paint over it; a depth-tested plane this large would z-fight the floor.
    glDepthMask(GL_FALSE);
    glColor3fv(ClassicFrame::kHorizonColour);
    glBegin(GL_QUADS);
    glNormal3f(0, 1, 0);
    for (const float (&corner)[3] : corners)
        glVertex3fv(corner);
    glEnd();
    glPopAttrib();
}

//************************************************************************
//
// * This sets up both the Projection and the ModelView matrices
//   HOWEVER: it doesn't clear the projection first (the caller handles
//   that) - its important for picking
//========================================================================
void TrainView::setProjection()
//========================================================================
{
    // The camera's matrices are worked out as plain numbers (step 1 of the
    // move to Vulkan, docs/adr/0022); OpenGL only takes them. The projection
    // is multiplied onto what the caller left there: the identity, or the
    // pick matrix when picking.
    CameraMatrices camera;
    cameras.cameraMatrices(camera);
    glMatrixMode(GL_PROJECTION);
    glMultMatrixf(camera.projection);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(camera.view);
}

//************************************************************************
//
// * Is there a block of the island or the sea floor at p? (for the Chase camera)
//========================================================================
bool TrainView::chaseBlocked(const Pnt3f &p) const
{
    // with Vulkan the blocks are in the world it draws (OpenGL's are not loaded)
    if (tw->vulkan)
    {
        const VulkanScene *world = tw->vulkan->world();
        return world && world->solidAt(p.x, p.y, p.z);
    }
    return m_land.solidAt(tw->settings.world, p.x, p.y, p.z) || m_ocean.solidAt(p.x, p.y, p.z);
}

std::vector<LandWorld::Sight> TrainView::landSights()
{
    if (tw->vulkan)
    {
        const VulkanScene *world = tw->vulkan->world();
        if (world && world->moving())
            return LandWorld::sights(*world->moving(), animationTime());
        return {};
    }
    const std::shared_ptr<const LandWorld::Moving> moving = m_land.moving();
    return moving ? LandWorld::sights(*moving, animationTime()) : std::vector<LandWorld::Sight>();
}

//************************************************************************
//
// * this draws all of the stuff in the world
//
//	NOTE: if you're drawing shadows, DO NOT set colors (otherwise, you get
//       colored shadows). this gets called twice per draw
//       -- once for the objects, once for the shadows
//========================================================================
void TrainView::drawStuff(bool doingShadows)
{
    // Draw the control points
    // don't draw the control points if you're driving
    // (otherwise you get sea-sick as you drive through them)
    // they are editing aids rather than part of the scene, so they cast no
    // shadows; the selected one is orange. Hidden until Edit is switched on.
    if (editor.canEdit() && !doingShadows)
    {
        for (size_t i = 0; i < m_pTrack->points.size(); ++i)
        {
            if (!editor.allowed(static_cast<int>(i)))
                continue;
            unsigned char colour[3];
            ControlPointShape::colour(static_cast<int>(i) == editor.selectedCube, colour);
            glColor3ubv(colour);
            m_pTrack->points[i].draw();
        }
    }
    // draw the track: blocky pixel-art sleepers (evenly spaced by arc length)
    // and square iron rails, see TrackRenderer
    if (m_pTrack->points.size() >= 4 && !tw->settings.laying)
    {
        const TrackSplineType splineType = static_cast<TrackSplineType>(tw->settings.spline);
        PerfScope part(PerfStage::Track);
        m_trackRenderer.draw(*m_pTrack, splineType, doingShadows, tw->settings.adaptiveTrack,
                             doingShadows && lighting.inCoarseShadowPass()
                                 ? -1.f
                                 : static_cast<float>(tw->showClock));
    }

    // wooden trestles where the track is high above the scenery
    if (sceneryOn() && m_pTrack->points.size() >= 4 && !tw->settings.laying)
    {
        PerfScope part(PerfStage::Supports);
        drawSupports(doingShadows);
    }

    // draw the train: a locomotive and five carts with riders (TrainModel).
    // Left out of the cached coarse shadow map while the fine one holds the
    // train's whole shadow, so the coarse map need not be redrawn as it moves
    // (and always, while it is stamped on that map in a pass of its own).
    if (!(doingShadows && lighting.inCoarseShadowPass() && !lighting.farShadowHasTrain()))
        drawTrain(doingShadows);

    // the island's see-through water and glass last, blended over everything
    // behind them (only the glass when the sea's shader draws the water after
    // the scene: landWaterLater)
    if (!doingShadows)
    {
        PerfScope part(PerfStage::Water);
        lighting.setTranslucent(true);
        if (landWaterLater)
            m_land.drawGlass(tw->settings.world);
        else
            m_land.drawWater(tw->settings.world);
        lighting.setTranslucent(false);
    }
}

void TrainView::drawTrain(bool doingShadows)
{
    if (m_pTrack->points.size() < 4)
        return;
    const TrackSplineType splineType = static_cast<TrackSplineType>(tw->settings.spline);
    PerfScope part(PerfStage::Train);
    TrainModel::draw(*m_pTrack, splineType, doingShadows, animationTime(),
                     tw->settings.camera != CameraView::Train);
}
