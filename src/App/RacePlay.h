/************************************************************************
     File:        RacePlay.h

     Comment:     Cart Race for Two as it is played (RaceGame has its
                  rules): on the flat island, the whole track in the picture;
                  A for the red cart, L for the blue one.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "RaceGame.h"

class RacePlay final : public MiniGame
{
  public:
    using MiniGame::MiniGame;

    void prepare() override;
    void begin() override;
    void advance(float seconds) override;
    void layOut(ui::Gui &gui) override;
    bool key(const InputEvent &e) override;
    void letGo() override
    {
        m_game.letGo();
    }
    void demo(float seconds) override;

  private:
    void layOutCart(ui::Gui &gui, int cart) const;

    RaceGame m_game;
};
