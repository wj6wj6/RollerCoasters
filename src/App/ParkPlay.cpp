/************************************************************************
     File:        ParkPlay.cpp

     Comment:     See ParkPlay.h.

*************************************************************************/

#include "ParkPlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "TransformGizmo.h"
#include "TrialPlay.h"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kGood = {120, 235, 120, 255};

std::string number(float value, int decimals)
{
    char text[32];
    snprintf(text, sizeof(text), "%.*f", decimals, static_cast<double>(value));
    return text;
}
} // namespace

void ParkPlay::prepare()
{
    SceneSettings &s = m_tw.settings;
    s.world = WorldKind::Flat;
    s.spline = TRACK_SPLINE_BSPLINE;
    s.edit = true;
    if (!m_open)
    {
        m_track.points = ParkGame::firstTrack();
        m_track.trainU = 0.0f;
    }
    m_tw.m_Track = m_track;
    const float target[3] = {14.0f, 6.0f, 0.0f};
    m_tw.trainView->cameras.arcball.lookFrom(target, 0.25f, 0.97f, 34.0f, 150.0f);
    m_tw.setCamera(CameraView::World);
}

void ParkPlay::begin()
{
    if (!m_open)
        m_game.start(m_tw.m_Track);
    m_open = true;
    m_placing = -1;
    show();
}

void ParkPlay::stop()
{
    m_track = m_tw.m_Track;
    m_placing = -1;
}

void ParkPlay::show()
{
    m_tw.m_Track.trainU = m_game.trainParameter();
    TrainModel::setProps(
        m_game.boxes(m_placing >= 0 && m_ghostShown ? &m_ghost : nullptr, TrainModel::length()));
}

void ParkPlay::advance(float seconds)
{
    m_game.look(m_tw.m_Track);
    m_game.advance(seconds);
    show();
}

bool ParkPlay::ground(int x, int y, Pnt3f &at) const
{
    const TransformGizmo::Camera *const camera = m_tw.trainView->cameras.lastCamera();
    double from[3], way[3];
    if (camera == nullptr || !TransformGizmo::lineOfSight(*camera, x, y, from, way) ||
        way[1] > -0.02)
        return false;
    const double away = -from[1] / way[1];
    at = Pnt3f(static_cast<float>(from[0] + way[0] * away), 0.0f,
               static_cast<float>(from[2] + way[2] * away));
    return away > 0.0 && hypotf(at.x, at.z) < 130.0f;
}

bool ParkPlay::mouse(const InputEvent &e)
{
    if (m_placing < 0)
        return false;
    if (e.type == InputType::Move || e.type == InputType::Drag)
    {
        m_ghostShown = ground(e.x, e.y, m_ghost.at);
        show();
        return false;
    }
    if (e.type != InputType::Push)
        return false;
    const auto what = static_cast<ParkGame::Buy>(m_placing);
    std::string why;
    if (e.button == Mouse::Right)
        m_placing = -1;
    else if (e.button == Mouse::Left)
    {
        if (ground(e.x, e.y, m_ghost.at) && !m_game.place(what, m_ghost.at))
            m_tw.menu.say("Not there: too near the track or something else");
        // (more of the same, as long as the coins last)
        if (!m_game.canBuy(what, why))
            m_placing = -1;
    }
    show();
    return true;
}

void ParkPlay::demo(float seconds)
{
    using Buy = ParkGame::Buy;
    // buys what a new player might, in this order, whenever it can
    const Buy wishes[] = {Buy::Hill,     Buy::Tree,   Buy::Tree,  Buy::Taller, Buy::Flowers,
                          Buy::Longer,   Buy::Seats,  Buy::Tree,  Buy::Hill,   Buy::Lamp,
                          Buy::Stall,    Buy::Taller, Buy::Tree,  Buy::Longer, Buy::Fountain,
                          Buy::Hill,     Buy::Taller, Buy::Lamp,  Buy::Tree,   Buy::Wheel,
                          Buy::Fountain, Buy::Longer, Buy::Taller};
    size_t next = 0;
    int spot = 0;
    std::string why;
    for (float at = 0.0f; at < seconds; at += 1.0f / 30.0f)
    {
        while (next < sizeof(wishes) / sizeof(wishes[0]) && m_game.canBuy(wishes[next], why))
        {
            if (!ParkGame::placed(wishes[next]))
                m_game.buy(wishes[next], m_tw.m_Track);
            else
                for (int tries = 0; tries < 60; ++tries, ++spot)
                {
                    const float n = static_cast<float>(spot);
                    if (m_game.place(wishes[next],
                                     Pnt3f((12.0f + 3.1f * fmodf(n, 9.0f)) * cosf(2.4f * n), 0.0f,
                                           (10.0f + 2.4f * fmodf(n, 9.0f)) * sinf(2.4f * n))))
                        break;
                }
            ++next;
        }
        advance(1.0f / 30.0f);
    }
}

void ParkPlay::layOutRating(ui::Gui &gui) const
{
    const ParkGame::Rating &r = m_game.rating();
    constexpr int kWide = 118;
    int y = 70;
    gui.fill({2, y, kWide, 78}, kBack);
    gui.text(7, y + 4, "Excitement", ui::kYellow);
    gui.text(kWide - 3, y + 4, number(r.excitement, 1), ui::kYellow, ui::Align::Right);
    gui.fill({7, y + 15, kWide - 10, 4}, {255, 255, 255, 60});
    gui.fill(
        {7, y + 15, static_cast<int>(static_cast<float>(kWide - 10) * r.excitement / 10.0f), 4},
        ui::kYellow);
    y += 23;
    const auto line = [&](const char *name, const std::string &value) {
        gui.text(7, y, name);
        gui.text(kWide - 3, y, value, ui::kGrey, ui::Align::Right);
        y += 10;
    };
    line("Top speed", number(r.topSpeed, 0));
    line("Drop", number(r.drop, 0));
    line("Floating", number(r.air, 1) + " s");
    line("Length", number(r.length, 0));
    line("Scenery", std::to_string(r.scenery));
}

void ParkPlay::layOutShop(ui::Gui &gui)
{
    constexpr int kWide = 118, kRow = 17;
    const int x = gui.width() - kWide - 3;
    int y = 4;
    gui.fill({x - 3, y - 2, kWide + 6, 2 * 12 + kRow * static_cast<int>(ParkGame::Buy::Count) + 4},
             kBack);
    for (int i = 0; i < static_cast<int>(ParkGame::Buy::Count); ++i)
    {
        const auto what = static_cast<ParkGame::Buy>(i);
        if (i == 0 || what == ParkGame::Buy::Tree)
        {
            gui.text(x + 2, y + 1, i == 0 ? "Coaster" : "Put on the ground", ui::kYellow);
            y += 12;
        }
        const ParkGame::Offer &offer = ParkGame::offer(what);
        std::string why;
        const bool can = m_game.canBuy(what, why);
        const bool locked = m_game.stars() < offer.stars;
        const ui::Rect r = {x, y, kWide, kRow - 1};
        if (gui.button(r, "", can || m_placing == i))
        {
            if (!ParkGame::placed(what))
            {
                m_placing = -1;
                m_tw.trainView->editor.finishEdits();
                m_tw.trainView->editor.selectedCube = -1;
                if (m_game.buy(what, m_tw.m_Track))
                    m_tw.m_history.clear(); // (undo would not give the coins back)
            }
            else
            {
                m_placing = m_placing == i ? -1 : i;
                m_ghostShown = false;
                m_ghost.thing =
                    static_cast<GameProps::Thing>(i - static_cast<int>(ParkGame::Buy::Tree));
            }
            show();
        }
        if (m_placing == i)
            gui.fill({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, {90, 200, 90, 90});
        gui.text(r.x + 6, r.y + 4, offer.name, can ? ui::kWhite : ui::kGrey);
        gui.text(r.x + r.w - 6, r.y + 4,
                 locked ? std::to_string(offer.stars) + " stars" : std::to_string(offer.price),
                 locked ? ui::kGrey : (can ? ui::kYellow : ui::Color{255, 120, 90, 255}),
                 ui::Align::Right);
        y += kRow;
    }
}

void ParkPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2 - 30;
    gui.fill({cx - 86, 4, 172, 36}, kBack);
    gui.text(cx - 80, 8, "Coins " + std::to_string(m_game.coins()), ui::kYellow);
    gui.text(cx + 80, 8, "Guests " + std::to_string(m_game.guests()), ui::kWhite, ui::Align::Right);
    for (int i = 0; i < ParkGame::kStars; ++i)
        TrialPlay::star(gui, cx - 28 + 12 * i, 17, i < m_game.stars());
    int guests = 0;
    float excitement = 0.0f;
    m_game.nextStar(guests, excitement);
    if (guests > 0)
        gui.text(cx, 29,
                 "Next: " + std::to_string(guests) + " guests, excitement " + number(excitement, 1),
                 m_game.guests() >= guests && m_game.rating().excitement >= excitement ? kGood
                                                                                       : ui::kGrey,
                 ui::Align::Center);
    else
        gui.text(cx, 29, "The best park there is!", kGood, ui::Align::Center);
    layOutRating(gui);
    layOutShop(gui);
    if (m_game.sinceStar() < 4.0f)
        bigText(gui, cx, 54, std::to_string(m_game.stars()) + " STARS!", 3, ui::kYellow);
    // what a guest said, or how to do it
    if (m_placing >= 0)
        hint(gui, "Click the ground to put it there. Right click: enough", 50);
    else if (m_game.sinceSaid() < 6.0f)
    {
        const std::string text =
            "\"" + m_game.said() + "\"   +" + std::to_string(m_game.lastPaid()) + " coins";
        hint(gui, text, 50);
    }
    else if (m_game.guests() < 10)
        hint(gui, "Buy a hill on the right, or drag the track's points", 50);
}
