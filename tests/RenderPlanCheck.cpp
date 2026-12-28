// Video Settings levels (src/Render/Common/RenderPlan.*, docs/adr/0032 phase 3), without
// a graphics card: the shadow maps' sizes at each Shadows level, from Off
// to Ultra, each level drawing at least as much as the one below; a level
// this version does not know draws as High; the shared plan (SunLight::
// plan) works with every level's sizes; the levels' names, how
// data/options.txt and --shadows read them ("on", from before the levels,
// keeps the preset's level), and what the presets give. Phase 3b: Water
// Reflections at each level (the mirrored picture drawn or not, its share of
// the window, traced or not), Underwater Fast and Fancy (shaft steps), their
// lines and --water-reflections / --underwater. Phase 3c: SSAO at each level
// (points probed), Particles (the share drawn, counts rounded and never 0)
// and Clouds (drawn, fine or plain, in the sky and in the reflections), their
// presets, lines (ssao:on from before the levels) and --ssao / --particles /
// --clouds. Phase 3d: the Ultra preset (every level at its finest), the
// Render Scale's sizes, its line, F3 and --render-scale; the presets leave
// it as it is.
#include "AppControl.h"
#include "Expect.h"
#include "GraphicsSettings.h"
#include "RenderPlan.h"
#include "SavedOptions.h"
#include "SeaPlan.h"
#include "SunLight.h"
#include <cmath>

#include <cstdio>
#include <string>

namespace
{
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
    expect(same(RenderPlan::shadows(G::ShadowsOff), false, 1024, 0),
           "Off: no maps drawn, and the maps kept as small as Low's (phase 4: High's took "
           "some 90 MB)");
    expect(same(RenderPlan::shadows(G::ShadowsLow), true, 1024, 0),
           "Low: a 1024 fine map, no coarse one (shadows fade out past it)");
    expect(same(RenderPlan::shadows(G::ShadowsMedium), true, 1024, 2048),
           "Medium: 1024 fine (the map drawn every frame), 2048 coarse (phase 4)");
    expect(same(RenderPlan::shadows(G::ShadowsHigh), true, 2048, 4096),
           "High: 2048 fine, 4096 coarse (the sizes before the levels)");
    expect(same(RenderPlan::shadows(G::ShadowsUltra), true, 4096, 4096),
           "Ultra: 4096 fine, 4096 coarse");
    bool rising = true;
    for (int level = G::ShadowsMedium; level < G::kShadowLevels; ++level)
    {
        const RenderPlan::Shadows below = RenderPlan::shadows(level - 1);
        const RenderPlan::Shadows here = RenderPlan::shadows(level);
        rising = rising && here.fineSize >= below.fineSize && here.farSize >= below.farSize &&
                 here.fineSize * here.fineSize + here.farSize * here.farSize >
                     below.fineSize * below.fineSize + below.farSize * below.farSize;
    }
    expect(rising, "from Low up, each level draws more texels than the one below, never "
                   "fewer in a map");
    expect(same(RenderPlan::shadows(-1), true, 2048, 4096) &&
               same(RenderPlan::shadows(G::kShadowLevels), true, 2048, 4096),
           "a level this version does not know draws as High");
    expect(same(RenderPlan::shadowMaps(true, G::ShadowsHigh), true, 2048, 4096) &&
               same(RenderPlan::shadowMaps(false, G::ShadowsHigh), false, 1024, 0) &&
               same(RenderPlan::shadowMaps(false, G::ShadowsUltra), false, 1024, 0),
           "the maps kept: the level's with Lighting Shader, Off's small ones with Classic "
           "(planar shadows, no maps)");

    // Water Reflections (phase 3b)
    const RenderPlan::WaterReflections off = RenderPlan::waterReflections(G::LevelOff),
                                       lowR = RenderPlan::waterReflections(G::LevelLow),
                                       mediumR = RenderPlan::waterReflections(G::LevelMedium),
                                       highR = RenderPlan::waterReflections(G::LevelHigh),
                                       ultraR = RenderPlan::waterReflections(G::LevelUltra);
    expect(!off.mirror && !off.screenSpace, "Water Reflections Off: the sky alone");
    expect(lowR.mirror && lowR.divisor == 8 && !lowR.screenSpace,
           "Low: the world mirrored at an eighth of the window, nothing traced");
    expect(mediumR.mirror && mediumR.divisor == 4 && !mediumR.screenSpace,
           "Medium: a quarter, nothing traced");
    expect(highR.mirror && highR.divisor == 4 && highR.screenSpace,
           "High: a quarter and traced on screen (the picture before the levels)");
    expect(ultraR.mirror && ultraR.divisor == 2 && ultraR.screenSpace,
           "Ultra: half the window (as before ADR 0031) and traced");
    const RenderPlan::WaterReflections unknownR = RenderPlan::waterReflections(7);
    expect(unknownR.mirror && unknownR.divisor == 4 && unknownR.screenSpace,
           "a Water Reflections level this version does not know draws as High");
    expect(SeaPlan::reflectionSize(1475) == SeaPlan::quarterSize(1475) &&
               SeaPlan::reflectionSize(1475, 4) == 369 && SeaPlan::reflectionSize(1475, 8) == 185 &&
               SeaPlan::reflectionSize(1475, 2) == 738 && SeaPlan::reflectionSize(1, 8) == 1 &&
               SeaPlan::reflectionSize(900, 0) == 225,
           "the mirrored picture's size: a share of the window, rounded up, at least 1");
    expect(RenderPlan::underwater(true).shaftSteps == 40 &&
               RenderPlan::underwater(false).shaftSteps == 16,
           "Underwater: Fancy marches the light shafts 40 steps, Fast 16");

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

    {
        LightingFrame frame;
        FarShadowState cache;
        SunLight::Plan plan;
        const auto sample = [&](float cue) {
            frame.guideCue = cue;
            SunLight::plan(frame, 1024, 0, cache, plan, false);
            return plan.guideColor[0];
        };
        expect(sample(3) > 0 && plan.guideColor[0] > plan.guideColor[2], "warm guide at departure");
        expect(sample(82.5f) > 0 && plan.guideColor[2] > plan.guideColor[0],
               "whale gives cyan light");
        expect(sample(94.5f) == 0 && sample(96.f) > 0, "blackout and relighting");
        expect(sample(120) == 0 && sample(-1) == 0, "no residual guide after a ride");
        frame.timeOfDay = 18.45f;
        sample(-1);
        const float manual = plan.sky.dusk;
        sample(104);
        const float early = plan.sky.dusk;
        const float warm = plan.sky.horizon[0];
        sample(119);
        expect(manual > early && early > plan.sky.dusk && warm > plan.sky.horizon[0] &&
                   plan.sky.zenith[2] > plan.sky.zenith[0] &&
                   plan.fogColor[2] == plan.sky.horizon[2],
               "bay cools toward the finale with matching haze");
        sample(104);
        expect(plan.sky.dusk == early, "seeking restores the sunset");
        sample(120);
        const float quiet = plan.skyAmbient[0];
        const float moon = plan.sky.lightColor[0];
        sample(119.44f);
        expect(plan.skyAmbient[0] > quiet + 0.06f && plan.skyAmbient[0] < quiet + 0.16f &&
                   plan.sky.lightColor[0] == moon && plan.sky.horizon[2] == plan.fogColor[2],
               "overlapping gold and white shells light the bay without moving moonlight");
        sample(119.99f);
        expect(std::fabs(plan.skyAmbient[0] - quiet) < 0.001f,
               "no residual fireworks on the held final frame");
        frame.rain = 1.f;
        sample(119);
        expect(plan.sky.dusk == manual, "no extra sunset tint in full rain");
    }
    // the names
    const GraphicsDetail &shadowsDetail = GraphicsDetail::of(&G::shadows);
    bool named = true;
    for (int level = 0; level < G::kShadowLevels; ++level)
    {
        int read = -1;
        std::string lower = G::shadowName(level);
        for (char &c : lower)
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        named = named && shadowsDetail.readOption(lower, read) && read == level;
    }
    int on = -1, unknown = G::ShadowsLow;
    expect(named && shadowsDetail.readOption("on", on) && on == G::ShadowsHigh &&
               !shadowsDetail.readOption("maybe", unknown) && unknown == G::ShadowsLow,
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
    expect(low.waterReflections == G::LevelOff && !low.underwaterFancy &&
               medium.waterReflections == G::LevelMedium && medium.underwaterFancy &&
               high.waterReflections == G::LevelHigh && high.underwaterFancy,
           "presets: Water Reflections Off (phase 4), Medium, High; Underwater Fast on Low only");
    G fastHigh = high;
    fastHigh.underwaterFancy = false;
    fastHigh.detailChanged();
    G classicWater = classic;
    classicWater.waterReflections = G::LevelOff;
    classicWater.underwaterFancy = false;
    classicWater.detailChanged();
    expect(fastHigh.preset == Preset::Custom && classicWater.preset == Preset::Classic,
           "Underwater Fast on High: Custom; Classic does not draw the sea's reflections");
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

    SavedOptions water;
    water.load("graphics:high\nwaterReflections:ultra\nunderwater:fast\n");
    SavedOptions badWater;
    badWater.load("graphics:medium\nwaterReflections:mirror\nunderwater:slow\n");
    expect(water.graphics.waterReflections == G::LevelUltra && !water.graphics.underwaterFancy &&
               water.graphics.preset == Preset::Custom &&
               water.save().find("waterReflections:ultra\n") != std::string::npos &&
               water.save().find("underwater:fast\n") != std::string::npos,
           "waterReflections: and underwater: saved and read back");
    expect(badWater.graphics.waterReflections == G::LevelMedium &&
               badWater.graphics.underwaterFancy && badWater.graphics.preset == Preset::Medium,
           "values this version does not know leave the preset's");
    const std::string f3 = fastHigh.summary();
    expect(f3.find("high water reflections") != std::string::npos &&
               f3.find("fast underwater") != std::string::npos &&
               high.summary().find("underwater") == std::string::npos,
           "F3: the water reflections' level, and Fast underwater when it is");

    // --shadows
    AppControl::Options options;
    std::string error;
    const char *const lowArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--shadows", "low"};
    const char *const onArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--shadows", "on"};
    const char *const badArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--shadows", "max"};
    const char *const noArgs[] = {"RollerCoasters", "--screenshot", "a.png"};
    AppControl::Options onOptions, noOptions, badOptions;
    expect(AppControl::parse(5, lowArgs, options, error) &&
               options.video.get(&G::shadows) == G::ShadowsLow &&
               AppControl::parse(5, onArgs, onOptions, error) &&
               onOptions.video.get(&G::shadows) == G::ShadowsHigh,
           "--shadows low, and on as High");
    expect(AppControl::parse(3, noArgs, noOptions, error) && noOptions.video.get(&G::shadows) < 0 &&
               !AppControl::parse(5, badArgs, badOptions, error),
           "without --shadows the level is kept; an unknown one is refused");

    // --water-reflections and --underwater
    const char *const waterArgs[] = {
        "RollerCoasters", "--screenshot",        "a.png", "--underwater",
        "fast",           "--water-reflections", "off"};
    const char *const badWaterArgs[] = {"RollerCoasters", "--screenshot", "a.png",
                                        "--water-reflections", "on"};
    const char *const badUnderArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--underwater",
                                        "slow"};
    AppControl::Options waterOptions, badWaterOptions, badUnderOptions;
    expect(AppControl::parse(7, waterArgs, waterOptions, error) &&
               waterOptions.video.get(&G::waterReflections) == G::LevelOff &&
               waterOptions.video.get(&G::underwaterFancy) == 0 &&
               noOptions.video.get(&G::waterReflections) < 0 &&
               noOptions.video.get(&G::underwaterFancy) < 0,
           "--water-reflections off and --underwater fast; without them both are kept");
    expect(!AppControl::parse(5, badWaterArgs, badWaterOptions, error) &&
               !AppControl::parse(5, badUnderArgs, badUnderOptions, error),
           "--water-reflections on and --underwater slow are refused");

    // Phase 3c: SSAO, Particles and Clouds
    const RenderPlan::Ssao ssaoOff = RenderPlan::ssao(G::LevelOff),
                           ssaoLow = RenderPlan::ssao(G::LevelLow),
                           ssaoMedium = RenderPlan::ssao(G::LevelMedium),
                           ssaoHigh = RenderPlan::ssao(G::LevelHigh),
                           ssaoUltra = RenderPlan::ssao(G::LevelUltra),
                           ssaoUnknown = RenderPlan::ssao(9);
    expect(!ssaoOff.on && ssaoLow.on && ssaoLow.samples == 8 && ssaoMedium.samples == 12 &&
               ssaoHigh.samples == 16 && ssaoUltra.samples == RenderPlan::kMostSsaoSamples &&
               ssaoUnknown.on && ssaoUnknown.samples == 16,
           "SSAO: Off none; Low 8 points, Medium 12, High 16 (as before), Ultra 24; unknown High");
    const RenderPlan::Particles minimal = RenderPlan::particles(G::ParticlesMinimal),
                                decreased = RenderPlan::particles(G::ParticlesDecreased),
                                all = RenderPlan::particles(G::ParticlesAll),
                                unknownP = RenderPlan::particles(-3);
    expect(RenderPlan::particleCount(600, all) == 600 &&
               RenderPlan::particleCount(600, decreased) == 300 &&
               RenderPlan::particleCount(600, minimal) == 150 &&
               RenderPlan::particleCount(600, unknownP) == 600,
           "Particles: All every one, Decreased half, Minimal a quarter; unknown All");
    expect(RenderPlan::particleCount(1, minimal) == 1 && RenderPlan::particleCount(0, all) == 0 &&
               RenderPlan::particleCount(7, decreased) == 4,
           "... rounded, at least 1 of some, none of none");
    const RenderPlan::Clouds cloudsOff = RenderPlan::clouds(G::CloudsOff),
                             cloudsFast = RenderPlan::clouds(G::CloudsFast),
                             cloudsFancy = RenderPlan::clouds(G::CloudsFancy),
                             cloudsUnknown = RenderPlan::clouds(5);
    expect(!cloudsOff.drawn && cloudsOff.skyQuality() == -1 && cloudsOff.workedOutQuality() == -1 &&
               cloudsFast.skyQuality() == 0 && cloudsFast.workedOutQuality() == 0 &&
               cloudsFancy.skyQuality() == 1 && cloudsFancy.workedOutQuality() == 0 &&
               cloudsUnknown.skyQuality() == 1,
           "Clouds: Off none (nor their shadows), Fast plain, Fancy fine in the sky; "
           "the water's own sky plain");
    expect(!low.ssaoOn() && low.particles == G::ParticlesDecreased && low.clouds == G::CloudsFast &&
               !medium.ssaoOn() && medium.particles == G::ParticlesAll &&
               medium.clouds == G::CloudsFancy && high.ssao == G::LevelHigh &&
               high.particles == G::ParticlesAll && high.clouds == G::CloudsFancy,
           "presets: Low no SSAO, Decreased, Fast; Medium no SSAO, All, Fancy; High High SSAO");
    G classicDetails = classic;
    classicDetails.ssao = G::LevelUltra;
    classicDetails.clouds = G::CloudsOff;
    classicDetails.detailChanged();
    G classicRain = classic; // (phase 3e: Classic's rain is as many streaks as Particles leaves)
    classicRain.particles = G::ParticlesMinimal;
    classicRain.detailChanged();
    G ultraSsao = high;
    ultraSsao.ssao = G::LevelUltra;
    ultraSsao.detailChanged();
    expect(classicDetails.preset == Preset::Classic && classicRain.preset == Preset::Custom &&
               ultraSsao.preset == Preset::Custom,
           "Classic draws no SSAO or clouds, but its rain's particles count; Ultra SSAO on "
           "High: Custom");
    SavedOptions effects, oldSsaoOn, oldSsaoOnLow, badEffects;
    effects.load("graphics:high\nssao:ultra\nparticles:minimal\nclouds:off\n");
    oldSsaoOn.load("graphics:custom\nlighting:shader\nssao:on\n");
    oldSsaoOnLow.load("graphics:low\nssao:on\n");
    badEffects.load("graphics:medium\nssao:maybe\nparticles:lots\nclouds:thick\n");
    expect(effects.graphics.ssao == G::LevelUltra &&
               effects.graphics.particles == G::ParticlesMinimal &&
               effects.graphics.clouds == G::CloudsOff &&
               effects.save().find("ssao:ultra\n") != std::string::npos &&
               effects.save().find("particles:minimal\n") != std::string::npos &&
               effects.save().find("clouds:off\n") != std::string::npos,
           "ssao:, particles: and clouds: saved and read back");
    expect(oldSsaoOn.graphics.ssao == G::LevelHigh && oldSsaoOnLow.graphics.ssao == G::LevelHigh &&
               oldMedium.graphics.ssao == G::LevelOff,
           "ssao:on and ssao:off from before the levels: High (as it drew) and Off");
    expect(badEffects.graphics == medium, "values this version does not know leave the preset's");
    const std::string effectsF3 = effects.graphics.summary();
    expect(effectsF3.find("ultra SSAO") != std::string::npos &&
               effectsF3.find("minimal particles") != std::string::npos &&
               effectsF3.find("no clouds") != std::string::npos &&
               high.summary().find("particles") == std::string::npos &&
               high.summary().find("clouds") == std::string::npos,
           "F3: the SSAO's level, and Particles and Clouds when below the most");
    const char *const effectArgs[] = {"RollerCoasters", "--screenshot", "a.png",    "--ssao", "low",
                                      "--particles",    "decreased",    "--clouds", "fast"};
    const char *const badSsaoArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--ssao", "on"};
    const char *const badParticleArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--particles",
                                           "some"};
    const char *const badCloudArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--clouds",
                                        "on"};
    AppControl::Options effectOptions, badSsao, badParticles, badClouds;
    expect(AppControl::parse(9, effectArgs, effectOptions, error) &&
               effectOptions.video.get(&G::ssao) == G::LevelLow &&
               effectOptions.video.get(&G::particles) == G::ParticlesDecreased &&
               effectOptions.video.get(&G::clouds) == G::CloudsFast &&
               noOptions.video.get(&G::ssao) < 0 && noOptions.video.get(&G::particles) < 0 &&
               noOptions.video.get(&G::clouds) < 0,
           "--ssao low --particles decreased --clouds fast; without them all are kept");
    expect(!AppControl::parse(5, badSsaoArgs, badSsao, error) &&
               !AppControl::parse(5, badParticleArgs, badParticles, error) &&
               !AppControl::parse(5, badCloudArgs, badClouds, error),
           "--ssao on, --particles some and --clouds on are refused");

    // Phase 3d: Ultra and the Render Scale
    G ultraPreset;
    ultraPreset.apply(Preset::Ultra);
    expect(ultraPreset.lighting && ultraPreset.shadows == G::ShadowsUltra &&
               ultraPreset.waterReflections == G::LevelUltra && ultraPreset.ssao == G::LevelUltra &&
               ultraPreset.bloom && ultraPreset.godRays && ultraPreset.blockReflections == 2 &&
               ultraPreset.underwaterFancy && ultraPreset.particles == G::ParticlesAll &&
               ultraPreset.clouds == G::CloudsFancy && ultraPreset.match() == Preset::Ultra,
           "Ultra: High with Shadows, Water Reflections and SSAO at Ultra");
    G highUltra = high;
    highUltra.shadows = highUltra.waterReflections = highUltra.ssao = G::LevelUltra;
    highUltra.detailChanged();
    expect(highUltra.preset == Preset::Ultra, "... High with those three at Ultra is Ultra");
    expect(RenderPlan::renderSize(1475, 100) == 1475 && RenderPlan::renderSize(1475, 50) == 738 &&
               RenderPlan::renderSize(900, 90) == 810 && RenderPlan::renderSize(1, 50) == 1 &&
               RenderPlan::renderSize(900, 0) == 900 && RenderPlan::renderSize(900, 150) == 900 &&
               RenderPlan::renderSize(0, 50) == 1,
           "Render Scale: the window's side at that share, rounded, at least 1; "
           "outside 1..99 the window's");
    G scaled = high;
    scaled.renderScale = 70;
    bool kept = true;
    for (int i = 0; i < G::kPresets; ++i)
    {
        scaled.apply(static_cast<Preset>(i));
        kept = kept && scaled.renderScale == 70 && scaled.match() == static_cast<Preset>(i);
    }
    expect(kept, "the presets leave the Render Scale as it is");
    SavedOptions scaledFile, oddScale;
    scaledFile.load("graphics:ultra\nrenderScale:60\n");
    oddScale.load("graphics:high\nrenderScale:55\n");
    expect(scaledFile.graphics.preset == Preset::Ultra && scaledFile.graphics.renderScale == 60 &&
               scaledFile.save().find("renderScale:60\n") != std::string::npos &&
               scaledFile.save().find("graphics:ultra\n") != std::string::npos &&
               oddScale.graphics.renderScale == 100,
           "graphics:ultra and renderScale: saved and read back; 55% is not a step");
    expect(scaledFile.graphics.summary().find("60% render scale") != std::string::npos &&
               high.summary().find("render scale") == std::string::npos,
           "F3: the Render Scale when below 100%");
    const char *const scaleArgs[] = {
        "RollerCoasters", "--screenshot", "a.png", "--render-scale", "80", "--graphics", "ultra"};
    const char *const badScaleArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--render-scale",
                                        "45"};
    const char *const wordScaleArgs[] = {"RollerCoasters", "--screenshot", "a.png",
                                         "--render-scale", "half"};
    AppControl::Options scaleOptions, badScale, wordScale;
    expect(AppControl::parse(7, scaleArgs, scaleOptions, error) &&
               scaleOptions.video.get(&G::renderScale) == 80 &&
               scaleOptions.graphics == static_cast<int>(Preset::Ultra) &&
               noOptions.video.get(&G::renderScale) < 0,
           "--render-scale 80 and --graphics ultra; without it the scale is kept");
    expect(!AppControl::parse(5, badScaleArgs, badScale, error) &&
               !AppControl::parse(5, wordScaleArgs, wordScale, error),
           "--render-scale 45 and half are refused");

    std::printf("%s\n", failures == 0 ? "RenderPlanCheck passed" : "RenderPlanCheck FAILED");
    return failures == 0 ? 0 : 1;
}
