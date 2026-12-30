// Someone on foot among blocks (PlayerController), without a window: they stand
// on them, walk up and down steps without a jump, jump and pull themselves up,
// float and swim, and glide: down slowly, up in warm air, and on as fast as the
// train they jumped off. On the rails (RailNetwork) they walk over a bridge of
// nothing else; the cars of a train (TrainModel's size) stop them, push them
// aside and carry them on their roofs; and their stride goes with their way.
#include "PlayerController.h"
#include "RailNetwork.h"
#include "TrainModel.h"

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

Player::Input under(float ahead, float pitch, bool rise = false, bool sink = false)
{
    Player::Input input;
    input.ahead = ahead;
    input.pitch = pitch;
    input.rise = rise;
    input.sink = sink;
    return input;
}

void dives()
{
    constexpr float kFloating = Player::kSea - Player::kFloats;
    Player player;
    int stirred = 0;
    // a bed 60 units down, that rises a block at a time towards a ledge and the shore
    const auto top = [](int bx, int) {
        return bx < 12 ? -24 : (bx < 20 ? -24 + (bx - 12) : (bx < 40 ? -14 : 1));
    };
    Player::World world = blocks(top);
    world.ripple = [&](float, float, float) { ++stirred; };
    player.setWorld(world);
    player.place(Pnt3f(0.0f, -4.0f, 0.0f));
    pass(player, 2.0f);
    expect(player.mode() == Player::Mode::Swim && !player.diving(), "it floats at first");
    pass(player, 1.0f, under(1.0f, -0.3f));
    expect(!player.diving() && player.feet().y > kFloating - 0.3f,
           "looking down a little it swims on at the surface");

    // down with the key, to where the feet are 20 under
    player.place(Pnt3f(0.0f, -4.0f, 0.0f));
    pass(player, 1.0f);
    const auto to = [&](float y, const Player::Input &input) {
        for (int i = 0; i < 1200 && (input.sink || input.pitch < 0.0f ? player.feet().y > y
                                                                      : player.feet().y < y);
             ++i)
            pass(player, 1.0f / 60.0f, input);
    };
    to(-20.0f, under(0.0f, 0.0f, false, true));
    expect(player.diving() && player.feet().y <= -20.0f && player.feet().y > -21.0f,
           "it dives to 20 under the sea");
    pass(player, 1.0f); // (a gentle end to its way)
    const float stays = player.feet().y;
    expect(stays > -24.0f, "and comes to rest there");
    stirred = 0;
    float off = 0.0f;
    pass(player, 30.0f, {}, [&] { off = (std::max)(off, std::fabs(player.feet().y - stays)); });
    expect(player.diving() && off < 0.1f && std::fabs(player.velocity().y) < 0.01f,
           "left alone it stays as deep as it is");
    expect(std::fabs(player.eye().y - player.feet().y - Player::kEyes) < 0.01f &&
               player.eye().y < Player::kSea,
           "its eyes with it, under water");
    pass(player, 1.0f, under(1.0f, 0.0f));
    expect(std::fabs(player.feet().y - stays) < 0.1f && player.feet().x > 5.0f,
           "looking level it swims on level");
    expect(stirred == 0, "nothing of it is seen on the surface");
    expect(player.jump() == Player::Did::Nothing && player.mode() == Player::Mode::Swim,
           "nobody leaps out from down there");
    expect(player.depth() > 15.0f, "it knows how deep it is");

    // to the bed, where it looks and with the key; never into it
    player.place(Pnt3f(-60.0f, -4.0f, 0.0f));
    pass(player, 1.0f);
    float lowest = 0.0f;
    bool fits = true;
    const auto look = [&] {
        lowest = (std::min)(lowest, player.feet().y);
        fits = fits && player.fits(player.feet());
    };
    pass(player, 9.0f, under(1.0f, -1.2f), look);
    const float bed = -24 * kBlock;
    expect(lowest > bed - 0.05f && lowest < bed + 0.2f, "down to the bed of the sea, no further");
    expect(player.mode() == Player::Mode::Swim && fits, "where it goes on swimming");
    // over the steps of the bed, and against the ledge: up each, never in one
    pass(player, 14.0f, under(1.0f, 0.0f, false, true), look);
    expect(fits, "it is never in a block");
    expect(player.feet().y > bed + 5.0f * kBlock, "it goes up over the steps of the bed");
    const float wall = 20 * kBlock;
    player.place(Pnt3f(wall - 6.0f, -48.0f, 0.0f));
    pass(player, 3.0f, under(1.0f, 0.0f), look);
    expect(fits && player.feet().x < wall && player.feet().x > wall - 1.5f && player.diving(),
           "a wall under water stops it");

    // up again: by the key, and where it looks
    const auto up = [&](const Player::Input &input, const char *what) {
        player.place(Pnt3f(0.0f, -30.0f, 0.0f));
        pass(player, 0.5f);
        expect(player.diving(), "put down there it dives");
        pass(player, 6.0f, input);
        expect(player.mode() == Player::Mode::Swim && !player.diving() &&
                   std::fabs(player.feet().y - kFloating) < 0.4f,
               what);
    };
    up(under(0.0f, 0.0f, true), "up with the jump key, and it floats again");
    up(under(1.0f, 1.0f), "and by swimming where it looks");
    expect(player.jump() == Player::Did::Jumped, "from the surface it leaps out again");
    // onto a dock as high as a block over the water
    player.setWorld(blocks([](int bx, int) { return bx < 4 ? -24 : 1; }));
    player.place(Pnt3f(2.0f, -30.0f, 0.0f));
    pass(player, 5.0f, under(0.0f, 0.0f, true));
    expect(player.jump() == Player::Did::Jumped, "at the dock");
    pass(player, 1.5f, under(1.0f, 0.0f, true));
    expect(player.mode() == Player::Mode::Ground && std::fabs(player.feet().y - kBlock) < 0.05f,
           "it hops up onto it");
    // deep under a cliff no shore can be climbed
    player.place(Pnt3f(2.0f, -40.0f, 0.0f));
    pass(player, 3.0f, under(1.0f, 0.0f));
    expect(player.diving() && player.feet().y < -35.0f, "from deep down nobody climbs ashore");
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
// Rails from (0, 47, 0) towards +x, up a slope from 100 on, over nothing.
RailNetwork bridge()
{
    RailNetwork net;
    RailNetwork::Land land;
    land.ground = [](float, float) { return -40.0f; };
    land.builtUp = [](float, float, float) { return false; };
    net.start(land);
    std::vector<Pnt3f> points;
    for (int i = -1; i <= 31; ++i)
    {
        const float x = 10.0f * static_cast<float>(i);
        points.emplace_back(x, 47.0f + 0.3f * (std::min)(80.0f, (std::max)(0.0f, x - 100.0f)),
                            0.0f);
    }
    const int a = net.addOld(points[1], Pnt3f(1, 0, 0)),
              b = net.addOld(points[points.size() - 2], Pnt3f(1, 0, 0));
    net.addOld(a, b, points);
    return net;
}

Player::World over(const RailNetwork &net, float ground = -40.0f)
{
    Player::World world;
    world.solid = [ground](float, float y, float) { return y < ground; };
    world.ground = [ground](float, float) { return ground; };
    world.water = [](float, float, float) { return Player::kDry; };
    world.rails = [&net](float x, float low, float high, float z) {
        return net.railBlocks(x, low, high, z);
    };
    return world;
}

void rails()
{
    using Bed = RailNetwork::Bed;
    const RailNetwork net = bridge();
    Player player;
    player.setWorld(over(net));
    player.place(Pnt3f(5.0f, 60.0f, 0.0f));
    pass(player, 2.0f);
    expect(player.mode() == Player::Mode::Ground &&
               std::fabs(player.feet().y - 47.0f - Bed::kSleeperTop) < 0.1f,
           "it lands between the rails of a bridge");
    // along it, up the slope, at a walk, a run and with slow frames
    for (const float frame : {1.0f / 120.0f, 1.0f / 60.0f, 1.0f / 20.0f})
    {
        player.place(Pnt3f(5.0f, 48.0f, 0.0f));
        float under = 0.0f, jolt = 0.0f, before = player.shown().y, slowest = 1.0e9f;
        bool flew = false;
        for (float s = 0.0f; s < 10.0f; s += frame)
        {
            player.advance(frame, ahead(frame < 0.01f));
            const Pnt3f at = player.feet();
            under = (std::max)(under, net.railSurfaceAt(at.x, at.y, at.z) - at.y);
            flew = flew || player.mode() != Player::Mode::Ground;
            jolt = (std::max)(jolt, std::fabs(player.shown().y - before) / frame);
            before = player.shown().y;
            slowest = s > 0.5f ? (std::min)(slowest, player.speed()) : slowest;
        }
        expect(player.feet().x > 130.0f && player.feet().y > 55.0f && !flew && under < 0.05f,
               "it walks over the bridge and does not fall through");
        expect(slowest > 0.9f * Player::kWalk, "the sleepers do not hold it up");
        expect(jolt < 14.0f, "and it goes up them smoothly");
    }
    // across: over both rails, without a jump, and down at the edge
    player.place(Pnt3f(50.0f, 48.0f, 0.0f));
    Player::Input aside = ahead();
    aside.heading = 1.5707963f;
    float highest = 0.0f, last = 0.0f;
    pass(player, 1.0f, aside, [&] {
        highest = (std::max)(highest, player.feet().y);
        if (player.mode() == Player::Mode::Ground && player.feet().y > 40.0f)
            last = player.feet().z;
    });
    expect(std::fabs(highest - 47.0f - Bed::kRailTop) < 0.1f, "up on a rail by itself");
    expect(last > 2.0f && last < Bed::kDeckHalf + 1.2f, "the track ends where one sees it end");
    expect(player.feet().y < 45.0f, "and there one falls");
    // from under it: a roof
    player.setWorld(over(net, 38.0f));
    player.place(Pnt3f(50.0f, 38.0f, 0.0f));
    expect(std::fabs(player.feet().y - 38.0f) < 0.1f, "there is room under a bridge");
    player.jump();
    highest = 0.0f;
    pass(player, 0.6f, {}, [&] { highest = (std::max)(highest, player.feet().y); });
    expect(highest + Player::kHeight < 47.0f + Bed::kDeckBottom + 0.05f,
           "nobody jumps through it from below");
    // from the ground up on a track that lies on it, from the side
    player.setWorld(over(net, 45.6f));
    player.place(Pnt3f(50.0f, 45.6f, -8.0f));
    bool jumped = false;
    pass(player, 1.2f, aside, [&] { jumped = jumped || player.mode() != Player::Mode::Ground; });
    expect(!jumped && player.feet().z > 5.0f && std::fabs(player.feet().y - 45.6f) < 0.1f,
           "over a crossing it walks, up and down again");
}

// A coach at (x, 0, z), its floor over ground at 0, turned by `turn`.
Player::Box coach(float x, float z, float turn, float speed)
{
    Player::Box box;
    const float half = 0.5f * (TrainModel::kGrandTop - TrainModel::kGrandBottom);
    box.forward = Pnt3f(std::cos(turn), 0.0f, std::sin(turn));
    box.side = Pnt3f(-std::sin(turn), 0.0f, std::cos(turn));
    box.half = Pnt3f(TrainModel::kGrandHalfWidth, half, 5.9f);
    box.at = Pnt3f(x, TrainModel::kGrandBottom + half, z);
    box.velocity = Pnt3f(box.forward.x * speed, 0.0f, box.forward.z * speed);
    return box;
}
// How far the middle of a body is out of its side and its ends.
float outOf(const Player::Box &box, const Pnt3f &feet)
{
    const float dx = feet.x - box.at.x, dz = feet.z - box.at.z;
    return (std::max)(std::fabs(dx * box.side.x + dz * box.side.z) - box.half.x,
                      std::fabs(dx * box.forward.x + dz * box.forward.z) - box.half.z);
}

void cars()
{
    const Player::World flat = blocks([](int, int) { return 0; });
    Player player;
    player.setWorld(flat);
    // into its side, however it stands
    for (const float turn : {0.0f, 0.4f, 0.785f, 1.2f, 1.5707963f})
    {
        const Player::Box car = coach(20.0f, 0.0f, turn, 0.0f);
        player.setBoxes({car});
        player.place(Pnt3f(0.0f, 0.0f, 0.5f));
        float least = 1.0e9f;
        bool climbed = false;
        pass(player, 3.0f, ahead(true), [&] {
            least = (std::min)(least, outOf(car, player.feet()));
            climbed = climbed || player.feet().y > 0.1f;
        });
        expect(least > 0.6f && !climbed, "a car is solid from every side");
        expect(turn < 0.3f || turn > 1.5f || player.feet().x > 20.0f, "and one goes along it");
    }
    // beside it on a platform there is room
    player.setBoxes({coach(0.0f, 0.0f, 0.0f, 0.0f)});
    const Pnt3f beside(0.0f, 0.0f, TrainModel::kGrandHalfWidth + Player::kHalfWidth + 0.1f);
    expect(player.fits(beside), "one can stand right beside it");
    player.place(beside);
    pass(player, 1.0f);
    expect(std::fabs(player.feet().z - beside.z) < 0.01f && player.feet().y < 0.05f,
           "and it does not push");
    // one that comes: aside, out of its way
    for (const float speed : {12.0f, 60.0f, 125.0f})
    {
        player.place(Pnt3f(0.0f, 0.0f, 0.8f));
        bool in = false;
        float x = -40.0f;
        for (int i = 0; i < 120; ++i)
        {
            x += speed * kFrame;
            const Player::Box car = coach(x, 0.0f, 0.0f, speed);
            player.setBoxes({car});
            player.advance(kFrame, {});
            in = in || outOf(car, player.feet()) < 0.6f;
        }
        expect(!in, "a train that comes never goes through anybody");
        expect(player.feet().z > 3.0f && player.feet().z < 12.0f &&
                   std::fabs(player.feet().x) < 14.0f,
               "it pushes them to the side, not along");
        expect(player.feet().y < 0.1f, "on the ground");
    }
    // on the roof: carried round a bend, and off it as fast
    float x = 0.0f, z = 0.0f, turn = 0.0f;
    player.setBoxes({coach(0.0f, 0.0f, 0.0f, 30.0f)});
    player.place(Pnt3f(1.0f, 9.0f, 0.5f));
    pass(player, 0.6f);
    expect(player.mode() == Player::Mode::Ground &&
               std::fabs(player.feet().y - TrainModel::kGrandTop) < 0.05f,
           "one can stand on its roof");
    for (int i = 0; i < 180; ++i)
    {
        turn += 0.5f * kFrame;
        x += 30.0f * kFrame * std::cos(turn);
        z += 30.0f * kFrame * std::sin(turn);
        player.setBoxes({coach(x, z, turn, 30.0f)});
        player.advance(kFrame, {});
    }
    expect(std::hypot(player.feet().x - x, player.feet().z - z) < 1.6f &&
               std::fabs(player.feet().y - TrainModel::kGrandTop) < 0.1f,
           "and goes along with it");
    expect(player.poseSpeed() < 0.1f, "standing");
    player.jump();
    pass(player, 0.1f);
    expect(player.speed() > 24.0f, "jumping off one is as fast as it");
    player.setBoxes({});
    expect(player.fits(Pnt3f(x, 1.0f, z)), "and when it is gone, it is gone");
}

void strides()
{
    const float turn = 6.2831853f;
    Player player;
    player.setWorld(blocks([](int, int) { return 0; }));
    player.place(Pnt3f(0.0f, 0.0f, 0.0f));
    pass(player, 0.5f);
    const float rest = player.stridePhase();
    pass(player, 1.0f);
    expect(player.stridePhase() == rest && player.poseSpeed() < 0.01f, "at rest it stands still");
    // walking, running, and to a stop: on and on, and by its way
    float strides = 0.0f, before = rest, most = 0.0f, back = 0.0f, pace = 0.0f, jump = 0.0f;
    const auto follow = [&] {
        float on = player.stridePhase() - before;
        on += on < -0.5f * turn ? turn : 0.0f;
        before = player.stridePhase();
        strides += on / turn;
        most = (std::max)(most, on);
        back = (std::min)(back, on);
        jump = (std::max)(jump, std::fabs(player.poseSpeed() - pace));
        pace = player.poseSpeed();
        expect(before >= 0.0f && before < turn + 0.001f && pace >= 0.0f && pace <= 1.0f,
               "within its bounds");
    };
    pass(player, 3.0f, ahead(), follow);
    const float walks = strides, walked = player.feet().x;
    expect(player.poseSpeed() > 0.5f && player.poseSpeed() < 0.7f, "a walk is not a run");
    pass(player, 3.0f, ahead(true), follow);
    const float runs = strides - walks, ran = player.feet().x - walked;
    expect(player.poseSpeed() > 0.95f, "a run is");
    pass(player, 1.0f, {}, follow);
    std::printf("on foot: %.1f units a stride walking, %.1f running, %.1f and %.1f strides a "
                "second\n",
                walked / walks, ran / runs, walks / 3.0f, runs / 3.0f);
    expect(walked / walks > 4.0f && walked / walks < 7.0f && ran / runs > walked / walks &&
               ran / runs < 8.0f,
           "a step is as long as legs are");
    expect(back >= 0.0f && most < 0.1f * turn, "the legs go on smoothly, and never back");
    expect(jump < 0.2f && player.poseSpeed() < 0.05f, "and come to rest softly");
    // against a wall the legs stop, whatever is held
    player.setWorld(blocks([](int bx, int) { return bx < 4 ? 0 : 4; }));
    player.place(Pnt3f(5.0f, 0.0f, 0.0f));
    pass(player, 2.0f, ahead());
    const float stands = player.stridePhase();
    pass(player, 0.5f, ahead());
    expect(player.stridePhase() == stands && player.poseSpeed() < 0.05f,
           "nobody walks on the spot at a wall");
    // in the water they kick, at rest too
    player.setWorld(blocks([](int, int) { return -12; }));
    player.place(Pnt3f(0.0f, -4.0f, 0.0f));
    pass(player, 3.0f);
    const float kicks = player.stridePhase();
    pass(player, 0.4f);
    expect(player.mode() == Player::Mode::Swim && player.stridePhase() != kicks, "and treads");
}
} // namespace

int main()
{
    ground();
    steps();
    jumps();
    water();
    dives();
    glides();
    jumpsOff();
    rails();
    cars();
    strides();
    if (failures == 0)
        std::printf("PlayerController: all right\n");
    return failures == 0 ? 0 : 1;
}
