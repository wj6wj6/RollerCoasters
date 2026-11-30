// Regression checks for rendering caches that avoid redundant per-frame work:
//   * AdvancedLighting::FarShadowState (coarse shadow map grid snap, hysteresis
//     and invalidation on drift, light direction, reach or static scene change)
//   * TrainModel::PlacementCache (car frames cached across render passes until
//     trainU, spline type or control points change)
// Runs without an OpenGL context.

#include "AdvancedLighting.h"
#include "TrainModel.h"

#include <math.h>
#include <stdio.h>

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

bool near(float a, float b, float eps = 1.0e-4f)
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
    expect(near(state.anchor[0], 0.0f) && near(state.anchor[1], 0.0f) &&
               near(state.anchor[2], 0.0f),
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
    expect(near(state.anchor[0], kFarShadowGrid), "new anchor should snap to next grid cell");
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
            expect(near(len, 1.0f, 1.0e-3f), "car frame basis vectors should be unit length");
        }
        const float dotSU = m[0] * m[4] + m[1] * m[5] + m[2] * m[6];
        const float dotSF = m[0] * m[8] + m[1] * m[9] + m[2] * m[10];
        const float dotUF = m[4] * m[8] + m[5] * m[9] + m[6] * m[10];
        expect(near(dotSU, 0.0f, 1.0e-3f) && near(dotSF, 0.0f, 1.0e-3f) &&
                   near(dotUF, 0.0f, 1.0e-3f),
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

int main()
{
    checkFarShadowCache();
    checkTrainPlacementCache();
    if (gFailures > 0)
    {
        fprintf(stderr, "RenderCacheCheck: %d failure(s)\n", gFailures);
        return 1;
    }
    printf("PASS: RenderCacheCheck\n");
    return 0;
}
