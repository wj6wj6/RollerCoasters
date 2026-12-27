/************************************************************************
     File:        ShootPlay.cpp

     Comment:     See ShootPlay.h.

*************************************************************************/

#include "ShootPlay.h"

#include <math.h>

#include <algorithm>

#include "CallBacks.H"
#include "OceanWorld.h"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"

namespace
{
constexpr float kAgain = 0.22f; // seconds between shots with the button held
constexpr ui::Color kBack = {0, 0, 0, 150};
} // namespace

ShootGame::Solid ShootPlay::rock() const
{
    return [this](const Pnt3f &at) { return solid(at); };
}

void ShootPlay::prepare()
{
    // on a track of one's own if there is one, else round the island
    if (!hasOwnTrack(m_tw.m_Track))
        putGrandTour(m_tw);
    m_tw.setCamera(CameraView::Train);
}

void ShootPlay::begin()
{
    if (onGrandTour(m_tw)) // (over the land first)
        m_tw.m_Track.trainU = static_cast<float>(OceanWorld::landStart()) - 1.3f;
    m_path.build(m_tw.m_Track, static_cast<TrackSplineType>(m_tw.settings.spline));
    m_game.start(m_path, m_path.distanceAt(m_tw.m_Track.trainU), m_seed++);
    m_held = m_record = false;
    m_tw.trainView->cameras.headLook.reset();
    m_tw.settings.run = true;
    show();
}

void ShootPlay::show()
{
    m_tw.m_Track.trainU = m_path.parameter(m_game.distance());
    TrainModel::setProps(m_game.boxes());
}

void ShootPlay::shoot()
{
    const Sight from = sight();
    m_game.shoot(from.eye, from.forward, rock());
    m_sinceShot = 0.0f;
}

void ShootPlay::advance(float seconds)
{
    const bool playing = aims();
    m_game.advance(seconds, m_path, rock());
    m_sinceShot += seconds;
    if (m_held && aims() && m_sinceShot >= kAgain)
        shoot();
    if (playing && !aims() && m_game.score() > m_best)
    {
        m_best = m_game.score();
        m_record = true;
    }
    show();
}

bool ShootPlay::key(const InputEvent &e)
{
    if (aims() || !againKey(e))
        return false;
    begin();
    return true;
}

bool ShootPlay::mouse(const InputEvent &e)
{
    if (!aims() || !m_tw.settings.run || e.button != Mouse::Left)
        return false;
    if (e.type == InputType::Push)
    {
        m_held = true;
        shoot();
        return true;
    }
    if (e.type == InputType::Release)
        m_held = false;
    return false;
}

void ShootPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        advance(kPiece);
        const Sight now = sight();
        Pnt3f way;
        if (!m_game.aim(now.eye, now.forward, rock(), way))
            continue;
        lookAlong(way, 5.0f);
        const Sight then = sight();
        if (m_sinceShot > 0.45f && m_game.sighted(then.eye, then.forward, rock()).any())
            shoot();
    }
}

void ShootPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2, cy = gui.height() / 2;
    const bool dragon = m_game.phase() == ShootGame::Phase::Dragon;
    // points where they were won
    for (const ShootGame::Mark &mark : m_game.marks())
    {
        int x = 0, y = 0;
        const float age = m_game.seconds() - mark.since;
        if (onScreen(gui, mark.at, x, y))
            bigText(gui, x, y - 10 - static_cast<int>(26.0f * age), mark.text, 2, ui::kYellow);
    }
    gui.fill({cx - 92, 4, 184, 36}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.score()), 2, ui::kWhite);
    gui.text(cx - 86, 12, dragon ? "DRAGON" : "Time");
    gui.text(cx - 86, 24, std::to_string(static_cast<int>(ceilf(m_game.left()))), ui::kYellow);
    gui.text(cx + 86, 12, "Worth", ui::kWhite, ui::Align::Right);
    gui.text(cx + 86, 24, "x" + std::to_string(m_game.times()),
             m_game.times() > 1 ? ui::Color{120, 235, 120, 255} : ui::kGrey, ui::Align::Right);
    // three hits to the next step
    for (int i = 0; i < 3; ++i)
        gui.fill({cx - 17 + 12 * i, 31, 10, 4}, m_game.times() >= 5 || i < m_game.row() % 3
                                                    ? ui::Color{120, 235, 120, 255}
                                                    : ui::Color{255, 255, 255, 60});
    if (dragon && m_game.dragonHearts() > 0)
    {
        const int w = 180 * m_game.dragonHearts() / ShootGame::kDragonHearts;
        gui.fill({cx - 92, 44, 184, 8}, kBack);
        gui.fill({cx - 90, 46, w, 4}, {214, 90, 240, 255});
    }
    if (aims())
    {
        // the crosshair is yellow when a shot would hit
        const Sight from = sight();
        const bool on = m_game.sighted(from.eye, from.forward, rock()).any();
        const ui::Color colour = on ? ui::Color{255, 224, 60, 255} : ui::Color{255, 255, 255, 230};
        const int gap = m_sinceShot < 0.12f ? 6 : (on ? 3 : 4);
        const ui::Rect bars[4] = {{cx - gap - 7, cy - 1, 7, 2},
                                  {cx + gap, cy - 1, 7, 2},
                                  {cx - 1, cy - gap - 7, 2, 7},
                                  {cx - 1, cy + gap, 2, 7}};
        for (const ui::Rect &bar : bars)
            gui.fill({bar.x - 1, bar.y - 1, bar.w + 2, bar.h + 2}, {0, 0, 0, 150});
        for (const ui::Rect &bar : bars)
            gui.fill(bar, colour);
        if (m_game.seconds() < 7.0f)
            hint(gui, "Aim with the mouse   Click or hold to shoot", 24);
        else if (dragon && m_game.left() > ShootGame::kDragon - 4.0f)
            hint(gui, "Shoot the dragon!", 24);
        return;
    }
    const int shots = (std::max)(1, m_game.shots());
    if (result(gui, m_game.rank(),
               {(m_record ? "New best: " : "Score ") + std::to_string(m_game.score()) +
                    (m_record ? "" : "   Best " + std::to_string(m_best)),
                std::to_string(m_game.hits()) + " hits, " +
                    std::to_string(100 * m_game.hits() / shots) + "% of your shots",
                m_game.dragonHearts() <= 0 ? "The dragon is beaten!" : "The dragon got away"}))
        begin();
}
