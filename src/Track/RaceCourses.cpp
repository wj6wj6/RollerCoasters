/************************************************************************
     File:        RaceCourses.cpp

     Comment:     The five courses of Coaster Race (RaceTrack::course), each
                  about something else: hills, one great drop, long sweeping
                  bends, rails over and under each other, and the whole
                  Grand Tour. tests/RaceCheck.cpp drives round them all.

*************************************************************************/

#include <math.h>

#include "GrandTour.h"
#include "RaceTrack.h"
#include "TrackRun.h"
#include "CanyonShape.h"

namespace
{
using Element = RaceTrack::Element;
using Kind = RaceTrack::Element::Kind;

// Gold, silver and bronze: what a good player, one who gets it and a slow one
// take (tests/RaceCheck.cpp plays as each).
void setMedals(RaceTrack::Course &c, float gold, float silver, float bronze)
{
    c.medals[0] = gold;
    c.medals[1] = silver;
    c.medals[2] = bronze;
}

// Round the flat island and out over its sea: hills, and wide bends.
void greenHills(RaceTrack::Course &c)
{
    c.name = "Green Hills";
    c.look = RaceTrack::Look::Hills;
    setMedals(c, 54.5f, 58.0f, 64.0f);
    c.about = "Hills round the island";
    c.world = WorldKind::Flat;
    c.hour = 10.0f;
    c.laps = 3;
    c.start = 1.5f;
    const float points[][3] = {
        {-70, 10, -150}, {-25, 10, -150}, {20, 10, -150},   {65, 12, -148},  {105, 22, -135},
        {128, 30, -104}, {118, 22, -68},  {88, 12, -44},    {62, 10, -10},   {78, 16, 28},
        {118, 26, 40},   {150, 34, 62},   {152, 28, 100},   {122, 14, 128},  {80, 9, 132},
        {40, 16, 116},   {8, 28, 96},     {-30, 30, 104},   {-66, 16, 126},  {-106, 10, 130},
        {-138, 16, 104}, {-132, 28, 64},  {-98, 32, 40},    {-76, 22, 8},    {-92, 12, -30},
        {-130, 10, -52}, {-152, 14, -88}, {-140, 12, -128}, {-108, 10, -148}};
    for (const auto &p : points)
        c.points.push_back(Pnt3f(p[0], p[1], p[2]));
}

// Over the open sea: a long way up, all of it down at once, then a loop,
// hills smaller and smaller, and a roll.
void bigDrop(RaceTrack::Course &c)
{
    c.name = "The Big Drop";
    c.look = RaceTrack::Look::Sea;
    setMedals(c, 44.2f, 46.5f, 51.0f);
    c.about = "One long drop, then a loop";
    c.world = WorldKind::Flat;
    c.hour = 7.2f;
    c.laps = 2;
    c.start = 0.6f;
    const float points[][3] = {{-150, 12, -112}, {-105, 12, -112}, {-60, 16, -112}, {-15, 34, -112},
                               {30, 62, -112},   {75, 92, -110},   {118, 114, -98}, {146, 122, -62},
                               {150, 112, -26},  {150, 62, 0},     {150, 14, 24},   {150, 9, 60},
                               {140, 10, 100},   {108, 11, 128},   {62, 11, 134},   {18, 11, 134},
                               {-26, 11, 134},   {-70, 12, 134},   {-110, 38, 134}, {-150, 46, 126},
                               {-178, 26, 100},  {-172, 12, 64},   {-138, 14, 44},  {-100, 30, 42},
                               {-62, 36, 30},    {-46, 24, -4},    {-68, 12, -36},  {-110, 14, -44},
                               {-154, 22, -46},  {-186, 16, -70},  {-184, 12, -102}};
    for (const auto &p : points)
        c.points.push_back(Pnt3f(p[0] + GameProps::kRingX, p[1], p[2] + GameProps::kRingZ));
    c.elements.push_back({Kind::Loop, 14.2f, 2.2f, 19.0f});
}

// Along Coaster Canyon's floor, round the mesa: wide bends one after another.
void redCanyon(RaceTrack::Course &c)
{
    c.name = "Red Canyon";
    c.look = RaceTrack::Look::Canyon;
    setMedals(c, 51.2f, 53.5f, 57.0f);
    c.about = "Long bends between the rocks";
    c.world = WorldKind::Canyon;
    c.hour = 17.3f;
    c.laps = 2;
    c.start = 0.5f;
    // the way through the ridges, and on the open floor at two of the
    // stations a turn round a helix, up, to dive from
    constexpr float kEach = 0.2f, kRound = 40.0f, kUp = 24.0f;
    constexpr int kFirst = 10, kSecond = 25;
    for (int i = 0; i < 30; ++i)
    {
        if (i == kFirst + 1 || i == kSecond + 1) // (the helix goes that far)
            continue;
        const float along = 6.0f + kEach * static_cast<float>(i);
        // (low and in the middle through the gates, half way from station to station)
        const bool gate = i % 5 == 2 || i % 5 == 3;
        const float weave = gate ? 0.0f : (i % 5 == 1 ? 3.0f : -3.0f), over = gate ? 1.0f : 5.0f;
        const Pnt3f at = TrackRun::route(along, weave, over);
        c.points.push_back(at);
        if (i != kFirst && i != kSecond)
            continue;
        const Pnt3f next = TrackRun::route(along + 0.02f, weave, over);
        Pnt3f ahead(next.x - at.x, 0.0f, next.z - at.z);
        ahead.normalize();
        const Pnt3f left(ahead.z, 0.0f, -ahead.x);
        for (int k = 1; k <= 9; ++k)
        {
            const float a = 6.2831853f * static_cast<float>(k) / 9.0f;
            const float x = kRound * (1.0f - cosf(a)),
                        z = kRound * sinf(a) + 4.0f * static_cast<float>(k);
            c.points.push_back(Pnt3f(at.x + left.x * x + ahead.x * z,
                                     at.y + kUp * static_cast<float>(k) / 9.0f,
                                     at.z + left.z * x + ahead.z * z));
        }
    }
}

// A knot over the sea at night: three times over itself, and rolls between.
void neonKnot(RaceTrack::Course &c)
{
    c.name = "Neon Knot";
    c.look = RaceTrack::Look::Neon;
    setMedals(c, 55.3f, 58.0f, 63.0f);
    c.about = "Rolls over and under itself";
    c.world = WorldKind::Flat;
    c.hour = 22.5f;
    c.laps = 3;
    c.start = 1.7f;
    constexpr int kPoints = 36;
    for (int i = 0; i < kPoints; ++i)
    {
        const float t = 6.2831853f * static_cast<float>(i) / kPoints;
        c.points.push_back(Pnt3f(GameProps::kRingX + 52.0f * (sinf(t) + 2.0f * sinf(2.0f * t)),
                                 34.0f - 22.0f * sinf(3.0f * t),
                                 GameProps::kRingZ + 52.0f * (cosf(t) - 2.0f * cosf(2.0f * t))));
    }
    for (int i = 0; i < 3; ++i)
        c.elements.push_back({Kind::Twist, 34.8f - 12.0f * static_cast<float>(i), 2.4f, 1.0f});
}

void grandTour(RaceTrack::Course &c)
{
    c.name = "Grand Tour";
    c.look = RaceTrack::Look::Tour;
    setMedals(c, 58.0f, 61.0f, 67.0f);
    c.about = "Reef, mountain, volcano, home";
    c.world = WorldKind::GrandTour;
    c.hour = 15.0f;
    c.laps = 1;
    c.start = 17.0f;
    c.finish = 62.4f;
    c.laneGap = 2.9f;
    c.bankMost = 26.0f;
    c.grip = 0.65f;
    for (int i = 0; i < GrandTour::kDemoCount; ++i)
        c.points.push_back(Pnt3f(GrandTour::trackPoint(i, 0), GrandTour::trackPoint(i, 1),
                                 GrandTour::trackPoint(i, 2)));
}
} // namespace

RaceTrack::Course RaceTrack::course(int which)
{
    Course c;
    switch (which)
    {
    case 0:
        greenHills(c);
        break;
    case 1:
        bigDrop(c);
        break;
    case 2:
        redCanyon(c);
        break;
    case 3:
        neonKnot(c);
        break;
    default:
        grandTour(c);
        break;
    }
    return c;
}

RaceTrack::Course RaceTrack::own(const CTrack &track, WorldKind world, float hour)
{
    Course c;
    c.name = "My Track";
    c.about = "The track you came in with";
    c.world = world;
    c.hour = hour;
    c.laneGap = 2.9f;
    c.bankMost = 26.0f;
    for (const ControlPoint &p : track.points)
        c.points.push_back(p.pos);
    return c;
}
