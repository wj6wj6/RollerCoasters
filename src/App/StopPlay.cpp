/************************************************************************
     File:        StopPlay.cpp

     Comment:     See StopPlay.h.

*************************************************************************/

#include "StopPlay.h"

#include <math.h>
#include <stdio.h>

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
} // namespace

void StopPlay::prepare()
{
    clearRails();
    m_tw.setCamera(CameraView::World);
}

void StopPlay::begin()
{
    m_game.start();
    m_record = false;
    m_tw.settings.run = true;
    hideTrain();
    show(0.0f);
}

void StopPlay::show(float seconds)
{
    // from inside the round, looking ahead of the engine as far as it goes
    // before it could stand
    const float wanted = 12.0f + 0.5f * m_game.speed();
    m_ahead += (wanted - m_ahead) * (seconds > 0.0f ? 1.0f - expf(-1.5f * seconds) : 1.0f);
    const RidePath &path = m_game.path();
    const GameProps::Frame at = GameProps::frameOf(path.place(m_game.distance() + m_ahead));
    const float in = at.side.x * at.at.x + at.side.z * at.at.z > 0.0f ? -1.0f : 1.0f;
    look(at.point(in * 44.0f, 25.0f, -6.0f), at.point(0.0f, 2.0f, 0.0f));
    TrainModel::setProps(m_game.boxes());
}

void StopPlay::advance(float seconds)
{
    const bool before = m_game.over();
    m_game.advance(seconds);
    if (!before && m_game.over() && m_game.loaded() > m_best)
    {
        m_best = m_game.loaded();
        m_record = true;
    }
    show(seconds);
}

void StopPlay::brake()
{
    if (m_tw.settings.run)
        m_game.brake();
}

bool StopPlay::key(const InputEvent &e)
{
    if (m_game.over())
    {
        if (m_game.sinceOver() < 1.0f || !againKey(e))
            return false;
        begin();
        return true;
    }
    if (e.key != ' ' && e.key != Key::Enter)
        return false;
    if (e.type == InputType::KeyDown && !m_held)
        brake();
    m_held = e.type == InputType::KeyDown;
    return true;
}

bool StopPlay::mouse(const InputEvent &e)
{
    if (m_game.over() || e.type != InputType::Push || e.button != Mouse::Left)
        return false;
    brake();
    return true;
}

void StopPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        if (m_game.pilot())
            m_game.brake();
        advance(kPiece);
    }
}

void StopPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const float left = m_game.left();
    gui.fill({cx - 92, 4, 184, 36}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.loaded()), 2, ui::kWhite);
    gui.text(cx, 27, "crates", ui::kGrey, ui::Align::Center);
    gui.text(cx - 86, 12, "Time");
    gui.text(cx - 86, 24, std::to_string(static_cast<int>(ceilf(left))),
             left < 10.0f ? kRed : kGold);
    gui.text(cx + 86, 12, "Wagons", ui::kWhite, ui::Align::Right);
    gui.text(cx + 86, 24, std::to_string(m_game.wagons()), kGreen, ui::Align::Right);
    if (m_game.over())
    {
        if (m_game.sinceOver() < 1.0f)
        {
            bigText(gui, cx, gui.height() / 2 - 50, "TIME!", 5, kGold);
            return;
        }
        if (result(gui, "THE LAST STOP",
                   {std::to_string(m_game.loaded()) + " crates with " +
                        std::to_string(m_game.wagons()) + " wagons",
                    std::to_string(m_game.perfects()) + " perfect stops at " +
                        std::to_string(m_game.stations()) + " stations",
                    m_record ? "A new best!" : "Best " + std::to_string(m_best) + " crates"}))
            begin();
        return;
    }
    if (m_game.sinceLast() < 1.5f && m_game.last() != StopGame::Mark::None)
    {
        static const char *const words[] = {"", "MISSED IT", "OK", "GOOD!", "PERFECT!"};
        const StopGame::Mark last = m_game.last();
        const ui::Color colour = last == StopGame::Mark::Missed    ? kRed
                                 : last == StopGame::Mark::Perfect ? kGreen
                                                                   : kGold;
        bigText(gui, cx, 50, words[static_cast<int>(last)], 3, colour);
        std::string note;
        if (last == StopGame::Mark::Perfect)
            note = m_game.wagons() < StopGame::kMostWagons ? "One more wagon   +3 s" : "+3 s";
        else if (last != StopGame::Mark::Missed)
            note = m_game.off() < 0.0f ? "A little too short" : "A little too far";
        if (!note.empty())
        {
            gui.fill({cx - 70, 77, 140, 13}, kBack);
            gui.text(cx, 80, note, ui::kWhite, ui::Align::Center);
        }
    }
    else if (m_game.state() == StopGame::State::Waiting)
        bigText(gui, cx, 54, m_game.toMark() > 0.0f ? "TOO SHORT" : "TOO FAR", 2, kGold);
    if (m_game.stations() < 2)
        hint(gui, "Space or click: brake when the white line is on the green mark", 24);
}
