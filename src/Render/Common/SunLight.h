/************************************************************************
     File:        SunLight.h

     Comment:     The sums behind Lighting on, without OpenGL: where the
                  sun or moon is and what colour its light is, the light
                  from the sky and the ground, the fog's colour, the
                  headlight, and the two shadow maps' cameras (the fine one
                  round the camera, redrawn every frame, and the coarse one
                  round it, kept until it has to move).

                  Step 7 of the move to Vulkan (docs/adr/0022): they were
                  worked out inside AdvancedLighting::prepare(), next to
                  the OpenGL calls; now AdvancedLighting (OpenGL) and
                  VulkanSun (Vulkan) both take them from SunLight::plan().

*************************************************************************/
#pragma once

#include <cstdint>

namespace SeaPlan
{
struct Tunnel;
}

namespace Materials
{
class Table;
}

// All the inputs that change from frame to frame.
struct LightingFrame
{
    float timeOfDay = 15.0f; // hours, 0 to 24
    bool shadows = true;
    bool headlight = true;
    bool orthographic = false; // the top view: no fog
    bool hdr = false;          // write linear HDR colour for the post effects
    float clipBelowY = -1e9f;  // discard anything below this height (reflections)
    float time = 0.0f;         // seconds: swaying plants, caustics

    // Below this height things are under water: caustics, blue light.
    float waterLevel = -1e9f;
    bool cameraUnderwater = false; // fog is then drawn by PostEffects

    // A dry camera below sea level still sees water through the glass.
    const SeaPlan::Tunnel *tunnel = nullptr;
    bool dryEye = false;

    // Special materials (Materials.h): null lights every surface as before.
    const Materials::Table *materials = nullptr;
    int materialReflections = 2; // Materials::Reflections: off, sky, screen
    // Set for the scene pass whose post effects trace the reflections
    // (PostEffects::applyMaterialReflections()): the shader leaves the traced
    // part out and writes what the trace needs into the second colour target.
    bool materialsInPost = false;

    float rain = 0.0f;    // 0 dry sky, 1 pouring: clouds close in, the sun dims
    float wetness = 0.0f; // 0 dry, 1 soaked: surfaces darken and turn glossy

    // Train frame used for the headlight.
    bool hasTrain = false;
    float trainPosition[3] = {0.0f, 0.0f, 0.0f};
    float trainForward[3] = {0.0f, 0.0f, 1.0f};
    float trainUp[3] = {0.0f, 1.0f, 0.0f};

    // World space box around everything that casts a shadow.
    float casterMin[3] = {-100.0f, 0.0f, -100.0f};
    float casterMax[3] = {100.0f, 30.0f, 100.0f};

    // Where the camera looks: when set, the shadow map covers the ground
    // within kShadowReach of this point instead of the whole caster box,
    // so its texels stay small however large the world is.
    bool hasFocus = false;
    float focus[3] = {0.0f, 0.0f, 0.0f};

    // Fingerprint of the static shadow casters (scenery, water toggle, track);
    // when it changes, the cached coarse shadow map is redrawn.
    uint64_t staticSceneKey = 0;

    // A sphere round the whole train (riders included) and a fingerprint of
    // where its cars are. Where the train's shadow reaches past the fine map,
    // the coarse one draws the train too and is redrawn as it moves.
    float trainCenter[3] = {0.0f, 0.0f, 0.0f};
    float trainRadius = 0.0f;
    uint64_t trainKey = 0;
    float guideCue = -1.f;
    float awakening = 1.f; // full light and colour outside the Auto Ride opening
    // ADR 0045: a small light of a game's own, lighting what is round it as
    // the Auto Ride's does (black: none)
    float lampPosition[3] = {0.0f, 0.0f, 0.0f};
    float lampColor[3] = {0.0f, 0.0f, 0.0f};
};

// How far from the focus the shadow map reaches (world units).
const float kShadowReach = 150.0f;
// ... and the second, coarser one round it, which carries the shadows on
// out to most of the island, so the far mountains and woods keep theirs.
const float kFarShadowReach = 600.0f;
// Coarse grid step and hysteresis radius for the far shadow map's centre:
// re-centring only once the focus drifts past kFarShadowDrift keeps the
// 4096^2 far shadow map cached across frames and avoids redrawing back and
// forth on a cell boundary.
const float kFarShadowGrid = 120.0f;
const float kFarShadowDrift = 90.0f;
// How far across the fine map (a fraction of kShadowReach) its shadows are
// its own: the shader starts handing over to the coarse map at 0.84, so a
// train reaching past this needs to be in the coarse map as well.
const float kFineShadowCore = 0.8f;

// Sun, moon and sky colours for one time of day (linear colour space).
struct SkyState
{
    float sunDir[3] = {0.0f, 1.0f, 0.0f};   // towards the sun, may be below the horizon
    float moonDir[3] = {0.0f, -1.0f, 0.0f}; // towards the moon
    float lightDir[3] = {0.0f, 1.0f, 0.0f}; // the one that casts shadows right now
    float lightColor[3] = {0.0f, 0.0f, 0.0f};
    // the sun's square shows over the horizon: it lights the scene, not the moon
    bool sunUp = false;
    float zenith[3] = {0.0f, 0.0f, 0.0f};
    float horizon[3] = {0.0f, 0.0f, 0.0f};
    float day = 0.0f;      // 0 at night, 1 in daylight
    float dusk = 0.0f;     // 1 near sunrise and sunset
    float night = 0.0f;    // 1 once the sky is dark after sunset, whatever the weather
    float overcast = 0.0f; // 0 clear, 1 rain clouds
    bool tourDive = false; // allow the lens transition only at the reef entrance
    float awakening = 1.f; // full light and colour outside the Auto Ride opening
};

// Where the coarse shadow map was last drawn from, kept between frames:
// it is drawn again only when the camera drifts far, the light turns or
// the scenery changes.
struct FarShadowState
{
    bool valid = false;
    float anchor[3] = {0.0f, 0.0f, 0.0f};
    float lightDir[3] = {0.0f, 0.0f, 0.0f};
    float reach = 0.0f;
    uint64_t sceneKey = 0;

    // Returns true when the coarse shadow map must be redrawn, snapping
    // anchor to kFarShadowGrid and clearing valid until rendered.
    bool update(const float focus[3], const float dir[3], float casterReach, uint64_t key);
};

namespace SunLight
{
// The sun's height (sunDirection()'s y) where the twilight is over and the
// sky is night, about 19:15 and 04:45: the dusk's colours, the moon coming
// out and the night's effects (sky.night) all take from 18:00 to here. (It
// was -0.16, 18:45: from the pink sunset to a dark sky with the moon out
// took half an hour.) The sky's GLSL has the same number (SkyHorizon.h,
// skyMoonUp()).
const float kTwilightEnd = -0.27f;

// One shadow map's camera: an orthographic one looking along the light.
struct Cascade
{
    float view[16] = {};       // world to the light's eye
    float projection[16] = {}; // the light's eye to OpenGL's clip space
    float matrix[16] = {};     // world to the map's texture coordinates and depth, 0..1
    float normalOffset = 0.0f; // world units the lookup moves off the surface
    float depthBias = 0.0f;    // in the map's depth units
    float texel = 0.0f;        // 1 / the map's size
};

// Everything the lighting shaders are given, for one frame.
struct Plan
{
    SkyState sky;
    float skyAmbient[3] = {0.0f, 0.0f, 0.0f};
    float groundAmbient[3] = {0.0f, 0.0f, 0.0f};
    float fogColor[3] = {0.0f, 0.0f, 0.0f}; // linear
    float sunColor[3] = {0.0f, 0.0f, 0.0f}; // the light's colour while the sun is up, else zero
    float fogDensity = 0.0f;                // per world unit; 0: no fog
    float daylight = 1.0f; // 1 in full day, 0 at night: how much the block lights wash out

    Cascade fine;
    // The coarse map: used this frame (a fine map round a focus, and a
    // coarse map to be had), to be drawn again this frame, and with the
    // train in it. Its camera stays as it was while it is not redrawn.
    Cascade coarse;
    bool farUsed = false;
    bool farNeedsUpdate = false;
    bool farTrain = false;

    bool headlightOn = false;
    float headPos[3] = {0.0f, 0.0f, 0.0f};
    float headDir[3] = {0.0f, 0.0f, 1.0f};
    float guidePos[3] = {};
    float guideColor[3] = {};
    float headColor[3] = {0.0f, 0.0f, 0.0f};
};

// Works out this frame's plan. fineSize, farSize: the shadow maps' sizes
// in texels; farSize 0 when there is no coarse map. `farState` is the coarse
// map's state, kept between frames; `plan` too, as the coarse map's camera
// is only worked out again when it moves. trainApart: the caller keeps the
// train out of the cached coarse map and stamps it on a copy of it each
// frame (AdvancedLighting::setStampFarTrain), so where the train is does not
// make the coarse map be drawn again; farTrain still says whether it shows.
void plan(const LightingFrame &frame, int fineSize, int farSize, FarShadowState &farState,
          Plan &plan, bool trainApart = false);

// The texels of a size x size shadow map (matrix: Cascade::matrix) a sphere
// can cast its shadow on, with 2 texels to spare round them: x0, y0, x1, y1.
// Rows as the matrix's texture coordinates count them (the same image rows
// in OpenGL and in Vulkan, whose maps are drawn without being turned over).
void sphereRect(const float matrix[16], int size, const float centre[3], float radius, int rect[4]);

// Stamping the train on the coarse map (ADR 0030; Vulkan since step 10m):
// the map without the train is cached (plan() with trainApart), and the
// map the shaders read is a copy of it with the train drawn on. When it is
// due, and what to copy back and where to draw: the rules both renderers
// follow, without either. Rectangles as sphereRect() gives them.
struct TrainStamp
{
    // What the copy the shaders read holds, kept between frames: the train
    // (its key, LightingFrame::trainKey), and round where.
    bool hasTrain = false;
    uint64_t key = 0;
    int rect[4] = {0, 0, 0, 0};
    // This frame's, from update(): due (the cached map drawn again, or the
    // train moved in the map or left it), the whole map copied (it was
    // drawn again: else only `rect`, the old train, is copied back), and
    // the train's key and rectangle now.
    bool needed = false;
    bool whole = false;
    uint64_t trainKey = 0;
    int trainRect[4] = {0, 0, 0, 0};

    // After plan(..., trainApart = true) for this frame, with the coarse
    // map's size in texels.
    void update(const Plan &plan, const LightingFrame &frame, int farSize);
    // After the stamp is drawn: the copy holds this frame's train (farTrain:
    // the plan's), or none.
    void drawn(bool farTrain);
};

// The fog's density for this frame (Plan::fogDensity): none in the top
// view or under water. AdvancedLighting::begin() asks again, as the frame
// it is given may differ from prepare()'s (PostEffects without its
// effects draws the scene as from above the water).
float fogDensity(const LightingFrame &frame);
// How thick the haze over the land and the sea is, the fog density both the
// lighting and the water shaders take: thicker in rain, and a little once
// the night is fully dark (sunHeight: the sun's direction's y, from
// sunDirection()), so the far islands and woods fade into the night instead
// of showing their daytime greens. (Not before then: at dusk it hid the
// moon's path on the sea under a pink veil.)
float haze(float sunHeight, float rain);

// The rain and the wet ground following World > Rain (LightingFrame::rain
// and wetness), as TrainView and the Vulkan preview ease them: the rain
// sets in and stops within 2 seconds, the ground gets wet over 6 and takes
// 25 to dry. advance() once a frame with the clock (seconds); a step counts
// half a second at most (the first none).
struct Weather
{
    float rain = 0.0f;      // 0 dry sky, 1 pouring
    float wetness = 0.0f;   // 0 dry ground, 1 soaked: lags behind the rain
    float lastTime = -1.0f; // when it was last advanced (negative: never)
    void advance(bool raining, float time);
    // ... all the way at once: pouring on soaked ground, or dry
    void settle(bool raining);
};

// Towards the sun at an hour of the day (6:00 rising in +x, 18:00 setting in -x).
void sunDirection(float timeOfDay, float dir[3]);

// The sky colour for the given time of day, in display (gamma) space.
void skyColor(float timeOfDay, float rgb[3]);

// Does a sphere (centre, radius) reach past kFineShadowCore of the fine
// map centred on fineCenter, as seen from the light? Then its shadow
// falls (partly) where the coarse map is used.
bool reachesPastFineShadow(const float lightDir[3], const float fineCenter[3],
                           const float centre[3], float radius);
} // namespace SunLight
