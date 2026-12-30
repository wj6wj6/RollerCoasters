/************************************************************************
     File:        RelicShapes.h

     Comment:     What was left behind where nobody walks (Expedition::Relic),
                  each as a thing of its own that is gone once it is taken; and
                  the great bell of the clock tower with the rope that swings
                  it.

                  Their shapes lie among the train's, as MachineShapes' do, and
                  are drawn as its Parts: in the shadows and the reflections too.

                  No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <vector>

#include "TrainModel.h"
#include "Utilities/Pnt3f.H"

namespace Expedition
{
class Album;
}

namespace RelicShapes
{
// The shapes, after those of the machines (TrainModel.cpp does this).
void make(std::vector<TrainModel::Vertex> &vertices);

struct State
{
    const Expedition::Album *album = nullptr; // null: none of them, only the bell
    float time = 0.0f;
    float swing = 0.0f; // of the bell, radians
    float pull = 0.0f;  // of its rope, 0 to 1
    Pnt3f eye;          // what is far from there is left out
};
void parts(const State &state, std::vector<TrainModel::Part> &out);

// The floor under the bell, where its rope hangs.
Pnt3f rope();
constexpr float kPulls = 1.5f; // units the rope comes down
} // namespace RelicShapes
