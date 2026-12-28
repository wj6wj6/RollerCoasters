/************************************************************************
     File:        BeatPlay.h

     Comment:     The Beat Coaster as it is played (BeatGame has its rules):
                  at night, from the front of the train, with its song. A for
                  the left notes, D for the right ones, or the mouse's
                  buttons.

*************************************************************************/
#pragma once

#include "BeatGame.h"
#include "MiniGame.h"
#include "TourAudio.h"

class BeatPlay final : public MiniGame
{
  public:
    using MiniGame::MiniGame;

    void prepare() override;
    void begin() override;
    void advance(float seconds) override;
    void layOut(ui::Gui &gui) override;
    bool key(const InputEvent &e) override;
    bool mouse(const InputEvent &e) override;
    void demo(float seconds) override;
    void stop() override
    {
        m_song.update(-1.0);
    }
    void playing(bool now) override;
    void letGo() override
    {
        m_held[0] = m_held[1] = false;
    }

  private:
    void show();
    bool over() const
    {
        return m_game.over();
    }

    BeatGame m_game;
    TourAudio::Player m_song{BeatSong::render};
    bool m_held[2] = {false, false}; // a key held down repeats itself
    int m_best = 0;
    bool m_record = false;
};
