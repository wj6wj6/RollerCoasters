// Someone on foot among blocks (PlayerController), without a window: they stand
// on them, walk up and down steps without a jump, jump and pull themselves up,
// float and swim, and glide: down slowly, up in warm air, and on as fast as the
// train they jumped off.
#include "PlayerController.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    if (!ok)
    {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

using Player = PlayerController;
constexpr float kBlock = Player::kBlock;
constexpr float kFrame = 1.0f / 60.0f;

// Blocks up to `layers(bx, bz)`, the ground's top at that many blocks.
Player::World blocks(std::function<int(int bx, int bz)> layers)
{
    const auto top = [layers = std::move(layers)](float x, float z) {
        return kBlock * static_cast<float>(layers(static_cast<int>(std::floor(x / kBlock)),
                                                  static_cast<int>(std::floor(z / kBlock))));
    };
    Player::World world;
    world.solid = [top](float x, float y, float z) { return y < top(x, z); };
    world.ground = top;
    return world;
}

Player::Input ahead(bool fast = false)
{
    Player::Input input;
    input.ahead = 1.0f;
    input.fast = fast;
    return input; // (heading 0: towards +x)
}

void pass(Player &player, float seconds, const Player::Input &input = {},
          const std::function<void()> &each = {})
{
    const int frames = static_cast<int>(std::lround(seconds / kFrame));
    for (int i = 0; i < frames; ++i)
    {
        player.advance(kFrame, input);
        if (each)
            each();
    }
}

void ground()
{
    Player player;
    player.setWorld(blocks([](int, int) { return 4; }));
    player.place(Pnt3f(0.0f, 30.0f, 0.0f));
    expect(player.mode() == Player::Mode::Air, "over the ground it is in the air");
    pass(player, 2.0f);
    expect(player.mode() == Player::Mode::Ground, "it lands");
    expect(std::fabs(player.feet().y - 4.0f * kBlock) < 0.05f, "its feet are on the block");
    player.place(Pnt3f(0.0f, 1.0f, 0.0f));
    expect(std::fabs(player.feet().y - 4.0f * kBlock) < 0.2f, "put into the ground it is on it");
    pass(player, 1.0f, ahead());
    expect(std::fabs(player.speed() - Player::kWalk) < 0.3f, "it walks at a walk");
    pass(player, 1.0f, ahead(true));
    expect(std::fabs(player.speed() - Player::kRun) < 0.3f, "and runs");
    pass(player, 1.0f);
    expect(player.speed() < 0.1f, "and stands when nothing is held");
    // aside is to the right of where it looks
    const float z = player.feet().z;
    Player::Input right;
    right.aside = 1.0f;
    pass(player, 0.5f, right);
    expect(player.feet().z > z + 4.0f, "right of +x is +z");
    // at any frame rate about the same way
    float ways[2];
    for (int k = 0; k < 2; ++k)
    {
        player.place(Pnt3f(0.0f, 10.0f, 0.0f));
        const int frames = k == 0 ? 20 : 240;
        for (int i = 0; i < frames; ++i)
            player.advance(1.0f / static_cast<float>(frames), ahead());
        ways[k] = player.feet().x;
    }
    expect(std::fabs(ways[0] - ways[1]) < 0.2f, "the frame rate does not matter");
}

void steps()
{
    // stairs up, a block each two, a landing, and down again
    const auto stairs = [](int bx, int) {
        const int up = (std::min)(6, (std::max)(0, bx / 2));
        return bx < 20 ? 2 + up : (std::max)(2, 8 - (bx - 20));
    };
    Player player;
    player.setWorld(blocks(stairs));
    player.place(Pnt3f(-5.0f, 2.0f * kBlock, 0.0f));
    bool flew = false;
    float slowest = 1.0e9f, jolt = 0.0f, before = player.shown().y;
    pass(player, 0.5f, ahead());
    pass(player, 5.5f, ahead(), [&] {
        flew = flew || player.mode() != Player::Mode::Ground;
        slowest = (std::min)(slowest, player.speed());
        jolt = (std::max)(jolt, std::fabs(player.shown().y - before));
        before = player.shown().y;
    });
    expect(player.feet().x > 60.0f, "it walks over the stairs");
    expect(std::fabs(player.feet().y - 2.0f * kBlock) < 0.05f, "and is down again behind them");
    expect(!flew, "its feet never leave the steps");
    expect(slowest > 0.95f * Player::kWalk, "they do not hold it up");
    expect(jolt < 0.35f * kBlock, "the eye goes up smoothly");

    // two blocks are a wall
    player.setWorld(blocks([](int bx, int) { return bx < 4 ? 2 : 4; }));
    player.place(Pnt3f(0.0f, 2.0f * kBlock, 0.0f));
    pass(player, 2.0f, ahead());
    expect(player.feet().x < 4.0f * kBlock && player.feet().y < 2.1f * kBlock,
           "a wall of two blocks stops it");
    // ... along which it goes on
    Player::Input slanted = ahead();
    slanted.aside = 1.0f;
    pass(player, 1.0f, slanted);
    expect(player.feet().z > 6.0f, "it goes along a wall");
}

void jumps()
{
    Player player;
    player.setWorld(blocks([](int, int) { return 2; }));
    player.place(Pnt3f(0.0f, 2.0f * kBlock, 0.0f));
    const float from = player.feet().y;
    float highest = from;
    expect(player.jump() == Player::Did::Jumped, "it jumps");
    pass(player, 1.0f, {}, [&] { highest = (std::max)(highest, player.feet().y); });
    expect(highest - from > 1.2f * kBlock && highest - from < 1.7f * kBlock,
           "over a block, not over two");
    expect(player.mode() == Player::Mode::Ground, "and is back");

    // onto a wall of two blocks: a jump, and it pulls itself up
    player.setWorld(blocks([](int bx, int) { return bx < 4 ? 2 : 4; }));
    player.place(Pnt3f(3.5f, 2.0f * kBlock, 0.0f));
    pass(player, 0.4f, ahead());
    player.jump();
    pass(player, 0.8f, ahead());
    expect(player.feet().x > 4.0f * kBlock && std::fabs(player.feet().y - 4.0f * kBlock) < 0.05f,
           "a ledge a block over its jump is climbed");
    // three are too many
    player.setWorld(blocks([](int bx, int) { return bx < 4 ? 2 : 5; }));
    player.place(Pnt3f(3.5f, 2.0f * kBlock, 0.0f));
    pass(player, 0.4f, ahead());
    player.jump();
    pass(player, 1.0f, ahead());
    expect(player.feet().x < 4.0f * kBlock, "three blocks are not");

    // a moment over the edge it still jumps
    player.setWorld(blocks([](int bx, int) { return bx < 4 ? 20 : 0; }));
    player.place(Pnt3f(0.0f, 20.0f * kBlock, 0.0f));
    while (player.mode() == Player::Mode::Ground)
        player.advance(kFrame, ahead());
    pass(player, 0.05f, ahead());
    expect(player.jump() == Player::Did::Jumped, "it may jump a little late");

    // a low roof
    Player::World roofed = blocks([](int, int) { return 2; });
    roofed.solid = [](float, float y, float) { return y < 5.0f || (y > 10.0f && y < 12.5f); };
    player.setWorld(roofed);
    player.place(Pnt3f(0.0f, 5.0f, 0.0f));
    player.jump();
    pass(player, 0.3f, {}, [&] {
        expect(player.feet().y + Player::kHeight < 10.05f, "its head stays under a roof");
    });
}

void water()
{
    Player player;
    int stirred = 0;
    float hardest = 0.0f;
    Player::World world = blocks([](int bx, int) { return bx < 12 ? -12 : 1; });
    world.ripple = [&](float, float, float strength) {
        ++stirred;
        hardest = (std::max)(hardest, strength);
    };
    player.setWorld(world);
    player.place(Pnt3f(0.0f, 40.0f, 0.0f));
    pass(player, 2.0f);
    expect(player.mode() == Player::Mode::Swim, "in the sea it swims");
    expect(stirred > 0 && hardest > 0.6f, "falling in stirs the water");
    pass(player, 4.0f);
    expect(std::fabs(player.feet().y - (Player::kSea - Player::kFloats)) < 0.3f, "it floats");
    expect(player.eye().y > Player::kSea, "its eyes over the water");
    pass(player, 60.0f);
    expect(player.mode() == Player::Mode::Swim, "and never drowns");
    stirred = 0;
    pass(player, 2.0f, ahead());
    expect(stirred >= 3, "swimming leaves ripples");
    expect(std::fabs(player.speed() - Player::kSwim) < 0.5f, "it swims at its own speed");
    // the shore is a block and a half over the water, and deep right before it
    pass(player, 2.5f, ahead());
    expect(player.mode() == Player::Mode::Ground && std::fabs(player.feet().y - kBlock) < 0.05f,
           "it climbs out at the shore");

    player.place(Pnt3f(0.0f, -4.0f, 0.0f));
    pass(player, 0.5f);
    expect(player.jump() == Player::Did::Jumped, "it leaps out of the water");
    float highest = -10.0f;
    pass(player, 0.5f, {}, [&] { highest = (std::max)(highest, player.feet().y); });
    expect(highest > Player::kSea, "over it");

    // a lake up on a hill, and a dry tunnel under the sea
    world = blocks([](int, int) { return 10; });
    world.water = [](float, float y, float) { return y < 35.0f ? 35.0f : Player::kDry; };
    player.setWorld(world);
    player.place(Pnt3f(0.0f, 45.0f, 0.0f));
    pass(player, 4.0f);
    expect(player.mode() == Player::Mode::Swim && std::fabs(player.feet().y - 32.0f) < 0.3f,
           "it floats in a lake as well");
    world = blocks([](int, int) { return -12; });
    world.water = [](float, float, float) { return Player::kDry; };
    player.setWorld(world);
    player.place(Pnt3f(0.0f, -30.0f, 0.0f));
    pass(player, 1.0f);
    expect(player.mode() == Player::Mode::Ground, "where it is dry under the sea it walks");
}

void glides()
{
    Player player;
    player.setWorld(blocks([](int, int) { return 0; }));
    player.place(Pnt3f(0.0f, 200.0f, 0.0f));
    pass(player, 1.0f, ahead());
    const float falls = -player.velocity().y;
    expect(falls > 40.0f, "it falls");
    expect(player.jump() == Player::Did::Opened && player.gliding(), "the paraglider opens");
    pass(player, 2.0f, {});
    const float high = player.feet().y, along = player.feet().x;
    pass(player, 4.0f, {});
    const float sank = high - player.feet().y;
    expect(sank > 12.0f && sank < 24.0f, "it sinks gently");
    expect(player.feet().x - along > 4.0f * sank, "and goes much further than down");
    expect(std::fabs(player.altitude() - player.feet().y) < 0.1f, "it knows how high it is");
    // it turns to where one looks
    Player::Input south;
    south.heading = 1.5707963f;
    pass(player, 3.0f, south);
    expect(player.velocity().z > 0.95f * player.speed(), "it flies where one looks");
    // braking and diving
    Player::Input input;
    input.ahead = -1.0f;
    pass(player, 4.0f, input);
    expect(player.speed() < Player::kSlowGlide + 1.5f, "it brakes");
    const float slow = -player.velocity().y;
    input.ahead = 1.0f;
    pass(player, 4.0f, input);
    expect(player.speed() > Player::kDive - 1.0f && -player.velocity().y > slow, "and dives");
    expect(player.jump() == Player::Did::Stowed && !player.gliding(), "it is put away");
    pass(player, 6.0f);
    expect(player.mode() == Player::Mode::Ground, "no fall hurts");
    player.jump();
    pass(player, 0.05f);
    expect(player.jump() == Player::Did::Opened, "it opens right after a jump, too");
    pass(player, 7.0f);
    expect(player.mode() == Player::Mode::Ground, "and is gone on the ground");

    // warm air carries it up, to where it ends
    player.setThermals({{0.0f, 0.0f, 80.0f, 160.0f, 16.0f}});
    expect(player.updraft(Pnt3f(0.0f, 50.0f, 0.0f)) > 15.0f &&
               player.updraft(Pnt3f(90.0f, 50.0f, 0.0f)) == 0.0f &&
               player.updraft(Pnt3f(0.0f, 170.0f, 0.0f)) == 0.0f,
           "the air rises only over there");
    player.place(Pnt3f(0.0f, 60.0f, 0.0f));
    player.jump();
    float fastest = 0.0f;
    Player::Input round;
    round.ahead = -1.0f;
    for (int i = 0; i < 60 * 25; ++i) // (in circles)
    {
        round.heading += 1.2f * kFrame;
        player.advance(kFrame, round);
        fastest = (std::max)(fastest, player.velocity().y);
    }
    expect(player.feet().y > 110.0f && player.feet().y < 165.0f, "it rises over a warm spring");
    expect(fastest > 4.0f && fastest < 16.0f, "softly");
    std::printf("in the warm air: up to %.0f, at most %.1f a second\n", player.feet().y, fastest);
}

void jumpsOff()
{
    Player player;
    player.setWorld(blocks([](int, int) { return 0; }));
    // a train at 110, up a slope to the south west
    const Pnt3f on(-0.6f, 0.3f, 0.74f);
    const float flat = std::hypot(on.x, on.z);
    player.eject(Pnt3f(0.0f, 80.0f, 0.0f), on, 110.0f);
    expect(std::fabs(player.speed() - 110.0f) < 0.1f, "it goes on as fast as the train");
    expect(player.velocity().x < -0.99f * 110.0f * 0.6f / flat &&
               player.velocity().z > 0.99f * 110.0f * 0.74f / flat,
           "and the same way");
    expect(player.velocity().y >= Player::kThrow, "and up, off it");
    pass(player, 0.1f);
    expect(player.jump() == Player::Did::Opened, "the paraglider opens at once");
    Player::Input input;
    input.heading = std::atan2(on.z, on.x);
    pass(player, 1.0f, input);
    expect(player.speed() > 75.0f, "most of the speed is still there under it");
    const float high = player.feet().y;
    pass(player, 5.0f, input);
    expect(player.feet().y > high - 5.0f * Player::kSinks, "fast it hardly sinks");
    expect(std::hypot(player.feet().x, player.feet().z) > 250.0f, "and gets far");

    // with the key held it opens by itself at the top; without it does not
    for (const bool held : {true, false})
    {
        player.eject(Pnt3f(0.0f, 80.0f, 0.0f), on, 60.0f);
        input.rise = held;
        pass(player, 1.0f, input);
        expect(player.gliding() == held, "it opens at the top while the key is held");
    }
}
} // namespace

int main()
{
    ground();
    steps();
    jumps();
    water();
    glides();
    jumpsOff();
    if (failures == 0)
        std::printf("PlayerController: all right\n");
    return failures == 0 ? 0 : 1;
}
