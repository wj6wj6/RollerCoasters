/************************************************************************
     File:        TourGallery.cpp

     Comment:     The glass gallery under the sea, its shoals and the giant squid
                  that passes it. See TourScenes.h.

*************************************************************************/

#include <cmath>
#include <math.h>
#include <vector>

#include "TourScenes.h"
#include "SeaBuild.h"
#include "SeaCreatures.h"
#include "SeaLife.h"
#include "TourShow.h"

namespace TourShow
{

using Sea::addCreature;
using Sea::addFishShape;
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
void viewingTube(Life &life)
{
    life.push();
    life.translate(hallX, -30, 0);
    for (int i = 0; i < 16; ++i)
    {
        const float z = 32 + 10 * static_cast<float>(i);
        if (life.atlas >= 0)
        {
            const auto pane = [&](float x0, float y0, float x1, float y1) {
                life.colour(240, 255, 255);
                life.box(x0, y0, z, x1, y1, z + 10);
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
            life.box(x - 0.18f, 6.8f, z, x + 0.18f, 7.22f, z + 10);
            life.box(x - 0.38f, -4, z, x + 0.38f, -2, z + 10);
        }
    }
    for (int i = 0; i <= 8; ++i)
    {
        float z = 32 + 20 * static_cast<float>(i);
        life.colour(44, 93, 108);
        // No crossbeam across the exit sightline when the eye opens.
        if (i != 0)
            life.box(-8.4f, 6.6f, z - 0.32f, 8.4f, 7.4f, z + 0.32f);
        else
            for (float x : {-7.f, 7.f})
                life.box(x - 1.4f, 6.6f, z - 0.32f, x + 1.4f, 7.4f, z + 0.32f);
        for (float x : {-8.f, 8.f})
        {
            life.box(x - 0.34f, -10, z - 0.36f, x + 0.34f, 7.3f, z + 0.36f);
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
} // namespace

void gallery(Life &life, float t, const std::vector<SeaCreatures::Picture> *pictures)
{
    if (t < 86 || t > 98)
        return;
    life.surface = Surface::Stone;
    viewingTube(life);
    life.surface = Surface::Skin;
    deepVisitor(life, t);
    for (int school = 0; school < 2; ++school)
        for (int i = 0; i < 26; ++i)
        {
            const float f = static_cast<float>(i);
            const float side = school == 0 ? 1.f : -1.f;
            const float phase = f * 2.4f;
            const float age = t - (school == 0 ? 90.85f : 92.65f);
            const float x = side * 34 * tanhf(0.7f * age + 0.27f * sinf(phase));
            // Rise from beside the glass and clear the overhead beams.
            const float dive = TourShow::fade(fabsf(x), 12.f, 26.f);
            const float y = -18.7f + 1.5f * cosf(phase) + 0.7f * sinf(phase + 3 * t) - 10 * dive;
            const float z = (school == 0 ? 164.f : 72.f) + 7 * sinf(phase * 1.7f);
            const FishLook look = fishLook((i % 3) + school * 5);
            const float wag = 22 * sinf(t * 13 + phase);
            life.push();
            life.translate(hallX + x, y, z);
            life.rotate(90 * side, 0, 1, 0);
            life.scale(1.65f, 1.65f, 1.65f);
            if (wears(pictures, look.picture))
                addCreature(life, look.kind, look.picture, wag);
            else
                addFishShape(life, look.body, look.fin, wag);
            life.pop();
        }
}

} // namespace TourShow
