/************************************************************************
     File:        RunPlay.h

     Comment:     Track Rush as it is played: the keys held steer the rails
                  (TrackRun), a camera flies behind their open end, and what
                  is laid, the crystals and the pillars are given to the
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
    bool m_held[4] = {}; // left, right, up, down
    unsigned int m_seed = 1;
    // the camera: which way it looks, what at and from how far
    float m_yaw = 0.0f, m_distance = 60.0f;
    Pnt3f m_target;
    bool m_record = false;
};
