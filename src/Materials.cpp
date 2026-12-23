/************************************************************************
     File:        Materials.cpp

     Comment:     See Materials.h.

*************************************************************************/
#include "Materials.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include "Utilities/Utf8File.H"

namespace Materials
{

namespace
{
struct Info
{
    const char *name; // also the file's key, in lower case
    const char *key;
    const char *usedOn;
};
const Info kInfo[Count] = {
    {"Plain", "plain", "everything else"},
    {"Steel", "steel", "the rails and their plates"},
    {"Iron", "iron", "minecarts, lanterns, iron ore"},
    {"Gold", "gold", "gold blocks, gold ore"},
    {"Gem", "gem", "crystals, diamond ore"},
    {"Glass", "glass", "windows, sea lanterns"},
    {"Ice", "ice", "the ice spikes"},
    {"Snow", "snow", "snow, snowy ground"},
    {"Prismarine", "prismarine", "the sea's ring gates"},
    {"Lava", "lava", "lava and magma"},
};

struct FieldInfo
{
    const char *name;
    const char *key;
    float max;
};
const FieldInfo kFields[static_cast<int>(Field::Count)] = {
    {"Roughness", "roughness", 1.0f},     {"Metallic", "metallic", 1.0f},
    {"Reflectance", "reflectance", 1.0f}, {"Clear Coat", "clearcoat", 1.0f},
    {"Sparkle", "sparkle", 1.0f},         {"Iridescence", "iridescence", 1.0f},
    {"Emissive", "emissive", 3.0f},
};

std::string trim(const std::string &text)
{
    const size_t first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return std::string();
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

Params make(float roughness, float metallic, float reflectance, float clearCoat, float sparkle,
            float iridescence, float emissive = 1.0f)
{
    Params p;
    p.roughness = roughness;
    p.metallic = metallic;
    p.reflectance = reflectance;
    p.clearCoat = clearCoat;
    p.sparkle = sparkle;
    p.iridescence = iridescence;
    p.emissive = emissive;
    return p;
}
} // namespace

const char *name(Id id)
{
    return id >= 0 && id < Count ? kInfo[id].name : "?";
}

const char *usedOn(Id id)
{
    return id >= 0 && id < Count ? kInfo[id].usedOn : "";
}

const char *fieldName(Field f)
{
    return kFields[static_cast<int>(f)].name;
}

float fieldMax(Field f)
{
    return kFields[static_cast<int>(f)].max;
}

float &field(Params &p, Field f)
{
    switch (f)
    {
    case Field::Roughness:
        return p.roughness;
    case Field::Metallic:
        return p.metallic;
    case Field::Reflectance:
        return p.reflectance;
    case Field::ClearCoat:
        return p.clearCoat;
    case Field::Sparkle:
        return p.sparkle;
    case Field::Iridescence:
        return p.iridescence;
    default:
        return p.emissive;
    }
}

float field(const Params &p, Field f)
{
    return field(const_cast<Params &>(p), f);
}

Id idOf(float t)
{
    const int id = static_cast<int>(std::floor(t + 0.05f));
    return id > 0 && id < Count ? static_cast<Id>(id) : Plain;
}

Mask maskOf(float t)
{
    const float f = t - std::floor(t + 0.05f);
    switch (static_cast<int>(std::floor(f * 4.0f + 0.5f)))
    {
    case 1:
        return Mask::Colourful;
    case 2:
        return Mask::Bright;
    case 3:
        return Mask::Dull;
    default:
        return Mask::Whole;
    }
}

const char *name(Reflections r)
{
    switch (r)
    {
    case Reflections::Off:
        return "Off";
    case Reflections::Sky:
        return "Sky";
    default:
        return "Screen";
    }
}

Table::Table()
{
    for (int i = 0; i < Count; ++i)
        m_params[i] = defaults(static_cast<Id>(i));
}

Params Table::defaults(Id id)
{
    //            rough  metal  refl   coat   sparkle irid  emissive
    switch (id)
    {
    case Steel: // brushed steel, with a broad highlight along the track
        return make(0.48f, 1.0f, 0.5f, 0.0f, 0.0f, 0.0f);
    case Iron: // wrought, a little worn
        return make(0.42f, 0.9f, 0.5f, 0.0f, 0.0f, 0.0f);
    case Gold:
        return make(0.16f, 1.0f, 0.5f, 0.0f, 0.05f, 0.0f);
    case Gem: // diamond-like: F0 about 17%, fire in its glints
        return make(0.04f, 0.0f, 1.0f, 0.0f, 0.7f, 0.6f);
    case Glass:
        return make(0.02f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f);
    case Ice: // a film of melt water on it
        return make(0.14f, 0.0f, 0.45f, 0.6f, 0.15f, 0.0f);
    case Snow: // matte, but the crystals glitter
        return make(0.75f, 0.0f, 0.4f, 0.0f, 0.8f, 0.0f);
    case Prismarine:
        return make(0.3f, 0.0f, 0.6f, 0.0f, 0.0f, 0.7f);
    case Lava:
        return make(0.55f, 0.0f, 0.4f, 0.0f, 0.0f, 0.0f, 1.0f);
    default:
        return Params();
    }
}

void Table::uniforms(float a[Count * 4], float b[Count * 4]) const
{
    for (int i = 0; i < Count; ++i)
    {
        const Params &p = m_params[i];
        a[i * 4 + 0] = p.roughness;
        a[i * 4 + 1] = p.metallic;
        a[i * 4 + 2] = 0.16f * p.reflectance * p.reflectance;
        a[i * 4 + 3] = p.clearCoat;
        b[i * 4 + 0] = p.sparkle;
        b[i * 4 + 1] = p.iridescence;
        b[i * 4 + 2] = p.emissive;
        b[i * 4 + 3] = 0.0f;
    }
}

std::string Table::save() const
{
    std::string text = "# RollerCoasters materials, set in Options > Video Settings > Materials.\n"
                       "# material.field:value\n";
    for (int i = 1; i < Count; ++i)
        for (int f = 0; f < static_cast<int>(Field::Count); ++f)
        {
            char value[32];
            std::snprintf(value, sizeof(value), "%.3g",
                          static_cast<double>(field(m_params[i], static_cast<Field>(f))));
            text += std::string(kInfo[i].key) + "." + kFields[f].key + ":" + value + "\n";
        }
    return text;
}

void Table::load(const std::string &text)
{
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
        const size_t dot = line.find('.');
        if (colon == std::string::npos || dot == std::string::npos || dot > colon)
            continue;
        const std::string material = trim(line.substr(0, dot));
        const std::string fieldKey = trim(line.substr(dot + 1, colon - dot - 1));
        const std::string value = trim(line.substr(colon + 1));
        int id = -1;
        for (int i = 1; i < Count; ++i)
            if (material == kInfo[i].key)
                id = i;
        int f = -1;
        for (int k = 0; k < static_cast<int>(Field::Count); ++k)
            if (fieldKey == kFields[k].key)
                f = k;
        if (id < 0 || f < 0 || value.empty())
            continue;
        char *stop = nullptr;
        const float number = std::strtof(value.c_str(), &stop);
        if (stop == value.c_str() || *stop != '\0' || !(number >= 0.0f) || number > kFields[f].max)
            continue;
        field(m_params[id], static_cast<Field>(f)) = number;
    }
    changed();
}

bool Table::loadFile(const std::string &path)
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

bool Table::saveFile(const std::string &path) const
{
    std::error_code ignored;
    const std::filesystem::path parent = std::filesystem::u8path(path).parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, ignored);
    FILE *file = openUtf8(path.c_str(), "wb");
    if (!file)
        return false;
    const std::string text = save();
    const bool ok = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && ok;
}

} // namespace Materials
