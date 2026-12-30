// Light the Archipelago without a window (Realm, RealmRails, RailNetwork,
// JourneyGame): the old era's railway is whole, stands on something everywhere
// and leaves the train its room; who rides all of it lights every great lamp
// and passes nearly every place; the player's own rails can leave it anywhere;
// the slopes make the train's speed and the speed its light; the pieces of the
// map are made round the camera and let go of again. And its expedition: what the
// years left of the railway, the five who wait along it, what each lets the
// player lay, what was saved before there was one, and the layers of its music.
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
#include "PlayerController.h"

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
std::atomic<int> failures{0}; // (some of the checks run beside each other)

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

float apart(const Pnt3f &a, const Pnt3f &b)
{
    return std::hypot(flat(a, b), a.y - b.y);
}

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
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
        int hanging = 0, blocked = 0, touched = 0, places = 0;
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
                // the grand train as wide and high as it is, square to its rails
                block = Land::AIR;
                const float kWide = TrainModel::kGrandHalfWidth, kTop = Land::kTrainAbove;
                for (int k = -2; k <= 2 && block == Land::AIR; ++k)
                    for (float up = 2.0f; block == Land::AIR; up = std::fmin(up + 0.65f, kTop))
                    {
                        const float side = 0.5f * kWide * static_cast<float>(k);
                        const float x = at.x - way.z / over * side - way.x * way.y / over * up,
                                    y = at.y + over * up,
                                    z = at.z + way.x / over * side - way.z * way.y / over * up;
                        block = solid(x, y, z) ? madeAt(x, y, z) : block;
                        if (up == kTop)
                            break;
                    }
                if (block != Land::AIR && ++out.touched <= 8)
                    std::printf("the grand train touches %d at %.0f %.0f %.0f\n", block, at.x, at.y,
                                at.z);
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
    int hanging = 0, blocked = 0, touched = 0, places = 0;
    for (const Seen &part : parts)
    {
        all += part.all;
        gap = std::fmax(gap, part.gap);
        steepest = std::fmax(steepest, part.steepest);
        bend = std::fmax(bend, part.bend);
        hanging += part.hanging;
        blocked += part.blocked;
        touched += part.touched;
        places += part.places;
    }
    std::printf("the old railway: %.0f units in %d stretches, %d forks, %d buffer stops; ends "
                "%.2f apart at most, slope %.2f, tightest %.0f; of %d places %d hang, %d are "
                "blocked, %d touch the grand train\n",
                all, static_cast<int>(net.edges().size()), forks, ends, gap, steepest, 1.0f / bend,
                places, hanging, blocked, touched);
    expect(all > 24000.0f && forks >= 15, "it is all there");
    expect(gap < 0.05f, "with no gap");
    expect(steepest < 0.40f && 1.0f / bend > 25.0f, "and nothing a train cannot take");
    expect(hanging == 0, "it stands on something everywhere");
    expect(blocked == 0, "and the train has its room");
    expect(touched == 0, "the grand train too, and a little over its chimney");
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
    expect(fastest > 95.0f && fastest < 160.0f, "fast where it goes down");
    expect(kept, "it was kept on the way");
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

// Rails laid ahead of a train that stands, or that nobody is on, do not set it
// off: it waits for its driver's lever, however it came to stand there.
void checkWaits()
{
    enum class How
    {
        Ran,     // to the broken end, under steam
        Coasted, // there, off the lever
        Left,    // jumped off on the way
        Called   // coming to somebody on foot
    };
    for (const How how : {How::Ran, How::Coasted, How::Left, How::Called})
    {
        JourneyGame game;
        game.start(overSea(), layShort);
        JourneyGame::Body off;
        off.state = JourneyGame::Body::Walking;
        off.feet = Pnt3f(230, 7, 12);
        game.go();
        game.faster();
        pass(game, 1.0f);
        if (how == How::Coasted)
            game.coast();
        if (how == How::Left || how == How::Called)
            game.setBody(off);
        if (how == How::Called)
        {
            pass(game, 1.0f);
            game.rollIn();
        }
        // (left alone it brakes; rails are laid while it still rolls, too)
        if (how == How::Ran || how == How::Coasted)
        {
            for (int i = 0; i < 1200 && !(i > 40 && game.standing()); ++i)
                game.advance(0.05f);
            expect(game.standing() && game.lever() == JourneyGame::Stop && game.speed() == 0.0f,
                   "where the rails end the lever is at none");
        }
        const RailNetwork::Plan plan = game.net().plan(on(game.railsEnd()), Pnt3f(440, 7, 0));
        expect(plan.ok() && game.lay(plan) >= 0, "rails ahead of it");
        const Pnt3f stood = game.front().at;
        const auto waits = [&](float seconds, const char *what) {
            float moved = 0.0f;
            bool still = game.lever() == JourneyGame::Stop && game.speed() == 0.0f;
            for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i)
            {
                game.advance(1.0f / 60.0f);
                still = still && game.speed() == 0.0f && game.lever() == JourneyGame::Stop;
                moved = std::fmax(moved, apart(game.front().at, stood));
            }
            expect(still && moved == 0.0f, what);
        };
        waits(5.0f, "new rails, and it stays where it stands");
        game.setBody(off);
        game.faster();
        waits(5.0f, "W on foot is for walking");
        expect(game.undo() == nullptr && game.redo() == nullptr, "taken up and laid again");
        waits(1.0f, "not then either");
        game.setBody(JourneyGame::Body());
        waits(5.0f, "nor by getting on it");
        game.faster();
        pass(game, 3.0f);
        expect(game.speed() > 0.0f && apart(game.front().at, stood) > 1.0f,
               "W, on the train: it sets off");
    }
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
        for (int i = 0; i < 100; ++i)
            game.advance(0.05f);
        expect(game.standing() && flat(game.front().at, Pnt3f(220, 7, 0)) < 2.0f,
               "rails ahead do not set it off");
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
            expect(fastest > game.cruise() + 20.0f && brightest > 0.75f,
                   "a hill makes it fast and bright");
            expect(slowest >= JourneyGame::kCreep - 1.0f, "and does not stop it");
        }
        else
            expect(std::fabs(fastest - game.cruise()) < 7.0f, "level: it cruises");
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
        // no faster than somebody walks beside it
        expect(game.speed() > 6.0f && game.speed() <= 16.0f, "it does go");
        game.faster();
        expect(game.lever() == Lever::Leisure, "a notch at a time");
        pass(game, 6.0f);
        const float leisure = game.speed();
        game.faster();
        expect(game.lever() == Lever::Cruise, "and another");
        pass(game, 8.0f);
        const float cruise = game.speed();
        game.faster();
        expect(game.lever() == Lever::Full, "to the last");
        game.faster();
        expect(game.lever() == Lever::Full, "of four");
        pass(game, 8.0f);
        const float full = game.speed(), left = game.steam();
        for (int i = 0; i < 3; ++i)
            game.slower();
        expect(game.lever() == Lever::Slow, "three notches down");
        pass(game, 10.0f);
        const float slow = game.speed();
        std::printf("the lever: slow %.0f, leisure %.0f, cruise %.0f, full %.0f; steam %.2f after "
                    "full\n",
                    slow, leisure, cruise, full, left);
        expect(slow > 8.0f && slow <= 16.0f, "slow is slow");
        expect(leisure > 23.0f && leisure < 34.0f && cruise > 53.0f && cruise < 72.0f &&
                   full > 95.0f && full < 127.0f && left < 0.95f,
               "four speeds");
        game.slower();
        expect(game.lever() == Lever::Stop, "and none");
        pass(game, 4.0f);
        expect(game.standing(), "it stands");
        game.slower();
        pass(game, 1.0f);
        expect(game.lever() == Lever::Back && game.speed() < -10.0f, "back");
        game.faster();
        expect(game.lever() == Lever::Stop && !game.coasts() && !game.rushes(),
               "from back to none, not on");
        pass(game, 4.0f);
        expect(game.standing(), "and there it stays");
        game.faster();
        expect(game.lever() == Lever::Slow, "only then to the first");
        // off the reverse at once, however often: a notch for each press
        while (game.lever() > Lever::Stop)
            game.slower();
        pass(game, 4.0f);
        game.slower();
        game.faster();
        const int first = game.lever();
        game.faster();
        expect(first == Lever::Stop && game.lever() == Lever::Slow, "R, 0, 1");
        game.faster();
        game.faster();
        pass(game, 5.0f);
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
                while (game.lever() > Lever::Stop)
                    game.slower();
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
    for (const int notch : {1, 2, 3, 4, 5})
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
        if (notch == 5)
            game.rush();
        else
        {
            while (game.lever() > notch)
                game.slower();
            while (game.lever() < notch)
                game.faster();
        }
        pass(game, 3.0f);
        constexpr const char *names[] = {"", "slow", "leisure", "cruise", "full", "a rush"};
        constexpr float least[] = {0.0f, 6.0f, 18.0f, 28.0f, 45.0f, 60.0f};
        std::printf("%s from rest up a slope of %.2f at %.0f: %.0f units/s after 3 s\n",
                    names[notch], game.front().forward.y, x, game.speed());
        expect(game.speed() > least[notch], "it gets under way");
        expect(notch != 1 || game.speed() <= 16.0f, "and slowly at the first notch");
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
        expect(slowest > JourneyGame::kCreep - 2.0f, "the engine takes it over");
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
    expect(most < 800, "and never more than what is near is held");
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
    Archipelago::Mesh nearby;
    nearby.number = Archipelago::numberOf({0, 40, 40});
    const float approach[] = {-275.f, 60.f, 40.f};
    expect(isles.current(nearby, approach),
           "prepare detailed trees before the old 260-unit boundary");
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
// The expedition's rails (RealmRails::WEATHERED): what is left of the old
// railway, and that each of its five crossings can be mended with what one has
// from the first.
int mend(JourneyGame &game, int crossing)
{
    const int from = JourneyMap::crossingEnd(game.net(), crossing, false),
              to = JourneyMap::crossingEnd(game.net(), crossing, true);
    const RailNetwork::Plan plan = game.allowed(game.net().plan(on(from), on(to)));
    const RealmRails::Gap &gap = RealmRails::crossings()[static_cast<size_t>(crossing)];
    std::printf("%s: %.0f units, %d pieces, slope %.2f%s%s\n", gap.name, plan.length, plan.spans,
                plan.steepest, plan.why ? ": " : "", plan.why ? plan.why : "");
    expect(plan.ok(), "each crossing can be mended with the first blueprint");
    if (!plan.ok())
        return 0;
    expect(plan.length / static_cast<float>(plan.spans) < 103.0f, "in pieces it has the span for");
    expect(game.lay(plan) >= 0, "laid");
    return plan.spans;
}

void checkWeathered()
{
    using namespace RealmRails;
    JourneyGame whole, game;
    JourneyMap::begin(whole, over(world()));
    JourneyMap::begin(game, over(world()), WEATHERED);
    expect(!whole.expedition() && whole.net().edges().size() == 137, "the old days: all of it");
    expect(game.expedition() && game.beacons().size() == whole.beacons().size() &&
               game.finds().size() == whole.finds().size(),
           "the expedition: the same map, others who wait");
    float left = 0.0f, all = 0.0f;
    for (const RailNetwork::Edge &edge : whole.net().edges())
        all += edge.length();
    // (without the yards' sidings: those are no part of the line)
    const auto siding = [&game](const RailNetwork::Edge &edge) {
        for (const RailRoute::Points::Siding &each : game.points().sidings)
            if (std::count(each.sources.begin(), each.sources.end(), edge.rails->source) != 0)
                return true;
        return false;
    };
    for (const RailNetwork::Edge &edge : game.net().edges())
        left += siding(edge) ? 0.0f : edge.length();
    std::printf("what is left: %.0f of %.0f units, %.1f%% (%.1f%% by the table)\n", left, all,
                100.0f * left / all, 100.0f * share(WEATHERED));
    expect(left > 0.55f * all && left < 0.60f * all, "nearly three fifths of it is left");
    expect(share(INTACT) == 1.0f && std::fabs(share(WEATHERED) - left / all) < 0.01f,
           "as the table has it");
    for (size_t i = 0; i < stations().size(); ++i)
    {
        const int anchor = JourneyMap::stationAnchor(game.net(), static_cast<int>(i));
        expect(anchor >= 0 && !game.net().ports(anchor).empty(), "every station still has rails");
    }
    expect(crossings().size() == static_cast<size_t>(CROSSINGS), "five crossings");
    for (int i = 0; i < CROSSINGS; ++i)
    {
        const Gap &gap = crossings()[static_cast<size_t>(i)];
        const int from = JourneyMap::crossingEnd(game.net(), i, false),
                  to = JourneyMap::crossingEnd(game.net(), i, true);
        expect(from >= 0 && to >= 0 && from != to, "with an anchor on each side");
        expect(game.era().broken(i) && !whole.era().broken(i), "broken, and whole before");
        for (const RailNetwork::Edge &edge : game.net().edges())
            expect(!((edge.a == from && edge.b == to) || (edge.a == to && edge.b == from)),
                   "and no rails between them");
        const Line &line = lines()[static_cast<size_t>(gap.line)];
        for (int pier : gap.piers)
        {
            const Point p = at(line, pier);
            expect(std::any_of(game.net().anchors().begin(), game.net().anchors().end(),
                               [&p](const RailNetwork::Anchor &anchor) {
                                   return flat(anchor.at, Pnt3f(p.x, p.y, p.z)) < 0.5f;
                               }),
                   "the piers between them stand");
        }
    }
    int samples[CROSSINGS] = {}, none = 0;
    for (const Sample &sample : RealmRails::samples())
        if (const int gap = gapAt(sample); gap >= 0 && gap < CROSSINGS)
            ++samples[gap];
        else
            none += gap < 0 ? 1 : 0;
    expect(*std::min_element(samples, samples + CROSSINGS) > 5 && none > 1000,
           "and the land can tell which of its bridges are gone");
    for (size_t i = 0; i < game.stations().size(); ++i)
        expect(!game.joined(static_cast<int>(i)), "nobody can be reached yet");

    // one after another they open the map
    int anchors = 0;
    for (int i = 0; i < CROSSINGS; ++i)
    {
        const int spans = mend(game, i);
        anchors += spans - 1;
        expect(game.newCrossing() == i && game.newCrossing() < 0, "it says so, once");
        expect(!game.era().broken(i), "whole again");
    }
    expect(game.anchorsUsed() == anchors && anchors <= game.abilities().anchors,
           "with fewer anchors than there are");
    int reached = 0;
    for (size_t i = 0; i < game.stations().size(); ++i)
        reached += game.stations()[i].traveler >= 0 && game.joined(static_cast<int>(i)) ? 1 : 0;
    expect(reached == Expedition::TRAVELERS, "now a train can go to every traveler");
    while (game.net().edges().back().rails->old == false)
        expect(game.undo() == nullptr, "taken back");
    expect(game.anchorsUsed() == 0 && game.era().broken(BROOK_BRIDGE) &&
               game.era().broken(STRAIT_BRIDGE),
           "every anchor is there again, and the crossings are broken");
}

// All of the story: mended, ridden, everyone aboard.
void checkExpedition()
{
    JourneyGame game;
    JourneyMap::begin(game, over(world()), RealmRails::WEATHERED);
    expect(game.cars() == 1 && game.awake() == 0.0f && game.weather().rain > 0.5f &&
               game.hour() == game.progress().watch.hour(),
           "alone in the rain");
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
        mend(game, i);
    JourneyMap::Rider rider;
    std::vector<int> order;
    std::string half;
    const float each = 0.05f;
    float seconds = 0.0f, slowest = 1.0e9f;
    bool wakes = true, grows = true;
    for (; seconds < 1200.0f && order.size() < 5; seconds += each)
    {
        rider.play(game);
        game.advance(each);
        slowest = game.reuniting() >= 0 ? (std::min)(slowest, std::fabs(game.speed())) : slowest;
        if (const int traveler = game.newTraveler(); traveler >= 0)
        {
            order.push_back(traveler);
            grows = grows && game.cars() == 1 + static_cast<int>(order.size());
            wakes = wakes &&
                    game.era().era(Expedition::blueprint(traveler).region) == RegionEra::Revived;
            std::printf("%s after %.0f s: span %.0f\n", Expedition::blueprint(traveler).who,
                        seconds, game.abilities().span);
            if (order.size() == 2)
                half = game.save();
        }
    }
    expect(order.size() == 5 && slowest == 0.0f, "the train stops for each of the five");
    expect(grows && wakes && game.cars() == 6, "a car more each time, and their towns wake");
    pass(game, 45.0f);
    expect(game.abilities().span == 260.0f && game.awake() > 4.9f && game.weather().rain == 0.0f,
           "all their blueprints, and the sky clears");

    // kept half way
    expect(JourneyMap::networkOf(half) == RealmRails::WEATHERED, "it knows what it is");
    JourneyGame again;
    JourneyMap::begin(again, over(world()), JourneyMap::networkOf(half));
    expect(again.load(half) && !again.startsOver() && again.cars() == 3 && again.standing(),
           "kept: two aboard");
    expect(again.progress().blueprints.aboard(order[0]) &&
               again.progress().blueprints.aboard(order[1]) && again.awake() >= 2.0f &&
               again.abilities().span < 260.0f && !again.era().broken(RealmRails::STRAIT_BRIDGE) &&
               again.newCrossing() < 0 && again.newTraveler() < 0,
           "whom, and what is mended; none of it told again");
    expect(game.load(half) && game.save() == again.save(),
           "over another journey it is the same as over none");
    JourneyGame intact;
    JourneyMap::begin(intact, over(world()));
    const std::string before = intact.save();
    if (intact.load(half))
        expect(!intact.expedition() && intact.cars() == 6, "and not one of the old days");
    else
        expect(intact.save() == before, "or refused");
}

// The lever's speeds as numbers, for every furnace there is; and the train
// without anybody who waits for it.
void checkPaces()
{
    using Lever = JourneyGame::Lever;
    JourneyGame game;
    JourneyMap::begin(game, over(world()), RealmRails::WEATHERED);
    for (int aboard = 0; aboard <= Expedition::TRAVELERS; ++aboard)
    {
        if (aboard > 0)
            game.progress().blueprints.reunite(aboard - 1);
        const float slow = game.speedOf(Lever::Slow), leisure = game.speedOf(Lever::Leisure),
                    cruise = game.speedOf(Lever::Cruise), full = game.speedOf(Lever::Full);
        expect(game.speedOf(Lever::Stop) == 0.0f, "none at all");
        expect(slow >= 10.0f && slow <= 14.0f && leisure >= 26.0f && leisure <= 32.0f &&
                   cruise >= 56.0f && cruise <= 70.0f && full >= 100.0f && full <= 125.0f &&
                   full + JourneyGame::kRush <= 150.0f,
               "each notch within its bounds, whatever is burnt");
        expect(cruise == game.cruise() && game.cars() == 1 + aboard &&
                   game.train() == TrainModel::grandLength(1 + aboard),
               "a car more for each");
    }
    static_assert(JourneyGame::kCreep <= 10.0f && JourneyGame::kBack <= 14.0f,
                  "nor back in a hurry");

    // nobody waits: nobody is stopped for, and nothing is missed
    JourneyGame alone;
    JourneyMap::begin(alone, over(world()), RealmRails::WEATHERED);
    alone.setTravelersEnabled(false);
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
        mend(alone, i);
    JourneyMap::Rider rider;
    float seconds = 0.0f;
    int came = 0;
    bool met = false, jumps = false, grew = false;
    for (; seconds < 1200.0f && came < Expedition::TRAVELERS; seconds += 0.05f)
    {
        rider.play(alone);
        const Pnt3f before = alone.front().at;
        const int cars = alone.cars();
        alone.advance(0.05f);
        met = met || alone.meeting();
        if (alone.newTraveler() >= 0)
            ++came;
        grew = grew || alone.cars() != cars;
        const Pnt3f now = alone.front().at;
        jumps = jumps || std::hypot(now.x - before.x, now.z - before.z) > 10.0f;
    }
    std::printf("without travelers: %d cars after %.0f s, span %.0f\n", alone.cars(), seconds,
                alone.abilities().span);
    expect(came == Expedition::TRAVELERS && !met && !jumps,
           "every blueprint, and no stop for them");
    expect(!grew && alone.cars() == 1 && alone.train() == TrainModel::grandLength(1),
           "and not a car more: the train stays as it set out");
    // as many as one likes, for as long as one likes
    alone.setCars(4);
    const std::string four = alone.save();
    for (int i = 0; i < 20 * 60; ++i)
    {
        rider.play(alone);
        alone.advance(0.05f);
        grew = grew || alone.cars() != 4;
    }
    JourneyGame kept;
    JourneyMap::begin(kept, over(world()), RealmRails::WEATHERED);
    kept.setTravelersEnabled(false);
    expect(!grew && kept.load(four) && kept.cars() == 4 && kept.save() == four,
           "asked for, they stay, and are kept");
    kept.setTowns(false);
    kept.setTowns(true);
    expect(kept.cars() == 4, "whatever becomes of the towns");
    expect(alone.abilities().span == 260.0f, "as with them");
}

// How far a part reaches, in the world's directions.
struct Extent
{
    Pnt3f low = Pnt3f(1.0e9f, 1.0e9f, 1.0e9f), high = Pnt3f(-1.0e9f, -1.0e9f, -1.0e9f);
};
Extent extentOf(const TrainModel::Part &part)
{
    Extent extent;
    const std::vector<TrainModel::Vertex> &all = TrainModel::vertices();
    for (int i = part.first; i < part.first + part.count; ++i)
    {
        const float *const v = all[static_cast<size_t>(i)].position, *const m = part.model;
        const Pnt3f at(m[0] * v[0] + m[4] * v[1] + m[8] * v[2] + m[12],
                       m[1] * v[0] + m[5] * v[1] + m[9] * v[2] + m[13],
                       m[2] * v[0] + m[6] * v[1] + m[10] * v[2] + m[14]);
        extent.low = Pnt3f(std::fmin(extent.low.x, at.x), std::fmin(extent.low.y, at.y),
                           std::fmin(extent.low.z, at.z));
        extent.high = Pnt3f(std::fmax(extent.high.x, at.x), std::fmax(extent.high.y, at.y),
                            std::fmax(extent.high.z, at.z));
    }
    return extent;
}

// Somebody on foot: two legs, side by side, that never cross.
void checkFigure()
{
    using TrainModel::Pose;
    float hips[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, TrainModel::hipHeight(), 0, 1};
    const auto figure = [&hips](Pose pose, float phase, float speed) {
        std::vector<TrainModel::Part> parts;
        TrainModel::personPose(0, hips, pose, phase, speed, 1.3f, parts);
        return parts;
    };
    // (the first four parts: a leg and its trousers, and the other's)
    constexpr size_t kLeft = 0, kRight = 2;
    const float turn = 6.2831853f;
    float nearest = 1.0e9f, widest = 0.0f, sunk = 0.0f, floats = 0.0f;
    bool against = true, even = true;
    for (const Pose pose : {Pose::Idle, Pose::Walk, Pose::Run, Pose::Jump, Pose::Glide, Pose::Swim})
        for (int k = 0; k < 32; ++k)
        {
            const float phase = turn * static_cast<float>(k) / 32.0f;
            const float speed = pose == Pose::Idle ? 0.0f : pose == Pose::Walk ? 0.6f : 1.0f;
            const std::vector<TrainModel::Part> parts = figure(pose, phase, speed);
            const Extent left = extentOf(parts[kLeft]), right = extentOf(parts[kRight]);
            nearest = std::fmin(nearest, right.low.x - left.high.x);
            if (pose == Pose::Idle)
                even = even && std::fabs(left.low.z - right.low.z) < 0.01f &&
                       std::fabs(left.high.z - right.high.z) < 0.01f &&
                       left.high.z - left.low.z < 1.0f && std::fabs(left.low.y) < 0.1f &&
                       std::fabs(right.low.y) < 0.1f;
            if (pose != Pose::Walk && pose != Pose::Run)
                continue;
            // one forward when the other is back; a foot always on the ground
            const float a = left.low.z + left.high.z, b = right.low.z + right.high.z;
            against = against && std::fabs(a + b) < 0.05f;
            widest = std::fmax(widest, 0.5f * std::fabs(a - b));
            const float foot = std::fmin(left.low.y, right.low.y);
            sunk = std::fmax(sunk, -foot);
            floats = std::fmax(floats, foot);
        }
    std::printf("on foot: %.2f between the legs at least, steps %.1f wide, soles %.2f under the "
                "ground and %.2f over it at most\n",
                nearest, widest, sunk, floats);
    expect(nearest > 0.0f, "the legs never cross");
    expect(even, "at rest they stand side by side, on the ground");
    expect(against && widest > 1.0f, "walking they go one against the other");
    expect(sunk < 0.45f && floats < 0.25f, "on the ground");
    // it comes to rest wherever it is in its stride, and a stride ends as it begins
    const auto same = [](const std::vector<TrainModel::Part> &a,
                         const std::vector<TrainModel::Part> &b) {
        float most = 0.0f;
        for (size_t i = 0; i < a.size(); ++i)
            for (int k = 0; k < 16; ++k)
                most = std::fmax(most, std::fabs(a[i].model[k] - b[i].model[k]));
        return a.size() == b.size() ? most : 1.0e9f;
    };
    const std::vector<TrainModel::Part> rests = figure(Pose::Walk, 1.4f, 0.0f);
    const Extent left = extentOf(rests[kLeft]), right = extentOf(rests[kRight]);
    expect(std::fabs(left.low.z - right.low.z) < 0.01f, "it stops with its feet together");
    expect(same(figure(Pose::Walk, 0.0f, 0.6f), figure(Pose::Walk, turn, 0.6f)) < 0.001f,
           "round and round without a jolt");
    // those in the train still sit, their legs forward
    std::vector<TrainModel::Part> sits;
    TrainModel::person(0, hips, 1.0f, 0.0f, 1.3f, sits);
    const Extent legs = extentOf(sits[0]);
    expect(legs.high.z > 1.5f && legs.low.y > TrainModel::hipHeight() - 1.0f, "seated");
}

// Do two boxes of the train touch?
bool touch(const TrainModel::CarBox &a, const TrainModel::CarBox &b)
{
    const Pnt3f mine[3] = {a.side, a.up, a.forward}, its[3] = {b.side, b.up, b.forward};
    const Pnt3f off(b.at.x - a.at.x, b.at.y - a.at.y, b.at.z - a.at.z);
    const auto apart = [&](const Pnt3f &axis) {
        if (dot(axis, axis) < 1.0e-6f)
            return false;
        const auto reach = [&axis](const Pnt3f(&way)[3], const Pnt3f &half) {
            return half.x * std::fabs(dot(way[0], axis)) + half.y * std::fabs(dot(way[1], axis)) +
                   half.z * std::fabs(dot(way[2], axis));
        };
        return std::fabs(dot(off, axis)) > reach(mine, a.half) + reach(its, b.half);
    };
    for (int i = 0; i < 3; ++i)
    {
        if (apart(mine[i]) || apart(its[i]))
            return false;
        for (const Pnt3f &other : its)
            if (apart(mine[i] * other))
                return false;
    }
    return true;
}

// The grand train on all of the old railway: its cars keep apart in every bend,
// lie over the rails, and end where the game says the train does.
void checkGrand()
{
    JourneyGame game;
    JourneyMap::begin(game, over(world()));
    JourneyMap::Rider rider;
    TrainModel::setVehicles(6);
    CTrack track;
    std::vector<TrainModel::CarBox> boxes;
    int laid = -1, places = 0;
    bool whole = true, apart = true;
    float off = 0.0f, high = 0.0f, longest = 0.0f, shortest = 1.0e9f;
    const int all = static_cast<int>(game.net().edges().size());
    for (int step = 0; step < 20 * 1500 && rider.been() < all; ++step)
    {
        rider.play(game);
        game.advance(0.05f);
        if (step % 5 != 0)
            continue;
        if (game.route().laid() != laid)
        {
            laid = game.route().laid();
            track = game.route().track();
        }
        track.trainU = game.front().u;
        TrainModel::carBoxes(track, TRACK_SPLINE_BSPLINE, boxes);
        whole = whole && boxes.size() == 7;
        if (boxes.size() != 7)
            break;
        ++places;
        for (size_t i = 0; i < boxes.size(); ++i)
        {
            for (size_t k = i + 1; k < boxes.size(); ++k)
                if (boxes[i].vehicle != boxes[k].vehicle)
                    apart = apart && !touch(boxes[i], boxes[k]);
            // its underside is over the rails, and not beside them
            const TrainModel::CarBox &box = boxes[i];
            const float down = box.half.y + TrainModel::kGrandBottom;
            const Pnt3f under(box.at.x - box.up.x * down, box.at.y - box.up.y * down,
                              box.at.z - box.up.z * down);
            const float top = game.net().railSurfaceAt(under.x, under.y, under.z);
            off = std::fmax(off, std::fabs(top - under.y));
            high = std::fmax(high, 2.0f * box.half.y + TrainModel::kGrandBottom);
        }
        const TrainModel::CarBox &last = boxes.back();
        const Pnt3f end(last.at.x - last.forward.x * last.half.z,
                        last.at.y - last.forward.y * last.half.z,
                        last.at.z - last.forward.z * last.half.z);
        const Pnt3f front = game.front().at;
        const float reach = std::hypot(flat(end, front), end.y - front.y);
        longest = std::fmax(longest, reach);
        shortest = std::fmin(shortest, reach);
    }
    std::printf("the grand train at %d places: %.1f to %.1f from end to end (%.1f of rails), its "
                "middle up to %.2f off them\n",
                places, shortest, longest, game.train(), off);
    expect(whole && places > 1000, "two boxes for the engine and one for each coach");
    expect(apart, "no car touches another, in any bend");
    expect(off < 1.6f, "they lie over their rails");
    expect(longest < game.train() + 6.0f && longest > game.train() - 4.0f,
           "as long as the game takes it to be");
    static_assert(TrainModel::kGrandTop > 6.0f && TrainModel::kGrandHalfWidth > 2.5f,
                  "a real train, not a minecart");
    expect(high <= TrainModel::kGrandTop + 0.01f, "no higher than it says");
    // a loop has the minecarts
    track.open = false;
    TrainModel::carBoxes(track, TRACK_SPLINE_BSPLINE, boxes);
    expect(boxes.empty(), "none on a closed track");
}

// On foot along every stretch of the old railway, with nothing else to stand
// on: nobody falls through, off a bridge or out of a bend.
void checkOnFoot()
{
    JourneyGame game;
    JourneyMap::begin(game, over(world()));
    const RailNetwork &net = game.net();
    PlayerController player;
    PlayerController::World bare;
    bare.solid = [](float, float, float) { return false; };
    bare.water = [](float, float, float) { return PlayerController::kDry; };
    bare.rails = [&net](float x, float low, float high, float z) {
        return net.railBlocks(x, low, high, z);
    };
    player.setWorld(bare);
    int walked = 0, fell = 0, stuck = 0;
    long asked = 0;
    float way = 0.0f, deepest = 0.0f;
    const auto start = std::chrono::steady_clock::now();
    for (const RailNetwork::Edge &edge : net.edges())
    {
        const float length = edge.length();
        if (length < 12.0f)
            continue;
        ++walked;
        const Pnt3f from = edge.along(2.0f).at;
        player.place(Pnt3f(from.x, from.y + 1.5f, from.z));
        float along = 2.0f, seconds = 0.0f;
        PlayerController::Input input;
        input.ahead = 1.0f;
        input.fast = walked % 2 == 0;
        bool falls = false;
        for (; along < length - 4.0f && seconds < length / 8.0f && !falls; seconds += 1.0f / 30.0f)
        {
            const Pnt3f ahead = edge.along((std::min)(length, along + 5.0f)).at;
            input.heading = std::atan2(ahead.z - player.feet().z, ahead.x - player.feet().x);
            player.advance(1.0f / 30.0f, input);
            // (where that is along it)
            while (along < length - 1.0f && flat(edge.along(along + 1.0f).at, player.feet()) <
                                                flat(edge.along(along).at, player.feet()))
                along += 1.0f;
            const float under = edge.along(along).at.y - player.feet().y;
            deepest = std::fmax(deepest, under);
            falls = under > 2.0f;
            ++asked;
        }
        fell += falls ? 1 : 0;
        if (!falls && along < length - 5.0f)
        {
            std::printf("  stuck at %.0f of %.0f, by %.0f %.0f %.0f\n", along, length,
                        player.feet().x, player.feet().y, player.feet().z);
            ++stuck;
        }
        way += along;
    }
    std::printf("on foot over %d stretches, %.0f units: %d falls, %d times stuck, %.2f under the "
                "line at most; %.0f us a frame\n",
                walked, way, fell, stuck, deepest,
                1.0e6f *
                    std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() /
                    static_cast<float>(asked));
    expect(walked > 100 && fell == 0, "nobody falls through the rails");
    expect(stuck == 0, "nor trips over them");
}

// What was saved before there was an expedition (as PR #242 wrote it: no line
// of it knows of one).
void checkSavedBefore()
{
    JourneyGame game;
    JourneyMap::begin(game, over(world()));
    JourneyMap::Rider rider;
    for (int i = 0; i < 20 * 70; ++i)
    {
        rider.play(game);
        game.advance(0.05f);
    }
    const std::string text = game.save();
    for (const char *word : {"expedition", "era", "travelers", "gate", "watch", "ticket"})
        expect(text.find(std::string("\n") + word + " ") == std::string::npos,
               "nothing new in what the old game saves");
    expect(JourneyMap::networkOf(text) == RealmRails::INTACT, "so it goes on on the whole railway");
    JourneyGame again;
    JourneyMap::begin(again, over(world()));
    expect(again.load(text) && !again.expedition() && again.beaconsLit() == game.beaconsLit() &&
               again.found() == game.found() && again.cars() == game.cars() &&
               flat(again.front().at, game.front().at) < 0.05f && !again.era().broken(0),
           "and nothing of it is lost");
    expect(again.save() == text, "written again it is the same");
    // (that one still had someone waiting at a halt, aboard or not)
    std::string first = text;
    first.insert(first.find("\nisles ") + 1, "halt 1 1 3\n");
    JourneyGame other;
    JourneyMap::begin(other, over(world()));
    expect(other.load(first) && other.save() == text, "who waited at the first halt is no matter");
    // over a journey that went further: nothing of that one is left
    for (int i = 0; i < 20 * 60; ++i)
    {
        rider.play(game);
        game.advance(0.05f);
    }
    expect(game.save() != text && game.load(text) && game.save() == text,
           "loaded, it takes the place of the other");
    expect(game.undo() != nullptr, "and there is nothing of the other to undo");
    // into an expedition: the travelers all wait, whatever else it takes over
    JourneyGame later;
    JourneyMap::begin(later, over(world()), RealmRails::WEATHERED);
    later.progress().blueprints.reunite(Expedition::TEA_TRAVELER);
    if (later.load(text))
        expect(later.expedition() && later.cars() == 1 && later.stations().size() == 7,
               "a new expedition");
    else
        expect(later.cars() == 2, "or none, and this one is as it was");
}

// The opening ride: the rails change under the train while it is dark.
void checkTunnel()
{
    JourneyGame game;
    JourneyMap::begin(game, over(world()));
    expect(game.era().intactOldBridges(), "the old days");
    game.go();
    float seconds = 0.0f;
    // (on to where there are rails under it later too)
    for (; seconds < 200.0f && !(seconds > 36.0f && game.speed() > 60.0f); seconds += 0.05f)
        game.advance(0.05f);
    expect(game.era().beginTunnelTransition(), "into the tunnel");
    bool flipped = false;
    for (float t = 0.0f; t < 6.0f; t += 0.05f)
    {
        // (JourneyPlay turns the ages itself on that ride)
        game.era().advance(0.05f);
        if (game.era().takeFlip())
        {
            flipped = true;
            const Pnt3f at = game.front().at, way = game.front().forward;
            const float speed = game.speed();
            expect(game.era().look().shade == 1.0f, "it is dark");
            expect(JourneyMap::change(game, RealmRails::WEATHERED), "other rails");
            expect(flat(game.front().at, at) < 0.3f && game.speed() == speed &&
                       dot(way, game.front().forward) > 0.99f,
                   "and the train does not feel it");
            expect(game.expedition() && !game.era().intactOldBridges() &&
                       game.era().tunnel() == EraLayer::Tunnel::Dark,
                   "years later, and still in the dark");
        }
        game.advance(0.05f);
    }
    expect(flipped && game.era().look().shade == 0.0f && game.speed() > 30.0f, "out again");
    pass(game, 60.0f);
    expect(game.standing() && game.step() == JourneyGame::Step::Lay,
           "until the rails end: something to lay");
    // where the old bridge was there is nothing to go on on
    JourneyGame high;
    JourneyMap::begin(high, over(world()));
    high.go();
    const RealmRails::Gap &brook = RealmRails::crossings()[RealmRails::BROOK_BRIDGE];
    const RealmRails::Point p =
        RealmRails::at(RealmRails::lines()[RealmRails::RING], (brook.from + brook.to) / 2);
    float nearest = 1.0e9f;
    for (float t = 0.0f; t < 400.0f && nearest > 5.0f; t += 0.05f)
    {
        high.advance(0.05f);
        nearest = (std::min)(nearest, flat(high.front().at, Pnt3f(p.x, p.y, p.z)));
    }
    expect(nearest <= 5.0f && !JourneyMap::change(high, RealmRails::WEATHERED) &&
               !high.expedition() && high.net().edges().size() == 137,
           "on the bridge itself it is refused, and nothing has changed");
}

// What may be laid with whose blueprint.
void checkAllowed()
{
    RailNetwork::Land land = overSea();
    land.ground = [](float x, float) { return x < 1000.0f ? -40.0f : 60.0f; };
    JourneyGame game;
    game.start(land, layShort);
    game.setExpedition({}, {});
    const auto way = [](const Pnt3f &from, const Pnt3f &to) {
        RailNetwork::Plan plan;
        plan.from = plan.to = on(1);
        plan.at = to;
        for (int i = -1; i <= 21; ++i)
        {
            const float t = static_cast<float>(i) / 20.0f;
            plan.points.emplace_back(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t,
                                     from.z + (to.z - from.z) * t);
            if (i >= 0 && i <= 20)
                plan.middle.push_back(plan.points.back());
        }
        plan.length = 200.0f;
        return plan;
    };
    const RailNetwork::Plan bridge = way(Pnt3f(300, 7, 0), Pnt3f(500, 7, 0)),
                            sunken = way(Pnt3f(300, -20, 0), Pnt3f(500, -20, 0)),
                            tunnel = way(Pnt3f(1100, 20, 0), Pnt3f(1300, 20, 0)),
                            clouds = way(Pnt3f(300, 600, 0), Pnt3f(500, 600, 0));
    expect(game.allowed(bridge).ok() && game.allowed(bridge).spans == 2, "a bridge from the first");
    expect(!game.allowed(sunken).ok() && !game.allowed(tunnel).ok() && !game.allowed(clouds).ok(),
           "nothing under the sea, through rock or over the clouds");
    expect(game.lay(sunken) < 0 && game.pieces() == 0, "lay() goes by it");
    Expedition::Blueprints &blueprints = game.progress().blueprints;
    blueprints.reunite(Expedition::LIGHTHOUSE_KEEPER);
    expect(game.allowed(sunken).ok() && !game.allowed(tunnel).ok() && !game.allowed(clouds).ok(),
           "with the keeper under the sea");
    blueprints.reunite(Expedition::DEPOT_MECHANIC);
    expect(game.allowed(tunnel).ok() && game.allowed(tunnel).spans == 1 &&
               !game.allowed(clouds).ok(),
           "with the mechanic through rock, and further at once");
    blueprints.reunite(Expedition::TEA_TRAVELER);
    expect(game.allowed(clouds).ok(), "and with the traveler over the clouds");
    // the gates: one for the waves, one for a hand
    const Expedition::GatePlace &gate = Expedition::gatePlace(Expedition::GALLERY_GATE);
    const RailNetwork::Plan under =
        way(Pnt3f(gate.x - 100, -20, gate.z), Pnt3f(gate.x + 100, -20, gate.z));
    expect(!game.allowed(under).ok(), "but not through a shut gate");
    for (int i = 0; i < 8; ++i)
    {
        game.progress().splash(WaterWaves::stone(gate.x + 12.0f, gate.z));
        pass(game, 1.5f);
    }
    pass(game, 8.0f);
    expect(game.progress().gateOpen(Expedition::GALLERY_GATE) && game.allowed(under).ok(),
           "some stones in the water beside it, and it is open");
    const Expedition::GatePlace &deep = Expedition::gatePlace(Expedition::HARBOUR_GATE);
    const RailNetwork::Plan through =
        way(Pnt3f(deep.x - 100, -20, deep.z), Pnt3f(deep.x + 100, -20, deep.z));
    expect(!game.allowed(through).ok(), "the other is still shut");
    game.progress().gates[Expedition::HARBOUR_GATE].set(1.0f, true); // (its wheel: HandWorksCheck)
    expect(game.allowed(through).ok(), "until it is open");
    // anchors
    int flags = 0;
    while (game.flag(Pnt3f(-2000.0f + 40.0f * static_cast<float>(flags), 7, 900)) >= 0 &&
           flags < 200)
        ++flags;
    expect(flags == game.abilities().anchors && flags == game.anchorsUsed(), "so many anchors");
    RailNetwork::Plan more = bridge;
    more.to = RailNetwork::Spot();
    expect(!game.allowed(more).ok(), "and then no more");
    expect(game.removeAnchor(game.net().anchors().back().id) == nullptr &&
               game.anchorsUsed() == flags - 1 && game.allowed(more).ok(),
           "one taken away is one to be had again");
    blueprints.setSandbox(true);
    expect(game.flag(Pnt3f(0, 7, -900)) >= 0 && game.flag(Pnt3f(90, 7, -900)) >= 0,
           "in the sandbox there is no end to them");
}

// Too steep for its furnace: back it rolls, and nothing is lost. A run-up or
// more in the furnace takes it over.
void checkSlips()
{
    enum
    {
        Slowly,
        WithRunUp,
        Stronger,
        Ways
    };
    for (int how = 0; how < Ways; ++how)
    {
        JourneyGame game;
        game.start(overSea(), layShort);
        game.setExpedition({}, {});
        if (how == Stronger)
        {
            game.progress().blueprints.reunite(Expedition::MOUNTAIN_CARPENTER);
            game.progress().blueprints.reunite(Expedition::TEA_TRAVELER);
        }
        game.go();
        pass(game, 20.0f);
        int end = game.railsEnd();
        for (const Pnt3f &to : {Pnt3f(320, 7, 0), Pnt3f(555, 123, 0), Pnt3f(700, 123, 0)})
        {
            const RailNetwork::Plan plan = game.net().plan(on(end), to);
            expect(plan.ok(), "a steep way up");
            end = game.lay(plan);
        }
        game.go();
        while (how != WithRunUp && game.lever() > JourneyGame::Slow)
            game.slower();
        expect(game.lever() == (how == WithRunUp ? JourneyGame::Cruise : JourneyGame::Slow),
               "slowly, or not");
        bool slips = false, down = false;
        for (float t = 0.0f; t < 90.0f && !down; t += 0.05f)
        {
            game.advance(0.05f);
            slips = slips || game.slipping();
            down = game.newSlip();
        }
        std::printf("up a slope: %s, at %.0f, %.0f high\n", slips ? "it slips" : "over it",
                    game.front().at.x, game.front().at.y);
        if (how != Slowly)
        {
            expect(!slips && game.front().at.x > 680.0f, "over it goes");
            continue;
        }
        expect(slips && down && game.standing() && !game.slipping(), "it rolls back");
        expect(std::fabs(game.front().at.x - 320.0f) < 5.0f, "to the anchor before the hill");
        game.go();
        game.advance(0.05f);
        expect(game.going() && !game.slipping(), "and can be driven on again");
    }
}

// Replay the same samples with only the weather changed. Wind and music stay in the mix.
void checkRain()
{
    using namespace JourneySound;
    static constexpr int samples = 2 * TourAudio::frames;
    const auto mix = [](float rain) {
        start();
        setAboard(0, 0.0f);
        State state;
        std::vector<std::int16_t> pcm(90 * samples);
        for (int block = 0; block < 90; ++block)
        {
            state.rain = block >= 55 && block < 70 ? rain : 0.0f;
            set(state);
            render(static_cast<double>(block * TourAudio::frames) / TourAudio::rate,
                   pcm.data() + block * samples);
        }
        return pcm;
    };
    const auto dry = mix(Expedition::weatherWith(3.0f).rain);
    const auto light = mix(Expedition::weatherWith(2.0f).rain);
    const auto wet = mix(Expedition::weatherWith(0.0f).rain);
    expect(std::equal(dry.begin(), dry.begin() + 55 * samples, wet.begin()),
           "no rain at the start of a dry journey");
    // Compare the very same ride, sample for sample, once the rain has faded in.
    const auto rainRms = [&](const std::vector<std::int16_t> &pcm) {
        constexpr size_t first = 65 * samples, last = 70 * samples;
        double sum = 0.0;
        for (size_t i = first; i < last; ++i)
        {
            const double change = pcm[i] - dry[i];
            sum += change * change;
        }
        return std::sqrt(sum / static_cast<double>(last - first));
    };
    const double lightRms = rainRms(light), wetRms = rainRms(wet);
    std::printf("rain-only RMS (16-bit): light %.1f, heavy %.1f (%.1f dBFS)\n", lightRms, wetRms,
                20.0 * std::log10(std::max(1.0, wetRms) / 32768.0));
    expect(wetRms > lightRms && lightRms > 0.0,
           "rain follows the weather with the same passenger count");
    expect(wetRms < 45.0, "even the heaviest expedition rain stays below -57 dBFS RMS");
    expect(!std::equal(dry.begin() + 70 * samples, dry.begin() + 71 * samples,
                       wet.begin() + 70 * samples),
           "rain fades out instead of cutting abruptly");
    expect(std::equal(dry.begin() + 82 * samples, dry.end(), wet.begin() + 82 * samples),
           "within 240 ms of clearing only the original dry mix remains");
}

// The layers of the expedition's music.
void checkLayers()
{
    using namespace JourneySound;
    std::vector<std::int16_t> block(static_cast<size_t>(TourAudio::frames) * 2);
    const double each = static_cast<double>(TourAudio::frames) / TourAudio::rate;
    double at = 100.0;
    struct Heard
    {
        int most = 0, jump = 0;
        double power = 0.0;
    };
    const auto hear = [&](double seconds) {
        Heard heard;
        double sum = 0.0;
        int count = 0, before = 0;
        bool first = true;
        for (const double end = at + seconds; at < end; at += each)
        {
            JourneySound::render(at, block.data());
            for (size_t i = 0; i < block.size(); i += 2)
            {
                const int v = block[i];
                heard.most = (std::max)(heard.most, std::abs(v));
                if (!first)
                    heard.jump = (std::max)(heard.jump, std::abs(v - before));
                first = false;
                before = v;
                sum += static_cast<double>(v) * v;
                ++count;
            }
        }
        heard.power = std::sqrt(sum / count);
        return heard;
    };
    start();
    set({});
    hear(0.5);
    expect(stems() == std::array<float, STEMS>{}, "no layers but on an expedition");
    setAboard(0, 0.0f);
    const Heard alone = hear(8.0);
    expect(stems()[PIANO] == 1.0f && stems()[GUITAR] == 0.0f && alone.power > 20.0,
           "alone: the piano still plays in dry weather");
    setAboard(1u << (CELLO - 1), 4.0f);
    hear(2.0);
    const float half = stems()[CELLO];
    expect(half > 0.2f && half < 0.8f, "an instrument comes in slowly");
    hear(2.5);
    expect(stems()[CELLO] == 1.0f && stems()[GUITAR] == 0.0f && stems()[BRASS] == 0.0f,
           "that of the one who got on, and no other");
    setAboard(kEverybody, 1.0f);
    const Heard together = hear(10.0);
    std::printf("the music: %.0f alone, %.0f together (at most %d, from one sample to the next "
                "%d)\n",
                alone.power, together.power, together.most, together.jump);
    expect(together.power > 1.3 * alone.power && together.most < 32700, "fuller with all of them");
    expect(together.jump < 6000, "and nothing cracks");
    // the opening ride: one after another falls silent
    bool falls = true;
    std::array<float, STEMS> last = stems();
    setAboard(0, 3.0f);
    for (int i = 0; i < 8; ++i)
    {
        hear(0.5);
        const std::array<float, STEMS> now = stems();
        for (int k = GUITAR; k < STEMS; ++k)
            falls = falls && now[static_cast<size_t>(k)] <= last[static_cast<size_t>(k)];
        last = now;
    }
    expect(falls && last[ENSEMBLE] == 0.0f && last[GUITAR] == 0.0f && last[PIANO] == 1.0f,
           "they fade, and the piano is left");
    setStem(FLUTE, 0.4f, 0.0f);
    hear(0.1);
    expect(std::fabs(stems()[FLUTE] - 0.4f) < 0.01f, "one by itself");
    // set from other threads while it plays
    std::atomic<bool> done{false};
    std::vector<std::thread> threads;
    for (unsigned int i = 0; i < 2; ++i)
        threads.emplace_back([&done, i] {
            for (unsigned int k = 0; !done; ++k)
                setAboard((k * 7u + i) & kEverybody, 0.1f * static_cast<float>(k % 4));
        });
    const Heard crowd = hear(3.0);
    done = true;
    for (std::thread &thread : threads)
        thread.join();
    bool within = crowd.most < 32700;
    for (const float weight : stems())
        within = within && weight >= 0.0f && weight <= 1.0f;
    expect(within, "whoever sets it, and whenever");
    endLayers();
    hear(0.1);
    start();
    hear(0.1);
    expect(stems() == std::array<float, STEMS>{}, "a new journey starts without them");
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
    checkWaits();
    checkCarve();
    checkWanderer();
    checkPieces();
    checkSound();
    checkLater();
    checkDriving();
    checkRiders();
    checkFigure();
    {
        // (each has journeys of its own and only reads the map; the train's
        // shapes are only checkGrand()'s by now)
        std::vector<std::thread> threads;
        for (void (*check)() : {checkWeathered, checkExpedition, checkSavedBefore, checkTunnel,
                                checkPaces, checkGrand, checkOnFoot})
            threads.emplace_back(check);
        for (std::thread &thread : threads)
            thread.join();
    }
    checkAllowed();
    checkSlips();
    checkRain();
    checkLayers();
    if (failures)
        std::printf("%d failures\n", failures.load());
    else
        std::printf("JourneyCheck passed\n");
    return failures ? 1 : 0;
}
