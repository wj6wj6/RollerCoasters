/************************************************************************
     File:        TourGallery.cpp

     Comment:     The glass gallery under the sea, its shoals and the giant squid
                  that passes it. See TourScenes.h.

*************************************************************************/

#include <cmath>
#include <math.h>
#include <vector>

#include "TourScenes.h"
#include "CaveLayout.h"
#include "SeaBuild.h"
#include "SeaCreatures.h"
#include "SeaLife.h"
#include "TourShow.h"

namespace TourShow
{

using Sea::addCreature;
using Sea::addFishShape;
using Sea::CaveLayout;
using Sea::FishLook;
using Sea::fishLook;
using Sea::hallX;
using Sea::kGlassPicture;
using Sea::Life;
using Sea::Surface;
using Sea::wears;

SeaCreatures::Picture galleryGlass()
{
    SeaCreatures::Picture p;
    p.width = 256;
    p.height = 128;
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
        {
            const int u = x % 64, v = y % 64;
            const bool shine =
                (u + v >= 28 && u + v <= 29 && u > 7 && u < 24) || (u + v == 36 && u > 9 && u < 19);
            const bool edge = u == 0 || v == 0;
            for (int c :
                 {shine ? 185 : 70, shine ? 246 : 156, shine ? 255 : 179, shine || edge ? 255 : 0})
                p.rgba.push_back(static_cast<unsigned char>(c));
        }
    return p;
}

namespace
{
void viewingTube(Life &life, const CaveLayout &cave)
{
    life.push();
    life.translate(hallX, -30, 0);
    for (int i = 0; i < CaveLayout::bays; ++i)
    {
        const float z = cave.frames[i].z, next = cave.frames[i + 1].z;
        if (life.atlas >= 0)
        {
            const auto pane = [&](float x0, float y0, float x1, float y1) {
                life.colour(240, 255, 255);
                life.box(x0, y0, z, x1, y1, next);
                auto &b = life.out.back();
                b.picture = kGlassPicture;
                // Glass has its own 4 x 2 net of 64-pixel tiles, independent of the tour atlas.
                b.netU[0] = b.netV[0] = 0;
                for (int j = 1; j <= 3; ++j)
                {
                    b.netU[j] = 0.25f;
                    b.netV[j] = 0.5f;
                }
            };
            pane(-8, -4, -7.96f, 7);
            pane(7.96f, -4, 8, 7);
            pane(-8, 7, 8, 7.04f);
        }
        life.colour(31, 75, 89);
        for (float x : {-8.f, 8.f})
        {
            life.box(x - 0.18f, 6.8f, z, x + 0.18f, 7.22f, next);
            life.box(x - 0.38f, -4, z, x + 0.38f, -2, next);
        }
    }
    for (int i = 0; i <= CaveLayout::bays; i += 2)
    {
        const auto &frame = cave.frames[i];
        const float z = frame.z;
        const bool portal = i == 0 || i == CaveLayout::bays;
        life.colour(44, 93, 108);
        // Leave headroom for Chase at both portals and a clear view of the eye.
        if (!portal && fabsf(z - 29) > 10)
            life.box(-8.4f, 6.6f, z - 0.32f, 8.4f, 7.4f, z + 0.32f);
        else
            for (float x : {-7.f, 7.f})
                life.box(x - 1.4f, 6.6f, z - 0.32f, x + 1.4f, 7.4f, z + 0.32f);
        for (int k = 0; k < 2; ++k)
        {
            const float x = k == 0 ? -8.f : 8.f;
            const float foot = frame.foot[k] + 29.5f;
            life.colour(47, 67, 91);
            life.box(x - 0.86f, foot, z - 0.86f, x + 0.86f, foot + 1.6f, z + 0.86f);
            if (portal)
            {
                life.box(x - 1, 7.1f, z - 1, x + 1, frame.roof + 30.5f, z + 1);
                const float wall = copysignf(frame.wall[k], x);
                life.box(fminf(x, wall), foot, z - 1, fmaxf(x, wall), frame.roof + 30.5f, z + 1);
            }
            life.colour(44, 93, 108);
            life.box(x - 0.34f, foot, z - 0.36f, x + 0.34f, 7.3f, z + 0.36f);
            life.colour(112, 194, 190);
            life.box(x - 0.51f, 5.8f, z - 0.48f, x + 0.51f, 7.22f, z + 0.48f);
            life.colour(44, 93, 108);
        }
    }
    life.pop();
}

// A lantern-eyed squid travels head first. A delayed wave moves down each arm.
void deepVisitor(Life &life, float t)
{
    const float age = t - 93.75f;
    life.push();
    life.translate(hallX + 30 * tanhf(age * 0.9f), -16.9f + 0.4f * sinf(age * 3), 29);
    life.colour(19, 27, 57);
    life.box(-6, -3.7f, -4, 7, 3.7f, 4);
    life.box(7, -3, -3, 12, 3, 3);
    life.box(12, -2, -2, 15, 2, 2);
    life.colour(55, 42, 90);
    life.box(-5, -4.1f, -4.6f, 3, 4.1f, 4.6f);
    for (float side : {-1.f, 1.f})
    {
        life.push();
        life.scale(1, 1, side);
        life.colour(9, 18, 32);
        life.box(-4, -2.6f, 4.5f, 1, 2.4f, 5);
        // Open the eyelids only after the second shoal has passed.
        const float open =
            TourShow::fade(t, 93.06f, 93.42f) * (1 - TourShow::fade(t, 94.18f, 94.55f));
        if (open > 0)
        {
            life.glow = 1.15f * open;
            life.colour(255, 145, 38);
            life.box(-3.4f, -1.86f * open, 5, 0.4f, 1.86f * open, 5.1f);
            life.glow = 0;
            life.colour(5, 12, 24);
            const float pupil = -1.5f - 0.62f * tanhf(4 * age);
            life.box(pupil - 0.55f, -1.73f * open, 5.1f, pupil + 0.55f, 1.73f * open, 5.2f);
        }
        life.pop();
    }
    for (int arm = 0; arm < 8; ++arm)
    {
        const float a = static_cast<float>(arm) * 0.785398f;
        life.push();
        life.translate(-5, 2.5f * sinf(a), 3.3f * cosf(a));
        ScenePoint joint = {0, 0, 0};
        for (int j = 1; j <= 8; ++j)
        {
            const float f = static_cast<float>(j);
            const ScenePoint tip = {-3 * f, 1.3f * sinf(3 * age + a - f * 0.68f),
                                    f * cosf(a) + 2 * sinf(2 * age - f * 0.6f)};
            const float length =
                std::hypot(tip[0] - joint[0], tip[1] - joint[1], tip[2] - joint[2]);
            pathFrame(life, joint, tip, true);
            const float r = 1.14f - 0.09f * f;
            life.colour(52, 37 + 3 * j, 95 + 4 * j);
            life.box(-r, -r, -0.28f, r, r, length + 0.28f);
            // A dim pulse follows the eye down the trailing arms.
            const float pulse = t - 93.12f - f * 0.055f;
            if (pulse > 0 && pulse < 1.f)
            {
                life.glow = 0.62f * sinf(3.14159265f * pulse);
                life.colour(49, 183, 205);
                life.box(-0.37f * r, -r - 0.09f, 0.8f, 0.37f * r, -r + 0.02f, 1.45f);
                life.glow = 0;
            }
            life.pop();
            joint = tip;
        }
        life.pop();
    }
    life.pop();
}
// Keep the return arc in open water. Across the glass, even the lowest
// swimmer clears the crossbeams. Only dive outside the side posts.
void schoolPoint(int school, float phase, float t, float p[3])
{
    const float angle = 0.45f * (t - (school == 0 ? 90.85f : 92.65f)) + 0.25f * sinf(phase);
    p[0] = (school == 0 ? 34.f : -34.f) * sinf(angle);
    p[1] = -18.4f + 1.2f * cosf(phase) + 0.6f * sinf(phase + 3 * t) -
           10 * TourShow::fade(fabsf(p[0]), 12.f, 26.f);
    p[2] = (school == 0 ? 164.f : 72.f) + 7 * sinf(phase * 1.7f) + 9 * (1 - cosf(angle));
}

} // namespace

void gallery(Life &life, float t, const std::vector<SeaCreatures::Picture> *pictures,
             const CaveLayout &cave)
{
    life.surface = Surface::Stone;
    viewingTube(life, cave);
    life.surface = Surface::Skin;
    deepVisitor(life, t);
    for (int school = 0; school < 2; ++school)
        for (int i = 0; i < 26; ++i)
        {
            const float phase = static_cast<float>(i) * 2.4f;
            float p[3], a[3], b[3];
            schoolPoint(school, phase, t, p);
            schoolPoint(school, phase, t - 0.01f, a);
            schoolPoint(school, phase, t + 0.01f, b);
            const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
            const FishLook look = fishLook((i % 3) + school * 5);
            const float wag = 22 * sinf(t * 13 + phase);
            life.push();
            life.translate(hallX + p[0], p[1], p[2]);
            life.rotate(atan2f(dx, dz) * 57.29578f, 0, 1, 0);
            life.rotate(-atan2f(dy, sqrtf(dx * dx + dz * dz)) * 57.29578f, 1, 0, 0);
            life.scale(1.65f, 1.65f, 1.65f);
            if (wears(pictures, look.picture))
                addCreature(life, look.kind, look.picture, wag);
            else
                addFishShape(life, look.body, look.fin, wag);
            life.pop();
        }
}

} // namespace TourShow
