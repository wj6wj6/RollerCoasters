/************************************************************************
     File:        GraphicsSettings.cpp

     Comment:     See GraphicsSettings.h.

*************************************************************************/
#include "GraphicsSettings.h"

#include <utility>

namespace
{
// What each preset sets: lighting, shadows, bloom, god rays, SSAO, block
// reflections.
struct PresetDetails
{
    bool lighting, shadows, bloom, godRays, ssao;
    int blockReflections;
};
const PresetDetails kPresetDetails[GraphicsSettings::kPresets] = {
    {false, true, false, false, false, 0}, // Classic: the planar shadows on the flat island
    {true, false, false, false, false, 0}, // Low
    {true, true, true, false, false, 1},   // Medium
    {true, true, true, true, true, 2},     // High
};

const char *const kNames[] = {"Classic", "Low", "Medium", "High", "Custom"};
const char *const kLowerNames[] = {"classic", "low", "medium", "high", "custom"};

const char kGraphics[] = "graphics";
const char kLighting[] = "lighting";
const char kShadows[] = "shadows";
const char kBloom[] = "bloom";
const char kGodRays[] = "godRays";
const char kSsao[] = "ssao";
const char kBlockReflections[] = "blockReflections";
const char kHeadlight[] = "headlight";
const char kMaterials[] = "materials";
const char *const kReflectionNames[] = {"off", "sky", "screen"};

std::string onOff(bool on)
{
    return on ? "on" : "off";
}
} // namespace

void GraphicsSettings::apply(Preset to)
{
    const int index = static_cast<int>(to);
    if (index < 0 || index >= kPresets)
        return;
    const PresetDetails &d = kPresetDetails[index];
    lighting = d.lighting;
    shadows = d.shadows;
    bloom = d.bloom;
    godRays = d.godRays;
    ssao = d.ssao;
    blockReflections = d.blockReflections;
    preset = to;
}

GraphicsSettings::Preset GraphicsSettings::match() const
{
    for (int i = 0; i < kPresets; ++i)
    {
        const PresetDetails &d = kPresetDetails[i];
        // (Classic: what the shader path alone uses does not tell it apart)
        if (!d.lighting && !lighting && shadows == d.shadows)
            return static_cast<Preset>(i);
        if (d.lighting && lighting && shadows == d.shadows && bloom == d.bloom &&
            godRays == d.godRays && ssao == d.ssao && blockReflections == d.blockReflections)
            return static_cast<Preset>(i);
    }
    return Preset::Custom;
}

const char *GraphicsSettings::name(Preset preset)
{
    const int index = static_cast<int>(preset);
    return index >= 0 && index <= kPresets ? kNames[index] : "?";
}

std::string GraphicsSettings::lowerName(Preset preset)
{
    const int index = static_cast<int>(preset);
    return index >= 0 && index <= kPresets ? kLowerNames[index] : "?";
}

bool GraphicsSettings::presetFromName(const std::string &name, Preset &preset)
{
    for (int i = 0; i < kPresets; ++i)
        if (name == kLowerNames[i])
        {
            preset = static_cast<Preset>(i);
            return true;
        }
    return false;
}

std::vector<std::string> GraphicsSettings::lines() const
{
    const int reflections = blockReflections >= 0 && blockReflections <= 2 ? blockReflections : 2;
    return {std::string(kGraphics) + ":" + lowerName(preset),
            std::string(kLighting) + ":" + (lighting ? "shader" : "classic"),
            std::string(kShadows) + ":" + onOff(shadows),
            std::string(kBloom) + ":" + onOff(bloom),
            std::string(kGodRays) + ":" + onOff(godRays),
            std::string(kSsao) + ":" + onOff(ssao),
            std::string(kBlockReflections) + ":" + kReflectionNames[reflections],
            std::string(kHeadlight) + ":" + onOff(headlight),
            std::string(kMaterials) + ":" + onOff(materials)};
}

const char *GraphicsSettings::presetLine()
{
    return kGraphics;
}

const char *GraphicsSettings::godRaysLine()
{
    return kGodRays;
}

bool GraphicsSettings::isLine(const std::string &name)
{
    for (const char *line : {kGraphics, kLighting, kShadows, kBloom, kGodRays, kSsao,
                             kBlockReflections, kHeadlight, kMaterials})
        if (name == line)
            return true;
    return false;
}

bool GraphicsSettings::readLine(const std::string &name, const std::string &value)
{
    if (name == kGraphics)
    {
        // (whoever reads the lines calls detailChanged() after the last:
        // Custom is what the details are when they match no preset)
        // (a preset's details first, so a file with the preset alone
        // has them; the lines after it say what was changed)
        Preset read = Preset::Custom;
        if (presetFromName(value, read))
            apply(read);
        return true;
    }
    if (name == kLighting)
    {
        if (value == "shader" || value == "classic")
            lighting = value == "shader";
        return true;
    }
    if (name == kBlockReflections)
    {
        for (int i = 0; i < 3; ++i)
            if (value == kReflectionNames[i])
                blockReflections = i;
        return true;
    }
    // the switches: a value other than on or off leaves them
    const std::pair<const char *, bool *> switches[] = {
        {kShadows, &shadows}, {kBloom, &bloom},         {kGodRays, &godRays},
        {kSsao, &ssao},       {kHeadlight, &headlight}, {kMaterials, &materials}};
    for (const auto &line : switches)
        if (name == line.first)
        {
            if (value == "on" || value == "off")
                *line.second = value == "on";
            return true;
        }
    return false;
}

std::string GraphicsSettings::summary() const
{
    const std::string text = std::string("Graphics: ") + name(preset);
    std::string with = lighting ? "shader" : "classic";
    auto add = [&with](bool on, const char *what) {
        if (on)
            with += std::string(", ") + what;
    };
    add(shadows, "shadows");
    if (lighting)
    {
        add(bloom, "bloom");
        add(godRays, "god rays");
        add(ssao, "SSAO");
        add(blockReflections == 1, "sky reflections");
        add(blockReflections == 2, "screen reflections");
    }
    return text + " (" + with + ")";
}

bool GraphicsSettings::operator==(const GraphicsSettings &o) const
{
    return preset == o.preset && lighting == o.lighting && shadows == o.shadows &&
           bloom == o.bloom && godRays == o.godRays && ssao == o.ssao &&
           blockReflections == o.blockReflections && headlight == o.headlight &&
           materials == o.materials;
}
