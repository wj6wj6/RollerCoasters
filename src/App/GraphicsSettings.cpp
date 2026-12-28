/************************************************************************
     File:        GraphicsSettings.cpp

     Comment:     See GraphicsSettings.h.

*************************************************************************/
#include "GraphicsSettings.h"

#include <algorithm>
#include <cassert>

namespace
{
const char *const kNames[] = {"Classic", "Low", "Medium", "High", "Ultra", "Custom"};

const char kGraphics[] = "graphics";

using G = GraphicsSettings;
using Detail = GraphicsDetail;
using Classic = GraphicsDetail::Classic;
using On = GraphicsDetail::On;

// The Video Settings, a row each, two lines (GraphicsDetail says more):
//   member, label, choices, with {Classic, Low, Medium, High, Ultra},
//     options.txt's line, option, F3's words, the choice F3 leaves out,
//     with Lighting: Classic, "on", the member's values
// The presets: Classic has the flat island's planar shadows, the rest is the
// shader path's and not looked at. Low's sea mirrors the sky alone (phase 4:
// a small mirrored picture cost the 860M 1 to 2 ms more than Off). Ultra is
// High with every level at its finest.
// (laid out by hand, as a table)
// clang-format off
std::vector<Detail> makeTable()
{
    enum { Off, Low, Medium, High, Ultra };           // Level, Shadows
    enum { Minimal, Decreased, All };                 // Particles
    enum { NoClouds, Fast, Fancy };                   // Clouds
    const std::vector<int> kept;                      // what no preset sets
    const std::vector<std::string> offOn = {"Off", "On"};
    const std::vector<std::string> levels = {"Off", "Low", "Medium", "High", "Ultra"};
    return {
        {&G::lighting, "Lighting", {"Classic", "Shader"}, {0, 1, 1, 1, 1},
            "lighting", "--light", "*", -1, Classic::Yes, On::OptionOnOff},
        {&G::shadows, "Shadows", levels, {High, Off, Medium, High, Ultra},
            "shadows", "--shadows", "* shadows", Off, Classic::OnOrOff, On::InFileAndOption},
        {&G::bloom, "Bloom", offOn, {0, 0, 1, 1, 1},
            "bloom", nullptr, "bloom", 0},
        {&G::godRays, "God Rays", offOn, {0, 0, 0, 1, 1},
            "godRays", nullptr, "god rays", 0},
        {&G::ssao, "SSAO", levels, {Off, Off, Off, High, Ultra},
            "ssao", "--ssao", "* SSAO", Off, Classic::No, On::InFile},
        // (--materials sets it, with the materials: AppControl)
        {&G::blockReflections, "Block Reflections", {"Off", "Sky", "Screen"}, {0, 0, 1, 2, 2},
            "blockReflections", nullptr, "* reflections", 0},
        {&G::waterReflections, "Water Reflections", levels, {High, Off, Medium, High, Ultra},
            "waterReflections", "--water-reflections", "* water reflections", Off},
        {&G::underwaterFancy, "Underwater", {"Fast", "Fancy"}, {1, 0, 1, 1, 1},
            "underwater", "--underwater", "* underwater", 1},
        // (phase 3e: Classic's rain too)
        {&G::particles, "Particles", {"Minimal", "Decreased", "All"},
            {All, Decreased, All, All, All},
            "particles", "--particles", "* particles", All, Classic::Yes},
        {&G::clouds, "Clouds", {"Off", "Fast", "Fancy"}, {Fancy, Fast, Fancy, Fancy, Fancy},
            "clouds", "--clouds", "* clouds", Fancy},

        {&G::headlight, "Headlight", offOn, kept,
            "headlight", "--headlight", nullptr, -1, Classic::Yes},
        {&G::materials, "Materials", offOn, kept,
            "materials", nullptr, nullptr, -1},
        {&G::rayShadows, "RT Shadows", offOn, kept,
            "rayShadows", "--ray-shadows", "RT shadows", 0},
        {&G::rayReflections, "RT Reflections", offOn, kept,
            "rayReflections", "--ray-reflections", "RT reflections", 0},
        {&G::rayLight, "RT Indirect Light", offOn, kept,
            "rayLight", "--ray-light", "RT indirect light", 0},
        {&G::pathTracing, "Path Tracing", offOn, kept,
            "pathTracing", "--path-tracing", "path tracing", 0},
        {&G::renderScale, "Render Scale", {"50%", "60%", "70%", "80%", "90%", "100%"}, kept,
            "renderScale", "--render-scale", "* render scale", 5, Classic::No, On::AsChosen,
            {50, 60, 70, 80, 90, 100}},
        {&G::dlss, "DLSS", {"Off", "DLAA", "Quality", "Balanced", "Performance", "Ultra Performance"},
            kept, "dlss", "--dlss", nullptr, -1},
        {&G::frameGeneration, "Frame Generation", {"Off", "2x", "3x", "4x", "5x", "6x"}, kept,
            "frameGeneration", "--frame-generation", nullptr, -1},
    };
}
// clang-format on

std::string lowerCase(std::string text)
{
    for (char &c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return text;
}
} // namespace

const std::vector<GraphicsDetail> &GraphicsDetail::all()
{
    static const std::vector<GraphicsDetail> table = makeTable();
    return table;
}

const GraphicsDetail &GraphicsDetail::of(GraphicsField field)
{
    const auto found = std::find_if(all().begin(), all().end(),
                                    [&](const GraphicsDetail &d) { return d.field == field; });
    assert(found != all().end());
    return *found;
}

const GraphicsDetail *GraphicsDetail::byLine(const std::string &line)
{
    for (const GraphicsDetail &detail : all())
        if (line == detail.line)
            return &detail;
    return nullptr;
}

const GraphicsDetail *GraphicsDetail::byOption(const std::string &option)
{
    for (const GraphicsDetail &detail : all())
        if (detail.option && option == detail.option)
            return &detail;
    return nullptr;
}

int GraphicsDetail::valueOf(int choice) const
{
    return values.empty() ? choice : values[static_cast<size_t>(choice)];
}

int GraphicsDetail::choice(const GraphicsSettings &settings) const
{
    const int count = static_cast<int>(choices.size());
    for (const int value : {field.get(settings), field.get(GraphicsSettings())})
        for (int i = 0; i < count; ++i)
            if (value == valueOf(i))
                return i;
    return 0;
}

void GraphicsDetail::choose(GraphicsSettings &settings, int choice) const
{
    field.set(settings, valueOf(choice));
}

std::string GraphicsDetail::written(int choice) const
{
    std::string text = lowerCase(choices[static_cast<size_t>(choice)]);
    if (field == &G::dlss)
        std::replace(text.begin(), text.end(), ' ', '-');
    if (text.back() == '%')
        text.pop_back();
    return text;
}

bool GraphicsDetail::readWritten(const std::string &text, int &value) const
{
    if (field == &G::frameGeneration && text == "on")
    {
        value = 1; // original switch in options.txt and on the command line
        return true;
    }
    for (int i = 0; i < static_cast<int>(choices.size()); ++i)
        if (text == written(i))
        {
            value = valueOf(i);
            return true;
        }
    return false;
}

bool GraphicsDetail::readOption(const std::string &text, int &value) const
{
    if (on == On::OptionOnOff)
    {
        if (text != "on" && text != "off")
            return false;
        value = text == "on" ? 1 : 0;
        return true;
    }
    if (text == "on" && on == On::InFileAndOption)
    {
        value = GraphicsSettings::LevelHigh;
        return true;
    }
    return readWritten(text, value);
}

std::string GraphicsDetail::optionTakes() const
{
    if (on == On::OptionOnOff || isSwitch())
        return "on|off";
    std::string text;
    for (int i = 0; i < static_cast<int>(choices.size()); ++i)
        text += (i > 0 ? "|" : "") + written(i);
    return on == On::InFileAndOption || field == &G::frameGeneration ? "on|" + text : text;
}

void GraphicsDetail::readFile(GraphicsSettings &settings, const std::string &text) const
{
    int value = field.get(settings);
    // "on", saved before the levels: the one the preset's line above gave,
    // so a file saved at Medium still reads as Medium
    if (text == "on" && (on == On::InFile || on == On::InFileAndOption))
        value = value != GraphicsSettings::LevelOff ? value : GraphicsSettings::LevelHigh;
    else if (!readWritten(text, value))
        return;
    field.set(settings, value);
}

std::string GraphicsDetail::onF3(const GraphicsSettings &settings) const
{
    const int now = choice(settings);
    if (!f3 || now == f3Quiet || (!settings.lighting && classic == Classic::No))
        return "";
    std::string text = f3;
    const size_t star = text.find('*');
    if (star == std::string::npos)
        return text;
    if (!settings.lighting && classic == Classic::OnOrOff)
        return text.substr(star + 2); // (no level to name: "shadows")
    const std::string name = lowerCase(choices[static_cast<size_t>(now)]);
    return text.replace(star, 1, name == "off" ? "no" : name);
}

void GraphicsSettings::apply(Preset to)
{
    const int index = static_cast<int>(to);
    if (index < 0 || index >= kPresets)
        return;
    for (const Detail &detail : Detail::all())
        if (detail.setByPresets())
            detail.field.set(*this, detail.presets[static_cast<size_t>(index)]);
    preset = to;
}

GraphicsSettings::Preset GraphicsSettings::match() const
{
    // (Classic: what the shader path alone uses does not tell it apart, and
    // of the shadows only whether they are on)
    const auto same = [this](const Detail &detail, size_t index) {
        const int now = detail.field.get(*this), its = detail.presets[index];
        if (!lighting && detail.classic == Classic::No)
            return true;
        if (!lighting && detail.classic == Classic::OnOrOff)
            return (now != 0) == (its != 0);
        return now == its;
    };
    const std::vector<Detail> &all = Detail::all();
    for (int i = 0; i < kPresets; ++i)
        if (std::all_of(all.begin(), all.end(), [&](const Detail &detail) {
                return !detail.setByPresets() || same(detail, static_cast<size_t>(i));
            }))
            return static_cast<Preset>(i);
    return Preset::Custom;
}

const char *GraphicsSettings::name(Preset preset)
{
    const int index = static_cast<int>(preset);
    return index >= 0 && index <= kPresets ? kNames[index] : "?";
}

std::string GraphicsSettings::lowerName(Preset preset)
{
    return lowerCase(name(preset));
}

const char *GraphicsSettings::shadowName(int level)
{
    return level >= 0 && level < kLevels
               ? Detail::of(&G::shadows).choices[static_cast<size_t>(level)].c_str()
               : "?";
}

bool GraphicsSettings::presetFromName(const std::string &name, Preset &preset)
{
    for (int i = 0; i < kPresets; ++i)
        if (name == lowerName(static_cast<Preset>(i)))
        {
            preset = static_cast<Preset>(i);
            return true;
        }
    return false;
}

std::vector<std::string> GraphicsSettings::lines() const
{
    std::vector<std::string> lines = {std::string(kGraphics) + ":" + lowerName(preset)};
    for (const Detail &detail : Detail::all())
        lines.push_back(std::string(detail.line) + ":" + detail.written(detail.choice(*this)));
    return lines;
}

const char *GraphicsSettings::presetLine()
{
    return kGraphics;
}

bool GraphicsSettings::isLine(const std::string &name)
{
    return name == kGraphics || Detail::byLine(name);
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
    const Detail *detail = Detail::byLine(name);
    if (detail)
        detail->readFile(*this, value);
    return detail != nullptr;
}

std::string GraphicsSettings::summary() const
{
    std::string with;
    for (const Detail &detail : Detail::all())
    {
        // (without shadows there are none to trace)
        const bool idle = detail.field == &G::rayShadows && !shadowsOn();
        const std::string words = idle ? "" : detail.onF3(*this);
        if (!words.empty())
            with += (with.empty() ? "" : ", ") + words;
    }
    return std::string("Graphics: ") + name(preset) + " (" + with + ")";
}

bool GraphicsSettings::operator==(const GraphicsSettings &other) const
{
    const std::vector<Detail> &all = Detail::all();
    return preset == other.preset && std::all_of(all.begin(), all.end(), [&](const Detail &d) {
               return d.field.get(*this) == d.field.get(other);
           });
}
