/************************************************************************
     File:        TrialPlay.h

     Comment:     Coaster Canyon as it is played: puts a track trial
                  (TrialGame) on the window's track and settings and gives
                  back the track that was there when it is left, runs the
                  ride, sets the cameras, tells the point editor what may be
                  moved (EditRules) and shows the goal, the ride's numbers and
                  its result.

                  Run (P, slot 9) launches the train and brings it back;
                  Enter does what comes next: test the track, go back to it,
                  or on to the next trial.

                  What was solved, and with which track, is kept in
                  data/trials.txt.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "EditOverlay.h"
#include "EditRules.h"
#include "RunPlay.h"
#include "SceneSettings.h"
#include "Track.H"
#include "TrialGame.h"
#include "Ui/Gui.h"
#include "Utilities/ArcBallCam.H"

class TrainWindow;
struct InputEvent;

class TrialPlay final : public EditRules
{
  public:
    static constexpr const char *kFile = "data/trials.txt";

    explicit TrialPlay(TrainWindow &window) : run(window), m_tw(window)
    {
    }

    bool active() const
    {
        return m_active;
    }
    const TrialGame &game() const
    {
        return m_game;
    }
    bool playedLast = false; // Select World starts on the canyon again

    void enter(int number);
    void enterRun(); // Track Rush
    RunPlay run;
    void enterLap(); // the whole circuit, once every trial is passed
    // Back to the track and the settings there were before (nothing when no
    // trial is played).
    void leave();

    // Undo and redo only while the track may be edited.
    bool mayUndo() const
    {
        return !m_active || (m_game.building() && !run.active());
    }

    // Every turn of the window's loop: settings.run, which every Run switch
    // changes, launches the train or brings it back.
    void sync();
    void advance(float seconds);
    // A key pressed while no menu is open; true when it was one of these.
    bool key(const InputEvent &e);

    // Over the scene: track in the rock, and how the last ride went along
    // it; then the panel, with its buttons.
    void paint(EditOverlay::Painter &painter);
    void layOut(ui::Gui &gui);
    // 9 units square, or `size` times that
    static void star(ui::Gui &gui, int x, int y, bool earned);
    static void star(ui::Gui &gui, int x, int y, ui::Color colour, int size);

    // --trial: that trial's first draft, or a track that passes it, so many
    // seconds after the launch (negative: not launched).
    void preview(int number, bool solved, float seconds);

    void load();
    // Writes what has changed (not from the checks, nor --trial <n>:solved).
    void save();

    // EditRules
    bool movable(int point) const override;
    bool mayInsert(int point, std::string &why) const override;
    bool mayRemove(int point, std::string &why) const override;
    Pnt3f held(const Pnt3f &position) const override;
    void refused(const std::string &why) override;

  private:
    void begin();   // the settings and the world, the track kept for leave()
    void arrange(); // after a trial is entered: the camera over its stretch
    void launch();
    void rebuild();
    void again(); // the same ride once more
    void next();
    // The ride is decided: seen from outside, where nothing is in the way.
    void watch(const Pnt3f &at, float distance);
    void refreshProps() const;
    // The trial the panels are about: where a lap went wrong, that one.
    int shown() const
    {
        return m_game.building() ? m_game.number() : m_game.section();
    }
    void layOutBuild(ui::Gui &gui);
    void layOutRide(ui::Gui &gui) const;
    void layOutResult(ui::Gui &gui);

    TrainWindow &m_tw;
    TrialGame m_game;
    std::string m_saved = TrialGame().write(); // the records as the file has them
    bool m_active = false;
    bool m_apart = false; // the records are not the saved ones (preview())
    SceneSettings m_before;
    CTrack m_trackBefore;
    // the camera to build with and the World camera's place then, and the one
    // to ride with (Train or Chase, whichever was used last)
    CameraView m_buildCamera = CameraView::World, m_rideCamera = CameraView::Chase;
    ArcBallCam::Place m_buildView;
    std::vector<float> m_taken; // seconds since each crystal was taken, or -1
    std::string m_note;         // why something was not done, for a moment
    double m_noteUntil = 0.0;
};
