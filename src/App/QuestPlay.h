/************************************************************************
     File:        QuestPlay.h

     Comment:     Dragon Express as it is played (QuestGame has its rules):
                  the map with the five rides, the ride from the front of the
                  train, what it came to, and the ending. The mouse aims and
                  its button shoots or takes a picture; A and D set the
                  points of a fork. What was reached is kept in
                  data/quest.txt.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "QuestGame.h"
#include "QuestSound.h"
#include "TourAudio.h"

class QuestPlay final : public MiniGame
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
    void letGo() override
    {
        m_held = false;
    }
    bool aims() const override
    {
        return m_screen == Screen::Ride && !m_game.over();
    }
    void playing(bool now) override;
    void demo(float seconds) override;
    void pick(int stage) override; // 1 to 5: that ride at once, not the map

  private:
    enum class Screen
    {
        Map,
        Ride, // and its result
        Ending
    };

    void go(int stage, Screen screen); // there, in that ride's world
    void next();                       // what Space does on a result
    void press(bool holding);
    void show();
    void hear();
    void finish();
    QuestGame::Solid rock() const;
    int newest() const; // the ride to go on with

    void layOutMap(ui::Gui &gui);
    void layOutRide(ui::Gui &gui);
    void layOutScore(ui::Gui &gui) const;
    void layOutPages(ui::Gui &gui) const;
    void layOutFork(ui::Gui &gui) const;
    void layOutDragon(ui::Gui &gui) const;
    void layOutAim(ui::Gui &gui) const;
    void layOutHelp(ui::Gui &gui) const;
    void layOutResult(ui::Gui &gui);
    void layOutEnding(ui::Gui &gui);

    void load();
    void save();

    QuestGame m_game;
    QuestRecord m_record;
    TourAudio::Player m_sound{QuestSound::render};
    double m_heard = 0.0; // seconds of sound so far
    Screen m_screen = Screen::Map;
    int m_stage = 0, m_chosen = 0; // chosen: on the map
    bool m_wanted = false;         // prepare() is to go where go() said
    bool m_loaded = false, m_held = false, m_best = false, m_told = false;
    unsigned int m_seed = 1, m_ways = 0;
    float m_wide = 70.0f; // degrees, as the player has it
    float m_sincePress = 1.0f, m_flash = 1.0f, m_since = 0.0f;
    int m_starsShown = 0, m_tired = 0;
};
