// Checks the sea life a texture pack dresses (SeaCreatures.h, OceanWorld::lifePictures and
// seaLife()), without a card: the picture sizes taken from a pack and the files read; the cube's
// faces facing out, counter-clockwise from outside, each cut from its place in the box's net at
// its own size; every model's parts after their parents and every face it shows inside its
// picture; a part turned on its parent; the tropical fish's two layers tinted. Then a made-up
// pack (patterns drawn here, no picture of the game's) in a folder of its own under the
// system's temporary folder: what it has is read, the cod at twice the size; a salmon of the
// wrong size and a missing glow squid are left out, and those creatures keep their plain boxes;
// the squid and the dolphin are read from where the newer games keep them.
#include "AppControl.h"
#include "OceanWorld.h"
#include "SeaCreatures.h"
#include "TexturePack.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

namespace
{
namespace fs = std::filesystem;
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

const char *kNames[SeaCreatures::KIND_COUNT] = {
    "cod",    "salmon", "pufferfish", "tropical fish A", "tropical fish B",
    "turtle", "squid",  "glow squid", "dolphin"};

// Corner c of a box w x h x d in the game's pixels: its point, and its place
// in the net from (0, 0) (SeaCreatures::kCube).
void corner(int c, const float size[3], float point[3], float net[2])
{
    const SeaCreatures::Corner &k = SeaCreatures::kCube[c];
    for (int a = 0; a < 3; ++a)
        point[a] = k.corner[a] * size[a];
    net[0] = k.du[0] * size[0] + k.du[1] * size[1] + k.du[2] * size[2];
    net[1] = k.dv[0] * size[0] + k.dv[1] * size[1] + k.dv[2] * size[2];
}

void checkSizesAndNames()
{
    using namespace SeaCreatures;
    expect(layoutWidth(COD) == 32 && layoutHeight(COD) == 32 && layoutWidth(TROPICAL_B) == 32 &&
               layoutWidth(TURTLE) == 128 && layoutHeight(TURTLE) == 64 &&
               layoutWidth(SQUID) == 64 && layoutHeight(SQUID) == 32 &&
               layoutWidth(GLOW_SQUID) == 64 && layoutHeight(GLOW_SQUID) == 32 &&
               layoutWidth(DOLPHIN) == 64 && layoutHeight(DOLPHIN) == 64,
           "the layouts: 32 x 32 for the fish, 128 x 64 for the turtle, 64 x 32 for the squid, "
           "64 x 64 for the dolphin");
    expect(fitsFish(32, 32) && fitsFish(64, 64) && fitsFish(512, 512) && !fitsFish(16, 16) &&
               !fitsFish(32, 64) && !fitsFish(48, 48) && !fitsFish(0, 0),
           "a fish's picture: its layout times a whole number");
    expect(fitsTurtle(128, 64) && fitsTurtle(256, 128) && !fitsTurtle(64, 32) &&
               !fitsTurtle(128, 128) && !fitsTurtle(192, 96),
           "the turtle's picture: its layout times a whole number");
    expect(fitsSquid(64, 32) && fitsSquid(128, 64) && !fitsSquid(32, 16) && !fitsSquid(64, 64) &&
               fitsDolphin(64, 64) && fitsDolphin(128, 128) && !fitsDolphin(32, 32) &&
               !fitsDolphin(64, 32) && fits(GLOW_SQUID, 64, 32) && !fits(GLOW_SQUID, 64, 64) &&
               fits(DOLPHIN, 64, 64) && fits(TURTLE, 128, 64) && fits(COD, 32, 32),
           "the squid's and the dolphin's pictures: their layouts times a whole number");
    expect(std::string(packName(COD)) == "fish/cod" &&
               std::string(packName(SALMON)) == "fish/salmon" &&
               std::string(packName(PUFFERFISH)) == "fish/pufferfish" &&
               std::string(packName(TROPICAL_A)) == "fish/tropical_a" &&
               std::string(packName(TROPICAL_B)) == "fish/tropical_b" &&
               std::string(packName(TURTLE)) == "turtle/big_sea_turtle|turtle/turtle" &&
               std::string(packName(SQUID)) == "squid/squid|squid" &&
               std::string(packName(GLOW_SQUID)) == "squid/glow_squid" &&
               std::string(packName(DOLPHIN)) == "dolphin/dolphin|dolphin" &&
               patternName(TROPICAL_A, 1) == "fish/tropical_a_pattern_1" &&
               patternName(TROPICAL_B, 6) == "fish/tropical_b_pattern_6",
           "the files under the pack's textures/entity/");
}

// The cube: each face's four corners on its side, facing out,
// counter-clockwise seen from outside (its normal the way it faces);
// each face cut from its place in the net, at its own size
// and not stretched or turned (every edge as long in the net as on the
// box, along the net's rows or columns).
void checkCube()
{
    const float size[3] = {2.0f, 3.0f, 5.0f}; // w, h, d all different
    const float w = size[0], h = size[1], d = size[2];
    // where each face lies in the net: u from, u to, v from, v to
    const float places[6][4] = {{2 * d + w, 2 * d + 2 * w, d, d + h}, // +z, the back
                                {d, d + w, d, d + h},                 // -z, the front
                                {d + w, d + 2 * w, 0, d},             // +y, the bottom
                                {d, d + w, 0, d},                     // -y, the top
                                {d + w, 2 * d + w, d, d + h},         // +x
                                {0, d, d, d + h}};                    // -x
    bool sides = true, out = true, turning = true, placed = true, edges = true;
    for (int face = 0; face < 6; ++face)
    {
        float points[4][3], nets[4][2];
        const SeaCreatures::Corner &first = SeaCreatures::kCube[face * 4];
        int axis = 0;
        for (int a = 0; a < 3; ++a)
            if (first.normal[a] != 0.0f)
                axis = a;
        float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
        for (int i = 0; i < 4; ++i)
        {
            const SeaCreatures::Corner &k = SeaCreatures::kCube[face * 4 + i];
            corner(face * 4 + i, size, points[i], nets[i]);
            for (int a = 0; a < 3; ++a)
                out = out && k.normal[a] == first.normal[a];
            sides = sides && k.corner[axis] == (first.normal[axis] > 0.0f ? 1.0f : 0.0f);
            for (int t = 0; t < 2; ++t)
            {
                lo[t] = std::fmin(lo[t], nets[i][t]);
                hi[t] = std::fmax(hi[t], nets[i][t]);
            }
        }
        for (int i = 1; i < 3; ++i)
        {
            // (p[i] - p[0]) x (p[i + 1] - p[0]) along the normal
            float e1[3], e2[3];
            for (int a = 0; a < 3; ++a)
            {
                e1[a] = points[i][a] - points[0][a];
                e2[a] = points[i + 1][a] - points[0][a];
            }
            const float cross[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                    e1[0] * e2[1] - e1[1] * e2[0]};
            turning = turning && cross[0] * first.normal[0] + cross[1] * first.normal[1] +
                                         cross[2] * first.normal[2] >
                                     0.0f;
        }
        placed = placed && lo[0] == places[face][0] && hi[0] == places[face][1] &&
                 lo[1] == places[face][2] && hi[1] == places[face][3];
        for (int i = 0; i < 4; ++i)
        {
            const int j = (i + 1) % 4;
            float length = 0.0f;
            for (int a = 0; a < 3; ++a)
                length += (points[j][a] - points[i][a]) * (points[j][a] - points[i][a]);
            const float du = nets[j][0] - nets[i][0], dv = nets[j][1] - nets[i][1];
            edges = edges && (du == 0.0f || dv == 0.0f) &&
                    std::fabs(std::sqrt(length) - std::sqrt(du * du + dv * dv)) < 1e-5f;
        }
    }
    expect(sides && out, "kCube: each face's corners on its side, one normal facing out");
    expect(turning, "kCube: each face counter-clockwise seen from outside");
    expect(placed, "kCube: each face cut from its place in the box's net (the game's layout)");
    expect(edges, "kCube: each face at its own size in the net, not stretched or turned");
}

// Every model: parts after their parents, boxes on parts, no box of a
// negative size, every face it shows inside its picture (of a fin's two
// faces in one plane at least one: the game shows the other from behind,
// and the pufferfish's back spines have it outside), its middle among its
// boxes; the fish's fins with no depth (the turtle's flippers, the squid's
// tentacles and the dolphin's fins have some).
void checkModels()
{
    for (int kind = 0; kind < SeaCreatures::KIND_COUNT; ++kind)
    {
        const SeaCreatures::Model &m = SeaCreatures::model(kind);
        bool parts = !m.parts.empty() && !m.boxes.empty(), sizes = true, inside = true;
        bool flat = false;
        for (size_t i = 0; i < m.parts.size(); ++i)
            parts = parts && m.parts[i].parent < static_cast<int>(i);
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        std::vector<float> matrices;
        SeaCreatures::partMatrices(m, 0.0f, matrices);
        for (const SeaCreatures::Box &b : m.boxes)
        {
            parts = parts && b.part >= 0 && static_cast<size_t>(b.part) < m.parts.size();
            if (!parts)
                break;
            bool faceInside[6], seen[6];
            for (int face = 0; face < 6; ++face)
            {
                float u0 = 2.0f, u1 = -2.0f, v0 = 2.0f, v1 = -2.0f;
                for (int c = face * 4; c < face * 4 + 4; ++c)
                {
                    float u, v;
                    SeaCreatures::cornerUv(kind, b, c, u, v);
                    u0 = std::fmin(u0, u);
                    u1 = std::fmax(u1, u);
                    v0 = std::fmin(v0, v);
                    v1 = std::fmax(v1, v);
                }
                seen[face] = u0 < u1 && v0 < v1;
                faceInside[face] = u0 >= 0.0f && u1 <= 1.0f && v0 >= 0.0f && v1 <= 1.0f;
            }
            for (int pair = 0; pair < 3; ++pair) // across z, y and x
            {
                const int axis = 2 - pair, a = pair * 2, c = a + 1;
                sizes = sizes && b.size[axis] >= 0.0f;
                if (b.size[axis] == 0.0f)
                {
                    flat = true;
                    inside = inside && (!seen[a] || faceInside[a] || faceInside[c]);
                }
                else
                    inside = inside && (!seen[a] || faceInside[a]) && (!seen[c] || faceInside[c]);
            }
            // the box's corners in the model's space
            const float *p = &matrices[static_cast<size_t>(b.part) * 16];
            for (int c = 0; c < 8; ++c)
            {
                const float q[3] = {b.origin[0] + ((c & 1) ? b.size[0] : 0.0f),
                                    b.origin[1] + ((c & 2) ? b.size[1] : 0.0f),
                                    b.origin[2] + ((c & 4) ? b.size[2] : 0.0f)};
                for (int a = 0; a < 3; ++a)
                {
                    const float x = p[a] * q[0] + p[4 + a] * q[1] + p[8 + a] * q[2] + p[12 + a];
                    lo[a] = std::fmin(lo[a], x);
                    hi[a] = std::fmax(hi[a], x);
                }
            }
        }
        bool middle = true;
        for (int a = 0; a < 3; ++a)
            middle = middle && m.centre[a] > lo[a] && m.centre[a] < hi[a];
        const std::string name = kNames[kind];
        expect(parts && sizes, (name + ": parts after their parents, boxes on them").c_str());
        expect(inside, (name + ": every face it shows inside its picture").c_str());
        if (kind < SeaCreatures::TURTLE) // the fish
            expect(flat, (name + ": fins with no depth").c_str());
        expect(middle, (name + ": its middle among its boxes").c_str());
    }
}

// A part turns on its parent: the salmon's tail hangs on its back half and
// swings with it; a fin is turned about z (the cod's right one by -45
// degrees); the body does not move with the motion.
void checkParts()
{
    const SeaCreatures::Model &salmon = SeaCreatures::model(SeaCreatures::SALMON);
    std::vector<float> rest, moved;
    SeaCreatures::partMatrices(salmon, 0.0f, rest);
    SeaCreatures::partMatrices(salmon, 10.0f, moved);
    int tail = -1;
    for (size_t i = 0; i < salmon.parts.size(); ++i)
        if (salmon.parts[i].parent >= 0)
            tail = static_cast<int>(i);
    bool hangs = tail >= 0;
    if (hangs)
    {
        const SeaCreatures::Part &t = salmon.parts[static_cast<size_t>(tail)];
        const SeaCreatures::Part &back = salmon.parts[static_cast<size_t>(t.parent)];
        // the tail's pivot, on the back half turned by its own swing
        const float turn = back.swing[1] * 10.0f * 3.14159265f / 180.0f;
        const float x = back.pivot[0] + std::sin(turn) * t.pivot[2];
        const float z = back.pivot[2] + std::cos(turn) * t.pivot[2];
        const float *m = &moved[static_cast<size_t>(tail) * 16];
        hangs = std::fabs(m[12] - x) < 1e-4f && std::fabs(m[13] - back.pivot[1]) < 1e-4f &&
                std::fabs(m[14] - z) < 1e-4f;
    }
    expect(hangs, "partMatrices(): the salmon's tail hangs on its back half and swings with it");
    bool still = true;
    for (int k = 0; k < 16; ++k)
        still = still && rest[static_cast<size_t>(k)] == moved[static_cast<size_t>(k)];
    expect(still, "partMatrices(): the salmon's front half does not swing");

    const SeaCreatures::Model &cod = SeaCreatures::model(SeaCreatures::COD);
    std::vector<float> m;
    SeaCreatures::partMatrices(cod, 0.0f, m);
    bool fin = false;
    for (size_t i = 0; i < cod.parts.size(); ++i)
        if (cod.parts[i].rotation[2] < 0.0f)
        {
            const float *f = &m[i * 16];
            // x turned -45 degrees about z (as glRotatef): (cos, -sin)
            fin = std::fabs(f[0] - 0.70710678f) < 1e-5f && std::fabs(f[1] + 0.70710678f) < 1e-5f;
        }
    expect(fin, "partMatrices(): the cod's right fin turned -45 degrees about z");
}

void checkTropical()
{
    SeaCreatures::Picture base, pattern;
    base.width = base.height = 32;
    base.rgba.assign(32 * 32 * 4, 200);
    for (size_t i = 3; i < base.rgba.size(); i += 4)
        base.rgba[i] = (i / 4) % 32 == 31 ? 0 : 255; // the last column see-through
    pattern.width = pattern.height = 16;             // half the size: stretched
    pattern.rgba.assign(16 * 16 * 4, 0);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 8; ++x)
        {
            unsigned char *p = &pattern.rgba[static_cast<size_t>(y * 16 + x) * 4];
            p[0] = p[1] = p[2] = 255;
            p[3] = 255;
        }
    const unsigned char body[3] = {255, 128, 0}, stripes[3] = {0, 0, 255};
    const SeaCreatures::Picture both = SeaCreatures::tropical(base, &pattern, body, stripes);
    const SeaCreatures::Picture plain = SeaCreatures::tropical(base, nullptr, body, stripes);
    auto at = [](const SeaCreatures::Picture &p, int x, int y) {
        return &p.rgba[static_cast<size_t>(y * p.width + x) * 4];
    };
    const unsigned char *striped = at(both, 3, 5), *bare = at(both, 20, 5), *edge = at(both, 31, 9),
                        *alone = at(plain, 3, 5);
    expect(both.width == 32 && both.height == 32 && striped[0] == 0 && striped[1] == 0 &&
               striped[2] == 255 && striped[3] == 255 && bare[0] == 200 && bare[1] == 100 &&
               bare[2] == 0 && bare[3] == 255 && edge[3] == 0,
           "tropical(): the base tinted by the body's colour, the pattern (stretched) by the "
           "stripes'");
    expect(alone[0] == 200 && alone[1] == 100 && alone[2] == 0,
           "tropical(): without a pattern, the base alone");
    SeaCreatures::Picture shortBase = base;
    shortBase.rgba.resize(shortBase.rgba.size() / 2);
    const SeaCreatures::Picture none = SeaCreatures::tropical(shortBase, &pattern, body, stripes);
    expect(none.width == 0 && none.rgba.empty(),
           "tropical(): a base short of its pixels gives no picture (the fish stays plain)");
}

// A picture of a made-up pattern (none of the game's): squares of two
// shades, a hole every fifth column on every third row.
void writePicture(const fs::path &file, int width, int height, std::string &error, bool &ok)
{
    std::vector<unsigned char> rgba(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            unsigned char *p = &rgba[(static_cast<size_t>(y) * width + x) * 4];
            p[0] = static_cast<unsigned char>(((x + y) % 2 != 0) ? 60 : 180);
            p[1] = 120;
            p[2] = static_cast<unsigned char>(x * 255 / width);
            p[3] = (x % 5 == 4 && y % 3 == 0) ? 0 : 255;
        }
    ok = ok && AppControl::writePng(file.u8string(), rgba, width, height, error, 4);
}

void checkPack()
{
    expect(OceanWorld::lifePictures(nullptr).size() == 29,
           "lifePictures(nullptr): one empty picture for each of the 29 (4 kinds, 22 varieties of "
           "tropical fish, then the squid, the glow squid and the dolphin)");
    bool empty = true;
    for (const SeaCreatures::Picture &p : OceanWorld::lifePictures(nullptr))
        empty = empty && p.width == 0 && p.rgba.empty();
    expect(empty, "lifePictures(nullptr): all of them empty");

    const fs::path folder = fs::temp_directory_path() / "rollercoasters-seacreatures-check";
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    const fs::path textures = folder / "assets" / "minecraft" / "textures";
    fs::create_directories(textures / "entity" / "fish");
    fs::create_directories(textures / "entity" / "minecart");
    fs::create_directories(textures / "entity" / "turtle");
    fs::create_directories(textures / "entity" / "squid");
    fs::create_directories(textures / "entity" / "dolphin");
    fs::create_directories(textures / "block");
    std::ofstream(folder / "pack.mcmeta") << "{\"pack\": {\"pack_format\": 15, "
                                             "\"description\": \"SeaCreaturesCheck\"}}\n";
    std::string error;
    bool written = true;
    const fs::path fish = textures / "entity" / "fish";
    writePicture(fish / "cod.png", 64, 64, error, written);    // twice the size
    writePicture(fish / "salmon.png", 32, 16, error, written); // not its layout
    writePicture(fish / "pufferfish.png", 32, 32, error, written);
    // the turtle under the newer games' name, twice the size
    writePicture(textures / "entity" / "turtle" / "turtle.png", 256, 128, error, written);
    writePicture(fish / "tropical_a.png", 32, 32, error, written);
    writePicture(fish / "tropical_a_pattern_1.png", 32, 32, error, written);
    writePicture(fish / "tropical_b.png", 32, 32, error, written); // no pattern of its own
    // the squid and the dolphin where the newer games keep them, the
    // dolphin twice the size, no glow squid
    writePicture(textures / "entity" / "squid" / "squid.png", 64, 32, error, written);
    writePicture(textures / "entity" / "dolphin" / "dolphin.png", 128, 128, error, written);
    writePicture(textures / "block" / "snow.png", 16, 16, error, written);
    writePicture(textures / "entity" / "minecart" / "minecart.png", 128, 64, error, written);
    writePicture(textures / "block" / "tnt_side.png", 32, 32, error, written);
    writePicture(textures / "block" / "tnt_top.png", 16, 16, error, written);
    if (!error.empty())
        std::printf("%s\n", error.c_str());
    expect(written, "the made-up pack is written");

    TexturePack::Pack pack;
    const bool opened = pack.open(folder.u8string());
    expect(opened, "the made-up pack opens");
    {
        OceanWorld world;
        auto partial = std::make_shared<TexturePack::Pack>();
        expect(partial->open(folder.u8string()), "the partial TNT pack opens");
        world.setTexturePack(partial);
        const auto &list = world.lifePictures();
        const size_t slot = list.size() - OceanWorld::builtInLifePictures;
        const auto &net = list[slot];
        const auto blue = [&](int x, int y) {
            return net.rgba[static_cast<size_t>((y * net.width + x) * 4 + 2)];
        };
        expect(net.width == 128 && net.height == 64 && blue(32, 0) == 21 && blue(64, 0) == 239 &&
                   blue(0, 32) == 247 && blue(96, 32) == 247,
               "TNT uses the 32px side, resamples the 16px lid and retains the missing bottom");
        std::vector<OceanWorld::Box> carts;
        OceanWorld::seaLife(0, carts, &list, 34.8f);
        int count = 0, panels = 0;
        for (const auto &b : carts)
            if (b.picture == static_cast<int>(slot))
                ++count;
            else if (b.picture == static_cast<int>(slot + 1))
                ++panels;
        expect(count == 1 && panels == 5 && list[slot + 1].width == 128,
               "one TNT cube rides in the pack's five-panel minecart");
        auto missing = list;
        missing[slot] = {};
        missing[slot + 1] = {};
        OceanWorld::seaLife(0, carts, &missing, 34.8f);
        for (const auto &b : carts)
            if (b.picture == static_cast<int>(slot) || b.picture == static_cast<int>(slot + 1))
                expect(false, "an empty TNT or minecart slot cannot be sampled");
        world.setTexturePack(nullptr);
        expect(world.lifePictures()[slot].width == 64 && world.lifePictures()[slot + 1].width == 64,
               "built-in TNT returns after unloading the pack");
    }
    const std::vector<SeaCreatures::Picture> pictures = OceanWorld::lifePictures(&pack);
    auto has = [&](size_t i, int width) {
        return i < pictures.size() && pictures[i].width == width &&
               pictures[i].rgba.size() == static_cast<size_t>(width * pictures[i].height * 4);
    };
    expect(pictures.size() == 29 && has(0, 64) && pictures[1].width == 0 && has(2, 32) &&
               has(3, 256) && has(26, 64) && pictures[27].width == 0 && has(28, 128),
           "lifePictures(): the cod at twice the size, the pufferfish, the turtle under its newer "
           "name, the squid, the dolphin at twice the size; not the salmon of the wrong size, nor "
           "the glow squid the pack has not");
    bool varieties = true;
    for (size_t i = 4; i < 26; ++i)
        varieties = varieties && has(i, 32);
    expect(varieties,
           "lifePictures(): every variety of tropical fish, with or without its pattern");
    // varieties 0 and 1 have different colours: their pictures are tinted apart
    expect(varieties && pictures[4].rgba != pictures[6].rgba &&
               pictures[5].rgba != pictures[7].rgba,
           "lifePictures(): each variety's picture tinted with its own colours");

    // the creatures without a picture keep their plain boxes
    std::vector<OceanWorld::Box> boxes;
    OceanWorld::seaLife(3.0f, boxes, &pictures);
    std::vector<int> worn(pictures.size(), 0);
    for (const OceanWorld::Box &b : boxes)
        if (b.picture >= 0 && static_cast<size_t>(b.picture) < worn.size())
            ++worn[static_cast<size_t>(b.picture)];
    expect(worn[0] > 0 && worn[1] == 0 && worn[2] > 0 && worn[3] > 0 && worn[4] > 0 &&
               worn[26] > 0 && worn[27] == 0 && worn[28] > 0,
           "seaLife(): the cod, the pufferfish, the turtles, the tropical fish, the squid and the "
           "dolphins dressed, the salmon and the glow squid plain");

    // and with no pictures at all, nothing changes: the same boxes as before
    std::vector<OceanWorld::Box> none, plain;
    const std::vector<SeaCreatures::Picture> nothing = OceanWorld::lifePictures(nullptr);
    OceanWorld::seaLife(3.0f, none, &nothing);
    OceanWorld::seaLife(3.0f, plain);
    bool same = none.size() == plain.size() && !plain.empty();
    for (size_t i = 0; same && i < plain.size(); ++i)
        for (int k = 0; k < 16; ++k)
            same = same && none[i].model[k] == plain[i].model[k] && none[i].picture < 0;
    expect(same, "seaLife(): a pack with none of the pictures leaves every box as it was");
    fs::remove_all(folder, ignored);
}
} // namespace

int main()
{
    checkSizesAndNames();
    checkCube();
    checkModels();
    checkParts();
    checkTropical();
    checkPack();
    std::printf("%s\n", failures == 0 ? "SeaCreaturesCheck passed" : "SeaCreaturesCheck FAILED");
    return failures == 0 ? 0 : 1;
}
