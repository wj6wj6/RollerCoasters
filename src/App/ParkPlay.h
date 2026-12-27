/************************************************************************
     File:        ParkPlay.h

     Comment:     My Theme Park as it is played (ParkGame has its rules): the
                  track on the flat island is edited as ever (click a point,
                  drag its arrows) or bought by the piece from the shop on the
                  right; what stands on the ground is put where one clicks.
                  The park goes on where it was until the program ends.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "ParkGame.h"

class ParkPlay final : public MiniGame
{
  public:
    using MiniGame::MiniGame;

    void prepare() override;
    void begin() override;
    void stop() override;
    void advance(float seconds) override;
    void layOut(ui::Gui &gui) override;
    bool mouse(const InputEvent &e) override;
    bool edits() const override
    {
        return true;
    }
    void demo(float seconds) override;

  private:
    void show();
    bool ground(int x, int y, Pnt3f &at) const; // under a pixel
    void layOutShop(ui::Gui &gui);
    void layOutRating(ui::Gui &gui) const;

    ParkGame m_game;
    CTrack m_track;
    bool m_open = false;       // the park was there before
    int m_placing = -1;        // a ParkGame::Buy, or nothing
    bool m_ghostShown = false; // the mouse is over the ground
    ParkGame::Item m_ghost{};
};
