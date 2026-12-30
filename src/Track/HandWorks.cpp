/************************************************************************
     File:        HandWorks.cpp

     Comment:     See HandWorks.h.

*************************************************************************/
#include "HandWorks.h"

#include <algorithm>
#include <sstream>

namespace
{
using namespace WorkPlaces;

static_assert(static_cast<int>(HandWorks::CARS) == static_cast<int>(YARDS) &&
                  static_cast<int>(WORKS) - static_cast<int>(OBSTACLES) ==
                      static_cast<int>(HandWorks::CARS),
              "each car waits in a yard of its own, held by a work of its own");
} // namespace

float HandWorks::takes(int work)
{
    static constexpr float kTakes[WORKS] = {0.9f, 8.0f, 6.0f, 3.0f, 2.4f, 2.4f, 3.2f, 3.0f};
    return kTakes[work];
}

float HandWorks::answersIn(int work)
{
    // (the sea gate's by its TideGate; the cars' own at once)
    static constexpr float kAnswers[WORKS] = {2.8f, 1.8f, 5.0f, 7.0f, 8.5f, 0.6f, 0.6f, 0.6f};
    return kAnswers[work];
}

void HandWorks::begin()
{
    *this = HandWorks();
    m_any = true;
    for (int kind = 0; kind < CARS; ++kind)
        m_cars[static_cast<size_t>(kind)] = {kind, kStands};
}

void HandWorks::end()
{
    *this = HandWorks();
}

HandWorks::Turn HandWorks::turn(int work, float seconds)
{
    if (!m_any || work < 0 || work >= WORKS || done(work) || !(seconds > 0.0f))
        return Turn::Nothing;
    Work &it = m_works[static_cast<size_t>(work)];
    it.wound = (std::min)(1.0f, it.wound + seconds / takes(work));
    it.seen = true;
    // (the sum of many small turns)
    if (it.wound > 0.9999f)
        it.wound = 1.0f;
    return it.wound >= 1.0f ? Turn::Done : Turn::Moves;
}

void HandWorks::set(int work, bool done)
{
    if (!m_any || work < 0 || work >= WORKS)
        return;
    Work &it = m_works[static_cast<size_t>(work)];
    it.wound = it.answers = done ? 1.0f : 0.0f;
    // (a car whose hold is back is where that holds it)
    if (!done && work >= OBSTACLES)
        setCar(work - OBSTACLES, false);
}

bool HandWorks::see(int work)
{
    Work &it = m_works[static_cast<size_t>(work)];
    if (!m_any || it.seen)
        return false;
    it.seen = true;
    return true;
}

void HandWorks::answer(int work, float so)
{
    Work &it = m_works[static_cast<size_t>(work)];
    if (so >= 1.0f && it.answers < 1.0f && work < OBSTACLES)
        m_newlyOpen = work;
    it.answers = so;
}

int HandWorks::newlyOpen()
{
    const int which = m_newlyOpen;
    m_newlyOpen = -1;
    return which;
}

int HandWorks::standing(int yard) const
{
    for (int kind = 0; m_any && kind < CARS; ++kind)
        if (car(kind).yard == yard)
            return kind;
    return -1;
}

bool HandWorks::with(int kind) const
{
    return std::find(m_coupled.begin(), m_coupled.end(), kind) != m_coupled.end();
}

bool HandWorks::couple(int kind)
{
    if (!m_any || kind < 0 || kind >= CARS || held(kind) || with(kind))
        return false;
    m_cars[static_cast<size_t>(kind)].yard = -1;
    m_coupled.push_back(kind);
    return true;
}

int HandWorks::uncouple(int yard, float along)
{
    if (m_coupled.empty() || yard < 0 || yard >= YARDS || standing(yard) >= 0)
        return -1;
    const int kind = m_coupled.back();
    m_coupled.pop_back();
    m_cars[static_cast<size_t>(kind)] = {yard, along};
    return kind;
}

void HandWorks::setCar(int kind, bool with)
{
    if (!m_any || kind < 0 || kind >= CARS)
        return;
    m_coupled.erase(std::remove(m_coupled.begin(), m_coupled.end(), kind), m_coupled.end());
    Work &hold = m_works[static_cast<size_t>(OBSTACLES + kind)];
    if (with)
    {
        hold.wound = hold.answers = 1.0f;
        m_cars[static_cast<size_t>(kind)].yard = -1;
        m_coupled.push_back(kind);
        return;
    }
    // (another may have been left in its yard: that one goes home as well)
    if (const int other = standing(kind); other >= 0 && other != kind)
    {
        m_cars[static_cast<size_t>(other)].yard = -1;
        setCar(other, false);
    }
    hold = Work{0.0f, 0.0f, hold.seen};
    m_thrown[static_cast<size_t>(kind)] = false;
    m_cars[static_cast<size_t>(kind)] = {kind, kStands};
}

void HandWorks::advance(float seconds)
{
    if (!m_any)
        return;
    for (int work = 0; work < WORKS; ++work)
    {
        Work &it = m_works[static_cast<size_t>(work)];
        if (it.wound < 1.0f || it.answers >= 1.0f)
            continue;
        if (work != SEA_GATE)
            it.answers = (std::min)(1.0f, it.answers + seconds / answersIn(work));
        if (it.answers >= 1.0f && work < OBSTACLES)
            m_newlyOpen = work;
    }
}

std::string HandWorks::save() const
{
    std::ostringstream text;
    if (!m_any)
        return {};
    text << "works";
    for (const Work &it : m_works)
        text << ' ' << it.wound << ' ' << (it.seen ? 1 : 0);
    text << "\nopenall " << (m_openAll ? 1 : 0) << "\npoints";
    for (const bool over : m_thrown)
        text << ' ' << (over ? 1 : 0);
    text << '\n';
    for (int kind = 0; kind < CARS; ++kind)
        if (car(kind).yard >= 0)
            text << "waits " << kind << ' ' << car(kind).yard << ' ' << car(kind).along << '\n';
    for (const int kind : m_coupled)
        text << "coupled " << kind << '\n';
    return text.str();
}

bool HandWorks::read(const std::string &line)
{
    std::istringstream words(line);
    std::string what;
    words >> what;
    if (what != "works" && what != "openall" && what != "points" && what != "waits" &&
        what != "coupled")
        return false;
    if (!m_any)
        return true;
    if (what == "works")
    {
        float wound = 0.0f;
        int seen = 0;
        for (size_t i = 0; i < m_works.size() && words >> wound >> seen; ++i)
        {
            Work &it = m_works[i];
            it.wound = (std::min)(1.0f, (std::max)(0.0f, wound));
            it.answers = it.wound >= 1.0f ? 1.0f : 0.0f;
            it.seen = seen != 0;
        }
        return true;
    }
    int kind = 0, yard = 0;
    float along = 0.0f;
    if (what == "openall")
        m_openAll = words >> kind && kind != 0;
    else if (what == "points")
        for (size_t i = 0; i < m_thrown.size() && words >> kind; ++i)
            m_thrown[i] = kind != 0;
    else if (what == "waits")
    {
        if (words >> kind >> yard >> along && kind >= 0 && kind < CARS && yard >= 0 &&
            yard < YARDS && along > -kTurnout && along < kTurnout && !with(kind))
        {
            // (two in one place there cannot be: the first stays)
            const int other = standing(yard);
            if (other < 0 || other >= kind)
                m_cars[static_cast<size_t>(kind)] = {yard, along};
        }
    }
    else if (words >> kind && kind >= 0 && kind < CARS)
        couple(kind);
    return true;
}
