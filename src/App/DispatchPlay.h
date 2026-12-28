/************************************************************************
     File:        DispatchPlay.h

     Comment:     Train Dispatcher as it is played (DispatchGame has its rules): from
                  above. A click near a switch, or its number, throws it.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "DispatchGame.h"

class DispatchPlay final : public MiniGame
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
    void letGo() override;

  private:
    void show();
    void layOutComing(ui::Gui &gui) const;

    DispatchGame m_game;
    unsigned int m_seed = 3;
    bool m_down[DispatchGame::kSwitches] = {}; // keys
    int m_over = -1;                           // the switch the mouse is near
    int m_best = 0;
    bool m_record = false;
};
