// The engineering drone (DroneBuilder), without a window: it flies as far as the
// signal of its sender and of every anchor the train can get to, and softly
// stops there; rails are green, amber or red; what is laid and taken away comes
// back whole (RailLedger with JourneyGame's own undo); the train comes when it is
// called (TrainCall); and where the rails end it just stands, nobody waits, and
// the cart offers to build only at a gap (JourneyPlay, JourneyHud).
#include "DroneBuilder.h"
#include "JourneyHud.h"
#include "Realm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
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

constexpr float kFrame = 1.0f / 60.0f;
constexpr float kR = DroneBuilder::kRadius;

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

// A straight old line over the sea along z = 0, an anchor every 200 units from
// 0 to 800; the train on its first piece.
void line(JourneyGame &game)
{
    RailNetwork::Land sea;
    sea.ground = [](float, float) { return -40.0f; };
    sea.builtUp = [](float, float, float) { return false; };
    game.start(sea, [](RailNetwork &net) {
        const Pnt3f along(1.0f, 0.0f, 0.0f);
        JourneyGame::Begin begin;
        int last = net.addOld(Pnt3f(0.0f, 7.0f, 0.0f), along);
        for (int k = 1; k <= 4; ++k)
        {
            const float to = 200.0f * static_cast<float>(k);
            const int next = net.addOld(Pnt3f(to, 7.0f, 0.0f), along);
            std::vector<Pnt3f> points;
            for (float x = to - 210.0f; x < to + 11.0f; x += 10.0f)
                points.push_back(Pnt3f(x, 7.0f, 0.0f));
            const int edge = net.addOld(last, next, points);
            if (k == 1)
                begin = {edge, true, 60.0f};
            last = next;
        }
        return begin;
    });
}

// Only a train that nobody is on can be called.
void stepOff(JourneyGame &game, const Pnt3f &feet)
{
    JourneyGame::Body body;
    body.state = JourneyGame::Body::Walking;
    body.feet = feet;
    game.setBody(body);
}

DroneBuilder::Input towards(float x, float z, bool fast = false)
{
    DroneBuilder::Input input;
    input.ahead = 1.0f;
    input.heading = std::atan2(z, x);
    input.fast = fast;
    return input;
}

void signal()
{
    JourneyGame game;
    line(game);
    DroneBuilder drone;
    const Pnt3f body(0.0f, 3.0f, 600.0f);
    drone.setBody(body);
    expect(drone.circles() == 1, "at first only the one who sends it has a signal");
    drone.survey(game.net());
    expect(drone.circles() == 6, "then every anchor of the line as well");
    expect(drone.reaches(Pnt3f(0.0f, 0.0f, 600.0f + kR - 1.0f)) &&
               !drone.reaches(Pnt3f(0.0f, 0.0f, 600.0f + kR + 1.0f)),
           "round the body");
    expect(drone.reaches(Pnt3f(800.0f + kR - 1.0f, 0.0f, 0.0f)) &&
               !drone.reaches(Pnt3f(800.0f + kR + 1.0f, 0.0f, 0.0f)),
           "and round the last anchor");
    expect(drone.reaches(Pnt3f(500.0f, 0.0f, 0.0f)), "and all along the line");
    expect(!drone.reaches(Pnt3f(0.0f, 0.0f, 300.0f)), "but not in between");

    // an anchor by itself gives none until rails join it to the line
    const int flag = game.flag(Pnt3f(400.0f, 7.0f, 230.0f));
    expect(flag >= 0, "an anchor by itself");
    drone.survey(game.net());
    expect(drone.circles() == 6 && !drone.reaches(Pnt3f(400.0f, 0.0f, 300.0f)),
           "it has no signal yet");
    const RailNetwork::Plan plan = game.net().plan(on(game.net().anchors()[1].id), on(flag));
    expect(plan.ok() && game.lay(plan) >= 0, "joined to the line");
    drone.survey(game.net());
    expect(drone.reaches(Pnt3f(400.0f, 0.0f, 300.0f)), "it has");
    game.undo();
    drone.survey(game.net());
    expect(!drone.reaches(Pnt3f(400.0f, 0.0f, 300.0f)), "and with the rails that goes again");

    // the edge as it is drawn
    const std::vector<DroneBuilder::Stroke> edge = drone.outline(Pnt3f(400.0f, 0.0f, 0.0f), 1.0e4f);
    float length = 0.0f, off = 0.0f;
    for (const DroneBuilder::Stroke &stroke : edge)
    {
        length += flat(stroke.a, stroke.b);
        off = (std::max)(off, std::fabs(drone.margin(stroke.a.x, stroke.a.z)));
    }
    expect(off < 9.0f, "its outline is where the signal ends");
    // (the body's whole circle, and round the five that overlap)
    const float lens = std::acos(100.0f / kR);
    const float wanted = 6.2831853f * kR + kR * (5.0f * 6.2831853f - 4.0f * 4.0f * lens);
    expect(std::fabs(length - wanted) < 0.03f * wanted, "and runs once round all of it");
    expect(drone.outline(Pnt3f(400.0f, 0.0f, 0.0f), 50.0f).empty(), "nothing of it well inside");
}

void upgrades()
{
    DroneBuilder drone;
    drone.setBody(Pnt3f(0.0f, 0.0f, 0.0f));
    expect(drone.radius() == 160.0f, "the signal begins with 160 units");
    float last = 0.0f;
    for (int i = 0; i <= DroneBuilder::kUpgrades; ++i)
    {
        expect(DroneBuilder::radiusAfter(i) > last, "each part found widens it");
        last = DroneBuilder::radiusAfter(i);
    }
    expect(last == 280.0f && DroneBuilder::radiusAfter(99) == 280.0f &&
               DroneBuilder::radiusAfter(-3) == 160.0f,
           "up to 280");
    expect(!drone.reaches(Pnt3f(250.0f, 0.0f, 0.0f)), "too far at first");
    drone.setUpgrades(DroneBuilder::kUpgrades);
    expect(drone.reaches(Pnt3f(250.0f, 0.0f, 0.0f)), "not with all of them");
}

void flies()
{
    DroneBuilder drone;
    drone.setBody(Pnt3f(0.0f, 0.0f, 0.0f));
    drone.launch(Pnt3f(0.0f, 20.0f, 0.0f));
    expect(drone.out(), "it is out");
    for (int i = 0; i < 60; ++i)
        drone.advance(kFrame, towards(1.0f, 0.0f));
    expect(drone.at().x > 40.0f && drone.atEdge() == 0.0f, "it flies freely inside");
    // against the edge: slower and slower, never over it, and never a jump
    float before = drone.at().x, speed = drone.velocity().x, jolt = 0.0f;
    bool over = false;
    for (int i = 0; i < 60 * 8; ++i)
    {
        drone.advance(kFrame, towards(1.0f, 0.0f, true));
        over = over || drone.at().x > kR;
        const float now = (drone.at().x - before) / kFrame;
        if (now < speed) // (not while it still gets faster)
            jolt = (std::max)(jolt, speed - now);
        before = drone.at().x;
        speed = now;
    }
    expect(!over, "it stays inside");
    expect(drone.at().x > kR - 4.0f && std::fabs(drone.velocity().x) < 6.0f, "and stops there");
    expect(jolt < 16.0f, "softly");
    expect(drone.atEdge() > 0.9f, "it shows that it is at the edge");
    // along the edge it is not held back
    const float z = drone.at().z;
    for (int i = 0; i < 30; ++i)
        drone.advance(kFrame, towards(0.0f, 1.0f));
    expect(drone.at().z > z + 15.0f, "it slides along it");
    for (int i = 0; i < 30; ++i)
        drone.advance(kFrame, towards(-1.0f, 0.0f));
    expect(drone.at().x < kR - 15.0f, "and turns back at once");
    // up and down
    DroneBuilder::Input up;
    up.up = 1.0f;
    for (int i = 0; i < 60 * 12; ++i)
        drone.advance(kFrame, up);
    expect(drone.at().y > kR - 5.0f && drone.at().y <= kR, "as high as the signal is wide");
    up.up = -1.0f;
    const auto hill = [](float, float) { return 30.0f; };
    for (int i = 0; i < 60 * 12; ++i)
        drone.advance(kFrame, up, hill);
    expect(drone.at().y > 30.0f && drone.at().y < 36.0f, "and not into the ground");

    // its sender is somewhere else all at once: it is fetched, not thrown
    drone.setBody(Pnt3f(-400.0f, 0.0f, 0.0f));
    Pnt3f last = drone.at();
    float furthest = 0.0f;
    for (int i = 0; i < 60 * 12; ++i)
    {
        drone.advance(kFrame, {});
        furthest = (std::max)(furthest, flat(drone.at(), last));
        last = drone.at();
    }
    expect(furthest < 3.0f, "nothing puts it elsewhere at once");
    expect(drone.margin(last.x, last.z) > -0.1f, "it is back in the signal");
    drone.recall();
    expect(!drone.out(), "and home");
}

// From one circle to the next, wherever they overlap: no edge in between.
void crosses()
{
    JourneyGame game;
    line(game);
    DroneBuilder drone;
    drone.setBody(Pnt3f(0.0f, 0.0f, 0.0f));
    drone.survey(game.net());
    drone.launch(Pnt3f(0.0f, 20.0f, 60.0f));
    float slowest = 1.0e9f;
    for (int i = 0; i < 60 * 12; ++i)
    {
        drone.advance(kFrame, towards(1.0f, 0.0f));
        if (i > 60 && drone.at().x < 700.0f)
            slowest = (std::min)(slowest, drone.velocity().x);
    }
    expect(slowest > 0.95f * DroneBuilder::kSpeed,
           "from one circle to the next as if there was none");
    expect(drone.at().x < 800.0f + kR, "to the end of the last");
}

void rails()
{
    using Grade = DroneBuilder::Grade;
    expect(DroneBuilder::gradeOf(0.1f) == Grade::Green &&
               DroneBuilder::gradeOf(-0.3f) == Grade::Green &&
               DroneBuilder::gradeOf(0.6f) == Grade::Amber &&
               DroneBuilder::gradeOf(-0.9f) == Grade::Red,
           "green, amber and red");
    JourneyGame game;
    line(game);
    DroneBuilder drone;
    drone.setBody(Pnt3f(0.0f, 7.0f, 0.0f));
    drone.survey(game.net());
    const RailNetwork::Spot end = on(game.net().anchors().back().id);
    RailNetwork::Plan plan = game.net().plan(end, Pnt3f(940.0f, 7.0f, 20.0f));
    expect(DroneBuilder::gradeOf(plan) == Grade::Green && !drone.refuses(plan), "level: green");
    plan = game.net().plan(end, Pnt3f(950.0f, 60.0f, 10.0f));
    std::vector<Grade> grades = DroneBuilder::grades(plan);
    expect(DroneBuilder::gradeOf(plan) == Grade::Amber && !drone.refuses(plan), "steep: amber");
    expect(grades.size() + 1 == plan.middle.size() &&
               std::count(grades.begin(), grades.end(), Grade::Amber) > 0 &&
               std::count(grades.begin(), grades.end(), Grade::Green) > 0,
           "only where it is steep");
    plan = game.net().plan(end, Pnt3f(900.0f, 200.0f, 0.0f));
    grades = DroneBuilder::grades(plan);
    expect(DroneBuilder::gradeOf(plan) == Grade::Red && drone.refuses(plan) == plan.why &&
               std::count(grades.begin(), grades.end(), Grade::Red) ==
                   static_cast<int>(grades.size()),
           "too steep: red, and why");
    plan = game.net().plan(end, Pnt3f(1100.0f, 7.0f, 40.0f));
    expect(plan.ok() && drone.refuses(plan), "past the signal: not from here");
    // ... but in two pieces
    plan = game.net().plan(end, Pnt3f(940.0f, 7.0f, 20.0f));
    const int next = game.lay(plan);
    drone.survey(game.net());
    plan = game.net().plan(on(next), Pnt3f(1090.0f, 7.0f, 40.0f));
    expect(next >= 0 && !drone.refuses(plan), "each piece takes the signal further");
    // to a place with a signal, but over one without
    DroneBuilder other;
    other.setBody(Pnt3f(1240.0f, 7.0f, 0.0f));
    other.survey(game.net());
    plan = game.net().plan(on(next), Pnt3f(1240.0f, 7.0f, 20.0f));
    expect(plan.ok() && !other.refuses(plan), "all the way in the signal");
    other.setBody(Pnt3f(1400.0f, 7.0f, 0.0f));
    plan = game.net().plan(on(next), Pnt3f(1300.0f, 7.0f, 20.0f));
    Pnt3f where;
    expect(plan.ok() && other.reaches(plan.at) && other.refuses(plan, &where) &&
               !other.reaches(where),
           "no rails through a gap in it, and it says where");
}

void ledger()
{
    JourneyGame game;
    line(game);
    RailLedger book;
    book.start(game.laidLength());
    const auto balanced = [&] {
        return std::fabs(book.standing() - game.laidLength()) < 0.01f &&
               std::fabs(book.spent() - book.returned() - book.standing()) < 0.01f;
    };
    const int first = game.net().anchors().back().id;
    const int a = game.lay(game.net().plan(on(first), Pnt3f(940.0f, 7.0f, 20.0f)));
    book.changed(game.laidLength());
    const float one = game.laidLength();
    const int b = game.lay(game.net().plan(on(a), Pnt3f(1080.0f, 12.0f, 60.0f)));
    book.changed(game.laidLength());
    const float two = game.laidLength();
    expect(b >= 0 && one > 100.0f && two > one + 100.0f && balanced(), "two pieces are laid");
    expect(book.undoable() == 2 && book.redoable() == 0, "both can be undone");

    expect(!game.undo(), "undone");
    book.undone(game.laidLength());
    expect(balanced() && std::fabs(book.standing() - one) < 0.01f &&
               std::fabs(book.returned() - (two - one)) < 0.01f,
           "all of the second comes back");
    expect(book.undoable() == 1 && book.redoable() == 1, "one each way now");
    expect(!game.redo(), "done again");
    book.redone(game.laidLength());
    expect(balanced() && std::fabs(book.standing() - two) < 0.01f, "it is there again");

    expect(!game.removeAnchor(b), "taken away");
    book.changed(game.laidLength());
    expect(balanced() && std::fabs(book.standing() - one) < 0.01f, "all of it comes back as well");
    game.undo();
    book.undone(game.laidLength());
    game.undo();
    book.undone(game.laidLength());
    expect(book.redoable() == 2, "two to do again");
    game.lay(game.net().plan(on(a), Pnt3f(1060.0f, 7.0f, -40.0f)));
    book.changed(game.laidLength());
    expect(book.redoable() == 0 && game.redo() && balanced(), "until something else is laid");
    while (!game.undo())
        book.undone(game.laidLength());
    expect(book.undoable() == 0 && std::fabs(book.returned() - book.spent()) < 0.01f &&
               game.pieces() == 0,
           "in the end everything has come back");
}

// Whoever boards elsewhere or calls the train keeps all that was lit and found.
void keeps()
{
    JourneyGame game;
    line(game);
    JourneyGame::Beacon lamp;
    lamp.lamp = Pnt3f(200.0f, 30.0f, 60.0f);
    lamp.name = "Lit";
    lamp.full = 1.0f;
    game.setBeacons({lamp});
    JourneyGame::Find place;
    place.at = place.mark = Pnt3f(120.0f, 7.0f, 20.0f);
    place.name = "Found";
    game.setFinds({place});
    game.setSeaLamps({{Pnt3f(360.0f, 0.0f, 10.0f)}}); // (it takes some speed)
    game.go();
    for (float t = 0.0f; t < 6.0f; t += kFrame)
        game.advance(kFrame);
    expect(game.found() == 1 && game.beaconsLit() == 1 && game.seaLampsLit() == 1,
           "something is lit and found on the way");
    game.rush();
    for (float t = 0.0f; t < 1.0f; t += kFrame)
        game.advance(kFrame);
    const float steam = game.steam(), light = game.light();
    expect(steam < 1.0f, "and steam used");
    const std::string before = game.save();
    // (all of a save but where the train is)
    const auto rest = [](const std::string &text) {
        const size_t from = text.find("\ntrain "), to = text.find('\n', from + 1);
        return text.substr(0, from) + text.substr(to);
    };
    const TrainCall::Stop stop =
        TrainCall::nearestRails(game.net(), Pnt3f(520.0f, 5.0f, 8.0f), 16.0f);
    expect(TrainCall::put(game, stop, Pnt3f(1.0f, 0.0f, 0.0f)) && game.standing(),
           "a train under way stands there at once");
    expect(rest(game.save()) == rest(before), "all of the journey is kept");
    expect(game.steam() == steam && game.light() == light, "its steam and its light too");
    const std::string at = game.save();
    TrainCall call;
    expect(!call.start(game, game.net().anchors()[2].id) && game.save() == at,
           "whoever is on it does not call it");
    stepOff(game, Pnt3f(520.0f, 5.0f, 8.0f));
    const std::string off = game.save();
    expect(call.start(game, game.net().anchors()[2].id) && rest(game.save()) == rest(off) &&
               game.steam() == steam,
           "and when it is called");
}

void calls()
{
    JourneyGame game;
    line(game);
    const RailNetwork &net = game.net();
    const int flag = game.flag(Pnt3f(620.0f, 7.0f, 60.0f));
    expect(TrainCall::nearestAnchor(net, Pnt3f(620.0f, 0.0f, 50.0f)) == net.anchors()[3].id,
           "the nearest anchor the train can get to, not the one by itself");
    TrainCall::Stop stop = TrainCall::nearestRails(net, Pnt3f(520.0f, 5.0f, 8.0f), 16.0f);
    expect(!stop.none() && std::fabs(stop.place.at.x - 520.0f) < 1.5f && stop.away < 9.0f,
           "the rails beside one");
    expect(TrainCall::nearestRails(net, Pnt3f(520.0f, 5.0f, 40.0f), 16.0f).none(),
           "none further off");
    expect(TrainCall::nearestRails(net, Pnt3f(620.0f, 7.0f, 60.0f), 16.0f).none(),
           "an anchor without rails is none");

    // boarding there: the train stands where one is, and looks as one does
    game.lay(net.plan(on(net.anchors()[4].id), Pnt3f(940.0f, 7.0f, 20.0f)));
    const float seconds = game.seconds();
    const int pieces = game.pieces();
    for (const float way : {1.0f, -1.0f})
    {
        expect(TrainCall::put(game, stop, Pnt3f(way, 0.0f, 0.2f)), "it is put there");
        expect(std::fabs(game.front().at.x - stop.place.at.x) < 1.0f &&
                   game.front().forward.x * way > 0.99f,
               "right there, looking that way");
        expect(game.standing() && game.pieces() == pieces && net.anchor(flag) &&
                   game.seconds() == seconds,
               "and nothing else has changed");
    }
    expect(!game.undo() && game.pieces() == pieces - 1 && !game.redo(),
           "what was laid before can still be undone");

    // called: it rolls in and stops at the anchor
    stepOff(game, Pnt3f(520.0f, 5.0f, 8.0f));
    TrainCall call;
    for (const int k : {0, 2, 4})
    {
        const int anchor = net.anchors()[static_cast<size_t>(k)].id;
        const Pnt3f at = net.anchor(anchor)->at;
        expect(call.start(game, anchor) && call.coming(), "it comes");
        float fastest = 0.0f, took = 0.0f;
        bool there = false;
        for (; took < 30.0f && !there; took += kFrame)
        {
            game.advance(kFrame);
            fastest = (std::max)(fastest, std::fabs(game.speed()));
            there = call.advance(game, kFrame);
        }
        expect(there && !call.coming() && game.standing(), "and stops");
        expect(took < 12.0f && fastest > 15.0f, "rolling in, before long");
        expect(flat(game.front().at, at) < 6.0f, "at the anchor");
    }
    expect(!call.start(game, flag), "not where no rails are");
}

// Stations without a traveler, and everything to build with: as JourneyPlay has
// it for now.
void nobodyWaits()
{
    JourneyGame game;
    line(game);
    std::vector<JourneyGame::Station> stops(2);
    for (size_t i = 0; i < stops.size(); ++i)
    {
        const RailNetwork::Anchor &anchor = game.net().anchors()[2 * i + 1]; // at 200 and 600
        stops[i].region = i == 0 ? Realm::HARBOUR : Realm::PEAK;
        stops[i].anchor = anchor.id;
        stops[i].at = stops[i].rails = anchor.at;
    }
    game.setExpedition(stops, {});
    game.progress().blueprints.setSandbox(true);
    expect(game.era().era(Realm::HARBOUR) == RegionEra::Reclaimed, "the towns sleep");

    PlayerController player;
    DroneBuilder drone;
    RailLedger ledger;
    ExpeditionCutscene none;
    RailNetwork::Plan plan;
    JourneyHud::View view{game, player, drone, ledger, none, plan};
    view.driven = 1.0e3f;
    game.go();
    bool stopped = false, met = false, wrongHint = false, laid = false;
    float jolt = 0.0f, before = 0.0f;
    for (float t = 0.0f; t < 60.0f; t += kFrame)
    {
        game.advance(kFrame);
        const bool end = game.route().length() - game.distance() < 5.0f;
        stopped = stopped || (t > 1.0f && !end && game.standing());
        met = met || game.meeting() || game.newTraveler() >= 0;
        laid = laid || game.step() == JourneyGame::Step::Lay;
        const std::string hint = JourneyHud::help(view);
        wrongHint |= game.step() == JourneyGame::Step::Lay
                         ? hint.find("[Left click]") == std::string::npos ||
                               hint.find("[Tab]") == std::string::npos
                         : !hint.empty();
        jolt = (std::max)(jolt, before - game.speed());
        before = game.speed();
    }
    expect(!stopped && !met, "the train goes on past the stations: nobody gets on");
    expect(game.era().era(Realm::HARBOUR) == RegionEra::Revived &&
               game.era().era(Realm::PEAK) == RegionEra::Revived && game.cars() == 1,
           "and each town wakes as it comes by");
    expect(game.standing() && laid && jolt < 3.0f,
           "where the rails end it gently comes to a stand");
    expect(!wrongHint, "offer both cab and drone at a gap and keep the rest of the ride quiet");

    // under the sea and far on, with nobody aboard
    const RailNetwork::Spot from = on(game.railsEnd());
    const RailNetwork::Plan deep = game.net().plan(from, Pnt3f(1040.0f, -12.0f, 0.0f));
    expect(deep.ok() && game.allowed(deep).ok(), "rails may go under the sea");
    game.progress().blueprints.setSandbox(false);
    expect(!game.allowed(deep).ok(), "which took a traveler before");

    game.progress().blueprints.setSandbox(true);
    for (int i = 0; i < 3; ++i)
    {
        for (int tick = 0; tick < 150 && game.route().length() - game.distance() > 135.0f; ++tick)
            game.advance(0.05f);
        const float length = game.laidLength();
        const int end = game.layFromCab(game.cabPlan(0.0f, true));
        expect(end >= 0 && game.laidLength() > length,
               "holding left extends the open end again in the direction of travel");
        game.advance(0.1f);
        expect(game.speed() > 0.0f, "the newly extended line keeps the cart moving");
    }
}
} // namespace

int main()
{
    nobodyWaits();
    signal();
    upgrades();
    flies();
    crosses();
    rails();
    ledger();
    keeps();
    calls();
    if (failures == 0)
        std::printf("DroneBuilder: all right\n");
    return failures == 0 ? 0 : 1;
}
