// Plays the mini games without a window. Ride and Shoot: who aims hits, a run of hits is
// worth more, the dragon can be beaten, and missing never ends it. Photo Safari: nearer and more
// in the middle is a better picture, rock hides, a ride fills an album. Cart Race: careful wins,
// always holding the key flies off and still comes round, the race ends. My Theme Park: guests
// come and pay, what is bought makes the ride better, and five stars can be had in a while.
// Beat Coaster: the song sounds and never clips, who keeps time wins, who does not may go on.
// Dragon Escape: right ways are safe for ever, wrong ones end it, a slip is made good. On the
// Mark: braking on the line is perfect, late a little is still good, and the clock runs out.
#include "BeatGame.h"
#include "DispatchGame.h"
#include "EscapeGame.h"
#include "GuardGame.h"
#include "LandWorld.h"
#include "MineGame.h"
#include "ParkGame.h"
#include "PhotoGame.h"
#include "RaceGame.h"
#include "ShootGame.h"
#include "SmashGame.h"
#include "SnakeGame.h"
#include "StopGame.h"
#include "SurviveGame.h"
#include "TourAudio.h"
#include "TwistGame.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "Expect.h"

namespace
{
constexpr float kFrame = 1.0f / 60.0f;

bool nothing(const Pnt3f &)
{
    return false;
}

CTrack oval()
{
    CTrack track;
    track.points = ParkGame::firstTrack();
    return track;
}

// Like the rider's head: turns toward what it aims at, so far a second.
void turnTo(Pnt3f &forward, const Pnt3f &way, float most)
{
    const float dot = forward.x * way.x + forward.y * way.y + forward.z * way.z;
    const float angle = std::acos(std::fmax(-1.0f, std::fmin(1.0f, dot)));
    const float part = angle < 1e-4f ? 1.0f : std::fmin(1.0f, most / angle);
    forward = Pnt3f(forward.x + (way.x - forward.x) * part, forward.y + (way.y - forward.y) * part,
                    forward.z + (way.z - forward.z) * part);
    forward.normalize();
}

void checkShoot()
{
    RidePath path;
    path.build(oval());
    ShootGame game;
    game.start(path, 0.0f, 3);
    Pnt3f forward = path.place(0.0f).forward;
    float since = 1.0f;
    int most = 1;
    bool ahead = true;
    while (game.phase() != ShootGame::Phase::Over && game.seconds() < 200.0f)
    {
        const float before = game.distance();
        game.advance(kFrame, path, nothing);
        ahead = ahead && game.distance() >= before;
        since += kFrame;
        const RidePath::Place here = path.place(game.distance());
        const Pnt3f eye(here.at.x + 3.0f * here.up.x, here.at.y + 3.0f * here.up.y,
                        here.at.z + 3.0f * here.up.z);
        Pnt3f way;
        if (!game.aim(eye, forward, nothing, way))
            continue;
        turnTo(forward, way, 2.0f * kFrame);
        if (since > 0.4f && game.sighted(eye, forward, nothing).any())
        {
            game.shoot(eye, forward, nothing);
            since = 0.0f;
        }
        most = game.times() > most ? game.times() : most;
    }
    std::printf("  shoot: %d points, %d of %d hit, %.0f s, dragon %d, %s\n", game.score(),
                game.hits(), game.shots(), static_cast<double>(game.seconds()), game.dragonHearts(),
                game.rank());
    expect(game.phase() == ShootGame::Phase::Over && game.hits() > 40 && most == 5,
           "who aims hits, and a run of hits is worth up to five times as much");
    expect(game.dragonHearts() == 0 && ahead, "the dragon can be beaten");

    ShootGame idle;
    idle.start(path, 0.0f, 4);
    int shots = 0;
    while (idle.phase() != ShootGame::Phase::Over && idle.seconds() < 200.0f)
    {
        idle.advance(kFrame, path, nothing);
        if (++shots % 20 == 0)
            idle.shoot(Pnt3f(0, 200, 0), Pnt3f(0, 1, 0), nothing);
    }
    expect(idle.score() == 0 && idle.shots() > 100 && idle.seconds() > 100.0f,
           "missing costs nothing but the row: the ride goes on to its end");
}

void checkPhoto()
{
    RidePath path;
    path.build(oval());
    PhotoGame game;
    game.start(path, 0.0f, -100.0f, nothing);
    PhotoGame::Eye eye;
    eye.at = Pnt3f(0, 10, 0);
    eye.forward = Pnt3f(0, 0, 1);
    const auto points = [&](float x, float z) {
        return game.judge(eye, {{2, Pnt3f(x, 10, z), 2.5f}}, nothing).points;
    };
    expect(points(0, 12) > points(0, 40) && points(0, 40) > points(0, 90),
           "nearer is a better picture");
    expect(points(0, 40) > points(14, 40) && game.judge(eye, {}, nothing).kind < 0 &&
               points(0, -40) == 0,
           "so is the middle, and behind the camera is none");
    expect(game.judge(eye,
                      {{LandWorld::SIGHT_BEE, Pnt3f(6, 10, 20), 1.0f},
                       {LandWorld::SIGHT_CHICKEN, Pnt3f(0, 10, 20), 1.0f}},
                      nothing)
                   .kind == LandWorld::SIGHT_CHICKEN,
           "a picture is of what is in its middle");
    const auto named = [](int kind, const char *name) {
        return std::string(PhotoGame::kinds()[static_cast<size_t>(kind)].name) == name;
    };
    expect(named(LandWorld::SIGHT_SHEEP, "Sheep") && named(LandWorld::SIGHT_CHICKEN, "Chicken") &&
               named(LandWorld::SIGHT_PARROT, "Parrot") && named(LandWorld::SIGHT_PANDA, "Panda"),
           "the album's pages are the island's animals");
    PhotoGame::Eye zoomed = eye;
    zoomed.fieldOfView = 24.0f;
    expect(game.judge(zoomed, {{2, Pnt3f(0, 10, 40), 2.5f}}, nothing).points > points(0, 40),
           "zooming in helps");
    const auto wall = [](const Pnt3f &p) { return p.z > 18.0f && p.z < 22.0f; };
    expect(game.judge(eye, {{2, Pnt3f(0, 10, 40), 2.5f}}, wall).kind < 0, "rock hides");
    const int film = game.film();
    game.take(eye, {{2, Pnt3f(0, 10, 40), 2.5f}}, nothing);
    const int away = game.score();
    game.take(eye, {{2, Pnt3f(0, 10, 12), 2.5f}}, nothing);
    const int close = game.score();
    game.take(eye, {{2, Pnt3f(0, 10, 40), 2.5f}}, nothing);
    expect(close > away && game.score() == close && game.film() == film - 3 && game.found() == 1,
           "the album keeps the best picture of a kind");
}

void checkRace()
{
    RaceGame game;
    game.start();
    game.demo();
    while (game.winner() < 0 && game.clock() < 200.0f)
        game.advance(kFrame);
    std::printf("  race: demo %.1f s, off %d and %d\n", static_cast<double>(game.clock()),
                game.cart(0).crashes, game.cart(1).crashes);
    expect(game.winner() >= 0 && game.cart(0).crashes == 0 && game.cart(1).crashes == 0 &&
               game.clock() > 20.0f && game.clock() < 60.0f,
           "careful carts stay on, and three laps take half a minute or so");

    RaceGame fast;
    fast.start();
    fast.hold(0, true);
    while (fast.cart(0).finish < 0.0f && fast.clock() < 300.0f)
        fast.advance(kFrame);
    std::printf("  race: always holding %.1f s, off %d; computer %.1f s\n",
                static_cast<double>(fast.cart(0).finish), fast.cart(0).crashes,
                static_cast<double>(fast.cart(1).finish));
    expect(fast.cart(0).crashes >= 3 && fast.winner() == 1 && fast.cart(0).finish > 0.0f,
           "always holding the key flies off, loses, and still gets there");

    // someone who lets go a moment after the rails turn orange
    RaceGame person;
    person.start();
    while (person.winner() < 0 && person.clock() < 200.0f)
    {
        person.hold(0, !person.letGoAt(person.cart(0).distance - 4.0f));
        person.advance(kFrame);
    }
    std::printf("  race: a person %.1f s, off %d, winner %d\n", static_cast<double>(person.clock()),
                person.cart(0).crashes, person.winner());
    expect(person.winner() == 0 && person.cart(0).crashes == 0,
           "letting go where the rails are orange beats the computer");
}

void checkPark()
{
    using Buy = ParkGame::Buy;
    CTrack track = oval();
    ParkGame game;
    game.start(track);
    const Buy wishes[] = {Buy::Hill, Buy::Taller, Buy::Longer};
    int stars = 1, turn = 0, spot = 0;
    std::string why;
    while (game.stars() < ParkGame::kStars && game.seconds() < 1800.0f)
    {
        game.advance(kFrame);
        if (game.stars() > stars)
        {
            stars = game.stars();
            std::printf("  park: %d stars at %.0f s, %d guests, excitement %.1f\n", stars,
                        static_cast<double>(game.seconds()), game.guests(),
                        static_cast<double>(game.rating().excitement));
        }
        const bool scenery = turn % 2 == 1;
        const Buy next = scenery ? Buy::Tree : wishes[turn / 2 % 3];
        if (game.canBuy(Buy::Seats, why))
            game.buy(Buy::Seats, track);
        if (!game.canBuy(next, why))
            continue;
        if (scenery)
            for (int tries = 0; tries < 60; ++tries)
            {
                const float n = static_cast<float>(++spot);
                if (game.place(
                        next, Pnt3f((30.0f + std::fmod(5.3f * n, 50.0f)) * std::cos(2.4f * n), 0.0f,
                                    (20.0f + std::fmod(4.1f * n, 40.0f)) * std::sin(2.4f * n))))
                    break;
            }
        else
            game.buy(next, track);
        ++turn;
    }
    expect(stars == ParkGame::kStars && game.seconds() > 240.0f && game.seconds() < 1200.0f,
           "buying what the shop has makes a park of five stars, in 4 to 20 minutes");
}

// Presses each note so far off its time (never sooner than a frame's end).
void playBeat(BeatGame &game, float (*off)(size_t))
{
    const std::vector<BeatSong::Note> &notes = BeatSong::notes();
    game.start();
    size_t next = 0;
    while (!game.over())
    {
        game.advance(kFrame);
        while (next < notes.size() && notes[next].at + off(next) <= game.seconds())
            game.press(notes[next++].key);
    }
}

void checkBeat()
{
    const std::vector<BeatSong::Note> &notes = BeatSong::notes();
    bool apart = notes.front().at >= 2.0f, both[2] = {false, false};
    for (size_t i = 0; i < notes.size(); ++i)
    {
        both[notes[i].key] = true;
        apart = apart && (i == 0 || notes[i].at - notes[i - 1].at > 0.24f);
    }
    expect(apart && both[0] && both[1], "the notes come one at a time, for both keys");
    double all = 0.0;
    int loudest = 0;
    for (double t = 0.0; t < static_cast<double>(BeatSong::kLength); t += 0.5)
    {
        std::int16_t block[TourAudio::frames * 2];
        BeatSong::render(t, block);
        for (const std::int16_t v : block)
        {
            loudest = std::max(loudest, std::abs(static_cast<int>(v)));
            all += static_cast<double>(v) * v;
        }
    }
    const double mean =
        std::sqrt(all / (static_cast<double>(BeatSong::kLength) * 2.0 * TourAudio::frames * 2.0));
    std::printf("  beat: %zu notes, loudest %d, mean %.0f\n", notes.size(), loudest, mean);
    expect(loudest > 8000 && loudest < 25500 && mean > 1000.0, "the song is heard and clean");

    BeatGame game;
    playBeat(game, [](size_t) { return 0.0f; });
    const int best = game.score();
    std::printf("  beat: on time %d points, row %d\n", best, game.longestRow());
    expect(game.stars() == 3 && game.missed() == 0 &&
               game.count(BeatGame::Hit::Perfect) == static_cast<int>(notes.size()),
           "every note on time is perfect");
    playBeat(game, [](size_t i) { return 0.11f * std::sin(2.3f * static_cast<float>(i)); });
    std::printf("  beat: 0.11 s off %d points, %d stars\n", game.score(), game.stars());
    expect(game.stars() >= 2 && game.score() < best, "a little off is good, and worth less");
    playBeat(game, [](size_t i) { return i % 3 == 0 ? 0.4f : 0.0f; });
    expect(game.over() && game.stars() <= 2 && game.missed() > 10, "missing never ends the ride");
    game.start();
    while (!game.over())
        game.advance(kFrame);
    expect(game.score() == 0 && game.stars() == 0, "nothing pressed, nothing won");
}

void checkEscape()
{
    EscapeGame game;
    game.start(5);
    for (float t = 0.0f; t < 150.0f; t += kFrame)
    {
        game.pilot();
        game.advance(kFrame);
    }
    std::printf("  escape: %d m in 150 s, %d forks, speed %.0f\n", game.metres(), game.passed(),
                static_cast<double>(game.speed()));
    expect(!game.over() && game.steps() == EscapeGame::kSteps && game.passed() > 40,
           "the right ways are safe for ever");
    float shortest = 1000.0f, longest = 0.0f;
    for (unsigned int seed = 0; seed < 12; ++seed)
    {
        game.start(seed);
        game.steer(static_cast<int>(seed % 2));
        while (!game.over() && game.seconds() < 200.0f)
            game.advance(kFrame);
        shortest = std::fmin(shortest, game.seconds());
        longest = std::fmax(longest, game.seconds());
    }
    std::printf("  escape: never steering ends it after %.0f to %.0f s\n",
                static_cast<double>(shortest), static_cast<double>(longest));
    expect(shortest > 6.0f && longest < 60.0f, "wrong ways end it, but not at once");
    // one slip, then right again
    game.start(9);
    bool slipped = false;
    for (float t = 0.0f; t < 60.0f; t += kFrame)
    {
        game.pilot();
        if (!slipped && game.passed() == 4)
            game.steer(1 - game.next()->good);
        slipped = slipped || game.steps() < EscapeGame::kSteps;
        game.advance(kFrame);
    }
    expect(slipped && game.steps() == EscapeGame::kSteps, "five right ones make a slip good");
}

// Plays the whole clock, braking so many seconds late (or early).
void playStop(StopGame &game, float (*late)(int))
{
    game.start();
    while (!game.over() && game.seconds() < 600.0f)
    {
        if (game.state() == StopGame::State::Rolling &&
            game.toMark() <= game.needed() + game.speed() * (0.5f * kFrame - late(game.stations())))
            game.brake();
        game.advance(kFrame);
    }
    std::printf("  stop: %d stations, %d perfect, %d wagons, %d crates in %.0f s\n",
                game.stations(), game.perfects(), game.wagons(), game.loaded(),
                static_cast<double>(game.seconds()));
}

void checkStop()
{
    StopGame game;
    playStop(game, [](int) { return 0.0f; });
    const int best = game.loaded();
    expect(game.over() && game.perfects() >= game.stations() - 1 &&
               game.wagons() == StopGame::kMostWagons,
           "braking on the line is perfect, and the train grows");
    expect(game.seconds() > 80.0f && game.seconds() < 220.0f, "even so the clock runs out");
    playStop(game, [](int i) { return 0.12f * std::sin(2.1f * static_cast<float>(i)); });
    expect(game.loaded() > best / 6 && game.loaded() < best, "a little off is still paid");
    game.start();
    while (!game.over())
        game.advance(kFrame);
    expect(game.loaded() == 0 && game.stations() > 10, "never braking brings nothing");
}

// One night; pick: which card, by the train's level.
void playSurvive(SurviveGame &game, unsigned int seed, int (*pick)(int))
{
    game.start(seed);
    size_t most = 0;
    int frame = 0;
    while (game.state() == SurviveGame::State::Playing ||
           game.state() == SurviveGame::State::Choosing)
    {
        if (game.state() == SurviveGame::State::Choosing)
            game.choose(pick(game.trainLevel()) % static_cast<int>(game.cards().size()));
        if (game.whistleReady() >= 1.0f && game.health() < 0.7f)
            game.whistle();
        game.advance(kFrame);
        if (++frame % 60 == 0)
            most = std::max(most, game.boxes().size());
    }
    std::printf("  survive %u: %s after %.0f s, level %d, %d monsters, %zu boxes at most\n", seed,
                game.state() == SurviveGame::State::Won ? "dawn" : "down",
                static_cast<double>(game.seconds()), game.trainLevel(), game.kills(), most);
}

void checkSurvive()
{
    SurviveGame game;
    int won = 0;
    float least = 1000.0f;
    for (unsigned int seed = 1; seed <= 8; ++seed)
    {
        playSurvive(game, seed, [](int level) { return level * 7 / 3; });
        won += game.state() == SurviveGame::State::Won ? 1 : 0;
        least = std::min(least, game.seconds());
    }
    expect(won >= 2 && least > 90.0f, "any upgrades last a while, and may see the dawn");
    game.start(1);
    while (game.state() != SurviveGame::State::Choosing && game.seconds() < 60.0f)
        game.advance(kFrame);
    const float at = game.seconds();
    game.advance(5.0f);
    expect(game.state() == SurviveGame::State::Choosing && game.seconds() == at &&
               game.cards().size() == 3,
           "the first cards come soon, and the night waits for them");
}

// The castle with these trains, at this height each.
float playSmash(SmashGame &game, int castle, float height)
{
    game.start(castle);
    for (int frame = 0; game.state() != SmashGame::State::Done && frame < 60 * 90; ++frame)
    {
        if (game.state() == SmashGame::State::Aiming)
        {
            game.raise((height > 0.0f ? height : game.pilot()) - game.height());
            game.release();
        }
        game.advance(kFrame);
    }
    return game.broken();
}

void checkSmash()
{
    SmashGame game;
    for (int castle = 0; castle < SmashGame::kCastles; ++castle)
    {
        const float aimed = playSmash(game, castle, 0.0f);
        const int stars = game.stars();
        const float high = playSmash(game, castle, SmashGame::kHighest);
        std::printf("  smash %s: %.0f %% well aimed (%d stars), %.0f %% from the top\n",
                    SmashGame::name(castle), static_cast<double>(100.0f * aimed), stars,
                    static_cast<double>(100.0f * high));
        expect(stars >= 2 && high < aimed, "a well chosen start breaks more than the highest");
    }
    game.start(0);
    for (int i = 0; i < 300; ++i)
        game.advance(kFrame);
    expect(game.state() == SmashGame::State::Aiming && game.broken() == 0.0f,
           "a castle nobody touches stands");
}

void checkGuard()
{
    using State = GuardGame::State;
    GuardGame game;
    const auto play = [&game](bool builds) {
        game.start();
        for (int frame = 0;
             frame < 60 * 900 && game.state() != State::Won && game.state() != State::Lost; ++frame)
        {
            if (builds)
                game.pilot();
            if (game.state() == State::Day)
                game.begin();
            game.advance(kFrame);
        }
        std::printf("  guard: night %d, %d hearts, %d monsters\n", game.night(), game.hearts(),
                    game.kills());
    };
    play(true);
    expect(game.state() == State::Won, "good places for the towers hold six nights");
    play(false);
    expect(game.state() == State::Lost && game.night() <= 2, "nothing built holds nothing");
    game.start();
    const Pnt3f sea(-125.0f, 0.0f, 100.0f);
    const int coins = game.coins();
    expect(!game.build(game.aim(GuardGame::Tool::Tower, sea)) &&
               !game.build(game.aim(GuardGame::Tool::Wall, sea)) && game.coins() == coins,
           "nothing is built, or paid, away from the rails");
}

void checkSnake()
{
    SnakeGame game;
    int least = 1000;
    for (unsigned int seed = 1; seed <= 5; ++seed)
    {
        game.start(seed);
        for (int frame = 0; frame < 60 * 600 && !game.over(); ++frame)
        {
            game.pilot();
            game.advance(kFrame);
        }
        std::printf("  snake %u: %d wagons, %d points in %.0f s\n", seed, game.wagons(),
                    game.score(), static_cast<double>(game.seconds()));
        least = std::min(least, game.wagons());
    }
    expect(least >= 12, "a careful driver gets a long train");
    game.start(1);
    while (game.seconds() < 30.0f)
        game.advance(kFrame);
    expect(!game.over(), "straight on goes through the tunnels for ever");
    // round and round on the spot, once the train is long enough to be met
    game.start(1);
    while (!game.over() && game.wagons() < 9)
    {
        game.pilot();
        game.advance(kFrame);
    }
    // (one turn a square, four times, then hands off)
    for (int frame = 0; frame < 60 * 40 && !game.over(); ++frame)
    {
        const int way = frame / 240 + frame % 240 / 13;
        if (frame % 240 < 52 && frame % 13 == 0)
            game.turn(static_cast<SnakeGame::Way>(way % 4));
        game.advance(kFrame);
    }
    expect(game.over(), "its own wagons end it");
}

// Boards joined by one who turns a piece every so many seconds.
int playTwist(TwistGame &game, float every)
{
    game.start(2);
    float due = 0.0f;
    while (game.state() != TwistGame::State::Over && game.seconds() < 240.0f)
    {
        due += kFrame;
        if (due > every)
        {
            due = 0.0f;
            game.pilot();
        }
        game.advance(kFrame);
    }
    std::printf("  twist: a click every %.1f s joins %d boards in %.0f s, %d hearts left\n",
                static_cast<double>(every), game.board() - 1, static_cast<double>(game.seconds()),
                game.hearts());
    return game.board() - 1;
}

void checkTwist()
{
    TwistGame game;
    const int quick = playTwist(game, 0.5f), slow = playTwist(game, 2.0f);
    expect(quick >= 8 && slow >= 2 && slow < quick, "every board can be joined, and time runs out");
    expect(playTwist(game, 1000.0f) == 0 && game.state() == TwistGame::State::Over &&
               game.seconds() < 90.0f,
           "nothing turned, nobody arrives");
    int x = 0, z = 0;
    expect(TwistGame::pieceAt(Pnt3f(0.0f, 0.0f, 1.0f), x, z) && x == TwistGame::kWide / 2 &&
               !TwistGame::pieceAt(Pnt3f(90.0f, 0.0f, 0.0f), x, z) && !game.twist(4, 2, 1),
           "a click finds the piece under it, while the game goes on");
}

void checkDispatch()
{
    DispatchGame game;
    game.start(1);
    while (!game.over() && game.seconds() < 240.0f)
    {
        game.pilot();
        game.advance(kFrame);
    }
    std::printf("  dispatch: %d trains, %d points, %d stations\n", game.delivered(), game.score(),
                game.stations());
    expect(game.hearts() == DispatchGame::kHearts && game.stations() == DispatchGame::kStations &&
               game.delivered() > 50,
           "the switches bring every train home, to all five stations");
    game.start(1);
    int opened = 0;
    for (int i = 0; i < DispatchGame::kSwitches; ++i)
        opened += game.flip(i) ? 1 : 0;
    while (!game.over() && game.seconds() < 240.0f)
        game.advance(kFrame);
    expect(opened == 1 && game.over(), "one switch at first, and left alone it ends badly");
}

void checkMine()
{
    MineGame game;
    float longest = 0.0f;
    int won = 0;
    for (unsigned int seed = 1; seed <= 4; ++seed)
    {
        game.start(seed);
        while (!game.won() && game.seconds() < 900.0f)
        {
            game.pilot();
            game.advance(kFrame);
        }
        won += game.won() ? 1 : 0;
        longest = std::max(longest, game.seconds());
        std::printf("  mine %u: %s after %.0f s, drill %d\n", seed,
                    game.won() ? "the crystal" : "nothing", static_cast<double>(game.seconds()),
                    game.level(MineGame::Part::Drill));
    }
    expect(won == 4 && longest < 400.0f, "who digs, sells and buys gets to the crystal");
    game.start(1);
    game.go(MineGame::Way::Down);
    int deepest = 0;
    while (game.news() != MineGame::News::Towed && game.seconds() < 120.0f)
    {
        deepest = std::max(deepest, game.depth());
        game.advance(kFrame);
    }
    expect(game.news() == MineGame::News::Towed && game.depth() == 0 && !game.won() &&
               deepest < MineGame::kDeep - 3,
           "the first drill and tank do not reach it: towed home");
    expect(!game.buy(MineGame::Part::Drill) || game.coins() >= 0, "nothing is bought on credit");
}
} // namespace

int main()
{
    CTrack heap; // every point dragged into one place
    heap.points.assign(6, ControlPoint(Pnt3f(3.0f, 5.0f, -2.0f)));
    RidePath none;
    none.build(heap);
    const Pnt3f at = none.place(4.0f).at;
    expect(none.empty() && std::isfinite(at.x + at.y + at.z) && none.parameter(4.0f) == 0.0f,
           "a track without any length is no path, and does no harm");
    checkShoot();
    checkPhoto();
    checkRace();
    checkPark();
    checkBeat();
    checkEscape();
    checkStop();
    checkSurvive();
    checkSmash();
    checkGuard();
    checkSnake();
    checkTwist();
    checkDispatch();
    checkMine();
    return failures == 0 ? 0 : 1;
}
