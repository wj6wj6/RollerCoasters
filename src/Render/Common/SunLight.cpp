/************************************************************************
     File:        SunLight.cpp

     Comment:     See SunLight.h. No OpenGL: the sums only.

*************************************************************************/
#include "SunLight.h"

#include "Headlight.h"
#include "TourShow.h"
#include "TourScenes.h"
#include "TourStory.h"
#include "MatrixMath.h"

#include <math.h>

namespace
{
void normalize3(float v[3])
{
    const float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-6f)
    {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

void cross3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

float clamp01(float x)
{
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

float smoothstep(float e0, float e1, float x)
{
    const float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

void mix3(const float a[3], const float b[3], float t, float out[3])
{
    for (int i = 0; i < 3; ++i)
        out[i] = a[i] + (b[i] - a[i]) * t;
}

// The light's view across (s) and up (u), as the shadow cameras look.
void lightAxes(const float lightDir[3], const float *&up, float s[3], float u[3])
{
    static const float upY[3] = {0.0f, 1.0f, 0.0f};
    static const float upZ[3] = {0.0f, 0.0f, 1.0f};
    up = fabsf(lightDir[1]) > 0.99f ? upZ : upY;
    const float f[3] = {-lightDir[0], -lightDir[1], -lightDir[2]};
    cross3(f, up, s);
    normalize3(s);
    cross3(s, f, u);
}

// One shadow camera: from `reach` back along the light, looking at centre,
// `radius` either side. snap: moved across in whole texels, so the shadows'
// edges do not crawl as the camera (and with it the centre) moves.
void makeCascade(const float lightDir[3], float centre[3], float radius, float reach, int size,
                 float biasUnits, bool snap, SunLight::Cascade &cascade)
{
    const float *up = nullptr;
    float s[3], u[3];
    lightAxes(lightDir, up, s, u);
    const float texelWorld = 2.0f * radius / static_cast<float>(size);
    const float cs = dot3(s, centre), cu = dot3(u, centre);
    const float ds = floorf(cs / texelWorld + 0.5f) * texelWorld - cs;
    const float du = floorf(cu / texelWorld + 0.5f) * texelWorld - cu;
    if (snap)
        for (int i = 0; i < 3; ++i)
            centre[i] += s[i] * ds + u[i] * du;
    const float eye[3] = {centre[0] + lightDir[0] * reach, centre[1] + lightDir[1] * reach,
                          centre[2] + lightDir[2] * reach};
    lookAt(eye, centre, up, cascade.view);
    // Receivers may lie far behind the casters (long evening shadows on the
    // ground), so the far plane is generous.
    const float nearPlane = 1.0f;
    const float farPlane = reach * 2.0f + 400.0f;
    ortho(-radius, radius, -radius, radius, nearPlane, farPlane, cascade.projection);
    // clip space -1..1 to texture coordinates and depth 0..1
    float bias[16];
    identity(bias);
    bias[0] = bias[5] = bias[10] = 0.5f;
    bias[12] = bias[13] = bias[14] = 0.5f;
    float viewProj[16];
    multiply(cascade.projection, cascade.view, viewProj);
    multiply(bias, viewProj, cascade.matrix);
    cascade.normalOffset = texelWorld * 1.5f;
    cascade.depthBias = biasUnits / (farPlane - nearPlane);
    cascade.texel = 1.0f / static_cast<float>(size);
}
} // namespace

bool FarShadowState::update(const float focus[3], const float dir[3], float casterReach,
                            uint64_t key)
{
    bool dirty = !valid || key != sceneKey || fabsf(casterReach - reach) > 1.0e-3f;
    if (!dirty)
    {
        for (int i = 0; i < 3; ++i)
            if (fabsf(dir[i] - lightDir[i]) > 1.0e-4f ||
                fabsf(focus[i] - anchor[i]) > kFarShadowDrift)
            {
                dirty = true;
                break;
            }
    }
    if (!dirty)
        return false;
    for (int i = 0; i < 3; ++i)
    {
        anchor[i] = floorf(focus[i] / kFarShadowGrid + 0.5f) * kFarShadowGrid;
        lightDir[i] = dir[i];
    }
    reach = casterReach;
    sceneKey = key;
    valid = false;
    return true;
}

namespace SunLight
{
float haze(float sunHeight, float rain)
{
    // (from the end of the twilight to the sun 0.45 under: about 19:15 to
    // 20:10, after the dusk glow)
    return 0.0009f + 0.0007f * smoothstep(SunLight::kTwilightEnd, -0.45f, sunHeight) +
           0.0016f * clamp01(rain);
}

float fogDensity(const LightingFrame &frame)
{
    // Under water the fog is drawn by the post effects instead.
    if (frame.orthographic || frame.cameraUnderwater)
        return 0.0f;
    float sun[3];
    sunDirection(frame.timeOfDay, sun);
    return haze(sun[1], frame.rain);
}

void sunDirection(float timeOfDay, float dir[3])
{
    float hour = fmodf(timeOfDay, 24.0f);
    if (hour < 0.0f)
        hour += 24.0f;
    const float angle = (hour - 6.0f) / 12.0f * 3.14159265f;
    dir[0] = cosf(angle);
    dir[1] = sinf(angle) * 0.9f;
    dir[2] = 0.4f;
    normalize3(dir);
}

void skyColor(float timeOfDay, float rgb[3])
{
    float sun[3];
    sunDirection(timeOfDay, sun);
    const float day = smoothstep(-0.14f, 0.22f, sun[1]);
    // the golden hour: strongest with the sun on the horizon, gone by the
    // time it is a third of the way up, and fading out after it has set
    const float dusk = (1.0f - smoothstep(0.04f, 0.42f, sun[1])) *
                       smoothstep(SunLight::kTwilightEnd, -0.02f, sun[1]);

    const float night[3] = {0.035f, 0.05f, 0.12f};
    const float noon[3] = {0.50f, 0.72f, 0.95f};
    const float sunset[3] = {0.38f, 0.11f, 0.06f}; // a deep red, as in the user's sunset reference
    float base[3];
    mix3(night, noon, day, base);
    // (squared: the noon blue and the sunset orange mixed half and half
    // make a grey, and with the sun still a sixth of the way up, at 16:48
    // and 07:12, the horizon and the haze over the sea were a milky
    // lavender; this way they stay blue until the golden hour is near)
    mix3(base, sunset, dusk * dusk * 0.85f, rgb);
}

void sphereRect(const float matrix[16], int size, const float centre[3], float radius, int rect[4])
{
    // the light is orthographic: the sphere covers a disc, as wide across
    // the map as the matrix scales a world unit
    const float scale =
        sqrtf(matrix[0] * matrix[0] + matrix[4] * matrix[4] + matrix[8] * matrix[8]);
    const float extent = (radius * scale) * static_cast<float>(size) + 2.0f;
    for (int axis = 0; axis < 2; ++axis)
    {
        const float c = (matrix[axis] * centre[0] + matrix[4 + axis] * centre[1] +
                         matrix[8 + axis] * centre[2] + matrix[12 + axis]) *
                        static_cast<float>(size);
        const float low = floorf(c - extent);
        const float high = ceilf(c + extent);
        rect[axis] = static_cast<int>(fminf(fmaxf(low, 0.0f), static_cast<float>(size)));
        rect[2 + axis] = static_cast<int>(fminf(fmaxf(high, 0.0f), static_cast<float>(size)));
    }
}

void TrainStamp::update(const Plan &plan, const LightingFrame &frame, int farSize)
{
    needed = false;
    whole = false;
    trainKey = frame.trainKey;
    if (!plan.farUsed)
        return;
    // Again when the map under it is drawn again, or the train moves in
    // it, or comes out of it (its shadow wiped off).
    whole = plan.farNeedsUpdate;
    needed = whole || (plan.farTrain ? (!hasTrain || key != trainKey) : hasTrain);
    if (plan.farTrain)
        sphereRect(plan.coarse.matrix, farSize, frame.trainCenter, frame.trainRadius, trainRect);
}

void TrainStamp::drawn(bool farTrain)
{
    needed = false;
    whole = false;
    hasTrain = farTrain;
    key = trainKey;
    for (int i = 0; i < 4; ++i)
        rect[i] = trainRect[i];
}

bool reachesPastFineShadow(const float lightDir[3], const float fineCenter[3],
                           const float centre[3], float radius)
{
    // the light's view across, as plan() sets it up
    const float *up = nullptr;
    float s[3], u[3];
    lightAxes(lightDir, up, s, u);
    const float d[3] = {centre[0] - fineCenter[0], centre[1] - fineCenter[1],
                        centre[2] - fineCenter[2]};
    const float across = fmaxf(fabsf(dot3(s, d)), fabsf(dot3(u, d)));
    return across + radius > kFineShadowCore * kShadowReach;
}

void plan(const LightingFrame &frame, int fineSize, int farSize, FarShadowState &farState,
          Plan &out, bool trainApart)
{
    out.farUsed = false;
    out.farNeedsUpdate = false;
    out.farTrain = false;
    SkyState &sky = out.sky;
    sky.awakening = frame.awakening;
    // Follow the visible guide, including seeks, its blackout and the final star.
    const float cue = frame.guideCue;
    sky.tourDive = cue >= 60.f && cue <= 64.f;
    for (int k = 0; k < 3; ++k)
    {
        out.guidePos[k] = frame.lampPosition[k];
        out.guideColor[k] = frame.lampColor[k];
    }
    if (cue >= 0 && cue < TourShow::lightHome)
    {
        using namespace TourShow;
        const auto point = storyLight(cue);
        const float seconds = static_cast<float>(elapsedAt(cue));
        const float burst = fade(cue, lightBack, lightBack + 0.15f) *
                            (1 - fade(cue, lightBack + 0.15f, lightBack + 0.75f));
        const float power = fade(seconds, 0.1f, 1.2f) * (1 - storyDark(cue)) *
                            (1 - fade(cue, lightHome - 0.1f, lightHome)) *
                            (1 - 0.65f * storyFear(cue)) * (1 + 1.5f * burst);
        float tint[3] = {1.f, 0.62f, 0.20f};
        for (const auto &gift : gifts)
        {
            const float weight = fade(cue, gift.cue, gift.cue + 0.42f);
            for (int k = 0; k < 3; ++k)
                tint[k] +=
                    weight * (static_cast<float>(storyColours[gift.colour][k]) / 255.f - tint[k]);
        }
        for (int k = 0; k < 3; ++k)
        {
            out.guidePos[k] = point[k];
            out.guideColor[k] = power * (tint[k] + (1 - tint[k]) * fade(cue, 105, 115));
        }
    }

    float sun[3];
    sunDirection(frame.timeOfDay, sun);
    float *lightDir = sky.lightDir;
    float *lightColor = sky.lightColor;
    for (int i = 0; i < 3; ++i)
        sky.sunDir[i] = sun[i];
    // The moon rises in the east as the sun sets in the west, a little to
    // the other side of the sky, so the two never overlap.
    sky.moonDir[0] = -sun[0];
    sky.moonDir[1] = -sun[1];
    sky.moonDir[2] = -sun[2];
    // (a low moon, at most about 33 degrees up: high overhead it lit every
    // top alike and the night had no lit and shaded sides; SkyHorizon.h's
    // skyMoonDir() works it out the same way: change the two together)
    if (sky.moonDir[1] > 0.55f)
    {
        const float flat = sqrtf(sky.moonDir[0] * sky.moonDir[0] + sky.moonDir[2] * sky.moonDir[2]);
        const float k = flat > 1e-4f ? 0.835f / flat : 0.0f;
        sky.moonDir[0] = flat > 1e-4f ? sky.moonDir[0] * k : 0.835f;
        sky.moonDir[2] *= k;
        sky.moonDir[1] = 0.55f;
    }
    const float day = smoothstep(-0.04f, 0.16f, sun[1]);
    const float dusk = (1.0f - smoothstep(0.04f, 0.42f, sun[1])) *
                       smoothstep(SunLight::kTwilightEnd, -0.02f, sun[1]);
    // the lamps come on as the sun sets, and earlier under a rain sky
    out.daylight = smoothstep(0.02f, 0.3f, sun[1]) * (1.0f - 0.45f * clamp01(frame.rain));

    // The sun lights the scene by day: deep orange on the horizon, golden
    // a little higher, white by mid morning. The moon (opposite side, cool
    // blue, bright enough to see by) lights it by night. Shadows always come
    // from whichever one is up.
    // The sun's light goes with its square: it dims as the square sinks
    // through the horizon and is gone with it, and the moon's fades in from
    // there. (It went on for a while after the sky had stopped drawing the
    // square, and came before it at dawn: the land lit warm, from a sun no
    // one could see.)
    const float sunSet = -0.035f; // the square's half height
    sky.sunUp = sun[1] > sunSet;
    const float sinking = smoothstep(sunSet, -sunSet, sun[1]);
    if (sky.sunUp)
    {
        const float white[3] = {1.0f, 0.96f, 0.88f};
        const float golden[3] = {1.0f, 0.68f, 0.36f};
        const float ember[3] = {1.0f, 0.42f, 0.14f};
        const float high = smoothstep(0.12f, 0.5f, sun[1]);
        const float low = 1.0f - smoothstep(0.0f, 0.14f, sun[1]);
        float warm[3];
        mix3(golden, ember, low, warm);
        mix3(warm, white, high, lightColor);
        // (1.35, as before #89: at 1.65 the sunlit faces and the haze
        // round them went milky white at sunrise and the snow lost its
        // shading; the dusk forest keeps its warm light without it)
        for (int i = 0; i < 3; ++i)
        {
            lightColor[i] *= 1.35f * day * sinking;
            lightDir[i] = sun[i];
        }
    }
    else
    {
        // (the night's main light, cool and clear, with the sky's own light
        // kept low below it, so the night has lit and shaded sides)
        const float moon[3] = {0.17f, 0.22f, 0.40f};
        // (fades in as the sun goes down and the twilight with it)
        const float up = smoothstep(sunSet, SunLight::kTwilightEnd, sun[1]);
        for (int i = 0; i < 3; ++i)
        {
            lightColor[i] = moon[i] * up;
            lightDir[i] = sky.moonDir[i];
        }
    }
    // Keep the light a little above the horizon so shadows stay finite.
    if (lightDir[1] < 0.12f)
    {
        lightDir[1] = 0.12f;
        normalize3(lightDir);
    }

    // Light from the sky itself: crisp cerulean shadow fill by day, cool
    // twilight indigo-rose at golden hour so warm sunlight pops, and clear
    // moonlit indigo at night, low under the moon's own light.
    const float nightSky[3] = {0.026f, 0.034f, 0.064f};
    const float daySky[3] = {0.20f, 0.29f, 0.46f};
    const float duskSky[3] = {0.22f, 0.19f, 0.30f};
    mix3(nightSky, daySky, day, out.skyAmbient);
    mix3(out.skyAmbient, duskSky, dusk * 0.65f, out.skyAmbient);
    const float nightGround[3] = {0.009f, 0.012f, 0.021f};
    const float dayGround[3] = {0.10f, 0.11f, 0.10f};
    const float duskGround[3] = {0.14f, 0.09f, 0.06f};
    mix3(nightGround, dayGround, day, out.groundAmbient);
    mix3(out.groundAmbient, duskGround, dusk * 0.5f, out.groundAmbient);

    float skyRgb[3];
    skyColor(frame.timeOfDay, skyRgb);
    for (int i = 0; i < 3; ++i)
        out.fogColor[i] = powf(skyRgb[i], 2.2f);

    const float nightZenith[3] = {0.004f, 0.007f, 0.025f};
    const float dayZenith[3] = {0.065f, 0.21f, 0.66f};
    // (a dark wine red overhead at dusk, as in the user's sunset reference;
    // the deep blue before made the evening sky pastel)
    const float duskZenith[3] = {0.07f, 0.02f, 0.055f};
    mix3(nightZenith, dayZenith, day, sky.zenith);
    mix3(sky.zenith, duskZenith, dusk * 0.8f, sky.zenith);
    for (int i = 0; i < 3; ++i)
        sky.horizon[i] = out.fogColor[i];
    sky.day = day;
    sky.dusk = dusk;
    // The tour holds the sun still over the bay. Let the afterglow recede
    // without moving shadows or changing the sun/moon handoff. Use show
    // time so seeking and replay give the same sky and water reflection.
    if (cue > 96.f)
    {
        const float clear = 1.f - clamp01(frame.rain);
        const float bay = TourShow::fade(cue, 96.f, 104.f) * clear * dusk;
        const float late = TourShow::fade(cue, 104.f, 119.f);
        const float evening[3] = {0.032f, 0.060f, 0.19f};
        const float twilight[3] = {0.006f, 0.014f, 0.065f};
        const float peach[3] = {0.64f, 0.245f, 0.12f};
        const float violet[3] = {0.135f, 0.086f, 0.18f};
        const float fill[3] = {0.065f, 0.083f, 0.16f};
        float top[3], band[3];
        mix3(evening, twilight, late, top);
        mix3(peach, violet, late, band);
        mix3(sky.zenith, top, bay, sky.zenith);
        mix3(sky.horizon, band, bay, sky.horizon);
        mix3(out.skyAmbient, fill, bay * late, out.skyAmbient);
        sky.dusk *= 1.f - bay * (0.52f + 0.38f * late);
        for (int i = 0; i < 3; ++i)
            out.fogColor[i] = sky.horizon[i];
    }
    // (the night's own effects wait for the dusk to fade: the lamps' weight,
    // daylight, falls at sunset and in the rain, when the sky is still lit;
    // and none while the sun's square is still up)
    sky.night = 1.0f - smoothstep(SunLight::kTwilightEnd, sunSet, sun[1]);

    // Scattered light from the shells, shared by the direct and reflected
    // views. Only the diffuse bounce and low haze respond. Keep the moon,
    // shadow direction and exposure steady. Overlapping shells roll off.
    if (cue >= 105.f && cue < TourShow::duration)
    {
        using namespace TourShow;
        float bounce[3]{};
        for (int k = 0; k < shellCount; ++k)
        {
            const Shell shell = tourShell(k);
            const float age = cue - shell.time;
            if (age <= 0 || age >= 0.64f)
                continue;
            const float pulse = fade(age, 0, 0.095f) * (1 - fade(age, 0.095f, 0.64f));
            const float power = pulse * (shell.radius / 32.f) * (1 - fade(cue, 119.58f, duration));
            for (int i = 0; i < 3; ++i)
            {
                const float channel = static_cast<float>(storyColours[shell.colour][i]) / 255.f;
                bounce[i] += power * channel * channel;
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            const float light = bounce[i] / (1.f + bounce[i]);
            out.skyAmbient[i] += 0.16f * light;
            out.groundAmbient[i] += 0.055f * light;
            sky.horizon[i] += 0.08f * light;
            out.fogColor[i] = sky.horizon[i];
        }
    }

    // Rain: the clouds close in, so the sun dims and the sky, the fog and
    // the light from the sky all turn grey.
    const float rain = clamp01(frame.rain);
    sky.overcast = rain;
    if (rain > 0.0f)
    {
        const float grey[3] = {0.16f * day + 0.004f, 0.18f * day + 0.005f, 0.21f * day + 0.008f};
        const float blend = 0.8f * rain;
        for (int i = 0; i < 3; ++i)
        {
            lightColor[i] *= 1.0f - 0.65f * rain;
            sky.zenith[i] += (grey[i] * 0.8f - sky.zenith[i]) * blend;
            sky.horizon[i] += (grey[i] * 1.6f - sky.horizon[i]) * blend;
            out.fogColor[i] = sky.horizon[i];
            out.skyAmbient[i] += (grey[i] * 1.5f - out.skyAmbient[i]) * blend * 0.6f;
        }
    }
    // the sun's own colour, for the glow round it in the fog: none at night
    for (int i = 0; i < 3; ++i)
        out.sunColor[i] = sky.sunUp ? lightColor[i] : 0.0f;
    out.fogDensity = fogDensity(frame);

    // Orthographic light camera. With a focus it covers the ground round
    // the point the camera looks at; otherwise (the top view) every shadow
    // caster.
    float center[3];
    float radius = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        center[i] = 0.5f * (frame.casterMin[i] + frame.casterMax[i]);
        const float half = 0.5f * (frame.casterMax[i] - frame.casterMin[i]);
        radius += half * half;
    }
    radius = sqrtf(radius) + 2.0f;
    // how far back towards the light casters may stand: the whole box
    const float reach = radius * 2.0f;
    bool focused = false; // the fine map covers only the ground round the focus
    if (frame.hasFocus && !frame.orthographic && kShadowReach < radius)
    {
        focused = true;
        radius = kShadowReach;
        for (int i = 0; i < 3; ++i)
            center[i] = frame.focus[i];
    }
    makeCascade(lightDir, center, radius, reach, fineSize, 0.15f, focused, out.fine);

    // The train in the coarse map too, while its shadow reaches past the
    // fine one (a far train, seen from afar); the fine map draws it always.
    out.farTrain = focused && frame.hasTrain && frame.trainRadius > 0.0f &&
                   reachesPastFineShadow(lightDir, center, frame.trainCenter, frame.trainRadius);

    // The coarse cascade: the same light, over kFarShadowReach round a coarse
    // grid anchor near the focus. Rebuilt only when the anchor drifts far, the
    // light direction moves, or the static shadow casters change.
    if (farSize > 0 && focused)
    {
        out.farUsed = true;
        // (with the train in it, where the train's cars are is part of
        // what the map shows: it is redrawn as the train moves, unless the
        // caller stamps the train apart)
        uint64_t key = frame.staticSceneKey;
        if (out.farTrain && !trainApart)
            key ^= frame.trainKey + 0x9e3779b97f4a7c15ull + (key << 6) + (key >> 2);
        if (farState.update(frame.focus, lightDir, reach, key))
        {
            out.farNeedsUpdate = true;
            float farCenter[3] = {farState.anchor[0], farState.anchor[1], farState.anchor[2]};
            makeCascade(lightDir, farCenter, kFarShadowReach, reach, farSize, 0.3f, true,
                        out.coarse);
        }
    }

    // The headlight sits on the orange nose of the train and tilts slightly down.
    out.headlightOn = frame.headlight && frame.hasTrain;
    if (out.headlightOn)
    {
        headlightPose(frame.trainPosition, frame.trainForward, frame.trainUp, out.headPos,
                      out.headDir);
        const float lampColor[3] = {3.2f, 2.9f, 2.3f};
        for (int i = 0; i < 3; ++i)
            out.headColor[i] = lampColor[i];
    }
}
void Weather::advance(bool raining, float time)
{
    const float elapsed = lastTime < 0.0f ? 0.0f : fmaxf(0.0f, fminf(time - lastTime, 0.5f));
    lastTime = time;
    rain = fmaxf(0.0f, fminf(1.0f, rain + (raining ? elapsed : -elapsed) / 2.0f));
    wetness = fmaxf(0.0f, fminf(1.0f, wetness + (raining ? elapsed / 6.0f : -elapsed / 25.0f)));
}

void Weather::settle(bool raining)
{
    rain = wetness = raining ? 1.0f : 0.0f;
}

} // namespace SunLight
