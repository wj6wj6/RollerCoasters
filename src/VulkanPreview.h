/************************************************************************
     File:        VulkanPreview.h

     Comment:     What Renderer: Vulkan shows until the Vulkan renderer
                  can draw the world (docs/adr/0022): a window of its own,
                  with no OpenGL in it, cleared every frame to the sky's
                  colour while a day goes by in under a minute. The title
                  shows the hour, the frame rate, the card and where a
                  frame's time goes (step 3: frames in flight).

                  Step 4: the same settings as buttons on a block game
                  style screen drawn with Vulkan (VulkanGui), with the
                  numbers at the top left; F1 hides it.

                  Step 5: the block island (VulkanTerrain), built on a
                  thread while "Building the island" shows, then seen
                  from a camera slowly circling it, like the block game's
                  title screen, lit as OpenGL lights it with Lighting off.

                  Step 6: the Grand Tour's track with the train running
                  round it (VulkanRide), as fast as the program runs it;
                  T (or the Camera button) rides along from the front cart,
                  as the Train camera does, and back to circling; R (Ride)
                  hides and shows them.

                  Step 7: Lighting Sun (VulkanSun), as OpenGL's Lighting
                  on: lit at each pixel with the shadows of the blocks,
                  the track and the train, which move as the day goes by;
                  L (or the Lighting button) back to Basic, the fixed
                  lights; P (Time Passes) stops the day.

                  Step 8a: World > Water (VulkanSea), as OpenGL draws it
                  with Lighting on: the sky, the sea mirroring the island
                  and showing what is under it, all in HDR, tone mapped
                  into the window; W (or the Water button) turns it off.
                  It needs Lighting: Sun.

                  Step 8b: World > Waves (VulkanWaves): N (or the Waves
                  button) goes from the Gerstner waves to the height maps
                  to the wave equation, worked out by compute shaders; B
                  (or Drop a Stone) drops a stone into it where the mouse
                  meets the sea.

                  Step 8c: with the sea, the sea floor (a second
                  VulkanTerrain, built on a thread while "Building the sea
                  floor" shows) and its life (VulkanSeaLife), seen
                  through the water and casting shadows.

                  Step 8e: the island's ponds, streams and falls drawn as
                  the sea is (VulkanSea after the sea); with the wave
                  equation, the train's splash where it runs through the
                  sea and the rain's drops (K, or Rain) stir its grid
                  (WaterWaves::Stir, as TrainView::stirWater).

                  Step 9: the bloom and the god rays (O, or Bloom), the
                  ambient occlusion (A, or SSAO), and the rain's wet
                  ground; the sea's pictures are drawn whenever Water,
                  Bloom or SSAO is on, as OpenGL's.

                  Step 10f: the world itself (all of the above but the
                  window, the keys, the camera and the numbers) is a
                  VulkanScene, which the program's window draws too.

                  Keys: 1, 2, 3 frames in flight; C made-up work for the
                  processor (8 ms a frame, after the frame's fence); G
                  made-up work for the card (0, 4, 8, 16 ms of clears); V vsync on and off;
                  T the camera; R the ride; L the lighting; P the time; W
                  the water; N the waves; B a stone; K the rain; O the
                  bloom; A the SSAO. Esc goes
                  back to OpenGL (in the same run); closing the window ends
                  the program.

                  It has no Windows code, so the Linux checks run it under
                  Xvfb with lavapipe and the validation layer
                  (tests/VulkanPreviewCheck.cpp).

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "VulkanRenderer.h"
#include "WaterWaves.h"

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
    bool showInterface = true;             // the settings screen (F1 hides it)
    bool island = true;                    // build and draw the block island (step 5)
    bool ride = true;                      // the Grand Tour's track and train (step 6)
    bool trainCamera = false;              // start riding the train rather than circling
    bool sun = true;                       // Lighting: Sun, with shadows (step 7); false: Basic
    bool timePasses = true;                // the day goes on (P stops it)
    bool water = true;                     // World > Water: the sea (step 8a; W), needs `sun`
    WaveModel waves = WaveModel::Gerstner; // World > Waves (step 8b; N)
    bool seaFloor = true;                  // with the sea: the sea floor and its life (step 8c)
    bool rain = false; // --rain on: its drops ring the sea and stir the wave equation (step 8e; K)
    // A stone dropped where the camera looks, in the first frame the sea
    // is drawn (the checks: the wave equation then has waves).
    bool stone = false;
    // More than 0: the run's clock (the waves, the clouds) moves on
    // this many seconds a frame rather than with the real time, so a run of
    // a few frames takes the same steps on any card (the checks).
    double frameSeconds = 0.0;
    // More than 0: draw this many frames, the second half after making the
    // window smaller (so the swapchain is made again) unless resize is off,
    // then end: --doctor and the checks. 0: until the window is closed or Esc.
    // With the island, counted from when it is on the card.
    // The mouse is ignored then.
    int frames = 0;
    bool resize = true;
    // More than 0: read that frame back into Result::captured (the checks).
    int captureFrame = 0;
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
    // With `frames`: the processor's time recording a frame's commands
    // (VulkanRenderer::Info::recordMs), averaged over the second half.
    double recordMs = 0.0;
    size_t interfaceVertices = 0; // drawn by VulkanGui in the last frame
    int chunksDrawn = 0;          // of the island, by VulkanTerrain in the last frame
    int terrainDraws = 0;         // ... in this many draw calls
    std::string islandError;      // why the island could not go on the card
    int rideDraws = 0;            // VulkanRide's draw calls in the last frame:
                                  // 2 for the track, then one a train part (with
                                  // the sea, that in each of its two pictures)
    int trainParts = 0;           // the train's parts in the last frame
    int trestleDraws = 0;         // the trestles' draw calls in the last frame (step 10a;
                                  // with the sea, into both its pictures)
    int movingDraws = 0;          // the moving things' (step 10b), the same way
    std::string movingError;      // why they could not be drawn, if they could not
    int materialDraws = 0;        // the island's, the trestles' and the ride's draws of a
                                  // special material (step 10c), the same way
    std::string rideError;        // why the ride could not go on the card
    bool sunLit = false;          // the last frame was lit by the sun (VulkanSun)
    int shadowPasses = 0;         // ... with this many shadow maps drawn first
    int shadowDraws = 0;          // ... in this many draw calls
    int farMapsDrawn = 0;         // the coarse map, over the whole run
    bool coarseMap = true;        // there is one (not when the card ran short of memory)
    std::string sunError;         // why there is no sun, if there is none
    bool seaDrawn = false;        // the last frame had the sea (VulkanSea)
    int seaDraws = 0;             // ... with this many draws into its two pictures
    int seaQuads = 0;             // ... and this many quads of sea
    std::string seaError;         // why there is no sea, if there is none
    int waveModel = 0;            // the waves the sea drew in the last frame (WaveModel;
                                  // Gerstner when the model's pictures are missing)
    int waveSteps = 0;            // the wave equation's steps
    std::string wavesError;       // why the model's pictures are missing
    std::string heightSource;     // where the height maps came from
    int seaFloorChunks = 0;       // the sea floor's chunks in the scene, the last frame
    int seaFloorDraws = 0;        // ... the draws into the sea's pictures for them
    int seaLifeBoxes = 0;         // the sea life's boxes in the last picture (one draw)
    std::string seaFloorError;    // why there is no sea floor (or life), if there is none
    int underwaterPasses = 0;     // step 8d: the full screen passes under the water, last frame
    int particlesDrawn = 0;       // ... and the specks and bubbles drawn as points
    int landWaterDraws = 0;       // step 8e: the draws for the water on land, last frame
    int drops = 0;                // ... the train's splash and the rain's drops, the whole run
    int bloomPasses = 0;          // step 9a: the bloom's full screen passes, last frame
    bool godRays = false;         // ... the god rays drawn
    int murkPasses = 0;           // ... the night glow's passes (night only)
    bool postDrawn = false;       // step 9b: the sea's pictures were drawn (Water, Bloom or SSAO)
    int aoPasses = 0;             // ... the ambient occlusion's full screen passes, last frame
    bool wetDrawn = false;        // ... the wet ground drawn over the scene
    int rainStreaks = 0;          // step 9c: the rain's streaks drawn, last frame
    int seeThroughDraws = 0;      // ... the glass's (and the mirrored water's) draws, last frame
    int materialPasses = 0;       // step 10d: the special materials' traced reflections, last frame
    // Settings::captureFrame's picture, RGBA, row 0 at the top (empty if
    // the swapchain could not be copied from).
    std::vector<unsigned char> captured;
    uint32_t capturedWidth = 0, capturedHeight = 0;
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
