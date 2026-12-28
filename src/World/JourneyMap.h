/************************************************************************
     File:        JourneyMap.h

     Comment:     Where the first journey of Light the Archipelago begins on
                  the map (Archipelago) and what it goes to, and a simple
                  player of it: straight for the lighthouse, with a Hill on the
                  way and one just before it (--journey, and tests/JourneyCheck.cpp).

*************************************************************************/
#pragma once

#include "Archipelago.h"
#include "JourneyGame.h"

namespace JourneyMap
{
// The first line's beginning, on the home island's south shore.
Pnt3f first();
float heading();

void begin(JourneyGame &game, JourneyLine::Land land);

// What the player of --journey and the tests lays next: into the old rails,
// then from lamp to lamp, by way of the places near its way.
JourneyLine::Plan nextPiece(const JourneyGame &game);
} // namespace JourneyMap
