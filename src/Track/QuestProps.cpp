/************************************************************************
     File:        QuestProps.cpp

     Comment:     See QuestProps.h.

*************************************************************************/

#include "QuestProps.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"

using namespace GameProps;

namespace
{
const Colour kShirts[] = {{226, 60, 52},  {250, 190, 52}, {76, 170, 92},
                          {60, 126, 226}, {170, 92, 206}, {250, 130, 60}};

// Somebody jumping for joy.
void waving(std::vector<Prop> &out, const Frame &frame, int which, float time)
{
    const float n = static_cast<float>(which);
    const float beat = sinf(6.0f * time + 1.9f * n);
    person(out, frame.moved(0.0f, 0.5f * (std::max)(0.0f, beat), 0.0f), kShirts[which % 6],
           0.75f + 0.2f * beat);
}

void balloon(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop red = paint({232, 66, 56}, 0.12f), white = paint({250, 244, 230}, 0.12f);
    const Prop straw = paint({186, 134, 72}), rope = paint({96, 70, 44});
    // rings of cloth, wide in the middle
    const float wide[] = {4.0f, 7.4f, 9.4f, 10.2f, 9.4f, 6.6f, 3.0f};
    for (int i = 0; i < 7; ++i)
        box(out, i % 2 == 0 ? red : white, frame, 0.0f, -1.5f + 1.7f * static_cast<float>(i), 0.0f,
            wide[i], 1.7f, wide[i]);
    box(out, straw, frame, 0.0f, -7.4f, 0.0f, 3.6f, 2.2f, 3.6f);
    for (const float x : {-1.6f, 1.6f})
        for (const float z : {-1.6f, 1.6f})
            box(out, rope, frame, x, -4.4f, z, 0.18f, 4.4f, 0.18f);
    box(out, paint({255, 190, 70}, 1.3f), frame, 0.0f, -3.4f + 0.3f * sinf(17.0f * time), 0.0f,
        0.9f, 1.8f, 0.9f);
    for (const float x : {-0.8f, 0.8f})
        waving(out, frame.moved(x, -7.0f, 0.4f), x > 0.0f ? 3 : 1, time);
}

void raft(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Frame f = frame.moved(0.0f, -3.0f, 0.0f);
    for (int i = 0; i < 6; ++i)
        box(out, paint(i % 2 == 0 ? Colour{150, 106, 62} : Colour{132, 92, 54}), f,
            -4.0f + 1.6f * static_cast<float>(i), 0.0f, 0.0f, 1.5f, 1.0f, 9.0f);
    box(out, paint({110, 76, 46}), f, 0.0f, 5.0f, -2.6f, 0.5f, 10.0f, 0.5f);
    box(out, paint({250, 214, 80}, 0.15f), f, 0.0f, 6.6f, -2.3f, 6.4f, 5.4f, 0.2f);
    box(out, paint({232, 66, 56}, 0.15f), f, 0.0f, 6.6f, -2.1f, 2.4f, 2.4f, 0.2f);
    for (int i = 0; i < 4; ++i)
        waving(out, f.moved(-3.0f + 2.0f * static_cast<float>(i), 0.5f, i % 2 == 0 ? 1.4f : 2.8f),
               i, time);
}

void chicken(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop white = paint({248, 246, 240}), beak = paint({250, 176, 40});
    const Prop red = paint({224, 44, 40}), dark = paint({24, 24, 30});
    const Frame f = frame.moved(0.0f, -7.0f, 0.0f).turned(12.0f * sinf(1.4f * time));
    const float peck = 16.0f * (std::max)(0.0f, sinf(2.3f * time));
    box(out, white, f, 0.0f, 5.6f, -0.6f, 5.6f, 5.2f, 7.6f);
    box(out, white, f, 0.0f, 7.8f, -4.6f, 3.4f, 3.2f, 1.6f);
    const Frame head = f.moved(0.0f, 8.0f, 3.0f).pitched(-peck);
    box(out, white, head, 0.0f, 2.4f, 0.6f, 3.2f, 5.0f, 2.8f);
    box(out, beak, head, 0.0f, 3.0f, 2.6f, 3.0f, 1.2f, 1.6f);
    box(out, red, head, 0.0f, 1.6f, 2.4f, 1.2f, 1.4f, 1.0f);
    box(out, red, head, 0.0f, 5.5f, 0.6f, 0.8f, 1.4f, 2.2f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, dark, head, s * 1.62f, 3.7f, 1.3f, 0.1f, 0.7f, 0.7f);
        box(out, white, f.moved(s * 2.8f, 7.0f, 0.0f).rolled(s * 22.0f * fabsf(sinf(5.0f * time))),
            s * 0.4f, -1.6f, -0.6f, 0.7f, 3.6f, 5.0f);
        box(out, beak, f, s * 1.3f, 1.6f, 0.0f, 0.6f, 3.2f, 0.6f);
        box(out, beak, f, s * 1.3f, 0.2f, 0.9f, 1.8f, 0.4f, 2.4f);
    }
}

void eagle(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop brown = paint({104, 70, 42}), light = paint({150, 106, 62});
    const Prop white = paint({250, 248, 240}, 0.1f), beak = paint({250, 176, 40});
    box(out, brown, frame, 0.0f, 0.0f, 0.0f, 2.2f, 2.0f, 6.0f);
    box(out, white, frame, 0.0f, 0.8f, 3.6f, 1.9f, 1.8f, 2.0f);
    box(out, beak, frame, 0.0f, 0.5f, 5.0f, 0.8f, 0.8f, 1.2f);
    box(out, white, frame, 0.0f, 0.1f, -4.0f, 3.0f, 0.3f, 2.8f);
    const float beat = 20.0f * sinf(2.6f * time);
    for (const float s : {-1.0f, 1.0f})
    {
        const Frame wing = frame.moved(s * 1.0f, 0.6f, 0.4f).rolled(s * beat);
        box(out, brown, wing, s * 3.0f, 0.0f, 0.0f, 6.0f, 0.4f, 3.4f);
        box(out, light, wing.moved(s * 6.0f, 0.0f, 0.0f).rolled(s * 0.7f * beat), s * 2.4f, 0.0f,
            -0.4f, 4.8f, 0.3f, 2.6f);
    }
}

void steamEngine(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Frame f = frame.moved(0.0f, -4.0f, 0.0f);
    const Prop wood = paint({116, 82, 50}), iron = paint({120, 122, 130}, 0.0f, Materials::Iron);
    for (int i = 0; i < 7; ++i)
        rails(out, wood, iron, f.moved(0.0f, 0.2f, -14.0f + 4.0f * static_cast<float>(i)),
              f.moved(0.0f, 0.2f, -10.0f + 4.0f * static_cast<float>(i)));
    const size_t first = out.size();
    const Frame on = f.moved(0.0f, 0.6f, 0.0f);
    engine(out, on, {40, 128, 88});
    enlarge(out, first, on.at, 1.5f);
    // puffs of steam, larger as they rise
    for (int i = 0; i < 6; ++i)
    {
        const float t = 0.35f * time + static_cast<float>(i) / 6.0f, age = t - floorf(t);
        const float size = 1.2f + 3.4f * age;
        box(out, paint({236, 236, 240}, 0.15f), f.moved(2.0f * age, 9.6f + 11.0f * age, 3.9f), 0.0f,
            0.0f, 0.0f, size, size, size);
    }
    waving(out, f.moved(4.4f, 0.0f, -2.0f), 5, time);
}

void miner(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Frame f = frame.moved(0.0f, -4.0f, 0.0f);
    const size_t first = out.size();
    waving(out, f, 1, time);
    box(out, paint({250, 200, 50}), f, 0.0f, 4.1f, 0.0f, 1.3f, 0.6f, 1.3f);
    box(out, paint({255, 246, 190}, 1.4f), f, 0.0f, 4.1f, 0.75f, 0.5f, 0.5f, 0.3f);
    enlarge(out, first, f.at, 1.5f);
    // with a cart full of gold, and a flag to be seen by
    const Prop gold = paint({255, 206, 60}, 0.35f, Materials::Gold);
    box(out, paint({92, 94, 104}, 0.0f, Materials::Iron), f, -5.0f, 1.8f, 0.0f, 3.6f, 2.8f, 4.8f);
    for (int i = 0; i < 5; ++i)
        box(out, gold, f.turned(31.0f * static_cast<float>(i)), -4.9f + 0.0f, 3.6f, 0.0f, 1.0f,
            1.0f, 1.0f);
    box(out, gold, f, -5.0f, 3.5f, 0.0f, 2.8f, 1.2f, 3.8f);
    box(out, paint({130, 94, 56}), f, 4.0f, 5.0f, 0.0f, 0.4f, 10.0f, 0.4f);
    box(out, paint({226, 60, 52}, 0.2f),
        f.moved(4.2f, 8.8f, 0.0f).turned(12.0f * sinf(4.0f * time)), 2.0f, 0.0f, 0.0f, 4.0f, 2.4f,
        0.2f);
}

void turtle(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop shell = paint({70, 122, 70}, 0.2f), plate = paint({112, 164, 84}, 0.2f);
    const Prop skin = paint({150, 186, 120}, 0.2f), dark = paint({20, 26, 20});
    box(out, shell, frame, 0.0f, 0.0f, 0.0f, 9.0f, 2.0f, 11.0f);
    box(out, shell, frame, 0.0f, 1.5f, 0.0f, 7.0f, 1.6f, 9.0f);
    for (const float x : {-1.8f, 1.8f})
        for (const float z : {-2.8f, 0.0f, 2.8f})
            box(out, plate, frame, x, 2.4f, z, 2.8f, 0.4f, 2.2f);
    box(out, skin, frame, 0.0f, 0.4f, 7.0f, 3.0f, 2.6f, 3.6f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, dark, frame, s * 1.52f, 0.9f, 7.8f, 0.1f, 0.7f, 0.7f);
        const float beat = 26.0f * sinf(1.8f * time);
        box(out, skin, frame.moved(s * 4.0f, -0.3f, 3.4f).rolled(s * beat).turned(s * 24.0f),
            s * 3.4f, 0.0f, 0.0f, 7.0f, 0.5f, 2.8f);
        box(out, skin, frame.moved(s * 3.4f, -0.3f, -4.4f).rolled(-s * 0.6f * beat), s * 1.8f, 0.0f,
            -0.6f, 3.6f, 0.5f, 2.2f);
    }
}

void chest(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop wood = paint({150, 100, 48}, 0.15f),
               band = paint({250, 206, 90}, 0.3f, Materials::Gold);
    const Prop gold = paint({255, 214, 70}, 0.9f);
    const Frame f = frame.moved(0.0f, -3.5f, 0.0f);
    box(out, wood, f, 0.0f, 2.2f, 0.0f, 9.0f, 4.4f, 6.0f);
    for (const float x : {-3.4f, 3.4f})
        box(out, band, f, x, 2.25f, 0.0f, 0.8f, 4.6f, 6.2f);
    // the lid, opening and shutting a little
    const Frame lid = f.moved(0.0f, 4.4f, -3.0f).pitched(48.0f + 8.0f * sinf(1.3f * time));
    box(out, wood, lid, 0.0f, 0.8f, 3.0f, 9.0f, 1.8f, 6.0f);
    box(out, band, lid, 0.0f, 0.8f, 6.1f, 1.6f, 1.6f, 0.4f);
    for (int i = 0; i < 9; ++i)
    {
        const float n = static_cast<float>(i);
        box(out, gold,
            f.moved(-3.2f + 0.8f * n, 4.6f + 0.6f * sinf(2.0f * n), 1.4f * sinf(5.0f * n))
                .turned(47.0f * n),
            0.0f, 0.0f, 0.0f, 1.3f, 1.0f, 1.3f);
        // and bubbles
        const float t = 0.3f * time + 0.11f * n, age = t - floorf(t);
        box(out, paint({200, 236, 255}, 0.5f), f, 3.4f * sinf(4.0f * n), 5.0f + 12.0f * age,
            2.0f * cosf(3.0f * n), 0.5f, 0.5f, 0.5f);
    }
}

void yeti(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop fur = paint({236, 244, 252}, 0.12f), face = paint({120, 164, 206}, 0.1f);
    const Prop dark = paint({30, 40, 60});
    const Frame f = frame.moved(0.0f, -8.0f, 0.0f).turned(8.0f * sinf(1.1f * time));
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, fur, f, s * 2.0f, 1.8f, 0.0f, 2.8f, 3.6f, 3.2f);
        const float wave = s > 0.0f ? 145.0f + 24.0f * sinf(5.0f * time) : 20.0f;
        const Frame arm = f.moved(s * 4.2f, 9.6f, 0.0f).rolled(s * wave);
        box(out, fur, arm, 0.0f, -3.0f, 0.0f, 2.4f, 7.4f, 2.6f);
        box(out, face, arm, 0.0f, -7.0f, 0.0f, 2.0f, 1.2f, 2.2f);
        box(out, dark, f, s * 1.1f, 13.2f, 2.35f, 0.8f, 0.9f, 0.2f);
        box(out, paint({226, 214, 180}), f.moved(s * 2.3f, 15.2f, 0.0f).rolled(-s * 24.0f), 0.0f,
            0.8f, 0.0f, 0.8f, 2.4f, 0.8f);
    }
    box(out, fur, f, 0.0f, 7.0f, 0.0f, 7.6f, 7.4f, 4.6f);
    box(out, fur, f, 0.0f, 12.8f, 0.0f, 5.0f, 4.8f, 4.2f);
    box(out, face, f, 0.0f, 12.4f, 2.1f, 3.8f, 3.2f, 0.3f);
    box(out, dark, f, 0.0f, 11.6f, 2.35f, 1.8f, 0.6f, 0.2f);
}

void nest(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop twig = paint({92, 64, 40}), burnt = paint({58, 44, 36});
    const Frame f = frame.moved(0.0f, -4.0f, 0.0f);
    for (int i = 0; i < 16; ++i)
    {
        const Frame at = f.turned(22.5f * static_cast<float>(i));
        box(out, i % 2 == 0 ? twig : burnt,
            at.moved(7.0f, 1.6f, 0.0f).rolled(-24.0f).pitched(14.0f), 0.0f, 0.0f, 0.0f, 1.4f, 3.6f,
            4.4f);
    }
    box(out, burnt, f, 0.0f, 0.4f, 0.0f, 13.0f, 1.0f, 13.0f);
    const Colour shells[] = {{150, 84, 214}, {232, 92, 150}, {92, 150, 236}};
    for (int i = 0; i < 3; ++i)
    {
        const float n = static_cast<float>(i);
        const Frame egg = f.turned(120.0f * n)
                              .moved(3.0f, 1.0f, 0.0f)
                              .rolled(7.0f * sinf(3.0f * time + 2.0f * n));
        const Prop shell = paint(shells[i], 0.45f), spot = paint({255, 240, 200}, 0.6f);
        box(out, shell, egg, 0.0f, 2.4f, 0.0f, 3.4f, 3.8f, 3.4f);
        box(out, shell, egg, 0.0f, 4.7f, 0.0f, 2.3f, 1.0f, 2.3f);
        for (const float s : {-1.0f, 1.0f})
            box(out, spot, egg, s * 0.8f, 2.6f + s, 0.0f, 0.9f, 0.9f, 3.5f);
    }
}

void lighthouse(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop red = paint({214, 56, 48}, 0.25f), white = paint({246, 242, 232}, 0.3f);
    const Prop rock = paint({86, 88, 98}), lamp = paint({255, 236, 160}, 1.6f);
    const Frame f = frame.moved(0.0f, -14.0f, 0.0f);
    box(out, rock, f, 0.0f, -4.0f, 0.0f, 20.0f, 12.0f, 18.0f);
    box(out, rock, f.turned(38.0f), 0.0f, -5.0f, 0.0f, 24.0f, 9.0f, 15.0f);
    for (int i = 0; i < 6; ++i)
        box(out, i % 2 == 0 ? white : red, f, 0.0f, 4.5f + 5.0f * static_cast<float>(i), 0.0f,
            8.4f - 0.6f * static_cast<float>(i), 5.0f, 8.4f - 0.6f * static_cast<float>(i));
    box(out, rock, f, 0.0f, 32.4f, 0.0f, 7.6f, 0.8f, 7.6f);
    box(out, lamp, f, 0.0f, 34.6f, 0.0f, 3.6f, 3.6f, 3.6f);
    box(out, red, f, 0.0f, 37.2f, 0.0f, 5.6f, 1.6f, 5.6f);
    // its two beams go round
    const Frame head = f.moved(0.0f, 34.6f, 0.0f).turned(50.0f * time);
    for (const float s : {-1.0f, 1.0f})
        for (int i = 0; i < 3; ++i)
            box(out, paint({255, 240, 180}, 1.0f - 0.25f * static_cast<float>(i)), head, 0.0f, 0.0f,
                s * (9.0f + 12.0f * static_cast<float>(i)), 0.5f + 0.3f * static_cast<float>(i),
                0.5f + 0.3f * static_cast<float>(i), 12.0f);
}

void ship(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop hull = paint({92, 62, 40}, 0.12f), rail = paint({150, 106, 62}, 0.15f);
    const Prop sail = paint({40, 42, 54}, 0.18f), bone = paint({244, 242, 232}, 0.7f);
    const Prop lamp = paint({255, 196, 90}, 1.5f);
    const Frame f = frame.moved(0.0f, -8.0f, 0.0f);
    box(out, hull, f, 0.0f, 2.0f, 0.0f, 8.0f, 6.0f, 24.0f);
    box(out, hull, f, 0.0f, 2.6f, 13.4f, 5.0f, 5.0f, 3.6f);
    box(out, hull, f, 0.0f, 6.8f, -9.6f, 8.0f, 4.0f, 6.0f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, rail, f, s * 4.0f, 5.6f, 2.0f, 0.5f, 1.2f, 18.0f);
        box(out, lamp, f, s * 3.4f, 10.0f, -12.4f, 1.0f, 1.6f, 1.0f);
        for (int i = 0; i < 4; ++i)
            box(out, lamp, f, s * 4.02f, 2.6f, -6.0f + 4.4f * static_cast<float>(i), 0.2f, 1.0f,
                1.0f);
    }
    for (const float z : {-3.4f, 6.4f})
    {
        box(out, rail, f, 0.0f, 14.0f, z, 0.8f, 20.0f, 0.8f);
        box(out, sail, f, 0.0f, 17.6f, z + 0.8f + 0.3f * sinf(1.7f * time + z), 12.0f, 7.0f, 0.4f);
        box(out, sail, f, 0.0f, 10.4f, z + 0.9f, 13.6f, 5.4f, 0.4f);
    }
    // skull and bones
    const Frame flag = f.moved(0.0f, 17.8f, 7.5f);
    box(out, bone, flag, 0.0f, 0.5f, 0.0f, 3.0f, 2.6f, 0.3f);
    box(out, bone, flag, 0.0f, -1.2f, 0.0f, 1.8f, 1.0f, 0.3f);
    for (const float s : {-1.0f, 1.0f})
        box(out, paint({20, 20, 28}), flag, s * 0.7f, 0.6f, 0.1f, 0.8f, 0.8f, 0.3f);
    waving(out, f.moved(0.0f, 5.0f, 2.0f), 0, time);
}

void stopSign(std::vector<Prop> &out, const Frame &board)
{
    for (const float turn : {-45.0f, 45.0f})
        box(out, paint({255, 70, 60}, 1.0f), board.rolled(turn), 0.0f, 0.0f, 0.0f, 1.0f, 5.6f,
            0.3f);
}

void goSign(std::vector<Prop> &out, const Frame &board, const Prop &colour)
{
    box(out, colour, board, 0.0f, -0.8f, 0.0f, 1.0f, 3.2f, 0.3f);
    for (const float s : {-1.0f, 1.0f})
        box(out, colour, board.moved(s * 0.9f, 0.9f, 0.0f).rolled(s * 45.0f), 0.0f, 0.0f, 0.0f,
            1.0f, 3.0f, 0.3f);
}
} // namespace

namespace QuestProps
{

void subject(std::vector<Prop> &out, QuestCourse::Subject which, const Frame &frame, float time)
{
    using QuestCourse::Subject;
    const size_t first = out.size();
    switch (which)
    {
    case Subject::Balloon:
        balloon(out, frame, time);
        break;
    case Subject::Raft:
        raft(out, frame, time);
        break;
    case Subject::Chicken:
        chicken(out, frame, time);
        break;
    case Subject::Eagle:
        eagle(out, frame, time);
        break;
    case Subject::Engine:
        steamEngine(out, frame, time);
        break;
    case Subject::Miner:
        miner(out, frame, time);
        break;
    case Subject::Turtle:
        turtle(out, frame, time);
        break;
    case Subject::Chest:
        chest(out, frame, time);
        break;
    case Subject::Whale:
    case Subject::Leap:
        whale(out, frame, time);
        light(out, first, which == Subject::Leap ? 0.3f : 0.12f);
        break;
    case Subject::Yeti:
        yeti(out, frame, time);
        break;
    case Subject::Nest:
        nest(out, frame, time);
        break;
    case Subject::Shadow:
        dragon(out, frame, time, 0.0f);
        break;
    case Subject::Lighthouse:
        lighthouse(out, frame, time);
        break;
    case Subject::Ship:
        ship(out, frame, time);
        break;
    case Subject::Count:
        break;
    }
}

void station(std::vector<Prop> &out, const Frame &frame, float time, bool cheering)
{
    const Prop plank = paint({168, 124, 78}), edge = paint({250, 206, 70}, 0.1f);
    const Prop post = paint({110, 78, 48}), red = paint({214, 56, 48}, 0.08f);
    const Prop white = paint({246, 242, 232}, 0.08f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, plank, frame, s * 6.6f, 0.6f, -4.0f, 6.0f, 1.0f, 34.0f);
        box(out, edge, frame, s * 3.8f, 1.15f, -4.0f, 0.5f, 0.2f, 34.0f);
        for (const float z : {-19.0f, -4.0f, 11.0f})
            box(out, post, frame, s * 9.0f, 6.0f, z, 0.7f, 11.0f, 0.7f);
        for (int i = 0; i < 5; ++i)
        {
            const Frame at = frame
                                 .moved(s * (6.0f + static_cast<float>(i % 2)), 1.1f,
                                        -16.0f + 5.6f * static_cast<float>(i))
                                 .turned(-s * 90.0f);
            const int who = i + (s > 0.0f ? 5 : 0);
            if (cheering)
                waving(out, at, who, time);
            else
                person(out, at, kShirts[who % 6], 0.1f);
        }
    }
    // the awning, and a gate of flags at the way out
    for (int i = 0; i < 8; ++i)
        for (const float s : {-1.0f, 1.0f})
            box(out, i % 2 == 0 ? red : white,
                frame.moved(s * 5.2f, 12.0f, 0.0f).rolled(-s * 10.0f), 0.0f, 0.0f,
                -18.8f + 4.2f * static_cast<float>(i), 10.6f, 0.5f, 4.2f);
}

void gate(std::vector<Prop> &out, const Frame &frame, Board left, Board right, float time)
{
    const Prop post = paint({110, 78, 48}, 0.1f), back = paint({30, 32, 42}, 0.1f);
    const Prop green = paint({80, 240, 120}, 1.0f), gold = paint({255, 206, 60}, 1.0f);
    const Prop blue = paint({120, 200, 255}, 1.0f), white = paint({250, 250, 250}, 1.0f);
    const size_t first = out.size();
    for (const float x : {-7.6f, 7.6f})
        box(out, post, frame, x, 5.0f, 0.0f, 0.7f, 14.0f, 0.7f);
    box(out, post, frame, 0.0f, 12.2f, 0.0f, 16.0f, 0.7f, 0.7f);
    const float swing = 4.0f * sinf(1.8f * time);
    for (const float s : {1.0f, -1.0f}) // (the frame's side is the rider's left)
    {
        const Frame board =
            frame.moved(s * 3.9f, 12.0f, 0.0f).pitched(swing).moved(0.0f, -3.2f, -0.4f);
        box(out, back, board, 0.0f, 0.0f, 0.0f, 6.6f, 5.4f, 0.3f);
        const Frame on = board.moved(0.0f, 0.0f, -0.3f);
        switch (s > 0.0f ? left : right)
        {
        case Board::Stop:
            stopSign(out, on);
            break;
        case Board::Go:
            goSign(out, on, green);
            break;
        case Board::Bow: // a board of rings
            box(out, paint({226, 52, 44}, 0.9f), on, 0.0f, 0.0f, 0.0f, 4.4f, 4.4f, 0.2f);
            box(out, white, on, 0.0f, 0.0f, -0.1f, 3.0f, 3.0f, 0.2f);
            box(out, gold, on, 0.0f, 0.0f, -0.2f, 1.5f, 1.5f, 0.2f);
            break;
        case Board::Camera:
            box(out, white, on, 0.0f, -0.2f, 0.0f, 5.0f, 3.2f, 0.2f);
            box(out, white, on, 1.2f, 1.7f, 0.0f, 1.8f, 0.8f, 0.2f);
            box(out, back, on, 0.0f, -0.2f, -0.1f, 2.3f, 2.3f, 0.2f);
            box(out, blue, on, 0.0f, -0.2f, -0.2f, 1.4f, 1.4f, 0.2f);
            break;
        case Board::Speed: // two arrows, one behind the other
            goSign(out, on.moved(0.0f, 0.9f, 0.0f), gold);
            goSign(out, on.moved(0.0f, -1.0f, -0.1f), gold);
            break;
        }
    }
    enlarge(out, first, frame.at, 1.25f);
}

void danger(std::vector<Prop> &out, int which, const Frame &frame, float time)
{
    switch (which)
    {
    case 0: {
        const Prop stone = paint({122, 122, 130}), dark = paint({86, 86, 94});
        for (int i = 0; i < 9; ++i)
        {
            const float n = static_cast<float>(i);
            box(out, i % 2 == 0 ? stone : dark,
                frame.moved(2.6f * sinf(2.4f * n), 1.2f + 0.5f * n, 2.5f * cosf(2.1f * n))
                    .turned(37.0f * n),
                0.0f, 0.0f, 0.0f, 3.6f - 0.2f * n, 3.0f, 3.4f - 0.2f * n);
        }
        break;
    }
    case 1: {
        const Prop red = paint({214, 48, 40}, sinf(9.0f * time) > 0.0f ? 0.7f : 0.05f);
        const Prop white = paint({240, 236, 226});
        for (int i = 0; i < 5; ++i)
        {
            const float x = i < 3 ? -2.7f + 2.7f * static_cast<float>(i)
                                  : -1.35f + 2.7f * static_cast<float>(i - 3);
            const float y = i < 3 ? 1.7f : 4.3f;
            box(out, red, frame, x, y, 0.0f, 2.5f, 2.5f, 2.5f);
            box(out, white, frame, x, y, 0.0f, 2.56f, 0.8f, 2.56f);
        }
        break;
    }
    case 2: {
        // hay, spiders' favourite: a wall of bales with one of them on it
        const Prop hay = paint({222, 184, 76}), band = paint({150, 60, 46});
        for (int i = 0; i < 5; ++i)
        {
            const float x = i < 3 ? -3.0f + 3.0f * static_cast<float>(i)
                                  : -1.5f + 3.0f * static_cast<float>(i - 3);
            const float y = i < 3 ? 1.8f : 4.6f;
            box(out, hay, frame, x, y, 0.0f, 2.8f, 2.7f, 3.4f);
            box(out, band, frame, x, y, 0.0f, 2.86f, 0.4f, 3.46f);
        }
        monster(out, Monster::Spider, frame.moved(0.0f, 5.8f, 0.0f).turned(180.0f), time, 0.0f);
        break;
    }
    default: // the dragon's fire
        for (int i = 0; i < 9; ++i)
        {
            const float n = static_cast<float>(i);
            const float t = 1.3f * time + 0.37f * n, age = t - floorf(t);
            const float size = 3.0f * (1.0f - 0.7f * age);
            box(out, paint(i % 3 == 0 ? Colour{255, 226, 110} : Colour{255, 120, 36}, 1.4f),
                frame.moved(-3.0f + 0.75f * n, 0.8f + 7.0f * age, 1.8f * sinf(2.6f * n))
                    .turned(90.0f * age + 40.0f * n),
                0.0f, 0.0f, 0.0f, size, size, size);
        }
        break;
    }
}

void crystal(std::vector<Prop> &out, const Frame &frame, float time)
{
    const Prop blue = paint({90, 220, 255}, 1.1f), white = paint({226, 252, 255}, 1.4f);
    const Frame f = frame.turned(100.0f * time).moved(0.0f, 0.6f * sinf(2.4f * time), 0.0f);
    box(out, blue, f, 0.0f, 0.0f, 0.0f, 2.6f, 3.0f, 2.6f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, blue, f, 0.0f, s * 2.1f, 0.0f, 1.6f, 1.4f, 1.6f);
        box(out, white, f, 0.0f, s * 3.1f, 0.0f, 0.7f, 0.9f, 0.7f);
    }
    // two arrows by its side: this is what makes one fast
    for (const float s : {-1.0f, 1.0f})
        for (const float up : {-1.4f, 0.8f})
            for (const float side : {-1.0f, 1.0f})
                box(out, white, frame.moved(s * 4.2f + side * 0.55f, up, 0.0f).rolled(side * 45.0f),
                    0.0f, 0.0f, 0.0f, 0.5f, 1.7f, 0.4f);
}

void tnt(std::vector<Prop> &out, const Frame &frame, float radius, float time)
{
    const Prop red = paint({226, 48, 40}, sinf(8.0f * time) > 0.3f ? 0.9f : 0.25f);
    const Prop white = paint({246, 242, 232}, 0.3f), dark = paint({30, 30, 34});
    const float s = 1.7f * radius;
    box(out, red, frame, 0.0f, 0.0f, 0.0f, s, s, s);
    box(out, white, frame, 0.0f, 0.0f, 0.0f, 1.03f * s, 0.36f * s, 1.03f * s);
    // T N T
    const Frame f = frame.moved(0.0f, 0.0f, 0.53f * s);
    const float h = 0.24f * s, w = 0.045f * s;
    for (const float x : {-0.3f, 0.3f})
    {
        box(out, dark, f, x * s, 0.0f, 0.0f, w, h, 0.1f);
        box(out, dark, f, x * s, 0.5f * h, 0.0f, 0.2f * s, w, 0.1f);
    }
    for (const float x : {-0.08f, 0.08f})
        box(out, dark, f, x * s, 0.0f, 0.0f, w, h, 0.1f);
    box(out, dark, f.rolled(-32.0f), 0.0f, 0.0f, 0.0f, w, 1.1f * h, 0.1f);
}

void fireball(std::vector<Prop> &out, const Frame &frame, float radius, float time)
{
    const Prop hot = paint({255, 130, 40}, 1.4f), bright = paint({255, 236, 130}, 1.7f);
    const Frame f = frame.turned(300.0f * time).pitched(210.0f * time);
    box(out, hot, f, 0.0f, 0.0f, 0.0f, 1.5f * radius, 1.5f * radius, 1.5f * radius);
    box(out, hot, f.turned(45.0f).pitched(45.0f), 0.0f, 0.0f, 0.0f, 1.4f * radius, 1.4f * radius,
        1.4f * radius);
    box(out, bright, f, 0.0f, 0.0f, 0.0f, 1.62f * radius, 0.8f * radius, 0.8f * radius);
    box(out, bright, f, 0.0f, 0.0f, 0.0f, 0.8f * radius, 1.62f * radius, 0.8f * radius);
}

// The eye is 3 above the rails and 3 along them: this is just in the lower
// edge of the picture.
void nose(std::vector<Prop> &out, const Frame &frame, float boosted, float time)
{
    const Prop red = paint({206, 44, 44}), cream = paint({250, 238, 212});
    const Prop gold = paint({255, 206, 80}, 0.15f, Materials::Gold);
    const Prop lamp = paint({255, 240, 180}, 1.2f);
    box(out, red, frame, 0.0f, 0.3f, 7.6f, 2.5f, 0.8f, 2.4f);
    box(out, cream, frame, 0.0f, 0.75f, 7.5f, 0.6f, 0.14f, 2.4f);
    box(out, gold, frame, 0.0f, 0.75f, 8.8f, 2.6f, 0.2f, 0.2f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, gold, frame.moved(s * 0.95f, 0.9f, 8.6f).rolled(-s * 26.0f), 0.0f, 0.25f, 0.0f,
            0.2f, 0.7f, 0.2f);
        box(out, lamp, frame, s * 0.8f, 0.4f, 8.85f, 0.4f, 0.3f, 0.16f);
    }
    if (boosted <= 0.0f)
        return;
    // the crystal's light streams back over it
    for (int i = 0; i < 6; ++i)
    {
        const float n = static_cast<float>(i), t = 2.6f * time + 0.17f * n, back = t - floorf(t);
        const float s = i % 2 == 0 ? 1.0f : -1.0f;
        box(out, paint({120, 236, 255}, 1.4f), frame, s * (1.7f + 0.2f * n), 1.0f + 0.2f * n,
            15.0f - 10.0f * back, 0.14f, 0.14f, 3.6f * boosted);
    }
}
} // namespace QuestProps
