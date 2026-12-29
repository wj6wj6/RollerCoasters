/************************************************************************
     File:        WorkPlaces.cpp

     Comment:     See WorkPlaces.h.

*************************************************************************/
#include "WorkPlaces.h"

#include <array>
#include <cmath>
#include <string>

#include "LandGrid.h"
#include "Realm.h"

namespace WorkPlaces
{
namespace
{
using Land::blockOf;
using Land::centerOf;
using Land::kBlock;

constexpr float kQuarter = 1.5707963f;

const RealmRails::Line &ring()
{
    return RealmRails::lines()[RealmRails::RING];
}

// The top of the bed the rails lie on (as RealmLand.cpp has its deck).
float bedTop(float y)
{
    return (floorf((y - Land::kCarveBelow) / kBlock - 0.5f) + 1.0f) * kBlock;
}

int stationNamed(const char *name)
{
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    for (size_t i = 0; i < all.size(); ++i)
        if (std::string(all[i].name) == name)
            return static_cast<int>(i);
    return 0;
}

// The first siding of its station: the loop on the side away from the town.
const RealmRails::Siding &loopOf(int station)
{
    for (const RealmRails::Siding &siding : RealmRails::sidings())
        if (siding.station == station)
            return siding;
    return RealmRails::sidings().front();
}

Obstacle shut(const char *name, int point, float before, float after)
{
    const Point at = RealmRails::at(ring(), point);
    const Point &a = ring().points[static_cast<size_t>(point) - 1];
    const Point &b = ring().points[static_cast<size_t>(point) + 1];
    const float length = std::hypot(b.x - a.x, b.z - a.z);
    return {name, point, at, (b.x - a.x) / length, (b.z - a.z) / length, before, after};
}

Spur layBeside(int station)
{
    Spur spur;
    spur.station = station;
    const RealmRails::Siding &loop = loopOf(station);
    spur.side = loop.side;
    const RealmRails::Line &line = ring();
    const int around = static_cast<int>(line.points.size()) - 3;
    const int middle = RealmRails::stations()[static_cast<size_t>(station)].point;
    // How far along a control point is; the points of the line there are all its
    // own, and beside it only as far as the siding is.
    const auto pointOf = [&](int k) {
        return line.points[static_cast<size_t>((middle + k - 1 + 2 * around) % around + 1)];
    };
    const auto alongOf = [&](int k) {
        float along = 0.0f;
        for (int i = 0; i != k; i += k > 0 ? 1 : -1)
        {
            const Point a = pointOf(i), b = pointOf(i + (k > 0 ? 1 : -1));
            along += std::hypot(b.x - a.x, b.z - a.z);
        }
        return k > 0 ? along : -along;
    };
    int first = 0, last = 0;
    while (alongOf(first) > -kTurnout)
        --first;
    while (alongOf(last) < kTurnout)
        ++last;
    // (the curve at a control point is that of the two beside it as well)
    --first;
    ++last;
    const auto numberOf = [&](int k) { return (middle + k - 1 + 2 * around) % around + 1; };
    spur.from = numberOf(first);
    spur.to = numberOf(last);
    for (int k = first - 1; k <= last + 1; ++k)
    {
        Point p = pointOf(k);
        const Point a = pointOf(k - 1), b = pointOf(k + 1);
        const float length = std::hypot(b.x - a.x, b.z - a.z);
        float side = 0.0f;
        if (RealmRails::sidingAt(loop, alongOf(k), side))
        {
            p.x -= (b.z - a.z) / length * side;
            p.z += (b.x - a.x) / length * side;
        }
        spur.points.push_back(p);
    }
    return spur;
}
} // namespace

float groundTop(float x, float z)
{
    std::vector<int> rails;
    RealmRails::samplesNear(x, z, 0.1f, rails);
    return floorf(Realm::shape(x, z, rails).height / kBlock + 1.0f) * kBlock;
}

const Obstacle &obstacle(int work)
{
    static const std::array<Obstacle, OBSTACLES> all = {
        shut("The Brook Signal", 54, 11.0f, 11.0f), shut("The Swing Bridge", 106, 50.0f, 46.0f),
        shut("The Sea Gate", 179, 13.0f, 13.0f), shut("The Harbour Box", 225, 14.0f, 14.0f),
        shut("The Beacon Gate", 386, 14.0f, 14.0f)};
    return all[static_cast<size_t>(work)];
}

Point signalAt(int work, bool back)
{
    const Obstacle &o = obstacle(work);
    // (a little beyond where it stops, so that whoever drives has it before them)
    const float off = back ? o.after - 7.0f : -(o.before - 7.0f);
    const float side = back ? -4.6f : 4.6f;
    const float x = o.at.x + o.wayX * off - o.wayZ * side,
                z = o.at.z + o.wayZ * off + o.wayX * side;
    return {x, bedTop(o.at.y), z};
}

const Span &span()
{
    static const Span one = [] {
        const Point a = RealmRails::at(ring(), 103), b = RealmRails::at(ring(), 109);
        return Span{103,
                    109,
                    {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f},
                    atan2f(b.z - a.z, b.x - a.x),
                    0.5f * std::hypot(b.x - a.x, b.z - a.z)};
    }();
    return one;
}

const Box &harbourBox()
{
    static const Box one = [] {
        const int station = stationNamed("Tide Harbour");
        const RealmRails::Station &s = RealmRails::stations()[static_cast<size_t>(station)];
        const float town = static_cast<float>(s.town);
        const Point p = RealmRails::placeBeside(station, 65.0f, 0.0f);
        const Point t =
            RealmRails::placeBeside(station, 65.0f, town * (RealmRails::halfWidth(s, town) + 3.0f));
        const int over = static_cast<int>(lroundf(bedTop(p.y) / kBlock)) + 1;
        return Box{blockOf(p.x), blockOf(p.z), over + 9, blockOf(t.x), blockOf(p.z), over};
    }();
    return one;
}

const Crag &crag()
{
    static const Crag one = [] {
        constexpr float kX = -1662.0f, kZ = -1634.0f;
        const int foot = static_cast<int>(lroundf(groundTop(kX, kZ) / kBlock));
        return Crag{blockOf(kX), blockOf(kZ), foot, 62};
    }();
    return one;
}

const std::vector<Point> &beacons()
{
    static const std::vector<Point> all = [] {
        // on posts of their own, each in sight of the one before
        const Obstacle &gate = obstacle(BEACON_GATE);
        const Crag &top = crag();
        std::vector<Point> out;
        for (const float t : {0.36f, 0.66f, 0.94f})
        {
            const float x = centerOf(top.x) + (gate.at.x + 9.0f - centerOf(top.x)) * t,
                        z = centerOf(top.z) + (gate.at.z + 9.0f - centerOf(top.z)) * t;
            const float bx = centerOf(blockOf(x)), bz = centerOf(blockOf(z));
            out.push_back({bx, groundTop(bx, bz), bz});
        }
        return out;
    }();
    return all;
}

const Control &control(int work)
{
    static const std::array<Control, WORKS> all = [] {
        std::array<Control, WORKS> out{};
        {
            const Extent cabin = extentOf(BROOK_SIGNAL);
            const float x = centerOf(blockOf(cabin.x)), z = centerOf(blockOf(cabin.z));
            out[BROOK_SIGNAL] = {{x, groundTop(x, z) + 3.0f * kBlock, z + 3.4f}, kQuarter};
        }
        {
            const Span &s = span();
            out[SWING_BRIDGE] = {{s.middle.x + 6.4f, kPierTop, s.middle.z + 6.4f},
                                 -1.5f * kQuarter};
        }
        {
            const Extent house = extentOf(SEA_GATE);
            const float x = centerOf(blockOf(house.x)), z = centerOf(blockOf(house.z));
            out[SEA_GATE] = {{x, groundTop(x, z) + kBlock, z - 1.6f}, -kQuarter};
        }
        {
            const Box &box = harbourBox();
            out[HARBOUR_BOX] = {
                {centerOf(box.x), static_cast<float>(box.floor) * kBlock, centerOf(box.z) - 3.6f},
                -kQuarter};
        }
        {
            const Crag &top = crag();
            const Obstacle &gate = obstacle(BEACON_GATE);
            const float x = centerOf(top.x), z = centerOf(top.z);
            out[BEACON_GATE] = {{x, static_cast<float>(top.floor) * kBlock, z},
                                atan2f(gate.at.z - z, gate.at.x - x)};
        }
        for (int yard = 0; yard < YARDS; ++yard)
        {
            // before the car, on the side it leaves to
            const Point at = onSpur(yard, kStands + (yard == HARBOUR_YARD ? 11.4f : 8.6f)),
                        back = onSpur(yard, kStands);
            out[static_cast<size_t>(GLIMMER_CAR + yard)] = {{at.x, bedTop(at.y), at.z},
                                                            atan2f(back.z - at.z, back.x - at.x)};
        }
        return out;
    }();
    return all[static_cast<size_t>(work)];
}

const Spur &spur(int yard)
{
    static const std::array<Spur, YARDS> all = {layBeside(stationNamed("Glimmer Central")),
                                                layBeside(stationNamed("Tide Harbour")),
                                                layBeside(stationNamed("Misty Springs"))};
    return all[static_cast<size_t>(yard)];
}

int spurOf(int station)
{
    for (int yard = 0; yard < YARDS; ++yard)
        if (spur(yard).station == station)
            return yard;
    return -1;
}

Point onSpur(int yard, float along)
{
    const Spur &s = spur(yard);
    float side = 0.0f;
    RealmRails::sidingAt(loopOf(s.station), along, side);
    return RealmRails::placeBeside(s.station, along, side);
}

bool besideSpur(int station, float along, float side, float &off)
{
    if (spurOf(station) < 0)
        return false;
    float middle = 0.0f;
    if (!RealmRails::sidingAt(loopOf(station), along, middle))
        return false;
    off = side - middle;
    return true;
}

int gateBeyond(int yard)
{
    return yard == HARBOUR_YARD ? HARBOUR_BOX : yard == SPRINGS_YARD ? BEACON_GATE : -1;
}

const Control &pointsLever(int yard)
{
    static const std::array<Control, YARDS> all = [] {
        std::array<Control, YARDS> out{};
        for (int i = 0; i < YARDS; ++i)
        {
            const Point on = onSpur(i, 106.0f), next = onSpur(i, 109.0f);
            const float way = atan2f(next.z - on.z, next.x - on.x);
            // (on the side away from the line; one looks across the rails)
            const float right = spur(i).side > 0.0f ? 1.0f : -1.0f;
            out[static_cast<size_t>(i)] = {
                {on.x - sinf(way) * 4.1f * right, bedTop(on.y), on.z + cosf(way) * 4.1f * right},
                way - right * kQuarter};
        }
        return out;
    }();
    return all[static_cast<size_t>(yard)];
}

Extent extentOf(int work)
{
    switch (work)
    {
    case BROOK_SIGNAL: {
        const Obstacle &o = obstacle(BROOK_SIGNAL);
        return {o.at.x - o.wayZ * 19.0f + o.wayX * 6.0f, o.at.z + o.wayX * 19.0f + o.wayZ * 6.0f, 8,
                18};
    }
    case SWING_BRIDGE:
        return {span().middle.x, span().middle.z, 8, 8};
    case SEA_GATE:
        return {-1701.0f, 21.0f, 7, 22};
    case BEACON_GATE:
        return {centerOf(crag().x), centerOf(crag().z), 24, 44};
    case BROOK_LANE: {
        const Obstacle &o = obstacle(BROOK_SIGNAL);
        return {o.at.x - o.wayX * 42.0f, o.at.z - o.wayZ * 42.0f, 20, 6};
    }
    default: // (the harbour's is built with its station)
        return {0.0f, 0.0f, 0, 0};
    }
}

const char *placesStamp()
{
    return __DATE__ " " __TIME__;
}
} // namespace WorkPlaces
