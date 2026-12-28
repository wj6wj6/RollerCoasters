/************************************************************************
     File:        QuestProps.h

     Comment:     The boxes only Dragon Express has (QuestGame.h): what there
                  is to photograph, the stations, the signs over a fork and
                  what is in the way, the crystals, the front of the rider's
                  own car. The rest comes from GameProps.

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"
#include "QuestCourse.h"

namespace QuestProps
{
using GameProps::Frame;
using GameProps::Prop;

void subject(std::vector<Prop> &out, QuestCourse::Subject which, const Frame &frame, float time);
// Beside the rails at the frame, people on it; cheering at the ride's end.
void station(std::vector<Prop> &out, const Frame &frame, float time, bool cheering);
// Over the rails: a post on either side, a board for each way.
enum class Board
{
    Go,
    Stop,
    Bow,
    Camera,
    Speed
};
void gate(std::vector<Prop> &out, const Frame &frame, Board left, Board right, float time);
// Lies on the rails at the frame.
constexpr int kDangers = 3;
constexpr int kBurning = 3; // the dragon's own
void danger(std::vector<Prop> &out, int which, const Frame &frame, float time);
void crystal(std::vector<Prop> &out, const Frame &frame, float time);
void tnt(std::vector<Prop> &out, const Frame &frame, float radius, float time);
void fireball(std::vector<Prop> &out, const Frame &frame, float radius, float time);
// What the rider sees of the car round them.
void nose(std::vector<Prop> &out, const Frame &frame, float boosted, float time);
} // namespace QuestProps
