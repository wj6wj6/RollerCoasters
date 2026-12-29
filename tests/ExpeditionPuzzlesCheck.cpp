// What the expedition gathers and what stands in its way (ExpeditionPuzzles):
// the five travelers in any order and what each brings, the sandbox, the tide
// gates against the wave equation the picture has, the pocket watch and what
// shows at which hour, the tickets, the scrapbook, and all of it as text.
#include "Expect.h"
#include "ExpeditionPuzzles.h"
#include "RealmRails.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <string>

using namespace Expedition;

namespace
{
bool same(const Abilities &a, const Abilities &b)
{
    return a.span == b.span && a.anchors == b.anchors && a.droneRadius == b.droneRadius &&
           a.cruise == b.cruise && a.thrust == b.thrust && a.climbs == b.climbs &&
           a.glideSpeed == b.glideSpeed && a.glideFall == b.glideFall && a.underSea == b.underSea &&
           a.throughRock == b.throughRock && a.cloudRail == b.cloudRail && a.thermals == b.thermals;
}

void checkTravelers()
{
    const Album none;
    const Abilities first = abilities(Blueprints(), none);
    expect(first.span == 100.0f && first.thrust == 1.0f && !first.underSea && !first.throughRock &&
               !first.cloudRail && !first.thermals && Blueprints().cars() == 1,
           "alone with the furnace: 100 units, on land and over water");
    constexpr float kSpans[TRAVELERS] = {125.0f, 135.0f, 160.0f, 220.0f, 260.0f};
    bool spans = true;
    std::set<int> regions;
    for (int i = 0; i < TRAVELERS; ++i)
    {
        Blueprints only;
        only.reunite(i);
        spans = spans && abilities(only, none).span == kSpans[i] && blueprint(i).level == i + 1 &&
                only.cars() == 2;
        regions.insert(blueprint(i).region);
    }
    expect(spans && regions.size() == TRAVELERS, "each brings a longer span, from another region");
    {
        Blueprints grower, keeper, carpenter, mechanic, tea;
        grower.reunite(FLOWER_GROWER);
        keeper.reunite(LIGHTHOUSE_KEEPER);
        carpenter.reunite(MOUNTAIN_CARPENTER);
        mechanic.reunite(DEPOT_MECHANIC);
        tea.reunite(TEA_TRAVELER);
        const Abilities hub = abilities(grower, none);
        expect(hub.anchors > first.anchors && hub.droneRadius > first.droneRadius &&
                   hub.cruise > first.cruise && !hub.underSea,
               "Lv.1: more anchors, a wider reach for the drone, a faster cruise");
        expect(abilities(keeper, none).underSea && !abilities(keeper, none).throughRock,
               "Lv.2: under the sea");
        const Abilities furnace = abilities(carpenter, none);
        expect(std::fabs(furnace.thrust - 1.4f) < 1.0e-6f && furnace.climbs > first.climbs &&
                   furnace.cruise == first.cruise,
               "Lv.3: two fifths more thrust, and steeper");
        expect(abilities(mechanic, none).throughRock && !abilities(mechanic, none).cloudRail,
               "Lv.4: through the rock");
        expect(abilities(tea, none).cloudRail && abilities(tea, none).thermals &&
                   !abilities(tea, none).underSea,
               "Lv.5: over the clouds, and nothing of the others'");
    }
    // whichever comes first
    int order[TRAVELERS] = {0, 1, 2, 3, 4}, orders = 0;
    Blueprints whole;
    for (int i : order)
        whole.reunite(i);
    const Abilities all = abilities(whole, none);
    bool alike = true, grows = true;
    do
    {
        Blueprints blueprints;
        float span = first.span;
        for (int i = 0; i < TRAVELERS; ++i)
        {
            grows = grows && blueprints.reunite(order[i]) && !blueprints.reunite(order[i]) &&
                    blueprints.cars() == i + 2;
            const float now = abilities(blueprints, none).span;
            grows = grows && now >= span;
            span = now;
        }
        alike = alike && same(abilities(blueprints, none), all);
        ++orders;
    } while (std::next_permutation(std::begin(order), std::end(order)));
    expect(orders == 120 && alike, "all 120 orders end the same");
    expect(grows && whole.cars() == 6, "one more car each time, never a shorter span: 1 to 6");
    expect(!whole.reunite(-1) && !whole.reunite(TRAVELERS), "there are only five");

    Blueprints sandbox;
    sandbox.setSandbox(true);
    const Abilities free = abilities(sandbox, none);
    expect(free.span == 260.0f && free.anchors >= Abilities::kUnlimited && free.underSea &&
               free.throughRock && free.cloudRail && free.thermals && free.thrust > 1.3f,
           "the sandbox has everything, and anchors without end");
    expect(sandbox.reunited() == 0 && sandbox.cars() == 1, "but nobody is aboard for it");
    sandbox.setSandbox(false);
    expect(same(abilities(sandbox, none), first), "and it can be put away again");
}

void checkTickets()
{
    const std::vector<Ticket> &all = tickets();
    std::set<std::pair<int, std::string>> names;
    int inRegion[Realm::REGIONS] = {}, kinds[3] = {};
    bool onMap = true;
    for (const Ticket &ticket : all)
    {
        names.insert({ticket.kind, ticket.place});
        ++inRegion[ticket.region];
        ++kinds[ticket.kind];
        onMap = onMap && std::fabs(ticket.x) < Realm::kHalf && std::fabs(ticket.z) < Realm::kHalf;
    }
    std::printf("%d tickets: %d old, %d stamps, %d parts\n", static_cast<int>(all.size()), kinds[0],
                kinds[1], kinds[2]);
    expect(all.size() >= 40 && all.size() <= 60 && names.size() == all.size() && onMap,
           "forty to sixty of them, each with a name of its own");
    expect(*std::min_element(std::begin(inRegion), std::end(inRegion)) >= 3, "in every region");

    Album album;
    const Abilities before = abilities(Blueprints(), album);
    const int near = album.nearest(all[7].x + 2.0f, all[7].z);
    expect(near == 7 && album.collect(near) && !album.collect(near), "picked up once");
    expect(album.nearest(all[7].x, all[7].z) != 7 && album.countIn(all[7].region) == 1, "and gone");
    expect(!album.collect(-1) && !album.collect(1000), "there are no others");
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
        album.collect(i);
    const Abilities after = abilities(Blueprints(), album);
    std::printf("all of them: span %.0f, %d anchors, drone %.0f, cruise %.0f, glide %.2f / %.2f\n",
                after.span, after.anchors, after.droneRadius, after.cruise, after.glideSpeed,
                after.glideFall);
    expect(album.count() == static_cast<int>(all.size()), "every one");
    expect(after.span > before.span && after.span < 125.0f && after.anchors > before.anchors &&
               after.droneRadius > before.droneRadius && after.cruise > before.cruise &&
               after.glideSpeed > before.glideSpeed && after.glideFall < before.glideFall,
           "a little of everything, and less than a traveler brings");
    Blueprints everyone;
    everyone.reunite(FLOWER_GROWER);
    const Abilities most = abilities(everyone, album);
    expect(most.droneRadius <= 280.0f && most.droneRadius > 270.0f && most.cruise <= 115.0f,
           "and no more than there may be");
}

// A gate's float in the same water as the picture's (WaveGrid).
struct Basin
{
    WaterWaves::WaveGrid grid{256};
    TideGate gate{0.0f, 0.0f};
    Basin()
    {
        int x = 0, z = 0;
        grid.follow(0.0f, 0.0f, x, z);
    }
    void run(float seconds)
    {
        for (float t = 0.0f; t < seconds; t += WaterWaves::kStepSeconds)
        {
            grid.step();
            gate.feel(grid.height(128, 128), WaterWaves::kStepSeconds);
        }
    }
};

void checkGates()
{
    {
        // the rings TideGate works out by itself, and those of the equation
        for (const float off : {8.0f, 20.0f, 35.0f})
        {
            Basin basin;
            TideGate gate(0.0f, 0.0f);
            basin.grid.addDrop(WaterWaves::stone(off, 0.0f));
            gate.splash(WaterWaves::stone(off, 0.0f));
            float deep[2] = {}, when[2] = {};
            for (float t = 0.0f; t < 7.0f; t += WaterWaves::kStepSeconds)
            {
                basin.grid.step();
                gate.advance(WaterWaves::kStepSeconds);
                const float now[2] = {basin.grid.height(128, 128), gate.height()};
                for (int i = 0; i < 2; ++i)
                    if (now[i] < deep[i])
                    {
                        deep[i] = now[i];
                        when[i] = t;
                    }
            }
            std::printf(
                "a stone %.0f away: the water sinks %.2f after %.1f s, the float %.2f after "
                "%.1f s\n",
                off, -deep[0], when[0], -deep[1], when[1]);
            expect(std::fabs(when[0] - when[1]) < 0.4f && deep[1] < 0.7f * deep[0] &&
                       deep[1] > 1.4f * deep[0],
                   "the float moves as the water does");
        }
    }
    const auto toss = [](float every, int stones, float off) {
        TideGate gate(100.0f, -50.0f);
        for (int i = 0; i < stones && !gate.opening(); ++i)
        {
            gate.splash(WaterWaves::stone(100.0f + off, -50.0f));
            gate.advance(every);
        }
        gate.advance(6.0f);
        return gate;
    };
    const TideGate one = toss(1.5f, 1, 15.0f), some = toss(1.5f, 6, 15.0f),
                   slow = toss(14.0f, 6, 15.0f), far = toss(1.5f, 12, 120.0f);
    std::printf("wound: %.2f by one stone, %.2f by some, %.2f by some slow ones, %.2f from far\n",
                one.wound(), some.wound(), slow.wound(), far.wound());
    expect(one.waves() == 1 && !one.opening() && one.lift() == 0.0f, "one stone does not open it");
    expect(some.opening() && some.lift() > 0.0f, "some of them one after another do");
    expect(!slow.opening(), "but not with long waits between");
    expect(far.waves() == 0, "nor from far away");
    TideGate gate = some;
    float lift = gate.lift();
    bool lifts = true;
    for (int i = 0; i < 100; ++i)
    {
        gate.advance(0.1f);
        lifts = lifts && gate.lift() >= lift && gate.lift() - lift < 0.05f;
        lift = gate.lift();
    }
    expect(lifts && gate.open(), "slowly up, and it stays");

    // by the water itself, as high as the equation has it
    Basin basin;
    basin.run(1.0f);
    expect(basin.gate.waves() == 0, "still water is no wave");
    int stones = 0;
    for (; stones < 12 && !basin.gate.opening(); ++stones)
    {
        basin.grid.addDrop(WaterWaves::stone(12.0f, stones % 2 == 0 ? 4.0f : -4.0f));
        basin.run(1.6f);
    }
    std::printf("in the wave equation's water: open after %d stones, %d waves\n", stones,
                basin.gate.waves());
    expect(basin.gate.opening() && stones >= 3 && stones <= 8, "a few stones in real waves do it");
    // the train going into the sea beside it: a bigger wave, but not alone
    TideGate train(0.0f, 0.0f);
    int rides = 0;
    for (; rides < 10 && !train.opening(); ++rides)
    {
        train.splash({20.0f, 0.0f, 4.0f, -0.48f});
        train.advance(3.5f);
    }
    std::printf("open after %d splashes of the train\n", rides);
    expect(rides >= 2 && rides <= 4, "the train needs fewer");
    Progress progress;
    progress.splash(
        WaterWaves::stone(gatePlace(HARBOUR_GATE).x + 10.0f, gatePlace(HARBOUR_GATE).z));
    progress.advance(4.0f);
    expect(progress.gates[HARBOUR_GATE].waves() == 1 && progress.gates[GALLERY_GATE].waves() == 0,
           "each gate has its own water");
    progress.blueprints.setSandbox(true);
    expect(progress.gateOpen(GALLERY_GATE), "and all are open in the sandbox");
}

void checkWatch()
{
    PocketWatch watch;
    watch.set(23.0f);
    watch.turn(3.0f);
    float before = watch.hour(), biggest = 0.0f, turned = 0.0f;
    for (int i = 0; i < 600 && watch.turning(); ++i)
    {
        watch.advance(0.02f);
        float step = watch.hour() - before;
        step += step < -12.0f ? 24.0f : 0.0f;
        biggest = std::fmax(biggest, step);
        turned += step;
        before = watch.hour();
    }
    expect(std::fabs(watch.hour() - 2.0f) < 0.01f && std::fabs(turned - 3.0f) < 0.01f,
           "three hours on, over midnight");
    expect(biggest < 0.25f && !watch.turning(), "smoothly, and it stops there");
    watch.turn(-4.0f);
    watch.advance(60.0f);
    expect(std::fabs(watch.hour() - 22.0f) < 0.01f, "and back");
    watch.set(-1.0f);
    expect(watch.hour() == 23.0f, "there are 24 hours");

    // the hour and the weather each of them wants
    const Weather clear;
    const Weather wet = weatherWith(0.0f);
    constexpr float kBest[SECRETS] = {6.9f, 17.9f, 0.3f}, kWrong[SECRETS] = {13.0f, 9.0f, 12.0f};
    bool shows = true, hides = true, rain = true, smooth = true;
    for (int i = 0; i < SECRETS; ++i)
    {
        shows = shows && clarity(i, kBest[i], clear) > 0.95f;
        hides = hides && clarity(i, kWrong[i], clear) == 0.0f;
        rain = rain && clarity(i, kBest[i], wet) == 0.0f;
        float last = clarity(i, 0.0f, clear);
        for (int k = 1; k <= 24 * 60; ++k)
        {
            const float now = clarity(i, static_cast<float>(k) / 60.0f, clear);
            smooth = smooth && std::fabs(now - last) < 0.06f;
            last = now;
        }
        smooth = smooth && clarity(i, 24.0f, clear) == clarity(i, 0.0f, clear);
    }
    expect(shows && hides, "the terraces at dawn, the arch at dusk, the station by the moon");
    expect(rain, "none of it in the rain and the fog");
    expect(smooth, "in and out little by little, over midnight too");

    const Viewline &arch = viewline(TWILIGHT_ARCH);
    Viewlines views;
    expect(views.look(arch.x, arch.z, 17.9f, clear, 1.0f) < 0, "a glance is not enough");
    expect(views.look(arch.x, arch.z, 17.9f, clear, 1.0f) == TWILIGHT_ARCH, "looked at: found");
    expect(views.look(arch.x, arch.z, 17.9f, clear, 9.0f) < 0 && views.found(TWILIGHT_ARCH),
           "once");
    expect(views.look(viewline(MOONLIT_STATION).x, viewline(MOONLIT_STATION).z, 12.0f, clear,
                      9.0f) < 0 &&
               views.look(0.0f, 0.0f, 6.9f, clear, 9.0f) < 0,
           "not at another hour, nor from elsewhere");

    bool better = true;
    for (int i = 1; i <= 60; ++i)
    {
        const Weather a = weatherWith(static_cast<float>(i - 1) * 0.1f),
                      b = weatherWith(static_cast<float>(i) * 0.1f);
        better = better && b.rain <= a.rain && b.fog <= a.fog && b.clouds <= a.clouds &&
                 b.aurora >= a.aurora && a.rain - b.rain < 0.06f;
    }
    expect(better && weatherWith(0.0f).rain > 0.5f && weatherWith(3.0f).rain == 0.0f &&
               weatherWith(5.0f).aurora > 0.0f && weatherWith(6.0f).aurora == 1.0f,
           "from steady rain to a clear sky with the aurora");
}

void checkScrapbook()
{
    const Weather clear;
    const Realm::Site peak = Realm::site(Realm::OBSERVATORY),
                      bath = Realm::site(Realm::SPRINGS_TOWN);
    const auto glide = [&](bool lands, bool rests) {
        Scrapbook book;
        int got = -1;
        Moment moment;
        for (int i = 0; i <= 40; ++i)
        {
            const float t = static_cast<float>(i) / 40.0f;
            moment.at = Pnt3f(peak.x + (bath.x - peak.x) * t, 690.0f - 570.0f * t,
                              peak.z + (bath.z - peak.z) * t);
            moment.gliding = i > 0 && i < 40 && !(rests && i == 20);
            moment.riding = !lands && i == 40;
            got = (std::max)(got, book.see(moment, 12.0f, clear));
        }
        return got;
    };
    expect(glide(true, false) == CLOUDS_TO_BATH, "from the observatory to the baths in one glide");
    expect(glide(true, true) < 0 && glide(false, false) < 0, "one glide, and on foot at its end");
    Scrapbook book;
    Moment ride;
    ride.riding = true;
    ride.at = Pnt3f(-1900, -80, 1030);
    expect(book.see(ride, 12.0f, clear) < 0, "no whale there");
    ride.whaleAway = 40.0f;
    expect(book.see(ride, 12.0f, clear) == WHALE_BESIDE && book.see(ride, 12.0f, clear) < 0,
           "past a whale");
    ride.whaleAway = 1.0e6f;
    ride.at = Pnt3f(viewline(TWILIGHT_ARCH).x, 116, viewline(TWILIGHT_ARCH).z);
    expect(book.see(ride, 12.0f, clear) < 0 && book.see(ride, 17.9f, clear) == ARCH_AT_DUSK,
           "over the arch, but at dusk");
}

void checkExplore()
{
    Progress progress;
    const Ticket &ticket = tickets()[3];
    Moment moment;
    moment.at = Pnt3f(ticket.x, 20.0f, ticket.z);
    moment.riding = true;
    expect(!progress.explore(moment, Weather(), 0.1f).any(), "nothing is picked up from the train");
    moment.riding = false;
    expect(progress.explore(moment, Weather(), 0.1f).ticket == 3 &&
               !progress.explore(moment, Weather(), 0.1f).any(),
           "on foot it is");
}

void checkKept()
{
    Progress progress;
    progress.blueprints.reunite(DEPOT_MECHANIC);
    progress.blueprints.reunite(FLOWER_GROWER);
    progress.blueprints.setSandbox(true);
    progress.gates[HARBOUR_GATE].set(1.0f, true);
    progress.gates[GALLERY_GATE].set(0.4f, false);
    progress.watch.set(18.25f);
    progress.viewlines.set(MOONLIT_STATION);
    progress.scrapbook.set(WHALE_BESIDE);
    for (int i = 0; i < static_cast<int>(tickets().size()); i += 4)
        progress.album.collect(i);
    const auto readAll = [](const std::string &text) {
        Progress read;
        std::istringstream lines(text);
        for (std::string line; std::getline(lines, line);)
            expect(read.read(line), "each line is known");
        return read;
    };
    const std::string text = progress.save();
    const Progress again = readAll(text);
    expect(again.save() == text, "read and written again it is the same");
    bool tickets2 = again.album.count() == progress.album.count();
    for (int i = 0; i < static_cast<int>(tickets().size()); ++i)
        tickets2 = tickets2 && again.album.has(i) == progress.album.has(i);
    expect(tickets2 && same(again.abilities(), progress.abilities()), "the tickets, all it can do");
    expect(again.blueprints.cars() == 3 && again.blueprints.sandbox() &&
               again.gates[HARBOUR_GATE].open() && !again.gates[GALLERY_GATE].opening() &&
               again.gates[GALLERY_GATE].wound() == 0.4f && again.watch.hour() == 18.25f &&
               again.viewlines.found(MOONLIT_STATION) && again.scrapbook.has(WHALE_BESIDE),
           "and the rest of it");

    Progress odd;
    expect(!odd.read("") && !odd.read("rails 1 2") && !odd.read("whatever 7"), "others are not");
    for (const char *line : {"travelers", "travelers x", "travelers 4294967295", "gate 9 1 1",
                             "gate 0 x", "watch 99", "views 4294967295", "ticket Nowhere"})
        odd.read(line);
    expect(odd.blueprints.cars() == 6 && odd.album.count() == 0 && odd.watch.hour() == 6.0f &&
               !odd.gates[0].opening() && odd.viewlines.mask() == (1u << SECRETS) - 1u,
           "and nonsense does no harm");
}
} // namespace

int main()
{
    checkTravelers();
    checkTickets();
    checkGates();
    checkWatch();
    checkScrapbook();
    checkExplore();
    checkKept();
    std::printf(failures == 0 ? "ExpeditionPuzzlesCheck passed\n" : "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
