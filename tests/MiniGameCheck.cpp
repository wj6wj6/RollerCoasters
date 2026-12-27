// Plays the four mini games without a window. Ride and Shoot: who aims hits, a run of hits is
// worth more, the dragon can be beaten, and missing never ends it. Photo Safari: nearer and more
// in the middle is a better picture, rock hides, a ride fills an album. Cart Race: careful wins,
// always holding the key flies off and still comes round, the race ends. My Theme Park: guests
// come and pay, what is bought makes the ride better, and five stars can be had in a while.
#include "LandWorld.h"
#include "ParkGame.h"
#include "PhotoGame.h"
#include "RaceGame.h"
#include "ShootGame.h"

#include <cmath>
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
    float best = game.rating().excitement;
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
        const ParkGame::Rating &r = game.rating();
        if (std::getenv("PARK"))
            std::printf("   %4.0f s %s: %.1f  speed %.0f drop %.0f air %.1f side %.1f long %.0f "
                        "scenery %d\n",
                        static_cast<double>(game.seconds()), ParkGame::offer(next).name,
                        static_cast<double>(r.excitement), static_cast<double>(r.topSpeed),
                        static_cast<double>(r.drop), static_cast<double>(r.air),
                        static_cast<double>(r.side), static_cast<double>(r.length), r.scenery);
        best = r.excitement > best ? r.excitement : best;
    }
    expect(stars == ParkGame::kStars && game.seconds() > 240.0f && game.seconds() < 1200.0f,
           "buying what the shop has makes a park of five stars, in 4 to 20 minutes");
}
} // namespace

int main()
{
    checkShoot();
    checkPhoto();
    checkRace();
    checkPark();
    return failures == 0 ? 0 : 1;
}
