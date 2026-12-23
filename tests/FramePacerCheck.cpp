// The frame-rate cap (FramePacer.h, Options > Video Settings > Max FPS): no cap
// never waits; a cap paces frames a period apart on the clock, keeps an
// even pace when a frame is drawn a little late, does not burst to catch up
// after a long frame, does not push the next frame further off when frames are
// drawn early (Windows' WM_PAINT while the window is dragged or resized draws
// at once), and starts afresh when the cap changes. The menu's
// choices and the values read from data/options.txt.
#include "FramePacer.h"

#include <cmath>
#include <cstdio>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

bool near(double a, double b)
{
    return std::fabs(a - b) < 1e-9;
}
} // namespace

int main()
{
    FramePacer pacer;
    expect(pacer.limit() == 0 && pacer.wait(5.0) == 0.0, "no cap: never waits");
    pacer.drew(5.0);
    expect(pacer.wait(5.0) == 0.0, "no cap: not even right after a frame");

    pacer.setLimit(50); // a period of 0.02 s
    expect(pacer.wait(10.0) == 0.0, "the first frame with a cap is drawn at once");
    pacer.drew(10.0);
    expect(near(pacer.wait(10.0), 0.02) && near(pacer.wait(10.015), 0.005),
           "the next one waits for its period");
    expect(pacer.wait(10.02) == 0.0 && pacer.wait(10.5) == 0.0, "then it is due");

    // drawn 3 ms late (the clock woke late): the one after is still due on
    // the even pace, 10.04, not 10.043
    pacer.drew(10.023);
    expect(near(pacer.wait(10.023), 0.017), "a late frame keeps the even pace");

    // a long frame (half a second): no run of frames to catch up
    pacer.drew(10.6);
    expect(near(pacer.wait(10.6), 0.02), "after a long frame, a period from then");

    // drawn early, sixty times in half a second (the window dragged or
    // resized: TrainWindow::refreshCallback draws at once, past the cap):
    // the next frame is never more than a period off, so the loop draws
    // again a period after the drag ends, not seconds later
    pacer.setLimit(30); // a period of 1/30 s
    pacer.drew(30.0);
    bool held = true;
    for (int i = 1; i <= 60; ++i)
    {
        const double t = 30.0 + i * (0.5 / 60.0);
        pacer.drew(t);
        held = held && pacer.wait(t) <= 1.0 / 30.0 + 1e-9;
    }
    expect(held, "frames drawn early do not push the next one further off");
    expect(pacer.wait(30.5 + 1.0 / 30.0) == 0.0, "a period after the drag, the loop draws again");

    // a hundred frames drawn as soon as each is due: a hundred periods
    double now = 20.0;
    pacer.setLimit(120);
    int frames = 0;
    while (now < 21.0 - 1e-9)
    {
        const double wait = pacer.wait(now);
        if (wait > 0.0)
            now += wait;
        else
        {
            pacer.drew(now);
            ++frames;
            now += 0.001; // the frame's cost
        }
    }
    expect(frames == 120, "120 a second at a cap of 120");

    pacer.setLimit(0);
    expect(pacer.limit() == 0 && pacer.wait(21.0) == 0.0, "Display: the cap is off again");
    pacer.setLimit(-5);
    expect(pacer.limit() == 0, "a negative cap is no cap");

    expect(FramePacer::choices().back() == 0 && FramePacer::label(0) == "Display" &&
               FramePacer::label(144) == "144",
           "the menu's choices end with Display");
    expect(FramePacer::valid(120) == 120 && FramePacer::valid(0) == 0 &&
               FramePacer::valid(75) == FramePacer::kDefault &&
               FramePacer::valid(-1) == FramePacer::kDefault,
           "a value from the file is one of the choices, else the default");

    std::printf("%s\n", failures == 0 ? "FramePacerCheck passed" : "FramePacerCheck FAILED");
    return failures == 0 ? 0 : 1;
}
