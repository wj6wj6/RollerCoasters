/************************************************************************
     File:        CaveLayout.h

     Comment:     Where the flooded cave's floor, mouths and walls are, measured
                  from the carved sea floor: the show's glass gallery, geodes and
                  ore (TourScenes.h) stand on them.

*************************************************************************/
#pragma once

#include <array>

#include "SeaGrid.h"

namespace Sea
{

struct CaveLayout
{
    struct Geode
    {
        float x, y, z, yaw, side, foot;
    };
    std::array<Geode, 14> geodes{};
    static constexpr int bays = 22;
    struct Frame
    {
        float z, foot[2], wall[2], roof;
    };
    std::array<Frame, bays + 1> frames{};
    float seamFloor = 0;
};

// Where on the ride the breakable seam and the geodes are.
constexpr float seamU = 18.04f;
constexpr float firstGeode = 16.95f, geodeStep = 0.155f;

// Survey the carved grid while findReef still owns it. A column's highest
// solid voxel is often the ceiling, so probe outwards from inside the cave.
CaveLayout surveyCave(const Grid &g);

} // namespace Sea
