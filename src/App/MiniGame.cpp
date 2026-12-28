/************************************************************************
     File:        MiniGame.cpp

     Comment:     See MiniGame.h.

*************************************************************************/

#include "MiniGame.h"

#include <math.h>

#include <algorithm>
#include <array>

#include "TrackRenderer.H"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "TransformGizmo.h"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 160};
}

MiniGame::Sight MiniGame::sight() const
{
    CameraMatrices camera;
    m_tw.trainView->cameras.cameraMatrices(camera);
    const float *v = camera.view;
    Sight s;
    s.eye = Pnt3f(-(v[0] * v[12] + v[1] * v[13] + v[2] * v[14]),
                  -(v[4] * v[12] + v[5] * v[13] + v[6] * v[14]),
                  -(v[8] * v[12] + v[9] * v[13] + v[10] * v[14]));
    s.forward = Pnt3f(-v[2], -v[6], -v[10]);
    s.forward.normalize();
    return s;
}

void MiniGame::lookAlong(const Pnt3f &way, float most) const
{
    const CTrack &track = m_tw.m_Track;
    Pnt3f forward =
        track.evaluateTangent(track.trainU, static_cast<TrackSplineType>(m_tw.settings.spline));
    Pnt3f side, up;
    makeTrackFrame(forward, side, up);
    const auto turned = [&](const Pnt3f &d, float &yaw, float &pitch) {
        const float ahead = d.x * forward.x + d.y * forward.y + d.z * forward.z;
        const float left = d.x * side.x + d.y * side.y + d.z * side.z;
        const float high = d.x * up.x + d.y * up.y + d.z * up.z;
        yaw = atan2f(-left, ahead) * 57.29578f;
        pitch = asinf((std::max)(-1.0f, (std::min)(1.0f, high))) * 57.29578f;
    };
    float yaw = 0.0f, pitch = 0.0f, yawNow = 0.0f, pitchNow = 0.0f;
    turned(way, yaw, pitch);
    turned(sight().forward, yawNow, pitchNow);
    float right = yaw - yawNow, higher = pitch - pitchNow;
    right -= 360.0f * floorf(right / 360.0f + 0.5f);
    const float away = (std::max)(0.001f, hypotf(right, higher));
    const float part = (std::min)(1.0f, most / away);
    m_tw.trainView->cameras.headLook.turn(right * part, higher * part);
}

void MiniGame::clearRails() const
{
    m_tw.settings.world = WorldKind::Flat;
    m_tw.settings.laying = true;
}

void MiniGame::hideTrain() const
{
    std::vector<std::array<float, 16>> cars(TrainModel::PlacementCache::kVehicleCount);
    for (std::array<float, 16> &car : cars)
        car = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -600, 0, 1};
    TrainModel::setDerailed(cars);
}

void MiniGame::look(const Pnt3f &eye, const Pnt3f &at) const
{
    if (m_tw.settings.camera == CameraView::World)
        m_tw.trainView->cameras.arcball.lookFrom(eye, at);
}

bool MiniGame::solid(const Pnt3f &at) const
{
    return m_tw.trainView->chaseBlocked(at);
}

bool MiniGame::onScreen(const ui::Gui &gui, const Pnt3f &at, int &x, int &y) const
{
    const TransformGizmo::Camera *const camera = m_tw.trainView->cameras.lastCamera();
    const float p[3] = {at.x, at.y, at.z};
    float px = 0.0f, py = 0.0f;
    if (camera == nullptr || !TransformGizmo::project(*camera, p, px, py))
        return false;
    x = static_cast<int>(px) / gui.scale();
    y = static_cast<int>(py) / gui.scale();
    return true;
}

bool MiniGame::ground(int x, int y, Pnt3f &at) const
{
    const TransformGizmo::Camera *const camera = m_tw.trainView->cameras.lastCamera();
    double from[3], way[3];
    if (camera == nullptr || !TransformGizmo::lineOfSight(*camera, x, y, from, way) ||
        way[1] > -0.02)
        return false;
    const double away = -from[1] / way[1];
    at = Pnt3f(static_cast<float>(from[0] + way[0] * away), 0.0f,
               static_cast<float>(from[2] + way[2] * away));
    return away > 0.0 && hypotf(at.x, at.z) < 130.0f;
}

void MiniGame::bigText(ui::Gui &gui, int centre, int y, const std::string &text, int size,
                       ui::Color colour)
{
    for (int pass = 0; pass < 2; ++pass) // its shadow, then itself
    {
        int pen = centre - ui::PixelFont::textWidth(text) * size / 2;
        const int off = pass == 0 ? (size + 1) / 2 : 0;
        for (const char c : text)
        {
            const int glyph = ui::PixelFont::glyphWidth(c);
            for (int row = 0; row < ui::PixelFont::kCell; ++row)
                for (int column = 0; column < glyph; ++column)
                    if (ui::PixelFont::pixel(c, column, row))
                        gui.fill({pen + column * size + off, y + row * size + off, size, size},
                                 pass == 0 ? ui::Color{20, 20, 24, colour.a} : colour);
            pen += (glyph + 1) * size;
        }
    }
}

void MiniGame::hint(ui::Gui &gui, const std::string &text, int fromBottom)
{
    const int w = ui::PixelFont::textWidth(text) + 12, y = gui.height() - fromBottom;
    gui.fill({(gui.width() - w) / 2, y - 4, w, 16}, kBack);
    gui.text(gui.width() / 2, y, text, ui::kWhite, ui::Align::Center);
}

int MiniGame::wayOf(const InputEvent &e)
{
    if (e.type != InputType::KeyDown && e.type != InputType::KeyUp)
        return -1;
    switch (e.key)
    {
    case 'd':
    case 'D':
    case Key::Right:
        return 0;
    case 's':
    case 'S':
    case Key::Down:
        return 1;
    case 'a':
    case 'A':
    case Key::Left:
        return 2;
    case 'w':
    case 'W':
    case Key::Up:
        return 3;
    default:
        return -1;
    }
}

bool MiniGame::againKey(const InputEvent &e)
{
    return e.type == InputType::KeyDown &&
           (e.key == ' ' || e.key == Key::Enter || e.key == Key::KeypadEnter);
}

bool MiniGame::result(ui::Gui &gui, const std::string &title, const std::vector<std::string> &lines,
                      const std::string &again)
{
    const int cx = gui.width() / 2, tall = 62 + 11 * static_cast<int>(lines.size());
    int y = (gui.height() - tall) / 2 + 10;
    gui.fill({cx - 120, y, 240, tall}, {0, 0, 0, 190});
    bigText(gui, cx, y + 8, title, 2, ui::kYellow);
    y += 30;
    for (const std::string &line : lines)
    {
        gui.text(cx, y, line, ui::kWhite, ui::Align::Center);
        y += 11;
    }
    const bool yes = gui.button({cx - 114, y + 5, 112, 20}, again);
    if (gui.button({cx + 2, y + 5, 112, 20}, "Mini Games"))
        m_tw.menu.show(m_tw, GameMenu::Screen::Games);
    return yes;
}
