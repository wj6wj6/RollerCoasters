/************************************************************************
     File:        StormIsle.h

     Comment:     The lighthouse island of Light the Archipelago: its shape in
                  its own coordinates (the middle at 0, 0) and where on it
                  things stand. LandStorm.cpp builds its blocks into a grid of
                  its own; Archipelago.h says where in the sea it lies.

*************************************************************************/
#pragma once

namespace StormIsle
{
// No land lies further than this from the middle.
const float kReach = 175.0f;

// The lighthouse on its crag, away from where the track comes ashore, and
// the old station below it, looking over the sea to the home island.
const float kTowerX = -36.25f, kTowerZ = 38.75f;
const float kStationX = 18.75f, kStationZ = -16.25f;
const float kStationY = 15.0f; // the level ground there
const float kStationFlat = 17.0f;
// The lamp room's middle (world units over the sea's zero).
const float kLampY = 106.25f;

// Distance from the shore: positive on land.
float inland(float x, float z);
// How high the ground is, before it is cut into blocks.
float ground(float x, float z);
// How high the sea bed is round it: the same terraces as round the home island
// (Sea::seaBedTop), down to the deep bed; 0 under the island.
float bed(float x, float z);
// How much of it is the crag's bare rock, 0..1.
float rock(float x, float z);

const char *buildStamp();
} // namespace StormIsle
