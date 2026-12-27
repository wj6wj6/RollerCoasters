/************************************************************************
     File:        EscapePlay.h

     Comment:     Dragon Escape as it is played (EscapeGame has its rules):
                  from behind the train. A or D, or the mouse's buttons, set
                  the points of the next fork.

*************************************************************************/
#pragma once

#include "EscapeGame.h"
#include "MiniGame.h"

class EscapePlay final : public MiniGame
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
    void steer(int side);

    EscapeGame m_game;
    unsigned int m_seed = 1;
    int m_best = 0;
    bool m_record = false;
};
