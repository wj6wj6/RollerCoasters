/************************************************************************
     File:        HandWorks.h

     Comment:     What one does with one's own hands on the expedition
                  (docs/adr/0048): the five places where the old line is shut
                  until somebody on foot has worked its lever, crank, wheel or
                  fire, and the three cars that stand in the yards of the old
                  stations until they are freed, the points thrown and the
                  engine backed on to them.

                  Only the rules, without the rails under them (JourneyGame),
                  the things themselves (MachineShapes) or the keys
                  (JourneyWorks.cpp). Where each is: WorkPlaces.

                  Nothing here is ever lost: a work half done stays half done,
                  one that is done stays done, and none of them asks for
                  anything the player has not from the start.

*************************************************************************/
#pragma once

#include <array>
#include <string>
#include <vector>

#include "WorkPlaces.h"

class HandWorks
{
  public:
    // The special cars; each waits in the yard of that number.
    enum CarKind
    {
        WORKS_CAR, // its mast carries the drone's signal further
        TENDER,    // more coal and water: more steam, and it pulls uphill
        VIEW_CAR,  // a dome of glass: a seat, and it shows what is hidden
        CARS
    };

    // In the ruins of an expedition there are all of them, undone; elsewhere
    // (the Past, the first journeys) there are none, and nothing is shut.
    void begin();
    void end();
    bool any() const
    {
        return m_any;
    }

    // How long the hands take, and what they set off.
    static float takes(int work);     // seconds
    static float answersIn(int work); // seconds
    enum class Turn
    {
        Nothing, // done already, or there is nothing
        Moves,
        Done // this moment
    };
    // The hands were on it for so long.
    Turn turn(int work, float seconds);
    float wound(int work) const // by the hands, 0 to 1
    {
        return m_works[static_cast<size_t>(work)].wound;
    }
    bool done(int work) const
    {
        return wound(work) >= 1.0f;
    }
    // How much of what it sets off has happened, 0 to 1: lamps come on, the
    // gate moves. (The sea gate's is its TideGate: answer().)
    float answers(int work) const
    {
        return m_works[static_cast<size_t>(work)].answers;
    }
    void answer(int work, float so);
    // May a train go through?
    bool open(int work) const
    {
        return !m_any || m_openAll || answers(work) >= 1.0f;
    }
    // At once, for who tries things out, or because the journey is past it.
    void set(int work, bool done);
    // The sandbox's: every one of the five stands open, whatever was done.
    void setOpenAll(bool on)
    {
        m_openAll = on;
    }
    bool openAll() const
    {
        return m_openAll;
    }
    // The map has only those one has come across.
    bool seen(int work) const
    {
        return m_works[static_cast<size_t>(work)].seen;
    }
    bool see(int work); // true: for the first time
    // The one that has just opened, once; -1: none.
    int newlyOpen();

    // The points of a yard's siding, thrown to it.
    bool thrown(int yard) const
    {
        return m_thrown[static_cast<size_t>(yard)];
    }
    void throwPoints(int yard, bool over)
    {
        m_thrown[static_cast<size_t>(yard)] = over;
    }

    // The cars: each stands in a yard, or goes with the train.
    struct Car
    {
        int yard = -1;      // -1: with the train
        float along = 0.0f; // of its middle, on that siding (WorkPlaces::onSpur())
    };
    const Car &car(int kind) const
    {
        return m_cars[static_cast<size_t>(kind)];
    }
    // Is it held still where it has always been?
    bool held(int kind) const
    {
        return !done(WorkPlaces::OBSTACLES + kind);
    }
    int standing(int yard) const; // the car in that yard; -1: none
    // Those with the train, the one behind the engine first.
    const std::vector<int> &coupled() const
    {
        return m_coupled;
    }
    bool with(int kind) const;
    bool couple(int kind); // false: it is held, or with the train already
    // The last of them stays behind there. -1: no car of these, or one is there.
    int uncouple(int yard, float along);
    // As on the first day, or freed and with the train, for who tries it out.
    void setCar(int kind, bool with);

    void advance(float seconds);

    // As lines of text; read() is false for what it does not know. A journey
    // from before there were any has none: what() it is past it gets by set().
    std::string save() const;
    bool read(const std::string &line);

  private:
    struct Work
    {
        float wound = 0.0f, answers = 0.0f;
        bool seen = false;
    };
    bool m_any = false, m_openAll = false;
    std::array<Work, WorkPlaces::WORKS> m_works;
    std::array<bool, WorkPlaces::YARDS> m_thrown = {};
    std::array<Car, CARS> m_cars;
    std::vector<int> m_coupled;
    int m_newlyOpen = -1;
};
