/************************************************************************
     File:        Materials.h

     Comment:     What special surfaces are made of, so each catches the
                  light its own way: polished steel rails, the iron of the
                  minecarts and lanterns, gold, gems, glass, ice, snow,
                  prismarine and lava.

                  Each material has a few physically based numbers:

                  * roughness   0 mirror .. 1 chalk: how sharp the sun's
                                highlight and the reflections are
                  * metallic    0 stone, wood .. 1 metal: a metal has no
                                diffuse colour, it reflects in its own
                                colour (gold mirrors the sky golden)
                  * reflectance how much a non-metal mirrors head on
                                (F0 = 0.16 r^2: 0.5 is 4%, glass and water)
                  * clear coat  a second, glassy layer on top (wet ice)
                  * sparkle     glints: tiny facets that flash as you move
                  * iridescence a thin film: colours that shift with the
                                angle, as on a soap bubble
                  * emissive    how strongly its own glow shines

                  A drawing tags what it draws with tag() in texture unit
                  2's coordinate (the island's chunks per texture, see
                  BlockMesh); the light shader (AdvancedLighting) looks the
                  numbers up. Untagged surfaces (0) are lit exactly as
                  before. The mask says which texels of the texture have
                  the material: all, only the colourful flecks (gold in an
                  ore, so the stone round it stays matte) or only the
                  bright ones (the snow on a snowy dirt block).

                  The numbers can be changed in Options > Video Settings >
                  Materials and are kept in data/materials.txt.

*************************************************************************/
#pragma once

#include <string>

namespace Materials
{

enum Id
{
    Plain = 0, // lit as before (no special material)
    Steel,     // the rails and their plates
    Iron,      // minecarts, lanterns, chains, iron in the ore
    Gold,      // gold blocks, gold in the ore
    Gem,       // crystals, diamonds
    Glass,     // windows, sea lanterns
    Ice,       // packed ice
    Snow,      // snow
    Prismarine,
    Lava, // lava and magma: their glow
    Count
};

// Which texels of a tagged texture are the material.
enum class Mask
{
    Whole,     // all of it
    Colourful, // saturated texels only: flecks in grey stone
    Bright,    // light texels only: snow on dirt
    Dull       // grey texels only: a lantern's iron frame round its glass
};

struct Params
{
    float roughness = 0.5f;
    float metallic = 0.0f;
    float reflectance = 0.5f;
    float clearCoat = 0.0f;
    float sparkle = 0.0f;
    float iridescence = 0.0f;
    float emissive = 1.0f;
};

// The numbers one can change, in the order the Materials screen lists them.
enum class Field
{
    Roughness,
    Metallic,
    Reflectance,
    ClearCoat,
    Sparkle,
    Iridescence,
    Emissive,
    Count
};

const char *name(Id id);            // "Gold"
const char *usedOn(Id id);          // "gold blocks, gold ore" (for the screen)
const char *fieldName(Field field); // "Roughness"
float fieldMax(Field field);        // 1, or 3 for Emissive
float &field(Params &params, Field field);
float field(const Params &params, Field field);

// The value texture unit 2's s coordinate carries: the id, and the mask in
// the fraction (Whole .0, Colourful .25, Bright .5, Dull .75).
inline float tag(Id id, Mask mask = Mask::Whole)
{
    return static_cast<float>(id) + 0.25f * static_cast<float>(static_cast<int>(mask));
}
// ... and back (the shader does the same).
Id idOf(float tag);
Mask maskOf(float tag);

// How reflections are drawn (Options > Video Settings > Materials).
enum class Reflections
{
    Off,   // only the sun's highlight
    Sky,   // the sky, in the light shader
    Screen // the sky, and what is on screen traced in a post pass
};
const char *name(Reflections reflections);

class Table
{
  public:
    Table(); // the defaults

    static Params defaults(Id id);

    const Params &operator[](Id id) const
    {
        return m_params[id];
    }
    Params &operator[](Id id)
    {
        return m_params[id];
    }
    void reset(Id id)
    {
        m_params[id] = defaults(id);
        changed();
    }

    // The shader's uniform arrays, Count vec4s each:
    // a = (roughness, metallic, F0, clear coat),
    // b = (sparkle, iridescence, emissive, 0). Plain's entries are unused.
    void uniforms(float a[Count * 4], float b[Count * 4]) const;

    // data/materials.txt: "gold.roughness:0.18" a line. Lines that are not
    // understood, unknown names and numbers out of range are skipped (the
    // value stays as it was).
    static constexpr const char *kFile = "data/materials.txt";
    std::string save() const;
    void load(const std::string &text);
    bool loadFile(const std::string &path = kFile); // false when there is no file
    bool saveFile(const std::string &path = kFile) const;

    // Bumped by every change, so a cache can tell (LightingFrame).
    unsigned int version() const
    {
        return m_version;
    }
    void changed()
    {
        ++m_version;
    }

  private:
    Params m_params[Count];
    unsigned int m_version = 1;
};

} // namespace Materials
