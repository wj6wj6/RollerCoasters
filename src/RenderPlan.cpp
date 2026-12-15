/************************************************************************
     File:        RenderPlan.cpp

     Comment:     See RenderPlan.h.

*************************************************************************/
#include "RenderPlan.h"

#include "GraphicsSettings.h"

namespace RenderPlan
{
Shadows shadows(int level)
{
    // Off; Low: one small map, near the camera only; Medium: both, the
    // coarse one as fine as the near one; High: the coarse one twice as
    // fine (the picture before the levels); Ultra: the near one too.
    static const Shadows kLevels[GraphicsSettings::kShadowLevels] = {
        {false, 0, 0}, {true, 1024, 0}, {true, 2048, 2048}, {true, 2048, 4096}, {true, 4096, 4096}};
    if (level < 0 || level >= GraphicsSettings::kShadowLevels)
        level = GraphicsSettings::ShadowsHigh;
    return kLevels[level];
}

WaterReflections waterReflections(int level)
{
    // Off: the sky alone; Low: the scene mirrored at an eighth of the
    // window a side; Medium: a quarter; High: a quarter and traced on
    // screen too (the picture before the levels, ADR 0031); Ultra: half (as
    // before ADR 0031) and traced.
    static const WaterReflections kLevels[GraphicsSettings::kLevels] = {
        {false, 4, false}, {true, 8, false}, {true, 4, false}, {true, 4, true}, {true, 2, true}};
    if (level < 0 || level >= GraphicsSettings::kLevels)
        level = GraphicsSettings::LevelHigh;
    return kLevels[level];
}

Underwater underwater(bool fancy)
{
    Underwater plan;
    plan.shaftSteps = fancy ? 40 : 16;
    return plan;
}
} // namespace RenderPlan
