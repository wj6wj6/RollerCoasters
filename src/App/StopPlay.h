/************************************************************************
     File:        StopPlay.h

     Comment:     On the Mark as it is played (StopGame has its rules): from
                  beside the train. Space, or a click, brakes.

*************************************************************************/
#pragma once

#include "StopGame.h"
#include "MiniGame.h"

class StopPlay final : public MiniGame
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
    void show(float seconds);
    void brake();

    StopGame m_game;
    bool m_held = false; // the key held down repeats itself
    int m_best = 0;
    bool m_record = false;
    float m_ahead = 0.0f; // of the engine: what is looked at
};
