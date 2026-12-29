/************************************************************************
     File:        TourStory.cpp

     Comment:     The light that leads the train and the dragon's return. See
                  TourStory.h. Everything is worked out from the cue, so a seek
                  shows the same picture as playing up to it.

*************************************************************************/

#include <algorithm>
#include <cmath>

#include "TourStory.h"
#include "GrandTour.h"
#include "MatrixMath.h"
#include "SeaLife.h"
#include "TourShow.h"

namespace TourShow
{

using GrandTour::ridePoint;
using Sea::Life;
using Sea::Surface;

namespace
{
struct Line
{
    float cue;
    float seconds; // on screen, or 0: until the show ends
    const char *text;
    int colour; // a StoryColour, or -1: white
};

// Plain ASCII: the pixel font has nothing else.
constexpr Line lines[] = {
    {0.8f, 5.5f, "One small light lit the way home.", -1},
    {15.5f, 5, "The mountain gave it stillness.", kSnow},
    {32.75f, 4.5f, "The fire gave it courage.", kEmber},
    {41.25f, 4.5f, "Then it learned to be afraid.", -1},
    {57.6f, 5, "The falling petals taught it to let go.", kPetal},
    {81.2f, 5.5f, "The deep sang to it, and it was not alone.", kSea},
    {94.05f, 2.3f, "In the darkest place, it went out.", -1},
    {95.85f, 5.5f, "And all it had been given shone back.", kGem},
    {105.2f, 5, "It brought every colour home,", -1},
    {113.0f, 4.6f, "even the shadow it once feared.", -1},
    {118.3f, 0, "One small light can fill a whole sky.", kSnow},
};

float seconds(float t)
{
    return static_cast<float>(elapsedAt(t));
}

// Real seconds since a cue, negative before it.
float since(float t, float cue)
{
    return static_cast<float>(elapsedAt(t) - elapsedAt(cue));
}

ScenePoint mix(const ScenePoint &a, const ScenePoint &b, float k)
{
    return {a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k};
}

// A point `distance` along the rail ahead of the front car, `left` of it and
// `up`. By distance and not by time, so the light keeps its place in the
// picture whether the train crawls or dives.
ScenePoint besideRail(float t, float distance, float left, float up)
{
    constexpr float step = 0.02f;
    float u = position(t);
    float p[3], q[3];
    ridePoint(u, 3, p);
    float length = 0;
    // (the steps are bounded only so that no distance can loop for ever)
    for (int i = 0;; ++i)
    {
        u += step;
        ridePoint(u, 3, q);
        length = std::hypot(q[0] - p[0], q[1] - p[1], q[2] - p[2]);
        if (length >= distance || i == 400)
            break;
        distance -= length;
        std::copy_n(q, 3, p);
    }
    const float along = std::clamp(distance / std::max(length, 1e-4f), 0.f, 1.f);
    const float dx = q[0] - p[0], dz = q[2] - p[2];
    const float flat = std::max(std::hypot(dx, dz), 1e-4f);
    return {p[0] + dx * along + left * dz / flat, p[1] + (q[1] - p[1]) * along + up,
            p[2] + dz * along - left * dx / flat};
}

// The colours leave the light for the rockets they go up in: the first four
// shells are one of each, in the order of StoryColour. The first leaves just
// before the light is out of the water.
constexpr float emberFlight = 1.5f; // real seconds from the light to the launch

float departure(int colour)
{
    return static_cast<float>(advance(0, elapsedAt(tourShell(colour).time - 1) - emberFlight));
}

// Does the light still carry this gift? The snow's colour stays with it.
bool carries(const Gift &gift, float t)
{
    return t >= gift.cue && (gift.colour == kSnow || t < departure(gift.colour));
}

float strength(float t)
{
    float power = 0.1f;
    for (const Gift &gift : gifts)
        power += 0.18f * fade(since(t, gift.cue), 0, 0.5f);
    return power * (1 - 0.62f * storyFear(t)) * (1 - 0.93f * storyDark(t));
}

// The dragon comes in over the water from behind the train and crosses the bay
// towards the fireworks.
constexpr float dragonBack = 109.6f;
constexpr ScenePoint bayRoute[4] = {
    {-178, 66, -505}, {-120, 38, -440}, {-20, 32, -385}, {62, 68, -292}};

ScenePoint bayPoint(float k)
{
    const float j = 1 - k;
    ScenePoint p{};
    for (size_t a = 0; a < 3; ++a)
        p[a] = j * j * j * bayRoute[0][a] + 3 * j * j * k * bayRoute[1][a] +
               3 * j * k * k * bayRoute[2][a] + k * k * k * bayRoute[3][a];
    return p;
}

// Keep the dragon gliding through the curtain. The guide shares its path
// until bayLight steers it to the last shell at the fixed lightHome cue.
float bayProgress(float t)
{
    return std::clamp(since(t, dragonBack) / since(duration, dragonBack), 0.f, 1.f);
}

// The light's flight once it leaves the rail: out ahead of the dragon, then up
// into the place where the last star opens.
ScenePoint bayLight(float t)
{
    const float k = bayProgress(t);
    const ScenePoint at = bayPoint(k), next = bayPoint(k + 0.01f);
    const float dx = next[0] - at[0], dy = next[1] - at[1], dz = next[2] - at[2];
    const float lead = 44 / std::hypot(dx, dy, dz);
    const float s = seconds(t);
    const ScenePoint ahead = {at[0] + dx * lead + 2 * sinf(1.9f * s),
                              at[1] + dy * lead + 5 + 2 * sinf(2.7f * s), at[2] + dz * lead};
    const Shell last = tourShell(shellCount - 1);
    return mix(ahead, {last.x, last.y, last.z}, fade(t, lightRises, lightHome));
}

// A turning cube with three thin bars through it, so it glints like a star
// from any side.
void spark(Life &life, const ScenePoint &p, float r, float turn, const int colour[3], float glow)
{
    life.push();
    life.translate(p[0], p[1], p[2]);
    life.rotate(turn, 0.3f, 1, 0.2f);
    life.colour(colour[0], colour[1], colour[2]);
    life.glow = glow;
    life.box(-r, -r, -r, r, r, r);
    const float arm = 2.1f * r, thin = 0.3f * r;
    life.box(-arm, -thin, -thin, arm, thin, thin);
    life.box(-thin, -arm, -thin, thin, arm, thin);
    life.box(-thin, -thin, -arm, thin, thin, arm);
    life.pop();
}

void mote(Life &life, const ScenePoint &p, float r, const int colour[3], float glow)
{
    life.colour(colour[0], colour[1], colour[2]);
    life.glow = glow;
    life.box(p[0] - r, p[1] - r, p[2] - r, p[0] + r, p[1] + r, p[2] + r);
}

// Where a gift comes from.
ScenePoint giver(const Gift &gift, float t)
{
    switch (gift.colour)
    {
    case kEmber:
        return {135, 74, 150}; // the lava lake
    case kSea:
        return {-152, -17, 476 + (t - 81.2f) * 15}; // the whale (tourWhale)
    case kPetal:
        return besideRail(gift.cue, 30, 9, 19); // the canopy
    case kGem:
        return besideRail(gift.cue, 24, -6, 2); // a geode on the wall
    default:
        return besideRail(gift.cue, 34, 13, 7); // the snow wall
    }
}

// A shell of sparks opens round the light and is gone within a second.
void flare(Life &life, float t, float age, float size, int count, const int *colours, int kinds)
{
    if (age < 0 || age > 0.8f)
        return;
    const ScenePoint light = storyLight(t);
    const float reach = 2.8f * size * (1 - expf(-5 * age));
    const float r = (0.08f + 0.08f * size) * (1 - fade(age, 0.15f, 0.8f));
    for (int i = 0; i < count; ++i)
    {
        const float f = static_cast<float>(i);
        const float h = (2 * f + 1) / static_cast<float>(count) - 1;
        const float d = sqrtf(1 - h * h);
        const ScenePoint p = {light[0] + reach * d * cosf(2.39996f * f), light[1] + reach * h,
                              light[2] + reach * d * sinf(2.39996f * f)};
        mote(life, p, r, storyColours[colours[i % kinds]], 1.6f);
    }
}

// A handful of motes leaves the giver and arrives at the light, which flares.
void giveColour(Life &life, const Gift &gift, float t)
{
    // The crystals are behind the seam: nothing comes from them before it breaks.
    const float journey = gift.colour == kGem ? since(gift.cue, lightBack) : 1.3f;
    const float age = since(t, gift.cue);
    if (age < -journey || age > 0.8f)
        return;
    const int *colour = storyColours[gift.colour];
    const ScenePoint light = storyLight(t);
    if (age < 0)
    {
        const ScenePoint from = giver(gift, t);
        for (int i = 0; i < 22; ++i)
        {
            const float f = static_cast<float>(i);
            // Each leaves a little after the one before; all are there by the cue.
            const float k = (age + journey) / journey * 1.45f - 0.45f * f / 21;
            if (k <= 0 || k >= 1)
                continue;
            const float flown = k * k * (3 - 2 * k);
            ScenePoint p = mix(from, light, flown);
            const float loose = 3.2f * (1 - flown) * sinf(3.1416f * k);
            p[0] += loose * cosf(2.4f * f + 5 * k);
            p[1] += loose * sinf(2.4f * f + 5 * k) + 5 * sinf(3.1416f * k);
            p[2] += loose * sinf(4.1f * f);
            mote(life, p, 0.12f + 0.05f * static_cast<float>(i % 3), colour, 1.4f);
        }
        return;
    }
    const int own = gift.colour;
    flare(life, t, age, 0.65f, 14, &own, 1);
}

// One colour crosses the bay to the rocket that carries it up.
void sendColour(Life &life, int colour, float t)
{
    const float age = since(t, departure(colour));
    if (age < 0 || age > emberFlight + 0.2f)
        return;
    const Shell shell = tourShell(colour);
    const ScenePoint from = storyLight(departure(colour)), to = {shell.x, 6, shell.z};
    for (int i = 0; i < 12; ++i)
    {
        const float k = (age - 0.018f * static_cast<float>(i)) / emberFlight;
        if (k < 0 || k > 1)
            continue;
        ScenePoint p = mix(from, to, k * k * (1.6f - 0.6f * k));
        p[1] += 24 * sinf(3.1416f * k);
        // Grow with the distance, to stay a spark and not vanish over the bay.
        const float r = (0.2f + 0.75f * k) * (1 - 0.075f * static_cast<float>(i));
        mote(life, p, r, storyColours[colour], 2.2f * r / (0.2f + 0.75f * k));
    }
}
} // namespace

float storyFear(float t)
{
    return fade(t, 39.8f, 40.9f) - fade(t, 43.4f, 45.4f);
}

float storyDark(float t)
{
    return fade(t, 93.3f, lightOut + 0.25f) - fade(t, lightBack, lightBack + 0.12f);
}

Caption storyCaption(float t)
{
    Caption shown;
    if (t < 0)
        return shown;
    for (const Line &line : lines)
    {
        const float age = since(t, line.cue);
        if (age <= 0 || (line.seconds > 0 && age >= line.seconds))
            continue;
        shown.text = line.text;
        shown.strength = fade(age, 0, 0.5f) *
                         (line.seconds > 0 ? 1 - fade(age, line.seconds - 0.6f, line.seconds) : 1);
        // Half way to white, to stay readable on any ground.
        for (int k = 0; k < 3; ++k)
            shown.colour[k] = static_cast<unsigned char>(
                line.colour < 0 ? 255 : (storyColours[line.colour][k] + 255) / 2);
    }
    return shown;
}

ScenePoint storyLight(float t, float lag)
{
    const float away = fade(t, 111, 114.5f);
    ScenePoint bay{};
    if (away > 0)
        bay = bayLight(static_cast<float>(advance(t, -0.35 * lag)));
    if (away >= 1)
        return bay;
    const float s = seconds(t) - lag;
    const float fear = storyFear(t), dark = storyDark(t), rise = fade(s, 0.2f, 3);
    // After the opening, drift to one side and stay below the scenery.
    // It still ducks away from the dragon and sinks when the light goes out.
    const float calm = 1 - (std::max)(fear, dark);
    // Emerge above the first pair of plates, then lead the moving rail front.
    const float side = fade(t, 5, 8);
    const float weave = 2.1f * sinf(0.83f * s) + 0.7f * sinf(2.1f * s);
    const float left = rise * calm * (2.45f * side + (1 - 0.88f * side) * weave) + 2.4f * fear;
    const float up = 2.0f + 2.4f * rise + calm * (0.3f * sinf(1.7f * s) - 1.35f * side) -
                     2.2f * fear - 2.4f * dark;
    const float distance = 11.5f + 5.5f * rise - 7 * fear - 4 * dark - 5.5f * lag;
    const ScenePoint rail = besideRail(t, distance, left, up);
    return away > 0 ? mix(rail, bay, away) : rail;
}

void tourLight(Life &life, float t)
{
    life.surface = Surface::Skin;
    for (const Gift &gift : gifts)
        giveColour(life, gift, t);
    // Out of the dark, everything it was given so far comes back at once.
    constexpr int given[] = {kSnow, kEmber, kPetal, kSea};
    flare(life, t, since(t, lightBack), 2, 60, given, 4);
    for (int colour = 0; colour < kSnow; ++colour)
        sendColour(life, colour, t);
    const float born = fade(seconds(t), 0.1f, 1.2f);
    const float home = 1 - fade(t, lightHome - 0.1f, lightHome);
    if (born <= 0 || home <= 0)
    {
        life.glow = 0;
        return;
    }
    const float power = strength(t) * born * home, dark = storyDark(t), s = seconds(t);
    // Out over the bay it is far away: larger, to be the same light to the eye.
    const float bay = fade(t, 111, 115);
    const float size = 0.44f + 0.32f * (1 - fade(t, 1, 6)) + 3.1f * bay;
    const ScenePoint at = storyLight(t);
    const float flicker = 1 + 0.04f * sinf(3 * s);
    // A dull cinder is left of it in the dark.
    constexpr int warm[3] = {255, 226, 150}, cinder[3] = {96, 88, 84};
    int core[3];
    for (int k = 0; k < 3; ++k)
        core[k] = warm[k] + static_cast<int>(static_cast<float>(cinder[k] - warm[k]) * dark);
    spark(life, at, size * (0.15f + 0.36f * power) * flicker * born * home, 70 * s, core,
          0.06f + (0.44f + 0.28f * power + 0.5f * bay) * (1 - dark));
    int held = 0;
    for (int i = 0; i < giftCount; ++i)
    {
        const Gift &gift = gifts[i];
        if (carries(gift, t))
        {
            // The gifts circle it, each on its own tilt and in its own place,
            // whichever of the others are still there.
            const float place = static_cast<float>(i);
            const float a = 2.2f * s + 1.2566f * place;
            const float reach = size * (0.75f + 0.55f * power);
            const ScenePoint p = {at[0] + reach * cosf(a),
                                  at[1] + 0.5f * reach * sinf(a + 1.9f * place),
                                  at[2] + reach * sinf(a)};
            const float r = size * 0.15f * (1 - 0.95f * dark) * born * home;
            mote(life, p, r, storyColours[gift.colour], 0.72f * (1 - dark));
            ++held;
        }
    }
    // Keep a short ribbon even after collecting all five colours.
    const int ribbon = 3 + held;
    for (int i = 1; i <= ribbon && dark < 1; ++i)
    {
        const float k = static_cast<float>(i) / static_cast<float>(ribbon + 1);
        const float lag = 0.075f * static_cast<float>(i);
        if (lag > s)
            break;
        const int *colour = warm;
        int band = held == 0 ? -1 : (i - 1) * held / ribbon;
        for (const Gift &gift : gifts)
            if (band >= 0 && carries(gift, t) && band-- == 0)
                colour = storyColours[gift.colour];
        mote(life, storyLight(t, lag),
             size * 0.15f * (1 - 0.75f * k) * (0.5f + power) * (1 - dark) * born * home, colour,
             0.45f * (1 - 0.6f * k));
    }
    life.glow = 0;
}

void tourDragonReturns(Life &life, float t)
{
    if (t < dragonBack)
        return;
    // flyDragon() flies a line of its own from the arch. Take the steady part of
    // it, with slow strokes, and carry the animal along the bay instead.
    std::vector<OceanWorld::Box> parts;
    Life still(parts);
    still.atlas = life.atlas;
    still.surface = Surface::Scales;
    flyDragon(still, 6 + 0.52f * since(t, dragonBack), true);
    // The first box is the chest, which turns about the middle of the back.
    const float *chest = parts.front().model;
    const float k = bayProgress(t);
    const ScenePoint at = bayPoint(k), next = bayPoint(k + 0.01f);
    const float dx = next[0] - at[0], dy = next[1] - at[1], dz = next[2] - at[2];
    constexpr float degrees = 57.29578f;
    // It leaves the arch 10 degrees off its own -Z (flyDragon's turn).
    const float yaw = degrees * atan2f(-dx, -dz) + 10.03f;
    life.push();
    life.translate(at[0], at[1], at[2]);
    life.rotate(yaw, 0, 1, 0);
    life.rotate(0.5f * degrees * atan2f(dy, std::hypot(dx, dz)), 1, 0, 0);
    life.rotate(9 * (fade(k, 0.1f, 0.5f) - fade(k, 0.75f, 1)), 0, 0, -1);
    life.translate(-chest[12], -chest[13], -chest[14]);
    for (OceanWorld::Box &part : parts)
    {
        float placed[16];
        multiply(life.matrix, part.model, placed);
        std::copy_n(placed, 16, part.model);
        life.out.push_back(part);
    }
    life.pop();
}

} // namespace TourShow
