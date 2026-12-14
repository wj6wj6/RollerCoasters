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

*************************************************************************/
#pragma once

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
} // namespace ClassicFrame
