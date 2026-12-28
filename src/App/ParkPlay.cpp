/************************************************************************
     File:        ParkPlay.cpp

     Comment:     See ParkPlay.h.

*************************************************************************/

#include "ParkPlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "TrialPlay.h"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"
#include "Utilities/Utf8File.H"

namespace
{
const char kFile[] = "data/park.txt";
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kGood = {120, 235, 120, 255}, kBad = {255, 120, 90, 255};
constexpr int kShop = 124; // wide
constexpr float kDay = 10.5f, kNight = 20.6f;

std::string number(float value, int decimals)
{
    char text[32];
    snprintf(text, sizeof(text), "%.*f", decimals, static_cast<double>(value));
    return text;
}

std::string clock(float seconds)
{
    char text[32];
    const int all = static_cast<int>(seconds);
    snprintf(text, sizeof(text), "%d:%02d", all / 60, all % 60);
    return text;
}
} // namespace

void ParkPlay::prepare()
{
    clearRails();
    SceneSettings &s = m_tw.settings;
    s.world = WorldKind::Park;
    if (!m_open)
    {
        m_apart = m_tw.automated;
        m_game.start();
        if (!m_apart)
            load();
        m_open = true;
    }
    s.timeOfDay = m_night ? kNight : kDay;
    m_plot = m_game.plot();
    overlook();
}

void ParkPlay::overlook()
{
    // (left of the middle, beside the shop)
    const float away = 158.0f + 39.0f * static_cast<float>(m_game.plot());
    const float target[3] = {0.18f * away, 8.0f, 0.0f};
    m_tw.trainView->cameras.noSeat();
    m_tw.trainView->cameras.arcball.lookFrom(target, 0.12f, 0.99f, 33.0f, away);
    m_tw.setCamera(CameraView::World);
}

void ParkPlay::begin()
{
    m_hand = Hand::Nothing;
    m_fast = 1;
    m_guests = m_game.guests();
    m_stars = m_game.stars();
    m_job = m_game.lastJob();
    m_ended = m_game.finished();
    m_wasRiding = false;
    m_saveIn = 10.0f;
    hideTrain();
    show();
}

void ParkPlay::stop()
{
    m_game.leave();
    m_hand = Hand::Nothing;
    save();
    m_sound.update(-1.0);
}

void ParkPlay::playing(bool now)
{
    m_sound.update(now ? m_clock : -1.0);
}

void ParkPlay::show()
{
    if (m_game.riding())
    {
        const CoasterLine::Place p = m_game.line().place(m_game.distance() - 1.0f);
        const Pnt3f eye(p.at.x + 4.7f * p.up.x, p.at.y + 4.7f * p.up.y, p.at.z + 4.7f * p.up.z);
        // looking a little ahead of where the rails go just now
        const CoasterLine::Place next = m_game.line().place(m_game.distance() + 7.0f);
        Pnt3f forward = p.forward + next.forward;
        forward.normalize();
        Pnt3f side = p.up * forward;
        side.normalize();
        m_tw.trainView->cameras.seat(eye, forward, side, forward * side);
    }
    ParkGame::Pointed pointed;
    pointed.night = m_night;
    if (m_hand == Hand::Build)
    {
        pointed.what = m_what;
        pointed.open = ParkGame::part(m_what);
        pointed.stretch = m_stretch;
        if (ParkGame::placed(m_what) && m_onGround)
            pointed.ghost = &m_ghost;
    }
    else if (m_hand == Hand::TakeOut && m_game.partAt(m_stretch) != CoasterLine::Part::None)
        pointed.stretch = m_stretch;
    TrainModel::setProps(m_game.boxes(pointed));
}

void ParkPlay::hear()
{
    using ParkSound::Sound;
    if (m_game.guests() > m_guests)
        ParkSound::play(Sound::Coins);
    m_guests = m_game.guests();
    if (m_game.popped() > m_popped)
        ParkSound::play(Sound::Pop);
    m_popped = m_game.popped();
    if (m_game.lastJob() != m_job)
        ParkSound::play(Sound::Job);
    m_job = m_game.lastJob();
    if (m_game.stars() > m_stars)
    {
        ParkSound::play(Sound::Star);
        m_night = m_night || m_game.finished(); // the last one is celebrated at night
    }
    m_stars = m_game.stars();
    const CoasterLine::Place p = m_game.line().place(m_game.distance());
    const bool moving = !m_game.boarding();
    const bool falling = moving && p.forward.y < -0.35f && m_game.speed() > 14.0f;
    if (falling && !m_falling)
        ParkSound::play(Sound::Cry);
    m_falling = falling;
    const bool lift = moving && p.stretch < CoasterLine::kFirst && p.forward.y > 0.15f;
    ParkSound::set(moving ? m_game.speed() : 0.0f, m_game.riding() ? 1.0f : 0.3f, lift);
}

void ParkPlay::advance(float seconds)
{
    m_clock += static_cast<double>(seconds);
    m_sure = (std::max)(0.0f, m_sure - seconds);
    for (int i = 0; i < (m_game.riding() ? 1 : m_fast); ++i)
        m_game.advance(seconds);
    hear();
    if (m_wasRiding && !m_game.riding())
        overlook();
    m_wasRiding = m_game.riding();
    if (m_game.plot() != m_plot)
    {
        m_plot = m_game.plot();
        overlook();
    }
    m_tw.settings.timeOfDay = m_night ? kNight : kDay;
    m_saveIn -= seconds;
    if (m_saveIn < 0.0f)
    {
        m_saveIn = 10.0f;
        save();
    }
    show();
}

void ParkPlay::ride()
{
    m_hand = Hand::Nothing;
    m_game.ride();
    m_wasRiding = true;
    m_tw.trainView->cameras.headLook.reset();
    m_tw.setCamera(CameraView::Train);
    show();
}

bool ParkPlay::key(const InputEvent &e)
{
    if (e.key != ' ' && e.key != 'f' && e.key != 'F')
        return false;
    if (e.type != InputType::KeyDown || !m_tw.settings.run)
        return true;
    if (e.key != ' ')
        m_fast = m_fast >= 4 ? 1 : 2 * m_fast;
    else if (m_game.riding())
    {
        m_game.leave();
        m_wasRiding = false;
        overlook();
    }
    else
        ride();
    return true;
}

void ParkPlay::pointAt(int x, int y)
{
    Pnt3f at;
    m_onGround = ground(x, y, at);
    m_ghost.at = at;
    m_stretch = m_onGround ? m_game.line().nearest(at, 17.0f) : -1;
    // (what stands high up is pointed at itself, not at the ground behind it)
    if (const TransformGizmo::Camera *const camera = m_tw.trainView->cameras.lastCamera())
    {
        float least = 26.0f;
        const CoasterLine &line = m_game.line();
        for (float s = line.begins(CoasterLine::kFirst); s < line.length(); s += 3.0f)
        {
            const CoasterLine::Place p = line.place(s);
            if (p.at.y < 8.0f)
                continue;
            const float on[3] = {p.at.x, p.at.y, p.at.z};
            float px = 0.0f, py = 0.0f;
            if (!TransformGizmo::project(*camera, on, px, py))
                continue;
            const float away = hypotf(px - static_cast<float>(x), py - static_cast<float>(y));
            if (away < least)
            {
                least = away;
                m_stretch = p.stretch;
            }
        }
    }
}

bool ParkPlay::mouse(const InputEvent &e)
{
    if (m_game.riding())
    {
        if (e.type != InputType::Push)
            return false;
        const Sight from = sight();
        m_game.shoot(from.eye, from.forward);
        return true;
    }
    if (e.type == InputType::Move)
    {
        pointAt(e.x, e.y);
        show();
        return true;
    }
    if (e.type != InputType::Push || m_hand == Hand::Nothing)
        return false;
    if (e.button == Mouse::Right)
        m_hand = Hand::Nothing;
    else if (e.button == Mouse::Left)
    {
        pointAt(e.x, e.y);
        bool done = false;
        std::string why;
        if (m_hand == Hand::TakeOut)
            done = m_game.sell(m_stretch);
        else if (ParkGame::placed(m_what))
        {
            done = m_onGround && m_game.place(m_what, m_ghost.at);
            if (!done)
                m_tw.menu.say("Not there: too near the track or something else");
        }
        else if (m_stretch < 0)
            return false; // (beside the track: the view may be turned)
        else
        {
            done = m_game.build(m_what, m_stretch);
            if (!done)
                m_tw.menu.say(m_game.tryPart(m_what, m_stretch).why);
        }
        if (done)
        {
            ParkSound::play(ParkSound::Sound::Build);
            // (more of the same on the ground, as long as the coins last)
            if (m_hand == Hand::Build && (ParkGame::part(m_what) || !m_game.canBuy(m_what, why)))
                m_hand = Hand::Nothing;
        }
    }
    show();
    return true;
}

void ParkPlay::take(Buy what)
{
    ParkSound::play(ParkSound::Sound::Click);
    if (ParkGame::part(what) || ParkGame::placed(what))
    {
        const bool same = m_hand == Hand::Build && m_what == what;
        m_hand = same ? Hand::Nothing : Hand::Build;
        m_what = what;
        m_stretch = -1;
        m_onGround = false;
        if (ParkGame::placed(what))
            m_ghost.thing =
                static_cast<GameProps::Thing>(static_cast<int>(what) - static_cast<int>(Buy::Tree));
    }
    else if (m_game.buy(what))
        ParkSound::play(ParkSound::Sound::Build);
    show();
}

void ParkPlay::demo(float seconds)
{
    for (float at = 0.0f; at < seconds; at += 1.0f / 30.0f)
    {
        m_demoBuy += 1.0f / 30.0f;
        if (!m_game.riding() && m_demoBuy > 2.0f)
        {
            m_demoBuy = 0.0f;
            m_game.demoBuy(m_demoSpot);
        }
        if (!m_game.riding() && m_game.seconds() > m_demoRide)
        {
            ride();
            m_demoRide += 160.0f;
        }
        for (const ParkGame::Balloon &b : m_game.balloons())
        {
            const Pnt3f from = m_game.line().place(m_game.distance()).at;
            Pnt3f way(b.at.x - from.x, b.at.y - from.y, b.at.z - from.z);
            const float away = sqrtf(way.x * way.x + way.y * way.y + way.z * way.z);
            if (b.popped >= 0.0f || away > 26.0f)
                continue;
            way.normalize();
            m_game.shoot(from, way);
            break;
        }
        advance(1.0f / 30.0f);
    }
}

//************************************************************************
//
// * What is written over it
//========================================================================
void ParkPlay::layOut(ui::Gui &gui)
{
    if (m_game.riding())
    {
        layOutRide(gui);
        return;
    }
    layOutTop(gui);
    if (m_game.finished() && !m_ended) // (first the fireworks alone)
    {
        if (m_game.sinceStar() > 6.0f)
            layOutEnd(gui);
        return;
    }
    layOutFacts(gui);
    layOutShop(gui);
    layOutHint(gui);
}

void ParkPlay::layOutTop(ui::Gui &gui) const
{
    // (between the list of keys and the shop)
    const int cx =
        (std::min)((std::max)((gui.width() - kShop) / 2 + 8, 178), gui.width() - kShop - 94);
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
                 ui::kGrey, ui::Align::Center);
    else
        gui.text(cx, 29, "Five stars after " + clock(m_game.finishedAt()), kGood,
                 ui::Align::Center);
    if (m_game.sinceStar() < 4.0f)
        bigText(gui, cx, 56, std::to_string(m_game.stars()) + " STARS!", 3, ui::kYellow);
    else if (m_game.lastJob() >= 0 && m_game.sinceJob() < 4.0f)
    {
        const ParkGame::Job &job = ParkGame::job(m_game.lastJob());
        const std::string text =
            std::string("Done: ") + job.text + "  +" + std::to_string(job.coins);
        const int w = ui::PixelFont::textWidth(text) + 12;
        const int y = gui.height() - 50;
        gui.fill({cx - w / 2, y - 4, w, 16}, {60, 48, 0, 200});
        gui.text(cx, y, text, ui::kYellow, ui::Align::Center);
    }
}

void ParkPlay::layOutFacts(ui::Gui &gui) const
{
    constexpr int kWide = 132;
    const CoasterLine::Facts &f = m_game.line().facts();
    int y = 44;
    // (all of it under the mouse, else it would hide the track)
    const bool open = gui.isHovered({2, y, kWide, 23});
    gui.fill({2, y, kWide, open ? 77 : 37}, kBack);
    const float now = m_game.excitement();
    gui.text(7, y + 4, "Excitement", ui::kYellow);
    gui.text(kWide - 3, y + 4, number(now, 1), ui::kYellow, ui::Align::Right);
    // what it would be with the part in one's hand
    float then = now;
    if (m_hand == Hand::Build && ParkGame::part(m_what) && m_game.couldGo(m_what, m_stretch))
        then = m_game.tryPart(m_what, m_stretch).excitement;
    const auto bar = [&](float value) {
        return static_cast<int>(static_cast<float>(kWide - 10) * value / 10.0f);
    };
    gui.fill({7, y + 15, kWide - 10, 4}, {255, 255, 255, 60});
    gui.fill({7, y + 15, bar((std::max)(now, then)), 4}, then > now ? kGood : kBad);
    gui.fill({7, y + 15, bar((std::min)(now, then)), 4}, ui::kYellow);
    y += 23;
    const auto line = [&](const char *name, const std::string &value) {
        gui.text(7, y, name);
        gui.text(kWide - 3, y, value, ui::kGrey, ui::Align::Right);
        y += 10;
    };
    if (open)
    {
        line("Top speed", number(f.topSpeed, 0));
        line("Upside down", std::to_string(f.over));
        line("Floating", number(f.floating, 1) + " s");
        line("Scenery", std::to_string(m_game.scenery()));
    }
    line("Seats, waiting",
         std::to_string(m_game.seats()) + ", " + std::to_string(m_game.waiting()));
    y += 6;
    const std::vector<int> jobs = m_game.jobs(3);
    if (jobs.empty())
        return;
    int wide = kWide;
    for (const int job : jobs)
        wide = (std::max)(wide, ui::PixelFont::textWidth(ParkGame::job(job).text) + 34);
    gui.fill({2, y, wide, 17 + 10 * static_cast<int>(jobs.size())}, kBack);
    gui.text(7, y + 4, "To do", ui::kYellow);
    y += 15;
    for (const int job : jobs)
    {
        gui.text(7, y, ParkGame::job(job).text);
        gui.text(wide - 3, y, "+" + std::to_string(ParkGame::job(job).coins), ui::kYellow,
                 ui::Align::Right);
        y += 10;
    }
}

bool ParkPlay::row(ui::Gui &gui, const ui::Rect &r, const std::string &name,
                   const std::string &right, bool can, bool held)
{
    const bool clicked = gui.button(r, "", can || held);
    if (held)
        gui.fill({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, {90, 200, 90, 90});
    gui.text(r.x + 5, r.y + 2, name, can ? ui::kWhite : ui::kGrey);
    gui.text(r.x + r.w - 5, r.y + 2, right, can ? ui::kYellow : kBad, ui::Align::Right);
    return clicked;
}

void ParkPlay::layOutShop(ui::Gui &gui)
{
    constexpr int kRow = 13;
    const int x = gui.width() - kShop - 3;
    int y = 4;
    m_about.clear();
    gui.fill({x - 3, y - 2, kShop + 6, 19 + 13 * kRow + 3}, kBack);
    for (int tab = 0; tab < 2; ++tab)
        if (gui.button({x + tab * (kShop / 2 + 1), y, kShop / 2 - 1, 16},
                       tab == 0 ? "Coaster" : "Park", true, m_tab == tab ? ui::kYellow : ui::kGrey))
        {
            m_tab = tab;
            m_hand = Hand::Nothing;
        }
    y += 19;
    const int first = m_tab == 0 ? 0 : static_cast<int>(Buy::Tree);
    const int last = m_tab == 0 ? static_cast<int>(Buy::Tree) : static_cast<int>(Buy::Count);
    for (int i = first; i < last; ++i, y += kRow)
    {
        const auto what = static_cast<Buy>(i);
        const ParkGame::Offer &offer = ParkGame::offer(what);
        std::string why;
        const bool can = m_game.canBuy(what, why);
        const int costs = m_game.price(what);
        const bool locked = m_game.stars() < offer.stars;
        const ui::Rect r = {x, y, kShop, kRow - 1};
        if (gui.isHovered(r))
            m_about = std::string(offer.about) + (can ? "" : ". " + why);
        if (row(gui, r, offer.name,
                costs == 0 ? "max"
                : locked   ? std::to_string(offer.stars) + " stars"
                           : std::to_string(costs),
                can, m_hand == Hand::Build && m_what == what))
            take(what);
    }
    if (m_tab == 0)
    {
        const ui::Rect r = {x, y, kShop, kRow - 1};
        if (gui.isHovered(r))
            m_about = "Takes a part out again and pays all of its price back";
        if (row(gui, r, "Take a part out", "", true, m_hand == Hand::TakeOut))
        {
            m_hand = m_hand == Hand::TakeOut ? Hand::Nothing : Hand::TakeOut;
            ParkSound::play(ParkSound::Sound::Click);
        }
        y += kRow;
    }
    else
    {
        if (row(gui, {x, y, kShop, kRow - 1}, m_night ? "Make it day" : "Make it night", "", true,
                false))
            m_night = !m_night;
        y += kRow;
        if (row(gui, {x, y, kShop, kRow - 1}, "Paint the coaster", "", true, false))
        {
            m_game.paint(m_game.colour() + 1);
            ParkSound::play(ParkSound::Sound::Build);
        }
        y += kRow;
        const ui::Rect r = {x, y, kShop, kRow - 1};
        if (gui.isHovered(r))
            m_about = "Leaves this park for good and begins on the empty meadow";
        if (row(gui, r, m_sure > 0.0f ? "Sure? Click again" : "Start a new park", "", true, false))
        {
            if (m_sure > 0.0f)
            {
                m_game.start();
                m_ended = false;
                m_sure = 0.0f;
                m_night = false;
                begin();
                overlook();
            }
            else
                m_sure = 3.0f;
        }
    }
    y = 4 + 19 + 13 * kRow + 6;
    if (gui.button({x, y, kShop, 20}, "Ride it! (Space)", true, ui::kYellow))
        ride();
    if (gui.button({x, y + 22, kShop, 16}, "Time x" + std::to_string(m_fast) + " (F)"))
        m_fast = m_fast >= 4 ? 1 : 2 * m_fast;
}

void ParkPlay::layOutHint(ui::Gui &gui) const
{
    std::string text;
    ui::Color colour = ui::kWhite;
    if (!m_about.empty())
        text = m_about;
    else if (m_hand == Hand::TakeOut)
        text = m_game.partAt(m_stretch) == CoasterLine::Part::None
                   ? "Click the part to take out. Right click: leave it"
                   : std::string("Take out: ") + CoasterLine::kind(m_game.partAt(m_stretch)).name;
    else if (m_hand == Hand::Build && ParkGame::placed(m_what))
        text = "Click the ground to put it there. Right click: enough";
    else if (m_hand == Hand::Build && m_stretch < 0)
        text = std::string("Click a green place for the ") + ParkGame::offer(m_what).name;
    else if (m_hand == Hand::Build)
    {
        const ParkGame::Trial trial = m_game.tryPart(m_what, m_stretch);
        text = trial.fine ? "Excitement " + number(m_game.excitement(), 1) + " > " +
                                number(trial.excitement, 1) + ". Click to build"
                          : trial.why;
        colour = !trial.fine ? kBad : trial.excitement >= m_game.excitement() ? kGood : ui::kYellow;
    }
    else if (m_game.sinceRide() < 6.0f)
        text = "You shot " + std::to_string(m_game.popped()) + " balloons: +" +
               std::to_string(m_game.rideCoins()) + " coins";
    else if (m_game.guests() < 6)
        text = "Pick a part on the right, then click a place on the track";
    else if (m_game.sinceSaid() < 6.0f)
        text = "\"" + m_game.said() + "\"  +" + std::to_string(m_game.lastPaid());
    if (text.empty())
        return;
    // (in two lines where the window is narrow)
    const int cx = (gui.width() - kShop) / 2 - 3, most = gui.width() - kShop - 22;
    size_t cut = text.size();
    while (cut != std::string::npos && cut > 0 &&
           ui::PixelFont::textWidth(text.substr(0, cut)) > most)
        cut = text.rfind(' ', cut - 1);
    if (cut == std::string::npos)
        cut = text.size();
    const std::string first = text.substr(0, cut),
                      second = cut < text.size() ? text.substr(cut + 1) : "";
    const int w =
        (std::max)(ui::PixelFont::textWidth(first), ui::PixelFont::textWidth(second)) + 12;
    const int more = second.empty() ? 0 : 10, y = gui.height() - 20;
    gui.fill({cx - w / 2, y - 4 - more, w, 16 + more}, kBack);
    gui.text(cx, y - more, first, colour, ui::Align::Center);
    if (more > 0)
        gui.text(cx, y, second, colour, ui::Align::Center);
}

void ParkPlay::layOutRide(ui::Gui &gui) const
{
    const int cx = gui.width() / 2, cy = gui.height() / 2;
    gui.fill({cx - 5, cy, 4, 1}, ui::kWhite);
    gui.fill({cx + 2, cy, 4, 1}, ui::kWhite);
    gui.fill({cx, cy - 5, 1, 4}, ui::kWhite);
    gui.fill({cx, cy + 2, 1, 4}, ui::kWhite);
    gui.fill({cx - 86, 4, 172, 24}, kBack);
    gui.text(cx - 80, 12, "Speed " + number(m_game.speed(), 0));
    gui.text(cx + 80, 12,
             "Balloons " + std::to_string(m_game.popped()) + "  +" +
                 std::to_string(m_game.rideCoins()),
             ui::kYellow, ui::Align::Right);
    if (m_game.sinceCry() < 1.3f && !m_game.cry().empty())
        bigText(gui, cx, 44, m_game.cry(), 2, ui::kYellow);
    for (const ParkGame::Balloon &b : m_game.balloons())
    {
        const float since = m_game.seconds() - b.popped;
        int x = 0, y = 0;
        if (b.popped >= 0.0f && since < 0.8f && onScreen(gui, b.at, x, y))
            gui.text(x, y - static_cast<int>(20.0f * since),
                     "+" + std::to_string((b.gold ? 12 : 3) + m_game.stars()), ui::kYellow,
                     ui::Align::Center);
    }
    // (until the top of the lift)
    if (m_game.boarding() || (m_game.speed() < 12.0f &&
                              m_game.line().place(m_game.distance()).stretch < CoasterLine::kFirst))
        hint(gui, "Look round with the mouse, click to shoot balloons. Space: get off", 24);
}

void ParkPlay::layOutEnd(ui::Gui &gui)
{
    static const char *const medals[] = {"", "Bronze", "Silver", "Gold"};
    const int cx = gui.width() / 2;
    const int y = gui.height() - 100;
    gui.fill({cx - 116, y, 232, 92}, {0, 0, 0, 200});
    bigText(gui, cx, y + 8, "The park is a hit!", 2, ui::kYellow);
    gui.text(cx, y + 30, "Five stars after " + clock(m_game.finishedAt()), ui::kWhite,
             ui::Align::Center);
    gui.text(cx, y + 41, std::string(medals[m_game.medal()]) + " medal", kGood, ui::Align::Center);
    gui.text(cx, y + 52, "Gold under 12 minutes, silver under 20", ui::kGrey, ui::Align::Center);
    if (gui.button({cx - 110, y + 66, 108, 20}, "Ride it at night"))
    {
        m_ended = true;
        ride();
    }
    if (gui.button({cx + 2, y + 66, 108, 20}, "Go on building"))
        m_ended = true;
}

//************************************************************************
//
// * data/park.txt
//========================================================================
void ParkPlay::load()
{
    FILE *const file = openUtf8(kFile, "rb");
    if (!file)
        return;
    std::string text;
    char part[4096];
    for (size_t got = 0; (got = fread(part, 1, sizeof(part), file)) > 0;)
        text.append(part, got);
    fclose(file);
    m_game.read(text);
    m_saved = m_game.write();
}

void ParkPlay::save()
{
    if (m_apart || m_tw.automated || !m_open)
        return;
    const std::string text = m_game.write();
    if (text == m_saved)
        return;
    std::error_code ignored;
    std::filesystem::create_directories(std::filesystem::u8path(kFile).parent_path(), ignored);
    FILE *const file = openUtf8(kFile, "wb");
    if (!file)
        return;
    const bool whole = fwrite(text.data(), 1, text.size(), file) == text.size();
    if (fclose(file) == 0 && whole)
        m_saved = text;
}
