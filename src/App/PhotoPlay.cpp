/************************************************************************
     File:        PhotoPlay.cpp

     Comment:     See PhotoPlay.h.

*************************************************************************/

#include "PhotoPlay.h"

#include <math.h>

#include <algorithm>

#include "CallBacks.H"
#include "LandWorld.h"
#include "OceanWorld.h"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "TrialPlay.h"
#include "Utilities/Input.H"

namespace
{
constexpr float kNarrow = 24.0f; // degrees, zoomed in
constexpr ui::Color kBack = {0, 0, 0, 150};

void stars(ui::Gui &gui, int x, int y, int count)
{
    for (int i = 0; i < 3; ++i)
        TrialPlay::star(gui, x + 11 * i, y, i < count);
}
} // namespace

PhotoGame::Solid PhotoPlay::rock() const
{
    return [this](const Pnt3f &at) { return solid(at); };
}

PhotoGame::Eye PhotoPlay::eye() const
{
    const Sight from = sight();
    return {from.eye, from.forward, m_tw.trainView->cameras.fieldOfView()};
}

std::vector<PhotoGame::Subject> PhotoPlay::subjects() const
{
    std::vector<PhotoGame::Subject> out;
    for (const LandWorld::Sight &s : m_tw.trainView->landSights())
        out.push_back({static_cast<int>(s.kind), Pnt3f(s.at[0], s.at[1], s.at[2]), s.radius});
    return out;
}

void PhotoPlay::prepare()
{
    putGrandTour(m_tw);
    m_wide = m_tw.trainView->cameras.fieldOfView();
    m_tw.setCamera(CameraView::Train);
}

void PhotoPlay::begin()
{
    m_path.build(m_tw.m_Track, static_cast<TrackSplineType>(m_tw.settings.spline));
    m_tw.m_Track.trainU = static_cast<float>(OceanWorld::landStart()) - 1.3f;
    m_game.start(m_path, m_path.distanceAt(m_tw.m_Track.trainU), OceanWorld::waterLevel(), rock());
    m_zoomed = false;
    m_flash = 1.0f;
    m_tw.trainView->cameras.setFieldOfView(m_wide);
    m_tw.trainView->cameras.headLook.reset();
    m_tw.settings.run = true;
    show();
}

void PhotoPlay::show()
{
    m_tw.m_Track.trainU = m_path.parameter(m_game.distance());
    TrainModel::setProps(m_game.boxes());
}

void PhotoPlay::take()
{
    if (m_flash < 0.45f)
        return; // (winding the film on)
    m_game.take(eye(), subjects(), rock());
    m_flash = 0.0f;
}

void PhotoPlay::advance(float seconds)
{
    const bool playing = aims();
    m_game.advance(seconds, m_path, rock());
    m_flash += seconds;
    SceneCameras &cameras = m_tw.trainView->cameras;
    const float wanted = m_zoomed && aims() ? kNarrow : m_wide;
    const float now = cameras.fieldOfView();
    cameras.setFieldOfView(fabsf(wanted - now) < 0.3f
                               ? wanted
                               : now + (wanted - now) * (1.0f - expf(-11.0f * seconds)));
    if (playing && !aims())
        m_best = (std::max)(m_best, m_game.score());
    show();
}

bool PhotoPlay::key(const InputEvent &e)
{
    if (aims() || !againKey(e))
        return false;
    begin();
    return true;
}

bool PhotoPlay::mouse(const InputEvent &e)
{
    if (e.type != InputType::Push || !aims() || !m_tw.settings.run)
        return false;
    if (e.button == Mouse::Left)
        take();
    else if (e.button == Mouse::Right)
        m_zoomed = !m_zoomed;
    else
        return false;
    return true;
}

void PhotoPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        advance(kPiece);
        if (!aims())
            continue;
        // toward the best subject whose page is still empty, or poor
        const Sight now = sight();
        const PhotoGame::Subject *best = nullptr;
        float most = 0.02f;
        std::vector<PhotoGame::Subject> all = subjects();
        for (const PhotoGame::Subject &s : m_game.own())
            all.push_back(s);
        const Pnt3f ahead = m_path.place(m_game.distance()).forward;
        for (const PhotoGame::Subject &s : all)
        {
            const Pnt3f to(s.at.x - now.eye.x, s.at.y - now.eye.y, s.at.z - now.eye.z);
            const float away = sqrtf(to.x * to.x + to.y * to.y + to.z * to.z);
            const float along = (to.x * ahead.x + to.y * ahead.y + to.z * ahead.z) / away;
            const float good =
                s.radius / away * (m_game.stars(s.kind) >= 2 ? 0.1f : 1.0f) * (along + 0.6f);
            if (away > 6.0f && away < 170.0f && good > most)
            {
                most = good;
                best = &s;
            }
        }
        if (best)
        {
            Pnt3f way(best->at.x - now.eye.x, best->at.y - now.eye.y, best->at.z - now.eye.z);
            way.normalize();
            lookAlong(way, 4.0f);
        }
        const PhotoGame::Shot shot = m_game.judge(eye(), subjects(), rock());
        if (shot.kind >= 0 && shot.points > m_game.best(shot.kind) + 25 && shot.middle > 0.8f &&
            m_flash > 0.7f)
            take();
    }
}

void PhotoPlay::layOut(ui::Gui &gui)
{
    if (!aims())
    {
        layOutAlbum(gui);
        return;
    }
    const int w = gui.width(), h = gui.height(), cx = w / 2;
    // the viewfinder's corners
    const int x0 = w / 7, y0 = h / 7, x1 = w - x0, y1 = h - y0;
    const ui::Color line = {255, 255, 255, 210};
    for (const int x : {x0, x1})
        for (const int y : {y0, y1})
        {
            gui.fill({x == x0 ? x : x - 18, y, 20, 2}, line);
            gui.fill({x, y == y0 ? y : y - 18, 2, 20}, line);
        }
    gui.fill({cx - 4, h / 2, 9, 1}, line);
    gui.fill({cx, h / 2 - 4, 1, 9}, line);
    // what a picture would be of
    const PhotoGame::Shot now = m_game.judge(eye(), subjects(), rock());
    if (now.kind >= 0 && m_flash > 0.6f)
    {
        const std::string name = PhotoGame::kinds()[static_cast<size_t>(now.kind)].name;
        gui.fill({cx - 44, y1 - 30, 88, 26}, kBack);
        gui.text(cx, y1 - 27, name, m_game.best(now.kind) == 0 ? ui::kYellow : ui::kWhite,
                 ui::Align::Center);
        stars(gui, cx - 16, y1 - 16, now.stars);
    }
    gui.fill({cx - 92, 4, 184, 26}, kBack);
    gui.text(cx - 86, 8, "Film " + std::to_string(m_game.film()),
             m_game.film() > 5 ? ui::kWhite : ui::Color{255, 150, 110, 255});
    gui.text(cx, 8, std::to_string(m_game.score()), ui::kYellow, ui::Align::Center);
    gui.text(cx + 86, 8,
             "Album " + std::to_string(m_game.found()) + "/" +
                 std::to_string(PhotoGame::kinds().size()),
             ui::kWhite, ui::Align::Right);
    gui.fill({cx - 86, 21, 172, 4}, {255, 255, 255, 60});
    gui.fill({cx - 86, 21, static_cast<int>(172.0f * m_game.part()), 4}, ui::kYellow);
    // the last picture
    if (m_game.sinceLast() < 2.2f)
    {
        const PhotoGame::Shot &shot = m_game.last();
        std::string text = "Nothing in it";
        if (shot.kind >= 0)
        {
            text = std::string(shot.first ? "New: " : "") +
                   PhotoGame::kinds()[static_cast<size_t>(shot.kind)].name + "  " +
                   std::to_string(shot.points);
            if (!shot.first)
                text += shot.better ? "  better!" : "  (you have a better one)";
            stars(gui, cx - 16, y0 + 24, shot.stars);
        }
        bigText(gui, cx, y0 + 4, text, 2, shot.kind >= 0 && shot.better ? ui::kYellow : ui::kWhite);
    }
    if (m_flash < 0.3f)
        gui.fill({0, 0, w, h},
                 {255, 255, 255, static_cast<unsigned char>(230.0f * (1.0f - m_flash / 0.3f))});
    if (m_game.seconds() < 8.0f)
        hint(gui, "Left click: take a picture   Right click: zoom in or out", 24);
}

void PhotoPlay::layOutAlbum(ui::Gui &gui)
{
    const std::vector<PhotoGame::Kind> &kinds = PhotoGame::kinds();
    const int rows = (static_cast<int>(kinds.size()) + 1) / 2, cx = gui.width() / 2;
    const int tall = 72 + 13 * rows;
    int y = (gui.height() - tall) / 2;
    gui.fill({cx - 150, y, 300, tall}, {0, 0, 0, 190});
    bigText(gui, cx, y + 6, "YOUR ALBUM", 2, ui::kYellow);
    gui.text(cx, y + 26,
             std::to_string(m_game.found()) + " of " + std::to_string(kinds.size()) + " found   " +
                 std::to_string(m_game.score()) + " points   Best " + std::to_string(m_best),
             ui::kWhite, ui::Align::Center);
    y += 40;
    for (int i = 0; i < static_cast<int>(kinds.size()); ++i)
    {
        const int x = cx + (i / rows == 0 ? -142 : 6), at = y + 13 * (i % rows);
        const bool have = m_game.best(i) > 0;
        gui.text(x, at + 1, have ? kinds[static_cast<size_t>(i)].name : "???",
                 have ? ui::kWhite : ui::kGrey);
        stars(gui, x + 62, at, m_game.stars(i));
        if (have)
            gui.text(x + 134, at + 1, std::to_string(m_game.best(i)), ui::kYellow,
                     ui::Align::Right);
    }
    y += 13 * rows + 5;
    if (gui.button({cx - 114, y, 112, 20}, "Again (Space)"))
        begin();
    else if (gui.button({cx + 2, y, 112, 20}, "Mini Games"))
        m_tw.menu.show(m_tw, GameMenu::Screen::Games);
}
