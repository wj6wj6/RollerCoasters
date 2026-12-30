// The expedition as it is played, without a window: its opening ride (three
// acts, the tunnel in which the railway and the world turn from the Past to the
// Ruined one, the skip, and the train handed over without a cut), the towns'
// five stops in any order and without a scene, the echoes of the old days, the
// finale with or without anybody aboard and the free play after it
// (ExpeditionCutscene); what is
// found on foot and under the paraglider, where the player was when it was
// kept, a train that nobody is on, the sandbox (JourneyGame); and that the
// help fits the smallest window (JourneyHud).
#include "Archipelago.h"
#include "DroneBuilder.h"
#include "Expect.h"
#include "ExpeditionCutscene.h"
#include "JourneyGame.h"
#include "JourneyHud.h"
#include "JourneyMap.h"
#include "JourneySound.h"
#include "RealmRails.h"
#include "TourAudio.h"
#include "Ui/PixelFont.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace
{
using Kind = ExpeditionCutscene::Kind;
using Act = ExpeditionCutscene::Act;
using Body = JourneyGame::Body;
constexpr float kFrame = 1.0f / 30.0f;

float flat(const Pnt3f &a, const Pnt3f &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    return std::hypot(flat(a, b), a.y - b.y);
}

bool finite(const Pnt3f &p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

// (the ground without its towns: nobody has to wait for those here)
RailNetwork::Land land()
{
    RailNetwork::Land bare;
    bare.ground = [](float x, float z) { return Archipelago::bareGround(x, z); };
    bare.builtUp = [](float, float, float) { return false; };
    return bare;
}

int anchorOf(const JourneyGame &game, const char *name)
{
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    for (size_t i = 0; i < all.size(); ++i)
        if (std::string(all[i].name) == name)
            return JourneyMap::stationAnchor(game.net(), static_cast<int>(i));
    return -1;
}

// The train on its way to an anchor, so far before it.
bool before(JourneyGame &game, int anchor, float units)
{
    float middle = 0.0f;
    const RailWay way = RailWay::past(game.net(), anchor, 300.0f, 40.0f, middle);
    return way.put(game, middle - units);
}

void walk(JourneyGame &game, const Pnt3f &feet, Body::State state = Body::Walking,
          float heading = 0.0f)
{
    Body body;
    body.state = state;
    body.feet = feet;
    body.heading = heading;
    game.setBody(body);
}

// How loud each layer is after so many seconds.
std::array<float, JourneySound::STEMS> hear(float seconds)
{
    static double at = 0.0;
    std::vector<std::int16_t> block(static_cast<size_t>(TourAudio::frames) * 2);
    for (const double end = at + seconds; at < end;
         at += static_cast<double>(TourAudio::frames) / TourAudio::rate)
        JourneySound::render(at, block.data());
    return JourneySound::stems();
}

//************************************************************************
//
// * The opening ride
//========================================================================
Pnt3f checkIntro()
{
    JourneyGame game;
    ExpeditionCutscene scene;
    JourneySound::start();
    expect(scene.intro(game, land()) && scene.playing() && scene.kind() == Kind::Intro,
           "it begins");
    expect(scene.takeCut() && !scene.takeCut(), "with a cut");
    expect(scene.cars() == 6 && scene.seated() == ~0u && !game.expedition() &&
               game.era().era(Realm::GLIMMER) == RegionEra::Past &&
               game.net().edges().size() == 137,
           "the old days: a full train, and every bridge");
    expect(flat(game.front().at, game.net().anchor(anchorOf(game, "Glimmer Central"))->at) <
                   30.0f &&
               game.era().worldEra() == Realm::WorldEra::Past,
           "from the platform of Glimmer Central, in the Past");
    std::set<std::string> passed, after;
    float seconds = 0.0f, flipAt = -1.0f, darkest = 0.0f, furthest = 0.0f, fastest = 0.0f;
    float acts[3] = {-1.0f, -1.0f, -1.0f}, title = 0.0f, emptied = -1.0f;
    bool over = false, sound = true, thinner = false, sparks = false;
    bool allPast = true, forward = true, shaded = false, worlds = true, stands = true;
    bool beside = false, handed = true, quiet = true;
    int cars = 0;
    int moved = 0; // times the train is somewhere else at once
    float movedAt = -1.0f;
    std::vector<float> shots{0.0f}; // when the camera is somewhere else
    std::set<std::string> lines;
    Pnt3f eye = scene.camera().eye, train = game.front().at;
    while (!over && seconds < 200.0f)
    {
        const bool was = game.expedition();
        const Pnt3f stood = game.front().at;
        over = scene.advance(game, kFrame);
        seconds += kFrame;
        if (over)
            break;
        const int act = static_cast<int>(scene.act()) - static_cast<int>(Act::Days);
        if (act >= 0 && act < 3 && acts[act] < 0.0f)
            acts[act] = seconds;
        if (game.expedition() != was)
        {
            flipAt = seconds;
            shaded = scene.shade() > 0.99f;
        }
        const Pnt3f now = scene.camera().eye;
        const bool cut = scene.takeCut();
        if (cut && apart(game.front().at, train) > 6.0f)
        {
            ++moved;
            movedAt = seconds;
        }
        else if (game.expedition() == was) // (what the train does is seen: nothing jumps)
            forward = forward && apart(game.front().at, train) < 6.0f;
        train = game.front().at;
        if (scene.shade() < 0.99f) // (nobody sees what happens in the dark)
        {
            if (apart(now, eye) > 9.0f)
                shots.push_back(seconds);
            else
                furthest = (std::max)(furthest, apart(now, eye));
            eye = now;
        }
        cars = scene.cars();
        beside = beside || (scene.companion().way && scene.companion().cars > 0);
        float strength = 0.0f;
        if (const char *line = scene.subtitle(strength); line && strength > 0.99f)
            lines.insert(line);
        quiet = quiet && !(scene.title() > 0.0f && strength > 0.0f);
        if (std::fabs(seconds - (ExpeditionCutscene::kIntro - 1.3f)) > 0.1f)
            handed = handed && scene.handsOver() == (seconds > ExpeditionCutscene::kIntro - 1.3f);
        stands = stands && (seconds < 85.1f || apart(train, stood) < 0.02f);
        sound = sound && finite(now) && finite(scene.camera().forward) && finite(train);
        fastest = (std::max)(fastest, game.speed());
        darkest = (std::max)(darkest, scene.shade());
        title = (std::max)(title, scene.title());
        if (const int station = JourneyMap::stationAt(train); station >= 0)
            (flipAt < 0.0f ? passed : after)
                .insert(RealmRails::stations()[static_cast<size_t>(station)].name);
        // (the map turns with the rails, and never back)
        worlds = worlds && (game.era().worldEra() == Realm::WorldEra::Ruined) == (flipAt >= 0.0f);
        if (seconds < 45.0f)
            allPast = allPast && scene.cars() == 6 && scene.seated() == ~0u;
        thinner = thinner || (scene.cars() == 6 && scene.seated() != ~0u);
        if (emptied < 0.0f && scene.seated() == 0u)
            emptied = seconds;
        sparks = sparks || (seconds > 84.0f && !scene.lights().empty());
    }
    std::printf("the opening ride: %.1f s; acts at %.1f, %.1f and %.1f; other rails at %.1f; "
                "%d stations; %.0f units/s at most, the camera %.1f units a frame\n  shots at",
                seconds, acts[0], acts[1], acts[2], flipAt, static_cast<int>(passed.size()),
                fastest, furthest);
    float shortest = 100.0f, longest = 0.0f;
    for (size_t i = 0; i < shots.size(); ++i)
    {
        const float lasts = (i + 1 < shots.size() ? shots[i + 1] : seconds) - shots[i];
        shortest = (std::min)(shortest, lasts);
        longest = (std::max)(longest, lasts);
        std::printf(" %.1f", shots[i]);
    }
    std::printf("; the train cut at %.1f\n", movedAt);
    expect(over && std::fabs(seconds - ExpeditionCutscene::kIntro) < 0.2f && seconds > 80.0f &&
               seconds < 95.0f,
           "a minute and a half");
    expect(acts[0] < 0.1f && std::fabs(acts[1] - ExpeditionCutscene::kYears) < 0.1f &&
               std::fabs(acts[2] - ExpeditionCutscene::kAlone) < 0.1f,
           "in three acts");
    expect(shots.size() >= 10 && shortest > 4.0f && longest < 11.5f,
           "a camera of its own every few seconds");
    expect(allPast && passed.count("Glimmer Central") == 1, "out of the station, the train full");
    expect(beside, "and another train beside it");
    expect(lines.size() == 4 && quiet, "four lines are said, none over its name");
    expect(worlds && after.count("Glimmer Central") == 1,
           "out of the tunnel the world is the Ruined one, and so is the station it set out from");
    expect(thinner, "in the tunnel the seats empty one by one");
    expect(flipAt > ExpeditionCutscene::kYears && flipAt < ExpeditionCutscene::kAlone && shaded &&
               darkest > 0.99f,
           "the ages turn in the dark of the tunnel");
    expect(emptied > ExpeditionCutscene::kYears && emptied < flipAt + 0.1f && cars == 1,
           "and out of it comes one engine");
    expect(moved == 1 && movedAt > ExpeditionCutscene::kAlone + 4.0f && movedAt < 62.0f,
           "one cut takes it home");
    expect(forward && sound && furthest < 4.0f, "nothing else jumps");
    expect(stands, "it stands before the player gets it");
    expect(handed, "and the film gives way at its end");
    expect(title > 0.99f && sparks, "its name, and a light over the brook");
    // handed over
    const int end = JourneyMap::crossingEnd(game.net(), RealmRails::BROOK_BRIDGE, false);
    const float away = flat(game.front().at, game.net().anchor(end)->at);
    expect(!scene.playing() && !scene.takeCut() && game.expedition() && game.standing() &&
               game.manned(),
           "the player has the train, right where it stands");
    expect(std::fabs(away - ExpeditionCutscene::kShort) < 6.0f && game.railsEnd() == end &&
               apart(train, game.front().at) < 0.5f,
           "before the broken bridge");
    int broken = 0;
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
        broken += game.era().broken(i) ? 1 : 0;
    expect(broken == RealmRails::CROSSINGS && game.cars() == 1 && game.weather().rain > 0.5f &&
               game.era().tunnel() == EraLayer::Tunnel::Open && game.progress().album.count() == 0,
           "five of them, alone in the rain");
    const auto alone = hear(6.0f);
    expect(alone[JourneySound::GUITAR] < 0.05f && alone[JourneySound::ENSEMBLE] < 0.05f,
           "and only a piano");
    game.go();
    for (int i = 0; i < 60; ++i)
        game.advance(kFrame);
    expect(game.speed() > 1.0f, "it drives");
    return train;
}

void checkSkip(const Pnt3f &there)
{
    // (at first, on the way, as it gets dark before the ages turn, and near its end)
    for (const float from : {0.5f, 20.0f, 50.6f, 87.0f})
    {
        JourneyGame game;
        ExpeditionCutscene scene;
        scene.intro(game, land());
        scene.takeCut();
        for (float t = 0.0f; t < from; t += kFrame)
            scene.advance(game, kFrame);
        // a tap is nothing
        scene.hold(true);
        bool over = scene.advance(game, 0.2f);
        expect(!over && scene.held() > 0.1f && scene.held() < 1.0f, "a tap does not skip it");
        scene.hold(false);
        over = scene.advance(game, kFrame);
        expect(!over && scene.held() == 0.0f, "let go, it goes on");
        scene.hold(true);
        float held = 0.0f;
        for (; !over && held < 3.0f; held += kFrame)
            over = scene.advance(game, kFrame);
        expect(over && held > 0.8f * ExpeditionCutscene::kHold && held < 1.2f, "held, it is over");
        expect(scene.takeCut() && !scene.playing() && scene.shade() == 0.0f && game.expedition() &&
                   game.standing() && game.manned() && game.cars() == 1 &&
                   game.era().tunnel() == EraLayer::Tunnel::Open &&
                   game.era().broken(RealmRails::BROOK_BRIDGE),
               "as if it had been watched");
        expect(flat(game.front().at, there) < 3.0f, "and at the same place");
        JourneyGame again;
        JourneyMap::begin(again, land(), JourneyMap::networkOf(game.save()));
        expect(again.load(game.save()) && again.expedition() && !again.startsOver() &&
                   flat(again.front().at, game.front().at) < 0.1f,
               "it can be kept at once");
    }
}

//************************************************************************
//
// * The towns' stops
//========================================================================
// Whoever is met there gets on without a scene: the train is the player's all
// the while, and the town wakes.
void checkStops()
{
    const int orders[4][5] = {{0, 1, 2, 3, 4}, {4, 3, 2, 1, 0}, {2, 0, 4, 1, 3}, {3, 4, 0, 2, 1}};
    std::vector<Expedition::Abilities> last;
    for (int turn = 0; turn < 4; ++turn)
    {
        JourneyGame game;
        ExpeditionCutscene scene;
        JourneySound::start();
        JourneyMap::begin(game, land(), RealmRails::WEATHERED);
        bool each = true, noScene = true, louder = true;
        unsigned int aboard = 0;
        for (int i = 0; i < 5; ++i)
        {
            const int who = orders[turn][i];
            const auto stop =
                std::find_if(game.stations().begin(), game.stations().end(),
                             [who](const JourneyGame::Station &at) { return at.traveler == who; });
            each = each && stop != game.stations().end() && before(game, stop->anchor, 60.0f);
            if (!each)
                break;
            game.go();
            bool came = false;
            for (float t = 0.0f; t < 30.0f && !came; t += kFrame)
            {
                game.advance(kFrame);
                came = game.meeting();
                // (no camera, no light, and over with the same frame)
                noScene = noScene && !scene.watch(game, kFrame) && !scene.playing() &&
                          scene.watching() == 0.0f && scene.lights().empty() && !game.meeting();
            }
            aboard |= 1u << who;
            each = each && came && game.newTraveler() == who && game.newTraveler() < 0 &&
                   game.cars() == i + 2 && game.progress().blueprints.mask() == aboard &&
                   game.era().era(Expedition::blueprint(who).region) == RegionEra::Revived;
            // the instrument they bring, and none of the others'
            scene.watch(game, kFrame);
            const auto stems = hear(5.5f);
            for (int k = 0; k < Expedition::TRAVELERS; ++k)
                louder = louder &&
                         (stems[static_cast<size_t>(k) + 1] > 0.9f) == ((aboard >> k & 1u) != 0);
        }
        expect(each, "one stop after another: a town wakes, and there is a car more");
        expect(noScene, "without a scene, and without a moment's wait");
        expect(louder, "with an instrument of its own");
        expect(!game.finaleDue(), "the finale waits for the observatory");
        last.push_back(game.abilities());
    }
    expect(std::all_of(last.begin(), last.end(),
                       [&last](const Expedition::Abilities &a) {
                           return a.span == last[0].span && a.anchors == last[0].anchors &&
                                  a.droneRadius == last[0].droneRadius && a.droneRadius > 200.0f &&
                                  a.underSea && a.throughRock && a.cloudRail && a.thermals;
                       }),
           "whichever came first, in the end it is the same");
}

//************************************************************************
//
// * Echoes
//========================================================================
void checkEchoes()
{
    JourneyGame game;
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    const std::vector<Expedition::Echo> &all = Expedition::echoes();
    expect(all.size() >= 8 && all.size() <= 10, "eight to ten of them");
    walk(game, Pnt3f(all[0].x + 5.0f, 8.0f, all[0].z));
    for (float t = 0.0f; t < 4.0f; t += kFrame)
        game.explore(game.moment(), kFrame);
    expect(game.progress().echoes.strength(0) == 0.0f && JourneyHud::figures(game, 1.0f).empty(),
           "nobody is there before the great bell is rung");
    game.progress().echoes.ring();
    for (float t = 0.0f; t < 4.0f; t += kFrame)
        game.explore(game.moment(), kFrame);
    const std::vector<JourneyHud::Figure> market = JourneyHud::figures(game, 1.0f);
    std::printf("the market: %d people\n", static_cast<int>(market.size()));
    expect(market.size() >= 15 && market.size() <= 40, "then the whole market is");
    walk(game, Pnt3f(all[0].x + 400.0f, 8.0f, all[0].z));
    for (float t = 0.0f; t < 4.0f; t += kFrame)
        game.explore(game.moment(), kFrame);
    bool comes = true, once = true, goes = true;
    std::set<int> regions;
    for (size_t i = 0; i < all.size(); ++i)
    {
        const int echo = static_cast<int>(i);
        game.progress().echoes.ring();
        regions.insert(all[i].region);
        int heard = 0;
        const auto stay = [&](float x, float seconds) {
            walk(game, Pnt3f(all[i].x + x, 8.0f, all[i].z));
            for (float t = 0.0f; t < seconds; t += kFrame)
                heard += game.explore(game.moment(), kFrame).echo == echo ? 1 : 0;
        };
        stay(400.0f, 3.0f);
        comes = comes && game.progress().echoes.strength(echo) == 0.0f;
        stay(12.0f, 3.0f);
        comes = comes && heard == 1 && game.progress().echoes.strength(echo) > 0.95f;
        stay(12.0f, 20.0f);
        once = once && heard == 1;
        stay(400.0f, 4.0f);
        goes = goes && game.progress().echoes.strength(echo) == 0.0f;
        stay(12.0f, 2.0f);
        once = once && heard == 2;
        if (!once || !goes)
            std::printf("  %s: %d, %.2f\n", all[i].name, heard,
                        game.progress().echoes.strength(echo));
        stay(400.0f, 4.0f);
    }
    expect(comes, "come close, and there they are");
    expect(once && goes, "heard once, and gone when one goes");
    expect(regions.size() >= 5 && game.progress().echoes.count() == static_cast<int>(all.size()),
           "all over the islands");
}

//************************************************************************
//
// * The finale
//========================================================================
void everybody(JourneyGame &game, bool aboard = true)
{
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
    {
        RailNetwork::Spot from, to;
        from.anchor = JourneyMap::crossingEnd(game.net(), i, false);
        to.anchor = JourneyMap::crossingEnd(game.net(), i, true);
        expect(game.lay(game.net().plan(from, to)) >= 0, "a crossing mended");
    }
    // (as they are read from what was kept)
    for (int i = 0; aboard && i < Expedition::TRAVELERS; ++i)
        game.progress().blueprints.reunite(i);
}

void checkFinale()
{
    JourneyGame game;
    everybody(game);
    const auto peak =
        std::find_if(game.stations().begin(), game.stations().end(),
                     [](const JourneyGame::Station &at) { return at.region == Realm::PEAK; });
    expect(peak != game.stations().end() && !game.finaleDue(), "not before they are there");
    expect(before(game, peak->anchor, 150.0f), "on the way up");
    game.go();
    for (float t = 0.0f; t < 60.0f && !game.finaleDue(); t += kFrame)
        game.advance(kFrame);
    expect(game.finaleDue(), "the train comes to the observatory");
    const std::string due = game.save();

    ExpeditionCutscene scene;
    expect(scene.finale(game) && scene.kind() == Kind::Finale, "it begins");
    float seconds = 0.0f, acts[3] = {-1.0f, -1.0f, -1.0f};
    size_t lights = 0;
    int cuts = 0;
    bool over = false, sound = true, full = true, dark = true;
    std::set<int> towns;
    while (!over && seconds < 100.0f)
    {
        over = scene.advance(game, kFrame);
        seconds += kFrame;
        if (over)
            break;
        const int act = static_cast<int>(scene.act()) - static_cast<int>(Act::Lights);
        if (act >= 0 && act < 3 && acts[act] < 0.0f)
            acts[act] = seconds;
        lights = (std::max)(lights, scene.lights().size());
        if (scene.takeCut())
        {
            ++cuts;
            dark = dark && scene.shade() > 0.6f;
        }
        full = full && scene.cars() == 6 && scene.seated() == ~0u;
        sound = sound && finite(scene.camera().eye) && finite(scene.camera().forward) &&
                finite(game.front().at);
        if (scene.act() == Act::Parade)
            if (const int station = JourneyMap::stationAt(game.front().at); station >= 0)
                towns.insert(station);
    }
    std::printf("the finale: %.1f s; acts at %.1f, %.1f and %.1f; %d lights at most, %d cuts, past "
                "%d towns\n",
                seconds, acts[0], acts[1], acts[2], static_cast<int>(lights), cuts,
                static_cast<int>(towns.size()));
    expect(over && std::fabs(seconds - 90.0f) < 0.2f, "a minute and a half");
    expect(acts[0] < 0.1f && std::fabs(acts[1] - 25.0f) < 0.1f && std::fabs(acts[2] - 70.0f) < 0.1f,
           "the light, the parade, and home");
    expect(lights > 0, "light over the rails");
    for (int i = 0; i < static_cast<int>(RealmRails::stations().size()); ++i)
        if (RealmRails::stations()[static_cast<size_t>(i)].tracks > 1 && i != 0)
            expect(towns.count(i) == 1, "through every grand station that has its rails back");
    expect(full && sound && dark && cuts == 7, "all of them together, and only dark cuts");
    const Pnt3f home = game.net().anchor(anchorOf(game, "Glimmer Central"))->at;
    const Pnt3f stood = game.front().at;
    expect(!scene.playing() && game.standing() && flat(stood, home) < 40.0f, "home again");
    expect(game.finaleSeen() && !game.finaleDue() && game.progress().blueprints.sandbox(),
           "and everything is theirs to build with");
    game.go();
    for (int i = 0; i < 90; ++i)
        game.advance(kFrame);
    expect(game.manned() && game.speed() > 5.0f, "the player drives on");

    // skipped it ends the same
    JourneyGame other;
    JourneyMap::begin(other, land(), RealmRails::WEATHERED);
    expect(other.load(due) && other.finaleDue(), "kept before it, it is still to come");
    scene.finale(other);
    scene.hold(true);
    float held = 0.0f;
    for (over = false; !over && held < 3.0f; held += kFrame)
        over = scene.advance(other, kFrame);
    expect(over && scene.takeCut() && other.finaleSeen() && other.standing() &&
               other.progress().blueprints.sandbox() && flat(other.front().at, stood) < 3.0f,
           "skipped, it ends the same");
    // and again, whenever one likes
    other.progress().blueprints.setSandbox(false);
    JourneyGame again;
    JourneyMap::begin(again, land(), RealmRails::WEATHERED);
    expect(again.load(other.save()) && again.finaleSeen() && !again.finaleDue(), "seen is seen");
    expect(scene.finale(again), "watched again");
    scene.skip(again);
    expect(!again.progress().blueprints.sandbox(), "it leaves the rules as they are");
    // nobody aboard: the landmarks are enough
    JourneyGame alone;
    everybody(alone, false);
    expect(!ExpeditionCutscene::landmarksDone(alone), "not before the observatory");
    expect(before(alone, peak->anchor, 150.0f), "on the way up alone");
    alone.go();
    bool there = false;
    for (float t = 0.0f; t < 60.0f && !there; t += kFrame)
    {
        alone.advance(kFrame);
        there = ExpeditionCutscene::landmarksDone(alone);
    }
    expect(there && !alone.finaleDue() && alone.progress().blueprints.reunited() == 0 &&
               scene.finale(alone),
           "at the observatory it can begin without any traveler");
    std::set<int> through;
    for (seconds = 0.0f; scene.act() != Act::Home && seconds < 100.0f; seconds += kFrame)
    {
        scene.advance(alone, kFrame);
        if (const int station = JourneyMap::stationAt(alone.front().at);
            scene.act() == Act::Parade && station >= 0)
            through.insert(station);
    }
    scene.skip(alone);
    expect(alone.finaleSeen() && !scene.playing() && through == towns, "and is the same parade");
    JourneyGame intact;
    JourneyMap::begin(intact, land());
    expect(!scene.finale(intact) && !scene.playing(), "an ordinary journey has none");
}

// Its light runs over all the rails there are, both ways round. (On the whole
// old railway: what a player will have laid up the mountain is their own.)
void checkLights()
{
    JourneyGame weathered, game;
    JourneyMap::begin(weathered, land(), RealmRails::WEATHERED);
    JourneyMap::begin(game, land());
    std::vector<JourneyGame::Station> stops = weathered.stations();
    for (JourneyGame::Station &stop : stops)
        for (const RailNetwork::Anchor &anchor : game.net().anchors())
            if (flat(anchor.at, stop.rails) < 1.0f && std::fabs(anchor.at.y - stop.rails.y) < 9.0f)
                stop.anchor = anchor.id;
    game.setExpedition(stops, {});
    ExpeditionCutscene scene;
    expect(scene.finale(game), "with the mountain's rails too");
    size_t most = 0;
    bool near = true;
    std::set<int> lit;
    // (where each stretch begins, and its middle: worked out once)
    std::vector<std::array<Pnt3f, 2>> places;
    for (const RailNetwork::Edge &edge : game.net().edges())
        places.push_back({edge.along(0.0f).at, edge.along(0.5f * edge.length()).at});
    for (float t = 0.0f; t < 24.5f; t += 0.01f)
    {
        scene.advance(game, 0.01f);
        most = (std::max)(most, scene.lights().size());
        for (const ExpeditionCutscene::Light &light : scene.lights())
            for (size_t i = 0; i < places.size(); ++i)
                if (std::min(flat(light.at, places[i][0]), flat(light.at, places[i][1])) < 25.0f)
                    lit.insert(static_cast<int>(i));
        near = near && std::all_of(scene.lights().begin(), scene.lights().end(),
                                   [](const auto &light) { return finite(light.at); });
    }
    std::printf("the lights: %d at most, over %d of %d stretches\n", static_cast<int>(most),
                static_cast<int>(lit.size()), static_cast<int>(game.net().edges().size()));
    expect(near && most >= 8 && lit.size() * 10 >= game.net().edges().size() * 9,
           "they come by nearly everywhere");
}

//************************************************************************
//
// * Off the train
//========================================================================
void checkOnFoot()
{
    JourneyGame game;
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    // a place far from all rails
    const auto far = [&game](const Pnt3f &at) {
        float least = 1.0e9f;
        for (const RailNetwork::Anchor &anchor : game.net().anchors())
            least = (std::min)(least, flat(anchor.at, at));
        return least;
    };
    int first = 0, second = 0;
    for (int i = 0; i < static_cast<int>(game.finds().size()); ++i)
        if (far(game.finds()[static_cast<size_t>(i)].at) >
            far(game.finds()[static_cast<size_t>(first)].at))
        {
            second = first;
            first = i;
        }
    const JourneyGame::Find foot = game.finds()[static_cast<size_t>(first)],
                            air = game.finds()[static_cast<size_t>(second)];
    const Pnt3f train = game.front().at;
    const float awake = game.map().share(-1);
    walk(game, foot.at);
    for (int i = 0; i < 30; ++i)
        game.advance(kFrame);
    expect(game.newFind() == first && game.finds()[static_cast<size_t>(first)].since >= 0.0f,
           "a named place is found on foot");
    expect(game.map().share(-1) > awake && flat(train, game.front().at) < 0.01f,
           "the land wakes round their lantern, and the train stands");
    walk(game, Pnt3f(air.at.x + 100.0f, air.at.y + 60.0f, air.at.z), Body::Gliding);
    for (int i = 0; i < 30; ++i)
        game.advance(kFrame);
    expect(game.finds()[static_cast<size_t>(second)].since >= 0.0f, "from the air further off");
    // tickets, and what only shows at an hour
    const Expedition::Ticket &ticket = Expedition::tickets()[0];
    walk(game, Pnt3f(ticket.x + 2.0f, 8.0f, ticket.z), Body::Swimming);
    expect(game.explore(game.moment(), kFrame).ticket == 0, "an old ticket, swimming");
    const Expedition::Viewline &view = Expedition::viewline(Expedition::TWILIGHT_ARCH);
    game.progress().watch.set(17.9f);
    walk(game, Pnt3f(view.x, 20.0f, view.z), Body::Gliding);
    int secret = -1;
    for (float t = 0.0f; t < 6.0f; t += kFrame)
        secret = (std::max)(secret, game.explore(game.moment(), kFrame).secret);
    expect(secret < 0, "not in the rain");
    for (float t = 0.0f; t < 6.0f; t += kFrame)
        secret =
            (std::max)(secret, game.progress()
                                   .explore(game.moment(), Expedition::weatherWith(6.0f), kFrame)
                                   .secret);
    expect(secret == Expedition::TWILIGHT_ARCH, "the arch at dusk from the air, in a clear sky");
}

void checkKept()
{
    for (const int network : {0, 1})
    {
        const RealmRails::Network rails = network == 0 ? RealmRails::INTACT : RealmRails::WEATHERED;
        JourneyGame game;
        JourneyMap::begin(game, land(), rails);
        const std::string riding = game.save();
        expect(riding.find("\nbody ") == std::string::npos, "on the train nothing new is written");
        for (const Body::State state : {Body::Walking, Body::Swimming, Body::Gliding})
        {
            Body body;
            body.state = state;
            body.feet = Pnt3f(123.25f, 41.5f, -88.75f);
            body.heading = 1.25f;
            body.pitch = -0.2f;
            game.setBody(body);
            game.advance(kFrame);
            const std::string text = game.save();
            JourneyGame again;
            JourneyMap::begin(again, land(), JourneyMap::networkOf(text));
            expect(again.load(text) && !again.manned() && again.body().state == state &&
                       apart(again.body().feet, body.feet) < 0.01f &&
                       std::fabs(again.body().heading - 1.25f) < 0.001f &&
                       std::fabs(again.body().pitch + 0.2f) < 0.001f,
                   "where they were, and how");
            expect(flat(again.front().at, game.front().at) < 0.05f && again.standing() &&
                       again.save() == text,
                   "the train where it waited");
            // what was kept on the train (or before one could leave it)
            expect(again.load(riding) && again.manned(), "nothing of it: on the train");
        }
        std::string broken = game.save();
        const size_t at = broken.find("\nbody ");
        expect(at != std::string::npos, "off the train it is written");
        broken.replace(at, broken.find('\n', at + 1) - at, "\nbody 2 nan 7 here");
        JourneyGame other;
        JourneyMap::begin(other, land(), rails);
        if (other.load(broken))
            expect(other.manned() || finite(other.body().feet),
                   "a body that is none is on the train");
    }
}

// Test the driver on a copy, leaving the same break for the drone checks.
void checkCab(const JourneyGame &game, RailNetwork::Spot farBank, bool moving)
{
    auto cab = std::make_unique<JourneyGame>(game);
    if (moving)
    {
        cab->go();
        for (int i = 0; i < 20; ++i)
            cab->advance(kFrame);
    }
    const float speed = cab->speed();
    const auto repair = cab->cabPlan(0.0f, true);
    expect(repair.ok() && repair.to == farBank && cab->layFromCab(repair) >= 0,
           "left click snaps the break to the opposite bank");
    if (moving)
        expect(speed > 0.0f && cab->speed() == speed, "building preserves the moving cart's speed");
    cab->advance(kFrame);
    expect(cab->speed() > 0.0f, "build and ride without another key");
    expect(cab->layFromCab(repair) < 0, "cannot repeat a stale repair");
}

// P: the train by itself on the rails there are, and no further.
void checkAutoRide()
{
    JourneyGame game;
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    ExpeditionCutscene scene;
    scene.intro(game, land());
    scene.skip(game);
    for (float t = 0; t < 2; t += kFrame)
    {
        game.autoRide();
        game.advance(kFrame);
    }
    expect(game.speed() > 0, "auto ride starts after the introduction");
    game.brake();
    for (float t = 0; t < 4; t += kFrame)
        game.advance(kFrame);
    expect(game.standing(), "manual braking stops the train");
    bool active = true;
    for (float t = 0; t < 45 && active; t += kFrame)
    {
        active = game.autoRide();
        game.advance(kFrame);
    }
    expect(!active && game.standing() && game.step() == JourneyGame::Step::Lay && !game.autoRide(),
           "auto ride yields at the broken bridge and waits for construction");
    RailNetwork::Spot from, to;
    from.anchor = JourneyMap::crossingEnd(game.net(), RealmRails::BROOK_BRIDGE, false);
    to.anchor = JourneyMap::crossingEnd(game.net(), RealmRails::BROOK_BRIDGE, true);
    checkCab(game, to, false);
    const Pnt3f bridge = game.front().at;
    expect(game.lay(game.net().plan(from, to)) >= 0, "repair without touching the throttle");
    for (float t = 0; t < 6; t += kFrame)
        game.advance(kFrame);
    expect(game.standing() && apart(game.front().at, bridge) < 0.1f,
           "whole again, the train waits for its driver");
    expect(game.autoRide(), "and auto ride can be asked for again");
    for (float t = 0; t < 5; t += kFrame)
    {
        game.autoRide();
        game.advance(kFrame);
    }
    expect(game.speed() > 0, "the train continues beyond the original break");

    from.anchor = JourneyMap::crossingEnd(game.net(), RealmRails::HARBOUR_BRIDGE, false);
    to.anchor = JourneyMap::crossingEnd(game.net(), RealmRails::HARBOUR_BRIDGE, true);
    expect(before(game, from.anchor, 60.0f), "approach the half-sunken bridge");
    checkCab(game, to, true);
    {
        auto cab = std::make_unique<JourneyGame>(game);
        cab->go();
        cab->faster();
        const int lever = cab->lever();
        expect(cab->layFromCab(cab->cabPlan(0.0f, true)) >= 0 && cab->lever() == lever,
               "clicking before the first moving frame preserves the driver's throttle");
        cab->advance(kFrame);
        expect(cab->speed() > 0.0f, "click and accelerate together at the sea break");
    }
    active = game.autoRide();
    for (float t = 0; t < 30 && active; t += kFrame)
    {
        game.advance(kFrame);
        active = game.autoRide();
    }
    expect(!active && game.standing() && game.railsEnd() == from.anchor, "stop at the sea break");
    checkCab(game, to, false);
    const Pnt3f sea = game.front().at;
    expect(game.lay(game.net().plan(from, to)) >= 0, "repair the half-sunken bridge");
    for (float t = 0; t < 6; t += kFrame)
        game.advance(kFrame);
    expect(game.standing() && apart(game.front().at, sea) < 0.1f, "wait at sea until W");
    game.faster();
    game.advance(kFrame);
    expect(game.speed() > 0, "manual throttle resumes at sea");
}

// Whatever is laid ahead of it, and whoever pulls its lever from afar.
void checkUnmanned()
{
    JourneyGame game;
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    ExpeditionCutscene scene;
    scene.intro(game, land());
    scene.skip(game);
    game.go();
    for (float t = 0.0f; t < 30.0f && !(t > 2.0f && game.speed() == 0.0f); t += kFrame)
        game.advance(kFrame);
    expect(game.speed() == 0.0f && game.step() == JourneyGame::Step::Lay,
           "it waits where the rails end");
    const Pnt3f at = game.front().at;
    walk(game, Pnt3f(at.x + 6.0f, at.y, at.z + 6.0f));
    expect(!game.autoRide(), "auto ride cannot drive an empty train");
    RailNetwork::Spot from, to;
    from.anchor = JourneyMap::crossingEnd(game.net(), RealmRails::BROOK_BRIDGE, false);
    to.anchor = JourneyMap::crossingEnd(game.net(), RealmRails::BROOK_BRIDGE, true);
    expect(game.lay(game.net().plan(from, to)) >= 0, "rails are laid ahead of it on foot");
    const auto pass = [&game](float seconds) {
        for (float t = 0.0f; t < seconds; t += kFrame)
            game.advance(kFrame);
    };
    pass(10.0f);
    expect(flat(game.front().at, at) < 0.01f && game.standing(), "it does not go without them");
    game.go();
    game.faster();
    game.coast();
    const bool rushed = game.rush();
    pass(5.0f);
    expect(!rushed && flat(game.front().at, at) < 0.01f, "nor does its lever move");
    Body aboard;
    game.setBody(aboard);
    pass(1.0f);
    expect(flat(game.front().at, at) < 0.01f, "nor by itself when they are back");
    game.go();
    pass(4.0f);
    const float speed = game.speed();
    expect(speed > 5.0f, "with a hand on the lever it goes");
    walk(game, Pnt3f(at.x + 6.0f, at.y, at.z + 6.0f));
    pass(8.0f);
    expect(game.standing(), "they jump off: it brakes, and stands");
}

void checkSandbox()
{
    JourneyGame game;
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    const Expedition::Abilities first = game.abilities();
    DroneBuilder drone;
    drone.setRadius(first.droneRadius);
    expect(drone.radius() == 160.0f && !first.underSea && !first.cloudRail, "the furnace alone");
    game.progress().blueprints.setSandbox(true);
    const Expedition::Abilities all = game.abilities();
    drone.setRadius(all.droneRadius);
    expect(all.underSea && all.throughRock && all.cloudRail && all.thermals && all.span >= 260.0f &&
               drone.radius() == 280.0f && game.cars() == 1,
           "in the sandbox all of it at once, but nobody is aboard for that");
    JourneyGame again;
    JourneyMap::begin(again, land(), RealmRails::WEATHERED);
    expect(again.load(game.save()) && again.progress().blueprints.sandbox(), "it is kept");
    again.progress().blueprints.setSandbox(false);
    expect(again.abilities().span == first.span && again.abilities().anchors == first.anchors &&
               !again.abilities().underSea,
           "and off again it is as before");
}

// The small lamps on the old bridges go with them: no glow in the air over a
// gap, and no train wakes one.
void checkSeaLamps()
{
    JourneyGame intact, broken;
    JourneyMap::begin(intact, land());
    JourneyMap::begin(broken, land(), RealmRails::WEATHERED);
    const int all = static_cast<int>(intact.seaLamps().size());
    const int gone = static_cast<int>(
        std::count_if(intact.seaLamps().begin(), intact.seaLamps().end(),
                      [](const JourneyGame::SeaLamp &lamp) { return lamp.gap != 0; }));
    expect(gone > 0 && intact.seaLampsStanding() == all && broken.seaLampsStanding() == all - gone,
           "only those on the bridges are gone");
    broken.era().setRepaired(RealmRails::HARBOUR_BRIDGE, true);
    expect(broken.seaLampsStanding() == all - gone, "the player's own bridge does not bring them");
    broken.era().setRepaired(RealmRails::HARBOUR_BRIDGE, false);

    // the whole map from far above, so that every light is in the picture
    TransformGizmo::Camera camera{};
    for (int i = 0; i < 4; ++i)
        camera.projection[5 * i] = camera.view[5 * i] = 1.0;
    camera.projection[0] = camera.projection[5] = camera.projection[10] = 1.0e-4;
    camera.viewport[2] = 640;
    camera.viewport[3] = 480;
    PlayerController player;
    DroneBuilder drone;
    RailLedger ledger;
    ExpeditionCutscene none;
    RailNetwork::Plan plan;
    JourneyHud hud;
    hud.reset();
    std::vector<ui::Vertex> flash;
    EditOverlay::Painter close(camera, flash);
    JourneyHud::glow(close, Pnt3f(0, 0, 0), 12000.f, 1.f, 1.f, 1.f, 1.f);
    expect(!flash.empty() && std::all_of(flash.begin(), flash.end(),
                                         [](const ui::Vertex &v) {
                                             return fabsf(v.x - 320.f) < 80.f &&
                                                    fabsf(v.y - 240.f) < 80.f;
                                         }),
           "a close lamp cannot fill the screen");
    const auto drawn = [&](unsigned int breaks) {
        JourneyHud::View view{broken, player, drone, ledger, none, plan};
        view.camera = &camera;
        view.bridgeBreaks = breaks;
        std::vector<ui::Vertex> shapes;
        EditOverlay::Painter painter(camera, shapes);
        hud.paint(painter, view);
        return shapes.size();
    };
    const size_t whole = drawn(0), harbour = drawn(1u << RealmRails::HARBOUR_BRIDGE),
                 weathered = drawn(Archipelago::kWeathered);
    std::printf("%d of %d sea lamps are gone with their bridges, %d of %d triangles\n", gone, all,
                static_cast<int>(whole - weathered) / 3, static_cast<int>(whole) / 3);
    expect(harbour < whole && weathered < harbour, "nor does anything glow where they were");
}

//************************************************************************
//
// * What is written
//========================================================================
// The cards of the first steps.
void checkLessons()
{
    const auto run = [](JourneyTutorial &lesson, float seconds) {
        for (float t = 0.0f; t < seconds; t += kFrame)
            lesson.advance(kFrame);
    };
    JourneyTutorial lesson;
    expect(lesson.on() && lesson.strength() == 0.0f, "the first card is still to come");
    run(lesson, 1.0f);
    expect(lesson.strength() > 0.99f && lesson.shown() == JourneyTutorial::Drive, "there it is");
    run(lesson, 60.0f);
    expect(lesson.step() == JourneyTutorial::Drive, "it waits until that is done");
    lesson.did(JourneyTutorial::Drive);
    lesson.advance(kFrame);
    lesson.advance(0.2f);
    expect(lesson.step() == JourneyTutorial::Explore && lesson.shown() == JourneyTutorial::Drive &&
               lesson.strength() > 0.0f && lesson.strength() < 1.0f,
           "done, it fades");
    run(lesson, 1.5f);
    expect(lesson.shown() == JourneyTutorial::Explore && lesson.strength() > 0.99f, "to the next");
    // (rails before the first step on foot)
    lesson.did(JourneyTutorial::Build);
    run(lesson, 10.0f);
    expect(lesson.step() == JourneyTutorial::Explore, "in their order");
    lesson.did(JourneyTutorial::Explore);
    run(lesson, 6.0f);
    expect(lesson.shown() == JourneyTutorial::World, "what was done before counts");
    run(lesson, JourneyTutorial::kReads + 1.0f);
    expect(lesson.shown() == JourneyTutorial::Hands, "that one goes once it is read");
    lesson.start(JourneyTutorial::World);
    lesson.did(JourneyTutorial::World);
    run(lesson, 3.0f);
    expect(lesson.shown() == JourneyTutorial::Hands, "or the map was looked at");
    run(lesson, 20.0f);
    expect(lesson.on(), "the last one stays for a while");
    lesson.did(JourneyTutorial::Hands);
    run(lesson, 1.0f);
    expect(!lesson.on() && lesson.strength() == 0.0f, "until something was worked by hand");
    lesson.start(JourneyTutorial::Drive);
    run(lesson, 1.0f);
    lesson.dismiss();
    expect(!lesson.on() && lesson.strength() > 0.0f, "put away, it fades");
    run(lesson, 1.0f);
    expect(lesson.strength() == 0.0f, "and is gone");
    lesson.start(99);
    expect(!lesson.on() && lesson.strength() == 0.0f, "whatever a file says");

    JourneyGame game, again;
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    expect(game.taught() < 0 && game.save().find("taught") == std::string::npos,
           "a journey from before them says nothing");
    game.setTaught(2);
    JourneyMap::begin(again, land(), JourneyMap::networkOf(game.save()));
    expect(again.load(game.save()) && again.taught() == 2, "kept with the journey");
}

void checkHud()
{
    JourneyGame intact, game, done;
    JourneyMap::begin(intact, land());
    JourneyMap::begin(game, land(), RealmRails::WEATHERED);
    everybody(done);
    PlayerController player;
    DroneBuilder drone;
    RailLedger ledger;
    ExpeditionCutscene none, intro;
    JourneyGame riding;
    intro.intro(riding, land());
    for (float t = 0.0f; t < 74.0f; t += kFrame)
        intro.advance(riding, kFrame);
    intro.hold(true);
    intro.advance(riding, 0.3f);
    RailNetwork::Plan plan;
    plan.why = "Under the sea: Lv.2 Watertight Subsea rails";

    int widest = 0, screens = 0;
    bool fits = true, says = true;
    JourneyHud hud; // (one for all: a reset keeps its map of the land, which takes a while)
    for (JourneyGame *const each : {&intact, &game, &done, &riding})
        for (const JourneyMode mode :
             {JourneyMode::Ride, JourneyMode::Foot, JourneyMode::Drone, JourneyMode::Look})
            for (int more = 0; more < 8; ++more)
            {
                const bool scene = each == &riding;
                if (scene && mode != JourneyMode::Ride)
                    continue;
                hud.reset();
                hud.announce("The whole archipelago is connected again",
                             "Everything is yours to build with.  The train stays");
                hud.caption(JourneyHud::ANSWERED);
                hud.say("The rails go on from here.  [Tab]  The drone builds elsewhere", 60.0f);
                hud.card("Station stamp: The Sunken Beach", "a little more span");
                for (int i = 0; i < 40; ++i)
                    hud.advance(0.05f);
                JourneyHud::View view{*each, player, drone, ledger, scene ? intro : none, plan};
                view.mode = mode;
                view.afoot = mode == JourneyMode::Foot || (more & 1) != 0;
                view.builds = mode == JourneyMode::Foot || mode == JourneyMode::Drone;
                view.chooses = mode == JourneyMode::Drone || (more & 2) != 0;
                view.planting = mode == JourneyMode::Foot && (more & 2) != 0;
                view.watch = (more & 4) != 0;
                view.map = more == 7;
                view.byRails = (more & 2) != 0;
                view.from.anchor = (more & 2) != 0 ? each->net().anchors()[0].id : -1;
                view.over.anchor = (more & 1) != 0 ? each->net().anchors()[1].id : -1;
                view.unfit = "No anchors left: take some away elsewhere";
                view.raise = 80.0f;
                view.measured = true;
                view.driven = view.onFootFor = more < 4 ? 1.0f : 1000.0f;
                view.byHand = more;
                view.bars = 1.0f;
                JourneyTutorial lesson;
                lesson.start(more % JourneyTutorial::Done);
                lesson.advance(1.0f);
                view.lesson = &lesson;
                ui::Gui gui;
                gui.beginFrame(640, 480);
                hud.layOut(gui, view);
                if (view.map && !scene && mode == JourneyMode::Ride)
                {
                    std::vector<ui::Quad> labels;
                    for (const ui::Quad &q : gui.quads())
                        if (q.color.a == 175 && q.color.r == 12)
                        {
                            for (const ui::Quad &r : labels)
                                fits = fits && (q.x1 <= r.x0 || r.x1 <= q.x0 || q.y1 <= r.y0 ||
                                                r.y1 <= q.y0);
                            labels.push_back(q);
                        }
                    expect(labels.size() == Realm::REGIONS,
                           "one label per region on the small map");
                }
                std::vector<ui::Vertex> shapes;
                ui::triangles(gui, shapes);
                says = says && !shapes.empty();
                bool inside = true;
                for (const ui::Vertex &v : shapes)
                    inside =
                        inside && v.x >= -1.0f && v.x <= 641.0f && v.y >= -1.0f && v.y <= 481.0f;
                if (!inside)
                    std::printf("  over the edge: mode %d, %d\n", static_cast<int>(mode), more);
                fits = fits && inside;
                for (const std::string &line : JourneyHud::wrapped(JourneyHud::help(view), 300))
                    widest = (std::max)(widest, ui::PixelFont::textWidth(line));
                ++screens;
            }
    // the map's two lines under it, at every height a window can have
    bool apart = true;
    int legends = 0;
    for (int height = 480; height <= 2400; height += 6)
    {
        JourneyHud::View view{game, player, drone, ledger, none, plan};
        view.map = true;
        ui::Gui gui;
        gui.beginFrame(height * 16 / 9, height);
        hud.layOut(gui, view);
        // (quads are in the window's pixels)
        const int foot = height, line = 12 * height / gui.height();
        int counts = 0, legend = foot; // the one's lower edge, the other's upper
        for (const ui::Quad &q : gui.quads())
            if (q.color.r == 236 && q.color.g == 230 && q.color.b == 214)
                counts = (std::max)(counts, static_cast<int>(q.y1));
            else if (q.color.r == 255 && q.color.g == 255 && q.color.b == 255 &&
                     q.y0 >= static_cast<float>(foot - line - 1))
                legend = (std::min)(legend, static_cast<int>(q.y0));
        legends += legend < foot;
        apart = apart && counts > 0 && counts <= legend;
    }
    expect(apart && legends > 0, "the map's counts and its legend never lie on one another");
    std::printf("%d screens of 320 x 240, the widest line of help %d\n", screens, widest);
    expect(says, "each says something");
    expect(fits && widest <= 300, "nothing goes over the edge of the smallest window");
}
} // namespace

int main()
{
    const Pnt3f there = checkIntro();
    checkSkip(there);
    checkStops();
    checkEchoes();
    checkFinale();
    checkLights();
    checkOnFoot();
    checkKept();
    checkAutoRide();
    checkUnmanned();
    checkSandbox();
    checkSeaLamps();
    checkLessons();
    checkHud();
    if (failures)
        std::printf("%d failures\n", failures);
    else
        std::printf("ExpeditionPlayCheck passed\n");
    return failures ? 1 : 0;
}
