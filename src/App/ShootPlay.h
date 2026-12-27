/************************************************************************
     File:        ShootPlay.h

     Comment:     Ride and Shoot as it is played (ShootGame has its rules):
                  from the front of the train, on the track that is there, the
                  player's own or the Grand Tour.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "ShootGame.h"

class ShootPlay final : public MiniGame
{
  public:
    using MiniGame::MiniGame;

    void prepare() override;
    void begin() override;
    void advance(float seconds) override;
    void layOut(ui::Gui &gui) override;
    bool key(const InputEvent &e) override;
    bool mouse(const InputEvent &e) override;
    void letGo() override
    {
        m_held = false;
    }
    bool aims() const override
    {
        return m_game.phase() != ShootGame::Phase::Over;
    }
    void demo(float seconds) override;

  private:
    void show();
    void shoot();
    ShootGame::Solid rock() const;

    ShootGame m_game;
    RidePath m_path;
    unsigned int m_seed = 1;
    bool m_held = false, m_record = false;
    float m_sinceShot = 1.0f;
    int m_best = 0;
};
