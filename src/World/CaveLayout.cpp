/************************************************************************
     File:        CaveLayout.cpp

     Comment:     Measures the flooded cave. See CaveLayout.h.

*************************************************************************/

#include <math.h>

#include "CaveLayout.h"
#include "GrandTour.h"
#include "SeaBuild.h"
#include "SeaGrid.h"

namespace Sea
{

using GrandTour::ridePoint;

namespace
{
float caveFloor(const Grid &g, float x, float y, float z)
{
    int j = blockOf(y);
    while (j > kMinY && !g.solid(blockOf(x), j, blockOf(z)))
        --j;
    return static_cast<float>(j + 1) * kBlock;
}
} // namespace

CaveLayout surveyCave(const Grid &g)
{
    CaveLayout cave;
    float seam[3];
    ridePoint(seamU, 3, seam);
    cave.seamFloor = caveFloor(g, seam[0], seam[1], seam[2]);

    // The hall is cut from columns -26 through 17, relative to hallZ.
    // Locate both lips where the tunnel roof drops, not at the last lamp.
    const auto lip = [&](int dir) {
        int bz = blockOf(hallZ);
        for (int i = 0; i < 32 && !g.solid(blockOf(hallX), -4, bz); ++i)
            bz += dir;
        return static_cast<float>(bz + (dir < 0 ? 1 : 0)) * kBlock;
    };
    const float start = lip(-1), end = lip(1);
    for (int i = 0; i <= CaveLayout::bays; ++i)
    {
        auto &frame = cave.frames[i];
        frame.z = start + (end - start) * static_cast<float>(i) / CaveLayout::bays;
        const bool portal = i == 0 || i == CaveLayout::bays;
        const float rockZ = frame.z + (i == 0 ? -1.f : 1.f);
        for (int k = 0; k < 2; ++k)
        {
            const float side = k == 0 ? -1.f : 1.f;
            frame.foot[k] = caveFloor(g, hallX + side * 8, -31,
                                      frame.z + (i == CaveLayout::bays ? -0.1f : 0.1f));
            if (!portal)
                continue;
            float reach = 8;
            while (reach < 24 && !g.solid(blockOf(hallX + side * reach), -6, blockOf(rockZ)))
                reach += 0.5f;
            frame.wall[k] = reach + 0.5f;
        }
        if (portal)
        {
            int j = -5;
            while (j < 0 && !g.solid(blockOf(hallX), j, blockOf(rockZ)))
                ++j;
            frame.roof = static_cast<float>(j) * kBlock;
        }
    }

    for (size_t i = 0; i < cave.geodes.size(); ++i)
    {
        const float u = firstGeode + geodeStep * static_cast<float>(i);
        float p[3], q[3];
        ridePoint(u, 3, p);
        ridePoint(u + 0.01f, 3, q);
        const float side = i % 2 == 0 ? 1.f : -1.f;
        const float yaw = atan2f(q[0] - p[0], q[2] - p[2]);
        const float dx = side * cosf(yaw), dz = -side * sinf(yaw);
        const float y = p[1] + 0.15f + static_cast<float>(i % 3) * 0.4f;
        float reach = 6;
        while (reach < 17 &&
               !g.solid(blockOf(p[0] + dx * reach), blockOf(y - 1), blockOf(p[2] + dz * reach)))
            reach += 0.25f;
        // In the open hall the glass occupies the first eight units. Grow
        // a floor outcrop beyond it instead of bridging empty water to a wall.
        const bool hall = p[2] >= start && p[2] <= end;
        const float distance = reach < 17 ? reach - 1 : 8;
        const float x = hall ? hallX - side * 12 : p[0] + dx * distance;
        const float z = hall ? p[2] : p[2] + dz * distance;
        cave.geodes[i] = {x, y, z, hall ? 180.f : yaw * 57.29578f, side, caveFloor(g, x, y - 1, z)};
    }
    return cave;
}

} // namespace Sea
