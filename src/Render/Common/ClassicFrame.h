/************************************************************************
     File:        ClassicFrame.h

     Comment:     What the frame with Lighting off (OpenGL's fixed
                  pipeline, Vulkan's fixed lights) draws besides the blocks
                  and the ride (docs/adr/0022, step 10h), as numbers both
                  renderers take; no OpenGL, no Vulkan:

                    the horizon   for the Fly camera, a plain green floor
                                  1500 units out each way at y = 0, drawn
                                  first and without depth, so everything
                                  else simply paints over it: flying out
                                  past the island the view keeps an up and
                                  a down
                    planar        the track and the train squashed flat
                    shadows       onto y = 0 (kSquish) in half-see-through
                                  black, only where the floor was the last
                                  thing drawn (the stencil buffer), each
                                  pixel darkened once: right only on the
                                  level editor's flat island, so not on the
                                  scenery, nor seen from the Top camera
                    the sea       (ADR 0032) with Water on: the sea floor
                                  in the fixed lights, without its
                                  fish, and over it the sea's surface,
                                  a plane at the sea's height out to the
                                  horizon in half-see-through blue,
                                  drawn after everything solid and
                                  see-through, depth tested, not
                                  written; no planar shadow on it
                    the headlight (phase 3e of the Video Settings, ADR
                                  0032) a lamp on the train's nose, one more
                                  of the fixed lights: OpenGL's spotlight
                                  (BlockMesh::Spot), worked out at each
                                  vertex, as the other lights are
                    the rain      (phase 3e) the shader path's streaks
                                  round the camera (SeaPlan's seeds and
                                  sums), as many as Particles leaves,
                                  worked out on the processor and drawn as
                                  lines a pixel wide in one see-through
                                  colour, depth tested, not written, last
                                  of all (over the planar shadows)

*************************************************************************/
#pragma once

#include "BlockMesh.h"
#include "Headlight.h"

#include <cmath>
#include <vector>

namespace ClassicFrame
{
// The horizon's half width and its colour (glColor3f, unlit).
constexpr float kHorizonExtent = 1500.0f;
constexpr float kHorizonColour[3] = {0.22f, 0.32f, 0.2f};

// Its corners at y = 0, in the order OpenGL's GL_QUADS took them (two
// triangles: 0 1 2 and 0 2 3).
inline void horizonCorners(float corners[4][3])
{
    const float e = kHorizonExtent;
    const float c[4][3] = {{-e, 0.0f, -e}, {-e, 0.0f, e}, {e, 0.0f, e}, {e, 0.0f, -e}};
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 3; ++k)
            corners[i][k] = c[i][k];
}

// Whether the horizon is drawn: Lighting off (the sun's frame has its own
// sky and sea), the Fly camera.
inline bool horizonWanted(bool lighting, bool fly)
{
    return !lighting && fly;
}

// The classic sea's colour, laid over what is under it by its alpha.
constexpr float kSeaColour[4] = {0.16f, 0.33f, 0.58f, 0.7f};
// How many times the horizon's reach the classic sea's is: past the sea
// floor's far sand (OceanWorld's, out to 3500), so none of it shows bare
// between the sea and the sky. (A whole number: Vulkan scales the
// horizon's quad by it, OpenGL draws the corners times it, alike.)
constexpr float kSeaScale = 3.0f;

// The classic sea's corners at the water's height `level`, in the
// horizon's order.
inline void seaCorners(float level, float corners[4][3])
{
    horizonCorners(corners);
    for (int i = 0; i < 4; ++i)
    {
        corners[i][0] *= kSeaScale;
        corners[i][1] = level;
        corners[i][2] *= kSeaScale;
    }
}

// Whether the classic sea is drawn: Lighting off (the sun's frame has its
// own sea), Water on. World content: the presets never take it away.
inline bool seaWanted(bool lighting, bool water)
{
    return !lighting && water;
}

// The matrix that squashes the world onto y = 0 (column major, as
// glMultMatrixf takes it): x and z kept, y made 0.
constexpr float kSquish[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                               0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
// The shadows' colour: black, half see-through (dims the floor by half).
constexpr float kShadowColour[4] = {0.0f, 0.0f, 0.0f, 0.5f};

// Whether the planar shadows are drawn: Lighting off (the sun has its
// shadow maps), Shadows on, the flat island (y = 0 is its floor), and not
// from straight above (Top), where they would sit right under the track.
inline bool shadowsWanted(bool lighting, bool shadows, bool top, bool scenery)
{
    return !lighting && shadows && !top && !scenery;
}

// ---------------------------------------------------------------------
// The headlight (phase 3e)
// ---------------------------------------------------------------------

// Its cone: OpenGL's cutoff (the shader path's beam fades out at about
// the same angle, Headlight.h) and how fast it dims towards that edge.
constexpr float kHeadlightCutoff = 31.0f; // degrees
constexpr float kHeadlightExponent = 16.0f;
// How it fades with distance: 1 / (1 + 0.004 d^2), a little further than
// Headlight.h's 0.006 (the track runs high over the flat island).
constexpr float kHeadlightAttenuation[3] = {1.0f, 0.0f, 0.004f};
// Its colour: the shader path's lamp (SunLight::plan()), warm white, at
// full: added after the daylight's clamp on the blocks, it has to show.
constexpr float kHeadlightColour[3] = {3.2f, 2.9f, 2.3f};

// Whether it is lit: Lighting off (the sun's frame has its own),
// Headlight on, and a train to carry it.
inline bool headlightWanted(bool lighting, bool headlight, bool hasTrain)
{
    return !lighting && headlight && hasTrain;
}

// The lamp from the train's frame (TrainModel::pose), placed as the
// shader path places it (headlightPose()).
inline BlockMesh::Spot headlight(const float trainPosition[3], const float forward[3],
                                 const float up[3])
{
    BlockMesh::Spot spot;
    spot.on = true;
    headlightPose(trainPosition, forward, up, spot.position, spot.direction);
    for (int k = 0; k < 3; ++k)
    {
        spot.diffuse[k] = kHeadlightColour[k];
        spot.attenuation[k] = kHeadlightAttenuation[k];
    }
    spot.cutoff = kHeadlightCutoff;
    spot.exponent = kHeadlightExponent;
    return spot;
}

// ---------------------------------------------------------------------
// The rain (phase 3e)
// ---------------------------------------------------------------------

// Its colour, laid over what is behind by its alpha.
constexpr float kRainColour[4] = {0.62f, 0.68f, 0.8f, 0.5f};
// How far from the camera a streak is still drawn, a share of the box the
// streaks fall in (SeaPlan::kRainBox): the shader path fades them out
// from 0.3 to 0.5 of it; one colour cannot fade, so they end halfway.
constexpr float kRainReach = 0.4f;

// Whether it is drawn: Lighting off (the sun's frame has its own), raining
// (`rain` as SunLight::Weather eases it), the camera above the water and
// not looking straight down from above (SeaPlan::rainWanted's rule).
inline bool rainWanted(bool lighting, float rain, bool underwater, bool top)
{
    return !lighting && rain > 0.0f && !underwater && !top;
}

// The streaks this frame, each two points (x, y, z: its foot, then its
// head) in `lines`: the first `count` of SeaPlan::rainSeeds() (4 floats a
// point), falling as particles.vert's mode 2 has them at `time` round
// `camera` in a box `box` wide; a streak whose foot is under `waterLevel`
// or whose middle is past kRainReach of the box is left out.
inline void rainLines(const std::vector<float> &seeds, int count, float time, const float camera[3],
                      float box, float waterLevel, std::vector<float> &lines)
{
    lines.clear();
    const float fall[3] = {0.22f, -1.0f, 0.08f};
    const float reach = kRainReach * box;
    // GLSL's mod(): x - y floor(x / y), never negative for y > 0
    const auto wrap = [](float x, float y) { return x - y * std::floor(x / y); };
    for (int i = 0; i < count && static_cast<size_t>(i) * 8 + 7 < seeds.size(); ++i)
    {
        const float *seed = &seeds[static_cast<size_t>(i) * 8];
        const float speed = time * (34.0f + 10.0f * seed[0]);
        float foot[3], head[3];
        for (int k = 0; k < 3; ++k)
        {
            foot[k] = camera[k] +
                      wrap(seed[k] * box + fall[k] * speed - camera[k] + 0.5f * box, box) -
                      0.5f * box;
            head[k] = foot[k] - fall[k] * 1.5f;
        }
        const float middle[3] = {(foot[0] + head[0]) * 0.5f - camera[0],
                                 (foot[1] + head[1]) * 0.5f - camera[1],
                                 (foot[2] + head[2]) * 0.5f - camera[2]};
        if (foot[1] < waterLevel ||
            middle[0] * middle[0] + middle[1] * middle[1] + middle[2] * middle[2] > reach * reach)
            continue;
        lines.insert(lines.end(), {foot[0], foot[1], foot[2], head[0], head[1], head[2]});
    }
}
} // namespace ClassicFrame
