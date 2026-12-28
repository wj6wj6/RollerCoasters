/************************************************************************
     File:        TrainViewEffects.cpp

     Comment:     The TrainView side of the shader lighting: reads the
                  settings, describes the train for the headlight and hands
                  the floor and drawStuff() to renderAdvancedFrame().

*************************************************************************/

#include <math.h>
#include <stdio.h>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include "ClassicFrame.h"
#include "TourScenes.h"
#include "TourShow.h"
#include "LandTextures.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "RenderPlan.h"
#include "SeaPlan.h"
#include "TrainView.H"
#include "TrackSampling.h"
#include "TrainModel.h"
#include "TrainWindow.H"
#include "VulkanGame.h"
#include "Utilities/3DUtils.h"
#include "Utilities/Platform.H"
#include "TexturePack.h"

namespace
{

// Lets renderAdvancedFrame() draw the floor and everything on it. seconds:
// the frame's time (LightingFrame::time), the same in every pass.
class TrainViewScene : public SceneCallbacks
{
  public:
    TrainViewScene(TrainView *view, float seconds) : m_view(view), m_seconds(seconds)
    {
    }
    void drawGround() override
    {
        setupFloor();
        m_view->drawGround();
    }
    void drawObjects(bool shadowPass) override
    {
        if (!shadowPass)
            setupObjects();
        else
            m_view->drawGround(true); // the mountains cast shadows too
        m_view->landWaterLater = waterLater;
        m_view->drawStuff(shadowPass);
        m_view->landWaterLater = false;
    }
    void drawSurfaceWater() override
    {
        m_view->drawLandWater();
    }
    bool surfaceWaterInView() override
    {
        return m_view->landWaterInView();
    }
    bool surfaceWaterRound(const float eye[3]) override
    {
        return m_view->landWaterRound(eye);
    }
    void drawTrainShadow() override
    {
        m_view->drawTrain(true);
    }
    void drawUnderwater(bool shadowPass) override
    {
        if (!shadowPass)
            setupFloor();
        m_view->drawUnderwater(shadowPass, m_seconds, clipBelowY);
    }

  private:
    TrainView *m_view;
    float m_seconds;
};

} // namespace

//************************************************************************
//
// * The island: scenery (the Grand Tour's or the canyon), or level grass for
//   editing a track
//========================================================================
bool TrainView::sceneryOn() const
{
    return tw->settings.world != WorldKind::Flat;
}

void TrainView::drawGround(bool shadowPass)
{
    PerfScope part(PerfStage::Land);
    m_land.draw(tw->settings.world, shadowPass, animationTime(), static_cast<float>(tw->showClock));
}

const CTrack &TrainView::shownTrack() const
{
    return tw->settings.laying ? m_noTrack : *m_pTrack;
}

//************************************************************************
//
// * Trestles under the track (LandWorld::drawSupports)
//========================================================================
void TrainView::drawSupports(bool shadowPass)
{
    // Points along the whole track about a unit apart; worked out again only
    // when the track or the spline type changes.
    const int splineType = tw->settings.spline;
    bool same = splineType == m_supportSpline && m_pTrack->points.size() == m_supportPoints.size();
    for (size_t i = 0; same && i < m_supportPoints.size(); ++i)
    {
        const Pnt3f &a = m_pTrack->points[i].pos, &b = m_supportPoints[i];
        same = a.x == b.x && a.y == b.y && a.z == b.z;
    }
    if (!same)
    {
        m_supportSpline = splineType;
        m_supportPoints.clear();
        for (const ControlPoint &p : m_pTrack->points)
            m_supportPoints.push_back(p.pos);
        m_supportPath = pathEveryUnit(*m_pTrack, static_cast<TrackSplineType>(splineType));
    }
    m_land.drawSupports(tw->settings.world, m_supportPath, shadowPass);
}

//************************************************************************
//
// * The sea floor around the island, with the fish moving
//========================================================================
float TrainView::animationTime() const
{
    return static_cast<float>(sceneClock.scene(PerfStats::clock()));
}

float TrainView::realTime() const
{
    return static_cast<float>(sceneClock.real(PerfStats::clock()));
}

void TrainView::drawUnderwater(bool shadowPass, float seconds, float clipBelowY)
{
    PerfScope part(PerfStage::Ocean);
    const float show = static_cast<float>(tw->showClock);
    m_ocean.draw(shadowPass, seconds, clipBelowY, true, show);
    if (shadowPass && !lighting.inCoarseShadowPass())
    {
        const auto vertices = TourShow::dragonShadow(show);
        if (!vertices.empty())
        {
            glBegin(GL_TRIANGLES);
            for (const auto &v : vertices)
                glVertex3fv(v.data());
            glEnd();
        }
    }
}

void TrainView::drawLandWater()
{
    PerfScope part(PerfStage::Water);
    m_land.drawWaterSurface(tw->settings.world);
}

bool TrainView::landWaterInView() const
{
    return m_land.waterInView(tw->settings.world);
}

bool TrainView::landWaterRound(const float eye[3]) const
{
    return m_land.waterRound(tw->settings.world, eye);
}

//************************************************************************
//
// * Is the shader path switched on and does this GPU support it?
//========================================================================
bool TrainView::advancedLightingOn()
{
    if (!tw->settings.graphics.lighting)
        return false;
    // the Shadows level's maps' sizes before init() makes them (and when
    // they change, made again: AdvancedLighting::setShadowSizes)
    const RenderPlan::Shadows shadows = RenderPlan::shadows(tw->settings.graphics.shadows);
    lighting.setShadowSizes(shadows.fineSize, shadows.farSize);
    return lighting.init();
}

//************************************************************************
//
// * Draw the frame with shadow maps, per-pixel lighting and post effects
//========================================================================
void TrainView::drawAdvanced()
{
    LightingFrame frame;
    fillLightingFrame(frame);

    EffectToggles toggles;
    toggles.water = tw->settings.water;
    toggles.skyMapped = tw->settings.reflect == 1;
    toggles.bloom = tw->settings.graphics.bloom;
    toggles.godRays = tw->settings.graphics.godRays;
    toggles.ssao = tw->settings.graphics.ssaoOn();
    toggles.ssaoPlan = RenderPlan::ssao(tw->settings.graphics.ssao);
    toggles.particles = RenderPlan::particles(tw->settings.graphics.particles);
    toggles.clouds = RenderPlan::clouds(tw->settings.graphics.clouds);
    toggles.style = tw->settings.style;
    toggles.reflections = RenderPlan::waterReflections(tw->settings.graphics.waterReflections);
    toggles.underwater = RenderPlan::underwater(tw->settings.graphics.underwaterFancy);

    if (effects.bubbleSources.empty())
        effects.bubbleSources = OceanWorld::bubbleSources();
    effects.waterLevel = OceanWorld::waterLevel();
    effects.surface().setModel(WaterWaves::fromIndex(tw->settings.waves));
    if (toggles.water)
        stirWater(frame);

    TrainViewScene scene(this, frame.time);
    // (Render Scale: the 3D picture smaller than the window, the tone map
    // stretching it over the window's viewport)
    const int percent = tw->settings.graphics.renderScale;
    renderAdvancedFrame(lighting, effects, frame, toggles, RenderPlan::renderSize(w(), percent),
                        RenderPlan::renderSize(h(), percent), scene);
}

//************************************************************************
//
// * World > Waves on Wave Equation: the train and the rain stir the sea
//========================================================================
void TrainView::stirWater(const LightingFrame &frame)
{
    // what stirs it is worked out without OpenGL (WaterWaves::Stir, step
    // 8e: the Vulkan preview stirs its grid with the same)
    WaterSurface &surface = effects.surface();
    std::vector<float> vehicles;
    // (only the wave equation's grid is stirred, in Wave Equation and
    // Blend: else Stir::update() only forgets the train, and needs neither
    // it nor the camera)
    bool placed = false;
    float camera[2] = {0.0f, 0.0f};
    if (WaterWaves::usesGrid(surface.model()))
    {
        TrainModel::vehiclePositions(*m_pTrack, static_cast<TrackSplineType>(tw->settings.spline),
                                     vehicles);
        // the rain lands round the camera (none if the view cannot be undone)
        float view[16], invView[16];
        glGetFloatv(GL_MODELVIEW_MATRIX, view);
        placed = invert(view, invView); // (false: invView not written)
        if (placed)
        {
            camera[0] = invView[12];
            camera[1] = invView[14];
        }
    }
    std::vector<WaterWaves::Drop> drops;
    m_stir.update(frame.time, surface.model(), vehicles, effects.waterLevel,
                  placed ? frame.rain : 0.0f, camera, drops);
    for (const WaterWaves::Drop &drop : drops)
        surface.addDrop(drop);
}

bool TrainView::waterKey(const InputEvent &e)
{
    if (tw->keys.matches(KeyBinds::Action::CycleWaves, e))
    {
        tw->settings.waves =
            static_cast<int>(WaterWaves::next(WaterWaves::fromIndex(tw->settings.waves)));
        tw->damageMe();
        return true;
    }
    if (tw->keys.matches(KeyBinds::Action::DropStone, e))
    {
        // at the crosshair while Fly holds the mouse, else under the mouse
        if (tw->settings.camera == CameraView::Fly && mouseCaptured)
            dropStone(w() / 2, h() / 2);
        else
            dropStone(e.x, e.y);
        return true;
    }
    return false;
}

void TrainView::dropStone(int mouseX, int mouseY)
{
    const TransformGizmo::Camera *const camera = cameras.lastCamera();
    if (camera == nullptr || !tw->settings.water)
        return;
    double origin[3], direction[3];
    float x, z;
    if (!TransformGizmo::lineOfSight(*camera, mouseX, mouseY, origin, direction) ||
        !WaterWaves::hitWater(origin, direction, OceanWorld::waterLevel(), x, z))
        return;
    // only the wave equation's grid shows it (Wave Equation, Blend): a
    // stone switches the other waves to Wave Equation
    if (!WaterWaves::usesGrid(WaterWaves::fromIndex(tw->settings.waves)))
        tw->settings.waves = static_cast<int>(WaveModel::Equation);
    if (tw->vulkan)
    {
        // into the wave equation's grid on the card (VulkanScene)
        if (tw->vulkan->world())
            tw->vulkan->world()->dropStone(mouseX, mouseY);
        tw->damageMe();
        return;
    }
    effects.surface().setModel(WaterWaves::fromIndex(tw->settings.waves));
    effects.surface().addDrop(WaterWaves::stone(x, z));
    tw->damageMe();
}

//************************************************************************
//
// * Gather what the lighting needs for this frame
//========================================================================
//************************************************************************
//
// * How much of the sky each car sees, for the lighting shader's sky light
//   on it (TrainModel::setSkyLight()): five rays from the riders' heads,
//   straight up and leaning 45 degrees to each side, up to 15 units out;
//   each that meets a block of the island or the sea floor is a roof over
//   that much of the sky (the one straight up counts twice). Eased over a
//   third of a second, so the train dims going into a tunnel, not at once.
//========================================================================
void TrainView::updateTrainSky(const std::vector<float> &cars, float elapsed)
{
    const int count = static_cast<int>(sizeof(m_trainSky) / sizeof(m_trainSky[0]));
    static_assert(sizeof(m_trainSky) / sizeof(m_trainSky[0]) ==
                      static_cast<size_t>(TrainModel::PlacementCache::kVehicleCount),
                  "a sky light for each car TrainModel draws");
    if (static_cast<int>(cars.size()) < count * 3)
        return;
    static const float kRays[5][4] = {{0.0f, 1.0f, 0.0f, 2.0f},
                                      {0.707f, 0.707f, 0.0f, 1.0f},
                                      {-0.707f, 0.707f, 0.0f, 1.0f},
                                      {0.0f, 0.707f, 0.707f, 1.0f},
                                      {0.0f, 0.707f, -0.707f, 1.0f}};
    const float head = TrainModel::riderTop();
    const float ease = 1.0f - expf(-elapsed / 0.33f);
    float sky[TrainModel::PlacementCache::kVehicleCount];
    for (int car = 0; car < count; ++car)
    {
        const Pnt3f from(cars[car * 3], cars[car * 3 + 1] + head, cars[car * 3 + 2]);
        float open = 0.0f, total = 0.0f;
        for (const float (&ray)[4] : kRays)
        {
            bool roof = false;
            // (steps of half a block of the island, so none is stepped over)
            for (float d = 1.25f; d <= 15.0f && !roof; d += 1.25f)
                roof = chaseBlocked(from + Pnt3f(ray[0], ray[1], ray[2]) * d);
            open += roof ? 0.0f : ray[3];
            total += ray[3];
        }
        // (never quite none, as a block's own sky light is never quite 0)
        const float target = fmaxf(open / total, 0.04f);
        m_trainSky[car] =
            m_trainSky[car] < 0.0f ? target : m_trainSky[car] + (target - m_trainSky[car]) * ease;
        sky[car] = m_trainSky[car];
    }
    TrainModel::setSkyLight(sky);
}

//************************************************************************
//
// * Phase 3e of the Video Settings: Lighting: Classic's headlight and rain
//   (ClassicFrame.h), for drawFrame() and drawVulkan() alike
//========================================================================
BlockMesh::Spot TrainView::classicHeadlight(bool shaderPath) const
{
    float position[3], forward[3], up[3];
    const bool hasTrain =
        m_pTrack->points.size() >= 4 &&
        TrainModel::pose(*m_pTrack, static_cast<TrackSplineType>(tw->settings.spline), position,
                         forward, up);
    if (!ClassicFrame::headlightWanted(shaderPath, tw->settings.graphics.headlight, hasTrain))
        return BlockMesh::Spot();
    return ClassicFrame::headlight(position, forward, up);
}

void TrainView::classicRain(bool shaderPath, const float eye[3], std::vector<float> &lines)
{
    lines.clear();
    if (shaderPath)
        return; // (the sun's frame eases the weather itself: fillLightingFrame())
    const float time = animationTime();
    advanceWeather(time);
    // under the classic sea, none (as the shader path's rule)
    const float level = tw->settings.water ? OceanWorld::waterLevel() : -1e9f;
    const bool underwater = tw->settings.water && eye[1] < level;
    if (!ClassicFrame::rainWanted(shaderPath, m_weather.rain, underwater,
                                  tw->settings.camera == CameraView::Top))
        return;
    if (m_rainSeeds.empty())
        m_rainSeeds = SeaPlan::rainSeeds();
    // (Particles: a share of them, RenderPlan::particles)
    const int count =
        RenderPlan::particleCount(SeaPlan::rainStreaks(m_weather.rain),
                                  RenderPlan::particles(tw->settings.graphics.particles));
    ClassicFrame::rainLines(m_rainSeeds, count, time, eye, SeaPlan::kRainBox, level, lines);
}

// The streaks as lines a pixel wide, in ClassicFrame's colour, blended,
// depth tested and not written, the fixed pipeline unlit.
void TrainView::drawClassicRain(const std::vector<float> &lines)
{
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT |
                 GL_LINE_BIT);
    glUseProgram(0);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_LINE_SMOOTH);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(1.0f);
    glColor4fv(ClassicFrame::kRainColour);
    glBegin(GL_LINES);
    for (size_t i = 0; i + 2 < lines.size(); i += 3)
        glVertex3fv(&lines[i]);
    glEnd();
    glPopAttrib();
}

// The rain and the wet ground follow World > Rain by the scene's time. While
// that is frozen they stand still as all else does, but a Rain switched then
// shows at once, all the way: the setting would seem broken otherwise.
void TrainView::advanceWeather(float time)
{
    const bool raining = tw->settings.rain;
    if (tw->settings.frozen && raining != m_weatherRaining)
        m_weather.settle(raining);
    m_weatherRaining = raining;
    m_weather.advance(raining, time);
}

void TrainView::fillLightingFrame(LightingFrame &frame)
{
    frame.timeOfDay = tw->settings.timeOfDay;
    frame.guideCue = static_cast<float>(tw->showClock);
    frame.awakening = TourShow::awakening(frame.guideCue);
    frame.shadows = tw->settings.graphics.shadowsOn();
    frame.headlight = tw->settings.graphics.headlight;
    frame.materials = tw->settings.graphics.materials ? &tw->materials : nullptr;
    frame.materialReflections = tw->settings.graphics.blockReflections;
    frame.orthographic = tw->settings.camera == CameraView::Top;
    frame.time = animationTime();

    // Rain sets in within a couple of seconds; the ground takes longer to
    // get wet and much longer to dry again.
    // (SunLight::Weather, which the Vulkan preview eases them with too)
    advanceWeather(frame.time);
    frame.rain = m_weather.rain;
    frame.wetness = m_weather.wetness;

    // Start with a box that holds the island (the scenery's peaks, or the
    // editor island's trees) and grow it to include every control point.
    float lo[3] = {-102.0f, 0.0f, -102.0f};
    float hi[3] = {102.0f, 24.0f, 102.0f};
    if (sceneryOn())
        LandWorld::shadowBounds(lo, hi);
    if (tw->settings.water)
    {
        // the islet, ruins and wreck too
        float seaLo[3], seaHi[3];
        OceanWorld::shadowBounds(seaLo, seaHi);
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = fminf(lo[k], seaLo[k]);
            hi[k] = fmaxf(hi[k], seaHi[k]);
        }
    }
    for (size_t i = 0; i < m_pTrack->points.size(); ++i)
    {
        const Pnt3f &p = m_pTrack->points[i].pos;
        const float c[3] = {p.x, p.y, p.z};
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = fminf(lo[k], c[k] - 6.0f);
            hi[k] = fmaxf(hi[k], c[k] + 6.0f);
        }
    }
    for (int k = 0; k < 3; ++k)
    {
        frame.casterMin[k] = lo[k];
        frame.casterMax[k] = hi[k];
    }

    // Fingerprint of the static shadow casters (island mode, underwater toggle,
    // track shape) so the cached coarse shadow map redraws whenever they change.
    {
        uint64_t hash = 14695981039346656037ull;
        auto mixBytes = [&hash](const void *data, size_t size) {
            const unsigned char *bytes = static_cast<const unsigned char *>(data);
            for (size_t i = 0; i < size; ++i)
            {
                hash ^= bytes[i];
                hash *= 1099511628211ull;
            }
        };
        const unsigned char flags = static_cast<unsigned char>(
            (sceneryOn() ? 1 : 0) | (tw->settings.world == WorldKind::Canyon ? 8 : 0) |
            (tw->settings.world == WorldKind::Park ? 16 : 0) | (tw->settings.water ? 2 : 0) |
            (tw->settings.adaptiveTrack ? 4 : 0));
        mixBytes(&flags, sizeof(flags));
        const int spline = tw->settings.spline;
        mixBytes(&spline, sizeof(spline));
        const size_t count = tw->settings.laying ? 0 : m_pTrack->points.size();
        mixBytes(&count, sizeof(count));
        if (!tw->settings.laying) // (rails laid as it goes are not in that map)
            for (const ControlPoint &p : m_pTrack->points)
            {
                const float pos[3] = {p.pos.x == 0.0f ? 0.0f : p.pos.x,
                                      p.pos.y == 0.0f ? 0.0f : p.pos.y,
                                      p.pos.z == 0.0f ? 0.0f : p.pos.z};
                mixBytes(pos, sizeof(pos));
            }
        frame.staticSceneKey = hash;
    }

    const TrackSplineType splineType = static_cast<TrackSplineType>(tw->settings.spline);
    frame.hasTrain = TrainModel::pose(*m_pTrack, splineType, frame.trainPosition,
                                      frame.trainForward, frame.trainUp);
    if (frame.hasTrain)
    {

        // a sphere round all its cars and riders, and where they are, for
        // the coarse shadow map (it draws the train only when it is far)
        TrainModel::shadowSphere(*m_pTrack, splineType, frame.trainCenter, frame.trainRadius,
                                 frame.trainKey);
        // and how much sky each car sees, for its light (updateTrainSky)
        std::vector<float> cars;
        TrainModel::vehiclePositions(*m_pTrack, splineType, cars);
        // (by the real time since the last frame, at most half a second: a
        // train put elsewhere while the time is frozen is lit right too)
        const float now = realTime();
        const float elapsed = m_trainSkyTime < 0.0f ? 0.0f : fminf(now - m_trainSkyTime, 0.5f);
        m_trainSkyTime = now;
        updateTrainSky(cars, elapsed);
    }
}

//************************************************************************
//
// * A texture pack (nullptr: the built-in pictures) for the island, the
//   sea floor and the track: its sleepers in the pack's spruce planks and
//   its rails in iron, as a block game's rails are wood and iron
//========================================================================
void TrainView::setTexturePack(std::shared_ptr<const TexturePack::Pack> pack)
//========================================================================
{
    // (a world loading on its thread reads the train's pictures: done first)
    if (tw && tw->vulkan)
        tw->vulkan->finishLoading();
    m_texturePack = pack; // (Vulkan's world is given it in drawVulkan())
    PixelArt::Image wood, iron;
    trackPictures(pack.get(), wood, iron);
    m_trackRenderer.setPictures(wood, iron);
    TrainModel::setTexturePack(pack);
    m_ocean.setTexturePack(pack);
    m_land.setTexturePack(std::move(pack));
    // the leaves' cut-outs are in the shadows too
    lighting.invalidateFarShadow();
}

//************************************************************************
//
// * Build the world without holding up the window
//========================================================================
bool TrainView::worldReady()
{
    // As a block game: the title and its screens have no world loaded (one
    // left with Quit to Title is let go), and only the world being played
    // stays in memory, the others are let go when the Scenery switch
    // changes. Each reads back from its save (WorldSave.h) in a few seconds.
    if (!tw->menu.inWorld())
    {
        for (int kind = 0; kind < kWorldKinds; ++kind)
            m_land.unload(static_cast<WorldKind>(kind));
        m_ocean.unload();
        lighting.invalidateFarShadow();
        drawLoadingScreen(0.0f, nullptr);
        m_loadingShown = false;
        return false;
    }
    const WorldKind world = tw->settings.world;
    for (int kind = 0; kind < kWorldKinds; ++kind)
        if (static_cast<WorldKind>(kind) != world)
            m_land.unload(static_cast<WorldKind>(kind));

    // The sea floor builds alongside the island, so it is there when Water
    // is turned on; it is waited for only when it is drawn.
    const bool oceanReady = m_ocean.prepare();
    // (ADR 0032: whatever the lighting, Classic draws the sea floor too)
    const bool needOcean = tw->settings.water;
    // about two frames' worth of display lists at a time, so the bar moves
    const bool landReady = m_land.prepare(world, 0.03f);
    const bool worldThere = landReady && (oceanReady || !needOcean);
    // Lighting's shaders too, one each frame while the world is built: the
    // driver may take a second or more over all of them, and the first frame
    // of the world made them at once, after the bar had gone. (Not before the
    // loading screen has been seen: the first one may take half a second.)
    const bool shadersReady = m_loadingShown && readyShaders();
    if (worldThere && shadersReady)
        return true;

    float done = m_land.progress(world);
    // as a sandbox game says it: reading the save, making a new world, or
    // turning the blocks into something to draw
    const char *stage = m_land.loadingSave(world)
                            ? "Loading world"
                            : (done < 0.7f ? "Generating terrain" : "Building terrain");
    if (needOcean)
    {
        done = 0.85f * done + 0.15f * m_ocean.progress();
        if (landReady)
            stage = "Building the sea floor";
    }
    // (all of their share once they are ready: the bar does not go back)
    if (tw->settings.graphics.lighting)
        done = 0.8f * done + 0.2f * (shadersReady ? 1.0f : effects.initProgress());
    if (worldThere)
        stage = "Preparing the graphics card";
    drawLoadingScreen(done, stage);
    m_loadingShown = true;
    if (!platform::hasTimeout(redrawSoon, this))
        platform::addTimeout(1.0 / 30.0, redrawSoon, this);
    return false;
}

// The next of the shaders the world is drawn with; true once none is left
// (or the card cannot: advancedLightingOn() then says so).
bool TrainView::readyShaders()
{
    if (!tw->settings.graphics.lighting)
        return true;
    const RenderPlan::Shadows shadows = RenderPlan::shadows(tw->settings.graphics.shadows);
    lighting.setShadowSizes(shadows.fineSize, shadows.farSize);
    return lighting.initStep() && (!lighting.init() || effects.initStep());
}

void TrainView::redrawSoon(void *view)
{
    static_cast<TrainView *>(view)->redraw();
}

//************************************************************************
//
// * A loading screen like a sandbox game's: dark dirt, the stage and a bar
//========================================================================
void TrainView::drawLoadingScreen(float done, const char *stage)
{
    glUseProgram(0);
    glViewport(0, 0, w(), h());
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // Without a stage nothing more: the title and its screens draw the
    // dirt under themselves (TrainWindow::layOutInterface).
    if (stage == nullptr)
        return;

    // The dirt, then the stage in the pixel font over a grey bar that fills
    // with green, and the percentage under it (Ui/Gui.h; TrainViewVulkan.cpp
    // lays it out for Vulkan too).
    layOutLoading(done, stage);
    m_guiRenderer.draw(m_gui);
}
