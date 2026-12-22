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
    // Off: no passes, and the maps as small as Low's (not High's, which
    // would take some 90 MB to draw nothing into); Low: one small map,
    // near the camera only; Medium: Low's near map and a coarse one round
    // it (the near map is the one drawn every frame: at 2048 Medium cost as
    // much as High, phase 4's measurements); High: the near one 2048 and
    // the coarse one 4096 (the picture before the levels); Ultra: the near
    // one 4096 too.
    static const Shadows kLevels[GraphicsSettings::kShadowLevels] = {{false, 1024, 0},
                                                                     {true, 1024, 0},
                                                                     {true, 1024, 2048},
                                                                     {true, 2048, 4096},
                                                                     {true, 4096, 4096}};
    if (level < 0 || level >= GraphicsSettings::kShadowLevels)
        level = GraphicsSettings::ShadowsHigh;
    return kLevels[level];
}

Shadows shadowMaps(bool lighting, int level)
{
    return shadows(lighting ? level : GraphicsSettings::ShadowsOff);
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

Ssao ssao(int level)
{
    // Off; Low 8 points; Medium 12; High 16 (before the levels); Ultra 24
    static const Ssao kLevels[GraphicsSettings::kLevels] = {
        {false, 0}, {true, 8}, {true, 12}, {true, 16}, {true, kMostSsaoSamples}};
    if (level < 0 || level >= GraphicsSettings::kLevels)
        level = GraphicsSettings::LevelHigh;
    return kLevels[level];
}

Particles particles(int level)
{
    // Minimal a quarter, Decreased half, All every one
    static const float kShares[GraphicsSettings::kParticleLevels] = {0.25f, 0.5f, 1.0f};
    if (level < 0 || level >= GraphicsSettings::kParticleLevels)
        level = GraphicsSettings::ParticlesAll;
    Particles plan;
    plan.share = kShares[level];
    return plan;
}

int particleCount(int count, const Particles &plan)
{
    if (count <= 0)
        return 0;
    const float share = plan.share > 0.0f ? (plan.share < 1.0f ? plan.share : 1.0f) : 0.0f;
    const int some = static_cast<int>(static_cast<float>(count) * share + 0.5f);
    return some > 0 ? some : 1;
}

int renderSize(int size, int percent)
{
    if (size <= 0)
        return 1;
    if (percent <= 0 || percent >= 100)
        return size;
    const int scaled = (size * percent + 50) / 100;
    return scaled > 0 ? scaled : 1;
}

Clouds clouds(int level)
{
    if (level < 0 || level >= GraphicsSettings::kCloudLevels)
        level = GraphicsSettings::CloudsFancy;
    Clouds plan;
    plan.drawn = level != GraphicsSettings::CloudsOff;
    plan.fine = level == GraphicsSettings::CloudsFancy;
    return plan;
}
} // namespace RenderPlan
