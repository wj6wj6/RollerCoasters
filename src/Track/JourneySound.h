/************************************************************************
     File:        JourneySound.h

     Comment:     What Light the Archipelago sounds like, worked out as it
                  plays: the wheels, the wind and the engine by the train's speed, a tune
                  of which only single notes are left while it is dark, more
                  of them the brighter the train's light burns, and all of it
                  once the lighthouse is lit. TourAudio::Player plays it.
                  What the train does is heard from where it is (State's
                  distance): softer, duller and to the side of whoever walks
                  away from it.

                  Rain is heard only while it rains (State's rain): at none
                  there is not a sound of it. The sea's wind is a breath under
                  the music, and the fire of an engine that stands a whisper
                  for who is right beside it.

                  The expedition's music has six layers instead: a lone piano,
                  and an instrument for each traveler on the train
                  (setAboard()). Each comes and goes slowly, one by one: the
                  opening ride empties the train, the journey fills it again.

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
    // From where one hears it (the camera) to the train, in units: all that is
    // the train's gets softer and duller with it, and is gone from 320 on.
    float distance = 0.0f;
    float pan = 0.0f;    // where the train is: -1 left, 1 right
    bool riding = true;  // the air rushes by, too
    bool inside = false; // in the cabin: less hiss, more of its weight
    float rain = 0.0f;   // Expedition::Weather's, as it falls here; up to kDry: silence
};
constexpr float kDry = 0.01f;       // of State::rain
constexpr float kFireHeard = 15.0f; // units: further off nothing is heard of a fire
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
    Clank,  // iron under one's hands
    Gate,   // something heavy that moves, and comes to rest
    Couple, // two cars meet
    Blaze,  // a fire takes hold
    Toll,   // the great bell, by hand: heard all over a town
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
