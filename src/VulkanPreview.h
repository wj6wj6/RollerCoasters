/************************************************************************
     File:        VulkanPreview.h

     Comment:     What Renderer: Vulkan shows until the Vulkan renderer
                  can draw the world (docs/adr/0022): a window of its own,
                  with no OpenGL in it, cleared every frame to the sky's
                  colour while a day goes by in under a minute. The title
                  shows the hour, the frame rate, the card and where a
                  frame's time goes (step 3: frames in flight).

                  Keys: 1, 2, 3 frames in flight; C made-up work for the
                  processor (8 ms a frame, after the frame's fence); G
                  made-up work for the card (0, 4, 8, 16 ms of clears); V vsync on and off. Esc goes
                  back to OpenGL (in the same run); closing the window ends
                  the program.

                  It has no Windows code, so the Linux checks run it under
                  Xvfb with lavapipe and the validation layer
                  (tests/VulkanPreviewCheck.cpp).

*************************************************************************/
#pragma once

#include <string>

#include "VulkanRenderer.h"

namespace VulkanPreview
{
enum class End
{
    Closed, // the window was closed (or `frames` were drawn)
    OpenGL, // Esc: go back to OpenGL
    Failed  // Vulkan could not start or failed; `error` says why
};

struct Settings
{
    // The sky's colour at an hour of the day (AdvancedLighting::skyColor in
    // the program); grey without one.
    void (*skyColor)(float hour, float rgb[3]) = nullptr;
    float startHour = 6.0f;
    float hoursPerSecond = 0.5f; // a day in 48 seconds
    // What the keys change, as the preview starts.
    int framesInFlight = 2; // 1 to VulkanRenderer::kMaxFramesInFlight
    double cpuWorkMs = 0.0; // the processor kept busy this long each frame,
                            // after the fence (VulkanRenderer::Workload)
    double gpuWorkMs = 0.0; // the card kept busy about this long each frame,
                            // with extra clears tuned to it
    bool vsync = true;
    // More than 0: draw this many frames, the second half after making the
    // window smaller (so the swapchain is made again) unless resize is off,
    // then end: --doctor and the checks. 0: until the window is closed or Esc.
    int frames = 0;
    bool resize = true;
};

struct Result
{
    End end = End::Failed;
    std::string error;
    VulkanRenderer::Info info; // what the renderer used and counted
    double seconds = 0.0;      // from the first frame to the end
    // With `frames`: frames a second over the second half, once G's clears
    // have settled (and after the resize, when there is one).
    double laterFps = 0.0;
    int windowWidth = 0;  // the window's size in pixels at the end, which
    int windowHeight = 0; // the last swapchain should have
};

// Loads Vulkan (volk), opens the window and runs it.
Result run(const Settings &settings);

// G's made-up work for the card is extra clears of the whole picture; one
// clear takes microseconds on one card and much longer on another, so the
// count is tuned each frame towards the target time. tuneClears gives the
// next count from the one now and the last measured frame: its card time
// (VulkanRenderer::Info::gpuMs, -1 if none) and the extra clears it had
// (gpuClears), which with frames in flight differ from the count now.
const int kFirstClears = 20;
const int kMostClears = 50000;
int tuneClears(int clears, double targetMs, double gpuMs, int measuredClears);

// "14:30" for an hour of the day.
std::string clockText(float hour);
} // namespace VulkanPreview
