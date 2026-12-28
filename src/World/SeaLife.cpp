/************************************************************************
     File:        SeaLife.cpp

     Comment:     The sea life: everything is built from boxes and animated by
                  moving them. All the models face +z. See SeaLife.h and
                  OceanWorld::seaLife().

*************************************************************************/

#include <algorithm>
#include <cmath>
#include <math.h>
#include <string>
#include <utility>
#include <vector>

#include "SeaLife.h"
#include "OceanWorld.h"
#include "ReefFish.h"
#include "SeaCreatures.h"
#include "SeaGrid.h"
#include "TexturePack.h"
#include "TourScenes.h"
#include "TourShow.h"
#include "TourStory.h"
#include "TrainModel.h"

using namespace Sea;
using TourShow::gallery;
using TourShow::galleryGlass;
using TourShow::mineChase;
using TourShow::tntPicture;
using TourShow::tourArch;
using TourShow::tourAtlas;
using TourShow::tourDragonReturns;
using TourShow::tourHall;
using TourShow::tourLight;
using TourShow::tourSparks;
using TourShow::tourTunnel;
using TourShow::tourWhale;

namespace
{
void cross3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

// One box's 24 corners (SeaCreatures::kCube's faces: the order and winding
// OpenGL draws them as quads, VulkanSeaLife's cube) in the world's
// coordinates (fishBox() drew them once with OpenGL's matrix stack doing
// this), where each lies in its picture, its colour and glow on each.
// Returns the highest corner's height.
float fishBox(const OceanWorld::Box &box, OceanWorld::LifeVertex out[24])
{
    const float *m = box.model; // column major
    // the 8 corners
    float corners[8][3];
    float top = -1e30f;
    for (int c = 0; c < 8; ++c)
    {
        const float p[3] = {(c & 1) ? box.hi[0] : box.lo[0], (c & 2) ? box.hi[1] : box.lo[1],
                            (c & 4) ? box.hi[2] : box.lo[2]};
        for (int k = 0; k < 3; ++k)
            corners[c][k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
        top = fmaxf(top, corners[c][1]);
    }
    // The normals of the +x, +y and +z faces: the columns of the inverse
    // transpose of the matrix's 3 x 3 corner (OpenGL's normal matrix, with
    // the camera's turn taken off again by the light shader), which are
    // the cross products of its columns over its determinant.
    const float a[3] = {m[0], m[1], m[2]}, b[3] = {m[4], m[5], m[6]}, c[3] = {m[8], m[9], m[10]};
    float axes[3][3];
    cross3(b, c, axes[0]);
    cross3(c, a, axes[1]);
    cross3(a, b, axes[2]);
    const float det = a[0] * axes[0][0] + a[1] * axes[0][1] + a[2] * axes[0][2];
    for (int k = 0; k < 3; ++k)
    {
        const float length =
            sqrtf(axes[k][0] * axes[k][0] + axes[k][1] * axes[k][1] + axes[k][2] * axes[k][2]);
        // (a box squashed flat has no inverse: its face keeps its own axis)
        const float s = length > 0.0f ? (det < 0.0f ? -1.0f : 1.0f) / length : 0.0f;
        for (int i = 0; i < 3; ++i)
            axes[k][i] = s != 0.0f ? axes[k][i] * s : (i == k ? 1.0f : 0.0f);
    }
    for (int v = 0; v < 24; ++v)
    {
        OceanWorld::LifeVertex &vertex = out[v];
        const SeaCreatures::Corner &k = SeaCreatures::kCube[v];
        const float *p = corners[(k.corner[0] > 0.5f ? 1 : 0) | (k.corner[1] > 0.5f ? 2 : 0) |
                                 (k.corner[2] > 0.5f ? 4 : 0)];
        for (int i = 0; i < 3; ++i)
        {
            vertex.pos[i] = p[i];
            vertex.normal[i] =
                axes[0][i] * k.normal[0] + axes[1][i] * k.normal[1] + axes[2][i] * k.normal[2];
            vertex.colour[i] = box.colour[i];
        }
        vertex.colour[3] = 255; // glColor3ub's alpha
        vertex.uv[0] =
            box.netU[0] + k.du[0] * box.netU[1] + k.du[1] * box.netU[2] + k.du[2] * box.netU[3];
        vertex.uv[1] =
            box.netV[0] + k.dv[0] * box.netV[1] + k.dv[1] * box.netV[2] + k.dv[2] * box.netV[3];
        vertex.glow = box.glow;
    }
    return top;
}
} // namespace

namespace Sea
{
void mapSurface(OceanWorld::Box &box, int atlas, Surface surface)
{
    box.picture = atlas;
    box.netV[0] =
        static_cast<float>(surface == Surface::Crystal ? Surface::Stone : surface) * 0.25f;
    for (int axis = 1; axis <= 3; ++axis)
    {
        box.netU[axis] = 15.99f / tourWidth;
        // Keep the top and bottom texel centres inside this band without moving V1.
        box.netV[axis] = 0.125f - (axis == 2 ? 0.5f / 128 : 0.0f);
    }
}
} // namespace Sea

namespace
{
int tropicalKind(int variety)
{
    return kTropical[variety].shape == 0 ? SeaCreatures::TROPICAL_A : SeaCreatures::TROPICAL_B;
}
} // namespace

namespace Sea
{
FishLook fishLook(int what)
{
    static const unsigned char cod[2][3] = {{150, 190, 230}, {70, 100, 150}};
    static const unsigned char salmon[2][3] = {{240, 130, 150}, {250, 240, 220}};
    static const unsigned char puffer[2][3] = {{250, 210, 90}, {230, 120, 40}};
    switch (what)
    {
    case COD_FISH:
        return {SeaCreatures::COD, COD_PICTURE, cod[0], cod[1], 1.9f, 1.6f};
    case SALMON_FISH:
        return {SeaCreatures::SALMON, SALMON_PICTURE, salmon[0], salmon[1], 1.9f, 1.7f};
    case PUFFER_FISH:
        return {SeaCreatures::PUFFERFISH, PUFFERFISH_PICTURE, puffer[0], puffer[1], 1.8f, 1.2f};
    default:
        return {tropicalKind(what),
                TROPICAL_PICTURES + what,
                kTropical[what].body,
                kTropical[what].stripes,
                2.2f,
                1.1f};
    }
}
} // namespace Sea

namespace
{
// The game's pixel in the sea's units: a cod is 15 of them long, about as
// long as the plain fish.
const float kGamePixel = 0.125f;
} // namespace

namespace Sea
{
bool wears(const std::vector<SeaCreatures::Picture> *pictures, int n)
{
    return pictures && n >= 0 && static_cast<size_t>(n) < pictures->size() &&
           (*pictures)[static_cast<size_t>(n)].width > 0;
}

void addCreature(Life &life, int kind, int picture, float motion, const PlainLook *plain)
{
    const SeaCreatures::Model &model = SeaCreatures::model(kind);
    SeaCreatures::partMatrices(model, motion, life.parts);
    life.push();
    // the game's model space has y down and the head to -z: turned half
    // round about x, to the sea's y up and head to +z
    life.scale(kGamePixel, -kGamePixel, -kGamePixel);
    life.translate(-model.centre[0], -model.centre[1], -model.centre[2]);
    for (size_t i = 0; i < model.boxes.size(); ++i)
    {
        const SeaCreatures::Box &b = model.boxes[i];
        if (picture < 0 && plain && !plain->colours.empty())
            life.colour(plain->colours[(std::min)(i, plain->colours.size() - 1)].data());
        life.box(&life.parts[static_cast<size_t>(b.part) * 16], kind, b, picture);
    }
    if (picture < 0 && plain)
    {
        // (dark, and not glowing with the rest)
        const float glow = life.glow;
        life.glow = 0.0f;
        life.colour(16, 16, 20);
        life.box(&life.parts[static_cast<size_t>(plain->eyes.part) * 16], kind, plain->eyes, -1);
        life.glow = glow;
    }
    life.pop();
}
} // namespace Sea

namespace
{
// The patch of water a creature keeps to: it wanders about inside the
// ellipse (radiusX, radiusZ) around (x, y, z) and never leaves it. `speed`
// sets how briskly, `phase` makes each creature's path its own.
struct Lap
{
    float x, y, z, radiusX, radiusZ, speed, phase, scale;
};

// A smooth path that keeps within -1..1 on each axis and takes a long time
// to repeat: a few sine waves whose periods do not line up. With `nimble`
// a quicker, smaller wave is added, for small fish that dart about.
void wanderAt(float a, float phase, bool nimble, float out[3])
{
    const float p = phase * 7.31f;
    float x = 0.62f * sinf(a + p) + 0.38f * sinf(a * 2.31f + p * 1.7f + 1.3f);
    float z = 0.62f * cosf(a * 0.83f + p * 0.6f) + 0.38f * sinf(a * 1.87f + p * 2.3f + 4.1f);
    float y = 0.6f * sinf(a * 1.31f + p * 1.1f + 2.0f) + 0.4f * sinf(a * 2.9f + p * 0.7f);
    if (nimble)
    {
        x = 0.85f * x + 0.15f * sinf(a * 4.13f + p * 3.1f);
        z = 0.85f * z + 0.15f * cosf(a * 3.7f + p * 2.9f);
    }
    out[0] = x;
    out[1] = y;
    out[2] = z;
}

// Moves to where the creature is now, nose pointing the way it is swimming
// (tilting up and down a little as it climbs and dives). `offset` moves the
// whole patch, which is how a school drifts about together.
void enterLap(Life &life, const Lap &lap, float time, float bob, bool nimble = false,
              const float *offset = nullptr)
{
    // laps are given in the first layout's units: scaled out, at the same
    // speed through the water
    const float a = time * fabsf(lap.speed) / kScale + lap.phase;
    float here[3], ahead[3];
    wanderAt(a, lap.phase, nimble, here);
    wanderAt(a + 0.05f, lap.phase, nimble, ahead);
    const float scaleAxis[3] = {lap.radiusX * kScale, bob, lap.radiusZ * kScale};
    float position[3], heading[3];
    for (int k = 0; k < 3; ++k)
    {
        position[k] = here[k] * scaleAxis[k];
        heading[k] = (ahead[k] - here[k]) * scaleAxis[k];
    }
    const float flat = sqrtf(heading[0] * heading[0] + heading[2] * heading[2]);
    const float turn = flat > 1.0e-5f ? atan2f(heading[0], heading[2]) : 0.0f;
    float pitch = flat > 1.0e-5f ? atan2f(heading[1], flat) : 0.0f;
    pitch = fmaxf(-0.6f, fminf(0.6f, pitch));
    life.push();
    life.translate(lap.x * kScale + position[0] + (offset ? offset[0] : 0.0f),
                   lap.y + position[1] + (offset ? offset[1] : 0.0f),
                   lap.z * kScale + position[2] + (offset ? offset[2] : 0.0f));
    life.rotate(turn * 57.29578f, 0.0f, 1.0f, 0.0f);
    life.rotate(-pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
    life.scale(lap.scale, lap.scale, lap.scale);
}
} // namespace

namespace Sea
{
void addFishShape(Life &life, const unsigned char body[3], const unsigned char fin[3], float wag)
{
    life.colour(body);
    life.box(-0.22f, -0.35f, -0.55f, 0.22f, 0.35f, 0.6f);
    life.box(-0.16f, -0.24f, 0.6f, 0.16f, 0.2f, 0.85f);
    // a black dot of an eye on each side of the head
    life.colour(16, 16, 20);
    life.box(-0.235f, 0.06f, 0.34f, 0.235f, 0.2f, 0.48f);
    life.colour(fin);
    life.box(-0.24f, -0.37f, -0.05f, 0.24f, 0.37f, 0.15f); // stripe
    life.box(-0.05f, 0.35f, -0.35f, 0.05f, 0.6f, 0.2f);    // dorsal fin
    life.push();
    life.translate(0.0f, 0.0f, -0.55f);
    life.rotate(wag, 0.0f, 1.0f, 0.0f);
    life.box(-0.06f, -0.38f, -0.5f, 0.06f, 0.38f, 0.0f);
    life.pop();
}
} // namespace Sea

namespace
{
void addTurtle(Life &life, float time)
{
    life.colour(58, 112, 70);
    life.box(-1.1f, -0.35f, -1.4f, 1.1f, 0.35f, 1.4f);
    life.colour(96, 150, 84);
    life.box(-0.8f, 0.35f, -1.05f, 0.8f, 0.6f, 1.05f); // top of the shell
    life.colour(206, 196, 140);
    life.box(-0.95f, -0.48f, -1.2f, 0.95f, -0.35f, 1.2f); // plastron
    life.colour(120, 160, 96);
    life.box(-0.35f, -0.2f, 1.4f, 0.35f, 0.3f, 2.1f); // head
    life.colour(16, 16, 20);
    life.box(-0.37f, 0.08f, 1.8f, 0.37f, 0.22f, 1.94f); // eyes
    life.colour(120, 160, 96);
    life.box(-0.75f, -0.1f, -1.9f, -0.3f, 0.05f, -1.3f);
    life.box(0.3f, -0.1f, -1.9f, 0.75f, 0.05f, -1.3f);
    const float flap = sinf(time * 2.0f) * 26.0f;
    for (int side = -1; side <= 1; side += 2)
    {
        life.push();
        life.translate(1.1f * static_cast<float>(side), 0.0f, 0.8f);
        life.rotate(flap * static_cast<float>(side), 0.0f, 0.0f, 1.0f);
        if (side > 0)
            life.box(0.0f, -0.08f, -0.35f, 1.6f, 0.08f, 0.35f);
        else
            life.box(-1.6f, -0.08f, -0.35f, 0.0f, 0.08f, 0.35f);
        life.pop();
    }
}

// The squid and the dolphin without a pack's pictures: their models' boxes
// in plain colours (one for each box, as SeaCreatures builds them) and
// dark eyes.
const PlainLook &plainSquid(bool glow)
{
    static const PlainLook squid = {{{38, 58, 88}, {52, 76, 108}},
                                    {0, {-6.1f, 2.0f, -1.0f}, {12.2f, 2.0f, 2.0f}, 0, 0}};
    static const PlainLook glowing = {{{28, 112, 122}, {70, 180, 172}},
                                      {0, {-6.1f, 2.0f, -1.0f}, {12.2f, 2.0f, 2.0f}, 0, 0}};
    return glow ? glowing : squid;
}

const PlainLook &plainDolphin()
{
    static const PlainLook dolphin = {{{112, 124, 140},
                                       {92, 104, 120},
                                       {92, 104, 120},
                                       {92, 104, 120},
                                       {112, 124, 140},
                                       {92, 104, 120},
                                       {120, 132, 148},
                                       {160, 168, 178}},
                                      {6, {-4.1f, -1.0f, -1.0f}, {8.2f, 1.0f, 1.0f}, 0, 0}};
    return dolphin;
}

// A squid at `time` (Reef::squid), as the game's swims: it spreads its
// tentacles slowly, closes them hard and shoots forward, then coasts and
// drifts a while before the next stroke. No two strokes alike: each its
// own length (0.34 to 1.66 times the squid's own pace, most near it: each
// end moves up to a third of a pace either way), its own push and
// its own spread, so the squid never keep time with one another or with
// themselves. Its way is a wandering path in its patch (wanderAt()), not
// a ring; it turns along it, head first, tipped further over the faster
// it goes.
void addSquid(Life &life, const SquidSpot &q, float time,
              const std::vector<SeaCreatures::Picture> *pictures)
{
    const float pace = 2.4f + 1.4f * (q.phase / 6.2832f); // seconds a stroke, on average
    // a stroke's start: k paces in, moved up to a third of a pace either
    // way, so the strokes are of every length but still in order
    const auto start = [&](float k) {
        return (k + 0.66f * (unit(static_cast<int>(k), q.id, 691u) - 0.5f)) * pace;
    };
    const float t = time + q.phase * pace;
    float k = floorf(t / pace);
    if (t < start(k))
        k -= 1.0f;
    else if (t >= start(k + 1.0f))
        k += 1.0f;
    const float t0 = start(k), t1 = start(k + 1.0f);
    const float f = (t - t0) / (t1 - t0);
    // how far it has come: 2.2 units a stroke on average, each stroke a
    // little more or less (cumulative, but every stroke's own end stays
    // within half a unit of 2.2 k)
    const auto reach = [&](float n) {
        return (n + 0.45f * (unit(static_cast<int>(n), q.id, 692u) - 0.5f)) * 2.2f;
    };
    const float d0 = reach(k), d1 = reach(k + 1.0f);
    const float spread = 26.0f + 22.0f * unit(static_cast<int>(k), q.id, 693u);
    const float rest = 0.35f + 0.25f * unit(static_cast<int>(k), q.id, 694u); // when it closes
    float flare = 0.0f, push = 0.0f, speed = 0.0f;
    if (f < rest)
    {
        // coasting to a stop, then spreading the tentacles slowly
        const float open = f / rest;
        flare = spread * open * open * (3.0f - 2.0f * open);
    }
    else
    {
        const float g = (f - rest) / (1.0f - rest);
        flare = spread * fmaxf(1.0f - g * 4.0f, 0.0f);
        push = 1.0f - (1.0f - g) * (1.0f - g) * (1.0f - g);
        // (eased in over the first eighth, so it tips over smoothly
        // instead of snapping as the stroke starts)
        speed = (1.0f - g) * (1.0f - g) * fminf(g * 8.0f, 1.0f) * (d1 - d0) / 2.2f;
    }
    const float along = (d0 + (d1 - d0) * push) / q.radius;
    float here[3], ahead[3];
    wanderAt(along * 0.5f, q.phase, false, here);
    wanderAt(along * 0.5f + 0.02f, q.phase, false, ahead);
    const float dx = ahead[0] - here[0], dz = ahead[2] - here[2];
    life.push();
    // (0.7 of the radius on each axis: within it all round)
    life.translate(q.x + here[0] * 0.7f * q.radius,
                   q.y + 1.2f * here[1] + 0.5f * sinf(time * 0.37f + q.phase),
                   q.z + here[2] * 0.7f * q.radius);
    life.rotate(atan2f(dx, dz) * 57.29578f, 0.0f, 1.0f, 0.0f);
    life.rotate(45.0f + 8.0f * here[1] + 30.0f * fminf(speed, 1.2f), 1.0f, 0.0f, 0.0f);
    const float size = 1.7f + 0.6f * unit(q.id, 0, 695u);
    life.scale(size, size, size);
    const int kind = q.glow ? SeaCreatures::GLOW_SQUID : SeaCreatures::SQUID;
    const int picture = q.glow ? GLOW_SQUID_PICTURE : SQUID_PICTURE;
    // a glow squid glows, as the game's shines in the dark, dimly enough
    // not to stand out from the reef's own lights
    life.glow = q.glow ? 0.3f : 0.0f;
    addCreature(life, kind, wears(pictures, picture) ? picture : -1, flare + 4.0f,
                &plainSquid(q.glow));
    life.glow = 0.0f;
    life.pop();
}

// A pod of dolphins' patch of water (a Lap) and when each comes up to
// breathe: they swim 4 to 11 under the surface, rising and sinking, and
// every `kBreath` seconds leap clear of the water and dive back in.
const float kBreath = 14.0f;

void dolphinAt(const Lap &lap, float time, float leap, float out[3])
{
    float w[3];
    wanderAt(time * lap.speed / kScale + lap.phase, lap.phase, false, w);
    const float cycle = time / kBreath + leap;
    const float f = cycle - floorf(cycle);
    float y = lap.y + 3.2f * sinf(f * 6.2832f);
    // the leap, at the top of the rise: about a second and a half through
    // the air, on an arch that starts and ends level (sin squared), so the
    // dolphin's pitch, taken from its path, eases up and down instead of
    // snapping at the take-off and the dive
    if (f > 0.16f && f < 0.34f)
    {
        const float s = sinf((f - 0.16f) / 0.18f * 3.1416f);
        y += 11.0f * s * s;
    }
    out[0] = lap.x * kScale + w[0] * lap.radiusX * kScale;
    out[1] = y;
    out[2] = lap.z * kScale + w[2] * lap.radiusZ * kScale;
}

// A dolphin of a pod: one after another on the pod's way, each a little
// to its own side, leaping one after the other.
void addDolphin(Life &life, const Lap &lap, int one, float time,
                const std::vector<SeaCreatures::Picture> *pictures)
{
    const float own = time - 1.1f * static_cast<float>(one);
    const float leap = 0.05f * static_cast<float>(one);
    float here[3], next[3];
    dolphinAt(lap, own, leap, here);
    dolphinAt(lap, own + 0.05f, leap, next);
    const float dx = next[0] - here[0], dy = next[1] - here[1], dz = next[2] - here[2];
    const float flat = sqrtf(dx * dx + dz * dz) + 1.0e-5f;
    const float side = one == 0 ? 0.0f : (one % 2 == 1 ? 2.5f : -2.5f);
    const float pitch = fmaxf(-1.1f, fminf(1.1f, atan2f(dy, flat)));
    life.push();
    life.translate(here[0] + dz / flat * side, here[1], here[2] - dx / flat * side);
    life.rotate(atan2f(dx, dz) * 57.29578f, 0.0f, 1.0f, 0.0f);
    life.rotate(-pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
    life.scale(lap.scale, lap.scale, lap.scale);
    addCreature(life, SeaCreatures::DOLPHIN,
                wears(pictures, DOLPHIN_PICTURE) ? DOLPHIN_PICTURE : -1,
                sinf(own * 6.0f + lap.phase) * 10.0f, &plainDolphin());
    life.pop();
}
// Small shoals shelter in the clear reef corridor. Anchor them to the
// world, not the moving camera, so the train actually passes between them.
void partingShoal(Life &life, float cue, float crossing,
                  const std::vector<SeaCreatures::Picture> *pictures)
{
    if (cue < crossing - 3 || cue > crossing + 2)
        return;
    const float seconds =
        static_cast<float>(TourShow::elapsedAt(cue) - TourShow::elapsedAt(crossing));
    if (seconds <= -3.5f || seconds >= 2.2f)
        return;
    float p[3], q[3];
    TourShow::railPoint(crossing, p);
    TourShow::railPoint(crossing + 0.05f, q);
    life.push();
    life.translate(p[0], p[1], p[2]);
    life.rotate(57.29578f * atan2f(q[0] - p[0], q[2] - p[2]), 0, 1, 0);
    for (int i = 0; i < 14; ++i)
    {
        const float phase = 2.4f * static_cast<float>(i) + crossing;
        const float side = i % 2 == 0 ? -1.f : 1.f;
        const float row = static_cast<float>(i / 2);
        // Leaders turn first. The turn propagates toward the back and
        // resolves before the camera arrives. Derivatives steer the bodies.
        const float t = std::clamp((seconds + 1.38f - 0.055f * row) / 0.96f, 0.f, 1.f);
        const float split = t * t * (3 - 2 * t);
        const float speed = 6 * t * (1 - t) / 0.96f;
        const float drift = phase + seconds * 1.8f;
        const float vx = side * (4.1f * speed + 0.36f * cosf(drift));
        const float vy = 0.65f * speed - 0.27f * sinf(drift);
        const float vz = 1.1f + 0.8f * speed;
        const FishLook look = fishLook((i * 5 + static_cast<int>(crossing)) % kTropicalCount);
        const bool dressed = wears(pictures, look.picture);
        const float size = (dressed ? look.dressed : look.plain) * (0.73f + 0.13f * cosf(phase)) *
                           TourShow::fade(seconds, -3.5f, -2.7f) *
                           (1 - TourShow::fade(seconds, 1.5f, 2.2f));
        life.push();
        life.translate(side * (1.15f + 0.5f * cosf(phase) + 4.1f * split + 0.2f * sinf(drift)),
                       3.7f + 0.9f * sinf(phase) + 0.65f * split + 0.15f * cosf(drift),
                       4.2f - 1.4f * row + 1.1f * seconds + 0.8f * split);
        life.rotate(57.29578f * atan2f(vx, vz), 0, 1, 0);
        life.rotate(-57.29578f * atan2f(vy, sqrtf(vx * vx + vz * vz)), 1, 0, 0);
        life.scale(size, size, size);
        const float wag = (15 + 6 * speed) * sinf(phase + 6 * seconds + 11 * split);
        if (dressed)
            addCreature(life, look.kind, look.picture, wag);
        else
            addFishShape(life, look.body, look.fin, wag);
        life.pop();
    }
    life.pop();
}
} // namespace

float OceanWorld::lifeVertices(const std::vector<Box> &boxes, std::vector<LifeVertex> &out)
{
    out.resize(boxes.size() * 24);
    float top = -1e30f;
    for (size_t i = 0; i < boxes.size(); ++i)
        top = fmaxf(top, fishBox(boxes[i], &out[i * 24]));
    return top;
}

void OceanWorld::seaLife(float time, std::vector<Box> &out,
                         const std::vector<SeaCreatures::Picture> *pictures, float show)
{
    out.clear();
    Life life(out);

    // Fish on the reefs (theReef()): each roams its own way alone,
    // turned the way it is swimming at the moment, tilting as it climbs
    // or dives, its tail beating faster when it hurries.
    const float ahead = 0.12f; // seconds: where a fish is about to be
    const Reef &reef = theReef();
    for (size_t i = 0; i < reef.fish.size(); ++i)
    {
        const ReefFish &fish = reef.fish[i];
        const FishLook look = fishLook(fish.what);
        const bool dressed = wears(pictures, look.picture);
        float here[3], next[3];
        const float along = fishAt(reef, fish, time, here);
        fishAt(reef, fish, time + ahead, next);
        const float dx = next[0] - here[0], dy = next[1] - here[1], dz = next[2] - here[2];
        const float flat = sqrtf(dx * dx + dz * dz);
        const float heading = atan2f(dx, dz);
        const float pitch = fmaxf(-0.5f, fminf(0.5f, atan2f(dy, flat + 1.0e-4f)));
        const float pace = flat / ahead; // units a second
        const float seed = fish.phase * 3.0f;
        const float size = (dressed ? look.dressed : look.plain) *
                           (0.85f + 0.3f * unit(static_cast<int>(i), 0, 661u));
        // A beat of the tail for every 0.7 of its length the fish swims
        // (its models are about 1.65 long before scaling): by the way it
        // has come, not the time, so it beats faster as it hurries and
        // slower as it eases off, never jumping in phase, and it does not
        // seem to swim on the spot. Harder when hurrying.
        const float stroke = 0.7f * 1.65f * size;
        const float wag =
            sinf(along / stroke * 6.2832f + seed) * (14.0f + 8.0f * fminf(pace / fish.speed, 1.6f));
        life.push();
        life.translate(here[0], here[1], here[2]);
        life.rotate(heading * 57.29578f, 0.0f, 1.0f, 0.0f);
        life.rotate(-pitch * 57.29578f, 1.0f, 0.0f, 0.0f);
        life.scale(size, size, size);
        if (dressed)
            addCreature(life, look.kind, look.picture, wag);
        else
            addFishShape(life, look.body, look.fin, wag);
        life.pop();
    }

    // Squid in the open water beside the ride, each alone on its ring
    // (theReef()), and glow squid between the ruins and the wreck.
    for (const SquidSpot &q : reef.squid)
        addSquid(life, q, time, pictures);

    // Everything large keeps above the scenery limit (y = -15) and roams its
    // own patch of open water.
    const Lap turtles[] = {{196.0f, -12.0f, -6.0f, 40.0f, 46.0f, 0.07f, 0.5f, 1.5f},
                           {-66.0f, -11.0f, 176.0f, 55.0f, 17.0f, 0.06f, 2.0f, 1.3f},
                           {-185.0f, -10.0f, -165.0f, 16.0f, 16.0f, 0.16f, 4.0f, 1.4f}};
    for (const Lap &lap : turtles)
    {
        enterLap(life, lap, time, 1.0f);
        if (wears(pictures, TURTLE_PICTURE))
            addCreature(life, SeaCreatures::TURTLE, TURTLE_PICTURE,
                        sinf((time + lap.phase) * 2.0f) * 26.0f);
        else
            addTurtle(life, time + lap.phase);
        life.pop();
    }

    // Dolphins, two or one to a pod, over the reef, the kelp and the
    // ruins: under the surface, over the ride, leaping now and then.
    struct Pod
    {
        Lap lap;
        int count;
    };
    const Pod pods[] = {{{236.0f, -8.0f, 70.0f, 30.0f, 70.0f, 0.09f, 0.0f, 2.0f}, 2},
                        {{100.0f, -8.0f, 200.0f, 100.0f, 20.0f, 0.08f, 2.6f, 2.0f}, 2},
                        {{-150.0f, -8.0f, 170.0f, 40.0f, 25.0f, 0.1f, 1.2f, 1.9f}, 1}};
    for (const Pod &pod : pods)
        for (int one = 0; one < pod.count; ++one)
            addDolphin(life, pod.lap, one, time, pictures);

    if (show >= 0)
    {
        partingShoal(life, show, 65.45f, pictures);
        partingShoal(life, show, 69.3f, pictures);
        Life effects(out);
        if (pictures && pictures->size() > static_cast<size_t>(kTourAtlas) &&
            (*pictures)[kGlassPicture].width == 256 && (*pictures)[kGlassPicture].height == 128 &&
            (*pictures)[kTourAtlas].width == tourWidth && (*pictures)[kTourAtlas].height == 128)
        {
            effects.atlas = kTourAtlas;
            // Keep pack-provided fish skins and their UVs intact.
            for (auto &box : out)
                if (box.picture < 0 && box.glow == 0)
                    mapSurface(box, kTourAtlas, Surface::Skin);
        }
        mineChase(effects, show, wears(pictures, kTntPicture) ? kTntPicture : -1,
                  wears(pictures, kCartPicture) ? kCartPicture : -1);
        tourArch(effects, show);
        effects.surface = Surface::Skin;
        tourWhale(effects, show);
        tourDragonReturns(effects, show);
        effects.surface = Surface::Stone;
        tourSparks(effects, show);
        tourLight(effects, show);
        // Load the whole cave on approach and keep it through the ascent.
        const float u = TourShow::position(show);
        if (u >= 13.5f && u <= 21.5f)
        {
            tourTunnel(effects, show, reef.cave);
            tourHall(effects, show);
            gallery(effects, show, pictures, reef.cave);
        }
    }
    // One run of boxes for each picture, plain ones first (OpenGL binds each
    // picture once, Vulkan draws each run with its own set); among the plain
    // ones the glow squid, which glow, last.
    std::stable_sort(out.begin(), out.end(), [](const Box &a, const Box &b) {
        return a.picture != b.picture ? a.picture < b.picture : a.glow < b.glow;
    });
}

std::vector<SeaCreatures::Picture> OceanWorld::lifePictures(const TexturePack::Pack *pack)
{
    using SeaCreatures::Picture;
    std::vector<Picture> list(static_cast<size_t>(kLifePictures));
    if (!pack)
        return list;
    auto read = [pack](const std::string &name, bool (*fits)(int, int), Picture &out) {
        if (!pack->entityPicture(name, fits, out.width, out.height, out.rgba))
            out = Picture();
        return out.width > 0;
    };
    read(SeaCreatures::packName(SeaCreatures::COD), SeaCreatures::fitsFish, list[COD_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::SALMON), SeaCreatures::fitsFish,
         list[SALMON_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::PUFFERFISH), SeaCreatures::fitsFish,
         list[PUFFERFISH_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::TURTLE), SeaCreatures::fitsTurtle,
         list[TURTLE_PICTURE]);
    read(SeaCreatures::packName(SeaCreatures::SQUID), SeaCreatures::fitsSquid,
         list[static_cast<size_t>(SQUID_PICTURE)]);
    read(SeaCreatures::packName(SeaCreatures::GLOW_SQUID), SeaCreatures::fitsSquid,
         list[static_cast<size_t>(GLOW_SQUID_PICTURE)]);
    read(SeaCreatures::packName(SeaCreatures::DOLPHIN), SeaCreatures::fitsDolphin,
         list[static_cast<size_t>(DOLPHIN_PICTURE)]);
    Picture bases[2];
    for (int shape = 0; shape < 2; ++shape)
        read(SeaCreatures::packName(SeaCreatures::TROPICAL_A + shape), SeaCreatures::fitsFish,
             bases[shape]);
    for (int variety = 0; variety < kTropicalCount; ++variety)
    {
        const int kind = tropicalKind(variety);
        const Picture &base = bases[kind - SeaCreatures::TROPICAL_A];
        if (base.width == 0)
            continue; // a plain fish
        Picture pattern;
        const bool striped = read(SeaCreatures::patternName(kind, kTropical[variety].pattern),
                                  SeaCreatures::fitsFish, pattern);
        list[static_cast<size_t>(TROPICAL_PICTURES + variety)] =
            SeaCreatures::tropical(base, striped ? &pattern : nullptr, kTropical[variety].body,
                                   kTropical[variety].stripes);
    }
    return list;
}

const std::vector<SeaCreatures::Picture> &OceanWorld::lifePictures()
{
    if (m_lifeStale)
    {
        m_lifePictures = lifePictures(m_pack.get());
        m_lifePictures.push_back(tntPicture(m_pack.get()));
        auto cart = TrainModel::cartPicture(m_pack.get());
        m_lifePictures.push_back({cart.width, cart.height, std::move(cart.rgba)});
        m_lifePictures.push_back(galleryGlass());
        m_lifePictures.push_back(tourAtlas());
        m_lifeStale = false;
    }
    return m_lifePictures;
}

bool OceanWorld::castsShadow(const Box &box)
{
    bool flat = false;
    for (int k = 0; k < 3; ++k)
    {
        // (such a fin is drawn a tenth of the game's pixels thick)
        const float *axis = box.model + k * 4;
        const float size = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        flat = flat || size * std::fabs(box.hi[k] - box.lo[k]) < 0.02f;
    }
    return box.glow < 0.5f && box.picture != kGlassPicture && !(flat && box.picture >= 0);
}

void OceanWorld::boxCorner(const Box &box, int c, float position[3], float uv[2])
{
    const SeaCreatures::Corner &k = SeaCreatures::kCube[c];
    float p[3];
    for (int a = 0; a < 3; ++a)
        p[a] = k.corner[a] > 0.5f ? box.hi[a] : box.lo[a];
    const float *m = box.model;
    for (int a = 0; a < 3; ++a)
        position[a] = m[a] * p[0] + m[4 + a] * p[1] + m[8 + a] * p[2] + m[12 + a];
    uv[0] = box.netU[0] + k.du[0] * box.netU[1] + k.du[1] * box.netU[2] + k.du[2] * box.netU[3];
    uv[1] = box.netV[0] + k.dv[0] * box.netV[1] + k.dv[1] * box.netV[2] + k.dv[2] * box.netV[3];
}
