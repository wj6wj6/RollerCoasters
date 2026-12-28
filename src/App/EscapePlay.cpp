/************************************************************************
     File:        EscapePlay.cpp

     Comment:     See EscapePlay.h.

*************************************************************************/

#include "EscapePlay.h"

#include <math.h>

#include <algorithm>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kGold = {255, 214, 80, 255}, kRed = {255, 96, 80, 255};
constexpr ui::Color kGreen = {120, 235, 120, 255};
} // namespace

void EscapePlay::prepare()
{
    clearRails();
    m_tw.settings.timeOfDay = 17.0f;
    m_tw.setCamera(CameraView::World);
}

void EscapePlay::begin()
{
    m_game.start(m_seed++);
    m_record = false;
    m_tw.settings.run = true;
    hideTrain();
    show();
}

void EscapePlay::show()
{
    // behind the middle of the course, and shaken by a blow
    const float along = m_game.along(), since = m_game.sinceHit();
    const float shake = since < 0.5f ? (0.5f - since) * 2.4f : 0.0f;
    const GameProps::Frame eye = m_game.place(along - 36.0f, 0.35f * m_game.trainLeft(), 19.0f);
    const GameProps::Frame to = m_game.place(along + 34.0f, 0.2f * m_game.trainLeft(), 0.0f);
    look(eye.point(shake * sinf(61.0f * since), shake * cosf(47.0f * since), 0.0f), to.at);
    TrainModel::setProps(m_game.boxes());
}

void EscapePlay::advance(float seconds)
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

void EscapePlay::steer(int side)
{
    if (m_tw.settings.run)
        m_game.steer(side);
}

bool EscapePlay::key(const InputEvent &e)
{
    if (m_game.over())
    {
        if (m_game.sinceOver() < 1.0f || !againKey(e))
            return false;
        begin();
        return true;
    }
    int side = -1;
    if (e.key == 'a' || e.key == 'A' || e.key == Key::Left)
        side = 0;
    else if (e.key == 'd' || e.key == 'D' || e.key == Key::Right)
        side = 1;
    if (side < 0)
        return false;
    if (e.type == InputType::KeyDown)
        steer(side);
    return true;
}

bool EscapePlay::mouse(const InputEvent &e)
{
    if (m_game.over() || e.type != InputType::Push ||
        (e.button != Mouse::Left && e.button != Mouse::Right))
        return false;
    steer(e.button == Mouse::Left ? 0 : 1);
    return true;
}

void EscapePlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        // (it takes the wrong way now and then, for the dragon to be seen)
        const EscapeGame::Fork *const next = m_game.next();
        if (m_game.passed() % 7 == 4 && m_game.steps() == EscapeGame::kSteps && next)
            m_game.steer(1 - next->good);
        else if (m_game.untilNext() < 1.1f)
            m_game.pilot();
        advance(kPiece);
    }
}

void EscapePlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    gui.fill({cx - 92, 4, 184, 36}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.metres()) + " m", 2, ui::kWhite);
    gui.text(cx + 86, 12, "Coins", ui::kWhite, ui::Align::Right);
    gui.text(cx + 86, 24, std::to_string(m_game.coins()), kGold, ui::Align::Right);
    // how far behind the dragon is, and how much of a step is won back
    gui.text(cx - 86, 12, "Dragon");
    for (int i = 0; i < EscapeGame::kSteps; ++i)
        gui.fill({cx - 86 + 14 * i, 24, 12, 7}, i >= m_game.steps()  ? ui::Color{255, 255, 255, 50}
                                                : m_game.steps() > 1 ? kGreen
                                                                     : kRed);
    if (m_game.steps() < EscapeGame::kSteps)
        for (int i = 0; i < 5; ++i)
            gui.fill({cx - 86 + 8 * i, 34, 6, 2},
                     i < m_game.row() ? kGold : ui::Color{255, 255, 255, 60});
    if (!m_game.over())
    {
        // the points: which way it will take
        const bool left = m_game.points() == 0;
        const int y = gui.height() - 62;
        for (int side = 0; side < 2; ++side)
        {
            const bool set = (side == 0) == left;
            const int x = side == 0 ? cx - 76 : cx + 6;
            gui.fill({x, y, 70, 20}, set ? ui::Color{120, 96, 0, 210} : kBack);
            gui.text(x + 35, y + 6, side == 0 ? "< A  Left" : "Right  D >", set ? kGold : ui::kGrey,
                     ui::Align::Center);
        }
        if (m_game.sinceHit() < 1.4f)
            bigText(gui, cx, gui.height() / 2 - 66,
                    m_game.steps() == 1 ? "IT IS RIGHT BEHIND YOU!" : "WRONG WAY!", 2, kRed);
        else if (m_game.seconds() < 9.0f)
            hint(gui, "Choose left or right before each fork. Stay ahead of the dragon!", 24);
        return;
    }
    if (m_game.sinceOver() < 1.0f)
        return;
    if (result(gui, "CAUGHT!",
               {std::to_string(m_game.metres()) + " m, " + std::to_string(m_game.passed()) +
                    " forks, " + std::to_string(m_game.coins()) + " coins",
                (m_record ? "New best: " : "Score ") + std::to_string(m_game.score()) +
                    (m_record ? "" : "   Best " + std::to_string(m_best))}))
        begin();
}
