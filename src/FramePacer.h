/************************************************************************
     File:        FramePacer.h

     Comment:     The frame-rate cap (Options > Video Settings > Max FPS,
                  saved in data/options.txt as maxFps). While the train
                  runs or Lighting: Shader keeps the water, clouds and
                  plants moving, the
                  loop (TrainWindow::run) would otherwise draw a frame
                  every time the screen can show one; with a cap it waits
                  until the next frame is due. 0 is no cap: the screen's
                  rate (vsync) sets the pace, as before.

                  Pure arithmetic on the clock's seconds, so it is tested
                  without a window (tests/FramePacerCheck.cpp).

*************************************************************************/
#pragma once

#include <string>
#include <vector>

class FramePacer
{
  public:
    // The caps the menu cycles through, 0 (the display's rate) last.
    static const std::vector<int> &choices();
    // "60", ..., "Display": as the menu shows them.
    static std::string label(int fps);
    // A cap read from the file: one of choices(), else kDefault.
    static int valid(int fps);
    static constexpr int kDefault = 60;

    // fps: 0 for no cap. Changing it starts the pace afresh.
    void setLimit(int fps);
    int limit() const
    {
        return m_fps;
    }

    // Seconds until the next frame may be drawn, 0 when it may now.
    double wait(double now) const;
    // A frame was drawn at `now`: the next is due a period after the one
    // before (an even pace), or a period after now when it fell behind
    // by more than a period (no burst to catch up) or was drawn before it
    // was due (a redraw while the window is dragged: no pushing it off).
    void drew(double now);

  private:
    int m_fps = 0;
    double m_next = 0.0; // when the next frame is due
};
