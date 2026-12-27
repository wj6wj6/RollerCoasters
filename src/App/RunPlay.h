/************************************************************************
     File:        RunPlay.h

     Comment:     Track Rush as it is played: each press of a key moves the
                  rails one lane (TrackRun), a camera flies behind the train,
                  and the rails, the crystals and the rows are given to the
                  scene as boxes (TrainModel::setProps). TrialPlay puts it on
                  the window's track and settings and takes it off again.

*************************************************************************/
#pragma once

#include "TrackRun.h"
#include "TrainModel.h"
#include "Ui/Gui.h"

class TrainWindow;
struct InputEvent;

class RunPlay
{
  public:
    explicit RunPlay(TrainWindow &window) : m_tw(window)
    {
    }
    bool active() const
    {
        return m_active;
    }
    void start();
    void stop();
    // A key pressed or let go; true when it was one of the game's.
    bool key(const InputEvent &e);
    void letGo(); // no key is held any more
    void advance(float seconds);
    void layOut(ui::Gui &gui);
    // For pictures: steers itself for so long.
    void preview(float seconds);

    int best = 0;

  private:
    void show(); // the train, the boxes and the camera as they are now
    void aim(float seconds);
    std::vector<TrainModel::Prop> boxes() const;

    TrainWindow &m_tw;
    TrackRun m_run;
    bool m_active = false, m_itself = false;
    bool m_held[4] = {}; // left, right, up, down: only a new press counts
    unsigned int m_seed = 1;
    float m_high = 20.0f; // the camera over the way
    bool m_record = false;
};
