/************************************************************************
     File:        JourneyMap.cpp

     Comment:     See JourneyMap.h.

*************************************************************************/

#include "JourneyMap.h"

#include "WorkPlaces.h"

#include <math.h>

#include <algorithm>
#include <functional>
#include <queue>

namespace
{
Pnt3f point(const RealmRails::Point &p)
{
    return Pnt3f(p.x, p.y, p.z);
}

// The way of a line at one of its anchors.
Pnt3f wayAt(const RealmRails::Line &line, int i)
{
    const RealmRails::Point &a = line.points[static_cast<size_t>(i) - 1];
    const RealmRails::Point &b = line.points[static_cast<size_t>(i) + 1];
    Pnt3f way(b.x - a.x, b.y - a.y, b.z - a.z);
    way.normalize();
    return way;
}

// The anchor of the old rails at a control point; -1: none.
int anchorAt(const RailNetwork &net, int line, int i)
{
    const RealmRails::Point p = RealmRails::at(RealmRails::lines()[static_cast<size_t>(line)], i);
    for (const RailNetwork::Anchor &anchor : net.anchors())
        if (fabsf(anchor.at.x - p.x) + fabsf(anchor.at.y - p.y) + fabsf(anchor.at.z - p.z) < 0.5f)
            return anchor.id;
    return -1;
}

std::vector<Pnt3f> pointsOf(const RealmRails::Line &line, int from, int to)
{
    std::vector<Pnt3f> points;
    for (int i = from - 1; i <= to + 1; ++i)
        points.push_back(point(line.points[static_cast<size_t>(i)]));
    return points;
}

// The four lines: an anchor where another leaves, at each station and at
// least every 22 control points, and the rails between them; WEATHERED only
// those that are left, and the piers that still stand by themselves.
JourneyGame::Begin layOld(RailNetwork &net, RealmRails::Network network)
{
    using namespace RealmRails;
    const std::vector<Line> &all = lines();
    std::vector<std::map<int, int>> anchors(all.size()); // by control point
    JourneyGame::Begin begin;
    const Station &first = stations().front();
    for (int which = 0; which < LEGS; ++which)
    {
        const Line &line = all[static_cast<size_t>(which)];
        std::map<int, int> &ours = anchors[static_cast<size_t>(which)];
        const std::vector<int> at = anchorsOf(which, network);
        const auto anchorOf = [&](size_t k) {
            const bool start = k == 0, end = k + 1 == at.size();
            if (end && line.closed)
                return ours.begin()->second;
            if (start || end)
                if (const Join join = joinOf(which, end); join.line >= 0)
                    return anchors[static_cast<size_t>(join.line)].at(join.point);
            return net.addOld(point(RealmRails::at(line, at[k])), wayAt(line, at[k]));
        };
        for (size_t k = 0; k < at.size(); ++k)
        {
            const int here = anchorOf(k);
            if (k > 0 && railsBetween(which, at[k - 1], at[k], network))
            {
                const int before = ours.at(at[k - 1]);
                const int edge = net.addOld(before, here, pointsOf(line, at[k - 1], at[k]));
                if (which == first.line && at[k - 1] == first.point)
                {
                    begin.edge = edge;
                    begin.front = JourneyGame::kTrain * 0.5f;
                    net.setMain(before);
                }
            }
            ours[at[k]] = here;
        }
    }
    if (network == WEATHERED)
        for (const Gap &gap : crossings())
            for (int pier : gap.piers)
            {
                const Line &line = all[static_cast<size_t>(gap.line)];
                net.addOld(point(RealmRails::at(line, pier)), wayAt(line, pier), true);
            }
    return begin;
}

// The curves that make a triangle of each fork, where they are not there yet.
void layLegs(RailNetwork &net)
{
    using namespace RealmRails;
    const auto close = [](const Pnt3f &p, const Point &q) {
        return fabsf(p.x - q.x) + fabsf(p.y - q.y) + fabsf(p.z - q.z) < 0.05f;
    };
    for (int which = LEGS; which < LINES; ++which)
    {
        const Line &line = lines()[static_cast<size_t>(which)];
        const std::vector<std::shared_ptr<const RailNetwork::Rails>> there = net.rails();
        if (std::any_of(there.begin(), there.end(), [&](const auto &rails) {
                const std::vector<Pnt3f> &p = rails->points;
                return rails->old && close(p[0], line.points[0]) && close(p[3], line.points[3]);
            }))
            continue;
        const int a = net.anchorOnOld(point(at(line, line.anchors.front())));
        const int b = net.anchorOnOld(point(at(line, line.anchors.back())));
        int before = a;
        for (size_t k = 1; a >= 0 && b >= 0 && k < line.anchors.size(); ++k)
        {
            const int from = line.anchors[k - 1], to = line.anchors[k];
            const int here =
                k + 1 == line.anchors.size() ? b : net.addOld(point(at(line, to)), wayAt(line, to));
            net.addOld(before, here, pointsOf(line, from, to));
            before = here;
        }
    }
}

// What is worked by hand there, on the ruined rails: the span that turns gets an
// edge of its own, and three sidings have rails to stand on.
void laySidings(RailNetwork &net)
{
    using namespace RealmRails;
    layLegs(net);
    const Line &ring = lines()[RING];
    const WorkPlaces::Span &span = WorkPlaces::span();
    net.anchorOnOld(point(at(ring, span.from)));
    net.anchorOnOld(point(at(ring, span.to)));
    for (int yard = 0; yard < WorkPlaces::YARDS; ++yard)
    {
        const WorkPlaces::Spur &spur = WorkPlaces::spur(yard);
        Line line;
        line.points = spur.points;
        const std::vector<std::shared_ptr<const RailNetwork::Rails>> there = net.rails();
        const auto close = [](const Pnt3f &p, const Point &q) {
            return fabsf(p.x - q.x) + fabsf(p.y - q.y) + fabsf(p.z - q.z) < 0.05f;
        };
        if (std::any_of(there.begin(), there.end(), [&](const auto &rails) {
                return rails->old && close(rails->points[0], line.points[0]) &&
                       close(rails->points[5], line.points[5]);
            }))
            continue;
        const int last = static_cast<int>(line.points.size()) - 2, middle = last / 2;
        const int a = net.anchorOnOld(point(at(line, 1)));
        const int b = net.anchorOnOld(point(at(line, last)));
        if (a < 0 || b < 0)
            continue;
        const int between = net.addOld(point(at(line, middle)), wayAt(line, middle));
        net.addOld(a, between, pointsOf(line, 1, middle));
        net.addOld(between, b, pointsOf(line, middle, last));
    }
}

// Which of the net's anchors and rails those are.
RailRoute::Points pointsOn(const RailNetwork &net)
{
    using namespace RealmRails;
    RailRoute::Points out;
    const WorkPlaces::Span &span = WorkPlaces::span();
    out.shut[0] = anchorAt(net, RING, span.from);
    out.shut[1] = anchorAt(net, RING, span.to);
    if (out.shut[0] < 0 || out.shut[1] < 0)
        out.shut[0] = out.shut[1] = -1;
    for (int yard = 0; yard < WorkPlaces::YARDS; ++yard)
    {
        const WorkPlaces::Spur &spur = WorkPlaces::spur(yard);
        RailRoute::Points::Siding siding;
        siding.ends[0] = anchorAt(net, RING, spur.from);
        siding.ends[1] = anchorAt(net, RING, spur.to);
        Line line;
        line.points = spur.points;
        const Point half = at(line, (static_cast<int>(line.points.size()) - 2) / 2);
        for (const RailNetwork::Anchor &anchor : net.anchors())
            if (fabsf(anchor.at.x - half.x) + fabsf(anchor.at.z - half.z) < 0.5f)
                for (const RailNetwork::Port &port : net.ports(anchor.id))
                    siding.sources.push_back(net.edge(port.edge)->rails->source);
        out.sidings.push_back(std::move(siding));
    }
    return out;
}

std::function<void(RailNetwork &)> laterOf(RealmRails::Network network)
{
    return network == RealmRails::WEATHERED ? laySidings : layLegs;
}

// The landmark stops: past the brook, the harbour's bridge (two of them), the
// canyon and the strait, so three of them can be the first; each gives one of
// the five blueprints (`traveler` says which). And the two towns that only wake.
void seatTravelers(JourneyGame &game, const RailNetwork::Land &land)
{
    using namespace RealmRails;
    struct Seat
    {
        int traveler;
        const char *station; // null: beside the line, at `anchor` of the ring
        int anchor;
    };
    constexpr Seat kSeats[] = {
        // (under the cherry trees over the brook, the first one comes to)
        {Expedition::FLOWER_GROWER, nullptr, 58},
        {Expedition::LIGHTHOUSE_KEEPER, "Tide Harbour", 0},
        {Expedition::MOUNTAIN_CARPENTER, "Misty Springs", 0},
        {Expedition::DEPOT_MECHANIC, "Canyon Head", 0},
        {Expedition::TEA_TRAVELER, "Bamboo Halt", 0},
        {-1, "The Sunken Beach", 0},
        {-1, "The Observatory", 0},
    };
    std::vector<JourneyGame::Station> stops;
    for (const Seat &seat : kSeats)
    {
        JourneyGame::Station stop;
        stop.traveler = seat.traveler;
        stop.region = Realm::GLIMMER;
        int line = RING, at = seat.anchor;
        bool alongX = true;
        for (const Station &station : stations())
            if (seat.station && std::string(seat.station) == station.name)
            {
                stop.region = station.region;
                line = station.line;
                at = station.point;
                alongX = station.alongX;
            }
        stop.anchor = anchorAt(game.net(), line, at);
        stop.rails = stop.at = point(RealmRails::at(lines()[static_cast<size_t>(line)], at));
        (alongX ? stop.at.z : stop.at.x) += 9.0f;
        stop.at.y =
            seat.station ? Realm::platformOver(stop.rails.y) : land.ground(stop.at.x, stop.at.z);
        stops.push_back(stop);
    }
    std::vector<JourneyGame::Crossing> ends;
    for (int i = 0; i < CROSSINGS; ++i)
        ends.push_back({JourneyMap::crossingEnd(game.net(), i, false),
                        JourneyMap::crossingEnd(game.net(), i, true)});
    game.setExpedition(std::move(stops), std::move(ends));
}

// What there is to light, to find and to meet.
void furnish(JourneyGame &game, const RailNetwork::Land &land, RealmRails::Network network)
{
    std::vector<JourneyGame::Beacon> beacons;
    std::vector<JourneyGame::Find> finds;
    for (int i = 0; i < Realm::SITES; ++i)
    {
        const Realm::Site &site = Realm::site(i);
        float ground[3], mark[3];
        Archipelago::place(i, ground, mark);
        if (site.beacon)
        {
            JourneyGame::Beacon beacon;
            beacon.lamp = Pnt3f(mark[0], mark[1], mark[2]);
            beacon.name = site.name;
            beacon.isle = site.region + 1;
            beacons.push_back(beacon);
            continue;
        }
        JourneyGame::Find find;
        find.at = Pnt3f(ground[0], ground[1], ground[2]);
        find.mark = Pnt3f(mark[0], mark[1], mark[2]);
        find.name = site.name;
        find.isle = site.region + 1;
        finds.push_back(find);
    }
    game.setBeacons(std::move(beacons));
    game.setFinds(std::move(finds));
    if (network == RealmRails::WEATHERED)
    {
        seatTravelers(game, land);
        game.setWorks(pointsOn);
    }
}

std::function<JourneyGame::Begin(RailNetwork &)> laying(RealmRails::Network network)
{
    return [network](RailNetwork &net) { return layOld(net, network); };
}
} // namespace

int JourneyMap::regionAt(float x, float z)
{
    const int land = Realm::landAt(x, z);
    if (land >= 0)
        return land + 1;
    return Realm::regionAt(x, z) == Realm::SUNKEN ? Realm::SUNKEN + 1 : 0;
}

int JourneyMap::stationAnchor(const RailNetwork &net, int station)
{
    const RealmRails::Station &s = RealmRails::stations()[static_cast<size_t>(station)];
    return anchorAt(net, s.line, s.point);
}

int JourneyMap::crossingEnd(const RailNetwork &net, int crossing, bool beyond)
{
    const RealmRails::Gap &gap = RealmRails::crossings()[static_cast<size_t>(crossing)];
    return anchorAt(net, gap.line, beyond ? gap.to : gap.from);
}

int JourneyMap::stationAt(const Pnt3f &at)
{
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    for (size_t i = 0; i < all.size(); ++i)
    {
        const RealmRails::Point p =
            RealmRails::at(RealmRails::lines()[static_cast<size_t>(all[i].line)], all[i].point);
        const float along = all[i].alongX ? at.x - p.x : at.z - p.z;
        const float across = all[i].alongX ? at.z - p.z : at.x - p.x;
        if (fabsf(along) < 60.0f && fabsf(across) < 16.0f && fabsf(at.y - p.y) < 12.0f)
            return static_cast<int>(i);
    }
    return -1;
}

void JourneyMap::begin(JourneyGame &game, const RailNetwork::Land &land,
                       RealmRails::Network network)
{
    game.start(land, laying(network), laterOf(network));
    furnish(game, land, network);
    // (asked for every texel of the map: worked out once, or an opening ride
    // that is skipped would stop the picture for half a second)
    static const JourneyWake kIsles = [] {
        JourneyWake isles;
        isles.start(regionAt);
        return isles;
    }();
    game.setIsles([](float x, float z) { return kIsles.isleAt(x, z); });
    std::vector<JourneyGame::SeaLamp> lamps;
    for (const Archipelago::SeaLamp &lamp : Archipelago::seaLamps())
        lamps.push_back({Pnt3f(lamp.at[0], lamp.at[1], lamp.at[2]), -1.0f, lamp.gap});
    game.setSeaLamps(std::move(lamps));
}

bool JourneyMap::change(JourneyGame &game, RealmRails::Network network)
{
    if (!game.exchange(laying(network), laterOf(network)))
        return false;
    furnish(game, game.land(), network);
    return true;
}

void JourneyMap::toOldDays(JourneyGame &game)
{
    const Expedition::Progress progress = game.progress();
    const RailNetwork::Land land = game.land();
    // (on rails of the player's own it has none in the old days: at home then)
    if (!game.exchange(laying(RealmRails::INTACT), layLegs))
        begin(game, land, RealmRails::INTACT);
    furnish(game, land, RealmRails::INTACT);
    seatTravelers(game, land);
    game.era().begin(RegionEra::Past);
    game.progress() = progress;
}

bool JourneyMap::mend(JourneyGame &game, int crossing, bool whole)
{
    if (!whole)
        return game.breakUp(crossing);
    if (crossing < 0 || crossing >= RealmRails::CROSSINGS)
        return false;
    const RealmRails::Gap &gap = RealmRails::crossings()[static_cast<size_t>(crossing)];
    return game.mend(
        crossing, pointsOf(RealmRails::lines()[static_cast<size_t>(gap.line)], gap.from, gap.to));
}

RealmRails::Network JourneyMap::networkOf(const std::string &saved)
{
    return JourneyGame::isExpedition(saved) ? RealmRails::WEATHERED : RealmRails::INTACT;
}

// How far it is, straight on from the end of an edge, to one where it has not
// been; kNowhere: there is none that way.
float JourneyMap::Rider::toNew(const RailNetwork &net, int edge, bool on) const
{
    using State = std::pair<int, bool>; // an edge, and which way over it
    std::map<State, float> least;
    using Next = std::pair<float, State>;
    std::priority_queue<Next, std::vector<Next>, std::greater<Next>> open;
    open.push({0.0f, {edge, on}});
    while (!open.empty())
    {
        const auto [length, state] = open.top();
        open.pop();
        const RailNetwork::Edge *const at = net.edge(state.first);
        if (!at || (least.count(state) != 0 && least[state] <= length))
            continue;
        least[state] = length;
        if (m_been.count(state.first) == 0)
            return length;
        const std::vector<RailNetwork::Port> &ports = net.ports(state.second ? at->b : at->a);
        float side = 0.0f;
        for (const RailNetwork::Port &port : ports)
            if (port.edge == state.first && port.atB == state.second)
                side = static_cast<float>(port.side);
        bool goes = false;
        for (const RailNetwork::Port &port : ports)
            if (static_cast<float>(port.side) * side < 0.0f)
            {
                goes = true;
                open.push({length + at->length(), {port.edge, !port.atB}});
            }
        if (!goes) // (it turns round there)
            open.push({length + at->length(), {state.first, !state.second}});
    }
    return kNowhere;
}

void JourneyMap::Rider::play(JourneyGame &game)
{
    const RailRoute &route = game.route();
    const RailNetwork &net = game.net();
    int source = 0;
    float u = 0.0f;
    bool on = true;
    route.where(source, u, on);
    if (const RailNetwork::Edge *const edge = net.edgeAt(source, u); edge && edge->id != m_last)
    {
        m_last = edge->id;
        ++m_been[edge->id];
        // (what is left may only be reached the other way round)
        if (toNew(net, edge->id, on) > toNew(net, edge->id, !on) + 2500.0f)
            game.turnRound();
    }
    if (game.meeting())
        return;
    // (no train goes into those sidings by itself; and where the line is shut
    // its driver gets off and does what there is to do)
    for (const RailRoute::Points::Siding &siding : game.points().sidings)
        for (const RailNetwork::Edge &edge : net.edges())
            if (std::find(siding.sources.begin(), siding.sources.end(), edge.rails->source) !=
                siding.sources.end())
                m_been.emplace(edge.id, 1);
    if (const int shut = game.stoppedBy(); shut >= 0)
        while (game.work(shut, 0.25f) == HandWorks::Turn::Moves)
        {
        }
    if (const RailRoute::Fork &fork = route.fork(); fork.there() && game.fork() >= 0.0f)
    {
        // where there is something new the soonest, else the way it has been
        // least
        int best = 0;
        std::pair<float, int> least{2.0f * kNowhere, 0};
        for (size_t i = 0; i < fork.ways.size(); ++i)
        {
            const RailNetwork::Port &way = fork.ways[i];
            const auto it = m_been.find(way.edge);
            const std::pair<float, int> costs{toNew(net, way.edge, !way.atB),
                                              it == m_been.end() ? 0 : it->second};
            if (costs < least)
            {
                least = costs;
                best = static_cast<int>(i);
            }
        }
        if (fork.chosen != best)
            game.turn(best < fork.chosen ? -1 : 1);
    }
    if (!game.standing())
        return;
    if (route.length() - game.distance() < 5.0f && game.railsEnd() >= 0)
        game.turnRound();
    game.go();
}
