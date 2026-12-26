// Step 8a of the move to Vulkan (docs/adr/0022): the sky and the sea must look the same drawn by
// OpenGL and by Vulkan. The flat island, a looping track and the train on it are seen from over
// the sea, lit by the sun at two hours of the day, by
//   1. OpenGL, as TrainView draws them with Lighting and Water on (renderAdvancedFrame: the
//      shadow maps, the mirrored picture for the reflection, the sky and the scene in HDR, the
//      sea over a copy of it, then the tone mapping), and
//   2. Vulkan (VulkanSun's shadow maps, then VulkanSea: VulkanTerrain and VulkanRide drawn
//      mirrored and as they are into its HDR pictures, the sea over them, the last pass into
//      the window, read back with VulkanRenderer::captureNext),
// and the two are compared pixel by pixel. Step 8b added the wave modes; step 8c the sea floor
// (OceanWorld::draw, and in Vulkan a
// second VulkanTerrain with OceanWorld::takePacked's chunks) and the sea life (VulkanSeaLife),
// with a fifth shot looking down through the water at a school of fish; step 8d a sixth under
// the water; step 8e a pond on the island (made here: the flat island has no water), drawn by
// OpenGL's drawSurfaceWater and by VulkanTerrain's recordLandWater, in a seventh shot close up
// (and far off in the first four); step 9a the bloom and the god rays (on in every shot, as
// Lighting > Bloom is by default) and the night's glow under the sea, in an eighth shot at 22:00;
// step 9b the SSAO (on in every shot, as by default), the wet ground (the pond's shot, soaked)
// and a ninth shot with Water off (the pictures drawn for the bloom and the SSAO alone); a tenth
// in Blend (the Gerstner waves with the height maps' chop; its grid asleep, nothing stirs it); step
// 10f an eleventh from the Top camera; a twelfth close by the reef's fish with a made-up texture
// pack (makePack(): patterns drawn here, no picture of the game's), the fish dressed in its
// pictures (OceanWorld::lifePictures, VulkanSeaLife::setPictures), and a thirteenth the same
// without them. ADR 0032 phase 3a draws the first shot again at Shadows Low, the shadow maps
// made again while running, in both: the same, the sea's sets written again only once.
// Phase 3b draws the first shot at Water Reflections Off, Low and Ultra and the shot under the
// water with Underwater Fast: the same in both, the mirrored picture as the level says, Fast
// about as bright as Fancy (fewer shaft steps, not none).
// Also checks, without a card, that Vulkan's shaders for the sea (src/Render/shaders/seaQuad.vert,
// sky.frag, sea.vert, sea.frag, tonemap.vert, tonemap.frag) are what SeaGlsl::port() makes of
// OpenGL's GLSL today, and sun.frag (with skyHorizon.glsl and materialOptics.glsl) what
// SunGlsl::port() makes (it runs from the repository root to read them), and that
// UnderwaterOptics.h's table of the detail waves is what its rules give. --write-shaders
// writes the files again (then run scripts/check.ps1 -Stage shaders).
//
// On Linux CI that is llvmpipe and lavapipe under Xvfb, with the validation layer when it is
// installed. A computer without a Vulkan card, or without a screen, skips the drawing unless
// --require (tests/linux passes it); --require-validation also fails it without the layer.
// --save <prefix> writes <prefix>-opengl-<n>.ppm and -vulkan-<n>.ppm.
#include "AdvancedLighting.h"
#include "AppControl.h"
#include "BlockMesh.h"
#include "CardMaker.h"
#include "SeeThroughBlocks.h"
#include "LandTextures.h"
#include "LandWorld.h"
#include "GraphicsSettings.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "OceanWorld.h"
#include "PixelArt.h"
#include "RenderPlan.h"
#include "PostEffects.h"
#include "SeaCreatures.h"
#include "SeaGlsl.h"
#include "SunGlsl.h"
#include "SeaPlan.h"
#include "SunLight.h"
#include "TexturePack.h"
#include "Track.H"
#include "TrackRenderer.H"
#include "TrainModel.h"
#include "UnderwaterOptics.h"
#include "WaterSurface.h"
#include "WaterWaves.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"
#include "VulkanRide.h"
#include "VulkanSea.h"
#include "VulkanSeaLife.h"
#include "VulkanSun.h"
#include "VulkanTerrain.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const float kSeconds = 3.0f; // the waves, the plants' sway, the riders
// What is drawn: the hour, the sea's waves (World > Waves), the camera
// (camera()), the rain, World > Water, and whether the sea life wears the
// made-up texture pack's pictures (the twelfth shot; the thirteenth is the
// same without them). The wave equation's shot is
// the last of a run of frames a second long, from kSeconds - 1 to
// kSeconds, with stones dropped in the first.
struct Shot
{
    float hour;
    WaveModel waves;
    int camera;
    float rain = 0.0f; // LightingFrame::rain and wetness (step 8e: the pond's shot, in the rain)
    bool water = true; // World > Water (step 9b: off in the ninth shot)
    bool pack = false; // the sea life in the made-up pack's pictures (the twelfth shot)
    // the clock the shaders see (the scene's things stay at kSeconds): the
    // night's shot at 630 s, while the aurora is out (skyAuroraActivity()
    // has none for the first minutes)
    float seconds = kSeconds;
};
const int kShots = 18;
const Shot kShotList[kShots] = {{9.0f, WaveModel::Gerstner, 0},
                                {17.0f, WaveModel::Gerstner, 0},
                                {9.0f, WaveModel::HeightMap, 0},
                                {9.0f, WaveModel::Equation, 0},
                                {11.0f, WaveModel::Gerstner, 1},
                                {11.0f, WaveModel::Gerstner, 2},
                                {15.0f, WaveModel::Gerstner, 3, 1.0f},
                                {22.0f, WaveModel::Gerstner, 5, 0.0f, true, false, 630.0f},
                                {11.0f, WaveModel::Gerstner, 0, 0.0f, false},
                                {9.0f, WaveModel::Blend, 0},
                                {11.0f, WaveModel::Gerstner, 6},
                                {11.0f, WaveModel::Gerstner, 4, 0.0f, true, true},
                                {11.0f, WaveModel::Gerstner, 4},
                                {16.6f, WaveModel::Gerstner, 7},
                                {12.0f, WaveModel::Gerstner, 8},
                                {22.0f, WaveModel::Gerstner, 8},
                                {12.0f, WaveModel::Gerstner, 9},
                                {11.0f, WaveModel::Gerstner, 10}};
const int kTopShot = 10;    // (step 10f: the Top camera, orthographic)
const int kHighShot = 13;   // (the horizon from high up, towards the sun; three from here on)
const int kMovedShot = 16;  // (kHighShot + 1's view from elsewhere: other clouds)
const int kInsideShot = 17; // (from inside the pond)
const int kLowShot = 0;     // (ADR 0032 phase 3a: drawn again at Shadows Low)
// ADR 0032 phase 3b: shots drawn again at another Water Reflections level
// or with Underwater Fast (the shot under the water); phase 3c: at another
// SSAO level, Clouds Off and Fast, and Particles Minimal under the water
// and in the rain; phase 3d: at Render Scale 50% (the scene's pictures half
// the window's size each way, stretched over it); phase 4: the pond in the
// rain with World > Water off (so the sea's own reflections are out of it)
// at Water Reflections High and Medium: the wet ground alone differs, traced
// at High and mirroring the sky at Medium
struct DetailShot
{
    const char *name;
    int shot;
    int reflections; // GraphicsSettings::Level
    bool fancy;      // Underwater
    int ssao = GraphicsSettings::LevelHigh;
    int particles = GraphicsSettings::ParticlesAll;
    int clouds = GraphicsSettings::CloudsFancy;
    int renderScale = 100;
    bool water = true; // World > Water, if the shot has it on
};
const int kDetails = 14;
const DetailShot kDetailList[kDetails] = {
    {"Water Reflections Off", 0, GraphicsSettings::LevelOff, true},
    {"Water Reflections Low", 0, GraphicsSettings::LevelLow, true},
    {"Water Reflections Ultra", 0, GraphicsSettings::LevelUltra, true},
    {"Underwater Fast", 5, GraphicsSettings::LevelHigh, false},
    {"SSAO Off", 0, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelOff},
    {"SSAO Low", 0, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelLow},
    {"SSAO Ultra", 0, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelUltra},
    {"Clouds Off", 0, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelHigh,
     GraphicsSettings::ParticlesAll, GraphicsSettings::CloudsOff},
    {"Clouds Fast", 0, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelHigh,
     GraphicsSettings::ParticlesAll, GraphicsSettings::CloudsFast},
    {"Particles Minimal", 5, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelHigh,
     GraphicsSettings::ParticlesMinimal},
    {"Particles Minimal (rain)", 6, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelHigh,
     GraphicsSettings::ParticlesMinimal},
    {"Render Scale 50%", 0, GraphicsSettings::LevelHigh, true, GraphicsSettings::LevelHigh,
     GraphicsSettings::ParticlesAll, GraphicsSettings::CloudsFancy, 50},
    {"Water off in the rain, High", 6, GraphicsSettings::LevelHigh, true,
     GraphicsSettings::LevelHigh, GraphicsSettings::ParticlesAll, GraphicsSettings::CloudsFancy,
     100, false},
    {"Water off in the rain, Medium", 6, GraphicsSettings::LevelMedium, true,
     GraphicsSettings::LevelHigh, GraphicsSettings::ParticlesAll, GraphicsSettings::CloudsFancy,
     100, false}};
const int kWetHighDetail = 12, kWetMediumDetail = 13;
bool detailWater(const DetailShot &detail)
{
    return kShotList[detail.shot].water && detail.water;
}
const int kRunFrames = 16; // kSeconds - 1 .. kSeconds: 4 steps of 1/60 s each after the first
float runTime(int frame)
{
    return kSeconds - 1.0f + static_cast<float>(frame) / static_cast<float>(kRunFrames - 1);
}
// in front of the camera, in the wave equation's grid
const float kStones[2][2] = {{125.0f, -14.0f}, {112.0f, -3.0f}};
std::string shotName(const Shot &shot)
{
    char name[64];
    std::snprintf(name, sizeof(name), "%.0f:00, %s%s", static_cast<double>(shot.hour),
                  WaterWaves::name(shot.waves),
                  shot.pack           ? ", the fish in a texture pack's pictures"
                  : shot.camera == 1  ? ", the fish"
                  : shot.camera == 2  ? ", under the water"
                  : shot.camera == 3  ? ", the pond in the rain"
                  : shot.camera == 4  ? ", the fish close, plain"
                  : shot.camera == 5  ? ", the sea at night"
                  : shot.camera == 6  ? ", the Top camera"
                  : shot.camera == 7  ? ", the horizon from high up, towards the sun"
                  : shot.camera == 8  ? ", the horizon from high up"
                  : shot.camera == 9  ? ", the horizon from elsewhere"
                  : shot.camera == 10 ? ", from inside the pond"
                  : !shot.water       ? ", Water off"
                                      : "");
    return name;
}
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

// Eight points round a loop of radius 30 over the flat island's grass.
CTrack loopTrack()
{
    CTrack track;
    track.points.clear();
    for (int i = 0; i < 8; ++i)
    {
        const float a = static_cast<float>(i) * 6.2831853f / 8.0f;
        track.points.push_back(ControlPoint(Pnt3f(
            30.0f * std::cos(a), 8.0f + 3.0f * std::sin(3.0f * a), -10.0f + 30.0f * std::sin(a))));
    }
    track.trainU = 1.3f;
    return track;
}

struct Camera
{
    float eye[3], look[3];
    float projection[16], view[16], viewProjection[16];
    bool orthographic = false; // the Top camera's (LightingFrame::orthographic)
};

// Where the reef's fish (OceanWorld::seaLife()) are thickest at kSeconds,
// 4 to 14 units under the surface: the middle of the most tropical fish
// (pictures 4 to 25) within 10 units of one, and the fish nearest 20 units
// from there, a place in open water to look from. The fish go where the
// reef leaves room, so the cameras follow them rather than a fixed spot.
struct FishSpot
{
    std::array<float, 3> middle, aside;
};
const FishSpot &fishSpot()
{
    static const FishSpot spot = [] {
        std::vector<SeaCreatures::Picture> standIns = OceanWorld::lifePictures(nullptr);
        for (SeaCreatures::Picture &picture : standIns)
        {
            picture.width = picture.height = 32;
            picture.rgba.assign(32 * 32 * 4, 255);
        }
        std::vector<OceanWorld::Box> boxes;
        OceanWorld::seaLife(kSeconds, boxes, &standIns);
        std::vector<std::array<float, 3>> fish;
        for (const OceanWorld::Box &box : boxes)
            if (box.picture >= 4 && box.picture < 26 && box.model[13] > -14.0f &&
                box.model[13] < -4.0f)
                fish.push_back({box.model[12], box.model[13], box.model[14]});
        FishSpot found = {{189.5f, -8.0f, 531.5f}, {189.5f, -6.0f, 510.0f}};
        size_t most = 0;
        for (const std::array<float, 3> &a : fish)
        {
            size_t close = 0;
            std::array<float, 3> sum = {0.0f, 0.0f, 0.0f};
            for (const std::array<float, 3> &b : fish)
            {
                const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
                if (dx * dx + dy * dy + dz * dz < 100.0f)
                {
                    ++close;
                    for (int k = 0; k < 3; ++k)
                        sum[k] += b[k];
                }
            }
            if (close > most)
            {
                most = close;
                for (int k = 0; k < 3; ++k)
                    found.middle[k] = sum[k] / static_cast<float>(close);
            }
        }
        float off = 1e9f;
        for (const std::array<float, 3> &b : fish)
        {
            const float dx = b[0] - found.middle[0], dz = b[2] - found.middle[2];
            const float miss = std::fabs(std::sqrt(dx * dx + dz * dz) - 20.0f);
            if (miss < off)
            {
                off = miss;
                found.aside = b;
            }
        }
        return found;
    }();
    return spot;
}

// 0: out over the sea east of the island, low, looking back at it: the
// water in front, the island and the ride mirrored in it, the sky above.
// 1: over the water by the reef's fish (fishSpot()), looking down at them
// and the reef below.
// 2: under the water among them, looking from fishSpot()'s aside (a fish's
// place, 3 units above it) over the middle and up: the specks and bubbles,
// the light shafts, the fog, and the surface from below (up, so the
// reef's fine edges close by, which the two APIs round a little
// differently, fill little of it).
// 3: on the island, looking down at the pond (pond()) from its south-east:
// its still top and the two sides that fall to the grass.
// 4: just over the water by the fish, close enough to see their pictures
// (the texture pack's shot, and the same without it).
// 5: over the deep water north of the island, looking down through the
// sea at night (the glow under it, uMurk): a fixed place, not the fish's,
// which may be over the shallows where the sea pickles' glow is drawn a
// little differently by the two APIs.
// 6 (step 10f): TrainView's Top camera on the flat island, straight down
// through an orthographic projection (cameraMatrices()): the island and the
// sea round it, with no fog and no traced reflections on the water.
// 7: the Fly camera as high as it goes, looking a little down towards the
// afternoon sun (its near plane, FlyCam's 0.1, decides how close to 1 the
// far sea's depth is): the sea's end, the haze and the sky above it.
// 8: the same, the other way: no sun by day, the moon at 22:00.
// 9: as 8, 500 units to its side: the clouds stay behind, so others are seen.
// 10: in the pond's water, looking out through its west side and its top at
// the grass, the track and the sky.
Camera camera(int which)
{
    Camera c;
    if (which == 6)
    {
        const float half = 110.0f; // SceneCameras::topViewHalf() without the scenery
        const float aspect = static_cast<float>(kWidth) / kHeight;
        ortho(-half * aspect, half * aspect, -half, half, 230.0f, -400.0f, c.projection);
        float turn[16];
        rotationX(-90.0f, turn); // the centre (0, 0) under the camera
        std::memcpy(c.view, turn, sizeof(turn));
        // A quarter of a pixel aside: a pixel is 22/15 of a block picture's
        // texel here, so round (0, 0) every 15th row and column of pixels
        // had its middle on the very edge between two texels, and which of
        // the two is drawn is up to the driver (AMD's OpenGL took the other
        // one than its Vulkan: 4,600 pixels in a grid of faint lines).
        const float pixel = 2.0f * half / static_cast<float>(kHeight);
        c.view[12] += 0.25f * pixel;
        c.view[13] += 0.25f * pixel;
        multiply(c.projection, c.view, c.viewProjection);
        c.eye[0] = c.eye[1] = c.eye[2] = 0.0f;
        c.look[0] = c.look[2] = 0.0f;
        c.look[1] = -1.0f;
        c.orthographic = true;
        return c;
    }
    const FishSpot &fish = fishSpot();
    const float x = fish.middle[0], y = fish.middle[1], z = fish.middle[2];
    const float low = (std::min)(fish.aside[1] + 3.0f, -3.0f);
    const float views[11][2][3] = {
        {{160.0f, 10.0f, -10.0f}, {0.0f, 6.0f, -10.0f}},
        {{x, 6.0f, z - 26.5f}, {x, y, z}},
        {{fish.aside[0], low, fish.aside[2]}, {x, (std::min)(y + 8.0f, -1.0f), z}},
        {{72.0f, 9.0f, 4.0f}, {47.0f, 0.5f, -17.0f}},
        {{x - 3.5f, 1.0f, z - 9.5f}, {x, y, z}},
        {{189.5f, 6.0f, 505.0f}, {189.5f, -8.0f, 531.5f}},
        {}, // (6, above)
        {{0.0f, 600.0f, 0.0f}, {-990.0f, 424.0f, 139.0f}},
        {{0.0f, 600.0f, 0.0f}, {990.0f, 424.0f, -139.0f}},
        {{0.0f, 600.0f, -500.0f}, {990.0f, 424.0f, -639.0f}},
        {{42.0f, 1.2f, -17.0f}, {0.0f, 7.0f, -12.0f}}};
    if (which < 0 || which > 10)
        return c; // (no such camera; MSVC's analysis asks)
    const bool high = which >= 7 && which <= 9;
    const float *eye = views[which][0], *at = views[which][1];
    const float up[3] = {0.0f, 1.0f, 0.0f};
    for (int k = 0; k < 3; ++k)
    {
        c.eye[k] = eye[k];
        c.look[k] = at[k] - eye[k];
    }
    perspective(high ? 70.0f : 60.0f, static_cast<float>(kWidth) / kHeight, high ? 0.1f : 0.5f,
                kFarPlane, c.projection);
    lookAt(eye, at, up, c.view);
    multiply(c.projection, c.view, c.viewProjection);
    return c;
}

// The special materials as they are by default (step 10c), their reflections
// traced on screen (Reflections Screen, the default; step 10d).
const Materials::Table kMaterials;

// The sun's frame as TrainView fills it, the headlight on (step 10a), the
// special materials too (step 10c); in the rain the ground soaked (step 9b:
// the wet ground).
LightingFrame lightingFrame(const CTrack &track, float hour, float seconds = kSeconds,
                            float rain = 0.0f, bool water = true)
{
    LightingFrame frame;
    frame.timeOfDay = hour;
    frame.materials = &kMaterials;
    frame.materialReflections = static_cast<int>(Materials::Reflections::Screen);
    frame.rain = rain;
    frame.wetness = rain;
    frame.shadows = true;
    frame.headlight = true;
    frame.time = seconds;
    // the island's and the sea floor's (the islet, ruins and wreck), as
    // TrainView has them with Water on
    LandWorld::shadowBounds(frame.casterMin, frame.casterMax);
    float lo[3], hi[3];
    OceanWorld::shadowBounds(lo, hi);
    for (int k = 0; k < 3; ++k)
    {
        frame.casterMin[k] = (std::min)(frame.casterMin[k], lo[k]);
        frame.casterMax[k] = (std::max)(frame.casterMax[k], hi[k]);
    }
    // (with Water off the sea floor casts no shadow: the coarse map drawn
    // again for it)
    frame.staticSceneKey = water ? 7 : 3;
    frame.hasTrain =
        TrainModel::shadowSphere(track, kSpline, frame.trainCenter, frame.trainRadius,
                                 frame.trainKey) &&
        TrainModel::pose(track, kSpline, frame.trainPosition, frame.trainForward, frame.trainUp);
    return frame;
}

void savePpm(const std::string &path, const std::vector<unsigned char> &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

// How many pixels differ by more than `tolerance` in a colour channel, and the most any differs.
int differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
              int tolerance, int &most)
{
    int count = 0;
    most = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
    {
        int worst = 0;
        for (int c = 0; c < 3; ++c)
            worst = (std::max)(worst, std::abs(int(a[i + c]) - int(b[i + c])));
        most = (std::max)(most, worst);
        if (worst > tolerance)
            ++count;
    }
    return count;
}

// The picture's mean brightness, 0..255 (red, green and blue averaged).
double brightness(const std::vector<unsigned char> &rgba)
{
    double sum = 0.0;
    size_t pixels = 0;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4, ++pixels)
        sum += (rgba[i] + rgba[i + 1] + rgba[i + 2]) / 3.0;
    return pixels ? sum / static_cast<double>(pixels) : 0.0;
}

// The brightness of each row of an eighth of the picture (0 the left one).
std::vector<double> rowBrightness(const std::vector<unsigned char> &rgba, int eighth)
{
    std::vector<double> rows;
    for (int y = 0; y < kHeight; ++y)
    {
        double sum = 0.0;
        for (int x = kWidth * eighth / 8; x < kWidth * (eighth + 1) / 8; ++x)
        {
            const size_t i = (static_cast<size_t>(y) * kWidth + static_cast<size_t>(x)) * 4;
            sum += (rgba[i] + rgba[i + 1] + rgba[i + 2]) / 3.0;
        }
        rows.push_back(sum / (kWidth / 8));
    }
    return rows;
}

// Where the sea meets the sky in the pictures from high up (cameras 7 and 8:
// the eye's level is row 180, and the clouds end above row 168), clear of the
// glint's column. The sea ends about 4 rows under that level, in rows
// kSeaFrom to kSeaTo: drop is the biggest step down there, how much darker
// the sea is than the sky (row: where). Any other step (line: the biggest,
// lineRow: where) is a line across the sea or the sky, the level itself
// among them, where the sky turns into the haze; a gradient has none.
// crease: how much the last 8 rows of sky change towards the haze, which is
// flat (much: the sky ends in a crease, seen as a line too).
const int kLevelRow = 180, kSeaFrom = 183, kSeaTo = 186;
struct Horizon
{
    double drop = 0.0, line = 0.0, crease = 0.0;
    int row = 0, lineRow = 0;
};
Horizon horizonOf(const std::vector<unsigned char> &rgba, int eighth)
{
    const std::vector<double> rows = rowBrightness(rgba, eighth);
    Horizon found;
    for (int y = 169; y < kHeight * 3 / 4; ++y)
    {
        const size_t at = static_cast<size_t>(y);
        const double drop = rows[at - 1] - rows[at];
        if (y >= kSeaFrom && y <= kSeaTo)
        {
            if (drop > found.drop)
            {
                found.drop = drop;
                found.row = y;
            }
        }
        else if (std::fabs(drop) > found.line)
        {
            found.line = std::fabs(drop);
            found.lineRow = y;
        }
    }
    found.crease = std::fabs(rows[kLevelRow] - rows[kLevelRow - 8]);
    return found;
}

std::string readFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    std::string s = text.str();
    s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
    return s;
}

// The bottom third of a picture's rows (the pond shot's wet grass in
// front of the pond, phase 4)
std::vector<unsigned char> bottomThird(const std::vector<unsigned char> &picture)
{
    const size_t from = static_cast<size_t>(kWidth) * 4 * (kHeight * 2 / 3);
    if (picture.size() <= from)
        return {};
    return std::vector<unsigned char>(picture.begin() + static_cast<std::ptrdiff_t>(from),
                                      picture.end());
}

std::vector<unsigned char> readBack()
{
    glFinish();
    std::vector<unsigned char> upsideDown(static_cast<size_t>(kWidth) * kHeight * 4), rgba;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, upsideDown.data());
    rgba.resize(upsideDown.size());
    const size_t row = static_cast<size_t>(kWidth) * 4;
    for (int y = 0; y < kHeight; ++y)
        std::memcpy(&rgba[y * row], &upsideDown[(kHeight - 1 - y) * row], row);
    return rgba;
}

// What renderAdvancedFrame() draws, as TrainView's scene gives it: the
// island's blocks and plants, the sea floor with its life, the rails and
// the train.
class Scene : public SceneCallbacks
{
  public:
    Scene(const CTrack &track, BlockMesh::Arena &arena,
          const std::vector<const BlockMesh::Mesh *> &solids,
          const std::vector<const BlockMesh::Mesh *> &plants,
          const std::vector<const BlockMesh::Mesh *> &waters,
          const std::vector<const BlockMesh::Mesh *> &glasses, OceanWorld &ocean,
          TrackRenderer &rails, AdvancedLighting &lighting)
        : m_track(track), m_arena(arena), m_solids(solids), m_plants(plants), m_waters(waters),
          m_glasses(glasses), m_ocean(ocean), m_rails(rails), m_lighting(lighting)
    {
    }
    // LandWorld::drawWaterSurface (the water's culled by the view: here
    // all of it, the culling only saves time)
    void drawSurfaceWater() override
    {
        m_arena.draw(m_waters, 0);
        glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f);
    }
    // LandWorld::waterRound: the pond's box (pond())
    bool surfaceWaterRound(const float eye[3]) override
    {
        const float lo[3] = {40.0f, 0.0f, -25.0f}, hi[3] = {55.0f, 2.2f, -10.0f};
        return BlockMesh::maybeInWater(eye, lo, hi);
    }
    void drawUnderwater(bool shadowPass) override
    {
        m_ocean.draw(shadowPass, kSeconds, clipBelowY); // as TrainView's scene
    }
    void drawGround() override
    {
        glEnable(GL_TEXTURE_2D);
        // the solid faces' backs culled, as LandWorld::draw() (ADR 0029;
        // Vulkan: setCullSolidBacks, step 10l), in the mirrored picture too
        m_arena.draw(m_solids, 0, BlockMesh::Faces::CullSolidBacks);
        m_arena.draw(m_plants, 0);
        glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f); // LandWorld's setGlow(0)
    }
    void drawObjects(bool shadowPass) override
    {
        if (shadowPass)
        {
            // LandWorld::draw's shadow pass: the blocks with the alpha test
            glEnable(GL_TEXTURE_2D);
            glEnable(GL_ALPHA_TEST);
            glAlphaFunc(GL_GREATER, 0.5f);
            m_arena.draw(m_solids, 0);
            glDisable(GL_ALPHA_TEST);
            glMultiTexCoord4f(GL_TEXTURE1, 0.0f, 0.0f, 0.0f, 1.0f);
        }
        m_rails.draw(m_track, kSpline, shadowPass);
        TrainModel::draw(m_track, kSpline, shadowPass, kSeconds);
        // TrainView::drawObjects' last: the see-through blocks blended
        // (LandWorld::drawWater, or drawGlass while the sea's shader draws
        // the water later), none in the shadow maps (step 9c)
        if (!shadowPass)
        {
            std::vector<const BlockMesh::Mesh *> seeThrough;
            for (size_t i = 0; i < m_glasses.size(); ++i)
            {
                if (!waterLater)
                    seeThrough.push_back(m_waters[i]);
                seeThrough.push_back(m_glasses[i]);
            }
            m_lighting.setTranslucent(true);
            m_arena.drawSeeThrough(seeThrough, 0);
            m_lighting.setTranslucent(false);
        }
    }

  private:
    const CTrack &m_track;
    BlockMesh::Arena &m_arena;
    const std::vector<const BlockMesh::Mesh *> &m_solids, &m_plants, &m_waters, &m_glasses;
    OceanWorld &m_ocean;
    TrackRenderer &m_rails;
    AdvancedLighting &m_lighting;
};

// OpenGL: TrainView's Lighting, Water, Bloom and SSAO on (Water off in the last shot).
bool drawOpenGL(const CTrack &track, const std::vector<LandWorld::PackedChunk> &chunks,
                const std::shared_ptr<const TexturePack::Pack> &pack,
                std::vector<unsigned char> (&shots)[kShots], std::vector<unsigned char> &lowShot,
                std::vector<unsigned char> (&details)[kDetails], std::vector<float> &grid,
                std::string &renderer, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    glfwWindowHint(GLFW_STENCIL_BITS, 8);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "SeaParityCheck OpenGL", nullptr, nullptr);
    if (!window)
    {
        error = "no OpenGL window";
        return false;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) ||
        !GLAD_GL_VERSION_2_0)
    {
        error = "OpenGL 2.0 functions not found";
        glfwDestroyWindow(window);
        return false;
    }
    if (const GLubyte *name = glGetString(GL_RENDERER))
        renderer = reinterpret_cast<const char *>(name);
    bool ok = true;
    GLenum glError = GL_NO_ERROR;
    {
        std::vector<unsigned int> names(LandTextures::TEXTURE_COUNT);
        for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
            names[static_cast<size_t>(t)] =
                PixelArt::upload(LandTextures::make(t), LandTextures::repeatsVertically(t));
        OceanWorld ocean; // read from the save main()'s made (WorldSave.h)
        BlockMesh::Arena arena;
        std::vector<BlockMesh::Mesh> solids, plants, waters, glasses;
        for (const LandWorld::PackedChunk &chunk : chunks)
        {
            BlockMesh::Mesh solid = chunk.solid, plant = chunk.plant, water = chunk.water,
                            glass = chunk.glass;
            for (BlockMesh::Mesh *mesh : {&solid, &plant, &water, &glass})
                for (BlockMesh::Range &range : mesh->ranges)
                    range.texture = names[range.texture];
            solids.push_back(arena.add(std::move(solid)));
            plants.push_back(arena.add(std::move(plant)));
            waters.push_back(arena.add(std::move(water)));
            glasses.push_back(arena.add(std::move(glass)));
        }
        arena.compact();
        std::vector<const BlockMesh::Mesh *> allSolids, allPlants, allWaters, allGlasses;
        for (size_t i = 0; i < solids.size(); ++i)
        {
            allSolids.push_back(&solids[i]);
            allPlants.push_back(&plants[i]);
            allWaters.push_back(&waters[i]);
            allGlasses.push_back(&glasses[i]);
        }

        TrackRenderer rails;
        AdvancedLighting lighting;
        PostEffects effects;
        effects.waterLevel = OceanWorld::waterLevel();
        effects.bubbleSources = OceanWorld::bubbleSources(); // as TrainView's
        if (!lighting.init())
        {
            error = "AdvancedLighting could not start (OpenGL 3.0)";
            ok = false;
        }
        else if (!effects.init())
        {
            error = "PostEffects could not start";
            ok = false;
        }
        EffectToggles toggles;
        toggles.water = true;
        toggles.bloom = true; // (step 9a)
        toggles.ssao = true;  // (step 9b)
        Scene scene(track, arena, allSolids, allPlants, allWaters, allGlasses, ocean, rails,
                    lighting);
        bool dressed = false;
        for (int shot = 0; shot < kShots && ok; ++shot)
        {
            const Shot &s = kShotList[shot];
            const Camera cam = camera(s.camera);
            effects.surface().setModel(s.waves);
            if (s.pack != dressed)
            {
                // as the game menu's texture pack: the sea's pictures and
                // its life's read again at the next draw
                ocean.setTexturePack(s.pack ? pack : nullptr);
                dressed = s.pack;
            }
            const bool run = s.waves == WaveModel::Equation;
            toggles.water = s.water;
            for (int f = run ? 0 : kRunFrames - 1; f < kRunFrames; ++f)
            {
                if (run && f == 0)
                    for (const float *stone : kStones)
                        effects.surface().addDrop(WaterWaves::stone(stone[0], stone[1]));
                glViewport(0, 0, kWidth, kHeight);
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
                glMatrixMode(GL_PROJECTION);
                glLoadMatrixf(cam.projection);
                glMatrixMode(GL_MODELVIEW);
                glLoadMatrixf(cam.view);
                glEnable(GL_DEPTH_TEST);
                LightingFrame frame =
                    lightingFrame(track, s.hour, run ? runTime(f) : s.seconds, s.rain, s.water);
                frame.orthographic = cam.orthographic; // (TrainView: the Top camera)
                renderAdvancedFrame(lighting, effects, frame, toggles, kWidth, kHeight, scene);
            }
            shots[shot] = readBack();
            if (run)
                effects.surface().readGrid(grid);
        }
        // ADR 0032 phase 3a: the first shot at Shadows Low (one 1024 map),
        // its maps made again while running, a few frames; then High again
        if (ok)
        {
            const Shot &s = kShotList[kLowShot];
            const Camera cam = camera(s.camera);
            effects.surface().setModel(s.waves);
            toggles.water = s.water;
            lighting.setShadowSizes(1024, 0);
            for (int f = 0; f < 3; ++f)
            {
                glViewport(0, 0, kWidth, kHeight);
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
                glMatrixMode(GL_PROJECTION);
                glLoadMatrixf(cam.projection);
                glMatrixMode(GL_MODELVIEW);
                glLoadMatrixf(cam.view);
                glEnable(GL_DEPTH_TEST);
                LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain, s.water);
                frame.orthographic = cam.orthographic;
                renderAdvancedFrame(lighting, effects, frame, toggles, kWidth, kHeight, scene);
            }
            lowShot = readBack();
            lighting.setShadowSizes(2048, 4096);
        }
        // ADR 0032 phase 3b: Water Reflections Off, Low and Ultra, Underwater
        // Fast, two frames each (the mirrored picture made again in the
        // first); then High and Fancy again
        for (int d = 0; d < kDetails && ok; ++d)
        {
            const Shot &s = kShotList[kDetailList[d].shot];
            const bool water = detailWater(kDetailList[d]);
            const Camera cam = camera(s.camera);
            effects.surface().setModel(s.waves);
            toggles.water = water;
            toggles.reflections = RenderPlan::waterReflections(kDetailList[d].reflections);
            toggles.underwater = RenderPlan::underwater(kDetailList[d].fancy);
            toggles.ssaoPlan = RenderPlan::ssao(kDetailList[d].ssao);
            toggles.particles = RenderPlan::particles(kDetailList[d].particles);
            toggles.clouds = RenderPlan::clouds(kDetailList[d].clouds);
            for (int f = 0; f < 2; ++f)
            {
                glViewport(0, 0, kWidth, kHeight);
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
                glMatrixMode(GL_PROJECTION);
                glLoadMatrixf(cam.projection);
                glMatrixMode(GL_MODELVIEW);
                glLoadMatrixf(cam.view);
                glEnable(GL_DEPTH_TEST);
                LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain, water);
                frame.orthographic = cam.orthographic;
                // (Render Scale: TrainView::drawAdvanced's sizes)
                const int scale = kDetailList[d].renderScale;
                renderAdvancedFrame(lighting, effects, frame, toggles,
                                    RenderPlan::renderSize(kWidth, scale),
                                    RenderPlan::renderSize(kHeight, scale), scene);
            }
            details[d] = readBack();
        }
        toggles.reflections = RenderPlan::WaterReflections();
        toggles.underwater = RenderPlan::Underwater();
        toggles.ssaoPlan = RenderPlan::Ssao();
        toggles.particles = RenderPlan::Particles();
        toggles.clouds = RenderPlan::Clouds();
        glError = glGetError();
        rails.releaseResources();
        ocean.unload();
        arena.release();
    }
    TrainModel::releaseTextures();
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (ok && glError != GL_NO_ERROR)
    {
        error = "OpenGL error " + std::to_string(glError);
        ok = false;
    }
    return ok;
}
struct VulkanRun
{
    VulkanRenderer::Info info;
    int sceneDraws = 0; // the drawers' draws in the sea's two pictures, the last frame
    // step 8d, the shot under the water: the full screen passes and
    // the specks and bubbles drawn
    int underwaterPasses = 0, particles = 0;
    int seaQuads = 0;
    int landWaterDraws = 0; // step 8e: the pond's shot's (camera 3)
    // every shot's draws of that water, and whether the picture was copied
    // for it (only when some is in view)
    int landWaterIn[kShots] = {};
    bool landWaterCopied[kShots] = {};
    std::string uniformError; // VulkanSea::uniformError()
    std::string wavesError;   // VulkanWaves::error()
    int steps = 0;            // the wave equation's steps
    std::vector<float> grid;  // its heights after the run
    int boxes = 0;            // the sea life's boxes, the shot under the water
    int packBoxes = 0;        // ... the texture pack's shot
    int lifeDraws = 0;        // ... and its draws (one for each picture)
    // step 9a, in each shot: the bloom's passes, the god rays, the night glow's passes
    int bloomPasses[kShots] = {}, murkPasses[kShots] = {};
    bool godRays[kShots] = {};
    int bloomOffPasses = -1; // ... and in a frame with Bloom off
    bool bloomOffRays = false;
    int raysOffPasses = -1; // ... and with God Rays off as well
    bool raysOffRays = true;
    // step 9b, in each shot: the SSAO's passes, the wet ground, the sea's quads
    int aoPasses[kShots] = {}, seaQuadsIn[kShots] = {};
    bool wetDrawn[kShots] = {};
    int ssaoOffPasses = -1, ssaoOffParticles = 0; // ... and a frame under the water with SSAO off
    // step 9c, in each shot: the rain's streaks drawn, the see-through blocks' draws
    int rainDrawn[kShots] = {}, seeThroughDraws[kShots] = {};
    // step 10d, in each shot: the materials' traced reflections' passes;
    // and a frame of the first shot with Reflections Sky (none traced): its
    // passes, and the pixels it changes
    int materialPasses[kShots] = {};
    int skyPasses = -1, skyChanged = -1;
    // step 10n: the scene's sky drawn after the ground in the first shot;
    // that shot again with the sky first, the pixels that changed
    bool skyBehind = false;
    int skyFirstChanged = -1;
    std::string lifeError; // VulkanSeaLife::error()
    // step 10l, the first shot (the reflection and the scene): the island's
    // block draws, and of them with no cut-out; whether the card clips
    int blockDraws = 0, solidDraws = 0;
    bool clipDistance = false;
    // ADR 0032 phase 3a, the first shot at Shadows Low: the sun's maps made
    // again (once: asked for every frame), their sizes, and how many times
    // the sea wrote its sets again over its frames
    bool lowRemade = false;
    int lowSizes[2] = {};
    int lowSetWrites = -1;
    // ADR 0032 phase 3b, each detail shot: the mirrored picture's width,
    // whether the scene was drawn into it, the passes under the water
    int detailMirrorWidth[kDetails] = {};
    bool detailMirrorDrawn[kDetails] = {};
    int detailUnderwaterPasses[kDetails] = {};
    // phase 3c: the specks and bubbles, the rain's streaks, the SSAO's
    // passes and the cloud shadow maps baked over the two frames
    int detailParticles[kDetails] = {};
    int detailRain[kDetails] = {};
    int detailAoPasses[kDetails] = {};
    int detailCloudMaps[kDetails] = {};
    int detailSceneSize[kDetails][2] = {}; // (phase 3d: the scene's picture)
};

// One frame drawn and read back (a few tries: frames in flight).
bool capture(VulkanRenderer &renderer, const std::vector<VulkanRenderer::Overlay *> &overlays,
             std::vector<unsigned char> &rgba, std::string &error)
{
    if (!renderer.captureNext())
    {
        error = "the swapchain's pictures cannot be copied from";
        return false;
    }
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t width = 0, height = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (!renderer.drawFrame(black, error, VulkanRenderer::Workload(), overlays))
            return false;
        if (renderer.captured(rgba, width, height))
        {
            if (width == static_cast<uint32_t>(kWidth) && height == static_cast<uint32_t>(kHeight))
                return true;
            error = "the Vulkan picture is " + std::to_string(width) + "x" + std::to_string(height);
            return false;
        }
    }
    error = "no frame was read back";
    return false;
}

// Vulkan: the sun's maps, then the sea's pictures with the island and the
// ride in them, the sea and the last pass, each hour read back.
bool drawVulkan(const CTrack &track, const std::vector<LandWorld::PackedChunk> &chunks,
                const std::vector<BlockMesh::PackedChunk> &seaChunks,
                const std::vector<VulkanTerrain::Picture> &seaPictures,
                const std::vector<SeaCreatures::Picture> &lifePictures,
                std::vector<unsigned char> (&shots)[kShots], std::vector<unsigned char> &lowShot,
                std::vector<unsigned char> (&details)[kDetails], VulkanRun &run, std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "SeaParityCheck Vulkan", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        // The pieces on the heap: on the stack they passed /analyze's 16 KB
        // (C6262) as VulkanSea grew. Made and dropped in the same order.
        struct Pieces
        {
            VulkanRenderer renderer;
            VulkanSun sun;
            VulkanTerrain terrain;
            VulkanTerrain seaFloor; // step 8c: the same class, the sea's pictures and chunks
            VulkanSeaLife life;
            VulkanRide ride;
            VulkanSea sea;
            TrackMesh mesh;
        };
        const std::unique_ptr<Pieces> pieces = std::make_unique<Pieces>();
        VulkanRenderer &renderer = pieces->renderer;
        VulkanSun &sun = pieces->sun;
        VulkanTerrain &terrain = pieces->terrain;
        VulkanTerrain &seaFloor = pieces->seaFloor;
        terrain.setCullSolidBacks(true); // (as OpenGL's, step 10l; OceanWorld::draw() culls)
        seaFloor.setCullSolidBacks(true);
        VulkanSeaLife &life = pieces->life;
        VulkanRide &ride = pieces->ride;
        VulkanSea &sea = pieces->sea;
        TrackMesh &mesh = pieces->mesh;
        mesh.update(track, kSpline);
        sea.setBubbleSources(OceanWorld::bubbleSources()); // as OpenGL's
        if (renderer.start(window, error) && sun.start(renderer, error) &&
            terrain.start(renderer, error, &sun) && ride.start(renderer, error, &sun) &&
            sea.start(renderer, sun, error) && seaFloor.start(renderer, error, &sun, seaPictures) &&
            life.start(renderer, sun, error) && terrain.upload(chunks, error) &&
            seaFloor.upload(seaChunks, error) && ride.setTrack(mesh, error))
        {
            ok = true;
            // in OpenGL's order: drawObjects(true), then drawUnderwater(true);
            // drawGround(), drawUnderwater(false), then drawObjects(false)
            // (step 10n: the sky between the sea floor's life and the ride)
            sun.setCasters({&terrain, &ride, &seaFloor});
            sun.setBakeCloudShadows(true); // step 10n: as renderAdvancedFrame()
            sea.setDrawers({&terrain, &seaFloor, &life, &ride}, 3);
            std::vector<TrainModel::Part> parts;
            TrainModel::parts(track, kSpline, kSeconds, parts);
            ride.setTrain(parts);
            life.set(kSeconds);
            const float level = OceanWorld::waterLevel();
            const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            bool dressed = false;
            for (int shot = 0; shot < kShots && ok; ++shot)
            {
                const Shot &s = kShotList[shot];
                const Camera cam = camera(s.camera);
                if (s.pack != dressed)
                {
                    ok = life.setPictures(
                        s.pack ? lifePictures : std::vector<SeaCreatures::Picture>(), error);
                    dressed = s.pack;
                }
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sea.setWaves(s.waves);
                // with Water off neither the sea nor what is under it, as
                // OpenGL's renderAdvancedFrame (step 9b)
                sea.setOn(s.water);
                sun.setCasters({&terrain, &ride, s.water ? &seaFloor : nullptr});
                sea.setDrawers(
                    {&terrain, s.water ? &seaFloor : nullptr, s.water ? &life : nullptr, &ride}, 3);
                // the same frames as OpenGL's: the wave equation's run, its
                // stones in the first (a frame drawn again at the same time
                // takes no steps, so capture()'s tries change nothing)
                const bool equation = s.waves == WaveModel::Equation;
                for (int f = equation ? 0 : kRunFrames - 1; f < kRunFrames && ok; ++f)
                {
                    if (equation && f == 0)
                        for (const float *stone : kStones)
                            sea.addDrop(WaterWaves::stone(stone[0], stone[1]));
                    // as renderAdvancedFrame() fills the frame (the water's
                    // height only with Water on)
                    LightingFrame frame = lightingFrame(
                        track, s.hour, equation ? runTime(f) : s.seconds, s.rain, s.water);
                    frame.orthographic = cam.orthographic;
                    if (s.water)
                    {
                        frame.waterLevel = level;
                        frame.cameraUnderwater = !cam.orthographic && cam.eye[1] < level;
                    }
                    frame.hdr = true;
                    float invView[16];
                    invert(cam.view, invView);
                    frame.hasFocus = true;
                    for (int k = 0; k < 3; ++k)
                        frame.focus[k] = cam.eye[k] - invView[8 + k] * kShadowReach * 0.55f;
                    sun.set(frame, cam.eye);
                    sea.set(cam.projection, cam.view, level, frame.time);
                    if (f + 1 < kRunFrames)
                        ok = renderer.drawFrame(black, error, VulkanRenderer::Workload(),
                                                {&sun, &sea});
                    else
                        ok = capture(renderer, {&sun, &sea}, shots[shot], error);
                }
                if (ok && !sea.waves().error().empty())
                    run.wavesError = sea.waves().error();
                if (ok && equation)
                {
                    run.steps = sea.waves().stepsTaken();
                    ok = sea.waves().readGrid(run.grid, error);
                }
                run.bloomPasses[shot] = sea.bloomPasses();
                run.godRays[shot] = sea.godRaysDrawn();
                run.murkPasses[shot] = sea.murkPasses();
                run.aoPasses[shot] = sea.aoPasses();
                run.wetDrawn[shot] = sea.wetDrawn();
                run.rainDrawn[shot] = sea.rainStreaksDrawn();
                run.seeThroughDraws[shot] = sea.seeThroughDraws();
                run.materialPasses[shot] = sea.materialPasses();
                run.seaQuadsIn[shot] = sea.seaQuads();
                if (shot == 0)
                {
                    run.blockDraws = terrain.drawCalls();
                    run.solidDraws = terrain.solidDraws();
                    run.clipDistance = renderer.clipDistance();
                    run.skyBehind = sea.skyBehind();
                }
                if (s.camera == 3) // the pond's shot
                    run.landWaterDraws = sea.landWaterDraws();
                run.landWaterIn[shot] = sea.landWaterDraws();
                run.landWaterCopied[shot] = sea.landWaterCopied();
                if (s.camera == 2)
                {
                    run.underwaterPasses = sea.underwaterPasses();
                    run.particles = sea.particlesDrawn();
                    run.boxes = life.boxesDrawn();
                }
                if (s.pack)
                {
                    run.packBoxes = life.boxesDrawn();
                    run.lifeDraws = life.draws();
                }
            }
            // ADR 0032 phase 3a: the first shot at Shadows Low, the sun's
            // maps made again while running (VulkanSun::setShadowSizes) and
            // the sea's sets with them, once (the validation layer watches
            // the frames after it); then High again
            if (ok)
            {
                const Shot &s = kShotList[kLowShot];
                const Camera cam = camera(s.camera);
                sea.setOn(s.water);
                sun.setCasters({&terrain, &ride, &seaFloor});
                sea.setDrawers({&terrain, &seaFloor, &life, &ride}, 3);
                sea.setWaves(s.waves);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                const int writes = sea.setWrites();
                run.lowRemade = sun.setShadowSizes(1024, 0);
                for (int f = 0; f < 3 && ok; ++f)
                {
                    LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain, s.water);
                    frame.orthographic = cam.orthographic;
                    frame.waterLevel = level;
                    frame.cameraUnderwater = !cam.orthographic && cam.eye[1] < level;
                    frame.hdr = true;
                    float invView[16];
                    invert(cam.view, invView);
                    frame.hasFocus = true;
                    for (int k = 0; k < 3; ++k)
                        frame.focus[k] = cam.eye[k] - invView[8 + k] * kShadowReach * 0.55f;
                    // (asked for every frame, as VulkanScene does: made once)
                    run.lowRemade = sun.setShadowSizes(1024, 0) ? false : run.lowRemade;
                    sun.set(frame, cam.eye);
                    sea.set(cam.projection, cam.view, level, frame.time);
                    if (f < 2)
                        ok = renderer.drawFrame(black, error, VulkanRenderer::Workload(),
                                                {&sun, &sea});
                    else
                        ok = capture(renderer, {&sun, &sea}, lowShot, error);
                }
                run.lowSetWrites = sea.setWrites() - writes;
                run.lowSizes[0] = sun.fineSize();
                run.lowSizes[1] = sun.farSize();
                sun.setShadowSizes(2048, 4096);
            }
            // ADR 0032 phase 3b: Water Reflections Off, Low and Ultra,
            // Underwater Fast, as OpenGL's above (the mirrored picture made
            // again at its new size in the first frame); then High and Fancy
            auto drawDetail = [&](int d) {
                bool drew = true;
                const Shot &s = kShotList[kDetailList[d].shot];
                const bool water = detailWater(kDetailList[d]);
                const Camera cam = camera(s.camera);
                sea.setOn(water);
                sun.setCasters({&terrain, &ride, water ? &seaFloor : nullptr});
                sea.setDrawers(
                    {&terrain, water ? &seaFloor : nullptr, water ? &life : nullptr, &ride}, 3);
                sea.setWaves(s.waves);
                sea.setWaterDetail(RenderPlan::waterReflections(kDetailList[d].reflections),
                                   RenderPlan::underwater(kDetailList[d].fancy));
                const RenderPlan::Clouds clouds = RenderPlan::clouds(kDetailList[d].clouds);
                sea.setEffectDetail(RenderPlan::ssao(kDetailList[d].ssao),
                                    RenderPlan::particles(kDetailList[d].particles), clouds);
                sun.setCloudShadows(clouds.drawn);
                sea.setRenderScale(kDetailList[d].renderScale);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                const int cloudMaps = sun.cloudMapsDrawn();
                for (int f = 0; f < 2 && drew; ++f)
                {
                    LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain, water);
                    frame.orthographic = cam.orthographic;
                    if (water) // (the water's height only with Water on, as above)
                    {
                        frame.waterLevel = level;
                        frame.cameraUnderwater = !cam.orthographic && cam.eye[1] < level;
                    }
                    frame.hdr = true;
                    float invView[16];
                    invert(cam.view, invView);
                    frame.hasFocus = true;
                    for (int k = 0; k < 3; ++k)
                        frame.focus[k] = cam.eye[k] - invView[8 + k] * kShadowReach * 0.55f;
                    sun.set(frame, cam.eye);
                    sea.set(cam.projection, cam.view, level, frame.time);
                    if (f == 0)
                        drew = renderer.drawFrame(black, error, VulkanRenderer::Workload(),
                                                  {&sun, &sea});
                    else
                        drew = capture(renderer, {&sun, &sea}, details[d], error);
                }
                run.detailMirrorWidth[d] = static_cast<int>(sea.reflectionExtent().width);
                run.detailMirrorDrawn[d] = sea.reflectionDrawn();
                run.detailUnderwaterPasses[d] = sea.underwaterPasses();
                run.detailParticles[d] = sea.particlesDrawn();
                run.detailRain[d] = sea.rainStreaksDrawn();
                run.detailAoPasses[d] = sea.aoPasses();
                run.detailCloudMaps[d] = sun.cloudMapsDrawn() - cloudMaps;
                run.detailSceneSize[d][0] = static_cast<int>(sea.sceneExtent().width);
                run.detailSceneSize[d][1] = static_cast<int>(sea.sceneExtent().height);
                return drew;
            };
            for (int d = 0; d < kDetails && ok; ++d)
                ok = drawDetail(d);
            sea.setWaterDetail(RenderPlan::WaterReflections(), RenderPlan::Underwater());
            sea.setEffectDetail(RenderPlan::Ssao(), RenderPlan::Particles(), RenderPlan::Clouds());
            sun.setCloudShadows(true);
            sea.setRenderScale(100);
            // Bloom off (step 9a): one more frame of the 17:00 shot, no
            // bloom passes but the god rays, which have their own switch;
            // then God Rays off as well (the validation layer watches it)
            if (ok)
            {
                sea.setOn(true);
                sun.setCasters({&terrain, &ride, &seaFloor});
                sea.setDrawers({&terrain, &seaFloor, &life, &ride}, 3);
                sea.setBloom(false);
                const Shot &s = kShotList[1];
                const Camera cam = camera(s.camera);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sea.setWaves(s.waves);
                LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain);
                frame.waterLevel = level;
                frame.hdr = true;
                sun.set(frame, cam.eye);
                sea.set(cam.projection, cam.view, level, frame.time);
                ok = renderer.drawFrame(black, error, VulkanRenderer::Workload(), {&sun, &sea});
                run.bloomOffPasses = sea.bloomPasses();
                run.bloomOffRays = sea.godRaysDrawn();
                // God Rays off too (Video Settings): no rays either
                sea.setGodRays(false);
                if (ok)
                    ok = renderer.drawFrame(black, error, VulkanRenderer::Workload(), {&sun, &sea});
                run.raysOffPasses = sea.bloomPasses();
                run.raysOffRays = sea.godRaysDrawn();
                sea.setGodRays(true);
                sea.setBloom(true);
            }
            // SSAO off (step 9b): one more frame of the shot under the water,
            // no SSAO passes, the specks and bubbles drawn with the scene
            if (ok)
            {
                sea.setSsao(false);
                const Shot &s = kShotList[5];
                const Camera cam = camera(s.camera);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sea.setWaves(s.waves);
                LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain);
                frame.waterLevel = level;
                frame.cameraUnderwater = cam.eye[1] < level;
                frame.hdr = true;
                sun.set(frame, cam.eye);
                sea.set(cam.projection, cam.view, level, frame.time);
                ok = renderer.drawFrame(black, error, VulkanRenderer::Workload(), {&sun, &sea});
                run.ssaoOffPasses = sea.aoPasses();
                run.ssaoOffParticles = sea.particlesDrawn();
                sea.setSsao(true);
            }
            // Reflections Sky (step 10d): the first shot again, the
            // materials mirroring the sky in the light shader, nothing
            // traced; the track's steel must look otherwise
            if (ok)
            {
                const Shot &s = kShotList[0];
                const Camera cam = camera(s.camera);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sea.setWaves(s.waves);
                LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain);
                frame.materialReflections = static_cast<int>(Materials::Reflections::Sky);
                frame.waterLevel = level;
                frame.hdr = true;
                float invView[16];
                invert(cam.view, invView);
                frame.hasFocus = true;
                for (int k = 0; k < 3; ++k)
                    frame.focus[k] = cam.eye[k] - invView[8 + k] * kShadowReach * 0.55f;
                sun.set(frame, cam.eye);
                sea.set(cam.projection, cam.view, level, frame.time);
                std::vector<unsigned char> sky;
                ok = capture(renderer, {&sun, &sea}, sky, error);
                run.skyPasses = sea.materialPasses();
                int most = 0;
                if (ok)
                    run.skyChanged = differing(sky, shots[0], 2, most);
            }
            // Step 10n: the first shot again, the sky drawn first (no
            // ground before it): the same picture to the last bit, the sky
            // behind only skipped the pixels the ground covers
            if (ok)
            {
                sea.setDrawers({&terrain, &seaFloor, &life, &ride}, 0);
                const Shot &s = kShotList[0];
                const Camera cam = camera(s.camera);
                terrain.set(cam.viewProjection, BlockMesh::basicLights(false));
                seaFloor.set(cam.viewProjection, BlockMesh::basicLights(false));
                ride.set(cam.viewProjection, BlockMesh::basicLights(false));
                sea.setWaves(s.waves);
                LightingFrame frame = lightingFrame(track, s.hour, kSeconds, s.rain);
                frame.waterLevel = level;
                frame.hdr = true;
                float invView[16];
                invert(cam.view, invView);
                frame.hasFocus = true;
                for (int k = 0; k < 3; ++k)
                    frame.focus[k] = cam.eye[k] - invView[8 + k] * kShadowReach * 0.55f;
                sun.set(frame, cam.eye);
                sea.set(cam.projection, cam.view, level, frame.time);
                std::vector<unsigned char> first;
                ok = capture(renderer, {&sun, &sea}, first, error);
                int most = 0;
                if (ok)
                    run.skyFirstChanged = differing(first, shots[0], 0, most);
                sea.setDrawers({&terrain, &seaFloor, &life, &ride}, 3);
            }
            run.sceneDraws = sea.sceneDraws();
            run.lifeError = life.error();
            run.seaQuads = sea.seaQuads();
            run.uniformError = sea.uniformError();
        }
        sea.stop();
        ride.stop();
        life.stop();
        seaFloor.stop();
        terrain.stop();
        sun.stop();
        renderer.stop();
        run.info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}

// The shader files made from OpenGL's GLSL (the sea's and the sun's) are what
// SeaGlsl::port() and SunGlsl::port() make today; with --write-shaders they
// are written again first.
void checkShaders(bool write)
{
    std::string error;
    SunGlsl::port(error);
    expect(error.empty(), error.empty()
                              ? "SunGlsl::port() knows every name of OpenGL's light shader"
                              : error.c_str());
    std::vector<SeaGlsl::ShaderFile> files = SeaGlsl::shaderFiles();
    for (SeaGlsl::ShaderFile &file : SunGlsl::shaderFiles())
        files.push_back(std::move(file));
    for (const SeaGlsl::ShaderFile &file : files)
    {
        if (write && !file.text.empty())
            std::ofstream(file.path, std::ios::binary) << file.text;
        const bool same = !file.text.empty() && readFile(file.path) == file.text;
        char what[160];
        std::snprintf(what, sizeof(what),
                      "%s is what OpenGL's GLSL makes (else: SeaParityCheck --write-shaders)",
                      file.path);
        expect(same, what);
    }
    // every full screen pass under the water draws with seaQuad.vert: its
    // made-over vertex shader must be that file, or it needs its own
    const std::string quad = readFile("src/Render/shaders/seaQuad.vert");
    bool shared = !quad.empty();
    for (SeaGlsl::Program program :
         {SeaGlsl::Program::ShaftMap, SeaGlsl::Program::Shafts, SeaGlsl::Program::ShaftBlur,
          SeaGlsl::Program::Underwater, SeaGlsl::Program::Bright, SeaGlsl::Program::Blur,
          SeaGlsl::Program::Murk, SeaGlsl::Program::Rays, SeaGlsl::Program::Ssao,
          SeaGlsl::Program::AoApply, SeaGlsl::Program::Wet, SeaGlsl::Program::Materials})
        shared = shared && SeaGlsl::port(program).vertex == quad;
    expect(shared, "every full screen pass after the scene draws with seaQuad.vert");
}

// OpenGL's own GLSL 1.20 for each program, as PostEffects compiles it, and
// for the sun's light, as AdvancedLighting does,
// through glslangValidator when there is one: a strict compiler, as AMD's
// is (an int clamp(), which 1.20 does not have, passed NVIDIA's and Mesa's
// and stopped every effect on the 860M). Without glslangValidator: skipped.
void checkOpenGlGlsl()
{
#ifdef _WIN32
    const char *const quiet = " >nul 2>&1";
#else
    const char *const quiet = " >/dev/null 2>&1";
#endif
    if (std::system((std::string("glslangValidator --version") + quiet).c_str()) != 0)
    {
        std::printf("skipped: OpenGL's GLSL 1.20 checked (no glslangValidator)\n");
        return;
    }
    std::error_code ignored;
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path(ignored) / "SeaParityCheck-glsl";
    std::filesystem::create_directories(folder, ignored);
    const auto compiles = [&](const std::string &name, const std::string &text) {
        const std::filesystem::path file = folder / name;
        std::ofstream(file, std::ios::binary) << text;
        const std::string command = "glslangValidator \"" + file.string() + "\"";
        if (std::system((command + quiet).c_str()) == 0)
            return true;
        std::printf("%s:\n", file.string().c_str());
        std::fflush(stdout);
        (void)std::system(command.c_str()); // its errors
        return false;
    };
    for (int i = 0; i <= static_cast<int>(SeaGlsl::Program::Materials); ++i)
    {
        const SeaGlsl::Port port = SeaGlsl::port(static_cast<SeaGlsl::Program>(i));
        const std::string name = "program" + std::to_string(i);
        // (glslang asks for this extension for texture3DLod() in a vertex
        // shader, which GLSL 1.20 has there without it: only for the check,
        // after the #version line)
        std::string vertex = port.openGlVertex;
        vertex.insert(vertex.find('\n') + 1, "#extension GL_ARB_shader_texture_lod : enable\n");
        const bool vertexOk = compiles(name + ".vert", vertex);
        const bool fragmentOk = compiles(name + ".frag", port.openGlFragment);
        expect(vertexOk && fragmentOk, ("OpenGL's GLSL 1.20 for program " + std::to_string(i) +
                                        " compiles with glslangValidator")
                                           .c_str());
    }
    expect(compiles("sun.frag", SunGlsl::openGlFragment(false)) &&
               compiles("sunCutout.frag", SunGlsl::openGlFragment(true)),
           "OpenGL's GLSL 1.20 for the sun's light compiles with glslangValidator");
    std::filesystem::remove_all(folder, ignored);
}

// The numbers in kDetailWave and kDetailPhase (UnderwaterOptics.h) are the
// twenty waves its rules give, worked out again here in float, as the
// shaders worked them out before they were written down. No card needed.
void checkDetailWaves()
{
    const std::string glsl = kOceanWavesGlsl;
    std::vector<float> table;
    for (const char *name : {"kDetailWave[20] = vec4[20](", "kDetailPhase[20] = vec4[20]("})
    {
        size_t at = glsl.find(name);
        const size_t end = at == std::string::npos ? at : glsl.find(");", at);
        if (end == std::string::npos)
            break;
        at += std::strlen(name);
        while ((at = glsl.find("vec4(", at)) < end)
        {
            at += 5;
            for (int k = 0; k < 4 && at < end; ++k)
            {
                const char *from = glsl.c_str() + at;
                char *next = nullptr;
                table.push_back(std::strtof(from, &next));
                if (next == from)
                    at = end; // not a number: the count below fails
                else
                    at = static_cast<size_t>(next - glsl.c_str()) + 1; // past the , or )
            }
        }
    }
    if (table.size() != 160)
    {
        expect(false, "UnderwaterOptics.h has the twenty detail waves' numbers");
        return;
    }
    auto number = [](int i, int k) {
        static const float step[] = {0.4142136f, 0.7320508f, 0.2360680f, 0.6457513f, 0.3166248f};
        const float x = static_cast<float>(i) * step[k - 1] + static_cast<float>(k) * 0.6180340f;
        return x - std::floor(x);
    };
    float freq = 0.72f;
    float slope = 0.13f;
    float worst = 0.0f;
    for (int i = 0; i < 20; ++i)
    {
        const float fi = static_cast<float>(i);
        const float golden = fi * 0.6180339f + 0.13f;
        const float side = (golden - std::floor(golden)) * 0.8f + number(i, 1) * 0.2f;
        const float angle = 0.4f + (1.1f + fi / 19.0f) * (side * 2.0f - 1.0f) * 1.2f;
        const float way = (247352 >> i) & 1 ? -1.0f : 1.0f;
        const float wave[8] = {std::cos(angle),
                               std::sin(angle),
                               freq,
                               (std::sqrt(9.8f * freq) * 0.58f + 0.30f * freq) * way,
                               number(i, 2) * 6.2831853f,
                               number(i, 3) * 6.28f,
                               number(i, 4) * 6.28f,
                               slope};
        for (int k = 0; k < 8; ++k)
        {
            const float written = table[k < 4 ? i * 4 + k : 80 + i * 4 + k - 4];
            worst = (std::max)(worst,
                               std::fabs(written - wave[k]) / (std::max)(std::fabs(wave[k]), 1.0f));
        }
        freq *= 1.2f * (1.0f + 0.12f * (number(i, 5) - 0.5f));
        slope *= 0.89f;
    }
    std::printf("the detail waves' numbers: off by at most %.2g\n", worst);
    expect(worst < 1e-5f, "UnderwaterOptics.h's detail waves are the ones its rules give");
}
// The uniform blocks SeaGlsl::port() lays out, against std140 worked out
// again here, one member after another: a scalar on 4 bytes, vec2 on 8,
// vec3 and vec4 on 16 (a float may follow a vec3 in its last 4 bytes), a
// mat4 as four vec4, an array's elements each on 16. No card needed.
void checkLayout()
{
    struct Rule
    {
        const char *type;
        uint32_t align, size;
    };
    const Rule rules[] = {{"float", 4, 4},  {"int", 4, 4},    {"bool", 4, 4},  {"vec2", 8, 8},
                          {"vec3", 16, 12}, {"vec4", 16, 16}, {"mat4", 16, 64}};
    const SeaGlsl::Program programs[] = {
        SeaGlsl::Program::Sky,        SeaGlsl::Program::Water,     SeaGlsl::Program::Tonemap,
        SeaGlsl::Program::ShaftMap,   SeaGlsl::Program::Shafts,    SeaGlsl::Program::ShaftBlur,
        SeaGlsl::Program::Underwater, SeaGlsl::Program::Particles, SeaGlsl::Program::Bright,
        SeaGlsl::Program::Blur,       SeaGlsl::Program::Murk,      SeaGlsl::Program::Rays,
        SeaGlsl::Program::Ssao,       SeaGlsl::Program::AoApply,   SeaGlsl::Program::Wet,
        SeaGlsl::Program::Materials};
    // the blocks' sizes as the shaders have them
    const uint32_t sizes[] = {176, 832, 48, 32, 336, 80, 144, 176,
                              16,  16,  96, 16, 144, 16, 368, 304};
    static_assert(sizeof(sizes) / sizeof(sizes[0]) == sizeof(programs) / sizeof(programs[0]),
                  "a size for each program");
    bool vec3ThenFloat = false, array = false;
    for (size_t p = 0; p < sizeof(programs) / sizeof(programs[0]); ++p)
    {
        const SeaGlsl::Port port = SeaGlsl::port(programs[p]);
        std::string wrong = port.error;
        uint32_t at = 0;
        std::string last;
        for (const SeaGlsl::Member &m : port.block)
        {
            const Rule *rule = nullptr;
            for (const Rule &r : rules)
                if (m.type == r.type)
                    rule = &r;
            if (!rule || m.count < 1)
            {
                wrong = m.name + ": no std140 rule for " + m.type;
                break;
            }
            uint32_t align = rule->align, size = rule->size;
            if (m.count > 1)
            {
                align = 16;
                size = (size + 15u) / 16u * 16u * static_cast<uint32_t>(m.count);
                array = true;
            }
            at = (at + align - 1u) / align * align;
            if (m.offset != at)
            {
                wrong = m.name + " at " + std::to_string(m.offset) + ", std140 has " +
                        std::to_string(at);
                break;
            }
            vec3ThenFloat = vec3ThenFloat || (last == "vec3" && m.type == "float");
            last = m.count > 1 ? std::string() : m.type;
            at += size;
        }
        if (wrong.empty() && port.blockSize != sizes[p])
            wrong = "the block is " + std::to_string(port.blockSize) + " bytes, not " +
                    std::to_string(sizes[p]);
        if (!wrong.empty())
            std::printf("program %d: %s\n", static_cast<int>(p), wrong.c_str());
        expect(wrong.empty(), "SeaGlsl::port() lays the uniforms out as std140 does");
    }
    expect(vec3ThenFloat && array,
           "... with a float after a vec3 and an array among them (so both rules were tried)");
}
// OpenGL's sea life (OceanWorld::lifeVertices), against each box worked out
// again here: 24 corners a box, each face's four the box's corners on that
// side (its matrix applied), drawn anticlockwise seen from outside, its
// normal length 1, flat on the face and facing out; the box's colour and
// glow on every corner; and the highest corner returned.
void checkLifeVertices(const std::vector<OceanWorld::Box> &boxes)
{
    std::vector<OceanWorld::LifeVertex> vertices;
    const float top = OceanWorld::lifeVertices(boxes, vertices);
    bool ok = !boxes.empty() && vertices.size() == boxes.size() * 24;
    float highest = -1e30f;
    const int axisOf[6] = {2, 2, 1, 1, 0, 0}; // +z, -z, +y, -y, +x, -x
    for (size_t b = 0; ok && b < boxes.size(); ++b)
    {
        const OceanWorld::Box &box = boxes[b];
        float corner[8][3], centre[3] = {0.0f, 0.0f, 0.0f};
        for (int c = 0; c < 8; ++c)
        {
            const float p[3] = {(c & 1) ? box.hi[0] : box.lo[0], (c & 2) ? box.hi[1] : box.lo[1],
                                (c & 4) ? box.hi[2] : box.lo[2]};
            for (int k = 0; k < 3; ++k)
            {
                corner[c][k] = box.model[k] * p[0] + box.model[4 + k] * p[1] +
                               box.model[8 + k] * p[2] + box.model[12 + k];
                centre[k] += corner[c][k] / 8.0f;
            }
            highest = (std::max)(highest, corner[c][1]);
        }
        for (int f = 0; ok && f < 6; ++f)
        {
            const OceanWorld::LifeVertex *v = &vertices[b * 24 + static_cast<size_t>(f) * 4];
            const int side = f % 2 == 0 ? 1 : 0; // + faces take hi
            int used = 0;
            float faceCentre[3] = {0.0f, 0.0f, 0.0f};
            for (int i = 0; i < 4 && ok; ++i)
            {
                int found = -1;
                for (int c = 0; c < 8; ++c)
                {
                    float apart = 0.0f;
                    for (int k = 0; k < 3; ++k)
                        apart = (std::max)(apart, std::fabs(corner[c][k] - v[i].pos[k]));
                    if (apart < 1e-3f)
                        found = c;
                }
                ok = found >= 0 && ((found >> axisOf[f]) & 1) == side && !(used & (1 << found));
                if (!ok)
                    break;
                used |= 1 << found;
                for (int k = 0; k < 3; ++k)
                    faceCentre[k] += v[i].pos[k] / 4.0f;
                ok = v[i].colour[0] == box.colour[0] && v[i].colour[1] == box.colour[1] &&
                     v[i].colour[2] == box.colour[2] && v[i].colour[3] == 255 &&
                     v[i].glow == box.glow;
            }
            if (!ok)
                break;
            const float *n = v[0].normal;
            float e1[3], e2[3], e3[3];
            for (int k = 0; k < 3; ++k)
            {
                e1[k] = v[1].pos[k] - v[0].pos[k];
                e2[k] = v[2].pos[k] - v[1].pos[k];
                e3[k] = v[3].pos[k] - v[0].pos[k];
            }
            const float turn[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                   e1[0] * e2[1] - e1[1] * e2[0]};
            auto dot = [](const float *a, const float *c) {
                return a[0] * c[0] + a[1] * c[1] + a[2] * c[2];
            };
            const float out[3] = {faceCentre[0] - centre[0], faceCentre[1] - centre[1],
                                  faceCentre[2] - centre[2]};
            const float l1 = std::sqrt(dot(e1, e1)), l3 = std::sqrt(dot(e3, e3));
            ok = std::fabs(dot(n, n) - 1.0f) < 1e-4f && std::fabs(dot(n, e1)) <= 1e-3f * l1 &&
                 std::fabs(dot(n, e3)) <= 1e-3f * l3 && dot(n, out) > 0.0f && dot(n, turn) > 0.0f;
            for (int i = 1; i < 4; ++i)
                ok = ok && std::memcmp(v[i].normal, n, sizeof(v[i].normal)) == 0;
        }
    }
    // The same products summed in another order may differ in the last bit.
    expect(ok && std::fabs(top - highest) <= 1e-5f * (1.0f + std::fabs(highest)),
           "OceanWorld::lifeVertices(): each box's corners in the world, faces facing out "
           "anticlockwise with unit normals, its colour and glow, and the highest corner");
}

// Step 8c, without a card: MatrixMath's scale() is glScalef's matrix; the
// sea life is boxes with a corner below the other, moving with the time;
// every picture the sea floor draws with is a square one; an instance
// carries a box as it is.
void checkSeaData()
{
    float m[16], expected[16];
    identity(m);
    rotate(m, 30.0f, 0.0f, 1.0f, 0.0f);
    float s[16];
    identity(s);
    s[0] = 2.0f;
    s[5] = 0.5f;
    s[10] = 3.0f;
    multiply(m, s, expected);
    scale(m, 2.0f, 0.5f, 3.0f);
    bool same = true;
    for (int i = 0; i < 16; ++i)
        same = same && std::fabs(m[i] - expected[i]) < 1e-6f;
    expect(same, "scale() multiplies on the right, as glScalef");

    std::vector<OceanWorld::Box> now, later;
    OceanWorld::seaLife(kSeconds, now);
    OceanWorld::seaLife(kSeconds + 1.0f, later);
    bool boxes = now.size() > 1000 && now.size() == later.size(), glows = false, moved = false;
    for (size_t i = 0; boxes && i < now.size(); ++i)
    {
        for (int k = 0; k < 3; ++k)
            boxes = boxes && now[i].lo[k] < now[i].hi[k];
        glows = glows || now[i].glow > 0.0f;
        moved = moved || std::fabs(now[i].model[12] - later[i].model[12]) > 0.01f;
    }
    bool plain = true;
    for (const OceanWorld::Box &box : now)
        plain = plain && box.picture < 0;
    expect(boxes && glows && moved && plain,
           ("seaLife(): " + std::to_string(now.size()) +
            " boxes, each lo < hi, some glowing (the glow squid), moving with the time, none "
            "wearing a picture without a pack")
               .c_str());

    // With every picture a pack can give (a stand-in: seaLife() only asks
    // whether each is there): each worn, the boxes of one picture together,
    // fins a hair thick (no depth in the game: Life::box gives them a tenth
    // of a game pixel, so their two faces never fight over the depth),
    // every face's place inside its picture.
    std::vector<SeaCreatures::Picture> standIns = OceanWorld::lifePictures(nullptr);
    for (SeaCreatures::Picture &picture : standIns)
    {
        picture.width = picture.height = 32;
        picture.rgba.assign(32 * 32 * 4, 255);
    }
    std::vector<OceanWorld::Box> dressed;
    OceanWorld::seaLife(kSeconds, dressed, &standIns);
    // OpenGL's vertices of the dressed boxes: each corner where
    // OceanWorld::boxCorner() puts it, in the world and in its picture (the
    // place Vulkan's shader works out from the same net).
    std::vector<OceanWorld::LifeVertex> dressedVertices;
    OceanWorld::lifeVertices(dressed, dressedVertices);
    bool cornersAgree = dressedVertices.size() == dressed.size() * 24;
    int dressedCount = 0;
    for (size_t b = 0; cornersAgree && b < dressed.size(); ++b)
    {
        if (dressed[b].picture < 0)
            continue;
        ++dressedCount;
        for (int c = 0; c < 24; ++c)
        {
            float position[3], uv[2];
            OceanWorld::boxCorner(dressed[b], c, position, uv);
            const OceanWorld::LifeVertex &v = dressedVertices[b * 24 + static_cast<size_t>(c)];
            for (int k = 0; k < 3; ++k)
                cornersAgree = cornersAgree && std::fabs(v.pos[k] - position[k]) <=
                                                   1e-4f * (1.0f + std::fabs(position[k]));
            // (the same sums; a compiler may fuse them differently)
            cornersAgree = cornersAgree && std::fabs(v.uv[0] - uv[0]) <= 1e-5f &&
                           std::fabs(v.uv[1] - uv[1]) <= 1e-5f;
        }
    }
    expect(cornersAgree && dressedCount > 0,
           "OceanWorld::lifeVertices(): a dressed box's corners where boxCorner() puts them, "
           "in the world and in its picture");
    std::vector<int> worn(standIns.size(), 0);
    bool ordered = true, inside = true, flat = false, stillGlow = true;
    int last = -1;
    for (const OceanWorld::Box &box : dressed)
    {
        ordered = ordered && box.picture >= last;
        last = box.picture;
        if (box.picture < 0)
            continue;
        if (static_cast<size_t>(box.picture) < worn.size())
            ++worn[static_cast<size_t>(box.picture)];
        for (int k = 0; k < 3; ++k)
        {
            inside = inside && box.lo[k] <= box.hi[k];
            flat = flat || (box.hi[k] - box.lo[k] > 0.0f && box.hi[k] - box.lo[k] < 0.11f);
        }
        // A face with no area (a fin's edge) is never seen, and its net may
        // lie outside the picture. Of a fin's two faces (one plane) one may
        // too: the game shows it from behind, the picture's edge here (the
        // pufferfish's back spines), so the other must be inside.
        bool faceInside[6], seen[6];
        for (int face = 0; face < 6; ++face)
        {
            float lo[2] = {2.0f, 2.0f}, hi[2] = {-2.0f, -2.0f};
            for (int c = face * 4; c < face * 4 + 4; ++c)
            {
                float position[3], uv[2];
                OceanWorld::boxCorner(box, c, position, uv);
                for (int k = 0; k < 2; ++k)
                {
                    lo[k] = (std::min)(lo[k], uv[k]);
                    hi[k] = (std::max)(hi[k], uv[k]);
                }
            }
            seen[face] = lo[0] < hi[0] && lo[1] < hi[1];
            faceInside[face] = lo[0] >= 0.0f && hi[0] <= 1.0f && lo[1] >= 0.0f && hi[1] <= 1.0f;
        }
        for (int pair = 0; pair < 3; ++pair) // the faces across z, y and x (SeaCreatures::kCube)
        {
            const int axis = 2 - pair, a = pair * 2, b = a + 1;
            if (box.hi[axis] - box.lo[axis] < 0.11f)
                inside = inside && (!seen[a] || faceInside[a] || faceInside[b]);
            else
                inside = inside && (!seen[a] || faceInside[a]) && (!seen[b] || faceInside[b]);
        }
    }
    // the glow squid glow, in their picture as in their plain colours
    size_t glowNow = 0, glowDressed = 0;
    for (const OceanWorld::Box &box : now)
        glowNow += box.glow > 0.0f ? 1 : 0;
    for (const OceanWorld::Box &box : dressed)
        glowDressed += box.picture >= 0 && box.glow > 0.0f ? 1 : 0;
    stillGlow = glowNow > 0 && glowNow == glowDressed;
    const bool everyOne = std::count(worn.begin(), worn.end(), 0) == 0;
    expect(everyOne && ordered && inside && flat && stillGlow,
           ("seaLife() with a pack's pictures: " + std::to_string(dressed.size()) +
            " boxes, every picture worn, each picture's boxes together, fins a hair thick, every "
            "face inside its picture, the glow squid glowing as they did")
               .c_str());
    const OceanWorld::Box *net = nullptr;
    for (const OceanWorld::Box &box : dressed)
        if (box.picture >= 0)
            net = &box;
    if (net)
    {
        const VulkanSeaLife::Instance i = VulkanSeaLife::instance(*net);
        expect(std::memcmp(i.model, net->model, sizeof(i.model)) == 0 && i.lo[3] == net->glow &&
                   i.colour[3] == 255 && i.colour[0] == net->colour[0] &&
                   std::memcmp(i.netU, net->netU, sizeof(i.netU)) == 0 &&
                   std::memcmp(i.netV, net->netV, sizeof(i.netV)) == 0,
               "VulkanSeaLife::instance() carries the box's matrix, glow, colour and net");
    }
    checkLifeVertices(now);

    OceanWorld ocean;
    const std::vector<OceanWorld::Picture> pictures = ocean.pictures();
    bool square = !pictures.empty(), used = false;
    for (const OceanWorld::Picture &picture : pictures)
    {
        const int size = PixelArt::sizeOf(picture.pixels);
        square =
            square && size > 0 && picture.pixels.size() == static_cast<size_t>(size) * size * 4;
        used = used || picture.used;
    }
    expect(square && used, "OceanWorld::pictures(): every one square RGBA, some drawn with");

    // The nearest water seen (the bottom edge of the picture, `half` degrees
    // under the way the camera looks; straight down: under it) lies on the
    // waves' grid, not on the flat skirts round it, from 2 to 100 units up
    // (from higher the grid goes where the camera looks instead).
    bool nearOnGrid = true, smooth = true;
    const float radian = 3.14159265f / 180.0f;
    auto gridAhead = [](float height, float down) {
        float invView[16] = {};
        invView[0] = invView[15] = 1.0f;
        invView[9] = std::sin(down); // (looking along -z, this far down)
        invView[10] = std::cos(down);
        invView[13] = height - 1.0f; // (the sea at -1, as TrainView's)
        float x = 0.0f, z = 0.0f;
        SeaPlan::gridCentre(invView, -1.0f, false, x, z);
        return -z;
    };
    for (float height : {2.0f, 10.0f, 40.0f, 70.0f, 100.0f})
    {
        for (int degrees = -20; degrees <= 85; ++degrees)
        {
            const float down = static_cast<float>(degrees) * radian;
            const float ahead = gridAhead(height, down);
            for (float half : {30.0f, 45.0f})
            {
                const float edge = down + half * radian;
                if (edge <= 0.05f)
                    continue; // (no water in the picture, or only the far sea)
                const float nearest = edge < 1.5f ? height / std::tan(edge) : 0.0f;
                if (nearest < SeaPlan::gridReach())
                    nearOnGrid =
                        nearOnGrid && std::fabs(ahead - nearest) < 0.95f * SeaPlan::gridReach();
            }
        }
        // The grid stays put as the camera turns a little up or down past the
        // level (from 0.01 down it used to jump from 120 to 288 ahead; at 0.012
        // the camera still looks at water further off than the grid goes).
        const float level = gridAhead(height, 0.0f);
        for (float down : {-0.3f, -0.012f, -0.005f, 0.005f, 0.012f})
            smooth = smooth && std::fabs(gridAhead(height, down) - level) < 1.0f;
    }
    // (nor does it fall back under the camera just over the water)
    smooth = smooth && gridAhead(0.001f, 0.0f) >= 0.5f * SeaPlan::gridReach();
    expect(nearOnGrid, "SeaPlan::gridCentre(): the nearest water seen is on the waves' grid");
    expect(smooth, "... which does not jump as the camera turns past the level or nears the water");

    // Step 8d, without a card: the shaft map sits on whole texels, round
    // the camera when the sun is straight up and moved towards the sun when
    // it is low; the seeds are 0..1, the bubbles kBubblesPerSource a source
    // at the source; the bubbles brighter than the specks; the point scale
    // is the projection's [5] times half the height.
    const float texel = SeaPlan::kShaftMapSize / static_cast<float>(SeaPlan::kShaftTexels);
    const float up[3] = {0.0f, 1.0f, 0.0f}, low[3] = {1.0f, 0.3f, 0.0f};
    const float eye[3] = {189.5f, -6.0f, 510.3f};
    const SeaPlan::ShaftMap above = SeaPlan::shaftMap(up, eye, 0.0f);
    const SeaPlan::ShaftMap slanted = SeaPlan::shaftMap(low, eye, 0.0f);
    bool whole = true;
    for (float c : {above.centre[0], above.centre[1], slanted.centre[0], slanted.centre[1]})
        whole = whole && std::fabs(c / texel - std::round(c / texel)) < 1e-3f;
    expect(whole && std::fabs(above.centre[0] - eye[0]) <= texel &&
               std::fabs(above.centre[1] - eye[2]) <= texel && slanted.centre[0] > eye[0] + 10.0f &&
               std::fabs(slanted.centre[1] - eye[2]) <= texel,
           "SeaPlan::shaftMap(): on whole texels, over the camera with the sun overhead, "
           "towards a low sun");
    const std::vector<float> specks = SeaPlan::specks();
    bool unit = specks.size() == 3u * SeaPlan::kSpecks;
    for (float v : specks)
        unit = unit && v >= 0.0f && v < 1.0f;
    const std::vector<float> sources = {1.0f, -20.0f, 2.0f, 30.0f, -12.0f, -4.0f};
    const std::vector<float> bubbles = SeaPlan::bubbles(sources);
    bool atSource = bubbles.size() == 2u * SeaPlan::kBubblesPerSource * 4u;
    for (size_t i = 0; atSource && i < bubbles.size(); i += 4)
    {
        // (each source's first bubble, then each one's second: a share of
        // them from the front, as Particles draws, rises from every source)
        const size_t at = i / 4 % (sources.size() / 3) * 3;
        atSource = bubbles[i] == sources[at] && bubbles[i + 1] == sources[at + 1] &&
                   bubbles[i + 2] == sources[at + 2] && bubbles[i + 3] >= 0.0f &&
                   bubbles[i + 3] < 1.0f;
    }
    expect(unit && atSource,
           "SeaPlan::specks() and bubbles(): seeds 0..1, the bubbles at their sources");
    float speckColour[3], bubbleColour[3], nightSpecks[3], nightBubbles[3];
    SeaPlan::particleColours(1.0f, speckColour, bubbleColour);
    SeaPlan::particleColours(0.0f, nightSpecks, nightBubbles);
    bool colours = true;
    for (int k = 0; k < 3; ++k)
        colours = colours && bubbleColour[k] > speckColour[k] && nightSpecks[k] < speckColour[k] &&
                  nightBubbles[k] < bubbleColour[k];
    float projection[16];
    perspective(60.0f, 4.0f / 3.0f, 0.5f, 2000.0f, projection);
    expect(colours &&
               std::fabs(SeaPlan::pointScale(projection, 480) - projection[5] * 240.0f) < 1e-4f,
           "SeaPlan::particleColours() brighter by day, the bubbles than the specks; "
           "pointScale()");
    // round sunset the picture darker and its colours deeper than at noon;
    // under the water as before; not darker once the sun's square is down
    // (the twilight) or under rain clouds, nor deeper in the rain; darker
    // still looking into the low sun than away from it
    SkyState noon, sunset, twilight, night, rain, lowSun;
    noon.day = sunset.day = rain.day = lowSun.day = 1.0f;
    sunset.dusk = twilight.dusk = rain.dusk = lowSun.dusk = 1.0f;
    twilight.sunDir[1] = night.sunDir[1] = -0.05f;
    rain.overcast = 1.0f;
    lowSun.sunDir[0] = 0.0f;
    lowSun.sunDir[1] = 0.05f;
    lowSun.sunDir[2] = -0.9987f;
    // the identity view looks along -z, at the low sun; the other turned
    // half round, away from it
    const float into[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float away[16] = {-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1};
    const auto ex = [&](const SkyState &sky, bool under) {
        return SeaPlan::exposure(sky, under, into);
    };
    expect(ex(sunset, false) < ex(noon, false) &&
               SeaPlan::vibrance(sunset, false) > SeaPlan::vibrance(noon, false) &&
               SeaPlan::vibrance(noon, false) == 1.0f && ex(sunset, true) == ex(noon, true) &&
               SeaPlan::vibrance(sunset, true) == SeaPlan::vibrance(noon, true) &&
               ex(twilight, false) == ex(night, false) && ex(rain, false) == ex(noon, false) &&
               SeaPlan::vibrance(rain, false) == 1.0f &&
               ex(lowSun, false) < 0.8f * SeaPlan::exposure(lowSun, false, away) &&
               SeaPlan::exposure(lowSun, false, away) < ex(noon, false) &&
               ex(lowSun, true) == SeaPlan::exposure(lowSun, true, away),
           "SeaPlan::exposure() and vibrance(): darker and deeper round sunset, the same "
           "under the water, after the sun is down and in the rain; darker looking into "
           "the low sun");
}

// A made-up texture pack for the sea life, in a folder of its own under the
// system's temporary folder (no picture of the game's: each is a pattern
// drawn here). The fish and the turtle in their layouts' sizes, the cod
// twice as large (a pack may make them so): squares of two shades of a
// colour of the kind's, every fifth column of them see-through on every
// third row (the cut-out the shaders do); the tropical patterns are white
// bands, tinted by each school. And one block the sea floor does not use
// (snow), so that it opens as a pack and the sea floor stays as it is.
namespace fs = std::filesystem;
fs::path makePack(std::string &error)
{
    const fs::path folder = fs::temp_directory_path() / "rollercoasters-seaparity-pack";
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    const fs::path textures = folder / "assets" / "minecraft" / "textures";
    fs::create_directories(textures / "entity" / "fish", ignored);
    fs::create_directories(textures / "entity" / "turtle", ignored);
    fs::create_directories(textures / "entity" / "squid", ignored);
    fs::create_directories(textures / "entity" / "dolphin", ignored);
    fs::create_directories(textures / "block", ignored);
    std::ofstream(folder / "pack.mcmeta") << "{\"pack\": {\"pack_format\": 15, "
                                             "\"description\": \"SeaParityCheck\"}}\n";
    bool ok = true;
    auto write = [&](const fs::path &file, int width, int height, int scale,
                     const unsigned char colour[3], bool pattern) {
        std::vector<unsigned char> rgba(static_cast<size_t>(width) * height * 4);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const int gx = x / scale, gy = y / scale;
                unsigned char *p = &rgba[(static_cast<size_t>(y) * width + x) * 4];
                if (pattern)
                {
                    p[0] = p[1] = p[2] = 255;
                    p[3] = gy % 4 < 2 ? 255 : 0;
                    continue;
                }
                const bool dark = (gx + gy) % 2 == 1;
                for (int k = 0; k < 3; ++k)
                    p[k] = static_cast<unsigned char>(dark ? colour[k] * 3 / 5 : colour[k]);
                p[3] = gx % 5 == 4 && gy % 3 == 0 ? 0 : 255;
            }
        ok = ok && AppControl::writePng(file.u8string(), rgba, width, height, error, 4);
    };
    const unsigned char colours[SeaCreatures::KIND_COUNT][3] = {
        {150, 140, 120}, {200, 70, 60}, {230, 200, 40}, {240, 240, 240}, {220, 220, 220},
        {70, 160, 80},   {40, 64, 96},  {30, 120, 128}, {110, 124, 142}};
    for (int kind = 0; kind < SeaCreatures::KIND_COUNT; ++kind)
    {
        const int scale = kind == SeaCreatures::COD ? 2 : 1;
        // the first of the names it is looked for under
        std::string name = SeaCreatures::packName(kind);
        name = name.substr(0, name.find('|'));
        write(textures / "entity" / (name + ".png"), SeaCreatures::layoutWidth(kind) * scale,
              SeaCreatures::layoutHeight(kind) * scale, scale, colours[kind], false);
    }
    for (int kind : {SeaCreatures::TROPICAL_A, SeaCreatures::TROPICAL_B})
        for (int pattern = 1; pattern <= 6; ++pattern)
            write(textures / "entity" / (SeaCreatures::patternName(kind, pattern) + ".png"), 32, 32,
                  1, colours[kind], true);
    const unsigned char snow[3] = {250, 250, 250};
    write(textures / "block" / "snow.png", 16, 16, 1, snow, false);
    return ok ? folder : fs::path();
}
} // namespace

int main(int argc, char **argv)
{
    bool require = false, requireValidation = false, writeShaders = false;
    std::string save;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--write-shaders") == 0)
            writeShaders = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
    }
    auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require || failures > 0 ? 1 : 0;
    };

    checkShaders(writeShaders);
    checkOpenGlGlsl();
    checkDetailWaves();
    checkLayout();
    checkSeaData();

    const CTrack track = loopTrack();
    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");
    std::vector<LandWorld::PackedChunk> chunks;
    {
        LandWorld world;
        while (!world.takePacked(true, 1.0f, chunks))
        {
        }
    }
    chunks.push_back(pond());
    chunks.push_back(tank());
    chunks.push_back(hungWater());
    // The sea floor: built (or read from its save) once here, for Vulkan;
    // OpenGL's OceanWorld then reads it from the save.
    std::vector<BlockMesh::PackedChunk> seaChunks;
    std::vector<VulkanTerrain::Picture> seaPictures;
    {
        OceanWorld ocean;
        while (!ocean.takePacked(seaChunks))
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        for (OceanWorld::Picture &picture : ocean.pictures())
            seaPictures.push_back({std::move(picture.pixels), picture.repeat});
    }

    // The made-up pack (makePack()): it opens, and each creature's picture is
    // read from it, the tropical fish tinted for each school.
    std::string error;
    const fs::path packFolder = makePack(error);
    auto pack = std::make_shared<TexturePack::Pack>();
    const bool packOpened = !packFolder.empty() && pack->open(packFolder.u8string());
    const std::vector<SeaCreatures::Picture> lifePictures = OceanWorld::lifePictures(pack.get());
    bool read = packOpened && !lifePictures.empty();
    for (const SeaCreatures::Picture &picture : lifePictures)
        read = read && picture.width > 0 &&
               picture.rgba.size() == static_cast<size_t>(picture.width) * picture.height * 4;
    if (!error.empty())
        std::printf("pack: %s\n", error.c_str());
    expect(read, "a made-up texture pack's sea life pictures are read, one for each creature");

    std::vector<unsigned char> opengl[kShots], vk[kShots], glLow, vkLow, glDetails[kDetails],
        vkDetails[kDetails];
    std::vector<float> glGrid;
    error.clear();
    std::string glRenderer;
    const bool glDrew =
        drawOpenGL(track, chunks, pack, opengl, glLow, glDetails, glGrid, glRenderer, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    VulkanRun run;
    error.clear();
    const bool vkDrew = drawVulkan(track, chunks, seaChunks, seaPictures, lifePictures, vk, vkLow,
                                   vkDetails, run, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the sea, the island and the ride");
    expect(vkDrew, "Vulkan drew them");
    std::printf("Vulkan on %s, %s, validation %s; %d draws into the sea's two pictures, %d quads "
                "of sea\n",
                run.info.gpu.c_str(), run.info.format.c_str(),
                run.info.validation ? "on" : "not installed", run.sceneDraws, run.seaQuads);
    if (requireValidation)
        expect(run.info.validation, "the validation layer was on");
    if (run.info.validation)
        expect(run.info.validationErrors == 0, "the validation layer found no errors");
    if (vkDrew)
    {
        expect(run.sceneDraws > 0 && run.seaQuads > 0, "the scene and the sea were drawn");
        std::printf("the water on land: %d draws\n", run.landWaterDraws);
        expect(run.landWaterDraws > 0, "the pond was drawn as the sea is");
        int copies = 0, skipped = 0;
        bool copiedWhenDrawn = true;
        for (int shot = 0; shot < kShots; ++shot)
        {
            copiedWhenDrawn =
                copiedWhenDrawn && run.landWaterCopied[shot] == (run.landWaterIn[shot] > 0);
            (run.landWaterCopied[shot] ? copies : skipped) += 1;
        }
        std::printf("the picture copied for the water on land in %d shots, not in %d\n", copies,
                    skipped);
        expect(copiedWhenDrawn && copies > 0 && skipped > 0,
               "the picture is copied for the water on land only when some is in view");
        if (!run.lifeError.empty())
            std::printf("sea life: %s\n", run.lifeError.c_str());
        // the texture pack's shot: a draw for each picture worn and one
        // for the plain boxes
        std::vector<OceanWorld::Box> dressed;
        OceanWorld::seaLife(kSeconds, dressed, &lifePictures);
        std::vector<int> pictures;
        for (const OceanWorld::Box &box : dressed)
            if (pictures.empty() || pictures.back() != box.picture)
                pictures.push_back(box.picture);
        expect(run.packBoxes == static_cast<int>(dressed.size()) &&
                   run.lifeDraws == static_cast<int>(pictures.size()) && run.lifeError.empty(),
               ("the sea life's boxes were drawn, one draw for each picture (" +
                std::to_string(run.packBoxes) + " boxes, " + std::to_string(run.lifeDraws) +
                " draws)")
                   .c_str());
        // the shot under the water: the shaft map twice, the
        // shafts, the blur twice and the fog; every speck and some bubbles
        std::printf("under the water: %d passes, %d specks and bubbles\n", run.underwaterPasses,
                    run.particles);
        expect(run.underwaterPasses == 6 && run.particles > SeaPlan::kSpecks,
               "under the water, the six passes and the specks and bubbles were drawn");
        // step 9a: the bloom in every shot (its bright part and three blurs
        // of two passes); the god rays where the sun is in the picture (17:00
        // looks towards it), never under the water; the night glow only at
        // night above the sea (its copy and two blurs)
        bool bloom = true;
        for (int shot = 0; shot < kShots; ++shot)
            bloom = bloom && run.bloomPasses[shot] == 1 + 2 * SeaPlan::kBloomBlurs;
        expect(bloom, "the bloom's seven passes were drawn in every shot");
        expect(run.godRays[1] && !run.godRays[5], "the god rays: towards the sun, not under water");
        expect(run.godRays[kHighShot] && !run.godRays[kHighShot + 1],
               "the god rays in the picture from high up towards the sun, not away from it");
        expect(run.bloomOffPasses == 0 && run.bloomOffRays,
               "with Bloom off, no bloom passes, but the god rays still");
        expect(run.raysOffPasses == 0 && !run.raysOffRays, "with God Rays off as well, neither");
        std::printf("the night glow: %d passes at 22:00, %d at 9:00\n", run.murkPasses[7],
                    run.murkPasses[0]);
        expect(run.murkPasses[7] == 1 + 2 * SeaPlan::kMurkBlurs && run.murkPasses[0] == 0,
               "the night glow was made at night only");
        // step 9b: the SSAO in every shot (its picture, the blur across and
        // down, the multiply); the wet ground in the pond's shot only (the
        // rain's, the camera above the water); with Water off no sea
        bool ssao = true, wetElsewhere = false;
        for (int shot = 0; shot < kShots; ++shot)
        {
            ssao = ssao && run.aoPasses[shot] == 4;
            wetElsewhere = wetElsewhere || (shot != 6 && run.wetDrawn[shot]);
        }
        expect(ssao, "the SSAO's four passes were drawn in every shot");
        expect(run.wetDrawn[6] && !wetElsewhere, "the wet ground was drawn in the rain only");
        expect(run.ssaoOffPasses == 0 && run.ssaoOffParticles > SeaPlan::kSpecks,
               "with SSAO off under the water, no SSAO passes, the specks and bubbles drawn");
        expect(run.seaQuadsIn[8] == 0 && run.seaQuadsIn[0] > 0 && run.bloomPasses[8] > 0,
               "with Water off the pictures were drawn without the sea");
        // step 9c: the rain's streaks in the rain only, all of them at
        // rain 1; the tank's glass in the scene, and in the mirror its
        // water too (with Water off no mirror)
        bool rainElsewhere = false;
        for (int shot = 0; shot < kShots; ++shot)
            rainElsewhere = rainElsewhere || (shot != 6 && run.rainDrawn[shot] != 0);
        std::printf("the rain: %d streaks; the see-through blocks: %d draws, %d with Water off\n",
                    run.rainDrawn[6], run.seeThroughDraws[0], run.seeThroughDraws[8]);
        expect(run.rainDrawn[6] == SeaPlan::rainStreaks(1.0f) && !rainElsewhere,
               "the rain's streaks were drawn in the rain only");
        expect(run.seeThroughDraws[8] > 0 && run.seeThroughDraws[0] > run.seeThroughDraws[8],
               "the glass was drawn, and in the reflection the water on land too");
        // step 10d: the materials' reflections traced in every shot but
        // the one under the water and the Top camera's (step 10f: OpenGL
        // traces none straight down); none with Reflections Sky, which
        // looks otherwise
        bool traced = true;
        for (int shot = 0; shot < kShots; ++shot)
            traced = traced && run.materialPasses[shot] == (shot == 5 || shot == kTopShot ? 0 : 1);
        std::printf("the materials' traced reflections: %d pass(es) in the first shot, %d "
                    "under the water; with Reflections Sky %d, %d pixels changed\n",
                    run.materialPasses[0], run.materialPasses[5], run.skyPasses, run.skyChanged);
        expect(traced, "the materials' reflections were traced in every shot above the water but "
                       "the Top camera's");
        expect(run.skyPasses == 0 && run.skyChanged > 0,
               "with Reflections Sky none were traced, and the picture changed");
        // step 10n (ADR 0030): the sky after the island and the sea floor
        std::printf("the sky after the ground: %s; drawn first instead, %d pixels changed\n",
                    run.skyBehind ? "yes" : "no", run.skyFirstChanged);
        expect(run.skyBehind, "the scene's sky was drawn after the ground");
        expect(run.skyFirstChanged == 0, "... the same picture as the sky drawn first");
        // step 10l (ADR 0028, 0029): in the sea's pictures too, the solid
        // textures' blocks with no discard (the reflection cut below the
        // water by the card's clipping) and their backs culled
        std::printf("the first shot: %d of %d block draws with no cut-out (clip distance %s)\n",
                    run.solidDraws, run.blockDraws, run.clipDistance ? "on" : "off");
        expect(run.solidDraws > 0 && run.solidDraws < run.blockDraws,
               "the solid textures drew with no cut-out, the others with it");
        if (!run.uniformError.empty())
            std::printf("uniform: %s\n", run.uniformError.c_str());
        expect(run.uniformError.empty(),
               "every uniform VulkanSea writes is in its block, with the right number of values");
        if (!run.wavesError.empty())
            std::printf("waves: %s\n", run.wavesError.c_str());
        expect(run.wavesError.empty(), "the height maps and the wave equation's grid were made");
        // The wave equation: the compute shaders ran the same steps on the
        // same numbers as OpenGL's draws into frame buffers.
        const size_t cells = static_cast<size_t>(WaterWaves::kGridCells) * WaterWaves::kGridCells;
        const bool both = glGrid.size() == cells && run.grid.size() == cells;
        expect(both, "both grids were read back");
        if (both)
        {
            double most = 0.0, apart = 0.0;
            for (size_t i = 0; i < cells; ++i)
            {
                most = (std::max)(most, std::fabs(static_cast<double>(glGrid[i])));
                apart = (std::max)(apart, std::fabs(static_cast<double>(glGrid[i] - run.grid[i])));
            }
            std::printf("wave equation: %d steps; the highest wave %.4f, the grids at most %.2g "
                        "apart\n",
                        run.steps, most, apart);
            expect(run.steps > 0 && most > 0.01, "the stones made waves");
            expect(apart <= 1e-4 + most * 1e-4,
                   "OpenGL's and Vulkan's wave equation grids hold the same heights");
        }
    }

    const int total = kWidth * kHeight;
    // On one card (or both in software) 1% of the pixels may differ; when
    // the two APIs picked cards of different makers (a laptop with two
    // cards, NVIDIA's Vulkan against radeonsi's OpenGL) their rounding
    // differs everywhere, so 2%.
    const bool twoCards = vkDrew && glDrew && cardMaker(glRenderer) != cardMaker(run.info.gpu);
    const int percent = twoCards ? 2 : 1;
    if (twoCards)
        std::printf("OpenGL drew on %s, Vulkan on %s: two cards, up to %d%% may differ\n",
                    glRenderer.c_str(), run.info.gpu.c_str(), percent);
    // ADR 0032 phase 3a: the first shot at Shadows Low, the same in both
    // (the water's shadow filtered by the fine map's texel too), not High's
    if (!save.empty() && !glLow.empty())
        savePpm(save + "-opengl-low.ppm", glLow);
    if (!save.empty() && !vkLow.empty())
        savePpm(save + "-vulkan-low.ppm", vkLow);
    if (vkDrew)
    {
        std::printf("Shadows Low: the sun's maps %dx%d and %dx%d, the sea's sets written %d "
                    "time(s) over 3 frames\n",
                    run.lowSizes[0], run.lowSizes[0], run.lowSizes[1], run.lowSizes[1],
                    run.lowSetWrites);
        expect(run.lowRemade && run.lowSizes[0] == 1024 && run.lowSizes[1] == 0,
               "Shadows Low: the sun's maps made again once, 1024 and no coarse one");
        expect(run.lowSetWrites == 1, "... and the sea's sets written again once, not each frame");
    }
    if (glDrew && vkDrew && !glLow.empty() && !vkLow.empty())
    {
        int most = 0;
        const int different = differing(glLow, vkLow, 2, most);
        const int fromHigh = differing(vk[kLowShot], vkLow, 2, most);
        std::printf("Shadows Low: OpenGL vs Vulkan: %d pixels differ by more than 2; %d differ "
                    "from High's\n",
                    different, fromHigh);
        expect(different * 100 <= total * percent,
               "Shadows Low: OpenGL and Vulkan drew the same sea and shadows");
        expect(fromHigh > 0, "Shadows Low: not High's picture");
    }
    // ADR 0032 phase 3b: Water Reflections and Underwater, the same in both
    // and not High's / Fancy's picture
    for (int d = 0; d < kDetails; ++d)
    {
        const DetailShot &detail = kDetailList[d];
        const std::string n = "detail-" + std::to_string(d);
        if (!save.empty() && !glDetails[d].empty())
            savePpm(save + "-opengl-" + n + ".ppm", glDetails[d]);
        if (!save.empty() && !vkDetails[d].empty())
            savePpm(save + "-vulkan-" + n + ".ppm", vkDetails[d]);
        if (vkDrew)
        {
            const RenderPlan::WaterReflections plan =
                RenderPlan::waterReflections(detail.reflections);
            const bool under = kShotList[detail.shot].camera == 2;
            const int wanted = SeaPlan::reflectionSize(
                RenderPlan::renderSize(kWidth, detail.renderScale), plan.divisor);
            std::printf("%s: the mirrored picture %d wide, %s; %d passes under the water\n",
                        detail.name, run.detailMirrorWidth[d],
                        run.detailMirrorDrawn[d] ? "drawn" : "not drawn",
                        run.detailUnderwaterPasses[d]);
            expect(run.detailMirrorWidth[d] == wanted &&
                       run.detailMirrorDrawn[d] == (plan.mirror && !under && detailWater(detail)),
                   (std::string(detail.name) + ": the mirrored picture as its level says").c_str());
            if (detail.renderScale != 100)
            {
                const int sceneWanted[2] = {RenderPlan::renderSize(kWidth, detail.renderScale),
                                            RenderPlan::renderSize(kHeight, detail.renderScale)};
                std::printf("%s: the scene's picture %d x %d (%d x %d wanted)\n", detail.name,
                            run.detailSceneSize[d][0], run.detailSceneSize[d][1], sceneWanted[0],
                            sceneWanted[1]);
                expect(run.detailSceneSize[d][0] == sceneWanted[0] &&
                           run.detailSceneSize[d][1] == sceneWanted[1],
                       (std::string(detail.name) + ": the scene drawn at its share").c_str());
            }
            if (detail.ssao != GraphicsSettings::LevelHigh)
            {
                std::printf("%s: %d SSAO passes\n", detail.name, run.detailAoPasses[d]);
                expect(
                    run.detailAoPasses[d] == (RenderPlan::ssao(detail.ssao).on ? 4 : 0),
                    (std::string(detail.name) + ": the SSAO's passes as its level says").c_str());
            }
            if (detail.clouds != GraphicsSettings::CloudsFancy)
            {
                std::printf("%s: %d cloud shadow maps baked\n", detail.name,
                            run.detailCloudMaps[d]);
                expect(RenderPlan::clouds(detail.clouds).drawn ? run.detailCloudMaps[d] > 0
                                                               : run.detailCloudMaps[d] == 0,
                       (std::string(detail.name) + ": the cloud shadows baked or not").c_str());
            }
            if (detail.particles != GraphicsSettings::ParticlesAll &&
                kShotList[detail.shot].rain > 0.0f)
            {
                const int wantedRain =
                    RenderPlan::particleCount(SeaPlan::rainStreaks(kShotList[detail.shot].rain),
                                              RenderPlan::particles(detail.particles));
                std::printf("%s: %d rain streaks drawn, %d wanted of %d\n", detail.name,
                            run.detailRain[d], wantedRain,
                            SeaPlan::rainStreaks(kShotList[detail.shot].rain));
                expect(run.detailRain[d] == wantedRain,
                       (std::string(detail.name) + ": its share of the rain's streaks").c_str());
            }
            else if (detail.particles != GraphicsSettings::ParticlesAll)
            {
                const RenderPlan::Particles share = RenderPlan::particles(detail.particles);
                const int wantedParticles =
                    RenderPlan::particleCount(SeaPlan::kSpecks, share) +
                    RenderPlan::particleCount(run.ssaoOffParticles - SeaPlan::kSpecks, share);
                std::printf("%s: %d specks and bubbles drawn of %d\n", detail.name,
                            run.detailParticles[d], run.ssaoOffParticles);
                expect(
                    run.detailParticles[d] == wantedParticles,
                    (std::string(detail.name) + ": its share of the specks and bubbles").c_str());
            }
            if (under)
                expect(run.detailUnderwaterPasses[d] == 6,
                       (std::string(detail.name) +
                        ": the shafts (fewer steps) and the fog under the water")
                           .c_str());
        }
        if (!glDrew || !vkDrew || glDetails[d].empty() || vkDetails[d].empty())
            continue;
        int most = 0;
        const int different = differing(glDetails[d], vkDetails[d], 2, most);
        const int fromDefault = differing(vk[detail.shot], vkDetails[d], 2, most);
        std::printf("%s: OpenGL vs Vulkan: %d pixels differ by more than 2; %d differ from the "
                    "shot at High and Fancy\n",
                    detail.name, different, fromDefault);
        // (the wet ground in the rain: twice as much, as its shot below)
        const int allowed = kShotList[detail.shot].rain > 0.0f ? 2 * percent : percent;
        expect(different * 100 <= total * allowed,
               (std::string(detail.name) + ": OpenGL and Vulkan drew the same").c_str());
        expect(fromDefault > 0, (std::string(detail.name) + ": not High's picture").c_str());
        if (kShotList[detail.shot].camera == 2 && !detail.fancy)
        {
            // Fast keeps the water's glow: the shafts carry all the light
            // scattered in it, and with none the view went dark
            const double fast = brightness(vkDetails[d]);
            const double fancy = brightness(vk[detail.shot]);
            std::printf("%s: mean brightness %.1f, Fancy %.1f\n", detail.name, fast, fancy);
            expect(fast > fancy * 0.85 && fast < fancy * 1.15,
                   (std::string(detail.name) + ": about as bright as Fancy").c_str());
        }
    }
    // phase 4: with Water off, the bottom third of the pond's shot is wet
    // grass in front of the pond: between High and Medium only the wet
    // ground's trace changes it (the pond's own reflections, traced at High
    // too, are above it), in both renderers
    if (glDrew && vkDrew && !glDetails[kWetHighDetail].empty() &&
        !glDetails[kWetMediumDetail].empty() && !vkDetails[kWetHighDetail].empty() &&
        !vkDetails[kWetMediumDetail].empty())
    {
        int most = 0;
        const int glWet = differing(bottomThird(glDetails[kWetHighDetail]),
                                    bottomThird(glDetails[kWetMediumDetail]), 2, most);
        const int vkWet = differing(bottomThird(vkDetails[kWetHighDetail]),
                                    bottomThird(vkDetails[kWetMediumDetail]), 2, most);
        std::printf("the wet grass in front of the pond, Water off, High vs Medium: %d pixels "
                    "differ in OpenGL, %d in Vulkan\n",
                    glWet, vkWet);
        expect(glWet > 100 && vkWet > 100,
               "the wet ground traces the screen at Water Reflections High only, in both");
    }
    for (int shot = 0; shot < kShots; ++shot)
    {
        const std::string n = std::to_string(shot);
        if (!save.empty() && !opengl[shot].empty())
            savePpm(save + "-opengl-" + n + ".ppm", opengl[shot]);
        if (!save.empty() && !vk[shot].empty())
            savePpm(save + "-vulkan-" + n + ".ppm", vk[shot]);
        if (!glDrew || !vkDrew || vk[shot].empty())
            continue;
        const std::string name = shotName(kShotList[shot]);
        // The height maps' ripples are fine and break the reflection up
        // into small pieces, which magnify the cards' rounding: RADV's
        // Vulkan against radeonsi's OpenGL on the same card differed in
        // 1.5% of this shot (its Gerstner shots in 0.8%), speckles in the
        // reflection that look the same side by side, so twice as much for
        // it: 2% on one card, 4% on two (the Windows laptop's OpenGL on the
        // RTX against Vulkan on the Radeon 860M: 2.15%).
        // The wet ground (step 9b) mirrors the scene with the same screen
        // space reflections, as speckled: on lavapipe against llvmpipe its
        // shot differs in 1.2% (until step 9c, OpenGL's rain streaks add
        // 0.5%), so twice as much for it too.
        // (Blend's chop is the height maps' finer layers: as speckled)
        const bool speckled = kShotList[shot].waves == WaveModel::HeightMap ||
                              kShotList[shot].waves == WaveModel::Blend ||
                              kShotList[shot].rain > 0.0f;
        const int allowed = speckled ? 2 * percent : percent;
        int most = 0;
        const int different = differing(opengl[shot], vk[shot], 2, most);
        std::printf("%s: OpenGL vs Vulkan: %d of %d pixels differ by more than 2 (the most %d)\n",
                    name.c_str(), different, total, most);
        expect(different * 100 <= total * allowed,
               (name + ": OpenGL and Vulkan drew the same sky and sea").c_str());
        if (shot >= kHighShot && shot < kMovedShot)
            // The sea ended 2900 units out, 12 degrees under the horizon from
            // up here, and a band of plain haze filled the rest; and the god
            // rays took the sea past 2300 units for sky and laid their veil
            // over it, a line across the sea.
            for (const std::vector<unsigned char> *picture : {&opengl[shot], &vk[shot]})
                for (int eighth : {0, 7})
                {
                    if (shot == kHighShot && eighth == 0)
                        continue; // (next to the sun's column)
                    const Horizon seen = horizonOf(*picture, eighth);
                    std::printf("%s: the sea %.2f darker than the sky at row %d; the biggest "
                                "other step %.2f, at row %d; %.2f over the last of the sky\n",
                                name.c_str(), seen.drop, seen.row, seen.line, seen.lineRow,
                                seen.crease);
                    if (shot == kHighShot + 2) // (by night both are as dark)
                        expect(seen.drop < 2.5, "no line where the sea ends at night");
                    else
                        expect(seen.drop > 4.0, "the sea reaches the horizon");
                    expect(seen.crease < 1.8, "the sky meets the haze without a crease");
                    expect(seen.line < 2.5, "no other line across the far sea");
                }
        if (shot == kMovedShot)
            // (the sky alone, above row 160: before, the clouds went along
            // with the camera and it was the same picture)
            for (const auto *shots : {&opengl, &vk})
            {
                const std::ptrdiff_t sky = static_cast<std::ptrdiff_t>(kWidth) * 160 * 4;
                const std::vector<unsigned char> &here = (*shots)[kHighShot + 1],
                                                 &there = (*shots)[kMovedShot];
                if (here.end() - here.begin() < sky || there.end() - there.begin() < sky)
                    continue;
                int farthest = 0;
                const int moved = differing({here.begin(), here.begin() + sky},
                                            {there.begin(), there.begin() + sky}, 8, farthest);
                std::printf("%s: %d of %d pixels of sky differ from the first place's\n",
                            name.c_str(), moved, kWidth * 160);
                expect(moved * 5 > kWidth * 160, "the clouds stay behind as the camera moves");
            }
        if (shot == kTopShot)
            // The sea past the island mirrors the pale clouds straight above
            // it (the picture's top 20 rows, about 184). The mirrored view is
            // orthographic too and has no one eye to see the clouds from:
            // taken from one, they came out as NaN, and the sea without them
            // (141).
            for (const std::vector<unsigned char> *picture : {&opengl[shot], &vk[shot]})
            {
                const std::ptrdiff_t strip = static_cast<std::ptrdiff_t>(kWidth) * 20 * 4;
                const double sea = brightness({picture->begin(), picture->begin() + strip});
                std::printf("%s: the sea's brightness %.1f\n", name.c_str(), sea);
                expect(sea > 160.0, "the Top camera's sea mirrors the clouds");
            }
        if (shot == kInsideShot)
            // The grass outside, green through the pond's side: its face
            // points away from a camera in the water, and was a mirror of
            // the sky (by rays, stripes from edge to edge).
            for (const std::vector<unsigned char> *picture : {&opengl[shot], &vk[shot]})
            {
                const std::vector<unsigned char> grass = bottomThird(*picture);
                double sum[3] = {0.0, 0.0, 0.0};
                for (size_t i = 0; i + 3 < grass.size(); i += 4)
                    for (size_t c = 0; c < 3; ++c)
                        sum[c] += grass[i + c];
                const double pixels = static_cast<double>(grass.size()) / 4.0;
                const double greener = (sum[1] - (std::max)(sum[0], sum[2])) / pixels;
                std::printf("%s: the lower third %.1f greener than red or blue\n", name.c_str(),
                            greener);
                expect(greener > 25.0, "from inside the pond the grass outside is seen");
                // ... and the water that hangs outside, darker than the sky
                // over it (drawn with the pond's, it was hidden by the
                // pond's side, which looked through a picture without it)
                double bright[2] = {0.0, 0.0};
                for (int over = 0; over < 2; ++over)
                {
                    const float p[4] = {kHungWater[0] + 5.0f, over == 0 ? 8.8f : 11.5f,
                                        kHungWater[1] + 2.5f, 1.0f};
                    float clip[4] = {};
                    const Camera cam = camera(kShotList[shot].camera);
                    for (int r = 0; r < 4; ++r)
                        for (int k = 0; k < 4; ++k)
                            clip[r] += cam.viewProjection[k * 4 + r] * p[k];
                    const int px = static_cast<int>((clip[0] / clip[3] * 0.5f + 0.5f) * kWidth);
                    const int py = static_cast<int>((0.5f - clip[1] / clip[3] * 0.5f) * kHeight);
                    for (int y = py - 4; y <= py + 4; ++y)
                        for (int x = px - 4; x <= px + 4; ++x)
                        {
                            const size_t i = (static_cast<size_t>(y) * kWidth + x) * 4;
                            for (size_t c = 0; c < 3; ++c)
                                bright[over] += (*picture)[i + c] / 243.0;
                        }
                }
                std::printf("%s: the water outside %.1f bright, the sky over it %.1f\n",
                            name.c_str(), bright[0], bright[1]);
                expect(bright[0] + 55.0 < bright[1],
                       "from inside the pond other water outside is seen");
            }
        if (shot == kTopShot)
        {
            // Step 10f: the Top camera's pond. Vulkan traced its reflection
            // on screen straight down (OpenGL traces none in an orthographic
            // view): the pond darker in nearly every pixel, and streaks over
            // the scenery's sea, while the whole picture stayed under 1%.
            // So its middle alone (the pond's top, 2 blocks in from each
            // side) must match.
            const Camera cam = camera(kShotList[shot].camera);
            int box[4] = {kWidth, kHeight, 0, 0}; // x0, y0, x1, y1
            for (float x : {42.0f, 53.0f})
                for (float z : {-23.0f, -12.0f})
                {
                    const float p[3] = {x, 2.2f, z};
                    float clip[3];
                    transformPoint(cam.viewProjection, p, clip); // (orthographic: w is 1)
                    const int px = static_cast<int>((clip[0] * 0.5f + 0.5f) * kWidth);
                    const int py = static_cast<int>((0.5f - clip[1] * 0.5f) * kHeight);
                    box[0] = (std::min)(box[0], px);
                    box[1] = (std::min)(box[1], py);
                    box[2] = (std::max)(box[2], px);
                    box[3] = (std::max)(box[3], py);
                }
            int inside = 0, unlike = 0;
            for (int y = (std::max)(box[1], 0); y < (std::min)(box[3], kHeight); ++y)
                for (int x = (std::max)(box[0], 0); x < (std::min)(box[2], kWidth); ++x)
                {
                    const size_t i = (static_cast<size_t>(y) * kWidth + x) * 4;
                    int worst = 0;
                    for (size_t c = 0; c < 3; ++c)
                        worst = (std::max)(worst, std::abs(static_cast<int>(opengl[shot][i + c]) -
                                                           vk[shot][i + c]));
                    ++inside;
                    unlike += worst > 8 ? 1 : 0;
                }
            std::printf("the Top camera's pond: %d of %d pixels differ by more than 8\n", unlike,
                        inside);
            expect(inside > 50 && unlike * 20 <= inside,
                   "the Top camera's pond: no reflections traced straight down");
        }
    }

    // The texture pack's shot and the same without it: the fish close
    // enough that their pictures change a good part of the frame (a camera
    // that missed the fish would see none).
    const int packShot = 11, plainShot = 12;
    for (int api = 0; api < 2; ++api)
    {
        const std::vector<unsigned char> *frames = api == 0 ? opengl : vk;
        if (frames[packShot].empty() || frames[plainShot].empty())
            continue;
        int most = 0;
        const int different = differing(frames[packShot], frames[plainShot], 8, most);
        std::printf("%s: the fish with and without the pack's pictures: %d of %d pixels differ "
                    "by more than 8 (the most %d)\n",
                    api == 0 ? "OpenGL" : "Vulkan", different, total, most);
        expect(different * 200 >= total,
               api == 0 ? "OpenGL: the pack's pictures change the close shot of the fish"
                        : "Vulkan: the pack's pictures change the close shot of the fish");
    }

    std::error_code ignored;
    if (!packFolder.empty())
        fs::remove_all(packFolder, ignored);
    std::printf("%s\n", failures == 0 ? "SeaParityCheck passed" : "SeaParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
