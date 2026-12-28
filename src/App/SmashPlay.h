/************************************************************************
     File:        SmashPlay.h

     Comment:     Castle Smash as it is played (SmashGame has its rules):
                  from the side. Up and down set how high the train starts,
                  Space or a click lets it go, and once more blows up its
                  last car.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "SmashGame.h"

class SmashPlay final : public MiniGame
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
    void letGo() override
    {
        m_way = 0;
        m_held = false;
    }

  private:
    void show(float seconds);
    void press();
    void next(); // the castle after this one, or this one again

    SmashGame m_game;
    int m_way = 0; // up 1, down -1
    bool m_held = false;
    int m_stars[SmashGame::kCastles] = {}; // the best of each
    Pnt3f m_eye, m_at;
};
