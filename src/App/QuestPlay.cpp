/************************************************************************
     File:        QuestPlay.cpp

     Comment:     See QuestPlay.h.

*************************************************************************/

#include "QuestPlay.h"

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
constexpr const char *kFile = "data/quest.txt";
constexpr float kAgain = 0.22f;   // seconds between shots with the button held
constexpr float kForkSign = 6.5f; // seconds before a fork it is asked for
constexpr float kResult = 1.6f;   // seconds in the station before the result
constexpr int kTires = 30;        // hearts the dragon has less after each fight it won
constexpr ui::Color kBack = {0, 0, 0, 150}, kFaint = {255, 255, 255, 60};
constexpr ui::Color kGold = {255, 214, 64, 255}, kGreen = {120, 235, 120, 255};
constexpr ui::Color kRed = {255, 96, 80, 255}, kPurple = {214, 90, 240, 255};
constexpr ui::Color kUnlit = {118, 118, 126, 170};

const char *signText(QuestCourse::Sign sign)
{
    switch (sign)
    {
    case QuestCourse::Sign::Bow:
        return "MORE TARGETS";
    case QuestCourse::Sign::Camera:
        return "A PHOTO";
    case QuestCourse::Sign::Speed:
        return "FASTER";
    case QuestCourse::Sign::Danger:
        break;
    }
    return "";
}

void stars(ui::Gui &gui, int x, int y, int count, int size = 1)
{
    for (int i = 0; i < 3; ++i)
        TrialPlay::star(gui, x + 11 * size * i, y, i < count ? kGold : kUnlit, size);
}

ui::Color faded(ui::Color colour, float part)
{
    const float a = (std::max)(0.0f, (std::min)(1.0f, part));
    colour.a = static_cast<unsigned char>(static_cast<float>(colour.a) * a);
    return colour;
}
} // namespace

QuestGame::Solid QuestPlay::rock() const
{
    return [this](const Pnt3f &at) { return solid(at); };
}

int QuestPlay::newest() const
{
    for (int i = 0; i < m_record.open(); ++i)
        if (m_record.stars[i] == 0)
            return i;
    return QuestCourse::kLast;
}

void QuestPlay::go(int stage, Screen screen)
{
    m_stage = stage;
    m_screen = screen;
    m_wanted = true;
    m_tw.games.enter(MiniGames::Kind::Quest); // (the world may be another one)
}

void QuestPlay::pick(int stage)
{
    m_stage = (std::max)(1, (std::min)(QuestCourse::kStages, stage)) - 1;
    m_screen = Screen::Ride;
    m_wanted = true;
    prepare();
}

void QuestPlay::prepare()
{
    if (!m_loaded)
        load();
    if (!m_wanted) // from the menu: the map, with what comes next
    {
        m_screen = Screen::Map;
        m_stage = newest();
    }
    m_wanted = false;
    m_chosen = m_stage;
    const QuestCourse::Course &course = QuestCourse::course(m_stage);
    SceneSettings &s = m_tw.settings;
    s.world = course.world;
    s.timeOfDay = course.hour;
    s.water = true;
    s.spline = TRACK_SPLINE_BSPLINE;
    s.arcLength = true;
    m_ways = 0;
    m_tw.m_Track.points = QuestCourse::points(m_stage, m_ways);
    m_tw.m_Track.trainU = course.from;
    m_wide = m_tw.trainView->cameras.fieldOfView();
    m_tw.setCamera(m_screen == Screen::Ride ? CameraView::Train : CameraView::World);
}

void QuestPlay::begin()
{
    QuestSound::hush();
    m_game.start(m_stage, m_seed++, rock(), m_stage == QuestCourse::kLast ? m_tired : 0);
    m_held = m_best = m_told = false;
    m_starsShown = 0;
    m_since = 0.0f;
    m_sincePress = m_flash = 1.0f;
    m_tw.trainView->cameras.headLook.reset();
    m_tw.trainView->cameras.setFieldOfView(m_wide);
    m_tw.settings.run = true;
    show();
}

void QuestPlay::stop()
{
    m_sound.update(-1.0);
    m_held = false;
}

void QuestPlay::playing(bool now)
{
    m_sound.update(now ? m_heard : -1.0);
}

void QuestPlay::show()
{
    CTrack &track = m_tw.m_Track;
    if (m_ways != m_game.ways())
    {
        m_ways = m_game.ways();
        track.points = QuestCourse::points(m_stage, m_ways);
    }
    SceneCameras &cameras = m_tw.trainView->cameras;
    if (m_screen == Screen::Ride)
    {
        track.trainU = m_game.parameter();
        m_tw.settings.timeOfDay = m_game.hour();
        // the faster, the wider: that is what makes a drop feel like one
        const float fast = (std::max)(0.0f, (std::min)(1.0f, (m_game.speed() - 26.0f) / 44.0f));
        cameras.setFieldOfView(m_wide + 13.0f * fast + 9.0f * m_game.boosted());
        TrainModel::setProps(m_game.boxes());
        return;
    }
    // From above, going round it, while the train goes for a ride
    const RidePath &path = m_game.path();
    track.trainU =
        path.parameter(path.distanceAt(QuestCourse::course(m_stage).from) + 34.0f * m_since);
    Pnt3f least = track.points.front().pos, most = least;
    for (const ControlPoint &p : track.points)
    {
        least = Pnt3f((std::min)(least.x, p.pos.x), (std::min)(least.y, p.pos.y),
                      (std::min)(least.z, p.pos.z));
        most = Pnt3f((std::max)(most.x, p.pos.x), (std::max)(most.y, p.pos.y),
                     (std::max)(most.z, p.pos.z));
    }
    const Pnt3f middle = (least + most) * 0.5f;
    const float wide = 0.62f * hypotf(most.x - least.x, most.z - least.z);
    const float turn = 0.6f + 0.05f * m_since;
    look(Pnt3f(middle.x + wide * sinf(turn), most.y + 0.5f * wide, middle.z + wide * cosf(turn)),
         Pnt3f(middle.x, (std::max)(0.0f, least.y), middle.z));
    if (m_screen == Screen::Ending)
    {
        // the sun goes on rising
        m_tw.settings.timeOfDay = (std::min)(8.0f, m_game.hour() + 0.15f * m_since);
        TrainModel::setProps(m_game.boxes());
    }
}

// What has happened is heard.
void QuestPlay::hear()
{
    for (const QuestGame::Event event : m_game.takeEvents())
    {
        QuestSound::play(event, m_heard, (std::max)(0, m_game.row() - 1));
        if (event == QuestGame::Event::Picture)
            m_flash = 0.0f;
    }
    QuestSound::Mood mood;
    if (m_screen == Screen::Ride && !m_game.over())
    {
        const RidePath::Place here = m_game.path().place(m_game.along());
        mood.tune = m_game.beaten() ? QuestSound::kMap : m_stage;
        mood.speed = (std::min)(1.0f, m_game.speed() / 74.0f);
        mood.chain =
            here.forward.y > 0.2f && m_game.speed() < QuestCourse::course(m_stage).slowest + 1.5f;
        mood.loud = m_game.dragonHere() || m_game.boosted() > 0.0f;
    }
    QuestSound::mood(mood);
}

void QuestPlay::finish()
{
    m_told = true;
    m_held = false;
    if (m_stage == QuestCourse::kLast)
        m_tired = m_game.beaten() ? 0 : m_tired + kTires;
    m_best = m_record.add(m_game);
    save();
}

void QuestPlay::advance(float seconds)
{
    m_heard += static_cast<double>(seconds);
    m_since += seconds;
    m_sincePress += seconds;
    m_flash += seconds;
    if (m_screen == Screen::Ending)
        m_game.advance(seconds, rock()); // (the fireworks)
    if (m_screen == Screen::Ride)
    {
        m_game.advance(seconds, rock());
        if (m_held && aims() && m_sincePress >= kAgain)
            press(true);
        if (m_game.over() && !m_told)
            finish();
        // the stars come one by one
        const float after = m_game.sinceOver() - kResult;
        if (m_starsShown < m_game.stars() &&
            after > 0.35f + 0.4f * static_cast<float>(m_starsShown))
            QuestSound::play(QuestGame::Event::RightWay, m_heard, m_starsShown++);
    }
    show();
    hear();
}

void QuestPlay::press(bool holding)
{
    const Sight from = sight();
    m_game.press(from.eye, from.forward, rock(), holding);
    m_sincePress = 0.0f;
}

void QuestPlay::next()
{
    if (m_game.stars() == 0)
        begin();
    else if (m_screen == Screen::Ending)
        go(m_stage, Screen::Map);
    else if (m_stage == QuestCourse::kLast)
    {
        // the same ride goes on, seen from above in the morning
        m_screen = Screen::Ending;
        m_since = 0.0f;
        m_tw.trainView->cameras.setFieldOfView(m_wide);
        m_tw.setCamera(CameraView::World);
    }
    else
        go(m_stage + 1, Screen::Ride);
}

bool QuestPlay::key(const InputEvent &e)
{
    const int way = wayOf(e);
    const bool down = e.type == InputType::KeyDown;
    if (m_screen == Screen::Map)
    {
        const int open = m_record.open();
        if (down && e.key >= '1' && e.key < '1' + open)
            go(e.key - '1', Screen::Ride);
        else if (down && (way == 1 || way == 3))
            m_chosen = (m_chosen + (way == 1 ? 1 : open - 1)) % open;
        else if (againKey(e))
            go(m_chosen, Screen::Ride);
        else
            return way >= 0;
        return true;
    }
    if (!aims())
    {
        if (!againKey(e) || (m_screen == Screen::Ride && m_game.sinceOver() < kResult))
            return false;
        next();
        return true;
    }
    if (e.key == ' ' && (down || e.type == InputType::KeyUp)) // the button, for a touchpad
    {
        if (down && !m_held && m_tw.settings.run)
            press(false);
        m_held = down;
        return true;
    }
    if (down && (way == 0 || way == 2) && m_tw.settings.run)
        m_game.steer(way == 0 ? 1 : 0);
    return way >= 0;
}

bool QuestPlay::mouse(const InputEvent &e)
{
    if (!aims() || !m_tw.settings.run)
        return false;
    if (e.type == InputType::Push && e.button == Mouse::Right)
    {
        const int fork = m_game.nextFork();
        if (fork >= 0)
            m_game.steer(1 - m_game.side(fork));
        return true;
    }
    if (e.button != Mouse::Left)
        return false;
    if (e.type == InputType::Push)
    {
        m_held = true;
        press(false);
        return true;
    }
    if (e.type == InputType::Release)
        m_held = false;
    return false;
}

void QuestPlay::demo(float seconds)
{
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        advance(kPiece);
        if (!aims())
            continue;
        m_game.pilot();
        const Sight now = sight();
        const Pnt3f ahead = m_game.path().place(m_game.along()).forward;
        Pnt3f way = ahead;
        const bool any = m_game.wish(now.eye, ahead, rock(), way);
        lookAlong(way, any ? 5.0f : 2.0f);
        const Sight then = sight();
        const QuestGame::Sighted on = m_game.sighted(then.eye, then.forward, rock());
        if (m_sincePress > 0.3f &&
            (on.shot() || (on.stars > 1 && on.stars > m_game.pictureStars(on.sight))))
            press(false);
    }
}

void QuestPlay::layOut(ui::Gui &gui)
{
    switch (m_screen)
    {
    case Screen::Map:
        layOutMap(gui);
        break;
    case Screen::Ride:
        layOutRide(gui);
        break;
    case Screen::Ending:
        layOutEnding(gui);
        break;
    }
}

void QuestPlay::layOutMap(ui::Gui &gui)
{
    constexpr int kWide = 236, kRow = 31;
    const int tall = 34 + kRow * QuestCourse::kStages + 26;
    const int x = gui.width() >= 440 ? 10 : (gui.width() - kWide) / 2;
    // (below the window's list of keys, if there is room)
    int y = (std::max)((std::min)(36, gui.height() - tall - 2), (gui.height() - tall) / 2);
    gui.fill({x, y, kWide, tall}, {0, 0, 0, 180});
    bigText(gui, x + kWide / 2, y + 5, "DRAGON EXPRESS", 2, kGold);
    gui.text(x + kWide / 2, y + 23, "The dragon wants the sun. Ride after it!", ui::kWhite,
             ui::Align::Center);
    y += 34;
    const int open = m_record.open();
    int wanted = -1;
    for (int i = 0; i < QuestCourse::kStages; ++i, y += kRow)
    {
        const ui::Rect r = {x + 4, y, kWide - 8, kRow - 2};
        const QuestCourse::Course &course = QuestCourse::course(i);
        const bool can = i < open;
        if (can && gui.isHovered(r))
            m_chosen = i;
        if (can && gui.area(r))
            wanted = i;
        const bool on = i == m_chosen;
        gui.fill(r, on ? ui::Color{70, 110, 190, 200} : ui::Color{255, 255, 255, 28});
        gui.text(r.x + 6, y + 5, std::to_string(i + 1) + "  " + course.name,
                 can ? ui::kWhite : ui::kGrey);
        if (!can)
        {
            gui.text(r.x + r.w - 6, y + 5, "locked", ui::kGrey, ui::Align::Right);
            continue;
        }
        stars(gui, r.x + r.w - 38, y + 4, m_record.stars[i]);
        // the album's pages: a name is lit once there is a picture
        int pen = r.x + 18;
        for (size_t k = 0; k < QuestCourse::kPages; ++k)
        {
            const char *const name = QuestCourse::name(course.sights[k].subject);
            const bool have = m_record.pictures[static_cast<size_t>(i) * QuestCourse::kPages + k];
            gui.text(pen, y + 17, name, have ? kGold : ui::Color{150, 150, 150, 255});
            pen += ui::PixelFont::textWidth(name) + 9;
        }
        if (m_record.best[i] > 0)
            gui.text(r.x + r.w - 6, y + 17, std::to_string(m_record.best[i]), ui::kGrey,
                     ui::Align::Right);
    }
    if (gui.button({x + 4, y + 1, 112, 20}, "Ride (Space)"))
        wanted = m_chosen;
    gui.text(x + kWide - 8, y + 2, std::to_string(m_record.allStars()) + " of 15 stars", kGold,
             ui::Align::Right);
    gui.text(x + kWide - 8, y + 13, std::to_string(m_record.pages()) + " of 15 photos", ui::kWhite,
             ui::Align::Right);
    if (wanted >= 0)
        go(wanted, Screen::Ride); // (last: this game is prepared anew)
}

void QuestPlay::layOutRide(ui::Gui &gui)
{
    const int cx = gui.width() / 2, w = gui.width(), h = gui.height();
    const float blow = m_game.sinceBlow();
    if (blow < 0.5f)
        gui.fill({0, 0, w, h}, faded({230, 40, 20, 130}, 1.0f - blow / 0.5f));
    if (m_flash < 0.22f)
        gui.fill({0, 0, w, h}, faded({255, 255, 255, 220}, 1.0f - m_flash / 0.22f));
    if (m_game.over() && m_game.sinceOver() > kResult)
    {
        layOutResult(gui);
        return;
    }
    // the newest first; an older one behind it is left out
    std::vector<ui::Rect> taken;
    const std::vector<QuestGame::Mark> &marks = m_game.marks();
    for (auto mark = marks.rbegin(); mark != marks.rend(); ++mark)
    {
        int x = 0, y = 0;
        const float age = m_game.seconds() - mark->since;
        if (!onScreen(gui, mark->at, x, y))
            continue;
        const ui::Rect r = {x - 28, y - 10 - static_cast<int>(26.0f * age), 56, 18};
        const bool covered = std::any_of(taken.begin(), taken.end(), [&r](const ui::Rect &o) {
            return r.x < o.x + o.w && o.x < r.x + r.w && r.y < o.y + o.h && o.y < r.y + r.h;
        });
        if (covered)
            continue;
        taken.push_back(r);
        bigText(gui, x, r.y, mark->text, 2, faded(ui::kYellow, 2.5f - 2.5f * age));
    }
    if (aims())
    {
        layOutAim(gui);
        layOutDragon(gui);
        layOutFork(gui);
        layOutHelp(gui);
    }
    layOutScore(gui);
    layOutPages(gui);
    const QuestGame::Say &said = m_game.said();
    const float age = m_game.seconds() - said.since;
    const bool title = m_game.seconds() < 3.4f; // the ride's name first
    if (title)
        bigText(gui, cx, h / 4 - 4, QuestCourse::course(m_stage).name, 3, kGold);
    if (age < (title ? 3.4f : 1.9f) && !said.text.empty())
    {
        const int size = ui::PixelFont::textWidth(said.text) * 2 + 20 > w || title ? 1 : 2;
        bigText(gui, cx, h / 4 + (title ? 26 : 0), said.text, size,
                faded(said.good || title ? ui::kWhite : kRed, (title ? 9.0f : 5.0f) - 2.6f * age));
    }
}

// The points, the way to the next star, the speed and what a hit is worth
void QuestPlay::layOutScore(ui::Gui &gui) const
{
    const int cx = gui.width() / 2, x = cx - 92;
    gui.fill({x, 4, 184, 38}, kBack);
    bigText(gui, cx, 8, std::to_string(m_game.score()), 2, ui::kWhite);
    gui.text(x + 6, 8, std::to_string(static_cast<int>(1.8f * m_game.speed())),
             m_game.boosted() > 0.0f ? ui::Color{120, 240, 255, 255} : ui::kWhite);
    gui.text(x + 6, 18, "km/h", ui::kGrey);
    const int times = m_game.times();
    gui.text(x + 178, 8, "x" + std::to_string(times), times > 1 ? kGreen : ui::kGrey,
             ui::Align::Right);
    gui.fill({x + 148, 20, 30, 3}, kFaint);
    gui.fill({x + 148, 20, static_cast<int>(30.0f * m_game.rowLeft()), 3}, kGreen);
    const QuestCourse::Course &course = QuestCourse::course(m_stage);
    const float whole = 1.12f * static_cast<float>(course.stars[1]);
    const float part = (std::min)(1.0f, static_cast<float>(m_game.score()) / whole);
    gui.fill({x + 6, 32, 172, 4}, kFaint);
    gui.fill({x + 6, 32, static_cast<int>(172.0f * part), 4}, kGold);
    for (const int need : course.stars)
        TrialPlay::star(gui, x + 2 + static_cast<int>(172.0f * static_cast<float>(need) / whole),
                        29, m_game.score() >= need ? kGold : ui::Color{190, 190, 196, 255}, 1);
    // how far it is to the station (the last ride goes on until it is won)
    if (m_stage != QuestCourse::kLast)
    {
        gui.fill({0, gui.height() - 3, gui.width(), 3}, kBack);
        gui.fill({0, gui.height() - 3,
                  static_cast<int>(static_cast<float>(gui.width()) * m_game.part()), 3},
                 kGreen);
    }
}

void QuestPlay::layOutPages(ui::Gui &gui) const
{
    const QuestCourse::Course &course = QuestCourse::course(m_stage);
    const int x = gui.width() - 118;
    gui.fill({x, 4, 114, 47}, kBack);
    gui.text(x + 5, 8, "Photos", ui::kGrey);
    for (int i = 0; i < QuestCourse::kPages; ++i)
    {
        const int got = m_game.pictureStars(i), y = 18 + 11 * i;
        gui.text(x + 5, y, QuestCourse::name(course.sights[static_cast<size_t>(i)].subject),
                 got > 0 ? kGold : ui::kWhite);
        stars(gui, x + 79, y - 1, got);
    }
}

void QuestPlay::layOutFork(ui::Gui &gui) const
{
    const int fork = m_game.nextFork();
    const float left = m_game.untilFork();
    if (fork < 0 || left > kForkSign || !m_game.fork(fork).shown)
        return;
    const QuestCourse::Fork &f = QuestCourse::course(m_stage).forks[static_cast<size_t>(fork)];
    const int cx = gui.width() / 2, y = gui.height() - 74, now = m_game.side(fork);
    for (int side = 0; side < 2; ++side)
    {
        const bool blocked = f.danger() && m_game.fork(fork).blocked == side, on = now == side;
        const ui::Rect r = {side == 0 ? cx - 110 : cx + 6, y, 104, 34};
        ui::Color face = {20, 20, 24, 170};
        if (on)
            face = blocked ? ui::Color{170, 40, 30, 220} : ui::Color{36, 130, 60, 220};
        gui.fill({r.x - 2, r.y - 2, r.w + 4, r.h + 4}, on ? ui::kWhite : kBack);
        gui.fill(r, face);
        const std::string name =
            f.danger() ? (blocked ? "BLOCKED!" : "CLEAR") : signText(side == 0 ? f.left : f.right);
        bigText(gui, r.x + (side == 0 ? 16 : r.w - 16), y + 9, side == 0 ? "A" : "D", 2,
                on ? ui::kWhite : kGold);
        gui.text(r.x + r.w / 2 + (side == 0 ? 12 : -12), y + 8, name,
                 blocked ? (on ? ui::kYellow : kRed) : ui::kWhite, ui::Align::Center);
        gui.text(r.x + r.w / 2 + (side == 0 ? 12 : -12), y + 20, on ? "going there" : "",
                 ui::kWhite, ui::Align::Center);
    }
    // what is left of the time to choose
    const int wide = static_cast<int>(220.0f * left / kForkSign);
    gui.fill({cx - 112, y + 39, 224, 5}, kBack);
    gui.fill({cx - wide / 2, y + 40, wide, 3}, left < 2.0f ? kRed : kGold);
}

void QuestPlay::layOutDragon(ui::Gui &gui) const
{
    if (!m_game.dragonHere())
        return;
    const int cx = gui.width() / 2;
    gui.fill({cx - 92, 46, 184, 20}, kBack);
    gui.text(cx - 88, 49, "The dragon", kPurple);
    gui.text(cx + 88, 49, std::to_string(static_cast<int>(ceilf(m_game.fightLeft()))) + " s",
             ui::kWhite, ui::Align::Right);
    gui.fill({cx - 88, 60, 176, 4}, kFaint);
    gui.fill({cx - 88, 60, 176 * m_game.hearts() / QuestGame::kDragonHearts, 4},
             m_game.open() ? kGold : kPurple);
    if (m_game.fireLeft() > 0.0f)
        gui.text(cx, 70, "FIRE ARROWS", {255, 160, 60, 255}, ui::Align::Center);
    // where it is, when it is out of the picture
    const Sight from = sight();
    const Pnt3f at = m_game.dragonAt();
    const Pnt3f to(at.x - from.eye.x, at.y - from.eye.y, at.z - from.eye.z);
    int x = 0, y = 0;
    const bool ahead = onScreen(gui, at, x, y);
    if (ahead && x > 12 && x < gui.width() - 12)
        return;
    // (to the right of where one looks: + in cross(forward, up))
    const bool right = to.z * from.forward.x - to.x * from.forward.z > 0.0f;
    const float swing = 3.0f * sinf(8.0f * m_game.seconds());
    bigText(gui, right ? gui.width() - 24 + static_cast<int>(swing) : 24 - static_cast<int>(swing),
            gui.height() / 2 - 12, right ? ">" : "<", 4, kPurple);
}

void QuestPlay::layOutAim(ui::Gui &gui) const
{
    const int cx = gui.width() / 2, cy = gui.height() / 2;
    const Sight from = sight();
    const QuestGame::Sighted on = m_game.sighted(from.eye, from.forward, rock());
    if (on.sight >= 0 && on.stars > m_game.pictureStars(on.sight))
    {
        // the viewfinder: as many stars as the picture would have now
        constexpr int kHalf = 34;
        const ui::Color line = on.stars == 3 ? kGold : ui::kWhite;
        for (const int sx : {-1, 1})
            for (const int sy : {-1, 1})
            {
                const int x = cx + sx * kHalf, y = cy + sy * (kHalf - 10);
                gui.fill({sx < 0 ? x : x - 12, y, 14, 2}, line);
                gui.fill({x, sy < 0 ? y : y - 12, 2, 14}, line);
            }
        gui.fill({cx - 1, cy - 1, 3, 3}, line);
        stars(gui, cx - 16, cy + kHalf - 4, on.stars);
        const size_t which = static_cast<size_t>(on.sight);
        gui.text(cx, cy - kHalf - 2,
                 std::string("Click: ") +
                     QuestCourse::name(QuestCourse::course(m_stage).sights[which].subject),
                 line, ui::Align::Center);
        return;
    }
    // the crosshair is yellow when a shot would hit
    const ui::Color colour =
        on.shot() ? ui::Color{255, 224, 60, 255} : ui::Color{255, 255, 255, 230};
    const int gap = m_sincePress < 0.12f ? 6 : (on.shot() ? 3 : 4);
    const ui::Rect bars[4] = {{cx - gap - 7, cy - 1, 7, 2},
                              {cx + gap, cy - 1, 7, 2},
                              {cx - 1, cy - gap - 7, 2, 7},
                              {cx - 1, cy + gap, 2, 7}};
    for (const ui::Rect &bar : bars)
        gui.fill({bar.x - 1, bar.y - 1, bar.w + 2, bar.h + 2}, {0, 0, 0, 150});
    for (const ui::Rect &bar : bars)
        gui.fill(bar, colour);
}

// One thing at a time, when it is there to be done
void QuestPlay::layOutHelp(ui::Gui &gui) const
{
    const float t = m_game.seconds();
    const int fork = m_game.nextFork();
    if (fork >= 0 && m_game.untilFork() < kForkSign && m_game.fork(fork).shown)
    {
        if (m_stage == 0 || m_stage == QuestCourse::kLast)
            hint(gui, "A or D sets the points: left or right", 24);
        return;
    }
    if (m_stage == QuestCourse::kLast && m_game.dragonHere())
    {
        if (t < 16.0f)
            hint(gui, "Hold the button on the dragon: twice as good when its throat glows", 24);
        else if (t < 24.0f)
            hint(gui, "Shoot its fireballs, too. Whatever you hit makes it weaker", 24);
        return;
    }
    if (m_stage != 0)
        return;
    if (m_game.hits() == 0)
        hint(gui,
             t < 4.0f ? "The train rides by itself. Move the mouse to look"
                      : "Click on the targets, or hold the button down",
             24);
    else if (m_game.pictureStars(0) + m_game.pictureStars(1) + m_game.pictureStars(2) == 0 &&
             t > 9.0f && t < 26.0f)
        hint(gui, "Click on the balloon, too: that takes its picture", 24);
}

void QuestPlay::layOutResult(ui::Gui &gui)
{
    const int got = m_game.stars(), cx = gui.width() / 2;
    const bool lost = got == 0;
    const QuestCourse::Course &course = QuestCourse::course(m_stage);
    const int tall = 146, top = (gui.height() - tall) / 2 + 12;
    gui.fill({cx - 126, top, 252, tall}, {0, 0, 0, 190});
    bigText(gui, cx, top + 7, lost ? "IT GOT AWAY" : course.name, 2, ui::kYellow);
    std::vector<std::string> lines;
    if (lost)
        lines = {"But it is tired now: the next fight is shorter.",
                 "Its throat glows before it spits. Hit it then!",
                 "The clear way at a fork gives fire arrows."};
    else
    {
        stars(gui, cx - 48, top + 26, (std::min)(m_starsShown, got), 3);
        int pages = 0;
        for (int i = 0; i < QuestCourse::kPages; ++i)
            pages += m_game.pictureStars(i) > 0 ? 1 : 0;
        lines.push_back((m_best ? "New best: " : "Score ") + std::to_string(m_game.score()) +
                        (m_best ? "" : "   Best " + std::to_string(m_record.best[m_stage])));
        lines.push_back(std::to_string(m_game.hits()) + " hits   " + std::to_string(pages) +
                        " of 3 photos   Top speed " +
                        std::to_string(static_cast<int>(1.8f * m_game.topSpeed())) + " km/h");
        lines.push_back(got == 3
                            ? "Every star there is!"
                            : "Next star at " + std::to_string(course.stars[got == 1 ? 0 : 1]) +
                                  ". Hits in a row count up to x5");
    }
    int y = top + (lost ? 40 : 62);
    for (const std::string &line : lines)
    {
        gui.text(cx, y, line, ui::kWhite, ui::Align::Center);
        y += 12;
    }
    const std::string on =
        lost ? "Again (Space)"
             : (m_stage == QuestCourse::kLast ? "See the dawn (Space)" : "Next (Space)");
    y = top + tall - 46;
    const bool onward = gui.button({cx - 120, y, 240, 20}, on);
    const bool again = !lost && gui.button({cx - 120, y + 22, 78, 20}, "Again");
    const bool map = gui.button({cx - 39, y + 22, 78, 20}, "Map");
    if (gui.button({cx + 42, y + 22, 78, 20}, "Mini Games"))
        m_tw.menu.show(m_tw, GameMenu::Screen::Games);
    // (last: these begin it anew)
    if (onward)
        next();
    else if (again)
        begin();
    else if (map)
        go(m_stage, Screen::Map);
}

void QuestPlay::layOutEnding(ui::Gui &gui)
{
    const int cx = gui.width() / 2, h = gui.height();
    static const char *const kLines[] = {"The dragon let go of the sun,",
                                         "and it is morning again.",
                                         "Thank you for riding the Dragon Express."};
    for (int i = 0; i < 3; ++i)
    {
        const float since = m_since - 0.8f - 1.6f * static_cast<float>(i);
        if (since > 0.0f)
            bigText(gui, cx, h / 4 + 15 * i - 24, kLines[i], 1, faded(ui::kWhite, since));
    }
    if (m_since < 5.4f)
        return;
    const int top = h - 104, all = m_record.allStars(), pages = m_record.pages();
    gui.fill({cx - 126, top, 252, 88}, {0, 0, 0, 170});
    TrialPlay::star(gui, cx - 108, top + 8, kGold, 2);
    gui.text(cx - 82, top + 13, std::to_string(all) + " of 15 stars", kGold);
    gui.text(cx + 112, top + 13, std::to_string(pages) + " of 15 photos", ui::kWhite,
             ui::Align::Right);
    int points = 0;
    for (const int best : m_record.best)
        points += best;
    gui.text(cx, top + 32, "All rides together: " + std::to_string(points) + " points", ui::kWhite,
             ui::Align::Center);
    gui.text(cx, top + 45,
             all == 15 && pages == 15 ? "There is nothing left to find. MASTER OF THE RAILS!"
                                      : "There is more to find: other ways, better pictures",
             all == 15 && pages == 15 ? kGold : ui::kGrey, ui::Align::Center);
    const bool map = gui.button({cx - 120, top + 62, 118, 20}, "Map (Space)");
    if (gui.button({cx + 2, top + 62, 118, 20}, "Mini Games"))
        m_tw.menu.show(m_tw, GameMenu::Screen::Games);
    if (map)
        next();
}

void QuestPlay::load()
{
    m_loaded = true;
    FILE *const file = m_tw.automated ? nullptr : openUtf8(kFile, "rb");
    if (!file)
        return;
    char part[2048];
    const size_t got = fread(part, 1, sizeof(part), file); // (it is far shorter)
    fclose(file);
    m_record.read(std::string(part, got));
}

void QuestPlay::save()
{
    if (m_tw.automated)
        return;
    const std::string text = m_record.write();
    std::error_code ignored;
    std::filesystem::create_directories(std::filesystem::u8path(kFile).parent_path(), ignored);
    FILE *const file = openUtf8(kFile, "wb");
    if (!file)
        return;
    fwrite(text.data(), 1, text.size(), file);
    fclose(file);
}
