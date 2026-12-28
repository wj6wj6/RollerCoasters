/************************************************************************
     File:        MiniGame.h

     Comment:     What each mini game gives its host (MiniGames.h), and what
                  they share: the eye they look from, where a place in the
                  scene is on the screen, large text and the panel with the
                  result.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "Ui/Gui.h"
#include "Utilities/Pnt3f.H"

class TrainWindow;
struct InputEvent;

class MiniGame
{
  public:
    explicit MiniGame(TrainWindow &window) : m_tw(window)
    {
    }
    virtual ~MiniGame() = default;
    MiniGame(const MiniGame &) = delete;
    MiniGame &operator=(const MiniGame &) = delete;

    // For pictures: which part of the game (--trial <name>:<part>), from 1.
    // Comes before prepare().
    virtual void part(int)
    {
    }
    // The track, the world and the camera it is played with. The world may
    // still have to be built: begin() comes once it is there.
    virtual void prepare() = 0;
    virtual void begin() = 0;
    virtual void stop()
    {
    }
    virtual void advance(float seconds) = 0;
    virtual void layOut(ui::Gui &gui) = 0;
    // A key pressed or let go, a mouse event over the scene: true when used.
    virtual bool key(const InputEvent &)
    {
        return false;
    }
    virtual bool mouse(const InputEvent &)
    {
        return false;
    }
    virtual void letGo() // no key is held any more
    {
    }
    // Does the mouse turn the rider's head now, hidden, its buttons the
    // game's?
    virtual bool aims() const
    {
        return false;
    }
    // Every turn of the window's loop: is it being played now, not held by
    // the menu, a pause or another window? For what makes a sound.
    virtual void playing(bool)
    {
    }
    // Is the track there to be edited, and the hotbar to be used?
    virtual bool edits() const
    {
        return false;
    }
    // For pictures: plays itself for so long.
    virtual void demo(float seconds) = 0;

  protected:
    struct Sight
    {
        Pnt3f eye, forward;
    };
    Sight sight() const; // of the camera as it is now
    // Turns the rider's head (the Train camera) toward a direction, by at
    // most so many degrees.
    void lookAlong(const Pnt3f &way, float most) const;
    // The window's own train and track out of the picture: the game brings
    // its own rails and cars.
    void clearRails() const;
    void hideTrain() const;
    void look(const Pnt3f &eye, const Pnt3f &at) const; // the World camera
    bool solid(const Pnt3f &at) const;
    // In the interface's units; false when it is behind the camera.
    bool onScreen(const ui::Gui &gui, const Pnt3f &at, int &x, int &y) const;

    // The flat island's ground under a pixel; false when none is there.
    bool ground(int x, int y, Pnt3f &at) const;

    static void bigText(ui::Gui &gui, int centre, int y, const std::string &text, int size,
                        ui::Color colour);
    static void hint(ui::Gui &gui, const std::string &text, int fromBottom);
    // The result: a title and lines, "Again (Space)" and "Mini Games". True
    // when it is to be played again (or what else that button says).
    bool result(ui::Gui &gui, const std::string &title, const std::vector<std::string> &lines,
                const std::string &again = "Again (Space)");
    // Arrows and WASD: 0 right, 1 down, 2 left, 3 up; -1 for another key.
    static int wayOf(const InputEvent &e);
    static bool againKey(const InputEvent &e); // Space or Enter pressed

    TrainWindow &m_tw;
};
