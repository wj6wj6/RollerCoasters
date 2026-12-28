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

                  Every detail is one row of a table (GraphicsDetail, below;
                  the rows are at the top of GraphicsSettings.cpp): its
                  names, what each preset sets, its line in the file, its
                  option on the command line, its words on F3. A new detail
                  is a member here, a row there, its button in GameMenu
                  and whatever the renderers do with it.

                  No OpenGL or Vulkan here: both renderers read the same
                  details, the menu (GameMenu), the saved settings
                  (SavedOptions, data/options.txt), the command line
                  (--graphics) and F3 (PerfOverlay) share them, and
                  GraphicsSettingsCheck tests them.

*************************************************************************/
#pragma once

#include <map>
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

    // The details. The presets set those above the headlight.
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
    // its row in the table has the steps the menu cycles
    int renderScale = 100;
    int frameGeneration = 0; // extra frames per rendered frame, 0 = Off, 1..5 = 2x..6x
    int dlss = 0;            // Off, DLAA, Quality, Balanced, Performance, Ultra Performance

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
    // "Off", "Low", "Medium", "High", "Ultra"
    static const char *shadowName(int level);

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

// The member of GraphicsSettings a detail is kept in: a switch, or a number.
class GraphicsField
{
  public:
    GraphicsField(bool GraphicsSettings::*toggle) : m_toggle(toggle)
    {
    }
    GraphicsField(int GraphicsSettings::*number) : m_number(number)
    {
    }

    int get(const GraphicsSettings &from) const
    {
        return m_toggle ? (from.*m_toggle ? 1 : 0) : from.*m_number;
    }
    void set(GraphicsSettings &to, int value) const
    {
        if (m_toggle)
            to.*m_toggle = value != 0;
        else
            to.*m_number = value;
    }
    bool operator==(const GraphicsField &other) const
    {
        return m_toggle == other.m_toggle && m_number == other.m_number;
    }

  private:
    bool GraphicsSettings::*m_toggle = nullptr;
    int GraphicsSettings::*m_number = nullptr;
};

// One detail of the Video Settings, all that is said about it in one place.
// What it can be is a list of choices, by name; a choice is an index in it.
struct GraphicsDetail
{
    // What Lighting: Classic does with it (the shader path uses them all).
    enum class Classic
    {
        No,     // nothing: grey in the menu, not looked at by match()
        Yes,    // the same
        OnOrOff // only whether it is on (the planar shadows have no levels)
    };
    // What "on" is, where it is not one of the choices. The details with
    // levels were switches before, and said it.
    enum class On
    {
        AsChosen,        // nothing (or a choice like any other)
        InFile,          // in data/options.txt: the level it has, or High if Off
        InFileAndOption, // ... and on the command line: High
        OptionOnOff      // the option takes on and off instead of the choices
    };

    GraphicsField field;
    const char *label;                // the menu's
    std::vector<std::string> choices; // the menu's; written() in lower case
    std::vector<int> presets;         // its value with Classic to Ultra; empty: left as it is
    const char *line;                 // data/options.txt's name for it
    const char *option;               // the command line's, or null: none of its own
    // F3's words, '*' where the choice's name goes ("* shadows"), and the
    // choice that is not worth a word; null: never on F3
    const char *f3 = nullptr;
    int f3Quiet = -1;
    Classic classic = Classic::No;
    On on = On::AsChosen;
    std::vector<int> values = {}; // the member's value at each choice; empty: the choice itself

    // The choice the settings have: the default's, when the member's value is
    // none of them.
    int choice(const GraphicsSettings &settings) const;
    void choose(GraphicsSettings &settings, int choice) const;
    // A choice as the file and the command line write it ("high", "50").
    std::string written(int choice) const;
    // The member's value for a choice, and for one as written(); false: none.
    int valueOf(int choice) const;
    bool readWritten(const std::string &text, int &value) const;
    // The member's value for what an option was given; false: not one of them.
    bool readOption(const std::string &text, int &value) const;
    // ... what it takes, as the usage says it: "off|low|medium|high|ultra"
    std::string optionTakes() const;
    // The file's line read back; a value it does not know leaves the setting.
    void readFile(GraphicsSettings &settings, const std::string &text) const;
    // F3's words for the settings as they are; empty: nothing to say.
    std::string onF3(const GraphicsSettings &settings) const;

    bool setByPresets() const
    {
        return !presets.empty();
    }
    // Off or on, no names to pick from.
    bool isSwitch() const
    {
        return choices.size() == 2 && choices[0] == "Off" && choices[1] == "On";
    }
    // Drawn by Lighting: Classic too.
    bool classicToo() const
    {
        return classic != Classic::No;
    }

    // The table, in the order of the file and of F3.
    static const std::vector<GraphicsDetail> &all();
    static const GraphicsDetail &of(GraphicsField field);             // (each member has its row)
    static const GraphicsDetail *byLine(const std::string &line);     // null: none
    static const GraphicsDetail *byOption(const std::string &option); // null: none
};

// Details the command line gives, to be set once the preset is: those not
// given keep what they are.
class GraphicsChanges
{
  public:
    void set(const GraphicsDetail &detail, int value)
    {
        m_values[&detail] = value;
    }
    // The member's value to be, or -1: not given.
    int get(GraphicsField field) const
    {
        const auto found = m_values.find(&GraphicsDetail::of(field));
        return found == m_values.end() ? -1 : found->second;
    }
    void apply(GraphicsSettings &settings) const
    {
        for (const auto &change : m_values)
            change.first->field.set(settings, change.second);
    }

  private:
    std::map<const GraphicsDetail *, int> m_values;
};
