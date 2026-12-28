/************************************************************************
     File:        QuestSound.h

     Comment:     What Dragon Express sounds like, worked out from numbers:
                  a tune for each ride and one for its map, the wind that
                  grows with the speed, the lift's chain, and a sound for
                  everything that happens. TourAudio::Player plays render()
                  on a thread of its own; mood() and play() may be called
                  from the game's meanwhile.

*************************************************************************/
#pragma once

#include <cstdint>

#include "QuestGame.h"

namespace QuestSound
{
constexpr int kMap = QuestCourse::kStages; // the tune that is no ride's

struct Mood
{
    int tune = kMap;
    float speed = 0.0f; // 0 to 1
    bool chain = false; // it is pulled up a slope
    bool loud = false;  // the fight, or a boost: all the drums
};
void mood(const Mood &mood);
// `now`: the seconds the player is at; step: how high a hit sounds.
void play(QuestGame::Event event, double now, int step = 0);
void hush(); // no sound that has begun goes on

// TourAudio::frames stereo samples from there on.
void render(double seconds, std::int16_t *output);
} // namespace QuestSound
