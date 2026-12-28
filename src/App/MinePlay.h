/************************************************************************
     File:        MinePlay.h

     Comment:     Deep Miner as it is played (MineGame has its rules): from the side.
                  The arrows drive and dig, Space goes home, 1 to 3 buy.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "MineGame.h"

class MinePlay final : public MiniGame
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
    void layOutShop(ui::Gui &gui);
    void steer();

    MineGame m_game;
    unsigned int m_seed = 3;
    bool m_down[4] = {false, false, false, false}; // right, down, left, up
    int m_last = -1;                               // the newest of them
    bool m_held = false;
    float m_best = 0.0f; // seconds to the crystal
    bool m_record = false;
    Pnt3f m_eye;
};
