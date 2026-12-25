/************************************************************************
     File:        GraphicsSettings.h

     Comment:     How finely the picture is drawn: Options > Video
                  Settings, as a block game's. A preset at the top
                  (Graphics: Classic, Low, Medium, High, Ultra) sets every detail
                  under it at once; changing any detail afterwards shows
                  Custom (docs/adr/0032).

                  The presets only change how finely the world is drawn,
                  never what is in it: the sea, the rain and the scenery
                  are World's (SceneSettings), the time of day too. The
                  headlight, the special materials, the Render Scale and
                  the ray tracing (RT) are kept as they are by every preset, as a block game's
                  Bells & Whistles.

                  No OpenGL or Vulkan here: both renderers read the same
                  details, the menu (GameMenu), the saved settings
                  (SavedOptions, data/options.txt), the command line
                  (--graphics) and F3 (PerfOverlay) share them, and
                  GraphicsSettingsCheck tests them.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

struct GraphicsSettings
{
    // Graphics: the presets, from plain to fine; Custom when the details
    // are none of them.
    enum class Preset
    {
        Classic, // the course's fixed-function lighting, nothing after it
        Low,     // per-pixel lighting, no shadows or effects after the scene
        Medium,  // shadows, bloom, the special materials mirror the sky
        High,    // everything (the picture before the presets came)
        Ultra,   // every level at its finest (ADR 0032 phase 3d)
        Custom
    };
    static constexpr int kPresets = 5; // Classic to Ultra: the ones Graphics cycles

    Preset preset = Preset::High;

    // The details. Each preset sets all but the last three.
    // Lighting: per-pixel lighting with the sun's shadow maps, the sky, fog
    // and the effects after the scene (Shader), or the course's
    // fixed-function lights (Classic).
    bool lighting = true;
    // The details with levels (phase 3 of ADR 0032): Off to Ultra.
    enum Level : int
    {
        LevelOff,
        LevelLow,
        LevelMedium,
        LevelHigh,
        LevelUltra
    };
    static constexpr int kLevels = 5;
    // the sun's shadow maps, how fine (RenderPlan::shadows: their sizes);
    // Classic: the flat island's planar shadows, on whatever the level
    enum Shadows : int
    {
        ShadowsOff = LevelOff,
        ShadowsLow = LevelLow,
        ShadowsMedium = LevelMedium,
        ShadowsHigh = LevelHigh,
        ShadowsUltra = LevelUltra
    };
    static constexpr int kShadowLevels = kLevels;
    int shadows = ShadowsHigh;
    bool shadowsOn() const
    {
        return shadows != ShadowsOff;
    }
    // what the sea mirrors, how finely (RenderPlan::waterReflections: the
    // mirrored picture's size, the traced reflections); a Level
    int waterReflections = LevelHigh;
    // under the water: the light shafts marched finely (Fancy) or in fewer
    // steps (Fast), RenderPlan::underwater
    bool underwaterFancy = true;
    bool bloom = true;   // bright light glows
    bool godRays = true; // the sun shines through gaps in rays
    // screen space ambient occlusion: how many points each pixel probes
    // (RenderPlan::ssao); a Level, Off none
    int ssao = LevelHigh;
    bool ssaoOn() const
    {
        return ssao != LevelOff;
    }
    // the rain's streaks and the specks and bubbles under the water, how
    // many of them (RenderPlan::particles), as a block game's Particles;
    // Classic's rain too (phase 3e), so Classic tells them apart
    enum Particles : int
    {
        ParticlesMinimal,
        ParticlesDecreased,
        ParticlesAll
    };
    static constexpr int kParticleLevels = 3;
    int particles = ParticlesAll;
    // the sky's clouds and their shadows (RenderPlan::clouds), as a block
    // game's Clouds: none, plainer (Fast) or the finest (Fancy)
    enum Clouds : int
    {
        CloudsOff,
        CloudsFast,
        CloudsFancy
    };
    static constexpr int kCloudLevels = 3;
    int clouds = CloudsFancy;
    // how the special materials' blocks mirror: Materials::Reflections,
    // 0 off, 1 the sky only, 2 traced on screen
    int blockReflections = 2;
    // Not set by the presets.
    bool headlight = true; // the spotlight on the train's nose (Classic's too, phase 3e)
    bool materials = true; // the special materials (Materials.h): each lit its own way
    // ADR 0037: RT Shadows, the sun's shadows from rays instead of the maps.
    // Vulkan only, and only on a graphics card that traces rays; elsewhere
    // the picture is as without it, and the choice kept
    bool rayShadows = false;
    // ... and RT Reflections: what the water, wet ground and the special
    // materials mirror, where Water and Block Reflections are not Off
    bool rayReflections = false;
    // ... and RT Indirect Light: the sky's light and what bounces off things,
    // instead of SSAO
    bool rayLight = false;
    // ... and Path Tracing (stage 4): while the time is frozen and the camera
    // at rest, the picture averaged from ever more of them, for a screenshot
    bool pathTracing = false;
    // Render Scale: the shader path's 3D picture drawn at this share of the
    // window, in percent, and stretched to fill it (RenderPlan::renderSize);
    // kRenderScales lists the steps the menu cycles
    int renderScale = 100;
    static constexpr int kRenderScaleSteps = 6;
    static constexpr int kRenderScales[kRenderScaleSteps] = {50, 60, 70, 80, 90, 100};
    // a percent the menu and data/options.txt take: one of kRenderScales
    static bool renderScaleKnown(int percent);

    // The preset's details (Custom: none changed); `preset` becomes it.
    void apply(Preset to);
    // The preset whose details these are, or Custom.
    Preset match() const;
    // A detail was changed: Graphics shows the preset it now matches, or Custom.
    void detailChanged()
    {
        preset = match();
    }

    // The preset a first run starts with: High (the picture before the
    // presets came), or Medium when the card drawing is a processor's own
    // graphics (VulkanProbe::Kind::Integrated, as the Radeon 860M).
    static Preset firstPreset(bool integratedGpu)
    {
        return integratedGpu ? Preset::Medium : Preset::High;
    }

    static const char *name(Preset preset);
    // "classic", "low", ... as the command line and data/options.txt write
    // it; false for a name that is none of them (Custom is not one).
    static bool presetFromName(const std::string &name, Preset &preset);
    static std::string lowerName(Preset preset);
    // "Off", "Low", "Medium", "High", "Ultra"; and lower case, as
    // data/options.txt and --shadows write them (false: none of them; "on"
    // reads as High, as the switch was before the levels)
    static const char *shadowName(int level);
    static bool shadowsFromName(const std::string &name, int &level);
    // the same for any Level ("on" is not one)
    static const char *levelName(int level);
    static bool levelFromName(const std::string &name, int &level);
    // "Minimal", "Decreased", "All" (lower case in data/options.txt and
    // --particles); "Off", "Fast", "Fancy" for the clouds
    static const char *particlesName(int level);
    static bool particlesFromName(const std::string &name, int &level);
    static const char *cloudsName(int level);
    static bool cloudsFromName(const std::string &name, int &level);

    // The details as data/options.txt lines ("graphics:high", "shadows:on",
    // ...), and one of them read back: false when the line is not one of
    // these settings (the value of one that is but cannot be read leaves it).
    std::vector<std::string> lines() const;
    bool readLine(const std::string &name, const std::string &value);
    // Is `name` one of the lines() above?
    static bool isLine(const std::string &name);
    // The preset's line ("graphics"): read it before the details, as it
    // sets them all
    static const char *presetLine();
    // God Rays' line ("godRays"): a file from before it (#147) has none,
    // and its Bloom drew the rays too
    static const char *godRaysLine();

    // F3's line: "Graphics: High (shader, high shadows, bloom, god rays,
    // high SSAO, screen reflections, high water reflections)", what the
    // details are after the preset's name (fewer particles, plainer or no
    // clouds, the ray tracing and a Render Scale below 100% when they are).
    std::string summary() const;

    bool operator==(const GraphicsSettings &other) const;
    bool operator!=(const GraphicsSettings &other) const
    {
        return !(*this == other);
    }
};
