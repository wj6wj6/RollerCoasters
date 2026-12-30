/************************************************************************
     File:        Showcase.h

     Comment:     The Tech Showcase: the technical document inside the
                  game, to present from. Each page explains one technique
                  in a panel on the right while the world on the left
                  shows it, already at the right place with the right
                  settings; its buttons compare it off and on, or its
                  kinds. What the pages say is ShowcasePages.h.

                  Left and Right (or Page Up and Page Down, as a
                  presenter's remote sends) turn the pages, Up and Down or
                  1 to 9 pick a choice, Home shows the contents, F1 hides
                  the panel, Enter hands the world over to try (Esc comes
                  back), Esc leaves. Dragging the view looks around, and W
                  A S D fly where the page uses the Fly camera.

                  It borrows the world: the track, the settings and the
                  undo history are put away in enter() and come back in
                  leave(). Nothing it changes is saved to data/options.txt.

                  GameMenu shows it as a screen (GameMenu::Screen::Showcase)
                  and asks it to draw; TrainWindow keeps it going.

*************************************************************************/
#pragma once

#include <string>

#include "SceneSettings.h"
#include "ShowcasePages.h"
#include "Track.H"
#include "TrackHistory.h"
#include "Ui/Gui.h"
#include "Utilities/Input.H"

class TrainWindow;

class Showcase
{
  public:
    explicit Showcase(TrainWindow &window) : tw(window)
    {
    }

    // From the title (then leave() goes back to it) or a ride: the contents.
    void enter();
    void leave();
    // Tried enough: the page again, as it was.
    void resume();
    bool active() const
    {
        return m_active;
    }

    // ... and its pages are up, not the world being tried
    bool presenting() const;
    // How much of the window's width the panel takes now, for the camera.
    float covers() const;

    // A page by its number from 0, its scene set up; kContents: the list.
    static constexpr int kContents = -1;
    void go(int page);
    void choose(int choice);
    int page() const
    {
        return m_page;
    }
    int choice() const
    {
        return m_choice;
    }

    // Its screen's keys and its look round the world: true when used.
    bool input(const InputEvent &e);
    // Every frame, once the train has moved: the rides that go round, the
    // stones, the numbers.
    void advance(double now);
    void draw(ui::Gui &gui);

  private:
    void drawContents(ui::Gui &gui);
    void drawPage(ui::Gui &gui);
    void place(const ShowcasePages::Place &place);
    void tryIt(); // the world to play with, from where the page is
    // Why the page's technique is not in the picture, empty when it is.
    std::string lacks(const ShowcasePages::Page &page) const;
    std::string live(ShowcasePages::Live what) const;

    TrainWindow &tw;
    bool m_active = false;
    bool m_fromTitle = false;
    int m_page = kContents;
    int m_choice = 0;
    bool m_viewHasMouse = false; // a drag that began in the view is its to the end
    double m_nextStone = 0.0;
    // Live::Speed: where the train was, when, and the speed shown
    float m_lastU = 0.0f;
    double m_lastTime = -1.0;
    float m_speed = 0.0f;

    // what enter() put away
    SceneSettings m_settings;
    CTrack m_track;
    TrackHistory m_history;
    int m_selected = -1;
    float m_fly[5] = {}; // where the Fly camera was: x, y, z, yaw, pitch
    bool m_hudHidden = false, m_perfShown = false;
};
