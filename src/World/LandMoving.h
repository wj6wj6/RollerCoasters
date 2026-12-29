#pragma once

#include "LandWorld.h"

namespace Land
{
// The animated island has one windmill. Its clock can stop independently
// of the animals, particles and balloons.
void movingPacked(const LandWorld::Moving &moving, float time, LandWorld::PackedChunk &out,
                  float show, float millTime);
} // namespace Land
