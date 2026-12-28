/************************************************************************
     File:        GuardPlay.cpp

     Comment:     See GuardPlay.h.

*************************************************************************/

#include "GuardPlay.h"

#include <math.h>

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
constexpr float kDay = 15.0f, kNight = 21.0f; // o'clock
} // namespace

void GuardPlay::prepare()
{
    clearRails();
    const float target[3] = {-15.0f, 0.0f, 10.0f};
    m_tw.trainView->cameras.arcball.lookFrom(target, 0.0f, 1.0f, 57.0f, 114.0f);
    m_tw.setCamera(CameraView::World);
}

void GuardPlay::begin()
{
    m_game.start();
    m_tool = GuardGame::Tool::Tower;
    m_poor = 0.0f;
    m_tw.settings.run = true;
    hideTrain();
    show();
}

void GuardPlay::show()
{
    m_tw.settings.timeOfDay = kDay + (kNight - kDay) * m_game.darkness();
    const GuardGame::Aim aim = m_game.aim(m_tool, m_mouse);
    TrainModel::setProps(m_game.boxes(m_pointing ? &aim : nullptr));
}

void GuardPlay::advance(float seconds)
{
    m_game.advance(seconds);
    m_poor -= seconds;
    if (m_game.state() == GuardGame::State::Won)
        m_best = GuardGame::kNights;
    else
        m_best = (std::max)(m_best, m_game.night() - 1);
    show();
}

void GuardPlay::point(int x, int y)
{
    m_pointing = ground(x, y, m_mouse);
}

bool GuardPlay::key(const InputEvent &e)
{
    const bool down = e.type == InputType::KeyDown;
    if (m_game.state() == GuardGame::State::Won || m_game.state() == GuardGame::State::Lost)
    {
        if (m_game.sinceState() < 1.5f || !againKey(e))
            return false;
        begin();
        m_held = true;
        return true;
    }
    if (e.key >= '1' && e.key < '1' + GuardGame::kTools)
    {
        if (down)
            m_tool = static_cast<GuardGame::Tool>(e.key - '1');
        return true;
    }
    if (e.key != ' ' && e.key != Key::Enter && e.key != Key::KeypadEnter)
        return false;
    if (down && !m_held && m_tw.settings.run)
    {
        if (e.key == ' ')
            m_game.sendTrain();
        else
            m_game.begin();
    }
    m_held = down;
    return true;
}

bool GuardPlay::mouse(const InputEvent &e)
{
    if (e.type == InputType::Move || e.type == InputType::Drag)
    {
        point(e.x, e.y);
        return false;
    }
    if (e.type != InputType::Push || e.button != Mouse::Left)
        return false;
    point(e.x, e.y);
    if (m_pointing && m_tw.settings.run)
    {
        const GuardGame::Aim aim = m_game.aim(m_tool, m_mouse);
        if (aim.what != GuardGame::Aim::What::Nothing && !aim.can)
            m_poor = 1.5f;
        m_game.build(aim);
    }
    return true;
}

void GuardPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    m_pointing = false;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        if (m_game.state() == GuardGame::State::Night || m_game.sinceState() > 1.0f)
            m_game.pilot();
        if (m_game.state() == GuardGame::State::Day && m_game.sinceState() > 2.5f)
            m_game.begin();
        advance(kPiece);
    }
}

void GuardPlay::layOutTools(ui::Gui &gui)
{
    static const char *const notes[] = {"beside the rails", "on the rails: blows up",
                                        "on the rails: a stop"};
    const int y = gui.height() - 46;
    int x = gui.width() / 2 - 177;
    for (int i = 0; i < GuardGame::kTools; ++i, x += 119)
    {
        const auto tool = static_cast<GuardGame::Tool>(i);
        const ui::Rect r = {x, y, 116, 40};
        const bool chosen = tool == m_tool, over = gui.isHovered(r);
        gui.fill({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, chosen ? kGold
                                                       : over ? ui::kWhite
                                                              : ui::Color{90, 92, 104, 255});
        gui.fill(r, {34, 36, 48, 255});
        gui.text(r.x + 5, r.y + 5, std::to_string(i + 1) + "  " + GuardGame::name(tool),
                 chosen ? kGold : ui::kWhite);
        gui.text(r.x + 5, r.y + 16, std::to_string(GuardGame::price(tool)) + " coins",
                 m_game.coins() >= GuardGame::price(tool) ? kGreen : kRed);
        gui.text(r.x + 5, r.y + 27, notes[i], ui::kGrey);
        if (gui.area(r))
            m_tool = tool;
    }
}

void GuardPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const GuardGame::State state = m_game.state();
    if (state == GuardGame::State::Won || state == GuardGame::State::Lost)
    {
        const bool won = state == GuardGame::State::Won;
        if (m_game.sinceState() < 1.5f)
            bigText(gui, cx, gui.height() / 2 - 50, won ? "THE STATION STANDS!" : "STATION LOST", 3,
                    won ? kGold : kRed);
        else if (result(gui, won ? "SIX NIGHTS HELD" : "THE STATION FELL",
                        {won ? std::to_string(m_game.hearts()) + " hearts left"
                             : "In night " + std::to_string(m_game.night()) + " of " +
                                   std::to_string(GuardGame::kNights),
                         std::to_string(m_game.kills()) + " monsters beaten",
                         "Most nights held: " + std::to_string(m_best)}))
            begin();
        return;
    }
    const bool night = state == GuardGame::State::Night;
    gui.fill({4, 42, 110, 40}, kBack); // (below the list of keys)
    gui.text(8, 46, "Station");
    for (int i = 0; i < GuardGame::kHearts; ++i)
        gui.fill({8 + 8 * i, 57, 6, 6},
                 i < m_game.hearts() ? ui::Color{226, 54, 54, 255} : ui::Color{70, 40, 44, 255});
    gui.text(8, 69, std::to_string(m_game.coins()) + " coins", kGold);
    gui.fill({cx - 70, 4, 140, 30}, kBack);
    bigText(gui, cx, 7, (night ? "Night " : "Before night ") + std::to_string(m_game.night()),
            night ? 2 : 1, ui::kWhite);
    gui.text(cx, 24,
             night ? std::to_string(m_game.coming()) + " still to beat"
                   : "of " + std::to_string(GuardGame::kNights) + ": build, then start",
             ui::kGrey, ui::Align::Center);
    layOutTools(gui);
    const ui::Rect go = {gui.width() - 124, 4, 120, 20};
    if (!night)
    {
        if (gui.button(go, "Start Night (Enter)"))
            m_game.begin();
    }
    else
    {
        const float ready = m_game.trainReady();
        if (gui.button(go, "Send Train (Space)", ready >= 1.0f))
            m_game.sendTrain();
        gui.fill({go.x, go.y + 22, static_cast<int>(120.0f * ready), 3}, kGold);
    }
    if (m_game.sinceHurt() < 0.3f && night)
        gui.fill({0, 0, gui.width(), gui.height()}, {200, 30, 30, 60});
    // what a click would do
    const GuardGame::Aim aim = m_game.aim(m_tool, m_mouse);
    if (m_poor > 0.0f)
        hint(gui, "Not enough coins: every monster beaten brings some", 66);
    else if (m_pointing && aim.what == GuardGame::Aim::What::Upgrade)
        hint(gui, "Click: a better tower for " + std::to_string(aim.price) + " coins", 66);
    else if (!night && m_game.night() == 1)
        hint(gui, "Click a green place beside the rails. Monsters come from the left", 66);
}
