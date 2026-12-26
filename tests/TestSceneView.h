// The view the cameras and the point editor work in (SceneView), as the program's TrainView is
// it, without the window and the drawing: the starter track, the default keys, a clock the
// check moves and blocks where it puts them.
#pragma once

#include <functional>

#include "KeyBinds.h"
#include "MatrixMath.h"
#include "SceneCameras.h"
#include "SceneSettings.h"
#include "SceneView.h"
#include "Track.H"
#include "TrackHistory.h"

class TestSceneView : public SceneView
{
  public:
    TestSceneView()
    {
        cameras.setup();
    }
    int viewWidth() const override
    {
        return 800;
    }
    int viewHeight() const override
    {
        return 600;
    }
    void requestRedraw() override
    {
    }
    SceneSettings &settings() const override
    {
        return m_settings;
    }
    const KeyBinds &keys() const override
    {
        return m_keys;
    }
    CTrack &track() const override
    {
        return m_track;
    }
    void sceneChanged() override
    {
    }
    Show show() const override
    {
        return Show();
    }
    bool chaseBlocked(const Pnt3f &p) const override
    {
        return blocked && blocked(p);
    }
    float realTime() const override
    {
        return seconds;
    }
    void cameraChanged() override
    {
        cameras.cameraChanged();
    }
    bool mouseIsCaptured() const override
    {
        return captured;
    }
    void setMouseCaptured(bool on) override
    {
        captured = on;
    }
    void pushHistory(const TrackHistory::Snapshot &before) override
    {
        history.push(before);
        ++steps;
    }
    void undoEdit() override
    {
    }
    void redoEdit() override
    {
    }
    void removePoint() override
    {
        ++removed;
    }

    // A frame with the selected camera, as TrainView draws one.
    CameraMatrices drawFrame()
    {
        CameraMatrices now;
        cameras.cameraMatrices(now);
        double view[16], projection[16];
        for (int i = 0; i < 16; ++i)
        {
            view[i] = now.view[i];
            projection[i] = now.projection[i];
        }
        cameras.frameDrawn(view, projection);
        return now;
    }

    mutable SceneSettings m_settings;
    mutable CTrack m_track;
    KeyBinds m_keys; // the defaults
    TrackHistory history;
    SceneCameras cameras{*this};
    std::function<bool(const Pnt3f &)> blocked; // where the blocks are; empty: none
    float seconds = 0.0f;
    bool captured = false;
    int steps = 0;   // undo steps pushed
    int removed = 0; // removePoint() calls
};
