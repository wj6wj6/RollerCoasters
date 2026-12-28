/************************************************************************
     File:        SnakePlay.h

     Comment:     Snake Train as it is played (SnakeGame has its rules): the whole
                  board from above, and four keys to turn with.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "SnakeGame.h"

class SnakePlay final : public MiniGame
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

    SnakeGame m_game;
    unsigned int m_seed = 3;
    int m_best = 0;
    bool m_record = false;
};
