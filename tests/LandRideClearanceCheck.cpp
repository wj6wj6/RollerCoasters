// Checks that nothing on the island touches the demo ride: no block (ground, tree, house) and
// no plant may come within reach of the train anywhere along it, and no water may run beside,
// under or over the track, for any of the spline types.
// The path is sampled with the real CTrack, independently of the code that carves the scenery.
// And every landmark (the village's eight houses, the church, the windmill, the castle, the
// lighthouse, the camp, the cherry grove, the giant oak, the jungle temple) is still built.
#include "LandWorld.h"
#include "OceanWorld.h"
#include "Track.H"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

int main()
{
    CTrack track;
    const std::vector<float> xyz = OceanWorld::demoTrack();
    track.points.clear();
    for (size_t i = 0; i + 2 < xyz.size(); i += 3)
        track.points.push_back(ControlPoint(Pnt3f(xyz[i], xyz[i + 1], xyz[i + 2])));

    const struct
    {
        const char *name;
        TrackSplineType type;
    } splines[] = {{"linear", TRACK_SPLINE_LINEAR},
                   {"cardinal", TRACK_SPLINE_CARDINAL},
                   {"b-spline", TRACK_SPLINE_BSPLINE}};

    bool clear = true;
    for (const auto &spline : splines)
    {
        const int samplesPerSegment = 200;
        const int count = static_cast<int>(track.points.size()) * samplesPerSegment;
        std::vector<float> path;
        path.reserve(static_cast<size_t>(count) * 3);
        for (int i = 0; i < count; ++i)
        {
            const Pnt3f p = track.evaluatePosition(
                static_cast<float>(i) / static_cast<float>(samplesPerSegment), spline.type);
            path.push_back(p.x);
            path.push_back(p.y);
            path.push_back(p.z);
        }
        const int blocked = LandWorld::rideObstructions(path);
        std::printf("%s: %d of %d points obstructed -> %s\n", spline.name, blocked, count,
                    blocked == 0 ? "ok" : "BLOCKED");
        // and no water runs beside, under or over the track
        const int wet = LandWorld::waterNearRide(path);
        std::printf("%s: %d water blocks near the track -> %s\n", spline.name, wet,
                    wet == 0 ? "ok" : "WET");
        clear = clear && blocked == 0 && wet == 0;
    }

    // A path straight through the snow mountain must be reported, or the check proves nothing.
    std::vector<float> buried;
    for (int i = 0; i < 50; ++i)
    {
        buried.push_back(-175.0f + static_cast<float>(i) * 1.25f);
        buried.push_back(30.0f);
        buried.push_back(60.0f);
    }
    const int buriedHits = LandWorld::rideObstructions(buried);
    std::printf("buried path: %d of 50 points obstructed -> %s\n", buriedHits,
                buriedHits == 50 ? "ok" : "NOT DETECTED");

    // Every landmark is still built: a building that gives way to another
    // (the cottage that steps out of the windmill's sails) must not take
    // the ground a third one needs, or that one is quietly left out (the
    // camp in the spruce forest once was).
    const std::vector<std::string> built = LandWorld::landmarks();
    int houses = 0;
    for (const std::string &name : built)
        houses += name == "house" ? 1 : 0;
    std::printf("landmarks: %d houses", houses);
    for (const std::string &name : built)
        if (name != "house")
            std::printf(", %s", name.c_str());
    std::printf("\n");
    bool landmarks = houses == 8;
    if (houses != 8)
        std::printf("expected 8 houses -> MISSING\n");
    for (const char *name : {"church", "windmill", "castle", "lighthouse", "camp", "cherry grove",
                             "giant oak", "jungle temple"})
        if (std::find(built.begin(), built.end(), name) == built.end())
        {
            std::printf("%s -> MISSING\n", name);
            landmarks = false;
        }
    std::printf("landmarks -> %s\n", landmarks ? "ok" : "MISSING");

    return (clear && buriedHits == 50 && landmarks) ? 0 : 1;
}
