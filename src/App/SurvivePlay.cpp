/************************************************************************
     File:        SurvivePlay.cpp

     Comment:     See SurvivePlay.h.

*************************************************************************/

#include "SurvivePlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kGold = {255, 214, 80, 255}, kGreen = {120, 235, 120, 255};
constexpr ui::Color kRed = {255, 96, 80, 255}, kBlue = {110, 190, 255, 255};
constexpr float kCardsWait = 0.35f; // a key still down from before picks nothing

std::string clock(float seconds)
{
    const int whole = static_cast<int>(ceilf((std::max)(0.0f, seconds)));
    char text[16];
    snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
    return text;
}
} // namespace

void SurvivePlay::prepare()
{
    clearRails();
    m_tw.setCamera(CameraView::World);
}

void SurvivePlay::begin()
{
    m_game.start(m_seed++);
    m_record = false;
    m_chosen = 0.0f;
    m_tw.settings.run = true;
    hideTrain();
    show();
}

void SurvivePlay::show()
{
    // the night goes by, and the sun comes up at the end of it
    const float part = (std::min)(1.0f, m_game.seconds() / SurviveGame::kDawn);
    const float hour = m_game.state() == SurviveGame::State::Won
                           ? 6.0f + (std::min)(2.5f, m_game.sinceEnd())
                           : 19.0f + 11.0f * part;
    m_tw.settings.timeOfDay = hour >= 24.0f ? hour - 24.0f : hour;
    // a bite shakes it a little
    const float hit = (std::max)(0.0f, 1.0f - m_game.sinceBite() / 0.25f);
    const float shake = 0.5f * hit * sinf(60.0f * m_game.seconds());
    look(Pnt3f(shake, 76.0f, 66.0f), Pnt3f(shake, 0.0f, 6.0f));
    TrainModel::setProps(m_game.boxes());
}

void SurvivePlay::advance(float seconds)
{
    const auto playing = [this] {
        return m_game.state() == SurviveGame::State::Playing ||
               m_game.state() == SurviveGame::State::Choosing;
    };
    const bool before = playing();
    m_game.advance(seconds);
    m_chosen = m_game.state() == SurviveGame::State::Choosing ? m_chosen + seconds : 0.0f;
    if (before && !playing() && m_game.seconds() > m_best)
    {
        m_best = m_game.seconds();
        m_record = true;
    }
    show();
}

bool SurvivePlay::key(const InputEvent &e)
{
    const bool down = e.type == InputType::KeyDown;
    switch (m_game.state())
    {
    case SurviveGame::State::Won:
    case SurviveGame::State::Lost:
        if (m_game.sinceEnd() < 1.5f || !againKey(e))
            return false;
        begin();
        m_held = true;
        return true;
    case SurviveGame::State::Choosing:
        if (e.key < '1' || e.key >= '1' + static_cast<int>(m_game.cards().size()))
            break;
        if (down && m_chosen > kCardsWait)
            m_game.choose(e.key - '1');
        return true;
    case SurviveGame::State::Playing:
        break;
    }
    if (e.key != ' ')
        return false;
    if (down && !m_held && m_tw.settings.run)
        m_game.whistle();
    m_held = down;
    return true;
}

bool SurvivePlay::mouse(const InputEvent &e)
{
    // (the camera stays where it is)
    return e.type == InputType::Push || e.type == InputType::Drag || e.type == InputType::Wheel;
}

void SurvivePlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        if (m_game.state() == SurviveGame::State::Choosing && m_chosen > 1.6f)
            m_game.choose(m_game.trainLevel() % static_cast<int>(m_game.cards().size()));
        if (m_game.whistleReady() >= 1.0f && m_game.health() < 0.8f)
            m_game.whistle();
        advance(kPiece);
    }
}

void SurvivePlay::layOutCards(ui::Gui &gui)
{
    const int cx = gui.width() / 2, count = static_cast<int>(m_game.cards().size());
    constexpr int kWide = 104, kTall = 84;
    const int left = cx - (count * (kWide + 6) - 6) / 2, top = gui.height() / 2 - 40;
    gui.fill({0, 0, gui.width(), gui.height()}, {0, 0, 0, 90});
    bigText(gui, cx, top - 26, "PICK ONE", 2, kGold);
    for (int i = 0; i < count; ++i)
    {
        const SurviveGame::Gift gift = m_game.cards()[static_cast<size_t>(i)];
        const ui::Rect r = {left + i * (kWide + 6), top, kWide, kTall};
        const bool over = gui.isHovered(r);
        gui.fill({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, over ? kGold : ui::kGrey);
        gui.fill(r, over ? ui::Color{58, 62, 84, 255} : ui::Color{36, 38, 52, 255});
        const int middle = r.x + r.w / 2;
        gui.text(middle, r.y + 7, SurviveGame::name(gift), kGold, ui::Align::Center);
        // what it does, broken where the card ends
        std::string line, rest = SurviveGame::about(gift);
        int y = r.y + 23;
        while (!rest.empty())
        {
            const size_t space = rest.find(' ');
            const std::string word = rest.substr(0, space);
            rest = space == std::string::npos ? "" : rest.substr(space + 1);
            const std::string longer = line.empty() ? word : line + " " + word;
            if (ui::PixelFont::textWidth(longer) > r.w - 8)
            {
                gui.text(middle, y, line, ui::kWhite, ui::Align::Center);
                y += 10;
                line = word;
            }
            else
                line = longer;
        }
        gui.text(middle, y, line, ui::kWhite, ui::Align::Center);
        const int level = m_game.level(gift);
        for (int k = 0; k < SurviveGame::kMost; ++k)
            gui.fill({middle - 24 + 10 * k, r.y + r.h - 24, 8, 4},
                     k < level    ? kGreen
                     : k == level ? kGold
                                  : ui::Color{80, 82, 96, 255});
        gui.text(middle, r.y + r.h - 13, std::to_string(i + 1), ui::kGrey, ui::Align::Center);
        if (gui.area(r) && m_chosen > kCardsWait)
        {
            m_game.choose(i);
            return;
        }
    }
}

void SurvivePlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const SurviveGame::State state = m_game.state();
    if (state == SurviveGame::State::Won || state == SurviveGame::State::Lost)
    {
        const bool won = state == SurviveGame::State::Won;
        if (m_game.sinceEnd() < 1.5f)
            bigText(gui, cx, gui.height() / 2 - 50, won ? "DAWN!" : "THE TRAIN IS DOWN", 3,
                    won ? kGold : kRed);
        else if (result(
                     gui, won ? "YOU LIVED TILL DAWN" : "NOT THIS NIGHT",
                     {(won ? "All of it: " : "You held out for ") + clock(m_game.seconds() - 0.99f),
                      std::to_string(m_game.kills()) + " monsters, train level " +
                          std::to_string(m_game.trainLevel()),
                      m_record ? "A new best!" : "Best " + clock(m_best - 0.99f)}))
            begin();
        return;
    }
    // the way to the next upgrade along the top edge, then the clock
    gui.fill({0, 0, gui.width(), 5}, kBack);
    gui.fill({0, 0, static_cast<int>(static_cast<float>(gui.width()) * m_game.toNextLevel()), 4},
             kBlue);
    gui.fill({cx - 60, 8, 120, 30}, kBack);
    bigText(gui, cx, 11, clock(SurviveGame::kDawn - m_game.seconds()), 2, ui::kWhite);
    gui.text(cx, 29, "until dawn", ui::kGrey, ui::Align::Center);
    // (below the list of keys)
    gui.fill({4, 42, 106, 28}, kBack);
    gui.text(8, 45, "Train");
    const float health = m_game.health();
    gui.fill({8, 57, 98, 8}, {70, 24, 24, 255});
    gui.fill({8, 57, static_cast<int>(98.0f * health), 8}, health < 0.35f ? kRed : kGreen);
    gui.text(gui.width() - 6, 12, std::to_string(m_game.kills()) + " monsters", ui::kWhite,
             ui::Align::Right);
    gui.text(gui.width() - 6, 24, "Level " + std::to_string(m_game.trainLevel()), kBlue,
             ui::Align::Right);
    // what the train has
    int y = 76;
    for (int i = 0; i < SurviveGame::kGifts; ++i)
    {
        const auto gift = static_cast<SurviveGame::Gift>(i);
        const int level = m_game.level(gift);
        if (level == 0)
            continue;
        gui.text(8, y, SurviveGame::name(gift));
        for (int k = 0; k < level; ++k)
            gui.fill({78 + 6 * k, y + 1, 4, 5}, kGold);
        y += 11;
    }
    if (state == SurviveGame::State::Choosing)
    {
        layOutCards(gui);
        return;
    }
    const float ready = m_game.whistleReady();
    const int bottom = gui.height() - 22;
    gui.fill({cx - 88, bottom, 176, 16}, kBack);
    gui.fill({cx - 88, bottom + 14, static_cast<int>(176.0f * ready), 2}, kGold);
    gui.text(cx, bottom + 3, ready >= 1.0f ? "Space: whistle, throws them back" : "Whistle",
             ready >= 1.0f ? kGold : ui::kGrey, ui::Align::Center);
    if (m_game.seconds() < 7.0f)
        hint(gui, "The train shoots by itself. Beaten monsters bring upgrades", 44);
}
