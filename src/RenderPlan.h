/************************************************************************
     File:        RenderPlan.h

     Comment:     How much each Video Settings level draws (docs/adr/0032,
                  phase 3): the sizes and counts behind a detail's level,
                  worked out once here for both renderers, as SeaPlan
                  works out the sea's (ADR 0022). OpenGL (AdvancedLighting)
                  and Vulkan (VulkanSun) only make their pictures that
                  size; RenderPlanCheck tests the table without a card.

*************************************************************************/
#pragma once

namespace RenderPlan
{
// The sun's shadow maps at a Shadows level (GraphicsSettings::Shadows):
// the fine one round the camera and the coarse one round it, in texels a
// side; farSize 0 when there is no coarse one (the shadows fade out past
// the fine one, as on a card that cannot make it).
struct Shadows
{
    bool on = false;
    int fineSize = 0;
    int farSize = 0;
};
Shadows shadows(int level);
} // namespace RenderPlan
