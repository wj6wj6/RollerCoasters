// The islands' rails without a window (RailNetwork, RailRoute): they end where
// they were pointed, join any others in a way a train can take, fork, close
// into loops, and go away again without a trace; and a train finds its way
// over them however it is told to turn. And they are solid just where they are
// drawn (TrackMesh), found at once among however many there are.
#include "RailNetwork.h"
#include "RailRoute.h"
#include "TrackRenderer.H"

#include <algorithm>
#include <chrono>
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

using Spot = RailNetwork::Spot;
using Plan = RailNetwork::Plan;

float flat(const Pnt3f &a, const Pnt3f &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

float off(const Pnt3f &a, const Pnt3f &b)
{
    return std::hypot(flat(a, b), a.y - b.y);
}

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Spot on(int anchor)
{
    Spot spot;
    spot.anchor = anchor;
    return spot;
}

RailNetwork::Land sea()
{
    RailNetwork::Land land;
    land.ground = [](float, float) { return -40.0f; };
    land.builtUp = [](float x, float, float z) {
        return std::hypot(x - 300.0f, z + 400.0f) < 10.0f;
    };
    return land;
}

// A line 110 long towards +x; its far end.
int begin(RailNetwork &net, const RailNetwork::Land &land)
{
    net.start(land);
    const int first = net.addOld(Pnt3f(0, 7, 0), Pnt3f(1, 0, 0));
    const int last = net.addOld(Pnt3f(110, 7, 0), Pnt3f(1, 0, 0));
    std::vector<Pnt3f> points;
    for (int i = -1; i <= 12; ++i)
        points.emplace_back(10.0f * static_cast<float>(i), 7.0f, 0.0f);
    net.addOld(first, last, points);
    net.setMain(first);
    return last;
}

// Everything that has to be so whatever was laid.
struct Shape
{
    float steepest = 0.0f, tightest = 1.0e9f, lowest = 1.0e9f;
};
Shape sound(const RailNetwork &net, const char *when)
{
    Shape shape;
    bool meets = true, straight = true, whole = true, few = true;
    for (const RailNetwork::Edge &edge : net.edges())
    {
        const float length = edge.length();
        const RailNetwork::Place ends[2] = {edge.along(0.0f), edge.along(length)};
        const int at[2] = {edge.a, edge.b};
        const float side[2] = {edge.sideA, -edge.sideB};
        for (int k = 0; k < 2; ++k)
        {
            const RailNetwork::Anchor *const anchor = net.anchor(at[k]);
            whole = whole && anchor && !anchor->free;
            if (!anchor)
                continue;
            meets = meets && off(anchor->at, ends[k].at) < 0.05f;
            straight = straight && dot(anchor->way, ends[k].forward) * side[k] > 0.9995f;
            few = few && static_cast<int>(net.ports(at[k]).size()) <= RailNetwork::kMostWays;
        }
        RailNetwork::Place last = ends[0];
        for (float s = 3.0f; s < length; s += 3.0f)
        {
            const RailNetwork::Place now = edge.along(s);
            const float level = std::hypot(now.forward.x, now.forward.z);
            shape.steepest = std::fmax(shape.steepest, std::fabs(now.forward.y) / level);
            shape.lowest = std::fmin(shape.lowest, now.at.y);
            const float turn =
                std::fabs(std::remainder(std::atan2(now.forward.z, now.forward.x) -
                                             std::atan2(last.forward.z, last.forward.x),
                                         6.2831853f));
            if (turn > 1.0e-3f)
                shape.tightest = std::fmin(shape.tightest, 3.0f / turn);
            last = now;
        }
    }
    // every curve is used from its one end to the other
    for (const auto &rails : net.rails())
    {
        float used = 0.0f;
        for (const RailNetwork::Edge &edge : net.edges())
            used += edge.rails == rails ? edge.to - edge.from : 0.0f;
        whole = whole && used == rails->last() - 1.0f;
    }
    if (!meets || !straight || !whole || !few)
        std::printf("%s: ", when);
    expect(meets, "rails end at their anchors");
    expect(straight, "and have its direction there");
    expect(whole, "nothing is left over");
    expect(few, "four ways at most");
    return shape;
}

int lay(RailNetwork &net, const Plan &plan, const char *what)
{
    if (!plan.ok())
        std::printf("%s: %s\n", what, plan.why);
    expect(plan.ok(), what);
    return net.add(plan);
}

// It ends where it was pointed, as long as that makes it.
void checkPointing()
{
    const RailNetwork::Land land = sea();
    int laid = 0, refused = 0;
    for (int a = -17; a <= 18; ++a)
        for (float r : {35.0f, 60.0f, 90.0f, 140.0f, 250.0f, 480.0f})
            for (float high : {0.0f, 20.0f})
            {
                RailNetwork net;
                const int end = begin(net, land);
                const float angle = static_cast<float>(a) * 0.17453f;
                const Pnt3f from = net.anchor(end)->at;
                const Pnt3f to(from.x + r * std::cos(angle), 7.0f + high,
                               from.z + r * std::sin(angle));
                const Plan plan = net.plan(on(end), to);
                expect(plan.middle.size() > 1, "a plan has a picture");
                expect(plan.ok() != (plan.why != nullptr), "or a reason");
                const bool easy = std::abs(a) <= 5 && r > 70.0f && (high == 0.0f || r > 80.0f);
                if (!plan.ok())
                {
                    if (easy)
                        std::printf("%d degrees, %.0f, %.0f high: %s\n", a * 10, r, high, plan.why);
                    expect(!easy, "ahead of it all is free");
                    ++refused;
                    continue;
                }
                ++laid;
                const int there = net.add(plan);
                expect(off(net.anchor(there)->at, to) < 0.02f, "it ends just where it was pointed");
                expect(plan.length < 2.0f * r + 110.0f, "and no further round than it must");
                expect(static_cast<int>(net.edges().size()) == 1 + plan.spans, "in so many spans");
                for (const RailNetwork::Edge &edge : net.edges())
                    expect(edge.length() < RailNetwork::kReach + 25.0f, "none too long");
                const Shape shape = sound(net, "one piece");
                expect(shape.tightest > 21.0f, "a bend the train can take");
                expect(shape.steepest < RailNetwork::kSteepest + 0.05f, "a slope it can take");
                expect(shape.lowest > 5.5f, "over the sea");
            }
    std::printf("%d pieces laid, %d refused\n", laid, refused);
    expect(laid > 280, "nearly everywhere can be reached");
    RailNetwork net;
    const int end = begin(net, land);
    expect(!net.plan(on(end), Pnt3f(3000, 7, 0)).ok(), "not off the map");
    expect(!net.plan(on(end), Pnt3f(120, 7, 0)).ok(), "nor nowhere at all");
    expect(!net.plan(on(end), Pnt3f(160, 90, 0)).ok(), "nor straight up");
    const int tower = lay(net, net.plan(on(end), Pnt3f(300, 7, -250)), "to the tower");
    expect(tower >= 0 && !net.plan(on(tower), Pnt3f(300, 7, -480)).ok(), "nor through a tower");
}

// Forks, a loop, joining from anywhere, and all of it taken away again.
void checkNet()
{
    RailNetwork net;
    const int end = begin(net, sea());
    // a line with a loop back into itself, and a fork out of the loop
    const int a = lay(net, net.plan(on(end), Pnt3f(260, 7, 0)), "a");
    const int b = lay(net, net.plan(on(a), Pnt3f(420, 7, 90)), "b");
    const int c = lay(net, net.plan(on(b), Pnt3f(330, 7, 240)), "c");
    const Plan round = net.plan(on(c), on(end));
    expect(!round.ok() || round.steepest < 0.1f, "level");
    if (!round.ok())
        std::printf("the loop: %s\n", round.why);
    expect(round.ok() && net.add(round) == end, "a loop");
    expect(net.ports(end).size() == 3, "it ends in a fork");
    const size_t before = net.edges().size();
    // out of the middle of a piece
    const RailNetwork::Edge middle = *net.edge(net.ports(b)[0].edge);
    const std::vector<Pnt3f> curve = middle.rails->points;
    const Spot spot = net.spotOn(middle, middle.length() * 0.5f);
    expect(spot.anchor < 0 && net.there(spot), "a place between two anchors");
    const Pnt3f was = net.at(spot).at;
    const Plan branch = net.plan(spot, Pnt3f(430, 7, -130));
    if (!branch.ok())
        std::printf("the branch: %s\n", branch.why);
    const int d = net.add(branch);
    expect(d >= 0 && net.edges().size() == before + 2, "a fork in the middle of it");
    expect(off(net.at(spot).at, was) < 0.001f &&
               net.edgeAt(middle.rails->source, 5.0f)->rails->points.size() == curve.size(),
           "that moved no rail");
    int forks = 0;
    for (const RailNetwork::Anchor &anchor : net.anchors())
        forks += net.ports(anchor.id).size() > 2 ? 1 : 0;
    expect(forks == 2 && net.anchors().size() >= 6, "two forks and a loop");
    const Shape shape = sound(net, "the net");
    expect(shape.tightest > 21.0f && shape.steepest < 0.6f, "all of it to be ridden");
    for (bool there : net.connected())
        expect(there, "all of it is one net");
    // set first, joined later
    expect(net.addFlag(Pnt3f(1.0e4f, 7, 0)) < 0, "nothing stands out at sea");
    const int flag = net.addFlag(Pnt3f(200, 7, 330));
    expect(!net.connected().back(), "one by itself is not in it");
    const Plan later = net.plan(on(flag), on(d));
    if (!later.ok())
        std::printf("from the flag: %s\n", later.why);
    const RailNetwork::State state = net.state();
    const std::string kept = net.save();
    expect(later.ok() && net.add(later) == d && net.connected().back(), "until it is joined");
    sound(net, "with the flag");
    // from where a line ends one goes on, and not back beside it
    const RailNetwork::Port port = net.ports(flag)[0];
    const Plan back = net.plan(on(flag), net.edge(port.edge)->along(40.0f).at);
    expect(!back.ok(), "not on top of itself");
    net.restore(state);
    expect(net.save() == kept && !net.connected().back(), "as it was");
    // and read again
    RailNetwork other;
    begin(other, sea());
    expect(other.load(kept) && other.save() == kept, "the same from its text");
    expect(!other.load("rails 1 5\nanchor 5 nonsense") && other.save() == kept, "but not nonsense");
    // the branch away: one edge again
    const auto dead = net.ports(d);
    expect(!dead.empty() && !net.removeEdge(dead[0].edge), "a branch taken away");
    expect(net.edges().size() == before && !net.anchor(d), "and its fork with it");
    sound(net, "without the branch");
    expect(net.removeAnchor(end) == nullptr && net.anchor(end) != nullptr,
           "what was built from an old place goes, the place stays");
    expect(net.removeAnchor(end) != nullptr && net.removeEdge(net.edges()[0].id) != nullptr,
           "and so do its rails");
    for (bool more = true; more;)
    {
        more = false;
        for (const RailNetwork::Anchor &anchor : net.anchors())
            if (!anchor.old)
            {
                expect(net.removeAnchor(anchor.id) == nullptr, "and the rest");
                sound(net, "less and less");
                more = true;
                break;
            }
    }
    expect(net.edges().size() == 1 && net.anchors().size() == 2, "nothing is left of it");
}

// Whatever is there can be joined from wherever there is room for a bend.
void checkJoining()
{
    unsigned int dice = 11u;
    const auto roll = [&dice] {
        dice = dice * 1103515245u + 12345u;
        return static_cast<float>(dice >> 16 & 0x7fffu) / 32767.0f;
    };
    int joined = 0, asked = 0;
    float slowest = 0.0f;
    for (int i = 0; i < 400; ++i)
    {
        RailNetwork net;
        const int end = begin(net, sea());
        const float heading = 6.2831853f * roll();
        const Pnt3f at(110.0f - 500.0f * roll(), 7.0f + 20.0f * roll(), 80.0f + 420.0f * roll());
        const Pnt3f way(std::cos(heading), 0.0f, std::sin(heading));
        const int other = net.addOld(at, way);
        std::vector<Pnt3f> points;
        for (int k = -1; k <= 13; ++k)
            points.emplace_back(at.x + 10.0f * static_cast<float>(k) * way.x, at.y,
                                at.z + 10.0f * static_cast<float>(k) * way.z);
        const int last = net.addOld(points[13], way);
        net.addOld(other, last, points);
        // to its middle
        const RailNetwork::Edge &edge = net.edges().back();
        const Spot spot = net.spotOn(edge, 60.0f);
        const auto from = std::chrono::steady_clock::now();
        const Plan plan = net.plan(on(end), spot);
        slowest = std::fmax(
            slowest, std::chrono::duration<float>(std::chrono::steady_clock::now() - from).count());
        if (flat(net.at(spot).at, net.anchor(end)->at) < 170.0f)
            continue;
        ++asked;
        if (!plan.ok())
            continue;
        ++joined;
        net.add(plan);
        const Shape shape = sound(net, "joined");
        expect(shape.tightest > 21.0f && shape.steepest < 0.9f, "a way a train can take");
        bool all = true;
        for (bool there : net.connected())
            all = all && there;
        expect(all, "and it is one net");
    }
    std::printf("joined %d of %d, %.1f ms at most\n", joined, asked, 1000.0f * slowest);
    expect(joined * 10 > asked * 9, "nearly always");
}

// A train round and round, told this and that.
void checkRoute()
{
    RailNetwork net;
    const int end = begin(net, sea());
    RailRoute route;
    route.start(net, net.edges()[0].id, true, 40.0f, 34.0f);
    expect(std::fabs(route.front() - 40.0f) < 0.1f && std::fabs(route.length() - 110.0f) < 0.1f &&
               !route.fork().there() && route.end() == end,
           "a line with two ends");
    const Pnt3f here = route.place(route.front()).at;
    const int a = lay(net, net.plan(on(end), Pnt3f(260, 7, 0)), "a");
    const int b = lay(net, net.plan(on(a), Pnt3f(420, 7, 90)), "b");
    const int c = lay(net, net.plan(on(b), Pnt3f(330, 7, 240)), "c");
    route.follow(net);
    expect(route.end() == c && off(route.place(route.front()).at, here) < 0.05f,
           "it goes on over the new rails from where it was");
    lay(net, net.plan(on(c), on(a)), "the loop"); // (a loop: a, b, c)
    const RailNetwork::Edge first = *net.edge(net.ports(b)[0].edge);
    net.add(net.plan(net.spotOn(first, 0.5f * first.length()), Pnt3f(430, 7, -130)));
    route.follow(net);
    expect(route.fork().there() && route.fork().ways.size() == 2, "a fork ahead");
    expect(route.length() > route.fork().at + 50.0f, "it goes on there without being told");
    {
        // the straightest, whichever it is
        const RailRoute::Fork &fork = route.fork();
        const Pnt3f way = route.place(fork.at - 1.0f).forward;
        const auto off = [&](const RailNetwork::Port &port) {
            const RailNetwork::Edge &edge = *net.edge(port.edge);
            const Pnt3f to = edge.along(port.atB ? edge.length() - 40.0f : 40.0f).at;
            const Pnt3f from = net.anchor(fork.anchor)->at;
            return std::fabs(way.x * (to.z - from.z) - way.z * (to.x - from.x));
        };
        const auto chosen = static_cast<size_t>(fork.chosen);
        expect(off(fork.ways[chosen]) <= off(fork.ways[1 - chosen]), "the straightest");
    }
    {
        // past the fork, back again, and the other way after all
        RailRoute there = route;
        const int fork = there.fork().anchor, was = there.fork().chosen;
        const auto roll = [&](float by) {
            for (int i = 0; i < 100; ++i)
            {
                there.setFront(there.front() + by);
                there.follow(net);
            }
        };
        there.setFront(there.fork().at - 20.0f);
        roll(0.6f);
        expect(there.fork().anchor != fork, "past it");
        const int laid = there.laid();
        roll(-0.6f);
        expect(there.laid() > laid && there.fork().anchor == fork &&
                   std::fabs(there.fork().at - there.front() - 20.0f) < 0.3f,
               "rolled back it is ahead again");
        const Pnt3f before = there.place(there.fork().at + 40.0f).at;
        expect(there.choose(net, 1 - was) && there.fork().chosen == 1 - was &&
                   off(there.place(there.fork().at + 40.0f).at, before) > 3.0f,
               "and can be told another way");
    }
    expect(!route.choose(net, 2) && route.choose(net, 1), "right");
    expect(route.fork().chosen == 1 && route.length() > route.fork().at + 300.0f,
           "and round the loop");
    // the rails and the track the train is drawn on are the same
    float worst = 0.0f;
    for (float s = 0.0f; s < route.length(); s += 1.7f)
    {
        const Pnt3f at = route.place(s).at;
        float best = 1.0e9f;
        for (const RailNetwork::Edge &edge : net.edges())
            for (const auto &sample : edge.rails->samples)
                best = std::fmin(best, off(sample.at, at));
        worst = std::fmax(worst, best);
    }
    std::printf("the train is %.2f off the rails at most\n", worst);
    expect(worst < 0.6f, "it runs on the rails"); // (the samples are 0.83 apart)
    // a long ride, turning this way and that and round
    unsigned int dice = 5u;
    Pnt3f last = route.place(route.front()).at;
    float jump = 0.0f, bend = 0.0f;
    Pnt3f way = route.place(route.front()).forward;
    int turns = 0, forks = 0;
    for (int i = 0; i < 40000; ++i)
    {
        dice = dice * 1103515245u + 12345u;
        const unsigned int now = dice >> 16;
        if (route.fork().there() && now % 40u == 0u)
        {
            expect(route.choose(net, static_cast<int>(now / 40u % route.fork().ways.size())),
                   "it can always be told");
            ++forks;
        }
        if (route.front() + 0.8f > route.length())
        {
            route.turnRound(net);
            ++turns;
            last = route.place(route.front()).at;
            way = route.place(route.front()).forward;
        }
        route.setFront((std::min)(route.length(), route.front() + 0.8f));
        route.follow(net);
        const RailRoute::Place place = route.place(route.front());
        jump = std::fmax(jump, off(place.at, last));
        bend = std::fmax(bend, 1.0f - dot(place.forward, way));
        last = place.at;
        way = place.forward;
    }
    std::printf("32 km: %d forks, turned %d times; %.2f the longest step, %.4f the sharpest\n",
                forks, turns, jump, bend);
    expect(jump < 1.0f && bend < 0.002f, "never a jump or a kink");
    expect(forks > 100 && turns > 10, "all over it");
    // what is under it stays
    const RailNetwork::State empty;
    expect(!route.standsOn(empty) && route.standsOn(net.state()), "it stands on rails");
}

// Many of them on top of each other, as somebody might who only clicks.
void checkClicker()
{
    unsigned int dice = 3u;
    const auto roll = [&dice] {
        dice = dice * 1103515245u + 12345u;
        return static_cast<float>(dice >> 16 & 0x7fffu) / 32767.0f;
    };
    int laid = 0, refused = 0, removed = 0;
    float slowest = 0.0f, steepest = 0.0f, tightest = 1.0e9f;
    for (int game = 0; game < 6; ++game)
    {
        RailNetwork net;
        begin(net, sea());
        for (int i = 0; i < 220; ++i)
        {
            const auto any = [&] {
                const RailNetwork::Edge &edge = net.edges()[static_cast<size_t>(
                    roll() * 0.999f * static_cast<float>(net.edges().size()))];
                return net.spotOn(edge, roll() * edge.length());
            };
            const Spot from = any();
            const Pnt3f at = net.at(from).at;
            const float heading = 6.2831853f * roll(), reach = 40.0f + 260.0f * roll();
            const auto start = std::chrono::steady_clock::now();
            const Plan plan = roll() < 0.4f
                                  ? net.plan(from, any())
                                  : net.plan(from, Pnt3f(at.x + reach * std::cos(heading),
                                                         7.0f + (roll() < 0.3f ? 30.0f : 0.0f),
                                                         at.z + reach * std::sin(heading)));
            slowest = std::fmax(
                slowest,
                std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
            if (plan.ok())
            {
                expect(net.add(plan) >= 0, "what can be laid is laid");
                ++laid;
            }
            else
                ++refused;
            if (roll() < 0.15f)
            {
                const auto which =
                    static_cast<size_t>(roll() * 0.999f * static_cast<float>(net.edges().size()));
                removed += net.removeEdge(net.edges()[which].id) ? 0 : 1;
            }
        }
        const Shape shape = sound(net, "a heap of rails");
        steepest = std::fmax(steepest, shape.steepest);
        tightest = std::fmin(tightest, shape.tightest);
        RailNetwork again;
        begin(again, sea());
        expect(again.load(net.save()) && again.save() == net.save(), "kept as it is");
    }
    std::printf("a clicker: %d laid, %d refused, %d removed; slope %.2f, bend %.0f, %.1f ms\n",
                laid, refused, removed, steepest, tightest, 1000.0f * slowest);
    expect(tightest > 20.0f && steepest < 0.95f, "all of it to be ridden");
    expect(laid > refused / 2, "and much of what they wanted");
}
// How far (x, z) is from the middle of the nearest rails, and how high they
// are there: every edge, a tenth of a unit at a time where it is close.
float aside(const RailNetwork &net, float x, float z, float &height)
{
    float nearest = 1.0e9f;
    const Pnt3f at(x, 0, z);
    for (const RailNetwork::Edge &edge : net.edges())
        for (float d = 0.0f; d <= edge.length();)
        {
            const Pnt3f on = edge.along(d).at;
            const float off = flat(on, at);
            if (off < nearest)
            {
                nearest = off;
                height = on.y;
            }
            d += (std::max)(0.1f, 0.5f * (off - 5.0f));
        }
    return nearest;
}

void checkSolid()
{
    using Bed = RailNetwork::Bed;
    RailNetwork net;
    const int last = begin(net, sea());
    expect(RailNetwork().railSurfaceAt(0, 0, 0) == RailNetwork::kNoRails, "none in none");
    // across the first line, which is at 7
    expect(std::fabs(net.railSurfaceAt(50, 8, 0) - 7.0f - Bed::kSleeperTop) < 0.01f, "a sleeper");
    for (const float side : {-1.0f, 1.0f})
    {
        expect(std::fabs(net.railSurfaceAt(50, 8, side * Bed::kGauge) - 7.0f - Bed::kRailTop) <
                   0.01f,
               "a rail on each side");
        const float shoulder = net.railSurfaceAt(50, 8, side * 2.8f);
        expect(shoulder < 7.0f + Bed::kBallastTop && shoulder > 7.0f + Bed::kBallastFoot,
               "the ballast slopes down");
        expect(net.railSurfaceAt(50, 8, side * (Bed::kDeckHalf + 0.1f)) == RailNetwork::kNoRails,
               "and past the deck there is nothing");
    }
    expect(net.railSurfaceAt(-2, 8, 0) == RailNetwork::kNoRails &&
               net.railSurfaceAt(112, 8, 0) == RailNetwork::kNoRails,
           "nor past the ends");
    expect(net.railSurfaceAt(50, 7.0f + Bed::kSleeperTop - 2.5f, 0) > 7.0f &&
               net.railSurfaceAt(50, 4.0f, 0) == RailNetwork::kNoRails,
           "up to a step over the feet, and what is higher is over the head");
    expect(net.railSolidAt(50, 6.5f, 0) && !net.railSolidAt(50, 7.5f, 0) &&
               net.railSolidAt(50, 7.5f, Bed::kGauge) &&
               !net.railSolidAt(50, 7.0f + Bed::kDeckBottom - 0.1f, 0),
           "solid from the deck to the top");
    expect(net.railBlocks(50, 0, 6, 0) && !net.railBlocks(50, 0, 5, 0) &&
               !net.railBlocks(50, 7.2f, 12, 0) && net.railBlocks(50, 7.05f, 12, 0),
           "between any two heights");
    // laid, it is there; taken away, it is not; a copy has its own
    const Plan plan = net.plan(on(last), Pnt3f(300, 40, 60));
    const Pnt3f middle = plan.middle[plan.middle.size() / 2];
    expect(plan.ok() && net.railSurfaceAt(middle.x, middle.y, middle.z) == RailNetwork::kNoRails,
           "not before it is laid");
    const RailNetwork before = net;
    net.add(plan);
    expect(std::fabs(net.railSurfaceAt(middle.x, middle.y, middle.z) - middle.y) < 0.3f, "laid");
    expect(before.railSurfaceAt(middle.x, middle.y, middle.z) == RailNetwork::kNoRails,
           "a copy from before knows nothing of it");
    net.removeEdge(net.edges().back().id);
    expect(net.railSurfaceAt(middle.x, middle.y, middle.z) == RailNetwork::kNoRails, "gone");
    // one track over another: the one within reach
    std::vector<Pnt3f> over;
    for (int i = -6; i <= 6; ++i)
        over.emplace_back(50.0f, 27.0f, 10.0f * static_cast<float>(i));
    const int a = net.addOld(over[1], Pnt3f(0, 0, 1)),
              b = net.addOld(over[over.size() - 2], Pnt3f(0, 0, 1));
    net.addOld(a, b, over);
    expect(std::fabs(net.railSurfaceAt(50, 8, 0) - 7.1f) < 0.01f &&
               std::fabs(net.railSurfaceAt(50, 28, 0) - 27.1f) < 0.01f,
           "over and under a bridge");

    // a heap of rails, against each looked at by itself
    unsigned int dice = 11u;
    const auto roll = [&dice] {
        dice = dice * 1103515245u + 12345u;
        return static_cast<float>(dice >> 16 & 0x7fffu) / 32767.0f;
    };
    RailNetwork heap;
    begin(heap, sea());
    for (int i = 0; i < 120; ++i)
    {
        const std::vector<RailNetwork::Anchor> &anchors = heap.anchors();
        const RailNetwork::Anchor &from =
            anchors[static_cast<size_t>(roll() * 0.999f * static_cast<float>(anchors.size()))];
        const Plan next = heap.plan(on(from.id), Pnt3f(from.at.x + 400.0f * (roll() - 0.5f),
                                                       10.0f + 50.0f * roll(),
                                                       from.at.z + 400.0f * (roll() - 0.5f)));
        if (next.ok())
            heap.add(next);
    }
    int wrong = 0, hits = 0, misses = 0;
    float off = 0.0f;
    for (int i = 0; i < 400; ++i)
    {
        const RailNetwork::Edge &edge = heap.edges()[static_cast<size_t>(
            roll() * 0.999f * static_cast<float>(heap.edges().size()))];
        const Pnt3f at = edge.along(roll() * edge.length()).at;
        const float x = at.x + 12.0f * (roll() - 0.5f), z = at.z + 12.0f * (roll() - 0.5f);
        float height = 0.0f;
        const float away = aside(heap, x, z, height);
        if (std::fabs(away - Bed::kDeckHalf) < 0.15f)
            continue; // (at its very edge)
        const bool is = heap.railBlocks(x, -1.0e5f, 1.0e5f, z);
        wrong += is != (away < Bed::kDeckHalf) ? 1 : 0;
        (is ? hits : misses) += 1;
        if (is)
            off = std::fmax(off, std::fabs(heap.railSurfaceAt(x, 1.0e5f, z) - height));
    }
    const auto start = std::chrono::steady_clock::now();
    constexpr int kAsked = 200000;
    int found = 0;
    for (int i = 0; i < kAsked; ++i)
        found += heap.railBlocks(600.0f * (roll() - 0.5f), 0, 60, 600.0f * (roll() - 0.5f)) ? 1 : 0;
    const float took =
        1.0e9f * std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() /
        kAsked;
    std::printf(
        "solid: %d edges, %d on them and %d beside, %d wrong; %.0f ns each (%d of %d hit)\n",
        static_cast<int>(heap.edges().size()), hits, misses, wrong, took, found, kAsked);
    expect(hits > 50 && misses > 50 && wrong == 0, "just where the rails are");
    expect(took < 20000.0f, "and found at once");
}

// What is drawn of the open track is what is solid.
void checkSection()
{
    using Bed = RailNetwork::Bed;
    RailNetwork net;
    begin(net, sea());
    RailRoute route;
    route.start(net, net.edges()[0].id, true, 60.0f, 20.0f);
    TrackMesh mesh;
    mesh.update(route.track(), TRACK_SPLINE_BSPLINE);
    expect(mesh.heavy() && mesh.gravelVertexCount() > 0 && mesh.deckVertexCount() > 0 &&
               mesh.plateVertexCount() > 0,
           "sleepers, plates, rails, a deck and ballast");
    float widest = 0.0f, highest = -1.0e9f, lowest = 1.0e9f, over = -1.0e9f;
    for (const TrackVertex &vertex : mesh.vertices())
    {
        const float x = vertex.position[0], y = vertex.position[1] - 7.0f, z = vertex.position[2];
        widest = std::fmax(widest, std::fabs(z));
        highest = std::fmax(highest, y);
        lowest = std::fmin(lowest, y);
        if (x > 5.0f && x < 105.0f && std::fabs(z) < Bed::kDeckHalf - 0.01f)
            over = std::fmax(over, y - (net.railSurfaceAt(x, 8.0f, z) - 7.0f));
    }
    std::printf("its section: %.2f wide, from %.2f to %.2f; %.2f over what is solid at most\n",
                widest, lowest, highest, over);
    expect(std::fabs(widest - Bed::kDeckHalf) < 0.05f &&
               std::fabs(highest - Bed::kRailTop) < 0.05f &&
               std::fabs(lowest - Bed::kDeckBottom) < 0.05f,
           "as wide and high as it is solid");
    expect(over < 0.35f, "nothing one would see the feet in");
    CTrack ring;
    TrackMesh light;
    light.update(ring, TRACK_SPLINE_BSPLINE);
    expect(!light.heavy() && light.gravelIndexCount() == 0, "a closed track is as it was");
}
} // namespace

int main()
{
    checkPointing();
    checkNet();
    checkJoining();
    checkRoute();
    checkClicker();
    checkSolid();
    checkSection();
    if (failures)
        std::printf("%d failures\n", failures);
    else
        std::printf("RailNetworkCheck passed\n");
    return failures ? 1 : 0;
}
