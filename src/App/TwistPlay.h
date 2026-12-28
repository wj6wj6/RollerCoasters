/************************************************************************
     File:        TwistPlay.h

     Comment:     Rail Twist as it is played (TwistGame has its rules): from above.
                  A click turns a piece to the right, the other button to the
                  left.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "TwistGame.h"

class TwistPlay final : public MiniGame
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

  private:
    void show();

    TwistGame m_game;
    unsigned int m_seed = 3;
    int m_overX = -1, m_overZ = -1; // the piece the mouse is on
    int m_best = 0;                 // boards
};
