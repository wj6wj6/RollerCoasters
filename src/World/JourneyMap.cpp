/************************************************************************
     File:        JourneyMap.cpp

     Comment:     See JourneyMap.h.

*************************************************************************/

#include "JourneyMap.h"

#include <math.h>

#include <algorithm>

#include "StormIsle.h"

Pnt3f JourneyMap::first()
{
    return Pnt3f(-62.0f, 11.0f, 204.0f);
}

float JourneyMap::heading()
{
    return 2.45f; // south-west, past the castle
}

namespace
{
float smooth(float t)
{
    t = (std::min)(1.0f, (std::max)(0.0f, t));
    return t * t * (3.0f - 2.0f * t);
}

// How much of a hill's height it has, `t` of the way along it: up for a little
// over half, down much steeper, and level to run on.
float hill(float t)
{
    return t < 0.54f ? smooth(t / 0.54f) : 1.0f - smooth((t - 0.54f) / 0.32f);
}
constexpr float kHillHigh = 42.0f;

// What is left of the line to the lighthouse, over the sea: straight on over
// an old hill, or to the left by the halt.
JourneyGame::Old oldLine()
{
    constexpr int kPoints = 41;
    constexpr float kFrom = 95.0f, kEach = 10.625f;
    JourneyGame::Old old;
    old.fork = 12;
    old.join = 37;
    const float parts = kFrom + kEach * static_cast<float>(old.fork);
    const float meets = kFrom + kEach * static_cast<float>(old.join);
    for (int i = 0; i < kPoints; ++i)
    {
        const float along = kFrom + kEach * static_cast<float>(i);
        const float side = 44.0f * smooth((along - parts) / 105.0f) *
                           (1.0f - smooth((along - meets + 105.0f) / 105.0f));
        Pnt3f right(0.0f, RailNetwork::kSea, 0.0f), left = right;
        Archipelago::onTheWay(along, 0.0f, right.x, right.z);
        Archipelago::onTheWay(along, side, left.x, left.z);
        if (i > old.fork && i < old.join)
            right.y += 0.9f * kHillHigh * hill((along - parts - 8.0f) / (meets - parts - 16.0f));
        old.ways[0].push_back(right);
        old.ways[1].push_back(left);
    }
    return old;
}
constexpr int kHaltPoint = 25; // of the old line, a little past its halt
} // namespace

void JourneyMap::begin(JourneyGame &game, const RailNetwork::Land &land)
{
    const float x = Archipelago::middleX(Archipelago::STORM);
    const float z = Archipelago::middleZ(Archipelago::STORM);
    game.start(land, first(), heading(), 110.0f,
               Pnt3f(x + StormIsle::kTowerX, StormIsle::kLampY, z + StormIsle::kTowerZ));
    game.addStation(
        Pnt3f(x + StormIsle::kStationX, StormIsle::kStationY + 1.0f, z + StormIsle::kStationZ));
    std::vector<JourneyGame::Beacon> beacons;
    std::vector<JourneyGame::Find> finds;
    for (int i = 0; i < Isles::SITES; ++i)
    {
        const Isles::Site &site = Isles::site(i);
        float ground[3], mark[3];
        Archipelago::place(i, ground, mark);
        if (site.beacon)
        {
            JourneyGame::Beacon beacon;
            beacon.lamp = Pnt3f(mark[0], mark[1], mark[2]);
            beacon.name = site.name;
            beacon.isle = site.isle + 1;
            beacons.push_back(beacon);
            continue;
        }
        JourneyGame::Find find;
        find.at = Pnt3f(ground[0], ground[1], ground[2]);
        find.mark = Pnt3f(mark[0], mark[1], mark[2]);
        find.name = site.name;
        find.isle = site.isle + 1;
        find.friendly = i == Isles::HAMLET || i == Isles::WOODCUTTERS || i == Isles::OLD_MINE ||
                        i == Isles::FLOWER_FIELDS;
        finds.push_back(find);
    }
    game.setBeacons(std::move(beacons));
    game.setFinds(std::move(finds));
    game.setIsles([](float wx, float wz) { return Archipelago::isleAt(wx, wz) + 1; });
    float halt[3];
    Archipelago::halt(halt);
    game.setOld(oldLine(), Pnt3f(halt[0], halt[1], halt[2]), kHaltPoint);
    std::vector<Pnt3f> lamps;
    for (int i = 0; i < Archipelago::kSeaLamps; ++i)
    {
        float at[3];
        Archipelago::seaLamp(i, at);
        lamps.emplace_back(at[0], at[1], at[2]);
    }
    game.setSeaLamps(lamps);
}

RailNetwork::Plan JourneyMap::nextPiece(const JourneyGame &game)
{
    const RailNetwork &net = game.net();
    RailNetwork::Spot from;
    from.anchor = game.railsEnd();
    if (from.none())
        return {};
    if (game.hasOld() && !game.joined())
    {
        RailNetwork::Spot old;
        old.anchor = game.oldBegins();
        const RailNetwork::Plan bridge = net.plan(from, old);
        if (bridge.ok())
            return bridge;
    }
    const RailRoute::Place last = game.route().place(game.route().length());
    const Pnt3f end = last.at, on = last.forward;
    const auto away = [&end](const Pnt3f &p) { return hypotf(p.x - end.x, p.z - end.z); };
    // to the nearest great lamp that is dark
    const JourneyGame::Beacon *goal = nullptr;
    for (const JourneyGame::Beacon &beacon : game.beacons())
        if (!beacon.lit() && (!goal || away(beacon.lamp) < away(goal->lamp)))
            goal = &beacon;
    Pnt3f to = goal ? goal->lamp : Pnt3f(end.x + on.x * 200.0f, 0.0f, end.z + on.z * 200.0f);
    if (!goal && !(to.x > RailNetwork::kWest + 150.0f && to.x < RailNetwork::kEast - 150.0f &&
                   to.z > RailNetwork::kNorth + 150.0f && to.z < RailNetwork::kSouth - 150.0f))
        to = Pnt3f(JourneyWake::kX, 0.0f, JourneyWake::kZ); // (not off the map)
    const float high = end.y - net.rest(end.x, end.z);
    float left = away(to), raise = 0.0f, most = 235.0f;
    if (goal && left < JourneyGame::kPour)
        // past it, and round it once more if that was not enough
        to = Pnt3f(end.x + on.x * 150.0f, 0.0f, end.z + on.z * 150.0f);
    else if (goal && left < 330.0f)
    {
        // up, and down again fast
        most = high > 25.0f ? 110.0f : 125.0f;
        raise = high > 25.0f || left < 170.0f ? 0.0f : kHillHigh;
    }
    else
    {
        // by way of what there is to find beside it
        float best = goal ? 170.0f : 1.0e9f;
        const Pnt3f lamp = to;
        for (const JourneyGame::Find &find : game.finds())
        {
            const float there = away(find.at);
            const float ahead = (find.at.x - end.x) * on.x + (find.at.z - end.z) * on.z;
            if (find.since >= 0.0f || there < 95.0f || (goal && ahead < 0.3f * there))
                continue;
            const float more =
                goal ? there + hypotf(find.at.x - lamp.x, find.at.z - lamp.z) - left : there;
            if (more < best)
            {
                best = more;
                to = find.at;
            }
        }
        if (goal && to.x == lamp.x && left < 330.0f + most)
            left -= 300.0f; // (a hill from there)
        else
            left = away(to);
    }
    const float go = (std::min)((std::max)(left, 90.0f), most);
    const float dx = (to.x - end.x) / (std::max)(1.0f, away(to)) * go;
    const float dz = (to.z - end.z) / (std::max)(1.0f, away(to)) * go;
    RailNetwork::Plan next;
    for (float shorter : {1.0f, 0.5f})
        for (float turn : {0.0f, 0.9f, -0.9f, 1.6f, -1.6f, 2.4f, -2.4f, 3.1f})
        {
            const float c = cosf(turn) * shorter, s = sinf(turn) * shorter;
            next = net.planAbout(
                from, Pnt3f(end.x + dx * c - dz * s, 0.0f, end.z + dx * s + dz * c), raise);
            if (next.ok())
                return next;
        }
    return next;
}
