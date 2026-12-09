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

                  Not yet (step 10h): the Fly camera's horizon, the planar
                  shadows of Lighting off, each car's sky light, a texture
                  pack's pictures, the graphics card's times on F3.

*************************************************************************/
#include "TrainView.H"

#include "AdvancedLighting.h"
#include "ControlPointShape.h"
#include "LandTextures.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "TrainModel.h"
#include "TrainWindow.H"
#include "Utilities/Platform.H"
#include "VulkanGame.h"

#include <cmath>
#include <cstdio>

namespace
{
// Behind the title, its screens and the loading screen: the dirt's own
// colour, darkened as OpenGL's loading screen darkens its tiles (the
// tiles themselves come with step 10h).
void dirtColour(float rgba[4])
{
    static float dirt[3] = {-1.0f, 0.0f, 0.0f};
    if (dirt[0] < 0.0f)
    {
        const PixelArt::Image pixels = LandTextures::make(LandTextures::DIRT);
        double sum[3] = {0.0, 0.0, 0.0};
        size_t count = 0;
        for (size_t i = 0; i + 3 < pixels.size(); i += 4, ++count)
            for (int k = 0; k < 3; ++k)
                sum[k] += pixels[i + static_cast<size_t>(k)];
        for (int k = 0; k < 3; ++k)
            dirt[k] = count > 0 ? static_cast<float>(sum[k] / count / 255.0 * 0.25) : 0.0f;
    }
    for (int k = 0; k < 3; ++k)
        rgba[k] = dirt[k];
    rgba[3] = 1.0f;
}
} // namespace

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
    if (key == m_vulkanTrackKey)
        return false;
    m_vulkanTrackKey.swap(key);
    return true;
}

//************************************************************************
//
// * One frame with Vulkan: the world (or the loading screen), then the
//   interface, as draw() and drawFrame() do it with OpenGL
//========================================================================
void TrainView::drawVulkan(VulkanGame &game)
{
    perf.setGpuStamp(nullptr, nullptr); // (no timestamps on F3 yet: step 10h)
    perf.begin(PerfStage::Setup, PerfStats::clock());
    if (glRenderer.empty())
    {
        // the About and F3 screens say what draws
        glRenderer = game.info().gpu + " / Vulkan";
        glVersionText.clear();
    }
    frameShowsScene = false;
    float clear[4];
    dirtColour(clear);
    VulkanScene::Frame frame;
    LightingFrame sun;
    bool world = false;
    if (!tw->menu.inWorld())
    {
        // As a block game: the title and its screens have no world loaded
        // (one left with Quit to Title is let go), as worldReady() does.
        game.leaveWorld();
    }
    else
    {
        VulkanScene *const played = game.enterWorld(!sceneryOn());
        if (!played)
        {
            // the world could not go onto the card: as any failure while
            // drawing, the window closes and main says why (back to OpenGL)
            perf.end(PerfStage::Setup, PerfStats::clock());
            tw->vulkanFailed(game.worldError());
            return;
        }
        VulkanScene &scene = *played;
        // a new world (or the other island, also straight from the other
        // one with the Scenery switch) is given the track again
        if (m_vulkanWorld != game.worldGeneration())
        {
            m_vulkanWorld = game.worldGeneration();
            m_vulkanTrackKey.clear();
        }
        const TrackSplineType spline = static_cast<TrackSplineType>(tw->settings.spline);
        if (vulkanTrackChanged())
            scene.setTrack(*m_pTrack, spline, tw->settings.adaptiveTrack);

        // The camera, worked out once a frame as setProjection() does (the
        // Chase camera moves on each time), kept for picking, the stone and
        // Fly's handover as drawFrame() keeps it.
        CameraMatrices camera;
        cameraMatrices(camera);
        for (int i = 0; i < 16; ++i)
        {
            frame.projection[i] = camera.projection[i];
            frame.view[i] = camera.view[i];
            m_editCamera.view[i] = camera.view[i];
            m_editCamera.projection[i] = camera.projection[i];
        }
        m_editCamera.viewport[0] = 0;
        m_editCamera.viewport[1] = 0;
        m_editCamera.viewport[2] = w();
        m_editCamera.viewport[3] = h();
        m_editCameraOrthographic = tw->settings.camera == CameraView::Top;
        m_editCameraValid = true;
        if (tw->settings.camera != CameraView::Fly)
        {
            for (int i = 0; i < 16; ++i)
                m_flyHandover[i] = m_editCamera.view[i];
            m_flyHandoverTop = tw->settings.camera == CameraView::Top;
            m_flyHandoverValid = true;
        }
        // where the camera is and which way it looks: the view undone
        float inverse[16];
        if (!invert(camera.view, inverse))
            identity(inverse);
        for (int k = 0; k < 3; ++k)
        {
            frame.eye[k] = inverse[12 + k];
            frame.look[k] = -inverse[8 + k];
        }
        frame.pixelWidth = w();
        frame.pixelHeight = h();

        // The settings, as drawFrame() and drawAdvanced() read them.
        const SceneSettings &s = tw->settings;
        frame.hour = s.timeOfDay;
        frame.seconds = animationTime();
        frame.sun = s.lighting;
        frame.water = s.water;
        frame.waves = WaterWaves::fromIndex(s.waves);
        frame.skyMapped = s.reflect == 1; // (as TrainViewEffects' toggles)
        frame.bloom = s.bloom;
        frame.ssao = s.ssao;
        if (s.lighting)
        {
            // the casters, the train, the weather and the materials as
            // OpenGL's sun has them
            fillLightingFrame(sun);
            frame.lighting = &sun;
            frame.rain = sun.rain;
            frame.wetness = sun.wetness;
            frame.materials = sun.materials;
        }
        // The track and the train (not seen from the Train camera, which
        // rides it), the trestles under it on the scenery.
        const bool track = m_pTrack->points.size() >= 4;
        frame.track = m_pTrack;
        frame.showRide = track;
        if (track && s.camera != CameraView::Train)
        {
            TrainModel::parts(*m_pTrack, spline, animationTime(), m_vulkanTrain);
            frame.train = &m_vulkanTrain;
        }
        frame.trestles = sceneryOn();
        // step 10g: the control points while Edit shows them, as drawStuff()
        if (canEdit())
        {
            ControlPointShape::parts(*m_pTrack, selectedCube, m_vulkanPoints);
            frame.points = &m_vulkanPoints;
        }

        if (!scene.build(frame))
        {
            // the loading screen, as worldReady() shows it
            const float done = scene.islandProgress();
            const char *stage = scene.loadingSave()
                                    ? "Loading world"
                                    : (done < 0.7f ? "Generating terrain" : "Building terrain");
            if (done >= 1.0f)
                stage = "Building the sea floor";
            layOutLoading(done, stage);
            if (!platform::hasTimeout(redrawSoon, this))
                platform::addTimeout(1.0 / 30.0, redrawSoon, this);
        }
        else
        {
            world = true;
            frameShowsScene = true;
            // the sky's colour with the sun (the sea's sky covers it when
            // drawn), else TrainView's blue
            if (s.lighting)
                AdvancedLighting::skyColor(s.timeOfDay, clear);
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
    PerfScope scene(PerfStage::Scene);
    std::string error;
    if (!game.draw(clear, world ? &frame : nullptr, m_gui, error))
        tw->vulkanFailed(error);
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
