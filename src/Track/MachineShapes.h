/************************************************************************
     File:        MachineShapes.h

     Comment:     What one works by hand on the old railway (HandWorks) as one
                  sees it and runs into it: levers, a capstan, a wheel, a bowl
                  of fire; the boom, the span, the gates and the signals they
                  move, with the lamps that come on one after another between;
                  what holds the cars in the yards, their points, and those
                  cars themselves.

                  Their shapes lie among the train's (TrainModel::vertices()),
                  and what is there to be seen is a list of its Parts: so all of
                  it is in the shadows and the reflections as the train is.
                  boxes() is the same for PlayerController::setBoxes().

                  No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <array>
#include <vector>

#include "ShapeSmith.h"
#include "TrainModel.h"
#include "Utilities/Pnt3f.H"
#include "WorkPlaces.h"

class HandWorks;

namespace MachineShapes
{
// The shapes, after those of the train (TrainModel.cpp does this).
void make(std::vector<TrainModel::Vertex> &vertices);

// A piece of one of the special cars, about the middle of its frame.
struct Piece
{
    Shape::Range range;
    int material = 0;
    float glow = 0.0f;
    bool cutout = false;
};
const std::vector<Piece> &car(int kind); // HandWorks::CarKind

struct State
{
    const HandWorks *works = nullptr;
    std::array<float, WorkPlaces::YARDS> points = {}; // how far over the levers are, 0 to 1
    float time = 0.0f;
    Pnt3f eye; // what is far from there is left out
};
void parts(const State &state, std::vector<TrainModel::Part> &out);
// Always as many, and in the same order: one that is not there is far away.
void boxes(const State &state, std::vector<TrainModel::CarBox> &out);

// Where the lamps are that say what has been done, from the machine to what it
// moves; they come on in this order.
const std::vector<Pnt3f> &lamps(int work);
} // namespace MachineShapes
