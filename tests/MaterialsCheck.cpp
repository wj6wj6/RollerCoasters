// The special materials (Materials.h): the tag a drawing puts in texture unit 2 reads back as
// the same material and mask, the defaults are in range and differ where they should (metals
// metallic, glass smooth, snow rough and glittering), the shader's uniforms carry F0 = 0.16 r^2,
// and data/materials.txt is written and read back, skipping what it does not understand.
#include "Materials.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

bool near(float a, float b)
{
    return std::fabs(a - b) < 1e-4f;
}
} // namespace

int main()
{
    using namespace Materials;

    // tags, as the shader decodes them (floor for the id, the fraction for the mask)
    bool roundTrip = true;
    for (int i = 0; i < Count; ++i)
        for (Mask m : {Mask::Whole, Mask::Colourful, Mask::Bright, Mask::Dull})
        {
            const float t = tag(static_cast<Id>(i), m);
            roundTrip =
                roundTrip && idOf(t) == static_cast<Id>(i) && (i == Plain || maskOf(t) == m);
        }
    expect(roundTrip, "every material and mask reads back from its tag");
    expect(tag(Plain) == 0.0f, "plain is 0, the value texture unit 2 has when nothing sets it");
    expect(idOf(-1.0f) == Plain && idOf(static_cast<float>(Count)) == Plain,
           "tags out of range are none");

    // the defaults
    const Table table;
    bool inRange = true;
    for (int i = 1; i < Count; ++i)
        for (int f = 0; f < static_cast<int>(Field::Count); ++f)
        {
            const float v = field(table[static_cast<Id>(i)], static_cast<Field>(f));
            inRange = inRange && v >= 0.0f && v <= fieldMax(static_cast<Field>(f));
        }
    expect(inRange, "every default is within its slider");
    expect(table[Steel].metallic == 1.0f && table[Gold].metallic == 1.0f &&
               table[Iron].metallic > 0.5f,
           "steel, gold and iron are metals");
    expect(table[Glass].metallic == 0.0f && table[Ice].metallic == 0.0f &&
               table[Gem].metallic == 0.0f,
           "glass, ice and gems are not");
    expect(table[Glass].roughness < 0.05f && table[Gold].roughness < table[Iron].roughness &&
               table[Snow].roughness > 0.5f,
           "glass mirrors, gold is smoother than iron, snow is matte");
    expect(table[Snow].sparkle > 0.5f && table[Gem].sparkle > 0.5f && table[Steel].sparkle == 0.0f,
           "snow and gems glitter, steel does not");
    expect(table[Prismarine].iridescence > 0.5f && table[Ice].clearCoat > 0.0f,
           "prismarine shimmers, ice has a coat of melt water");
    bool named = true;
    for (int i = 0; i < Count; ++i)
        named = named && std::string(name(static_cast<Id>(i))).size() > 1 &&
                std::string(usedOn(static_cast<Id>(i))).size() > 1;
    expect(named, "every material has a name and says what it is on");

    // the shader's uniforms
    float a[Count * 4];
    float b[Count * 4];
    table.uniforms(a, b);
    const Params &gem = table[Gem];
    expect(near(a[Gem * 4 + 0], gem.roughness) && near(a[Gem * 4 + 1], gem.metallic) &&
               near(a[Gem * 4 + 2], 0.16f * gem.reflectance * gem.reflectance) &&
               near(a[Gem * 4 + 3], gem.clearCoat),
           "a: roughness, metallic, F0 = 0.16 r^2, clear coat");
    expect(near(a[Glass * 4 + 2], 0.04f), "reflectance 0.5 is 4%, as glass and water");
    expect(near(b[Gem * 4 + 0], gem.sparkle) && near(b[Gem * 4 + 1], gem.iridescence) &&
               near(b[Gem * 4 + 2], gem.emissive),
           "b: sparkle, iridescence, emissive");

    // data/materials.txt
    Table changed;
    changed[Gold].roughness = 0.5f;
    changed[Ice].sparkle = 0.75f;
    changed[Lava].emissive = 2.5f;
    Table back;
    back.load(changed.save());
    expect(back[Gold].roughness == 0.5f && back[Ice].sparkle == 0.75f &&
               back[Lava].emissive == 2.5f && back[Steel].metallic == 1.0f,
           "saved and read back");
    expect(changed.save().find("\ngold.roughness:0.5\n") != std::string::npos,
           "one material.field:value a line");

    Table skipped;
    const unsigned int before = skipped.version();
    skipped.load("# a comment\ngold.roughness:7\nice.shine:0.3\ncopper.roughness:0.1\n"
                 "gem.sparkle:-1\nsteel.metallic:abc\nsnow.sparkle : 0.25 \r\nlava.emissive\n");
    expect(skipped[Gold].roughness == Table::defaults(Gold).roughness,
           "a number past the slider's end is skipped");
    expect(skipped[Gem].sparkle == Table::defaults(Gem).sparkle && skipped[Steel].metallic == 1.0f,
           "negative numbers and words are skipped");
    expect(skipped[Snow].sparkle == 0.25f, "spaces and Windows line ends are allowed");
    expect(skipped.version() != before, "loading counts as a change");

    Table reset;
    reset[Gold].roughness = 0.9f;
    const unsigned int beforeReset = reset.version();
    reset.reset(Gold);
    expect(reset.version() != beforeReset, "Reset counts as a change");
    expect(reset[Gold].roughness == Table::defaults(Gold).roughness,
           "Reset brings the default back");

    const std::string path = "materials-check.txt";
    expect(changed.saveFile(path), "the file is written");
    Table fromFile;
    expect(fromFile.loadFile(path) && fromFile[Gold].roughness == 0.5f, "and read back");
    std::remove(path.c_str());
    expect(!fromFile.loadFile("no-such-folder/materials.txt"), "no file: false, defaults kept");

    std::printf(failures == 0 ? "MaterialsCheck passed\n" : "MaterialsCheck FAILED\n");
    return failures == 0 ? 0 : 1;
}
