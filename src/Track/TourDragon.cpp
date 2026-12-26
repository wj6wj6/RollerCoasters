/************************************************************************
     File:        TourDragon.cpp

     Comment:     The dragon that dives past the train. See TourScenes.h.

*************************************************************************/

#include <algorithm>
#include <math.h>

#include "TourScenes.h"
#include "SeaLife.h"
#include "TourShow.h"

namespace TourShow
{

using Sea::Life;
using Sea::Surface;
using Sea::tourWidth;

namespace
{
// The show uses the same instanced, depth-tested boxes as the sea life.
// Times are local to the show, never the wall clock or the frame number.
// A flat cutout can use the same cube batch as the moving body. Set only
// the two UV axes of its broad faces; no separate geometry per pixel.
void dragonTile(Life &life, float x, float y, int u, float w, int v, float h)
{
    if (life.atlas < 0)
        return;
    auto &b = life.out.back();
    b.picture = life.atlas;
    b.colour[0] = b.colour[1] = b.colour[2] = 255;
    for (int i = 1; i <= 3; ++i)
        b.netU[i] = b.netV[i] = 0;
    b.netU[0] = (x + 0.5f) / tourWidth;
    b.netV[0] = (y + 0.5f) / 128;
    b.netU[u] = w / tourWidth;
    b.netV[v] = h / 128;
}

void dragonCube(Life &life, int column, int row = 96)
{
    if (life.atlas < 0)
        return;
    auto &b = life.out.back();
    b.colour[0] = b.colour[1] = b.colour[2] = 255;
    b.netU[0] = static_cast<float>(column) / tourWidth;
    b.netV[0] = static_cast<float>(row) / 128;
    for (int axis = 1; axis <= 3; ++axis)
    {
        b.netU[axis] = 15.99f / tourWidth;
        b.netV[axis] = 15.99f / 128;
    }
}

void dragonTeeth(Life &life, bool lower)
{
    if (life.atlas < 0)
        return;
    // Each lateral face carries a row. The top, bottom and ends
    // sample the clear border of the strip.
    life.push();
    if (lower)
        life.rotate(180, 0, 0, 1);
    const float root = lower ? -0.18f : -0.75f;
    const float half = lower ? 1.25f : 1.31f;
    life.box(-half, root - (lower ? 0.48f : 0.5f), lower ? -5.1f : -5.91f, half, root,
             lower ? -2.f : -2.25f);
    dragonTile(life, 64, lower ? 80.f : 64.f, 3, 63.5f, 2, 15);
    life.pop();
}
} // namespace

void flyDragon(Life &life, float age, bool calm)
{
    // Dimensions in the neutral pose, before applying the uniform world scale.
    constexpr int tailSegments = 5, neckSegments = 3;
    // Match the neck to the first three tail segments, from the torso outward.
    constexpr auto spineRadius = [](int segment) {
        return 1.29f - 0.184f * static_cast<float>(segment);
    };
    constexpr float torso = 8.5f, tailStep = 4.25f, reach = 18.6f;
    constexpr float shoulder = 1.6f, upperArm = 8.4f, forearm = 8.6f, wingTip = 23;
    static_assert(2 * (shoulder + upperArm + forearm + wingTip) >
                  reach + torso - 3 + tailSegments * tailStep);
    // Integrate a unit tangent backwards from the arch. The climb and dive
    // share one speed budget with forward travel, including on replay.
    constexpr float speed = 27.f, turnRate = -0.14f;
    constexpr float crest = 1.04f;
    const float before = std::fmax(0.f, -age);
    const float approach = TourShow::fade(before, 0.f, 1.6f);
    float forestX = 0, forestY = 0, forestZ = 0;
    if (before > 0)
    {
        // Fixed midpoint intervals keep the same arc on every sample. Beyond
        // 1.6 the tangent is constant, so the last step covers the straight leg.
        constexpr int samples = 40;
        constexpr float step = 1.6f / samples;
        for (int i = 0; i <= samples; ++i)
        {
            const float start = static_cast<float>(i) * step;
            if (start >= before)
                break;
            const float dt = i == samples ? before - start : std::fmin(step, before - start);
            const float t = start + 0.5f * dt;
            const float yaw = 0.56f * TourShow::fade(t, 0.f, 1.6f);
            const float pitch = t < crest ? 0.82f * sinf(3.14159f * t / crest)
                                          : -0.94f * TourShow::fade(t, crest, crest + 0.4f);
            const float horizontal = speed * dt * cosf(pitch);
            forestX -= horizontal * sinf(yaw);
            forestY += speed * dt * sinf(pitch);
            forestZ += horizontal * cosf(yaw);
        }
    }
    constexpr float turnDuration = 1.25f;
    const float turnTime = std::clamp(age, 0.f, turnDuration);
    // Ramp angular velocity at both ends. The centre follows the same
    // constant-speed arc while the long wings ease into and out of the turn.
    constexpr float ramp = 0.26f;
    const float edge = std::fmin(turnTime, turnDuration - turnTime);
    const float eased = edge < ramp ? edge * edge / (2 * ramp) : edge - ramp / 2;
    const float halfTurn = eased * turnDuration / (turnDuration - ramp);
    const float heading =
        turnRate * (turnTime < turnDuration / 2 ? halfTurn : turnDuration - halfTurn);
    const float angle = turnRate * turnTime;
    const float straight = speed * (std::fmax(age, 0.f) - turnTime);
    const float dx = speed / turnRate * (cosf(angle) - 1) - straight * sinf(angle);
    const float dz = -speed / turnRate * sinf(angle) - straight * cosf(angle);
    const float bank = TourShow::fade(age, 0.f, 1.05f);
    life.push();
    // Recover from the dive on the first downstroke. No sustained climb.
    const float stroke = 2.95f * age + 1.68f;
    // The head leads the escape. The pelvis and tail follow later.
    const float pullUp = TourShow::fade(age, 0.62f, 1.84f);
    const float glide = TourShow::fade(age, -0.32f, 0.65f);
    const float level = TourShow::fade(age, 0.18f, 0.94f);
    const float rise = 0.44f * (1 - cosf(2.65f * std::fmax(age, 0.f))) * glide;
    // The wings cycle faster than the body, with the outer joints following.
    const float phase = 5.7f * age + 4.25f;
    // Spend more time lifting and folding the wings than driving them down.
    const float flap = phase - 0.13f * sinf(phase);
    const float recovery = 0.5f + 0.5f * cosf(flap - 0.42f);
    const float turn = sinf(3.14159f * bank);
    const float roll = 14 * approach - 10 * turn + 3 * sinf(stroke) * glide;
    // The shoulder dips under the raised wings. Counter the pitch at the neck
    // so the snout stays aimed at the arch through the last approach stroke.
    const float heavePitch = -2.1f * sinf(flap - 0.18f);
    // Carry the final downstroke over the chase camera, then release it out at sea.
    const float clearance = TourShow::fade(age, 1.52f, 2.28f) - TourShow::fade(age, 2.6f, 3.4f);
    const float drive = sinf(flap);
    const float elbow = sinf(flap - 0.48f);
    const float wrist = sinf(flap - 0.95f);
    life.translate(forestX + dx, 14 + forestY + rise, 1.68f + reach * 1.28f + dz + forestZ);
    life.rotate(57.29578f * (heading - 0.56f * approach), 0, 1, 0);
    life.rotate(roll, 0, 0, 1);
    const float dip = sinf(3.14159f * std::fmin(before / crest, 1.f));
    life.rotate(5 * pullUp - 8 * dip * dip + heavePitch, 1, 0, 0);
    life.scale(1.28f, 1.28f, 1.28f);
    life.colour(42, 44, 49);
    life.box(-1.95f, -1.62f, -3, 1.95f, 1.84f, 1.75f);
    dragonCube(life, 192, 64);
    for (int i = 0; i < 2; ++i)
    {
        const float z = static_cast<float>(i) * 2.f - 1.8f;
        life.colour(76, 78, 83);
        life.box(-0.25f, 1.84f, z, 0.25f, 2.59f, z + 0.9f);
    }
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.translate(shoulder, 1.02f, -2.15f);
        // Open the outside shoulder into the turn, retaining the wrist sweep.
        const float outside = side > 0 ? 0.34f * turn : 0;
        life.rotate(-12 * outside, 1, 0, 0);
        // The elbow sweeps back, then the wrist folds towards the head.
        const float beat = 12 * drive + 17 * clearance;
        life.rotate(-5 * (1 - glide) + beat, 0, 0, 1);
        for (int bone = 0; bone < 2; ++bone)
        {
            const float span = bone ? forearm : upperArm;
            life.push();
            life.rotate(bone ? 39.f - 19 * glide + 8 * elbow : 45.f - 11 * glide, 0, 0, 1);
            life.rotate(bone ? 12.f + 7 * elbow + 12 * recovery
                             : -37.f + 10 * glide - 10 * recovery,
                        0, 1, 0);
            life.colour(36, 38, 43);
            life.box(-0.24f, -0.55f, -0.6f, span + 0.24f, 0.55f, 0.6f);
            life.colour(71, 73, 78);
            life.box(0, -0.12f, 0, span, 0.12f, 7.88f);
            auto &web = life.out.back();
            const auto &root = life.saved.back();
            for (int a = 0; a < 3; ++a)
                web.model[8 + a] = root[8 + a] * 0.54f - root[4 + a] * 0.09f;
            life.pop();
            // Advance to the transformed endpoint without accumulating the bone rotation.
            for (int axis = 0; axis < 3; ++axis)
                life.matrix[12 + axis] += span * web.model[axis];
        }
        // Sweep the outer panel back on recovery, then open it for the power stroke.
        life.rotate(-29 - 3 * outside - 23 * recovery, 0, 1, 0);
        life.rotate(36 - 19 * glide - 12 * outside + 8 * cosf(flap - 0.95f), 1, 0, 0);
        life.rotate(5 + 12 * outside + 14 * wrist - 6 * drive, 0, 0, 1);
        // A single moving wing tip replaces forty strips and separate ribs.
        const float curl = sinf(flap - 1.34f);
        life.colour(71, 73, 78);
        life.box(-0.34f, 0, 0, wingTip, 0, 16.4f + curl);
        // Keep the wrist seam fixed while sweeping the tip behind the arm.
        auto sweep = [&]() {
            auto &wing = life.out.back();
            for (int axis = 0; axis < 3; ++axis)
                wing.model[axis] += (-0.01f + 0.04f * outside) * wing.model[8 + axis];
        };
        sweep();
        // A whole 80 texels per face, with no half-texel overrun into the
        // next wing root at the tip.
        dragonTile(life, 63.5f, 0, 1, 80, 3, 63);
        // The leading spar shares the web transform, including when seen edge-on.
        life.colour(36, 38, 45);
        life.box(0, -0.47f, -0.28f, wingTip * 0.99f, 0.47f, 0.54f);
        sweep();
        // A thumb on the wrist keeps its silhouette when viewed edge on.
        life.rotate(-23 + 11 * curl, 0, 1, 0);
        life.colour(108, 99, 85);
        life.box(-0.4f, -0.44f, -1.18f, 0.4f, 0.44f, 0.24f);
        life.pop();
    }
    life.push();
    // The waist follows the bank before the motion reaches the tail.
    life.translate(0, 0, 1.36f);
    life.rotate(-6 * bank + 3 * sinf(stroke - 0.5f), 0, 1, 0);
    life.rotate(9 * glide * (1 - level) + 5 * pullUp + (4 - 2 * level) * cosf(stroke - 0.5f), 1, 0,
                0);
    constexpr float waist = torso - 3 - 1.36f;
    life.colour(42, 44, 49);
    life.box(-1.72f, -1.46f, -0.32f, 1.72f, 1.57f, waist);
    dragonCube(life, 192, 64);
    life.colour(76, 78, 83);
    life.box(-0.25f, 1.57f, 1.2f, 0.25f, 2.27f, 2.1f);
    // Hips ride on the pelvis. Knees fold forward while the hocks travel aft.
    // Angles are relative to the waist. Convert to joint rotations down the chain.
    const float tuck = TourShow::fade(age, 0.f, 0.66f);
    const float fold = TourShow::fade(age, 0.1f, 0.79f);
    const float trail = TourShow::fade(age, 0.19f, 1.28f);
    const float sway = (1 - 0.8f * tuck) * sinf(stroke - 0.7f);
    const float thigh = 24 + 18 * tuck + 4 * sway;
    const float shin = -43 - 49 * fold + 3 * sway;
    const float foot = 65 - 56 * trail + 2 * sway;
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        life.translate(1.77f, -0.74f, waist - 1.2f);
        life.rotate(thigh, 1, 0, 0);
        life.colour(48, 50, 55);
        life.box(-0.7f, -2.65f, -0.88f, 1, 0.6f, 0.88f);
        life.translate(0, -2.25f, 0);
        life.rotate(shin - thigh, 1, 0, 0);
        life.colour(57, 59, 64);
        life.box(-0.52f, -2.82f, -0.65f, 0.84f, 0.48f, 0.65f);
        life.translate(0.12f, -2.65f, 0);
        life.rotate(foot - shin, 1, 0, 0);
        // Point the textured foot and its toes along local +Z, toward the tail.
        life.scale(1, 1, -1);
        life.colour(48, 50, 55);
        life.box(-0.68f, -1.16f, -1.32f, 0.92f, 0.25f, 0.36f);
        dragonCube(life, 64);
        for (int toe = -1; toe <= 1; ++toe)
        {
            life.push();
            life.translate(0.12f + toe * 0.53f, -0.58f, -1.16f);
            life.rotate((-15 + 10 * trail) * toe, 0, 1, 0);
            life.rotate(14 - 20 * trail, 1, 0, 0);
            life.colour(114, 105, 91);
            life.box(-0.19f, -0.26f, toe == 0 ? -1.65f : -1.26f, 0.19f, 0.26f, 0.23f);
            life.pop();
        }
        life.pop();
    }
    life.translate(0, 0, waist);
    for (int i = 0; i < tailSegments; ++i)
    {
        float k = static_cast<float>(i);
        const float r = spineRadius(i);
        life.rotate((7 - 4 * glide) * sinf(2.1f * age - k * 0.72f) - (7 - 2 * glide) * bank, 0, 1,
                    0);
        // Let the stroke travel down the tail without accumulating an upward bend.
        const float delay = age - 0.32f - 0.16f * k;
        const float ripple =
            TourShow::fade(delay, 0.f, 0.27f) - TourShow::fade(delay, 0.27f, 0.76f);
        const float wave = cosf(stroke - 1.3f - k * 0.75f);
        life.rotate((4 - bank) * wave + 3 * ripple - bank * (1 - level) * (2.1f + 0.4f * k) -
                        (2 + 2 * k) * TourShow::fade(age - k * 0.16f, 0.35f, 1.56f),
                    1, 0, 0);
        life.colour(42, 44, 49);
        life.box(-r, -r, -0.38f, r, r, tailStep);
        dragonCube(life, 192, 64);
        life.colour(80, 82, 87);
        for (float z : {0.f, tailStep / 2})
        {
            life.push();
            life.translate(0, r - 0.12f, z);
            life.rotate(32, 1, 0, 0);
            life.box(-0.21f, -0.15f, -0.31f, 0.21f, 0.88f - 0.025f * k, 0.31f);
            life.pop();
        }
        life.translate(0, 0, tailStep);
    }
    life.pop();
    // Distribute the remaining reach across the neck, preserving contact.
    const float arch = TourShow::fade(age, 0.02f, 0.84f);
    life.translate(0, 0, -2);
    life.rotate(18 * arch + 8 * pullUp - heavePitch * 0.88f, 1, 0, 0);
    const float look = TourShow::fade(age, -1.5f, -0.8f) - TourShow::fade(age, -0.8f, 0.f);
    life.rotate(6 * look - 4 * turn, 0, 1, 0);
    constexpr float headScale = 0.91f;
    constexpr float neckStep = (reach - 2 - 6.9f * headScale) / neckSegments;
    for (int i = 0; i < neckSegments; ++i)
    {
        life.translate(0, 0, -neckStep);
        // The impulse reaches the skull first, then the joints towards the chest.
        const float lag = age - 0.065f * static_cast<float>(neckSegments - i);
        const float flex = TourShow::fade(lag, 0.f, 0.17f) - TourShow::fade(lag, 0.17f, 0.52f);
        life.rotate(-3.3f * (1 - level) - (6 + 2 * pullUp) * arch - 1.8f * flex +
                        (3 - 2.15f * level) * sinf(2.65f * age + static_cast<float>(i)),
                    1, 0, 0);
        life.push();
        const float r = spineRadius(i);
        life.colour(49, 51, 56);
        life.box(-r, -r, -0.55f, r, r, neckStep + 0.25f);
        dragonCube(life, 192, 64);
        life.colour(42, 43, 47);
        life.rotate(4, 1, 0, 0);
        life.box(-0.21f, r - 0.12f, -0.2f, 0.21f, r + 0.84f, neckStep * 0.54f);
        life.pop();
    }
    life.rotate(-0.75f * roll, 0, 0, 1);
    life.rotate(-4 * bank + 5 * look - 5 * turn, 0, 1, 0);
    // Briefly compress the neck on impact, then let the head lead the exit.
    const float recoil = TourShow::fade(age, 0.f, 0.15f) - TourShow::fade(age, 0.15f, 0.48f);
    life.rotate(-14 * arch + 6 * pullUp - 8 * recoil, 1, 0, 0);
    life.scale(headScale * 1.06f, headScale * 1.04f, headScale * 1.15f);
    life.colour(46, 48, 53);
    // One uninterrupted plane from the skull to the end of the upper jaw.
    life.box(-1.36f, -0.76f, -6, 1.36f, 1.65f, 1);
    dragonCube(life, 128);
    dragonTeeth(life, false);
    for (int side : {-1, 1})
    {
        life.push();
        life.scale(static_cast<float>(side), 1, 1);
        // Keep the short horn tips behind the eyes and swept back over the neck.
        life.translate(1.02f, 1.48f, 0.36f);
        life.rotate(58, 1, 0, 0);
        life.colour(58, 56, 54);
        life.box(-0.26f, -0.22f, -0.28f, 0.26f, 1.32f, 0.28f);
        life.pop();
    }
    life.push();
    // Half-angle bisects the open jaw so the throat meets both lips.
    life.translate(0, -0.78f, -0.48f);
    const float gape = calm ? 5 : 31 + 6 * TourShow::fade(age, -0.12f, 0.44f) + 9 * pullUp;
    life.rotate(-gape / 2, 1, 0, 0);
    if (life.atlas >= 0)
    {
        // Limit the throat to the hinge so the space between the teeth stays open.
        constexpr float depth = 0.84f;
        const float h = depth * tanf(gape * 0.00872664626f);
        life.box(-1.08f, -h, -depth, 1.08f, h, 0);
        dragonTile(life, 224, 0, 3, 15.5f, 2, 31);
    }
    life.rotate(-gape / 2, 1, 0, 0);
    // Turn the lip toward the upper jaw and anchor the teeth on its rim.
    life.push();
    life.rotate(180, 0, 0, 1);
    if (life.atlas >= 0)
        life.colour(255, 255, 255);
    else
        life.colour(41, 43, 48);
    life.box(-1.31f, -0.18f, -5.26f, 1.31f, 0.74f, 0.62f);
    dragonCube(life, 192);
    life.surface = Surface::Scales;
    life.pop();
    dragonTeeth(life, true);
    life.colour(115, 24, 42);
    life.box(-0.96f, 0.17f, -5.08f, 0.96f, 0.22f, -0.1f);
    life.pop();
    life.pop();
}

} // namespace TourShow
