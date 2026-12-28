// Plays Track Rush (TrackRun) without a window: no lane runs into the rock anywhere on the way
// round, every row leaves a way through that can be reached from the one before, who takes it is
// never hit and gets faster, who does nothing loses three hearts and then the run, one press is
// one lane, a lap gives a heart back, and the frame rate changes nothing.
#include "CanyonShape.h"
#include "TrackRun.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Expect.h"

namespace
{
constexpr float kFrame = 1.0f / 60.0f;

int blockedIn(const TrackRun::Row &row)
{
    int count = 0;
    for (const auto &lane : row.blocked)
        for (const bool blocked : lane)
            count += blocked ? 1 : 0;
    return count;
}

void checkRock()
{
    int hits = 0;
    for (int lane = 0; lane < TrackRun::kLanes; ++lane)
        for (int level = 0; level < TrackRun::kLevels; ++level)
            for (float along = 6.0f; along < 12.0f; along += 0.004f)
            {
                const Pnt3f at = TrackRun::middleOf(along, {lane, level});
                for (const float y : {-1.4f, 0.0f, 2.2f})
                    hits += CanyonShape::rockAt(at.x, at.y + y, at.z) ? 1 : 0;
            }
    expect(hits == 0, "no lane, low or high, has rock in it all the way round");
}

void checkRows()
{
    bool open = true, reach = true, some = true;
    int rows = 0;
    for (unsigned int seed = 1; seed <= 5; ++seed)
    {
        TrackRun run(seed);
        float seen = 0.0f;
        TrackRun::Cell last;
        while (run.laps() < 3 && !run.over())
        {
            run.pilot();
            run.advance(kFrame);
            for (const TrackRun::Row &row : run.rows())
            {
                if (row.along <= seen)
                    continue;
                if (seen > 0.0f)
                {
                    open = open && !row.blocked[row.open.lane][row.open.level];
                    reach = reach && std::abs(row.open.lane - last.lane) <= 1;
                    some = some && blockedIn(row) > 0;
                    ++rows;
                }
                seen = row.along;
                last = row.open;
            }
        }
        expect(run.laps() == 3 && run.hearts() == TrackRun::kHearts && run.sinceHit() > 900.0f,
               "who takes the open places is never hit in three laps");
        expect(run.speed() > 35.0f && run.crystalsTaken() > 50, "and is fast by then");
    }
    std::printf("%d rows\n", rows);
    expect(rows > 100 && open && reach && some,
           "every row has blocks, and a way through at most one lane from the last");
}

void checkHands()
{
    TrackRun run(1);
    int hearts = run.hearts();
    bool oneByOne = true;
    while (!run.over() && run.seconds() < 120.0f)
    {
        run.advance(kFrame);
        oneByOne = oneByOne && run.hearts() >= hearts - 1;
        hearts = run.hearts();
    }
    std::printf("hands off: over after %.1f s\n", run.seconds());
    expect(run.over() && oneByOne && run.seconds() > 8.0f && run.seconds() < 60.0f,
           "who does nothing loses the hearts one at a time, and then the run");
    const int score = run.score();
    run.turn(1);
    for (int i = 0; i < 60; ++i)
        run.advance(kFrame);
    expect(!run.wreck().empty() && run.score() == score && run.since() > 0.9f,
           "the train lies about, and nothing more counts");
}

void checkMoves()
{
    TrackRun run(1);
    run.turn(-1);
    run.climb(1);
    expect(run.cell().lane == 0 && run.cell().level == 1, "one press, one lane");
    run.turn(-1);
    run.climb(1);
    expect(run.cell().lane == 0 && run.cell().level == 1, "and none past the last");
    for (int i = 0; i < 48; ++i)
        run.advance(kFrame);
    const Pnt3f head = run.at(run.lastPlace());
    const float across = std::hypot(head.x, head.z);
    // (the curve ends up to two points behind the open end)
    const Pnt3f lane = TrackRun::route(run.headAlong(), -TrackRun::kLaneWide);
    std::printf("after 0.8 s %.2f units from the lane\n",
                std::fabs(across - std::hypot(lane.x, lane.z)));
    expect(std::fabs(across - std::hypot(lane.x, lane.z)) < 1.5f,
           "the finished rails are in it 0.8 s later");
}

void checkFrames()
{
    // the same presses at the same times, at two frame rates
    int scores[2] = {};
    const float frames[2] = {1.0f / 120.0f, 1.0f / 30.0f};
    for (int k = 0; k < 2; ++k)
    {
        TrackRun run(3);
        for (int tick = 0; tick < 40 && !run.over(); ++tick) // half seconds
        {
            run.pilot();
            const int each = k == 0 ? 60 : 15;
            for (int i = 0; i < each; ++i)
                run.advance(frames[k]);
        }
        scores[k] = run.score();
    }
    std::printf("scores %d and %d\n", scores[0], scores[1]);
    expect(std::abs(scores[0] - scores[1]) <= 3, "30 and 120 frames a second play alike");
}

void checkLap()
{
    // hit once, then careful: the lap gives the heart back
    TrackRun run(2);
    while (run.hearts() == TrackRun::kHearts && run.seconds() < 60.0f)
        run.advance(kFrame);
    const bool hit = run.hearts() == TrackRun::kHearts - 1;
    while (run.laps() < 1 && !run.over())
    {
        run.pilot();
        run.advance(kFrame);
    }
    expect(hit && run.hearts() == TrackRun::kHearts, "a lap gives a heart back");
}
} // namespace

int main()
{
    checkRock();
    checkRows();
    checkHands();
    checkMoves();
    checkFrames();
    checkLap();
    return failures == 0 ? 0 : 1;
}
