/************************************************************************
     File:        TrainWindow.cpp

     Author:     
                  Michael Gleicher, gleicher@cs.wisc.edu

     Modifier
                  Yu-Chi Lai, yu-chi@cs.wisc.edu
     
     Comment:     See TrainWindow.H.

*************************************************************************/

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "TrainWindow.H"
#include "TourShow.h"
#include "TourStory.h"
#include "TourAudio.h"
#include "TrainView.H"
#include "Ui/PixelFont.h"
#include "VulkanGame.h"
#include "AppControl.h"
#include "CallBacks.H"
#include "TexturePack.h"
#include "WindowsKey.h"
#include "Utilities/Platform.H"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <imm.h>
#include <mmsystem.h> // timeBeginPeriod: the Max FPS waits to the millisecond
#else
#include <cstdlib>
#endif

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

namespace
{
// The keys set in Options > Controls, as a block game's options file.
const char kKeyBindsFile[] = "data/keybinds.txt";
// The window starts this size: the Grand Tour wants a wide view.
const int kStartWidth = 1180;
const int kStartHeight = 720;
// One step of the train's speed setting.
const double kStepSeconds = 1.0 / TrainWindow::kStepsPerSecond;
// After a longer stall (a dragged window, a breakpoint) the train goes on
// from where it was rather than jumping ahead.
const double kLongestStep = 0.25;
// The performance screen (F3) is drawn again at least this often.
const double kPerfRefreshSeconds = 0.25;
TrainWindow *windowOf(GLFWwindow *w)
{
    return static_cast<TrainWindow *>(glfwGetWindowUserPointer(w));
}

void reportGlfwError(int code, const char *description)
{
    std::fprintf(stderr, "GLFW error %d: %s\n", code, description);
}

#ifdef _WIN32
// The property on the window that leads its procedure back to the TrainWindow.
const wchar_t kWindowProperty[] = L"RollerCoasters.TrainWindow";
// ... and the one that keeps GLFW's own procedure, which the hook passes on to.
const wchar_t kPreviousProperty[] = L"RollerCoasters.Previous";

// Touchpad scrolling and pinching: the view reads the wheel messages itself,
// before GLFW drops their fractions' modifier flags (TrainView::systemWheel).
// While the menu is open the wheel scrolls its lists instead.
LRESULT CALLBACK wheelProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    TrainWindow *tw = static_cast<TrainWindow *>(GetPropW(hwnd, kWindowProperty));
    if (tw && (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) && !tw->menu.open() &&
        tw->trainView->systemWheel(message, wParam, lParam))
        return 0;
    const WNDPROC previous = reinterpret_cast<WNDPROC>(GetPropW(hwnd, kPreviousProperty));
    return previous ? CallWindowProcW(previous, hwnd, message, wParam, lParam)
                    : DefWindowProcW(hwnd, message, wParam, lParam);
}
#else
// The monitor holding most of the window (the first one if it is on none).
GLFWmonitor *monitorUnderWindow(GLFWwindow *window)
{
    int x = 0, y = 0, width = 0, height = 0;
    glfwGetWindowPos(window, &x, &y);
    glfwGetWindowSize(window, &width, &height);
    int count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    GLFWmonitor *best = count > 0 ? monitors[0] : nullptr;
    long bestArea = 0;
    for (int i = 0; i < count; ++i)
    {
        const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
        if (!mode)
            continue;
        int mx = 0, my = 0;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        const int across = std::min(x + width, mx + mode->width) - std::max(x, mx);
        const int down = std::min(y + height, my + mode->height) - std::max(y, my);
        const long area = across > 0 && down > 0 ? static_cast<long>(across) * down : 0;
        if (area > bestArea)
        {
            bestArea = area;
            best = monitors[i];
        }
    }
    return best;
}
#endif
} // namespace

//************************************************************************
//
// * The world, the track and the view; the window comes in open()
//========================================================================
TrainWindow::TrainWindow()
{
    trainView = new TrainView();
    trainView->tw = this;
    trainView->m_pTrack = &m_Track;
    keys.loadFile(kKeyBindsFile); // the defaults until a key is changed
    savedOptions.loadFile();
    materials.loadFile(); // the defaults until a material is changed
    keys.applyTo(trainView->cameras.flyCam);
    listTexturePacks();
    // The program opens on the demo: the Grand Tour seen from the train.
    // P (or the hotbar's last slot) starts the ride.
    grandTourCB(this);
}

TrainWindow::~TrainWindow()
{
    if (window)
    {
#ifdef _WIN32
        WindowsKeyHook::stop();
#endif
        trainView->make_current();
        delete trainView; // also takes the touchpad's hook off the window
        if (vulkan)
            vulkan->stop(); // before the window its surface is on
#ifdef _WIN32
        // GLFW's procedure back in place, so it sees the window go
        HWND hwnd = glfwGetWin32Window(window);
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(GetPropW(hwnd, kPreviousProperty)));
        RemovePropW(hwnd, kWindowProperty);
        RemovePropW(hwnd, kPreviousProperty);
#endif
        glfwDestroyWindow(window);
        glfwTerminate();
    }
    else
        delete trainView;
}

//************************************************************************
//
// * The window and its OpenGL context
//========================================================================
bool TrainWindow::open(std::string &error, bool useVulkan, bool allowGeneration)
{
    glfwSetErrorCallback(reportGlfwError);
    // Vulkan: its loader first, for GLFW to use (before glfwInit)
    if (useVulkan)
    {
        vulkan = std::make_unique<VulkanGame>();
        vulkan->renderer().allowDlss(!automated || settings.graphics.dlss != 0 ||
                                     settings.graphics.frameGeneration);
        if (!VulkanGame::load(error, allowGeneration && settings.graphics.frameGeneration
                                         ? &vulkan->renderer().generation()
                                         : nullptr))
        {
            vulkan.reset();
            return false;
        }
    }
#ifndef _WIN32
    // Nothing in the program takes typed text, and an input method (a
    // Chinese one through IBus or Fcitx) would catch W A S D for its
    // composition window: X11 programs ask XMODIFIERS for one, so tell them
    // there is none, as ImmAssociateContextEx does on Windows (open() below).
    // GLFW reads it once, in glfwInit() (XSetLocaleModifiers, XOpenIM); the
    // old value comes back after, so programs started from here (the file
    // manager of Open Folder) keep their input method.
    const char *const oldModifiers = std::getenv("XMODIFIERS");
    const std::string keptModifiers = oldModifiers ? oldModifiers : "";
    setenv("XMODIFIERS", "@im=none", 1);
    const bool glfwStarted = glfwInit() == GLFW_TRUE;
    if (oldModifiers)
        setenv("XMODIFIERS", keptModifiers.c_str(), 1);
    else
        unsetenv("XMODIFIERS");
#else
    const bool glfwStarted = glfwInit() == GLFW_TRUE;
#endif
    if (!glfwStarted)
    {
        error = "the window system could not be started (GLFW)";
        return false;
    }
    glfwDefaultWindowHints(); // (a second open(), after Vulkan could not start)
    if (useVulkan)
        // no OpenGL context: Vulkan draws into the window through a surface
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    else
    {
        // The drawing uses the fixed-function pipeline next to shaders, so a
        // compatibility context (GLFW's default); a stencil buffer for the
        // planar shadows.
        glfwWindowHint(GLFW_STENCIL_BITS, 8);
        glfwWindowHint(GLFW_DEPTH_BITS, 24);
        glfwWindowHint(GLFW_ALPHA_BITS, 8);
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    // F11 on Linux makes it a fullscreen window (switchFullscreen), which
    // GLFW would otherwise minimise whenever another window takes the focus.
    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);
    if (automated && !visibleBenchmark)
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    // The start size grows with the display's scaling (150 % makes it half
    // as big again); the interface's GUI scale follows the window.
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    window =
        glfwCreateWindow(kStartWidth, kStartHeight, "Train and Roller Coaster", nullptr, nullptr);
    if (!window)
    {
        error = "no OpenGL window could be made (is the graphics driver installed?)";
        glfwTerminate();
        return false;
    }
    if (useVulkan)
    {
        if (!vulkan->start(window, error, vulkanValidation))
        {
            const bool retry = allowGeneration && settings.graphics.frameGeneration;
            const std::string why = vulkan->renderer().generation().status();
            vulkan.reset();
            glfwDestroyWindow(window);
            window = nullptr;
            glfwTerminate();
            // If the optional proxy cannot start on this driver, preserve
            // Vulkan and DLSS SR. Retry exactly once with the system loader.
            if (retry && open(error, true, false))
            {
                vulkan->renderer().generation().unavailable(why.empty() ? "FG startup failed"
                                                                        : why);
                error.clear();
                return true;
            }
            return false;
        }
    }
    else
    {
        glfwMakeContextCurrent(window);
        glfwSwapInterval(1);
    }
    glfwSetWindowUserPointer(window, this);
    glfwSetKeyCallback(window, keyCallback);
    glfwSetMouseButtonCallback(window, buttonCallback);
    glfwSetCursorPosCallback(window, cursorCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetWindowFocusCallback(window, focusCallback);
    glfwSetCursorEnterCallback(window, enterCallback);
    glfwSetCharCallback(window, charCallback);
    glfwSetFramebufferSizeCallback(window, sizeCallback);
    glfwSetWindowRefreshCallback(window, refreshCallback);
    glfwSetDropCallback(window, dropCallback);
#ifndef _WIN32
    // The windowed size and place F11 comes back to, kept up to date while
    // the window is neither fullscreen nor maximized: X11 restores a
    // maximized window later, when the window manager gets to it, so it
    // cannot be read back at the moment F11 is pressed.
    glfwGetWindowPos(window, &m_windowedX, &m_windowedY);
    glfwGetWindowSize(window, &m_windowedWidth, &m_windowedHeight);
    glfwSetWindowPosCallback(window, windowMovedCallback);
    glfwSetWindowSizeCallback(window, windowSizedCallback);
#endif

#ifdef _WIN32
    HWND hwnd = glfwGetWin32Window(window);
    // Nothing in the program takes typed text, and a Chinese input method
    // would catch W A S D for its composition window: switch it off here.
    // A null context with 0 detaches the input method (documented), though
    // the SAL annotation says _In_.
#pragma warning(suppress : 6387)
    (void)ImmAssociateContextEx(hwnd, nullptr, 0);
    // GLFW's procedure is stored before the hook goes in, which passes everything on to it.
    SetPropW(hwnd, kPreviousProperty,
             reinterpret_cast<HANDLE>(GetWindowLongPtrW(hwnd, GWLP_WNDPROC)));
    SetPropW(hwnd, kWindowProperty, this);
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(wheelProc));
    // The Windows key does nothing while the world is played (WindowsKey.h).
    WindowsKeyHook::setWindow(hwnd);
#endif

    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    trainView->attach(window);
    trainView->resize(width, height);
    return true;
}

void TrainWindow::close()
{
    if (window)
        glfwSetWindowShouldClose(window, GLFW_TRUE);
}

//************************************************************************
//
// * The loop: events, timers, the train, and a frame when one is asked for
//========================================================================
#ifdef _WIN32
namespace
{
// Occluded windows can still wait a full system tick despite timeBeginPeriod.
// Wait for either the frame deadline or native input, including GLFW wakeups.
bool waitForFrameOrInput(double seconds)
{
    struct FrameTimer
    {
        HANDLE handle =
            CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                   TIMER_MODIFY_STATE | SYNCHRONIZE);
        ~FrameTimer()
        {
            if (handle)
                CloseHandle(handle);
        }
    };
    static thread_local FrameTimer timer;
    LARGE_INTEGER due{};
    due.QuadPart = -static_cast<LONGLONG>(std::ceil(seconds * 1e7)); // relative, in 100 ns units
    if (!timer.handle || !SetWaitableTimer(timer.handle, &due, 0, nullptr, nullptr, FALSE))
        return false;
    return MsgWaitForMultipleObjectsEx(1, &timer.handle, INFINITE, QS_ALLINPUT,
                                       MWMO_INPUTAVAILABLE) != WAIT_FAILED;
}
} // namespace
#endif

void TrainWindow::pumpEvents(double seconds)
{
#ifdef _WIN32
    // Leave longer idle waits to GLFW. Older systems may reject the timer.
    if (seconds > 0.0 && seconds <= 1.0 / 30.0 && waitForFrameOrInput(seconds))
    {
        glfwPollEvents();
        return;
    }
#endif
    // Windows waits in whole milliseconds and cuts the rest off: the last
    // 0.4 ms before a capped frame would wait 0 ms, again and again, and
    // spin the loop. Round up instead; FramePacer keeps the pace even.
    if (seconds > 0.0)
        glfwWaitEventsTimeout(std::ceil(seconds * 1000.0) / 1000.0);
    else
        glfwPollEvents();
}

void TrainWindow::run()
{
    TourAudio::Player audio;
    platform::setEventPump(pumpEvents);
#ifdef _WIN32
    // Windows wakes a wait on its clock's tick, every 15.6 ms unless asked
    // for 1 ms: the cap's waits (8.3 ms at 120) would come out as 15.6.
    const bool fineClock = timeBeginPeriod(1) == TIMERR_NOERROR;
#endif
    // Only an explicitly visible benchmark can measure Frame Generation:
    // the driver suspends interpolation while the window is unfocused.
    if (!automated || visibleBenchmark)
    {
        glfwShowWindow(window);
        glfwFocusWindow(window);
        if (visibleBenchmark)
        {
            const double deadline = glfwGetTime() + 30.0;
            // GLFW focus can be local to our input queue even when another
            // process owns the foreground window and DLSS-G stays idle.
            const auto focused = [this]() {
#ifdef _WIN32
                return GetForegroundWindow() == glfwGetWin32Window(window);
#else
                return glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
#endif
            };
            while (!glfwWindowShouldClose(window) && !focused() && glfwGetTime() < deadline)
                glfwWaitEventsTimeout(0.1);
            std::printf("Benchmark focus: %s\n", focused() ? "yes" : "no");
        }
    }
    while (!glfwWindowShouldClose(window))
    {
        m_pacer.setLimit(frameLimit()); // (nothing done while it stays the same)
        double now = glfwGetTime();
        // sleep until something is due: a timer, a frame already asked for;
        // while the train runs or the water, clouds and plants move (Lighting: Shader),
        // a frame every time the screen can show one (vsync sets the pace),
        // or as often as Max FPS lets
        double wait = 0.25;
        const double timer = platform::secondsToNextTimeout();
        if (timer >= 0.0 && timer < wait)
            wait = timer;
        const double frameDue = m_pacer.wait(now);
        // (not while minimised: nothing shows, and the swap may not wait)
        const bool shown = glfwGetWindowAttrib(window, GLFW_ICONIFIED) == 0;
        m_moving = ((settings.run && !settings.frozen) || settings.graphics.lighting ||
                    journey.active()) &&
                   shown;
        if (m_moving)
            wait = std::min(wait, frameDue);
        // the performance screen's numbers change even when nothing moves
        const bool perfShown = menu.perfShown && !automated;
        if (perfShown)
        {
            const double refresh = m_lastDraw + kPerfRefreshSeconds - now;
            if (refresh < wait)
                wait = refresh > 0.0 ? refresh : 0.0;
        }
        if (trainView->needsDraw())
            wait = std::min(wait, frameDue);
        if (m_fullscreenAsked >= 0)
            wait = 0.0;
        if (vulkan && shown && frameDue <= 0)
            vulkan->renderer().generation().simulationStart();
        pumpEvents(wait);
        {
            PerfScope update(PerfStage::Update);
            platform::runDueTimeouts();
        }
        switchFullscreen();
#ifdef _WIN32
        WindowsKeyHook::update(locksWindowsKey());
#endif

        // World > Freeze Time (T): the scene's clock stands still, and the
        // train with it; the cameras go on
        trainView->sceneClock.setFrozen(settings.frozen, PerfStats::clock());
        const bool moving = settings.run && !settings.frozen;

        now = glfwGetTime();
        if (moving)
        {
            PerfScope update(PerfStage::Update);
            // as far as the time since the last frame takes it
            if (!m_running)
                m_lastAdvance = now;
            const double seconds = std::min(now - m_lastAdvance, kLongestStep);
            m_lastAdvance = now;
            if (showClock >= 0)
            {
                if (trainView->frameShowsScene && shown)
                {
                    seekShow(TourShow::advance(showClock, seconds));
                    if (showClock >= TourShow::duration)
                        settings.run = false;
                }
            }
            else if (seconds > 0.0)
                advanceTrain(static_cast<float>(seconds / kStepSeconds));
            damageMe();
        }
        if (shown)
            showcase.advance(now);
        // Light the Archipelago: its train and cameras move by its own rules
        journey.sync(m_muted);
        if (journey.active())
        {
            const double seconds = m_journeyAt > 0.0 ? now - m_journeyAt : 0.0;
            m_journeyAt = now;
            // (a picture is of one moment, however long it takes to draw)
            const bool still = automated && trainView->automation &&
                               trainView->automation->mode == AppControl::Mode::Screenshot;
            if (trainView->frameShowsScene && shown && !menu.open() && !settings.frozen)
            {
                PerfScope update(PerfStage::Update);
                journey.advance(still ? 0.0f : static_cast<float>(seconds));
                damageMe();
            }
        }
        // Start the show clock only after the first scene frame is on screen.
        // Otherwise its load time becomes a jump on the very next frame.
        const bool restartAudio = !m_running;
        m_running = settings.run && !settings.frozen &&
                    (showClock < 0 || (trainView->frameShowsScene && shown));
        if (!automated)
            // (not under someone presenting)
            audio.update(m_running && !m_muted && showClock >= 0 && !showcase.active()
                             ? TourShow::elapsedAt(showClock)
                             : -1,
                         restartAudio && m_running);
        if (perfShown && now - m_lastDraw >= kPerfRefreshSeconds)
            trainView->damage(1);
        // keep the water, clouds and plants moving even when the train is stopped
        if (settings.graphics.lighting && shown)
            trainView->damage(1);
        // a frame asked for waits for its turn (Max FPS); the train has
        // moved meanwhile, as far as the time took it
        if (trainView->needsDraw() && m_pacer.wait(glfwGetTime()) <= 0.0)
            drawNow();
    }
    menu.flush(*this); // closed with the Materials screen open
#ifdef _WIN32
    if (fineClock)
        timeEndPeriod(1);
#endif
    platform::setEventPump(nullptr);
}

// Max FPS (0: none, as for the automated runs). While a world loads on its
// thread (Vulkan) at most 60 whatever it says: the loading screen's frames,
// thousands of them without a cap, took the processor and the card from the
// loading, which came out up to twice as long.
int TrainWindow::frameLimit() const
{
    constexpr int kLoading = 60;
    const int most = automated ? 0 : savedOptions.maxFps;
    if (!vulkan || !vulkan->loading())
        return most;
    return most > 0 ? std::min(most, kLoading) : kLoading;
}

void TrainWindow::drawNow()
{
    m_pacer.drew(glfwGetTime());
    trainView->make_current();
    // Time the frame for the performance screen (F3) or --benchmark only:
    // switched off, the stages cost nothing.
    PerfStats &perf = trainView->perf;
    const bool benchmark =
        trainView->automation && trainView->automation->mode == AppControl::Mode::Benchmark;
    perf.setEnabled(benchmark || (menu.perfShown && !automated));
    perf.beginFrame(PerfStats::clock(), benchmark || m_moving);
    trainView->cameras.coverRight(showcase.covers());
    trainView->draw();
    // (Vulkan shows its frame in draw(): VulkanRenderer::drawFrame)
    if (!vulkan)
    {
        // the driver may wait here for the screen's next refresh (vsync)
        PerfScope swap(PerfStage::Swap);
        glfwSwapBuffers(window);
    }
    perf.endFrame(PerfStats::clock());
    m_lastDraw = glfwGetTime();
}

//************************************************************************
//
// * Fullscreen (F11, or Lighting's Fullscreen)
//========================================================================
bool TrainWindow::fullscreen() const
{
    if (m_fullscreenAsked >= 0)
        return m_fullscreenAsked == 1;
    return m_fullscreen;
}

void TrainWindow::setFullscreen(bool on)
{
    // Not now: the switch resizes the window, and Windows sends the new
    // size and asks for a frame at once, which must not happen in the
    // middle of a frame (the menu's button) or of a key's callback.
    m_fullscreenAsked = on ? 1 : 0;
    trainView->damage(1);
}

void TrainWindow::switchFullscreen()
{
    if (vulkan && m_fullscreenAsked >= 0)
        vulkan->renderer().generation().pause();
    const int asked = m_fullscreenAsked;
    m_fullscreenAsked = -1;
    if (asked < 0 || !window)
        return;
    const bool on = asked == 1;
    if (on == m_fullscreen)
        return;
#ifdef _WIN32
    HWND hwnd = glfwGetWin32Window(window);
    if (on)
    {
        // the monitor holding most of the window
        MONITORINFO monitor = {};
        monitor.cbSize = sizeof(monitor);
        if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        // A maximized window is put back to its own size first, so that
        // size is the one to come back to.
        m_windowedMaximized = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE;
        if (m_windowedMaximized)
            glfwRestoreWindow(window);
        glfwGetWindowPos(window, &m_windowedX, &m_windowedY);
        glfwGetWindowSize(window, &m_windowedWidth, &m_windowedHeight);
        // Borderless, over the whole screen at its own resolution, as an
        // ordinary window (not glfwSetWindowMonitor): Start, Alt+Tab and
        // the other screen just cover it, without minimizing it or the
        // screen going black while the driver leaves the game's own output.
        // One pixel taller than the screen, or the driver takes a window
        // filling it exactly for an exclusive one all the same. In front it
        // still covers the taskbar, which Windows lowers for such a window.
        glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
        const RECT &r = monitor.rcMonitor;
        SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top + 1,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        m_fullscreen = true;
    }
    else
    {
        glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_TRUE);
        glfwSetWindowSize(window, m_windowedWidth, m_windowedHeight);
        glfwSetWindowPos(window, m_windowedX, m_windowedY);
        m_fullscreen = false;
        if (m_windowedMaximized)
            glfwMaximizeWindow(window);
    }
#else
    if (on)
    {
        GLFWmonitor *monitor = monitorUnderWindow(window);
        const GLFWvidmode *mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
        if (!mode)
            return;
        // (m_windowed* are kept by windowMovedCallback / windowSizedCallback)
        m_windowedMaximized = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE;
        // On X11 GLFW asks the window manager for a fullscreen window
        // (_NET_WM_STATE_FULLSCREEN) at the screen's own mode, so nothing
        // changes resolution: the desktop's way of a borderless fullscreen,
        // which also covers its panels. Alt+Tab still leaves it.
        glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        m_fullscreen = true;
    }
    else
    {
        glfwSetWindowMonitor(window, nullptr, m_windowedX, m_windowedY, m_windowedWidth,
                             m_windowedHeight, GLFW_DONT_CARE);
        m_fullscreen = false;
        if (m_windowedMaximized)
            glfwMaximizeWindow(window);
    }
#endif
    if (!vulkan)
        glfwSwapInterval(1); // some drivers forget it with the new mode
    // The framebuffer size callback has resized the view; ask once more
    // in case the size came back the same.
    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    resized(width, height);
}

bool TrainWindow::locksWindowsKey() const
{
    // not on the loading screen either, as the menus: there is no game yet
    return keys.lockWindowsKey && !automated && window &&
           glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE && trainView->frameShowsScene &&
           !menu.open();
}

void TrainWindow::drawInterface()
{
    layOutInterface();
    PerfScope phase(PerfStage::Interface);
    trainView->m_guiRenderer.draw(trainView->m_gui);
}

void TrainWindow::layOutInterface()
{
    ui::Gui &gui = trainView->m_gui;
    PerfScope phase(PerfStage::Interface);
    gui.beginFrame(trainView->w(), trainView->h());
    // with no world, the title and its screens over the dark dirt (step
    // 10h: laid out with them, for OpenGL and Vulkan alike)
    if (!menu.inWorld())
        gui.backdrop();
    // the editing aids under the menus (TrainView::layOutEditOverlay)
    if (trainView->frameShowsScene && showClock < 0)
        gui.shapes(trainView->m_editOverlay);
    if (trainView->frameShowsScene && journey.active() && !menu.hudHidden && !menu.open())
        journey.layOut(gui);
    // The Auto Ride's story, part of the show: in its pictures too.
    if (trainView->frameShowsScene && showClock >= 0 && !showcase.active())
    {
        if (!menu.hudHidden)
            drawCaption(gui);
        // Let the last sparks disappear before the bay fades to the closing card.
        const float tail = static_cast<float>(showClock) - TourShow::arrival;
        if (tail > 1.75f && settings.camera != CameraView::Fly)
        {
            const float dim = TourShow::fade(tail, 1.75f, 3.75f);
            gui.fill({0, 0, gui.width(), gui.height()},
                     {4, 7, 16, static_cast<unsigned char>(dim * 138)});
            const int x = gui.width() / 2, y = gui.height() / 2;
            const auto alpha = static_cast<unsigned char>(255 * TourShow::fade(tail, 2.4f, 3.55f));
            const ui::Color gold{255, 214, 128, alpha};
            // Recall the five colours collected by the guide light.
            for (int i = 0; i < TourShow::kStoryColours; ++i)
            {
                const auto &c = TourShow::storyColours[i];
                const float at = 1.8f + 0.17f * static_cast<float>(i);
                const ui::Color tint{
                    static_cast<unsigned char>(c[0]), static_cast<unsigned char>(c[1]),
                    static_cast<unsigned char>(c[2]),
                    static_cast<unsigned char>(255 * TourShow::fade(tail, at, at + 0.45f))};
                const int cx = x + 13 * (i - 2);
                gui.fill({cx - 2, y - 19, 5, 1}, tint);
                gui.fill({cx, y - 21, 1, 5}, tint);
            }
            gui.text(x, y - 6, "Grand Tour", gold, ui::Align::Center);
            gui.text(x, y + 9, "Thanks for riding!", {245, 245, 255, alpha}, ui::Align::Center);
            if (!menu.hudHidden && showClock >= TourShow::duration)
                gui.text(x, gui.height() - 23,
                         keys.keyText(KeyBinds::Action::Run) + "  Replay     Esc  Play",
                         {202, 202, 211, 255}, ui::Align::Center);
        }
    }
    // A check's pictures show only the scene, unless --menu opened a screen
    // (main.cpp) to see it; that screen takes no input.
    if (!automated || menu.screen() != GameMenu::Screen::None)
        menu.draw(*this, gui, glfwGetTime());
}

// The line the show has come to (TourStory.h), low in the picture on a faint
// strip, like a film's subtitles.
void TrainWindow::drawCaption(ui::Gui &gui) const
{
    const TourShow::Caption line = TourShow::storyCaption(static_cast<float>(showClock));
    if (!line.text || line.strength <= 0)
        return;
    const float strength =
        line.strength *
        (1 - TourShow::fade(static_cast<float>(showClock) - TourShow::arrival, 0.65f, 1.65f));
    const auto alpha = [strength](float most) {
        return static_cast<unsigned char>(most * strength);
    };
    const int width = ui::PixelFont::textWidth(line.text) + 12;
    const int y = gui.height() - 30;
    gui.fill({(gui.width() - width) / 2, y - 4, width, 16}, {0, 0, 0, alpha(110)});
    gui.text(gui.width() / 2, y, line.text,
             {line.colour[0], line.colour[1], line.colour[2], alpha(255)}, ui::Align::Center);
}

void TrainWindow::vulkanFailed(const std::string &error)
{
    if (vulkanError.empty())
        vulkanError = error;
    close();
}

//************************************************************************
//
// * Timed Grand Tour. The normal ride never reads the show clock.
//========================================================================
void TrainWindow::seekShow(double seconds)
{
    showClock = seconds;
    float t = static_cast<float>(seconds);
    chaseBlend = m_shot == RideShot::Auto ? TourShow::chaseWeight(t)
                                          : (m_shot == RideShot::Chase ? 1.0f : 0.0f);
    CameraView camera = chaseBlend > 0 ? CameraView::Chase : CameraView::Train;
    if (m_shot == RideShot::Fly)
        camera = CameraView::Fly;
    if (settings.camera != camera)
        setCamera(camera);
    settings.timeOfDay = TourShow::hour(t);
    m_Track.trainU = TourShow::position(t);
}

void TrainWindow::beginShow(float at, RideShot shot)
{
    journey.leave();
    // Enter the world on a direct --tour-at launch too, so Esc keeps it loaded.
    menu.show(*this, GameMenu::Screen::None);
    m_beforeShow = settings;
    settings.run = !automated;
    settings.frozen = false;
    settings.edit = false;
    settings.showSamples = false;
    settings.water = true;
    settings.scenery = true;
    settings.rain = false;
    settings.reflect = 0;
    settings.graphics.lighting = true;
    settings.spline = TRACK_SPLINE_BSPLINE;
    m_shot = shot;
    // Prepare the distance table before the first frame starts the timer.
    TourShow::elapsedAt(at);
    seekShow(at);
    trainView->cameraChanged();
    m_running = false;
}

void TrainWindow::stopShow()
{
    if (showClock < 0)
        return;
    if (m_shot == RideShot::Fly)
    {
        trainView->setMouseCaptured(false);
        trainView->cameras.flyCam.stop();
    }
    settings = m_beforeShow;
    settings.run = false;
    showClock = -1;
    m_Track.trainU = TourShow::position(0);
    setCamera(settings.camera);
}

void TrainWindow::playShowPart(float at)
{
    m_shot = RideShot::Auto;
    settings.run = true;
    TourShow::elapsedAt(at); // (as in beginShow())
    seekShow(at);
    trainView->cameraChanged();
    m_running = false;
}

void TrainWindow::endShowPart()
{
    if (showClock < 0)
        return;
    showClock = -1;
    chaseBlend = 0;
    m_running = false;
}

void TrainWindow::input(const InputEvent &e)
{
    if (showClock >= 0 && !showcase.active())
    {
        if (e.type == InputType::KeyDown)
        {
            const bool plain = !(e.state & (Mod::Ctrl | Mod::Alt | Mod::Shift));
            if (keys.matches(KeyBinds::Action::Slot5, e) ||
                (e.key == Key::Escape && m_shot == RideShot::Fly))
            {
                // Hand off the last rendered view without changing the ride clock.
                m_shot = m_shot == RideShot::Fly ? RideShot::Auto : RideShot::Fly;
                seekShow(showClock);
            }
            else if (e.key == Key::Escape)
                stopShow();
            else if (plain && (e.key == 'j' || e.key == 'l'))
            {
                // Five seconds of playback, even on a slow stretch of track.
                seekShow(TourShow::advance(showClock, e.key == 'j' ? -5.0 : 5.0));
                if (showClock >= TourShow::duration)
                    settings.run = false;
                // Discard the pre-seek frame delta and restart audio at this exact frame.
                m_running = false;
                if (m_shot != RideShot::Fly)
                    trainView->cameraChanged();
            }
            else if ((plain && e.key == 'k') || keys.matches(KeyBinds::Action::Run, e))
            {
                if (showClock >= TourShow::duration)
                {
                    if (m_shot == RideShot::Fly)
                        m_shot = RideShot::Auto;
                    seekShow(0);
                    trainView->cameraChanged();
                }
                settings.run = !settings.run;
            }
            else if (e.key == 'm')
                m_muted = !m_muted;
            else if (keys.matches(KeyBinds::Action::HideHud, e))
                menu.hudHidden = !menu.hudHidden; // the captions
            else if (e.key == Key::F + 5 || e.key == Key::F + 6)
            {
                m_shot = e.key == Key::F + 6
                             ? RideShot::Auto
                             : (chaseBlend < 0.5f ? RideShot::Chase : RideShot::Front);
                seekShow(showClock);
            }
            else if (m_shot == RideShot::Fly && !automated)
                trainView->flyEvent(e);
            damageMe();
        }
        else if (m_shot == RideShot::Fly && !automated)
            trainView->flyEvent(e);
        return;
    }
    if (e.type == InputType::None)
        return;
    // While the loading screen shows there is no interface to take anything;
    // the title and the screens before Play show over the dirt and take
    // everything.
    const bool interface = trainView->frameShowsScene || !menu.inWorld();
    if (!automated && interface && menu.input(*this, e))
        return;
    trainView->handleInput(e);
}

void TrainWindow::resized(int width, int height)
{
    trainView->resize(width, height);
    if (vulkan)
        vulkan->resized(); // a new swapchain for the new size
}

void TrainWindow::keysChanged()
{
    keys.applyTo(trainView->cameras.flyCam);
    if (!automated && !keys.saveFile(kKeyBindsFile))
        std::fprintf(stderr, "Could not save the keys in %s\n", kKeyBindsFile);
}

void TrainWindow::setRenderer(AppControl::Renderer renderer)
{
    savedOptions.renderer = renderer;
    if (!automated && !savedOptions.saveFile())
        std::fprintf(stderr, "Could not save the settings in %s\n", SavedOptions::kFile);
}

void TrainWindow::setMaxFps(int fps)
{
    savedOptions.maxFps = FramePacer::valid(fps);
    if (!automated)
        m_pacer.setLimit(frameLimit());
    damageMe();
    if (!automated && !savedOptions.saveFile())
        std::fprintf(stderr, "Could not save the settings in %s\n", SavedOptions::kFile);
}

void TrainWindow::graphicsChanged()
{
    damageMe();
    savedOptions.graphics = settings.graphics;
    savedOptions.graphicsSaved = true;
    if (!automated && !savedOptions.saveFile())
        std::fprintf(stderr, "Could not save the settings in %s\n", SavedOptions::kFile);
}

void TrainWindow::useSavedGraphics(bool integratedGpu)
{
    // The first run (or the first with Video Settings): High, as the
    // picture was before them, or Medium on a processor's own graphics,
    // kept from then on.
    if (!savedOptions.graphicsSaved)
    {
        savedOptions.graphics.apply(GraphicsSettings::firstPreset(integratedGpu));
        settings.graphics = savedOptions.graphics;
        graphicsChanged();
        return;
    }
    settings.graphics = savedOptions.graphics;
}

void TrainWindow::materialsChanged()
{
    materials.changed();
    damageMe();
    if (!automated && !materials.saveFile())
        std::fprintf(stderr, "Could not save the materials in %s\n", Materials::Table::kFile);
}

void TrainWindow::keyCallback(GLFWwindow *w, int key, int, int action, int mods)
{
    TrainWindow *tw = windowOf(w);
    const InputEvent e = tw->m_input.key(key, action, mods);
    // Fullscreen (F11) switches anywhere, also on the title and in the menu,
    // once a press: holding it down does not flip it back and forth. While
    // Controls waits for a new key, the key goes there instead.
    if (e.type == InputType::KeyDown && !tw->menu.pickingKey() &&
        tw->keys.matches(KeyBinds::Action::Fullscreen, e))
    {
        if (action == GLFW_PRESS && !tw->automated)
            tw->setFullscreen(!tw->fullscreen());
        return;
    }
    if (tw->showClock >= 0 && action == GLFW_REPEAT)
        return;
    // Nor do the showcase's keys: a page, a choice, a switch a press
    if (action == GLFW_REPEAT && tw->showcase.presenting())
        return;
    // Freeze Time is a switch too: held down it does not flicker
    if (action == GLFW_REPEAT && !tw->menu.open() &&
        tw->keys.matches(KeyBinds::Action::FreezeTime, e))
        return;
    tw->input(e);
}

void TrainWindow::buttonCallback(GLFWwindow *w, int button, int action, int mods)
{
    TrainWindow *tw = windowOf(w);
    tw->input(tw->m_input.button(button, action, mods, glfwGetTime()));
}

void TrainWindow::cursorCallback(GLFWwindow *w, double x, double y)
{
    TrainWindow *tw = windowOf(w);
    tw->input(tw->m_input.cursor(x, y));
}

void TrainWindow::scrollCallback(GLFWwindow *w, double dx, double dy)
{
    TrainWindow *tw = windowOf(w);
    tw->input(tw->m_input.scroll(dx, dy));
}

void TrainWindow::focusCallback(GLFWwindow *w, int focused)
{
    TrainWindow *tw = windowOf(w);
    tw->input(tw->m_input.focus(focused == GLFW_TRUE));
}

void TrainWindow::enterCallback(GLFWwindow *w, int entered)
{
    TrainWindow *tw = windowOf(w);
    tw->input(tw->m_input.enter(entered == GLFW_TRUE));
}

void TrainWindow::charCallback(GLFWwindow *w, unsigned int codepoint)
{
    TrainWindow *tw = windowOf(w);
    tw->input(tw->m_input.text(codepoint));
}

#ifndef _WIN32
void TrainWindow::windowMovedCallback(GLFWwindow *w, int x, int y)
{
    TrainWindow *tw = windowOf(w);
    if (!tw->m_fullscreen && glfwGetWindowAttrib(w, GLFW_MAXIMIZED) == GLFW_FALSE &&
        glfwGetWindowAttrib(w, GLFW_ICONIFIED) == GLFW_FALSE)
    {
        tw->m_windowedX = x;
        tw->m_windowedY = y;
    }
}

void TrainWindow::windowSizedCallback(GLFWwindow *w, int width, int height)
{
    TrainWindow *tw = windowOf(w);
    if (!tw->m_fullscreen && width > 0 && height > 0 &&
        glfwGetWindowAttrib(w, GLFW_MAXIMIZED) == GLFW_FALSE &&
        glfwGetWindowAttrib(w, GLFW_ICONIFIED) == GLFW_FALSE)
    {
        tw->m_windowedWidth = width;
        tw->m_windowedHeight = height;
    }
}
#endif

void TrainWindow::sizeCallback(GLFWwindow *w, int width, int height)
{
    windowOf(w)->resized(width, height);
}

// Windows stops the loop while the window is dragged or resized; draw from here then.
void TrainWindow::refreshCallback(GLFWwindow *w)
{
    windowOf(w)->drawNow();
}

// Files dragged from the file manager onto the window (UTF-8 paths): the
// menu adds tracks and texture packs, as a block game adds dropped packs.
void TrainWindow::dropCallback(GLFWwindow *w, int count, const char **paths)
{
    TrainWindow *tw = windowOf(w);
    if (tw->automated || !tw->trainView->frameShowsScene)
        return; // no interface yet to show what was added
    tw->stopShow();
    tw->showcase.leave();
    tw->menu.dropped(*tw, std::vector<std::string>(paths, paths + count));
}

//************************************************************************
//
// * Changes the menu, the hotbar and the view make
//========================================================================
void TrainWindow::damageMe()
{
    if (trainView->editor.selectedCube >= ((int)m_Track.points.size()))
        trainView->editor.selectedCube = 0;
    trainView->damage(1);
}

void TrainWindow::setCamera(CameraView camera)
{
    settings.camera = camera;
    trainView->cameraChanged();
    damageMe();
}

void TrainWindow::nudgeSelected(int axis, float units)
{
    const int selected = trainView->editor.selectedCube;
    if (selected < 0 || selected >= static_cast<int>(m_Track.points.size()))
        return;
    recordHistory();
    Pnt3f &pos = m_Track.points[static_cast<size_t>(selected)].pos;
    float *coordinate = axis == 0 ? &pos.x : (axis == 1 ? &pos.y : &pos.z);
    *coordinate += units;
    damageMe();
}

//************************************************************************
//
// * Undo and redo (TrackHistory.h)
//========================================================================
void TrainWindow::recordHistory()
{
    m_history.record(m_Track, trainView->editor.selectedCube);
}

void TrainWindow::pushHistory(const TrackHistory::Snapshot &before)
{
    m_history.push(before);
}

void TrainWindow::undoEdit()
{
    trainView->editor.finishEdits(); // a move in progress becomes a step of its own first
    if (m_history.undo(m_Track, trainView->editor.selectedCube))
        damageMe();
}

void TrainWindow::redoEdit()
{
    trainView->editor.finishEdits();
    if (m_history.redo(m_Track, trainView->editor.selectedCube))
        damageMe();
}

static float wrapTrackParameter(float u, float period)
{
    return u - floorf(u / period) * period;
}

static float advanceByArcLength(const CTrack &track, float u, float distance,
                                TrackSplineType splineType)
{
    const float period = static_cast<float>(track.points.size());
    const float direction = distance < 0.0f ? -1.0f : 1.0f;
    float remaining = fabsf(distance);
    const float parameterStep = 0.005f;
    u = wrapTrackParameter(u, period);

    for (int i = 0; i < 20000 && remaining > 0.0001f; ++i)
    {
        const float nextU = wrapTrackParameter(u + direction * parameterStep, period);
        const Pnt3f current = track.evaluatePosition(u, splineType);
        const Pnt3f next = track.evaluatePosition(nextU, splineType);
        const float dx = next.x - current.x;
        const float dy = next.y - current.y;
        const float dz = next.z - current.z;
        const float segmentLength = sqrtf(dx * dx + dy * dy + dz * dz);

        if (segmentLength <= 0.000001f)
        {
            u = nextU;
            continue;
        }

        if (segmentLength >= remaining)
        {
            u = wrapTrackParameter(u + direction * parameterStep * (remaining / segmentLength),
                                   period);
            remaining = 0.0f;
        }
        else
        {
            remaining -= segmentLength;
            u = nextU;
        }
    }

    return u;
}

//************************************************************************
//
// * This will get called (approximately) 30 times per second
//   if the run button is pressed
//========================================================================
void TrainWindow::advanceTrain(float dir)
//========================================================================
{
    const int pointCount = static_cast<int>(m_Track.points.size());
    if (pointCount < 4)
        return;

    const TrackSplineType splineType = static_cast<TrackSplineType>(settings.spline);
    const float step = dir * settings.speed;
    if (settings.arcLength)
        m_Track.trainU = advanceByArcLength(m_Track, m_Track.trainU, step, splineType);
    else
        m_Track.trainU =
            wrapTrackParameter(m_Track.trainU + step * 0.01f, static_cast<float>(pointCount));
}

//************************************************************************
//
// * Set the scene up from the command line (AppControl.h)
//========================================================================
bool TrainWindow::applyOptions(const AppControl::Options &options, std::string &error)
//========================================================================
{
    if (!options.track.empty())
    {
        if (!AppControl::checkTrackFile(options.track, error) ||
            !m_Track.readPoints(options.track.c_str(), error))
        {
            error = "track: " + error;
            return false;
        }
        trainView->editor.selectedCube = -1;
    }
    if (!options.texturePack.empty())
    {
        auto pack = std::make_shared<TexturePack::Pack>();
        if (!pack->open(options.texturePack))
        {
            error = "texture pack: no usable textures in " + options.texturePack;
            return false;
        }
        texturePackPath = options.texturePack;
        trainView->setTexturePack(pack);
        listTexturePacks(texturePackPath);
    }

    auto set = [](bool &setting, AppControl::Switch value) {
        if (value != AppControl::Switch::Keep)
            setting = value == AppControl::Switch::On;
    };
    // a preset first, then the options of its details change them
    if (options.graphics >= 0)
        settings.graphics.apply(static_cast<GraphicsSettings::Preset>(options.graphics));
    options.video.apply(settings.graphics);
    set(settings.scenery, options.scenery);
    set(settings.water, options.water);
    set(settings.rain, options.rain);
    // (a check's picture is averaged over its --frames: nothing may move)
    if (options.video.get(&GraphicsSettings::pathTracing) == 1)
        settings.frozen = true;
    set(settings.adaptiveTrack, options.adaptive);
    set(settings.showSamples, options.samples);
    if (options.smoothTrain >= 0)
    {
        settings.smoothTrain = options.smoothTrain > 0;
        if (settings.smoothTrain)
            settings.smoothLevel = options.smoothTrain;
    }
    else if (options.cage == AppControl::Switch::On)
        settings.smoothTrain = true; // as in the menu: the plain train has no cage
    set(settings.showCage, options.cage);
    if (options.waves >= 0)
        settings.waves = options.waves;
    if (options.style >= 0)
        settings.style = options.style;
    if (options.reflect >= 0)
        settings.reflect = options.reflect;
    if (options.materials == 0)
        settings.graphics.materials = false;
    else if (options.materials > 0)
    {
        settings.graphics.materials = true;
        settings.graphics.blockReflections = options.materials;
    }
    settings.graphics.detailChanged(); // Graphics: the preset they are, or Custom
    if (options.time >= 0)
        settings.timeOfDay = options.time;
    if (options.trainU >= 0)
        m_Track.trainU =
            wrapTrackParameter(options.trainU, static_cast<float>(m_Track.points.size()));
    if (options.width > 0 && window)
    {
        glfwSetWindowSize(window, options.width, options.height);
        int width = 0, height = 0;
        glfwGetFramebufferSize(window, &width, &height);
        if (width > 0 && height > 0)
            resized(width, height);
    }
    // --benchmark: the train rides and frames come as fast as they can,
    // not held to the screen's refresh
    if (options.mode == AppControl::Mode::Benchmark)
    {
        settings.run = true;
        if (vulkan)
            vulkan->setVsync(false);
        else if (window)
            glfwSwapInterval(0);
    }

    bool cameraSet = true;
    switch (options.camera)
    {
    case AppControl::Camera::World:
        settings.camera = CameraView::World;
        break;
    case AppControl::Camera::Train:
        settings.camera = CameraView::Train;
        break;
    case AppControl::Camera::Chase:
        settings.camera = CameraView::Chase;
        break;
    case AppControl::Camera::Top:
        settings.camera = CameraView::Top;
        break;
    case AppControl::Camera::Fly:
        settings.camera = CameraView::Fly;
        break;
    case AppControl::Camera::Keep:
        cameraSet = false;
        break;
    }
    if (cameraSet)
        setCamera(settings.camera);
    if (options.tourAt >= 0)
        beginShow(options.tourElapsed ? static_cast<float>(TourShow::advance(0, options.tourAt))
                                      : options.tourAt,
                  options.flyPose ? RideShot::Fly
                  : options.director
                      ? RideShot::Auto
                      : (options.camera == AppControl::Camera::Chase ? RideShot::Chase
                                                                     : RideShot::Front));
    if (options.journeyAt >= 0 && !vulkan)
    {
        error = "--journey needs the Vulkan renderer";
        return false;
    }
    if (options.journeyAt >= 0)
        journey.preview(options.journeyAt, options.journeyRide);
    if (options.showcasePage >= 0)
    {
        showcase.enter();
        showcase.go(options.showcasePage - 1);
        if (options.showcaseChoice > 0)
            showcase.choose(options.showcaseChoice - 1);
        // (each page puts its own camera: --fly looks at it from elsewhere)
        if (options.flyPose && showClock >= 0)
        {
            m_shot = RideShot::Fly;
            seekShow(showClock);
        }
        else if (options.flyPose)
            setCamera(CameraView::Fly);
    }
    if (options.flyPose)
        trainView->cameras.flyCam.setPose(options.fly[0], options.fly[1], options.fly[2],
                                          options.fly[3], options.fly[4]);
    damageMe();
    return true;
}

//************************************************************************
//
// * The texture packs to choose from
//========================================================================
void TrainWindow::listTexturePacks(const std::string &select)
{
    texturePackNames = {"Built-in"};
    texturePackPaths = {std::string()};
    bool listed = select.empty();
    for (const TexturePack::Found &pack : TexturePack::findAll())
    {
        texturePackNames.push_back(pack.name);
        texturePackPaths.push_back(pack.path);
        listed = listed || pack.path == select;
    }
    if (!listed)
    {
        // opened from elsewhere: listed by its own name
        TexturePack::Pack pack;
        texturePackNames.push_back(pack.open(select) ? pack.name() : select);
        texturePackPaths.push_back(select);
    }
}
