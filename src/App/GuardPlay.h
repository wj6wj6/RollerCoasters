/************************************************************************
     File:        GuardPlay.h

     Comment:     Night Guard as it is played (GuardGame has its rules): from
                  above. 1, 2, 3 or a click picks what to build, a click on
                  the ground puts it there; Enter starts the night, Space
                  sends out the train.

*************************************************************************/
#pragma once

#include "GuardGame.h"
#include "MiniGame.h"

class GuardPlay final : public MiniGame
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
        m_held = false;
    }

  private:
    void show();
    void point(int x, int y);
    void layOutTools(ui::Gui &gui);

    GuardGame m_game;
    GuardGame::Tool m_tool = GuardGame::Tool::Tower;
    Pnt3f m_mouse;
    bool m_pointing = false; // the mouse is over the ground
    bool m_held = false;     // the key held down repeats itself
    int m_best = 0;          // nights
    float m_poor = 0.0f;     // seconds "Not enough coins" is still shown
};
