/************************************************************************
     File:        SurvivePlay.h

     Comment:     Train Survivors as it is played (SurviveGame has its
                  rules): from above, the whole island. 1, 2, 3 or a click
                  picks an upgrade, Space blows the whistle.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "SurviveGame.h"

class SurvivePlay final : public MiniGame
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
    void layOutCards(ui::Gui &gui);

    SurviveGame m_game;
    unsigned int m_seed = 7;
    bool m_held = false;   // the key held down repeats itself
    float m_chosen = 0.0f; // seconds the cards have been there
    float m_best = 0.0f;
    bool m_record = false;
};
