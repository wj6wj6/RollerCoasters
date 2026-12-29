// Can one get to what is worked by hand on the ruined railway of Light the
// Archipelago (WorkPlaces), with what one has from the start, the way it was
// meant? The real PlayerController on the real blocks, with the machines solid:
// up the steps of the signal cabin; swimming to the pier of the swing bridge;
// diving into the valve house; up the harbour's tower and over the hole in its
// gallery; up in the warm air and down on the crag. And not by walking where it
// is for the paraglider. The same for what was left behind (Expedition::Relic),
// and to the rope of the great bell.
#include "Archipelago.h"
#include "Expect.h"
#include "ExpeditionPuzzles.h"
#include "HandWorks.h"
#include "MachineShapes.h"
#include "PlayerController.h"
#include "Realm.h"
#include "RelicShapes.h"
#include "WorkPlaces.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
using namespace WorkPlaces;
constexpr float kStep = 1.0f / 30.0f;
constexpr float kBlock = Land::kBlock;

Archipelago &world()
{
    static Archipelago isles;
    return isles;
}

int madeAt(float x, float y, float z)
{
    const int cx = Realm::Land3D::chunkOf(x), cz = Realm::Land3D::chunkOf(z);
    if (Realm::Land3D::onMap(cx, cz))
        world().land().chunk(cx, cz);
    return world().blockAt(x, y, z);
}

bool solid(float x, float y, float z)
{
    const int b = madeAt(x, y, z);
    return b != Land::AIR && b != Land::WATER && !Land::isLeafBlock(b);
}

struct Walker
{
    PlayerController player;
    const char *what;

    Walker(const char *name, const HandWorks &works) : what(name)
    {
        PlayerController::World land;
        land.solid = solid;
        land.ground = [](float x, float z) {
            madeAt(x, 0.0f, z);
            return world().ground(x, z);
        };
        land.water = [](float, float y, float) {
            return y < PlayerController::kSea ? PlayerController::kSea : PlayerController::kDry;
        };
        player.setWorld(land);
        MachineShapes::State state;
        state.works = &works;
        std::vector<TrainModel::CarBox> cars;
        MachineShapes::boxes(state, cars);
        std::vector<PlayerController::Box> boxes;
        for (const TrainModel::CarBox &box : cars)
            boxes.push_back({box.at, box.side, box.up, box.forward, box.half});
        player.setBoxes(boxes);
        // (as JourneyPlay has it over the springs)
        const Realm::Site &springs = Realm::site(Realm::SPRINGS_TOWN);
        player.setThermals({{springs.x, springs.z, 85.0f, springs.level + 210.0f, 15.0f}});
    }
    float off(const Pnt3f &to) const
    {
        const Pnt3f feet = player.feet();
        return std::hypot(to.x - feet.x, to.z - feet.z);
    }
    // Straight there, at `y` in the water; jumping where it does not go on.
    bool go(const Pnt3f &to, float near, float seconds, bool jumps = true)
    {
        float stuck = 0.0f, best = off(to);
        for (float t = 0.0f; t < seconds; t += kStep)
        {
            const Pnt3f feet = player.feet();
            const bool swims = player.mode() == PlayerController::Mode::Swim;
            if (off(to) < near && (!swims || std::fabs(feet.y - to.y) < 2.5f))
                return true;
            PlayerController::Input input;
            input.heading = std::atan2(to.z - feet.z, to.x - feet.x);
            input.ahead = off(to) > 0.6f ? 1.0f : 0.0f;
            input.sink = swims && feet.y > to.y + 1.0f;
            input.rise = swims && feet.y < to.y - 1.0f;
            if (off(to) < best - 0.05f)
            {
                best = off(to);
                stuck = 0.0f;
            }
            else
                stuck += kStep;
            if (jumps && stuck > 0.25f && player.mode() == PlayerController::Mode::Ground)
            {
                player.jump();
                stuck = 0.0f;
            }
            player.advance(kStep, input);
        }
        const Pnt3f feet = player.feet();
        std::printf("  %s: at %.1f %.1f %.1f, %.1f from %.1f %.1f %.1f\n", what,
                    static_cast<double>(feet.x), static_cast<double>(feet.y),
                    static_cast<double>(feet.z), static_cast<double>(off(to)),
                    static_cast<double>(to.x), static_cast<double>(to.y),
                    static_cast<double>(to.z));
        return false;
    }
    // As JourneyPlay::reachOut() has it.
    bool atHand(int work) const
    {
        const Point at = control(work).at;
        const Pnt3f feet = player.feet();
        return std::hypot(at.x - feet.x, at.z - feet.z) < 3.6f && std::fabs(at.y - feet.y) < 4.5f;
    }
};

Pnt3f before(int work, float back)
{
    const Control &it = control(work);
    return Pnt3f(it.at.x - std::cos(it.way) * back, it.at.y, it.at.z - std::sin(it.way) * back);
}

// Beside the rails where the train stands before it, on the ground.
Pnt3f beside(int work, float side)
{
    const Obstacle &it = obstacle(work);
    const float x = it.at.x - it.wayX * (it.before + 4.0f) - it.wayZ * side,
                z = it.at.z - it.wayZ * (it.before + 4.0f) + it.wayX * side;
    madeAt(x, 0.0f, z);
    return Pnt3f(x, world().ground(x, z) + 0.2f, z);
}

void checkSignal(const HandWorks &works)
{
    Walker me("signal", works);
    me.player.place(beside(BROOK_SIGNAL, -6.0f));
    const Extent cabin = extentOf(BROOK_SIGNAL);
    const float x = Land::centerOf(Land::blockOf(cabin.x)),
                z = Land::centerOf(Land::blockOf(cabin.z));
    // to the foot of the steps, up them, in at the door
    expect(me.go(Pnt3f(x + 3.0f * kBlock, 0, z + 5.0f * kBlock), 1.6f, 20.0f) &&
               me.go(Pnt3f(x + 3.0f * kBlock, 0, z), 0.8f, 8.0f) &&
               me.go(Pnt3f(x, 0, z), 1.2f, 6.0f) && me.go(before(BROOK_SIGNAL, 1.6f), 1.2f, 4.0f) &&
               me.atHand(BROOK_SIGNAL),
           "up the steps of the signal cabin to its lever, on foot");
}

void checkBridge(const HandWorks &works)
{
    Walker me("bridge", works);
    const Span &it = span();
    // off the bank into the water, round to the steps of the pier
    me.player.place(Pnt3f(-898.0f, world().ground(-898.0f, -8.0f) + 0.3f, -8.0f));
    expect(me.go(Pnt3f(-915.0f, -1.5f, 0.0f), 3.0f, 20.0f) &&
               me.go(Pnt3f(it.middle.x + 24.0f, -1.5f, it.middle.z), 2.0f, 20.0f) &&
               me.go(Pnt3f(it.middle.x + 7.5f, kPierTop, it.middle.z), 1.5f, 12.0f) &&
               me.go(before(SWING_BRIDGE, 2.0f), 1.6f, 8.0f) && me.atHand(SWING_BRIDGE),
           "swimming to the pier, up its steps, to the capstan");
}

void checkGate(const HandWorks &works)
{
    Walker me("gate", works);
    const Extent house = extentOf(SEA_GATE);
    const float x = Land::centerOf(Land::blockOf(house.x)),
                z = Land::centerOf(Land::blockOf(house.z));
    const Pnt3f handle = before(SEA_GATE, 1.6f);
    me.player.place(Pnt3f(x, PlayerController::kSea - 2.0f, z + 16.0f));
    expect(me.go(Pnt3f(x, handle.y + 1.0f, z + 13.0f), 2.0f, 20.0f) &&
               me.go(Pnt3f(x, handle.y + 1.0f, z + 3.0f), 1.6f, 10.0f) &&
               me.go(handle, 1.4f, 6.0f) && me.atHand(SEA_GATE),
           "down to the bed of the bay, in at the door, to the valve");
    std::printf("  the valve is %.1f under the sea\n",
                static_cast<double>(PlayerController::kSea - control(SEA_GATE).at.y));
    expect(control(SEA_GATE).at.y < PlayerController::kSea - 10.0f, "it is a dive");
    // and up again
    expect(me.go(Pnt3f(x, handle.y + 1.0f, z + 3.0f), 1.6f, 10.0f) &&
               me.go(Pnt3f(x, handle.y + 1.0f, z + 13.0f), 2.0f, 10.0f) &&
               me.go(Pnt3f(x, PlayerController::kSea - 2.0f, z + 16.0f), 2.5f, 20.0f),
           "and out again");
}

void checkBox(const HandWorks &works)
{
    Walker me("box", works);
    const Box &box = harbourBox();
    const float tx = Land::centerOf(box.towerX), z = Land::centerOf(box.z);
    const auto step = [&](int dx, int dz) {
        return Pnt3f(tx + kBlock * static_cast<float>(dx), 0, z + kBlock * static_cast<float>(dz));
    };
    me.player.place(Pnt3f(tx + 5.5f * kBlock, static_cast<float>(box.ground) * kBlock + 0.2f,
                          z + 6.5f * kBlock));
    bool up = me.go(step(5, 3), 1.0f, 8.0f, false) && me.go(step(3, 2), 0.8f, 8.0f, false) &&
              me.go(step(1, 1), 1.2f, 8.0f) && me.go(step(-2, 1), 1.0f, 8.0f);
    for (const auto &[dx, dz] : {std::pair<int, int>{-2, 0}, {-2, -2}, {2, -2}, {2, 0}})
        up = up && me.go(step(dx, dz), 0.7f, 8.0f, false);
    expect(up && std::fabs(me.player.feet().y - static_cast<float>(box.floor) * kBlock) < 1.0f,
           "up the stairs in the harbour's tower");
    const float bx = Land::centerOf(box.x);
    expect(up && me.go(Pnt3f(bx, 0, z), 1.5f, 20.0f) &&
               me.go(before(HARBOUR_BOX, 1.8f), 1.2f, 5.0f) && me.atHand(HARBOUR_BOX),
           "along the gallery, over the hole in it, to the levers");
}

void checkBeacon(const HandWorks &works)
{
    const Crag &at = crag();
    const float x = Land::centerOf(at.x), z = Land::centerOf(at.z);
    const float top = static_cast<float>(at.floor) * kBlock;
    {
        // on foot against it from all sides
        bool climbed = false;
        for (int i = 0; i < 8; ++i)
        {
            Walker me("climb", works);
            const float a = 0.7853982f * static_cast<float>(i);
            const float fx = x + 34.0f * std::cos(a), fz = z + 34.0f * std::sin(a);
            madeAt(fx, 0.0f, fz);
            me.player.place(Pnt3f(fx, world().ground(fx, fz) + 0.3f, fz));
            const Pnt3f to(x, top, z);
            for (float t = 0.0f; t < 14.0f; t += 1.0f)
            {
                PlayerController::Input input;
                const Pnt3f feet = me.player.feet();
                input.heading = std::atan2(to.z - feet.z, to.x - feet.x) +
                                0.6f * std::sin(3.0f * t + static_cast<float>(i));
                input.ahead = 1.0f;
                for (float s = 0.0f; s < 1.0f; s += kStep)
                {
                    if (me.player.mode() == PlayerController::Mode::Ground)
                        me.player.jump();
                    me.player.advance(kStep, input);
                }
            }
            climbed = climbed || me.player.feet().y > top - 20.0f;
        }
        expect(!climbed, "nobody climbs the crag");
    }
    // from the ground of the springs' town up with the warm air, and over
    Walker me("glide", works);
    const Realm::Site &springs = Realm::site(Realm::SPRINGS_TOWN);
    bool stood = false;
    for (int i = 0; i < 40 && !stood; ++i)
    {
        const float a = 2.4f * static_cast<float>(i), r = 6.0f * std::sqrt(static_cast<float>(i));
        const float sx = springs.x + r * std::cos(a), sz = springs.z + r * std::sin(a);
        madeAt(sx, 0.0f, sz);
        me.player.place(Pnt3f(sx, world().ground(sx, sz) + 0.3f, sz));
        PlayerController::Input still;
        for (int k = 0; k < 10; ++k)
            me.player.advance(kStep, still);
        if (me.player.mode() != PlayerController::Mode::Ground)
            continue;
        me.player.jump();
        for (int k = 0; k < 7; ++k)
            me.player.advance(kStep, still);
        me.player.jump();
        // round and round while it rises
        for (float t = 0.0f; t < 40.0f && me.player.gliding(); t += kStep)
        {
            PlayerController::Input input;
            const Pnt3f feet = me.player.feet();
            const float round = std::atan2(feet.z - springs.z, feet.x - springs.x);
            input.heading = round + 1.5708f +
                            0.02f * (std::hypot(feet.x - springs.x, feet.z - springs.z) - 35.0f);
            input.ahead = 0.2f;
            me.player.advance(kStep, input);
            if (feet.y > top + 60.0f)
            {
                stood = true;
                break;
            }
        }
    }
    expect(stood, "from the ground of the town the warm air takes the paraglider up");
    std::printf("  over the town at %.0f, the crag's top is %.0f\n",
                static_cast<double>(me.player.feet().y), static_cast<double>(top));
    for (float t = 0.0f; t < 60.0f && me.player.mode() != PlayerController::Mode::Ground;
         t += kStep)
    {
        PlayerController::Input input;
        const Pnt3f feet = me.player.feet();
        input.heading = std::atan2(z - feet.z, x - feet.x);
        // slowly over it, put it away, and drop
        const float off = me.off(Pnt3f(x, 0, z));
        input.ahead =
            me.player.gliding() ? (off > 70.0f ? 0.0f : -1.0f) : (off > 1.5f ? 1.0f : 0.0f);
        if (me.player.gliding() && off < 9.0f)
            me.player.jump();
        me.player.advance(kStep, input);
    }
    expect(std::fabs(me.player.feet().y - top) < 3.0f, "one comes down on top of the crag");
    expect(me.go(before(BEACON_GATE, 2.4f), 1.4f, 6.0f) && me.atHand(BEACON_GATE), "at the fire");
}

// The cars of the yards, and the levers of their points.
void checkYards(const HandWorks &works)
{
    for (int yard = 0; yard < YARDS; ++yard)
    {
        Walker me("yard", works);
        const Pnt3f hold = before(GLIMMER_CAR + yard, 2.0f);
        const Point lever = pointsLever(yard).at;
        const Pnt3f throws(lever.x - 1.8f * std::cos(pointsLever(yard).way), lever.y,
                           lever.z - 1.8f * std::sin(pointsLever(yard).way));
        madeAt(throws.x, 0, throws.z);
        std::printf("  yard %d: at the points %.1f/%.1f/%.1f, turned %.0f\n", yard,
                    static_cast<double>(throws.x), static_cast<double>(throws.y),
                    static_cast<double>(throws.z),
                    static_cast<double>(pointsLever(yard).way * 57.29578f));
        me.player.place(Pnt3f(throws.x, throws.y + 0.4f, throws.z));
        expect(me.off(throws) < 1.5f, "there is room to stand at the points");
        expect(me.go(hold, 1.6f, 25.0f) && me.atHand(GLIMMER_CAR + yard),
               "and from there one walks to what holds the car");
    }
}
// ---------------------------------------------------------------------
// What was left behind
// ---------------------------------------------------------------------
using Expedition::relicPlace;

bool touches(const Walker &me, int relic)
{
    return Expedition::Album().touched(me.player.feet()) == relic;
}

// From the top of the water over it down, and up again.
void checkDive(const HandWorks &works, int relic)
{
    Walker me(relicPlace(relic).name, works);
    const Pnt3f at = relicPlace(relic).at;
    madeAt(at.x, 0.0f, at.z);
    expect(!solid(at.x, at.y + 0.5f, at.z) && !solid(at.x, at.y + 3.5f, at.z) &&
               solid(at.x, at.y - 0.5f, at.z),
           "it stands on the bed of the sea");
    bool there = false;
    Pnt3f back;
    // (round something that is in the way)
    for (int i = 0; i < 8 && !there; ++i)
    {
        const float a = 0.7853982f * static_cast<float>(i);
        const Pnt3f out(30.0f * std::cos(a), 0.0f, 30.0f * std::sin(a));
        madeAt(at.x + out.x, 0.0f, at.z + out.z);
        me.player.place(Pnt3f(at.x + out.x, PlayerController::kSea - 2.0f, at.z + out.z));
        for (int k = 0; k < 10; ++k) // (it swims)
            me.player.advance(kStep, PlayerController::Input());
        back = Pnt3f(at.x + out.x, at.y + 3.0f, at.z + out.z);
        there = me.go(back, 3.0f, 14.0f, false) &&
                me.go(at + Pnt3f(0.0f, 1.0f, 0.0f), 3.0f, 8.0f, false) && touches(me, relic);
    }
    expect(there, "one dives to it");
    expect(there && me.go(back, 4.0f, 8.0f, false) &&
               me.go(Pnt3f(back.x, PlayerController::kSea - 3.0f, back.z), 4.0f, 16.0f, false),
           "and comes up again");
}

// On the wing from over warm air of that height, straight to it.
void checkGlide(const HandWorks &works, int relic, const Pnt3f &from, const char *where)
{
    const Pnt3f at = relicPlace(relic).at;
    {
        bool climbed = false;
        for (int i = 0; i < 8; ++i)
        {
            Walker me("climb", works);
            const float a = 0.7853982f * static_cast<float>(i);
            const float fx = at.x + 46.0f * std::cos(a), fz = at.z + 46.0f * std::sin(a);
            madeAt(fx, 0.0f, fz);
            me.player.place(Pnt3f(fx, world().ground(fx, fz) + 0.3f, fz));
            // (dropped on what is highest there: a tree's, or the ground)
            for (float t = 0.0f; t < 14.0f; t += kStep)
            {
                PlayerController::Input input;
                const Pnt3f feet = me.player.feet();
                input.heading = std::atan2(at.z - feet.z, at.x - feet.x) +
                                0.7f * std::sin(2.0f * t + static_cast<float>(i));
                input.ahead = 1.0f;
                if (me.player.mode() == PlayerController::Mode::Ground)
                    me.player.jump();
                me.player.advance(kStep, input);
                climbed = climbed || touches(me, relic);
            }
        }
        expect(!climbed, "nobody gets up to it on foot");
    }
    Walker me(relicPlace(relic).name, works);
    // (what the paraglider is in the game as it is always played)
    Expedition::Blueprints sandbox;
    sandbox.setSandbox(true);
    const Expedition::Abilities can = Expedition::abilities(sandbox, Expedition::Album());
    me.player.setGlider(can.glideSpeed, can.glideFall, can.thermals);
    me.player.glideFrom(from, std::atan2(at.z - from.z, at.x - from.x));
    float over = -1.0f;
    bool there = false, rounds = false;
    for (float t = 0.0f; t < 120.0f && !there; t += kStep)
    {
        const Pnt3f feet = me.player.feet();
        const float off = me.off(at);
        PlayerController::Input input;
        input.heading = std::atan2(at.z - feet.z, at.x - feet.x);
        // hands off until it is near; round it while that is too high; then to it
        const float high = feet.y - at.y;
        if (off < 60.0f && over < 0.0f)
            over = high;
        rounds = over >= 0.0f && high > (rounds ? 11.0f : 14.0f);
        if (rounds)
        {
            input.heading += 1.5708f - 0.03f * (off - 50.0f);
            input.ahead = 0.4f;
        }
        me.player.advance(kStep, input);
        there = touches(me, relic);
        if (me.player.mode() == PlayerController::Mode::Swim ||
            (me.player.mode() == PlayerController::Mode::Ground && off > 30.0f))
            break;
    }
    std::printf("  %s, from over %s: %.0f above it as one comes near\n", relicPlace(relic).name,
                where, static_cast<double>(over));
    expect(there, "one glides to it");
    expect(over > 4.0f, "with height to spare");
}

void checkRelics(const HandWorks &works)
{
    using namespace Expedition;
    for (int i = 0; i < RELICS; ++i)
        if (relicPlace(i).dive)
            checkDive(works, i);
    const auto over = [](Realm::SiteName where, float high, float towards, const Pnt3f &to) {
        const Realm::Site &site = Realm::site(where);
        const float a = std::atan2(to.z - site.z, to.x - site.x);
        return Pnt3f(site.x + towards * std::cos(a), site.level + high,
                     site.z + towards * std::sin(a));
    };
    checkGlide(works, SAIL, over(Realm::SPRINGS_TOWN, 200.0f, 60.0f, relicPlace(SAIL).at),
               "the springs");
    checkGlide(works, FEATHER, over(Realm::BALLOON_VALLEY, 220.0f, 60.0f, relicPlace(FEATHER).at),
               "the balloons");
    // (for the Harbour Light the fire on the crag has to burn, whose warm air
    // goes higher: JourneyPlay::warmAir())
    const Point fire = control(BEACON_GATE).at;
    checkGlide(works, GOGGLES, Pnt3f(fire.x, 410.0f, fire.z), "the beacon's fire");
}

void checkRope(const HandWorks &works)
{
    Walker me("bell", works);
    const Pnt3f rope = RelicShapes::rope();
    const Realm::Site &tower = Realm::site(Realm::CLOCK_TOWER);
    madeAt(tower.x, 0.0f, tower.z);
    expect(solid(rope.x, rope.y - 0.5f, rope.z) && !solid(rope.x, rope.y + 0.5f, rope.z) &&
               !solid(rope.x, rope.y + 12.0f, rope.z) && solid(rope.x, rope.y + 13.0f, rope.z),
           "the hall under the bell is as high as the bell needs");
    const float x = tower.x + 32.0f, z = tower.z + 1.25f;
    me.player.place(Pnt3f(x, world().ground(x, z) + 0.3f, z));
    expect(me.go(rope, 2.0f, 10.0f), "from the square up the steps to its rope");
}
} // namespace

int main()
{
    const std::atomic<bool> cancel{false};
    expect(world().prepare(cancel) && world().ready(), "the map is there");
    world().setBridgeBreaks(Archipelago::kWeathered);
    HandWorks works;
    works.begin();
    checkSignal(works);
    checkBridge(works);
    checkGate(works);
    checkBox(works);
    checkBeacon(works);
    checkYards(works);
    checkRelics(works);
    checkRope(works);
    return failures ? 1 : 0;
}
