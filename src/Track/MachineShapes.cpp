/************************************************************************
     File:        MachineShapes.cpp

     Comment:     See MachineShapes.h. Every shape is made about a point of its
                  own, y up; what is worked faces +z away from who works it.

*************************************************************************/
#include "MachineShapes.h"

#include <algorithm>
#include <math.h>

#include "HandWorks.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "RailNetwork.h"

namespace
{
using namespace Shape;
using namespace WorkPlaces;
using TrainModel::Part;
using Bed = RailNetwork::Bed;

constexpr float kTurn = 6.2831853f;
constexpr float kSeen = 620.0f, kSmallSeen = 260.0f; // from so far: a gate, a lever
constexpr float kLeaf = 7.6f;  // how high a gate that rises is, and how far it does
constexpr float kPost = 3.75f; // from the middle of the rails to a gate's posts
constexpr float kAside = 1.4f; // radians the span stands open

struct Shapes
{
    Range foot, arm, quadrant; // a lever
    Range capstan, capstanFoot;
    Range wheel, stand; // a valve's
    Range bowl, coals, flame;
    Range beckons, glass; // a lantern on its post
    Range lampPost, bulb; // one of the small ones
    Range boomPost, boom;
    Range mast, semaphore, light[2];
    Range spanGirders, spanDeck, drum;
    Range portal, seaLeaf;
    Range leafPost, leaf;
    Range beaconPortal, beaconLeaf;
    Range chock, timber, ivy;
    Range pointsFoot, target;
    std::array<std::vector<MachineShapes::Piece>, HandWorks::CARS> cars;
} g;

Pnt3f at(const Point &p)
{
    return Pnt3f(p.x, p.y, p.z);
}

float eased(float t)
{
    t = (std::min)(1.0f, (std::max)(0.0f, t));
    return t * t * (3.0f - 2.0f * t);
}

// ---------------------------------------------------------------------
// The shapes
// ---------------------------------------------------------------------
void makeLever(Smith &s)
{
    s.box(-0.55f, 0.0f, -0.9f, 0.55f, 0.35f, 0.9f, Iron);
    s.boxes(0.28f, 0.35f, -0.7f, 0.42f, 1.15f, 0.7f, Iron);
    s.boxes(0.42f, 0.95f, -0.85f, 0.5f, 1.2f, 0.85f, Brass);
    g.foot = s.done();
    // (about its pin, half a unit up)
    s.box(-0.13f, -0.1f, -0.13f, 0.13f, 2.35f, 0.13f, Red);
    s.box(-0.17f, 2.35f, -0.17f, 0.17f, 3.1f, 0.17f, Bright);
    s.box(-0.09f, 1.5f, -0.34f, 0.09f, 2.6f, -0.22f, Bright); // its catch
    s.tube(Pnt3f(0, 3.05f, 0), Pnt3f(0, 3.35f, 0), 0.24f, 0.2f, 8, Brass, true, true, Brass);
    g.arm = s.done();
    // a frame for three of them
    s.box(-2.3f, 0.0f, -1.0f, 2.3f, 0.4f, 1.0f, Timber);
    s.box(-2.3f, 0.4f, 0.75f, 2.3f, 1.3f, 1.0f, Iron);
    s.box(-2.3f, 0.4f, -1.0f, 2.3f, 0.7f, -0.75f, Iron);
    s.boxes(2.1f, 0.4f, -1.0f, 2.3f, 1.3f, 1.0f, Iron);
    s.box(-2.3f, 1.3f, 0.7f, 2.3f, 1.4f, 1.05f, Brass);
    g.quadrant = s.done();
}

void makeCapstan(Smith &s)
{
    s.tube(Pnt3f(0, 0, 0), Pnt3f(0, 0.4f, 0), 1.25f, 1.15f, 12, Iron, false, true, Rivets);
    g.capstanFoot = s.done();
    s.tube(Pnt3f(0, 0.4f, 0), Pnt3f(0, 1.5f, 0), 0.62f, 0.5f, 10, Rust, false, false, Iron);
    s.tube(Pnt3f(0, 1.5f, 0), Pnt3f(0, 2.7f, 0), 0.72f, 0.72f, 10, Iron, true, true, Rivets);
    s.tube(Pnt3f(0, 2.7f, 0), Pnt3f(0, 2.95f, 0), 0.4f, 0.25f, 10, Brass, false, true, Brass);
    for (int i = 0; i < 4; ++i)
    {
        const float a = kTurn * 0.25f * static_cast<float>(i), c = cosf(a), n = sinf(a);
        s.bar(Pnt3f(0.6f * c, 2.15f, 0.6f * n), Pnt3f(2.7f * c, 2.15f, 2.7f * n), 0.24f, 0.24f,
              Timber);
        s.bar(Pnt3f(2.6f * c, 2.15f, 2.6f * n), Pnt3f(3.0f * c, 2.15f, 3.0f * n), 0.32f, 0.32f,
              Red);
    }
    g.capstan = s.done();
}

void makeWheel(Smith &s)
{
    // a pipe out of the floor, its valve and the spindle towards one
    s.tube(Pnt3f(0, 0, 0.9f), Pnt3f(0, 4.6f, 0.9f), 0.55f, 0.55f, 10, Rust, false, true, Iron);
    s.tube(Pnt3f(0, 1.9f, 0.9f), Pnt3f(0, 2.9f, 0.9f), 0.85f, 0.85f, 10, Rivets, true, true, Iron);
    s.tube(Pnt3f(0, 0, 0.9f), Pnt3f(0, 0.35f, 0.9f), 1.0f, 0.95f, 10, Iron, false, true, Iron);
    s.tube(Pnt3f(0, 4.3f, 0.9f), Pnt3f(0, 4.3f, 3.0f), 0.5f, 0.5f, 10, Rust, false, true, Rust);
    s.tube(Pnt3f(0, 2.4f, 0.4f), Pnt3f(0, 2.4f, -0.25f), 0.16f, 0.16f, 8, Bright, false, true,
           Bright);
    s.disc(Pnt3f(0, 3.7f, 0.33f), Pnt3f(0, 0, -1), 0.42f, 12, Dial);
    g.stand = s.done();
    // the wheel itself, about its hub, across z
    constexpr int kSides = 14;
    for (int i = 0; i < kSides; ++i)
    {
        const auto rim = [&](int k) {
            const float a = kTurn * static_cast<float>(k) / kSides;
            return Pnt3f(1.35f * cosf(a), 1.35f * sinf(a), 0.0f);
        };
        s.bar(rim(i), rim(i + 1), 0.26f, 0.26f, Red);
    }
    for (int i = 0; i < 5; ++i)
    {
        const float a = kTurn * static_cast<float>(i) / 5.0f;
        s.bar(Pnt3f(0, 0, 0), Pnt3f(1.3f * cosf(a), 1.3f * sinf(a), 0.0f), 0.18f, 0.18f, Red);
    }
    s.tube(Pnt3f(0, 0, 0.18f), Pnt3f(0, 0, -0.22f), 0.32f, 0.28f, 10, Brass, true, true, Brass);
    g.wheel = s.done();
}

void makeFire(Smith &s)
{
    s.tube(Pnt3f(0, 0, 0), Pnt3f(0, 0.5f, 0), 1.5f, 1.3f, 12, Stone, false, true, Stone);
    s.tube(Pnt3f(0, 0.5f, 0), Pnt3f(0, 1.5f, 0), 0.55f, 0.45f, 10, Iron, false, false, Iron);
    s.tube(Pnt3f(0, 1.4f, 0), Pnt3f(0, 2.3f, 0), 0.7f, 1.7f, 12, Verdigris, true, false, Iron);
    s.tube(Pnt3f(0, 2.3f, 0), Pnt3f(0, 2.5f, 0), 1.8f, 1.8f, 12, Brass, true, false, Brass);
    s.disc(Pnt3f(0, 2.35f, 0), Pnt3f(0, 1, 0), 1.75f, 12, Coal);
    g.bowl = s.done();
    for (int i = 0; i < 7; ++i)
    {
        const float a = kTurn * static_cast<float>(i) / 7.0f, r = i == 0 ? 0.0f : 0.9f;
        const float x = r * cosf(a), z = r * sinf(a);
        s.box(x - 0.36f, 2.3f, z - 0.36f, x + 0.36f, 2.75f + 0.12f * static_cast<float>(i % 3),
              z + 0.36f, Coal);
    }
    s.bar(Pnt3f(-1.0f, 2.6f, -0.8f), Pnt3f(0.9f, 3.0f, 0.7f), 0.28f, 0.28f, Timber);
    s.bar(Pnt3f(0.9f, 2.6f, -0.9f), Pnt3f(-0.8f, 3.05f, 0.8f), 0.28f, 0.28f, Timber);
    g.coals = s.done();
    // (a unit high, tongues with holes between them: as a block game's fire, sheets
    // across each other and others that lean in)
    const auto sheet = [&s](const Pnt3f &a, const Pnt3f &b, const Pnt3f &lean) {
        const Pnt3f up = lean + Pnt3f(0.0f, 1.0f, 0.0f);
        s.face(a, b, b + up, a + up, Flame, true);
        s.face(b, a, a + up, b + up, Flame, true);
    };
    for (int i = 0; i < 4; ++i)
    {
        const float a = kTurn * static_cast<float>(i) / 8.0f, c = 0.62f * cosf(a),
                    n = 0.62f * sinf(a);
        sheet(Pnt3f(-c, 0.0f, -n), Pnt3f(c, 0.0f, n), Pnt3f(0, 0, 0));
        const float b = kTurn * static_cast<float>(i) / 4.0f, x = cosf(b), z = sinf(b);
        sheet(Pnt3f(0.66f * x - 0.6f * z, 0.0f, 0.66f * z + 0.6f * x),
              Pnt3f(0.66f * x + 0.6f * z, 0.0f, 0.66f * z - 0.6f * x),
              Pnt3f(-0.42f * x, 0.0f, -0.42f * z));
    }
    g.flame = s.done();
}

void makeLamps(Smith &s)
{
    // a post with an arm, and the lantern under it: over whatever is for hands
    s.box(-0.14f, 0.0f, -0.14f, 0.14f, 5.6f, 0.14f, Timber);
    s.box(-0.1f, 5.3f, -0.1f, 1.5f, 5.5f, 0.1f, Timber);
    s.bar(Pnt3f(0.1f, 4.7f, 0), Pnt3f(0.75f, 5.35f, 0), 0.12f, 0.12f, Timber);
    s.box(0.95f, 5.0f, -0.36f, 1.65f, 5.12f, 0.36f, Black);
    s.box(0.95f, 4.12f, -0.36f, 1.65f, 4.22f, 0.36f, Black);
    for (const float x : {0.97f, 1.57f})
        for (const float z : {-0.34f, 0.28f})
            s.box(x, 4.2f, z, x + 0.06f, 5.0f, z + 0.06f, Black);
    g.beckons = s.done();
    s.box(1.03f, 4.24f, -0.27f, 1.57f, 4.98f, 0.27f, Lamp);
    g.glass = s.done();
    s.box(-0.1f, -3.0f, -0.1f, 0.1f, 2.2f, 0.1f, Iron);
    s.box(-0.26f, 2.2f, -0.26f, 0.26f, 2.3f, 0.26f, Black);
    s.box(-0.26f, 2.75f, -0.26f, 0.26f, 2.9f, 0.26f, Black);
    g.lampPost = s.done();
    s.box(-0.22f, 2.3f, -0.22f, 0.22f, 2.75f, 0.22f, Lamp);
    g.bulb = s.done();
    // a signal's mast, its arm about its pin and its two lights, seen from -z
    s.box(-0.2f, -2.5f, -0.2f, 0.2f, 9.4f, 0.2f, White);
    s.box(-0.6f, -2.5f, -0.6f, 0.6f, 0.3f, 0.6f, Iron);
    s.box(-0.32f, 9.4f, -0.32f, 0.32f, 9.6f, 0.32f, Iron);
    s.box(-0.5f, 5.3f, -0.3f, 0.5f, 7.3f, 0.1f, Black);
    g.mast = s.done();
    s.box(-0.5f, -0.38f, -0.32f, 3.0f, 0.38f, -0.2f, Stripes);
    s.box(-0.9f, -0.3f, -0.34f, -0.4f, 0.3f, -0.18f, Iron);
    g.semaphore = s.done();
    s.disc(Pnt3f(0, 6.8f, -0.32f), Pnt3f(0, 0, -1), 0.36f, 12, RedLight);
    g.light[0] = s.done();
    s.disc(Pnt3f(0, 5.8f, -0.32f), Pnt3f(0, 0, -1), 0.36f, 12, GreenLight);
    g.light[1] = s.done();
}

void makeBoom(Smith &s)
{
    s.box(-0.7f, -2.0f, -0.7f, 0.7f, 0.5f, 0.7f, Stone);
    s.boxes(0.25f, 0.5f, -0.45f, 0.45f, 3.3f, 0.45f, Iron);
    g.boomPost = s.done();
    // about its pin; it lies towards +x
    s.box(-2.2f, -0.45f, -0.22f, -1.1f, 0.6f, 0.22f, Iron);
    s.box(-1.1f, -0.16f, -0.16f, 4.0f, 0.2f, 0.16f, Stripes);
    s.box(4.0f, -0.12f, -0.12f, 8.0f, 0.16f, 0.12f, Stripes);
    s.disc(Pnt3f(4.4f, 0.02f, -0.24f), Pnt3f(0, 0, -1), 0.75f, 12, RedLight);
    s.disc(Pnt3f(4.4f, 0.02f, 0.24f), Pnt3f(0, 0, 1), 0.75f, 12, RedLight);
    for (const float x : {1.6f, 3.0f, 6.0f, 7.4f})
        s.box(x, -1.4f, -0.05f, x + 0.1f, -0.12f, 0.05f, Iron);
    s.box(1.5f, -1.5f, -0.06f, 7.6f, -1.38f, 0.06f, Iron);
    g.boom = s.done();
}

// About the middle of the span, the rails' line there; z along it.
void makeSpan(Smith &s)
{
    const float half = span().half - 0.8f;
    constexpr float kLow = -3.05f, kHigh = 1.5f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float x = side * 3.5f;
        s.box(x - 0.28f, kHigh - 0.4f, -half, x + 0.28f, kHigh, half, Rivets);
        s.box(x - 0.28f, kLow, -half, x + 0.28f, kLow + 0.45f, half, Rivets);
        constexpr int kBays = 12;
        for (int i = 0; i <= kBays; ++i)
        {
            const float z = -half + 2.0f * half * static_cast<float>(i) / kBays;
            s.box(x - 0.2f, kLow, z - 0.22f, x + 0.2f, kHigh, z + 0.22f, Iron);
            if (i == kBays)
                continue;
            const float next = z + 2.0f * half / kBays;
            const bool up = i % 2 == 0;
            s.bar(Pnt3f(x, up ? kLow + 0.3f : kHigh - 0.3f, z),
                  Pnt3f(x, up ? kHigh - 0.3f : kLow + 0.3f, next), 0.2f, 0.26f, Rust);
        }
    }
    for (int i = 0; i <= 8; ++i)
    {
        const float z = -half + 0.3f + (2.0f * half - 0.6f) * static_cast<float>(i) / 8.0f;
        s.box(-3.3f, -2.3f, z - 0.25f, 3.3f, -1.7f, z + 0.25f, Iron);
    }
    // a frame over its middle, the ties from there to its ends
    for (const float side : {-1.0f, 1.0f})
    {
        s.box(side * 3.5f - 0.3f, kHigh, -0.35f, side * 3.5f + 0.3f, 10.6f, 0.35f, Rivets);
        for (const float end : {-1.0f, 1.0f})
            s.bar(Pnt3f(side * 3.5f, 10.3f, 0.0f), Pnt3f(side * 3.5f, kHigh, end * (half - 4.0f)),
                  0.18f, 0.18f, Bright);
    }
    s.box(-3.8f, 9.9f, -0.35f, 3.8f, 10.6f, 0.35f, Rivets);
    g.spanGirders = s.done();

    // its own rails, while it is no part of the line
    s.box(-3.0f, -1.62f, -half, 3.0f, -0.05f, half, Timber);
    const int ties = static_cast<int>(half / 1.1f);
    for (int i = -ties; i <= ties; ++i)
    {
        const float z = 1.1f * static_cast<float>(i);
        s.box(-2.5f, -0.05f, z - 0.3f, 2.5f, 0.3f, z + 0.3f, Timber);
    }
    s.boxes(Bed::kGauge - 0.16f, 0.3f, -half, Bed::kGauge + 0.16f, Bed::kRailTop, half, Bright);
    g.spanDeck = s.done();

    // what it turns on, down to the pier
    const float foot = kPierTop - span().middle.y;
    s.tube(Pnt3f(0, foot, 0), Pnt3f(0, foot + 0.7f, 0), 3.4f, 3.4f, 20, Iron, false, true, Rivets);
    s.tube(Pnt3f(0, foot + 0.7f, 0), Pnt3f(0, kLow - 0.6f, 0), 2.1f, 1.7f, 14, Rust, false, false,
           Rust);
    s.tube(Pnt3f(0, kLow - 0.6f, 0), Pnt3f(0, kLow + 0.05f, 0), 3.3f, 3.3f, 20, Rivets, true, true,
           Rivets);
    for (int i = 0; i < 20; ++i)
    {
        const float a = kTurn * static_cast<float>(i) / 20.0f, c = cosf(a), n = sinf(a);
        s.bar(Pnt3f(3.35f * c, foot + 0.35f, 3.35f * n), Pnt3f(3.75f * c, foot + 0.35f, 3.75f * n),
              0.4f, 0.5f, Iron);
    }
    s.box(-3.5f, kLow - 0.1f, -1.4f, 3.5f, -2.3f, 1.4f, Iron);
    g.drum = s.done();
}

// About the middle of the rails' line, the foot at the bed; z along the line.
void makeGates(Smith &s)
{
    constexpr float kTall = 2.0f * kLeaf + 1.4f, kFoot = -3.5f;
    const auto frame = [&](Paint post, Paint cap) {
        for (const float x : {-kPost, kPost})
        {
            s.box(x - 0.45f, kFoot, -0.6f, x + 0.45f, kTall, 0.6f, post);
            s.box(x - 0.7f, kFoot, -0.9f, x + 0.7f, 0.4f, 0.9f, cap);
        }
        s.box(-kPost - 0.8f, kTall, -0.75f, kPost + 0.8f, kTall + 0.8f, 0.75f, cap);
    };
    frame(Rivets, Iron);
    for (const float x : {-2.0f, 2.0f}) // the sheaves its chains run over
        s.tube(Pnt3f(x - 0.25f, kTall + 1.1f, 0), Pnt3f(x + 0.25f, kTall + 1.1f, 0), 0.7f, 0.7f, 12,
               Rust, true, true, Spokes);
    s.bar(Pnt3f(-kPost, kTall - 3.0f, 0), Pnt3f(-kPost + 2.4f, kTall, 0), 0.3f, 0.3f, Iron);
    s.bar(Pnt3f(kPost, kTall - 3.0f, 0), Pnt3f(kPost - 2.4f, kTall, 0), 0.3f, 0.3f, Iron);
    g.portal = s.done();
    // plates, the bands across them, and the tide's rust at the foot
    s.box(-kPost + 0.4f, 0.1f, -0.22f, kPost - 0.4f, 1.9f, 0.22f, Rust);
    s.box(-kPost + 0.4f, 1.9f, -0.22f, kPost - 0.4f, kLeaf, 0.22f, Rivets);
    for (const float y : {0.2f, 2.6f, 5.0f, kLeaf - 0.35f})
        s.box(-kPost + 0.4f, y, -0.4f, kPost - 0.4f, y + 0.35f, 0.4f, Iron);
    for (const float z : {-1.0f, 1.0f})
        s.disc(Pnt3f(0, 4.1f, z * 0.45f), Pnt3f(0, 0, z), 1.1f, 14, RedLight);
    for (const float x : {-2.0f, 2.0f})
        s.box(x - 0.08f, kLeaf, -0.08f, x + 0.08f, kTall + 0.8f - 0.0f, 0.08f, Bright);
    g.seaLeaf = s.done();

    // the harbour's: a post, and a leaf of lattice about it, to +x
    s.box(-0.5f, kFoot, -0.5f, 0.5f, 8.4f, 0.5f, White);
    s.box(-0.7f, 8.4f, -0.7f, 0.7f, 8.8f, 0.7f, Blue);
    s.box(-0.8f, kFoot, -0.8f, 0.8f, 0.5f, 0.8f, Stone);
    g.leafPost = s.done();
    constexpr float kLong = kPost - 0.62f;
    s.box(0.45f, 0.3f, -0.14f, kLong, 0.7f, 0.14f, Blue);
    s.box(0.45f, 7.1f, -0.14f, kLong, 7.5f, 0.14f, Blue);
    s.box(0.45f, 0.3f, -0.14f, 0.8f, 7.5f, 0.14f, Blue);
    s.box(kLong - 0.35f, 0.3f, -0.14f, kLong, 7.5f, 0.14f, Blue);
    for (int i = 0; i < 4; ++i)
    {
        const float y = 0.6f + 1.65f * static_cast<float>(i);
        s.bar(Pnt3f(0.7f, y, 0.0f), Pnt3f(kLong - 0.2f, y + 1.65f, 0.0f), 0.12f, 0.2f, White);
        s.bar(Pnt3f(kLong - 0.2f, y, 0.03f), Pnt3f(0.7f, y + 1.65f, 0.03f), 0.12f, 0.2f, White);
    }
    for (const float z : {-1.0f, 1.0f})
        s.disc(Pnt3f(kLong - 0.5f, 3.9f, z * 0.2f), Pnt3f(0, 0, z), 0.62f, 12, RedLight);
    g.leaf = s.done();

    // the springs': stone, and a grating with a sun on it
    frame(Stone, Verdigris);
    g.beaconPortal = s.done();
    for (int i = -4; i <= 4; ++i)
    {
        const float x = 0.76f * static_cast<float>(i);
        s.box(x - 0.13f, 0.5f, -0.13f, x + 0.13f, kLeaf, 0.13f, Iron);
        s.tube(Pnt3f(x, 0.5f, 0), Pnt3f(x, -0.05f, 0), 0.15f, 0.02f, 6, Bright, false, false,
               Bright);
    }
    for (const float y : {1.4f, 3.6f, 5.8f, kLeaf - 0.3f})
        s.box(-kPost + 0.4f, y, -0.2f, kPost - 0.4f, y + 0.3f, 0.2f, Iron);
    for (const float z : {-1.0f, 1.0f})
        s.disc(Pnt3f(0, 4.7f, z * 0.26f), Pnt3f(0, 0, z), 1.3f, 16, Dial);
    for (const float x : {-2.0f, 2.0f})
        s.box(x - 0.08f, kLeaf, -0.08f, x + 0.08f, kTall + 0.8f, 0.08f, Bright);
    g.beaconLeaf = s.done();
}

void makeYard(Smith &s)
{
    // a block of wood under a wheel, with the chain over the rails
    for (const float x : {-Bed::kGauge, Bed::kGauge})
    {
        s.box(x - 0.42f, 0.1f, -0.75f, x + 0.42f, 1.0f, 0.2f, Timber);
        s.box(x - 0.42f, 1.0f, -0.75f, x + 0.42f, 1.5f, -0.25f, Timber);
        s.box(x - 0.46f, 0.7f, -0.8f, x + 0.46f, 0.85f, 0.24f, Iron);
    }
    for (int i = -6; i <= 6; ++i)
        s.box(0.26f * static_cast<float>(i) - 0.1f, 1.05f, -0.42f,
              0.26f * static_cast<float>(i) + 0.1f, i % 2 == 0 ? 1.25f : 1.15f, -0.3f, Bright);
    g.chock = s.done();
    // a tree's trunk that came down across, about its thick end
    s.tube(Pnt3f(0, 0, 0), Pnt3f(7.6f, 0.4f, 0), 0.62f, 0.5f, 10, Timber, true, true, Planks);
    s.bar(Pnt3f(4.6f, 0.3f, 0), Pnt3f(5.6f, 2.0f, 0.7f), 0.26f, 0.26f, Timber);
    s.bar(Pnt3f(2.3f, 0.3f, 0), Pnt3f(1.6f, 1.6f, -0.6f), 0.26f, 0.26f, Timber);
    s.box(5.1f, 1.5f, 0.1f, 6.3f, 2.5f, 1.2f, Ivy);
    s.box(1.0f, 1.2f, -1.2f, 2.0f, 2.0f, -0.3f, Ivy);
    s.box(3.0f, 0.4f, -0.6f, 4.2f, 0.75f, 0.6f, Ivy);
    g.timber = s.done();
    // ivy, over the end of a car and down to the rails
    for (int i = 0; i < 40; ++i)
    {
        const float x = -3.0f + 6.0f * static_cast<float>((i * 7) % 40) / 39.0f;
        const float y = 5.4f * static_cast<float>((i * 23) % 40) / 39.0f;
        if (fabsf(x) + 0.55f * y > 5.0f)
            continue;
        const float big = 0.42f + 0.10f * static_cast<float>(i % 4);
        const float z = 0.12f * static_cast<float>((i * 3) % 5) - 0.2f - 0.12f * (3.0f - y * 0.5f);
        s.box(x - big, (std::max)(0.0f, y - big), z - 0.3f, x + big, y + big, z + 0.35f, Ivy);
    }
    for (const float x : {-2.3f, -1.1f, 0.5f, 1.8f})
        s.bar(Pnt3f(x, 0.0f, -0.75f), Pnt3f(x * 0.5f + 0.3f, 5.7f, 0.45f), 0.2f, 0.2f, Rope);
    g.ivy = s.done();
    // the points: a short lever with a weight, and a target that turns
    s.box(-0.9f, 0.0f, -0.6f, 0.9f, 0.3f, 0.6f, Timber);
    s.boxes(0.2f, 0.3f, -0.4f, 0.34f, 1.0f, 0.4f, Iron);
    s.box(1.05f, 0.0f, -0.12f, 1.29f, 3.1f, 0.12f, Iron);
    g.pointsFoot = s.done();
    s.box(-0.9f, 3.1f, -0.08f, 0.9f, 4.0f, 0.08f, Stripes);
    s.box(-0.2f, 4.0f, -0.2f, 0.2f, 4.5f, 0.2f, Lamp);
    g.target = s.done();
}

// ---------------------------------------------------------------------
// The cars of the yards: as long as a coach, its trucks where a coach has them
// ---------------------------------------------------------------------
void addPiece(int kind, const Range &range, int material, float glow = 0.0f, bool cutout = false)
{
    g.cars[static_cast<size_t>(kind)].push_back({range, material, glow, cutout});
}

// The beams under all of them, and at their ends what couples.
void makeBeams(Smith &s)
{
    s.box(-2.4f, 1.3f, -5.3f, 2.4f, 1.6f, 5.3f, Black);
    s.boxes(2.1f, 1.05f, -5.3f, 2.3f, 1.6f, 5.3f, Black);
    for (const float z : {-1.0f, 1.0f})
    {
        s.box(-2.5f, 1.2f, (std::min)(z * 5.3f, z * 5.75f), 2.5f, 1.8f,
              (std::max)(z * 5.3f, z * 5.75f), Red);
        for (const float x : {-1.6f, 1.6f})
            s.tube(Pnt3f(x, 1.5f, z * 5.7f), Pnt3f(x, 1.5f, z * 5.98f), 0.2f, 0.36f, 10, Black,
                   false, true, Bright);
    }
}

void makeWorksCar(Smith &s)
{
    constexpr int kKind = HandWorks::WORKS_CAR;
    makeBeams(s);
    // the mast: four legs, what braces them, a yard across its top
    for (const float x : {-0.65f, 0.65f})
        for (const float z : {0.7f, 2.0f})
            s.box(x - 0.1f, 1.9f, z - 0.1f, x + 0.1f, 7.5f, z + 0.1f, Iron);
    for (int i = 0; i < 4; ++i)
    {
        const float y = 2.2f + 1.3f * static_cast<float>(i);
        for (const float x : {-0.65f, 0.65f})
            s.bar(Pnt3f(x, y, i % 2 == 0 ? 0.7f : 2.0f),
                  Pnt3f(x, y + 1.3f, i % 2 == 0 ? 2.0f : 0.7f), 0.1f, 0.1f, Bright);
        for (const float z : {0.7f, 2.0f})
            s.bar(Pnt3f(i % 2 == 0 ? -0.65f : 0.65f, y, z),
                  Pnt3f(i % 2 == 0 ? 0.65f : -0.65f, y + 1.3f, z), 0.1f, 0.1f, Bright);
    }
    s.box(-0.85f, 7.4f, 0.5f, 0.85f, 7.55f, 2.2f, Iron);
    s.box(-0.06f, 7.5f, 1.29f, 0.06f, 8.15f, 1.41f, Bright);
    addPiece(kKind, s.done(), Materials::Iron);

    s.box(-2.6f, 1.6f, -5.35f, 2.6f, 1.9f, 5.35f, Timber);
    s.boxes(2.5f, 1.5f, -5.35f, 2.7f, 2.15f, 5.35f, Stripes);
    // the cabin of who works there
    s.box(-2.2f, 1.9f, -5.0f, 2.2f, 5.1f, -1.0f, Blue);
    s.boxes(2.2f, 1.9f, -5.05f, 2.28f, 2.3f, -0.95f, White);
    s.boxes(2.2f, 4.7f, -5.05f, 2.28f, 5.1f, -0.95f, White);
    s.roof({{2.5f, 5.05f}, {2.45f, 5.2f}, {1.4f, 5.75f}, {0.6f, 5.9f}}, -5.25f, -0.75f, Canvas);
    s.box(-0.65f, 1.9f, -0.99f, 0.65f, 4.4f, -0.93f, Panel); // its door
    s.tube(Pnt3f(1.4f, 5.3f, -4.0f), Pnt3f(1.4f, 6.9f, -4.0f), 0.18f, 0.18f, 8, Black, false, true,
           Coal);
    // a drum of cable, crates
    s.tube(Pnt3f(-1.0f, 3.05f, 4.0f), Pnt3f(1.0f, 3.05f, 4.0f), 0.8f, 0.8f, 14, Rope, false, false,
           Rope);
    for (const float x : {-1.15f, 1.0f})
        s.tube(Pnt3f(x, 3.05f, 4.0f), Pnt3f(x + 0.15f, 3.05f, 4.0f), 1.15f, 1.15f, 14, Timber, true,
               true, Planks);
    s.boxes(1.3f, 1.9f, 0.4f, 2.3f, 2.8f, 1.9f, Green);
    addPiece(kKind, s.done(), Materials::Plain);

    // the dish that carries the drone's signal, looking up ahead
    const Pnt3f from(0.0f, 6.3f, 2.1f);
    Pnt3f way(0.0f, 0.45f, 0.9f);
    way.normalize();
    s.tube(from, from + way * 0.7f, 0.35f, 1.5f, 16, White, false, false, White);
    s.tube(from + way * 0.7f, from + way * 0.05f, 1.42f, 0.3f, 16, Cream, false, true, Cream);
    s.bar(from, from + way * 1.5f, 0.1f, 0.1f, Brass);
    s.box(-0.14f, from.y + way.y * 1.5f - 0.14f, from.z + way.z * 1.5f - 0.14f, 0.14f,
          from.y + way.y * 1.5f + 0.14f, from.z + way.z * 1.5f + 0.14f, Red);
    addPiece(kKind, s.done(), Materials::Plain);
    s.panes(2.24f, 3.0f, -4.4f, 4.4f, -3.2f, Pane);
    s.panes(2.24f, 3.0f, -2.7f, 4.4f, -1.5f, Pane);
    addPiece(kKind, s.done(), Materials::Plain, 0.6f);
    s.box(-0.2f, 8.1f, 1.15f, 0.2f, 8.45f, 1.55f, RedLight);
    addPiece(kKind, s.done(), Materials::Plain, 1.0f);
}

void makeTender(Smith &s)
{
    constexpr int kKind = HandWorks::TENDER;
    makeBeams(s);
    // a tank of riveted plates with the coal in front of its water
    s.box(-2.6f, 1.6f, -5.2f, 2.6f, 4.5f, 5.2f, Rivets);
    s.boxes(2.3f, 4.5f, -0.6f, 2.6f, 5.4f, 5.2f, Rivets);
    s.box(-2.3f, 4.5f, -0.6f, 2.3f, 5.9f, -0.3f, Rivets);
    s.box(-2.3f, 4.5f, 5.0f, 2.3f, 5.1f, 5.2f, Rivets);
    for (int i = 0; i < 3; ++i) // steps up its end
        s.box(1.0f, 2.2f + 0.8f * static_cast<float>(i), -5.5f, 2.0f,
              2.32f + 0.8f * static_cast<float>(i), -5.2f, Iron);
    addPiece(kKind, s.done(), Materials::Iron);
    s.boxes(2.6f, 2.9f, -5.2f, 2.66f, 3.3f, 5.2f, Red);
    // the coal, heaped
    s.box(-2.25f, 4.5f, -0.25f, 2.25f, 5.2f, 4.95f, Coal);
    s.box(-1.9f, 5.2f, 0.1f, 1.9f, 5.75f, 4.2f, Coal);
    s.box(-1.4f, 5.75f, 0.5f, 1.2f, 6.2f, 3.3f, Coal);
    s.box(-0.7f, 6.2f, 0.9f, 0.6f, 6.5f, 2.3f, Coal);
    for (int i = 0; i < 9; ++i)
    {
        const float x = -1.8f + 0.45f * static_cast<float>(i),
                    z = 0.6f + 0.41f * static_cast<float>((i * 5) % 9);
        s.box(x - 0.28f, 5.5f, z - 0.28f, x + 0.28f, 6.0f, z + 0.28f, Coal);
    }
    addPiece(kKind, s.done(), Materials::Plain);
    s.boxes(2.6f, 3.3f, -5.2f, 2.68f, 3.38f, 5.2f, Brass);
    s.boxes(2.6f, 2.82f, -5.2f, 2.68f, 2.9f, 5.2f, Brass);
    s.boxes(2.55f, 5.4f, -0.6f, 2.68f, 5.5f, 5.2f, Brass);
    s.tube(Pnt3f(0, 4.5f, -2.9f), Pnt3f(0, 5.3f, -2.9f), 1.05f, 1.0f, 16, Brass, false, false,
           Brass);
    s.tube(Pnt3f(0, 5.3f, -2.9f), Pnt3f(0, 5.7f, -2.9f), 1.12f, 0.4f, 16, Brass, true, true, Brass);
    s.tube(Pnt3f(-1.7f, 4.5f, -4.4f), Pnt3f(-1.7f, 5.4f, -4.4f), 0.25f, 0.25f, 8, Brass, false,
           true, Brass);
    s.bar(Pnt3f(-1.7f, 5.3f, -4.4f), Pnt3f(-1.7f, 5.3f, -1.2f), 0.24f, 0.24f, Brass);
    addPiece(kKind, s.done(), Materials::Gold);
}

void makeViewCar(Smith &s)
{
    constexpr int kKind = HandWorks::VIEW_CAR;
    makeBeams(s);
    addPiece(kKind, s.done(), Materials::Iron);
    // painted below; above, a vault of glass from end to end
    constexpr float kSill = 3.1f, kEnd = 4.7f;
    s.boxes(2.5f, 1.55f, -kEnd, 2.68f, kSill, kEnd, Blue);
    s.boxes(2.68f, 1.9f, -kEnd, 2.72f, 2.1f, kEnd, Cream);
    for (const float z : {-1.0f, 1.0f})
    {
        const float a = z * kEnd, b = z * 5.65f;
        s.box(-2.5f, 1.55f, (std::min)(a, a - z * 0.15f), 2.5f, kSill, (std::max)(a, a - z * 0.15f),
              Blue);
        s.box(-1.7f, 1.55f, (std::min)(a, b), 1.7f, 2.9f, (std::max)(a, b), Panel);
    }
    s.box(-2.5f, 1.6f, -kEnd, 2.5f, 1.78f, kEnd, Panel); // the floor, a rug along it
    s.box(-0.8f, 1.78f, -kEnd + 0.3f, 0.8f, 1.83f, kEnd - 0.3f, Velvet);
    // benches along the sides, and the best seat of all up on a step
    s.boxes(1.5f, 1.78f, -4.2f, 2.45f, 2.6f, -1.4f, Velvet);
    s.boxes(1.5f, 1.78f, 1.9f, 2.45f, 2.6f, 4.2f, Velvet);
    s.box(-1.0f, 1.83f, -1.1f, 1.0f, 2.25f, 0.9f, Planks);
    s.box(-0.75f, 2.25f, -0.8f, 0.75f, 2.8f, 0.5f, Velvet);
    s.box(-0.75f, 2.8f, -0.95f, 0.75f, 4.0f, -0.7f, Velvet);
    s.boxes(0.75f, 2.25f, -0.8f, 0.95f, 3.25f, 0.45f, Planks);
    addPiece(kKind, s.done(), Materials::Plain);
    const std::pair<float, float> arch[] = {
        {2.62f, kSill}, {2.5f, 4.7f}, {1.95f, 5.9f}, {1.05f, 6.65f}, {0.0f, 6.9f}};
    const auto on = [&arch](int i, float z) { // from one sill to the other
        const auto &p = arch[i <= 4 ? i : 8 - i];
        return Pnt3f(i <= 4 ? p.first : -p.first, p.second, z);
    };
    constexpr int kBays = 6;
    const float bay = 2.0f * kEnd / kBays;
    for (int k = 0; k <= kBays; ++k)
        for (int i = 0; i < 8; ++i)
        {
            const float z = -kEnd + bay * static_cast<float>(k);
            s.bar(on(i, z), on(i + 1, z), 0.14f, 0.14f, Brass);
        }
    for (const int i : {0, 1, 3, 5, 7, 8})
        s.bar(on(i, -kEnd), on(i, kEnd), 0.12f, 0.12f, Brass);
    s.boxes(2.5f, kSill, -kEnd, 2.75f, kSill + 0.12f, kEnd, Brass);
    for (const float z : {-5.6f, 5.6f})
    {
        s.box(-1.7f, 3.5f, z - 0.05f, 1.7f, 3.6f, z + 0.05f, Brass);
        for (const float x : {-1.65f, 0.0f, 1.65f})
            s.box(x - 0.05f, 2.9f, z - 0.05f, x + 0.05f, 3.5f, z + 0.05f, Brass);
    }
    addPiece(kKind, s.done(), Materials::Gold);
    for (int k = 0; k < kBays; ++k)
        for (int i = 0; i < 8; ++i)
        {
            const float z0 = -kEnd + bay * static_cast<float>(k), z1 = z0 + bay;
            s.face(on(i, z1), on(i, z0), on(i + 1, z0), on(i + 1, z1), Glass, true);
            s.face(on(i, z0), on(i, z1), on(i + 1, z1), on(i + 1, z0), Glass, true);
        }
    addPiece(kKind, s.done(), Materials::Plain, 0.0f, true);
    for (const float z : {-3.9f, 3.9f})
        s.box(-0.18f, 5.9f, z - 0.18f, 0.18f, 6.45f, z + 0.18f, Lamp);
    addPiece(kKind, s.done(), Materials::Plain, 0.9f);
}

// ---------------------------------------------------------------------
// Where they are, and how far they have moved
// ---------------------------------------------------------------------
struct Frame
{
    float m[16];
    // z along `way`, a heading; the ground level
    Frame(const Pnt3f &p, float way)
    {
        const float c = cosf(way), s = sinf(way);
        const float values[16] = {s, 0.0f, -c, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                  c, 0.0f, s,  0.0f, p.x,  p.y,  p.z,  1.0f};
        std::copy(values, values + 16, m);
    }
    Frame moved(float x, float y, float z) const
    {
        Frame out = *this;
        translate(out.m, x, y, z);
        return out;
    }
    Frame turned(float angle, float x, float y, float z) const
    {
        Frame out = *this;
        rotate(out.m, angle * 57.29578f, x, y, z);
        return out;
    }
    Frame sized(float x, float y, float z) const
    {
        Frame out = *this;
        scale(out.m, x, y, z);
        return out;
    }
    Pnt3f axis(int i) const
    {
        return Pnt3f(m[4 * i], m[4 * i + 1], m[4 * i + 2]);
    }
    Pnt3f point(float x, float y, float z) const
    {
        return Pnt3f(m[12], m[13], m[14]) + axis(0) * x + axis(1) * y + axis(2) * z;
    }
};

struct Moved
{
    const HandWorks &works;
    // the hands' part, and what follows from it
    float hand(int work) const
    {
        return works.openAll() && work < OBSTACLES ? 1.0f : works.wound(work);
    }
    float done(int work) const
    {
        return works.openAll() && work < OBSTACLES ? 1.0f : works.answers(work);
    }
};

// The bed under the rails at an obstacle: what stands there stands on it.
Pnt3f footOf(int work)
{
    const Point p = obstacle(work).at;
    return Pnt3f(p.x, p.y + Bed::kRailTop, p.z);
}
float wayOf(int work)
{
    return atan2f(obstacle(work).wayZ, obstacle(work).wayX);
}

Frame boomFrame()
{
    // beside the rails on the cabin's side; its arm lies across them
    const Frame line(footOf(BROOK_SIGNAL), wayOf(BROOK_SIGNAL));
    return line.moved(4.3f, -0.4f, 0.0f).turned(3.14159265f, 0.0f, 1.0f, 0.0f);
}
float boomUp(const Moved &m)
{
    // (the lever's wire first; then it swings up and shakes a little)
    const float t = (m.done(BROOK_SIGNAL) - 0.35f) / 0.65f;
    return 1.36f * eased(t) + (t > 0.8f && t < 1.0f ? 0.03f * sinf(60.0f * t) : 0.0f);
}
Frame spanFrame(const Moved &m)
{
    const Span &s = span();
    return Frame(at(s.middle), s.way + kAside * (1.0f - eased(m.hand(SWING_BRIDGE))));
}
float leafUp(const Moved &m, int work)
{
    if (work == SEA_GATE)
        return m.done(work) * (kLeaf + 0.6f);
    return eased((m.done(work) - 0.62f) / 0.38f) * (kLeaf + 0.6f);
}
Frame leafFrame(const Moved &m, float side)
{
    const Frame line(footOf(HARBOUR_BOX), wayOf(HARBOUR_BOX));
    const float opens = 1.55f * eased((m.done(HARBOUR_BOX) - 0.55f) / 0.45f);
    // (a leaf goes from its post to the middle)
    return line.moved(side * kPost, -0.3f, 0.0f)
        .turned(side > 0.0f ? 3.14159265f + opens : -opens, 0.0f, 1.0f, 0.0f);
}
Frame controlFrame(int work)
{
    return Frame(at(control(work).at), control(work).way);
}
// The levers of the box move one after another.
float leverOf(float hand, int which)
{
    return eased(hand * 3.0f - static_cast<float>(which));
}
Frame holdFrame(const Moved &m, int yard)
{
    const int work = GLIMMER_CAR + yard;
    const Point p = onSpur(yard, kStands + (yard == HARBOUR_YARD   ? 9.0f
                                            : yard == SPRINGS_YARD ? 6.1f
                                                                   : 5.2f));
    const Point to = onSpur(yard, kStands);
    const float way = atan2f(to.z - p.z, to.x - p.x), hand = eased(m.hand(work));
    const Frame here(Pnt3f(p.x, p.y, p.z), way);
    if (yard == GLIMMER_YARD) // (pulled out, to one side)
        return here.moved(4.6f * hand, 0.0f, -1.2f * hand);
    if (yard == HARBOUR_YARD) // (rolled aside, about its thick end)
        return here.moved(-3.9f, 1.25f, 0.0f).turned(1.75f * hand, 0.0f, 1.0f, 0.0f);
    return here;
}

// ---------------------------------------------------------------------
// As parts
// ---------------------------------------------------------------------
class Scene
{
  public:
    Scene(const MachineShapes::State &state, std::vector<Part> &out)
        : m_state(state), m_moved{*state.works}, m_out(out)
    {
    }
    void all()
    {
        for (int work = 0; work < OBSTACLES; ++work)
        {
            signals(work);
            trail(work);
        }
        brook();
        bridge();
        seaGate();
        harbour();
        beacon();
        for (int yard = 0; yard < YARDS; ++yard)
            this->yard(yard);
    }

  private:
    bool near(const Pnt3f &p, float reach) const
    {
        const Pnt3f off = minus(p, m_state.eye);
        return dot(off, off) < reach * reach;
    }
    Part &add(const Range &range, const Frame &frame, int material = Materials::Plain,
              float glow = 0.0f)
    {
        Part part;
        part.first = range.first;
        part.count = range.count;
        part.picture = TrainModel::kGrandPicture;
        part.material = material;
        part.glow = glow;
        std::copy(frame.m, frame.m + 16, part.model);
        m_out.push_back(part);
        return m_out.back();
    }
    // A light that is on, or its dark glass.
    void light(const Range &range, const Frame &frame, float on)
    {
        Part &part = add(range, frame, Materials::Plain, on);
        const float dim = 0.22f + 0.78f * on;
        for (unsigned char &c : part.colour)
            c = static_cast<unsigned char>(255.0f * dim);
    }
    // The lantern over what is for one's hands: it burns until that is done,
    // and green from then on.
    void beckon(const Frame &frame, float x, float z, bool done)
    {
        const Frame here = frame.moved(x, 0.0f, z);
        if (!near(here.point(0, 0, 0), kSeen))
            return;
        add(g.beckons, here);
        Part &glass = add(g.glass, here, Materials::Plain,
                          done ? 0.8f : 0.85f + 0.15f * sinf(3.0f * m_state.time));
        if (done)
        {
            glass.colour[0] = 110;
            glass.colour[2] = 150;
        }
        else
        {
            glass.colour[1] = 214;
            glass.colour[2] = 150;
        }
    }
    void lever(const Frame &frame, float over)
    {
        add(g.arm, frame.moved(0.0f, 0.5f, 0.0f).turned(0.5f - 0.85f * over, 1.0f, 0.0f, 0.0f),
            Materials::Iron);
    }
    void flame(const Pnt3f &p, float size, float seed)
    {
        if (size <= 0.0f)
            return;
        const float t = m_state.time;
        const float high =
            size * (2.6f + 0.5f * sinf(9.0f * t + seed) + 0.35f * sinf(15.7f * t + 2.0f * seed));
        const float wide = size * (1.5f + 0.12f * sinf(11.0f * t + seed));
        // (it jumps from one shape to the next, as a picture of fire does)
        const float shape = 1.1f * floorf(9.0f * t) + seed;
        add(g.flame, Frame(p, shape).sized(wide, high, wide), Materials::Plain, 1.0f).cutout = true;
        add(g.flame, Frame(p, 2.0f - shape).sized(0.55f * wide, 1.3f * high, 0.55f * wide),
            Materials::Plain, 1.0f)
            .cutout = true;
    }

    void signals(int work)
    {
        const bool open = m_moved.works.open(work);
        const float up = open ? 1.0f : 0.0f;
        for (const bool back : {false, true})
        {
            const Pnt3f foot = at(signalAt(work, back));
            if (!near(foot, kSeen))
                continue;
            // its face towards who comes
            const Frame frame(foot, wayOf(work) + (back ? 3.14159265f : 0.0f));
            add(g.mast, frame, Materials::Iron);
            add(g.semaphore, frame.moved(0.0f, 8.5f, 0.0f).turned(0.85f * up, 0.0f, 0.0f, 1.0f));
            light(g.light[0], frame, 1.0f - up);
            light(g.light[1], frame, up);
        }
    }
    void trail(int work)
    {
        const std::vector<Pnt3f> &all = MachineShapes::lamps(work);
        const float done = m_moved.done(work);
        for (size_t i = 0; i < all.size(); ++i)
        {
            if (!near(all[i], kSeen))
                continue;
            const Frame frame(all[i], wayOf(work));
            const float from = 0.55f * static_cast<float>(i) / static_cast<float>(all.size());
            add(g.lampPost, frame, Materials::Iron);
            light(g.bulb, frame, eased((done - from) * 12.0f));
        }
    }
    void brook()
    {
        const Frame boom = boomFrame();
        if (near(boom.point(0, 0, 0), kSeen))
        {
            add(g.boomPost, boom, Materials::Iron);
            add(g.boom, boom.moved(0.0f, 2.9f, 0.0f).turned(boomUp(m_moved), 0.0f, 0.0f, 1.0f));
        }
        const Frame frame = controlFrame(BROOK_SIGNAL);
        if (near(frame.point(0, 0, 0), kSmallSeen))
        {
            add(g.foot, frame, Materials::Iron);
            lever(frame, eased(m_moved.hand(BROOK_SIGNAL)));
        }
        beckon(frame, 2.6f, 1.2f, m_moved.works.done(BROOK_SIGNAL));
    }
    void bridge()
    {
        const Frame frame = spanFrame(m_moved);
        if (!near(frame.point(0, 0, 0), 2.0f * kSeen))
            return;
        add(g.spanGirders, frame, Materials::Iron);
        add(g.drum, frame, Materials::Iron);
        if (m_moved.done(SWING_BRIDGE) < 1.0f)
            add(g.spanDeck, frame);
        for (const float end : {-1.0f, 1.0f}) // its lamps: red while it is off the line
            for (const float side : {-3.5f, 3.5f})
            {
                const Frame here = frame.moved(side, 1.5f - 2.2f, end * (span().half - 1.5f));
                Part &bulb = add(g.bulb, here, Materials::Plain, 1.0f);
                const bool lies = m_moved.done(SWING_BRIDGE) >= 1.0f;
                bulb.colour[0] = lies ? 90 : 255;
                bulb.colour[1] = lies ? 255 : 70;
                bulb.colour[2] = lies ? 130 : 50;
            }
        const Frame post = controlFrame(SWING_BRIDGE);
        add(g.capstanFoot, post, Materials::Iron);
        add(g.capstan, post.turned(-2.5f * kTurn * m_moved.hand(SWING_BRIDGE), 0.0f, 1.0f, 0.0f));
        beckon(post, 2.9f, 1.4f, m_moved.works.done(SWING_BRIDGE));
    }
    void gate(int work, const Range &portal, const Range &leaf)
    {
        const Frame frame = Frame(footOf(work), wayOf(work)).moved(0.0f, -0.3f, 0.0f);
        if (!near(frame.point(0, 0, 0), kSeen))
            return;
        const bool sea = work == SEA_GATE;
        add(portal, frame, sea ? Materials::Iron : Materials::Plain);
        const float up = leafUp(m_moved, work);
        const float shakes = up > 0.0f && up < kLeaf ? 0.03f * sinf(47.0f * m_state.time) : 0.0f;
        add(leaf, frame.moved(shakes, up, 0.0f), Materials::Iron);
    }
    void seaGate()
    {
        gate(SEA_GATE, g.portal, g.seaLeaf);
        const Frame frame = controlFrame(SEA_GATE);
        if (!near(frame.point(0, 0, 0), kSeen))
            return;
        add(g.stand, frame, Materials::Iron);
        add(g.wheel,
            frame.moved(0.0f, 2.4f, -0.2f)
                .turned(2.25f * kTurn * m_moved.hand(SEA_GATE), 0.0f, 0.0f, 1.0f),
            Materials::Iron);
        beckon(frame, 2.4f, 0.8f, m_moved.works.done(SEA_GATE));
    }
    void harbour()
    {
        for (const float side : {-1.0f, 1.0f})
        {
            const Frame line(footOf(HARBOUR_BOX), wayOf(HARBOUR_BOX));
            const Frame post = line.moved(side * kPost, -0.3f, 0.0f);
            if (!near(post.point(0, 0, 0), kSeen))
                continue;
            add(g.leafPost, post);
            add(g.leaf, leafFrame(m_moved, side), Materials::Iron);
        }
        const Frame frame = controlFrame(HARBOUR_BOX);
        beckon(frame, 3.0f, 0.4f, m_moved.works.done(HARBOUR_BOX));
        if (!near(frame.point(0, 0, 0), kSmallSeen))
            return;
        add(g.quadrant, frame, Materials::Iron);
        for (int i = 0; i < 3; ++i)
            lever(frame.moved(1.4f - 1.4f * static_cast<float>(i), 0.2f, 0.0f),
                  leverOf(m_moved.hand(HARBOUR_BOX), i));
    }
    void beacon()
    {
        gate(BEACON_GATE, g.beaconPortal, g.beaconLeaf);
        const Frame frame = controlFrame(BEACON_GATE);
        if (!near(frame.point(0, 0, 0), 2.0f * kSeen))
            return;
        add(g.bowl, frame, Materials::Iron);
        add(g.coals, frame);
        const float hand = m_moved.hand(BEACON_GATE);
        flame(frame.point(0.0f, 2.5f, 0.0f), hand <= 0.25f ? 0.0f : 0.2f + 0.7f * eased(hand),
              0.0f);
        const std::vector<Point> &posts = beacons();
        for (size_t i = 0; i < posts.size(); ++i)
        {
            const Frame here(Pnt3f(posts[i].x, posts[i].y + 7.5f, posts[i].z), 0.0f);
            add(g.bowl, here.sized(0.72f, 0.72f, 0.72f), Materials::Iron);
            const float from = 0.12f + 0.17f * static_cast<float>(i);
            flame(here.point(0.0f, 1.75f, 0.0f),
                  0.95f * eased((m_moved.done(BEACON_GATE) - from) * 9.0f),
                  2.0f + static_cast<float>(i));
        }
    }
    void yard(int yard)
    {
        const HandWorks &works = m_moved.works;
        const Frame lever = Frame(at(pointsLever(yard).at), pointsLever(yard).way);
        if (near(lever.point(0, 0, 0), kSeen))
        {
            const float over = m_state.points[static_cast<size_t>(yard)];
            add(g.pointsFoot, lever, Materials::Iron);
            add(g.arm,
                lever.moved(0.0f, 0.5f, 0.0f)
                    .turned(-0.9f + 1.8f * over, 1.0f, 0.0f, 0.0f)
                    .sized(1.0f, 0.86f, 1.0f),
                Materials::Iron);
            add(g.target, lever.moved(1.17f, 0.0f, 0.0f).turned(1.5708f * over, 0, 1, 0));
        }
        const int work = GLIMMER_CAR + yard;
        const Frame hold = holdFrame(m_moved, yard);
        const float hand = m_moved.hand(work);
        if (near(hold.point(0, 0, 0), kSeen))
        {
            if (yard == SPRINGS_YARD)
            {
                if (hand < 1.0f)
                    add(g.ivy, hold.sized(1.0f, 1.0f - 0.94f * eased(hand), 1.0f));
            }
            else
                add(yard == GLIMMER_YARD ? g.chock : g.timber, hold);
        }
        if (works.held(yard) && works.standing(yard) == yard)
            beckon(controlFrame(work), 4.0f, 0.0f, false);
    }

    const MachineShapes::State &m_state;
    Moved m_moved;
    std::vector<Part> &m_out;
};
} // namespace

void MachineShapes::make(std::vector<TrainModel::Vertex> &vertices)
{
    for (std::vector<Piece> &pieces : g.cars)
        pieces.clear();
    Smith s(vertices);
    makeLever(s);
    makeCapstan(s);
    makeWheel(s);
    makeFire(s);
    makeLamps(s);
    makeBoom(s);
    makeSpan(s);
    makeGates(s);
    makeYard(s);
    makeWorksCar(s);
    makeTender(s);
    makeViewCar(s);
}

const std::vector<MachineShapes::Piece> &MachineShapes::car(int kind)
{
    return g.cars[static_cast<size_t>(kind)];
}

void MachineShapes::parts(const State &state, std::vector<Part> &out)
{
    if (!state.works || !state.works->any())
        return;
    TrainModel::vertices(); // (the shapes are among them)
    Scene(state, out).all();
}

const std::vector<Pnt3f> &MachineShapes::lamps(int work)
{
    static const std::array<std::vector<Pnt3f>, OBSTACLES> all = [] {
        std::array<std::vector<Pnt3f>, OBSTACLES> out;
        const auto along = [&out](int which, const Pnt3f &from, const Pnt3f &to, int count,
                                  float lift) {
            for (int i = 0; i < count; ++i)
            {
                const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
                const Pnt3f p = from * (1.0f - t) + to * t;
                out[static_cast<size_t>(which)].push_back(
                    Pnt3f(p.x, groundTop(p.x, p.z) + lift, p.z));
            }
        };
        {
            const Frame boom = boomFrame();
            const Point c = control(BROOK_SIGNAL).at;
            along(BROOK_SIGNAL, Pnt3f(c.x + 9.0f, 0, c.z - 1.0f), boom.point(-1.5f, 0, -2.5f), 4,
                  0.0f);
        }
        {
            // up the bank from the pipe that comes out of the water
            const Extent house = extentOf(SEA_GATE);
            const Frame gate(footOf(SEA_GATE), wayOf(SEA_GATE));
            along(SEA_GATE, Pnt3f(house.x + 7.5f, 0, house.z - 12.0f), gate.point(-6.0f, 0, -1.0f),
                  6, 0.0f);
        }
        {
            const RealmRails::Line &ring = RealmRails::lines()[RealmRails::RING];
            const float side = spur(HARBOUR_YARD).side > 0.0f ? -5.2f : 5.2f;
            for (int point = 217; point <= 224; ++point)
            {
                const Point a = RealmRails::at(ring, point), b = RealmRails::at(ring, point + 1);
                const float length = hypotf(b.x - a.x, b.z - a.z);
                const float x = a.x - (b.z - a.z) / length * side,
                            z = a.z + (b.x - a.x) / length * side;
                out[HARBOUR_BOX].push_back(Pnt3f(x, groundTop(x, z), z));
            }
        }
        return out;
    }();
    return all[static_cast<size_t>(work)];
}

void MachineShapes::boxes(const State &state, std::vector<TrainModel::CarBox> &out)
{
    if (!state.works || !state.works->any())
        return;
    const Moved m{*state.works};
    // `from` to `to`, in that frame
    const auto add = [&out](const Frame &f, float x0, float y0, float z0, float x1, float y1,
                            float z1) {
        TrainModel::CarBox box;
        box.side = f.axis(0);
        box.up = f.axis(1);
        box.forward = f.axis(2);
        box.at = f.point(0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1));
        box.half = Pnt3f(0.5f * (x1 - x0), 0.5f * (y1 - y0), 0.5f * (z1 - z0));
        box.vehicle = -1;
        out.push_back(box);
    };
    for (int work = 0; work < OBSTACLES; ++work)
        for (const bool back : {false, true})
            add(Frame(at(signalAt(work, back)), 0.0f), -0.45f, -1.0f, -0.45f, 0.45f, 9.5f, 0.45f);
    // the first one
    const Frame boom = boomFrame();
    add(boom, -0.7f, -2.0f, -0.7f, 0.7f, 3.3f, 0.7f);
    add(boom.moved(0.0f, 2.9f, 0.0f).turned(boomUp(m), 0.0f, 0.0f, 1.0f), -2.2f, -1.4f, -0.2f, 8.0f,
        0.3f, 0.2f);
    add(controlFrame(BROOK_SIGNAL), -0.6f, 0.0f, -0.8f, 0.6f, 2.4f, 0.9f);
    // the span, and what it turns on
    const Frame turns = spanFrame(m);
    const float half = span().half - 0.8f;
    add(turns, -3.2f, -2.3f, -half, 3.2f, 0.3f, half);
    add(turns, -3.8f, -3.05f, -half, -3.2f, 1.5f, half);
    add(turns, 3.2f, -3.05f, -half, 3.8f, 1.5f, half);
    add(turns, -2.4f, -9.0f, -2.4f, 2.4f, -2.3f, 2.4f);
    add(controlFrame(SWING_BRIDGE), -0.9f, 0.0f, -0.9f, 0.9f, 2.9f, 0.9f);
    // the two that rise
    for (const int work : {static_cast<int>(SEA_GATE), static_cast<int>(BEACON_GATE)})
    {
        const Frame gate = Frame(footOf(work), wayOf(work)).moved(0.0f, -0.3f, 0.0f);
        const float up = leafUp(m, work);
        for (const float x : {-kPost, kPost})
            add(gate, x - 0.45f, -3.5f, -0.6f, x + 0.45f, 2.0f * kLeaf + 2.2f, 0.6f);
        add(gate, -kPost + 0.4f, up, -0.4f, kPost - 0.4f, up + kLeaf, 0.4f);
    }
    add(controlFrame(SEA_GATE), -0.9f, 0.0f, 0.1f, 0.9f, 4.7f, 1.8f);
    add(controlFrame(BEACON_GATE), -1.5f, 0.0f, -1.5f, 1.5f, 2.5f, 1.5f);
    // the harbour's leaves
    for (const float side : {-1.0f, 1.0f})
    {
        const Frame line(footOf(HARBOUR_BOX), wayOf(HARBOUR_BOX));
        add(line.moved(side * kPost, -0.3f, 0.0f), -0.5f, -3.0f, -0.5f, 0.5f, 8.6f, 0.5f);
        add(leafFrame(m, side), 0.5f, 0.3f, -0.18f, kPost - 0.62f, 7.5f, 0.18f);
    }
    add(controlFrame(HARBOUR_BOX), -2.3f, 0.0f, -0.9f, 2.3f, 2.6f, 1.0f);
    // the yards
    for (int yard = 0; yard < YARDS; ++yard)
    {
        const Frame lever(at(pointsLever(yard).at), pointsLever(yard).way);
        add(lever, -0.7f, 0.0f, -0.5f, 1.3f, 2.4f, 0.5f);
        const Frame hold = holdFrame(m, yard);
        const float hand = m.hand(GLIMMER_CAR + yard);
        if (yard == GLIMMER_YARD)
            add(hold, -2.1f, 0.0f, -0.8f, 2.1f, 1.4f, 0.2f);
        else if (yard == HARBOUR_YARD)
        {
            // (rolling, it does not sweep whoever rolls it off the rails)
            const float down = hand > 0.0f && hand < 1.0f ? 900.0f : 0.0f;
            add(hold, 0.0f, -0.6f - down, -0.6f, 7.6f, 0.9f - down, 0.6f);
        }
        else
            add(hold, -2.9f, hand < 1.0f ? 0.0f : -900.0f, -0.3f, 2.9f,
                hand < 1.0f ? 5.4f * (1.0f - 0.94f * eased(hand)) : -899.0f, 0.5f);
    }
}
