// Regression checks for rendering caches that avoid redundant per-frame work:
//   * AdvancedLighting::FarShadowState (coarse shadow map grid snap, hysteresis
//     and invalidation on drift, light direction, reach or static scene change)
//   * TrainModel::PlacementCache (car frames cached across render passes until
//     trainU, spline type or control points change), vehiclePositions() and
//     when the train goes into the coarse shadow map
// Runs without an OpenGL context.

#include "AdvancedLighting.h"
#include "TrainModel.h"

#include <math.h>
#include <stdio.h>
#include <vector>

namespace
{

int gFailures = 0;

void expect(bool condition, const char *message)
{
    if (!condition)
    {
        fprintf(stderr, "FAIL: %s\n", message);
        ++gFailures;
    }
}

bool approx(float a, float b, float eps = 1.0e-4f)
{
    return fabsf(a - b) <= eps;
}

void checkFarShadowCache()
{
    AdvancedLighting::FarShadowState state;
    const float sunA[3] = {0.5f, 0.7f, 0.51f};
    const float sunB[3] = {0.4f, 0.7f, 0.59f};
    const float reach = 600.0f;
    const uint64_t keyA = 12345ull;
    const uint64_t keyB = 67890ull;

    // First call must request an update and snap the anchor to kFarShadowGrid.
    const float f0[3] = {20.0f, 10.0f, -15.0f};
    expect(state.update(f0, sunA, reach, keyA), "first far-shadow update should be dirty");
    expect(!state.valid, "valid must stay false until the shadow pass completes");
    expect(approx(state.anchor[0], 0.0f) && approx(state.anchor[1], 0.0f) &&
               approx(state.anchor[2], 0.0f),
           "initial anchor should snap to nearest kFarShadowGrid multiple");

    // Simulate endShadowPass(1) marking the cached texture valid.
    state.valid = true;

    // Small movement inside the hysteresis band reuses the cached map.
    const float fNear[3] = {50.0f, 15.0f, -40.0f};
    expect(!state.update(fNear, sunA, reach, keyA), "small focus move should keep far cache");
    expect(state.valid, "valid should remain true on cache hit");

    // Crossing half a grid cell (60) but staying within kFarShadowDrift (90)
    // must still hit cache so oscillating across a cell boundary does not ping-pong.
    const float fEdge[3] = {kFarShadowGrid * 0.5f + 5.0f, 0.0f, 0.0f};
    expect(!state.update(fEdge, sunA, reach, keyA),
           "crossing half-grid within hysteresis band should still hit cache");

    // Drifting beyond kFarShadowDrift forces a redraw and snaps to the new grid cell.
    const float fFar[3] = {kFarShadowDrift + 2.0f, 0.0f, 0.0f};
    expect(state.update(fFar, sunA, reach, keyA), "drift past kFarShadowDrift should redraw");
    expect(!state.valid, "redrawing after drift clears valid until rendered");
    expect(approx(state.anchor[0], kFarShadowGrid), "new anchor should snap to next grid cell");
    state.valid = true;

    // Turning back toward the old boundary stays well inside the new cell's hysteresis.
    const float fBack[3] = {kFarShadowDrift - 10.0f, 0.0f, 0.0f};
    expect(!state.update(fBack, sunA, reach, keyA),
           "stepping back across the old threshold must not ping-pong");

    // Sun direction change invalidates the cache.
    expect(state.update(fBack, sunB, reach, keyA), "light direction change should redraw");
    state.valid = true;
    expect(!state.update(fBack, sunB, reach, keyA), "steady new sun should cache again");

    // Static scene fingerprint change (track edit, scenery/water toggle) invalidates cache.
    expect(state.update(fBack, sunB, reach, keyB), "static scene key change should redraw");
    state.valid = true;

    // Caster reach change invalidates cache.
    expect(state.update(fBack, sunB, reach + 50.0f, keyB), "caster reach change should redraw");
    state.valid = true;

    // Explicit invalidation (as when switching worlds) forces a redraw on next prepare.
    state.valid = false;
    expect(state.update(fBack, sunB, reach + 50.0f, keyB), "invalidated cache must redraw");
}

void checkTrainPlacementCache()
{
    CTrack track;
    track.resetPoints();
    track.trainU = 0.5f;

    TrainModel::PlacementCache cache;
    expect(cache.update(track, TRACK_SPLINE_BSPLINE),
           "first PlacementCache::update should compute car placements");
    expect(cache.valid, "PlacementCache should be valid after computing");

    // Snapshot computed frames to verify cache hits preserve them identically.
    TrainModel::CarPlacement firstPass[TrainModel::PlacementCache::kVehicleCount];
    for (int i = 0; i < TrainModel::PlacementCache::kVehicleCount; ++i)
    {
        firstPass[i] = cache.cars[i];
        const float *m = firstPass[i].frame;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float x = m[axis * 4 + 0], y = m[axis * 4 + 1], z = m[axis * 4 + 2];
            const float len = sqrtf(x * x + y * y + z * z);
            expect(approx(len, 1.0f, 1.0e-3f), "car frame basis vectors should be unit length");
        }
        const float dotSU = m[0] * m[4] + m[1] * m[5] + m[2] * m[6];
        const float dotSF = m[0] * m[8] + m[1] * m[9] + m[2] * m[10];
        const float dotUF = m[4] * m[8] + m[5] * m[9] + m[6] * m[10];
        expect(approx(dotSU, 0.0f, 1.0e-3f) && approx(dotSF, 0.0f, 1.0e-3f) &&
                   approx(dotUF, 0.0f, 1.0e-3f),
               "car frame basis vectors should be mutually orthogonal");
    }

    // Consecutive vehicles should be separated along the track (~4.6 units chord on gentle curve).
    for (int i = 1; i < TrainModel::PlacementCache::kVehicleCount; ++i)
    {
        const float dx = firstPass[i].frame[12] - firstPass[i - 1].frame[12];
        const float dy = firstPass[i].frame[13] - firstPass[i - 1].frame[13];
        const float dz = firstPass[i].frame[14] - firstPass[i - 1].frame[14];
        const float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        expect(dist > 4.2f && dist < 4.7f, "adjacent train cars should be spaced ~4.6 units apart");
    }

    // Repeated passes in the same frame must hit the cache and preserve data identically.
    expect(!cache.update(track, TRACK_SPLINE_BSPLINE),
           "same trainU, spline and points should hit PlacementCache");
    for (int i = 0; i < TrainModel::PlacementCache::kVehicleCount; ++i)
    {
        for (int k = 0; k < 16; ++k)
            expect(cache.cars[i].frame[k] == firstPass[i].frame[k],
                   "cached car frame should be unchanged on cache hit");
        expect(cache.cars[i].climb == firstPass[i].climb && cache.cars[i].turn == firstPass[i].turn,
               "cached climb/turn should be unchanged on cache hit");
    }

    // Advancing the train must miss cache and move the lead car.
    track.trainU = 1.0f;
    expect(cache.update(track, TRACK_SPLINE_BSPLINE), "advancing trainU should recompute");
    const float moved = fabsf(cache.cars[0].frame[12] - firstPass[0].frame[12]) +
                        fabsf(cache.cars[0].frame[13] - firstPass[0].frame[13]) +
                        fabsf(cache.cars[0].frame[14] - firstPass[0].frame[14]);
    expect(moved > 1.0f, "advancing trainU should move the lead car");

    // Switching spline type must miss cache.
    expect(cache.update(track, TRACK_SPLINE_CARDINAL), "changing spline should recompute");
    expect(!cache.update(track, TRACK_SPLINE_CARDINAL), "same Cardinal spline should hit cache");

    // Moving a control point must miss cache.
    track.points[0].pos.y += 5.0f;
    expect(cache.update(track, TRACK_SPLINE_CARDINAL), "moving a control point should recompute");

    // Fewer than 4 control points invalidates the cache safely.
    track.points.resize(3);
    expect(!cache.update(track, TRACK_SPLINE_CARDINAL),
           "track with < 4 points should not report recomputed");
    expect(!cache.valid, "track with < 4 points should clear valid");
}

} // namespace

// The train goes into the coarse map only while its shadow reaches past the
// part of the fine map the shader takes as its own.
void checkFarTrain()
{
    // light from straight above: the light's view across is x and z
    const float overhead[3] = {0.0f, 1.0f, 0.0f};
    const float centre[3] = {0.0f, 0.0f, 0.0f};
    const float core = kFineShadowCore * kShadowReach;
    const float atCentre[3] = {0.0f, 0.0f, 0.0f};
    expect(!AdvancedLighting::reachesPastFineShadow(overhead, centre, atCentre, 10.0f),
           "a train at the fine map's centre stays out of the coarse map");
    const float inside[3] = {core - 20.0f, 0.0f, 0.0f};
    expect(!AdvancedLighting::reachesPastFineShadow(overhead, centre, inside, 10.0f),
           "a train well inside the fine map stays out of the coarse map");
    expect(AdvancedLighting::reachesPastFineShadow(overhead, centre, inside, 30.0f),
           "a train whose sphere crosses the fine map's core goes into the coarse map");
    const float beyond[3] = {0.0f, 0.0f, kShadowReach * 2.0f};
    expect(AdvancedLighting::reachesPastFineShadow(overhead, centre, beyond, 10.0f),
           "a train beyond the fine map goes into the coarse map");
    // along the light the shadow does not move across the map
    const float above[3] = {0.0f, kShadowReach * 3.0f, 0.0f};
    expect(!AdvancedLighting::reachesPastFineShadow(overhead, centre, above, 10.0f),
           "height along the light does not move the train's shadow across the map");

    // a low evening sun from the west: across is z (and height), x is along it
    const float evening[3] = {-0.96f, 0.28f, 0.0f};
    const float west[3] = {-kShadowReach * 3.0f, kShadowReach * 3.0f * 0.28f / 0.96f, 0.0f};
    expect(!AdvancedLighting::reachesPastFineShadow(evening, centre, west, 10.0f),
           "a train up the light's ray from the centre casts its shadow inside the fine map");
    const float south[3] = {0.0f, 0.0f, kShadowReach};
    expect(AdvancedLighting::reachesPastFineShadow(evening, centre, south, 10.0f),
           "a train across the light's view from the centre goes into the coarse map");
}

// vehiclePositions() gives the cars where draw() puts them.
void checkVehiclePositions()
{
    CTrack track;
    track.trainU = 1.3f;
    std::vector<float> cars;
    TrainModel::vehiclePositions(track, TRACK_SPLINE_BSPLINE, cars);
    TrainModel::PlacementCache cache;
    cache.update(track, TRACK_SPLINE_BSPLINE);
    expect(cars.size() == 3 * TrainModel::PlacementCache::kVehicleCount,
           "vehiclePositions gives every vehicle");
    for (int i = 0; i < TrainModel::PlacementCache::kVehicleCount && 3 * i + 2 < (int)cars.size();
         ++i)
        for (int k = 0; k < 3; ++k)
            expect(cars[3 * i + k] == cache.cars[i].frame[12 + k],
                   "vehiclePositions matches the cached car frames");
    track.trainU = 2.1f;
    TrainModel::vehiclePositions(track, TRACK_SPLINE_BSPLINE, cars);
    cache.update(track, TRACK_SPLINE_BSPLINE);
    expect(cars.size() >= 3 && cars[0] == cache.cars[0].frame[12] &&
               cars[2] == cache.cars[0].frame[14],
           "vehiclePositions follows the train");
}

int main()
{
    checkFarShadowCache();
    checkTrainPlacementCache();
    checkFarTrain();
    checkVehiclePositions();
    if (gFailures > 0)
    {
        fprintf(stderr, "RenderCacheCheck: %d failure(s)\n", gFailures);
        return 1;
    }
    printf("PASS: RenderCacheCheck\n");
    return 0;
}
