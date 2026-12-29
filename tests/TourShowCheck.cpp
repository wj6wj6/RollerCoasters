#include "Track.H"
#include "TrackRenderer.H"
#include "TourShow.h"
#include "TourStory.h"
#include "SeaLife.h"
#include "TourScenes.h"
#include "GrandTour.h"
#include "SeaBuild.h"
#include "WorldShape.h"
#include "OceanWorld.h"
#include <cmath>
#include <cstdio>
#include <vector>
int main()
{
    if (OceanWorld::demoTrack().size() != 62 * 3 || OceanWorld::landStart() != 24)
        return 1;
    if (TourShow::chaseWeight(21) != 0 || TourShow::chaseWeight(41) != 1 ||
        TourShow::chaseWeight(81) != 0 || TourShow::chaseWeight(95) != 0 ||
        TourShow::chaseWeight(118) != 1)
        return 1;
    // Check the finished grid after clearance for all three splines.
    {
        Sea::Grid sea;
        Sea::buildSeaBed(sea, GrandTour::sampleRide());
        for (float u : GrandTour::kExitGates)
        {
            float p[3], forward[3], left[3];
            GrandTour::ridePoint(u, 3, p);
            GrandTour::rideFrame(u, forward, left);
            for (float side : {-23.f, 23.f})
            {
                const int x = Sea::blockOf(p[0] + side * left[0]);
                const int z = Sea::blockOf(p[2] + side * left[2]);
                const int top = sea.top(x, z);
                if (top > 0 || sea.get(x, top, z) != Sea::LANTERN)
                    return 1;
                for (int j = top - 1; j >= Sea::kMinY; --j)
                {
                    const int b = sea.get(x, j, z);
                    if (b == Sea::AIR)
                        return 1;
                    if (b != Sea::PRISMARINE && b != Sea::DARK_PRISMARINE)
                        break;
                }
            }
        }
    }
    if (TourShow::framing(64).up < 0.19f || TourShow::framing(107).right < 0.38f)
        return 1;
    float last = TourShow::position(0);
    int wraps = 0;
    for (int frame = 1; frame <= 7200; ++frame)
    {
        float t = static_cast<float>(frame) / 60;
        const auto aim = TourShow::framing(t), prior = TourShow::framing(t - 1.f / 60);
        if (std::fabs(aim.right - prior.right) > 0.004f || std::fabs(aim.up - prior.up) > 0.003f)
            return 1;
        if ((t < 61.6f || (t >= 74.8f && t <= 104.5f) || t >= 117.3f) &&
            (aim.right != 0 || aim.up != 0))
            return 1;
        float w = TourShow::chaseWeight(t);
        if (!(w >= 0 && w <= 1 && std::fabs(w - TourShow::chaseWeight(t - 1.0f / 60)) < 0.016f))
            return 1;
        float u = TourShow::position(t);
        if (u < last - 31)
            ++wraps;
        float step = u - last + (u < last - 31 ? 62 : 0);
        if (!std::isfinite(u) || u < 0 || u >= 62 || step < -0.00002f || step > 0.04f ||
            TourShow::fov(t) < 70 || TourShow::fov(t) > 80)
        {
            std::printf("bad cue at frame %d\n", frame);
            return 1;
        }
        last = u;
    }
    if (wraps != 1 || last != TourShow::position(0) || TourShow::hour(80) > 16 ||
        TourShow::hour(110) < 18)
        return 1;
    // Compare one-second travel along the fixed B-spline in world units.
    const auto route = OceanWorld::demoTrack();
    CTrack track;
    track.points.clear();
    for (size_t i = 0; i < route.size(); i += 3)
        track.points.emplace_back(Pnt3f(route[i], route[i + 1], route[i + 2]));
    if (TourShow::awakening(-1) != 1 || TourShow::awakening(0) != 0 ||
        TourShow::awakening(2.75f) != 0.5f || TourShow::awakening(5.5f) != 1)
        return 1;
    for (bool adaptive : {false, true})
    {
        TrackMesh mesh;
        mesh.update(track, TRACK_SPLINE_BSPLINE, adaptive);
        std::vector<uint32_t> indices;
        int woodCount = 0;
        mesh.triangles(indices, woodCount);
        const auto &opening = mesh.opening();
        if (!opening.ranges(-1).empty() || !opening.ranges(6).empty() ||
            !opening.ranges(119).empty())
            return 1;
        for (float cue : {0.f, 2.2f, 4.f})
        {
            const auto ranges = opening.ranges(cue);
            if (ranges.empty() || ranges.front().vertex != 0 ||
                opening.ties.at(static_cast<size_t>(ranges.front().vertices / 24 - 1)).u <=
                    TourShow::position(cue))
                return 1;
            // Seeking away and back must give exactly the same rigid parts.
            (void)opening.ranges(cue + 1.f);
            const auto replay = opening.ranges(cue);
            if (ranges.size() != replay.size())
                return 1;
            int turning = 0;
            bool movingRail = false;
            for (size_t j = 0; j < ranges.size(); ++j)
            {
                const auto &a = ranges[j];
                const auto &b = replay[j];
                if (a.vertex != b.vertex || a.indices != b.indices || a.x != b.x || a.y != b.y ||
                    a.z != b.z || a.yaw != b.yaw || a.size != b.size ||
                    !(a.size > 0 && a.size <= 1))
                    return 1;
                if (!a.iron && a.yaw != 0)
                    ++turning;
                movingRail |= a.strip && a.yaw != 0;
            }
            if (cue == 0 && (turning < 10 || !movingRail))
                return 1;
            bool left = false, right = false;
            for (const auto &part : ranges)
            {
                if (part.vertex < 0 || part.index < 0 ||
                    static_cast<size_t>(part.vertex + part.vertices) > mesh.vertices().size() ||
                    static_cast<size_t>(part.index + part.indices) > indices.size())
                    return 1;
                if (part.iron || part.x == 0)
                    continue;
                left |= part.x < 0;
                right |= part.x > 0;
                bool attached = false;
                for (const auto &plate : ranges)
                    if (plate.iron && !plate.strip && plate.x == part.x && plate.y == part.y &&
                        plate.z == part.z && plate.yaw == part.yaw && plate.size == part.size &&
                        plate.pivotX == part.pivotX && plate.pivotY == part.pivotY &&
                        plate.pivotZ == part.pivotZ)
                        attached = true;
                if (!attached)
                    return 1;
            }
            if (!left || !right)
                return 1;
        }
        CTrack edited = track;
        edited.points.front().pos.x += 1;
        mesh.update(edited, TRACK_SPLINE_BSPLINE, adaptive);
        if (!mesh.opening().ranges(0).empty())
            return 1;
    }
    const auto travel = [&](float t) {
        auto prev = track.evaluatePosition(TourShow::position(t));
        float length = 0;
        for (int i = 1; i <= 60; ++i)
        {
            auto cur = track.evaluatePosition(TourShow::position(t + static_cast<float>(i) / 60));
            length += std::hypot(cur.x - prev.x, cur.y - prev.y, cur.z - prev.z);
            prev = cur;
        }
        return length;
    };
    // Travel in real time must agree across frame rates and arbitrary cue seeks.
    const double lap = TourShow::elapsedAt(TourShow::duration);
    if (std::abs(lap - TourShow::elapsedAt(TourShow::arrival) - 4) > 1e-6 ||
        TourShow::position(122) != TourShow::position(0))
        return 1;
    if (!std::isfinite(lap) || lap <= 0 || TourShow::advance(0, lap + 1) != TourShow::duration ||
        TourShow::advance(20, -lap) != 0)
        return 1;
    for (int rate : {30, 60, 144})
    {
        double cue = 0;
        for (int frame = 1; frame <= static_cast<int>(lap * rate); ++frame)
        {
            double next = TourShow::advance(cue, 1.0 / rate);
            if (!(next > cue) ||
                std::abs(TourShow::elapsedAt(next) - static_cast<double>(frame) / rate) > 0.00001)
                return 1;
            cue = next;
        }
    }
    const auto pace = [&](int cue) {
        return travel(static_cast<float>(cue)) /
               (TourShow::elapsedAt(cue + 1) - TourShow::elapsedAt(cue));
    };
    // Preserve the downhill rush without racing past scenery or wildlife.
    for (int cue = 0; cue < TourShow::duration; ++cue)
        if (pace(cue) > 48.5)
            return 1;
    if (!(pace(22) > pace(16) && pace(23) > pace(26) && pace(14) < pace(11) &&
          pace(32) < pace(36) && pace(46) < pace(44) && pace(51) < pace(48) &&
          pace(58) < pace(60) && pace(65) < pace(63) && pace(81) < pace(75) &&
          TourShow::elapsedAt(84) - TourShow::elapsedAt(78) > 14))
        return 1;
    std::printf("lap %.2f s, reef %.2f s\n", lap,
                TourShow::elapsedAt(84) - TourShow::elapsedAt(78));
    // The authored cue map must still place action at the original locations.
    if (travel(20) < 30 || travel(22) <= travel(20) || travel(20) <= travel(16) ||
        travel(63) >= travel(62) || travel(65) >= travel(63) || travel(65) > 50 ||
        travel(81) >= travel(78))
        return 1;
    // Slow into the cherry grove hairpin, then regain speed on the way out.
    if (travel(57.7f) > 52 || travel(57.7f) >= travel(56.7f) || travel(57.7f) >= travel(58.7f))
        return 1;
    // Bound changes in world speed even at the dive, where segments lengthen.
    float previousSpeed = 0;
    for (int second = 0; second < 120; ++second)
    {
        float speed = travel(static_cast<float>(second));
        if (speed > 86 || std::fabs(speed - previousSpeed) > 24)
        {
            std::printf("abrupt pace at %d: %.2f -> %.2f\n", second, previousSpeed, speed);
            return 1;
        }
        previousSpeed = speed;
    }
    std::vector<OceanWorld::Box> boxes;
    OceanWorld::seaLife(0, boxes);
    auto baseline = boxes.size();
    // Count plain fish in the actual rail frame, excluding the resident reef.
    for (float crossing : {65.45f, 69.3f})
    {
        float a[3], b[3];
        TourShow::railPoint(crossing, a);
        TourShow::railPoint(crossing + 0.05f, b);
        const float dx = b[0] - a[0], dz = b[2] - a[2];
        const auto inside = [&](float cue) {
            OceanWorld::seaLife(0, boxes, nullptr, cue);
            int count = 0;
            for (const auto &box : boxes)
                if (box.lo[0] == -0.22f && box.hi[2] == 0.6f &&
                    std::fabs((box.model[12] - a[0]) * dz - (box.model[14] - a[2]) * dx) <
                        3 * std::hypot(dx, dz))
                    ++count;
            return count;
        };
        const int plain = inside(-1);
        if (inside(crossing - 1.2f) != plain + 14 || inside(crossing) != plain ||
            inside(crossing - 1.2f) != plain + 14)
            return 1;
    }
    // At the gate only the guide remains. The surface itself refracts the view.
    {
        OceanWorld::seaLife(0, boxes, nullptr, 61.7f);
        std::vector<OceanWorld::Box> light;
        Sea::Life life(light);
        TourShow::tourLight(life, 61.7f);
        if (boxes.size() != baseline + light.size())
            return 1;
    }
    for (float t : {33.0f, 80.0f, 95.0f, 114.0f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        // Without the light that goes with the train all the way (TourStoryCheck).
        std::vector<OceanWorld::Box> light;
        Sea::Life life(light);
        TourShow::tourLight(life, t);
        TourShow::tourDragonReturns(life, t); // checked there too
        if (boxes.size() <= baseline + light.size())
            return 1;
    }
    for (float t : {95.7f, 95.9f, 96.6f, -1.0f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        int crystals = 0;
        for (const auto &box : boxes)
            if (box.colour[0] == 22 && box.colour[1] == 235 && box.colour[2] == 201 && box.glow > 1)
                ++crystals;
        if ((crystals > 0) != (t >= 95 && t < 96))
            return 1;
    }
    // Follow the first intact cube through the break, slow sink and replay.
    float shardY = 0, replayY = 0;
    for (float t : {95.7f, 96.1f, 96.6f, 100.f, 96.1f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        int chunks = 0;
        for (const auto &box : boxes)
        {
            if (box.lo[0] != -0.43f || box.hi[1] != 0.43f || box.glow != 0.2f)
                continue;
            const auto *m = box.model;
            const float length = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
            if (std::fabs(length - 1) > 0.001f)
                return 1;
            if (chunks++ == 0)
            {
                if (t == 96.1f)
                {
                    if (std::fabs(m[1]) < 0.001f || (replayY != 0 && replayY != m[13]))
                        return 1;
                    replayY = m[13];
                }
                if (t == 96.6f && m[13] >= shardY)
                    return 1;
                shardY = m[13];
            }
        }
        if ((t == 100.f && chunks != 0) || (t != 100.f && chunks == 0) ||
            (t <= 96.1f && chunks != 36))
            return 1;
    }
    // Check the untextured body transforms through both turns and dives.
    // Local +Z points toward the nose, including when the school doubles back.
    float previousFish[52][3]{};
    for (int step = 0; step <= 120; ++step)
    {
        OceanWorld::seaLife(0, boxes, nullptr, 86.f + static_cast<float>(step) * 0.1f);
        int fish = 0, bells = 0;
        for (const auto &box : boxes)
        {
            const auto *m = box.model;
            const float lateral = std::fabs(m[12] + 517.5f);
            if (box.lo[0] == -1.25f && box.hi[1] == 1.1f && box.colour[2] == 240)
            {
                if (lateral < 15 || lateral > 23 || m[13] < -34 || m[13] > -24)
                    return 1;
                ++bells;
            }
            if (box.lo[0] != -0.22f || box.hi[2] != 0.6f || lateral > 40 || m[14] < 50 ||
                m[14] > 200)
                continue;
            if (fish >= 52 || (lateral < 11 && m[13] < -21) || m[13] > -13 || m[13] < -35)
                return 1;
            float forward = 0;
            for (int axis = 0; axis < 3; ++axis)
            {
                forward += (m[12 + axis] - previousFish[fish][axis]) * m[8 + axis];
                previousFish[fish][axis] = m[12 + axis];
            }
            if (step > 0 && forward <= 0)
                return 1;
            ++fish;
        }
        if (fish != 52 || bells != 12)
            return 1;
    }
    // The cart overtakes on the left, disappears into the mine, then
    // reappears in the same place when seeking backwards.
    float firstCart = 0;
    for (float t : {34.8f, 36.0f, 36.38f, 38.f, 34.8f, -1.f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        int carts = 0, embers = 0;
        for (const auto &box : boxes)
        {
            if (box.glow > 1 && box.colour[0] == 255 && box.colour[2] == 49)
                ++embers;
            if (box.lo[0] != -WorldShape::kLandBlock * 0.5f ||
                std::fabs(box.lo[1] - (0.24f + 7 * (WorldShape::kLandBlock / 12))) > 0.001f)
                continue;
            for (int axis = 0; axis < 3; ++axis)
                if (std::fabs(box.hi[axis] - box.lo[axis] - WorldShape::kLandBlock) > 0.001f)
                    return 1;
            ++carts;
            float p[3], q[3];
            TourShow::railPoint(t, p);
            TourShow::railPoint(t + 0.01f, q);
            const float dx = box.model[12] - p[0], dz = box.model[14] - p[2];
            const float vx = q[0] - p[0], vz = q[2] - p[2];
            if (dx * vx + dz * vz <= 0 || dx * vz - dz * vx < 4 * std::hypot(vx, vz))
                return 1;
            if (t == 34.8f)
            {
                if (firstCart != 0 && firstCart != box.model[12])
                    return 1;
                firstCart = box.model[12];
            }
        }
        if (carts != (t == 34.8f || t == 36.f ? 1 : 0) || (embers > 0) != (t == 36.38f))
            return 1;
    }
    for (float cue : {36.32f, 35.9f, 37.1f, 36.32f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, cue);
        int tips = 0;
        for (const auto &box : boxes)
            if (box.glow > 0 && box.colour[0] == 255 && box.colour[1] == 221 &&
                box.colour[2] == 105)
                ++tips;
        if (tips != (cue == 36.32f ? 26 : 0))
            return 1;
    }
    // Seeking across the impact must not restore the old glowing spray.
    for (float t : {42.2f, 41.6f, 40.4f, 41.6f, 46.0f, -1.0f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        int sparks = 0, pillars = 0;
        for (const auto &box : boxes)
        {
            if (box.glow > 1.7f && box.colour[2] == 26)
                ++sparks;
            if (box.lo[0] == 7 && box.lo[1] == -80 && box.hi[0] == 9)
                ++pillars;
        }
        if (sparks != 0 || pillars != (t >= 35 && t <= 45 ? 2 : 0))
            return 1;
    }
    // The chest crests above the canopy before descending to the lintel.
    const auto chestHeight = [&](float t) {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        for (const auto &box : boxes)
            if (box.lo[0] == -1.95f && box.lo[1] == -1.62f && box.hi[2] == 1.75f)
                return box.model[13];
        return -1e6f;
    };
    // The dragon flies in real seconds even when the train's pace changes.
    const auto flightCue = [](double seconds) {
        return static_cast<float>(TourShow::advance(41.1, seconds));
    };
    // Fine shadow geometry follows the pose without carrying state over a seek.
    const auto shadow = TourShow::dragonShadow(42.f);
    if (shadow.empty() || shadow.size() % 3 != 0 || shadow == TourShow::dragonShadow(42.3f) ||
        !TourShow::dragonShadow(-1).empty() || !TourShow::dragonShadow(46).empty() ||
        shadow != TourShow::dragonShadow(42.f))
        return 1;
    for (const auto &point : shadow)
        for (float coordinate : point)
            if (!std::isfinite(coordinate))
                return 1;
    // Check the flock independently of the frame rate and seek order.
    for (float dt : {-1.f, 1.2f, -2.8f, -1.f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, flightCue(dt));
        int birds = 0;
        for (const auto &box : boxes)
            if (box.colour[0] == 41 && box.colour[1] == 55 && box.colour[2] == 73 &&
                box.lo[2] == -0.94f)
                ++birds;
        if (birds != (dt == -1.f ? 12 : 0))
            return 1;
    }
    // Local +Z points through the beak. Compare it with actual displacement
    // in world space, including the arch rotation and each bird's bank.
    const auto flock = [&](float offset) {
        OceanWorld::seaLife(0, boxes, nullptr, flightCue(offset));
        std::vector<OceanWorld::Box> result;
        for (const auto &box : boxes)
            if (box.colour[0] == 41 && box.colour[1] == 55 && box.colour[2] == 73 &&
                box.lo[2] == -0.94f)
                result.push_back(box);
        return result;
    };
    for (float offset : {-1.7f, -0.5f})
    {
        const auto now = flock(offset);
        const auto next = flock(offset + 0.02f);
        if (now.size() != 12 || next.size() != now.size())
            return 1;
        for (size_t i = 0; i < now.size(); ++i)
        {
            float dot = 0, distance2 = 0, axis2 = 0;
            for (int j = 0; j < 3; ++j)
            {
                const float axis = now[i].model[8 + j];
                const float delta = next[i].model[12 + j] - now[i].model[12 + j];
                dot += axis * delta;
                distance2 += delta * delta;
                axis2 += axis * axis;
            }
            if (!(dot > 0.999f * std::sqrt(distance2 * axis2)))
                return 1;
        }
    }
    const float launch = chestHeight(flightCue(-1.3));
    const float crest = chestHeight(flightCue(-0.64));
    const float impact = chestHeight(41.1f);
    std::printf("launch %.2f crest %.2f impact %.2f\n", launch, crest, impact);
    if (!(launch > -1e6f && impact > -1e6f && crest > launch + 12 && crest > impact + 12 &&
          chestHeight(flightCue(-0.64)) == crest))
        return 1;
    // At the oblique impact one lip must release before its opposite.
    const auto chips = [&](float t) {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        int moving = 0;
        for (const auto &box : boxes)
            if (box.lo[0] == -0.875f && box.hi[2] == 2 && std::fabs(box.model[5] - 1) > 1e-6f)
                ++moving;
        return moving;
    };
    const float justHit = static_cast<float>(TourShow::advance(41.1, 0.04));
    const int fractured = chips(justHit);
    if (fractured <= 0 || fractured >= 16 || chips(41.4f) != 32 || chips(41.f) != 0 ||
        chips(justHit) != fractured)
        return 1;
    // The dragon breaks the arch by impact alone, including on replay.
    for (float t : {40.4f, 40.95f, 41.2f, 41.7f, 41.2f, -1.0f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        bool flame = false;
        for (const auto &box : boxes)
            if (box.glow > 1.8f && box.colour[0] == 255 && box.colour[2] == 12)
                flame = true;
        if (flame)
            return 1;
    }
    // At 60 Hz in elapsed ride time the 43.74 unit/s pass must never brake or reverse.
    float initialX = 0, initialZ = 0;
    float lowChest = 0, highChest = 0;
    float previousX = 0, previousY = 0, previousZ = 0;
    float slowest = 100, fastest = 0;
    float extendedDrop[2]{};
    for (int frame = -96; frame <= 96; ++frame)
    {
        OceanWorld::seaLife(0, boxes, nullptr,
                            static_cast<float>(TourShow::advance(41.1, frame / 60.)));
        bool found = false;
        for (const auto &box : boxes)
        {
            if (box.lo[0] != -1.95f || box.lo[1] != -1.62f || box.hi[2] != 1.75f)
                continue;
            // Include vertical movement through the canopy, where the flight path bends.
            if (frame > -96)
            {
                const float velocity =
                    60 * std::hypot(box.model[12] - previousX, box.model[13] - previousY,
                                    box.model[14] - previousZ);
                slowest = std::fmin(slowest, velocity);
                fastest = std::fmax(fastest, velocity);
                if (!(velocity > 43.5f && velocity < 44.f))
                {
                    std::printf("flight frame %d speed %.3f\n", frame, velocity);
                    return 1;
                }
            }
            previousX = box.model[12];
            previousY = box.model[13];
            previousZ = box.model[14];
            found = true;
            if (frame < 0)
                continue;
            if (frame == 0)
            {
                lowChest = highChest = box.model[13];
                initialX = box.model[12];
                initialZ = box.model[14];
            }
            if (frame == 96 &&
                std::hypot(box.model[12] - initialX, box.model[14] - initialZ) < 69.f)
                return 1;
            lowChest = std::fmin(lowChest, box.model[13]);
            highChest = std::fmax(highChest, box.model[13]);
            // Both ankles must rise relative to the chest and stay tucked after recovery.
            int feet = 0;
            bool raisedHead = false;
            for (const auto &part : boxes)
            {
                if (part.lo[0] == -1.36f && part.lo[2] == -6 && part.hi[2] == 1)
                {
                    const float snoutY = part.model[13] - 6 * part.model[9];
                    // The snout rises above the chest without pitching the whole flight path up.
                    const float height = snoutY - box.model[13];
                    raisedHead = height > 3.f && height < 7.f;
                }
                if (part.lo[0] != -0.68f || part.lo[1] != -1.16f || part.lo[2] != -1.32f)
                    continue;
                if (feet >= 2)
                    return 1;
                const float drop = box.model[13] - part.model[13];
                if (frame == 0)
                    extendedDrop[feet] = drop;
                if (frame >= 51)
                {
                    // The foot mesh points down local -Z. Both feet must trail
                    // along the chest's +Z axis, with space below the belly.
                    float alignment = 0, lengthSquared = 0;
                    for (int axis = 8; axis <= 10; ++axis)
                    {
                        alignment -= part.model[axis] * box.model[axis];
                        lengthSquared += box.model[axis] * box.model[axis];
                    }
                    if (!(drop < extendedDrop[feet] - 1.f && drop > 1.6f &&
                          alignment > 0.95f * lengthSquared))
                        return 1;
                }
                ++feet;
            }
            if (feet != 2 || (frame >= 57 && !raisedHead))
                return 1;
        }
        if (!found)
            return 1;
    }
    std::printf("flight speed %.3f..%.3f\n", slowest, fastest);
    // Keep a small heave during level flight without climbing away from the train.
    if (!(highChest - lowChest > 0.4f && highChest - lowChest < 1.f))
        return 1;
    // Check the low edge of both wing membranes at 60 Hz through the flyby.
    // The arch pillars share the track-height origin at the crossing.
    float startX = 0, startZ = 0;
    for (int frame = 0; frame <= 42; ++frame)
    {
        float t = static_cast<float>(TourShow::advance(41.1, 0.32 + frame / 60.));
        OceanWorld::seaLife(0, boxes, nullptr, t);
        float rail = 0;
        bool foundArch = false;
        bool foundChest = false;
        int panels = 0, hips = 0, feet = 0, toes = 0, horns = 0;
        float bottom = 1e6f;
        for (const auto &box : boxes)
        {
            // Over the half-second above the train, the torso should travel
            // about 21.9 units horizontally on the constant speed arc.
            if (box.lo[0] == -1.95f && box.lo[1] == -1.62f && box.hi[2] == 1.75f)
            {
                foundChest = true;
                if (frame == 0)
                {
                    startX = box.model[12];
                    startZ = box.model[14];
                }
                if (frame == 30)
                {
                    float distance = std::hypot(box.model[12] - startX, box.model[14] - startZ);
                    if (!(distance > 21.8f && distance < 21.95f))
                        return 1;
                }
            }
            if (box.lo[0] == 7 && box.lo[1] == -80 && box.hi[0] == 9)
            {
                foundArch = true;
                rail = box.model[13];
            }
            if (box.lo[1] == -2.65f && box.hi[2] == 0.88f)
                ++hips;
            if (box.lo[1] == -1.16f && box.lo[2] == -1.32f)
                ++feet;
            if (box.lo[0] == -0.19f && box.hi[2] == 0.23f)
                ++toes;
            if (box.lo[0] == -0.26f && box.hi[2] == 0.28f && box.hi[1] == 1.32f)
                ++horns;
            const bool inner = box.lo[1] == -0.12f && box.hi[1] == 0.12f;
            const bool outer = box.lo[1] == 0 && box.hi[1] == 0 && box.hi[0] == 23;
            if (!(inner || outer) || box.colour[1] != 73 || box.colour[2] != 78)
                continue;
            ++panels;
            float y = box.model[13];
            for (int axis = 0; axis < 3; ++axis)
            {
                float scale = box.model[4 * axis + 1];
                y += scale * (scale < 0 ? box.hi[axis] : box.lo[axis]);
            }
            bottom = std::fmin(bottom, y);
        }
        if (!foundArch || !foundChest || panels != 6 || hips != 2 || feet != 2 || toes != 6 ||
            horns != 2 || !(bottom > rail + 5))
        {
            std::printf("wing clearance at %.3f: %.2f (%d panels)\n", t, bottom - rail, panels);
            return 1;
        }
    }
    OceanWorld world;
    const auto &pictures = world.lifePictures();
    const int atlas = static_cast<int>(pictures.size()) - 1;
    if (atlas < 0 || pictures.back().rgba.size() != 256 * 128 * 4)
        return 1;
    // Count the transparent gaps between painted teeth. Neither row should
    // acquire solid side walls or lose its alpha silhouette on either face.
    const auto &art = pictures.back();
    // Both cheeks carry a dark slit between the two amber highlights.
    for (int x : {128 + 7, 128 + 32 + 8})
    {
        const size_t pos = static_cast<size_t>(((96 + 27) * art.width + x) * 4);
        if (art.rgba[pos] >= 40 || art.rgba[pos - 4] < 160 || art.rgba[pos + 4] < 160)
            return 1;
    }
    for (int y : {78, 94})
    {
        int teeth = 0;
        bool solid = false;
        for (int u = 0; u < 64; ++u)
        {
            const auto alpha = [&](int x) {
                return art.rgba[static_cast<size_t>((y * art.width + x) * 4 + 3)];
            };
            if (alpha(64 + u) != alpha(191 - u))
                return 1;
            const bool next = alpha(64 + u) > 0;
            if (next && !solid)
                ++teeth;
            solid = next;
        }
        if (teeth != (y == 78 ? 6 : 5))
            return 1;
    }
    // Wing faces have identical alpha, including the clear trailing edge.
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 80; ++x)
        {
            const size_t a = static_cast<size_t>((y * art.width + 64 + x) * 4 + 3);
            if (art.rgba[a] != art.rgba[a + 80 * 4] || ((x == 0 || x == 79) && art.rgba[a] != 0))
                return 1;
        }
    // A continuous chest trajectory can still snap the wing tips when yaw stops.
    // Use 120 Hz for the faster stroke, and count upstrokes from canopy to exit.
    int peaks[2]{};
    float minReach[2]{}, maxReach[2]{};
    float maxChange = 0;
    float lowTip[2]{}, highTip[2]{};
    bool sampledTip[2]{};
    float lastTip[2][3]{}, lastStep[2][3]{};
    for (int frame = 0;; ++frame)
    {
        const float t = static_cast<float>(TourShow::advance(41.1, frame / 120. - 1.0));
        if (t > flightCue(1.7))
            break;
        OceanWorld::seaLife(0, boxes, &pictures, t);
        int side = 0;
        const OceanWorld::Box *shoulder = nullptr;
        for (const auto &box : boxes)
        {
            if (!shoulder && box.hi[2] == 7.88f && box.lo[1] == -0.12f)
                shoulder = &box;
            if (box.picture != atlas || box.hi[0] != 23 || box.hi[1] != 0)
                continue;
            if (side >= 2 || !shoulder)
                return 1;
            float change = 0;
            for (int axis = 0; axis < 3; ++axis)
            {
                const float tip = box.model[12 + axis] + box.model[axis] * box.hi[0];
                const float step = tip - lastTip[side][axis];
                if (axis == 1 && frame >= 2 && step <= 0 && lastStep[side][axis] > 0)
                    ++peaks[side];
                const float delta = step - lastStep[side][axis];
                change += delta * delta;
                lastTip[side][axis] = tip;
                lastStep[side][axis] = step;
            }
            // Measure reach in 3D so banking or camera motion cannot mimic folding.
            const float reach = std::hypot(lastTip[side][0] - shoulder->model[12],
                                           lastTip[side][1] - shoulder->model[13],
                                           lastTip[side][2] - shoulder->model[14]);
            shoulder = nullptr;
            if (t >= 41.1f)
            {
                minReach[side] = sampledTip[side] ? std::fmin(minReach[side], reach) : reach;
                maxReach[side] = std::fmax(maxReach[side], reach);
                if (!sampledTip[side])
                    lowTip[side] = highTip[side] = lastTip[side][1];
                sampledTip[side] = true;
                lowTip[side] = std::fmin(lowTip[side], lastTip[side][1]);
                highTip[side] = std::fmax(highTip[side], lastTip[side][1]);
            }
            if (frame >= 2)
                maxChange = std::fmax(maxChange, std::sqrt(change));
            if (frame >= 2 && !(change < 0.13f * 0.13f))
            {
                std::printf("wing tip jump at %.3f: %.3f\n", t, std::sqrt(change));
                return 1;
            }
            ++side;
        }
        if (side != 2)
            return 1;
    }
    for (int side = 0; side < 2; ++side)
    {
        std::printf("chest range %.2f, wing %d range %.2f\n", highChest - lowChest, side,
                    highTip[side] - lowTip[side]);
        std::printf("reach %.2f..%.2f\n", minReach[side], maxReach[side]);
        if (maxReach[side] - minReach[side] < 4.f || peaks[side] < 4 ||
            !(highTip[side] - lowTip[side] > 10.f))
            return 1;
    }
    std::printf("max change %.3f peaks %d %d\n", maxChange, peaks[0], peaks[1]);
    const auto jawAngle = [&](float t) {
        OceanWorld::seaLife(0, boxes, &pictures, t);
        const OceanWorld::Box *upper = nullptr, *lower = nullptr;
        for (const auto &box : boxes)
        {
            if (box.picture != atlas || box.netV[0] != 0.75f)
                continue;
            if (box.netU[0] == 0)
                return -1.f; // No separate muzzle above or below the skull.
            if (box.netU[0] == 0.5f && box.lo[2] == -6 && box.hi[2] == 1)
                upper = &box;
            if (box.netU[0] == 0.75f)
                lower = &box;
        }
        if (!upper || !lower)
            return -1.f;
        // The lower jaw stays slim, with both tooth rows anchored on their original rims.
        const float jawRatio = (lower->hi[1] - lower->lo[1]) / (upper->hi[1] - upper->lo[1]);
        if (!(jawRatio > 0.35f && jawRatio < 0.42f) || upper->lo[1] != -0.76f ||
            lower->lo[1] != -0.18f)
            return -1.f;
        float dot = 0, aa = 0, bb = 0;
        for (int i = 8; i <= 10; ++i)
        {
            const float a = upper->model[i], b = lower->model[i];
            dot += a * b;
            aa += a * a;
            bb += b * b;
        }
        const float gape = std::acos(dot / std::sqrt(aa * bb)) * 57.29578f;
        return gape;
    };
    const float open = jawAngle(flightCue(0.36)), passing = jawAngle(flightCue(0.68)),
                roar = jawAngle(flightCue(1.04));
    std::printf("jaw %.2f %.2f %.2f\n", open, passing, roar);
    if (!(open >= 30 && open < passing && passing < roar && roar >= 40 && roar <= 45))
        return 1;
    for (float t : {41.7f, 81.2f, 95.7f, -1.0f})
    {
        OceanWorld::seaLife(0, boxes, &pictures, t);
        int mapped = 0, jaws = 0, heads = 0, strips = 0, wings = 0;
        bool whale = false, geode = false;
        for (const auto &box : boxes)
        {
            if (box.picture != atlas)
                continue;
            ++mapped;
            if (box.netV[0] == 0.5f && box.lo[0] == -6 && box.hi[2] == 11)
                whale = true;
            if (box.netV[0] == 0.25f && box.glow > 0 && box.glow < 1)
                geode = true;
            if (box.netU[0] == 0.5f && box.netV[0] == 0.75f)
                ++heads;
            if (box.netV[0] == 64.5f / 128 || box.netV[0] == 80.5f / 128)
                ++strips;
            // The throat must stop before the first tooth on either jaw.
            if (box.netU[0] == 224.5f / 256 && box.lo[2] < -1.f)
                return 1;
            if (box.netV[0] == 0.5f / 128 && box.hi[0] == 23)
                ++wings;
            if (box.netV[0] == 0.75f && (box.netU[0] == 0.5f || box.netU[0] == 0.75f))
                ++jaws;
            for (int c = 0; c < 24; ++c)
            {
                float xyz[3], uv[2];
                OceanWorld::boxCorner(box, c, xyz, uv);
                if (!(uv[0] >= 0 && uv[0] <= 1 && uv[1] >= box.netV[0] &&
                      uv[1] < box.netV[0] + (box.netV[0] == 0.5f / 128 ? 0.5f : 0.25f)))
                    return 1;
            }
        }
        if (whale != (t == 81.2f) || geode != (t == 95.7f))
            return 1;
        if ((mapped > 0) != (t >= 0) || jaws != (t == 41.7f ? 2 : 0) || 2 * heads != jaws ||
            strips != jaws || wings != jaws)
            return 1;
    }
    // The gallery uses transparent texels, leaving the pack slots intact.
    if (atlas < 1)
        return 1;
    const auto &glass = pictures[static_cast<size_t>(atlas - 1)];
    int clear = 0;
    for (size_t i = 3; i < glass.rgba.size(); i += 4)
        if (glass.rgba[i] == 0)
            ++clear;
    const int pixels = glass.width * glass.height;
    if (clear <= pixels * 9 / 10 || clear >= pixels)
        return 1;
    for (float t : {85.9f, 90.85f, 92.65f, 93.7f, 94.7f, 98.1f, 93.7f, -1.f})
    {
        OceanWorld::seaLife(0, boxes, &pictures, t);
        int panes = 0, eyes = 0, posts = 0, roots = 0;
        for (const auto &box : boxes)
        {
            if (box.lo[0] == -1.6f && box.hi[0] == 2.2f && box.colour[0] == 47)
            {
                if (box.model[13] + box.lo[1] > -40 && box.model[14] >= -5)
                    return 1;
                ++roots;
            }
            if (box.colour[0] == 44 && box.colour[1] == 93 && box.hi[1] == 7.3f)
            {
                if (box.model[13] + box.lo[1] >= -40)
                    return 1;
                ++posts;
            }
            if (box.picture == atlas - 1)
            {
                if (box.netU[0] != 0 || box.netV[0] != 0)
                    return 1;
                for (int axis = 1; axis <= 3; ++axis)
                    if (box.netU[axis] != 0.25f || box.netV[axis] != 0.5f)
                        return 1;
                ++panes;
            }
            if (box.colour[0] == 255 && box.colour[1] == 145 && box.colour[2] == 38 && box.glow > 1)
                ++eyes;
        }
        if (posts != (t < 0 ? 0 : 24) || roots != (t < 0 ? 0 : 14))
            return 1;
        if (panes != (t < 0 ? 0 : 66) || eyes != (t == 93.7f ? 2 : 0))
            return 1;
    }
    auto packed = pictures;
    packed[0].width = packed[0].height = 32;
    packed[0].rgba.assign(32 * 32 * 4, 255);
    OceanWorld::seaLife(0, boxes, &packed, 81.2f);
    bool cod = false;
    for (const auto &box : boxes)
        if (box.picture == 0)
            cod = true;
    if (!cod)
        return 1;

    // The first launch, its flash, then the sixth-indexed star's 80 crossed sparks.
    for (float t : {105.3f, 105.75f, 113.5f})
    {
        OceanWorld::seaLife(0, boxes, &pictures, t);
        int hits = 0;
        for (const auto &box : boxes)
        {
            if (box.glow <= 0 || box.colour[0] != 255)
                continue;
            if ((t == 105.3f && box.colour[1] == 215 && box.colour[2] == 135) ||
                (t == 105.75f && box.colour[1] == 246 && box.colour[2] == 209) ||
                (t == 113.5f && box.colour[1] == 52 && box.colour[2] == 139))
                ++hits;
        }
        if (hits != (t == 105.3f ? 14 : (t == 105.75f ? 1 : 160)))
            return 1;
    }
    for (float t : {119.7f, 118.9f, 119.7f})
    {
        OceanWorld::seaLife(0, boxes, &pictures, t);
        int willow = 0;
        for (const auto &box : boxes)
            if (box.colour[0] == 255 && box.colour[1] == 214 && box.colour[2] == 105 &&
                box.glow > 0)
                ++willow;
        if (willow != (t == 119.7f ? 34 : 0))
            return 1;
    }
    // The inner star should still be fully lit when the show clock stops.
    // Seeking back through the paired fans must give the same final frame.
    const auto finalStar = [&]() {
        OceanWorld::seaLife(0, boxes, &pictures, TourShow::arrival);
        int sparks = 0;
        for (const auto &box : boxes)
            if (box.glow > 1 && box.colour[0] == 255 && box.colour[1] == 250 &&
                box.colour[2] == 211)
                ++sparks;
        return sparks;
    };
    if (finalStar() != 80 * 3)
        return 1;
    OceanWorld::seaLife(0, boxes, &pictures, 118.1f);
    bool left = false, right = false;
    for (const auto &box : boxes)
    {
        if (box.glow <= 1)
            continue;
        if (box.lo[0] > -15 && box.colour[0] == 166 && box.colour[2] == 255)
            left = true;
        if (box.hi[0] < -65 && box.colour[0] == 255 && box.colour[2] == 38)
            right = true;
    }
    if (!left || !right || finalStar() != 80 * 3)
        return 1;
    return 0;
}
