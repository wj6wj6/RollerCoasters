/************************************************************************
     File:        JourneyMap.h

     Comment:     What of the map (Realm.h, RealmRails.h) the game of Light the
                  Archipelago plays with: the old era's whole railway as rails
                  a train can take, the great lamps, the places to find, the
                  sea lamps, and who waits at the Sea Station.

*************************************************************************/
#pragma once

#include <map>

#include "Archipelago.h"
#include "JourneyGame.h"

namespace JourneyMap
{
// All of it, the train at the platform of Glimmer Central.
void begin(JourneyGame &game, const RailNetwork::Land &land);

// The region at (x, z) as JourneyGame numbers them: 1 and up, 0 the open sea.
int regionAt(float x, float z);
// The old railway's anchor at a station (RealmRails::stations()).
int stationAnchor(const RailNetwork &net, int station);
// The station whose platforms are at `at`; -1: none.
int stationAt(const Pnt3f &at);

// The player of --journey and the tests: drives on, at each fork to where it
// has not been yet, and turns round where the rails end or when what is left
// lies the other way.
class Rider
{
  public:
    // After each JourneyGame::advance(); does what there is to do.
    void play(JourneyGame &game);
    // Over how many edges.
    int been() const
    {
        return static_cast<int>(m_been.size());
    }

  private:
    static constexpr float kNowhere = 1.0e8f;
    float toNew(const RailNetwork &net, int edge, bool on) const;

    std::map<int, int> m_been; // edges
    int m_last = -1;
};
} // namespace JourneyMap
