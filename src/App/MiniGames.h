/************************************************************************
     File:        MiniGames.h

     Comment:     The mini games (title > Mini Games): puts one on the
                  window's track, world and settings and gives back what was
                  there when it is left, drives it, and hands it the keys and
                  the mouse. While a game aims, the mouse turns the rider's
                  head and is hidden; the menu and the result free it.

*************************************************************************/
#pragma once

#include <array>
#include <memory>

#include "MiniGame.h"
#include "SceneSettings.h"
#include "Track.H"

class MiniGames
{
  public:
    enum class Kind
    {
        Shoot,
        Photo,
        Race,
        Park,
        Beat,
        Escape,
        Stop,
        Quest,
        Survive,
        Smash,
        Guard,
        Snake,
        Twist,
        Dispatch,
        Mine,
        Count
    };
    static constexpr int kKinds = static_cast<int>(Kind::Count);
    // The menu offers three whole games, then small ones. The others are reached by --trial
    // alone: Dragon Express has Shoot, Photo and Escape in it, and Survive and those after it
    // only have a train in them.
    static constexpr Kind kWhole[] = {Kind::Park, Kind::Quest, Kind::Race};
    static constexpr Kind kSmall[] = {Kind::Beat, Kind::Stop};

    explicit MiniGames(TrainWindow &window);
    ~MiniGames();

    static const char *name(Kind kind);
    static const char *about(Kind kind);

    bool active() const
    {
        return m_game != nullptr;
    }
    void enter(Kind kind, int part = 0);
    void leave();
    // Is the track there to be edited, and the hotbar to be used? (Always
    // when no game is played.)
    bool edits() const
    {
        return !m_game || m_game->edits();
    }

    // Every turn of the window's loop, and while the train may move.
    void sync();
    void advance(float seconds);
    bool key(const InputEvent &e);
    bool mouse(const InputEvent &e); // before the cameras and the editor
    void letGo();
    void layOut(ui::Gui &gui);

    // --trial with a game's name (AppControl.cpp): plays itself for so long,
    // then stands still. part: with a number after the name (MiniGame::part).
    void preview(Kind kind, float seconds, int part = 0);

  private:
    void beginOnce();

    TrainWindow &m_tw;
    // (each kept once made: a park goes on where it was)
    std::array<std::unique_ptr<MiniGame>, static_cast<size_t>(kKinds)> m_games;
    MiniGame *m_game = nullptr;
    bool m_begun = false;
    bool m_away = false; // the window is not in front: the mouse stays free
    float m_preview = -1.0f;
    SceneSettings m_before;
    CTrack m_trackBefore;
    float m_fieldOfView = 70.0f;
};
