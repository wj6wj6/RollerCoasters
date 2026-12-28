/************************************************************************
     File:        JourneyPlay.h

     Comment:     Light the Archipelago as it is played (docs/adr/0045): the
                  keys and the mouse, the two cameras, the way a new piece of
                  track would go, the help and the captions, and what the
                  player's rails do to the islands (Archipelago). The rules
                  are JourneyGame's.

                    Driving   W goes, S brakes (standing: back), the mouse
                              looks round; the train goes on by itself. Left
                              click lays the next piece towards where the
                              camera looks, right click takes the last one
                              away, the wheel or 1 and 2 choose Rails or a
                              Hill; F lets the rails follow the look by
                              themselves
                    B         out of the train and back: the same, flying with
                              the Fly camera's keys, to exactly where the
                              crosshair points
                    M         the map

                  Where it has come to is kept (data/archipelago.txt).

                  Drawn with Vulkan only: the islands come and go in pieces
                  while the camera moves. TrainWindow keeps one of these and
                  asks active() where the game differs.

*************************************************************************/
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Archipelago.h"
#include "EditOverlay.h"
#include "JourneyGame.h"
#include "JourneySound.h"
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
    void light(LightingFrame &frame) const; // the small one on the train
    // The one who gets on, while not in the train (after its parts).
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
    VulkanScene *scene() const;
    void begin();
    void lay();
    void takeAway();
    // Carves a path's way and sets up its trestles, as piece `slot`.
    void stand(int slot, const std::vector<float> &path);
    void showLine(bool other);  // the line to the train; `other` rails, too
    void showRails(bool other); // m_shown
    void turn(int way);         // the fork
    void switchMode();
    void choose(int part);
    void say(const char *text, float seconds = 3.0f);
    void caption(int which);
    void demo(float seconds);
    void aim();
    void aimAhead(); // the same from the train
    void notice();   // what the game has news of
    void announce(const std::string &title, const std::string &under);
    void look(); // m_shape: the map's land
    void keep(); // onto the disk
    // Out there, with the camera's own way of looking.
    void paintBeacon(EditOverlay::Painter &painter, const JourneyGame::Beacon &beacon) const;
    void paintGhost(EditOverlay::Painter &painter) const;
    void layOutMarks(ui::Gui &gui) const;
    void layOutMap(ui::Gui &gui) const;
    void layOutParts(ui::Gui &gui) const;
    void moveCamera(float seconds);
    Pnt3f lampOnTrain() const;
    std::string help() const;
    void layOutBanner(ui::Gui &gui) const;
    void paintHalt(EditOverlay::Painter &painter) const;

    TrainWindow &m_tw;
    bool m_active = false, m_begun = false, m_away = false;
    JourneyGame m_game;
    SceneSettings m_before;
    CTrack m_trackBefore;
    std::vector<Archipelago::Cleared> m_cleared; // by slot
    int m_standing = 0;                          // slots of the rails that were always there
    int m_rails = 0;
    CTrack m_shown;
    std::vector<int> m_stretches; // of the line, those in it

    bool m_laying = false;
    bool m_follows = false; // the rails go where it looks, without a click
    int m_part = 0;         // JourneyLine::Part
    int m_byHand = 0;       // pieces laid with a click
    float m_looked = 0.0f;  // the way it looked when m_plan was made
    float m_aimedAt = 0.0f; // and when
    JourneyLine::Plan m_plan;
    Pnt3f m_target;

    // the cameras: where the picture is taken from now
    Pnt3f m_eye, m_forward = Pnt3f(0.0f, 0.0f, 1.0f);
    float m_fov = 70.0f;
    float m_heading = 0.0f; // the train's, eased (radians, 0 towards +x)
    float m_turn = 0.0f, m_pitch = 0.0f;
    float m_back = 30.0f; // how far behind the train
    float m_lift = 0.0f;  // the driving camera over the rails behind
    Pnt3f m_fromEye, m_fromForward;
    float m_change = 1.0f; // from one camera to the other, 1: there
    Pnt3f m_glide;         // still to go with the line's end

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
    static constexpr int kMapCells = 150;
    struct Cell
    {
        unsigned char isle = 0, shade = 0; // 0: the sea; how high
    };
    std::vector<Cell> m_shape;
    bool m_kept = false; // there is a journey to go on with
    float m_keptAt = 0.0f;
    int m_down = 0; // the key held
    bool m_wasPouring = false;
    int m_wasLit = 0;
    bool m_wasAwake = false, m_wasAboard = false, m_wasSeated = false;
    float m_since = 0.0f;   // they got on
    float m_backIn = -1.0f; // seconds until it goes back to the train by itself
    float m_spark = -1.0f;  // how far along the line the bridge's light has run

    TourAudio::Player m_sound{JourneySound::render};

    // --journey
    float m_preview = -1.0f;
    bool m_playsItself = false;
    float m_nextMove = 0.0f;
};
