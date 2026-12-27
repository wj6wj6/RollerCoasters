/************************************************************************
     File:        RacePlay.cpp

     Comment:     See RacePlay.h.

*************************************************************************/

#include "RacePlay.h"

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
constexpr ui::Color kColours[2] = {{255, 104, 92, 255}, {110, 168, 255, 255}};
const char *const kNames[2] = {"RED", "BLUE"};
} // namespace

void RacePlay::prepare()
{
    SceneSettings &s = m_tw.settings;
    s.world = WorldKind::Flat;
    s.laying = true; // (the game brings its own rails)
    const float target[3] = {0.0f, 4.0f, 6.0f};
    m_tw.trainView->cameras.arcball.lookFrom(target, 0.0f, 1.0f, 50.0f, 104.0f);
    m_tw.setCamera(CameraView::World);
}

void RacePlay::begin()
{
    m_game.start();
    m_tw.settings.run = true;
    // (the train itself waits out of sight)
    std::vector<std::array<float, 16>> cars(TrainModel::PlacementCache::kVehicleCount);
    for (std::array<float, 16> &car : cars)
        car = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -600, 0, 1};
    TrainModel::setDerailed(cars);
    TrainModel::setProps(m_game.boxes());
}

void RacePlay::advance(float seconds)
{
    m_game.advance(seconds);
    TrainModel::setProps(m_game.boxes());
}

bool RacePlay::key(const InputEvent &e)
{
    int cart = -1;
    if (e.key == 'a' || e.key == 'A' || e.key == Key::Left)
        cart = 0;
    else if (e.key == 'l' || e.key == 'L' || e.key == Key::Right)
        cart = 1;
    if (cart >= 0 && (e.type == InputType::KeyDown || e.type == InputType::KeyUp))
    {
        m_game.hold(cart, e.type == InputType::KeyDown);
        return true;
    }
    if (m_game.winner() >= 0 && m_game.sinceWon() > 1.0f && againKey(e))
    {
        begin();
        return true;
    }
    return false;
}

void RacePlay::demo(float seconds)
{
    m_game.demo();
    for (float at = 0.0f; at < seconds; at += 1.0f / 30.0f)
        advance(1.0f / 30.0f);
}

void RacePlay::layOutCart(ui::Gui &gui, int cart) const
{
    const RaceGame::Cart &c = m_game.cart(cart);
    constexpr int kWide = 116;
    const int x = cart == 0 ? gui.width() / 2 - kWide - 4 : gui.width() / 2 + 4;
    gui.fill({x, 4, kWide, 38}, kBack);
    gui.text(x + 5, 8, std::string(kNames[cart]) + (c.itself ? " (auto)" : ""), kColours[cart]);
    gui.text(x + kWide - 5, 8,
             "Lap " + std::to_string(m_game.lap(cart)) + "/" + std::to_string(RaceGame::kLaps),
             ui::kWhite, ui::Align::Right);
    // how near it is to flying off
    const float strain = c.out >= 0.0f ? 1.3f : (std::min)(1.3f, c.strain);
    const ui::Color colour = strain > 1.0f    ? ui::Color{255, 70, 50, 255}
                             : strain > 0.75f ? ui::Color{255, 200, 60, 255}
                                              : ui::Color{120, 235, 120, 255};
    gui.fill({x + 5, 20, kWide - 10, 6}, {255, 255, 255, 60});
    gui.fill({x + 5, 20, static_cast<int>(static_cast<float>(kWide - 10) * strain / 1.3f), 6},
             colour);
    gui.fill({x + 5 + (kWide - 10) * 10 / 13, 19, 1, 8}, ui::kWhite);
    std::string note = cart == 0 ? "Hold A" : "Hold L";
    if (c.out >= 0.0f)
        note = "OFF THE TRACK!";
    else if (c.itself && cart == 1)
        note = "Press L to join";
    gui.text(x + 5, 31, note, c.out >= 0.0f ? ui::Color{255, 120, 90, 255} : ui::kGrey);
    if (m_game.clock() > 0.0f && m_game.winner() < 0 && m_game.ahead() == cart)
        gui.text(x + kWide - 5, 31, "ahead", ui::kYellow, ui::Align::Right);
}

void RacePlay::layOut(ui::Gui &gui)
{
    for (int cart = 0; cart < RaceGame::kCarts; ++cart)
        layOutCart(gui, cart);
    const int cx = gui.width() / 2;
    const float clock = m_game.clock();
    if (clock < 0.0f)
    {
        bigText(gui, cx, gui.height() / 2 - 40, std::to_string(static_cast<int>(ceilf(-clock))), 7,
                ui::kYellow);
        hint(gui, "Hold your key for speed. Let go before the orange bends!", 24);
        return;
    }
    if (clock < 0.8f)
        bigText(gui, cx, gui.height() / 2 - 40, "GO!", 7, {120, 235, 120, 255});
    if (m_game.winner() < 0 || m_game.sinceWon() < 1.0f)
        return;
    const RaceGame::Cart &won = m_game.cart(m_game.winner());
    char time[64];
    snprintf(time, sizeof(time), "%d laps in %.1f seconds", RaceGame::kLaps,
             static_cast<double>(won.finish));
    if (result(gui, std::string(kNames[m_game.winner()]) + " WINS!",
               {time, "Off the track: red " + std::to_string(m_game.cart(0).crashes) + ", blue " +
                          std::to_string(m_game.cart(1).crashes)}))
        begin();
}
