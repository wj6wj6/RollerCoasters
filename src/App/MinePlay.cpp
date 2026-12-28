/************************************************************************
     File:        MinePlay.cpp

     Comment:     See MinePlay.h.

*************************************************************************/

#include "MinePlay.h"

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
constexpr ui::Color kRed = {255, 96, 80, 255}, kBlue = {110, 190, 255, 255};
constexpr float kResultAfter = 2.2f;

std::string clock(float seconds)
{
    char text[16];
    const int whole = static_cast<int>(seconds);
    snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
    return text;
}
} // namespace

void MinePlay::prepare()
{
    clearRails();
    m_tw.setCamera(CameraView::World);
    m_tw.settings.timeOfDay = 14.0f;
}

void MinePlay::begin()
{
    m_game.start(m_seed++);
    m_record = false;
    letGo();
    m_tw.settings.run = true;
    hideTrain();
    m_eye = m_game.at();
    show();
}

void MinePlay::show()
{
    // straight on, a little from above; it follows the train up and down
    look(Pnt3f(m_eye.x, m_eye.y + 7.0f, m_eye.z + 50.0f), Pnt3f(m_eye.x, m_eye.y - 1.0f, m_eye.z));
    TrainModel::setProps(m_game.boxes());
}

void MinePlay::advance(float seconds)
{
    const bool before = m_game.won();
    m_game.advance(seconds);
    if (!before && m_game.won())
    {
        m_record = m_best <= 0.0f || m_game.seconds() < m_best;
        m_best = m_record ? m_game.seconds() : m_best;
    }
    const Pnt3f at = m_game.at();
    const float part = 1.0f - expf(-6.0f * seconds);
    m_eye.x += (GameProps::kRingX + 0.35f * (at.x - GameProps::kRingX) - m_eye.x) * part;
    m_eye.y += (at.y - m_eye.y) * part;
    show();
}

void MinePlay::steer()
{
    // the newest key that is still down
    if (m_last < 0 || !m_down[m_last])
    {
        m_last = -1;
        for (int i = 0; i < 4; ++i)
            if (m_down[i])
                m_last = i;
    }
    m_game.go(static_cast<MineGame::Way>(m_last + 1));
}

void MinePlay::letGo()
{
    std::fill(m_down, m_down + 4, false);
    m_last = -1;
    m_held = false;
    m_game.go(MineGame::Way::None);
}

bool MinePlay::key(const InputEvent &e)
{
    const bool down = e.type == InputType::KeyDown;
    if (m_game.won())
    {
        if (m_game.sinceWon() < kResultAfter || !againKey(e))
            return false;
        begin();
        m_held = true;
        return true;
    }
    const int way = wayOf(e);
    if (way >= 0)
    {
        if (down && !m_down[way])
            m_last = way;
        m_down[way] = down;
        steer();
        return true;
    }
    if (e.key >= '1' && e.key < '1' + MineGame::kParts)
    {
        if (down && m_tw.settings.run)
            m_game.buy(static_cast<MineGame::Part>(e.key - '1'));
        return true;
    }
    if (e.key != ' ')
        return false;
    if (down && !m_held && m_tw.settings.run)
        m_game.goHome();
    m_held = down;
    return true;
}

bool MinePlay::mouse(const InputEvent &e)
{
    // (the camera stays with the train)
    return e.type == InputType::Push || e.type == InputType::Drag || e.type == InputType::Wheel;
}

void MinePlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        m_game.pilot();
        advance(kPiece);
    }
}

void MinePlay::layOutShop(ui::Gui &gui)
{
    static const char *const notes[] = {"digs faster", "stays down longer", "carries more"};
    const int y = gui.height() - 48;
    int x = gui.width() / 2 - 159;
    for (int i = 0; i < MineGame::kParts; ++i, x += 107)
    {
        const auto part = static_cast<MineGame::Part>(i);
        const int price = m_game.price(part);
        const bool can = price > 0 && m_game.coins() >= price;
        const ui::Rect r = {x, y, 104, 42};
        const bool over = gui.isHovered(r);
        gui.fill({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, can    ? kGold
                                                       : over ? ui::kWhite
                                                              : ui::Color{90, 92, 104, 255});
        gui.fill(r, over && can ? ui::Color{58, 62, 84, 255} : ui::Color{34, 36, 48, 255});
        gui.text(r.x + 5, r.y + 5, std::to_string(i + 1) + "  " + MineGame::name(part),
                 can ? kGold : ui::kWhite);
        gui.text(r.x + 5, r.y + 16, notes[i], ui::kGrey);
        gui.text(r.x + 5, r.y + 29, price == 0 ? "The best" : std::to_string(price) + " coins",
                 can || price == 0 ? kGreen : kRed);
        for (int k = 0; k < MineGame::kMost; ++k)
            gui.fill({r.x + r.w - 36 + 7 * k, r.y + 31, 5, 5},
                     k < m_game.level(part) ? kGreen : ui::Color{80, 82, 96, 255});
        if (gui.area(r))
            m_game.buy(part);
    }
}

void MinePlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    if (m_game.won())
    {
        if (m_game.sinceWon() < kResultAfter)
            bigText(gui, cx, gui.height() / 2 - 60, "THE GREAT CRYSTAL!", 3, kBlue);
        else if (result(gui, "YOU REACHED THE BOTTOM",
                        {"In " + clock(m_game.seconds()),
                         m_record ? "A new best!" : "Best " + clock(m_best)}))
            begin();
        return;
    }
    gui.fill({cx - 92, 4, 184, 26}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.coins()), 2, kGold);
    gui.text(cx - 86, 13,
             std::to_string(m_game.depth()) + " of " + std::to_string(MineGame::kDeep) + " deep");
    gui.text(cx + 86, 13, clock(m_game.seconds()), ui::kGrey, ui::Align::Right);
    // fuel and load, below the list of keys
    const float fuel = m_game.fuel();
    gui.fill({4, 42, 106, 46}, kBack);
    gui.text(8, 45, "Fuel", fuel < 0.3f ? kRed : ui::kWhite);
    gui.fill({8, 56, 98, 7}, {70, 24, 24, 255});
    gui.fill({8, 56, static_cast<int>(98.0f * (std::max)(0.0f, fuel)), 7},
             fuel < 0.3f ? kRed : kGreen);
    gui.text(8, 67,
             "Load " + std::to_string(m_game.load()) + " of " + std::to_string(m_game.room()));
    gui.text(8, 77, "worth " + std::to_string(m_game.worth()), kGold);
    std::string news;
    ui::Color colour = kGold;
    switch (m_game.news())
    {
    case MineGame::News::Found:
        news = "+" + std::to_string(m_game.newsAmount());
        break;
    case MineGame::News::Sold:
        news = "Sold for " + std::to_string(m_game.newsAmount());
        break;
    case MineGame::News::Bought:
        news = "Better!";
        colour = kGreen;
        break;
    case MineGame::News::Full:
        news = "The hold is full";
        colour = kRed;
        break;
    case MineGame::News::Towed:
        news = "Out of fuel: towed home, " + std::to_string(m_game.newsAmount()) + " coins kept";
        colour = kRed;
        break;
    case MineGame::News::Lava:
        news = "Lava! That cost fuel";
        colour = kRed;
        break;
    case MineGame::News::None:
        break;
    }
    const float stays = m_game.news() == MineGame::News::Towed ? 3.0f : 1.2f;
    if (!news.empty() && m_game.sinceNews() < stays)
        bigText(gui, cx, 38, news, m_game.news() == MineGame::News::Towed ? 1 : 2, colour);
    if (m_game.atTop())
    {
        layOutShop(gui);
        if (m_game.seconds() < 8.0f)
            hint(gui, "Arrows or WASD, held: drive and dig. Dig down!", 66);
    }
    else if (m_game.goingHome())
        hint(gui, "Going home", 24);
    else if (fuel < 0.3f)
        hint(gui, "Fuel is low! Space: go home", 24);
    else if (m_game.load() >= m_game.room() || m_game.seconds() < 40.0f)
        hint(gui, "Space: go home, sell and fill up", 24);
}
