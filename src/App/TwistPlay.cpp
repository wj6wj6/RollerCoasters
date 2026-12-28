/************************************************************************
     File:        TwistPlay.cpp

     Comment:     See TwistPlay.h.

*************************************************************************/

#include "TwistPlay.h"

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
constexpr float kResultAfter = 1.4f;
} // namespace

void TwistPlay::prepare()
{
    clearRails();
    m_tw.setCamera(CameraView::World);
    m_tw.settings.timeOfDay = 14.0f;
}

void TwistPlay::begin()
{
    m_game.start(m_seed++);
    m_overX = m_overZ = -1;
    m_tw.settings.run = true;
    hideTrain();
    show();
}

void TwistPlay::show()
{
    look(Pnt3f(0.0f, 90.0f, 46.0f), Pnt3f(0.0f, 0.0f, 2.0f));
    TrainModel::setProps(m_game.boxes(m_overX, m_overZ));
}

void TwistPlay::advance(float seconds)
{
    m_game.advance(seconds);
    const bool arrived = m_game.state() == TwistGame::State::Arrived;
    m_best = (std::max)(m_best, m_game.board() - (arrived ? 0 : 1));
    show();
}

bool TwistPlay::key(const InputEvent &e)
{
    if (m_game.state() != TwistGame::State::Over || m_game.sinceState() < kResultAfter ||
        !againKey(e))
        return false;
    begin();
    return true;
}

bool TwistPlay::mouse(const InputEvent &e)
{
    if (e.type != InputType::Move && e.type != InputType::Drag && e.type != InputType::Push)
        return e.type == InputType::Wheel;
    Pnt3f at;
    if (!ground(e.x, e.y, at) || !TwistGame::pieceAt(at, m_overX, m_overZ))
        m_overX = m_overZ = -1;
    if (e.type == InputType::Push && m_tw.settings.run)
        m_game.twist(m_overX, m_overZ, e.button == Mouse::Right ? -1 : 1);
    return e.type != InputType::Move;
}

void TwistPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    float due = 1.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        due -= kPiece;
        if (due < 0.0f || seconds <= kPiece) // (filmed a piece at a time)
        {
            if (due < 0.0f || fmodf(m_game.seconds(), 0.6f) < kPiece)
                m_game.pilot();
            due = 0.6f;
        }
        advance(kPiece);
    }
}

void TwistPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const TwistGame::State state = m_game.state();
    if (state == TwistGame::State::Over && m_game.sinceState() > kResultAfter)
    {
        const int done = m_game.board() - 1;
        if (result(gui, "END OF THE LINE",
                   {std::to_string(done) + (done == 1 ? " board" : " boards") + " joined up",
                    "Best " + std::to_string(m_best)}))
            begin();
        return;
    }
    gui.fill({cx - 92, 4, 184, 30}, kBack);
    bigText(gui, cx, 7, "Board " + std::to_string(m_game.board()), 2, ui::kWhite);
    for (int i = 0; i < TwistGame::kHearts; ++i)
        gui.fill({cx - 86 + 11 * i, 11, 8, 8},
                 i < m_game.hearts() ? ui::Color{226, 54, 54, 255} : ui::Color{70, 40, 44, 255});
    const int left = static_cast<int>(ceilf((std::max)(0.0f, m_game.left())));
    if (state == TwistGame::State::Rolling && !m_game.joined())
        gui.text(cx + 86, 12, std::to_string(left) + " s", left < 4 ? kRed : kGold,
                 ui::Align::Right);
    gui.text(cx, 24, m_game.joined() ? "Joined up!" : "Time until the train meets a gap",
             m_game.joined() ? kGreen : ui::kGrey, ui::Align::Center);
    if (state == TwistGame::State::Arrived)
        bigText(gui, cx, 50, "ALL ABOARD!", 3, kGreen);
    else if (state != TwistGame::State::Rolling)
        bigText(gui, cx, 50, state == TwistGame::State::Over ? "NO MORE TRAINS" : "A GAP!", 3,
                kRed);
    else if (m_game.board() == 1)
        hint(gui, "Click a piece to turn it. Lead the train to the red station", 24);
}
