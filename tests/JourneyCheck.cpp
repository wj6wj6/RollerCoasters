// The first journey of Light the Archipelago without a window (RailNetwork,
// JourneyGame): the line grows towards where it is pointed, with rails a
// train can take; it is taken away again as it was; the slopes make the
// train's speed and the speed its light; the lighthouse keeps what it gets;
// and a simple player gets there over the real islands.
#include "Archipelago.h"
#include "JourneyGame.h"
#include "JourneyMap.h"
#include "JourneySound.h"
#include "LandGrid.h"
#include "TourAudio.h"
#include "TrackRenderer.H"
#include "TrackSampling.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    if (!ok)
    {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

float flat(const Pnt3f &a, const Pnt3f &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

RailNetwork::Spot on(int anchor)
{
    RailNetwork::Spot spot;
    spot.anchor = anchor;
    return spot;
}

RailNetwork::Land overSea()
{
    RailNetwork::Land sea;
    sea.ground = [](float, float) { return -40.0f; };
    sea.builtUp = [](float, float, float) { return false; };
    return sea;
}

RailNetwork::Land over(const Archipelago &isles)
{
    RailNetwork::Land land;
    land.ground = [&isles](float x, float z) { return isles.ground(x, z); };
    land.builtUp = [&isles](float x, float y, float z) { return isles.builtUp(x, y, z); };
    return land;
}

void pass(JourneyGame &game, float seconds)
{
    for (float t = 0.0f; t < seconds; t += 0.05f)
        game.advance(0.05f);
}

// An old line out in the sea, broken off at both ends, with a fork and a halt:
// joined at its beginning or in its middle, and let go of again.
void checkOldLine()
{
    JourneyGame game;
    JourneyMap::begin(game, overSea());
    const size_t before = game.net().edges().size();
    expect(game.hasOld() && !game.joined() && before == 6, "it stands apart");
    const RailNetwork::Plan bridge = JourneyMap::nextPiece(game);
    expect(bridge.ok() && bridge.to.anchor == game.oldBegins(), "first of all the bridge");
    expect(game.lay(bridge) == game.oldBegins() && game.joined(), "joined");
    expect(!game.undo() && !game.joined() && !game.redo() && game.joined(),
           "undone and done again");
    expect(!game.undo() && game.undo() != nullptr && game.pieces() == 0, "as it was");
    // into the middle of the way to the halt
    const RailNetwork::Edge *left = nullptr;
    for (const RailNetwork::Edge &edge : game.net().edges())
        if (!left || flat(edge.along(edge.length() * 0.5f).at, game.haltRails()) <
                         flat(left->along(left->length() * 0.5f).at, game.haltRails()))
            left = &edge;
    const RailNetwork::Spot middle = game.net().spotOn(*left, left->length() * 0.5f);
    const RailNetwork::Plan beside = game.net().plan(on(game.railsEnd()), middle);
    expect(beside.ok() && game.lay(beside) >= 0 && game.joined(), "or anywhere else");
    for (const auto &rails : game.net().rails())
    {
        CTrack track;
        for (const Pnt3f &p : rails->points)
            track.points.push_back(ControlPoint(p));
        track.open = true;
        TrackMesh mesh;
        expect(mesh.update(track, TRACK_SPLINE_BSPLINE, false), "a mesh of its own");
        std::vector<std::uint32_t> indices;
        int wood = 0;
        mesh.triangles(indices, wood);
        expect(wood > 0 && indices.size() > static_cast<size_t>(wood), "with sleepers and rails");
        bool whole = true;
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const float *const c = mesh.vertices()[indices[i]].position;
            const float *const d = mesh.vertices()[indices[i + 2]].position;
            whole = whole && std::hypot(c[0] - d[0], c[1] - d[1], c[2] - d[2]) < 40.0f;
        }
        expect(whole, "and nothing between its two ends");
    }
}

// The fork, and the one who waits: nobody who just looks on misses either.
void checkFork()
{
    Archipelago isles;
    const std::atomic<bool> cancel{false};
    expect(isles.prepare(cancel), "the islands are there");
    using Step = JourneyGame::Step;
    for (int side : {1, -1})
    {
        JourneyGame game;
        JourneyMap::begin(game, over(isles));
        game.go();
        pass(game, 12.0f);
        expect(game.standing() && game.step() == Step::Broken, "it stops at the gap");
        expect(!game.turn(1), "no fork yet");
        game.lay(JourneyMap::nextPiece(game));
        expect(game.joined() && game.going(), "the bridge, and it goes on by itself");
        expect(game.route().asks(), "it will ask");
        float hint = 0.0f;
        for (int i = 0; i < 400 && !(i > 20 && game.standing()); ++i)
        {
            game.advance(0.05f);
            hint += game.fork() >= 0.0f ? 0.05f : 0.0f;
        }
        expect(game.standing() && game.step() == Step::Fork, "it waits before the fork");
        expect(hint > 3.0f, "seconds after it was asked");
        if (side < 0)
            expect(game.turn(-1), "left");
        else
            game.go(); // (W: straight on)
        expect(!game.route().asks() && !game.standing(), "and goes at a key");
        const int parts = game.route().fork().anchor;
        for (int i = 0; i < 200 && game.route().fork().anchor == parts; ++i)
            game.advance(0.05f);
        const float halt = flat(game.front().at, game.haltRails());
        if (side > 0)
        {
            float fastest = 0.0f;
            for (int i = 0; i < 300; ++i)
            {
                game.advance(0.05f);
                fastest = std::fmax(fastest, game.speed());
            }
            std::printf("the old hill: %.0f units/s\n", fastest);
            expect(fastest > 38.0f, "the old hill is a ride");
            expect(game.met() == 0.0f && game.haltAwake() > 0.0f, "someone waves meanwhile");
            // round at the end of the old line, and in by the other way: the
            // two ways are a fork from there as well
            const RailRoute::Place end = game.route().place(game.route().length());
            game.lay(game.net().plan(on(game.railsEnd()),
                                     Pnt3f(end.at.x + 90.0f * end.forward.x, RailNetwork::kSea,
                                           end.at.z + 90.0f * end.forward.z)));
            for (int i = 0; i < 1200 && !(i > 20 && game.standing()); ++i)
                game.advance(0.05f);
            expect(game.standing() && game.turnRound(), "round it goes");
            expect(game.route().asks(), "it has not been told at this side of the old line");
            expect(game.turn(1), "and the other way");
            game.go();
        }
        expect(halt > 20.0f, "it was not there yet");
        for (int i = 0; i < 800 && game.met() == 0.0f; ++i)
            game.advance(0.05f);
        expect(game.meeting() && game.step() == Step::Meet, "it stops at the halt by itself");
        expect(!game.turnRound(), "not while they get on");
        game.go(); // (too early is not lost)
        pass(game, JourneyGame::kSits + 0.2f);
        expect(game.aboard(), "they get on");
        pass(game, 1.5f);
        expect(game.going() && game.speed() > 1.0f, "and off");
        pass(game, 5.0f);
        const float bright = game.light();
        expect(bright > 0.2f, "a light again");
        game.brake();
        pass(game, 4.0f);
        expect(game.light() > bright - 0.24f, "that they mind");
        expect(game.wake().circles[3][2] > 50.0f, "their halt stays awake");
    }
    {
        JourneyGame moving;
        JourneyMap::begin(moving, overSea());
        moving.go();
        pass(moving, 1.5f);
        const RailRoute::Place was = moving.front();
        expect(moving.turnRound() && moving.speed() > 0.0f, "asked to turn while it moves");
        for (int i = 0; i < 400 && !moving.going(); ++i)
            moving.advance(0.05f);
        const RailRoute::Place now = moving.front();
        expect(moving.going() &&
                   now.forward.x * was.forward.x + now.forward.z * was.forward.z < -0.5f,
               "it stops, turns and drives on");
    }
    // an old line without a halt is ridden past, whichever way
    JourneyGame game;
    JourneyMap::begin(game, overSea());
    JourneyGame::Old old;
    old.fork = 6;
    old.join = 18;
    for (int i = 0; i < 26; ++i)
    {
        const float t = std::fmin(1.0f, std::fmax(0.0f, static_cast<float>(i - 6) / 12.0f));
        const float x = -300.0f - 10.0f * static_cast<float>(i);
        old.ways[0].emplace_back(x, RailNetwork::kSea, 900.0f);
        old.ways[1].emplace_back(x, RailNetwork::kSea,
                                 900.0f - 12.0f * (1.0f - std::cos(6.2831853f * t)));
    }
    JourneyGame other;
    other.start(overSea(), Pnt3f(-100, 11, 900), 3.14159f, 110.0f, Pnt3f(0, 100, 0));
    other.setOld(old, Pnt3f(), 0);
    other.lay(other.net().plan(on(other.railsEnd()), on(other.oldBegins())));
    expect(other.joined() && other.turn(-1), "joined, and to the left");
    other.go();
    for (int i = 0; i < 1200 && !(i > 20 && other.standing()); ++i)
        other.advance(0.05f);
    expect(!other.hasHalt() && flat(other.front().at, old.ways[0].back()) < 3.0f,
           "with nobody there it goes on");
}

void checkTrain()
{
    for (bool hill : {false, true})
    {
        JourneyGame game;
        game.start(overSea(), Pnt3f(0, 11, 0), 0.0f, 110.0f, Pnt3f(560, 100, 60));
        expect(game.step() == JourneyGame::Step::Start, "first: W");
        for (int i = 0; i < 100; ++i)
            game.advance(0.1f);
        expect(game.standing() && game.light() == 0.0f, "it waits");
        game.go();
        for (int i = 0; i < 200; ++i)
            game.advance(0.1f);
        expect(game.standing() && flat(game.front().at, Pnt3f(110, 7, 0)) < 2.0f,
               "it stops where the rails end");
        expect(game.step() == JourneyGame::Step::Lay, "then: lay");
        const auto lay = [&](float x, float y) {
            const RailNetwork::Plan plan = game.net().plan(on(game.railsEnd()), Pnt3f(x, y, 0));
            expect(plan.ok(), "straight on is free");
            return game.lay(plan);
        };
        const int first = lay(280, 7);
        expect(game.going(), "it goes on by itself");
        expect(game.removeAnchor(first) == nullptr && game.pieces() == 0, "taken away again");
        lay(280, 7);
        if (hill)
            lay(385, 49);
        lay(475, 7);
        lay(600, 7);
        game.go();
        bool asks = false; // for more light
        float fastest = 0.0f, brightest = 0.0f, slowest = 1.0e9f;
        for (int i = 0; i < 900 && !(i > 20 && game.standing()); ++i)
        {
            game.advance(0.1f);
            asks = asks || game.step() == JourneyGame::Step::Faster;
            fastest = std::fmax(fastest, game.speed());
            brightest = std::fmax(brightest, game.light());
            if (i > 30 && game.distance() < game.route().length() - 60.0f)
                slowest = std::fmin(slowest, game.speed());
        }
        std::printf("%s: %.0f units/s at most, %.0f up the slope, light %.2f, lamp %.2f\n",
                    hill ? "with a hill" : "level", fastest, slowest, brightest, game.landmark());
        expect(game.standing(), "it gets to the end");
        expect(game.removeAnchor(game.railsEnd()) != nullptr && game.undo() != nullptr,
               "what it stands on stays");
        if (hill)
        {
            expect(fastest > 38.0f && brightest > 0.75f, "a hill makes it fast and bright");
            expect(slowest >= JourneyGame::kCreep - 1.0f, "and does not stop it");
            for (int i = 0; i < 100; ++i)
                game.advance(0.1f);
            expect(game.lit(), "one hill lights the lighthouse");
            expect(game.wake().circles[2][2] > 300.0f, "and its light goes out over the sea");
        }
        else
        {
            for (int i = 0; i < 60; ++i)
                game.advance(0.1f);
            expect(game.landmark() > 0.25f && game.landmark() < 0.95f, "level: a part of it");
            expect(asks, "and it asks for more");
            const float kept = game.landmark();
            for (int trips = 0; trips < 8 && !game.lit(); ++trips)
            {
                expect(game.turnRound(), "round, and once more");
                game.go();
                for (int i = 0; i < 400; ++i)
                    game.advance(0.1f);
                expect(game.landmark() >= kept, "it keeps what it got");
            }
            expect(game.lit(), "and a few slow rides light it as well");
        }
    }
}

// Over the real islands, pointing at the lighthouse from as far as it goes.
void checkJourney()
{
    Archipelago isles;
    isles.begin();
    std::atomic<bool> cancel{false};
    expect(isles.prepare(cancel), "the islands are there");
    JourneyGame game;
    const RailNetwork::Land land = over(isles);
    JourneyMap::begin(game, land);

    // a way through the lighthouse island and its trees, and it put back
    const Land::Grid &grid = isles.isle(Archipelago::STORM).grid();
    const std::vector<unsigned char> block = grid.block, plant = grid.plant, sky = grid.sky,
                                     level = grid.level, warm = grid.warm, cool = grid.cool;
    std::vector<float> way;
    const float x0 = Archipelago::middleX(Archipelago::STORM);
    const float z0 = Archipelago::middleZ(Archipelago::STORM);
    for (int i = 0; i < 160; ++i)
        way.insert(way.end(), {x0 + 80.0f - static_cast<float>(i), 12.0f, z0 - 60.0f});
    const Archipelago::Cleared cleared = isles.carve(way);
    expect(!cleared.empty() && grid.block != block, "a way is cleared through the hills");
    isles.restore(cleared);
    expect(grid.block == block && grid.plant == plant && grid.sky == sky && grid.level == level &&
               grid.warm == warm && grid.cool == cool,
           "and put back as it was");
    // All of it, by one who always goes to what is nearest.
    std::set<int> stood; // the rails the land made way for
    const auto stand = [&stood](const RailNetwork &net, Archipelago &on) {
        for (const auto &rails : net.rails())
            if (stood.insert(rails->id).second)
                on.carve(rails->path());
    };
    game.go();
    float seconds = 0.0f, waited = 0.0f, firstLamp = 0.0f, slowest = 0.0f;
    std::string half;
    std::set<int> isle;
    for (; seconds < 1200.0f && !(game.allLit() && game.found() > 22); seconds += 0.1f)
    {
        const float ahead = game.route().length() - game.distance();
        if (game.railsEnd() >= 0 && ahead < 40.0f + 3.0f * std::fmax(0.0f, game.speed()) &&
            !game.meeting())
        {
            const auto from = std::chrono::steady_clock::now();
            const RailNetwork::Plan plan = JourneyMap::nextPiece(game);
            if (!plan.ok())
            {
                std::printf("piece %d: %s\n", game.pieces(), plan.why ? plan.why : "?");
                expect(false, "there is always a way on");
                break;
            }
            game.lay(plan);
            stand(game.net(), isles);
            slowest = std::fmax(
                slowest,
                std::chrono::duration<float>(std::chrono::steady_clock::now() - from).count());
        }
        if (game.step() == JourneyGame::Step::Fork && game.route().asks())
            game.turn(-1);
        if (game.meeting())
            game.go();
        game.advance(0.1f);
        waited += game.standing() ? 0.1f : 0.0f;
        if (const int came = game.newIsle())
            isle.insert(came);
        if (firstLamp <= 0.0f && game.beaconsLit() > 0)
            firstLamp = seconds;
        if (half.empty() && game.beaconsLit() == 2)
        {
            half = game.save();
            // the same journey again, from what was kept
            Archipelago others;
            expect(others.prepare(cancel), "other islands");
            JourneyGame again;
            JourneyMap::begin(again, over(others));
            expect(!again.load("something else"), "only what is one of its own");
            expect(again.load(half), "kept");
            expect(again.pieces() == game.pieces() &&
                       std::fabs(again.laidLength() - game.laidLength()) < 0.01f &&
                       again.railsEnd() == game.railsEnd() &&
                       again.net().save() == game.net().save(),
                   "with the same rails");
            expect(flat(again.front().at, game.front().at) < 0.05f && again.standing() &&
                       again.front().forward.x * game.front().forward.x > -0.01f,
                   "the train where it was");
            expect(again.beaconsLit() == 2 && again.found() == game.found() &&
                       again.friends() == game.friends() && again.aboard() == game.aboard() &&
                       again.seaLampsLit() == game.seaLampsLit() &&
                       std::fabs(again.map().share(-1) - game.map().share(-1)) < 0.02f,
                   "and what it lit and found");
            // one from before there were anchors: all but the rails
            JourneyGame old;
            JourneyMap::begin(old, over(others));
            expect(old.load("archipelago 1\npiece 0 1 2 3 0\ntrain 500 60 1\nway 1 1\nfound The "
                            "Watermill\nhalt 1 1 0\n") &&
                       old.startsOver() && old.pieces() == 0 && old.aboard() && !old.begun(),
                   "an older one: new rails");
        }
    }
    std::printf(
        "%d of %d lamps, %d of %d places, %d islands, %.0f%% awake: %d pieces, %.0f units, "
        "%.0f s (the first lamp at %.0f s, %.0f s of it standing); a piece %.0f ms at most\n",
        game.beaconsLit(), static_cast<int>(game.beacons().size()), game.found(),
        static_cast<int>(game.finds().size()), static_cast<int>(isle.size()),
        100.0f * game.map().share(-1), game.pieces(), game.laidLength(), seconds, firstLamp, waited,
        1000.0f * slowest);
    expect(game.allLit() && game.found() > 22 && isle.size() == 5, "all of it can be reached");
    expect(!half.empty(), "kept half way");
    const float awake = game.map().share(-1);
    expect(awake > 0.7f && game.hour() > 7.0f, "and the islands are awake");
    // all of it taken back, as far as the train lets go
    int taken = 0;
    while (!game.undo())
        ++taken;
    expect(taken > 0 && game.map().share(-1) == awake, "what is awake stays");
}

// Someone who looks here and there and lays what the ghost shows: hardly ever
// is there nothing to lay, and never whichever way they look.
void checkWanderer()
{
    Archipelago isles;
    const std::atomic<bool> cancel{false};
    expect(isles.prepare(cancel), "the islands are there");
    const RailNetwork::Land land = over(isles);
    int looks = 0, refused = 0, stuck = 0;
    float longest = 0.0f, steepest = 0.0f;
    unsigned int dice = 7u;
    const auto roll = [&dice] {
        dice = dice * 1103515245u + 12345u;
        return static_cast<float>(dice >> 16 & 0x7fffu) / 32767.0f;
    };
    for (int walk = 0; walk < 8; ++walk)
    {
        JourneyGame game;
        JourneyMap::begin(game, land);
        RailNetwork net = game.net();
        int end = game.railsEnd();
        for (int piece = 0; piece < 45; ++piece)
        {
            bool laid = false;
            for (int look = 0; look < 12 && !laid; ++look)
            {
                const RailNetwork::Anchor from = *net.anchor(end);
                // (on, away from its rails)
                const float side = -net.ports(end)[0].side;
                const float way = std::atan2(side * from.way.z, side * from.way.x) +
                                  2.4f * (roll() - 0.5f) +
                                  (look > 5 ? 0.5236f * static_cast<float>(look) : 0.0f);
                const float reach = 120.0f + 120.0f * roll();
                const auto start = std::chrono::steady_clock::now();
                const RailNetwork::Plan plan = net.planAbout(
                    on(end),
                    Pnt3f(from.at.x + reach * std::cos(way), 0, from.at.z + reach * std::sin(way)),
                    roll() > 0.8f ? 30.0f : 0.0f);
                longest = std::fmax(
                    longest,
                    std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
                ++looks;
                refused += plan.ok() ? 0 : 1;
                laid = plan.ok();
                if (laid)
                {
                    steepest = std::fmax(steepest, plan.steepest);
                    end = net.add(plan);
                }
            }
            if (!laid)
            {
                ++stuck;
                break;
            }
        }
    }
    std::printf("a wanderer: %d looks, %d refused, stuck %d times, %.0f ms at most, slope %.2f\n",
                looks, refused, stuck, 1000.0f * longest, steepest);
    expect(stuck == 0, "there is always a way on");
    expect(refused * 8 < looks, "and mostly where they look");
}

// The pieces round the camera: asked for, held, and let go of again.
void checkPieces()
{
    Archipelago isles;
    const std::atomic<bool> cancelled{true}, cancel{false};
    expect(!isles.prepare(cancelled) && !isles.ready(), "left while it loads: not ready");
    expect(isles.prepare(cancel) && isles.ready(), "and then after all");
    std::set<int> held;
    std::vector<int> shown, dropped;
    std::vector<Archipelago::Mesh> taken;
    const auto holds = [&](int number) { return held.count(number) != 0; };
    const auto none = [](int) { return false; };
    // (what is near the first island's middle, however long it takes)
    const float here[3] = {0.0f, 20.0f, 0.0f};
    for (int quiet = 0, i = 0; quiet < 50 && i < 6000; ++i)
    {
        taken.clear();
        isles.take(taken, 16);
        for (const Archipelago::Mesh &mesh : taken)
            held.insert(mesh.number);
        quiet = taken.empty() && !held.empty() ? quiet + 1 : 0;
        isles.choose(here, holds, none, shown, dropped);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const size_t most = held.size();
    expect(most > 20 && dropped.empty(), "the blocks near by are there");
    // one jump to where nothing of it is near
    const float there[3] = {-2500.0f, 20.0f, -600.0f};
    isles.choose(there, holds, [](int) { return true; }, shown, dropped);
    for (int number : dropped)
        held.erase(number);
    std::printf("%d pieces held, %d after a jump\n", static_cast<int>(most),
                static_cast<int>(held.size()));
    // (but the great lamps, which are always whole)
    expect(held.size() < 70, "and let go of after a jump");
}

// What it sounds like: never out of range, and a bell only rings once.
void checkSound()
{
    std::vector<std::int16_t> block(static_cast<size_t>(TourAudio::frames) * 2);
    const double each = static_cast<double>(TourAudio::frames) / TourAudio::rate;
    double at = 0.0;
    const auto loudest = [&](double seconds) {
        int most = 0;
        for (const double end = at + seconds; at < end; at += each)
        {
            JourneySound::render(at, block.data());
            for (std::int16_t v : block)
                most = (std::max)(most, std::abs(static_cast<int>(v)));
        }
        return most;
    };
    const int before = loudest(1.0);
    JourneySound::start();
    const int quiet = loudest(1.0);
    expect(before <= quiet + 200, "no bell before anything rings");
    JourneySound::ring(JourneySound::Bell::Lit);
    const int bells = loudest(1.0);
    std::printf("sound: %d at rest, %d with the bells\n", quiet, bells);
    expect(bells > quiet + 1000 && bells < 32700, "the lighthouse's bells are heard");
    JourneySound::start();
    expect(loudest(1.0) <= quiet + 200, "a new journey starts without them");
    JourneySound::ring(JourneySound::Bell::Lit);
    at += 5.0; // (muted meanwhile)
    expect(loudest(1.0) < bells - 1000, "nor does what rang while it was muted");
    JourneySound::set({1.0e6f, 1.0f, true});
    expect(loudest(3.0) < 32700, "no speed is too much for it");
}
} // namespace

int main()
{
    checkOldLine();
    checkFork();
    checkTrain();
    checkJourney();
    checkWanderer();
    checkPieces();
    checkSound();
    if (failures)
        std::printf("%d failures\n", failures);
    else
        std::printf("JourneyCheck passed\n");
    return failures ? 1 : 0;
}
