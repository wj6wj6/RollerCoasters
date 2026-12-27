/************************************************************************
     File:        TourSparks.cpp

     Comment:     The show's particles: spray, the crater's eruption, the TNT and
                  the fireworks at the end. See TourScenes.h.

*************************************************************************/

#include <cassert>
#include <math.h>
#include <algorithm>
#include <cmath>

#include "TourScenes.h"
#include "GrandTour.h"
#include "PixelArt.h"
#include "SeaLife.h"
#include "TourShow.h"
#include "TourStory.h"

namespace TourShow
{

using GrandTour::ridePoint;
using PixelArt::hash;
using Sea::Life;
using Sea::Surface;

void tourSpray(Life &life, float t)
{
    if (t < 61 || t > 65)
        return;
    for (int i = 0; i < 240; ++i)
    {
        float launch = 61.45f + static_cast<float>(i % 60) * 0.017f;
        float age = t - launch;
        if (age < 0 || age > 0.6f)
            continue;
        float p[3];
        ridePoint(TourShow::position(launch), 3, p);
        float a = static_cast<float>(i) * 2.4f;
        float front[3];
        ridePoint(TourShow::position(launch + 0.05f), 3, front);
        const float yaw = atan2f(front[2] - p[2], front[0] - p[0]);
        const float along = 9 + age * (98 + 10 * cosf(a));
        const float across = ((i % 2) != 0 ? 1.0f : -1.0f) * (2.6f + age * (12 + 7 * sinf(a)));
        float x = p[0] + along * cosf(yaw) - across * sinf(yaw);
        float z = p[2] + along * sinf(yaw) + across * cosf(yaw);
        float y = p[1] + age * (14 + 8 * cosf(2 * a) - 18 * age);
        if (p[1] < -2)
            y = p[1] + age * (6 + 3 * sinf(a));
        float r = (0.035f + 0.012f * static_cast<float>(i % 6)) * (1 - age / 0.6f);
        life.colour(144 + i % 112, 230, 255);
        life.glow = 0.18f;
        life.box(x - r, y - r, z - r, x + r, y + 2 * r, z + r);
    }
    life.glow = 0;
}

namespace
{
// World-space droplets, sampled from launch time so a seek reproduces
// the same plume. Keep the large clots on the lake side of the trestle.
void craterBurst(Life &life, float age, float x, float z, float strength)
{
    if (age <= 0 || age >= 4)
        return;
    constexpr float lake = 72.5f;
    constexpr float gravity = 44;
    life.surface = Surface::Crystal;
    for (int i = 0; i < 340; ++i)
    {
        auto noise = [i](int channel) {
            return static_cast<float>(hash(i, channel, 837u) & 65535u) / 65535;
        };
        // The first low boil breaks into a short jet, then dwindles.
        float launch = 1.46f * noise(0);
        float t = age - launch;
        if (t <= 0)
            continue;
        float pressure =
            TourShow::fade(launch, 0, 0.32f) * (1 - TourShow::fade(launch, 0.45f, 1.46f));
        float a = 6.2831853f * noise(1);
        float spread = 2 + 9 * noise(2);
        float vx = 0.6f * spread * cosf(a) - 4, vz = spread * sinf(a);
        float vy = strength * (6 + pressure * (14 + 24 * noise(3)));
        float flight = 2 * vy / gravity;
        float r = (0.13f + 0.78f * noise(4) * noise(4)) * strength;
        float baseX = x + 5 * noise(5) - 2.5f, baseZ = z + 6 * noise(6) - 3;
        float px = baseX + vx * t, pz = baseZ + vz * t;
        if (t >= flight)
        {
            // A small secondary splash only where a heavy drop hits lava.
            float dt = t - flight;
            float hitX = baseX + vx * flight, hitZ = baseZ + vz * flight;
            if (dt >= 0.32f || r < 0.48f ||
                (hitX - 145) * (hitX - 145) + (hitZ - 145) * (hitZ - 145) > 400)
                continue;
            r *= 0.45f * (1 - dt / 0.32f);
            life.glow = 0.85f;
            life.colour(255, 146, 17);
            float y = lake + 22 * dt * (0.32f - dt);
            life.box(px - r, y - r, pz - r, px + r, y + r, pz + r);
            continue;
        }
        float y = lake + t * (vy - 0.5f * gravity * t);
        float heat = 1 - TourShow::fade(t / flight, 0.28f, 1);
        r *= 1.0f - 0.48f * TourShow::fade(y - lake, 3, 18);
        float stretch = 1 + fabsf(vy - gravity * t) * 0.023f;
        // Short hot cores separate into tumbling, darker crusts at the apex.
        life.push();
        life.translate(px, y, pz);
        life.rotate(360 * noise(7) + 90 * t, 0, 1, 0);
        life.rotate(heat * 12 * sinf(a) + (1 - heat) * t * 92, 1, 0, 0);
        life.glow = 0.22f + 0.65f * heat;
        life.colour(163 + static_cast<int>(92 * heat),
                    26 + static_cast<int>((65 + 97 * noise(8)) * heat), 8);
        life.box(-r, -stretch * r, -r, r, stretch * r, r);
        life.pop();
    }
    life.glow = 0;
    life.surface = Surface::Stone;
}

// The last two pairs frame the train in the final chase shot.
constexpr Shell finale[] = {
    {116.45f, 17, 71, -261, 24, 1, BurstShape::Ball},
    {116.68f, -80, 70, -132, 24, 2, BurstShape::Ball},
    {117.12f, -20, 78, -180, 32, 0, BurstShape::Star},
    {117.71f, 15, 53, -263, 30, 3, BurstShape::Fan},
    {117.79f, -95, 53, -141, 30, 0, BurstShape::Fan},
    {118.49f, 10, 72, -249, 29, 2, BurstShape::Ball},
    {118.62f, -83, 72, -149, 29, 1, BurstShape::Ball},
    {119.16f, -17, 76, -186, 41, 0, BurstShape::Ball},
    {119.32f, -17, 76, -186, 21, 4, BurstShape::Star},
};
constexpr int leadShells = 10;
static_assert(shellCount == leadShells + static_cast<int>(sizeof(finale) / sizeof(finale[0])));

// Let the two flanking shells shed golden willow trails as the star opens.
// All samples follow the same drag and gravity curve as their leading ember.
void willowCurtain(Life &life, const Shell &shell, float age)
{
    if (age < 0.48f || age >= 2.4f)
        return;
    for (int i = 0; i < 17; ++i)
    {
        const float k = static_cast<float>(i);
        const float a = 2.399963f * k;
        const float radius = shell.radius * (0.72f + 0.23f * cosf(3.2f * k));
        const float height = 0.28f + 0.48f * sinf(k * 4.3f);
        const float lifetime = 1.83f + 0.22f * sinf(a);
        const float light = TourShow::fade(age, 0.48f, 0.82f) *
                            (1 - TourShow::fade(age, lifetime - 0.5f, lifetime));
        if (light <= 0)
            continue;
        for (int j = 0; j < 10; ++j)
        {
            const float trail = static_cast<float>(j);
            const float u = age - 0.045f * trail;
            if (u < 0.33f)
                continue;
            const float drift = (u - 0.48f) * (5.5f + 2.5f * sinf(k));
            const float reach = radius * (1 - expf(-2.15f * u)) + drift;
            const float x = shell.x + reach * cosf(a);
            const float z = shell.z + reach * sinf(a);
            const float y = shell.y + radius * height * (1 - expf(-2.15f * u)) - 13 * u * u;
            const float r = (0.92f - 0.065f * trail) * sqrtf(light);
            life.colour(255, 214 - 9 * j, 105 - 8 * j);
            life.glow = light * (1.78f - 0.12f * trail) * (0.92f + 0.08f * sinf(19 * u + k));
            life.box(x - r, y - r * 1.35f, z - r, x + r, y + r * 1.35f, z + r);
        }
    }
    life.glow = 0;
}

// Short pairs of embers lift from the rail bed and fan out into the
// vegetation. Sample launch positions by cue, so seeks replay the same wave.
void openingSparks(Life &life, float t)
{
    if (t < 0 || t >= 6)
        return;
    const float savedGlow = life.glow;
    for (int i = 0; i < 72; ++i)
    {
        const float launch = static_cast<float>(i) * 0.065f;
        const float age = t - launch;
        // Every fourth pair descends from the guide to the two rail heads
        // before bursting outwards. Sample its release once in cue space.
        constexpr float fall = 0.30f;
        if (age > 1.25f || age < -fall || (age < 0 && (i % 4 != 0 || launch < 1)))
            continue;
        const float flight = fade(age, -fall, 0);
        const ScenePoint source = age < 0 ? storyLight(launch - fall) : ScenePoint{};
        const float drift = (std::max)(0.f, age);
        if (flight <= 0)
            continue;
        float p[3], q[3];
        railPoint(launch, p);
        railPoint(launch + 0.06f, q);
        const float yaw = atan2f(q[2] - p[2], q[0] - p[0]);
        const float k = static_cast<float>(i);
        const float lead = 11.f + drift * 2;
        const float rise =
            (q[1] - p[1]) * lead / fmaxf(0.01f, std::hypot(q[2] - p[2], q[0] - p[0]));
        for (int side : {-1, 1})
        {
            const float phase = 4.7f * k + static_cast<float>(side);
            const float across = static_cast<float>(side) * (1.15f + drift * (5 + 3 * sinf(phase)));
            const float x = p[0] + lead * cosf(yaw) - across * sinf(yaw);
            const float z = p[2] + lead * sinf(yaw) + across * cosf(yaw);
            const float y = p[1] + 0.65f + rise + drift * (7 + 2 * cosf(phase) - 3 * drift);
            const float r = (0.033f + 0.016f * cosf(phase)) * (1 - fade(age, 0.42f, 1.25f));
            life.colour(255, 170 + i % 7 * 11, 60 + i % 5 * 15);
            life.glow = 1.4f;
            const float px = source[0] * (1 - flight) + x * flight;
            const float py = source[1] * (1 - flight) + y * flight;
            const float pz = source[2] * (1 - flight) + z * flight;
            life.box(px - r, py - r, pz - r, px + r, py + r, pz + r);
        }
    }
    life.glow = savedGlow;
}
} // namespace

Shell tourShell(int k)
{
    assert(k >= 0 && k < shellCount);
    if (k >= leadShells)
        return finale[k - leadShells];
    return {105.7f + 1.19f * static_cast<float>(k),
            -114 + static_cast<float>((k * 67) % 160),
            69 + static_cast<float>((k * 17) % 44),
            -195 + static_cast<float>(k % 3) * 19,
            k % 3 == 0 ? 23.0f : 32.0f,
            k % 4,
            k % 4 == 2 ? BurstShape::Star : BurstShape::Ball};
}

void tourSparks(Life &life, float t)
{
    openingSparks(life, t);
    if (t >= 29 && t < 37)
    {
        craterBurst(life, t - 30.26f, 135, 155, 0.78f);
        craterBurst(life, t - 31.55f, 132, 139, 1.0f);
        for (int i = 0; i < 85; ++i)
        {
            float a = static_cast<float>(i) * 2.4f;
            float age = t - 29 - static_cast<float>(i % 50) * 0.08f;
            if (age < 0 || age > 3)
                continue;
            float v = 8 + static_cast<float>(i % 15);
            float x = 136 + cosf(a) * v * age;
            float z = 146 + sinf(a) * v * age;
            float y = 72 + age * (39 + static_cast<float>(i % 18) - 18 * age);
            if (y < 72 || (x > 141 && x < 166 && z > 134 && z < 164 && y < 96))
                continue;
            float r = (1 - age / 3) * 0.22f;
            life.colour(255, 28 + i % 110, 7);
            life.glow = 1.8f;
            life.box(x - r, y - r, z - r, x + r, y + r, z + r);
        }
    }
    if (t >= 104)
    {
        const int lead = leadShells;
        for (int k = 0; k < shellCount; ++k)
        {
            const Shell shell = tourShell(k);
            float age = t - shell.time;
            if (age < -1 || age >= 2.4f)
                continue;
            float cx = shell.x, cy = shell.y, cz = shell.z;
            const auto &c = storyColours[shell.colour];
            if (age < 0)
            {
                life.colour(255, 215, 135);
                for (int j = 0; j < 14; ++j)
                {
                    float u = age + 1 - 0.023f * static_cast<float>(j);
                    if (u < 0)
                        continue;
                    float y = 6 + (cy - 6) * u * (1.45f - 0.45f * u);
                    float r = 0.65f - 0.037f * static_cast<float>(j);
                    life.glow = 3 * r;
                    life.box(cx - r, y - r, cz - r, cx + r, y + r, cz + r);
                }
                continue;
            }
            if (age < 0.13f)
            {
                float r = 4 * (1 - age / 0.13f);
                life.glow = 3;
                life.colour(255, 246, 209);
                life.box(cx - r, cy - r, cz - r, cx + r, cy + r, cz + r);
            }
            if (k >= lead && shell.shape == BurstShape::Ball && shell.time >= 118 &&
                shell.time < 119)
                willowCurtain(life, shell, age);
            // Stable per-spark lifetimes avoid synchronized blinking on seek.
            bool star = shell.shape == BurstShape::Star;
            bool fan = shell.shape == BurstShape::Fan;
            int count = star ? 80 : (fan ? 54 : (shell.radius > 35 ? 156 : 96));
            for (int i = 0; i < count; ++i)
            {
                unsigned seed = hash(k, i, 553u);
                float lifetime = 1.75f + 0.01f * static_cast<float>(seed % 66u);
                if (age >= lifetime ||
                    (age > lifetime * 0.55f && (static_cast<unsigned>(age * 20) + seed) % 4u < 2u))
                    continue;
                float h, dx, dz;
                if (fan)
                {
                    float a = static_cast<float>(i % 9 - 4) * 0.30f;
                    float speed = 1 - 0.095f * static_cast<float>(i / 9);
                    dx = sinf(a) * speed;
                    h = cosf(a) * speed;
                    dz = 0;
                }
                else if (star)
                {
                    int edge = i / 8;
                    float f = static_cast<float>(i % 8) / 8;
                    float angle = 0.62831853f * static_cast<float>(edge);
                    float r = edge % 2 == 0 ? 1.0f : 0.44f;
                    float next = angle + 0.62831853f;
                    dx = (1 - f) * r * sinf(angle) + f * (1.44f - r) * sinf(next);
                    h = (1 - f) * r * cosf(angle) + f * (1.44f - r) * cosf(next);
                    dz = 0;
                }
                else
                {
                    float a = static_cast<float>(i) * 2.39996f;
                    h = (2 * static_cast<float>(i) + 1) / static_cast<float>(count) - 1;
                    float d = sqrtf(1 - h * h);
                    dx = cosf(a) * d;
                    dz = sinf(a) * d;
                }
                // Turn the flat patterns towards the diagonal bay approach.
                if ((star || fan) && k >= lead)
                {
                    dx *= 0.70710678f;
                    dz = -dx;
                }
                const int samples = star ? 1 : (k >= lead ? 5 : 3);
                for (int j = 0; j < samples; ++j)
                {
                    float u = age - 0.066f * static_cast<float>(j);
                    if (u < 0)
                        continue;
                    float s = shell.radius * (1 - expf(-3.5f * u));
                    float x = cx + dx * s, z = cz + dz * s, y = cy + h * s - 4 * u * u;
                    float r = (1 - TourShow::fade(age, 0.95f, lifetime)) *
                              (0.93f - 0.15f * static_cast<float>(j));
                    // Keep the two flanking colours distinct even in the stopped frame.
                    constexpr int fades[][3] = {{255, 215, 113},
                                                {50, 120, 255},
                                                {214, 62, 247},
                                                {255, 116, 204},
                                                {255, 226, 152}};
                    const auto &end = fades[shell.colour];
                    float fade = TourShow::fade(age, 0.7f, lifetime * 0.85f);
                    life.colour(c[0] + static_cast<int>((end[0] - c[0]) * fade),
                                c[1] + static_cast<int>((end[1] - c[1]) * fade),
                                c[2] + static_cast<int>((end[2] - c[2]) * fade));
                    life.glow = 1.7f * r;
                    if (j == 0 && (star || i % 5 == 0))
                    {
                        float arm = 1.6f * r;
                        life.box(x - arm, y - r * 0.45f, z - r * 0.45f, x + arm, y + r * 0.45f,
                                 z + r * 0.45f);
                        if (k >= lead)
                            life.box(x - r * 0.45f, y - r * 0.45f, z - arm, x + r * 0.45f,
                                     y + r * 0.45f, z + arm);
                        life.box(x - r * 0.45f, y - arm, z - r * 0.45f, x + r * 0.45f, y + arm,
                                 z + r * 0.45f);
                    }
                    else
                        life.box(x - r, y - r, z - r, x + r, y + r, z + r);
                }
            }
        }
    }
    life.glow = 0;
}

} // namespace TourShow
