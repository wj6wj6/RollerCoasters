/************************************************************************
     File:        TrainViewEffects.cpp

     Comment:     The TrainView side of the shader lighting: reads the
                  settings, describes the train for the headlight and hands
                  the floor and drawStuff() to renderAdvancedFrame().

*************************************************************************/

#include <math.h>
#include <stdio.h>
#include <chrono>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include "LandTextures.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "TrainView.H"
#include "TrainModel.h"
#include "TrainWindow.H"
#include "Utilities/3DUtils.h"
#include "Utilities/Platform.H"
#include "TexturePack.h"
#include "WorldShape.h"

namespace
{

// Lets renderAdvancedFrame() draw the floor and everything on it.
class TrainViewScene : public SceneCallbacks
{
  public:
    explicit TrainViewScene(TrainView *view) : m_view(view)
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
    void drawUnderwater(bool shadowPass) override
    {
        if (!shadowPass)
            setupFloor();
        m_view->drawUnderwater(shadowPass);
    }

  private:
    TrainView *m_view;
};

float secondsSinceStart()
{
    static const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const std::chrono::duration<float> elapsed = std::chrono::steady_clock::now() - start;
    return elapsed.count();
}

// Same side/up construction the train uses: side is horizontal, up is
// perpendicular to the direction of travel.
void trainUpVector(const Pnt3f &forward, Pnt3f &up)
{
    Pnt3f side(forward.z, 0.0f, -forward.x);
    float length = sqrtf(side.x * side.x + side.z * side.z);
    if (length < 0.0001f)
    {
        side = Pnt3f(-forward.y, forward.x, 0.0f);
        length = sqrtf(side.x * side.x + side.y * side.y);
    }
    if (length > 0.0001f)
        side = side * (1.0f / length);
    up = Pnt3f(forward.y * side.z - forward.z * side.y, forward.z * side.x - forward.x * side.z,
               forward.x * side.y - forward.y * side.x);
    up.normalize();
}

} // namespace

//************************************************************************
//
// * The 200 x 200 island: the scenery, or level grass for editing a track
//========================================================================
// The Top view frames the whole scenery, both the main island and the
// north-east land across the strait, or the editor's island. The scenery
// spans the same range along x as along -z (the north-east land is on the
// diagonal), from the main island's far shore to the land grid's edge.
namespace
{
const float kSceneryLow = -WorldShape::kIslandReach;
const float kSceneryHigh = WorldShape::kNorthEastX + WorldShape::kNorthEastRadius + 20.0f;
} // namespace

// Half the shorter side of the Top view.
float TrainView::topViewHalf() const
{
    return sceneryOn() ? (kSceneryHigh - kSceneryLow) * 0.5f : 110.0f;
}

// The ground the Top view centres on.
void TrainView::topViewCentre(float &x, float &z) const
{
    const float middle = sceneryOn() ? (kSceneryHigh + kSceneryLow) * 0.5f : 0.0f;
    x = middle;
    z = -middle;
}

bool TrainView::sceneryOn() const
{
    return tw->settings.scenery;
}

void TrainView::drawGround(bool shadowPass)
{
    PerfScope part(PerfStage::Land);
    m_land.draw(!sceneryOn(), shadowPass, secondsSinceStart());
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
        m_supportPath.clear();
        const TrackSplineType type = static_cast<TrackSplineType>(splineType);
        const float period = static_cast<float>(m_pTrack->points.size());
        Pnt3f last = m_pTrack->evaluatePosition(0.0f, type);
        float travelled = 1.0f;
        for (float u = 0.0f; u < period; u += 0.01f)
        {
            const Pnt3f p = m_pTrack->evaluatePosition(u, type);
            const float dx = p.x - last.x, dy = p.y - last.y, dz = p.z - last.z;
            travelled += sqrtf(dx * dx + dy * dy + dz * dz);
            last = p;
            if (travelled < 1.0f)
                continue;
            travelled = 0.0f;
            m_supportPath.push_back(p.x);
            m_supportPath.push_back(p.y);
            m_supportPath.push_back(p.z);
        }
    }
    m_land.drawSupports(m_supportPath, shadowPass);
}

//************************************************************************
//
// * The sea floor around the island, with the fish moving
//========================================================================
float TrainView::animationTime() const
{
    return secondsSinceStart();
}

void TrainView::drawUnderwater(bool shadowPass)
{
    PerfScope part(PerfStage::Ocean);
    m_ocean.draw(shadowPass, secondsSinceStart());
}

void TrainView::drawLandWater()
{
    PerfScope part(PerfStage::Water);
    m_land.drawWaterSurface(!sceneryOn());
}

//************************************************************************
//
// * Is the shader path switched on and does this GPU support it?
//========================================================================
bool TrainView::advancedLightingOn()
{
    return tw->settings.lighting && lighting.init();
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
    toggles.bloom = tw->settings.bloom;
    toggles.ssao = tw->settings.ssao;

    if (effects.bubbleSources.empty())
        effects.bubbleSources = OceanWorld::bubbleSources();
    effects.waterLevel = OceanWorld::waterLevel();
    effects.surface().setModel(WaterWaves::fromIndex(tw->settings.waves));
    if (toggles.water)
        stirWater(frame);

    TrainViewScene scene(this);
    renderAdvancedFrame(lighting, effects, frame, toggles, w(), h(), scene);
}

//************************************************************************
//
// * World > Waves on Wave Equation: the train and the rain stir the sea
//========================================================================
void TrainView::stirWater(const LightingFrame &frame)
{
    WaterSurface &surface = effects.surface();
    const float seconds = m_stirTime < 0.0f ? 0.0f : fminf(frame.time - m_stirTime, 0.25f);
    m_stirTime = frame.time;
    if (surface.model() != WaveModel::Equation)
    {
        m_trainSplash.reset();
        return;
    }
    std::vector<WaterWaves::Drop> drops;
    std::vector<float> vehicles;
    TrainModel::vehiclePositions(*m_pTrack, static_cast<TrackSplineType>(tw->settings.spline),
                                 vehicles);
    m_trainSplash.update(vehicles, effects.waterLevel, seconds, drops);

    // the rain lands round the camera
    float view[16], invView[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, view);
    if (invert(view, invView))
        WaterWaves::rainDrops(frame.rain, seconds, invView[12], invView[14], 70.0f, m_rainSeed,
                              drops);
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
    if (!m_editCameraValid || !tw->settings.water)
        return;
    double origin[3], direction[3];
    float x, z;
    if (!TransformGizmo::lineOfSight(m_editCamera, mouseX, mouseY, origin, direction) ||
        !WaterWaves::hitWater(origin, direction, OceanWorld::waterLevel(), x, z))
        return;
    // only the wave equation shows it: a stone switches the waves to it
    if (tw->settings.waves != static_cast<int>(WaveModel::Equation))
        tw->settings.waves = static_cast<int>(WaveModel::Equation);
    effects.surface().setModel(WaveModel::Equation);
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

void TrainView::fillLightingFrame(LightingFrame &frame)
{
    frame.timeOfDay = tw->settings.timeOfDay;
    frame.shadows = tw->settings.shadows;
    frame.headlight = tw->settings.headlight;
    frame.materials = tw->settings.materials ? &tw->materials : nullptr;
    frame.materialReflections = tw->settings.materialReflections;
    frame.orthographic = tw->settings.camera == CameraView::Top;
    frame.time = secondsSinceStart();

    // Rain sets in within a couple of seconds; the ground takes longer to
    // get wet and much longer to dry again.
    const float elapsed = m_weatherTime < 0.0f ? 0.0f : fminf(frame.time - m_weatherTime, 0.5f);
    m_weatherTime = frame.time;
    const bool raining = tw->settings.rain;
    m_rain = fmaxf(0.0f, fminf(1.0f, m_rain + (raining ? elapsed : -elapsed) / 2.0f));
    m_wetness = fmaxf(0.0f, fminf(1.0f, m_wetness + (raining ? elapsed / 6.0f : -elapsed / 25.0f)));
    frame.rain = m_rain;
    frame.wetness = m_wetness;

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
        const unsigned char flags =
            static_cast<unsigned char>((sceneryOn() ? 1 : 0) | (tw->settings.water ? 2 : 0) |
                                       (tw->settings.adaptiveTrack ? 4 : 0));
        mixBytes(&flags, sizeof(flags));
        const int spline = tw->settings.spline;
        mixBytes(&spline, sizeof(spline));
        const size_t count = m_pTrack->points.size();
        mixBytes(&count, sizeof(count));
        for (const ControlPoint &p : m_pTrack->points)
        {
            const float pos[3] = {p.pos.x == 0.0f ? 0.0f : p.pos.x,
                                  p.pos.y == 0.0f ? 0.0f : p.pos.y,
                                  p.pos.z == 0.0f ? 0.0f : p.pos.z};
            mixBytes(pos, sizeof(pos));
        }
        frame.staticSceneKey = hash;
    }

    frame.hasTrain = m_pTrack->points.size() >= 4;
    if (frame.hasTrain)
    {
        const TrackSplineType splineType = static_cast<TrackSplineType>(tw->settings.spline);
        const Pnt3f position = m_pTrack->evaluatePosition(m_pTrack->trainU, splineType);
        Pnt3f forward = m_pTrack->evaluateTangent(m_pTrack->trainU, splineType);
        forward.normalize();
        Pnt3f up;
        trainUpVector(forward, up);
        frame.trainPosition[0] = position.x;
        frame.trainPosition[1] = position.y;
        frame.trainPosition[2] = position.z;
        frame.trainForward[0] = forward.x;
        frame.trainForward[1] = forward.y;
        frame.trainForward[2] = forward.z;
        frame.trainUp[0] = up.x;
        frame.trainUp[1] = up.y;
        frame.trainUp[2] = up.z;

        // a sphere round all its cars and riders, and where they are, for
        // the coarse shadow map (it draws the train only when it is far)
        std::vector<float> cars;
        TrainModel::vehiclePositions(*m_pTrack, splineType, cars);
        if (!cars.empty())
        {
            float carLo[3] = {cars[0], cars[1], cars[2]}, carHi[3] = {cars[0], cars[1], cars[2]};
            for (size_t i = 0; i + 2 < cars.size(); i += 3)
                for (int k = 0; k < 3; ++k)
                {
                    carLo[k] = fminf(carLo[k], cars[i + k]);
                    carHi[k] = fmaxf(carHi[k], cars[i + k]);
                }
            float half = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                frame.trainCenter[k] = 0.5f * (carLo[k] + carHi[k]);
                half += 0.25f * (carHi[k] - carLo[k]) * (carHi[k] - carLo[k]);
            }
            // (each cart reaches a few units round its wheels, riders above)
            frame.trainRadius = sqrtf(half) + TrainModel::riderTop() + 3.0f;
            uint64_t hash = 14695981039346656037ull;
            const unsigned char *bytes = reinterpret_cast<const unsigned char *>(cars.data());
            for (size_t i = 0; i < cars.size() * sizeof(float); ++i)
            {
                hash ^= bytes[i];
                hash *= 1099511628211ull;
            }
            frame.trainKey = hash;
        }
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
    PixelArt::Image wood, iron;
    if (pack)
    {
        using Use = TexturePack::Pack::Use;
        if (!pack->standIn("spruce_planks|planks_spruce|oak_planks|planks_oak", Use::SOLID, wood))
            wood.clear();
        if (!pack->standIn("iron_block", Use::SOLID, iron))
            iron.clear();
    }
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
    // stays in memory, the other island is let go when the Scenery switch
    // changes. Each reads back from its save (WorldSave.h) in a few seconds.
    if (!tw->menu.inWorld())
    {
        m_land.unload(false);
        m_land.unload(true);
        m_ocean.unload();
        lighting.invalidateFarShadow();
        drawLoadingScreen(0.0f, nullptr);
        return false;
    }
    const bool flat = !sceneryOn();
    m_land.unload(!flat);

    // The sea floor builds alongside the island, so it is there when Water
    // is turned on; it is waited for only when it is drawn.
    const bool oceanReady = m_ocean.prepare();
    const bool needOcean = tw->settings.water && tw->settings.lighting;
    // about two frames' worth of display lists at a time, so the bar moves
    const bool landReady = m_land.prepare(flat, 0.03f);
    if (landReady && (oceanReady || !needOcean))
        return true;

    float done = m_land.progress(flat);
    // as a sandbox game says it: reading the save, making a new world, or
    // turning the blocks into something to draw
    const char *stage = m_land.loadingSave(flat)
                            ? "Loading world"
                            : (done < 0.7f ? "Generating terrain" : "Building terrain");
    if (needOcean)
    {
        done = 0.85f * done + 0.15f * m_ocean.progress();
        if (landReady)
            stage = "Building the sea floor";
    }
    drawLoadingScreen(done, stage);
    if (!platform::hasTimeout(redrawSoon, this))
        platform::addTimeout(1.0 / 30.0, redrawSoon, this);
    return false;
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

    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    const float width = static_cast<float>(w()), height = static_cast<float>(h());
    glOrtho(0.0, static_cast<double>(width), 0.0, static_cast<double>(height), -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    // the dirt, darkened, in tiles of 64 pixels
    if (m_loadingTexture == 0)
        m_loadingTexture = PixelArt::upload(LandTextures::make(LandTextures::DIRT), true);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, m_loadingTexture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    const float tile = 64.0f;
    glColor3f(0.25f, 0.25f, 0.25f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(0.0f, 0.0f);
    glTexCoord2f(width / tile, 0.0f);
    glVertex2f(width, 0.0f);
    glTexCoord2f(width / tile, height / tile);
    glVertex2f(width, height);
    glTexCoord2f(0.0f, height / tile);
    glVertex2f(0.0f, height);
    glEnd();
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);

    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopAttrib();

    // Without a stage only the dirt: the title and its screens draw over it.
    if (stage == nullptr)
        return;

    // The stage in the pixel font over a grey bar that fills with green, and
    // the percentage under it (Ui/Gui.h).
    const float filled = fmaxf(0.0f, fminf(1.0f, done));
    m_gui.beginFrame(w(), h());
    const int middleX = m_gui.width() / 2, middleY = m_gui.height() / 2;
    m_gui.text(middleX, middleY - 16, stage, ui::kWhite, ui::Align::Center);
    const int barWidth = m_gui.width() * 3 / 5 < 200 ? m_gui.width() * 3 / 5 : 200;
    const ui::Rect bar = {middleX - barWidth / 2, middleY, barWidth, 3};
    m_gui.fill(bar, {128, 128, 128, 255});
    m_gui.fill({bar.x, bar.y, static_cast<int>(static_cast<float>(barWidth) * filled), bar.h},
               {128, 255, 128, 255});
    char percent[16];
    snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(filled * 100.0f));
    m_gui.text(middleX, middleY + 9, percent, {204, 204, 204, 255}, ui::Align::Center);
    m_guiRenderer.draw(m_gui);
}
