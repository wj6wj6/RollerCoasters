// Light the Archipelago without a window (Realm, RealmRails, RailNetwork,
// JourneyGame): the old era's railway is whole, stands on something everywhere
// and leaves the train its room; who rides all of it lights every great lamp
// and passes nearly every place; the player's own rails can leave it anywhere;
// the slopes make the train's speed and the speed its light; the pieces of the
// map are made round the camera and let go of again.
#include "Archipelago.h"
#include "JourneyGame.h"
#include "JourneyMap.h"
#include "JourneySound.h"
#include "TrainModel.h"
#include "LandGrid.h"
#include "LandTextures.h"
#include "Realm.h"
#include "RealmRails.h"
#include "TourAudio.h"
#include "TrackRenderer.H"
#include "TrackSampling.h"

#include <algorithm>
#include <array>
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

constexpr float kSide = 3.0f; // of the train, half

// The one world all of it is tested in.
Archipelago &world()
{
    static Archipelago isles;
    return isles;
}

// A block of the map as it is drawn (made first: Archipelago only knows those
// round the camera).
int madeAt(float x, float y, float z)
{
    const int cx = Realm::Land3D::chunkOf(x), cz = Realm::Land3D::chunkOf(z);
    if (Realm::Land3D::onMap(cx, cz))
        world().land().chunk(cx, cz);
    return world().blockAt(x, y, z);
}
bool solid(float x, float y, float z)
{
    const int b = madeAt(x, y, z);
    return b != Land::AIR && b != Land::WATER;
}

// The old railway: joined everywhere, from its first station to its last.
void checkOldRailway()
{
    JourneyGame game;
    JourneyMap::begin(game, over(world()));
    const RailNetwork &net = game.net();
    std::set<int> seen{net.anchors().front().id};
    for (bool more = true; more;)
    {
        more = false;
        for (const RailNetwork::Edge &edge : net.edges())
            if (seen.count(edge.a) != seen.count(edge.b))
            {
                seen.insert({edge.a, edge.b});
                more = true;
            }
    }
    expect(seen.size() == net.anchors().size(), "one can ride from anywhere to anywhere");
    {
        // ... and any way round, without the train being turned: but for the
        // end of the line on the summit
        std::set<std::pair<int, bool>> been;
        std::vector<std::pair<int, bool>> open{{net.edges().front().id, true}};
        while (!open.empty())
        {
            const std::pair<int, bool> now = open.back();
            open.pop_back();
            if (!been.insert(now).second)
                continue;
            const RailNetwork::Edge &edge = *net.edge(now.first);
            const float side = now.second ? edge.sideB : edge.sideA;
            for (const RailNetwork::Port &port : net.ports(now.second ? edge.b : edge.a))
                if (port.side * side < 0.0f)
                    open.emplace_back(port.edge, !port.atB);
        }
        int ring = 0, both = 0;
        for (const RailNetwork::Edge &edge : net.edges())
        {
            both += been.count({edge.id, true}) + been.count({edge.id, false}) == 2 ? 1 : 0;
            ++ring;
        }
        std::printf("%d of %d stretches can be ridden both ways without turning round\n", both,
                    ring);
        expect(both > ring * 3 / 5, "the forks lead both ways");
        for (const RealmRails::Station &station : RealmRails::stations())
            if (station.line != RealmRails::SUMMIT)
            {
                const int at = JourneyMap::stationAnchor(
                    net, static_cast<int>(&station - RealmRails::stations().data()));
                for (const RailNetwork::Port &port : net.ports(at))
                    expect(been.count({port.edge, true}) + been.count({port.edge, false}) == 2,
                           "each station from either side");
            }
    }
    int ends = 0, forks = 0;
    for (const RailNetwork::Anchor &anchor : net.anchors())
    {
        const size_t ports = net.ports(anchor.id).size();
        ends += ports == 1 ? 1 : 0;
        forks += ports > 2 ? 1 : 0;
    }
    struct Seen
    {
        float all = 0.0f, gap = 0.0f, steepest = 0.0f, bend = 0.0f;
        int hanging = 0, blocked = 0, places = 0;
    };
    const auto look = [&net](size_t from, size_t to, Seen &out) {
        for (size_t i = from; i < to; ++i)
        {
            const RailNetwork::Edge &edge = net.edges()[i];
            const float length = edge.length();
            out.all += length;
            for (const bool last : {false, true})
            {
                const Pnt3f end = edge.along(last ? length : 0.0f).at;
                const Pnt3f to3 = net.anchor(last ? edge.b : edge.a)->at;
                out.gap =
                    std::fmax(out.gap, std::hypot(end.x - to3.x, end.y - to3.y, end.z - to3.z));
            }
            Pnt3f before = edge.along(0.0f).forward;
            for (float s = 2.5f; s < length; s += 2.5f)
            {
                const auto place = edge.along(s);
                const Pnt3f &at = place.at, &way = place.forward;
                out.steepest = std::fmax(out.steepest, std::fabs(way.y));
                out.bend = std::fmax(
                    out.bend,
                    std::hypot(way.x - before.x, way.y - before.y, way.z - before.z) / 2.5f);
                before = way;
                ++out.places;
                bool stands = false;
                for (float down = 0.8f; down < 6.0f; down += 1.2f)
                    stands = stands || solid(at.x, at.y - down, at.z);
                if (!stands && ++out.hanging <= 3)
                    std::printf("hanging at %.0f %.0f %.0f\n", at.x, at.y, at.z);
                int block = Land::AIR;
                const float over = std::hypot(way.x, way.z);
                for (const float side : {-kSide, 0.0f, kSide})
                    for (float up = 2.4f; up < 6.4f && block == Land::AIR; up += 1.2f)
                    {
                        const float x = at.x - way.z / over * side, z = at.z + way.x / over * side;
                        block = solid(x, at.y + up, z) ? madeAt(x, at.y + up, z) : block;
                    }
                if (block != Land::AIR && ++out.blocked <= 3)
                    std::printf("blocked by %d at %.0f %.0f %.0f\n", block, at.x, at.y, at.z);
            }
        }
    };
    constexpr size_t kThreads = 4;
    std::array<Seen, kThreads> parts;
    std::vector<std::thread> threads;
    const size_t count = net.edges().size();
    for (size_t i = 0; i < kThreads; ++i)
        threads.emplace_back(look, count * i / kThreads, count * (i + 1) / kThreads,
                             std::ref(parts[i]));
    for (std::thread &thread : threads)
        thread.join();
    float all = 0.0f, gap = 0.0f, steepest = 0.0f, bend = 0.0f;
    int hanging = 0, blocked = 0, places = 0;
    for (const Seen &part : parts)
    {
        all += part.all;
        gap = std::fmax(gap, part.gap);
        steepest = std::fmax(steepest, part.steepest);
        bend = std::fmax(bend, part.bend);
        hanging += part.hanging;
        blocked += part.blocked;
        places += part.places;
    }
    std::printf("the old railway: %.0f units in %d stretches, %d forks, %d buffer stops; ends "
                "%.2f apart at most, slope %.2f, tightest %.0f; of %d places %d hang, %d are "
                "blocked\n",
                all, static_cast<int>(net.edges().size()), forks, ends, gap, steepest, 1.0f / bend,
                places, hanging, blocked);
    expect(all > 24000.0f && forks >= 15, "it is all there");
    expect(gap < 0.05f, "with no gap");
    expect(steepest < 0.40f && 1.0f / bend > 25.0f, "and nothing a train cannot take");
    expect(hanging == 0, "it stands on something everywhere");
    expect(blocked == 0, "and the train has its room");
    std::set<int> places2;
    for (size_t i = 0; i < RealmRails::stations().size(); ++i)
    {
        const int anchor = JourneyMap::stationAnchor(net, static_cast<int>(i));
        expect(anchor >= 0, "each station has an anchor");
        if (anchor >= 0)
            expect(JourneyMap::stationAt(net.anchor(anchor)->at) == static_cast<int>(i),
                   "and is where it stops");
        places2.insert(anchor);
    }
    expect(places2.size() == RealmRails::stations().size(), "of its own");
}

// Someone rides all of it, and it is kept half way.
void checkRide()
{
    JourneyGame game;
    JourneyMap::begin(game, over(world()));
    expect(game.step() == JourneyGame::Step::Start, "first: W");
    JourneyMap::Rider rider;
    const int all = static_cast<int>(game.net().edges().size());
    float seconds = 0.0f, fastest = 0.0f, waited = 0.0f, firstLamp = 0.0f, ridden = 0.0f;
    std::set<int> stations, regions;
    bool kept = false, tooDim = false;
    const float each = 0.05f;
    for (; seconds < 1500.0f && rider.been() < all; seconds += each)
    {
        rider.play(game);
        game.advance(each);
        fastest = std::fmax(fastest, game.speed());
        ridden += std::fabs(game.speed()) * each;
        waited += game.standing() ? each : 0.0f;
        if (const int station = JourneyMap::stationAt(game.front().at); station >= 0)
            stations.insert(station);
        if (firstLamp <= 0.0f && game.beaconsLit() > 0)
            firstLamp = seconds;
        tooDim = tooDim || !std::isfinite(game.speed()) || !std::isfinite(game.front().at.y);
        if (!kept && game.beaconsLit() == 3)
        {
            kept = true;
            const std::string half = game.save();
            JourneyGame again;
            JourneyMap::begin(again, over(world()));
            expect(!again.load("something else"), "only what is one of its own");
            expect(again.load(half) && !again.startsOver(), "kept");
            expect(flat(again.front().at, game.front().at) < 0.05f && again.standing(),
                   "the train where it was");
            expect(again.beaconsLit() == 3 && again.found() == game.found() &&
                       again.friends() == game.friends() && again.aboard() == game.aboard() &&
                       again.seaLampsLit() == game.seaLampsLit() &&
                       std::fabs(again.map().share(-1) - game.map().share(-1)) < 0.02f,
                   "and what it lit and found");
        }
    }
    for (int region = 1; region <= Realm::REGIONS; ++region)
        if (game.visited(region))
            regions.insert(region);
    std::printf(
        "ridden: %d of %d stretches, %d of %d lamps, %d of %d places, %d stations, %d "
        "regions, %.0f%% awake, %d sea lamps of %d; %.0f units in %.0f s, %.0f units/s at "
        "most (the first lamp at %.0f s, %.0f s of it standing)\n",
        rider.been(), all, game.beaconsLit(), static_cast<int>(game.beacons().size()), game.found(),
        static_cast<int>(game.finds().size()), static_cast<int>(stations.size()),
        static_cast<int>(regions.size()), 100.0f * game.map().share(-1), game.seaLampsLit(),
        static_cast<int>(game.seaLamps().size()), ridden, seconds, fastest, firstLamp, waited);
    for (const JourneyGame::Beacon &beacon : game.beacons())
        if (!beacon.lit())
            std::printf("  dark: %s\n", beacon.name.c_str());
    expect(!tooDim, "every number is one");
    expect(rider.been() == all, "all of the old railway can be ridden");
    expect(stations.size() == RealmRails::stations().size(), "past every station");
    expect(regions.size() == static_cast<size_t>(Realm::REGIONS), "through every region");
    expect(game.found() * 5 > static_cast<int>(game.finds().size()) * 2, "and many places");
    // the lamps that one ride past did not fill
    for (; seconds < 1500.0f && game.beaconsLit() + 1 < static_cast<int>(game.beacons().size());
         seconds += each)
    {
        rider.play(game);
        game.advance(each);
        fastest = std::fmax(fastest, game.speed());
    }
    std::printf("%d lamps after %.0f s, %.0f units/s at most\n", game.beaconsLit(), seconds,
                fastest);
    // (the harbour's stands apart: a reason to lay rails of one's own)
    expect(game.beaconsLit() == static_cast<int>(game.beacons().size()) - 1,
           "and lights the great lamps beside it");
    expect(fastest > 130.0f && fastest < 200.0f, "fast where it goes down");
    expect(kept && game.aboard(), "and nobody is left waiting");
}

// Rails of the old line that are newer than what was saved.
void checkLater()
{
    const Pnt3f way(1, 0, 0);
    const auto first = [&way](RailNetwork &net) {
        std::vector<Pnt3f> points;
        for (int i = -1; i <= 61; ++i)
            points.emplace_back(10.0f * static_cast<float>(i), RailNetwork::kSea, 0.0f);
        const int a = net.addOld(points[1], way), b = net.addOld(points[61], way);
        JourneyGame::Begin begin;
        begin.edge = net.addOld(a, b, points);
        begin.front = 100.0f;
        net.setMain(a);
        return begin;
    };
    const auto later = [&way](RailNetwork &net) {
        if (net.edges().size() > 1)
            return;
        const int from = net.anchorOnOld(Pnt3f(300.0f, RailNetwork::kSea, 0.0f));
        std::vector<Pnt3f> points;
        for (int i = -1; i <= 21; ++i)
            points.emplace_back(300.0f + 10.0f * static_cast<float>(i), RailNetwork::kSea,
                                i < 2 ? 0.0f : 3.0f * static_cast<float>(i - 1));
        net.addOld(from, net.addOld(points[21], way), points);
    };
    JourneyGame before, now, again;
    before.start(overSea(), first);
    now.start(overSea(), first, later);
    expect(before.net().edges().size() == 1 && now.net().edges().size() == 3, "a fork more");
    const Pnt3f at = before.front().at;
    expect(now.load(before.save()) && !now.startsOver(), "what was kept before goes on");
    expect(now.net().edges().size() == 3 && flat(now.front().at, at) < 0.05f, "with the new rails");
    again.start(overSea(), first, later);
    expect(again.load(now.save()) && !again.startsOver() && again.net().edges().size() == 3,
           "once only");
}

// Rails of the player's own, over the sea from a short piece of old ones.
JourneyGame::Begin layShort(RailNetwork &net)
{
    std::vector<Pnt3f> points;
    for (int i = -1; i <= 23; ++i)
        points.emplace_back(10.0f * static_cast<float>(i), RailNetwork::kSea, 0.0f);
    const Pnt3f way(1, 0, 0);
    const int a = net.addOld(points[1], way), b = net.addOld(points[points.size() - 2], way);
    JourneyGame::Begin begin;
    begin.edge = net.addOld(a, b, points);
    begin.front = JourneyGame::kTrain + 10.0f;
    net.setMain(a);
    return begin;
}

void checkTrain()
{
    for (bool hill : {false, true})
    {
        JourneyGame game;
        game.start(overSea(), layShort);
        JourneyGame::Beacon beacon;
        beacon.lamp = Pnt3f(1500, 100, 60);
        beacon.name = "A Lamp";
        game.setBeacons({beacon});
        for (int i = 0; i < 100; ++i)
            game.advance(0.1f);
        expect(game.standing() && game.light() == 0.0f, "it waits");
        game.go();
        for (int i = 0; i < 200; ++i)
            game.advance(0.1f);
        expect(game.standing() && flat(game.front().at, Pnt3f(220, 7, 0)) < 2.0f,
               "it stops where the rails end");
        expect(game.step() == JourneyGame::Step::Turn, "round, or rails of one's own");
        int end = game.railsEnd();
        const auto lay = [&](float x, float y) {
            const RailNetwork::Plan plan = game.net().plan(on(end), Pnt3f(x, y, 0));
            expect(plan.ok(), "straight on is free");
            return game.lay(plan);
        };
        const int first = lay(440, 7);
        expect(game.going(), "it goes on by itself");
        expect(game.removeAnchor(first) == nullptr && game.pieces() == 0, "taken away again");
        for (int i = 2; i < 9; ++i)
            end = lay(220.0f * static_cast<float>(i), hill && (i == 4 || i == 5) ? 77.0f : 7.0f);
        game.go();
        float fastest = 0.0f, brightest = 0.0f, slowest = 1.0e9f;
        for (int i = 0; i < 1800 && !(i > 20 && game.standing()); ++i)
        {
            game.advance(0.05f);
            fastest = std::fmax(fastest, game.speed());
            brightest = std::fmax(brightest, game.light());
            if (i > 80 && game.distance() < game.route().length() - 200.0f)
                slowest = std::fmin(slowest, game.speed());
        }
        std::printf("%s: %.0f units/s at most, %.0f at least, light %.2f, lamp %.2f\n",
                    hill ? "with a hill" : "level", fastest, slowest, brightest, game.landmark());
        expect(game.standing(), "it gets to the end");
        expect(game.removeAnchor(game.railsEnd()) != nullptr && game.undo() != nullptr,
               "what it stands on stays");
        expect(game.landmark() > 0.1f, "the lamp has some of its light");
        if (hill)
        {
            expect(fastest > JourneyGame::kCruise + 25.0f && brightest > 0.75f,
                   "a hill makes it fast and bright");
            expect(slowest >= JourneyGame::kCreep - 1.0f, "and does not stop it");
        }
        else
            expect(std::fabs(fastest - JourneyGame::kCruise) < 7.0f, "level: it cruises");
        const float before = game.landmark();
        for (int trips = 0; trips < 12 && !game.lit(); ++trips)
        {
            expect(game.turnRound(), "round, and once more");
            game.go();
            for (int i = 0; i < 1600 && !(i > 40 && game.standing()); ++i)
                game.advance(0.05f);
            expect(game.landmark() >= before, "it keeps what it got");
        }
        expect(game.lit(), "and a few rides light it");
    }
    {
        JourneyGame moving;
        JourneyMap::begin(moving, overSea());
        moving.go();
        pass(moving, 2.0f);
        const RailRoute::Place was = moving.front();
        expect(moving.turnRound() && moving.speed() > 0.0f, "asked to turn while it moves");
        for (int i = 0; i < 400 && !moving.going(); ++i)
            moving.advance(0.05f);
        const RailRoute::Place now = moving.front();
        expect(moving.going() &&
                   now.forward.x * was.forward.x + now.forward.z * was.forward.z < -0.5f,
               "it stops, turns and drives on");
    }
    // a journey kept on other old rails than there are now: all but the rails
    JourneyGame other, now;
    JourneyMap::begin(now, overSea());
    other.start(overSea(), layShort);
    other.setBeacons(now.beacons());
    other.setFinds(now.finds());
    std::string text = other.save();
    text += "found " + now.finds()[2].name + '\n';
    expect(now.load(text) && now.startsOver() && now.pieces() == 0 && now.found() == 1 &&
               !now.begun(),
           "from before the old railway changed: new rails");
}

// The lever, rolling freely, steam: on a long level line with one hill.
JourneyGame onLine(float hill)
{
    JourneyGame game;
    game.start(overSea(), [hill](RailNetwork &net) {
        std::vector<Pnt3f> points;
        for (int i = -1; i <= 601; ++i)
        {
            const float x = 10.0f * static_cast<float>(i);
            const float up =
                std::fmin(1.0f, std::fmax(0.0f, 1.0f - std::fabs(x - 900.0f) / 300.0f));
            points.emplace_back(x, RailNetwork::kSea + hill * up * up * (3.0f - 2.0f * up), 0.0f);
        }
        const Pnt3f way(1, 0, 0);
        const int a = net.addOld(points[1], way), b = net.addOld(points[points.size() - 2], way);
        JourneyGame::Begin begin;
        begin.edge = net.addOld(a, b, points);
        begin.front = 200.0f;
        net.setMain(a);
        return begin;
    });
    JourneyGame::Beacon beacon;
    beacon.lamp = Pnt3f(90000, 100, 60);
    game.setBeacons({beacon});
    return game;
}

void checkDriving()
{
    using Lever = JourneyGame::Lever;
    {
        JourneyGame game = onLine(0.0f);
        game.faster();
        expect(game.lever() == Lever::Slow, "one press and it goes, slowly");
        pass(game, 4.0f);
        expect(game.speed() > 20.0f, "it does go");
        game.faster();
        expect(game.lever() == Lever::Cruise, "a notch at a time");
        pass(game, 8.0f);
        const float cruise = game.speed();
        game.faster();
        pass(game, 8.0f);
        const float full = game.speed(), left = game.steam();
        game.slower();
        game.slower();
        expect(game.lever() == Lever::Slow, "two notches down");
        pass(game, 8.0f);
        const float slow = game.speed();
        std::printf("the lever: slow %.0f, cruise %.0f, full %.0f; steam %.2f after full\n", slow,
                    cruise, full, left);
        expect(slow < 0.65f * cruise && full > 1.15f * cruise && left < 0.95f, "three speeds");
        game.slower();
        expect(game.lever() == Lever::Stop, "and none");
        pass(game, 4.0f);
        expect(game.standing(), "it stands");
        game.slower();
        pass(game, 1.0f);
        expect(game.lever() == Lever::Back && game.speed() < -10.0f, "back");
        game.faster();
        expect(game.lever() == Lever::Slow, "from back to the first");
        game.faster();
        pass(game, 4.0f);
        expect(game.speed() > 40.0f, "and on");
    }
    {
        // brakes: the soft and the hard
        float took[2] = {};
        for (const bool hard : {false, true})
        {
            JourneyGame game = onLine(0.0f);
            game.go();
            pass(game, 8.0f);
            const Pnt3f at = game.front().at;
            if (hard)
                game.brake();
            else
            {
                game.slower();
                game.slower();
            }
            for (int i = 0; i < 1000 && !game.standing(); ++i)
                game.advance(0.02f);
            took[hard ? 1 : 0] = flat(game.front().at, at);
        }
        std::printf("it stops in %.0f units, in %.0f as hard as it can\n", took[0], took[1]);
        expect(took[1] < 0.6f * took[0], "harder stops sooner");
    }
    {
        // a rush, until the steam is gone; rolling gathers it again
        JourneyGame game = onLine(0.0f);
        game.go();
        pass(game, 6.0f);
        expect(game.rush() && game.rushes(), "there is steam");
        float fastest = 0.0f, lasted = 0.0f;
        for (; lasted < 20.0f && game.rushes(); lasted += 0.05f)
        {
            game.advance(0.05f);
            fastest = std::fmax(fastest, game.speed());
        }
        expect(!game.rush(), "none is left");
        expect(fastest > 115.0f && lasted > 3.0f && lasted < 6.0f && game.light() > 0.9f,
               "fast and bright, but not for long");
        game.coast();
        pass(game, 5.0f);
        std::printf("a rush: %.0f units/s, %.1f s; %.2f of the steam after rolling 5 s, still "
                    "%.0f units/s\n",
                    fastest, lasted, game.steam(), game.speed());
        expect(game.steam() > 0.6f && game.speed() > 60.0f, "it rolls on, and gathers steam");
    }
    for (const int notch : {1, 2, 3, 4})
    {
        // from rest on a slope: the engine pulls away from its slowest
        JourneyGame game = onLine(100.0f);
        game.go();
        float t = 0.0f;
        for (; t < 30.0f && game.front().at.x < 660.0f; t += 0.02f)
            game.advance(0.02f);
        game.brake();
        pass(game, 3.0f);
        const float x = game.front().at.x;
        game.go();
        if (notch == 1)
            game.slower();
        else if (notch == 3)
            game.faster();
        else if (notch == 4)
            game.rush();
        pass(game, 3.0f);
        std::printf("%s from rest up a slope of %.2f at %.0f: %.0f units/s after 3 s\n",
                    notch == 4   ? "a rush"
                    : notch == 3 ? "full"
                    : notch == 2 ? "cruise"
                                 : "slow",
                    game.front().forward.y, x, game.speed());
        expect(game.speed() > (notch == 1 ? 25.0f : 34.0f), "it gets under way");
    }
    {
        // rolling at a hill that is too high for it: back again, and to rest
        JourneyGame game = onLine(150.0f);
        game.go();
        pass(game, 4.0f);
        game.coast();
        expect(game.coasts(), "rolling");
        float back = 0.0f, highest = 0.0f;
        for (int i = 0; i < 8000 && !game.standing(); ++i)
        {
            game.advance(0.05f);
            back = std::fmin(back, game.speed());
            highest = std::fmax(highest, game.front().at.y);
        }
        std::printf("rolling at a hill: %.0f up, back at %.0f units/s\n", highest, back);
        expect(back < -15.0f && highest < 150.0f, "it rolls back");
        expect(game.standing() && !game.coasts(), "and comes to rest");
        game.faster();
        expect(game.lever() == Lever::Slow, "and from the first notch");
        float slowest = 1.0e9f;
        for (int i = 0; i < 400; ++i)
        {
            game.advance(0.05f);
            if (i > 60)
                slowest = std::fmin(slowest, game.speed());
        }
        expect(slowest > 20.0f, "the engine takes it over");
    }
    {
        // as far in each frame as in the next, however long they are
        JourneyGame game = onLine(0.0f);
        game.go();
        pass(game, 12.0f);
        float worst = 0.0f;
        for (const float frame : {1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 47.0f})
            for (int i = 0; i < 100; ++i)
            {
                const Pnt3f was = game.front().at;
                game.advance(frame);
                worst =
                    std::fmax(worst, std::fabs(flat(game.front().at, was) / frame - game.speed()));
            }
        std::printf("a frame's way is %.2f units/s off its speed at most\n", worst);
        expect(worst < 1.5f, "it glides");
    }
    {
        JourneyGame game;
        JourneyMap::begin(game, overSea());
        game.go();
        pass(game, 3.0f);
        const int lit = game.seaLampsLit();
        expect(game.sinceWhistle() > 100.0f && game.whistle() && !game.whistle(),
               "it whistles, and not twice at once");
        pass(game, 1.0f);
        expect(game.seaLampsLit() >= lit && game.sinceWhistle() < 1.5f, "heard");
    }
}

// Those on the train sit still, far from the middle of the map too: how they
// lean and hold their arms comes from the way of the track under them.
void checkRiders()
{
    JourneyGame game;
    JourneyMap::begin(game, overSea());
    JourneyMap::Rider rider;
    TrainModel::PlacementCache cache;
    CTrack track;
    int laid = -1, frames = 0;
    float lean[3] = {}, way[3] = {}, worst = 0.0f, turns = 0.0f, farthest = 0.0f;
    double shakes = 0.0;
    for (int frame = 0; frame < 60 * 120; ++frame)
    {
        rider.play(game);
        game.advance(1.0f / 60.0f);
        if (game.route().laid() != laid)
        {
            laid = game.route().laid();
            track = game.route().track();
        }
        track.trainU = game.front().u;
        cache.update(track, TRACK_SPLINE_BSPLINE);
        const TrainModel::CarPlacement &car = cache.cars[3];
        for (int i = 2; i > 0; --i)
        {
            lean[i] = lean[i - 1];
            way[i] = way[i - 1];
        }
        lean[0] = 200.0f * car.turn;
        way[0] = 57.3f * std::atan2(car.frame[8], car.frame[10]);
        farthest = std::fmax(farthest, std::hypot(car.frame[12], car.frame[14]));
        // (not where the train turns round)
        const float turned = std::fabs(std::remainder(way[0] - way[1], 360.0f)) +
                             std::fabs(std::remainder(way[1] - way[2], 360.0f));
        if (frame < 3 || turned > 20.0f)
            continue;
        const float shake = std::fabs(lean[0] - 2.0f * lean[1] + lean[2]);
        shakes += static_cast<double>(shake);
        worst = std::fmax(worst, shake);
        turns = std::fmax(turns, std::fabs(std::remainder(way[0] - way[1], 360.0f) -
                                           std::remainder(way[1] - way[2], 360.0f)));
        ++frames;
    }
    std::printf("the riders shake by %.4f degrees a frame, %.2f at most, their cart by %.3f; up to "
                "%.0f units out\n",
                shakes / frames, worst, turns, farthest);
    expect(farthest > 1500.0f && shakes / frames < 0.02 && worst < 1.0f && turns < 0.3f,
           "they sit still");
}

// A way through a hill, and it put back.
void checkCarve()
{
    Archipelago &isles = world();
    const Realm::Site &hill = Realm::site(Realm::BEACON_HILL);
    const float y = 60.0f;
    std::vector<float> way;
    for (int i = 0; i < 260; ++i)
        way.insert(way.end(), {hill.x - 130.0f + static_cast<float>(i), y, hill.z + 40.0f});
    const auto open = [&] {
        int count = 0;
        for (size_t i = 0; i < way.size(); i += 6)
            count += solid(way[i], way[i + 1] + 3.0f, way[i + 2]) ? 0 : 1;
        return count;
    };
    const auto print = [&] {
        std::vector<int> all;
        for (float x = -140.0f; x < 140.0f; x += Land::kBlock)
            for (float z = 10.0f; z < 70.0f; z += Land::kBlock)
                for (float h = 40.0f; h < 100.0f; h += Land::kBlock)
                    all.push_back(madeAt(hill.x + x, h, hill.z + z));
        return all;
    };
    const std::vector<int> before = print();
    const int free = open();
    const int cut = isles.carve(way);
    expect(cut >= 0 && free < 100 && open() == 130, "a way is cleared through the hill");
    isles.restore(cut);
    expect(print() == before, "and put back as it was");
    way.clear();
    for (int i = 0; i < 60; ++i)
        way.insert(way.end(), {-900.0f + static_cast<float>(i), 60.0f, 300.0f});
    expect(isles.carve(way) == -1, "over the sea there is nothing to clear");
}

// Someone who leaves the old railway here and there and lays what the ghost
// shows: hardly ever is there nothing to lay, and never whichever way they
// look.
void checkWanderer()
{
    const RailNetwork::Land land = over(world());
    int looks = 0, refused = 0, stuck = 0, walks = 0;
    float longest = 0.0f, steepest = 0.0f;
    unsigned int dice = 7u;
    const auto roll = [&dice] {
        dice = dice * 1103515245u + 12345u;
        return static_cast<float>(dice >> 16 & 0x7fffu) / 32767.0f;
    };
    JourneyGame game;
    JourneyMap::begin(game, land);
    for (int station = 0; station < static_cast<int>(RealmRails::stations().size()); ++station)
    {
        if (RealmRails::stations()[static_cast<size_t>(station)].region == Realm::SUNKEN)
            continue; // (in its tube)
        RailNetwork net = game.net();
        const int leaves = JourneyMap::stationAnchor(net, station);
        // off the middle of a stretch beside it
        const int edge = net.ports(leaves)[0].edge;
        const RailNetwork::Edge from = *net.edge(edge);
        const RailNetwork::Spot spot = net.spotOn(from, from.length() * 0.5f);
        const auto place = net.at(spot);
        int end = -1;
        for (int look = 0; look < 24 && end < 0; ++look)
        {
            const float way =
                std::atan2(place.forward.z, place.forward.x) +
                (look % 2 == 0 ? 1.0f : -1.0f) * (0.2f + 0.05f * static_cast<float>(look));
            const float reach = 130.0f + 100.0f * roll();
            const RailNetwork::Plan plan =
                net.planAbout(spot, Pnt3f(place.at.x + reach * std::cos(way), 0,
                                          place.at.z + reach * std::sin(way)));
            if (plan.ok())
                end = net.add(plan);
        }
        if (end < 0)
        {
            std::printf("no way off at %s\n",
                        RealmRails::stations()[static_cast<size_t>(station)].name);
            ++stuck;
            continue;
        }
        ++walks;
        for (int piece = 0; piece < 25; ++piece)
        {
            bool laid = false;
            for (int look = 0; look < 12 && !laid; ++look)
            {
                const RailNetwork::Anchor last = *net.anchor(end);
                // (on, away from its rails)
                const float side = -net.ports(end)[0].side;
                const float way = std::atan2(side * last.way.z, side * last.way.x) +
                                  2.4f * (roll() - 0.5f) +
                                  (look > 5 ? 0.5236f * static_cast<float>(look) : 0.0f);
                const float reach = 120.0f + 120.0f * roll();
                const auto start = std::chrono::steady_clock::now();
                const RailNetwork::Plan plan = net.planAbout(
                    on(end),
                    Pnt3f(last.at.x + reach * std::cos(way), 0, last.at.z + reach * std::sin(way)),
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
                const Pnt3f at = net.anchor(end)->at;
                std::printf("stuck after %d at %.0f %.0f %.0f\n", piece, at.x, at.y, at.z);
                ++stuck;
                break;
            }
        }
    }
    std::printf("a wanderer: %d ways off the old line, %d looks, %d refused, stuck %d times, %.0f "
                "ms at most, slope %.2f\n",
                walks, looks, refused, stuck, 1000.0f * longest, steepest);
    expect(stuck == 0, "there is always a way on");
    expect(refused * 5 < looks, "and mostly where they look");
}

// The pieces round the camera: asked for, held, and let go of again; what is
// drawn covers the map once, whatever is there yet.
void checkPieces()
{
    Archipelago left;
    const std::atomic<bool> cancelled{true};
    expect(!left.prepare(cancelled) && !left.ready(), "left while it loads: not ready");
    Archipelago &isles = world();
    std::set<int> held;
    size_t wide = 0;
    for (const Archipelago::Mesh &mesh : isles.widePieces())
    {
        held.insert(mesh.number);
        wide += mesh.chunk.solid.memory.size();
    }
    const size_t always = held.size();
    std::vector<int> shown, dropped;
    std::vector<Archipelago::Mesh> taken;
    const auto holds = [&](int number) { return held.count(number) != 0; };
    const auto none = [](int) { return false; };
    const auto covers = [&] {
        double area = 0.0;
        for (int number : shown)
            if (number != Archipelago::pieceCount() - 1)
            {
                const double side =
                    static_cast<double>(1 << Archipelago::pieceOf(number).level) * 80.0;
                area += side * side;
            }
        return area;
    };
    float slowest = 0.0f;
    size_t most = 0;
    int windows = 0, lamps = 0;
    for (float glow : isles.lighting.regionGlow)
        expect(glow == 1.0f, "all regions use the original glow by default");
    expect(isles.lighting.windowEmission == 0.0f, "unlit panes by default");
    double least = 1.0e18, biggest = 0.0;
    // a ride of 1,500 units at 150 a second, 30 pictures a second
    for (int i = 0; i < 300; ++i)
    {
        const float eye[3] = {-700.0f + 5.0f * static_cast<float>(i), 60.0f, 200.0f};
        const auto start = std::chrono::steady_clock::now();
        const std::vector<int> residents(held.begin(), held.end());
        isles.choose(eye, holds, none, shown, dropped, Archipelago::kKeep, &residents);
        taken.clear();
        isles.take(taken, 4);
        slowest = std::fmax(
            slowest,
            std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
        for (int number : dropped)
            held.erase(number);
        for (const Archipelago::Mesh &mesh : taken)
        {
            held.insert(mesh.number);
            for (const BlockMesh::Mesh *part : {&mesh.chunk.solid, &mesh.chunk.glass})
                for (const BlockMesh::Range &range : part->ranges)
                    for (int face = range.first; face < range.first + range.count; face += 4)
                    {
                        const auto *v = part->memory.data() + face;
                        const int tag = v->normal[3];
                        if (!tag)
                            continue;
                        const int region = Realm::regionAt((v[0].pos[0] + v[2].pos[0]) * 0.5f,
                                                           (v[0].pos[2] + v[2].pos[2]) * 0.5f);
                        expect(std::abs(tag) == region + 1 && v[1].normal[3] == tag &&
                                   v[2].normal[3] == tag && v[3].normal[3] == tag,
                               "one region per face");
                        if (tag < 0)
                        {
                            ++windows;
                            expect(range.texture == LandTextures::WINDOW, "window lighting tag");
                        }
                        else
                        {
                            ++lamps;
                            expect(range.texture == LandTextures::LANTERN_SMALL,
                                   "lantern lighting tag");
                        }
                    }
        }
        most = (std::max)(most, held.size());
        const double area = covers();
        least = (std::min)(least, area);
        biggest = (std::max)(biggest, area);
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
    std::printf("%d pieces always there (%d vertices); %d at most on a fast ride, choosing %.1f "
                "ms at most\n",
                static_cast<int>(always), static_cast<int>(wide), static_cast<int>(most),
                1000.0f * slowest);
    expect(least == biggest && least == 6400.0 * 6400.0, "the map is covered once at every moment");
    expect(windows && lamps, "the ride encountered regional windows and lamps");
    std::printf("%d held after it\n", static_cast<int>(held.size()));
    expect(most < 520, "and never more than what is near is held");
    // one jump to the other end of the map
    const float there[3] = {2900.0f, 60.0f, -2900.0f};
    isles.choose(there, holds, [](int) { return true; }, shown, dropped);
    for (int number : dropped)
        held.erase(number);
    expect(held.size() < always + 40, "all let go of after a jump");
    const float peak[3] = {Realm::kPeakX, 750, Realm::kPeakZ};
    const auto all = [](int) { return true; };
    isles.choose(peak, all, none, shown, dropped, 1.0f);
    // 160 units east of the observatory, outside the beacon's special
    // refinement. A global 400-unit ceiling loses this nearby slope.
    const int slope = Archipelago::numberOf({0, 42, 9});
    expect(covers() == least && std::find(shown.begin(), shown.end(), slope) != shown.end(),
           "the slopes around Cloud Peak are still in reach at 750");
    for (int id : shown)
        expect(std::find(dropped.begin(), dropped.end(), id) == dropped.end(),
               "pressure never evicts shown children");
    Archipelago::Mesh late;
    late.number = slope;
    expect(isles.current(late, peak) && !isles.current(late, there), "skip late work after a jump");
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
    JourneySound::set({1.0e6f, 1.0f, true, 1.0f, 1.0f});
    expect(loudest(3.0) < 32700, "no speed is too much for it");
}
} // namespace

int main()
{
    const std::atomic<bool> cancel{false};
    const auto start = std::chrono::steady_clock::now();
    expect(world().prepare(cancel) && world().ready(), "the map is there");
    std::printf("the map: %.1f s\n",
                std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
    checkOldRailway();
    checkRide();
    checkTrain();
    checkCarve();
    checkWanderer();
    checkPieces();
    checkSound();
    checkLater();
    checkDriving();
    checkRiders();
    if (failures)
        std::printf("%d failures\n", failures);
    else
        std::printf("JourneyCheck passed\n");
    return failures ? 1 : 0;
}
