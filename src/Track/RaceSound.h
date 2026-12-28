/************************************************************************
     File:        RaceSound.h

     Comment:     What Coaster Race sounds like, worked out as it plays: the
                  wheels on the rails and the wind, the faster the louder;
                  the chain's clatter up a hill; the turbo gathering and going
                  off; the count, the crash and a tune under it all. The game
                  says how the ride goes (set(), ring()), the sound's own
                  thread asks for it (render(), for TourAudio::Player). No
                  device is needed.

*************************************************************************/
#pragma once

#include <cstdint>

namespace RaceSound
{
struct State
{
    float speed = 0.0f, slope = 0.0f;
    float strain = 0.0f; // over 1 the wheels screech
    float charge = 0.0f, turbo = 0.0f;
    bool riding = false; // is a race on?
};
enum class Bell
{
    Count, // 3, 2, 1
    Go,
    Perfect,
    Good,
    Crash,
    Won,
    Lost,
    Kinds
};
void set(const State &state);
void ring(Bell bell);
// TourAudio::frames stereo samples.
void render(double seconds, std::int16_t *output);
} // namespace RaceSound
