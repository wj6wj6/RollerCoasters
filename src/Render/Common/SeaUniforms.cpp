/************************************************************************
     File:        SeaUniforms.cpp

     Comment:     See SeaUniforms.h. The names are the shaders' in
                  SeaGlsl.cpp; the sums behind the numbers are SeaPlan's.

*************************************************************************/
#include "SeaUniforms.h"

#include "MatrixMath.h"

#include <algorithm>
#include <cstring>

namespace SeaUniforms
{
namespace
{
void tunnel(const Setter &to, const Frame &frame)
{
    static const SeaPlan::Tunnel empty;
    const auto &mask = frame.tunnel ? *frame.tunnel : empty;
    to.floats("uTunnel", mask.data[0], (SeaPlan::Tunnel::kNodes + 2) * 4);
}

void inverse(const float m[16], float out[16])
{
    if (!invert(m, out))
        identity(out);
}

// From the picture (0..1 and its depth) back to the world.
void invViewProjection(const Setter &to, const float projection[16], const float view[16])
{
    float viewProjection[16], back[16];
    multiply(projection, view, viewProjection);
    inverse(viewProjection, back);
    to.floats("uInvViewProj", back, 16);
}

// The size of one of a picture's pixels, in texture coordinates.
void texel(const Setter &to, int width, int height)
{
    const float size[2] = {1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height)};
    to.floats("uTexel", size, 2);
}

// The light that casts the shadows: the sun or the moon.
void light(const Setter &to, const SkyState &sky)
{
    to.floats("uLightDir", sky.lightDir, 3);
    to.floats("uLightColor", sky.lightColor, 3);
}

// What every shader that works a sky out takes ...
void skyColours(const Setter &to, const SkyState &sky)
{
    float sunColour[3];
    SeaPlan::sunColour(sky, sunColour);
    to.floats("uSunDir", sky.sunDir, 3);
    to.floats("uSunColor", sunColour, 3);
    to.floats("uZenith", sky.zenith, 3);
    to.floats("uHorizon", sky.horizon, 3);
    to.number("uDusk", sky.dusk);
}

// ... and those with the moon and the clouds in it.
void wholeSky(const Setter &to, const SkyState &sky, float time, int cloudQuality)
{
    skyColours(to, sky);
    to.floats("uMoonDir", sky.moonDir, 3);
    to.number("uDay", sky.day);
    to.number("uOvercast", sky.overcast);
    to.number("uTime", time);
    to.integer("uCloudQuality", cloudQuality);
}

void blurStep(const Setter &to, float radius, int width, int height, Along along)
{
    const bool across = along == Along::Across;
    const float step[2] = {across ? radius / static_cast<float>(width) : 0.0f,
                           across ? 0.0f : radius / static_cast<float>(height)};
    to.floats("uStep", step, 2);
}
} // namespace

Frame frame(const SkyState &sky, const float projection[16], const float view[16], int width,
            int height, float time, float waterLevel, bool underwater)
{
    Frame f;
    f.sky = sky;
    std::memcpy(f.projection, projection, sizeof(f.projection));
    std::memcpy(f.view, view, sizeof(f.view));
    inverse(projection, f.invProjection);
    inverse(view, f.invView);
    f.width = width;
    f.height = height;
    f.time = time;
    f.waterLevel = waterLevel;
    f.underwater = underwater;
    return f;
}

void sky(const Setter &to, const SkyState &sky, const float projection[16], const float view[16],
         float time, const RenderPlan::Clouds &clouds)
{
    invViewProjection(to, projection, view);
    wholeSky(to, sky, time, clouds.skyQuality());
}

void water(const Setter &to, const Frame &frame, const SunLight::Plan &plan, const Water &water)
{
    // the Top camera looks straight down through an orthographic
    // projection: no fog, nothing traced on screen
    const bool orthographic = SeaPlan::orthographic(frame.projection);
    to.floats("uProj", frame.projection, 16);
    to.floats("uInvProj", frame.invProjection, 16);
    to.floats("uView", frame.view, 16);
    to.floats("uCamPos", frame.eye(), 3);
    tunnel(to, frame);
    to.floats("uCoastArea", frame.coast, 4);
    const float screen[2] = {static_cast<float>(frame.width), static_cast<float>(frame.height)};
    to.floats("uScreen", screen, 2);

    to.floats("uGuidePos", plan.guidePos, 3);
    to.floats("uGuideColor", plan.guideColor, 3);
    to.toggle("uShadowsOn", water.shadowsOn);
    to.floats("uLightMatrix", plan.fine.matrix, 16);
    to.number("uShadowTexel", plan.fine.texel);
    light(to, frame.sky);
    wholeSky(to, frame.sky, frame.time, water.clouds.workedOutQuality());
    to.number("uNight", frame.sky.night);
    to.number("uFogDensity", SeaPlan::fogDensity(orthographic, frame.sky.sunDir[1], water.rain));

    float shallow[3], deep[3] = {0.0f, 0.0f, 0.0f};
    if (frame.underwater)
        SeaPlan::waterColours(frame.waterLevel, frame.eye(), frame.sky, shallow, deep);
    to.floats("uDeepColor", deep, 3); // (read only from below)
    to.number("uWaterLevel", frame.waterLevel);
    to.toggle("uUnder", frame.underwater && !water.island);
    to.toggle("uDive", frame.sky.tourDive && !water.island);
    to.toggle("uIsland", water.island);
    to.number("uRain", water.rain);

    to.toggle("uSsrOn", water.traced && !water.skyMapped && !orthographic);
    to.toggle("uPlanarOn", water.mirrored && !water.skyMapped); // (not drawn then)
    to.toggle("uSkyOnly", water.skyMapped);
}

void waterGrid(const Setter &to, float x, float z)
{
    const float centre[2] = {x, z};
    to.floats("uCenter", centre, 2);
    to.number("uWaveReach", SeaPlan::gridReach());
}

void waves(const Setter &to, const WaterWaves::SurfaceUniforms &waves)
{
    to.integer("uWaveModel", waves.model);
    to.floats("uLayerA", waves.layerA, 4 * WaterWaves::kHeightLayers);
    to.floats("uLayerB", waves.layerB, 4 * WaterWaves::kHeightLayers);
    to.floats("uLayerAmp", waves.layerAmp, WaterWaves::kHeightLayers);
    to.number("uHeightMean", waves.heightMean);
    to.number("uHeightTexels", waves.heightTexels);
    to.floats("uWaveGrid", waves.grid, 4);
}

void ssao(const Setter &to, const Frame &frame, const RenderPlan::Ssao &plan)
{
    to.floats("uProj", frame.projection, 16);
    to.floats("uInvProj", frame.invProjection, 16);
    // (two of the scene's pixels: about one of its own half size picture's)
    const float two[2] = {2.0f / static_cast<float>(frame.width),
                          2.0f / static_cast<float>(frame.height)};
    to.floats("uTexel", two, 2);
    to.number("uRadius", SeaPlan::kSsaoRadius);
    to.integer("uSamples", plan.samples);
}

void aoApply(const Setter &to, int width, int height, float strength)
{
    texel(to, width, height);
    to.number("uStrength", strength);
}

void wetGround(const Setter &to, const Frame &frame, float wetness, float rain, bool traced,
               const RenderPlan::Clouds &clouds)
{
    to.floats("uProj", frame.projection, 16);
    to.floats("uInvProj", frame.invProjection, 16);
    to.floats("uInvView", frame.invView, 16);
    texel(to, frame.width, frame.height);
    to.number("uWetness", wetness);
    to.number("uRain", rain);
    to.toggle("uSsrOn", traced);
    to.number("uWaterLevel", frame.waterLevel);
    wholeSky(to, frame.sky, frame.time, clouds.workedOutQuality());
    light(to, frame.sky);
}

void materials(const Setter &to, const Frame &frame, const SunLight::Plan &plan)
{
    to.floats("uProj", frame.projection, 16);
    to.floats("uInvProj", frame.invProjection, 16);
    to.floats("uInvView", frame.invView, 16);
    texel(to, frame.width, frame.height);
    skyColours(to, frame.sky);
    // (the ambient light the light shader lights with)
    to.floats("uSkyAmbient", plan.skyAmbient, 3);
    to.floats("uGroundAmbient", plan.groundAmbient, 3);
}

void murk(const Setter &to, const Frame &frame)
{
    float worldY[4];
    SeaPlan::worldHeightRow(frame.view, worldY);
    to.floats("uInvProj", frame.invProjection, 16);
    to.floats("uWorldY", worldY, 4);
    to.number("uWaterLevel", frame.waterLevel);
    texel(to, frame.width, frame.height);
}

void bright(const Setter &to, const Frame &frame)
{
    texel(to, frame.width, frame.height);
}

void godRays(const Setter &to, const SeaPlan::GodRays &rays)
{
    to.floats("uSunUV", rays.sunUv, 2);
    to.number("uAspect", rays.aspect);
}

float Frame::underwaterGrade() const
{
    if (!underwater || dryEye)
        return 0;
    const float depth = waterLevel - eye()[1];
    const float t = std::clamp(depth / 3.0f, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

void composite(const Setter &to, const Frame &frame, bool bloom, const SeaPlan::GodRays &rays)
{
    to.toggle("uBloomOn", bloom);
    to.floats("uRayColor", rays.colour, 3); // (none: black)
    const float grade = frame.underwaterGrade();
    float exposure = SeaPlan::exposure(frame.sky, frame.underwater, frame.view);
    float vibrance = SeaPlan::vibrance(frame.sky, frame.underwater);
    if (frame.underwater && grade < 1)
    {
        exposure = (1 - grade) * SeaPlan::exposure(frame.sky, false, frame.view) + grade * exposure;
        vibrance = (1 - grade) * SeaPlan::vibrance(frame.sky, false) + grade * vibrance;
    }
    to.number("uExposure", exposure);
    to.number("uVibrance", vibrance);
    to.number("uUnder", grade);
    const auto &era = frame.era;
    to.toggle("uEraOn", era.on);
    const float gradeValues[] = {era.warmth, era.mist, era.aurora, era.shade};
    to.floats("uEra", gradeValues, 4);
    to.toggle("uWakeOn", !era.on && frame.wake.on && !frame.underwater);
    to.number("uWakeSky", frame.wake.sky);
    to.floats("uWake", frame.wake.circles[0], 4 * SeaPlan::Wake::kCircles);
    to.floats("uWakeRim", frame.wake.rims[0], 4 * SeaPlan::Wake::kCircles);
    const float area[4] = {frame.wake.area[0], frame.wake.area[1], 1.0f / frame.wake.area[2],
                           frame.wake.painted ? 1.0f : 0.0f};
    to.floats("uWakeArea", area, 4);
    invViewProjection(to, frame.projection, frame.view);
    // Distance through the near-surface film in world units. Keep ordinary
    // cameras, the bay exit and views well above/below the surface untouched.
    const float depth = frame.waterLevel - frame.eye()[1];
    to.number("uEntry", frame.sky.tourDive ? std::clamp((depth + 0.65f) / 2.4f, 0.f, 1.f) : 0.f);
}

void blur(const Setter &to, float radius, int width, int height, Along along)
{
    blurStep(to, radius, width, height, along);
}

void depthBlur(const Setter &to, const Frame &frame, float radius, int width, int height,
               Along along)
{
    to.floats("uInvProj", frame.invProjection, 16);
    blurStep(to, radius, width, height, along);
}

void shaftMap(const Setter &to, const Frame &frame, bool farDepths)
{
    const SeaPlan::ShaftMap map =
        SeaPlan::shaftMap(frame.sky.lightDir, frame.eye(), frame.waterLevel);
    to.floats("uMapCenter", map.centre, 2);
    to.number("uMapSize", SeaPlan::kShaftMapSize);
    to.number("uTime", frame.time);
    to.floats("uDepths", farDepths ? map.farDepths : map.nearDepths, 4);
}

void shafts(const Setter &to, const Frame &frame, const SunLight::Plan &plan, bool fineShadows,
            bool farShadows, const RenderPlan::Underwater &detail)
{
    const SeaPlan::ShaftMap map =
        SeaPlan::shaftMap(frame.sky.lightDir, frame.eye(), frame.waterLevel);
    to.floats("uMapCenter", map.centre, 2);
    to.number("uMapSize", SeaPlan::kShaftMapSize);
    to.toggle("uShadowsOn", fineShadows);
    to.floats("uLightMatrix", plan.fine.matrix, 16);
    to.toggle("uFarOn", farShadows);
    to.floats("uFarMatrix", plan.coarse.matrix, 16);
    invViewProjection(to, frame.projection, frame.view);
    to.floats("uCamPos", frame.eye(), 3);
    light(to, frame.sky);
    to.number("uWaterLevel", frame.waterLevel);
    to.number("uTime", frame.time);
    to.toggle("uHeadOn", plan.headlightOn);
    to.floats("uHeadPos", plan.headPos, 3);
    to.floats("uHeadDir", plan.headDir, 3);
    to.integer("uSteps", detail.shaftSteps);
    tunnel(to, frame);
    to.toggle("uDryEye", frame.dryEye);
}

void fog(const Setter &to, const Frame &frame)
{
    float shallow[3], deep[3];
    SeaPlan::waterColours(frame.waterLevel, frame.eye(), frame.sky, shallow, deep);
    invViewProjection(to, frame.projection, frame.view);
    to.floats("uCamPos", frame.eye(), 3);
    to.floats("uShallowColor", shallow, 3);
    tunnel(to, frame);
    to.toggle("uDryEye", frame.dryEye);
    to.floats("uDeepColor", deep, 3);
    light(to, frame.sky);
    to.number("uWaterLevel", frame.waterLevel);
}

void particles(const Setter &to, const Frame &frame, Points points, bool sized)
{
    const bool rain = points == Points::Rain;
    float specks[3], bubbles[3], streaks[3];
    SeaPlan::particleColours(frame.sky.day, specks, bubbles);
    SeaPlan::rainColour(frame.sky.day, streaks);
    // (a scale of 0: particles.vert's clamp(..., 1.0, 24.0) gives 1)
    float scale = 1.0f;
    if (!rain)
        scale = sized ? SeaPlan::pointScale(frame.projection, frame.height) : 0.0f;
    to.floats("uCamPos", frame.eye(), 3);
    to.number("uTime", frame.time);
    to.number("uBox", rain ? SeaPlan::kRainBox : SeaPlan::kSpeckBox);
    to.number("uPointScale", scale);
    to.number("uWaterLevel", frame.waterLevel);
    to.integer("uMode", static_cast<int>(points));
    to.floats("uColor", rain ? streaks : points == Points::Specks ? specks : bubbles, 3);
}
} // namespace SeaUniforms
