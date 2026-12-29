/************************************************************************
     File:        JourneySound.h

     Comment:     What Light the Archipelago sounds like, worked out as it
                  plays: the wheels, the wind and the engine by the train's speed, a tune
                  of which only single notes are left while it is dark, more
                  of them the brighter the train's light burns, and all of it
                  once the lighthouse is lit. TourAudio::Player plays it.

*************************************************************************/
#pragma once

#include <cstdint>

namespace JourneySound
{
struct State
{
    float speed = 0.0f; // units a second
    float light = 0.0f; // the train's, 0 to 1
    bool lit = false;
    float steam = 0.0f;  // how hard the engine works, 0 to 1
    float grinds = 0.0f; // the wheels, 0 to 1
};
enum class Bell
{
    Laid,
    TakenAway,
    Refused,
    SeaLamp, // a small one on the way, each higher than the last
    Poured,  // the light starts to go over
    Lit,
    Joined, // the bridge is whole
    Points, // the fork is set
    Aboard, // someone gets on
    Found,  // a place with a name
    Isle,   // another island's shore
    Lever,  // moved a notch
    Rush,   // steam let go
    Whistle,
    Kinds
};
void start(); // a journey from its beginning: nothing rung yet
void set(const State &state);
void ring(Bell bell);
// TourAudio::frames stereo samples.
void render(double seconds, std::int16_t *output);
} // namespace JourneySound
