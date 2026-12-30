/************************************************************************
     File:        JourneyMap.h

     Comment:     What of the map (Realm.h, RealmRails.h) the game of Light the
                  Archipelago plays with: the old era's whole railway as rails
                  a train can take, the great lamps, the places to find, the
                  sea lamps; or, for the expedition, what the years left of the
                  railway and a landmark stop in each region, at which its town
                  wakes and a blueprint is found.

*************************************************************************/
#pragma once

#include <map>

#include "Archipelago.h"
#include "JourneyGame.h"
#include "RealmRails.h"

namespace JourneyMap
{
// All of it, the train at the platform of Glimmer Central: on the whole of the
// old railway, or (WEATHERED) an expedition on what is left of it.
void begin(JourneyGame &game, const RailNetwork::Land &land,
           RealmRails::Network network = RealmRails::INTACT);
// The other one of the two under a train on its way, as it is and as fast as
// it goes: for the tunnel of the opening ride, when EraLayer::takeFlip() says
// so. False, and nothing has changed, where it would have no rails.
bool change(JourneyGame &game, RealmRails::Network network);
// The expedition in the old days: the whole railway, nobody to wake and nothing
// to mend, with its progress as it was. The player's own rails are gone from it
// (JourneyGame::save() before that keeps them). To try things out.
void toOldDays(JourneyGame &game);
// One of the old crossings whole by its own rails, or broken again
// (JourneyGame::mend(), breakUp()).
bool mend(JourneyGame &game, int crossing, bool whole);
// Which of them a saved journey is on: begin() on that, then load() it.
RealmRails::Network networkOf(const std::string &saved);

// The anchor on one side of an old crossing (RealmRails::Crossing), or the
// far one; -1: there is none (it is whole).
int crossingEnd(const RailNetwork &net, int crossing, bool beyond);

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
