#include "TourShow.h"
#include "OceanWorld.h"
#include <cmath>
#include <cstdio>
#include <vector>
int main()
{
    if (OceanWorld::demoTrack().size() != 62 * 3 || OceanWorld::landStart() != 24)
        return 1;
    float last = TourShow::position(0);
    int wraps = 0;
    for (int frame = 1; frame <= 7200; ++frame)
    {
        float t = static_cast<float>(frame) / 60;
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
    std::vector<OceanWorld::Box> boxes;
    OceanWorld::seaLife(0, boxes);
    auto baseline = boxes.size();
    for (float t : {33.0f, 61.7f, 80.0f, 95.0f, 114.0f})
    {
        OceanWorld::seaLife(0, boxes, nullptr, t);
        if (boxes.size() <= baseline)
            return 1;
    }
    return 0;
}
