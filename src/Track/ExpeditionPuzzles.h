/************************************************************************
     File:        ExpeditionPuzzles.h

     Comment:     What the expedition of Light the Archipelago gathers on its
                  way, and what stands in it (JourneyGame has the train and
                  the rails):

                  * five silent travelers, met in any order, each of whom
                    takes a seat again and brings a blueprint of the railway
                    (Blueprints, Abilities);
                  * two tide gates that the waves of a stone or of the train
                    lift (TideGate);
                  * an old pocket watch that turns the hour, and what only
                    shows at some hours and in some weather (PocketWatch,
                    Viewlines);
                  * old tickets, stamps and parts of blueprints in all the
                    corners of the map (Album), and a scrapbook (Scrapbook);
                  * people of the old days who can still be seen, faintly, at
                    what they did there (Echoes).

                  Nothing here can be lost or done too late. No window, no
                  graphics: tests/ExpeditionPuzzlesCheck.cpp.

*************************************************************************/
#pragma once

#include <array>
#include <string>
#include <vector>

#include "Realm.h"
#include "Utilities/Pnt3f.H"
#include "WaterWaves.h"

namespace Expedition
{
//************************************************************************
//
// * The travelers, and what they bring
//========================================================================
enum Traveler
{
    FLOWER_GROWER,
    LIGHTHOUSE_KEEPER,
    MOUNTAIN_CARPENTER,
    DEPOT_MECHANIC,
    TEA_TRAVELER,
    TRAVELERS
};
struct Blueprint
{
    const char *who;
    const char *brings;
    int region; // Realm::Region, where they wait
    int level;  // 1 to 5
    float span; // units between two anchors
};
const Blueprint &blueprint(int traveler);

// All a player may do, for whoever asks: the rails (JourneyGame), the drone,
// the glider.
struct Abilities
{
    static constexpr int kUnlimited = 1 << 20;

    float span = 100.0f; // of one piece of rails
    int anchors = 60;    // the player's own that may stand at once
    float droneRadius = 160.0f;
    float cruise = 78.0f; // units a second, on the level
    float thrust = 1.0f;  // of the furnace
    float climbs = 0.42f; // the steepest slope it starts on from a stand
    float glideSpeed = 1.0f, glideFall = 1.0f;
    // what the relics add: the furnace's steam lasts, one swims, one jumps
    float steam = 1.0f, swims = 1.0f, leaps = 1.0f;
    bool underSea = false;    // watertight rails and the glass over them
    bool throughRock = false; // tunnels, and long suspension bridges
    bool cloudRail = false;   // the cog rail over the clouds
    bool thermals = false;    // warm air lifts the glider
};

class Blueprints
{
  public:
    // They get on, bringing it. False: they are aboard already.
    bool reunite(int traveler);
    bool aboard(int traveler) const;
    void setAboard(unsigned int mask) // these, and nobody else
    {
        m_aboard = mask & ((1u << TRAVELERS) - 1u);
    }
    unsigned int mask() const // a bit for each
    {
        return m_aboard;
    }
    int reunited() const;
    // The furnace, and a car for each of them: 1 to 6.
    int cars() const
    {
        return 1 + reunited();
    }
    // Everything at once, for those who only want to build.
    void setSandbox(bool on)
    {
        m_sandbox = on;
    }
    bool sandbox() const
    {
        return m_sandbox;
    }
    // Is what they bring to be had?
    bool has(int traveler) const
    {
        return m_sandbox || aboard(traveler);
    }

  private:
    unsigned int m_aboard = 0;
    bool m_sandbox = false;
};

//************************************************************************
//
// * Old tickets, stamps and parts of blueprints
//========================================================================
enum class Gift : unsigned char // each a little of it
{
    Anchors,
    Span,
    Drone,
    Glide,
    Furnace,
    Kinds
};
struct Ticket
{
    enum Kind : unsigned char
    {
        OldTicket, // at a place with a name
        Stamp,     // at a station
        Part       // of a blueprint, at one of the towers' feet
    };
    Kind kind;
    Gift gift;
    int region;
    const char *place;
    float x, z; // on what is highest there: Archipelago::ground()
};
// All of them, always the same: one at each place and each station.
const std::vector<Ticket> &tickets();

// What was left behind where nobody walks: on the bed of the sea, and on tops
// only the wind leads to. Each is a thing of its own (RelicShapes), taken by
// touching it, on the wing as well, and good for something from then on.
enum Relic
{
    HELMET,  // under the shipwreck
    GAUGE,   // in the drowned gate
    LENS,    // at the foot of the drowned light
    SAIL,    // on the tip of the fire pagoda
    GOGGLES, // on the gallery of the harbour light
    FEATHER, // in the crown of the elder tree
    RELICS
};
struct RelicPlace
{
    const char *name;
    const char *gives;
    int region;
    Pnt3f at;  // its foot
    bool dive; // else one comes to it through the air
};
const RelicPlace &relicPlace(int relic);

class Album
{
  public:
    static constexpr float kTouches = 5.5f; // units, to a relic
    // The relic one touches there that is still there; -1: none.
    int touched(const Pnt3f &feet) const;
    bool take(int relic); // false: it has been, or there is none
    void put(int relic);  // back, for who tries things out
    bool took(int relic) const
    {
        return relic >= 0 && relic < RELICS && m_took[static_cast<size_t>(relic)];
    }
    int relics() const;       // how many
    bool collect(int ticket); // false: it has it, or there is none
    bool has(int ticket) const;
    int count() const;
    int countIn(int region) const;
    int gifts(Gift gift) const
    {
        return m_gifts[static_cast<size_t>(gift)];
    }
    // One not yet collected within reach; -1: none.
    int nearest(float x, float z, float reach = 7.0f) const;

  private:
    std::vector<bool> m_has;
    std::array<int, static_cast<size_t>(Gift::Kinds)> m_gifts = {};
    std::array<bool, RELICS> m_took = {};
};

Abilities abilities(const Blueprints &blueprints, const Album &album);

//************************************************************************
//
// * The tide gates
//========================================================================
// A float on the water, and what it lifts. Each wave that rocks it hard
// enough winds the gate's spring a little; some of them one after another
// open it, and it stays open. What rocks it is what stirs the sea: the drops
// of WaterWaves (a stone, the train going in or out), whose rings run at the
// speed they have in the picture.
class TideGate
{
  public:
    static constexpr float kSwing = 0.12f;   // the least wave that counts, units
    static constexpr float kPatience = 5.0f; // seconds the spring holds without one
    static constexpr float kLifts = 5.0f;    // seconds
    static constexpr float kShuts = 90.0f;   // units round it no rails go under water

    TideGate() = default;
    // `byHand`: a wheel winds its spring (HandWorks), and no wave does; it does
    // not unwind either.
    TideGate(float x, float z, bool byHand = false) : m_x(x), m_z(z), m_byHand(byHand)
    {
    }
    float x() const // of the float, and of the gate deep under it
    {
        return m_x;
    }
    float z() const
    {
        return m_z;
    }

    void splash(const WaterWaves::Drop &drop);
    void advance(float seconds);
    // For one who knows the water better: how high it stands at the float
    // now, over still water, `seconds` after the last time.
    void feel(float height, float seconds);

    float height() const // of the float
    {
        return m_height;
    }
    int waves() const // that have rocked it, one after another
    {
        return m_waves;
    }
    float wound() const // 0 to 1
    {
        return m_wound;
    }
    float lift() const // 0 shut to 1 open
    {
        return m_lift;
    }
    bool opening() const // it will be open by itself
    {
        return m_wound >= 1.0f;
    }
    bool open() const
    {
        return m_lift >= 1.0f;
    }
    void set(float wound, bool open); // as saved

  private:
    struct Ring
    {
        float due;    // seconds until it is there; negative: past
        float height; // its hollow or crest
        float width;  // seconds
    };
    float m_x = 0.0f, m_z = 0.0f;
    bool m_byHand = false;
    std::vector<Ring> m_rings;
    float m_height = 0.0f;
    float m_turned = 0.0f; // where it last turned back
    float m_far = 0.0f;    // the furthest since, up or down
    float m_quiet = 1.0e3f;
    int m_waves = 0;
    float m_wound = 0.0f, m_lift = 0.0f;
};
enum Gate
{
    HARBOUR_GATE, // where the old line went under the sea
    GALLERY_GATE, // on the far side of the sunken station
    GATES
};
struct GatePlace
{
    const char *name;
    float x, z;
    bool byHand;
};
const GatePlace &gatePlace(int gate);

//************************************************************************
//
// * The hour, the weather, and what they show
//========================================================================
struct Weather
{
    float rain = 0.0f, fog = 0.0f, clouds = 0.0f; // 0 to 1
    float aurora = 0.0f;                          // at night
};
// What it tends to with so many of the six chief stations awake: from steady
// rain to a clear sky (between two numbers it is between them).
Weather weatherWith(float awake);

class PocketWatch
{
  public:
    float hour() const // 0 to 24
    {
        return m_hour;
    }
    // The hand turned, on or back: the sky follows it smoothly.
    void turn(float hours);
    void set(float hour); // at once
    void advance(float seconds);
    bool turning() const
    {
        return m_left != 0.0f;
    }

  private:
    float m_hour = 6.0f;
    float m_left = 0.0f; // hours still to go
};

enum Secret
{
    PADDY_SIGNPOST,  // in the water of the terraces, when the morning's fog is gone
    TWILIGHT_ARCH,   // the low sun through the Waterfall Arch
    MOONLIT_STATION, // the moon on the platforms under the sea
    SECRETS
};
struct Viewline
{
    const char *name;
    int region;
    float x, z, reach;       // from where it is seen
    float from, to, soft;    // hours, and how long it fades in and out
    float mostRain, mostFog; // over this it is gone
};
const Viewline &viewline(int secret);
// How clearly it shows, 0 to 1.
float clarity(int secret, float hour, const Weather &weather);

class Viewlines
{
  public:
    static constexpr float kClear = 0.6f, kLooks = 1.5f; // seconds looked at
    // Someone is at (x, z): the one they have found just now; -1: none.
    int look(float x, float z, float hour, const Weather &weather, float seconds);
    bool found(int secret) const;
    void set(int secret);
    unsigned int mask() const
    {
        return m_found;
    }

  private:
    unsigned int m_found = 0;
    std::array<float, SECRETS> m_looked = {};
};

//************************************************************************
//
// * The scrapbook
//========================================================================
enum Scrap
{
    WHALE_BESIDE,   // past a whale, in the gallery under the sea
    ARCH_AT_DUSK,   // over the Waterfall Arch in the evening sun
    CLOUDS_TO_BATH, // in one glide from the observatory to the hot springs
    SCRAPS
};
// Where the player is, for the scrapbook and everything that lies about.
struct Moment
{
    Pnt3f at;
    bool riding = false, gliding = false;
    float whaleAway = 1.0e6f; // the nearest one, units
};
class Scrapbook
{
  public:
    int see(const Moment &moment, float hour, const Weather &weather); // a new one; -1: none
    bool has(int scrap) const;
    void set(int scrap);
    unsigned int mask() const
    {
        return m_has;
    }

  private:
    unsigned int m_has = 0;
    bool m_fromPeak = false; // gliding since the observatory
};

//************************************************************************
//
// * Echoes of the old days
//========================================================================
// Who sat, waited or worked there once. They come when the great bell in the
// clock tower has been rung by hand, and for as long as the islands remember it:
// seen only from close by, as light, and gone again when one goes. Nothing
// depends on them.
struct Echo
{
    enum Doing : unsigned char
    {
        Sitting,
        Standing,
        Waving,
        Working,
        Strolling // to and fro, the way they face
    };
    const char *name;
    int region;
    float x, z;
    bool platform; // on a station's: else on the ground there
    Doing doing;
    int people;  // side by side
    float faces; // radians, 0 towards +x
};
const std::vector<Echo> &echoes();
// Who else is at the market under the clock (MARKET), and comes and goes with it.
constexpr int MARKET = 0;
const std::vector<Echo> &market();

class Echoes
{
  public:
    static constexpr float kNear = 42.0f, kFar = 95.0f; // units: all of it, nothing
    static constexpr float kComes = 1.6f;               // seconds
    static constexpr float kRemembers = 420.0f;         // ... after the bell
    static constexpr float kFades = 12.0f;              // ... the last of them
    // The great bell has been struck.
    void ring()
    {
        m_rung = kRemembers;
    }
    void forget()
    {
        m_rung = 0.0f;
    }
    float rung() const // seconds the islands still remember it
    {
        return m_rung;
    }
    void remember(float seconds)
    {
        m_rung = seconds >= 0.0f && seconds <= kRemembers ? seconds : 0.0f;
    }
    // Someone is at (x, z): the echo they have come upon, once each time they
    // do; -1: none.
    int advance(float x, float z, float seconds);
    float strength(int echo) const; // as it is seen, 0 to 1
    bool met(int echo) const;       // ever
    void set(int echo);
    int count() const;
    unsigned int mask() const
    {
        return m_met;
    }

  private:
    unsigned int m_met = 0;
    int m_at = -1; // the one they are with
    float m_rung = 0.0f;
    std::vector<float> m_strength;
};

//************************************************************************
//
// * All of it
//========================================================================
struct Progress
{
    Progress();

    Blueprints blueprints;
    Album album;
    std::array<TideGate, GATES> gates;
    PocketWatch watch;
    Viewlines viewlines;
    Scrapbook scrapbook;
    Echoes echoes;

    Abilities abilities() const
    {
        return Expedition::abilities(blueprints, album);
    }
    bool gateOpen(int gate) const // (all of them are in the sandbox)
    {
        return blueprints.sandbox() || gates[static_cast<size_t>(gate)].open();
    }
    // Everything that stirs the sea, as WaterWaves gets it.
    void splash(const WaterWaves::Drop &drop);
    void advance(float seconds);
    // What the player comes upon there; -1: nothing new.
    struct Found
    {
        int ticket = -1, secret = -1, scrap = -1, echo = -1, relic = -1;
        bool any() const
        {
            return ticket >= 0 || secret >= 0 || scrap >= 0 || echo >= 0 || relic >= 0;
        }
    };
    Found explore(const Moment &moment, const Weather &weather, float seconds);

    // As lines of text, a word and what goes with it on each; read() takes
    // one of them, and is false for what it does not know.
    std::string save() const;
    bool read(const std::string &line);
};
} // namespace Expedition
