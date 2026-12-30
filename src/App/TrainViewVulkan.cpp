/************************************************************************
     File:        TrainViewVulkan.cpp

     Comment:     TrainView's frame when the window is Vulkan's (docs/adr/
                  0022, step 10f): the same camera (cameraMatrices()), the
                  same settings and the same sun's frame (fillLightingFrame)
                  as the OpenGL frame in TrainView.cpp, handed to
                  VulkanScene through VulkanGame instead of drawn with
                  OpenGL; the same interface (GameMenu into m_gui) drawn
                  over it by VulkanGui. No OpenGL here.

                  Step 10g: the control points go to VulkanRide with the
                  train (ControlPointShape), the handles and the other
                  editing aids into the interface (layOutEditOverlay).

                  Step 10h: Lighting off's horizon and planar shadows
                  (ClassicFrame.h), each car's sky light (fillLightingFrame
                  works it out, TrainModel::parts carries it), the dirt
                  behind the title and the loading screen (Gui::backdrop).
                  Step 10i: the texture pack's pictures (setTexturePack()
                  keeps the pack, VulkanScene is given it).
                  Step 10j: the graphics card's times on F3, each phase and
                  part stamped by the pieces that draw it (VulkanRenderer::
                  timeFrame, stageTimes), as PerfGpu stamps OpenGL's.

*************************************************************************/
#include "TrainView.H"

#include "AdvancedLighting.h"
#include "ClassicFrame.h"
#include "ControlPointShape.h"
#include "MatrixMath.h"
#include "RenderPlan.h"
#include "TrainModel.h"
#include "TrainWindow.H"
#include "Utilities/Platform.H"
#include "VulkanGame.h"

#include <array>
#include <cmath>
#include <cstdio>

//************************************************************************
//
// * The track's fingerprint: where its points are, the spline and the
//   rails' sampling, so it goes onto the card again only when one of them
//   changes (not which way the points are up: the rails and the trestles
//   do not read it, so tilting a point with R does not rebuild them)
//========================================================================
bool TrainView::vulkanTrackChanged()
{
    std::vector<float> key;
    key.reserve(m_pTrack->points.size() * 3 + 2);
    for (const ControlPoint &p : m_pTrack->points)
        for (float v : {p.pos.x, p.pos.y, p.pos.z})
            key.push_back(v);
    key.push_back(static_cast<float>(tw->settings.spline));
    key.push_back(tw->settings.adaptiveTrack ? 1.0f : 0.0f);
    key.push_back(m_pTrack->open ? 1.0f : 0.0f);
    // (the journey says so itself: going the other way at its fork changes
    // the train's way, not the rails that are there)
    if (tw->journey.active())
        key = {-1.0f, static_cast<float>(tw->journey.rails()),
               static_cast<float>(tw->settings.spline), tw->settings.adaptiveTrack ? 1.0f : 0.0f};
    if (key == m_vulkanTrackKey)
        return false;
    m_vulkanTrackKey.swap(key);
    return true;
}

// What a frame draws of the world: `frame` points to the sun's frame.
struct TrainView::VulkanShot
{
    VulkanScene::Frame frame;
    LightingFrame sun;
};

//************************************************************************
//
// * One frame with Vulkan: the world (or the loading screen), then the
//   interface, as draw() and drawFrame() do it with OpenGL
//========================================================================
void TrainView::drawVulkan(VulkanGame &game)
{
    // F3: the card stamps this frame's phases itself (step 10j), no
    // OpenGL queries; the times come back a few frames later.
    perf.setGpuStamp(nullptr, nullptr);
    VulkanRenderer &renderer = game.renderer();
    renderer.setGenerationRequested(
        tw->settings.graphics.lighting ? tw->settings.graphics.frameGeneration : 0);
    perfGpuOn = perf.enabled() && renderer.canTime();
    renderer.timeFrame(perfGpuOn ? perf.currentId() : 0);
    perf.begin(PerfStage::Setup, PerfStats::clock());
    if (glRenderer.empty())
    {
        // the About and F3 screens say what draws
        glRenderer = game.info().gpu + " / Vulkan";
        glVersionText.clear();
    }
    frameShowsScene = false;
    // black behind the title and the loading screen, as OpenGL clears it
    // (the dirt is the interface's: Gui::backdrop)
    float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    VulkanShot shot;
    bool world = false;
    if (!tw->menu.inWorld())
    {
        // As a block game: the title and its screens have no world loaded
        // (one left with Quit to Title is let go), as worldReady() does.
        game.leaveWorld();
    }
    else
    {
        vulkanSettings(shot);
        std::string error;
        if (!vulkanWorldReady(game, shot, world, error))
        {
            // the world could not go onto the card: as any failure while
            // drawing, the window closes and main says why (back to OpenGL)
            perf.end(PerfStage::Setup, PerfStats::clock());
            tw->vulkanFailed(error);
            return;
        }
        if (world)
        {
            vulkanWorld(shot);
            vulkanCamera(shot);
            frameShowsScene = true;
            // the sky's colour with the sun (the sea's sky covers it when
            // drawn), else TrainView's blue
            if (tw->settings.graphics.lighting)
                AdvancedLighting::skyColor(tw->settings.timeOfDay, clear);
            else
            {
                clear[0] = 0.0f;
                clear[1] = 0.0f;
                clear[2] = 0.3f;
            }
        }
    }
    perf.end(PerfStage::Setup, PerfStats::clock());
    if (world)
    {
        PerfScope overlay(PerfStage::Overlay);
        layOutEditOverlay(); // the editing aids, drawn with the interface
    }

    // the interface over it, as draw() lays it over OpenGL's frame
    if (frameShowsScene || !tw->menu.inWorld())
        tw->layOutInterface();
    // --screenshot reads back the frame it saves (finishAutomatedFrame():
    // the last of automation->frames with the scene), not every frame (a
    // copy waits for the card)
    if (automation && automation->mode == AppControl::Mode::Screenshot && frameShowsScene &&
        automationFrames + 1 >= automation->frames)
        game.captureNext();
    // (F3's processor times come from the pieces as they record, the waits
    // for the card and the screen go to Swap / wait: step 10k)
    std::string error;
    if (!game.draw(clear, world ? &shot.frame : nullptr, m_gui, error))
        tw->vulkanFailed(error);
    // an earlier frame's card times, now the card is done with it
    uint64_t timedId = 0;
    std::array<double, PerfStats::kStages> times{};
    if (renderer.stageTimes(timedId, times))
        perf.gpuTimes(timedId, times);
}

// The settings, as drawFrame() and drawAdvanced() read them.
void TrainView::vulkanSettings(VulkanShot &shot) const
{
    VulkanScene::Frame &frame = shot.frame;
    const SceneSettings &s = tw->settings;
    frame.hour = s.timeOfDay;
    frame.seconds = animationTime();
    frame.show = static_cast<float>(tw->showClock);
    frame.sun = s.graphics.lighting;
    frame.water = s.water;
    frame.waves = WaterWaves::fromIndex(s.waves);
    frame.skyMapped = s.reflect == 1; // (as TrainViewEffects' toggles)
    frame.bloom = s.graphics.bloom;
    frame.godRays = s.graphics.godRays;
    frame.ssao = s.graphics.ssaoOn();
    frame.ssaoPlan = RenderPlan::ssao(s.graphics.ssao);
    frame.particles = RenderPlan::particles(s.graphics.particles);
    frame.clouds = RenderPlan::clouds(s.graphics.clouds);
    frame.renderScale = s.graphics.renderScale;
    frame.dlss = s.graphics.dlss;
    frame.frameGeneration = s.graphics.frameGeneration &&
                            tw->vulkan->renderer().generation().available() &&
                            tw->menu.screen() == GameMenu::Screen::None;
    frame.cameraId = static_cast<int>(s.camera);
    const RenderPlan::Shadows shadows =
        RenderPlan::shadowMaps(s.graphics.lighting, s.graphics.shadows);
    frame.shadowFineSize = shadows.fineSize;
    frame.shadowFarSize = shadows.farSize;
    // (ADR 0037: with Shadows Off there are none to trace either)
    frame.rayShadows = s.graphics.rayShadows && s.graphics.shadowsOn();
    frame.rayReflections = s.graphics.rayReflections;
    frame.rayLight = s.graphics.rayLight;
    frame.pathTracing = s.graphics.pathTracing;
    frame.frozen = s.frozen;
    frame.reflections = RenderPlan::waterReflections(s.graphics.waterReflections);
    frame.underwater = RenderPlan::underwater(s.graphics.underwaterFancy);
    if (s.archipelago) // (rays want a land that stays as it is: ADR 0045)
        frame.rayShadows = frame.rayReflections = frame.rayLight = frame.pathTracing = false;
    if (tw->journey.active())
        frame.wake = tw->journey.wake();
}

// The world being there: ordered when it is not, the loading screen laid out
// while it is on its way (`ready` false), and given the track and the texture
// pack as they are now. False, with `error`, when it cannot go onto the card.
bool TrainView::vulkanWorldReady(VulkanGame &game, const VulkanShot &shot, bool &ready,
                                 std::string &error)
{
    const VulkanScene::Frame &frame = shot.frame;
    const SceneSettings &s = tw->settings;
    // A world not there yet (or the other island, also straight from this
    // one with the Scenery switch): all of it on a thread of its own, so
    // the window draws the loading screen from this frame on.
    const TrackSplineType spline = static_cast<TrackSplineType>(s.spline);
    if (!game.hasWorld(!sceneryOn(), s.archipelago))
    {
        VulkanScene::Order order;
        order.setup.flat = !sceneryOn();
        order.setup.archipelago = s.archipelago;
        // a new track stands on the scenery's trestles, and the Chase
        // camera asks where the blocks are (VulkanScene::solidAt)
        order.setup.keepWorld = true;
        order.setup.pack = m_texturePack;
        order.setup.shadowFineSize = frame.shadowFineSize;
        order.setup.shadowFarSize = frame.shadowFarSize;
        order.track = tw->journey.active() ? tw->journey.shown() : *m_pTrack;
        order.spline = spline;
        order.adaptive = s.adaptiveTrack;
        order.frame = frame;
        if (tw->journey.active())
        {
            // the islands near the first picture's camera come first
            const Pnt3f eye = tw->journey.eye();
            order.frame.eye[0] = eye.x;
            order.frame.eye[1] = eye.y;
            order.frame.eye[2] = eye.z;
        }
        order.window = game.renderer().extent();
        game.loadWorld(order);
        m_vulkanTrackKey.clear();
        vulkanTrackChanged(); // (it has this one)
    }
    ready = !game.worldLoading();
    VulkanScene *const scene = game.world(); // (none while it loads)
    if (ready && !scene)
    {
        error = game.worldError();
        return false;
    }
    float done = game.loadProgress();
    const char *stage = game.loadStage();
    if (scene)
    {
        // step 10i: a texture pack chosen while playing (nothing done
        // when it is the one the world already has)
        if (!scene->setTexturePack(m_texturePack, error))
            return false;
        // the track, when it is not the one the world has
        if (vulkanTrackChanged())
            scene->setTrack(tw->journey.active() ? tw->journey.shown() : *m_pTrack, spline,
                            s.adaptiveTrack);
        m_vulkanRailSamples = scene->railSampleCount();
        m_vulkanUniformSamples = scene->uniformSampleCount();
        // (the sea floor, when Water is first turned on while playing)
        ready = scene->build(frame);
        done = scene->islandProgress();
        stage = "Building the sea floor";
    }
    if (!ready)
    {
        // the loading screen, as worldReady() shows it
        layOutLoading(done, stage);
        if (!platform::hasTimeout(redrawSoon, this))
            platform::addTimeout(1.0 / 30.0, redrawSoon, this);
    }
    return true;
}

// What the world frame draws, only once the world is there, as
// OpenGL's drawFrame() reads it only after worldReady(): while
// loading, each car's sky light found few or no blocks and eased
// from the open sky into the tunnel over the loading frames, a
// different light in each run.
void TrainView::vulkanWorld(VulkanShot &shot)
{
    VulkanScene::Frame &frame = shot.frame;
    const SceneSettings &s = tw->settings;
    if (s.graphics.lighting)
    {
        // the casters, the train, the weather and the materials as
        // OpenGL's sun has them
        fillLightingFrame(shot.sun);
        frame.lighting = &shot.sun;
        frame.rain = shot.sun.rain;
        frame.wetness = shot.sun.wetness;
        frame.materials = shot.sun.materials;
    }
    // The track and the train (not seen from the Train camera, which
    // rides it), the trestles under it on the scenery.
    const bool track = m_pTrack->points.size() >= 4;
    frame.track = m_pTrack;
    frame.showRide = track;
    if (track && s.camera != CameraView::Train)
    {
        TrainModel::parts(*m_pTrack, static_cast<TrackSplineType>(s.spline), animationTime(),
                          m_vulkanTrain);
        if (tw->journey.active())
            tw->journey.people(m_vulkanTrain);
        frame.train = &m_vulkanTrain;
    }
    frame.trestles = sceneryOn();
    // step 10h: with Lighting off, what drawFrame() adds (the same rules)
    frame.horizon = ClassicFrame::horizonWanted(s.graphics.lighting, s.camera == CameraView::Fly);
    frame.planarShadows = ClassicFrame::shadowsWanted(s.graphics.lighting, s.graphics.shadowsOn(),
                                                      s.camera == CameraView::Top, sceneryOn());
    // step 10g: the control points while Edit shows them, as drawStuff()
    if (editor.canEdit())
    {
        ControlPointShape::parts(*m_pTrack, editor.selectedCube, m_vulkanPoints);
        frame.points = &m_vulkanPoints;
    }
}

// The camera, worked out once a frame as setProjection() does (the
// Chase camera moves on each time), kept for picking, the stone and
// Fly's handover as drawFrame() keeps it. Only once the world is
// there, as OpenGL's drawFrame() sets the camera only after
// worldReady(): while loading, the Chase camera found no blocks
// and eased from out in the open into the tunnel over the first
// frames, a different place in each run.
void TrainView::vulkanCamera(VulkanShot &shot)
{
    VulkanScene::Frame &frame = shot.frame;
    CameraMatrices camera;
    cameras.cameraMatrices(camera);
    double view[16], projection[16];
    for (int i = 0; i < 16; ++i)
    {
        frame.projection[i] = camera.projection[i];
        frame.view[i] = camera.view[i];
        view[i] = camera.view[i];
        projection[i] = camera.projection[i];
    }
    cameras.frameDrawn(view, projection);
    // where the camera is and which way it looks: the view undone
    float inverse[16];
    if (!invert(camera.view, inverse))
        identity(inverse);
    for (int k = 0; k < 3; ++k)
    {
        frame.eye[k] = inverse[12 + k];
        frame.look[k] = -inverse[8 + k];
    }
    // phase 3e: with Lighting: Classic, the headlight and the rain,
    // as drawFrame() has them
    frame.headlight = classicHeadlight(tw->settings.graphics.lighting);
    classicRain(tw->settings.graphics.lighting, frame.eye, m_rainLines);
    frame.rainLines = &m_rainLines;
    frame.pixelWidth = w();
    frame.pixelHeight = h();
}

//************************************************************************
//
// * The loading screen's stage, bar and percentage in m_gui (Ui/Gui.h),
//   over whatever is behind it
//========================================================================
void TrainView::layOutLoading(float done, const char *stage)
{
    const float filled = fmaxf(0.0f, fminf(1.0f, done));
    m_gui.beginFrame(w(), h());
    m_gui.backdrop(); // the dark dirt behind it (step 10h)
    const int middleX = m_gui.width() / 2, middleY = m_gui.height() / 2;
    m_gui.text(middleX, middleY - 16, stage, ui::kWhite, ui::Align::Center);
    const int barWidth = m_gui.width() * 3 / 5 < 200 ? m_gui.width() * 3 / 5 : 200;
    const ui::Rect bar = {middleX - barWidth / 2, middleY, barWidth, 3};
    m_gui.fill(bar, {128, 128, 128, 255});
    m_gui.fill({bar.x, bar.y, static_cast<int>(static_cast<float>(barWidth) * filled), bar.h},
               {128, 255, 128, 255});
    char percent[16];
    std::snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(filled * 100.0f));
    m_gui.text(middleX, middleY + 9, percent, {204, 204, 204, 255}, ui::Align::Center);
}
