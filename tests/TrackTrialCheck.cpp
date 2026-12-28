// Plays the track trials (TrialGame) without a window: every trial can be won with all three
// stars, no first draft can, and each way a ride can go wrong does so on the track made for it
// (too slow, over a crest too fast, a dip too sharp, a bend too tight, the rock). Also what may
// be edited, the whole circuit once all are passed, the records as text, and that the canyon's
// blocks leave the winning tracks free.
#include "CanyonShape.h"
#include "LandWorld.h"
#include "RidePhysics.h"
#include "TrainModel.h"
#include "TrialGame.h"
#include "TrialProps.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "Expect.h"

namespace
{
using Phase = TrialGame::Phase;
using RidePhysics::Outcome;

const char *nameOf(Outcome outcome)
{
    static const char *const kNames[] = {"riding",  "arrived", "rolled back", "flew",
                                         "crushed", "tipped",  "hit the rock"};
    return kNames[static_cast<int>(outcome)];
}

// Lays `points` as the trial's stretch.
void lay(TrialGame &game, CTrack &track, const std::vector<ControlPoint> &points)
{
    const auto first = track.points.begin() + game.firstPoint();
    track.points.erase(first, first + game.pointCount(track));
    track.points.insert(track.points.begin() + game.firstPoint(), points.begin(), points.end());
    game.look(track);
}

// Launches it and waits until it is decided.
Outcome ride(TrialGame &game, CTrack &track, float frame = 1.0f / 60.0f)
{
    game.launch(track);
    for (int i = 0; i < 6000 && game.riding(); ++i)
        game.advance(frame, track);
    return game.ride().outcome();
}

void checkTrials(TrialGame &game, CTrack &track)
{
    for (int n = 0; n < TrialGame::kTrials; ++n)
    {
        const TrialGame::Trial &trial = TrialGame::trial(n);
        std::printf("-- %d. %s\n", n + 1, trial.name);
        game.enter(n, track);
        expect(game.building() && game.blocked(), "its first draft runs into the rock");
        expect(ride(game, track) == Outcome::HitRock && game.phase() == Phase::Failed &&
                   !game.record(n).passed && !game.wreck().empty(),
               "and the train with it: no star, the cars lie about");
        game.rebuild(track);
        expect(game.building() && game.wreck().empty() && game.hasTrace(),
               "back to building: the train is whole, how it went still shows");

        lay(game, track, TrialGame::solution(n));
        expect(!game.blocked() && game.pointCount(track) <= trial.maxPoints, "a way through");
        const Outcome outcome = ride(game, track);
        std::printf("   %s: %.0f long (star at %.0f), top speed %.0f, at most %.1f g, %d of %zu "
                    "crystals\n",
                    nameOf(outcome), static_cast<double>(game.length()),
                    static_cast<double>(trial.par), static_cast<double>(game.ride().topSpeed()),
                    static_cast<double>(game.ride().heaviest()), game.crystalsTaken(),
                    game.crystals().size());
        expect(outcome == Outcome::Arrived && game.phase() == Phase::Passed &&
                   game.record(n).stars() == 3 && game.earnedShort() && game.earnedCrystals(),
               "it is passed with three stars");
        const float wait = TrialGame::stationParameter(track, (n + 1) % TrialGame::kTrials);
        for (int i = 0; i < 900; ++i)
            game.advance(1.0f / 60.0f, track);
        const float gap = std::fabs(track.trainU - wait);
        const float period = static_cast<float>(track.points.size());
        expect(std::fmin(gap, period - gap) < 0.05f, "and stops in the next station");
    }
}

// The same track rides the same way whatever the frame rate.
void checkFrameRate(TrialGame &game, CTrack &track)
{
    game.enter(2, track);
    lay(game, track, TrialGame::solution(2));
    float seconds[2] = {}, speed[2] = {};
    for (int i = 0; i < 2; ++i)
    {
        game.rebuild(track);
        expect(ride(game, track, i == 0 ? 1.0f / 144.0f : 1.0f / 21.0f) == Outcome::Arrived,
               i == 0 ? "at 144 frames a second it arrives" : "and at 21");
        seconds[i] = game.ride().seconds();
        speed[i] = game.ride().speed();
    }
    expect(std::fabs(seconds[0] - seconds[1]) < 1.0e-3f && std::fabs(speed[0] - speed[1]) < 1.0e-3f,
           "after the same time, at the same speed");
}

// A ride over a track of its own, away from the canyon, launched at `speed`.
Outcome rideOver(const std::vector<Pnt3f> &points, float speed, RidePhysics::Ride &out)
{
    CTrack track;
    track.points.clear();
    for (const Pnt3f &p : points)
        track.points.emplace_back(p);
    RidePhysics::Course course = RidePhysics::courseOf(track, TRACK_SPLINE_BSPLINE, 2.0f,
                                                       static_cast<float>(points.size()) - 3.0f);
    course.launched = 1.0f;
    course.finish = course.length() - 1.0f;
    out.begin(course, speed, 3, 4.0f);
    for (int i = 0; i < 6000 && out.outcome() == Outcome::Riding; ++i)
        out.advance(1.0f / 60.0f);
    return out.outcome();
}

void checkPhysics()
{
    std::printf("-- the physics\n");
    const auto level = [](float bend, float height, bool sideways) {
        std::vector<Pnt3f> points;
        for (int i = 0; i < 16; ++i)
        {
            // straight along x, with one hump, dip or corner in the middle
            const float t = static_cast<float>(i) - 7.5f;
            const float off = height * std::exp(-t * t / bend);
            points.emplace_back(static_cast<float>(i) * 12.0f, sideways ? 50.0f : 50.0f + off,
                                sideways ? off : 0.0f);
        }
        return points;
    };
    RidePhysics::Ride ride;
    expect(rideOver(level(4.0f, 0.0f, false), 30.0f, ride) == Outcome::Arrived &&
               ride.speed() < 30.0f && ride.speed() > 20.0f,
           "on the level it arrives, a little slower");
    // 20 a second reaches v^2 / 2g = 10 up, less what the wheels and the air take
    expect(rideOver(level(8.0f, 8.0f, false), 20.0f, ride) == Outcome::Arrived,
           "a hill lower than its speed is worth it climbs");
    expect(rideOver(level(8.0f, 16.0f, false), 20.0f, ride) == Outcome::RolledBack,
           "a higher one it rolls back from");
    expect(rideOver(level(2.0f, 16.0f, false), 55.0f, ride) == Outcome::Flew &&
               ride.vertical() < RidePhysics::kLightest,
           "over a sharp crest too fast it flies off");
    // straight down from the start, so there is no crest to fly off, and up again
    std::vector<Pnt3f> dip;
    for (int i = 0; i < 16; ++i)
        dip.emplace_back(static_cast<float>(i) * 12.0f,
                         20.0f + 9.0f * std::fabs(static_cast<float>(i) - 7.5f), 0.0f);
    expect(rideOver(dip, 20.0f, ride) == Outcome::Crushed &&
               ride.vertical() > RidePhysics::kHeaviest,
           "a sharp dip crushes it");
    ride.begin(RidePhysics::Course(), 30.0f, 3, 4.0f);
    ride.advance(1.0f);
    expect(ride.outcome() == Outcome::RolledBack, "without a track there is no ride");
    expect(rideOver(level(2.0f, 24.0f, true), 45.0f, ride) == Outcome::Tipped &&
               std::fabs(ride.lateral()) > RidePhysics::kSideways,
           "in a tight bend it tips over");
    // what it had at the top is what it has at the bottom, less the losses
    std::vector<Pnt3f> drop;
    for (int i = 0; i < 16; ++i)
        drop.emplace_back(static_cast<float>(i) * 14.0f,
                          60.0f - 40.0f / (1.0f + std::exp(-(static_cast<float>(i) - 7.5f))), 0.0f);
    expect(rideOver(drop, 10.0f, ride) == Outcome::Arrived, "down a long drop");
    const float free = std::sqrt(10.0f * 10.0f + 2.0f * RidePhysics::kGravity * 40.0f);
    std::printf("   %.1f at the foot of it, %.1f without friction\n",
                static_cast<double>(ride.topSpeed()), static_cast<double>(free));
    expect(ride.topSpeed() < free && ride.topSpeed() > 0.85f * free,
           "the height becomes speed, less the friction");
}

void checkRules(TrialGame &game, CTrack &track)
{
    std::printf("-- what may be edited\n");
    TrialGame fresh;
    fresh.enter(0, track);
    const int first = fresh.firstPoint(), count = fresh.pointCount(track);
    int movable = 0;
    for (int i = 0; i < static_cast<int>(track.points.size()); ++i)
        movable += fresh.movable(track, i) ? 1 : 0;
    expect(movable == count && fresh.movable(track, first) && !fresh.movable(track, first - 1) &&
               !fresh.movable(track, first + count),
           "only the points between the two stations");
    std::string why;
    expect(!fresh.mayInsert(track, first - 1, why) && !why.empty(), "none is put into a station");
    int added = 0;
    while (fresh.mayInsert(track, first + 1, why) && added < 20)
    {
        const Pnt3f a = track.points[static_cast<size_t>(first)].pos;
        const Pnt3f b = track.points[static_cast<size_t>(first) + 1].pos;
        track.points.insert(track.points.begin() + first + 1,
                            ControlPoint(Pnt3f((a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2)));
        ++added;
    }
    expect(fresh.pointCount(track) == TrialGame::trial(0).maxPoints, "nor more than there are");
    while (fresh.mayRemove(track, first, why))
        track.points.erase(track.points.begin() + first);
    expect(fresh.pointCount(track) == TrialGame::kMinPoints && !why.empty(),
           "nor are the last two taken away");
    const Pnt3f deep = fresh.held(Pnt3f(140.0f, -50.0f, 80.0f));
    const Pnt3f away = fresh.held(Pnt3f(-900.0f, 30.0f, -900.0f));
    expect(deep.y > 0.0f, "a point stays above the ground");
    const float out = std::sqrt(away.x * away.x + away.z * away.z);
    expect(out <= CanyonShape::kOuterRadius + 1.0f, "and in the canyon");

    // a point laid as near the next station's first one as it goes is not taken for it
    fresh.enter(0, track);
    const float whole = fresh.length();
    const Pnt3f next = TrialGame::stationPosition(1), way = TrialGame::stationForward(1);
    const Pnt3f entrance(next.x - way.x * 18.0f, next.y, next.z - way.z * 18.0f);
    const Pnt3f nearest = fresh.held(entrance);
    expect(std::hypot(nearest.x - entrance.x, nearest.y - entrance.y, nearest.z - entrance.z) >
               0.5f,
           "nor in a station");
    track.points[static_cast<size_t>(first)].pos = entrance; // (were it there all the same)
    fresh.look(track);
    expect(TrialGame::stationParameter(track, 1) ==
                   static_cast<float>(first + fresh.pointCount(track)) + 1.0f &&
               fresh.length() > whole,
           "the trial still ends at the station");

    std::printf("-- the records\n");
    const std::string text = game.write();
    TrialGame other;
    other.read(text);
    bool same = true;
    for (int n = 0; n < TrialGame::kTrials; ++n)
    {
        const std::vector<ControlPoint> &a = game.record(n).points, &b = other.record(n).points;
        same = same && !a.empty() && a.size() == b.size();
        for (size_t i = 0; same && i < a.size(); ++i)
            same = std::fabs(a[i].pos.x - b[i].pos.x) < 0.01f &&
                   std::fabs(a[i].pos.y - b[i].pos.y) < 0.01f &&
                   std::fabs(a[i].pos.z - b[i].pos.z) < 0.01f;
    }
    expect(same && other.stars() == 18 && other.lapOpen(),
           "are the same after they are written and read");
    other = TrialGame();
    other.read("nonsense\n9 1 1 1 0\n1 1 1 1 99 4 5\n2 1 1 1 2 nan inf 7 8 9 1\n3 1 0 1 0\n");
    expect(other.stars() == 0, "what makes no sense is left out");
}

void checkLap(TrialGame &game, CTrack &track)
{
    std::printf("-- the whole circuit\n");
    expect(game.stars() == 18 && game.lapOpen(), "opens with the last trial");
    game.enter(0, track);
    for (int n = 0; n < TrialGame::kTrials; ++n) // (the rules' check laid another)
    {
        game.enter(n, track);
        lay(game, track, TrialGame::solution(n));
    }
    game.enter(0, track);
    game.launchLap(track);
    int last = -1, stations = 0;
    float seconds = 0.0f;
    for (; seconds < 240.0f && game.riding(); seconds += 1.0f / 60.0f)
    {
        game.advance(1.0f / 60.0f, track);
        if (game.section() != last)
        {
            last = game.section();
            ++stations;
        }
    }
    std::printf("   %.0f seconds, %s\n", static_cast<double>(seconds),
                nameOf(game.ride().outcome()));
    expect(game.phase() == Phase::LapDone && stations == TrialGame::kTrials,
           "is ridden through all six stations");
    game.rebuild(track);

    // the second stretch spoilt after it was passed: the lap ends there
    game.enter(1, track);
    lay(game, track, TrialGame::draft(1));
    game.enter(0, track);
    expect(game.lapOpen(), "a passed trial stays passed");
    game.launchLap(track);
    for (int i = 0; i < 6000 && game.riding(); ++i)
        game.advance(1.0f / 60.0f, track);
    expect(game.phase() == Phase::Failed && game.onLap() && game.number() == 0 &&
               game.section() == 1,
           "a lap that fails says where");
    game.enter(1, track);
    lay(game, track, TrialGame::solution(1));
    game.enter(0, track);
    game.launch(track);
    expect(!game.onLap(), "one trial is no lap");
    game.rebuild(track);

    // The canyon's blocks as they are built: none is where the train goes, and the rock the
    // ride is judged by is there to be seen.
    LandWorld world;
    std::vector<LandWorld::PackedChunk> chunks;
    while (!world.takePacked(WorldKind::Canyon, 1.0f, chunks))
    {
    }
    const auto solid = [&world](const Pnt3f &p) {
        return world.solidAt(WorldKind::Canyon, p.x, p.y, p.z);
    };
    int places = 0, touched = 0, rock = 0, unseen = 0;
    for (int n = 0; n < TrialGame::kTrials; ++n)
    {
        game.enter(n, track);
        for (const RidePhysics::Sample &s : game.course().samples)
            for (const float across : {-12.0f, -1.6f, 0.0f, 1.6f, 12.0f})
                for (const float up : {-6.0f, 1.0f, 4.5f, 12.0f})
                {
                    const Pnt3f p(s.position.x + s.side.x * across + s.up.x * up,
                                  s.position.y + s.side.y * across + s.up.y * up,
                                  s.position.z + s.side.z * across + s.up.z * up);
                    if (std::fabs(across) < 2.0f && up > 0.0f && up < 5.0f)
                    {
                        ++places;
                        touched += solid(p) ? 1 : 0;
                    }
                    if (CanyonShape::rockAt(p.x, p.y, p.z))
                    {
                        ++rock;
                        unseen += solid(p) ? 0 : 1;
                    }
                }
    }
    std::printf(
        "   %d of %d places in the train's way have a block, %d of %d with rock have none\n",
        touched, places, unseen, rock);
    expect(places > 10000 && touched == 0, "nothing in the canyon is in the train's way");
    expect(rock > 1000 && unseen == 0, "and rock is where the ride finds it");
}

void checkProps(TrialGame &game, CTrack &track)
{
    std::printf("-- what is drawn with it\n");
    game.enter(0, track);
    const std::vector<float> none(game.crystals().size(), -1.0f);
    const size_t before = TrialProps::boxes(game, 1.0f, none).size();
    expect(before > 2 * game.crystals().size(), "the crystals and the finish");
    lay(game, track, TrialGame::draft(0));
    ride(game, track);
    game.advance(0.1f, track);
    expect(TrialProps::boxes(game, 1.0f, none).size() > before, "dust where the train hit");
    bool finite = true;
    for (const TrainModel::Prop &prop : TrialProps::boxes(game, 1.0f, none))
        for (const float value : prop.model)
            finite = finite && std::isfinite(value);
    expect(finite, "every box is somewhere");
}
} // namespace

int main()
{
    CTrack track;
    TrialGame game;
    expect(!game.lapOpen(), "the whole circuit waits for the trials");
    checkTrials(game, track);
    checkFrameRate(game, track);
    checkPhysics();
    checkRules(game, track);
    checkLap(game, track);
    checkProps(game, track);
    if (failures > 0)
        std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
