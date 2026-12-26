// A small ride for the checks that draw one: eight points round a loop that
// rises and falls three times (radius 30 over the flat island's grass, unless
// told otherwise).
#pragma once

#include "Track.H"

#include <cmath>

inline CTrack loopTrack(float radius = 30.0f, float height = 8.0f, float swing = 3.0f,
                        float middleZ = -10.0f, float trainU = 1.3f)
{
    CTrack track;
    track.points.clear();
    for (int i = 0; i < 8; ++i)
    {
        const float a = static_cast<float>(i) * 6.2831853f / 8.0f;
        track.points.push_back(
            ControlPoint(Pnt3f(radius * std::cos(a), height + swing * std::sin(3.0f * a),
                               middleZ + radius * std::sin(a))));
    }
    track.trainU = trainU;
    return track;
}
