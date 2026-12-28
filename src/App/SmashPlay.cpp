/************************************************************************
     File:        SmashPlay.cpp

     Comment:     See SmashPlay.h.

*************************************************************************/

#include "SmashPlay.h"

#include <math.h>

#include <algorithm>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kGold = {255, 214, 80, 255}, kDark = {74, 74, 84, 255};
constexpr ui::Color kGreen = {120, 235, 120, 255};
constexpr float kRaise = 14.0f; // units a second
constexpr float kResultAfter = 0.8f;

void star(ui::Gui &gui, int x, int y, int size, ui::Color colour)
{
    // (five rows of a seven by five picture)
    static const char *const rows[] = {"...#...", "..###..", "#######", ".#####.", ".#...#."};
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 7; ++c)
            if (rows[r][c] == '#')
                gui.fill({x + c * size, y + r * size, size, size}, colour);
}
} // namespace

void SmashPlay::prepare()
{
    clearRails();
    m_tw.setCamera(CameraView::World);
    m_tw.settings.timeOfDay = 15.0f;
}

void SmashPlay::begin()
{
    m_game.start(m_game.castle());
    m_way = 0;
    m_tw.settings.run = true;
    hideTrain();
    show(0.0f);
}

void SmashPlay::next()
{
    const int castle =
        m_game.stars() > 0 ? (m_game.castle() + 1) % SmashGame::kCastles : m_game.castle();
    m_game.start(castle);
    begin();
}

void SmashPlay::show(float seconds)
{
    // all of it while aiming; with the train once it runs
    Pnt3f eye(-10.0f, 58.0f, 98.0f), at(-10.0f, 18.0f, 0.0f);
    if (m_game.state() != SmashGame::State::Aiming)
    {
        const Pnt3f engine = m_game.engineAt();
        const bool flying = m_game.state() != SmashGame::State::Rolling;
        const float x = flying ? (std::max)(32.0f, (std::min)(58.0f, engine.x)) : engine.x + 16.0f;
        at = Pnt3f(x, flying ? 12.0f : (std::max)(12.0f, 0.7f * engine.y), 0.0f);
        eye = Pnt3f(x - (flying ? 34.0f : 10.0f), at.y + 20.0f, 66.0f);
    }
    const float part = seconds > 0.0f ? 1.0f - expf(-3.5f * seconds) : 1.0f;
    const auto toward = [part](Pnt3f &p, const Pnt3f &q) {
        p = Pnt3f(p.x + (q.x - p.x) * part, p.y + (q.y - p.y) * part, p.z + (q.z - p.z) * part);
    };
    toward(m_eye, eye);
    toward(m_at, at);
    look(m_eye, m_at);
    TrainModel::setProps(m_game.boxes());
}

void SmashPlay::advance(float seconds)
{
    if (m_way != 0)
        m_game.raise(kRaise * static_cast<float>(m_way) * seconds);
    m_game.advance(seconds);
    if (m_game.state() == SmashGame::State::Done)
    {
        int &best = m_stars[m_game.castle()];
        best = (std::max)(best, m_game.stars());
    }
    show(seconds);
}

void SmashPlay::press()
{
    if (m_tw.settings.run)
        m_game.release();
}

bool SmashPlay::key(const InputEvent &e)
{
    const bool down = e.type == InputType::KeyDown;
    if (m_game.state() == SmashGame::State::Done)
    {
        if (m_game.sinceState() < kResultAfter || m_held || !againKey(e))
        {
            m_held = m_held && down;
            return false;
        }
        m_held = true;
        next();
        return true;
    }
    int way = 0;
    switch (e.key)
    {
    case 'w':
    case 'W':
    case Key::Up:
        way = 1;
        break;
    case 's':
    case 'S':
    case Key::Down:
        way = -1;
        break;
    case ' ':
    case Key::Enter:
        if (down && !m_held)
            press();
        m_held = down;
        return true;
    default:
        return false;
    }
    if (down)
        m_way = way;
    else if (m_way == way)
        m_way = 0;
    return true;
}

bool SmashPlay::mouse(const InputEvent &e)
{
    if (e.type == InputType::Wheel)
    {
        m_game.raise(-2.0f * e.dy);
        return true;
    }
    if (e.type == InputType::Push && e.button == Mouse::Left &&
        m_game.state() != SmashGame::State::Done)
        press();
    // (the camera stays where it is)
    return e.type == InputType::Push || e.type == InputType::Drag;
}

void SmashPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    float wanted = 0.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        if (m_game.state() == SmashGame::State::Aiming)
        {
            if (wanted <= 0.0f)
                wanted = m_game.pilot();
            const float off = wanted - m_game.height();
            m_game.raise((std::max)(-0.4f, (std::min)(0.4f, off)));
            if (fabsf(off) < 0.05f && m_game.sinceState() > 1.6f)
            {
                m_game.release();
                wanted = 0.0f;
            }
        }
        else if (m_game.state() == SmashGame::State::Done && m_game.sinceState() > 3.0f)
            next();
        advance(kPiece);
    }
}

void SmashPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const SmashGame::State state = m_game.state();
    const float broken = m_game.broken();
    gui.fill({cx - 100, 4, 200, 38}, kBack);
    gui.text(cx, 8,
             "Castle " + std::to_string(m_game.castle() + 1) + " of " +
                 std::to_string(SmashGame::kCastles) + ": " + SmashGame::name(m_game.castle()),
             ui::kWhite, ui::Align::Center);
    gui.fill({cx - 90, 27, 180, 8}, {50, 50, 60, 255});
    gui.fill({cx - 90, 27, static_cast<int>(180.0f * broken), 8}, kGreen);
    for (int i = 1; i <= 3; ++i)
        star(gui, cx - 97 + static_cast<int>(180.0f * SmashGame::neededFor(i)), 25, 2,
             m_game.stars() >= i ? kGold : ui::kGrey);
    gui.fill({4, 42, 76, 26}, kBack); // (below the list of keys)
    gui.text(8, 46, "Trains");
    for (int i = 0; i < SmashGame::kTrains; ++i)
        gui.fill({8 + 22 * i, 58, 18, 6},
                 i < m_game.trainsLeft() ? ui::Color{216, 60, 46, 255} : kDark);
    if (state == SmashGame::State::Done)
    {
        if (m_game.sinceState() < kResultAfter)
            return;
        const int stars = m_game.stars();
        for (int i = 0; i < 3; ++i)
            star(gui, cx - 70 + 50 * i, gui.height() / 2 - 88, 6, i < stars ? kGold : kDark);
        static const char *const titles[] = {"IT STILL STANDS", "A GOOD DENT", "WELL SMASHED",
                                             "FLATTENED!"};
        int all = 0;
        for (const int best : m_stars)
            all += best;
        if (result(gui, titles[stars],
                   {std::to_string(static_cast<int>(100.0f * broken + 0.5f)) +
                        "% of the castle is down",
                    std::to_string(all) + " of " + std::to_string(3 * SmashGame::kCastles) +
                        " stars in all castles"},
                   stars > 0 ? "Next (Space)" : "Again (Space)"))
            next();
        return;
    }
    if (state == SmashGame::State::Aiming)
        hint(gui, "W / S or the wheel: how high it starts      Space or click: let it go", 24);
    else if (m_game.canBlast())
        hint(gui, "Space or click: blow up the last car!", 24);
}
