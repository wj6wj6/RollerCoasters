/************************************************************************
     File:        JourneyPlay.h

     Comment:     Light the Archipelago as it is played (docs/adr/0045): the
                  keys and the mouse, the two cameras, the help and the
                  captions (JourneyPlay.cpp); and building: the rails as they
                  would go, laying and taking them away, and what they do to
                  the islands (JourneyBuild.cpp). The rules are JourneyGame's.

                  One is in one Mode at a time: on the train (Ride), on foot
                  (Foot), flying the engineering drone (Drone), or only looking
                  round (Look). Drone and Look go back to where one's body is:
                  the train, or on foot (m_afoot).

                    Ride      W and S: the lever; X: hard brakes; A and D choose
                              at a fork; C rolls freely; Shift: a rush of steam;
                              H: the whistle; R turns the train round where it
                              stands. The mouse looks round. Left click lays
                              rails from where its own end to where the
                              crosshair points, right click takes the last back;
                              F lets them follow the look by themselves
                              E steps off (slow, or at an anchor); Space, under
                              way, jumps off with all the train's speed
                    Foot      W A S D walk, Shift runs; Space jumps, and in the
                              air opens the paraglider or puts it away
                              (PlayerController). E at any rails the train can
                              get to: aboard. R held calls the train to the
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
                    Wheel     how high the new rails end
                    Ctrl+Z, Y undo and do again
                    V, G, M   the view, looking round, the map; Esc: back

                  Where it has come to is kept (data/expedition.txt).

                  Drawn with Vulkan only: the islands come and go in pieces
                  while the camera moves. TrainWindow keeps one of these and
                  asks active() where the game differs.

*************************************************************************/
#pragma once

#include <future>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Archipelago.h"
#include "DroneBuilder.h"
#include "EditOverlay.h"
#include "JourneyGame.h"
#include "JourneyMap.h"
#include "JourneySound.h"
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
    void preview(float seconds);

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
    bool deeper() const // is one of them?
    {
        return m_begun &&
               (m_showsMap || m_planting || m_mode == Mode::Drone || m_mode == Mode::Look);
    }

    // Over the scene, and over that.
    void paint(EditOverlay::Painter &painter) const;
    void layOut(ui::Gui &gui) const;
    // Before the first frame: where its camera will be.
    Pnt3f eye() const
    {
        return m_eye;
    }
    SeaPlan::Wake wake() const
    {
        return m_game.wake();
    }
    void light(LightingFrame &frame) const; // the small one on the train, or in hand
    // The one who gets on, while not in the train, and the player when they are
    // seen (after its parts).
    void people(std::vector<TrainModel::Part> &parts) const;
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
    enum class Mode
    {
        Ride,
        Foot,
        Drone,
        Look
    };
    VulkanScene *scene() const;
    void begin();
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
    void say(const char *text, float seconds = 3.0f);
    void caption(int which);
    void demo(float seconds);
    void notice(); // what the game has news of
    void announce(const std::string &title, const std::string &under);
    void look(); // m_shape: the map's land
    void keep(); // onto the disk, on a thread of its own
    // Out there, with the camera's own way of looking.
    void paintBeacon(EditOverlay::Painter &painter, const JourneyGame::Beacon &beacon) const;
    void layOutMarks(ui::Gui &gui) const;
    void layOutMap(ui::Gui &gui) const;
    void layOutParts(ui::Gui &gui) const;
    void layOutLever(ui::Gui &gui) const;
    bool drive(int key); // the train's own keys
    void paintSteam(EditOverlay::Painter &painter) const;
    float shines() const;
    bool measures() const; // are distances shown: for tests
    void moveCamera(float seconds);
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
    void call(); // the train; or back out of the water
    void throwStone();
    void ripple(float x, float z, float strength);
    void paintGlider(EditOverlay::Painter &painter) const;
    void paintThermals(EditOverlay::Painter &painter) const;
    void paintSignal(EditOverlay::Painter &painter) const;
    void layOutFoot(ui::Gui &gui) const;
    void layOutDrone(ui::Gui &gui) const;
    std::string keysLine() const;
    Pnt3f lampOnTrain() const;
    std::string help() const;
    void layOutBanner(ui::Gui &gui) const;
    void paintHalt(EditOverlay::Painter &painter) const;

    // Building (JourneyBuild.cpp)
    void build();       // left click
    void lay();         // m_plan
    bool builds() const // from m_from, not from the train's end
    {
        return m_mode == Mode::Drone || m_mode == Mode::Foot;
    }
    bool chooses() const // are anchors and rails marked, to be clicked?
    {
        return m_mode == Mode::Drone || m_planting;
    }
    void plant();                        // F let go
    void takeAway();                     // right click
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
    float sizeAt(const Pnt3f &p, float units) const; // in pixels
    float dotAt(const Pnt3f &p, float units) const;
    bool nowhereYet() const;
    bool tooFar() const;
    bool quiet() const;

    TrainWindow &m_tw;
    bool m_active = false, m_begun = false, m_away = false;
    JourneyGame m_game;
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
    bool m_held[kHeld] = {};
    float m_gaze = 0.0f, m_gazeUp = 0.0f; // where one looks (as m_heading)
    float m_faces = 0.0f;                 // where the body does, seen from outside
    float m_paces = 0.0f;                 // how far it has walked
    bool m_behind = false;                // seen from behind
    float m_behindBy = 0.0f;              // ... how far
    float m_onFootFor = 0.0f;             // seconds, altogether
    float m_calling = -1.0f;              // seconds R has been held; negative: is not
    bool m_byRails = false;               // E would board
    bool m_planting = false;              // F is held
    int m_planted = -1;                   // the anchor set last on foot
    bool m_inside = false;                // seen from the train's front
    float m_seat = 0.0f;                  // ... 1: all of it
    bool m_follows = false;               // the rails go where it looks, without a click
    int m_byHand = 0;                     // pieces laid with a click
    RailNetwork::Spot m_from, m_over;     // chosen; and pointed at
    float m_raise = 0.0f;                 // the new rails' end over the ground
    RailNetwork::Plan m_plan;
    Pnt3f m_target;                // where it points
    bool m_points = false;         // ... at something
    const char *m_unfit = nullptr; // why no anchor can stand there by itself (null: it can)
    float m_looked = 0.0f;         // the way it looked when m_plan was made from afar
    float m_aimedAt = 0.0f;        // and when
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

    // what is said
    std::string m_said;
    float m_saidLeft = 0.0f;
    int m_caption = -1;
    float m_captionAt = 0.0f;
    bool m_told[5] = {};
    float m_time = 0.0f;
    std::string m_title, m_under; // the banner
    float m_titleAt = -100.0f;
    std::vector<std::pair<std::string, std::string>> m_waiting; // those after it
    bool m_showsMap = false;
    static constexpr int kMapCells = 200;
    struct Cell
    {
        unsigned char isle = 0, shade = 0; // 0: the sea; how high
    };
    std::vector<Cell> m_shape;
    bool m_kept = false; // there is a journey to go on with
    float m_keptAt = 0.0f;
    std::future<void> m_keeping;
    int m_down = 0;        // the key held
    float m_driven = 0.0f; // seconds under way, since it was entered
    float m_puffed = 0.0f; // the engine's strokes, in puffs of steam
    bool m_wasPouring = false;
    int m_wasLit = 0;
    bool m_wasAwake = false, m_wasAboard = false, m_wasSeated = false;
    float m_since = 0.0f; // they got on

    TourAudio::Player m_sound{JourneySound::render};

    // --journey
    float m_preview = -1.0f;
    bool m_playsItself = false;
    JourneyMap::Rider m_rider;
    int m_station = -1; // the one it is at
};
