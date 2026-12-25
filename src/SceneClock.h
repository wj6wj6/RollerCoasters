/************************************************************************
     File:        SceneClock.h

     Comment:     The scene's own time (seconds since it began): the sea,
                  the clouds, the rain, the animals and the smoke all move
                  by it. It follows the real clock, except while it is
                  frozen (T, or World > Freeze Time), as a block game's
                  /tick freeze: then it stands still, and goes on from the
                  same moment afterwards, so nothing jumps.

                  What must go on while the scene is frozen (the cameras,
                  what eases after a setting changes) uses real() instead.

                  Pure arithmetic on the clock's seconds, so it is tested
                  without a window (tests/SceneClockCheck.cpp).

*************************************************************************/
#pragma once

class SceneClock
{
  public:
    explicit SceneClock(double now) : m_start(now)
    {
    }

    // Stops at `now` or goes on from there; nothing when already so.
    void setFrozen(bool frozen, double now)
    {
        if (frozen == m_frozen)
            return;
        if (frozen)
            m_frozenAt = now;
        else
            m_missed += now - m_frozenAt;
        m_frozen = frozen;
    }
    bool frozen() const
    {
        return m_frozen;
    }

    // The scene's time, and the time since the start with nothing left out.
    double scene(double now) const
    {
        return (m_frozen ? m_frozenAt : now) - m_start - m_missed;
    }
    double real(double now) const
    {
        return now - m_start;
    }

  private:
    double m_start;
    double m_missed = 0.0;   // how long it has been frozen before now
    double m_frozenAt = 0.0; // when it stopped, while frozen
    bool m_frozen = false;
};
