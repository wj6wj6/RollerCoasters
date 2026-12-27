/************************************************************************
     File:        GameProps.h

     Comment:     What the mini games (MiniGames.h) put into the scene, as
                  boxes drawn with the train (TrainModel::setProps): carts,
                  people, the dragon, the whale, arrows, targets, the bits
                  that fly about, and what a park is furnished with.

*************************************************************************/
#pragma once

#include <vector>

#include "TrainModel.h"
#include "Utilities/Pnt3f.H"

namespace GameProps
{
using TrainModel::Prop;

struct Colour
{
    unsigned char r = 255, g = 255, b = 255;
};

// Where a thing stands and which way it faces: unit axes, forward ahead.
struct Frame
{
    Pnt3f at;
    Pnt3f side = Pnt3f(1.0f, 0.0f, 0.0f), up = Pnt3f(0.0f, 1.0f, 0.0f),
          forward = Pnt3f(0.0f, 0.0f, 1.0f);

    Pnt3f point(float x, float y, float z) const; // of the frame, in the world
    Frame moved(float x, float y, float z) const;
    // turned round its own up, side or forward axis, in degrees
    Frame turned(float degrees) const;
    Frame pitched(float degrees) const;
    Frame rolled(float degrees) const;
};
// Upright at `at`, facing along (x, z).
Frame facing(const Pnt3f &at, float x, float z);

Prop paint(const Colour &colour, float glow = 0.0f, int material = 0);
// A box with its middle at (x, y, z) of the frame.
void box(std::vector<Prop> &out, const Prop &paint, const Frame &frame, float x, float y, float z,
         float width, float height, float depth);

// A cart on rails, its wheels at the frame, with its rider.
// The boxes from the `first` on, so many times as large, about a point.
void enlarge(std::vector<Prop> &boxes, size_t first, const Pnt3f &about, float times);
void cart(std::vector<Prop> &out, const Frame &frame, const Colour &body, const Colour &shirt);
// Somebody standing there; arms from 0 (down) to 1 (up).
void person(std::vector<Prop> &out, const Frame &frame, const Colour &shirt, float arms);
// `hurt` 0 to 1: how red it flashes.
void dragon(std::vector<Prop> &out, const Frame &frame, float time, float hurt);
void whale(std::vector<Prop> &out, const Frame &frame, float time);
// A board of rings to shoot at, facing along the frame.
enum class Board
{
    Plain,
    Moving,
    Gold
};
void target(std::vector<Prop> &out, const Frame &frame, float radius, Board board);
void arrow(std::vector<Prop> &out, const Pnt3f &tip, const Pnt3f &way);
// `count` bits thrown from a point `age` seconds ago; nothing after `life`.
void burst(std::vector<Prop> &out, const Pnt3f &from, float age, float life, int count, float speed,
           float size, int seed, const Colour *colours, int colourCount, float glow);

// A park's things, standing on the ground at the frame.
enum class Thing
{
    Tree,
    Flowers,
    Lamp,
    Stall,
    Fountain,
    Wheel,
    Count
};
void thing(std::vector<Prop> &out, Thing which, const Frame &frame, float time);
} // namespace GameProps
