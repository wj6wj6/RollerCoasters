/************************************************************************
     File:        Headlight.h

     Comment:     GLSL shared by OpenGL's lighting shader (AdvancedLighting)
                  and Vulkan's (src/Render/shaders/sun.frag, which carries it as
                  it is: SunParityCheck checks it does), so the train's
                  headlight falls the same way in both.

                  * headlightReach(): how much of the headlight reaches a
                    point, and from which way: a cone round where the lamp
                    points, its edge soft, fading with distance and gone
                    past 110 blocks. SunLight::plan() works out where the
                    lamp is and where it points (Plan::headPos, headDir).
                  * headlightTint(): its colour under the sea, a cool white
                    (its warm white muddied the cyan sea bed into a dull
                    yellow).

                  Pasted into the fragment shader after "#version 120".

                  headlightPose(): where the lamp sits on the train and
                  where it points, for SunLight::plan() and, with
                  Lighting: Classic, ClassicFrame::headlight() (phase 3e
                  of the Video Settings, docs/adr/0032).

*************************************************************************/
#pragma once

#include <cmath>

// From the train's frame (TrainModel::pose: where it is, its forward and
// up, unit length): the lamp on the orange nose, pointing ahead and
// slightly down (`direction` unit length).
inline void headlightPose(const float trainPosition[3], const float forward[3], const float up[3],
                          float position[3], float direction[3])
{
    for (int i = 0; i < 3; ++i)
    {
        position[i] = trainPosition[i] + up[i] * 1.4f + forward[i] * 3.0f;
        direction[i] = forward[i] - up[i] * 0.3f;
    }
    const float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
                                   direction[2] * direction[2]);
    if (length > 0.0f)
        for (int i = 0; i < 3; ++i)
            direction[i] /= length;
}

const char *const kHeadlightGlsl = R"GLSL(
// p: the point; headPos, headDir: the lamp and where it points. toLamp:
// the way from p to the lamp, unit length. 0 outside the beam.
float headlightReach(vec3 p, vec3 headPos, vec3 headDir, out vec3 toLamp)
{
    vec3 offset = headPos - p;
    float d = length(offset);
    toLamp = offset / max(d, 0.0001);
    float cone = smoothstep(0.86, 0.965, dot(-toLamp, headDir));
    float falloff = (1.0 - smoothstep(60.0, 110.0, d)) / (1.0 + d * d * 0.006);
    return cone * falloff;
}

// submerge: 0 above the water, 1 under it.
vec3 headlightTint(float submerge)
{
    return mix(vec3(1.0), vec3(0.62, 0.92, 1.05), submerge);
}
)GLSL";
