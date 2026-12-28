/************************************************************************
     File:        SnakePlay.cpp

     Comment:     See SnakePlay.h.

*************************************************************************/

#include "SnakePlay.h"

#include <algorithm>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kGold = {255, 214, 80, 255}, kRed = {255, 96, 80, 255};
constexpr float kResultAfter = 1.2f;
} // namespace

void SnakePlay::prepare()
{
    clearRails();
    m_tw.setCamera(CameraView::World);
    m_tw.settings.timeOfDay = 14.0f;
}

void SnakePlay::begin()
{
    m_game.start(m_seed++);
    m_record = false;
    m_tw.settings.run = true;
    hideTrain();
    show();
}

void SnakePlay::show()
{
    look(Pnt3f(0.0f, 94.0f, 52.0f), Pnt3f(0.0f, 0.0f, 3.0f));
    TrainModel::setProps(m_game.boxes());
}

void SnakePlay::advance(float seconds)
{
    const bool before = m_game.over();
    m_game.advance(seconds);
    if (!before && m_game.over() && m_game.score() > m_best)
    {
        m_best = m_game.score();
        m_record = true;
    }
    show();
}

bool SnakePlay::key(const InputEvent &e)
{
    const int way = wayOf(e);
    if (m_game.over())
    {
        if (m_game.sinceOver() < kResultAfter || !againKey(e))
            return way >= 0;
        begin();
        return true;
    }
    if (way < 0)
        return false;
    if (e.type == InputType::KeyDown && m_tw.settings.run)
        m_game.turn(static_cast<SnakeGame::Way>(way));
    return true;
}

bool SnakePlay::mouse(const InputEvent &e)
{
    // (the camera stays where it is)
    return e.type == InputType::Push || e.type == InputType::Drag || e.type == InputType::Wheel;
}

void SnakePlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        m_game.pilot();
        advance(kPiece);
    }
}

void SnakePlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    if (m_game.over())
    {
        if (m_game.sinceOver() < kResultAfter)
            bigText(gui, cx, gui.height() / 2 - 50, "CRASH!", 4, kRed);
        else if (result(gui, "THE LONG TRAIN",
                        {std::to_string(m_game.score()) + " points",
                         std::to_string(m_game.wagons()) + " wagons in " +
                             std::to_string(static_cast<int>(m_game.seconds())) + " seconds",
                         m_record ? "A new best!" : "Best " + std::to_string(m_best) + " points"}))
            begin();
        return;
    }
    gui.fill({cx - 92, 4, 184, 26}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.score()), 2, ui::kWhite);
    gui.text(cx - 86, 13, std::to_string(m_game.wagons()) + " wagons");
    gui.text(cx + 86, 13, "Best " + std::to_string((std::max)(m_best, m_game.score())), ui::kGrey,
             ui::Align::Right);
    if (m_game.goldLeft() > 0.0f)
    {
        gui.fill({cx - 60, 34, 120, 14}, kBack);
        gui.text(cx, 36, "Gold: 5 points", kGold, ui::Align::Center);
        gui.fill({cx - 60, 46, static_cast<int>(120.0f * m_game.goldLeft()), 2}, kGold);
    }
    if (m_game.blocked())
        bigText(gui, cx, 60, "TURN!", 3, kRed);
    if (m_game.seconds() < 7.0f)
        hint(gui, "Arrows or WASD: turn. Pick up wagons, keep off your own", 24);
}
