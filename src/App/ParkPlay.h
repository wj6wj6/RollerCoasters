/************************************************************************
     File:        ParkPlay.h

     Comment:     My Theme Park as it is played (ParkGame has its rules). One
                  picks something in the shop on the right and clicks where it
                  goes: a stretch of the coaster, which first shows what it
                  would look like and how exciting it would be, or the ground.
                  Space takes the front seat, from where one looks round with
                  the mouse and shoots balloons with a click. The park is kept
                  in data/park.txt.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "ParkGame.h"
#include "ParkSound.h"
#include "TourAudio.h"

class ParkPlay final : public MiniGame
{
  public:
    using MiniGame::MiniGame;

    void prepare() override;
    void begin() override;
    void stop() override;
    void advance(float seconds) override;
    void layOut(ui::Gui &gui) override;
    bool key(const InputEvent &e) override;
    bool mouse(const InputEvent &e) override;
    bool aims() const override
    {
        return m_game.riding();
    }
    void playing(bool now) override;
    void demo(float seconds) override;

  private:
    using Buy = ParkGame::Buy;
    enum class Hand // what a click in the park does
    {
        Nothing,
        Build, // m_what
        TakeOut
    };
    void show();
    void overlook(); // the camera over the whole park
    void ride();
    void hear(); // the sounds of what has happened since the last time
    void pointAt(int x, int y);
    void take(Buy what);
    void load();
    void save();
    void layOutTop(ui::Gui &gui) const;
    void layOutRide(ui::Gui &gui) const;
    void layOutFacts(ui::Gui &gui) const;
    void layOutShop(ui::Gui &gui);
    void layOutHint(ui::Gui &gui) const;
    void layOutStep(ui::Gui &gui) const; // what to do first, then next
    void layOutWelcome(ui::Gui &gui);
    void mark(ui::Gui &gui, const ui::Rect &r) const; // an arrow and a frame: here
    void layOutEnd(ui::Gui &gui);
    bool row(ui::Gui &gui, const ui::Rect &r, const std::string &name, const std::string &right,
             bool can, bool held);

    ParkGame m_game;
    TourAudio::Player m_sound{ParkSound::render};
    bool m_open = false; // there is a park
    std::string m_saved; // as it is in the file
    float m_saveIn = 0.0f;
    Hand m_hand = Hand::Nothing;
    Buy m_what = Buy::Count;
    int m_stretch = -1; // pointed at
    bool m_onGround = false;
    ParkGame::Item m_ghost{};
    int m_tab = 0, m_fast = 1;
    std::string m_about;  // the shop's row under the mouse
    float m_sure = 0.0f;  // time left to say so to a new park
    bool m_ended = false; // the end has been seen
    bool m_night = false;
    bool m_welcome = false; // what it is about, before a new park begins
    bool m_wasRiding = false, m_falling = false;
    int m_guests = 0, m_popped = 0, m_stars = 1, m_job = -1, m_plot = 0;
    double m_clock = 0.0;                       // of the sound
    bool m_apart = false;                       // for a picture: nothing is saved
    float m_demoBuy = 0.0f, m_demoRide = 45.0f; // demo(): since the last buy, the next ride
    int m_demoSpot = 0;
};
