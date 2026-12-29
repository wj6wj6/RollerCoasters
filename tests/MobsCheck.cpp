// Checks the animals' models against their pictures (Mobs.h): every face of every box of the
// land animals falls on painted texels of its built-in picture, within the
// picture, so a texture pack's pictures, laid out the same way, fit them too; and only the
// picture sizes the layout allows are taken from a pack. Step 10b of the move to Vulkan: a
// picture is laid out on a square as both renderers take it, and the quads (Mobs::quads, no
// OpenGL) are the boxes' faces, placed by the matrix given, their texture coordinates in the
// square atlas, the limbs swinging with the stride.
#include "Expect.h"
#include "MatrixMath.h"
#include "Mobs.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
bool opaque(const Mobs::Picture &p, int x0, int y0, int w, int h)
{
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
        {
            if (x < 0 || y < 0 || x >= p.width || y >= p.height)
                return false;
            if (p.rgba[static_cast<size_t>((y * p.width + x) * 4 + 3)] == 0)
                return false;
        }
    return true;
}
} // namespace

int main()
{
    const float mud[4] = {5, 0, 0, 2.5f};
    bool safe = true, walked = false, jumped = false;
    auto previous = Mobs::frogPose(mud, 0, 4.8f);
    for (int i = 1; i <= 3600; ++i)
    {
        const auto p = Mobs::frogPose(mud, static_cast<float>(i) / 60, 4.8f);
        const float step = std::hypot(p.x - previous.x, p.z - previous.z);
        safe = safe && p.x <= 0 && p.x >= -2.5f && p.z >= 0 && p.z <= 5 && p.x * p.z == 0 &&
               p.height >= 0 && step < 0.14f && std::fabs(p.height - previous.height) < 0.17f;
        walked = walked || (p.height == 0 && step > 0.01f && p.stride != 0);
        jumped = jumped || (p.height > 0.8f && step > 0.05f && p.leap > 0);
        previous = p;
    }
    expect(safe && walked && jumped, "frog walks and hops along clear mud without teleporting");
    const float blocked[4]{};
    const auto idleFrog = Mobs::frogPose(blocked, 4, 2.4f);
    expect(idleFrog.x == 0 && idleFrog.z == 0 && idleFrog.height == 0,
           "no blind leap off an isolated bank");
    const char *names[Mobs::KIND_COUNT] = {"sheep", "pig",        "cow",         "chicken",
                                           "bee",   "red parrot", "blue parrot", "green parrot",
                                           "panda", "goat",       "frog",        "strider"};
    for (int kind = 0; kind < Mobs::KIND_COUNT; ++kind)
    {
        bool painted = true, legs = true;
        int legCount[5] = {};
        for (const Mobs::Box &b : Mobs::model(kind))
        {
            const Mobs::Picture p = Mobs::builtin(b.skin);
            // the row of tops and bottoms, then the row of sides
            painted = painted && opaque(p, b.u + b.d, b.v, 2 * b.w, b.d) &&
                      opaque(p, b.u, b.v + b.d, 2 * (b.d + b.w), b.h);
            legs = legs && b.x0 < b.x1 && b.y0 < b.y1 && b.z0 < b.z1 && b.leg >= 0 && b.leg <= 4;
            ++legCount[b.leg];
            // a box standing up is as big as its picture says (the wool is a little bigger)
            if (!b.lying && b.skin != Mobs::SHEEP_WOOL)
                legs = legs && b.x1 - b.x0 == static_cast<float>(b.w) &&
                       b.y1 - b.y0 == static_cast<float>(b.h) &&
                       b.z1 - b.z0 == static_cast<float>(b.d);
        }
        char what[96];
        std::snprintf(what, sizeof what, "every face of the %s is on painted texels", names[kind]);
        expect(painted, what);
        std::snprintf(what, sizeof what, "the %s's boxes are the size of their pictures",
                      names[kind]);
        expect(legs, what);
        std::snprintf(what, sizeof what, "the %s has animated limbs", names[kind]);
        expect(legCount[1] >= 1 && legCount[2] >= 1 &&
                   (kind >= Mobs::CHICKEN || (legCount[3] >= 1 && legCount[4] >= 1)),
               what);
    }
    for (int skin = 0; skin < Mobs::SKIN_COUNT; ++skin)
    {
        const Mobs::Picture p = Mobs::builtin(skin);
        expect(Mobs::validator(skin)(p.width, p.height) &&
                   p.rgba.size() == static_cast<size_t>(p.width * p.height * 4),
               "built-in dimensions match the skin");
    }
    for (int skin : {Mobs::CHICKEN_SKIN, Mobs::RED_SKIN, Mobs::BLUE_SKIN, Mobs::GREEN_SKIN})
    {
        const auto p = Mobs::builtin(skin);
        expect(p.rgba[3] == 0 && p.rgba.back() == 0, "unused skin corners stay transparent");
    }
    for (int skin : {Mobs::RED_SKIN, Mobs::BLUE_SKIN, Mobs::GREEN_SKIN})
    {
        const auto p = Mobs::builtin(skin);
        expect(opaque(p, 11, 8, 4, 2) && !opaque(p, 10, 1, 1, 1) && !opaque(p, 28, 2, 1, 1),
               "Java parrot beak and two-pixel tail avoid transparent corners");
    }
    const auto chicken = Mobs::model(Mobs::CHICKEN);
    expect(chicken.front().d == 3 && chicken.front().h == 6,
           "chicken head stops before the body UV row");
    expect(Mobs::fits(64, 32) && Mobs::fits(128, 64) && Mobs::fits(128, 128),
           "pictures of the game's sizes fit");
    expect(!Mobs::fits(16, 16) && !Mobs::fits(64, 48) && !Mobs::fits(96, 48), "other sizes do not");

    expect(Mobs::fitsParrot(32, 32) && Mobs::fitsParrot(128, 128) && !Mobs::fitsParrot(64, 32),
           "parrots require a square atlas");
    expect(Mobs::validator(Mobs::FROG_SKIN)(96, 96) && !Mobs::validator(Mobs::FROG_SKIN)(64, 64) &&
               Mobs::validator(Mobs::STRIDER_SKIN)(128, 256) &&
               !Mobs::validator(Mobs::STRIDER_SKIN)(64, 64) &&
               !Mobs::validator(Mobs::GOAT_SKIN)(64, 32) &&
               !Mobs::validator(Mobs::PANDA_SKIN)(32, 32),
           "biome skin aspect ratios and HD multiples");
    const auto frog = Mobs::square(Mobs::builtin(Mobs::FROG_SKIN), Mobs::FROG_SKIN);
    const auto strider = Mobs::square(Mobs::builtin(Mobs::STRIDER_SKIN), Mobs::STRIDER_SKIN);
    const auto nativeFrog = Mobs::builtin(Mobs::FROG_SKIN);
    bool exact = frog.width == 64 && frog.height == 64;
    for (int y = 0; y < 64 && exact; ++y)
        for (int x = 0; x < 64 && exact; ++x)
            for (int k = 0; k < 4; ++k)
            {
                const int value = x < 48 && y < 48 ? nativeFrog.rgba[(y * 48 + x) * 4 + k] : 0;
                if (frog.rgba[(y * 64 + x) * 4 + k] != value)
                    exact = false;
            }
    expect(exact, "frog texels are copied 1:1 with transparent right and bottom borders");
    const auto goat = Mobs::model(Mobs::GOAT);
    expect(goat[0].u == 0 && goat[0].v == 28 && goat[1].u == 1 && goat[1].v == 1 &&
               goat[0].u + 2 * (goat[0].d + goat[0].w) <= goat[2].u + goat[2].d,
           "goat coat ends before the head UV");
    expect(strider.width == 128 && strider.height == 128 && opaque(strider, 0, 65, 16, 4) &&
               !opaque(strider, 64, 65, 1, 1),
           "portrait strider keeps both legs and transparent padding");
    // square(): rows of nothing under a picture half as tall as wide, none for a square one
    {
        const Mobs::Picture p = Mobs::builtin(Mobs::SHEEP_WOOL);
        const Mobs::Picture laid = Mobs::square(p, Mobs::SHEEP_WOOL);
        bool same = laid.width == 64 && laid.height == 64 && laid.rgba.size() == 64u * 64u * 4u;
        for (size_t i = 0; same && i < p.rgba.size(); ++i)
            same = laid.rgba[i] == p.rgba[i];
        bool clear = true;
        for (size_t i = p.rgba.size(); same && i < laid.rgba.size(); ++i)
            clear = clear && laid.rgba[i] == 0;
        expect(same && clear, "a 64 x 32 picture is laid on 64 x 64, see-through underneath");
        Mobs::Picture big;
        big.width = big.height = 128;
        big.rgba.assign(128u * 128u * 4u, 7);
        const Mobs::Picture kept = Mobs::square(big, Mobs::COW_SKIN);
        expect(kept.width == 128 && kept.height == 128 && kept.rgba == big.rgba,
               "a square picture stays as it is");
    }

    // quads(): every box's six faces, where the matrix puts them
    for (int kind = 0; kind < Mobs::KIND_COUNT; ++kind)
    {
        const float wool[3] = {0.5f, 0.25f, 1.0f};
        float where[16];
        translation(100.0f, 5.0f, -40.0f, where);
        if (kind == Mobs::FROG)
        {
            BlockMesh::Batches green, orange;
            Mobs::quads(kind, 0.f, wool, where, 0, green);
            Mobs::quads(kind, 0.f, wool, where, 0, orange, 0.f, true);
            expect(!green[Mobs::FROG_SKIN].empty() && green[Mobs::TEMPERATE_FROG_SKIN].empty() &&
                       orange[Mobs::FROG_SKIN].empty() &&
                       orange[Mobs::TEMPERATE_FROG_SKIN].size() == green[Mobs::FROG_SKIN].size(),
                   "both frog skins cover the full model in separate texture batches");
        }
        BlockMesh::Batches still, walking;
        char what[96];
        const int first = 7;
        Mobs::quads(kind, 0.0f, wool, where, first, still);
        Mobs::quads(kind, 1.0f, wool, where, first, walking);
        size_t vertices = 0, moved = 0;
        bool placed = true, unit = true, upper = true, batches = true, sky = true;
        // which vertices are a leg's: quads() goes box by box, 24 vertices
        // each into its skin's batch
        std::vector<std::vector<bool>> leg(still.size());
        for (const Mobs::Box &box : Mobs::model(kind))
        {
            const size_t b = static_cast<size_t>(first + box.skin);
            if (b < leg.size())
                leg[b].insert(leg[b].end(), 24, box.leg != 0);
        }
        bool sameShape = walking.size() == still.size();
        for (size_t b = 0; sameShape && b < still.size(); ++b)
            sameShape = walking[b].size() == still[b].size() && leg[b].size() == still[b].size();
        std::snprintf(what, sizeof what, "the %s walking has the same quads as standing",
                      names[kind]);
        expect(sameShape, what);
        if (!sameShape)
            continue;
        size_t strayed = 0; // vertices not on a leg that moved
        for (size_t b = 0; b < still.size(); ++b)
        {
            batches =
                batches && (still[b].empty() || (static_cast<int>(b) >= first &&
                                                 static_cast<int>(b) < first + Mobs::SKIN_COUNT));
            vertices += still[b].size();
            for (size_t i = 0; i < still[b].size(); ++i)
            {
                const BlockMesh::Vertex &v = still[b][i];
                placed = placed &&
                         std::fabs(v.pos[0] - 100.0f) <
                             (kind == Mobs::BEE || kind >= Mobs::PANDA ? 12.0f : 8.0f) &&
                         v.pos[1] >= 5.0f - 1e-3f &&
                         std::fabs(v.pos[2] + 40.0f) < (kind >= Mobs::PANDA ? 25.0f : 16.0f);
                const float length =
                    std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] +
                              v.normal[2] * v.normal[2]);
                unit = unit && std::fabs(length - 1.0f) < 1e-4f;
                upper = upper && v.uv[0] >= 0.0f && v.uv[0] <= 1.0f && v.uv[1] >= 0.0f &&
                        v.uv[1] <= (kind >= Mobs::RED_PARROT ? 1.0f : 0.5f);
                sky = sky && v.extra[0] == 0.0f && v.extra[1] == 0.0f && v.extra[3] == 1.0f;
                const BlockMesh::Vertex &w = walking[b][i];
                if (std::fabs(w.pos[1] - v.pos[1]) + std::fabs(w.pos[2] - v.pos[2]) > 1e-3f)
                {
                    ++moved;
                    if (!leg[b][i])
                        ++strayed;
                }
            }
        }
        std::snprintf(what, sizeof what, "the %s's quads: 6 faces of 4 corners for each box",
                      names[kind]);
        expect(vertices == Mobs::model(kind).size() * 24, what);
        std::snprintf(what, sizeof what, "the %s's quads go into its skins' batches", names[kind]);
        expect(batches, what);
        std::snprintf(what, sizeof what, "the %s stands where the matrix puts it", names[kind]);
        expect(placed, what);
        std::snprintf(what, sizeof what,
                      "the %s's normals are 1 long, its texture in the skin, "
                      "lit by the whole sky",
                      names[kind]);
        expect(unit && upper && sky, what);
        std::snprintf(what, sizeof what, "the %s's limbs swing and nothing else moves",
                      names[kind]);
        expect(moved > 0 && strayed == 0, what);
    }
    {
        const float white[3] = {1.0f, 1.0f, 1.0f}, dyed[3] = {0.2f, 0.3f, 0.4f};
        float where[16];
        identity(where);
        BlockMesh::Batches sheep;
        Mobs::quads(Mobs::SHEEP, 0.0f, dyed, where, 0, sheep);
        bool woolDyed = !sheep[Mobs::SHEEP_WOOL].empty();
        for (const BlockMesh::Vertex &v : sheep[Mobs::SHEEP_WOOL])
            woolDyed = woolDyed && v.color[0] == dyed[0] && v.color[2] == dyed[2];
        bool skinWhite = !sheep[Mobs::SHEEP_SKIN].empty();
        for (const BlockMesh::Vertex &v : sheep[Mobs::SHEEP_SKIN])
            skinWhite = skinWhite && v.color[0] == white[0] && v.color[2] == white[2];
        expect(woolDyed && skinWhite, "only the sheep's wool takes its colour");
    }

    std::printf("%s\n", failures == 0 ? "MobsCheck passed" : "MobsCheck FAILED");
    return failures == 0 ? 0 : 1;
}
