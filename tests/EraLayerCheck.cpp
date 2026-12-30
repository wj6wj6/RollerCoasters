// The three times of the expedition's map (EraLayer): how a region looks in
// each, how it goes from one to the next, the dark of the opening ride's tunnel
// in which the old days end, and the five old crossings.
#include "EraLayer.h"
#include "Expect.h"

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
    era.begin(RegionEra::Reclaimed);
    expect(allLook(era, 0.0f, 0.0f, 0.0f, true) && !era.intactOldBridges(),
           "taken back: dark, cold, still, overgrown, the bridges broken");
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
} // namespace

int main()
{
    checkEras();
    checkTunnel();
    checkCrossings();
    checkKept();
    std::printf(failures == 0 ? "EraLayerCheck passed\n" : "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
