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

// What is left of the line to the lighthouse, over the sea: straight on over
// an old hill, or to the left by the halt.
JourneyLine::Old oldLine()
{
    constexpr int kPoints = 41;
    constexpr float kFrom = 95.0f, kEach = 10.625f;
    JourneyLine::Old old;
    old.fork = 12;
    old.join = 37;
    const float parts = kFrom + kEach * static_cast<float>(old.fork);
    const float meets = kFrom + kEach * static_cast<float>(old.join);
    for (int i = 0; i < kPoints; ++i)
    {
        const float along = kFrom + kEach * static_cast<float>(i);
        const float side = 44.0f * smooth((along - parts) / 105.0f) *
                           (1.0f - smooth((along - meets + 105.0f) / 105.0f));
        Pnt3f right(0.0f, JourneyLine::kSea, 0.0f), left = right;
        Archipelago::onTheWay(along, 0.0f, right.x, right.z);
        Archipelago::onTheWay(along, side, left.x, left.z);
        if (i > old.fork && i < old.join)
            right.y += 0.9f * JourneyLine::kHillHigh *
                       JourneyLine::hill((along - parts - 8.0f) / (meets - parts - 16.0f));
        old.ways[0].push_back(right);
        old.ways[1].push_back(left);
    }
    return old;
}
constexpr int kHaltPoint = 25; // of the old line, a little past its halt
} // namespace

void JourneyMap::begin(JourneyGame &game, JourneyLine::Land land)
{
    const float x = Archipelago::middleX(Archipelago::STORM);
    const float z = Archipelago::middleZ(Archipelago::STORM);
    game.start(
        std::move(land), first(), heading(), 110.0f,
        {{Pnt3f(x + StormIsle::kStationX, StormIsle::kStationY + 1.0f, z + StormIsle::kStationZ),
          "The Old Station"}},
        Pnt3f(x + StormIsle::kTowerX, StormIsle::kLampY, z + StormIsle::kTowerZ));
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

JourneyLine::Plan JourneyMap::nextPiece(const JourneyGame &game)
{
    const JourneyLine &line = game.line();
    if (line.hasOld() && !line.joined())
        return line.plan(JourneyLine::Part::Rails, line.old().ways[0].front());
    const Pnt3f station = line.stations().front().at, end = line.end();
    const float left = hypotf(station.x - end.x, station.z - end.z);
    // the last piece is the Hill, from 230 units before the station
    const float hill = 230.0f;
    if (left <= hill + 5.0f)
        return line.plan(JourneyLine::Part::Hill, station);
    // ... and one in the open sea, for the sea lamps further off
    if (line.pieces() == 1 && left > hill + JourneyLine::kReach)
        return line.plan(JourneyLine::Part::Hill, station);
    const float go = left - hill < JourneyLine::kReach ? left - hill : JourneyLine::kReach;
    return line.plan(JourneyLine::Part::Rails, Pnt3f(end.x + (station.x - end.x) * go / left, 0.0f,
                                                     end.z + (station.z - end.z) * go / left));
}
