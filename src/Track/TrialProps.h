/************************************************************************
     File:        TrialProps.h

     Comment:     What stands and flies about in a track trial (TrialGame.h)
                  besides the train: the crystals to pick up, turning, and the
                  sparks of one just taken, the chequered arch where the
                  stretch ends, the dust where the train hit something and the
                  confetti of a ride that made it. All of it is boxes the
                  train is drawn with (TrainModel::Prop), so OpenGL and Vulkan
                  show the same.

*************************************************************************/
#pragma once

#include <vector>

#include "TrainModel.h"
#include "TrialGame.h"

namespace TrialProps
{

// time: the scene's clock, for what turns; taken: seconds since each of the
// game's crystals was picked up (negative: it is still there).
std::vector<TrainModel::Prop> boxes(const TrialGame &game, float time,
                                    const std::vector<float> &taken);

} // namespace TrialProps
