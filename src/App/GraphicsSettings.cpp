/************************************************************************
     File:        GraphicsSettings.cpp

     Comment:     See GraphicsSettings.h.

*************************************************************************/
#include "GraphicsSettings.h"

#include <utility>

namespace
{
// What each preset sets: lighting, shadows, bloom, god rays, SSAO, block
// reflections, water reflections, underwater Fancy, particles, clouds.
struct PresetDetails
{
    bool lighting;
    int shadows;
    bool bloom, godRays;
    int ssao;
    int blockReflections;
    int waterReflections;
    bool underwaterFancy;
    int particles, clouds;
};
using G = GraphicsSettings;
const PresetDetails kPresetDetails[GraphicsSettings::kPresets] = {
    // Classic: the planar shadows on the flat island (the rest is the
    // shader path's: not looked at, as High's)
    {false, G::ShadowsHigh, false, false, G::LevelOff, 0, G::LevelHigh, true, G::ParticlesAll,
     G::CloudsFancy},
    // Low: the sea mirrors the sky alone (phase 4: Low's small mirrored
    // picture cost the 860M 1 to 2 ms more than Off)
    {true, G::ShadowsOff, false, false, G::LevelOff, 0, G::LevelOff, false, G::ParticlesDecreased,
     G::CloudsFast},
    // Medium
    {true, G::ShadowsMedium, true, false, G::LevelOff, 1, G::LevelMedium, true, G::ParticlesAll,
     G::CloudsFancy},
    // High
    {true, G::ShadowsHigh, true, true, G::LevelHigh, 2, G::LevelHigh, true, G::ParticlesAll,
     G::CloudsFancy},
    // Ultra: High with every level at its finest
    {true, G::ShadowsUltra, true, true, G::LevelUltra, 2, G::LevelUltra, true, G::ParticlesAll,
     G::CloudsFancy},
};
const char *const kShadowNames[G::kLevels] = {"Off", "Low", "Medium", "High", "Ultra"};
const char *const kShadowLowerNames[G::kLevels] = {"off", "low", "medium", "high", "ultra"};

int levelOr(int level, int otherwise)
{
    return level >= 0 && level < G::kLevels ? level : otherwise;
}

const char *const kParticleNames[G::kParticleLevels] = {"Minimal", "Decreased", "All"};
const char *const kParticleLowerNames[G::kParticleLevels] = {"minimal", "decreased", "all"};
const char *const kCloudNames[G::kCloudLevels] = {"Off", "Fast", "Fancy"};
const char *const kCloudLowerNames[G::kCloudLevels] = {"off", "fast", "fancy"};

const char *const kNames[] = {"Classic", "Low", "Medium", "High", "Ultra", "Custom"};
const char *const kLowerNames[] = {"classic", "low", "medium", "high", "ultra", "custom"};

const char kGraphics[] = "graphics";
const char kLighting[] = "lighting";
const char kShadows[] = "shadows";
const char kBloom[] = "bloom";
const char kGodRays[] = "godRays";
const char kSsao[] = "ssao";
const char kBlockReflections[] = "blockReflections";
const char kHeadlight[] = "headlight";
const char kMaterials[] = "materials";
const char kWaterReflections[] = "waterReflections";
const char kUnderwater[] = "underwater";
const char kParticles[] = "particles";
const char kClouds[] = "clouds";
const char kRayShadows[] = "rayShadows";
const char kRayReflections[] = "rayReflections";
const char kRayLight[] = "rayLight";
const char kPathTracing[] = "pathTracing";
const char kRenderScale[] = "renderScale";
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
    waterReflections = d.waterReflections;
    underwaterFancy = d.underwaterFancy;
    particles = d.particles;
    clouds = d.clouds;
    preset = to;
}

GraphicsSettings::Preset GraphicsSettings::match() const
{
    for (int i = 0; i < kPresets; ++i)
    {
        const PresetDetails &d = kPresetDetails[i];
        // (Classic: what the shader path alone uses does not tell it apart)
        // (and of the shadows only whether they are on; phase 3e: the
        // particles, its rain's, do)
        if (!d.lighting && !lighting && shadowsOn() == (d.shadows != ShadowsOff) &&
            particles == d.particles)
            return static_cast<Preset>(i);
        if (d.lighting && lighting && shadows == d.shadows && bloom == d.bloom &&
            godRays == d.godRays && ssao == d.ssao && blockReflections == d.blockReflections &&
            waterReflections == d.waterReflections && underwaterFancy == d.underwaterFancy &&
            particles == d.particles && clouds == d.clouds)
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

const char *GraphicsSettings::levelName(int level)
{
    return level >= 0 && level < kLevels ? kShadowNames[level] : "?";
}

bool GraphicsSettings::levelFromName(const std::string &name, int &level)
{
    for (int i = 0; i < kLevels; ++i)
        if (name == kShadowLowerNames[i])
        {
            level = i;
            return true;
        }
    return false;
}

const char *GraphicsSettings::particlesName(int level)
{
    return level >= 0 && level < kParticleLevels ? kParticleNames[level] : "?";
}

bool GraphicsSettings::particlesFromName(const std::string &name, int &level)
{
    for (int i = 0; i < kParticleLevels; ++i)
        if (name == kParticleLowerNames[i])
        {
            level = i;
            return true;
        }
    return false;
}

const char *GraphicsSettings::cloudsName(int level)
{
    return level >= 0 && level < kCloudLevels ? kCloudNames[level] : "?";
}

bool GraphicsSettings::cloudsFromName(const std::string &name, int &level)
{
    for (int i = 0; i < kCloudLevels; ++i)
        if (name == kCloudLowerNames[i])
        {
            level = i;
            return true;
        }
    return false;
}

const char *GraphicsSettings::shadowName(int level)
{
    return levelName(level);
}

bool GraphicsSettings::shadowsFromName(const std::string &name, int &level)
{
    if (name == "on") // (the switch before the levels)
    {
        level = ShadowsHigh;
        return true;
    }
    return levelFromName(name, level);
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
            std::string(kShadows) + ":" + kShadowLowerNames[levelOr(shadows, ShadowsHigh)],
            std::string(kBloom) + ":" + onOff(bloom),
            std::string(kGodRays) + ":" + onOff(godRays),
            std::string(kSsao) + ":" + kShadowLowerNames[levelOr(ssao, LevelHigh)],
            std::string(kBlockReflections) + ":" + kReflectionNames[reflections],
            std::string(kWaterReflections) + ":" +
                kShadowLowerNames[levelOr(waterReflections, LevelHigh)],
            std::string(kUnderwater) + ":" + (underwaterFancy ? "fancy" : "fast"),
            std::string(kParticles) + ":" +
                kParticleLowerNames[particles >= 0 && particles < kParticleLevels ? particles
                                                                                  : ParticlesAll],
            std::string(kClouds) + ":" +
                kCloudLowerNames[clouds >= 0 && clouds < kCloudLevels ? clouds : CloudsFancy],
            std::string(kHeadlight) + ":" + onOff(headlight),
            std::string(kMaterials) + ":" + onOff(materials),
            std::string(kRayShadows) + ":" + onOff(rayShadows),
            std::string(kRayReflections) + ":" + onOff(rayReflections),
            std::string(kRayLight) + ":" + onOff(rayLight),
            std::string(kPathTracing) + ":" + onOff(pathTracing),
            std::string(kRenderScale) + ":" +
                std::to_string(renderScaleKnown(renderScale) ? renderScale : 100)};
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
    for (const char *line :
         {kGraphics, kLighting, kShadows, kBloom, kGodRays, kSsao, kBlockReflections,
          kWaterReflections, kUnderwater, kParticles, kClouds, kHeadlight, kMaterials, kRayShadows,
          kRayReflections, kRayLight, kPathTracing, kRenderScale})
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
    if (name == kShadows)
    {
        // "on" (saved before the levels) keeps the level the preset line
        // above gave, so a file saved at Medium still reads as Medium
        if (value == "on" && shadowsOn())
            return true;
        shadowsFromName(value, shadows);
        return true;
    }
    if (name == kSsao)
    {
        // "on" (saved before the levels) keeps the preset line's level if
        // it has one, else High; "off" is Off, as the levels say
        if (value == "on")
            ssao = ssaoOn() ? ssao : LevelHigh;
        else
            levelFromName(value, ssao);
        return true;
    }
    if (name == kParticles)
    {
        particlesFromName(value, particles);
        return true;
    }
    if (name == kClouds)
    {
        cloudsFromName(value, clouds);
        return true;
    }
    if (name == kRenderScale)
    {
        // a percent of kRenderScales; anything else leaves it
        if (!value.empty() && value.size() <= 3 &&
            value.find_first_not_of("0123456789") == std::string::npos &&
            renderScaleKnown(std::stoi(value)))
            renderScale = std::stoi(value);
        return true;
    }
    if (name == kWaterReflections)
    {
        levelFromName(value, waterReflections);
        return true;
    }
    if (name == kUnderwater)
    {
        if (value == "fancy" || value == "fast")
            underwaterFancy = value == "fancy";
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
        {kBloom, &bloom},         {kGodRays, &godRays},        {kHeadlight, &headlight},
        {kMaterials, &materials}, {kRayShadows, &rayShadows},  {kRayReflections, &rayReflections},
        {kRayLight, &rayLight},   {kPathTracing, &pathTracing}};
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
    auto add = [&with](bool on, const std::string &what) {
        if (on)
            with += std::string(", ") + what;
    };
    if (lighting)
        add(shadowsOn(),
            std::string(kShadowLowerNames[levelOr(shadows, ShadowsHigh)]) + " shadows");
    else
        add(shadowsOn(), "shadows");
    if (lighting)
    {
        add(bloom, "bloom");
        add(godRays, "god rays");
        add(ssaoOn(), std::string(kShadowLowerNames[levelOr(ssao, LevelHigh)]) + " SSAO");
        add(blockReflections == 1, "sky reflections");
        add(blockReflections == 2, "screen reflections");
        add(waterReflections != LevelOff,
            std::string(kShadowLowerNames[levelOr(waterReflections, LevelHigh)]) +
                " water reflections");
        add(!underwaterFancy, "fast underwater");
    }
    // (phase 3e: Classic's rain too)
    add(particles == ParticlesDecreased, "decreased particles");
    add(particles == ParticlesMinimal, "minimal particles");
    if (lighting)
    {
        add(clouds == CloudsFast, "fast clouds");
        add(clouds == CloudsOff, "no clouds");
        add(rayShadows && shadowsOn(), "RT shadows");
        add(rayReflections, "RT reflections");
        add(rayLight, "RT indirect light");
        add(pathTracing, "path tracing");
        add(renderScaleKnown(renderScale) && renderScale < 100,
            std::to_string(renderScale) + "% render scale");
    }
    return text + " (" + with + ")";
}

bool GraphicsSettings::operator==(const GraphicsSettings &o) const
{
    return preset == o.preset && lighting == o.lighting && shadows == o.shadows &&
           bloom == o.bloom && godRays == o.godRays && ssao == o.ssao &&
           blockReflections == o.blockReflections && waterReflections == o.waterReflections &&
           underwaterFancy == o.underwaterFancy && particles == o.particles && clouds == o.clouds &&
           headlight == o.headlight && materials == o.materials && rayShadows == o.rayShadows &&
           rayReflections == o.rayReflections && rayLight == o.rayLight &&
           pathTracing == o.pathTracing && renderScale == o.renderScale;
}

bool GraphicsSettings::renderScaleKnown(int percent)
{
    for (int step : kRenderScales)
        if (percent == step)
            return true;
    return false;
}
