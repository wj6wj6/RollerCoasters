/************************************************************************
     File:        JourneyHud.h

     Comment:     What is written and marked over the picture of Light the
                  Archipelago: the line of help, the keys, the banner, the
                  captions and small cards of what was found; the meters, the
                  map (with what there is still to find) and the pocket watch;
                  about building only while one builds; and in the world the
                  lamps, the steam, the paraglider, the echoes of the old days
                  and the lights of a cutscene.

                  It only reads: JourneyPlay hands it a View of the game each
                  frame, and tells it what there is to say. No window: a check
                  can lay it out into a ui::Gui of any size
                  (tests/ExpeditionPlayCheck.cpp), and every line fits the
                  smallest one (640 x 480 pixels, 320 x 240 units).

*************************************************************************/
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "DroneBuilder.h"
#include "EditOverlay.h"
#include "ExpeditionCutscene.h"
#include "JourneyGame.h"
#include "PlayerController.h"
#include "Ui/Gui.h"

// On the train, on foot, with the drone, or only looking round.
enum class JourneyMode
{
    Ride,
    Foot,
    Drone,
    Look
};

// The first steps, one small card after another: each goes by itself once it is
// done (whatever was done before its turn counts), all of them when the player
// likes. Only what is to be shown, no window: JourneyPlay says what was done.
class JourneyTutorial
{
  public:
    enum Step
    {
        Drive,   // forward
        Explore, // off the train
        Build,   // the first rails
        World,   // the map or the test mode looked at; or read long enough
        Hands,   // the first thing worked by hand
        Done
    };
    // From that step on; Done: nothing to be seen.
    void start(int step);
    void did(Step step);
    void dismiss()
    {
        m_step = Done;
    }
    void advance(float seconds);
    bool on() const
    {
        return m_step < Done;
    }
    int step() const // the one to be done
    {
        return m_step;
    }
    int shown() const // the one on the card, that may still be fading
    {
        return m_shown;
    }
    float strength() const;                                // of the card, 0 to 1
    static constexpr float kFades = 0.45f, kReads = 14.0f; // seconds

  private:
    int m_step = Drive, m_shown = Drive;
    float m_there = 0.0f; // 0 to 1
    float m_since = 0.0f; // seconds, this card
    bool m_did[Done] = {};
};

class JourneyHud
{
  public:
    // Steam that is let go once: where, whither, and how far gone (0 to 1; not
    // yet there below that).
    struct Puff
    {
        Pnt3f at, drift;
        float age = 0.0f, wide = 1.0f;
    };
    // The game as it is this frame, and what the player is about.
    struct View
    {
        const JourneyGame &game;
        const PlayerController &player;
        const DroneBuilder &drone;
        const RailLedger &ledger;
        const ExpeditionCutscene &cutscene;
        const RailNetwork::Plan &plan;
        const TransformGizmo::Camera *camera = nullptr; // null: no marks in the world

        JourneyMode mode = JourneyMode::Ride;
        Pnt3f eye = Pnt3f(0.0f, 0.0f, 0.0f), forward = Pnt3f(0.0f, 0.0f, 1.0f);
        float height = 480.0f; // of the window, pixels
        float hour = 12.0f;    // as the sky has it
        float aurora = 0.0f;   // 0 to 1, the northern lights at night
        bool afoot = false;    // not on the train
        float gaze = 0.0f;     // on foot: where they look, radians
        float seat = 0.0f;     // how much of the view is from the train's front
        float flies = 0.0f;    // the free camera's speed
        bool measured = false; // distances are shown: for tests
        bool map = false;

        // building
        bool planting = false, byRails = false;
        bool autoRide = false;                // the train drives itself (P)
        bool builds = false, chooses = false; // JourneyPlay's
        bool nowhere = false;
        int byHand = 0; // pieces laid with a click
        RailNetwork::Spot from, over;
        const char *unfit = nullptr;
        float raise = 0.0f;
        float driven = 0.0f, onFootFor = 0.0f; // seconds
        float calling = -1.0f;                 // R held, 0 to 1; negative: not
        bool watch = false;                    // the pocket watch is in hand
        bool guide = false;                    // the light at the first bridge
        const std::vector<PlayerController::Thermal> *thermals = nullptr;
        const std::vector<Pnt3f> *spark = nullptr; // the way a light runs along
        float sparked = 0.0f;                      // ... how far
        // where the drone's signal ends, on the ground
        const std::vector<DroneBuilder::Stroke> *edge = nullptr;
        unsigned int bridgeBreaks = 0;           // Archipelago's: no lamps where they are open
        const JourneyTutorial *lesson = nullptr; // null: not now
        float bars = 0.0f;                       // a scene's dark edges above and below, 0 to 1
        const std::vector<Pnt3f> *chimneys = nullptr; // that smoke, in the old days
        std::string hands;                            // what is before them, and its key
        float grips = -1.0f;                          // E held on it, 0 to 1; negative: not
        const std::vector<Puff> *puffs = nullptr;     // of steam
        bool domed = false; // from the seat under the glass, that shows what is hidden

        float sizeAt(const Pnt3f &p, float units) const; // in pixels
        // How strong a light looks: by day much less than in the dark.
        float shines() const;
        Pnt3f lamp() const; // the small light on the train
    };

    void reset();
    void advance(float seconds);
    float time() const
    {
        return m_time;
    }

    // A line over the keys; a banner across the upper middle (one after
    // another); a sentence of the story, each once; a small card at the side.
    void say(const std::string &text, float seconds = 3.0f);
    void announce(const std::string &title, const std::string &under);
    // What the player's own hands have just done or found: at once, before
    // whatever is waiting. What it cuts short comes again after it.
    void announceNow(const std::string &title, const std::string &under);
    enum Caption
    {
        DARK,
        PEOPLE,
        ANSWERED,
        TOGETHER,
        TOUCHED,
        CAPTIONS
    };
    void caption(Caption which);
    void told(); // all of them
    void card(const std::string &title, const std::string &under);

    void layOut(ui::Gui &gui, const View &view) const;
    void paint(EditOverlay::Painter &painter, const View &view) const;
    // A soft light: discs over each other, `size` pixels wide.
    static void glow(EditOverlay::Painter &painter, const Pnt3f &at, float size, float strength,
                     float r, float g, float b);

    // Someone of the old days (Expedition::Echo), as they are at that moment.
    struct Figure
    {
        Pnt3f feet;
        float faces = 0.0f, strength = 0.0f; // 0 to 1: how much they are there
        float pace = 0.0f, stride = 0.0f;    // of who walks, 0 to 1 and radians
        Expedition::Echo::Doing doing = Expedition::Echo::Standing;
        int who = 0;
    };
    static std::vector<Figure> figures(const JourneyGame &game, float time);

    static std::string help(const View &view);
    static std::string keysLine(const View &view);
    // No line wider than that: broken between words, rather where there are
    // several spaces.
    static std::vector<std::string> wrapped(const std::string &text, int width);

  private:
    void layOutBanner(ui::Gui &gui) const;
    void layOutCard(ui::Gui &gui) const;
    void layOutCutscene(ui::Gui &gui, const View &v) const;
    void layOutMarks(ui::Gui &gui, const View &v, const ui::Rect &card) const;
    void layOutForks(ui::Gui &gui, const View &v) const;
    void layOutMap(ui::Gui &gui, const View &v) const;
    void layOutParts(ui::Gui &gui, const View &v) const;
    void layOutBuilding(ui::Gui &gui, const View &v, int top) const;
    ui::Rect layOutLesson(ui::Gui &gui, const View &v) const; // where it is; empty: nowhere
    void layOutFoot(ui::Gui &gui, const View &v) const;
    void layOutDrone(ui::Gui &gui, const View &v) const;
    void layOutTrain(ui::Gui &gui, const View &v) const;
    void layOutLever(ui::Gui &gui, const View &v) const;
    void layOutWatch(ui::Gui &gui, const View &v) const;
    void paintLamps(EditOverlay::Painter &painter, const View &v) const;
    void paintBeacon(EditOverlay::Painter &painter, const View &v,
                     const JourneyGame::Beacon &beacon) const;
    void paintSky(EditOverlay::Painter &painter, const View &v) const;
    void paintSteam(EditOverlay::Painter &painter, const View &v) const;
    void paintScene(EditOverlay::Painter &painter, const View &v) const;
    void paintGlider(EditOverlay::Painter &painter, const View &v) const;
    void paintThermals(EditOverlay::Painter &painter, const View &v) const;
    void paintSignal(EditOverlay::Painter &painter, const View &v) const;
    void paintTravelers(EditOverlay::Painter &painter, const View &v) const;
    void paintGates(EditOverlay::Painter &painter, const View &v) const;
    void paintEchoes(EditOverlay::Painter &painter, const View &v) const;
    void paintRelics(EditOverlay::Painter &painter, const View &v) const;
    void paintPuffs(EditOverlay::Painter &painter, const View &v) const;
    void look(); // m_shape: the map's land

    float m_time = 0.0f;
    std::string m_said;
    float m_saidLeft = 0.0f;
    int m_caption = -1;
    float m_captionAt = 0.0f;
    bool m_told[CAPTIONS] = {};
    std::string m_title, m_under; // the banner
    float m_titleAt = -100.0f;
    std::vector<std::pair<std::string, std::string>> m_waiting, m_cards; // those after it
    float m_cardAt = -100.0f;
    static constexpr int kMapCells = 200;
    struct Cell
    {
        unsigned char isle = 0, shade = 0; // 0: the sea; how high
    };
    std::vector<Cell> m_shape;
};
