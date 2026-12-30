/************************************************************************
     File:        SeaPlan.h

     Comment:     The sums behind the sky and the sea, without OpenGL:
                  where the surface's grid goes, its quads, the coast's
                  distance field (how far each point is off the shore,
                  and how open the sea is there), and the numbers the
                  sky, the sea and the last pass are given.

                  Step 8 of the move to Vulkan (docs/adr/0022): they were
                  worked out inside PostEffects, next to the OpenGL
                  calls; now PostEffects (OpenGL) and VulkanSea (Vulkan)
                  both take them from here (most through SeaUniforms,
                  which says which uniform gets which).

*************************************************************************/
#pragma once

#include <vector>

#include "SunLight.h"

namespace SeaPlan
{
// Uniforms shared by the island lighting, the sea and its optical passes.
// Two vec4s of dimensions, then 64 stations on the Sunken Line (x,y,z,along).
struct Tunnel
{
    static constexpr int kNodes = 64;
    float data[kNodes + 2][4] = {};
};
void setTunnel(LightingFrame &frame, const float eye[3], bool weathered);

// The fine part of the surface, round the camera: this many cells of this
// size; beyond it two rings of flat quads (the skirts, kSkirtSides a
// ring) out to kSkirtMiddle and to kHorizon, so far that even from the Fly
// camera's highest (600) the sea ends about half a degree under the horizon.
const int kGridCells = 160;
const float kGridCell = 3.0f;
const float kHorizon = 60000.0f;
const float kSkirtMiddle = 3500.0f;
const int kSkirtSides = 32;
// half the grid's width: the waves fade out before they reach its edge
inline float gridReach()
{
    return kGridCell * static_cast<float>(kGridCells) * 0.5f;
}

// The finer mesh for the height maps and the wave equation: as far out,
// with this many cells a side, about 0.85 units wide in the middle and
// 4 at the edge (x = reach (a s + (1 - a) s^3), s from -1 to 1).
const int kFineCells = 256;
const float kFineLinear = 0.45f;
const float kFineSnap = 1.0f;

// Where the grid goes, before it is snapped: under the camera when it
// looks down, ahead when it looks along the surface (the further the higher
// it is, the nearest water it sees always on the grid). invView:
// the camera's inverse view matrix (OpenGL's, column major).
void gridCentre(const float invView[16], float waterLevel, bool orthographic, float &x, float &z);
// ... snapped to the cell size (fine: the finer mesh's), so the vertices
// do not swim as the camera moves.
void snapCentre(bool fine, float &x, float &z);

// The surface's quads round (0, 0) (the shader moves them to the grid's
// centre): x, y, z for each corner, four corners a quad, the fine grid
// then the skirts, in the order OpenGL draws them.
std::vector<float> surfaceQuads(float waterLevel);

// The finer mesh round (0, 0), x, y, z and the cell's width (OpenGL's
// texture coordinate s: the shader reads the waves no finer than a cell)
// a vertex: kFineCells rows (OpenGL's GL_TRIANGLE_STRIPs, each of
// rowVertices), then the skirts' quads (4 corners each).
struct FineSurface
{
    std::vector<float> vertices;
    int rows = 0;
    int rowVertices = 0;
    int quads = 0;
};
FineSurface fineSurface(float waterLevel);

// The coast's distance field: kCoastSize x kCoastSize texels over
// kCoastSpan x kCoastSpan units round (0, 0), RGBA, row by row from -z:
// red how far offshore (WorldShape::inland, negative on land), green how
// much the shore there faces open water (0 in a closed bay), alpha 1.
const int kCoastSize = 256;
const float kCoastSpan = 1280.0f;
// ADR 0045: another map's coast instead: where, how large, in how many
// texels a side (as wide as above, for the shore's rollers to be as fine),
// and its distance from the shore.
struct CoastArea
{
    float x = 0.0f, z = 0.0f; // the middle
    float span = kCoastSpan;
    int size = kCoastSize;
    float (*inland)(float x, float z) = nullptr; // none: WorldShape::inland
};
std::vector<float> coastField(const CoastArea &area = CoastArea());

// Expedition colour after tone mapping. No depth or wake texture reads.
struct EraGrade
{
    bool on = false;
    float warmth = 0, mist = 0, aurora = 0, shade = 0;
};

// ADR 0045: a map that sleeps in grey until light is brought to it. What of
// it is awake: circles (x, z, radius, how soft their edge is), each with a
// rim of light (its colour, how strong), and how much of the sky's colour is
// there; and a picture of what has been woken before (a byte each, row by row
// from -z, over a square of `area`: its middle x, z and its side).
struct Wake
{
    static constexpr int kCircles = 4;
    bool on = false;
    float sky = 1.0f;
    float circles[kCircles][4] = {};
    float rims[kCircles][4] = {};
    const unsigned char *painted = nullptr;
    int size = 0;
    uint32_t version = 0; // another one whenever the picture is
    float area[4] = {0.0f, 0.0f, 1.0f, 0.0f};
};

// The sun's colour for the sky and the sea: the light's while the sun's
// square is still above the horizon (SkyState::sunUp), else none.
void sunColour(const SkyState &sky, float rgb[3]);
// The fog over the sea, per unit: none in the top view, else SunLight::haze()
// (thicker in the rain and once the night is dark; sunHeight: the sun's
// direction's y).
float fogDensity(bool orthographic, float sunHeight, float rain);
// The water round a camera at `camera` (below the surface or not):
// turquoise towards the surface, deep blue below, darker the deeper.
void waterColours(float waterLevel, const float camera[3], const SkyState &sky, float shallow[3],
                  float deep[3]);
// The last pass: how bright (a little brighter at night, as eyes adjust;
// darker round sunrise and sunset, and darker still looking into the low
// sun; view: the camera's view matrix) and how deep the colours (a little
// deeper under water and round sunrise and sunset).
float exposure(const SkyState &sky, bool underwater, const float view[16]);
float vibrance(const SkyState &sky, bool underwater);

// ---------------------------------------------------------------------
// Under the water (step 8d)
// ---------------------------------------------------------------------

// The shaft map: waterShaftField() at eight depths over a square round the
// camera, shifted towards where the sun rays it sees came through the
// surface, moved in whole texels so the beams do not crawl as the camera
// moves. Two pictures of kShaftTexels a side, four depths each.
constexpr int kShaftTexels = 512;
constexpr float kShaftMapSize = 400.0f; // world units a side
struct ShaftMap
{
    float centre[2] = {0.0f, 0.0f}; // x, z
    float nearDepths[4] = {2.0f, 6.0f, 11.0f, 17.0f};
    float farDepths[4] = {24.0f, 32.0f, 42.0f, 55.0f};
};
ShaftMap shaftMap(const float lightDir[3], const float camera[3], float waterLevel);
// The light shafts' depth-aware blur: how far apart its taps are, in the
// half size picture's texels.
constexpr float kShaftBlurRadius = 0.95f;

// The specks of sea snow drifting round the camera: a random seed (x, y, z,
// each 0..1) for each, kSpecks of them. The vertex shader places them.
constexpr int kSpecks = 1400;
constexpr float kSpeckBox = 36.0f; // the box round the camera they drift in, this wide
std::vector<float> specks();
// The bubbles rising from each source (x, y, z, three floats a source):
// kBubblesPerSource a source, each the source and a random seed (x, y, z,
// w), as OpenGL's glVertex4f.
constexpr int kBubblesPerSource = 16;
std::vector<float> bubbles(const std::vector<float> &sources);
// Their colours by the light of day (SkyState::day): the specks faint, the
// bubbles brighter and bluer.
void particleColours(float day, float specks[3], float bubbles[3]);
// How many pixels a point one unit wide and one unit away covers: the
// projection's [5] (cot(fovy / 2)) times half the picture's height.
float pointScale(const float projection[16], int height);

// ---------------------------------------------------------------------
// Bloom, god rays and the night's glow under the sea (step 9a)
// ---------------------------------------------------------------------

// The pictures' sizes from the window's (at least 2 a side): the bloom's
// two and the god rays' at half, the glow's two at a quarter (rounded up).
inline int halfSize(int size)
{
    return size / 2;
}
inline int quarterSize(int size)
{
    return (size + 3) / 4;
}
// The water's reflection, drawn a second time from under the surface: at a
// quarter of the window a side (ADR 0031), as the waves blur it anyway;
// Video Settings > Water Reflections picks another share of it
// (RenderPlan::waterReflections: 8 for Low, 2 for Ultra). At least 1.
inline int reflectionSize(int size, int divisor = 4)
{
    divisor = divisor > 0 ? divisor : 4;
    const int mirrored = (size + divisor - 1) / divisor;
    return mirrored > 0 ? mirrored : 1;
}
// The bloom: the bright part blurred three times, each wider (in the half
// size picture's texels), for a soft, wide halo round the sun, the water's
// glints and the lamps at night.
constexpr int kBloomBlurs = 3;
constexpr float kBloomRadii[kBloomBlurs] = {1.0f, 2.4f, 4.8f};
// The night's glow under the sea: its quarter size copy blurred twice.
constexpr int kMurkBlurs = 2;
constexpr float kMurkRadii[kMurkBlurs] = {1.5f, 3.0f};
// Whether the sea reads the glow (so it is worth making): above the sea
// once the dusk has faded.
bool murkWanted(const SkyState &sky, bool underwater);
// The world height of a point in the camera's view space: the inverse view
// matrix's second row (view: OpenGL's, column major).
void worldHeightRow(const float view[16], float row[4]);

// The god rays: whether they are drawn (the sun up, in front of the camera
// and near enough the picture, the camera above the water), where the sun
// is in the picture (0..1, OpenGL's rows: v up) and their colour (the
// light's, fading as the sun leaves the picture; none when not drawn).
struct GodRays
{
    bool drawn = false;
    float sunUv[2] = {0.0f, 0.0f};
    float colour[3] = {0.0f, 0.0f, 0.0f};
    float aspect = 1.0f; // the picture's width over its height
};
GodRays godRays(const SkyState &sky, const float projection[16], const float view[16],
                bool underwater, int width, int height);

// ---------------------------------------------------------------------
// Ambient occlusion and wet ground (step 9b)
// ---------------------------------------------------------------------

// The SSAO: how far round each point it looks for what hides the sky
// (world units), how much of the occlusion darkens the scene, and how far
// apart its depth-aware blur's taps are (half size texels).
constexpr float kSsaoRadius = 2.5f;
constexpr float kAoStrength = 0.85f;
// ... while rays find the light from all round (ADR 0037, stage 3): that is
// darker in the corners by itself, but not where the sun shines, and snow in
// the sun would lose the seams between its blocks.
constexpr float kAoStrengthTraced = 0.4f;
constexpr float kAoBlurRadius = 1.0f;
// Whether a projection (OpenGL's, column major) is orthographic, the top
// view's: its w does not grow with the distance.
inline bool orthographic(const float projection[16])
{
    return projection[11] == 0.0f;
}
// Whether the rain-soaked ground is drawn: wet at all, the camera above
// the water and not looking straight down from above (the top view).
bool wetWanted(float wetness, bool underwater, bool orthographic);
// Whether the special materials' reflections are traced on screen (step
// 10d, Materials::Reflections::Screen): with the materials on, not from
// under the water (its own pass draws what is seen there) nor in the top
// view. Otherwise the light shader mirrors only the sky.
bool materialsTraced(const LightingFrame &frame, bool underwater);

// ---------------------------------------------------------------------
// Rain (step 9c)
// ---------------------------------------------------------------------

// The rain's streaks falling round the camera, in a box this wide:
// kRainStreaks lines, each two vertices (x, y, z: the streak's random
// seed, each 0..1; w: 0 at its foot, 1 at its head). The vertex shader
// (particles.vert's mode 2) places them; in rain `rain` (0..1) the first
// rainStreaks(rain) of them are drawn (rain taken as 0..1, so never more
// than kRainStreaks).
constexpr int kRainStreaks = 1400;
constexpr float kRainBox = 60.0f;
std::vector<float> rainSeeds();
int rainStreaks(float rain);
// Their colour by the light of day (SkyState::day), added to the scene.
void rainColour(float day, float colour[3]);
// Whether the streaks are drawn: raining at all, the camera above the
// water and not looking straight down from above (the top view).
bool rainWanted(float rain, bool underwater, bool orthographic);
} // namespace SeaPlan
