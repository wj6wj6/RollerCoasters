// Video Settings levels (src/RenderPlan.*, docs/adr/0032 phase 3), without
// a graphics card: the shadow maps' sizes at each Shadows level, from Off
// to Ultra, each level drawing at least as much as the one below; a level
// this version does not know draws as High; the shared plan (SunLight::
// plan) works with every level's sizes; the levels' names, how
// data/options.txt and --shadows read them ("on", from before the levels,
// keeps the preset's level), and what the presets give.
#include "AppControl.h"
#include "GraphicsSettings.h"
#include "RenderPlan.h"
#include "SavedOptions.h"
#include "SunLight.h"

#include <cstdio>
#include <string>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

using G = GraphicsSettings;
using Preset = G::Preset;

bool same(const RenderPlan::Shadows &a, bool on, int fine, int far)
{
    return a.on == on && a.fineSize == fine && a.farSize == far;
}
} // namespace

int main()
{
    // the table
    expect(same(RenderPlan::shadows(G::ShadowsOff), false, 0, 0), "Off: no maps drawn");
    expect(same(RenderPlan::shadows(G::ShadowsLow), true, 1024, 0),
           "Low: a 1024 fine map, no coarse one (shadows fade out past it)");
    expect(same(RenderPlan::shadows(G::ShadowsMedium), true, 2048, 2048),
           "Medium: 2048 fine, 2048 coarse");
    expect(same(RenderPlan::shadows(G::ShadowsHigh), true, 2048, 4096),
           "High: 2048 fine, 4096 coarse (the sizes before the levels)");
    expect(same(RenderPlan::shadows(G::ShadowsUltra), true, 4096, 4096),
           "Ultra: 4096 fine, 4096 coarse");
    bool rising = true;
    for (int level = 1; level < G::kShadowLevels; ++level)
    {
        const RenderPlan::Shadows below = RenderPlan::shadows(level - 1);
        const RenderPlan::Shadows here = RenderPlan::shadows(level);
        rising = rising && here.fineSize >= below.fineSize && here.farSize >= below.farSize &&
                 here.fineSize * here.fineSize + here.farSize * here.farSize >
                     below.fineSize * below.fineSize + below.farSize * below.farSize;
    }
    expect(rising, "each level draws more texels than the one below, never fewer in a map");
    expect(same(RenderPlan::shadows(-1), true, 2048, 4096) &&
               same(RenderPlan::shadows(G::kShadowLevels), true, 2048, 4096),
           "a level this version does not know draws as High");

    // the shared plan at each level's sizes: a coarse map only where there is one
    bool planned = true;
    for (int level = G::ShadowsLow; level < G::kShadowLevels; ++level)
    {
        const RenderPlan::Shadows sizes = RenderPlan::shadows(level);
        LightingFrame frame;
        frame.shadows = true;
        frame.timeOfDay = 12.0f;
        FarShadowState farState;
        SunLight::Plan plan;
        SunLight::plan(frame, sizes.fineSize, sizes.farSize, farState, plan, false);
        const float texel = 1.0f / static_cast<float>(sizes.fineSize);
        planned = planned && plan.fine.texel > texel * 0.999f && plan.fine.texel < texel * 1.001f &&
                  (sizes.farSize > 0 || !plan.farUsed);
    }
    expect(planned,
           "SunLight::plan sizes the fine map's texels by the level; Low has no coarse one");

    // the names
    bool named = true;
    for (int level = 0; level < G::kShadowLevels; ++level)
    {
        int read = -1;
        std::string lower = G::shadowName(level);
        for (char &c : lower)
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        named = named && G::shadowsFromName(lower, read) && read == level;
    }
    int on = -1, unknown = G::ShadowsLow;
    expect(named && G::shadowsFromName("on", on) && on == G::ShadowsHigh &&
               !G::shadowsFromName("maybe", unknown) && unknown == G::ShadowsLow,
           "each level reads back from its name; on is High; an unknown one is refused");
    expect(std::string(G::shadowName(G::ShadowsOff)) == "Off" &&
               std::string(G::shadowName(G::ShadowsUltra)) == "Ultra" &&
               std::string(G::shadowName(9)) == "?",
           "the names on the button");

    // the presets
    G classic, low, medium, high;
    classic.apply(Preset::Classic);
    low.apply(Preset::Low);
    medium.apply(Preset::Medium);
    high.apply(Preset::High);
    expect(classic.shadowsOn() && low.shadows == G::ShadowsOff &&
               medium.shadows == G::ShadowsMedium && high.shadows == G::ShadowsHigh,
           "presets: Classic on, Low Off, Medium Medium, High High");
    G ultraShadows = high;
    ultraShadows.shadows = G::ShadowsUltra;
    ultraShadows.detailChanged();
    expect(ultraShadows.preset == Preset::Custom, "Ultra shadows on High: Custom");
    G classicLow = classic;
    classicLow.shadows = G::ShadowsLow;
    classicLow.detailChanged();
    expect(classicLow.preset == Preset::Classic,
           "Classic's planar shadows are only on or off: any level is Classic");

    // data/options.txt
    SavedOptions ultra;
    ultra.load(ultraShadows.preset == Preset::Custom ? "graphics:custom\nshadows:ultra\n" : "");
    expect(ultra.graphics.shadows == G::ShadowsUltra && ultraShadows.lines()[2] == "shadows:ultra",
           "saved as shadows:ultra and read back");
    SavedOptions oldMedium, oldHigh, oldOff;
    oldMedium.load("graphics:medium\nlighting:shader\nshadows:on\nbloom:on\nssao:off\n"
                   "blockReflections:sky\n");
    oldHigh.load("graphics:custom\nlighting:shader\nshadows:on\nbloom:off\n");
    oldOff.load("graphics:low\nshadows:on\n");
    expect(oldMedium.graphics.shadows == G::ShadowsMedium &&
               oldMedium.graphics.preset == Preset::Medium,
           "shadows:on saved before the levels keeps the preset's level (Medium stays Medium)");
    expect(oldHigh.graphics.shadows == G::ShadowsHigh && oldOff.graphics.shadows == G::ShadowsHigh,
           "... and is High where the preset gave none");

    // --shadows
    AppControl::Options options;
    std::string error;
    const char *const lowArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--shadows", "low"};
    const char *const onArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--shadows", "on"};
    const char *const badArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--shadows", "max"};
    const char *const noArgs[] = {"RollerCoasters", "--screenshot", "a.png"};
    AppControl::Options onOptions, noOptions, badOptions;
    expect(AppControl::parse(5, lowArgs, options, error) && options.shadows == G::ShadowsLow &&
               AppControl::parse(5, onArgs, onOptions, error) &&
               onOptions.shadows == G::ShadowsHigh,
           "--shadows low, and on as High");
    expect(AppControl::parse(3, noArgs, noOptions, error) && noOptions.shadows < 0 &&
               !AppControl::parse(5, badArgs, badOptions, error),
           "without --shadows the level is kept; an unknown one is refused");

    std::printf("%s\n", failures == 0 ? "RenderPlanCheck passed" : "RenderPlanCheck FAILED");
    return failures == 0 ? 0 : 1;
}
