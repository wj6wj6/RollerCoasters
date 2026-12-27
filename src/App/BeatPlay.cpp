/************************************************************************
     File:        BeatPlay.cpp

     Comment:     See BeatPlay.h.

*************************************************************************/

#include "BeatPlay.h"

#include <math.h>

#include <algorithm>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kLeft = {255, 110, 160, 255}, kRight = {110, 210, 255, 255};
constexpr ui::Color kGold = {255, 214, 80, 255};
} // namespace

void BeatPlay::prepare()
{
    clearRails();
    m_tw.settings.timeOfDay = 21.5f;
    m_tw.setCamera(CameraView::World);
}

void BeatPlay::begin()
{
    m_game.start();
    m_record = false;
    m_tw.settings.run = true;
    hideTrain();
    show();
}

void BeatPlay::playing(bool now)
{
    m_song.update(now && !over() ? static_cast<double>(m_game.seconds()) : -1.0);
}

void BeatPlay::show()
{
    // the eye is over the rails, where the train is, and looks where it goes
    const RidePath &path = m_game.path();
    const GameProps::Frame here = GameProps::frameOf(path.place(m_game.distance()));
    const GameProps::Frame there = GameProps::frameOf(path.place(m_game.distance() + 26.0f));
    look(here.point(0.0f, 6.0f, 0.0f), there.point(0.0f, 3.0f, 0.0f));
    TrainModel::setProps(m_game.boxes());
}

void BeatPlay::advance(float seconds)
{
    const bool before = over();
    m_game.advance(seconds);
    if (!before && over() && m_game.score() > m_best)
    {
        m_best = m_game.score();
        m_record = true;
    }
    show();
}

bool BeatPlay::key(const InputEvent &e)
{
    if (over())
    {
        if (!againKey(e))
            return false;
        begin();
        return true;
    }
    int key = -1;
    if (e.key == 'a' || e.key == 'A' || e.key == Key::Left)
        key = 0;
    else if (e.key == 'd' || e.key == 'D' || e.key == Key::Right)
        key = 1;
    if (key < 0)
        return false;
    if (e.type == InputType::KeyDown && !m_held[key] && m_tw.settings.run)
        m_game.press(key);
    m_held[key] = e.type == InputType::KeyDown;
    return true;
}

bool BeatPlay::mouse(const InputEvent &e)
{
    if (over() || e.type != InputType::Push || !m_tw.settings.run)
        return false;
    if (e.button != Mouse::Left && e.button != Mouse::Right)
        return false;
    m_game.press(e.button == Mouse::Left ? 0 : 1);
    return true;
}

void BeatPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        advance(kPiece);
        const int key = m_game.wanted();
        if (key >= 0)
            m_game.press(key);
    }
}

void BeatPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    gui.fill({cx - 92, 4, 184, 30}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.score()), 2, ui::kWhite);
    gui.text(cx - 86, 12, "Row " + std::to_string(m_game.row()));
    gui.text(cx + 86, 12, "x" + std::to_string(m_game.times()),
             m_game.times() > 1 ? kGold : ui::kGrey, ui::Align::Right);
    // how much of the song is over
    const float part = (std::min)(1.0f, m_game.seconds() / BeatSong::kLength);
    gui.fill({cx - 86, 27, 172, 3}, {255, 255, 255, 60});
    gui.fill({cx - 86, 27, static_cast<int>(172.0f * part), 3}, kRight);
    if (!over())
    {
        // the count, then how the last one was
        const float t = m_game.seconds();
        if (t < BeatSong::kBar)
        {
            bigText(gui, cx, gui.height() / 2 - 60,
                    std::to_string(4 - static_cast<int>(t / BeatSong::kBeat)), 6, kGold);
        }
        else if (m_game.sinceLast() < 0.45f)
        {
            const int y = gui.height() / 2 - 74 - static_cast<int>(18.0f * m_game.sinceLast());
            const BeatGame::Hit hit = m_game.last();
            if (hit == BeatGame::Hit::Perfect)
                bigText(gui, cx, y, "PERFECT", 2, kGold);
            else
                bigText(gui, cx, y, hit == BeatGame::Hit::Good ? "GOOD" : "MISS", 2,
                        hit == BeatGame::Hit::Good ? ui::Color{120, 235, 120, 255} : ui::kGrey);
        }
        if (t < 12.0f)
        {
            gui.fill({cx - 112, gui.height() - 58, 106, 24}, kBack);
            gui.fill({cx + 6, gui.height() - 58, 106, 24}, kBack);
            gui.text(cx - 59, gui.height() - 50, "A: left notes", kLeft, ui::Align::Center);
            gui.text(cx + 59, gui.height() - 50, "D: right notes", kRight, ui::Align::Center);
            hint(gui, "Press as a note fills its frame, on the beat", 24);
        }
        return;
    }
    const int stars = m_game.stars();
    static const char *const titles[] = {"The ride goes on", "Nice ride!", "Great ride!",
                                         "STAR OF THE NIGHT"};
    if (result(gui, titles[stars],
               {"Stars " + std::to_string(stars) + " of 3   Longest row " +
                    std::to_string(m_game.longestRow()),
                (m_record ? "New best: " : "Score ") + std::to_string(m_game.score()) +
                    (m_record ? "" : "   Best " + std::to_string(m_best)),
                std::to_string(m_game.count(BeatGame::Hit::Perfect)) + " perfect, " +
                    std::to_string(m_game.count(BeatGame::Hit::Good)) + " good, " +
                    std::to_string(m_game.missed()) + " missed"}))
        begin();
}
