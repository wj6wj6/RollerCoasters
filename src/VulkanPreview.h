/************************************************************************
     File:        VulkanPreview.h

     Comment:     What Renderer: Vulkan shows until the Vulkan renderer
                  can draw the world (docs/adr/0022): a window of its own,
                  with no OpenGL in it, cleared every frame to the sky's
                  colour while a day goes by in under a minute. The title
                  shows the hour, the frame rate and the card.

                  Esc goes back to OpenGL (in the same run); closing the
                  window ends the program.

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
    // More than 0: draw this many frames, the second half after making the
    // window smaller (so the swapchain is made again), then end: --doctor
    // and the checks. 0: until the window is closed or Esc.
    int frames = 0;
};

struct Result
{
    End end = End::Failed;
    std::string error;
    VulkanRenderer::Info info; // what the renderer used and counted
    int windowWidth = 0;       // the window's size in pixels at the end, which
    int windowHeight = 0;      // the last swapchain should have
};

// Loads Vulkan (volk), opens the window and runs it.
Result run(const Settings &settings);

// "14:30" for an hour of the day.
std::string clockText(float hour);
} // namespace VulkanPreview
