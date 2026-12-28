/************************************************************************
     File:        RacePlay.h

     Comment:     Coaster Race as it is played (RaceGame has its rules,
                  RaceTrack its courses, RaceScene its picture): the screen
                  to choose on, a race, the table after it and the winners'
                  steps at the end of a cup. One key: Space, A or the left
                  button; with two players A and L. C sits in the cart or
                  behind it. Two players share one picture from the side.
                  Best times, ghosts and cups are kept in data/race.txt.

*************************************************************************/
#pragma once

#include "MiniGame.h"
#include "RaceGame.h"
#include "RaceScene.h"
#include "RaceSound.h"
#include "TourAudio.h"

class RacePlay final : public MiniGame
{
  public:
    using MiniGame::MiniGame;

    void part(int which) override;
    void prepare() override;
    void begin() override;
    void stop() override;
    void advance(float seconds) override;
    void playing(bool now) override;
    void layOut(ui::Gui &gui) override;
    bool key(const InputEvent &e) override;
    bool mouse(const InputEvent &e) override;
    void letGo() override;
    bool aims() const override // (the arrow is out of the way while it is on)
    {
        return m_stage == Stage::Race && m_waiting < 0 && !m_game.over();
    }
    void demo(float seconds) override;

  private:
    enum class Stage
    {
        Choose,
        Race,
        Table, // after a race
        Steps  // the winners', after a cup
    };
    static constexpr int kOwn = RaceTrack::kCourses; // the player's own track

    void load();
    void save();
    RaceTrack::Course courseOf(int which) const;
    void choose(); // back to the first screen
    void race(int course);
    void startRace(); // once its world is there
    void next();      // after the table
    void finished();
    void play(float seconds);
    void ringBells();

    void show(float seconds);
    void aim(float seconds);
    void aimBehind(float seconds);
    void aimAboard();
    void aimBoth(float seconds);
    void pose(const Pnt3f &eye, const Pnt3f &forward, const Pnt3f &up);

    void layOutChoose(ui::Gui &gui);
    void layOutCourse(ui::Gui &gui, int x, int y, int wide);
    void layOutRace(ui::Gui &gui);
    void layOutProfile(ui::Gui &gui) const;
    void layOutPlayer(ui::Gui &gui, int player) const;
    void layOutTable(ui::Gui &gui);
    void layOutSteps(ui::Gui &gui);
    int humans() const
    {
        return m_game.rules().players;
    }

    Stage m_stage = Stage::Choose;
    RaceTrack m_track;
    RaceGame m_game;
    RaceScene m_scene;
    RaceCup m_cup;
    RaceRecords m_records;
    std::string m_saved;
    bool m_loaded = false, m_inCup = false, m_demo = false;
    int m_part = 0;   // --trial race:<part>
    int m_course = 0; // chosen
    RaceTrack m_map;  // of the one chosen, for the first screen
    int m_mapped = -1;
    int m_waiting = -1; // a course whose world is still to come
    unsigned int m_seed = 1;
    CTrack m_own;
    WorldKind m_ownWorld = WorldKind::GrandTour;
    float m_hour = 12.0f, m_time = 0.0f;
    bool m_counted = false, m_record = false;
    float m_before = -1.0f;             // the best time there was
    std::vector<float> m_ghost;         // ... and its way
    int m_medal = 0, m_medalBefore = 0; // of this race, and had before

    bool m_aboard = false;
    float m_wide = 70.0f, m_view = 70.0f; // degrees: the player's, and now
    float m_back = 13.0f, m_apart = 0.0f;
    Pnt3f m_eye, m_forward = Pnt3f(0.0f, 0.0f, 1.0f), m_middle;
    bool m_held[2] = {false, false}; // a key held down repeats itself

    TourAudio::Player m_sound{RaceSound::render};
    double m_soundAt = 0.0;
    bool m_quiet = true;
    RaceGame::Cart m_last; // the first player's, to hear what changed
    int m_lastCount = 9;
};
