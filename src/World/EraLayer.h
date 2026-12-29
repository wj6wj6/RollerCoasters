/************************************************************************
     File:        EraLayer.h

     Comment:     One map, three times (Light the Archipelago's expedition):
                  how each of the seven regions (Realm.h) looks as it was in
                  the old days (Past), as nature took it back (Reclaimed), and
                  once a train comes again (Revived). What differs is which of
                  its two maps the land shows (worldEra(): the one full of
                  people, or the one they left centuries ago), whether the five
                  old bridges stand, and a few numbers for each region: how
                  bright its windows are, whether its chimneys smoke and its
                  mills turn, how much has grown over it.

                  The opening ride goes from the first to the second inside a
                  tunnel: the light goes, all of it changes in the dark, and
                  the light comes back (beginTunnelTransition()).

                  Only numbers, from the time alone: no graphics here.
                  tests/EraLayerCheck.cpp.

*************************************************************************/
#pragma once

#include <string>

#include "Realm.h"
#include "RealmRails.h"

enum class RegionEra : unsigned char
{
    Past,
    Reclaimed,
    Revived
};

class EraLayer
{
  public:
    static constexpr int kRegions = Realm::REGIONS;
    static constexpr float kRevives = 7.0f; // seconds, for a town to wake
    // What still grows on a town that woke: some of it is there to stay.
    static constexpr float kKept = 0.35f;

    // For the picture and what moves in it, by region (Realm::Region).
    struct Look
    {
        float windowGlow[kRegions] = {};     // 0 to 1: what lit windows give off
        float smokeIntensity[kRegions] = {}; // of chimneys and hot springs, 0 to 1
        float mechanismSpeed[kRegions] = {}; // times the speed of mills and cranes
        float foliageAmount[kRegions] = {};  // moss, vines, snow, coral: 0 to 1
        bool foliageOverlay[kRegions] = {};  // is any of it to be drawn?
        bool intactOldBridges = true;        // else they are broken: broken()
        Realm::WorldEra world = Realm::WorldEra::Past;
        float shade = 0.0f; // the tunnel's dark: 0 none, 1 black
    };
    const Look &look() const
    {
        return m_look;
    }

    // All of it in one era, at once.
    void begin(RegionEra era);
    RegionEra era(int region) const;
    // Turns a region over to an era, from how it looks now, in so many
    // seconds (0: at once): its windows first, then smoke, then the mills.
    void set(int region, RegionEra era, float seconds);
    // The train came: false when it is awake already.
    bool revive(int region, float seconds = kRevives);
    int revived() const; // how many regions are
    // Is any of it still changing?
    bool changing() const;

    // The dark of a tunnel, on the opening ride. Where it is darkest every
    // region of the Past becomes Reclaimed and the bridges are broken.
    enum class Tunnel : unsigned char
    {
        Open, // none, or through it
        Darkening,
        Dark,
        Lightening
    };
    static constexpr float kDarkens = 1.2f, kDark = 2.0f, kLightens = 1.4f;
    // `dark`: seconds of black, for a longer tunnel. False when one is under
    // way, or there is nothing of the past left.
    bool beginTunnelTransition(float dark = kDark);
    Tunnel tunnel() const
    {
        return m_tunnel;
    }
    // Once, when it has changed: the time to put other rails under the train
    // (JourneyMap::change()) and the other map round it (worldEra()).
    bool takeFlip();
    // Whoever skips the ride: as after the tunnel, at once.
    void skipTunnel();

    void advance(float seconds);

    // The five old crossings (RealmRails::Crossing): one is whole in the old
    // days, and again once the player's rails go over it.
    bool intactOldBridges() const
    {
        return m_look.intactOldBridges;
    }
    // The map to show: Past only as long as nothing has gone by. A town that
    // wakes again stands among its ruins.
    Realm::WorldEra worldEra() const
    {
        return m_intact ? Realm::WorldEra::Past : Realm::WorldEra::Ruined;
    }
    void setRepaired(int crossing, bool repaired);
    bool repaired(int crossing) const;
    bool broken(int crossing) const;

    // As one line of text. What was still changing is read as if it were
    // over. False when it makes no sense, and then nothing has changed.
    std::string save() const;
    bool load(const std::string &line);

  private:
    struct Values
    {
        float glow = 1.0f, smoke = 1.0f, turns = 1.0f, grown = 0.0f;
    };
    struct Region
    {
        RegionEra era = RegionEra::Past;
        Values from;
        float since = 0.0f, seconds = 0.0f; // of its change; over when equal
    };
    static Values target(RegionEra era);
    static Values now(const Region &region);
    void flip();
    void show();

    Region m_regions[kRegions];
    Tunnel m_tunnel = Tunnel::Open;
    float m_tunnelFor = 0.0f, m_dark = kDark; // seconds in that part of it
    bool m_flipped = false;
    bool m_intact = true;
    unsigned int m_repaired = 0; // a bit for each crossing
    Look m_look = first();
    static Look first();
};
