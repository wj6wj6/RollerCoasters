// Video Settings (src/App/GraphicsSettings.*), without a graphics card: each
// preset sets its details and is recognised again from them, a detail
// changed shows Custom (and the preset again when changed back), the
// headlight and the materials are left by every preset, the lines in
// data/options.txt read back to the same settings (a preset line alone
// gives its details; unknown values leave a setting), the command line's
// --graphics comes before the switches, and the first run's preset.
#include "AppControl.h"
#include "Expect.h"
#include "GraphicsSettings.h"
#include "SavedOptions.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{
using Preset = GraphicsSettings::Preset;

std::string text(const GraphicsSettings &g)
{
    std::string out;
    for (const std::string &line : g.lines())
        out += line + "\n";
    return out;
}
} // namespace

int main()
{
    GraphicsSettings g;
    expect(g.preset == Preset::High && g.match() == Preset::High,
           "the defaults are High, the picture before the presets");
    GraphicsSettings high;
    high.apply(Preset::High);
    expect(high == g, "High's details are the defaults");

    // every preset, from each of the others: its details, found again
    bool allMatch = true, allDiffer = true;
    for (int from = 0; from < GraphicsSettings::kPresets; ++from)
        for (int to = 0; to < GraphicsSettings::kPresets; ++to)
        {
            GraphicsSettings s;
            s.apply(static_cast<Preset>(from));
            s.apply(static_cast<Preset>(to));
            allMatch = allMatch && s.preset == static_cast<Preset>(to) &&
                       s.match() == static_cast<Preset>(to);
            GraphicsSettings other;
            other.apply(static_cast<Preset>(from));
            allDiffer = allDiffer && (from == to) == (other == s);
        }
    expect(allMatch, "a preset applied from any other is recognised from its details");
    expect(allDiffer, "no two presets have the same details");

    GraphicsSettings classic;
    classic.apply(Preset::Classic);
    expect(!classic.lighting && classic.shadowsOn(),
           "Classic: the fixed-function lights, with the flat island's planar shadows");
    GraphicsSettings low;
    low.apply(Preset::Low);
    expect(low.lighting && !low.shadowsOn() && !low.bloom && !low.godRays && !low.ssaoOn() &&
               low.blockReflections == 0,
           "Low: per-pixel light without shadows or effects");
    GraphicsSettings medium;
    medium.apply(Preset::Medium);
    expect(medium.lighting && medium.shadows == GraphicsSettings::ShadowsMedium && medium.bloom &&
               !medium.godRays && !medium.ssaoOn() && medium.blockReflections == 1,
           "Medium: Medium shadows and bloom, blocks mirror the sky");

    // a detail changed: Custom, and the preset again once changed back
    GraphicsSettings s;
    s.ssao = GraphicsSettings::LevelOff;
    s.detailChanged();
    expect(s.preset == Preset::Custom, "a detail changed shows Custom");
    s.ssao = GraphicsSettings::LevelHigh;
    s.detailChanged();
    expect(s.preset == Preset::High, "... and the preset again once changed back");
    s.apply(Preset::Medium);
    s.ssao = GraphicsSettings::LevelHigh;
    s.godRays = true;
    s.blockReflections = 2;
    s.shadows = GraphicsSettings::ShadowsHigh;
    s.waterReflections = GraphicsSettings::LevelHigh;
    s.detailChanged();
    expect(s.preset == Preset::High, "details changed into another preset's show that one");
    GraphicsSettings classicBloom = classic;
    classicBloom.bloom = true;
    classicBloom.godRays = true;
    classicBloom.detailChanged();
    expect(classicBloom.preset == Preset::Classic,
           "Classic does not care what only the shader path draws");
    classicBloom.shadows = GraphicsSettings::ShadowsLow;
    classicBloom.detailChanged();
    expect(classicBloom.preset == Preset::Classic,
           "... nor what level its shadows are: only on or off");
    classicBloom.shadows = GraphicsSettings::ShadowsOff;
    classicBloom.detailChanged();
    expect(classicBloom.preset == Preset::Custom, "... but its shadows count");
    // phase 3e: Classic's rain is as many streaks as Particles leaves
    GraphicsSettings classicRain = classic;
    classicRain.particles = GraphicsSettings::ParticlesMinimal;
    classicRain.detailChanged();
    expect(classicRain.preset == Preset::Custom, "... and its particles, the rain's, count");
    expect(classicRain.summary() == "Graphics: Custom (classic, shadows, minimal particles)",
           "F3 with Classic says fewer particles");

    // the headlight and the materials: no preset changes them
    GraphicsSettings bells;
    bells.headlight = false;
    bells.materials = false;
    bells.rayShadows = bells.rayReflections = bells.rayLight = true; // (ADR 0037)
    bells.pathTracing = true;
    bool kept = true;
    for (int i = 0; i < GraphicsSettings::kPresets; ++i)
    {
        bells.apply(static_cast<Preset>(i));
        kept = kept && !bells.headlight && !bells.materials && bells.rayShadows &&
               bells.rayReflections && bells.rayLight && bells.pathTracing &&
               bells.match() == static_cast<Preset>(i);
    }
    expect(kept, "the presets leave the headlight, the materials and the ray tracing as they are");
    expect(
        !high.rayShadows && !high.rayReflections && !high.rayLight && !high.pathTracing &&
            bells.summary().find(", RT shadows, RT reflections, RT indirect light, path tracing") !=
                std::string::npos,
        "the RT options are off at first; F3 says when they are on");
    bells.shadows = GraphicsSettings::ShadowsOff;
    expect(bells.summary().find("RT shadows") == std::string::npos,
           "... and not without shadows, when they do nothing");
    GraphicsSettings applyCustom = low;
    applyCustom.apply(Preset::Custom);
    expect(applyCustom == low, "applying Custom changes nothing");

    // the names, as the command line and the file write them
    Preset read = Preset::High;
    bool names = true;
    for (int i = 0; i < GraphicsSettings::kPresets; ++i)
        names = names &&
                GraphicsSettings::presetFromName(
                    GraphicsSettings::lowerName(static_cast<Preset>(i)), read) &&
                read == static_cast<Preset>(i);
    expect(names, "each preset's name reads back as that preset");
    expect(!GraphicsSettings::presetFromName("custom", read) &&
               !GraphicsSettings::presetFromName("ultra-max", read) &&
               !GraphicsSettings::presetFromName("High", read),
           "Custom and unknown names are not presets");

    // data/options.txt
    GraphicsSettings custom;
    custom.apply(Preset::Medium);
    custom.ssao = GraphicsSettings::LevelLow;
    custom.headlight = false;
    custom.rayReflections = true;
    custom.rayLight = true;
    custom.pathTracing = true;
    custom.rayShadows = true;
    custom.detailChanged();
    SavedOptions saved;
    expect(!saved.graphicsSaved, "a file not read yet has no Video Settings");
    saved.graphics = custom;
    SavedOptions back;
    back.load(saved.save());
    expect(back.graphicsSaved && back.graphics == custom && back.graphics.preset == Preset::Custom,
           "Custom details are saved and read back as they were");
    expect(text(custom).find("graphics:custom\n") != std::string::npos &&
               text(custom).find("lighting:shader\n") != std::string::npos &&
               text(custom).find("blockReflections:sky\n") != std::string::npos &&
               text(custom).find("headlight:off\n") != std::string::npos &&
               text(custom).find("rayShadows:on\n") != std::string::npos &&
               text(custom).find("rayReflections:on\n") != std::string::npos &&
               text(custom).find("rayLight:on\npathTracing:on\n") != std::string::npos,
           "as name:value lines: graphics:custom, lighting:shader, blockReflections:sky, ...");
    bool everyPreset = true;
    for (int i = 0; i < GraphicsSettings::kPresets; ++i)
    {
        SavedOptions one;
        one.graphics.apply(static_cast<Preset>(i));
        SavedOptions again;
        again.load(one.save());
        everyPreset = everyPreset && again.graphics == one.graphics;
    }
    expect(everyPreset, "every preset is saved and read back");

    SavedOptions presetOnly;
    presetOnly.load("renderer:opengl\ngraphics:low\n");
    expect(presetOnly.graphicsSaved && presetOnly.graphics == low,
           "a preset line alone gives its details");
    SavedOptions presetThenDetail;
    presetThenDetail.load("graphics:low\nbloom:on\n");
    expect(presetThenDetail.graphics.bloom && presetThenDetail.graphics.preset == Preset::Custom,
           "a detail after the preset line changes it: Custom");
    SavedOptions detailThenPreset;
    detailThenPreset.load("shadows:off\ngraphics:high\n");
    expect(!detailThenPreset.graphics.shadowsOn() && detailThenPreset.graphics.bloom &&
               detailThenPreset.graphics.preset == Preset::Custom,
           "a detail above the preset line (edited by hand) still counts");
    // saved by #147, before God Rays had a line: a preset gives it; Custom
    // takes the Bloom's, which drew the rays then
    SavedOptions oldMedium, oldCustomOff, oldCustomOn;
    oldMedium.load("graphics:medium\nlighting:shader\nshadows:on\nbloom:on\nssao:off\n"
                   "blockReflections:sky\n");
    oldCustomOff.load("graphics:custom\nlighting:shader\nshadows:on\nbloom:off\nssao:on\n"
                      "blockReflections:screen\n");
    oldCustomOn.load("graphics:custom\nlighting:shader\nshadows:off\nbloom:on\nssao:on\n"
                     "blockReflections:screen\n");
    expect(oldMedium.graphics.preset == Preset::Medium && !oldMedium.graphics.godRays,
           "a file from before God Rays with a preset: the preset's");
    expect(!oldCustomOff.graphics.godRays && oldCustomOn.graphics.godRays,
           "... Custom: as its Bloom, which drew the rays then");
    SavedOptions wrongPreset;
    wrongPreset.load("graphics:high\nlighting:classic\nshadows:on\n");
    expect(wrongPreset.graphics.preset == Preset::Classic,
           "the preset shown is what the details are, whatever the line says");
    SavedOptions unknown;
    unknown.load(
        "graphics:ultra-max\nshadows:maybe\nlighting:raytraced\nblockReflections:mirror\n");
    expect(unknown.graphicsSaved && unknown.graphics == GraphicsSettings(),
           "values this version does not know leave the defaults");
    SavedOptions switchWord;
    switchWord.load("graphics:classic\nlighting:on\nunderwater:on\nclouds:on\n");
    expect(switchWord.graphics == classic,
           "\"on\" is only for what was a switch: no value of Lighting, Underwater or Clouds");
    SavedOptions older;
    older.load("renderer:vulkan\nfov:90\n");
    expect(!older.graphicsSaved && older.graphics == GraphicsSettings() &&
               older.save().find("fov:90\n") != std::string::npos,
           "a file from before Video Settings: none saved, other lines kept");

    // the whole file, word for word: another version reads these lines too
    GraphicsSettings changed;
    changed.apply(Preset::Low);
    changed.renderScale = 70;
    changed.dlss = 5;
    changed.readLine("frameGeneration", "on");
    expect(changed.frameGeneration == 1 &&
               text(changed).find("frameGeneration:2x\n") != std::string::npos,
           "legacy frame generation switch reads as 2x");
    changed.frameGeneration = 5;
    changed.rayLight = true;
    changed.detailChanged();
    expect(text(high) == "graphics:high\nlighting:shader\nshadows:high\nbloom:on\ngodRays:on\n"
                         "ssao:high\nblockReflections:screen\nwaterReflections:high\n"
                         "underwater:fancy\nparticles:all\nclouds:fancy\nheadlight:on\n"
                         "materials:on\nrayShadows:off\nrayReflections:off\nrayLight:off\n"
                         "pathTracing:off\nrenderScale:100\ndlss:off\nframeGeneration:off\n" &&
               text(changed) ==
                   "graphics:low\nlighting:shader\nshadows:off\nbloom:off\ngodRays:off\n"
                   "ssao:off\nblockReflections:off\nwaterReflections:off\nunderwater:fast\n"
                   "particles:decreased\nclouds:fast\nheadlight:on\nmaterials:on\n"
                   "rayShadows:off\nrayReflections:off\nrayLight:on\npathTracing:off\n"
                   "renderScale:70\ndlss:ultra-performance\nframeGeneration:6x\n",
           "every line of the file, for High and for Low with a detail or two of its own");

    // the table: every choice of every detail goes to the file, to the
    // command line and back, and no two rows share a member or a name
    bool whole = true, choicesRead = true;
    for (const GraphicsDetail &d : GraphicsDetail::all())
    {
        whole = whole && &GraphicsDetail::of(d.field) == &d &&
                GraphicsDetail::byLine(d.line) == &d &&
                (!d.option || GraphicsDetail::byOption(d.option) == &d) &&
                (d.presets.empty() || d.presets.size() == GraphicsSettings::kPresets) &&
                (d.values.empty() || d.values.size() == d.choices.size()) && !d.choices.empty() &&
                // (Classic's words are those after the level: "* shadows")
                (d.classic != GraphicsDetail::Classic::OnOrOff ||
                 std::string(d.f3).rfind("* ", 0) == 0);
        for (int i = 0; i < static_cast<int>(d.choices.size()); ++i)
        {
            GraphicsSettings to;
            int value = -1;
            to.readLine(d.line, d.written(i));
            choicesRead = choicesRead && d.choice(to) == i && d.field.get(to) == d.valueOf(i);
            whole = whole && !d.written(i).empty();
            if (!d.option)
                continue;
            if (d.on == GraphicsDetail::On::OptionOnOff) // --light: not the file's words
                choicesRead = choicesRead && !d.readOption(d.written(i), value) && value == -1 &&
                              d.readOption(i == 1 ? "on" : "off", value) && value == i;
            else
                choicesRead =
                    choicesRead && d.readOption(d.written(i), value) && value == d.valueOf(i);
        }
    }
    expect(whole, "the table: each detail has one row, its own names and a value a preset");
    expect(choicesRead, "... and each of its choices reads back from the file and the option");

    // the first run
    expect(GraphicsSettings::firstPreset(false) == Preset::High &&
               GraphicsSettings::firstPreset(true) == Preset::Medium,
           "the first run: High, Medium on a processor's own graphics");

    // F3's line
    expect(high.summary().rfind("Graphics: High (shader, high shadows, bloom, god rays, high SSAO",
                                0) == 0,
           "F3: the preset and its details");
    expect(classic.summary() == "Graphics: Classic (classic, shadows)",
           "F3 with Classic: only what it draws");
    expect(custom.summary().rfind("Graphics: Custom (", 0) == 0, "F3 says Custom");

    // the command line
    AppControl::Options options;
    std::string error;
    const char *const lowArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--graphics", "low"};
    expect(AppControl::parse(5, lowArgs, options, error) &&
               options.graphics == static_cast<int>(Preset::Low),
           "--graphics low");
    const char *const noArgs[] = {"RollerCoasters", "--screenshot", "a.png"};
    expect(AppControl::parse(3, noArgs, options, error) && options.graphics < 0,
           "without --graphics the preset is kept");
    const char *const badArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--graphics",
                                   "custom"};
    expect(!AppControl::parse(5, badArgs, options, error),
           "--graphics custom is refused: Custom is set by the details");
    const char *const videoArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--menu", "video"};
    const char *const lightingArgs[] = {"RollerCoasters", "--screenshot", "a.png", "--menu",
                                        "lighting"};
    AppControl::Options lightingOptions;
    expect(AppControl::parse(5, videoArgs, options, error) &&
               options.menu == AppControl::Menu::Video &&
               AppControl::parse(5, lightingArgs, lightingOptions, error) &&
               lightingOptions.menu == AppControl::Menu::Video,
           "--menu video, and lighting as before");

    const char *const lightArgs[] = {
        "RollerCoasters", "--light", "off",     "--ray-light", "on", "--graphics", "low",
        "--shadows",      "on",      "--light", "on"};
    GraphicsSettings given;
    const bool lightRead = AppControl::parse(11, lightArgs, options, error);
    given.apply(static_cast<Preset>(options.graphics));
    options.video.apply(given);
    expect(lightRead && given.lighting && given.rayLight &&
               given.shadows == GraphicsSettings::ShadowsHigh && !given.bloom,
           "the details' options go over --graphics wherever it stands, the last of each counts");
    const std::string usage = AppControl::usage();
    bool listed = true;
    for (const GraphicsDetail &d : GraphicsDetail::all())
        listed = listed && (!d.option || usage.find(std::string("[") + d.option + " " +
                                                    d.optionTakes() + "]") != std::string::npos);
    expect(listed && usage.find("[--light on|off]") != std::string::npos &&
               usage.find("[--shadows on|off|low|medium|high|ultra]") != std::string::npos,
           "the usage lists every detail's option and what it takes");

    std::printf("%s\n",
                failures == 0 ? "GraphicsSettingsCheck passed" : "GraphicsSettingsCheck FAILED");
    return failures == 0 ? 0 : 1;
}
