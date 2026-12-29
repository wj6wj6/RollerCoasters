// The three times of the expedition's map (EraLayer): how a region looks in
// each, how it goes from one to the next, the dark of the opening ride's tunnel
// in which the old days end, and the five old crossings; and the two maps the
// land has (Realm::WorldEra), measured in blocks where they differ the most, at
// the grand stations.
#include "EraLayer.h"
#include "Expect.h"
#include "RealmLand.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
bool looks(const EraLayer &era, int region, float glow, float smoke, float turns, bool grown)
{
    const EraLayer::Look &look = era.look();
    return look.windowGlow[region] == glow && look.smokeIntensity[region] == smoke &&
           look.mechanismSpeed[region] == turns && look.foliageOverlay[region] == grown;
}

bool allLook(const EraLayer &era, float glow, float smoke, float turns, bool grown)
{
    for (int i = 0; i < EraLayer::kRegions; ++i)
        if (!looks(era, i, glow, smoke, turns, grown))
            return false;
    return true;
}

void checkEras()
{
    EraLayer era;
    expect(allLook(era, 1.0f, 1.0f, 1.0f, false) && era.intactOldBridges() && !era.changing(),
           "it begins in the old days: lit, smoking, turning, nothing grown over");
    expect(era.worldEra() == Realm::WorldEra::Past && era.look().world == Realm::WorldEra::Past,
           "on the map full of people");
    era.begin(RegionEra::Reclaimed);
    expect(allLook(era, 0.0f, 0.0f, 0.0f, true) && !era.intactOldBridges(),
           "taken back: dark, cold, still, overgrown, the bridges broken");
    expect(era.worldEra() == Realm::WorldEra::Ruined && era.look().world == Realm::WorldEra::Ruined,
           "on the map they left");
    expect(era.revive(Realm::GLIMMER) && !era.revive(Realm::GLIMMER), "a town wakes once");
    expect(looks(era, Realm::GLIMMER, 0.0f, 0.0f, 0.0f, true), "from how it was");

    // the windows first, then the smoke, then the mills; and always more
    float glowAt = -1.0f, smokeAt = -1.0f, turnsAt = -1.0f;
    float glow = 0.0f, smoke = 0.0f, turns = 0.0f, grown = 1.0f, jump = 0.0f;
    bool climbs = true, others = true;
    for (float t = 0.0f; t < EraLayer::kRevives + 0.5f; t += 0.05f)
    {
        era.advance(0.05f);
        const EraLayer::Look &look = era.look();
        const int i = Realm::GLIMMER;
        climbs = climbs && look.windowGlow[i] >= glow && look.smokeIntensity[i] >= smoke &&
                 look.mechanismSpeed[i] >= turns && look.foliageAmount[i] <= grown;
        jump = std::fmax(jump, look.windowGlow[i] - glow);
        jump = std::fmax(jump, look.mechanismSpeed[i] - turns);
        glow = look.windowGlow[i];
        smoke = look.smokeIntensity[i];
        turns = look.mechanismSpeed[i];
        grown = look.foliageAmount[i];
        glowAt = glowAt < 0.0f && glow > 0.5f ? t : glowAt;
        smokeAt = smokeAt < 0.0f && smoke > 0.5f ? t : smokeAt;
        turnsAt = turnsAt < 0.0f && turns > 0.5f ? t : turnsAt;
        others = others && look.windowGlow[Realm::TEA] == 0.0f;
    }
    expect(climbs && jump < 0.05f, "smoothly, and never back");
    expect(glowAt > 0.0f && glowAt < smokeAt && smokeAt < turnsAt,
           "windows, then smoke, then the mills");
    expect(looks(era, Realm::GLIMMER, 1.0f, 1.0f, 1.0f, true) && !era.changing(),
           "awake in the end; some of what grew stays");
    expect(era.look().foliageAmount[Realm::GLIMMER] == EraLayer::kKept, "... but less of it");
    expect(others && era.revived() == 1, "and no other region changes with it");
    expect(era.worldEra() == Realm::WorldEra::Ruined, "it wakes among its ruins");

    // the same whatever the frames were like
    EraLayer one, many;
    one.begin(RegionEra::Reclaimed);
    many.begin(RegionEra::Reclaimed);
    one.revive(Realm::TEA);
    many.revive(Realm::TEA);
    one.advance(3.0f);
    for (int i = 0; i < 300; ++i)
        many.advance(0.01f);
    expect(std::fabs(one.look().windowGlow[Realm::TEA] - many.look().windowGlow[Realm::TEA]) <
               1.0e-3f,
           "one long frame is as good as many short ones");
    // turned round half way: on from there
    const float half = one.look().windowGlow[Realm::TEA];
    one.set(Realm::TEA, RegionEra::Reclaimed, 4.0f);
    expect(half > 0.1f && one.look().windowGlow[Realm::TEA] == half, "no jump half way either");
    one.advance(4.0f);
    expect(looks(one, Realm::TEA, 0.0f, 0.0f, 0.0f, true), "asleep again");
    one.set(-1, RegionEra::Past, 0.0f);
    one.set(EraLayer::kRegions, RegionEra::Past, 0.0f);
    expect(!one.revive(99), "there is no other region");
}

void checkTunnel()
{
    using Tunnel = EraLayer::Tunnel;
    EraLayer era;
    expect(era.beginTunnelTransition() && !era.beginTunnelTransition(), "into the tunnel, once");
    float shade = 0.0f, darkFor = 0.0f, whole = 0.0f;
    int flips = 0, parts = 0;
    bool unseen = true, rises = true;
    Tunnel last = Tunnel::Open;
    for (; whole < 20.0f && era.tunnel() != Tunnel::Open; whole += 0.02f)
    {
        const bool before = era.intactOldBridges();
        if (era.tunnel() != last)
        {
            last = era.tunnel();
            ++parts;
        }
        era.advance(0.02f);
        const float now = era.look().shade;
        rises = rises && (last != Tunnel::Darkening || now >= shade);
        shade = now;
        darkFor += now >= 1.0f ? 0.02f : 0.0f;
        if (before != era.intactOldBridges())
        {
            unseen = unseen && now >= 1.0f && allLook(era, 0.0f, 0.0f, 0.0f, true);
            expect(era.takeFlip() && !era.takeFlip(), "it says so, once");
            ++flips;
        }
    }
    expect(flips == 1 && unseen, "all of it changes at once, where it is black");
    expect(parts == 3 && rises && shade == 0.0f, "darker, dark, and lighter");
    expect(whole > 3.0f && whole < 5.0f && darkFor > 1.9f, "in three to five seconds");
    expect(allLook(era, 0.0f, 0.0f, 0.0f, true) && !era.intactOldBridges(), "years later");
    expect(!era.beginTunnelTransition(), "there is no past left for another");

    EraLayer longer;
    longer.beginTunnelTransition(9.0f);
    longer.advance(EraLayer::kDarkens + 8.0f);
    expect(longer.tunnel() == Tunnel::Dark, "a longer tunnel is dark for longer");
    EraLayer jumped;
    jumped.beginTunnelTransition();
    jumped.advance(100.0f);
    expect(jumped.tunnel() == Tunnel::Open && jumped.takeFlip() && jumped.look().shade == 0.0f,
           "a frame longer than the tunnel does not skip the change");
    EraLayer skipped;
    skipped.beginTunnelTransition();
    skipped.advance(0.5f);
    skipped.skipTunnel();
    expect(skipped.takeFlip() && skipped.look().shade == 0.0f &&
               allLook(skipped, 0.0f, 0.0f, 0.0f, true),
           "nor does skipping the ride");
}

void checkCrossings()
{
    EraLayer era;
    bool whole = true, broken = true, mended = true;
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
        whole = whole && !era.broken(i);
    expect(whole, "in the old days all five stand");
    era.begin(RegionEra::Reclaimed);
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
    {
        broken = broken && era.broken(i);
        era.setRepaired(i, true);
        mended = mended && !era.broken(i) && era.repaired(i);
        for (int k = i + 1; k < RealmRails::CROSSINGS; ++k)
            mended = mended && era.broken(k);
    }
    expect(broken && mended && !era.intactOldBridges(), "broken, and each mended by itself");
    era.setRepaired(RealmRails::FALLS_ARCH, false);
    expect(era.broken(RealmRails::FALLS_ARCH) && !era.broken(RealmRails::BROOK_BRIDGE),
           "and broken again when its rails are taken away");
    expect(!era.broken(-1) && !era.broken(RealmRails::CROSSINGS), "there is no sixth");
}

void checkKept()
{
    EraLayer era, again;
    era.begin(RegionEra::Reclaimed);
    era.revive(Realm::HARBOUR);
    era.revive(Realm::PEAK, 0.0f);
    era.setRepaired(RealmRails::HARBOUR_BRIDGE, true);
    era.advance(1.0f);
    expect(again.load(era.save()), "kept");
    expect(looks(again, Realm::HARBOUR, 1.0f, 1.0f, 1.0f, true) &&
               looks(again, Realm::PEAK, 1.0f, 1.0f, 1.0f, true) &&
               looks(again, Realm::TEA, 0.0f, 0.0f, 0.0f, true) && !again.changing(),
           "what was waking is awake");
    expect(again.repaired(RealmRails::HARBOUR_BRIDGE) && again.broken(RealmRails::STRAIT_BRIDGE) &&
               again.save() == era.save(),
           "and the crossings are as they were");
    const std::string before = again.save();
    for (const char *nonsense : {"", "era", "era 1 0 0 1 1 1", "era 1 0 0 1 1 1 1 1 1 7",
                                 "era 0 0 0 1 1 1 1 1 1 1", "travelers 3", "era x"})
        expect(!again.load(nonsense) && again.save() == before, "nonsense changes nothing");
}

//************************************************************************
//
// * The two maps, in blocks
//========================================================================
// What stands and grows about a station, as far as its walls.
struct Survey
{
    int roof = 0;             // glass and iron high over the platforms
    int paved = 0, clean = 0; // columns of the platforms; those with nothing on them
    int leaves = 0, vines = 0, moss = 0, rust = 0;
    int rails = 0;     // blocks of the sidings' rails
    float wide = 0.0f; // from the far edge of its platforms to the other
    bool free = true;  // is the train's room?
};

Survey survey(const Realm::Land3D &land, int number)
{
    using namespace Land;
    const RealmRails::Station &station = RealmRails::stations()[static_cast<size_t>(number)];
    const RealmRails::Point middle = RealmRails::placeBeside(number, 0.0f, 0.0f);
    const int top = blockOf(Realm::platformOver(middle.y) - 0.5f * kBlock);
    Survey out;
    float left = 0.0f, right = 0.0f;
    const int reach = blockOf(75.0f);
    for (int bx = blockOf(middle.x) - reach; bx <= blockOf(middle.x) + reach; ++bx)
        for (int bz = blockOf(middle.z) - reach; bz <= blockOf(middle.z) + reach; ++bz)
        {
            RealmRails::Beside at;
            if (!RealmRails::besideStation(number, centerOf(bx), centerOf(bz), at) ||
                std::fabs(at.along) > 40.0f ||
                std::fabs(at.side) > RealmRails::halfWidth(station, at.side))
                continue;
            const int cx = Realm::Land3D::chunkOf(centerOf(bx)),
                      cz = Realm::Land3D::chunkOf(centerOf(bz));
            const auto chunk = land.chunk(cx, cz);
            const int x = bx - cx * Realm::kChunkBlocks, z = bz - cz * Realm::kChunkBlocks;
            const auto plantAt = [&](int j) {
                return j < chunk->low || j >= chunk->low + chunk->tall
                           ? static_cast<int>(NO_PLANT)
                           : static_cast<int>(chunk->plant[chunk->cell(x, j, z)]);
            };
            const float m = std::fabs(at.side);
            for (int j = top - 1; j < top + 24; ++j)
            {
                const int b = chunk->get(x, j, z);
                out.leaves += isLeafBlock(b);
                out.vines += plantAt(j) == VINES;
                out.moss += b == MOSSY || b == MOSSY_BRICKS || b == GRASS;
                out.rust += b == CLAY_BROWN || b == CLAY_ORANGE;
                out.roof += j > top + 8 && (b == WINDOW || b == IRON_BLOCK);
            }
            out.rails += m > 14.8f && chunk->get(x, top - 1, z) == IRON_BLOCK;
            if (m < 2.5f)
                for (float y = at.y; y < at.y + 7.0f; y += kBlock)
                    out.free = out.free && chunk->get(x, blockOf(y), z) == AIR;
            // (its platforms: a floor at that height with nothing over it but
            // what stands there)
            const int floor = chunk->get(x, top, z);
            if (m > 6.5f && m < 14.0f && std::fabs(at.along) < 30.0f)
            {
                ++out.paved;
                out.clean += (floor == STONE_BRICKS || floor == CLAY_WHITE || floor == CLAY_GREY ||
                              floor == PLANKS) &&
                             (chunk->get(x, top + 1, z) == AIR && plantAt(top + 1) == NO_PLANT);
            }
            if (floor != AIR && m > 6.1f)
                (at.side < 0.0f ? left : right) =
                    std::max(at.side < 0.0f ? left : right, m + 0.5f * kBlock);
        }
    out.wide = left + right;
    return out;
}

void checkMaps()
{
    using Realm::Land3D;
    using Realm::WorldEra;
    Land3D land;
    const std::atomic<bool> go{false};
    expect(land.prepare(go) && land.worldEra() == WorldEra::Past, "the land begins in the Past");
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    std::vector<Survey> past, ruined;
    std::vector<float> ground;
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
    {
        past.push_back(survey(land, i));
        const RealmRails::Point p = RealmRails::placeBeside(i, 0.0f, 9.0f);
        ground.push_back(land.ground(p.x, p.z));
    }
    bool found = true;
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
    {
        const RealmRails::Station &s = all[static_cast<size_t>(i)];
        const RealmRails::Point p = RealmRails::at(RealmRails::lines()[static_cast<size_t>(s.line)],
                                                   s.point),
                                q = RealmRails::placeBeside(i, 0.0f, 0.0f);
        found = found && std::hypot(p.x - q.x, p.y - q.y, p.z - q.z) < 3.0f;
    }
    expect(found, "every station is found by its line");
    const RealmRails::Point home = RealmRails::placeBeside(0, 0.0f, 0.0f);
    const int hx = Land3D::chunkOf(home.x), hz = Land3D::chunkOf(home.z);
    const auto there = land.chunk(hx, hz), corner = land.chunk(-39, -39);

    std::vector<int> changed, again;
    land.setWorldEra(WorldEra::Ruined, changed);
    expect(land.worldEra() == WorldEra::Ruined && land.bridgeBreaks() == Land3D::kWeathered,
           "the other map: with every bridge broken");
    expect(std::is_sorted(changed.begin(), changed.end()) &&
               std::binary_search(changed.begin(), changed.end(), Land3D::number(hx, hz)) &&
               changed.size() < 3200,
           "the chunks where people were are made again, and not half of the map");
    expect(!land.held(hx, hz) && land.held(-39, -39) == corner, "the others are kept as they are");
    land.setWorldEra(WorldEra::Ruined, again);
    expect(again.empty(), "said twice it changes nothing");
    bool level = true;
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
    {
        ruined.push_back(survey(land, i));
        const RealmRails::Point p = RealmRails::placeBeside(i, 0.0f, 9.0f);
        if (all[static_cast<size_t>(i)].region == Realm::SUNKEN)
            continue; // (under its glass)
        level = level && std::fabs(land.ground(p.x, p.z) - ground[static_cast<size_t>(i)]) < 0.1f &&
                std::fabs(land.ground(p.x, p.z) -
                          Realm::platformOver(RealmRails::placeBeside(i, 0.0f, 0.0f).y)) < 0.1f;
    }
    expect(level, "one waits on the platforms at the same height in both, under the roof");

    float narrowest = 1.0e9f, stop = 0.0f;
    bool vaults = true, clean = true, wild = true, tracks = true, free = true;
    int grand = 0;
    for (size_t i = 0; i < all.size(); ++i)
    {
        const Survey &a = past[i], &b = ruined[i];
        std::printf("%-22s %d tracks, %.0f wide; roof %d, then %d; platforms %d%% clean, then "
                    "%d%%; leaves %d/%d, vines %d/%d, moss %d/%d, rust %d/%d\n",
                    all[i].name, all[i].tracks, a.wide, a.roof, b.roof,
                    100 * a.clean / std::max(1, a.paved), 100 * b.clean / std::max(1, b.paved),
                    a.leaves, b.leaves, a.vines, b.vines, a.moss, b.moss, a.rust, b.rust);
        free = free && a.free && b.free;
        if (all[i].tracks < 2)
        {
            stop = std::max(stop, a.wide);
            continue;
        }
        ++grand;
        narrowest = std::min(narrowest, a.wide);
        vaults = vaults && a.roof > 700 && b.roof * 3 < a.roof;
        clean = clean && a.clean * 10 > a.paved * 7 && a.vines == 0 && a.leaves == 0;
        wild = wild && b.clean * 10 < a.clean * 7 && b.leaves > 100 && b.vines > 60 &&
               b.moss > 4 * a.moss && b.rust > a.rust;
        // (at least two rails for each siding along the platforms)
        tracks = tracks && a.rails > 45 * (all[i].tracks - 1);
    }
    expect(grand == 7, "seven grand stations");
    for (const char *name :
         {"Glimmer Central", "Tide Harbour", "Misty Springs", "Tea Terraces", "Canyon Head"})
        expect(std::any_of(all.begin(), all.end(),
                           [name](const RealmRails::Station &s) {
                               return std::string(s.name) == name && s.tracks >= 4;
                           }),
               "the greatest have four tracks or five");
    expect(vaults, "whole vaults of glass and iron in the Past, broken ribs in the Ruined world");
    expect(clean, "clean platforms in the Past");
    expect(wild, "trees, vines, moss and rust on them in the Ruined world");
    expect(tracks, "sidings beside the main line");
    expect(narrowest > 2.0f * stop, "each more than twice as wide as a stop with one track");
    expect(free, "and the train's room is free in both");

    land.setWorldEra(WorldEra::Past, changed);
    const auto back = land.chunk(hx, hz);
    expect(land.worldEra() == WorldEra::Past && land.bridgeBreaks() == 0 && back != there &&
               back->block == there->block && back->plant == there->plant,
           "and back again it is as it was, to the block");
}
} // namespace

int main()
{
    checkEras();
    checkTunnel();
    checkCrossings();
    checkKept();
    checkMaps();
    std::printf(failures == 0 ? "EraLayerCheck passed\n" : "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
