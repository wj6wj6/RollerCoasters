/************************************************************************
     File:        JourneyMap.cpp

     Comment:     See JourneyMap.h.

*************************************************************************/

#include "JourneyMap.h"

#include <math.h>

#include <algorithm>

#include "RealmRails.h"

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

// The four lines: an anchor where another leaves, at each station and at
// least every 22 control points, and the rails between them.
JourneyGame::Begin layOld(RailNetwork &net)
{
    using namespace RealmRails;
    const std::vector<Line> &all = lines();
    std::vector<std::map<int, int>> anchors(all.size()); // by control point
    JourneyGame::Begin begin;
    const Station &first = stations().front();
    for (size_t which = 0; which < LEGS; ++which)
    {
        const Line &line = all[which];
        const auto anchorAt = [&](size_t k) {
            const int i = line.anchors[k];
            const bool start = k == 0, end = k + 1 == line.anchors.size();
            if (end && line.closed)
                return anchors[which].begin()->second;
            if (start || end)
                if (const Join join = joinOf(static_cast<int>(which), end); join.line >= 0)
                    return anchors[static_cast<size_t>(join.line)].at(join.point);
            return net.addOld(point(at(line, i)), wayAt(line, i));
        };
        for (size_t k = 0; k < line.anchors.size(); ++k)
        {
            const int here = anchorAt(k);
            if (k > 0)
            {
                const int from = line.anchors[k - 1], to = line.anchors[k];
                std::vector<Pnt3f> points;
                for (int i = from - 1; i <= to + 1; ++i)
                    points.push_back(point(line.points[static_cast<size_t>(i)]));
                const int edge = net.addOld(anchors[which].at(from), here, points);
                if (static_cast<int>(which) == first.line && from == first.point)
                {
                    begin.edge = edge;
                    begin.front = JourneyGame::kTrain * 0.5f;
                    net.setMain(anchors[which].at(from));
                }
            }
            anchors[which][line.anchors[k]] = here;
        }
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
            std::vector<Pnt3f> points;
            for (int i = from - 1; i <= to + 1; ++i)
                points.push_back(point(line.points[static_cast<size_t>(i)]));
            const int here =
                k + 1 == line.anchors.size() ? b : net.addOld(point(at(line, to)), wayAt(line, to));
            net.addOld(before, here, points);
            before = here;
        }
    }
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
    const Pnt3f at =
        point(RealmRails::at(RealmRails::lines()[static_cast<size_t>(s.line)], s.point));
    for (const RailNetwork::Anchor &anchor : net.anchors())
        if (fabsf(anchor.at.x - at.x) + fabsf(anchor.at.y - at.y) + fabsf(anchor.at.z - at.z) <
            0.5f)
            return anchor.id;
    return -1;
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

void JourneyMap::begin(JourneyGame &game, const RailNetwork::Land &land)
{
    game.start(land, layOld, layLegs);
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
        find.friendly = site.friendly;
        finds.push_back(find);
    }
    game.setBeacons(std::move(beacons));
    game.setFinds(std::move(finds));
    game.setIsles(regionAt);
    std::vector<Pnt3f> lamps;
    for (const Archipelago::SeaLamp &lamp : Archipelago::seaLamps())
        lamps.emplace_back(lamp.at[0], lamp.at[1], lamp.at[2]);
    game.setSeaLamps(lamps);

    // on the platform of the Sea Station, beside the rails
    constexpr int kWaits = 1;
    const RealmRails::Station &sea = RealmRails::stations()[kWaits];
    const Pnt3f rails =
        point(RealmRails::at(RealmRails::lines()[static_cast<size_t>(sea.line)], sea.point));
    Pnt3f halt = rails;
    (sea.alongX ? halt.z : halt.x) += 9.0f;
    halt.y = Realm::platformOver(rails.y);
    game.setHalt(stationAnchor(game.net(), kWaits), halt, rails);
}

// How far it is, straight on from the end of an edge, to one where it has not
// been; kNowhere: there is none that way.
float JourneyMap::Rider::toNew(const RailNetwork &net, int edge, bool on) const
{
    using State = std::pair<int, bool>; // an edge, and which way over it
    std::map<State, float> least;
    std::vector<std::pair<float, State>> open{{0.0f, {edge, on}}};
    while (!open.empty())
    {
        const auto next = std::min_element(open.begin(), open.end());
        const auto [far, state] = *next;
        open.erase(next);
        const RailNetwork::Edge *const at = net.edge(state.first);
        if (!at || (least.count(state) != 0 && least[state] <= far))
            continue;
        least[state] = far;
        if (m_been.count(state.first) == 0)
            return far;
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
                open.push_back({far + at->length(), {port.edge, !port.atB}});
            }
        if (!goes) // (it turns round there)
            open.push_back({far + at->length(), {state.first, !state.second}});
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
