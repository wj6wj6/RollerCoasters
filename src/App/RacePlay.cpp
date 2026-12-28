/************************************************************************
     File:        RacePlay.cpp

     Comment:     See RacePlay.h.

*************************************************************************/

#include "RacePlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"
#include "Utilities/Utf8File.H"

namespace
{
constexpr ui::Color kBack = {0, 0, 0, 150};
constexpr ui::Color kOrange = {255, 140, 50, 255}, kGreen = {120, 240, 130, 255};
constexpr ui::Color kRed = {255, 96, 78, 255}, kGold = {255, 214, 80, 255};
constexpr ui::Color kMedals[] = {
    {90, 90, 96, 255}, {214, 138, 76, 255}, {216, 222, 232, 255}, {255, 210, 70, 255}};
const char *const kNames[] = {"RED", "BLUE", "GREEN", "YELLOW"};
const char *const kPlaces[] = {"1st", "2nd", "3rd", "4th"};

ui::Color colourOf(int cart)
{
    const GameProps::Colour c = RaceScene::body(cart);
    const auto lighter = [](unsigned char v) {
        return static_cast<unsigned char>(v + (255 - v) / 3);
    };
    return {lighter(c.r), lighter(c.g), lighter(c.b), 255};
}

std::string timeText(float seconds)
{
    if (seconds <= 0.0f)
        return "--";
    char text[32];
    const int minutes = static_cast<int>(seconds / 60.0f);
    snprintf(text, sizeof(text), "%d:%05.2f", minutes,
             static_cast<double>(seconds - 60.0f * static_cast<float>(minutes)));
    return text;
}

Pnt3f mixed(const Pnt3f &a, const Pnt3f &b, float t)
{
    return Pnt3f(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

Pnt3f minus(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

Pnt3f crossed(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

float eased(float seconds, float rate)
{
    return seconds > 0.0f ? 1.0f - expf(-rate * seconds) : 1.0f;
}

// A round medal, 9 units across.
void medal(ui::Gui &gui, int x, int y, int which)
{
    const ui::Color c = kMedals[which];
    gui.fill({x + 2, y, 5, 9}, c);
    gui.fill({x, y + 2, 9, 5}, c);
    gui.fill({x + 1, y + 1, 7, 7}, c);
    if (which > 0)
        gui.fill({x + 3, y + 2, 1, 4}, {255, 255, 255, 170});
}
} // namespace

// --------------------------------------------------------------------------
// What is kept

void RacePlay::load()
{
    if (m_loaded)
        return;
    m_loaded = true;
    if (m_tw.automated) // (a check's pictures do not depend on it)
        return;
    if (FILE *const file = openUtf8(RaceRecords::kFile, "rb"))
    {
        std::string text;
        char piece[4096];
        for (size_t got = 0; (got = fread(piece, 1, sizeof(piece), file)) > 0;)
            text.append(piece, got);
        fclose(file);
        m_records.read(text);
    }
    m_saved = m_records.write();
    m_course = m_records.course;
}

void RacePlay::save()
{
    m_records.course = m_course;
    if (m_tw.automated || m_demo)
        return;
    const std::string text = m_records.write();
    if (text == m_saved)
        return;
    std::error_code ignored;
    std::filesystem::create_directories(std::filesystem::u8path(RaceRecords::kFile).parent_path(),
                                        ignored);
    FILE *const file = openUtf8(RaceRecords::kFile, "wb");
    if (!file)
        return;
    const bool whole = fwrite(text.data(), 1, text.size(), file) == text.size();
    if (fclose(file) == 0 && whole)
        m_saved = text;
}

// --------------------------------------------------------------------------
// From one stage to the next

void RacePlay::part(int which)
{
    m_part = which;
}

RaceTrack::Course RacePlay::courseOf(int which) const
{
    return which == kOwn ? RaceTrack::own(m_own, m_ownWorld, m_hour) : RaceTrack::course(which);
}

void RacePlay::prepare()
{
    m_own = m_tw.m_Track;
    m_mapped = -1;
    m_ownWorld = m_tw.settings.world;
    m_hour = m_tw.settings.timeOfDay;
    m_wide = m_view = m_tw.trainView->cameras.fieldOfView();
    load();
    clearRails();
    m_tw.setCamera(CameraView::World);
    m_stage = Stage::Choose;
    m_waiting = -1;
    m_inCup = false;
    if (m_part > 0)
    {
        m_demo = true;
        if (m_part <= kOwn + 1)
            m_course = m_part - 1;
        m_records.players = m_part == 8 ? 2 : 1;
        m_records.level = 1;
        if (m_part != 7)
            m_tw.settings.world = courseOf(m_course).world;
    }
}

void RacePlay::begin()
{
    m_tw.settings.run = true;
    hideTrain();
    if (m_part == 0 || m_part == 7)
        choose();
    else
    {
        if (m_part == 9)
        {
            m_inCup = true;
            m_cup.start();
        }
        race(m_course);
    }
}

void RacePlay::stop()
{
    m_sound.update(-1.0);
    m_part = 0;
    m_demo = false;
    save();
}

// The first screen: the course chosen goes on behind it, the carts by
// themselves, if it is on the island that is there already.
void RacePlay::choose()
{
    m_stage = Stage::Choose;
    m_inCup = false;
    m_waiting = -1;
    letGo();
    RaceTrack::Course course = courseOf(m_course);
    m_track.build(course);
    if (m_track.empty()) // (a track of the player's own, much too short: the panel says so)
        course = RaceTrack::course(0);
    if (course.world != m_tw.settings.world)
    {
        if (m_tw.settings.world != WorldKind::Flat)
        {
            m_tw.settings.world = WorldKind::Flat;
            m_tw.trainView->frameShowsScene = false;
        }
        if (course.world != WorldKind::Flat)
            course = RaceTrack::course(0);
    }
    m_track.build(course);
    m_tw.settings.timeOfDay = course.hour;
    RaceGame::Rules rules;
    rules.seed = ++m_seed;
    m_game.start(m_track, rules);
    m_game.demo();
    m_scene.build(m_track, RaceGame::kCarts, [this](const Pnt3f &at) { return solid(at); });
    show(0.0f);
}

void RacePlay::race(int course)
{
    m_course = course;
    save();
    const RaceTrack::Course next = courseOf(course);
    if (next.points.size() < 4)
        return;
    m_waiting = course;
    m_stage = Stage::Race;
    if (m_tw.settings.world != next.world)
    {
        // (its loading screen comes first; startRace() once it is there)
        m_tw.settings.world = next.world;
        m_tw.trainView->frameShowsScene = false;
        m_tw.damageMe();
        return;
    }
    startRace();
}

void RacePlay::startRace()
{
    m_waiting = -1;
    m_track.build(courseOf(m_course));
    if (m_track.empty()) // (a track of the player's own, much too short)
    {
        m_course = 0;
        choose();
        return;
    }
    m_tw.settings.timeOfDay = m_track.is().hour;
    m_tw.settings.run = true;
    RaceGame::Rules rules;
    rules.level = static_cast<RaceGame::Level>(m_records.level);
    if (m_inCup && rules.level == RaceGame::Level::Alone)
        rules.level = RaceGame::Level::Normal;
    rules.players = m_records.players;
    rules.seed = ++m_seed;
    m_game.start(m_track, rules);
    m_game.demo(m_demo);
    m_scene.build(m_track, m_game.carts(), [this](const Pnt3f &at) { return solid(at); });
    m_ghost.clear();
    m_before = -1.0f;
    if (m_course < RaceTrack::kCourses)
    {
        const RaceRecords::Best &best = m_records.best[static_cast<size_t>(m_course)];
        m_ghost = best.way;
        m_before = best.time;
    }
    m_counted = m_record = false;
    m_medal = 0;
    m_medalBefore = RaceRecords::medal(m_track.is(), m_before);
    m_stage = Stage::Race;
    m_last = RaceGame::Cart();
    m_lastCount = 9;
    m_back = 34.0f; // (the camera comes nearer while it counts)
    m_apart = 0.0f;
    letGo();
    show(0.0f);
}

// A race is over: what it was worth.
void RacePlay::finished()
{
    m_counted = true;
    m_stage = Stage::Table;
    letGo();
    for (int i = 0; i < humans(); ++i)
    {
        const float time = m_game.time(i);
        if (m_course >= RaceTrack::kCourses)
            continue;
        m_medal = (std::max)(m_medal, RaceRecords::medal(m_track.is(), time));
        m_record =
            RaceRecords::beat(m_records.best[static_cast<size_t>(m_course)], time, m_game.way(i)) ||
            m_record;
    }
    if (m_inCup)
    {
        m_cup.count(m_game);
        if (m_cup.over())
        {
            int place = m_cup.place(0);
            if (humans() > 1)
                place = (std::min)(place, m_cup.place(1));
            int &best = m_records.cup[static_cast<size_t>(
                (std::min)(RaceGame::kLevels - 1, static_cast<int>(m_game.rules().level)))];
            best = best == 0 ? place : (std::min)(best, place);
        }
    }
    save();
}

void RacePlay::next()
{
    if (!m_inCup)
        race(m_course);
    else if (m_stage == Stage::Table && m_cup.over())
        m_stage = Stage::Steps;
    else if (m_stage == Stage::Steps)
        choose();
    else
        race(m_cup.race());
}

// --------------------------------------------------------------------------
// While it runs

void RacePlay::ringBells()
{
    const RaceGame::Cart &c = m_game.cart(0);
    if (m_quiet || m_stage == Stage::Choose)
    {
        m_last = c;
        return;
    }
    const float clock = m_game.clock();
    const int count = clock < 0.0f ? static_cast<int>(ceilf(-clock)) : 0;
    if (count != m_lastCount)
        RaceSound::ring(count > 0 ? RaceSound::Bell::Count : RaceSound::Bell::Go);
    m_lastCount = count;
    if (c.newsAt != m_last.newsAt)
    {
        if (c.news == RaceGame::News::Off)
            RaceSound::ring(RaceSound::Bell::Crash);
        else
            RaceSound::ring(c.news == RaceGame::News::Good ? RaceSound::Bell::Good
                                                           : RaceSound::Bell::Perfect);
    }
    if (c.finish >= 0.0f && m_last.finish < 0.0f)
        RaceSound::ring(m_game.place(0) <= 2 ? RaceSound::Bell::Won : RaceSound::Bell::Lost);
    m_last = c;
}

void RacePlay::play(float seconds)
{
    m_time += seconds;
    m_game.advance(seconds);
    if (m_stage == Stage::Choose && m_game.over())
    {
        RaceGame::Rules rules;
        rules.seed = ++m_seed;
        m_game.start(m_track, rules);
        m_game.demo();
    }
    if (m_stage == Stage::Race && !m_counted && m_game.over())
        finished();
}

void RacePlay::advance(float seconds)
{
    if (m_waiting >= 0)
    {
        startRace();
        return;
    }
    play(seconds);
    ringBells();
    show(seconds);
}

void RacePlay::playing(bool now)
{
    m_quiet = !now;
    if (!now)
    {
        m_sound.update(-1.0);
        return;
    }
    const RaceGame::Cart &c = m_game.cart(0);
    RaceSound::State state;
    state.riding = m_stage != Stage::Choose && m_game.clock() > 0.0f && c.out < 0.0f;
    state.speed = c.speed;
    state.slope = m_track.slope(c.distance);
    state.strain = c.held ? c.strain : 0.0f;
    state.charge = c.held ? 0.0f : c.charge;
    state.turbo = c.held ? c.turbo : 0.0f;
    RaceSound::set(state);
    m_soundAt = static_cast<double>(m_time);
    m_sound.update(m_soundAt);
}

void RacePlay::letGo()
{
    m_held[0] = m_held[1] = false;
    m_game.letGo();
}

bool RacePlay::key(const InputEvent &e)
{
    const bool down = e.type == InputType::KeyDown;
    if (!down && e.type != InputType::KeyUp)
        return false;
    int player = -1;
    const bool two = m_stage != Stage::Choose && humans() > 1;
    if (e.key == 'a' || e.key == 'A')
        player = 0;
    else if (two && (e.key == 'l' || e.key == 'L'))
        player = 1;
    else if (!two && (e.key == ' ' || e.key == 'w' || e.key == 'W' || e.key == Key::Up))
        player = 0;
    const bool pressed = down && (player < 0 || !m_held[player]);
    if (player >= 0)
        m_held[player] = down;
    if (m_stage == Stage::Race && m_waiting < 0)
    {
        if (player >= 0)
        {
            // (stopped with P, a key goes on)
            if (pressed && !m_tw.settings.run)
                m_tw.settings.run = true;
            m_game.hold(player, down);
            return true;
        }
        if (down && (e.key == 'c' || e.key == 'C'))
        {
            m_aboard = !m_aboard;
            return true;
        }
        if (down && !m_inCup && (e.key == 'r' || e.key == 'R'))
        {
            startRace();
            return true;
        }
        return false;
    }
    if (m_waiting >= 0 || !down)
        return player >= 0;
    // on the other screens: Space or Enter goes on, once it was let go
    const bool enter = e.key == Key::Enter || e.key == Key::KeypadEnter;
    if ((enter || (e.key == ' ' && pressed)) &&
        (m_stage == Stage::Choose || m_game.sinceOver() > 0.8f))
    {
        if (m_stage == Stage::Choose)
            race(m_course);
        else
            next();
        return true;
    }
    return player >= 0;
}

bool RacePlay::mouse(const InputEvent &e)
{
    if (e.button != Mouse::Left || (e.type != InputType::Push && e.type != InputType::Release))
        return m_stage == Stage::Race &&
               (e.type == InputType::Drag || e.type == InputType::Wheel); // (the camera is ours)
    if (m_stage != Stage::Race || m_waiting >= 0 || humans() > 1)
        return true;
    m_game.hold(0, e.type == InputType::Push);
    return true;
}

void RacePlay::demo(float seconds)
{
    if (m_waiting >= 0)
        startRace();
    m_demo = true;
    m_game.demo();
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
    {
        play(kPiece);
        if (m_part == 9 && m_stage == Stage::Table)
        {
            // straight to the end of the cup
            while (!m_cup.over())
                m_cup.count(m_game);
            m_stage = Stage::Steps;
        }
        aim(kPiece);
    }
    show(kPiece);
}

// --------------------------------------------------------------------------
// The picture

// The World camera as a place and three directions: it may lean and stand on
// its head, as a coaster does.
void RacePlay::pose(const Pnt3f &eye, const Pnt3f &forward, const Pnt3f &up)
{
    m_eye = eye;
    m_forward = forward;
    m_forward.normalize();
    Pnt3f right = crossed(m_forward, up);
    right.normalize();
    const Pnt3f high = crossed(right, m_forward);
    // the turn that takes the camera's own directions to these
    const float m[3][3] = {{right.x, high.x, -m_forward.x},
                           {right.y, high.y, -m_forward.y},
                           {right.z, high.z, -m_forward.z}};
    float q[4]; // x y z w
    const float trace = m[0][0] + m[1][1] + m[2][2];
    if (trace > 0.0f)
    {
        const float s = 2.0f * sqrtf(trace + 1.0f);
        q[3] = 0.25f * s;
        q[0] = (m[2][1] - m[1][2]) / s;
        q[1] = (m[0][2] - m[2][0]) / s;
        q[2] = (m[1][0] - m[0][1]) / s;
    }
    else
    {
        const int i = m[0][0] > m[1][1] ? (m[0][0] > m[2][2] ? 0 : 2) : (m[1][1] > m[2][2] ? 1 : 2);
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        const float s = 2.0f * sqrtf((std::max)(1e-6f, 1.0f + m[i][i] - m[j][j] - m[k][k]));
        q[i] = 0.25f * s;
        q[3] = (m[k][j] - m[j][k]) / s;
        q[j] = (m[j][i] + m[i][j]) / s;
        q[k] = (m[k][i] + m[i][k]) / s;
    }
    if (m_tw.settings.camera != CameraView::World)
        return;
    ArcBallCam &ball = m_tw.trainView->cameras.arcball;
    ArcBallCam::Place place = ball.place();
    // (the ball turns the world, not the camera)
    place.turn = Quat(-q[0], -q[1], -q[2], q[3]);
    place.eye[0] = place.eye[1] = place.eye[2] = 0.0f;
    place.target[0] = eye.x;
    place.target[1] = eye.y;
    place.target[2] = eye.z;
    place.aimed = true;
    ball.comeBack(place);
}

// Behind the first player's cart, over the way without its loops: from there
// a loop is seen from outside, the cart going round it.
void RacePlay::aimBehind(float seconds)
{
    const RaceGame::Cart &c = m_game.cart(0);
    const RaceTrack::Place here = m_track.place(c.distance);
    // at rest further away; the turbo leaves it behind
    const float wanted =
        m_game.clock() < -0.6f ? 22.0f : (c.turbo > 0.0f && c.held ? 18.0f : 14.0f);
    m_back += (wanted + 26.0f * here.loop - m_back) * eased(seconds, 3.0f);
    const RaceTrack::Place back = m_track.place(c.distance - m_back);
    const RaceTrack::Place ahead = m_track.place(c.distance + 22.0f);
    const float lane = m_game.lane(0);
    const auto over = [](const Pnt3f &at, const RaceTrack::Place &p, float side, float high,
                         const Pnt3f &up) {
        return Pnt3f(at.x + p.side.x * side + up.x * high, at.y + p.side.y * side + up.y * high,
                     at.z + p.side.z * side + up.z * high);
    };
    const Pnt3f upright(0.0f, 1.0f, 0.0f);
    Pnt3f eye = over(back.calm, back, 0.7f * lane, 7.4f, upright);
    Pnt3f to = over(ahead.calm, ahead, 0.5f * lane, 0.0f, upright);
    const Pnt3f cart = m_game.frame(0).point(0.0f, 2.0f, 0.0f);
    to = mixed(to, cart, 0.85f * here.loop);
    // it leans a little with the rails, and rolls over with them
    Pnt3f up = mixed(upright, here.up, 0.4f * (1.0f - here.loop));
    if (here.twist > 0.0f)
    {
        const RaceTrack::Place half = m_track.place(c.distance - 0.5f * m_back);
        eye = mixed(eye, over(back.at, back, 0.7f * lane, 7.4f, back.up), here.twist);
        to = mixed(to, over(ahead.at, ahead, 0.5f * lane, 0.0f, ahead.up), here.twist);
        up = mixed(up, half.up, here.twist);
    }
    pose(eye, minus(to, eye), up);
}

void RacePlay::aimAboard()
{
    const GameProps::Frame f = m_game.frame(0);
    const Pnt3f eye = f.point(0.0f, 4.0f, -1.5f);
    const RaceTrack::Place ahead = m_track.place(m_game.cart(0).distance + 13.0f);
    const float lane = m_game.lane(0);
    const Pnt3f to(ahead.at.x + ahead.side.x * lane + ahead.up.x * 3.4f,
                   ahead.at.y + ahead.side.y * lane + ahead.up.y * 3.4f,
                   ahead.at.z + ahead.side.z * lane + ahead.up.z * 3.4f);
    pose(eye, minus(to, eye), f.up);
}

// Both players in one picture: from the side and above, as far away as they
// are apart. Under the Grand Tour's roofs it follows the one behind instead.
void RacePlay::aimBoth(float seconds)
{
    const float a = m_game.cart(0).distance, b = m_game.cart(1).distance;
    const float slow = eased(seconds, 2.4f);
    m_apart += (fabsf(a - b) - m_apart) * slow;
    const bool roofs = m_track.is().world == WorldKind::GrandTour;
    if (roofs)
    {
        const float last = (std::min)(a, b);
        const RaceTrack::Place back = m_track.place(last - 15.0f - 0.1f * m_apart);
        const RaceTrack::Place ahead = m_track.place(last + 20.0f + 0.4f * m_apart);
        const Pnt3f eye(back.calm.x, back.calm.y + 7.2f, back.calm.z);
        pose(eye, Pnt3f(ahead.calm.x - eye.x, ahead.calm.y + 1.5f - eye.y, ahead.calm.z - eye.z),
             Pnt3f(0.0f, 1.0f, 0.0f));
        return;
    }
    const RaceTrack::Place here = m_track.place(0.5f * (a + b));
    // (a little ahead of them: that is where they have to look)
    const RaceTrack::Place soon = m_track.place(0.5f * (a + b) + 26.0f);
    const Pnt3f middle = mixed(mixed(m_game.frame(0).at, m_game.frame(1).at, 0.5f), soon.calm,
                               0.45f * (1.0f - here.loop));
    m_middle = seconds > 0.0f ? mixed(m_middle, middle, eased(seconds, 5.0f)) : middle;
    const float away = 48.0f + 0.75f * (std::min)(190.0f, m_apart);
    const bool canyon = m_track.is().world == WorldKind::Canyon;
    const float high = canyon ? 0.93f : 0.62f, flat = sqrtf(1.0f - high * high);
    const Pnt3f eye(m_middle.x + away * flat * 0.35f, m_middle.y + away * high,
                    m_middle.z + away * flat * 0.94f);
    pose(eye, minus(m_middle, eye), Pnt3f(0.0f, 1.0f, 0.0f));
}

void RacePlay::aim(float seconds)
{
    float wide = m_wide;
    const RaceGame::Cart &c = m_game.cart(0);
    if (m_stage == Stage::Choose)
    {
        // once round the whole course, slowly
        const float turn = 0.07f * m_time + 0.6f;
        const bool sea =
            m_track.is().look == RaceTrack::Look::Sea || m_track.is().look == RaceTrack::Look::Neon;
        const Pnt3f middle(sea ? GameProps::kRingX : 0.0f, 14.0f, sea ? GameProps::kRingZ : 0.0f);
        const Pnt3f eye(middle.x + 285.0f * sinf(turn), 130.0f, middle.z + 285.0f * cosf(turn));
        pose(eye, minus(middle, eye), Pnt3f(0.0f, 1.0f, 0.0f));
    }
    else if (m_stage == Stage::Steps)
    {
        const float at = m_track.raceLength() < m_track.length() ? m_track.raceLength() : 0.0f;
        const RaceTrack::Place near1 = m_track.place(at + 4.0f + 1.5f * sinf(0.5f * m_time));
        const Pnt3f to = m_track.place(at + 24.0f).at;
        const Pnt3f eye(near1.at.x + 3.0f * sinf(0.3f * m_time) * near1.side.x, near1.at.y + 7.0f,
                        near1.at.z + 3.0f * sinf(0.3f * m_time) * near1.side.z);
        pose(eye, Pnt3f(to.x - eye.x, to.y + 5.0f - eye.y, to.z - eye.z), Pnt3f(0.0f, 1.0f, 0.0f));
    }
    else if (humans() > 1)
        aimBoth(seconds);
    else
    {
        if (m_aboard && c.out < 0.0f && c.finish < 0.0f)
            aimAboard();
        else
            aimBehind(seconds);
        // the faster, the wider
        wide += (std::max)(0.0f, c.speed - 45.0f) * 0.26f;
        if (c.turbo > 0.0f && c.held)
            wide += 7.0f;
    }
    m_view += ((std::min)(105.0f, wide) - m_view) * eased(seconds, 4.0f);
    m_tw.trainView->cameras.setFieldOfView(m_view);
}

void RacePlay::show(float seconds)
{
    aim(seconds);
    RaceScene::View view;
    view.eye = m_eye;
    view.forward = m_forward;
    view.time = m_time;
    const bool alone = m_stage != Stage::Choose && humans() == 1;
    if (m_aboard && alone && m_stage == Stage::Race && m_game.cart(0).out < 0.0f &&
        m_game.cart(0).finish < 0.0f)
        view.hide = 0;
    if (alone && !m_ghost.empty())
        view.ghost = &m_ghost;
    std::vector<TrainModel::Prop> boxes = m_scene.boxes(m_game, view);
    if (m_stage == Stage::Steps)
    {
        int first[3] = {-1, -1, -1};
        for (int i = 0; i < RaceGame::kCarts; ++i)
            if (m_cup.place(i) <= 3)
                first[m_cup.place(i) - 1] = i;
        m_scene.podium(boxes, m_track, first, m_time);
    }
    TrainModel::setProps(std::move(boxes));
}

// --------------------------------------------------------------------------
// The screens

// A map of the course and what there is to say about it.
void RacePlay::layOutCourse(ui::Gui &gui, int x, int y, int wide)
{
    const RaceTrack::Course course = courseOf(m_course);
    if (m_mapped != m_course) // (only worked out again when another one is chosen)
    {
        m_map.build(course);
        m_mapped = m_course;
    }
    const RaceTrack &map = m_map;
    gui.fill({x, y, wide, 156}, kBack);
    gui.text(x + wide / 2, y + 6, course.name, ui::kYellow, ui::Align::Center);
    if (map.empty())
    {
        gui.text(x + wide / 2, y + 60, "Too short to race on", ui::kGrey, ui::Align::Center);
        return;
    }
    const float whole = (std::min)(map.length(), map.raceLength());
    float low[2] = {1e9f, 1e9f}, high[2] = {-1e9f, -1e9f};
    for (float at = 0.0f; at < whole; at += 8.0f)
    {
        const Pnt3f p = map.place(at).at;
        low[0] = (std::min)(low[0], p.x);
        high[0] = (std::max)(high[0], p.x);
        low[1] = (std::min)(low[1], p.z);
        high[1] = (std::max)(high[1], p.z);
    }
    constexpr int kMap = 78;
    // (a track of one's own may go straight up and down: nearly a point from above)
    const float size = kMap / (std::max)({8.0f, high[0] - low[0], high[1] - low[1]});
    const float mx = static_cast<float>(x + wide / 2) - 0.5f * size * (low[0] + high[0]);
    const float my = static_cast<float>(y + 20 + kMap / 2) - 0.5f * size * (low[1] + high[1]);
    for (int pass = 0; pass < 2; ++pass)
        for (float at = 0.0f; at < whole; at += 1.0f / size)
        {
            const Pnt3f p = map.place(at).at;
            const int px = static_cast<int>(mx + size * p.x),
                      py = static_cast<int>(my + size * p.z);
            if (pass == 0)
                gui.fill({px, py + 1, 3, 3}, {0, 0, 0, 160});
            else
                gui.fill({px, py, 2, 2},
                         map.zoneAt(at) >= 0 ? kOrange : ui::Color{226, 232, 240, 255});
        }
    const Pnt3f line = map.place(0.0f).at;
    gui.fill(
        {static_cast<int>(mx + size * line.x) - 1, static_cast<int>(my + size * line.z) - 1, 4, 4},
        kGreen);
    gui.text(x + wide / 2, y + 103, course.about, ui::kWhite, ui::Align::Center);
    char text[64];
    snprintf(text, sizeof(text), "%d %s, %d up and down", map.is().laps,
             map.is().laps == 1 ? "lap" : "laps", static_cast<int>(map.highest() - map.lowest()));
    gui.text(x + wide / 2, y + 115, text, ui::kGrey, ui::Align::Center);
    if (m_course >= RaceTrack::kCourses)
        return;
    const float best = m_records.best[static_cast<size_t>(m_course)].time;
    gui.text(x + wide / 2, y + 127, "Your best " + timeText(best), kGreen, ui::Align::Center);
    for (int i = 0; i < 3; ++i)
    {
        const int mx1 = x + wide / 2 - 84 + 58 * i;
        medal(gui, mx1, y + 140, 3 - i);
        gui.text(mx1 + 12, y + 141, timeText(course.medals[i]), ui::kGrey);
    }
}

void RacePlay::layOutChoose(ui::Gui &gui)
{
    const int cx = gui.width() / 2, wide = (std::min)(192, gui.width() / 2 - 10);
    const int top = (std::max)(24, gui.height() / 2 - 104);
    bigText(gui, cx, top - 18, "COASTER RACE", 2, ui::kYellow);
    const int left = cx - wide - 4;
    int y = top + 6;
    const int before = m_course;
    for (int i = 0; i <= RaceTrack::kCourses; ++i)
    {
        const ui::Rect r = {left, y, wide, 19};
        const RaceTrack::Course course = courseOf(i);
        const bool can = i < kOwn || course.points.size() >= 4;
        if (gui.button(r, course.name, can, i == m_course ? ui::kYellow : ui::kWhite))
            m_course = i;
        if (i == m_course)
            gui.fill({r.x, r.y, 3, r.h}, ui::kYellow);
        if (i < kOwn)
            medal(gui, r.x + wide - 15, r.y + 5,
                  RaceRecords::medal(course, m_records.best[static_cast<size_t>(i)].time));
        y += 21;
    }
    static const std::vector<std::string> levels = {"Easy", "Normal", "Hard", "None, time trial"};
    static const std::vector<std::string> players = {"1", "2, on one keyboard"};
    int people = m_records.players - 1;
    gui.cycle({left, y + 3, wide, 19}, "Rivals", levels, m_records.level);
    if (gui.cycle({left, y + 24, wide, 19}, "Players", players, people))
        m_records.players = people + 1;
    layOutCourse(gui, cx + 4, top + 6, wide);
    const int cup = m_records.level < RaceGame::kLevels
                        ? m_records.cup[static_cast<size_t>(m_records.level)]
                        : 0;
    if (gui.button({cx + 4, y + 30, wide / 2 - 2, 22}, "Race (Enter)"))
    {
        race(m_course);
        return;
    }
    if (gui.button({cx + 4 + wide / 2 + 2, y + 30, wide / 2 - 2, 22}, "Cup: 5 races",
                   m_records.level < RaceGame::kLevels, kGold))
    {
        m_inCup = true;
        m_cup.start();
        race(0);
        return;
    }
    if (cup > 0 && cup <= RaceGame::kCarts)
        gui.text(cx + 4 + wide, y + 54, std::string("Best cup: ") + kPlaces[cup - 1], kGold,
                 ui::Align::Right);
    const bool two = m_records.players == 2;
    hint(gui,
         two ? "Red holds A, Blue holds L: speed. Orange rails: let go"
             : "Hold Space for speed. Let go on orange rails, press again after them",
         18);
    if (before != m_course)
        choose();
}

// The lap from the side: hills, orange, and where everybody is.
void RacePlay::layOutProfile(ui::Gui &gui) const
{
    const int wide = (std::min)(210, gui.width() - 200), x = (gui.width() - wide) / 2;
    constexpr int kHigh = 22;
    gui.fill({x - 4, 3, wide + 8, kHigh + 12}, kBack);
    const float whole = (std::min)(m_track.length(), m_track.raceLength());
    const float tall = (std::max)(30.0f, m_track.highest() - m_track.lowest());
    const auto yOf = [&](float at) {
        return 7 + kHigh -
               static_cast<int>((m_track.place(at).at.y - m_track.lowest()) / tall * kHigh);
    };
    for (int i = 0; i < wide; ++i)
    {
        const float at = whole * static_cast<float>(i) / static_cast<float>(wide);
        const int y = yOf(at);
        gui.fill({x + i, y, 1, 9 + kHigh - y + 2}, {255, 255, 255, 40});
        gui.fill({x + i, y, 1, 2},
                 m_track.zoneAt(at) >= 0 ? kOrange : ui::Color{226, 232, 240, 255});
    }
    const auto dot = [&](float distance, const ui::Color &colour, int size) {
        const float at = (std::min)(distance, m_track.raceLength());
        const float in = at >= m_track.raceLength() ? whole : fmodf(at, whole);
        gui.fill({x + static_cast<int>(in / whole * static_cast<float>(wide)) - size / 2,
                  yOf(in) - size + 1, size, size},
                 colour);
    };
    if (humans() == 1 && !m_ghost.empty() && m_game.clock() > 0.0f)
    {
        const float along = RaceGame::along(m_ghost, m_game.clock());
        if (along >= 0.0f)
            dot(along, {200, 240, 255, 170}, 4);
    }
    for (int i = m_game.carts() - 1; i >= 0; --i)
        dot(m_game.cart(i).distance, colourOf(i), i < humans() ? 6 : 4);
}

// What a player has to do now, and how much turbo there is.
void RacePlay::layOutPlayer(ui::Gui &gui, int player) const
{
    const RaceGame::Cart &c = m_game.cart(player);
    const bool two = humans() > 1;
    const int cx = !two ? gui.width() / 2 : gui.width() / 2 + (player == 0 ? -84 : 84);
    const int y = gui.height() - 30;
    const int wide = two ? 140 : 180;
    gui.fill({cx - wide / 2 - 4, y - 4, wide + 8, 34}, kBack);
    const bool orange = m_track.zoneAt(c.distance) >= 0;
    const float clock = m_game.clock(), sinceNews = clock - c.newsAt;
    const std::string key = two ? (player == 0 ? "A" : "L") : "SPACE";
    std::string text;
    ui::Color colour = ui::kWhite;
    if (clock < 0.0f)
        text = "Press " + key + " on GO!";
    else if (c.finish >= 0.0f)
    {
        text = std::string(kPlaces[m_game.place(player) - 1]) + "  " + timeText(c.finish);
        colour = kGold;
    }
    else if (c.out >= 0.0f)
    {
        text = "OFF THE RAILS!";
        colour = kRed;
    }
    else if (orange && c.held)
    {
        text = "LET GO!";
        colour = c.strain > 1.0f && fmodf(m_time, 0.2f) < 0.1f ? ui::kWhite : kOrange;
    }
    else if (orange)
    {
        text = c.charge >= 0.97f ? "Turbo full. Wait for green" : "Turbo loading...";
        colour = c.charge >= 0.97f ? kGold : ui::Color{130, 200, 255, 255};
    }
    else if (!c.held)
    {
        text = c.charge > 0.2f ? "NOW! " + key : "Hold " + key;
        colour = kGreen;
    }
    else if (sinceNews < 1.1f && c.news == RaceGame::News::Perfect)
    {
        text = "PERFECT TURBO!";
        colour = kGold;
    }
    else if (sinceNews < 1.1f && c.news == RaceGame::News::Start)
    {
        text = "ROCKET START!";
        colour = kGold;
    }
    else if (c.turbo > 0.0f)
    {
        text = "Turbo!";
        colour = kGold;
    }
    else
        text = two ? std::string(kNames[player])
                   : "Speed " + std::to_string(static_cast<int>(c.speed * 2.0f));
    if (two && c.finish < 0.0f)
        gui.fill({cx - wide / 2 - 4, y - 4, 3, 34}, colourOf(player));
    bigText(gui, cx, y, text, ui::PixelFont::textWidth(text) * 2 <= wide ? 2 : 1, colour);
    // the turbo, then how near it is to flying off
    const float loaded = c.held ? c.turbo / RaceDrive::kTurboTime : c.charge;
    gui.fill({cx - wide / 2, y + 20, wide, 7}, {255, 255, 255, 50});
    gui.fill(
        {cx - wide / 2, y + 20,
         static_cast<int>(static_cast<float>(wide) * (std::max)(0.0f, (std::min)(1.0f, loaded))),
         7},
        c.held ? kOrange : (loaded >= 0.97f ? kGold : ui::Color{90, 180, 255, 255}));
    if (c.over > 0.02f)
        gui.fill({cx - wide / 2, y + 27, static_cast<int>(static_cast<float>(wide) * c.over), 3},
                 kRed);
    if (two)
        gui.text(cx + wide / 2 - 2, y - 14, std::string(kPlaces[m_game.place(player) - 1]),
                 colourOf(player), ui::Align::Right);
}

void RacePlay::layOutRace(ui::Gui &gui)
{
    layOutProfile(gui);
    const int cx = gui.width() / 2, right = gui.width() - 6;
    const float clock = m_game.clock();
    const int laps = m_track.is().laps;
    if (humans() == 1)
    {
        gui.fill({right - 74, 3, 78, 58}, kBack);
        if (m_game.carts() > 1)
        {
            const int place = m_game.place(0);
            bigText(gui, right - 42, 7, kPlaces[place - 1], 3, place == 1 ? kGold : ui::kWhite);
            gui.text(right, 21, "/" + std::to_string(m_game.carts()), ui::kGrey, ui::Align::Right);
        }
        else
            gui.text(right, 14, "Time trial", ui::kGrey, ui::Align::Right);
    }
    else
        gui.fill({right - 74, 31, 78, 30}, kBack);
    const RaceGame::Cart &c = m_game.cart(0);
    gui.text(right, 36, timeText(c.finish >= 0.0f ? c.finish : (std::max)(0.01f, clock)),
             ui::kWhite, ui::Align::Right);
    if (laps > 1)
        gui.text(right, 48,
                 "Lap " +
                     std::to_string((std::max)(m_game.lap(0), humans() > 1 ? m_game.lap(1) : 1)) +
                     "/" + std::to_string(laps),
                 ui::kWhite, ui::Align::Right);
    for (int i = 0; i < humans(); ++i)
        layOutPlayer(gui, i);
    if (clock < 0.0f)
    {
        bigText(gui, cx, gui.height() / 2 - 50, std::to_string(static_cast<int>(ceilf(-clock))), 7,
                ui::kYellow);
        bigText(gui, cx, 44, m_track.is().name, 2, ui::kWhite);
        if (m_inCup)
            gui.text(cx, 64,
                     "Race " + std::to_string(m_cup.race() + 1) + " of " +
                         std::to_string(RaceTrack::kCourses),
                     kGold, ui::Align::Center);
    }
    else if (clock < 0.8f)
        bigText(gui, cx, gui.height() / 2 - 50, "GO!", 7, kGreen);
    else if (humans() == 1 && c.finish < 0.0f)
    {
        // the last lap, and who has just been passed
        const float into = c.distance - m_track.length() * static_cast<float>(laps - 1);
        if (laps > 1 && into > 0.0f && into < 110.0f)
            bigText(gui, cx, 44, "LAST LAP", 3, kGold);
    }
    if (clock > 0.0f && clock < 6.0f)
        gui.text(cx, gui.height() - 46,
                 humans() > 1 ? "Esc: menu" : "C: other view   R: start again", ui::kGrey,
                 ui::Align::Center);
}

void RacePlay::layOutTable(ui::Gui &gui)
{
    const int cx = gui.width() / 2, carts = m_game.carts();
    const int extra = (m_medal > 0 || m_record ? 14 : 0) + (m_inCup ? 0 : 12);
    const int tall = 82 + 14 * carts + extra;
    int y = (gui.height() - tall) / 2;
    gui.fill({cx - 126, y, 252, tall}, {0, 0, 0, 195});
    int best = m_game.place(0), who = 0;
    if (humans() > 1 && m_game.place(1) < best)
    {
        best = m_game.place(1);
        who = 1;
    }
    std::string title = best == 1 ? "YOU WIN!" : std::string(kPlaces[best - 1]) + " PLACE";
    if (humans() > 1)
        title = std::string(kNames[who]) + " BEATS " + kNames[1 - who];
    if (carts == 1)
        title = m_record ? "NEW BEST!" : timeText(m_game.time(0));
    bigText(gui, cx, y + 8, title, 2, best == 1 ? kGold : ui::kWhite);
    gui.text(cx, y + 28, m_track.is().name, ui::kGrey, ui::Align::Center);
    y += 42;
    // in the order they came in, or that of the cup so far
    for (int place = 1; place <= carts; ++place)
        for (int i = 0; i < carts; ++i)
        {
            if ((m_inCup ? m_cup.place(i) : m_game.place(i)) != place)
                continue;
            if (i < humans())
                gui.fill({cx - 120, y - 3, 240, 13}, {255, 255, 255, 36});
            const std::string name =
                std::string(kNames[i]) + (i < humans() && humans() == 1 ? " (you)" : "");
            gui.text(cx - 114, y, std::to_string(place), ui::kWhite);
            gui.text(cx - 98, y, name, colourOf(i));
            gui.text(cx + (m_inCup ? 40 : 114), y, timeText(m_game.time(i)), ui::kWhite,
                     ui::Align::Right);
            if (m_inCup)
            {
                gui.text(cx + 74, y, "+" + std::to_string(RaceCup::pointsFor(m_game.place(i))),
                         kGreen, ui::Align::Right);
                gui.text(cx + 114, y, std::to_string(m_cup.points(i)), kGold, ui::Align::Right);
            }
            y += 14;
        }
    if (m_medal > 0 || m_record)
    {
        std::string text = m_record && m_before > 0.0f
                               ? "New best! Before: " + timeText(m_before)
                               : (m_record ? "Your first time here is kept" : "");
        if (m_medal > m_medalBefore)
            text = std::string(m_medal == 3 ? "Gold" : (m_medal == 2 ? "Silver" : "Bronze")) +
                   " medal!";
        if (m_medal > 0)
            medal(gui, cx - ui::PixelFont::textWidth(text) / 2 - 13, y, m_medal);
        gui.text(cx, y + 1, text, kGreen, ui::Align::Center);
        y += 14;
    }
    if (!m_inCup)
    {
        std::string text = "Perfect turbos " + std::to_string(m_game.cart(0).perfects);
        if (humans() > 1)
            text += " and " + std::to_string(m_game.cart(1).perfects);
        gui.text(cx, y + 1, text, ui::kGrey, ui::Align::Center);
        y += 12;
    }
    y += 6;
    if (m_inCup)
    {
        if (gui.button({cx - 120, y, 240, 20},
                       m_cup.over() ? "The winners (Space)" : "Next race (Space)"))
            next();
        return;
    }
    if (gui.button({cx - 120, y, 119, 20}, "Again (Space)"))
        next();
    else if (gui.button({cx + 1, y, 119, 20}, "Courses"))
        choose();
}

void RacePlay::layOutSteps(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    int champion = 0;
    for (int i = 0; i < RaceGame::kCarts; ++i)
        if (m_cup.place(i) == 1)
            champion = i;
    const std::string title = champion < humans() && humans() == 1
                                  ? "YOU WIN THE CUP!"
                                  : std::string(kNames[champion]) + " WINS THE CUP!";
    gui.fill({cx - 130, 26, 260, 38}, kBack);
    bigText(gui, cx, 31, title, 2, kGold);
    std::string line;
    for (int place = 1; place <= RaceGame::kCarts; ++place)
        for (int i = 0; i < RaceGame::kCarts; ++i)
            if (m_cup.place(i) == place)
                line += (place > 1 ? "   " : "") + std::string(kNames[i]) + " " +
                        std::to_string(m_cup.points(i));
    gui.text(cx, 52, line, ui::kWhite, ui::Align::Center);
    if (gui.button({cx - 122, gui.height() - 40, 120, 20}, "Courses (Space)"))
        next();
    else if (gui.button({cx + 2, gui.height() - 40, 120, 20}, "Mini Games"))
        m_tw.menu.show(m_tw, GameMenu::Screen::Games);
}

void RacePlay::layOut(ui::Gui &gui)
{
    switch (m_waiting >= 0 ? Stage::Race : m_stage)
    {
    case Stage::Choose:
        layOutChoose(gui);
        break;
    case Stage::Race:
        if (m_waiting < 0)
            layOutRace(gui);
        break;
    case Stage::Table:
        layOutTable(gui);
        break;
    case Stage::Steps:
        layOutSteps(gui);
        break;
    }
}
