/************************************************************************
     File:        TrialProps.cpp

     Comment:     See TrialProps.h.

*************************************************************************/

#include "TrialProps.h"

#include <math.h>

#include "Materials.h"
#include "MatrixMath.h"
#include "PixelArt.h"

namespace
{

using TrainModel::Prop;
using Rgb = unsigned char[3];

// A number from 0 to 1 that is the same every time for the same box.
float roll(int box, int which)
{
    return static_cast<float>(PixelArt::hash(box, which, 863u) % 1000u) / 1000.0f;
}

Prop prop(const Rgb &colour, float glow, int material)
{
    Prop p;
    for (int k = 0; k < 3; ++k)
        p.colour[k] = colour[k];
    p.glow = glow;
    p.material = material;
    return p;
}

// A crystal: a cube standing on its corner, taller than wide, in a second
// one the other way round.
void crystal(std::vector<Prop> &out, const Pnt3f &at, float time, int number)
{
    const Rgb colour = {120, 240, 255};
    const float phase = static_cast<float>(number) * 1.7f;
    for (int half = 0; half < 2; ++half)
    {
        Prop p = prop(colour, 0.75f, Materials::Gem);
        translation(at.x, at.y + 0.35f * sinf(time * 2.0f + phase), at.z, p.model);
        rotate(p.model, time * 70.0f + 40.0f * phase + 45.0f * static_cast<float>(half), 0.0f, 1.0f,
               0.0f);
        scale(p.model, 1.0f, 1.45f, 1.0f);
        rotate(p.model, 54.7f, 1.0f, 0.0f, -1.0f); // a corner down
        scale(p.model, 1.7f, 1.7f, 1.7f);
        out.push_back(p);
    }
}

// Boxes thrown from a point: `count` of them, `age` seconds ago.
struct Burst
{
    int count;
    float life, speed, lift, pull, size;
    bool shrink;
};

void burst(std::vector<Prop> &out, const Pnt3f &from, const Burst &b, float age, int seed,
           const Rgb *colours, int colourCount, float glow)
{
    if (age < 0.0f || age > b.life)
        return;
    for (int i = 0; i < b.count; ++i)
    {
        const int box = seed + i;
        const float way = roll(box, 0) * 6.2831853f, fast = b.speed * (0.3f + 0.7f * roll(box, 1));
        const float up = b.lift * (0.4f + 0.6f * roll(box, 2));
        const float left = 1.0f - age / b.life;
        const float size = b.size * (0.6f + 0.8f * roll(box, 3)) *
                           (b.shrink ? left : sqrtf(left) * (0.5f + age / b.life));
        // (slowed by the air: it covers speed / 2 and hangs)
        const float far = fast * (1.0f - expf(-2.0f * age)) * 0.5f;
        Prop p = prop(colours[i % colourCount], glow * left, Materials::Plain);
        translation(from.x + cosf(way) * far, from.y + up * age - 0.5f * b.pull * age * age,
                    from.z + sinf(way) * far, p.model);
        rotate(p.model, 360.0f * roll(box, 4) + age * 300.0f * (roll(box, 5) - 0.5f), roll(box, 6),
               1.0f, roll(box, 7));
        scale(p.model, size, size * (b.shrink ? 0.35f : 1.0f), size);
        out.push_back(p);
    }
}

// The arch over the end of the stretch: two posts and a chequered board.
void finish(std::vector<Prop> &out, const RidePhysics::Sample &at)
{
    float frame[16];
    identity(frame);
    // (upright, whatever the track does there)
    const float level = sqrtf(at.side.x * at.side.x + at.side.z * at.side.z);
    const float sx = at.side.x / level, sz = at.side.z / level;
    frame[0] = sx;
    frame[2] = sz;
    frame[8] = -sz;
    frame[10] = sx;
    frame[12] = at.position.x;
    frame[13] = at.position.y;
    frame[14] = at.position.z;
    const auto box = [&](float x, float y, float width, float height, float depth,
                         const Rgb &colour) {
        Prop p = prop(colour, 0.0f, Materials::Plain);
        float local[16];
        translation(x, y, 0.0f, local);
        scale(local, width, height, depth);
        multiply(frame, local, p.model);
        out.push_back(p);
    };
    const Rgb post = {96, 62, 38}, white = {245, 245, 240}, black = {34, 34, 38};
    for (const float side : {-1.0f, 1.0f})
        box(side * 4.6f, 3.4f, 0.7f, 9.6f, 0.7f, post);
    for (int row = 0; row < 2; ++row)
        for (int column = 0; column < 8; ++column)
            box(-3.85f + 1.1f * static_cast<float>(column), 7.2f + 1.1f * static_cast<float>(row),
                1.1f, 1.1f, 0.5f, (row + column) % 2 == 0 ? white : black);
}

} // namespace

std::vector<TrainModel::Prop> TrialProps::boxes(const TrialGame &game, float time,
                                                const std::vector<float> &taken)
{
    using Phase = TrialGame::Phase;
    std::vector<Prop> out;
    const std::vector<TrialGame::Crystal> &crystals = game.crystals();
    const Rgb sparkle[2] = {{170, 250, 255}, {255, 255, 255}};
    for (size_t i = 0; i < crystals.size(); ++i)
    {
        const float age = i < taken.size() ? taken[i] : -1.0f;
        if (age < 0.0f)
            crystal(out, crystals[i].position, time, static_cast<int>(i));
        else
            burst(out, crystals[i].position, {18, 0.8f, 16.0f, 7.0f, 14.0f, 0.55f, true}, age,
                  100 * static_cast<int>(i), sparkle, 2, 0.9f);
    }
    const bool lap = game.phase() == Phase::Lap || game.phase() == Phase::LapDone;
    if (!lap && !game.course().samples.empty())
        finish(out, game.course().at(game.course().finish));

    const RidePhysics::Ride &ride = game.ride();
    if (game.phase() == Phase::Failed && ride.outcome() != RidePhysics::Outcome::RolledBack)
    {
        const RidePhysics::Sample at = ride.course().at(ride.failedAt());
        const Pnt3f from(at.position.x, at.position.y + 2.0f, at.position.z);
        const Rgb dust[4] = {{204, 170, 140}, {150, 120, 100}, {236, 222, 205}, {110, 96, 90}};
        burst(out, from, {34, 2.2f, 15.0f, 7.0f, 2.0f, 2.8f, false}, game.since(), 1000, dust, 4,
              0.0f);
        const Rgb fire[2] = {{255, 190, 70}, {255, 120, 40}};
        burst(out, from, {20, 0.8f, 26.0f, 14.0f, 20.0f, 0.7f, true}, game.since(), 2000, fire, 2,
              1.0f);
    }
    if (game.phase() == Phase::Passed || game.phase() == Phase::LapDone)
    {
        const RidePhysics::Sample at = ride.course().at(ride.course().length());
        const Rgb paper[5] = {
            {255, 80, 80}, {255, 210, 60}, {90, 210, 110}, {90, 160, 255}, {240, 130, 230}};
        for (int volley = 0; volley < 3; ++volley)
            for (const float side : {-7.0f, 7.0f})
                burst(out,
                      Pnt3f(at.position.x + at.side.x * side, at.position.y + 4.0f,
                            at.position.z + at.side.z * side),
                      {36, 3.2f, 22.0f, 22.0f, 14.0f, 0.75f, true},
                      game.since() - 0.7f * static_cast<float>(volley),
                      3000 + 100 * volley + (side > 0.0f ? 50 : 0), paper, 5, 0.35f);
    }
    return out;
}
