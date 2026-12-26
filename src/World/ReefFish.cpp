/************************************************************************
     File:        ReefFish.cpp

     Comment:     Where each fish of the reefs swims. See ReefFish.h.

*************************************************************************/

#include <algorithm>
#include <array>
#include <math.h>
#include <vector>

#include "ReefFish.h"
#include "CaveLayout.h"
#include "GrandTour.h"
#include "PixelArt.h"
#include "SeaBuild.h"
#include "SeaGrid.h"
#include "SeaLife.h"

namespace Sea
{

using GrandTour::kLandStart;
using GrandTour::ridePoint;
using GrandTour::sampleRide;
using PixelArt::hash;

namespace
{
// A fish on the reef (seaLife()), swimming alone its own way round the
// reef: a long closed path that wanders about (Reef::path), so it takes a
// minute or more to come round again.
// The path is kept as points one step apart along it (kStep), each with
// the height to swim at and the room to either side, worked out once from
// the reef (findReef()), so the fish glide along it at an even pace and
// rise and sink gently, whatever the reef does under them.
const float kStep = 1.0f; // units along a path between its points, about
// No higher than a block under the surface do the reef's fish swim (the
// middle of a fish): just under it they look as if they could not dive.
const float kFishCeiling = kWaterLevel - 5.0f;
// How far to either side of its way a fish sways, at most (units).
const float kFishSway = 0.5f;
} // namespace

float unit(int a, int b, unsigned int seed)
{
    return static_cast<float>(hash(a, b, seed) % 1000u) * 0.001f;
}

namespace
{
// How far along its path a fish is at time t (units): the pace rises
// and falls a little (0.7 .. 1.3 times the average), so a fish hurries
// and slows without darting.
float fishAlong(const ReefFish &fish, float t)
{
    return fish.start + fish.speed * (t + 0.6f * sinf(0.5f * t + fish.phase * 3.0f));
}

// A Catmull-Rom spline's value between b and c (t from 0 to 1).
float catmullRom(float a, float b, float c, float d, float t)
{
    const float t2 = t * t, t3 = t2 * t;
    return 0.5f * (2.0f * b + (c - a) * t + (2.0f * a - 5.0f * b + 4.0f * c - d) * t2 +
                   (3.0f * b - a - 3.0f * c + d) * t3);
}

// The point `along` units round a fish's path: x, z, the height and the
// room to the sides, smoothly between its evenly spaced points.
void fishWay(const Reef &reef, const ReefFish &fish, float along, float out[4])
{
    const int n = fish.points;
    float at = along / fish.length * static_cast<float>(n);
    at -= floorf(at / static_cast<float>(n)) * static_cast<float>(n);
    const int k = (std::min)(static_cast<int>(at), n - 1);
    const float t = at - static_cast<float>(k);
    const std::array<float, 4> *w = &reef.path[static_cast<size_t>(fish.first)];
    const std::array<float, 4> &p0 = w[(k + n - 1) % n], &p1 = w[k], &p2 = w[(k + 1) % n],
                               &p3 = w[(k + 2) % n];
    for (int c = 0; c < 4; ++c)
        out[c] = catmullRom(p0[c], p1[c], p2[c], p3[c], t);
}
} // namespace

float fishAt(const Reef &reef, const ReefFish &fish, float time, float out[3])
{
    const float along = fishAlong(fish, time);
    // its place on the way, and the way's direction there (over a few
    // strides, so a bend does not swing the fish about)
    float way[4], back[4], front[4];
    fishWay(reef, fish, along, way);
    fishWay(reef, fish, along - 2.0f, back);
    fishWay(reef, fish, along + 2.0f, front);
    float tx = front[0] - back[0], tz = front[1] - back[1];
    const float t = sqrtf(tx * tx + tz * tz);
    tx = t > 1.0e-4f ? tx / t : 0.0f;
    tz = t > 1.0e-4f ? tz / t : 1.0f;
    const float room = fminf(fmaxf(way[3], 0.0f), 1.0f);
    const float own = fish.phase * 5.0f;
    const float side = kFishSway * room *
                       (0.7f * sinf(time * 0.23f + own) + 0.3f * sinf(time * 0.61f + own * 1.7f));
    out[0] = way[0] - tz * side;
    out[2] = way[1] + tx * side;
    const float bob = 0.5f * sinf(along * 0.11f + fish.phase) + 0.3f * sinf(along * 0.29f + own);
    out[1] = fminf(way[2] + bob * room, kFishCeiling);
    return along;
}

namespace
{
// A fish's path from its waypoints, as Reef::path keeps it: the spline
// through them (Catmull-Rom, by the length of each leg), its corners
// rounded off and cut into even steps, so the pace along it is even; at each point
// the height to swim at (hover over the reef under it, and clear of the
// highest reef anywhere the fish might be, as far as it sways to
// either side, rising and sinking no steeper than 1 in 3 so the fish see
// a coral head coming and ease over it) and the room to the sides (less
// where even that height would break the surface, changing slowly).
std::vector<std::array<float, 4>> fishPath(const Reef &reef, const ReefFish &fish,
                                           const std::vector<std::array<float, 3>> &way,
                                           float length, float &evenLength)
{
    const int legs = static_cast<int>(way.size());
    auto onWay = [&](float along, float out[2]) {
        int lo = 0, hi = legs;
        while (hi - lo > 1)
        {
            const int mid = (lo + hi) / 2;
            (way[static_cast<size_t>(mid)][2] <= along ? lo : hi) = mid;
        }
        const std::array<float, 3> &p0 = way[static_cast<size_t>((lo + legs - 1) % legs)],
                                   &p1 = way[static_cast<size_t>(lo)],
                                   &p2 = way[static_cast<size_t>((lo + 1) % legs)],
                                   &p3 = way[static_cast<size_t>((lo + 2) % legs)];
        const float end = lo + 1 < legs ? p2[2] : length;
        const float t = (along - p1[2]) / fmaxf(end - p1[2], 1.0e-3f);
        for (int k = 0; k < 2; ++k)
            out[k] = catmullRom(p0[k], p1[k], p2[k], p3[k], t);
    };
    // A closed line cut into even steps about kStep long (its length in
    // `arc`).
    auto evenly = [](const std::vector<std::array<float, 2>> &line, float &arc) {
        const size_t m = line.size();
        std::vector<float> at(m + 1, 0.0f);
        for (size_t k = 0; k < m; ++k)
        {
            const std::array<float, 2> &a = line[k], &b = line[(k + 1) % m];
            at[k + 1] =
                at[k] + sqrtf((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]));
        }
        arc = at[m];
        const int n = (std::max)(24, static_cast<int>(arc / kStep + 0.5f));
        std::vector<std::array<float, 2>> out(static_cast<size_t>(n));
        size_t f = 0;
        for (int k = 0; k < n; ++k)
        {
            const float s = static_cast<float>(k) * arc / static_cast<float>(n);
            while (f + 1 < m && at[f + 1] <= s)
                ++f;
            const std::array<float, 2> &a = line[f], &b = line[(f + 1) % m];
            const float span = at[f + 1] - at[f];
            const float t = span > 1.0e-4f ? (s - at[f]) / span : 0.0f;
            out[static_cast<size_t>(k)] = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t};
        }
        return out;
    };
    // the spline every quarter unit, in even steps
    std::vector<std::array<float, 2>> fine;
    for (float along = 0.0f; along < length; along += 0.25f)
    {
        float p[2];
        onWay(along, p);
        fine.push_back({p[0], p[1]});
    }
    float arc = 0.0f;
    std::vector<std::array<float, 2>> line = evenly(fine, arc);
    // its corners rounded off (a waypoint may turn sharply, even back on
    // itself, where the reef boxed the walk in): averaged with its
    // neighbours again and again, so no bend is tighter than a few
    // units round, then in even steps again
    for (int pass = 0; pass < 60; ++pass)
    {
        const std::vector<std::array<float, 2>> before = line;
        const size_t m = line.size();
        for (size_t k = 0; k < m; ++k)
            for (int c = 0; c < 2; ++c)
                line[k][static_cast<size_t>(c)] =
                    0.25f * before[(k + m - 1) % m][static_cast<size_t>(c)] +
                    0.5f * before[k][static_cast<size_t>(c)] +
                    0.25f * before[(k + 1) % m][static_cast<size_t>(c)];
    }
    line = evenly(line, arc);
    const int n = static_cast<int>(line.size());
    const float step = arc / static_cast<float>(n);
    evenLength = arc;
    std::vector<std::array<float, 4>> path(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k)
        path[static_cast<size_t>(k)] = {line[static_cast<size_t>(k)][0],
                                        line[static_cast<size_t>(k)][1], 0.0f, 1.0f};
    // the highest reef under the way and round it, as far out as the
    // fish goes (its sway, and a fish length)
    const float reach = kFishSway + 1.2f;
    std::vector<float> wanted(static_cast<size_t>(n)), side(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k)
    {
        const std::array<float, 4> &p = path[static_cast<size_t>(k)];
        float around = reef.floorAt(p[0], p[1]);
        for (int r = 0; r < 12; ++r)
        {
            const float a = static_cast<float>(r) * 0.5236f;
            const float ring = r % 2 == 0 ? reach : reach * 0.5f;
            around = fmaxf(around, reef.floorAt(p[0] + cosf(a) * ring, p[1] + sinf(a) * ring));
        }
        side[static_cast<size_t>(k)] = around;
        // hover over what is under it; 1.7 over the highest round it (0.9
        // for a fish's half height, the rest for the smoothing below)
        wanted[static_cast<size_t>(k)] =
            fmaxf(reef.floorAt(p[0], p[1]) + fish.hover, around + 1.7f);
    }
    // no steeper than 1 in 3, going round the loop twice each way
    const float slope = step / 3.0f;
    std::vector<float> y = wanted;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int k = 0; k < 2 * n; ++k)
        {
            const size_t c = static_cast<size_t>(k % n), b = static_cast<size_t>((k + n - 1) % n);
            y[c] = fmaxf(y[c], y[b] - slope);
        }
        for (int k = 2 * n - 1; k >= 0; --k)
        {
            const size_t c = static_cast<size_t>(k % n), a = static_cast<size_t>((k + 1) % n);
            y[c] = fmaxf(y[c], y[a] - slope);
        }
    }
    // rounded off (an average over five points: at most 0.7 lower than
    // the line it rounds, inside the 0.8 left for it above)
    for (int k = 0; k < n; ++k)
    {
        float sum = 0.0f;
        for (int d = -2; d <= 2; ++d)
            sum += y[static_cast<size_t>((k + d + n) % n)];
        path[static_cast<size_t>(k)][2] = fminf(sum / 5.0f, kFishCeiling);
    }
    // The room to the sides: none where the highest reef round it comes
    // within a fish's half height of the height it swims at (the surface
    // keeps it down), all of it a unit clear of that; easing in over a
    // few strides before such a place and out after it.
    std::vector<float> room(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k)
        room[static_cast<size_t>(k)] = fminf(
            fmaxf(path[static_cast<size_t>(k)][2] - 0.9f - side[static_cast<size_t>(k)], 0.0f),
            1.0f);
    const float ease = step / 16.0f;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int k = 0; k < 2 * n; ++k)
        {
            const size_t c = static_cast<size_t>(k % n), b = static_cast<size_t>((k + n - 1) % n);
            room[c] = fminf(room[c], room[b] + ease);
        }
        for (int k = 2 * n - 1; k >= 0; --k)
        {
            const size_t c = static_cast<size_t>(k % n), a = static_cast<size_t>((k + 1) % n);
            room[c] = fminf(room[c], room[a] + ease);
        }
    }
    for (int k = 0; k < n; ++k)
        path[static_cast<size_t>(k)][3] = room[static_cast<size_t>(k)];
    return path;
}

// The reef, built once from the sea as built (no OpenGL, the same for
// every renderer).
Reef findReef()
{
    Grid g;
    buildSeaBed(g, sampleRide());

    // For every column: how far it is from the underwater ride (across),
    // and the top of the room the train needs near it.
    const size_t columns = static_cast<size_t>(kSizeXZ * kSizeXZ);
    std::vector<float> away(columns, 1.0e9f), room(columns, -1.0e9f);
    const float sight = 100.0f, wide = 5.0f;
    for (int type = 1; type <= 3; ++type)
        for (float u = 0.0f; u <= static_cast<float>(kLandStart) + 1.0f; u += 1.0f / 64.0f)
        {
            float p[3];
            ridePoint(u, type, p);
            const float reach = type == 2 ? sight : wide;
            for (int bx = blockOf(p[0] - reach); bx <= blockOf(p[0] + reach); ++bx)
                for (int bz = blockOf(p[2] - reach); bz <= blockOf(p[2] + reach); ++bz)
                {
                    if (bx < -kHalf || bx >= kHalf || bz < -kHalf || bz >= kHalf)
                        continue;
                    const float dx = centerOf(bx) - p[0], dz = centerOf(bz) - p[2];
                    const float d = sqrtf(dx * dx + dz * dz);
                    const size_t c = Reef::at(bx, bz);
                    away[c] = fminf(away[c], d);
                    if (d < wide)
                        room[c] = fmaxf(room[c], p[1] + 4.0f);
                }
        }

    // What the fish keep over, column by column, then the highest of each
    // column and its neighbours.
    std::vector<float> top(columns);
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            const size_t c = Reef::at(bx, bz);
            top[c] = fmaxf(static_cast<float>(g.top(bx, bz) + 1) * kBlock, room[c]);
        }
    Reef reef;
    reef.cave = surveyCave(g);
    reef.floor.assign(columns, 0.0f);
    for (int bx = -kHalf; bx < kHalf; ++bx)
        for (int bz = -kHalf; bz < kHalf; ++bz)
        {
            float highest = -1.0e9f;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dz = -1; dz <= 1; ++dz)
                {
                    const int nx = (std::min)((std::max)(bx + dx, -kHalf), kHalf - 1);
                    const int nz = (std::min)((std::max)(bz + dz, -kHalf), kHalf - 1);
                    highest = fmaxf(highest, top[Reef::at(nx, nz)]);
                }
            reef.floor[Reef::at(bx, bz)] = highest;
        }

    // Can a fish go here? Water deep enough to swim over the reef at
    // least `hover` high and keep a block under the surface (kFishCeiling).
    auto open = [&](float x, float z, float hover) {
        const int bx = blockOf(x), bz = blockOf(z);
        if (bx < -kHalf + 2 || bx >= kHalf - 2 || bz < -kHalf + 2 || bz >= kHalf - 2)
            return false;
        return reef.floorAt(x, z) <= kFishCeiling - 0.7f - hover;
    };

    int tropicalTurn = 0;
    for (int bx = -kHalf; bx < kHalf; bx += 2)
        for (int bz = -kHalf; bz < kHalf; bz += 2)
        {
            const float x = centerOf(bx) + (unit(bx, bz, 651u) - 0.5f) * kBlock * 2.0f;
            const float z = centerOf(bz) + (unit(bx, bz, 652u) - 0.5f) * kBlock * 2.0f;
            const int cbx = blockOf(x), cbz = blockOf(z);
            if (cbx < -kHalf || cbx >= kHalf || cbz < -kHalf || cbz >= kHalf)
                continue;
            const int columnTop = g.top(cbx, cbz);
            if (columnTop >= -1)
                continue;
            const float d = away[Reef::at(cbx, cbz)];
            // denser near the ride, a few further off
            const float nearby = d < 40.0f ? 1.0f : d < 70.0f ? 0.6f : d < sight ? 0.2f : 0.03f;
            const bool coral = isCoral(g.get(cbx, columnTop, cbz));
            const bool reefy = coral || inReef(x, z);
            const float roll = unit(bx, bz, 653u);
            const float pick = unit(bx, bz, 655u);
            const float stretchOf = unit(bx, bz, 657u);
            float reachX = 0.0f; // how far from (x, z) its way goes, at most
            // what swims here and how many, each alone on its own way (fish
            // in schools, or following one another, looked unnatural): its
            // pace and its height over the reef somewhere in these ranges
            ReefFish kind{};
            int count = 0;
            bool tropical = false;
            float speedLo = 0.0f, speedRange = 0.0f, hoverLo = 0.0f, hoverRange = 0.0f;
            if (reefy && roll < (coral ? 0.55f : 0.3f) * nearby)
            {
                tropical = true;
                // tropical fish over the coral: one to five about here;
                // every variety in turn, so all of them are about
                // (bz steps by 2, so its low bit would always give four)
                count = pick < 0.45f  ? 1
                        : pick < 0.7f ? 2
                        : pick < 0.9f ? 3
                                      : 4 + static_cast<int>(unit(bx, bz, 662u) * 1.999f);
                reachX = 20.0f + stretchOf * 25.0f;
                speedLo = 2.0f;
                speedRange = 1.4f;
                hoverLo = 1.4f;
                hoverRange = 3.0f;
            }
            else if (reefy && roll > 0.97f && d < 70.0f)
            {
                kind.what = PUFFER_FISH;
                count = 1;
                reachX = 10.0f + stretchOf * 8.0f;
                speedLo = 0.9f;
                hoverLo = 1.2f;
                hoverRange = 1.5f;
            }
            else if (!reefy && roll < 0.14f * nearby && d > 8.0f)
            {
                // cod and salmon over the sand and the kelp, one to three
                // about here, so no stretch of the ride is without a fish
                kind.what = pick < 0.6f ? COD_FISH : SALMON_FISH;
                count = 1 + static_cast<int>(unit(bx, bz, 656u) * 2.999f);
                reachX = 30.0f + stretchOf * 25.0f;
                speedLo = 3.4f;
                speedRange = 1.4f;
                hoverLo = 3.0f;
                hoverRange = 4.0f;
            }
            else
                continue;
            for (int one = 0; one < count; ++one)
            {
                const int seed = (bx * 977 + bz) * 8 + one;
                ReefFish s = kind;
                if (tropical)
                    s.what = tropicalTurn % kTropicalCount;
                s.phase = unit(seed, 1, 654u) * 6.2832f;
                s.speed = speedLo + unit(seed, 2, 658u) * speedRange;
                s.hover = hoverLo + unit(seed, 3, 659u) * hoverRange;
                if (!open(x, z, s.hover))
                    continue;
                // Its way: a walk of waypoints a few fish lengths apart, each
                // turning a little left or right of the last, turning more
                // where the reef is too shallow ahead, and back towards (x, z)
                // when it has gone far; the last joins the first. So the way
                // wanders and crosses itself, and comes round again only
                // after a few minutes.
                const float reachZ = reachX * (0.6f + 0.8f * unit(seed, 0, 660u));
                std::vector<std::array<float, 3>> way;
                float px = x, pz = z, heading = s.phase;
                const int wanted = 48;
                way.push_back({px, pz, 0.0f});
                for (int k = 1; k < wanted; ++k)
                {
                    const float step = 6.0f + 6.0f * unit(seed, k, 671u);
                    const float ex = (px - x) / reachX, ez = (pz - z) / reachZ;
                    const float home = atan2f(z - pz, x - px);
                    float turn = (unit(seed, k, 672u) - 0.5f) * 1.6f;
                    if (ex * ex + ez * ez > 0.6f)
                    {
                        // far out: lean round towards the middle
                        float back = home - heading;
                        back -= 6.2832f * floorf((back + 3.1416f) / 6.2832f);
                        turn = 0.5f * turn + 0.6f * back;
                    }
                    bool moved = false;
                    for (int tries = 0; tries < 9 && !moved; ++tries)
                    {
                        // the turn it wanted, then more and more either way
                        const float swing = static_cast<float>((tries + 1) / 2) * 0.5f;
                        const float h = heading + turn + (tries % 2 == 0 ? swing : -swing);
                        // never more than about 100 degrees from the last step,
                        // so it does not double back
                        float bend = h - heading;
                        bend -= 6.2832f * floorf((bend + 3.1416f) / 6.2832f);
                        if (fabsf(bend) > 1.8f)
                            continue;
                        const float nx = px + cosf(h) * step, nz = pz + sinf(h) * step;
                        const float fx = (nx - x) / reachX, fz = (nz - z) / reachZ;
                        if (fx * fx + fz * fz <= 1.0f && open(nx, nz, s.hover) &&
                            open(0.5f * (px + nx), 0.5f * (pz + nz), s.hover))
                        {
                            heading = h;
                            px = nx;
                            pz = nz;
                            moved = true;
                        }
                    }
                    if (!moved)
                        break; // boxed in: its way ends here
                    way.push_back({px, pz, 0.0f});
                }
                // The whole way, the leg back to the start too, over water
                // deep enough (checked at every point of the even path); where
                // it is not, or the leg back is too short to turn smoothly
                // into, the way ends a waypoint sooner.
                bool clear = false;
                std::vector<std::array<float, 4>> path;
                while (!clear && way.size() >= 24)
                {
                    // the leg back: long enough, and not turning more than
                    // 120 degrees into it or out of it (rounded off after)
                    const std::array<float, 3> &end = way.back(), &before = way[way.size() - 2];
                    const float bx0 = end[0] - before[0], bz0 = end[1] - before[1];
                    const float cx = way[0][0] - end[0], cz = way[0][1] - end[1];
                    const float ax = way[1][0] - way[0][0], az = way[1][1] - way[0][1];
                    const float cl = sqrtf(cx * cx + cz * cz);
                    const bool sharp =
                        bx0 * cx + bz0 * cz < -0.5f * sqrtf(bx0 * bx0 + bz0 * bz0) * cl ||
                        cx * ax + cz * az < -0.5f * cl * sqrtf(ax * ax + az * az);
                    if (cl < 4.0f || sharp)
                    {
                        way.pop_back();
                        continue;
                    }
                    float along = 0.0f;
                    for (size_t k = 0; k < way.size(); ++k)
                    {
                        way[k][2] = along;
                        const std::array<float, 3> &next = way[(k + 1) % way.size()];
                        along += sqrtf((next[0] - way[k][0]) * (next[0] - way[k][0]) +
                                       (next[1] - way[k][1]) * (next[1] - way[k][1]));
                    }
                    path = fishPath(reef, s, way, along, s.length);
                    clear = true;
                    for (size_t k = 0; clear && k < path.size(); ++k)
                        clear = open(path[k][0], path[k][1], 0.9f);
                    if (!clear)
                        way.pop_back();
                }
                // not round again within a minute
                if (!clear || s.length < 60.0f * s.speed)
                    continue;
                s.first = static_cast<int>(reef.path.size());
                s.points = static_cast<int>(path.size());
                reef.path.insert(reef.path.end(), path.begin(), path.end());
                // where on its way it is at the start, so the fish that start
                // from the same place are not together then
                s.start = unit(seed, 4, 663u) * s.length;
                tropicalTurn += tropical ? 1 : 0;
                reef.fish.push_back(s);
            }
        }

    // Squid, each alone in the open water beside the ride (16 to 50 units
    // from it), well over the reef and the kelp and under the fish's
    // ceiling, here and there; between the ruins and the wreck, where it is
    // darkest, glow squid instead, a few more of them.
    for (int bx = -kHalf + 4; bx < kHalf - 4; bx += 5)
        for (int bz = -kHalf + 4; bz < kHalf - 4; bz += 5)
        {
            SquidSpot q{};
            q.x = centerOf(bx) + (unit(bx, bz, 681u) - 0.5f) * kBlock * 4.0f;
            q.z = centerOf(bz) + (unit(bx, bz, 682u) - 0.5f) * kBlock * 4.0f;
            const int cbx = blockOf(q.x), cbz = blockOf(q.z);
            const float d = away[Reef::at(cbx, cbz)];
            if (d < 16.0f || d > 50.0f)
                continue;
            // the first layout's region of the ruins and the wreck, scaled out
            q.glow = q.x > -122.0f * kScale && q.x < -34.0f * kScale && q.z > 168.0f * kScale &&
                     q.z < 208.0f * kScale;
            if (unit(bx, bz, 683u) > (q.glow ? 0.4f : 0.2f))
                continue;
            q.radius = 5.0f + 5.0f * unit(bx, bz, 684u);
            // the highest reef in its patch, a squid length past it, and no
            // nearer the ride than 12 anywhere in it
            float high = -1.0e9f;
            bool clear = true;
            for (int r = 0; r < 16 && clear; ++r)
            {
                const float a = static_cast<float>(r) * 0.3927f;
                for (float out : {0.0f, q.radius * 0.5f, q.radius - 4.0f, q.radius + 4.0f})
                {
                    const float px = q.x + cosf(a) * out, pz = q.z + sinf(a) * out;
                    const int pbx = blockOf(px), pbz = blockOf(pz);
                    if (pbx < -kHalf || pbx >= kHalf || pbz < -kHalf || pbz >= kHalf ||
                        away[Reef::at(pbx, pbz)] < 12.0f)
                        clear = false;
                    else
                        high = fmaxf(high, reef.floorAt(px, pz));
                }
            }
            q.y = fminf(high + 8.0f + 6.0f * unit(bx, bz, 685u), kFishCeiling - 3.0f);
            if (!clear || q.y < high + 7.0f)
                continue;
            q.phase = unit(bx, bz, 686u) * 6.2832f;
            q.id = static_cast<int>(reef.squid.size());
            reef.squid.push_back(q);
        }
    return reef;
}
} // namespace

const Reef &theReef()
{
    static const Reef reef = findReef();
    return reef;
}

} // namespace Sea
