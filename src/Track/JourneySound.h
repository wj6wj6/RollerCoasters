/************************************************************************
     File:        JourneySound.h

     Comment:     What Light the Archipelago sounds like, worked out as it
                  plays: the wheels, the wind and the engine by the train's speed, a tune
                  of which only single notes are left while it is dark, more
                  of them the brighter the train's light burns, and all of it
                  once the lighthouse is lit. TourAudio::Player plays it.

                  The expedition's music has six layers instead: a
                  lone piano, and an instrument for each traveler on the train
                  (setAboard()). Each comes and goes slowly, one by one: the
                  opening ride empties the train, the journey fills it again.
                  Rain follows the weather independently of those layers.

*************************************************************************/
#pragma once

#include <array>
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
    float rain = 0.0f;   // audible precipitation at the camera, 0 to 1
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
    Echo,   // three seconds of the opening ride's tune, from far away
    Ticket, // an old ticket, a stamp: into the album
    Clock,  // a town's great clock: something is whole again
    Kinds
};
// Any thread may call these; the one that plays takes what is there at the
// next block (render()), without waiting for anyone.
void start(); // a journey from its beginning: nothing rung yet, and no layers
void set(const State &state);
void ring(Bell bell);

// The layers. Each but the first belongs to one of Expedition::Traveler, in
// that order.
enum Stem
{
    PIANO,
    GUITAR,
    FLUTE, // and a breeze from the sea
    CELLO,
    BRASS,
    ENSEMBLE, // all of the strings, and voices
    STEMS
};
// Which travelers are on the train (a bit for each: Blueprints::mask()): their
// layers come in, the others go, in so many seconds. From the first call on
// the layers play, not the tune of the great lamps.
constexpr unsigned int kEverybody = (1u << (STEMS - 1)) - 1u;
void setAboard(unsigned int travelers, float seconds = 6.0f);
// One by itself, `weight` from 0 to 1.
void setStem(Stem stem, float weight, float seconds);
// Back to the tune of the great lamps.
void endLayers();
// How loud each is by now, as last played.
std::array<float, STEMS> stems();

// TourAudio::frames stereo samples.
void render(double seconds, std::int16_t *output);
} // namespace JourneySound
