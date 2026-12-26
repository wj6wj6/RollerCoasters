/************************************************************************
     File:        SavedOptions.cpp

     Comment:     See SavedOptions.h.

*************************************************************************/
#include "SavedOptions.h"

#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

#include "Utilities/Utf8File.H"

namespace
{
const char kRenderer[] = "renderer";
const char kMaxFps[] = "maxFps";

std::string trim(const std::string &text)
{
    const size_t first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return std::string();
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}
} // namespace

std::string SavedOptions::save() const
{
    std::string text = "# RollerCoasters settings, set in Options. name:value\n";
    text += std::string(kRenderer) + ":" +
            (renderer == AppControl::Renderer::Vulkan ? "vulkan" : "opengl") + "\n";
    text += std::string(kMaxFps) + ":" + (maxFps > 0 ? std::to_string(maxFps) : "display") + "\n";
    for (const std::string &line : graphics.lines())
        text += line + "\n";
    for (const std::string &line : m_otherLines)
        text += line + "\n";
    return text;
}

void SavedOptions::load(const std::string &text)
{
    *this = SavedOptions();
    std::vector<std::pair<std::string, std::string>> details; // Video Settings' lines
    const GraphicsDetail &godRays = GraphicsDetail::of(&GraphicsSettings::godRays);
    bool presetNamed = false, godRaysRead = false;
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = trim(text.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == '#')
            continue;
        const size_t colon = line.find(':');
        const std::string name = trim(line.substr(0, colon));
        const std::string value = colon == std::string::npos ? "" : trim(line.substr(colon + 1));
        if (name == kRenderer && (value == "opengl" || value == "vulkan"))
            renderer =
                value == "vulkan" ? AppControl::Renderer::Vulkan : AppControl::Renderer::OpenGL;
        else if (name == kMaxFps)
        {
            // one of the menu's caps, else the default
            if (value == "display")
                maxFps = 0;
            else if (!value.empty() && value.find_first_not_of("0123456789") == std::string::npos &&
                     value.size() <= 4)
                maxFps = FramePacer::valid(std::stoi(value));
        }
        else if (GraphicsSettings::isLine(name))
        {
            // the preset first, wherever its line is, then the details:
            // a hand-edited file may put a detail above the preset
            if (name == GraphicsSettings::presetLine())
            {
                GraphicsSettings::Preset named = GraphicsSettings::Preset::Custom;
                presetNamed = GraphicsSettings::presetFromName(value, named);
                graphics.readLine(name, value);
            }
            else
                details.emplace_back(name, value);
            godRaysRead = godRaysRead || name == godRays.line;
            graphicsSaved = true;
        }
        else if (name != kRenderer)
            m_otherLines.push_back(line);
        // a renderer this version does not know: the default
    }
    for (const std::pair<std::string, std::string> &detail : details)
        graphics.readLine(detail.first, detail.second);
    // saved before God Rays had a line of its own (ADR 0032 phase 2) and
    // with no preset to give it: as the Bloom, which drew them then
    if (graphicsSaved && !godRaysRead && !presetNamed)
        graphics.godRays = graphics.bloom;
    graphics.detailChanged(); // the preset the details are, or Custom
}

bool SavedOptions::loadFile(const std::string &path)
{
    FILE *file = openUtf8(path.c_str(), "rb");
    if (!file)
        return false;
    std::string text;
    char buffer[4096];
    size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, got);
    std::fclose(file);
    load(text);
    return true;
}

bool SavedOptions::saveFile(const std::string &path) const
{
    std::error_code ignored;
    const std::filesystem::path folder = std::filesystem::u8path(path).parent_path();
    if (!folder.empty())
        std::filesystem::create_directories(folder, ignored);
    FILE *file = openUtf8(path.c_str(), "wb");
    if (!file)
        return false;
    const std::string text = save();
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && written;
}
