/************************************************************************
     File:        TourStory.h

     Comment:     The story the Auto Ride tells, "bringing the light home": a
                  small light leads the train and is given a colour at five
                  places. The dragon frightens it, the deep puts it out, the
                  gifts light it again, and the same five colours are the
                  fireworks over the bay. What the light is given, when, and
                  the lines that say so are here for the scenes (TourStory.cpp),
                  the fireworks (TourSparks.cpp), the sound (TourScore.cpp) and
                  the captions (TrainWindow). Times are TourShow.h's cues.

*************************************************************************/
#pragma once

#include "TourScenes.h"

namespace TourShow
{

// The colours of the fireworks, and so of the gifts.
enum StoryColour
{
    kEmber, // from the volcano
    kSea,   // from the whale
    kPetal, // from the cherry grove
    kGem,   // from the crystals in the tunnel
    kSnow,  // from the mountain
    kStoryColours
};
constexpr int storyColours[kStoryColours][3] = {
    {255, 151, 38}, {47, 232, 255}, {255, 52, 139}, {166, 101, 255}, {255, 250, 211}};

// In the order the ride meets them: when the light has the colour.
struct Gift
{
    float cue;
    StoryColour colour;
};
constexpr Gift gifts[] = {
    {15.6f, kSnow}, {33.0f, kEmber}, {57.9f, kPetal}, {81.7f, kSea}, {96.2f, kGem}};
constexpr int giftCount = static_cast<int>(sizeof(gifts) / sizeof(gifts[0]));

// The squid's eye closes and the light goes out; the train breaks the seam
// and it comes back.
constexpr float lightOut = 93.95f, lightBack = 95.74f;
// The light leaves the dragon and climbs, and its five notes play.
constexpr float lightRises = 116.6f;
// The light becomes the last star (the fireworks' last shell).
constexpr float lightHome = 119.32f;

// How afraid the light is of the dragon, and how much of it has gone out: 0..1.
float storyFear(float t);
float storyDark(float t);

// The line under the picture at a cue. `text` is null when there is none;
// `strength` fades it in and out, `colour` is the gift's (white for the others).
struct Caption
{
    const char *text = nullptr;
    float strength = 0;
    unsigned char colour[3] = {255, 255, 255};
};
Caption storyCaption(float t);

// Where the light is, `lag` real seconds behind its nose (its ribbon).
ScenePoint storyLight(float t, float lag = 0);

// The light, its ribbon, the gifts on their way to it and the colours it
// sends to the fireworks.
void tourLight(Sea::Life &life, float t);

// The dragon again, over the bay, this time following the light.
void tourDragonReturns(Sea::Life &life, float t);

} // namespace TourShow
