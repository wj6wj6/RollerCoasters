/************************************************************************
     File:        JourneyPlay.h

     Comment:     Light the Archipelago as it is played (docs/adr/0045,
                  docs/expedition-design.md): the keys and the mouse, the
                  cameras, coming and going and what is kept (JourneyPlay.cpp);
                  and building: the rails as they would go, laying and taking
                  them away, and what they do to the islands
                  (JourneyBuild.cpp). The rules are JourneyGame's, what is
                  only watched ExpeditionCutscene's, and what is written over
                  the picture JourneyHud's: this puts them together.

                  One is in one Mode at a time: on the train (Ride), on foot
                  (Foot), flying the engineering drone (Drone), or only looking
                  round (Look). Drone and Look go back to where one's body is:
                  the train, or on foot (m_afoot).

                    Ride      W and S: the lever; X: hard brakes; A and D choose
                              at a fork; C rolls freely; Shift: a rush of steam;
                              H: the whistle; R turns the train round where it
                              stands. The mouse looks round. Left click lays
                              ahead, held it keeps building while the train
                              moves. The drone holds the train still.
                              E steps off (slow, or at an anchor); Space, under
                              way, jumps off with all the train's speed
                    Foot      W A S D walk, Shift runs; Space jumps, and in the
                              air opens the paraglider or puts it away
                              (PlayerController). E at any rails the train can
                              get to: aboard. Held at a lever, a wheel or the like
                              (HandWorks) it works that instead. R held calls the train to the
                              nearest anchor, or brings a swimmer back there. F
                              held shows an anchor, or the rails to it from the
                              last one; let go, it is laid. B throws a stone into
                              the water
                    Tab       the drone, and back: W A S D, Space and Shift up
                              and down, Ctrl faster, as far as the signal goes
                              (DroneBuilder). Left click on rails or an anchor
                              (their ends and forks) goes on from there, and the
                              next one lays rails to where it points, or into the
                              rails it points at. Right click takes away what is
                              chosen and pointed at; elsewhere it lets go of it.
                              Middle click chooses whatever it points at. (B
                              does the same as Tab on the train)
                    Wheel     how high the new rails end, while building
                    Ctrl+Z, Y undo and do again
                    V, G, M   the view, looking round, the map; Esc: back
                    Enter     puts the cards of the first steps away
                    T         held: the pocket watch, and the wheel turns its
                              hand (an expedition's)
                    Space     held during a scene, or Esc: skips it

                  For now nobody waits at the stations (kTravelers): a town
                  wakes as the train comes by, and with it the weather clears
                  and an instrument joins the music; all there is to build with
                  is there from the start.

                  Where it has come to is kept: data/saves/expedition_slot1.txt,
                  or data/expedition.txt for a journey from before there were
                  ages.

                  Drawn with Vulkan only: the islands come and go in pieces
                  while the camera moves. TrainWindow keeps one of these and
                  asks active() where the game differs.

*************************************************************************/
#pragma once

#include <array>
#include <future>
#include <memory>
#include <string>
#include <vector>

#include "Archipelago.h"
#include "DroneBuilder.h"
#include "EditOverlay.h"
#include "ExpeditionCutscene.h"
#include "JourneyGame.h"
#include "JourneyHud.h"
#include "JourneyMap.h"
#include "JourneySound.h"
#include "JourneyTestMode.h"
#include "PlayerController.h"
#include "SceneSettings.h"
#include "SunLight.h"
#include "TourAudio.h"
#include "TrainModel.h"
#include "Ui/Gui.h"

class TrainWindow;
class VulkanScene;
struct InputEvent;

class JourneyPlay
{
  public:
    explicit JourneyPlay(TrainWindow &window) : m_tw(window)
    {
    }
    JourneyPlay(const JourneyPlay &) = delete;
    JourneyPlay &operator=(const JourneyPlay &) = delete;

    bool active() const
    {
        return m_active;
    }
    bool begun() const // its islands are there
    {
        return m_begun;
    }
    // From the title (Vulkan only): on from where it was left; `again`: from
    // the start.
    void enter(bool again = false);
    // Everything as it was before.
    void leave();
    // --journey: played by itself, so far on already at the first picture.
    void preview(float seconds, bool ride = false);

    // Every turn of the window's loop: who has the mouse, what sounds.
    void sync(bool muted);
    // The time since the last frame, while the world is on the screen.
    void advance(float seconds);

    // True when used.
    bool key(const InputEvent &e);
    bool mouse(const InputEvent &e);
    // Esc: out of the map, back from the drone or from looking round, or no
    // anchor after all. False: none of them, so it is the menu's.
    bool back();
    // Esc goes down (again and again while it is held) or up, before anything
    // else hears of it. While a scene plays: held it skips it, and a tap is the
    // menu's. Down: true when it is dealt with. Up: true when it was a tap.
    bool escape(bool down);
    // The watch is in hand, or T would take it: it does not stop the time.
    bool hasWatch() const
    {
        return m_active && m_game.expedition();
    }
    bool onFoot() const
    {
        return m_mode == Mode::Foot;
    }
    bool swims() const
    {
        return onFoot() && m_player.mode() == PlayerController::Mode::Swim;
    }
    // The end of it once more.
    bool canReplay() const
    {
        return m_begun && m_game.expedition() && !m_cutscene.playing() && m_game.finaleSeen() &&
               !m_game.meeting();
    }
    void replayFinale();
    // The cards of the first steps (JourneyTutorial): never in a scene, nor when
    // it is played by itself or tried from the command line.
    bool teaches() const
    {
        return m_lesson.on();
    }
    void setTeaches(bool on);
    bool watches() const // a scene is playing
    {
        return m_active && m_cutscene.playing();
    }
    bool deeper() const // is one of them?
    {
        return m_begun &&
               (m_showsMap || m_planting || m_mode == Mode::Drone || m_mode == Mode::Look);
    }

    // The test mode (JourneyEvents.cpp): its panel is open; opened (or not) from
    // the start, with what to do then (--test-steps); closed, if it was open.
    bool testing() const
    {
        return m_active && m_tests.opened();
    }
    void setTests(bool opened, const std::string &steps);
    bool closeTests();
    void layOutTests(ui::Gui &gui);

    // Over the scene, and over that.
    void paint(EditOverlay::Painter &painter) const;
    void layOut(ui::Gui &gui) const;
    // Before the first frame: where its camera will be.
    Pnt3f eye() const
    {
        return m_eye;
    }
    SeaPlan::Wake wake() const;
    void light(LightingFrame &frame) const; // the small one on the train, or in hand
    // The player when they are seen, and in a scene the people on the platforms
    // (after the train's parts).
    void people(std::vector<TrainModel::Part> &parts) const;
    void echoes(std::vector<TrainModel::Part> &parts) const; // of the old days
    // The rails to draw: of a long line those round the train.
    const CTrack &shown() const
    {
        return m_shown;
    }
    // Another number whenever other rails are there to be drawn.
    int rails() const
    {
        return m_rails;
    }

  private:
    using Mode = JourneyMode;
    // Do the five travelers wait at their stations, each with a part of what
    // there is to build with? Not for now: true brings them back, and all that
    // is theirs in the picture with them.
    static constexpr bool kTravelers = false;
    VulkanScene *scene() const;
    void begin();
    void goOnWith(); // what was kept
    void behindTrain();
    // One frame: the game or the scene; what there is news of; and the picture
    void play(float seconds);
    void tellBody();
    void equip();
    void comeUpon(float seconds);
    void showTrain();
    void meetTrain();
    void showWorld();
    void oldDays(); // the crowd and the smoke of the opening
    void companion(std::vector<TrainModel::Part> &parts) const;
    void crowd(std::vector<TrainModel::Part> &parts) const;
    float hour() const;
    bool guides() const;
    void openWorld();                // without the travelers: everything there from the start
    unsigned int townsAwake() const; // a bit for each traveler's town (Expedition::Traveler)
    float awake() const;             // of the six chief stations, how many
    bool finaleDue() const;
    Expedition::Weather weather() const;
    JourneyHud::View view() const;
    void turn(int side);  // the fork
    void change(Mode to); // with the camera on its way there
    Mode home() const     // where one's body is
    {
        return m_afoot ? Mode::Foot : Mode::Ride;
    }
    void sendDrone();  // and back
    void lookRound();  // and back
    void sitBack();    // the driving camera as it begins
    void switchView(); // from behind the train, from its front; so on foot
    void demo(float seconds);
    void notice();        // what the game has news of
    bool lessons() const; // is this a time for them?
    void teach(float seconds);
    void keep();         // onto the disk, on a thread of its own
    bool drive(int key); // the train's own keys
    bool endsHere() const;
    void moveCamera(float seconds);
    void ownCamera(float seconds);
    void rideCamera(float seconds, const RailRoute::Place &middle);
    void walkCamera(float seconds);
    void lookBy(float dx, float dy); // the mouse, on foot and with the drone

    // On foot
    enum Held // keys
    {
        Ahead,
        Back,
        ToLeft,
        ToRight,
        Rise,
        Sink,
        Fast,
        kHeld
    };
    static int heldBy(int key); // -1: none of them
    void meetWorld();           // m_player's
    bool step(int key);         // the keys on foot
    void walk(float seconds);
    void fly(float seconds); // the drone
    void feelDeck(const Pnt3f &at);
    bool standBeside(const Pnt3f &rails, const Pnt3f &forward, Pnt3f &feet);
    void stepOff();
    void jumpOff();
    void afoot(); // the train is left standing
    void board();
    bool besideTrain() const;
    void call(); // the train; or back out of the water
    void throwStone();
    void ripple(float x, float z, float strength);

    // What is worked by hand (JourneyWorks.cpp)
    enum class Grip
    {
        None,
        Work,    // WorkPlaces::Work
        Bell,    // the rope in the clock tower
        Points,  // of a yard
        Coupling // of the last car, in that yard
    };
    struct Reach
    {
        Grip what = Grip::None;
        int which = -1;
    };
    void reachOut();
    bool grip();               // E
    void hands(float seconds); // ... as long as it is held
    std::string handsLine() const;
    Pnt3f gripAt() const; // what they are on
    void strike();        // the great bell, once
    void bellSwings(float seconds);
    void warmAir(); // m_thermals: more of it once the beacon burns
    void sayNext(int yard);
    float gripped() const; // 0 to 1; negative: not held
    void worksGoOn(float seconds);
    void puff(const Pnt3f &at, int many);
    void machines(std::vector<TrainModel::Part> &parts) const;
    void machineBoxes(std::vector<TrainModel::CarBox> &boxes) const;
    bool offSpan(float x, float z) const;

    // Trying things out (JourneyEvents.cpp)
    void doTests();
    void playSteps();
    void test(const JourneyTestMode::Item &item);
    void tryWork(const JourneyTestMode::Item &item);
    void tryFind(const JourneyTestMode::Item &item);
    void tryOut();
    void elsewhere();
    void stopScene();
    void toAge(bool past);
    void goTo(const Pnt3f &at, const Pnt3f &way);
    void standAt(const Pnt3f &feet, float looks);
    void toTunnel(int where);
    void toEcho();

    // Building (JourneyBuild.cpp)
    void build(); // left click
    void extendFromCab(bool pressed);
    void lay();          // m_plan
    bool chooses() const // is one building? Only then are there marks and new rails to be seen
    {
        return m_mode == Mode::Drone || m_planting;
    }
    void plant();                        // F let go
    void takeAway();                     // right click
    void judge();                        // m_plan, by the blueprints and the drone's signal
    void pick();                         // middle click
    void again(bool back);               // undo, or do again
    void raise(int steps);               // the wheel
    void railsChanged();                 // the land and the picture go with them
    void standRails();                   // the land makes way, and trestles
    void standOn(size_t which);          // the trestles of one of m_stood
    void clearLand();                    // all of it back
    void showRails(bool other);          // m_shown; `other`: all of it at once
    void showTrestles(bool all = false); // those nearby
    void aim();
    float sight(Pnt3f &at) const; // how far the crosshair sees, and what
    RailNetwork::Spot pointedAt(float seen) const;
    Pnt3f railsAt(const Pnt3f &seen) const;
    void paintGhost(EditOverlay::Painter &painter) const;
    void paintNet(EditOverlay::Painter &painter) const;
    void paintFork(EditOverlay::Painter &painter) const;
    void paintEdge(EditOverlay::Painter &painter, const RailNetwork::Edge &edge, float wide,
                   ui::Color colour) const;
    float dotAt(const Pnt3f &p, float units) const;
    bool nowhereYet() const;

    TrainWindow &m_tw;
    bool m_active = false, m_begun = false, m_away = false;
    JourneyGame m_game;
    ExpeditionCutscene m_cutscene;
    JourneyHud m_hud;
    bool m_onExpedition = false; // as the rails were shown last
    std::string m_file, m_saved; // where it is kept; and what was read from there
    SceneSettings m_before;
    CTrack m_trackBefore;
    // The rails as they stand on the land.
    struct Stood
    {
        std::shared_ptr<const RailNetwork::Rails> rails;
        std::vector<int> cleared; // (Archipelago::carve())
        BlockMesh::PackedChunk trestles;
        int slot = -1; // of the scene's extra pieces, while they are drawn
    };
    std::vector<Stood> m_stood;
    int m_rails = 0;
    CTrack m_shown;
    int m_railsLaid = -1;    // the route that m_Track is
    std::vector<int> m_near; // the rails in it

    Mode m_mode = Mode::Ride;
    bool m_afoot = false; // not on the train
    // On foot, and the drone
    PlayerController m_player;
    std::vector<Pnt3f> m_deck; // the player's own rails near the feet: they carry
    DroneBuilder m_drone;
    std::vector<DroneBuilder::Stroke> m_edge; // of its signal, on the ground
    Pnt3f m_edgeAt, m_edgeBody;               // ... as it was from there
    int m_edgeOf = -1;                        // ... and of that net
    float m_edgeWide = 0.0f;
    RailLedger m_ledger;
    TrainCall m_call;
    std::vector<PlayerController::Thermal> m_thermals;
    bool m_fireWarms = false; // the beacon's is among them
    bool m_held[kHeld] = {};
    float m_gaze = 0.0f, m_gazeUp = 0.0f;               // where one looks (as m_heading)
    float m_faces = 0.0f;                               // where the body does, seen from outside
    float m_tips = 0.0f;                                // ... and how far up, under water
    bool m_behind = false;                              // seen from behind
    float m_behindBy = 0.0f;                            // ... how far
    float m_onFootFor = 0.0f;                           // seconds, altogether
    float m_strokes = 0.0f;                             // seconds, swimming on
    float m_calling = -1.0f;                            // seconds R has been held; negative: is not
    bool m_byRails = false;                             // E would board
    bool m_planting = false;                            // F is held
    int m_planted = -1;                                 // the anchor set last on foot
    Reach m_reach;                                      // what is before the hands
    bool m_grips = false;                               // ... and E is held on it
    float m_gripFor = 0.0f;                             // seconds
    int m_clicks = -1;                                  // heard of it
    std::array<float, WorkPlaces::YARDS> m_throws = {}; // the points' levers, 0 to 1
    std::array<int, WorkPlaces::OBSTACLES> m_answered = {}; // heard of each, eighths
    int m_stoppedBy = -1;                                   // the one it said so of last
    std::vector<JourneyHud::Puff> m_puffs;
    float m_jolt = 0.0f; // of a coupling, 1 to 0
    // the great bell: how far its rope is down, how it swings, and by how much
    float m_pull = 0.0f, m_swing = 0.0f, m_swings = 0.0f;
    bool m_sawRope = false;
    int m_glance = -1; // where the eyes go when the train is stopped by that
    float m_glanceFor = 0.0f, m_glances = 0.0f; // so long still; and how much, 0 to 1
    float m_backs = 0.0f;     // how much the eyes look down behind a train that backs
    bool m_stepHolds = false; // --test-steps: E is down
    bool m_dome = false;      // from the observation car, while m_inside
    bool m_inside = false;    // seen from the train's front
    float m_seat = 0.0f;      // ... 1: all of it
    bool m_laying = false;    // left mouse button, only while riding
    float m_nextRail = 0.0f;
    int m_byHand = 0;                 // pieces laid with a click
    RailNetwork::Spot m_from, m_over; // chosen; and pointed at
    float m_raise = 0.0f;             // the new rails' end over the ground
    RailNetwork::Plan m_plan;
    Pnt3f m_target;                // where it points
    bool m_points = false;         // ... at something
    const char *m_unfit = nullptr; // why no anchor can stand there by itself (null: it can)
    int m_aimed = -1;              // the net's version then
    std::vector<Pnt3f> m_spark;    // the way a light runs along
    float m_sparked = 0.0f;        // ... how far

    // the cameras: where the picture is taken from now
    Pnt3f m_eye, m_forward = Pnt3f(0.0f, 0.0f, 1.0f);
    float m_fov = 70.0f;
    float m_heading = 0.0f; // the train's, eased (radians, 0 towards +x)
    float m_turn = 0.0f, m_pitch = 0.0f;
    float m_back = 30.0f; // how far behind the train
    float m_lift = 0.0f;  // the driving camera over the rails behind
    Pnt3f m_fromEye, m_fromForward;
    float m_change = 1.0f; // from one camera to the other, 1: there

    JourneyTutorial m_lesson;
    float m_bars = 0.0f; // a scene's dark edges, 0 to 1
    // Those on the platforms of Glimmer Central in the opening: they walk from
    // one place to the other and back, or stand (both the same) and wave.
    struct Commuter
    {
        Pnt3f from, to;
        float phase = 0.0f, pace = 0.0f; // seconds; units a second
        int who = 0;
        unsigned char tint[3] = {255, 255, 255};
        bool waves = false;
    };
    std::vector<Commuter> m_crowd;
    std::vector<Pnt3f> m_chimneys;

    float m_time = 0.0f;
    bool m_showsMap = false;
    bool m_watch = false;    // the pocket watch is in hand
    bool m_escaping = false; // Esc is down, and not the menu's
    float m_keptAt = 0.0f;
    std::future<void> m_keeping;
    int m_down = 0;        // the key held
    float m_driven = 0.0f; // seconds under way, since it was entered
    bool m_wasPouring = false;
    int m_wasLit = 0;
    float m_awake = -1.0f;      // awake(), as the weather has it by now; negative: at once
    unsigned int m_music = ~0u; // whose instruments play; ~0: not said yet

    TourAudio::Player m_sound{JourneySound::render};

    JourneyTestMode m_tests;
    std::vector<const JourneyTestMode::Item *> m_asked; // done with the next frame
    std::string m_steps;                                // --test-steps, not done yet
    std::string m_ruins;                                // the journey, while the old days are shown
    bool m_tested = false;                              // ... it is not saved any more
    int m_sky = -1;  // the weather asked for (JourneyTestMode::Sky)
    int m_echo = -1; // the one last gone to
    int m_dragX = 0, m_dragY = 0;

    // --journey
    float m_preview = -1.0f;
    bool m_playsItself = false;
    bool m_previewRide = false;
    bool m_autoRide = false;
    bool m_autoView = false;
    float m_openFor = 0.0f;
    JourneyMap::Rider m_rider;
    int m_station = -1; // the one it is at
};
