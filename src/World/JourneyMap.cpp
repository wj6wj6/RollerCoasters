/************************************************************************
     File:        JourneyMap.cpp

     Comment:     See JourneyMap.h.

*************************************************************************/

#include "JourneyMap.h"

#include <math.h>

#include "StormIsle.h"

Pnt3f JourneyMap::first()
{
    return Pnt3f(-62.0f, 11.0f, 204.0f);
}

float JourneyMap::heading()
{
    return 2.45f; // south-west, past the castle
}

void JourneyMap::begin(JourneyGame &game, JourneyLine::Land land)
{
    const float x = Archipelago::middleX(Archipelago::STORM);
    const float z = Archipelago::middleZ(Archipelago::STORM);
    game.start(
        std::move(land), first(), heading(), 110.0f,
        {{Pnt3f(x + StormIsle::kStationX, StormIsle::kStationY + 1.0f, z + StormIsle::kStationZ),
          "Storm Light Station"}},
        Pnt3f(x + StormIsle::kTowerX, StormIsle::kLampY, z + StormIsle::kTowerZ));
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
    const Pnt3f station = line.stations().front().at, end = line.end();
    const float left = hypotf(station.x - end.x, station.z - end.z);
    // the last piece is the Hill, from 230 units before the station
    const float hill = 230.0f;
    if (left <= hill + 5.0f)
        return line.plan(JourneyLine::Part::Hill, station);
    // ... and one in the open sea, for the sea lamps further off
    if (line.pieces() == 2 && left > hill + JourneyLine::kReach)
        return line.plan(JourneyLine::Part::Hill, station);
    const float go = left - hill < JourneyLine::kReach ? left - hill : JourneyLine::kReach;
    return line.plan(JourneyLine::Part::Rails, Pnt3f(end.x + (station.x - end.x) * go / left, 0.0f,
                                                     end.z + (station.z - end.z) * go / left));
}
