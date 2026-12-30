/************************************************************************
     File:        PerfOverlay.h

     Comment:     The performance screen (F3, KeyBinds' "Performance
                  Screen"), drawn over the ride as a block game's debug
                  screen: white text on grey strips.

                  - top left: frames drawn in the last second, what one
                    frame costs (the processor or the graphics card,
                    whichever is slower) and the frame rate that would
                    allow, the processor's and the card's times, the
                    slowest hundredth (1% low), what holds the frame rate
                    where it is, the window and what the picture is drawn
                    at (DLSS, Render Scale), the memory, the camera and the
                    switches that cost the most; with Frame Generation the
                    pictures the screen gets a second as well;
                  - top right: every phase of the frame and every part of
                    the scene with its processor and graphics card time in
                    milliseconds, a bar for its share of the frame;
                  - bottom left: the last frames as a bar graph, the cost
                    in colour (green within 60 frames a second, yellow
                    within 30, red above) and in grey behind it the time
                    until the next one came, so a stutter shows even when
                    the work was quick; lines at 120, 60 and 30.

                  Only draws (Ui/Gui.h); the numbers come from PerfStats.
                  Without OpenGL, so tests/PerfStatsCheck.cpp lays it out.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "PerfStats.h"
#include "SceneSettings.h"
#include "Ui/Gui.h"

struct PerfInfo
{
    std::string version;  // "RollerCoasters 1.2"
    std::string renderer; // GL_RENDERER
    std::string glVersion;
    std::vector<std::string> lines; // more lines for the left column (sceneLines())
    bool vsync = true;
    int maxFps = 0;         // Max FPS (FramePacer), 0 for none
    bool gpuTimer = false;  // the graphics card's times are measured
    std::string memory;     // PerfStats::memoryLine(), or ""
    std::string cardMemory; // ... of the graphics card
    bool moving = true;     // frames come one after another (TrainWindow::moving)
    // What the picture is drawn at when not at the window's size
    // (pictureLine), and Frame Generation's state while it is asked for.
    std::string picture;
    std::string generation;
};

namespace PerfOverlay
{
// The camera and the switches that change the cost of a frame most, as
// lines: "Camera: Train", "Graphics: High (shader, shadows, bloom, ...)",
// "World: island, sea, train running".
std::vector<std::string> sceneLines(const SceneSettings &s);
// How many points the rails are built from (TrackRenderer):
// "Rails: 1665 samples, adaptive (fixed: 2977)", or "" when none yet.
std::string trackLine(int samples, int uniformSamples, int uniformPerSegment, bool adaptive);
// What holds the frame rate where it is: "Max FPS", "the screen (vsync)",
// "Frame Generation or the driver", "the driver", "GPU", "CPU", ... or ""
// before two frames were measured.
std::string limitedBy(const PerfStats::Summary &s, const PerfInfo &info);
// The left column's text, top to bottom (also tested on its own).
std::vector<std::string> leftLines(const PerfStats::Summary &s, const PerfInfo &info, int pixelW,
                                   int pixelH);
void draw(ui::Gui &gui, const PerfStats &stats, const PerfInfo &info, double now);
// The frame rate, the costs and the table alone, down the left side: where
// something else has the right one (the Tech Showcase's panel). As wide as
// kBriefW.
void drawBrief(ui::Gui &gui, const PerfStats &stats, const PerfInfo &info, double now);
constexpr int kBriefW = 168;
} // namespace PerfOverlay
