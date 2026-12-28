// The first journey of Light the Archipelago without a window (JourneyLine,
// JourneyGame): the line grows towards where it is pointed, with rails a
// train can take; it is taken away again as it was; the slopes make the
// train's speed and the speed its light; the lighthouse keeps what it gets;
// and a simple player gets there over the real islands.
#include "Archipelago.h"
#include "JourneyGame.h"
#include "JourneyMap.h"
#include "LandGrid.h"
#include "TrackSampling.h"

#include <atomic>
#include <cmath>
#include <cstdio>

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
    const std::vector<unsigned char> block = grid.block, plant = grid.plant, sky = grid.sky;
    std::vector<float> way;
    const float x0 = Archipelago::middleX(Archipelago::STORM);
    const float z0 = Archipelago::middleZ(Archipelago::STORM);
    for (int i = 0; i < 160; ++i)
        way.insert(way.end(), {x0 + 80.0f - static_cast<float>(i), 12.0f, z0 - 60.0f});
    const Archipelago::Cleared cleared = isles.carve(way);
    expect(!cleared.empty() && grid.block != block, "a way is cleared through the hills");
    isles.restore(cleared);
    expect(grid.block == block && grid.plant == plant && grid.sky == sky, "and put back as it was");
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
    game.go();
    float seconds = 0.0f;
    for (; seconds < 200.0f && !game.lit(); seconds += 0.1f)
        game.advance(0.1f);
    std::printf("the journey: %d pieces, %.0f units, %.0f s on the train\n", pieces,
                game.line().length(), seconds);
    std::printf("%d of %d sea lamps on the straight way\n", game.seaLampsLit(),
                static_cast<int>(game.seaLamps().size()));
    expect(game.lit(), "and lights it");
    expect(game.seaLampsLit() >= 3 && game.seaLampsLit() < Archipelago::kSeaLamps,
           "with some of the sea lamps, not all");
    expect(pieces >= 4 && pieces <= 8, "in a few pieces");
}
} // namespace

int main()
{
    checkLine();
    checkTrain();
    checkJourney();
    if (failures)
        std::printf("%d failures\n", failures);
    else
        std::printf("JourneyCheck passed\n");
    return failures ? 1 : 0;
}
