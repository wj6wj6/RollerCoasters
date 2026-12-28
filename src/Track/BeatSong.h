/************************************************************************
     File:        BeatSong.h

     Comment:     The Beat Coaster's song: its notes, which are what the
                  player presses, how loud each part of it is, and its sound,
                  worked out from the time alone as the Auto Ride's is
                  (TourAudio.h). No device is needed.

*************************************************************************/
#pragma once

#include <cstdint>
#include <vector>

namespace BeatSong
{
constexpr float kBeat = 0.5f, kBar = 2.0f; // seconds
constexpr int kBars = 38;                  // the first only counts in
constexpr float kLength = kBar * kBars;

struct Note
{
    float at = 0.0f; // seconds
    int key = 0;     // 0 left, 1 right: which way the tune goes
    int pitch = 0;   // 69 is the A of 440 Hz
};
const std::vector<Note> &notes();
// 0 to 1: the quiet parts and the loud ones, eased between.
float loud(float seconds);
// TourAudio::frames stereo samples from there on.
void render(double seconds, std::int16_t *output);
} // namespace BeatSong
