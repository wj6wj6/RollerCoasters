/************************************************************************
     File:        JourneyGame.h

     Comment:     Light the Archipelago without a window: the train on the
                  player's own rails (RailNetwork, RailRoute), what it carries
                  and what that wakes. The train has a lever (back, stop, slow,
                  cruise, full), can roll freely as a coaster does, and burns
                  steam it saved for a rush; the slopes make it fast or slow. How fast it goes is how bright the
                  small light on it burns, and how wide a way of the grey map
                  it wakes for good (JourneyWake). Near one of the great lamps
                  the light goes over into it, and it keeps what it got; places
                  with a name are found by whoever comes near, on the train
                  or on foot, under the paraglider or in the water (Body).
                  Nothing here can be lost, and nothing has to be done in any
                  order.

                  Someone has to be on the train for it to go (manned()): left
                  alone it brakes and stands, whatever is laid ahead of it,
                  until it is boarded or called (rollIn()).

                  Its expedition (docs/expedition-design.md, setExpedition())
                  is played on what the years left of the old railway: five
                  travelers wait at their stations, each brings a blueprint
                  (ExpeditionPuzzles), what may be laid depends on those
                  (allowed()), and a town wakes when the train comes
                  (EraLayer). Without it none of that is there, and the train
                  is as long as it was in the old days.

                  JourneyPlay (src/App) has its keys, cameras and picture.

*************************************************************************/
#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "EraLayer.h"
#include "ExpeditionPuzzles.h"
#include "HandWorks.h"
#include "JourneyWake.h"
#include "RailNetwork.h"
#include "RailRoute.h"
#include "SeaPlan.h"

class JourneyGame
{
  public:
    // The lever's notches, on the level, units a second (somebody on foot walks
    // 14 and runs 24): with the furnace as it is at first, and with all there
    // is (power()).
    struct Pace
    {
        float first, most;
    };
    static constexpr Pace kSlow = {10.0f, 14.0f};
    static constexpr Pace kLeisure = {26.0f, 32.0f};
    static constexpr Pace kCruise = {56.0f, 70.0f};
    static constexpr Pace kFull = {100.0f, 125.0f};
    static constexpr float kRush = 25.0f;  // over the last, burning steam
    static constexpr float kBack = 14.0f;  // reversing
    static constexpr float kCreep = 10.0f; // the slowest up a slope, under steam
    static constexpr float kGravity = 40.0f;
    static constexpr float kTrain = 80.0f; // the longest train (train()), and a little
    static constexpr int kMostCars = 1 + Expedition::TRAVELERS;
    static constexpr float kPour = 210.0f; // how near the tower light goes over

    // On the rails that `lay` puts into the net, which are there from the first
    // (RailNetwork::addOld): the train's front on one of those edges.
    struct Begin
    {
        int edge = -1;
        bool on = true;     // from its a to its b
        float front = 0.0f; // from its a
    };
    // `later`: old rails the first saves had not; laid where they are missing,
    // now and in what is loaded.
    void start(const RailNetwork::Land &land, const std::function<Begin(RailNetwork &)> &lay,
               std::function<void(RailNetwork &)> later = {});
    // The great lamps, each on its island (as
    // setIsles() numbers them); and the places to find. After start().
    struct Beacon
    {
        Pnt3f lamp;
        std::string name;
        int isle = 0;
        float full = 0.0f;  // 0 to 1
        float since = 0.0f; // seconds it has burnt
        bool lit() const
        {
            return full >= 1.0f;
        }
    };
    void setBeacons(std::vector<Beacon> beacons);
    const std::vector<Beacon> &beacons() const
    {
        return m_beacons;
    }
    int beaconsLit() const;
    bool allLit() const
    {
        return beaconsLit() == static_cast<int>(m_beacons.size());
    }
    struct Find
    {
        Pnt3f at;   // on the ground
        Pnt3f mark; // over it
        std::string name;
        int isle = 0;
        float since = -1.0f; // seconds since it was found; negative: not yet
    };
    void setFinds(std::vector<Find> finds);
    const std::vector<Find> &finds() const
    {
        return m_finds;
    }
    int found() const;
    // The one found since this was last asked; -1: none.
    int newFind();
    // The island come to for the first time since then; 0: none.
    int newIsle();
    bool visited(int isle) const
    {
        return isle >= 0 && isle < 32 && (m_visited >> isle & 1u) != 0;
    }
    // Which island lies where (0: the sea): the map to wake.
    void setIsles(const std::function<int(float x, float z)> &isle);
    const JourneyWake &map() const
    {
        return m_map;
    }

    void advance(float seconds);

    // Where the player is. Off the train they carry a small lantern: what they
    // come near is found and wakes as it does round the train, and the train
    // stands. Kept with the journey.
    struct Body
    {
        enum State : unsigned char
        {
            Riding,
            Walking,
            Swimming,
            Gliding
        };
        State state = Riding;
        Pnt3f feet = Pnt3f(0.0f, 0.0f, 0.0f); // (riding: no matter)
        float heading = 0.0f, pitch = 0.0f;   // where they look, radians
    };
    void setBody(const Body &body);
    const Body &body() const
    {
        return m_body;
    }
    bool manned() const
    {
        return m_body.state == Body::Riding;
    }
    // Where that is: the feet, or the train's front.
    Pnt3f whereabouts() const
    {
        return manned() ? front().at : m_body.feet;
    }
    // The same for what lies about (explore()).
    Expedition::Moment moment(float whaleAway = 1.0e6f) const;

    // The journey so far as text, and from there on again, in place of this
    // one: after everything above has been set. False when it is none of this
    // map's, and then nothing has changed. When the old rails were others:
    // all but its rails and the train (startsOver()).
    std::string save() const;
    bool load(const std::string &text);
    // Is it an expedition that was saved? (Which rails to begin on for it:
    // JourneyMap::networkOf().)
    static bool isExpedition(const std::string &text);
    bool startsOver() const
    {
        return m_startsOver;
    }

    // The expedition. A stop is a station where a traveler waits, or
    // (`traveler` -1) only a town that wakes when the train comes by.
    struct Station
    {
        int traveler = -1; // Expedition::Traveler
        int region = 0;    // Realm::Region
        int anchor = -1;
        Pnt3f at, rails; // where they wait, and the rails beside them
    };
    // The anchors on both sides of an old crossing (RealmRails::Crossing).
    struct Crossing
    {
        int from = -1, to = -1;
    };
    // After start(): everything asleep, and nobody aboard yet. (An era() that
    // has just come out of the past keeps the dark of its tunnel.)
    void setExpedition(std::vector<Station> stops, std::vector<Crossing> crossings);
    bool expedition() const
    {
        return m_expedition;
    }
    const std::vector<Station> &stations() const
    {
        return m_stations;
    }
    // Can one ride there from the first station?
    bool joined(int stop) const;
    // Once each, since last asked; -1: none. A stop the rails have reached
    // (for the light that runs there), a crossing that is whole again, a
    // traveler who has sat down (Expedition::Traveler).
    int newJoined();
    int newCrossing();
    int newTraveler();
    // Whether anybody waits at the stations. Without them the train stops for
    // nobody: each town wakes and gives its blueprint (newTraveler()) as the
    // train comes by, as those with nobody do.
    void setTravelersEnabled(bool enabled);
    bool travelersEnabled() const
    {
        return m_travelers;
    }
    // The stop whose traveler is getting on, and for how many seconds: they
    // sit after kSits, and it goes on after kMet. -1: none.
    static constexpr float kCartComes = 1.5f, kHops = 2.3f, kSits = 3.2f, kMet = 12.0f;
    bool meeting() const
    {
        return m_reuniting >= 0;
    }
    // Enough of it: they sit at once, and it goes on.
    void endReunion();
    float sinceTraveler() const // seconds since the last of them sat down
    {
        return m_sinceTraveler;
    }
    int reuniting() const
    {
        return m_reuniting;
    }
    float reunitingFor() const
    {
        return m_reunitingFor;
    }
    // What is worked by hand (HandWorks), on these rails: the anchors at both
    // ends of the span that turns, and of each yard its siding. `find` works
    // them out, now and whenever the net is another; without it there are none.
    void setWorks(std::function<RailRoute::Points(const RailNetwork &)> find);
    const HandWorks &works() const
    {
        return m_works;
    }
    // The hands on it for so long. False: nothing moves any more.
    HandWorks::Turn work(int which, float seconds);
    // For who tries things out. False: the train is in the way.
    bool setWork(int which, bool done);
    const RailRoute::Points &points() const
    {
        return m_points;
    }
    void seeWork(int which)
    {
        m_works.see(which);
    }
    int newlyOpen()
    {
        return m_works.newlyOpen();
    }
    void openAll(bool on);
    // The span that turns lies on both banks: its rails are part of the line.
    bool spanLies() const
    {
        return m_works.open(WorkPlaces::SWING_BRIDGE);
    }
    int spanEdge() const; // of the net, while it does not; -1: it does
    // The one that keeps the train here, standing before it; -1: none.
    int stoppedBy() const;
    // Which places on the rails (an edge, so far from its a) the train can get to
    // without going through what is shut, nor into a yard's siding. Empty: where
    // nothing is shut, any.
    std::function<bool(int edge, float distance)> trainReach() const;
    // The points of a yard. False: the train stands on them.
    bool throwPoints(int yard);
    // Where the last car of the train could stay behind: the yard whose siding
    // the whole of it stands on; -1: nowhere.
    int leavesIn() const;
    bool uncouple();
    // A special car at once with the train, or at home again.
    void setSpecial(int kind, bool with);
    // What each vehicle is (TrainModel::Kind), the engine first.
    std::vector<int> kinds() const;
    // Seconds since a car was taken on, and which (HandWorks::CarKind); and
    // since the train ran against one that is held.
    float sinceCoupled() const
    {
        return m_sinceCoupled;
    }
    int newlyCoupled();
    bool newBump();
    // How many vehicles: with travelers (setTravelersEnabled()) the engine and a
    // car for each of them aboard; without, as many as setCars() has said, the
    // engine alone until then, and those of the yards the player has backed on to
    // (HandWorks): the train never grows by itself. On the whole old railway of
    // the first journeys it is all six.
    int cars() const;
    // How long that is, from its front to the end of its last car.
    float train() const;
    // The end of it: all five aboard, and the train comes to the observatory.
    // True from then on, until it has been seen (setFinaleSeen()).
    bool finaleDue() const;
    bool finaleSeen() const
    {
        return m_finaleSeen;
    }
    // How many of the first steps (JourneyTutorial) the player has done, kept
    // with the journey; -1: a journey from before there were any.
    int taught() const
    {
        return m_taught;
    }
    void setTaught(int steps)
    {
        m_taught = steps;
    }
    void setFinaleSeen()
    {
        m_finaleSeen = true;
    }

    const Expedition::Progress &progress() const
    {
        return m_progress;
    }
    Expedition::Progress &progress()
    {
        return m_progress;
    }
    // ... with what its cars add.
    Expedition::Abilities abilities() const;
    static constexpr float kFurthestSignal = 615.0f; // of the drone: the works car, the lens
    const EraLayer &era() const
    {
        return m_era;
    }
    EraLayer &era()
    {
        return m_era;
    }
    // Of the six chief stations (each traveler's, and the observatory), how
    // many are awake: a while after it happens. The weather follows it.
    float awake() const
    {
        return m_awake;
    }
    Expedition::Weather weather() const
    {
        return Expedition::weatherWith(m_awake);
    }
    // The player is there: what they come upon.
    Expedition::Progress::Found explore(const Expedition::Moment &moment, float seconds)
    {
        return m_progress.explore(moment, weather(), seconds);
    }
    // A plan as it may be laid with the blueprints there are: with anchors no
    // further apart than one piece of rails reaches, or why it cannot be.
    // (The same plan when it is no expedition. lay() goes by it by itself.)
    RailNetwork::Plan allowed(RailNetwork::Plan plan) const;
    // Of Abilities::anchors, those that stand. Taken away they are all there
    // again.
    int anchorsUsed() const;
    // It was too steep for the furnace, and the train rolls back to the last
    // anchor; and once after it did (a run-up is wanted, or a way round).
    bool slipping() const
    {
        return m_slipping;
    }
    bool newSlip();
    // Other old rails in place of these, and none of the player's: under a
    // train that goes on as if nothing had happened, for the tunnel of the
    // opening ride. Who waited beside the others (setExpedition()) is gone with
    // them. False, and nothing has changed, when the train would
    // have none under it.
    bool exchange(const std::function<Begin(RailNetwork &)> &lay,
                  std::function<void(RailNetwork &)> later = {});

    // For who tries things out (JourneyPlay's test mode); on an expedition.
    // `awake`: every town at once, or all asleep as on the first day and the end
    // not seen.
    void setTowns(bool awake);
    void setCars(int cars); // 1 to 6; kept with the journey
    void fillSteam()
    {
        m_steam = 1.0f;
    }
    // One of the old crossings whole again by its own old rails (`points`, of
    // which the first and the last only say which way they go there), or broken
    // again; nothing can be undone past it. False, and nothing has changed: no
    // such crossing on these rails, or the train is on it.
    bool mend(int crossing, const std::vector<Pnt3f> &points);
    bool breakUp(int crossing);
    bool mended(int crossing) const
    {
        return crossing >= 0 && crossing < 32 && (m_mended >> crossing & 1u) != 0;
    }

    bool begun() const // it has started once
    {
        return m_begun;
    }
    // The lever, a notch at a time: W and S. Slow is to come up to a platform
    // or to look about, Full takes steam.
    enum Lever
    {
        Back = -1,
        Stop,
        Slow,
        Leisure,
        Cruise,
        Full
    };
    int lever() const
    {
        return m_drive > 0 ? m_notch : m_drive;
    }
    // (All of them do nothing while nobody is on the train.)
    void faster(); // from a stop to the first; from reverse to a stop
    // Player's Auto Ride, asked for every frame: it never lays track, reverses
    // or picks a new fork. False where it cannot go on: the rails end, or
    // something shut by hand or a parked car is in the way.
    bool autoRide();
    void slower(); // stopping: harder; standing: back
    void go();     // on, at the cruise if it stood
    void brake();  // as hard as it can, to a stop
    // With nobody on it: slowly on to whoever called it, until brake().
    void rollIn();
    // A scene has the train (ExpeditionCutscene): on by exactly so many units,
    // over the forks as they are set. No lever, nothing is found or lit, and
    // the ages go on.
    void lead(float units, float seconds);
    void stand(); // at once, wherever it is
    // Off the lever, rolling as the slopes have it, down and back again; and
    // on it again. From a stand it lets go of the brakes.
    void coast();
    bool coasts() const
    {
        return m_coasts;
    }
    // A rush of steam, or an end to it. False: too little is left.
    bool rush();
    bool rushes() const
    {
        return m_rushes;
    }
    float steam() const // 0 to 1: the full lever and a rush use it up
    {
        return m_steam;
    }
    // How hard the wheels grind, in a bend taken too fast or braking: 0 to 1.
    float grinds() const
    {
        return m_grinds;
    }
    // Heard all around: what sleeps nearby stirs, and the great lamps show
    // where they are for a while. False: it has only just been.
    static constexpr float kEcho = 8.0f;
    bool whistle();
    float sinceWhistle() const // seconds
    {
        return m_whistled;
    }

    const RailNetwork::Land &land() const
    {
        return m_land;
    }
    const RailNetwork &net() const
    {
        return m_net;
    }
    const RailRoute &route() const
    {
        return m_route;
    }
    // A or D (-1, 1) at the next fork: one further to that side. Until it is
    // told it takes the straightest way, after that the one it was told last.
    // False when there is no fork in sight.
    bool turn(int side);
    // How far ahead the fork is while it is in sight, some seconds before it,
    // standing or rolling back before it too; negative: not now.
    float fork() const;
    // The other way round, where it stands; one that moves stops first, turns
    // and drives on. False while someone gets on.
    bool turnRound();

    // The train stands somewhere else at once: on that edge, its front `along`
    // from the edge's first anchor, going on from there (`on`) or towards it.
    // Nothing else changes. False: no such edge, or someone gets on.
    bool place(int edge, float along, bool on);

    // Building: each can be undone and done again. No rails set a train off:
    // where they ended the lever has fallen back to Stop, and lay() leaves one
    // that stands, or that nobody is on, with the lever at Stop and no speed
    // until its driver moves it. lay() gives the anchor at the far end; the
    // others say why not, or null: done.
    int lay(const RailNetwork::Plan &plan);
    // A driver can extend the very end of the current route without getting out.
    RailNetwork::Plan cabPlan(float heading, bool straight) const;
    int layFromCab(const RailNetwork::Plan &plan);
    int flag(const Pnt3f &at);
    const char *removeEdge(int edge);
    const char *removeAnchor(int anchor);
    const char *undo();
    const char *redo();
    // How many stretches of rails the player has laid, and how long they are.
    int pieces() const;
    float laidLength() const;
    // The anchor the train's rails end at; -1: they do not, as far as one
    // sees, or there is a fork first.
    int railsEnd() const;

    float distance() const // of the train's front, along its route
    {
        return m_route.front();
    }
    RailRoute::Place front() const
    {
        return m_route.place(m_route.front());
    }
    float speed() const // backwards: negative
    {
        return m_speed;
    }
    bool going() const
    {
        return m_drive != 0;
    }
    bool standing() const
    {
        return m_drive == 0 && m_speed == 0.0f && !m_slipping;
    }
    float light() const // of the train, 0 to 1
    {
        return m_light;
    }
    // The great lamp in question: the one its light goes over to or has just
    // lit, else the nearest that is dark.
    const Beacon &beacon() const
    {
        return m_beacons[m_at];
    }
    float landmark() const // how full its lamp is, 0 to 1
    {
        return beacon().full;
    }
    bool pouring() const // light is going over this moment
    {
        return m_pouring;
    }
    bool lit() const
    {
        return beacon().lit();
    }
    float sinceLit() const // seconds; 0 before
    {
        return beacon().since;
    }
    float seconds() const // from the first W to the last lamp lit
    {
        return m_seconds;
    }
    const Pnt3f &lamp() const
    {
        return beacon().lamp;
    }
    // How good the furnace is, 0 to 1: better with each great lamp that burns;
    // on the expedition with the blueprints.
    float power() const;
    // How fast it goes with the lever there, on the level, units a second.
    float speedOf(int lever) const;
    float cruise() const
    {
        return speedOf(Cruise);
    }
    // The small lamps on the way: each wakes when the train's own light
    // reaches it, and a bright one reaches much further than a dim one.
    struct SeaLamp
    {
        Pnt3f at;
        float since = -1.0f;  // seconds it has burnt; negative: dark
        unsigned int gap = 0; // Archipelago::SeaLamp::gap
    };
    void setSeaLamps(std::vector<SeaLamp> lamps); // after start()
    const std::vector<SeaLamp> &seaLamps() const
    {
        return m_seaLamps;
    }
    // One on an old bridge that is broken has gone with it.
    bool stands(const SeaLamp &lamp) const
    {
        return lamp.gap == 0 || m_era.intactOldBridges();
    }
    int seaLampsStanding() const;
    int seaLampsLit() const; // of those
    // How far the train's light reaches over the sea.
    float reach() const
    {
        return 45.0f + 85.0f * m_light;
    }
    // From the train to the tower, over the sea.
    float away() const;
    // The one thing to do next, for the line of help on the screen.
    enum class Step
    {
        Start,   // the train stands in its first station: W
        Go,      // it stands, and the rails go on: W
        Fork,    // A or D
        Meet,    // someone gets on: nothing asked
        Lay,     // the rails end
        Turn,    // ... at an old buffer stop: round, or lay on
        Drive,   // on its way
        Faster,  // it gives too little: downhill
        Resting, // lit: nothing asked
    };
    Step step() const;

    // What is awake (the picture's grey, SeaPlan::Wake), and the hour (the
    // expedition's is the pocket watch's).
    SeaPlan::Wake wake() const;
    float hour() const;

  private:
    void move(float dt);
    void reunite(float dt);
    void goOn();
    void slip(float dt);
    float holds() const; // the steepest it does not roll back on
    float waitsAt(float from) const;
    void minds(float &last, float &rear, float &brakes) const; // what is shut, or stands there
    void meetCar(bool backs);
    void tellRoute();
    void pastWorks(const std::string &saved);
    bool waits(const Station &stop) const;
    void takeAboard(const Station &stop);
    void sitDown();
    void revive(int region);
    void survey(bool tell);
    void stir(float seconds);
    float stationsAwake() const;
    float slope() const;
    float bend() const;
    int addRails(const RailNetwork::Plan &wanted);
    void changed(); // the rails
    void remember();
    const char *goBack(std::vector<RailNetwork::State> &from, std::vector<RailNetwork::State> &to);
    void wakeSeaLamps(float seconds);
    void askWhich(); // m_at
    void find(float seconds);
    void wakeMap();
    float dawn() const;

    RailNetwork m_net;
    RailRoute m_route;
    std::vector<RailNetwork::State> m_undo, m_redo;
    std::vector<Beacon> m_beacons{Beacon()};
    size_t m_at = 0;
    std::vector<Find> m_finds;
    int m_newFind = -1, m_newIsle = 0;
    float m_sinceTraveler = 1.0e3f;
    Body m_body;
    bool m_called = false; // it rolls in by itself
    unsigned int m_visited = 0;
    JourneyWake m_map;
    std::vector<SeaLamp> m_seaLamps;
    float m_speed = 0.0f;
    int m_drive = 0;                                         // 1 on, -1 back, 0 brakes
    int m_notch = Cruise;                                    // on: how fast
    bool m_turning = false;                                  // round, once it stands
    bool m_coasts = false, m_rushes = false, m_hard = false; // (hard: the brakes)
    float m_steam = 1.0f, m_grinds = 0.0f, m_whistled = 1.0e3f;
    float m_rests = 0.0f; // seconds it has hardly rolled
    bool m_startsOver = false;
    std::function<void(RailNetwork &)> m_later;
    bool m_goOn = false; // (once the one who gets on sits)
    float m_light = 0.0f, m_seconds = 0.0f;
    bool m_pouring = false, m_begun = false;

    RailNetwork::Land m_land;
    bool m_expedition = false, m_travelers = true;
    std::vector<Station> m_stations;
    std::vector<Crossing> m_crossings;
    unsigned int m_mended = 0;                              // a bit for each
    std::array<int, RealmRails::CROSSINGS> m_mendedRails{}; // Rails::source of those
    unsigned int m_joined = 0;                              // a bit for each stop
    Expedition::Progress m_progress;
    EraLayer m_era;
    int m_cars = 1; // without travelers
    HandWorks m_works;
    std::function<RailRoute::Points(const RailNetwork &)> m_findWorks;
    RailRoute::Points m_points; // as m_findWorks had them
    float m_sinceCoupled = 1.0e3f;
    int m_newlyCoupled = -1;
    bool m_newBump = false, m_touches = false;
    int m_taught = -1;
    float m_awake = 0.0f;
    bool m_finaleSeen = false;
    int m_reuniting = -1;
    float m_reunitingFor = 0.0f;
    int m_newJoined = -1, m_newCrossing = -1, m_newTraveler = -1;
    bool m_slipping = false, m_newSlip = false;
    int m_slipsTo = -1; // the anchor
    bool m_dry = true;  // the train's front, over the sea
};
