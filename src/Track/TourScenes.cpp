/************************************************************************
     File:        TourScenes.cpp

     Comment:     The show's scenes along the track: the mine cart chase, the arch,
                  the whale, the ore seam, the tunnel and the flooded hall. See
                  TourScenes.h.

*************************************************************************/

#include <algorithm>
#include <cmath>
#include <math.h>

#include "TourScenes.h"
#include "CaveLayout.h"
#include "GrandTour.h"
#include "MatrixMath.h"
#include "SeaBuild.h"
#include "SeaLife.h"
#include "TourShow.h"
#include "TrainModel.h"
#include "WorldShape.h"

namespace TourShow
{

using GrandTour::ridePoint;
using Sea::CaveLayout;
using Sea::firstGeode;
using Sea::geodeStep;
using Sea::hallX;
using Sea::hallZ;
using Sea::Life;
using Sea::seamU;
using Sea::Surface;

namespace
{
// A timber siding on the cliff side. Cart and rails use the same path,
// parameterised by the time the front car passes each landmark.
ScenePoint siding(float s)
{
    float p[3], q[3];
    TourShow::railPoint(s, p);
    TourShow::railPoint(s + 0.01f, q);
    const float dx = q[0] - p[0], dz = q[2] - p[2];
    const float offset = 6.4f + 7 * TourShow::fade(s, 35.75f, 37.15f);
    const float k = offset / std::hypot(dx, dz);
    return {p[0] + dz * k, p[1], p[2] - dx * k};
}
} // namespace

void pathFrame(Life &life, const ScenePoint &p, const ScenePoint &q, bool pitch)
{
    life.push();
    life.translate(p[0], p[1], p[2]);
    const float x = q[0] - p[0], z = q[2] - p[2];
    life.rotate(57.29578f * atan2f(x, z), 0, 1, 0);
    if (pitch)
        life.rotate(-57.29578f * atan2f(q[1] - p[1], std::hypot(x, z)), 1, 0, 0);
}

namespace
{
// Keep the 12 pixel opening one land block wide. Reuse the engine cart's
// panels and skin, but batch the moving prop with the other tour boxes.
constexpr float cartPixel = WorldShape::kLandBlock / 12.f;
} // namespace

void mineChase(Life &life, float t, int tnt, int cart)
{
    if (t < 29 || t > 39)
        return;
    constexpr float end = 37.15f, hit = 36.12f;
    const float age = t - hit;
    auto p = siding(33.45f);
    // A loading platform and a stop at the start of the siding.
    pathFrame(life, p, siding(33.5f), false);
    life.colour(107, 67, 39);
    life.box(-2.5f, -0.8f, -1, 4.4f, -0.35f, 4);
    life.box(-2.2f, 0, -0.8f, 2.2f, 1.4f, -0.15f);
    for (float x : {-2.1f, 3.9f})
    {
        life.box(x - 0.22f, -1, 0, x + 0.22f, 6.4f, 0.6f);
        life.box(x - 0.22f, -1, 3, x + 0.22f, 6.4f, 3.6f);
    }
    life.colour(80, 54, 41);
    life.box(-2.6f, 6.2f, -1, 4.5f, 6.9f, 4.3f);
    life.pop();
    for (int i = 1; i <= 74; ++i)
    {
        const auto q = siding(33.45f + 0.05f * static_cast<float>(i));
        const float length = std::hypot(q[0] - p[0], q[1] - p[1], q[2] - p[2]);
        pathFrame(life, p, q, true);
        life.colour(137, 88, 46);
        life.box(-2.2f, -0.55f, -0.08f, 2.2f, -0.18f, length + 0.08f);
        life.colour(188, 134, 72);
        life.box(-2.35f, -0.18f, -0.4f, 2.35f, 0.06f, 0.4f);
        life.colour(146, 144, 135);
        for (float x : {-1.3f, 1.3f})
            life.box(x - 0.14f, 0, -0.08f, x + 0.14f, 0.24f, length + 0.08f);
        life.pop();
        if (i % 6 == 1)
        {
            pathFrame(life, p, q, false);
            life.colour(92, 56, 32);
            for (float x : {-1.6f, 1.6f})
                life.box(x - 0.38f, -92, -0.38f, x + 0.38f, -0.3f, 0.38f);
            life.pop();
        }
        p = q;
    }
    pathFrame(life, p, siding(end + 0.02f), false);
    // Local flash on the tunnel frame. No extra light pass or full-screen flash.
    const float flashAge = static_cast<float>(TourShow::elapsedAt(t) - TourShow::elapsedAt(hit));
    const float heat = flashAge < 0 ? 0.f : 1 - TourShow::fade(flashAge, 0.04f, 0.42f);
    life.glow = 0.86f * heat;
    life.colour(33 + static_cast<int>(218 * heat), 27 + static_cast<int>(129 * heat), 29);
    life.box(-3, -1, 1, 3, 6, 2);
    for (int sign : {-1, 1})
    {
        const float x = 3.4f * static_cast<float>(sign);
        life.colour(123 + static_cast<int>(121 * heat), 75 + static_cast<int>(83 * heat), 41);
        life.box(x - 0.6f, -2, -1, x + 0.6f, 6, 2);
        life.colour(91 + static_cast<int>(125 * heat), 87 + static_cast<int>(58 * heat), 85);
        life.box(x - 1, -12, 2, x + 1, 8, 5);
    }
    // Break the lintel at the centre. Each half pivots about its outer post.
    life.colour(163 + static_cast<int>(90 * heat), 104 + static_cast<int>(72 * heat), 54);
    for (int sign : {-1, 1})
    {
        const float side = static_cast<float>(sign);
        const float fall = TourShow::fade(flashAge, sign < 0 ? 0.08f : 0.15f, 0.73f);
        life.push();
        life.translate(3.4f * side, 6.2f, 0.4f);
        life.rotate(69 * side * fall, 0, 0, 1);
        life.translate(-1.2f * side, 0, 0);
        life.box(-2.2f, -0.6f, -1.6f, 2.2f, 0.6f, 1.6f);
        life.pop();
    }
    life.glow = 0;
    // Hot splinters shoot out ahead of the slower smoke, then arc down.
    if (flashAge > 0 && flashAge < 0.85f)
    {
        for (int i = 0; i < 26; ++i)
        {
            const float a = static_cast<float>(i) * 2.4f;
            const float dt = flashAge - 0.012f * static_cast<float>(i % 6);
            if (dt <= 0 || dt >= 0.77f)
                continue;
            const float speed = 16 + static_cast<float>(i % 7) * 2;
            const float r = 0.16f * (1 - TourShow::fade(dt, 0.24f, 0.77f));
            for (int j = 0; j < 3; ++j)
            {
                const float u = dt - 0.019f * static_cast<float>(j);
                if (u <= 0)
                    continue;
                const float x = speed * cosf(a) * u;
                const float y = 3 + u * (9 + speed * sinf(a) - 19 * u);
                const float z = -1 - u * (10 + static_cast<float>(i % 9));
                const float half = r * (1 - 0.25f * static_cast<float>(j));
                life.colour(255, 221 - 45 * j, 105 - 30 * j);
                life.glow = (2.4f - 0.6f * static_cast<float>(j)) * r / 0.16f;
                life.box(x - half, y - half, z - half, x + half, y + half, z + half);
            }
        }
        life.glow = 0;
    }
    if (age >= 0 && age < 1.6f)
    {
        // A short hot centre, then pale expanding smoke and tumbling rock.
        for (int i = 0; i < 66; ++i)
        {
            const float a = static_cast<float>(i) * 2.4f;
            const bool rock = i >= 42;
            const float dt = age - 0.025f * static_cast<float>(i % 7);
            if (dt < 0)
                continue;
            const float lasts = rock ? 1.2f : 0.65f + 0.08f * static_cast<float>(i % 9);
            if (dt >= lasts)
                continue;
            const float u = dt / lasts;
            const float reach = (1 - (1 - u) * (1 - u)) * (4 + static_cast<float>(i % 6));
            life.push();
            life.translate(reach * cosf(a),
                           3 + reach * sinf(a) + (rock ? dt * (10 - 20 * dt) : 5 * dt),
                           -2 - reach * (0.45f + 0.15f * static_cast<float>(i % 5)));
            if (rock)
                life.rotate(a * 78 + dt * 350, 1, 1, 0);
            const float r = (rock ? 0.54f : 1.28f) * TourShow::fade(u, 0, 0.16f) *
                            (1 - TourShow::fade(u, 0.38f, 1));
            const int grey = 172 + i % 5 * 19;
            bool puff = false;
            if (rock)
                life.colour(92, 78, 68);
            else if (dt < 0.18f || (i % 3 == 0 && dt < 0.46f))
            {
                life.glow = 2.3f * (1 - TourShow::fade(dt, 0.13f, 0.46f));
                life.colour(255, 105 + i % 6 * 23, 49);
            }
            else
            {
                // Thin stepped puffs break up the silhouette of the blast.
                life.colour(grey, grey, grey);
                puff = true;
                life.glow = 0.18f;
                life.box(-r, -0.53f * r, -0.12f * r, r, 0.53f * r, 0.12f * r);
                life.box(-0.57f * r, -r, -0.1f * r, 0.57f * r, r, 0.1f * r);
            }
            if (!puff)
            {
                // Late embers cool and contract instead of hanging as oversized solid cubes.
                const float size = rock ? r : r * (1 - 0.86f * TourShow::fade(dt, 0.16f, 0.39f));
                life.box(-size, -size, -size, size, size, size);
            }
            life.glow = 0;
            life.pop();
        }
    }
    life.pop();
    if (age >= 0)
        return;
    // Park under the loading roof until the train reaches the siding.
    const float launch = std::clamp(t - 33.5f, 0.f, 0.4f);
    const float s = 33.55f + 1.25f * launch * launch + fmaxf(0, t - 33.9f) +
                    0.36f * TourShow::fade(t, 33.9f, 34.65f) +
                    (end - hit - 0.21f) * TourShow::fade(t, 35.1f, hit);
    pathFrame(life, siding(s), siding(s + 0.01f), true);
    life.push();
    life.translate(0, 0.24f, 0);
    life.scale(cartPixel, cartPixel, cartPixel);
    if (cart >= 0)
        life.colour(255, 255, 255);
    else
        life.colour(150, 154, 160);
    const auto skin = [&](float v, float height) {
        if (cart < 0)
            return;
        auto &b = life.out.back();
        b.picture = cart;
        b.netU[0] = 0;
        b.netV[0] = v / 32;
        b.netU[1] = 16.f / 64;
        b.netU[2] = height / 64;
        b.netU[3] = 2.f / 64;
        b.netV[1] = 16.f / 32;
        b.netV[2] = height / 32;
        b.netV[3] = 2.f / 32;
    };
    // Turn the floor's 16x16 inner and outer faces upwards and downwards.
    life.push();
    life.translate(0, 1, 0);
    life.rotate(-90, 1, 0, 0);
    life.box(-8, -10, -1, 8, 10, 1);
    skin(10, 16);
    life.pop();
    for (const auto &panel : TrainModel::cartPanels)
    {
        life.push();
        life.rotate(90.f * panel.turns, 0, 1, 0);
        life.translate(0, 6, panel.z + 1);
        life.rotate(180, 0, 0, 1);
        life.box(-8, -4, -1, 8, 4, 1);
        skin(0, 8);
        life.pop();
    }
    life.pop();
    const float fuse = TourShow::fade(t, 34.55f, hit);
    const float flash = fuse * (0.5f + 0.5f * cosf(24 * age + 3 * age * age));
    life.glow = flash * 1.5f;
    constexpr float half = WorldShape::kLandBlock * 0.5f;
    // Recess the charge three pixels below the lip, keeping its band visible.
    constexpr float deck = 0.24f + 7 * cartPixel;
    if (tnt >= 0)
        life.colour(255, 255, 255);
    else
        life.colour(218, 36, 21);
    life.box(-half, deck, -half, half, deck + WorldShape::kLandBlock, half);
    if (tnt >= 0)
    {
        auto &cube = life.out.back();
        cube.picture = tnt;
        cube.netU[0] = cube.netV[0] = 0;
        for (int axis = 1; axis <= 3; ++axis)
        {
            cube.netU[axis] = 0.25f;
            cube.netV[axis] = 0.5f;
        }
    }
    life.glow = 0;
    life.pop();
}

namespace
{
// An expanding flock clears the flight path before the dragon dives.
// Use seconds from impact so changes to rail speed cannot stall a wingbeat.
void startledFlock(Life &life, float seconds)
{
    if (seconds < -2.65f || seconds > 1.1f)
        return;
    for (int i = 0; i < 12; ++i)
    {
        const float k = static_cast<float>(i);
        const float age = seconds + 2.65f - 0.056f * k;
        if (age < 0 || age > 3.1f)
            continue;
        const float phase = 4.7f * k;
        const float size = (0.85f + 0.14f * sinf(phase)) * TourShow::fade(age, 0, 0.18f) *
                           (1 - TourShow::fade(age, 2.4f, 3.1f));
        // Fan out in a bank, then level off. The beak follows the tangent
        // even when the director seeks straight into the middle of the shot.
        const float vx = 11 + 5 * cosf(k * 2.3f);
        const float climb = 18 + 4 * sinf(k * 2);
        const float drift = 6 + 6 * cosf(k);
        const float bend = 1.8f * sinf(phase);
        const float vz = drift + 2 * bend * age;
        life.push();
        life.translate(-36 + 6 * sinf(phase) + vx * age,
                       15 + 3 * cosf(phase) + (climb - 2 * age) * age,
                       16 + 5 * sinf(k * 1.8f) + (drift + bend * age) * age);
        life.rotate(57.29578f * atan2f(vx, vz), 0, 1, 0);
        life.rotate(-57.29578f * atan2f(climb - 4 * age, sqrtf(vx * vx + vz * vz)), 1, 0, 0);
        life.rotate(12 * bend * (1 - TourShow::fade(age, 1, 2.4f)), 0, 0, 1);
        life.scale(size, size, size);
        life.colour(41, 55, 73);
        life.box(-0.28f, -0.24f, -0.94f, 0.28f, 0.24f, 0.74f);
        life.colour(220, 201, 145);
        life.box(-0.17f, -0.07f, 0.73f, 0.17f, 0.11f, 1.06f);
        const float beat = phase + (20 + 1.5f * cosf(k)) * age;
        for (int sign : {-1, 1})
        {
            life.push();
            const float side = static_cast<float>(sign);
            life.rotate(side * (8 + 44 * sinf(beat)), 0, 0, 1);
            life.colour(58, 78, 97);
            life.box(side < 0 ? -1.22f : 0, -0.10f, -0.35f, side < 0 ? 0 : 1.22f, 0.10f, 0.4f);
            life.translate(1.2f * side, 0, 0);
            life.rotate(side * (-14 + 21 * sinf(beat - 1)), 0, 0, 1);
            life.colour(33, 44, 62);
            life.box(side < 0 ? -0.91f : 0, -0.07f, -0.58f, side < 0 ? 0 : 0.91f, 0.07f, 0.13f);
            life.pop();
        }
        life.pop();
    }
}

constexpr float impactCue = 41.1f;

float archFrame(Life &life, float t)
{
    float a[3], b[3];
    float u = TourShow::position(42.3f);
    ridePoint(u, 3, a);
    ridePoint(u + 0.01f, 3, b);
    life.push();
    life.translate(a[0], a[1], a[2]);
    life.rotate(57.29578f * atan2f(b[0] - a[0], b[2] - a[2]), 0, 1, 0);
    return static_cast<float>(TourShow::elapsedAt(t) - TourShow::elapsedAt(impactCue));
}

void archDragon(Life &life, float seconds)
{
    life.surface = Surface::Scales;
    life.rotate(-34, 0, 1, 0);
    flyDragon(life, 1.62f * seconds);
}

bool archVisible(float t)
{
    return t >= 35 && t <= 45;
}
} // namespace

std::vector<ScenePoint> dragonShadow(float t)
{
    std::vector<ScenePoint> triangles;
    if (!archVisible(t))
        return triangles;
    std::vector<OceanWorld::Box> boxes;
    Life life(boxes);
    const float seconds = archFrame(life, t);
    archDragon(life, seconds);
    life.pop();
    triangles.reserve(boxes.size() * 36 + 960);
    for (const auto &box : boxes)
    {
        const auto point = [&](float x, float y, float z) {
            const float local[] = {x, y, z};
            ScenePoint world;
            transformPoint(box.model, local, world.data());
            return world;
        };
        // The only zero-height panels in the untextured pose are the two
        // wing tips. Use the painted alpha edge, including the three spurs.
        if (box.lo[1] == box.hi[1])
        {
            static const auto edge = [] {
                const auto atlas = tourAtlas();
                std::array<float, 80> result{};
                for (int x = 0; x < 80; ++x)
                    for (int z = 0; z < 64; ++z)
                        if (atlas.rgba[4 * (z * Sea::tourWidth + 64 + x) + 3])
                            result[x] = fminf(1, (z + 0.5f) / 63);
                return result;
            }();
            for (int i = 0; i < 80; ++i)
            {
                const float step = (box.hi[0] - box.lo[0]) / 80;
                const float x = box.lo[0] + i * step;
                const float z = box.hi[2] * edge[i];
                const auto a = point(x, 0, 0), b = point(x + step, 0, 0);
                const auto c = point(x + step, 0, z), d = point(x, 0, z);
                triangles.insert(triangles.end(), {a, b, c, a, c, d});
            }
            continue;
        }
        for (int face = 0; face < 24; face += 4)
            for (int index : {0, 1, 2, 0, 2, 3})
            {
                const float *corner = SeaCreatures::kCube[face + index].corner;
                triangles.push_back(point(corner[0] ? box.hi[0] : box.lo[0],
                                          corner[1] ? box.hi[1] : box.lo[1],
                                          corner[2] ? box.hi[2] : box.lo[2]));
            }
    }
    return triangles;
}

void tourArch(Life &life, float t)
{
    if (!archVisible(t))
        return;
    const float seconds = archFrame(life, t);
    const float age = seconds;
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        for (int j = 0; j < 5; ++j)
        {
            float k = static_cast<float>(j);

            float top = 11 - k * k * 0.65f;
            for (int h = 0; h < 9; ++h)
            {
                float y = top - 3 * static_cast<float>(h);
                float r = sinf(k * 44 + y * 5) * 0.55f;
                life.colour(60 + 5 * j + 2 * h, 52 + 5 * j + 2 * h, 57 + 4 * j + 2 * h);
                life.box(7 + 2 * k, h == 8 ? -80 : y - 3, -3 + r, 9 + 2 * k, y, 2 + k * 0.65f);
                if (h == 0)
                {
                    life.colour(81, 126 + 9 * j, 39);
                    life.box(6.9f + 2 * k, y, -3.1f + r, 9.1f + 2 * k, y + 0.5f, 2.1f + k * 0.65f);
                }
            }
        }
        for (int i = 0; i < 16; ++i)
        {
            float x = static_cast<float>(i % 4);
            float y = static_cast<float>(i / 4);
            // The oblique hit reaches the forest jamb first. Irregular joints
            // release in a wave instead of launching two mirrored grids.
            const float seam = sinf(13.7f * static_cast<float>(i + 19 * side));
            const float delay =
                0.026f * x + 0.018f * fabsf(y - 1) + (side > 0 ? 0.04f : 0.f) + 0.012f * (1 + seam);
            const float dt = fmaxf(0, age - delay);
            if (dt > 2.3f)
                continue;
            const float push = 14 + 1.8f * y + 3 * seam;
            const float lift = 4 + 3 * y + 2 * cosf(5 * x + seam);
            const float spin = (i % 3 == 0 ? -1.f : 1.f) * (92 + 58 * seam + 22 * y);
            life.push();
            life.translate(0.875f + 1.75f * x + dt * push, 8 + y * 1.75f + dt * (lift - 16 * dt),
                           -dt * (8 + 2 * x - 3 * seam));
            life.rotate(dt * spin, 1, seam, 0.6f * cosf(x + y));
            life.colour(69 + i % 5 * 9, 56 + i % 5 * 8, 67 + i % 5 * 7);
            life.box(-0.875f, -0.875f, -2, 0.875f, 0.875f, 2);
            life.pop();
        }
        life.pop();
    }
    if (age > 0 && age < 0.85f)
    {
        // Granite chips eject from the fractured edges, away from the muzzle.
        for (int j = 0; j < 48; ++j)
        {
            float k = static_cast<float>(j);
            float x = (j % 2 != 0 ? 1.f : -1.f) * (1.5f + age * (14 + 8 * sinf(k * 8)));
            float y = 11 + age * (14 * cosf(k * 8) - 16 * age);
            float z = -2 - age * (3 + static_cast<float>(j % 7));
            float r = (0.85f - age) * 0.28f;
            int grey = 111 + j % 7 * 9;
            life.colour(grey, grey - 6, grey - 3);
            life.box(x - r, y - r, z - r, x + r, y + r, z + r);
        }
    }
    life.surface = Surface::Skin;
    // A second, lighter wake peels the grass off the two broken lips.
    // The train passes through the clear centre as the blades settle.
    if (seconds > 0 && seconds < 1.8f)
    {
        for (int i = 0; i < 24; ++i)
        {
            const float k = static_cast<float>(i);
            const float side = i % 2 == 0 ? -1.f : 1.f;
            const float dt = seconds - 0.08f - 0.016f * k;
            if (dt <= 0 || dt >= 1.3f)
                continue;
            const float drift = 1 - expf(-2.7f * dt);
            const float flutter = 8 * dt + 4 * k;
            const float r = 0.36f * fade(dt, 0, 0.06f) * (1 - fade(dt, 1, 1.3f));
            life.push();
            life.translate(side * (7 + 0.8f * cosf(k) + drift * (3 + 2 * sinf(k))),
                           11.5f + drift * (4 + 3 * cosf(k)) - 6 * dt * dt,
                           2 * sinf(k * 5) - 12 * drift + sinf(flutter));
            life.rotate(90 * k + 270 * drift, 0, 1, 0);
            life.rotate(74 * sinf(flutter), 1, 0, 0);
            life.colour(87 + i % 4 * 20, 141 + i % 5 * 15, 44);
            life.box(-r, -0.06f * r, -0.55f * r, r, 0.06f * r, 0.55f * r);
            life.pop();
        }
    }
    startledFlock(life, seconds);
    // The first downstroke kicks leaves off the forest edge, in arch coordinates.
    if (seconds > -1 && seconds < 1.55f)
    {
        for (int i = 0; i < 48; ++i)
        {
            float k = static_cast<float>(i);
            // Stagger the wake from the canopy towards the gap in the trees.
            const float wave = static_cast<float>(i % 12) / 11;
            const float dt = seconds + 1 - 0.65f * wave;
            const float lifetime = 1.65f + 0.25f * cosf(k);
            if (dt <= 0 || dt >= lifetime)
                continue;
            // A short gust loses momentum, leaving the leaves to flutter
            // back into the canopy after the wing has passed.
            const float gust = 1 - expf(-3 * dt);
            const float flutter = k * 4 + dt * (7 + 2 * sinf(k));
            const float r = 0.62f * TourShow::fade(dt, 0, 0.09f) *
                            (1 - TourShow::fade(dt, lifetime - 0.3f, lifetime));
            life.push();
            life.translate(
                -43 + 24 * wave + 7 * sinf(k * 4) + gust * (6 + 8 * cosf(k)) + sinf(flutter),
                18 + 3 * cosf(k * 7) + gust * (11 + 4 * sinf(k)) - 10 * dt + 0.45f * cosf(flutter),
                20 + 6 * cosf(k * 3) - 13 * gust + 1.3f * cosf(flutter));
            life.rotate(71 * k + 210 * gust + 90 * dt, 0, 1, 0);
            life.rotate(68 * sinf(flutter), 1, 0, 0);
            life.colour(94 + i % 5 * 24, 154 + i % 4 * 22, 39);
            life.box(-r, -0.08f * r, -0.6f * r, r, 0.08f * r, 0.6f * r);
            life.pop();
        }
    }
    archDragon(life, seconds);
    life.pop();
}

void tourWhale(Life &life, float t)
{
    if (t < 74 || t > 86)
        return;
    life.push();
    life.translate(-152, -17 + 1.1f * sinf(t * 1.5f), 476 + (t - 81.2f) * 15);
    life.rotate(5 * cosf(t * 1.5f), 1, 0, 0);
    life.colour(29, 63, 92);
    life.box(-6, -3, -9, 6, 4, 11);
    life.box(-5, -2, 11, 5, 3, 16);
    life.box(-4, 4, -6, 4, 5, 9);
    life.box(-1, 4, -8, 1, 7, -5);
    life.colour(165, 213, 215);
    life.box(-5, -4, -7, 5, -3, 11);
    life.box(-4, -3, 11, 4, -2, 16);
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.colour(9, 22, 41);
        life.box(5.9f, -1, 7, 6.2f, 0.3f, 8.5f);
        life.colour(225, 255, 255);
        life.box(6.2f, -0.3f, 7.8f, 6.3f, 0.2f, 8.3f);
        life.translate(5, -1, 3);
        life.rotate(-16 + 12 * sinf(t * 2), 0, 0, 1);
        life.rotate(31, 0, 1, 0);
        life.colour(44, 94, 128);
        life.box(0, -0.7f, -2, 10, 0.7f, 2);
        life.box(10, -0.4f, -1.7f, 14, 0.4f, 0.8f);
        life.pop();
    }
    life.translate(0, 0, -8);
    for (int j = 0; j < 4; ++j)
    {
        float f = static_cast<float>(j);
        life.rotate(9 * sinf(t * 2.5f - f * 0.6f), 1, 0, 0);
        life.colour(36, 77, 111);
        float r = 4.5f - f;
        life.box(-r, -r * 0.6f, -5, r, r * 0.6f, 0.5f);
        life.translate(0, 0, -4.5f);
    }
    life.box(-9, -0.6f, -3, 9, 0.6f, 1);
    life.box(-11, -0.4f, -5, -5, 0.4f, -2);
    life.box(5, -0.4f, -5, 11, 0.4f, -2);
    life.pop();
}

namespace
{
// The front car mines one seam. Each chunk carries its own crystal fleck.
void tourOre(Life &life, float t, float floorY)
{
    float a[3], b[3];
    constexpr float seam = seamU;
    ridePoint(seam, 3, a);
    ridePoint(seam + 0.01f, 3, b);
    life.push();
    life.translate(a[0], a[1] + 3, a[2]);
    life.rotate(57.29578f * atan2f(b[0] - a[0], b[2] - a[2]), 0, 1, 0);
    for (int i = 0; i < 36; ++i)
    {
        float x = static_cast<float>(i % 6) - 2.5f;
        float y = static_cast<float>(i / 6) - 2.5f;
        const float hit = 95.72f + 0.022f * (fabsf(x) + fabsf(y));
        const float age =
            static_cast<float>(fmax(0.0, TourShow::elapsedAt(t) - TourShow::elapsedAt(hit)));
        // Drag limits the outward throw. The initial kick decays into a
        // slow terminal sink, evaluated from impact time even after seeking.
        const float drift = 1 - expf(-2.8f * age);
        const float kick = (1.25f + 0.38f * y) * (1 - expf(-3 * age));
        const float bottom = floorY + 0.55f - a[1] - 3;
        const float height = y * 0.86f + kick - 2.1f * age;
        if (height <= bottom)
            continue;
        life.push();
        life.translate(x * 0.86f + copysignf(drift * 4.25f, x), height,
                       drift * static_cast<float>(i % 5 - 2));
        life.rotate((125 + 21 * static_cast<float>(i % 7)) * (1 - expf(-1.4f * age)) + 36 * age, x,
                    y, 1);
        int shade = 60 + ((17 * i) % 47);
        life.glow = 0.2f;
        life.colour(shade, shade + 8, shade + 19);
        life.box(-0.43f, -0.43f, -0.43f, 0.43f, 0.43f, 0.43f);
        if ((i * i + 3 * i) % 11 < 3)
        {
            life.glow = (1 + TourShow::fade(t, 95.1f, 95.72f)) * expf(-1.2f * age);
            life.colour(22, 235, 201);
            life.box(-0.34f, -0.21f, -0.46f, 0.06f, 0.12f, -0.42f);
            life.box(0.06f, 0.12f, -0.46f, 0.32f, 0.36f, -0.42f);
        }
        life.pop();
    }
    life.glow = 0;
    life.pop();
}

// The bell contracts before the trailing filaments follow through.
void tourJelly(Life &life, float phase, bool violet)
{
    float pulse = sinf(phase);
    life.push();
    life.scale(1 - 0.12f * pulse, 1 + 0.18f * pulse, 1 - 0.12f * pulse);
    life.glow = 0.55f + 0.2f * pulse;
    life.colour(violet ? 164 : 34, violet ? 97 : 193, 240);
    life.box(-1.25f, 0, -1.25f, 1.25f, 1.1f, 1.25f);
    life.colour(violet ? 229 : 118, violet ? 155 : 244, 255);
    life.box(-0.87f, 1.1f, -0.87f, 0.87f, 1.58f, 0.87f);
    life.glow = 0.92f;
    life.box(-1.36f, -0.18f, -1.36f, 1.36f, 0, 1.36f);
    life.pop();
    for (int k = 0; k < 5; ++k)
    {
        float f = static_cast<float>(k);
        life.push();
        life.translate((f - 2) * 0.48f, -0.16f, k % 2 != 0 ? 0.55f : -0.55f);
        life.colour(violet ? 201 : 74, violet ? 119 : 214, 255);
        for (int j = 0; j < 3; ++j)
        {
            life.rotate(14 * sinf(phase + f - 0.8f * static_cast<float>(j)), 0, 0, 1);
            life.glow = j == 2 ? 0.85f : 0.38f;
            float h = k % 2 != 0 ? 1.2f : 0.84f;
            life.box(-0.09f, -h, -0.09f, 0.09f, 0, 0.09f);
            life.translate(0, -h, 0);
        }
        life.pop();
    }
    life.glow = 0;
}

// A manta glides against the train's direction, showing its pale underside.
void tourManta(Life &life, float t)
{
    life.push();
    float beat = (t - 92) * 2.8f;
    life.translate(hallX + 2 * sinf(beat * 0.4f), -18.5f + 0.6f * sinf(beat),
                   hallZ + 48 * tanhf((t - 92.3f) * 0.55f));
    life.scale(1, 0.58f, 1);
    life.colour(17, 35, 61);
    life.box(-3, -0.9f, -4, 3, 1, 4);
    life.colour(122, 177, 189);
    life.box(-2.6f, -1.11f, -3, 2.6f, -0.9f, 3.9f);
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.colour(28, 61, 84);
        life.box(1.65f, -0.6f, 4, 2.65f, 0.45f, 6.4f);
        life.colour(99, 239, 251);
        life.glow = 0.8f;
        life.box(2.66f, -0.22f, 3.98f, 2.96f, 0.12f, 4.1f);
        life.glow = 0;
        life.translate(3, 0, 0);
        for (int j = 0; j < 5; ++j)
        {
            float f = static_cast<float>(j);
            life.rotate(4 * sinf(beat - f * 0.65f), 0, 0, 1);
            life.colour(22, 52 + j * 6, 82 + j * 6);
            life.box(-0.1f, -0.58f, -4, 2.08f, 0.58f, 3.6f - f * 1.42f);
            life.glow = 0.52f;
            life.colour(71, 207, 233);
            life.box(0.6f, -0.64f, 3 - f * 1.42f, 1.18f, -0.19f, 3.65f - f * 1.42f);
            life.glow = 0;
            life.translate(2, 0, 0);
        }
        life.pop();
    }
    life.colour(23, 46, 68);
    life.translate(0, 0, -4);
    for (int j = 0; j < 6; ++j)
    {
        life.rotate(6 * sinf(beat - 0.6f * static_cast<float>(j)), 0, 1, 0);
        float r = 0.65f / (1 + static_cast<float>(j));
        life.box(-r, -r, -2.5f, r, r, 0.1f);
        life.translate(0, 0, -2.5f);
    }
    life.pop();
}
} // namespace

void tourHall(Life &life, float t)
{
    life.surface = Surface::Skin;
    tourManta(life, t);
    for (int i = 0; i < 12; ++i)
    {
        float f = static_cast<float>(i), phase = t * 2.5f + f * 4.7f;
        float side = i % 2 != 0 ? 1.0f : -1.0f;
        life.push();
        // A contracted bell drives the upward stroke. Lean into the current.
        const float drift = 0.58f * t + 2.3f * f;
        life.translate(hallX + side * 19 + 1.8f * sinf(drift),
                       -29 + 1.4f * sinf(drift) - 0.65f * cosf(phase),
                       hallZ + 61 - f * 11 + 4 * cosf(drift));
        life.rotate(-16 * sinf(drift), 1, 0, 0);
        life.rotate(-9 * cosf(drift), 0, 0, 1);
        float size = 0.8f + 0.35f * cosf(f * 2.1f);
        life.scale(size, size, size);
        tourJelly(life, phase, i % 3 == 0);
        life.pop();
    }
}

void tourTunnel(Life &life, float t, const CaveLayout &cave)
{
    tourOre(life, t, cave.seamFloor);
    life.surface = Surface::Crystal;
    float u = TourShow::position(t);
    for (int i = 0; i < static_cast<int>(cave.geodes.size()); ++i)
    {
        const auto &rock = cave.geodes[static_cast<size_t>(i)];
        const float v = firstGeode + geodeStep * static_cast<float>(i);
        const float power = TourShow::fade(u - v, -0.55f, -0.18f);
        life.push();
        life.translate(rock.x, rock.y, rock.z);
        life.rotate(rock.yaw, 0, 1, 0);
        life.scale(rock.side, 1, 1);
        const float foot = fminf(-1.5f, rock.foot - rock.y - 0.55f);
        life.glow = 0;
        life.colour(47, 67, 91);
        life.box(-1.6f, foot, -2, 2.2f, -0.85f, 2);
        life.colour(60, 80, 100);
        life.box(-1.15f, -1.2f, -1.65f, 1.6f, 0.12f, 1.65f);
        for (int j = 0; j < 5; ++j)
        {
            life.push();
            float f = static_cast<float>(j);
            life.translate(-0.76f + 0.22f * f, 0, 0.64f * (f - 2));
            life.rotate(9 + f * 6, 0, 0, 1);
            life.rotate((f - 2) * 17, 1, 0, 0);
            float h = 1.35f + 0.45f * static_cast<float>((i * 7 + j * 3) % 5);
            int red = (i % 3 == 0 ? 133 : 20) + j * 7;
            life.glow = 0.42f * power;
            life.colour(red, 116 + 13 * j, 218);
            life.box(-0.28f, -1.25f, -0.28f, 0.28f, h, 0.28f);
            life.glow = 0.85f * power;
            life.colour(red + 48, 195, 255);
            life.box(-0.21f, h, -0.21f, 0.21f, h + 0.36f, 0.21f);
            life.pop();
        }
        life.pop();
    }
    life.glow = 0;
}

} // namespace TourShow
