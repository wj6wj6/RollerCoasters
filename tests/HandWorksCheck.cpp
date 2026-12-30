// What is worked by hand on the ruined railway of Light the Archipelago
// (HandWorks, WorkPlaces, JourneyGame): each of the five shut places stops the
// train gently, from both sides, and lets it through once it has been worked;
// nobody gets past one by calling or boarding the train; the train is one
// engine until it is backed on to a car that was freed, with the points thrown;
// a car can be left behind and fetched again; and all of it is kept, while a
// journey from before there was any of it is cut off from nothing.
// (On a flat sea: where the hands are, HandReachCheck tries on the real land.)
#include "DroneBuilder.h"
#include "Expect.h"
#include "HandWorks.h"
#include "JourneyMap.h"
#include "MachineShapes.h"
#include "TrainModel.h"
#include "WorkPlaces.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using namespace WorkPlaces;
constexpr float kStep = 0.05f;

RailNetwork::Land overSea()
{
    RailNetwork::Land land;
    land.ground = [](float, float) { return -40.0f; };
    return land;
}

void begin(JourneyGame &game)
{
    JourneyMap::begin(game, overSea(), RealmRails::WEATHERED);
    game.setTravelersEnabled(false);
    game.progress().blueprints.setSandbox(true); // (as JourneyPlay has it)
}

// The front of the train so far before (or, `back`, after) a shut place, on its
// way to it.
bool putBefore(JourneyGame &game, int work, float off, bool back = false)
{
    const RealmRails::Line &ring = RealmRails::lines()[RealmRails::RING];
    int point = obstacle(work).point;
    for (float so = 0.0f; so < off; point += back ? 1 : -1)
    {
        const Point a = RealmRails::at(ring, point),
                    b = RealmRails::at(ring, point + (back ? 1 : -1));
        so += std::hypot(a.x - b.x, a.z - b.z);
    }
    const Point p = RealmRails::at(ring, point), q = RealmRails::at(ring, point + (back ? -1 : 1));
    const TrainCall::Stop stop =
        TrainCall::nearestRails(game.net(), Pnt3f(p.x, p.y, p.z), 8.0f, false);
    return !stop.none() && TrainCall::put(game, stop, Pnt3f(q.x - p.x, 0.0f, q.z - p.z));
}

float away(const JourneyGame &game, int work)
{
    const Point at = obstacle(work).at;
    const Pnt3f front = game.front().at;
    return std::hypot(at.x - front.x, at.z - front.z);
}

// The lever of the train up to a notch, and so long with it.
void drive(JourneyGame &game, int lever, float seconds)
{
    while (game.lever() < lever)
        game.faster();
    while (game.lever() > lever)
        game.slower();
    for (float t = 0.0f; t < seconds; t += kStep)
        game.advance(kStep);
}

void checkRules()
{
    HandWorks works;
    expect(!works.any() && works.open(BROOK_SIGNAL) && works.standing(GLIMMER_YARD) < 0 &&
               works.save().empty() && works.turn(BROOK_SIGNAL, 9.0f) == HandWorks::Turn::Nothing,
           "without them nothing is shut, and there is nothing to work");
    works.begin();
    for (int work = 0; work < WORKS; ++work)
    {
        expect(!works.done(work) && !works.seen(work), "at first none of it is done or known");
        float held = 0.0f;
        HandWorks::Turn turned = HandWorks::Turn::Moves;
        for (; held < 20.0f && turned != HandWorks::Turn::Done; held += kStep)
        {
            turned = works.turn(work, kStep);
            if (held > 0.4f * HandWorks::takes(work) && held < 0.5f * HandWorks::takes(work))
                for (int i = 0; i < 100; ++i) // (one lets go for a while)
                    works.advance(kStep);
        }
        expect(turned == HandWorks::Turn::Done && works.done(work) &&
                   std::fabs(held - HandWorks::takes(work)) < 0.2f,
               "worked as long as it takes, in two goes, it is done");
        expect(works.turn(work, 1.0f) == HandWorks::Turn::Nothing && works.seen(work),
               "once, and it is known");
    }
    HandWorks slow;
    slow.begin();
    slow.turn(HARBOUR_BOX, 60.0f);
    slow.advance(1.0f);
    expect(slow.done(HARBOUR_BOX) && !slow.open(HARBOUR_BOX), "what it sets off takes its time");
    works.answer(SEA_GATE, 1.0f);
    for (int i = 0; i < 400; ++i)
        works.advance(kStep);
    for (int work = 0; work < OBSTACLES; ++work)
        expect(works.open(work), "and then a train may pass");

    HandWorks again;
    again.begin();
    std::istringstream lines(works.save());
    for (std::string line; std::getline(lines, line);)
        expect(again.read(line), "each line is known");
    expect(again.save() == works.save(), "read and written again it is the same");
    expect(!again.read("rails 1 2") && !again.read(""), "others are not");
    for (const char *line : {"works", "works x", "works nan nan", "works 7 7 -3 2", "waits 9 9 9",
                             "waits 0 1 1e30", "coupled -4", "coupled 77", "points q", "openall"})
        expect(again.read(line), "nonsense changes nothing much");
    HandWorks sandbox;
    sandbox.begin();
    sandbox.setOpenAll(true);
    bool all = true;
    for (int work = 0; work < OBSTACLES; ++work)
        all = all && sandbox.open(work) && !sandbox.done(work);
    expect(all, "the sandbox opens every one, and none of them counts as done");
}

// Up to each of them, from both sides, at a cruise.
void checkShut()
{
    for (int work = 0; work < OBSTACLES; ++work)
        for (const bool back : {false, true})
        {
            JourneyGame game;
            begin(game);
            // (as far as there are rails: the brook's old bridge is down, and beyond
            // the Sea Station the harbour's)
            const float off = back                   ? (work == SWING_BRIDGE ? 85.0f : 60.0f)
                              : work == BROOK_SIGNAL ? 60.0f
                              : work == SEA_GATE     ? 52.0f
                                                     : 150.0f;
            if (!putBefore(game, work, off, back))
            {
                expect(false, "there are rails before it");
                continue;
            }
            float hardest = 0.0f;
            std::vector<float> speeds;
            game.go();
            for (int i = 0; i < 1200; ++i)
            {
                game.advance(kStep);
                speeds.push_back(game.speed());
                if (speeds.size() > 6)
                    hardest = (std::max)(hardest, (speeds[speeds.size() - 7] - game.speed()) /
                                                      (6.0f * kStep));
                if (i > 100 && game.standing())
                    break;
            }
            const Obstacle &it = obstacle(work);
            const float before = back ? it.after : it.before;
            std::printf("%-18s %s: stands %.1f before it, braked %.1f\n", it.name,
                        back ? "back" : "on  ", static_cast<double>(away(game, work)),
                        static_cast<double>(hardest));
            expect(std::fabs(away(game, work) - before) < 3.0f, "the train stops before it");
            expect(hardest < 26.0f, "gently");
            if (hardest >= 26.0f)
                for (size_t i = 0; i < speeds.size(); i += 4)
                    std::printf("%.0f ", static_cast<double>(speeds[i]));
            expect(game.stoppedBy() == work, "and it is known what stops it");
            drive(game, JourneyGame::Full, 4.0f);
            expect(std::fabs(away(game, work) - before) < 3.0f, "no lever takes it past");
            // nor does somebody on foot who boards it on the other side
            const Point there =
                RealmRails::at(RealmRails::lines()[RealmRails::RING], it.point + (back ? -4 : 9));
            const Pnt3f beyond(there.x, there.y, there.z);
            expect(!TrainCall::nearestRails(game.net(), beyond, 8.0f, false).none() &&
                       TrainCall::nearestRails(game.net(), beyond, 8.0f, false, game.trainReach())
                           .none(),
                   "it cannot be called to beyond it");
            drive(game, JourneyGame::Stop, 1.0f);
            float worked = 0.0f;
            while (game.work(work, kStep) == HandWorks::Turn::Moves)
                worked += kStep;
            expect(std::fabs(worked - HandWorks::takes(work)) < 2.5f * kStep && worked > 0.5f,
                   "held as long as it takes, not one press");
            for (int i = 0; i < 400 && !game.works().open(work); ++i)
            {
                game.work(work, kStep); // (with the hands still on it)
                game.advance(kStep);
            }
            expect(game.works().open(work) && game.newlyOpen() == work, "worked, it opens");
            expect(
                !TrainCall::nearestRails(game.net(), beyond, 8.0f, false, game.trainReach()).none(),
                "now the train can be called there");
            const Pnt3f front = game.front().at, on = game.front().forward;
            drive(game, JourneyGame::Leisure, 9.0f);
            const Pnt3f now = game.front().at;
            const float way = (it.at.x - front.x) * on.x + (it.at.z - front.z) * on.z,
                        went = std::hypot(now.x - front.x, now.z - front.z);
            expect(went > way + 20.0f, "and the train goes through");
        }
    // all at once, and shut again
    JourneyGame game;
    begin(game);
    game.openAll(true);
    expect(putBefore(game, SWING_BRIDGE, 80.0f), "before the bridge");
    drive(game, JourneyGame::Leisure, 9.0f);
    expect(game.stoppedBy() < 0 && away(game, SWING_BRIDGE) > 1.0f && game.speed() > 5.0f,
           "in the sandbox nothing stops it");
    expect(putBefore(game, SEA_GATE, 50.0f) && game.setWork(SEA_GATE, true) &&
               game.works().done(SEA_GATE) && game.setWork(SEA_GATE, false) &&
               !game.works().done(SEA_GATE),
           "and each can be tried done and undone");
    // the other journeys have none of it
    JourneyMap::toOldDays(game);
    expect(!game.works().any() && game.kinds() == std::vector<int>(1, 0),
           "in the old days nothing is shut, and no car waits");
    JourneyGame first;
    JourneyMap::begin(first, overSea());
    expect(!first.works().any(), "nor on the first journeys");
}

// P, the player's Auto Ride, asked every frame as the game does.
void checkAutoRide()
{
    for (int work = 0; work < OBSTACLES; ++work)
    {
        JourneyGame game;
        begin(game);
        expect(putBefore(game, work, work == SEA_GATE ? 52.0f : 60.0f),
               "there are rails before it");
        bool on = game.autoRide();
        expect(on, "auto ride sets off");
        for (int i = 0; i < 1800 && on; ++i)
        {
            game.advance(kStep);
            on = game.autoRide();
        }
        expect(!on && game.standing() && game.stoppedBy() == work &&
                   game.lever() == JourneyGame::Stop,
               "before what is shut it stops, lets go and pulls no more");
        expect(!game.autoRide(), "nor does it set off while that is shut");
        if (work == SWING_BRIDGE) // (its hands are off the rails: by the test mode's way)
            game.setWork(work, true);
        for (int i = 0; i < 4000 && !game.works().open(work); ++i)
        {
            game.work(work, kStep);
            game.advance(kStep);
        }
        expect(game.works().open(work) && game.autoRide(), "once open, it can go on");
    }
}

// Out past the points at the far end of a yard, back on to its car.
bool backOn(JourneyGame &game, int yard, float seconds = 60.0f)
{
    const Spur &there = spur(yard);
    const RealmRails::Line &ring = RealmRails::lines()[RealmRails::RING];
    // past the turnout by the whole train
    int point = there.to;
    for (float so = 0.0f; so < game.train() + 14.0f; ++point)
    {
        const Point a = RealmRails::at(ring, point), b = RealmRails::at(ring, point + 1);
        so += std::hypot(a.x - b.x, a.z - b.z);
    }
    const Point p = RealmRails::at(ring, point), q = RealmRails::at(ring, point + 1);
    const TrainCall::Stop stop =
        TrainCall::nearestRails(game.net(), Pnt3f(p.x, p.y, p.z), 8.0f, false);
    if (stop.none() || !TrainCall::put(game, stop, Pnt3f(q.x - p.x, 0.0f, q.z - p.z)))
        return false;
    const int cars = game.cars();
    drive(game, JourneyGame::Back, 0.0f);
    for (float t = 0.0f; t < seconds && game.cars() == cars; t += kStep)
        game.advance(kStep);
    return game.cars() == cars + 1;
}

void checkCars()
{
    JourneyGame game;
    begin(game);
    expect(game.cars() == 1 && game.kinds() == std::vector<int>(1, 0), "one engine to begin with");
    // (the gates beyond two of the yards are open: past the points one needs room)
    for (int yard = 0; yard < YARDS; ++yard)
    {
        const int gate = gateBeyond(yard);
        const Point points = RealmRails::at(RealmRails::lines()[RealmRails::RING], spur(yard).to);
        for (int work = 0; work < OBSTACLES; ++work)
            if (const Point at = obstacle(work).at;
                std::hypot(at.x - points.x, at.z - points.z) < 60.0f)
                expect(work == gate, "a gate at a yard's points is known as such");
        if (gate >= 0)
            game.setWork(gate, true);
    }
    const float drone = game.abilities().droneRadius, thrust = game.abilities().thrust;
    for (int yard = 0; yard < YARDS; ++yard)
    {
        const int cars = game.cars();
        expect(game.works().standing(yard) == yard, "a car stands in the yard");
        expect(!backOn(game, yard, 40.0f) && game.cars() == cars,
               "with the points as they lie the train stays on the line");
        expect(game.throwPoints(yard), "the points are thrown by hand");
        if (!game.throwPoints(yard) || !game.throwPoints(yard))
            expect(false, "and back and over again");
        expect(!backOn(game, yard) && game.cars() == cars && game.newBump(),
               "a car that is held only bumps");
        while (game.work(GLIMMER_CAR + yard, kStep) == HandWorks::Turn::Moves)
        {
        }
        expect(backOn(game, yard), "freed, it comes along");
        expect(game.newlyCoupled() == yard && game.newlyCoupled() < 0 && game.sinceCoupled() < 0.1f,
               "which is felt, once");
        expect(game.works().standing(yard) < 0 && game.kinds().back() == yard + 1,
               "the car in the yard is the one behind the engine");
        std::printf("yard %d: %d cars\n", yard, game.cars());
        // out again, and on
        const Pnt3f was = game.front().at;
        drive(game, JourneyGame::Stop, 1.0f);
        drive(game, JourneyGame::Leisure, 8.0f);
        const Pnt3f now = game.front().at;
        expect(std::hypot(now.x - was.x, now.z - was.z) > 60.0f, "and it drives out with it");
        const std::string kept = game.save();
        JourneyGame again;
        begin(again);
        expect(again.load(kept) && again.kinds() == game.kinds() && again.cars() == game.cars() &&
                   again.works().save() == game.works().save(),
               "kept: how many, and which");
    }
    expect(game.abilities().droneRadius > 1.3f * drone && game.abilities().thrust > 1.2f * thrust,
           "they are of use");
    // left behind, and fetched
    expect(game.leavesIn() < 0 && !game.uncouple(), "not on the open line");
    // (as far as its last car is by the middle of the siding)
    const float in = 14.0f + game.train();
    expect(!backOn(game, GLIMMER_YARD, 0.0f), "it stands before the points again");
    const Pnt3f from = game.front().at;
    while (std::hypot(game.front().at.x - from.x, game.front().at.z - from.z) < in + 40.0f &&
           !(game.standing() && game.lever() == 0))
        drive(game, JourneyGame::Back, 0.5f);
    drive(game, JourneyGame::Stop, 4.0f);
    const int last = game.kinds().back() - 1, cars = game.cars();
    if (game.leavesIn() == GLIMMER_YARD)
    {
        expect(game.uncouple() && game.cars() == cars - 1 &&
                   game.works().standing(GLIMMER_YARD) == last,
               "in a yard the last of them stays behind");
        drive(game, JourneyGame::Stop, 2.0f);
        expect(game.cars() == cars - 1, "though the train still stands against it");
        drive(game, JourneyGame::Leisure, 5.0f);
        expect(game.cars() == cars - 1, "and does not follow");
        drive(game, JourneyGame::Stop, 4.0f);
        drive(game, JourneyGame::Back, 25.0f);
        expect(game.cars() == cars && game.kinds().back() == last + 1, "until it is fetched");
    }
    else
        expect(false, "the last car stands in the yard");
}

// The train never grows by itself.
void checkAlone()
{
    JourneyGame round;
    begin(round);
    JourneyMap::Rider rider; // (who works what is shut, and couples nothing)
    float went = 0.0f;
    for (int i = 0; i < 9000; ++i)
    {
        went += std::fabs(round.speed()) * kStep;
        round.advance(kStep);
        rider.play(round);
        if (round.cars() != 1)
        {
            expect(false, "the train is one engine for as long as nobody couples a car");
            break;
        }
    }
    expect(went > 2000.0f, "however far it goes");
    // the numbers of the test mode are its own
    round.setCars(4);
    round.setSpecial(HandWorks::TENDER, true);
    expect(round.cars() == 5 && round.kinds()[1] == HandWorks::TENDER + 1 && round.kinds()[2] == 0,
           "coaches come after the cars of the yards");
    round.setSpecial(HandWorks::TENDER, false);
    expect(round.cars() == 4 && round.works().held(HandWorks::TENDER), "and home it goes again");
}

// A journey saved before there was any of it.
void checkOldSaves()
{
    JourneyGame game;
    begin(game);
    const auto stripped = [](const std::string &text) {
        std::istringstream lines(text);
        std::string out;
        for (std::string line; std::getline(lines, line);)
        {
            const std::string what = line.substr(0, line.find(' '));
            if (what != "works" && what != "openall" && what != "points" && what != "waits" &&
                what != "coupled")
                out += line + '\n';
        }
        return out;
    };
    JourneyGame fresh;
    begin(fresh);
    expect(fresh.load(stripped(game.save())) && fresh.works().any() &&
               !fresh.works().open(BROOK_SIGNAL),
           "one that has hardly begun finds the first signal shut");
    for (const int past : {static_cast<int>(SWING_BRIDGE), static_cast<int>(HARBOUR_BOX)})
    {
        game.openAll(true);
        expect(putBefore(game, past, 60.0f, true), "beyond it");
        game.openAll(false);
        JourneyGame later;
        begin(later);
        expect(later.load(stripped(game.save())), "an old journey is read");
        bool behind = true, ahead = false;
        for (int work = 0; work < OBSTACLES; ++work)
            (work <= past ? behind : ahead) = work <= past ? behind && later.works().open(work)
                                                           : ahead || later.works().open(work);
        expect(behind && !ahead, "whatever it is past is open, the rest is shut");
        drive(later, JourneyGame::Leisure, 5.0f);
        expect(later.speed() > 1.0f || later.standing(), "and it goes on");
    }
}

// What is drawn and solid: always as many boxes, in the same order.
void checkShapes()
{
    JourneyGame game;
    begin(game);
    MachineShapes::State state;
    state.works = &game.works();
    std::vector<TrainModel::CarBox> before, after;
    MachineShapes::boxes(state, before);
    size_t most = 0;
    for (int work = 0; work < WORKS; ++work)
    {
        const Point at = control(work).at;
        state.eye = Pnt3f(at.x, at.y, at.z);
        std::vector<TrainModel::Part> parts;
        MachineShapes::parts(state, parts);
        most = (std::max)(most, parts.size());
        const int vertices = static_cast<int>(TrainModel::vertices().size());
        bool inside = !parts.empty();
        for (const TrainModel::Part &part : parts)
            inside = inside && part.first >= 0 && part.count > 0 && part.count % 4 == 0 &&
                     part.first + part.count <= vertices;
        expect(inside, "each part is some of the vertices");
        game.setWork(work, true);
    }
    MachineShapes::boxes(state, after);
    expect(!before.empty() && before.size() == after.size(), "as many boxes, whatever is done");
    bool moved = false;
    for (size_t i = 0; i < before.size() && i < after.size(); ++i)
        moved = moved || std::fabs(before[i].at.y - after[i].at.y) > 3.0f;
    expect(moved, "and what opens is solid where it is then");
    std::printf("%zu boxes, at most %zu parts at once\n", before.size(), most);
    for (int kind = 0; kind < HandWorks::CARS; ++kind)
        expect(MachineShapes::car(kind).size() >= 3, "each car has a shape of its own");
}
} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    checkRules();
    checkShut();
    checkAutoRide();
    checkCars();
    checkAlone();
    checkOldSaves();
    checkShapes();
    return failures ? 1 : 0;
}
