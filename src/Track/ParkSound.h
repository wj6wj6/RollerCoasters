/************************************************************************
     File:        ParkSound.h

     Comment:     What My Theme Park sounds like, worked out from numbers as
                  the Auto Ride's sound is (TourAudio.h): the wheels as fast
                  as the train is, the lift's chain, the riders' cries, and
                  short sounds for what happens. set() and play() are called
                  by the game, render() by the thread that plays it.

*************************************************************************/
#pragma once

#include <cstdint>

namespace ParkSound
{
enum class Sound
{
    None,
    Click, // picked in the shop
    Build,
    Coins,
    Pop,
    Cry, // of the riders, as the train falls
    Job, // done
    Star
};
// How fast the train is, how near one is to it (0 to 1), on the chain?
void set(float speed, float loud, bool chain);
void play(Sound sound);
// TourAudio::frames stereo samples from there on.
void render(double seconds, std::int16_t *output);
} // namespace ParkSound
