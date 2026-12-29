/************************************************************************
     File:        RelicShapes.cpp

     Comment:     See RelicShapes.h. Every shape is made about its foot, y up;
                  its face looks along -z.

*************************************************************************/
#include "RelicShapes.h"

#include <algorithm>
#include <math.h>

#include "ExpeditionPuzzles.h"
#include "Materials.h"
#include "Realm.h"
#include "ShapeSmith.h"

namespace
{
using namespace Shape;
using namespace Expedition;
using TrainModel::Part;

constexpr float kTurn = 6.2831853f;
constexpr float kSeen = 420.0f, kSailSeen = 900.0f;
constexpr int kFolds = 6;         // of the sail's pennant
constexpr float kFold = 1.45f;    // as long as each
constexpr float kPivot = 11.8f;   // the bell's axle, over the floor
constexpr float kRopeOff = 3.55f; // the rope, from under the middle of it

struct Shapes
{
    Range chest, helmet;
    Range gauge, dial, needle;
    Range stand, lens, core;
    Range pole, fold;
    Range post, goggles;
    Range nest, feather;
    Range beam, bell, clapper, rope, grip;
} g;

float round(int i, int sides)
{
    return kTurn * static_cast<float>(i) / static_cast<float>(sides);
}

// Round and hollow or not: a tube from each (radius, height) to the next.
void turned(Smith &s, const std::vector<std::pair<float, float>> &outline, int sides, Paint paint,
            bool foot, bool top)
{
    for (size_t i = 0; i + 1 < outline.size(); ++i)
        s.tube(Pnt3f(0, outline[i].second, 0), Pnt3f(0, outline[i + 1].second, 0), outline[i].first,
               outline[i + 1].first, sides, paint, foot && i == 0, top && i + 2 == outline.size(),
               paint);
}

// An iron-bound chest that the current has half opened, the helmet on it.
void makeHelmet(Smith &s)
{
    s.box(-1.7f, 0.0f, -1.0f, 1.7f, 1.3f, 1.0f, Timber);
    s.box(-1.8f, 1.3f, -1.1f, 1.8f, 1.65f, 1.1f, Planks);
    for (const float x : {-1.35f, 0.0f, 1.35f})
    {
        s.box(x - 0.14f, -0.02f, -1.08f, x + 0.14f, 1.35f, 1.08f, Iron);
        s.box(x - 0.14f, 1.3f, -1.18f, x + 0.14f, 1.73f, 1.18f, Iron);
    }
    s.box(-0.25f, 0.95f, -1.22f, 0.25f, 1.5f, -1.05f, Brass);
    g.chest = s.done();
    // the collar with its bolts, the round of it, and four windows
    s.tube(Pnt3f(0, 1.7f, 0), Pnt3f(0, 2.0f, 0), 1.3f, 1.15f, 14, Brass, true, true, Brass);
    for (int i = 0; i < 8; ++i)
    {
        const float a = round(i, 8) + 0.39f;
        const Pnt3f p(1.12f * cosf(a), 1.98f, 1.12f * sinf(a));
        s.tube(p, p + Pnt3f(0, 0.18f, 0), 0.11f, 0.09f, 6, Bright, false, true, Bright);
    }
    turned(s,
           {{0.86f, 2.0f},
            {1.04f, 2.35f},
            {1.1f, 2.75f},
            {1.0f, 3.2f},
            {0.76f, 3.55f},
            {0.4f, 3.78f},
            {0.2f, 3.84f}},
           14, Brass, false, true);
    for (int i = 0; i < 4; ++i)
    {
        const float a = round(i, 4), c = sinf(a), n = -cosf(a);
        const float size = i == 0 ? 0.62f : 0.42f;
        const Pnt3f out(c, 0.0f, n), at(0.0f, 2.78f, 0.0f);
        s.tube(at + out * 0.9f, at + out * 1.24f, size + 0.08f, size, 12, Verdigris, false, true,
               Pane);
        for (int k = 0; k < 6; ++k)
        {
            const float b = round(k, 6);
            const Pnt3f side(-n, 0.0f, c);
            const Pnt3f p =
                at + out * 1.26f + side * (size * cosf(b)) + Pnt3f(0.0f, size * sinf(b), 0.0f);
            s.tube(p, p + out * 0.08f, 0.09f, 0.07f, 6, Bright, false, true, Bright);
        }
    }
    s.tube(Pnt3f(0.55f, 3.5f, 0.5f), Pnt3f(0.9f, 4.0f, 0.8f), 0.2f, 0.2f, 8, Rust, false, true,
           Iron);
    g.helmet = s.done();
}

// A pipe out of the bed, and on it a dial as wide as a cartwheel.
void makeGauge(Smith &s)
{
    s.box(-1.2f, 0.0f, -1.2f, 1.2f, 0.45f, 1.2f, Stone);
    s.tube(Pnt3f(0, 0.45f, 0), Pnt3f(0, 0.8f, 0), 0.8f, 0.7f, 10, Rivets, false, true, Rivets);
    s.tube(Pnt3f(0, 0.8f, 0), Pnt3f(0, 2.4f, 0), 0.34f, 0.34f, 10, Verdigris, false, false, Rust);
    s.tube(Pnt3f(0, 1.5f, 0), Pnt3f(1.1f, 1.5f, 0), 0.22f, 0.22f, 8, Verdigris, false, true, Iron);
    s.tube(Pnt3f(1.1f, 1.5f, -0.4f), Pnt3f(1.1f, 1.5f, 0.4f), 0.4f, 0.4f, 10, Red, true, true,
           Spokes);
    s.tube(Pnt3f(0, 3.6f, -0.4f), Pnt3f(0, 3.6f, 0.4f), 1.35f, 1.35f, 18, Brass, true, true, Brass);
    s.tube(Pnt3f(0, 3.6f, -0.52f), Pnt3f(0, 3.6f, -0.38f), 1.45f, 1.45f, 18, Bright, true, false,
           Brass);
    g.gauge = s.done();
    s.disc(Pnt3f(0, 3.6f, -0.54f), Pnt3f(0, 0, -1), 1.2f, 18, Dial);
    g.dial = s.done();
    // (about the middle of the dial)
    s.box(-0.07f, -0.25f, -0.05f, 0.07f, 1.0f, 0.02f, Red);
    s.tube(Pnt3f(0, 0, 0.02f), Pnt3f(0, 0, -0.1f), 0.16f, 0.14f, 8, Brass, false, true, Brass);
    g.needle = s.done();
}

// A lighthouse's eye in its frame, still with a gleam in it.
void makeLens(Smith &s)
{
    s.tube(Pnt3f(0, 0, 0), Pnt3f(0, 0.4f, 0), 1.5f, 1.3f, 12, Iron, false, true, Rivets);
    s.tube(Pnt3f(0, 0.4f, 0), Pnt3f(0, 1.1f, 0), 0.45f, 0.35f, 10, Brass, false, false, Brass);
    for (const float x : {-1.0f, 1.0f})
        s.bar(Pnt3f(0.2f * x, 0.9f, 0), Pnt3f(1.75f * x, 2.9f, 0), 0.24f, 0.24f, Brass);
    g.stand = s.done();
    // about its middle: rings of prisms, thickest at the rim
    for (const float r : {0.75f, 1.2f, 1.65f})
        for (int i = 0; i < 18; ++i)
        {
            const float a = round(i, 18), b = round(i + 1, 18);
            const float thick = 0.16f + 0.1f * r;
            s.bar(Pnt3f(r * cosf(a), r * sinf(a), 0), Pnt3f(r * cosf(b), r * sinf(b), 0),
                  r > 1.5f ? 0.34f : 0.12f, thick, r > 1.5f ? Brass : Pane);
        }
    for (int i = 0; i < 6; ++i)
    {
        const float a = round(i, 6);
        s.bar(Pnt3f(0.4f * cosf(a), 0.4f * sinf(a), 0), Pnt3f(1.6f * cosf(a), 1.6f * sinf(a), 0),
              0.08f, 0.14f, Brass);
    }
    g.lens = s.done();
    s.tube(Pnt3f(0, 0, -0.28f), Pnt3f(0, 0, 0.28f), 0.44f, 0.44f, 12, Lamp, true, true, Lamp);
    g.core = s.done();
}

// A mast on the pagoda's tip, and red silk that the wind plays with.
void makeSail(Smith &s)
{
    s.tube(Pnt3f(0, 0, 0), Pnt3f(0, 0.5f, 0), 0.5f, 0.35f, 8, Brass, false, true, Brass);
    s.box(-0.13f, 0.4f, -0.13f, 0.13f, 9.0f, 0.13f, Timber);
    s.tube(Pnt3f(0, 9.0f, 0), Pnt3f(0, 9.4f, 0), 0.1f, 0.3f, 8, Brass, false, false, Brass);
    s.tube(Pnt3f(0, 9.4f, 0), Pnt3f(0, 9.8f, 0), 0.3f, 0.05f, 8, Brass, false, true, Brass);
    s.box(-0.09f, 8.4f, 0.0f, 0.09f, 8.6f, 1.0f, Timber);
    g.pole = s.done();
    // (one fold, from its hinge on to +z, a unit high about its middle)
    s.face(Pnt3f(0.02f, -0.5f, kFold), Pnt3f(0.02f, -0.5f, 0), Pnt3f(0.02f, 0.5f, 0),
           Pnt3f(0.02f, 0.5f, kFold), Red);
    s.face(Pnt3f(-0.02f, -0.5f, 0), Pnt3f(-0.02f, -0.5f, kFold), Pnt3f(-0.02f, 0.5f, kFold),
           Pnt3f(-0.02f, 0.5f, 0), Red);
    s.box(-0.04f, -0.52f, 0, 0.04f, -0.4f, kFold, Brass);
    s.box(-0.04f, 0.4f, 0, 0.04f, 0.52f, kFold, Brass);
    g.fold = s.done();
}

void makeGoggles(Smith &s)
{
    s.box(-0.45f, 0.0f, -0.45f, 0.45f, 0.25f, 0.45f, Iron);
    s.box(-0.14f, 0.25f, -0.14f, 0.14f, 2.5f, 0.14f, Timber);
    s.box(-0.7f, 2.4f, -0.12f, 0.7f, 2.6f, 0.12f, Timber);
    g.post = s.done();
    // (as wide as a head and a half: they are to be seen)
    for (const float x : {-0.56f, 0.56f})
        s.tube(Pnt3f(x, 2.35f, -0.12f), Pnt3f(x, 2.35f, -0.55f), 0.54f, 0.48f, 14, Brass, true,
               true, Pane);
    for (const float x : {-0.56f, 0.56f})
        for (int i = 0; i < 14; ++i)
        {
            const float a = round(i, 14), b = round(i + 1, 14);
            s.bar(Pnt3f(x + 0.5f * cosf(a), 2.35f + 0.5f * sinf(a), -0.56f),
                  Pnt3f(x + 0.5f * cosf(b), 2.35f + 0.5f * sinf(b), -0.56f), 0.13f, 0.13f, Bright);
        }
    s.box(-0.16f, 2.3f, -0.5f, 0.16f, 2.45f, -0.3f, Bright);
    // its strap, over the peg and down behind
    s.bar(Pnt3f(-1.05f, 2.35f, -0.25f), Pnt3f(-0.6f, 2.72f, 0.16f), 0.1f, 0.36f, Bellows);
    s.bar(Pnt3f(1.05f, 2.35f, -0.25f), Pnt3f(0.6f, 2.72f, 0.16f), 0.1f, 0.36f, Bellows);
    s.box(-0.65f, 2.55f, 0.1f, 0.65f, 2.9f, 0.22f, Bellows);
    g.goggles = s.done();
}

void makeFeather(Smith &s)
{
    // sticks laid round and round
    for (int ring = 0; ring < 4; ++ring)
        for (int i = 0; i < 11; ++i)
        {
            const float a = round(i, 11) + 0.31f * static_cast<float>(ring);
            const float r = 1.8f + 0.16f * static_cast<float>(ring), b = a + 0.85f;
            const float y = 0.15f + 0.3f * static_cast<float>(ring);
            s.bar(Pnt3f(r * cosf(a), y, r * sinf(a)),
                  Pnt3f(r * cosf(b), y + (i % 2 == 0 ? 0.22f : -0.05f), r * sinf(b)), 0.24f, 0.24f,
                  i % 3 == 0 ? Planks : Timber);
        }
    s.tube(Pnt3f(0, 0.0f, 0), Pnt3f(0, 0.35f, 0), 1.7f, 1.75f, 11, Rope, true, true, Rope);
    for (const auto &[x, z] : {std::pair<float, float>{-0.7f, 0.5f}, {0.1f, 0.85f}, {0.75f, 0.3f}})
    {
        s.tube(Pnt3f(x, 0.3f, z), Pnt3f(x, 0.65f, z), 0.3f, 0.36f, 9, Blue, false, false, Blue);
        s.tube(Pnt3f(x, 0.65f, z), Pnt3f(x, 1.1f, z), 0.36f, 0.12f, 9, Blue, false, true, Blue);
    }
    g.nest = s.done();
    // its shaft leans back, the vane is widest a third of the way up
    constexpr int kParts = 7;
    const auto on = [](float t) { return Pnt3f(0.0f, 0.3f + 4.0f * t, 1.1f * t * t); };
    for (int i = 0; i < kParts; ++i)
    {
        const float t0 = static_cast<float>(i) / kParts, t1 = static_cast<float>(i + 1) / kParts;
        const auto wide = [](float t) {
            return t < 0.15f ? 0.0f : 0.75f * sinf(3.1f * powf((t - 0.15f) / 0.85f, 0.7f));
        };
        const Pnt3f a = on(t0), b = on(t1);
        s.bar(a, b, 0.12f, 0.12f, White);
        const float w0 = wide(t0), w1 = wide(t1);
        const Paint paint = i >= kParts - 2 ? Black : White;
        for (const float side : {-1.0f, 1.0f})
        {
            const Pnt3f p(side * w0, a.y + 0.35f * w0, a.z), q(side * w1, b.y + 0.35f * w1, b.z);
            s.face(a, p, q, b, paint);
            s.face(p, a, b, q, paint);
        }
    }
    g.feather = s.done();
}

void makeBell(Smith &s)
{
    // the beam it hangs from, wall to wall under the boards
    s.box(-8.6f, kPivot + 0.1f, -0.55f, 8.6f, kPivot + 0.7f, 0.55f, Timber);
    for (const float x : {-2.5f, 2.5f})
        s.box(x - 0.2f, kPivot - 0.35f, -0.62f, x + 0.2f, kPivot + 0.72f, 0.62f, Iron);
    g.beam = s.done();
    // about its axle, along x: the headstock, the wheel for the rope, the bell
    s.tube(Pnt3f(-2.7f, 0, 0), Pnt3f(kRopeOff + 0.2f, 0, 0), 0.17f, 0.17f, 8, Iron, true, true,
           Iron);
    s.box(-1.6f, -0.55f, -0.42f, 1.6f, 0.3f, 0.42f, Timber);
    for (const float x : {-1.1f, 0.0f, 1.1f})
        s.box(x - 0.12f, -1.0f, -0.46f, x + 0.12f, 0.36f, 0.46f, Iron);
    s.tube(Pnt3f(kRopeOff - 0.14f, 0, 0), Pnt3f(kRopeOff + 0.14f, 0, 0), 1.5f, 1.5f, 18, Timber,
           true, true, Spokes);
    const std::vector<std::pair<float, float>> outline = {
        {0.7f, -0.75f}, {1.15f, -0.95f}, {1.32f, -1.4f}, {1.42f, -2.3f},
        {1.6f, -3.2f},  {1.95f, -3.9f},  {2.35f, -4.35f}};
    // (thick at the lip, and with an inside)
    for (size_t i = 0; i + 1 < outline.size(); ++i)
        s.tube(Pnt3f(0, outline[i + 1].second, 0), Pnt3f(0, outline[i].second, 0),
               outline[i + 1].first, outline[i].first, 20, Verdigris, false, i == 0, Verdigris);
    s.tube(Pnt3f(0, -4.6f, 0), Pnt3f(0, -4.35f, 0), 2.35f, 2.42f, 20, Brass, false, true, Brass);
    s.tube(Pnt3f(0, -3.25f, 0), Pnt3f(0, -3.05f, 0), 1.68f, 1.64f, 20, Brass, true, true, Brass);
    s.tube(Pnt3f(0, -1.6f, 0), Pnt3f(0, -1.45f, 0), 1.42f, 1.4f, 20, Brass, true, true, Brass);
    s.disc(Pnt3f(0, -4.58f, 0), Pnt3f(0, -1, 0), 2.33f, 20, Black);
    g.bell = s.done();
    s.bar(Pnt3f(0, -1.0f, 0), Pnt3f(0, -4.7f, 0), 0.2f, 0.2f, Iron);
    s.tube(Pnt3f(0, -5.15f, 0), Pnt3f(0, -4.55f, 0), 0.3f, 0.48f, 10, Iron, true, true, Iron);
    g.clapper = s.done();
    // from the wheel down, as it hangs; the grip is of red and white wool
    s.box(-0.09f, 2.0f, -0.09f, 0.09f, kPivot + RelicShapes::kPulls + 0.6f, 0.09f, Rope);
    g.rope = s.done();
    s.tube(Pnt3f(0, 2.7f, 0), Pnt3f(0, 3.1f, 0), 0.12f, 0.25f, 8, Stripes, true, false, Stripes);
    s.tube(Pnt3f(0, 3.1f, 0), Pnt3f(0, 5.0f, 0), 0.25f, 0.25f, 8, Stripes, false, false, Stripes);
    s.tube(Pnt3f(0, 5.0f, 0), Pnt3f(0, 5.4f, 0), 0.25f, 0.12f, 8, Stripes, false, true, Stripes);
    s.tube(Pnt3f(0, 1.7f, 0), Pnt3f(0, 2.05f, 0), 0.24f, 0.2f, 8, Rope, true, true, Rope);
    g.grip = s.done();
}

class Scene
{
  public:
    Scene(const RelicShapes::State &state, std::vector<Part> &out) : m_state(state), m_out(out)
    {
    }
    void all()
    {
        for (int i = 0; m_state.album && i < RELICS; ++i)
        {
            const Pnt3f at = relicPlace(i).at;
            if (!m_state.album->took(i) && near(at, i == SAIL ? kSailSeen : kSeen))
                relic(i, Frame(at, 1.5707963f));
        }
        const Pnt3f foot = RelicShapes::rope() + Pnt3f(-kRopeOff, 0.0f, 0.0f);
        if (near(foot, kSeen))
            bell(Frame(foot, 1.5707963f));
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
    void relic(int which, const Frame &at)
    {
        const float t = m_state.time;
        switch (which)
        {
        case HELMET: {
            const Frame here = at.turned(0.9f, 0, 1, 0);
            add(g.chest, here);
            add(g.helmet, here, Materials::Gold);
            break;
        }
        case GAUGE: {
            const Frame here = at.turned(3.14159265f, 0, 1, 0);
            add(g.gauge, here, Materials::Gold);
            add(g.dial, here, Materials::Plain, 0.55f);
            add(g.needle,
                here.moved(0.0f, 3.6f, -0.6f)
                    .turned(1.4f + 0.12f * sinf(7.0f * t) + 0.5f * sinf(0.7f * t), 0, 0, 1),
                Materials::Plain, 0.4f);
            break;
        }
        case LENS: {
            add(g.stand, at, Materials::Gold);
            const Frame turns = at.moved(0.0f, 2.9f, 0.0f).turned(0.6f * t, 0, 1, 0);
            add(g.lens, turns, Materials::Glass, 0.25f);
            add(g.core, turns, Materials::Plain, 0.85f + 0.15f * sinf(2.0f * t));
            break;
        }
        case SAIL: {
            add(g.pole, at);
            Frame fold = at.moved(0.0f, 6.8f, 0.12f).turned(0.5f, 0, 1, 0);
            for (int i = 0; i < kFolds; ++i)
            {
                const float k = static_cast<float>(i);
                fold = fold.turned(0.34f * sinf(5.2f * t - 1.15f * k) + 0.03f * k, 0, 1, 0)
                           .turned(0.05f * sinf(2.3f * t - 0.7f * k), 1, 0, 0);
                const float high = 3.4f - 0.45f * k;
                add(g.fold, fold.sized(1.0f, high, 1.0f), Materials::Plain, 0.12f);
                fold = fold.moved(0.0f, 0.0f, kFold);
            }
            break;
        }
        case GOGGLES: {
            const Frame here = at.turned(2.5f, 0, 1, 0).sized(1.3f, 1.3f, 1.3f);
            add(g.post, here);
            add(g.goggles, here.moved(0.0f, 0.03f * sinf(1.7f * t), 0.0f), Materials::Gold);
            break;
        }
        default:
            add(g.nest, at.sized(1.5f, 1.5f, 1.5f));
            add(g.feather,
                at.sized(1.6f, 1.6f, 1.6f)
                    .moved(0.0f, 0.0f, -0.2f)
                    .turned(0.09f * sinf(1.3f * t), 0, 0, 1),
                Materials::Plain, 0.15f);
            break;
        }
    }
    void bell(const Frame &at)
    {
        add(g.beam, at);
        // (its axle lies along x)
        const Frame hangs = at.moved(0.0f, kPivot, 0.0f);
        add(g.bell, hangs.turned(m_state.swing, 1, 0, 0), Materials::Iron);
        add(g.clapper, hangs.turned(0.55f * m_state.swing, 1, 0, 0), Materials::Iron);
        const Frame rope =
            at.moved(kRopeOff, -RelicShapes::kPulls * m_state.pull + 1.2f * m_state.swing, 0.0f);
        add(g.rope, rope);
        add(g.grip, rope);
    }

    const RelicShapes::State &m_state;
    std::vector<Part> &m_out;
};
} // namespace

void RelicShapes::make(std::vector<TrainModel::Vertex> &vertices)
{
    Smith s(vertices);
    makeHelmet(s);
    makeGauge(s);
    makeLens(s);
    makeSail(s);
    makeGoggles(s);
    makeFeather(s);
    makeBell(s);
}

void RelicShapes::parts(const State &state, std::vector<Part> &out)
{
    TrainModel::vertices(); // (the shapes are among them)
    Scene(state, out).all();
}

Pnt3f RelicShapes::rope()
{
    // (the hall's floor is a block over the square: RealmSites.cpp, clockTower())
    const Realm::Site &tower = Realm::site(Realm::CLOCK_TOWER);
    constexpr float kFloor = 25.0f;
    return Pnt3f(tower.x + 1.25f + kRopeOff, kFloor, tower.z + 1.25f);
}
