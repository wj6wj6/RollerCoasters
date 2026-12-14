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
} // namespace RenderPlan
