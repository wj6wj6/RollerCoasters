/************************************************************************
     File:        JourneyTestMode.h

     Comment:     Light the Archipelago's Event Test Mode: a small panel at the
                  left (F9, "Test Mode..." in the pause menu, --test-mode)
                  with a button for every event, place and state there is to
                  try: the two ages and the old crossings, the scenes, the
                  places to go to at once, the train. Hidden it draws nothing.

                  It only knows what there is to press, by the mouse or the
                  keys (arrows, Enter, Page Up and Down for its four pages),
                  and gives what was; JourneyPlay does it (JourneyEvents.cpp).
                  Each button has a name of its own, which --test-steps takes.

                  No window and no graphics here:
                  tests/JourneyTestModeCheck.cpp.

*************************************************************************/
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ExpeditionPuzzles.h"
#include "Ui/Gui.h"

class JourneyTestMode
{
  public:
    enum class Do : unsigned char
    {
        // the world
        Past,
        Ruined,
        Crossing, // argument: RealmRails::Crossing; whole or broken in turn
        AllBroken,
        AllWhole,
        Sky,   // argument: Sky
        Hour,  // argument: tenths of an hour
        Towns, // 1: all awake, 0: all asleep
        Rays,  // Video Settings > Ray Tracing
        // the scenes
        Opening,
        Flip,
        Arrival,
        Finale,
        Echo,
        StopScene,
        // to go to
        Station,  // argument: stationName()'s
        Tunnel,   // argument: Tunnel
        ToBroken, // argument: RealmRails::Crossing
        // what is worked by hand (argument: WorkPlaces::Work, or Yard for a car)
        ToShut,   // the train before it
        ToHands,  // on foot at what opens it
        Worked,   // done and undone in turn
        ToYard,   // on foot at the car that waits there
        ToPoints, // the train just past the points there
        Coupled,  // with the train and at home in turn
        OpenAll,  // nothing is shut
        // what is found (argument: Expedition::Relic)
        ToRelic,  // a little before it: in the water, or in the air
        Relic,    // taken, and there again, in turn
        ToBell,   // at the rope of the great bell
        BellRung, // the islands remember it, or not
        // the train, and how one is about
        Cars, // argument: 1 to 6
        Summon,
        Steam,
        Ride,
        Foot,
        Drone,
        View
    };
    enum Sky
    {
        CLEAR,
        RAIN,
        MIST,
        AURORA
    };
    enum Tunnel
    {
        MOUTH,
        INSIDE,
        OUTSIDE // in the water beside it
    };
    struct Item
    {
        const char *name;  // for --test-steps
        const char *label; // on its button
        Do what;
        int argument = 0;
    };
    struct Row
    {
        const char *heading; // over it; null: none
        std::vector<Item> items;
    };
    struct Page
    {
        const char *name;
        std::vector<Row> rows;
    };
    static const std::vector<Page> &pages();
    static const Item *find(const std::string &name); // null: none
    static Expedition::Weather weather(int sky);
    // RealmRails::stations()' name for Do::Station's argument.
    static const char *stationName(int which);

    bool opened() const
    {
        return m_open;
    }
    void open(bool opened);
    void turnTo(size_t page) // from 0
    {
        m_page = page < pages().size() ? page : m_page;
    }
    // A key goes down: F9 at any time, the rest while it is open. True when used.
    bool key(int key);

    // How things stand, for the marks on the buttons.
    struct Shown
    {
        std::function<bool(const Item &)> on;  // it is so already
        std::function<bool(const Item &)> can; // it can be pressed
        bool kept = true;                      // the journey is still being saved
    };
    // The button used this frame, or null.
    const Item *layOut(ui::Gui &gui, const Shown &shown);

    static constexpr int kWide = 200; // units
    ui::Rect panel(const ui::Gui &gui) const;

  private:
    bool m_open = false, m_pressed = false; // (Enter)
    size_t m_page = 0;
    int m_row = -1, m_column = 0; // where the keys are; row -1: the pages' names
    bool m_byKeys = false;        // ... and since when they are used it is shown
};
