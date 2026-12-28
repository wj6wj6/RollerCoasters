/************************************************************************
     File:        DispatchPlay.cpp

     Comment:     See DispatchPlay.h.

*************************************************************************/

#include "DispatchPlay.h"

#include <algorithm>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kGold = {255, 214, 80, 255}, kGreen = {120, 235, 120, 255};
constexpr ui::Color kRed = {255, 96, 80, 255};
constexpr float kResultAfter = 1.4f;
} // namespace

void DispatchPlay::prepare()
{
    clearRails();
    m_tw.setCamera(CameraView::World);
    m_tw.settings.timeOfDay = 14.0f;
}

void DispatchPlay::begin()
{
    m_game.start(m_seed++);
    m_record = false;
    m_over = -1;
    m_tw.settings.run = true;
    hideTrain();
    show();
}

void DispatchPlay::show()
{
    look(Pnt3f(-4.0f, 112.0f, 74.0f), Pnt3f(-4.0f, 0.0f, 6.0f));
    TrainModel::setProps(m_game.boxes(m_over));
}

void DispatchPlay::advance(float seconds)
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

bool DispatchPlay::key(const InputEvent &e)
{
    if (m_game.over())
    {
        if (m_game.sinceOver() < kResultAfter || !againKey(e))
            return false;
        begin();
        return true;
    }
    if (e.key < '1' || e.key >= '1' + DispatchGame::kSwitches)
        return false;
    // (a held key repeats: only the first press counts)
    if (e.type == InputType::KeyDown && m_tw.settings.run && !m_down[e.key - '1'])
        m_game.flip(e.key - '1');
    m_down[e.key - '1'] = e.type == InputType::KeyDown;
    return true;
}

void DispatchPlay::letGo()
{
    std::fill(m_down, m_down + DispatchGame::kSwitches, false);
}

bool DispatchPlay::mouse(const InputEvent &e)
{
    if (e.type != InputType::Move && e.type != InputType::Drag && e.type != InputType::Push)
        return e.type == InputType::Wheel;
    Pnt3f at;
    m_over = ground(e.x, e.y, at) ? m_game.switchAt(at) : -1;
    if (e.type == InputType::Push && m_tw.settings.run)
        m_game.flip(m_over);
    return e.type != InputType::Move;
}

void DispatchPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        m_game.pilot();
        advance(kPiece);
    }
}

void DispatchPlay::layOutComing(ui::Gui &gui) const
{
    // the next trains, the first at the right
    const int count = static_cast<int>(m_game.coming().size());
    gui.fill({4, 42, 78, 28}, kBack); // (below the list of keys)
    gui.text(8, 45, "Next trains");
    for (int i = 0; i < count; ++i)
    {
        const GameProps::Colour c = DispatchGame::colour(m_game.coming()[static_cast<size_t>(i)]);
        gui.fill({8 + 17 * (count - 1 - i), 57, 14, 8}, {c.r, c.g, c.b, 255});
    }
}

void DispatchPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    if (m_game.over())
    {
        if (m_game.sinceOver() < kResultAfter)
            bigText(gui, cx, gui.height() / 2 - 50, "WRONG STATION!", 3, kRed);
        else if (result(gui, "SHIFT OVER",
                        {std::to_string(m_game.score()) + " points",
                         std::to_string(m_game.delivered()) + " trains brought home",
                         m_record ? "A new best!" : "Best " + std::to_string(m_best) + " points"}))
            begin();
        return;
    }
    gui.fill({cx - 92, 4, 184, 26}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.score()), 2, ui::kWhite);
    for (int i = 0; i < DispatchGame::kHearts; ++i)
        gui.fill({cx - 86 + 11 * i, 12, 8, 8},
                 i < m_game.hearts() ? ui::Color{226, 54, 54, 255} : ui::Color{70, 40, 44, 255});
    gui.text(cx + 86, 13, std::to_string(m_game.streak()) + " in a row",
             m_game.streak() >= 5 ? kGold : ui::kGrey, ui::Align::Right);
    layOutComing(gui);
    // the number of each switch, beside it
    for (int i = 0; i < DispatchGame::kSwitches; ++i)
    {
        int x = 0, y = 0;
        const Pnt3f &at = m_game.placeOf(i);
        if (!m_game.open(i) || !onScreen(gui, Pnt3f(at.x + 5.0f, 5.0f, at.z + 11.0f), x, y))
            continue;
        gui.fill({x - 6, y - 3, 13, 13}, i == m_over ? ui::Color{150, 120, 20, 255} : kBack);
        gui.text(x + 1, y, std::to_string(i + 1), kGold, ui::Align::Center);
    }
    if (m_game.sinceArrival() < 0.9f && !m_game.lastWasRight())
        bigText(gui, cx, 40, "WRONG STATION", 2, kRed);
    else if (m_game.sinceOpened() < 2.5f)
        bigText(gui, cx, 40, "A NEW STATION!", 2, kGreen);
    if (m_game.seconds() < 14.0f)
        hint(gui, "Click a switch, or press its number: each train to its colour", 24);
}
