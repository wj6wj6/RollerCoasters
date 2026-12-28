// Coaster Race without a window. The courses: closed and smooth, clear of themselves and of the
// canyon's rock, with orange stretches that leave time to let go. The rules: letting go in the
// orange is always safe, five kinds of players come in where they should against each of the three
// computers, never pressing is last, holding on through everything flies off (not on Easy) and
// still gets round. The cup, the records and the ghost, the scene's boxes and the sound.
#include "CanyonShape.h"
#include "RaceGame.h"
#include "RaceScene.h"
#include "RaceSound.h"
#include "TourAudio.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Expect.h"

namespace
{
constexpr float kFrame = 1.0f / 60.0f;
using Level = RaceGame::Level;

float apart(const Pnt3f &a, const Pnt3f &b)
{
    return std::hypot(std::hypot(a.x - b.x, a.y - b.y), a.z - b.z);
}

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

std::array<RaceTrack, RaceTrack::kCourses> &tracks()
{
    static std::array<RaceTrack, RaceTrack::kCourses> all;
    if (all[0].empty())
        for (int i = 0; i < RaceTrack::kCourses; ++i)
            all[static_cast<size_t>(i)].build(RaceTrack::course(i));
    return all;
}

// What every course has to be, the player's own too.
bool sound(const RaceTrack &track)
{
    const Pnt3f begin = track.place(0.0f).at, end = track.place(track.length()).at;
    bool good = track.length() > 50.0f && apart(begin, end) < 0.1f;
    RaceTrack::Place last = track.place(-1.0f);
    for (float s = 0.0f; s < track.length(); s += 1.0f)
    {
        const RaceTrack::Place p = track.place(s);
        const float step = apart(last.at, p.at);
        good = good && std::isfinite(p.at.x + p.at.y + p.at.z) && step > 0.4f && step < 1.6f &&
               std::fabs(dot(p.forward, p.up)) < 0.05f && std::fabs(dot(p.side, p.up)) < 0.05f &&
               std::fabs(dot(p.up, p.up) - 1.0f) < 0.05f && dot(p.up, last.up) > 0.8f &&
               p.limit > 5.0f && p.safe <= p.limit + 0.1f;
        last = p;
    }
    return good;
}

void checkCourses()
{
    for (const RaceTrack &track : tracks())
    {
        const RaceTrack::Course &course = track.is();
        float itself = 1000.0f, orange = 0.0f, shortest = 1000.0f, gap = 1000.0f;
        // where it crosses itself, one is well over the other
        std::vector<Pnt3f> way;
        for (float s = 0.0f; s < track.length(); s += 4.0f)
            way.push_back(track.place(s).at);
        const size_t n = way.size();
        for (size_t a = 0; a < n; ++a)
            for (size_t b = a + 20; b < n && b + 20 < n + a; ++b)
                if (std::hypot(way[a].x - way[b].x, way[a].z - way[b].z) < 14.0f)
                    itself = (std::min)(itself, std::fabs(way[a].y - way[b].y));
        for (size_t i = 0; i < track.zones().size(); ++i)
        {
            const RaceTrack::Zone &zone = track.zones()[i];
            const RaceTrack::Zone &next = track.zones()[(i + 1) % track.zones().size()];
            orange += zone.to - zone.from;
            shortest = (std::min)(shortest, zone.to - zone.from);
            gap = (std::min)(gap, track.wrapped(next.from - zone.to));
        }
        std::printf("  %s: %.0f long, %d laps, y %.0f to %.0f, %zu orange (%.0f%%, shortest %.0f, "
                    "gap %.0f), over itself %.0f\n",
                    course.name, static_cast<double>(track.length()), course.laps,
                    static_cast<double>(track.lowest()), static_cast<double>(track.highest()),
                    track.zones().size(), static_cast<double>(100.0f * orange / track.length()),
                    static_cast<double>(shortest), static_cast<double>(gap),
                    static_cast<double>(itself));
        expect(sound(track), "a course is closed and smooth");
        expect(itself > 12.0f, "... and clear of itself where it crosses");
        expect(track.zones().size() >= 3 && orange > 0.1f * track.length() &&
                   orange < 0.5f * track.length() && shortest >= 12.0f && gap >= 15.0f,
               "... with orange stretches, not all the way");
        expect(track.highest() - track.lowest() > 20.0f, "... and hills to speak of");
        expect(course.medals[0] < course.medals[1] && course.medals[1] < course.medals[2],
               "... and three medals");
        if (course.world != WorldKind::Canyon)
            continue;
        // (a corner of the outermost cart may brush a ledge)
        int rock = 0, middle = 0, seen = 0;
        for (float s = 0.0f; s < track.length(); s += 2.0f)
        {
            const RaceTrack::Place p = track.place(s);
            for (float x = -4.8f; x < 4.9f; x += 1.2f)
                for (float y = 0.6f; y < 5.0f; y += 1.4f)
                {
                    ++seen;
                    const bool hit = CanyonShape::rockAt(p.at.x + p.side.x * x + p.up.x * y,
                                                         p.at.y + p.side.y * x + p.up.y * y,
                                                         p.at.z + p.side.z * x + p.up.z * y);
                    rock += hit ? 1 : 0;
                    middle += hit && std::fabs(x) < 3.0f ? 1 : 0;
                }
        }
        std::printf("  rock: %d of %d, %d in the middle\n", rock, seen, middle);
        expect(rock <= 4 && middle == 0, "the canyon's rock is not in the way");
    }
}

// The player's own track, whatever it is.
void checkOwn()
{
    CTrack track;
    track.points.clear();
    for (int i = 0; i < 12; ++i)
    {
        const float turn = 6.2831853f * static_cast<float>(i) / 12.0f;
        track.points.push_back(
            ControlPoint(Pnt3f(70.0f * std::cos(turn), 12.0f + 8.0f * static_cast<float>(i % 3),
                               45.0f * std::sin(turn))));
    }
    RaceTrack own;
    own.build(RaceTrack::own(track, WorldKind::Flat, 12.0f));
    expect(sound(own) && own.raceLength() > 1500.0f && own.is().laps >= 1,
           "the player's own track can be raced on, for long enough");
    RaceGame game;
    game.start(own, RaceGame::Rules());
    game.demo();
    while (!game.over() && game.clock() < 300.0f)
        game.advance(kFrame);
    std::printf("  own track: %.0f long, %d laps, %.1f s\n", static_cast<double>(own.length()),
                own.is().laps, static_cast<double>(game.time(0)));
    expect(game.over() && game.cart(0).crashes == 0, "... and the race on it ends");

    for (ControlPoint &point : track.points)
        point.pos = Pnt3f(3.0f, 10.0f, 3.0f);
    RaceTrack heap;
    heap.build(RaceTrack::own(track, WorldKind::Flat, 12.0f));
    RaceGame none;
    none.start(heap, RaceGame::Rules());
    for (int i = 0; i < 300; ++i)
        none.advance(kFrame);
    const Pnt3f at = heap.place(12.0f).at;
    expect(std::isfinite(at.x + at.y + at.z), "a heap of points does no harm");
}

// Somebody at the keyboard: so many seconds late to let go and to press again.
struct Person
{
    const char *name;
    float letGo, press;
    bool always, never;
};
constexpr Person kAlways = {"always holds", 0.0f, 0.0f, true, false};
constexpr Person kNever = {"never presses", 0.0f, 0.0f, false, true};
constexpr Person kSlow = {"slow", 0.45f, 0.6f, false, false};
constexpr Person kAverage = {"average", 0.25f, 0.3f, false, false};
constexpr Person kGood = {"good", 0.2f, 0.12f, false, false};

struct Hand
{
    float since = 0.0f;
    bool was = false;
    void play(RaceGame &game, int player, const Person &person)
    {
        const RaceGame::Cart &cart = game.cart(player);
        const bool orange = game.clock() < 0.0f || game.track().zoneAt(cart.distance) >= 0;
        since = orange == was ? since + kFrame : 0.0f;
        was = orange;
        bool want = cart.held;
        if (orange && since > person.letGo)
            want = false;
        if (!orange && since > person.press)
            want = true;
        want = person.always || (want && !person.never);
        if (want != cart.held)
            game.hold(player, want);
    }
};

struct Result
{
    int place = 0, crashes = 0;
    float time = 0.0f;
};

Result race(const RaceTrack &track, const Person &person, Level level, RaceGame &game)
{
    RaceGame::Rules rules;
    rules.level = level;
    rules.seed = 7;
    game.start(track, rules);
    Hand hand;
    while (!game.over() && game.clock() < 300.0f)
    {
        hand.play(game, 0, person);
        game.advance(kFrame);
    }
    expect(game.over() && game.cart(0).finish > 0.0f, "a race ends");
    std::printf("  %s, %s, level %d: place %d, %.1f s, off %d\n", track.is().name, person.name,
                static_cast<int>(level), game.place(0), static_cast<double>(game.time(0)),
                game.cart(0).crashes);
    return {game.place(0), game.cart(0).crashes, game.time(0)};
}

void checkPlayers()
{
    RaceGame game;
    int hardWon = 0, off = 0;
    for (const RaceTrack &track : tracks())
    {
        const Result slow = race(track, kSlow, Level::Easy, game);
        expect(slow.place == 1 && slow.crashes == 0, "Easy: even a slow hand wins");
        const Result average = race(track, kAverage, Level::Normal, game);
        expect(average.place == 1 && average.crashes == 0, "Normal: an average hand can win");
        expect(average.time > 40.0f && average.time < 75.0f, "... in about a minute");
        const Result good = race(track, kGood, Level::Hard, game);
        expect(good.crashes == 0 && good.time < average.time, "Hard: a good hand is faster");
        expect(RaceRecords::medal(track.is(), good.time) >= 2, "... and has silver at least");
        const Result hard = race(track, kAverage, Level::Hard, game);
        hardWon += hard.place == 1 ? 1 : 0;
        const Result always = race(track, kAlways, Level::Easy, game);
        expect(always.place == 4 && always.crashes == 0,
               "Easy: holding on through everything is last, but on the rails");
        const Result never = race(track, kNever, Level::Easy, game);
        expect(never.place == 4, "never pressing is last");
        const Result wild = race(track, kAlways, Level::Normal, game);
        expect(wild.place == 4, "Normal: holding on through everything is last");
        off += wild.crashes;

        // the best there is
        game.start(track, RaceGame::Rules());
        game.demo();
        while (!game.over() && game.clock() < 300.0f)
            game.advance(kFrame);
        game.demo(false);
        std::printf("  %s, by itself: %.1f s, off %d\n", track.is().name,
                    static_cast<double>(game.time(0)), game.cart(0).crashes);
        expect(game.cart(0).crashes == 0 && RaceRecords::medal(track.is(), game.time(0)) == 3,
               "gold can be had");
        for (int i = 0; i < 600; ++i)
            game.advance(kFrame);
        if (track.raceLength() < track.length())
            expect(game.cart(0).distance < track.raceLength() + 200.0f && game.cart(0).speed < 1.0f,
                   "a course that does not go round has room to stop in");
    }
    expect(hardWon <= 1, "Hard: an average hand does not win");
    expect(off >= 8, "... and somebody who never lets go flies off");
}

// A key pressed anyhow, but let go where it is orange: never off the rails.
void checkSafe()
{
    std::srand(4);
    int crashes = 0;
    RaceGame game;
    for (const RaceTrack &track : tracks())
        for (int round = 0; round < 3; ++round)
        {
            RaceGame::Rules rules;
            rules.level = Level::Alone;
            game.start(track, rules);
            float left = 0.0f;
            while (!game.over() && game.clock() < 200.0f)
            {
                left -= kFrame;
                if (left < 0.0f)
                {
                    left = 0.05f + 0.01f * static_cast<float>(std::rand() % 150);
                    game.hold(0, !game.cart(0).held);
                }
                if (track.zoneAt(game.cart(0).distance) >= 0)
                    game.hold(0, false);
                game.advance(kFrame);
            }
            crashes += game.cart(0).crashes;
        }
    expect(crashes == 0, "let go in the orange, a cart never flies off");
}

void checkStart()
{
    const RaceTrack &track = tracks()[0];
    // (after two seconds)
    const auto gone = [&](float when) {
        RaceGame game;
        game.start(track, RaceGame::Rules());
        while (game.clock() < 2.0f)
        {
            game.hold(0, game.clock() >= when);
            game.advance(kFrame);
        }
        return game.cart(0).distance;
    };
    std::printf("  after 2 s: on GO %.0f, too early %.0f, late %.0f\n",
                static_cast<double>(gone(0.0f)), static_cast<double>(gone(-2.0f)),
                static_cast<double>(gone(0.6f)));
    expect(gone(0.0f) > gone(-2.0f) + 3.0f && gone(0.0f) > gone(0.6f) + 3.0f,
           "pressing on GO is a better start than before or after it");
}

// Two at one keyboard: both are played, and who is behind is helped.
void checkTwo()
{
    const RaceTrack &track = tracks()[0];
    RaceGame game;
    RaceGame::Rules rules;
    rules.players = 2;
    game.start(track, rules);
    Hand one, two;
    float widest = 0.0f;
    while (!game.over() && game.clock() < 300.0f)
    {
        one.play(game, 0, kGood);
        two.play(game, 1, kSlow);
        game.advance(kFrame);
        if (game.cart(0).finish < 0.0f)
            widest = (std::max)(widest, game.cart(0).distance - game.cart(1).distance);
    }
    std::printf("  two players: %.1f s and %.1f s, %.0f apart at most\n",
                static_cast<double>(game.time(0)), static_cast<double>(game.time(1)),
                static_cast<double>(widest));
    expect(game.time(0) > 0.0f && game.time(0) < game.time(1), "of two, the better hand wins");
    expect(widest < 420.0f, "... and the other stays in the race");
    rules.level = Level::Alone;
    game.start(track, rules);
    expect(game.carts() == 2 && game.lane(0) != game.lane(1), "two can race by themselves");
}

void checkCup()
{
    RaceCup cup;
    expect(RaceCup::pointsFor(1) > RaceCup::pointsFor(2) &&
               RaceCup::pointsFor(3) > RaceCup::pointsFor(4) && RaceCup::pointsFor(4) > 0,
           "every place has its points");
    int points = 0;
    for (const RaceTrack &track : tracks())
    {
        RaceGame game;
        game.start(track, RaceGame::Rules());
        game.demo();
        while (!game.over() && game.clock() < 300.0f)
            game.advance(kFrame);
        expect(!cup.over(), "a cup goes on over every course");
        points += RaceCup::pointsFor(game.place(0));
        cup.count(game);
    }
    int places = 0, sum = 0;
    for (int i = 0; i < RaceGame::kCarts; ++i)
    {
        places |= 1 << cup.place(i);
        sum += cup.points(i);
    }
    expect(cup.over() && cup.points(0) == points && cup.place(0) == 1,
           "the points of five races win it");
    expect(places == 0x1e && sum == 25 * RaceTrack::kCourses, "nobody shares a place");
    cup.start();
    expect(!cup.over() && cup.race() == 0 && cup.points(0) == 0, "and there is another");
}

void checkRecords()
{
    RaceRecords records;
    records.level = 2;
    records.players = 2;
    records.course = 3;
    records.cup = {1, 0, 3};
    const std::vector<float> way = {0.0f, 1.5f, 4.0f, 9.0f};
    expect(RaceRecords::beat(records.best[1], 50.0f, way), "a first time is a record");
    expect(!RaceRecords::beat(records.best[1], 50.5f, {}) && records.best[1].way.size() == 4 &&
               !RaceRecords::beat(records.best[1], -1.0f, {}),
           "a slower one is not, nor none");
    expect(RaceRecords::beat(records.best[1], 44.25f, way), "a faster one is");
    RaceRecords back;
    back.read(records.write());
    expect(back.level == 2 && back.players == 2 && back.course == 3 && back.cup == records.cup &&
               back.best[1].time == 44.25f && back.best[1].way == way && back.best[0].time < 0.0f,
           "records are read as they were written");
    RaceRecords odd;
    odd.read("best 9 50 1 2\nbest -1 50\nbest 0 nan\nbest 2 -4\nbest 3 1e99\ncup 9 -3 x\n"
             "last 99 7 -5\nbest\n\nwhat is this\nbest 4 61.5 0 3 2 -8\nlast");
    expect(odd.best[0].time < 0.0f && odd.best[2].time < 0.0f && odd.best[3].time < 0.0f &&
               odd.cup == RaceRecords().cup && odd.level >= 0 &&
               odd.level < static_cast<int>(Level::Count) && odd.players == 1 && odd.course == 0 &&
               odd.best[4].time == 61.5f && odd.best[4].way.size() == 2,
           "a spoilt file does no harm");

    expect(RaceGame::along(way, 0.15f) > 1.5f && RaceGame::along(way, 0.15f) < 4.0f &&
               RaceGame::along(way, 5.0f) < 0.0f && RaceGame::along({}, 0.0f) < 0.0f,
           "a ghost is between where it was, then gone");
    const RaceTrack &track = tracks()[1];
    RaceGame game;
    game.start(track, RaceGame::Rules());
    Hand hand;
    float worst = 0.0f;
    std::vector<std::array<float, 2>> seen;
    while (!game.over() && game.clock() < 300.0f)
    {
        hand.play(game, 0, kAverage);
        game.advance(kFrame);
        if (game.clock() > 0.0f && game.cart(0).finish < 0.0f)
            seen.push_back({game.clock(), game.cart(0).distance});
    }
    for (const std::array<float, 2> &at : seen)
    {
        const float ghost = RaceGame::along(game.way(0), at[0]);
        if (ghost >= 0.0f)
            worst = (std::max)(worst, std::fabs(ghost - at[1]));
    }
    std::printf("  ghost: %zu places, %.2f off at most\n", game.way(0).size(),
                static_cast<double>(worst));
    expect(worst < 2.0f && game.way(0).size() > 300, "it goes just as that cart went");
}

void checkScene()
{
    for (const RaceTrack &track : tracks())
    {
        RaceScene scene;
        const auto solid = [](const Pnt3f &p) { return p.y < 0.0f; };
        scene.build(track, RaceGame::kCarts, solid);
        RaceGame game;
        game.start(track, RaceGame::Rules());
        game.demo();
        size_t most = 0, least = 1000000;
        bool good = true;
        const std::vector<float> way = {0.0f, 100.0f};
        while (!game.over() && game.clock() < 300.0f)
        {
            for (int i = 0; i < 90; ++i)
                game.advance(kFrame);
            RaceScene::View view;
            const RaceTrack::Place at = track.place(game.cart(0).distance - 16.0f);
            view.eye = Pnt3f(at.at.x, at.at.y + 7.0f, at.at.z);
            view.forward = at.forward;
            view.ghost = &way;
            view.time = game.clock();
            const std::vector<RaceScene::Prop> boxes = scene.boxes(game, view);
            most = (std::max)(most, boxes.size());
            least = (std::min)(least, boxes.size());
            for (const RaceScene::Prop &box : boxes)
                for (const float value : box.model)
                    good = good && std::isfinite(value);
        }
        std::printf("  %s: %zu to %zu boxes\n", track.is().name, least, most);
        expect(good && least > 200 && most < 9000, "a picture has boxes, and not too many");
    }
}

void checkSound()
{
    std::vector<std::int16_t> part(static_cast<size_t>(TourAudio::frames) * 2);
    // how loud half a second is
    const auto loud = [&](double from, int &peak) {
        double sum = 0.0;
        for (int i = 0; i < 25; ++i)
        {
            RaceSound::render(from + i * TourAudio::frames / static_cast<double>(TourAudio::rate),
                              part.data());
            for (const std::int16_t value : part)
            {
                sum += static_cast<double>(value) * value;
                peak = (std::max)(peak, std::abs(static_cast<int>(value)));
            }
        }
        return std::sqrt(sum / (25.0 * static_cast<double>(part.size())));
    };
    int peak = 0;
    RaceSound::State state;
    state.riding = true;
    state.speed = 30.0f;
    RaceSound::set(state);
    loud(0.0, peak);
    const double slow = loud(0.5, peak);
    state.speed = 110.0f;
    state.slope = -0.6f;
    RaceSound::set(state);
    loud(1.0, peak);
    const double quick = loud(1.5, peak);
    state.strain = 1.4f;
    state.turbo = 1.0f;
    state.charge = 1.0f;
    RaceSound::set(state);
    for (int i = 0; i < static_cast<int>(RaceSound::Bell::Kinds); ++i)
        RaceSound::ring(static_cast<RaceSound::Bell>(i));
    loud(2.0, peak);
    std::printf("  sound: %.0f slow, %.0f fast, peak %d\n", slow, quick, peak);
    expect(slow > 100.0 && quick > 1.15 * slow, "the faster, the louder");
    expect(peak < 32000, "and it never clips");
}
} // namespace

int main()
{
    checkCourses();
    checkOwn();
    checkPlayers();
    checkSafe();
    checkStart();
    checkTwo();
    checkCup();
    checkRecords();
    checkScene();
    checkSound();
    return failures == 0 ? 0 : 1;
}
