// Plays the four mini games on a board without a window. Snake Train: careful gets long, the
// tunnels are for ever, its own wagons end it. Rail Twist: every piece can be joined, nobody
// turning them never arrives. Train Dispatcher: switching by colour is never wrong, leaving it
// alone ends it. Deep Miner: who digs, sells and buys gets to the crystal, the first drill does not.
#include "DispatchGame.h"
#include "MineGame.h"
#include "SnakeGame.h"
#include "TwistGame.h"

#include <algorithm>
#include <cstdio>

#include "Expect.h"

namespace
{
constexpr float kFrame = 1.0f / 60.0f;

void checkSnake()
{
    SnakeGame game;
    int least = 1000;
    for (unsigned int seed = 1; seed <= 5; ++seed)
    {
        game.start(seed);
        for (int frame = 0; frame < 60 * 600 && !game.over(); ++frame)
        {
            if (frame % 4 == 0) // (it looks at the whole board; a square takes 8 frames)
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
    // two taps, each let go before the game goes on, the second while it still digs
    game.start(1);
    game.go(MineGame::Way::Down);
    game.go(MineGame::Way::None);
    game.advance(kFrame);
    game.go(MineGame::Way::Down);
    game.go(MineGame::Way::None);
    while (game.seconds() < 8.0f)
        game.advance(kFrame);
    expect(game.depth() == 2, "a tap is one square, however short");
    expect(!game.buy(MineGame::Part::Drill) || game.coins() >= 0, "nothing is bought on credit");
}
} // namespace

int main()
{
    checkSnake();
    checkTwist();
    checkDispatch();
    checkMine();
    return failures == 0 ? 0 : 1;
}
