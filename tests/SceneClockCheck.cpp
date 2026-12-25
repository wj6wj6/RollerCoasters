// The scene's clock (SceneClock.h, World > Freeze Time): it follows the real
// clock, stands still while frozen however long that is, goes on from the
// same moment without a jump, also when frozen several times, and asking for
// what it already does changes nothing. The real time never stops.
#include "SceneClock.h"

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

bool same(double a, double b)
{
    return std::fabs(a - b) < 1e-9;
}
} // namespace

int main()
{
    SceneClock clock(100.0);
    expect(!clock.frozen() && same(clock.scene(100.0), 0.0) && same(clock.scene(103.0), 3.0),
           "it starts at 0 and follows the real clock");

    clock.setFrozen(true, 105.0);
    expect(clock.frozen() && same(clock.scene(105.0), 5.0) && same(clock.scene(900.0), 5.0),
           "frozen, it stands still");
    expect(same(clock.real(900.0), 800.0), "the real time goes on meanwhile");
    clock.setFrozen(true, 500.0);
    expect(same(clock.scene(900.0), 5.0), "freezing it again changes nothing");

    clock.setFrozen(false, 1000.0);
    expect(!clock.frozen() && same(clock.scene(1000.0), 5.0) && same(clock.scene(1001.5), 6.5),
           "it goes on from the moment it stopped");
    clock.setFrozen(false, 1001.0);
    expect(same(clock.scene(1001.5), 6.5), "letting it go on again changes nothing");

    clock.setFrozen(true, 1002.0);
    clock.setFrozen(false, 1010.0);
    expect(same(clock.scene(1011.0), 8.0), "a second freeze leaves out its own time too");
    expect(same(clock.real(1011.0), 911.0), "the real time left nothing out");

    return failures == 0 ? 0 : 1;
}
