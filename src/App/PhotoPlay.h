/************************************************************************
     File:        PhotoPlay.h

     Comment:     Photo Safari as it is played (PhotoGame has its rules):
                  one ride round the island in the front seat, a camera in
                  hand: left click takes a picture, right click zooms in and
                  out again.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "PhotoGame.h"

class PhotoPlay final : public MiniGame
{
  public:
    using MiniGame::MiniGame;

    void prepare() override;
    void begin() override;
    void advance(float seconds) override;
    void layOut(ui::Gui &gui) override;
    bool key(const InputEvent &e) override;
    bool mouse(const InputEvent &e) override;
    bool aims() const override
    {
        return !m_game.over();
    }
    void demo(float seconds) override;

  private:
    void show();
    void take();
    PhotoGame::Eye eye() const;
    std::vector<PhotoGame::Subject> subjects() const;
    PhotoGame::Solid rock() const;
    void layOutAlbum(ui::Gui &gui);

    PhotoGame m_game;
    RidePath m_path;
    bool m_zoomed = false;
    float m_wide = 70.0f; // the field of view without zoom
    float m_flash = 1.0f; // seconds since the last picture
    int m_best = 0;
};
