// The first journey of Light the Archipelago without a window (JourneyLine,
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

// The steepest slope, the tightest bend (its radius) and the lowest rail
struct Shape
{
    float steepest = 0.0f, tightest = 1.0e9f, lowest = 1.0e9f, highest = -1.0e9f;
};
Shape shapeOf(const JourneyLine &line, float from)
{
    Shape shape;
    for (float s = from; s + 2.0f < line.length(); s += 2.0f)
    {
        const JourneyLine::Place a = line.place(s), b = line.place(s + 2.0f);
        shape.steepest = std::fmax(shape.steepest, std::fabs(a.forward.y));
        shape.lowest = std::fmin(shape.lowest, a.at.y);
        shape.highest = std::fmax(shape.highest, a.at.y);
        const float turn = std::fabs(std::remainder(std::atan2(b.forward.z, b.forward.x) -
                                                        std::atan2(a.forward.z, a.forward.x),
                                                    6.2831853f));
        if (turn > 1.0e-3f)
            shape.tightest = std::fmin(shape.tightest, 2.0f / turn);
    }
    return shape;
}

void checkLine()
{
    JourneyLine::Land sea;
    sea.ground = [](float, float) { return -40.0f; };
    sea.builtUp = [](float x, float, float z) { return std::hypot(x - 300.0f, z) < 10.0f; };
    JourneyLine line;
    line.start(sea, Pnt3f(0, 11, 0), 0.0f, 110.0f, {{Pnt3f(600, 15, 200), "Old Station"}});
    expect(std::fabs(line.length() - 110.0f) < 2.0f && line.pieces() == 0, "the first line");
    expect(line.track().open && line.track().firstU() == 1.0f, "it has two ends");
    expect(!line.removeLast(), "the first line stays");

    // Every way round, near and far: a bend it can take or a reason.
    int laid = 0;
    for (int a = -17; a <= 18; ++a)
        for (float r : {20.0f, 60.0f, 120.0f, 250.0f, 700.0f})
            for (JourneyLine::Part part : {JourneyLine::Part::Rails, JourneyLine::Part::Hill})
            {
                JourneyLine one = line;
                const float angle = static_cast<float>(a) * 0.17453f;
                const Pnt3f end = one.end();
                const Pnt3f target(end.x + r * std::cos(angle), 0, end.z + r * std::sin(angle));
                const JourneyLine::Plan plan = one.plan(part, target);
                expect(!plan.middle.empty(), "a plan has a picture");
                expect(plan.ok() || plan.why, "or a reason");
                if (!plan.ok())
                    continue;
                ++laid;
                const float before = one.length();
                one.add(plan);
                const Shape shape = shapeOf(one, before - 10.0f);
                expect(one.length() - before < JourneyLine::kReach + 40.0f, "not too long");
                expect(shape.tightest > 28.0f, "a bend the train can take");
                expect(shape.steepest < (part == JourneyLine::Part::Hill ? 0.80f : 0.30f),
                       "a slope the train can take");
                expect(shape.lowest > 4.0f, "over the sea");
                if (part == JourneyLine::Part::Hill)
                    expect(shape.highest > 42.0f, "a Hill is high");
                else if (plan.length < 255.0f && r > 60.0f && std::abs(a) < 9)
                    expect(flat(one.end(), target) < 6.0f, "it ends where it was pointed");
                // and away again
                expect(one.removeLast(), "taken away");
                expect(std::fabs(one.length() - before) < 0.2f &&
                           flat(one.end(), line.end()) < 0.05f,
                       "the line is as it was");
            }
    std::printf("%d of 360 plans laid\n", laid);
    expect(laid >= 280, "nearly everywhere can be reached");

    // what is in the way
    expect(!line.plan(JourneyLine::Part::Rails, Pnt3f(330, 0, 0)).ok(), "not through a tower");
    // into the station
    JourneyLine two = line;
    two.add(two.plan(JourneyLine::Part::Rails, Pnt3f(300, 0, 120)));
    two.add(two.plan(JourneyLine::Part::Rails, Pnt3f(480, 0, 170)));
    const JourneyLine::Plan last = two.plan(JourneyLine::Part::Rails, Pnt3f(585, 0, 215));
    expect(last.ok() && last.station == 0, "a station near by is where it goes");
    two.add(last);
    expect(flat(two.end(), Pnt3f(600, 15, 200)) < 1.0f && std::fabs(two.end().y - 15.0f) < 0.6f &&
               two.endStation() == 0,
           "it ends in the station, level with it");
    // round and into itself
    JourneyLine three = line;
    for (int i = 0; i < 6; ++i)
    {
        const Pnt3f at = three.end(), on = three.endForward();
        const JourneyLine::Plan plan =
            three.plan(JourneyLine::Part::Rails,
                       Pnt3f(at.x + on.x * 20 - on.z * 90, 0, at.z + on.z * 20 + on.x * 90));
        if (!plan.ok())
        {
            expect(i > 1, "a circle's first pieces are free");
            break;
        }
        three.add(plan);
        expect(i < 5, "not through its own rails");
    }
    // the rails and the trestles take a track with two ends
    const auto samples = sampleTrackAdaptive(two.track(), TRACK_SPLINE_BSPLINE);
    expect(!samples.empty() && std::fabs(samples.back().distance - two.length()) < 2.0f &&
               flat(samples.back().position, two.end()) < 0.1f,
           "its rails end where it does");
}

// An old line out in the sea, broken off at both ends, with a fork: joined by
// pointing anywhere at it, gone along either way, and let go of again.
void checkOldLine()
{
    JourneyLine::Land sea;
    sea.ground = [](float, float) { return -40.0f; };
    sea.builtUp = [](float, float, float) { return false; };
    JourneyLine::Old old;
    old.fork = 12;
    old.join = 37;
    for (int i = 0; i < 41; ++i)
    {
        const float x = 200.0f + 10.0f * static_cast<float>(i);
        const float part =
            static_cast<float>(i - old.fork) / static_cast<float>(old.join - old.fork);
        const bool apart = part > 0.0f && part < 1.0f;
        const float out = apart ? 0.5f - 0.5f * std::cos(6.2831853f * part) : 0.0f;
        old.ways[0].emplace_back(x, JourneyLine::kSea + 20.0f * out, 0.0f);
        old.ways[1].emplace_back(x, JourneyLine::kSea, -50.0f * out);
    }
    JourneyLine line;
    line.start(sea, Pnt3f(0, 11, 0), 0.0f, 110.0f, {});
    line.setOld(old);
    expect(line.hasOld() && !line.joined() && line.sidings().size() == 2, "it stands apart");
    // at its end, at its middle, at its other way, past it, a little beside it
    for (const Pnt3f &at : {Pnt3f(200, 0, 0), Pnt3f(350, 0, 10), Pnt3f(445, 0, -50),
                            Pnt3f(900, 0, -60), Pnt3f(195, 0, 25)})
        for (JourneyLine::Part part : {JourneyLine::Part::Rails, JourneyLine::Part::Hill})
        {
            const JourneyLine::Plan plan = line.plan(part, at);
            expect(plan.ok() && plan.joins, "pointed at it, a piece goes into it");
        }
    const JourneyLine::Plan beside = line.plan(JourneyLine::Part::Rails, Pnt3f(170, 0, 90));
    expect(beside.ok() && !beside.joins, "and elsewhere it does not");

    const float before = line.length();
    line.add(line.plan(JourneyLine::Part::Rails, Pnt3f(300, 0, 0)));
    expect(line.joined() && line.pieces() == 1 && line.sidings().size() == 1, "joined");
    expect(flat(line.end(), old.ways[0].back()) < 0.5f, "the line goes on to its end");
    expect(shapeOf(line, before - 20.0f).tightest > 28.0f, "without a kink");
    const std::vector<float> bridge = line.lastPath();
    expect(bridge.size() > 60 && bridge[bridge.size() - 3] < 203.0f, "the bridge is the piece");
    const float right = line.length(), parts = line.forkAt();
    const float u = line.place(line.joinAt() + 20.0f).u;
    const Pnt3f there = line.place(line.joinAt() + 20.0f).at;
    line.setWay(1);
    expect(std::fabs(line.forkAt() - parts) < 0.05f && line.length() > right + 2.0f,
           "the other way");
    expect(flat(line.place(line.distanceAt(u)).at, there) < 0.05f, "with the same points past it");
    expect(line.place(0.5f * (line.forkAt() + line.joinAt())).at.z < -30.0f, "by the other rails");
    expect(line.plan(JourneyLine::Part::Rails, Pnt3f(690, 0, 0)).ok(), "it can be laid on");
    line.add(line.plan(JourneyLine::Part::Rails, Pnt3f(680, 0, 0)));
    line.setWay(0);
    expect(std::fabs(line.lastPieceStart() - right) < 0.2f, "later pieces move along with it");

    // the rails of both ways in one mesh, and no triangle between the two
    CTrack track = line.track();
    TrackMesh mesh;
    mesh.update(track, TRACK_SPLINE_BSPLINE);
    const size_t one = mesh.vertices().size();
    track.sidings = line.sidings();
    expect(mesh.update(track, TRACK_SPLINE_BSPLINE), "more rails are another mesh");
    std::vector<std::uint32_t> indices;
    int wood = 0;
    mesh.triangles(indices, wood);
    expect(mesh.vertices().size() > one && wood > 0, "with the siding's");
    bool whole = true;
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const float *const a = mesh.vertices()[indices[i]].position;
        const float *const b = mesh.vertices()[indices[i + 1]].position;
        const float *const c = mesh.vertices()[indices[i + 2]].position;
        const float x1 = b[0] - a[0], y1 = b[1] - a[1], z1 = b[2] - a[2];
        const float x2 = c[0] - a[0], y2 = c[1] - a[1], z2 = c[2] - a[2];
        const float size = std::hypot(y1 * z2 - z1 * y2, z1 * x2 - x1 * z2, x1 * y2 - y1 * x2);
        whole = whole && (size < 0.02f || std::hypot(x1, y1, z1) < 40.0f);
    }
    expect(whole, "nothing between the two");

    line.removeLast();
    line.removeLast();
    expect(!line.joined() && std::fabs(line.length() - before) < 0.2f && line.sidings().size() == 2,
           "and the bridge taken away again");
}

// An old line without a halt is ridden past, whichever way.
void checkNoHalt()
{
    JourneyLine::Land land;
    land.ground = [](float, float) { return -20.0f; };
    land.builtUp = [](float, float, float) { return false; };
    JourneyGame game;
    JourneyMap::begin(game, land);
    const JourneyLine::Old old = game.line().old();
    game.setOld(old, Pnt3f(), 0);
    game.lay(JourneyMap::nextPiece(game));
    expect(game.line().joined() && game.choose(1), "joined, and to the left");
    game.go();
    for (int i = 0; i < 1200 && game.distance() < game.line().joinAt(); ++i)
        game.advance(0.05f);
    expect(game.distance() >= game.line().joinAt(), "with nobody there it goes on");
}

// The fork, and the one who waits: nobody who just looks on misses either.
void checkFork()
{
    Archipelago isles;
    const std::atomic<bool> cancel{false};
    expect(isles.prepare(cancel), "the islands are there");
    JourneyLine::Land land;
    land.ground = [&isles](float x, float z) { return isles.ground(x, z); };
    land.builtUp = [&isles](float x, float y, float z) { return isles.builtUp(x, y, z); };
    using Step = JourneyGame::Step;
    for (int way = 0; way < 2; ++way)
    {
        JourneyGame game;
        JourneyMap::begin(game, land);
        const auto pass = [&game](float seconds) {
            for (float t = 0.0f; t < seconds; t += 0.05f)
                game.advance(0.05f);
        };
        game.go();
        pass(12.0f);
        expect(game.standing() && game.step(false) == Step::Broken &&
                   game.step(true) == Step::Bridge,
               "it stops at the gap");
        expect(!game.choose(1), "no fork yet");
        game.lay(JourneyMap::nextPiece(game));
        expect(game.line().joined() && game.step(false) == Step::Go, "the bridge: go on");
        expect(game.choose(way) && game.standing(), "chosen far from it, the train stays");
        game.takeAway();
        game.lay(JourneyMap::nextPiece(game));
        expect(!game.chosen() && game.line().way() == 0, "a new bridge asks again");
        game.go();
        float hint = 0.0f;
        for (int i = 0; i < 400 && !(i > 20 && game.standing()); ++i)
        {
            game.advance(0.05f);
            hint += game.fork() >= 0.0f ? 0.05f : 0.0f;
        }
        expect(game.standing() && game.step(false) == Step::Fork, "it waits before the fork");
        expect(hint > 3.0f, "seconds after it was asked");
        const float waits = game.distance();
        if (way == 1)
            expect(game.choose(1), "left");
        else
            game.go(); // (W: straight on)
        expect(game.chosen() && game.line().way() == way && !game.standing(), "and goes at a key");
        pass(3.0f);
        expect(game.distance() > waits + 20.0f && !game.choose(1 - way),
               "not to be changed under the train");
        if (way == 0)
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
            // back for them, and round again without a stop at the fork
            for (int i = 0; i < 1200 && game.distance() > waits - 60.0f; ++i)
            {
                if (game.standing())
                {
                    game.brake();
                    if (game.standing())
                        game.brake();
                }
                game.advance(0.05f);
            }
            expect(game.distance() < waits, "back past the fork");
            expect(game.choose(1), "and the other way");
            game.go();
        }
        for (int i = 0; i < 600 && game.met() == 0.0f; ++i)
            game.advance(0.05f);
        expect(game.meeting() && game.step(false) == Step::Meet, "it stops at the halt by itself");
        game.go(); // (too early is not lost)
        pass(JourneyGame::kSits + 0.2f);
        expect(game.aboard(), "they get on");
        pass(1.5f);
        expect(game.going() && game.speed() > 1.0f, "and off");
        pass(5.0f);
        const float bright = game.light();
        expect(bright > 0.2f, "a light again");
        game.brake();
        pass(4.0f);
        expect(game.light() > bright - 0.24f, "that they mind");
        expect(game.wake().circles[3][2] > 50.0f, "their halt stays awake");
    }
}

void checkTrain()
{
    JourneyLine::Land sea;
    sea.ground = [](float, float) { return -40.0f; };
    sea.builtUp = [](float, float, float) { return false; };
    for (bool hill : {false, true})
    {
        JourneyGame game;
        game.start(sea, Pnt3f(0, 11, 0), 0.0f, 110.0f, {}, Pnt3f(560, 100, 60));
        expect(game.step(false) == JourneyGame::Step::Start, "first: W");
        for (int i = 0; i < 100; ++i)
            game.advance(0.1f);
        expect(game.standing() && game.light() == 0.0f, "it waits");
        game.go();
        for (int i = 0; i < 200; ++i)
            game.advance(0.1f);
        expect(game.standing() && game.distance() > game.line().length() - 2.0f,
               "it stops where the rails end");
        expect(game.step(false) == JourneyGame::Step::Lay &&
                   game.step(true) == JourneyGame::Step::Point,
               "then: B, and point");
        expect(game.keeps() != nullptr, "the first line stays");
        const auto lay = [&](JourneyLine::Part part, float x) {
            const JourneyLine::Plan plan = game.plan(part, Pnt3f(x, 0, 0));
            expect(plan.ok(), "straight on is free");
            game.lay(plan);
        };
        lay(JourneyLine::Part::Rails, 280);
        expect(game.keeps() == nullptr, "a new piece can be taken away");
        lay(hill ? JourneyLine::Part::Hill : JourneyLine::Part::Rails, 475);
        lay(JourneyLine::Part::Rails, 600);
        expect(game.step(false) == JourneyGame::Step::Ride, "then: ride");
        game.go();
        float fastest = 0.0f, brightest = 0.0f, slowest = 1.0e9f;
        for (int i = 0; i < 900 && !(i > 20 && game.standing()); ++i)
        {
            game.advance(0.1f);
            fastest = std::fmax(fastest, game.speed());
            brightest = std::fmax(brightest, game.light());
            if (i > 30 && game.distance() < game.line().length() - 60.0f)
                slowest = std::fmin(slowest, game.speed());
        }
        std::printf("%s: %.0f units/s at most, %.0f up the slope, light %.2f, lamp %.2f\n",
                    hill ? "with a Hill" : "level", fastest, slowest, brightest, game.landmark());
        expect(game.standing(), "it gets to the end");
        if (hill)
        {
            expect(fastest > 38.0f && brightest > 0.75f, "a Hill makes it fast and bright");
            expect(slowest >= JourneyGame::kCreep - 1.0f, "and does not stop it");
            for (int i = 0; i < 100; ++i)
                game.advance(0.1f);
            expect(game.lit() && game.step(false) == JourneyGame::Step::Resting,
                   "one Hill lights the lighthouse");
            expect(game.wake().circles[2][2] > 300.0f, "and its light goes out over the sea");
        }
        else
        {
            for (int i = 0; i < 60; ++i)
                game.advance(0.1f);
            expect(game.landmark() > 0.25f && game.landmark() < 0.95f, "level: a part of it");
            expect(game.step(false) == JourneyGame::Step::Faster, "then: faster");
            const float kept = game.landmark();
            game.brake(); // back, and once more
            for (int i = 0; i < 400; ++i)
                game.advance(0.1f);
            expect(game.landmark() >= kept, "it keeps what it got");
            for (int trips = 0; trips < 3 && !game.lit(); ++trips)
            {
                game.go();
                for (int i = 0; i < 400; ++i)
                    game.advance(0.1f);
                game.brake();
                for (int i = 0; i < 400; ++i)
                    game.advance(0.1f);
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
    JourneyLine::Land land;
    land.ground = [&isles](float x, float z) { return isles.ground(x, z); };
    land.builtUp = [&isles](float x, float y, float z) { return isles.builtUp(x, y, z); };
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
    expect(shapeOf(game.line(), 0.0f).steepest < 0.2f, "the first line is gentle");
    int pieces = 0;
    while (game.line().endStation() < 0 && pieces < 12)
    {
        const JourneyLine::Plan plan = JourneyMap::nextPiece(game);
        if (!plan.ok())
        {
            std::printf("piece %d: %s\n", pieces, plan.why);
            expect(false, "straight for the lighthouse is free");
            break;
        }
        game.lay(plan);
        isles.carve(game.line().lastPath());
        ++pieces;
    }
    expect(game.line().endStation() == 0 && game.reaches(), "it gets to the old station");
    while (game.reaches() && !game.keeps())
    {
        game.takeAway();
        --pieces;
    }
    expect(!game.reaches() && game.step(true) != JourneyGame::Step::Ride,
           "with the last pieces taken away it does not");
    while (game.line().endStation() < 0 && pieces < 12)
    {
        const JourneyLine::Plan plan = JourneyMap::nextPiece(game);
        if (!plan.ok())
            break;
        game.lay(plan);
        ++pieces;
    }
    expect(game.reaches(), "laid again it does");
    game.go();
    float seconds = 0.0f;
    for (; seconds < 200.0f && !game.lit(); seconds += 0.1f)
    {
        if (game.step(false) == JourneyGame::Step::Fork && !game.chosen())
            game.choose(1);
        if (game.meeting())
            game.go();
        game.advance(0.1f);
    }
    std::printf("the journey: %d pieces, %.0f units, %.0f s on the train\n", pieces,
                game.line().length(), seconds);
    std::printf("%d of %d sea lamps on the straight way\n", game.seaLampsLit(),
                static_cast<int>(game.seaLamps().size()));
    expect(game.lit(), "and lights it");
    expect(game.seaLampsLit() >= 3 && game.seaLampsLit() < Archipelago::kSeaLamps,
           "with some of the sea lamps, not all");
    expect(pieces >= 4 && pieces <= 8, "in a few pieces");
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
    const float there[3] = {-1500.0f, 20.0f, 1500.0f};
    isles.choose(there, holds, [](int) { return true; }, shown, dropped);
    for (int number : dropped)
        held.erase(number);
    std::printf("%d pieces held, %d after a jump\n", static_cast<int>(most),
                static_cast<int>(held.size()));
    // (but the lighthouse, which is always whole)
    expect(held.size() < 30, "and let go of after a jump");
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
    checkLine();
    checkOldLine();
    checkFork();
    checkNoHalt();
    checkTrain();
    checkJourney();
    checkPieces();
    checkSound();
    if (failures)
        std::printf("%d failures\n", failures);
    else
        std::printf("JourneyCheck passed\n");
    return failures ? 1 : 0;
}
