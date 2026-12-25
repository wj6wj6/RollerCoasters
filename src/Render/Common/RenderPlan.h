/************************************************************************
     File:        RenderPlan.h

     Comment:     How much each Video Settings level draws (docs/adr/0032,
                  phase 3): the sizes, counts and passes behind a detail's
                  level (Shadows, Water Reflections, Underwater, SSAO,
                  Particles, Clouds),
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
// The maps a renderer keeps for Lighting (Shader or Classic) and a Shadows
// level: Classic's shadows are planar and need none, so Off's small ones
// there (Vulkan keeps its sun's maps in Classic too; phase 4's review).
Shadows shadowMaps(bool lighting, int level);

// The sea's reflections at a Water Reflections level: whether the scene is
// drawn mirrored (else the sea mirrors the sky alone, worked out per pixel),
// at what share of the window a side (SeaPlan::reflectionSize), and whether
// the water traces what is on screen in it too (screen space reflections:
// the sea's near-field, the ponds' banks; and the rain's puddles and wet
// walls, which without it mirror the sky alone).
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

// Ambient occlusion at an SSAO level: how many points each pixel probes
// in the hemisphere over it (at half size, then blurred); 0 when off.
// High's 16 is the picture before the levels.
struct Ssao
{
    bool on = true;
    int samples = 16;
};
constexpr int kMostSsaoSamples = 24; // (the shader's loop bound)
Ssao ssao(int level);

// The particles at a Particles level (GraphicsSettings::Particles): the
// share of the rain's streaks and of the specks and bubbles under the
// water drawn, 1 all of them.
struct Particles
{
    float share = 1.0f;
};
Particles particles(int level);
// `count` of them at that share, at least 1 of a count above 0
int particleCount(int count, const Particles &plan);

// The clouds at a Clouds level (GraphicsSettings::Clouds): drawn in the
// sky (and in the mirrored picture, which draws the sky again), finely
// (5 octaves and 3 steps towards the light: Fancy, the picture before the
// levels) or plainly (3 octaves and one step); their shadows on the ground
// and the sea with them. The sky the water and the wet ground work out
// themselves (past the mirrored picture's edge, in puddles) was always
// plain and stays so. The shaders' cloud quality (skyClouds()): -1 none,
// 0 plain, 1 fine.
struct Clouds
{
    bool drawn = true;
    bool fine = true;
    int skyQuality() const
    {
        return drawn ? (fine ? 1 : 0) : -1;
    }
    int workedOutQuality() const // the water's and wet ground's own sky: plain
    {
        return drawn ? 0 : -1;
    }
};
Clouds clouds(int level);

// Render Scale (GraphicsSettings::renderScale): the side of the shader
// path's 3D picture for a window side `size`, at `percent` of it (rounded,
// at least 1; a percent outside 1..100 draws the window's size). The tone
// map stretches it over the window; the interface is drawn at full size.
int renderSize(int size, int percent);
} // namespace RenderPlan
