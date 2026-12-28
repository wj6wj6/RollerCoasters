// The Auto Ride's story (TourStory.h): the light, its gifts and the captions.
#include "TourStory.h"
#include "GrandTour.h"
#include "SeaBuild.h"
#include "SeaLife.h"
#include "TourShow.h"
#include "Ui/PixelFont.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
using Boxes = std::vector<OceanWorld::Box>;

int failed(const char *what, float t)
{
    std::printf("%s at cue %.2f\n", what, t);
    return 1;
}

Boxes light(float t)
{
    Boxes boxes;
    Sea::Life life(boxes);
    TourShow::tourLight(life, t);
    return boxes;
}

Boxes dragon(float t)
{
    Boxes boxes;
    Sea::Life life(boxes);
    TourShow::tourDragonReturns(life, t);
    return boxes;
}

bool shows(const Boxes &boxes, int colour)
{
    const int *c = TourShow::storyColours[colour];
    for (const auto &box : boxes)
        if (box.glow > 0.5f && box.colour[0] == c[0] && box.colour[1] == c[1] &&
            box.colour[2] == c[2])
            return true;
    return false;
}

float apart(const TourShow::ScenePoint &a, const float b[3])
{
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

float cueAfter(float cue, double seconds)
{
    return static_cast<float>(TourShow::advance(cue, seconds));
}

int captions()
{
    using TourShow::storyCaption;
    if (storyCaption(-1).text || storyCaption(0).text)
        return failed("a caption before the ride", 0);
    std::string last;
    int lines = 0;
    float strength = 0;
    const double lap = TourShow::elapsedAt(TourShow::duration);
    for (int frame = 0; frame < static_cast<int>(lap * 60); ++frame)
    {
        const float t = cueAfter(0, frame / 60.0);
        const auto line = storyCaption(t);
        const std::string text = line.text ? line.text : "";
        // One line at a time: each fades out before the next fades in.
        if (std::fabs(line.strength - strength) > 0.1f)
            return failed("a caption jumps", t);
        strength = line.strength;
        if (text != last && !text.empty())
        {
            ++lines;
            for (char c : text)
                if (c < ' ' || c > '~')
                    return failed("a character the font does not have", t);
            // The smallest interface is 320 units wide (ui::Gui::autoScale).
            if (ui::PixelFont::textWidth(text) + 12 > 320)
                return failed("a caption too wide", t);
        }
        last = text;
    }
    // The last line stays with the picture the show stops on.
    const auto end = storyCaption(TourShow::duration);
    if (lines != 11 || !end.text || last != end.text || end.strength < 1)
        return failed("captions missing", TourShow::duration);
    return 0;
}

int gifts()
{
    using namespace TourShow;
    for (const Gift &gift : TourShow::gifts)
    {
        if (shows(light(cueAfter(gift.cue, -2)), gift.colour))
            return failed("a gift before its time", gift.cue);
        if (!shows(light(cueAfter(gift.cue, 1)), gift.colour))
            return failed("a gift is not kept", gift.cue);
    }
    // Out: nothing shines. Back: everything it was given does.
    for (float t : {94.4f, 95.f, 95.6f, 94.4f})
        for (const auto &box : light(t))
            if (box.glow > 0.5f)
                return failed("the light is not out", t);
    for (int colour = 0; colour < kStoryColours; ++colour)
    {
        if (!shows(light(97), colour))
            return failed("a colour does not come back", 97);
        // Four go up in the first fireworks, the snow's stays for the last star.
        if (shows(light(110.6f), colour) != (colour == kSnow))
            return failed("a colour is not given to the fireworks", 110.6f);
    }
    // Each colour reaches the foot of the first rocket of that colour as it starts.
    for (int k = 0; k < kSnow; ++k)
    {
        const Shell shell = tourShell(k);
        const float pad[3] = {shell.x, 6, shell.z};
        bool there = false;
        for (const auto &box : light(cueAfter(shell.time - 1, -0.02)))
        {
            const int *c = storyColours[k];
            there =
                there || (box.colour[0] == c[0] && box.colour[1] == c[1] && box.colour[2] == c[2] &&
                          apart({box.lo[0], box.lo[1], box.lo[2]}, pad) < 12);
        }
        if (!there || shell.colour != k)
            return failed("a rocket goes up without its colour", shell.time);
    }
    // A gift that leaves must not move the others round the light.
    const auto orbit = [](int colour, float t) {
        const int *c = storyColours[colour];
        const ScenePoint centre = storyLight(t);
        ScenePoint offset{NAN, NAN, NAN}; // not found: no comparison holds
        for (const auto &box : light(t))
            if (box.glow > 0.5f && box.colour[0] == c[0] && box.colour[1] == c[1] &&
                box.colour[2] == c[2])
                for (size_t axis = 0; axis < 3; ++axis)
                    offset[axis] = (box.lo[axis] + box.hi[axis]) / 2 - centre[axis];
        return offset;
    };
    for (int colour : {static_cast<int>(kGem), static_cast<int>(kSnow)})
    {
        // (the crystals' colour is the last of the four to leave, at 106.8)
        const float until = colour == kGem ? 106.7f : 110.f;
        ScenePoint before = orbit(colour, 102);
        for (int frame = 1;; ++frame)
        {
            const float t = cueAfter(102, frame / 60.0);
            if (t > until)
                break;
            const ScenePoint now = orbit(colour, t);
            if (!(apart(now, before.data()) < 0.1f))
                return failed("a gift jumps round the light", t);
            before = now;
        }
    }
    const Shell star = tourShell(shellCount - 1);
    const float centre[3] = {star.x, star.y, star.z};
    if (star.time != lightHome || star.colour != kSnow ||
        apart(storyLight(lightHome), centre) > 0.01f || !light(lightHome).empty())
        return failed("the light does not become the last star", lightHome);
    return 0;
}

int flight(const Sea::Grid &sea)
{
    using namespace TourShow;
    float start[3];
    railPoint(0, start);
    if (!(apart(storyLight(0), start) < 13 && apart(storyLight(0), start) > 10))
        return failed("the light misses the first sleepers", 0);
    ScenePoint before = storyLight(0);
    const double lap = elapsedAt(duration);
    for (int frame = 1; frame < static_cast<int>(lap * 60); ++frame)
    {
        const float t = cueAfter(0, frame / 60.0);
        if (t >= lightHome)
            break;
        const ScenePoint at = storyLight(t);
        // Never more than a fast train and its own weaving, but for the last
        // rise across the bay.
        const float speed = 60 * apart(at, before.data());
        if (!(speed < (t < 111 ? 75.f : 150.f)))
        {
            std::printf("%.1f units a second\n", speed);
            return failed("the light jumps", t);
        }
        before = at;
        float train[3];
        railPoint(t, train);
        const float gap = apart(at, train);
        if (t < 111 && !(gap > 6 && gap < 24))
            return failed("the light leaves the train", t);
        // In the sea and its tunnel it keeps to the room carved for the ride.
        if (at[1] < 0 && sea.solid(Sea::blockOf(at[0]), Sea::blockOf(at[1]), Sea::blockOf(at[2])))
            return failed("the light is inside the rock", t);
    }
    // Between story beats the guide should be small and dim, even with
    // all the gifts. Leave the relighting flare and firework launches out.
    for (float t : {19.f, 64.f, 82.5f, 100.f})
    {
        const Boxes guide = light(t);
        if (guide.empty() || guide.size() > 4 + giftCount + (3 + giftCount))
            return failed("missing guide or long trail", t);
        for (const auto &box : guide)
            if (box.glow > 0.8f || box.hi[0] - box.lo[0] > 1.05f)
                return failed("guide overwhelms the view", t);
    }
    // The same picture however the show got there.
    const Boxes once = light(81.5f);
    light(20);
    const Boxes again = light(81.5f);
    if (once.size() != again.size())
        return failed("a seek changes the light", 81.5f);
    for (size_t i = 0; i < once.size(); ++i)
        if (std::memcmp(once[i].model, again[i].model, sizeof(once[i].model)) != 0 ||
            std::memcmp(once[i].lo, again[i].lo, sizeof(once[i].lo)) != 0 ||
            once[i].glow != again[i].glow)
            return failed("a seek changes the light", 81.5f);
    return 0;
}

int dragonReturns()
{
    using namespace TourShow;
    if (!dragon(100).empty() || dragon(118).empty())
        return failed("the dragon's return", 118);
    float last[3]{};
    for (int frame = 0; frame < 420; ++frame)
    {
        const float t = cueAfter(112.5f, frame / 60.0);
        if (t >= duration)
            break;
        const Boxes boxes = dragon(t);
        const float *chest = boxes.front().model;
        float train[3], step = 0, ahead = 0;
        railPoint(t, train);
        for (int axis = 0; axis < 3; ++axis)
        {
            const float moved = chest[12 + axis] - last[axis];
            step += moved * moved;
            ahead -= moved * chest[8 + axis]; // its nose is on local -Z
            last[axis] = chest[12 + axis];
        }
        step = std::sqrt(step);
        // Nose first, without jumps, over the water and clear of the train.
        if (frame > 0 && (!(step < 2) || !(ahead > 0.9f * step)))
            return failed("the dragon does not fly nose first", t);
        if (!(chest[13] > 25) ||
            std::hypot(chest[12] - train[0], chest[13] - train[1], chest[14] - train[2]) < 70)
            return failed("the dragon is too close", t);
        // The light leads it until it goes up to be the star.
        if (t > 114.6f && t < lightRises)
        {
            const ScenePoint at = storyLight(t);
            const float gap = apart(at, last);
            if (!(gap > 30 && gap < 60))
                return failed("the dragon does not follow the light", t);
        }
    }
    return 0;
}
} // namespace

int main()
{
    Sea::Grid sea;
    Sea::buildSeaBed(sea, GrandTour::sampleRide());
    if (captions() != 0 || gifts() != 0 || flight(sea) != 0 || dragonReturns() != 0)
        return 1;
    std::puts("The light, its gifts, the captions and the dragon's return passed");
    return 0;
}
