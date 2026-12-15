/************************************************************************
     File:        RenderPlan.h

     Comment:     How much each Video Settings level draws (docs/adr/0032,
                  phase 3): the sizes, counts and passes behind a detail's
                  level (Shadows, Water Reflections, Underwater),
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

// The sea's reflections at a Water Reflections level: whether the scene is
// drawn mirrored (else the sea mirrors the sky alone, worked out per pixel),
// at what share of the window a side (SeaPlan::reflectionSize), and whether
// the water traces what is on screen in it too (screen space reflections:
// the sea's near-field, the ponds' banks).
struct WaterReflections
{
    bool mirror = true;
    int divisor = 4;
    bool screenSpace = true;
};
WaterReflections waterReflections(int level);

// Under the water: Fancy marches the light shafts 40 steps along each ray,
// Fast 16 (the same maps, half size and blur, so the water keeps its glow:
// the shafts carry all the light scattered in the water, and with none the
// view went dark).
struct Underwater
{
    int shaftSteps = 40; // steps along each ray through the light shafts
};
Underwater underwater(bool fancy);
} // namespace RenderPlan
