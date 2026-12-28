/************************************************************************
     File:        TrialPlay.cpp

     Comment:     See TrialPlay.h.

*************************************************************************/

#include "TrialPlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "CanyonShape.h"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "TrialProps.h"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"
#include "Utilities/Utf8File.H"

namespace
{

using Phase = TrialGame::Phase;
using ui::Align;
using ui::Color;
using ui::Rect;

constexpr Color kBack = {0, 0, 0, 150};
constexpr Color kGood = {120, 235, 120, 255};
constexpr Color kBad = {255, 110, 90, 255};
constexpr int kPanel = 158; // the panel's width
constexpr double kNoteSeconds = 4.0;

// `text` in lines at most `width` units wide, broken between words.
std::vector<std::string> wrapped(const std::string &text, int width)
{
    std::vector<std::string> lines(1);
    size_t at = 0;
    while (at < text.size())
    {
        const size_t space = (std::min)(text.find(' ', at), text.size());
        const std::string word = text.substr(at, space - at);
        const std::string longer = lines.back().empty() ? word : lines.back() + ' ' + word;
        if (!lines.back().empty() && ui::PixelFont::textWidth(longer) > width)
            lines.push_back(word);
        else
            lines.back() = longer;
        at = space + 1;
    }
    return lines;
}

int goalRows(int number)
{
    return static_cast<int>(wrapped(TrialGame::trial(number).goal, kPanel - 10).size());
}

std::string formatted(const char *format, double a, double b = 0.0)
{
    char text[96];
    snprintf(text, sizeof(text), format, a, b);
    return text;
}

// Slow blue, by green, to fast red.
Color heat(float speed)
{
    const float t = (std::max)(0.0f, (std::min)(1.0f, speed / 60.0f));
    const auto part = [](float v) {
        return static_cast<unsigned char>(255.0f * (std::max)(0.35f, (std::min)(1.0f, v)));
    };
    return {part(2.0f * t - 0.6f), part(1.4f - fabsf(2.8f * t - 1.4f)), part(1.2f - 2.2f * t), 255};
}

} // namespace

//************************************************************************
//
// * Going there and back
//========================================================================
void TrialPlay::begin()
{
    m_tw.games.leave();
    m_tw.trainView->editor.finishEdits();
    if (!m_active)
    {
        m_before = m_tw.settings;
        m_trackBefore = m_tw.m_Track;
    }
    m_active = playedLast = true;
    run.stop();
    m_tw.settings.laying = false;
    SceneSettings &s = m_tw.settings;
    s.world = WorldKind::Canyon;
    s.spline = TrialGame::kSpline;
    s.water = true;
    s.frozen = false;
    s.run = false;
    s.edit = true;
    m_note.clear();
    // (the steps undone were another track's)
    m_tw.m_history.clear();
    m_tw.trainView->editor.selectedCube = -1;
}

void TrialPlay::enter(int number)
{
    begin();
    m_game.enter(number, m_tw.m_Track);
    m_game.rebuild(m_tw.m_Track); // (the train in its station)
    arrange();
}

void TrialPlay::enterLap()
{
    enter(0);
    m_tw.settings.run = true;
    m_tw.settings.edit = false;
    m_game.launchLap(m_tw.m_Track);
    m_tw.setCamera(CameraView::Chase);
}

void TrialPlay::arrange()
{
    // From outside the ring of stations, over the stretch between two.
    const Pnt3f from = TrialGame::stationPosition(m_game.number());
    const Pnt3f to = TrialGame::stationPosition((m_game.number() + 1) % TrialGame::kTrials);
    const float x = (from.x + to.x) * 0.5f, z = (from.z + to.z) * 0.5f;
    const float out = (std::max)(1.0f, hypotf(x, z));
    // (a little to the right of it, where the panel is)
    constexpr float kAside = 26.0f;
    const float target[3] = {x + kAside * z / out, (from.y + to.y) * 0.5f, z - kAside * x / out};
    m_tw.trainView->cameras.arcball.lookFrom(target, x / out, z / out, 34.0f, 150.0f);
    m_buildCamera = CameraView::World;
    m_buildView = m_tw.trainView->cameras.arcball.place();
    m_taken.assign(m_game.crystals().size(), -1.0f);
    m_tw.setCamera(CameraView::World);
}

void TrialPlay::leave()
{
    if (!m_active)
        return;
    save();
    m_active = false;
    run.stop();
    m_tw.settings.laying = false;
    TrainModel::setDerailed({});
    TrainModel::setProps({});
    SceneSettings &s = m_tw.settings;
    s.world = m_before.world;
    s.spline = m_before.spline;
    s.water = m_before.water;
    s.edit = m_before.edit;
    s.run = false;
    m_tw.trainView->editor.finishEdits();
    m_tw.trainView->editor.selectedCube = -1;
    m_tw.m_Track = m_trackBefore;
    m_tw.m_history.clear();
    m_tw.trainView->cameras.resetArcball();
    m_tw.setCamera(m_before.camera);
}

//************************************************************************
//
// * Riding
//========================================================================
void TrialPlay::launch()
{
    SceneSettings &s = m_tw.settings;
    m_tw.trainView->editor.finishEdits();
    m_tw.trainView->editor.selectedCube = -1;
    s.run = true;
    s.edit = false;
    TrainModel::setDerailed({});
    // The Train and Chase cameras are where the ride is seen; the one to
    // build with comes back after it.
    if (m_game.building())
    {
        m_buildCamera = s.camera;
        m_buildView = m_tw.trainView->cameras.arcball.place();
    }
    if (s.camera != CameraView::Train && s.camera != CameraView::Chase)
        m_tw.setCamera(m_rideCamera);
    m_game.launch(m_tw.m_Track);
    m_taken.assign(m_game.crystals().size(), -1.0f);
    save();
}

void TrialPlay::rebuild()
{
    m_tw.settings.run = false;
    m_tw.settings.edit = true;
    TrainModel::setDerailed({});
    // a lap that went wrong: to the stretch where it did
    if (m_game.phase() == Phase::Failed && m_game.section() != m_game.number())
    {
        enter(m_game.section());
        return;
    }
    m_game.rebuild(m_tw.m_Track);
    m_taken.assign(m_game.crystals().size(), -1.0f);
    m_tw.trainView->cameras.arcball.comeBack(m_buildView);
    m_tw.setCamera(m_buildCamera);
}

void TrialPlay::again()
{
    if (m_game.onLap())
        enterLap();
    else
        launch();
}

void TrialPlay::next()
{
    switch (m_game.phase())
    {
    case Phase::Build:
        launch();
        break;
    case Phase::Ride:
    case Phase::Lap:
    case Phase::Failed:
        rebuild();
        break;
    case Phase::Passed:
        save();
        if (m_game.number() + 1 < TrialGame::kTrials)
            enter(m_game.number() + 1);
        else if (m_game.lapOpen())
            enterLap();
        else
        {
            rebuild();
            m_tw.menu.show(m_tw, GameMenu::Screen::Trials);
        }
        break;
    case Phase::LapDone:
        rebuild();
        m_tw.menu.show(m_tw, GameMenu::Screen::Trials);
        break;
    }
}

void TrialPlay::enterRun()
{
    begin();
    m_tw.settings.edit = false;
    m_tw.settings.laying = true;
    m_tw.settings.run = true;
    run.start();
}

bool TrialPlay::key(const InputEvent &e)
{
    if (m_active && run.active())
        return run.key(e);
    if (e.type != InputType::KeyDown)
        return false;
    if (!m_active || (e.key != Key::Enter && e.key != Key::KeypadEnter))
        return false;
    next();
    m_tw.damageMe();
    return true;
}

void TrialPlay::sync()
{
    if (!m_active || run.active())
        return;
    SceneSettings &s = m_tw.settings;
    s.spline = TrialGame::kSpline; // (Track > Spline does not matter here)
    if (s.run && m_game.building())
        launch();
    else if (!s.run && !m_game.building())
        rebuild();
    m_game.look(m_tw.m_Track);
    refreshProps();
}

void TrialPlay::watch(const Pnt3f &at, float distance)
{
    const SceneSettings &s = m_tw.settings;
    if (s.camera != CameraView::Train && s.camera != CameraView::Chase)
        return; // it is watched from somewhere already
    m_rideCamera = s.camera;
    const float target[3] = {at.x, at.y + 2.0f, at.z};
    // From outside the ring if the rock lets it, else from further round
    // and higher up.
    const float outside = atan2f(at.x, at.z);
    float bestX = sinf(outside), bestZ = cosf(outside), bestPitch = 60.0f;
    int bestClear = -1;
    constexpr int kSteps = 30;
    for (const float pitch : {24.0f, 38.0f, 55.0f})
        for (const float turn : {0.35f, -0.35f, 0.9f, -0.9f, 1.6f, -1.6f, 2.4f, -2.4f, 3.1f})
        {
            const float x = sinf(outside + turn), z = cosf(outside + turn);
            const float flat = cosf(pitch * 0.0174533f), up = sinf(pitch * 0.0174533f);
            int clear = 2; // (the train lies against the rock it hit)
            while (clear < kSteps)
            {
                const float r = distance * static_cast<float>(clear + 1) / kSteps;
                if (CanyonShape::rockAt(target[0] + x * flat * r, target[1] + up * r,
                                        target[2] + z * flat * r))
                    break;
                ++clear;
            }
            if (clear > bestClear)
            {
                bestClear = clear;
                bestX = x;
                bestZ = z;
                bestPitch = pitch;
            }
        }
    m_tw.trainView->cameras.arcball.lookFrom(target, bestX, bestZ, bestPitch, distance);
    m_tw.setCamera(CameraView::World);
}

void TrialPlay::advance(float seconds)
{
    if (run.active())
    {
        run.advance(seconds);
        return;
    }
    const bool riding = m_game.riding();
    m_game.advance(seconds, m_tw.m_Track);
    if (riding && m_game.phase() == Phase::Failed)
        watch(m_game.ride().course().at(m_game.ride().failedAt()).position, 42.0f);
    else if (riding && !m_game.riding())
        watch(m_game.ride().course().at(m_game.ride().course().length()).position, 62.0f);
    if (riding && m_game.phase() == Phase::Passed)
        save(); // (the stars, whatever happens next)
    const std::vector<TrialGame::Crystal> &crystals = m_game.crystals();
    m_taken.resize(crystals.size(), -1.0f);
    for (size_t i = 0; i < crystals.size(); ++i)
        if (crystals[i].taken)
            m_taken[i] = m_taken[i] < 0.0f ? 0.0f : m_taken[i] + seconds;
    TrainModel::setDerailed(m_game.wreck());
    refreshProps();
}

void TrialPlay::refreshProps() const
{
    TrainModel::setProps(TrialProps::boxes(m_game, m_tw.trainView->animationTime(), m_taken));
}

void TrialPlay::preview(int number, bool solved, float seconds)
{
    // a check's picture, or a track nobody laid: apart from what was saved
    if (number == TrialGame::kTrials)
    {
        enterRun();
        run.preview((std::max)(0.0f, seconds));
        m_tw.settings.frozen = m_tw.automated;
        return;
    }
    m_apart = m_tw.automated || solved;
    if (m_apart)
        m_game = TrialGame();
    enter(number);
    CTrack &track = m_tw.m_Track;
    if (solved)
    {
        const std::vector<ControlPoint> points = TrialGame::solution(number);
        const auto first = track.points.begin() + m_game.firstPoint();
        track.points.erase(first, first + m_game.pointCount(track));
        track.points.insert(track.points.begin() + m_game.firstPoint(), points.begin(),
                            points.end());
        m_game.look(track);
        m_game.rebuild(track);
    }
    if (seconds < 0.0f)
        return;
    launch();
    constexpr float kPiece = 1.0f / 30.0f;
    for (float at = 0.0f; at < seconds; at += kPiece)
        advance(kPiece);
    // a picture is of that moment, however long it takes to draw
    m_tw.settings.frozen = m_tw.automated;
}

//************************************************************************
//
// * What may be edited (EditRules)
//========================================================================
bool TrialPlay::movable(int point) const
{
    return !run.active() && m_game.building() && m_game.movable(m_tw.m_Track, point);
}

bool TrialPlay::mayInsert(int point, std::string &why) const
{
    if (m_game.building() && !run.active())
        return m_game.mayInsert(m_tw.m_Track, point, why);
    why = "Bring the train back first";
    return false;
}

bool TrialPlay::mayRemove(int point, std::string &why) const
{
    if (m_game.building() && !run.active())
        return m_game.mayRemove(m_tw.m_Track, point, why);
    why = "Bring the train back first";
    return false;
}

Pnt3f TrialPlay::held(const Pnt3f &position) const
{
    return m_game.held(position);
}

void TrialPlay::refused(const std::string &why)
{
    m_note = why;
    m_noteUntil = m_tw.trainView->animationTime() + kNoteSeconds;
    m_tw.damageMe();
}

//************************************************************************
//
// * Over the scene
//========================================================================
void TrialPlay::paint(EditOverlay::Painter &painter)
{
    if (run.active() || m_game.riding())
        return;
    constexpr float kOver = 0.6f; // over the rails
    constexpr size_t kStride = 3;
    const auto segment = [&](const RidePhysics::Course &course, size_t i, float width, Color c) {
        const Pnt3f &p = course.samples[i].position;
        const Pnt3f &q =
            course.samples[(std::min)(i + kStride, course.samples.size() - 1)].position;
        const float a[3] = {p.x, p.y + kOver, p.z}, b[3] = {q.x, q.y + kOver, q.z};
        painter.line(a, b, width, c);
    };
    // how fast the last ride went where it got to
    const bool lap = m_game.phase() == Phase::LapDone;
    if (m_game.hasTrace() && !lap)
    {
        const RidePhysics::Course &course = m_game.ride().course();
        const std::vector<RidePhysics::Trace> &trace = m_game.ride().trace();
        for (size_t i = 0; i + 1 < course.samples.size() && i < trace.size(); i += kStride)
            if (trace[i].speed >= 0.0f)
                segment(course, i, 4.0f, heat(trace[i].speed));
        // (not when it was brought back before anything happened)
        const RidePhysics::Outcome outcome = m_game.ride().outcome();
        if (outcome != RidePhysics::Outcome::Arrived && outcome != RidePhysics::Outcome::Riding)
        {
            const Pnt3f at = course.at(m_game.ride().failedAt()).position;
            const float p[3] = {at.x, at.y + 2.0f, at.z};
            painter.dot(p, 18.0f, {30, 10, 10, 220}, true);
            painter.dot(p, 12.0f, kBad, true);
        }
    }
    if (!m_game.building())
        return;
    const RidePhysics::Course &course = m_game.course();
    const auto blocked = [&](size_t from) { // any of them: one is enough to hit
        const size_t to = (std::min)(from + kStride, course.samples.size() - 1);
        for (size_t i = from; i <= to; ++i)
            if (course.samples[i].blocked)
                return true;
        return false;
    };
    for (size_t i = 0; i + 1 < course.samples.size(); i += kStride)
        if (blocked(i))
            segment(course, i, 5.0f, {255, 60, 40, 255});
    // which way the train goes: a white arrow head now and then
    constexpr size_t kArrows = 40;
    for (size_t i = kArrows; i + 8 < course.samples.size(); i += kArrows)
    {
        const RidePhysics::Sample &at = course.samples[i];
        const float tip[3] = {at.position.x + at.forward.x * 1.6f,
                              at.position.y + at.forward.y * 1.6f + kOver,
                              at.position.z + at.forward.z * 1.6f};
        for (const float side : {-2.2f, 2.2f})
        {
            const float end[3] = {at.position.x - at.forward.x * 1.6f + at.side.x * side,
                                  at.position.y - at.forward.y * 1.6f + at.side.y * side + kOver,
                                  at.position.z - at.forward.z * 1.6f + at.side.z * side};
            painter.line(end, tip, 3.0f, {255, 255, 255, 220});
        }
    }
    // the points to move, also those inside the rock
    if (!m_tw.settings.edit)
        return;
    const int first = m_game.firstPoint(), count = m_game.pointCount(m_tw.m_Track);
    for (int i = first; i < first + count; ++i)
    {
        const Pnt3f &at = m_tw.m_Track.points[static_cast<size_t>(i)].pos;
        const float p[3] = {at.x, at.y, at.z};
        const bool selected = m_tw.trainView->editor.selectedCube == i;
        painter.dot(p, selected ? 20.0f : 16.0f, {20, 20, 20, 200}, true);
        painter.dot(p, selected ? 14.0f : 11.0f, selected ? ui::kWhite : ui::kYellow, true);
    }
}

void TrialPlay::star(ui::Gui &gui, int x, int y, bool earned)
{
    star(gui, x, y, earned ? Color{255, 214, 64, 255} : Color{20, 20, 20, 170}, 1);
}

void TrialPlay::star(ui::Gui &gui, int x, int y, ui::Color colour, int size)
{
    // a five pointed star, a row of pixels at a time: from, how many
    static constexpr int kRows[9][4] = {{4, 1, 0, 0}, {4, 1, 0, 0}, {3, 3, 0, 0},
                                        {0, 9, 0, 0}, {1, 7, 0, 0}, {2, 5, 0, 0},
                                        {2, 5, 0, 0}, {1, 3, 5, 3}, {1, 1, 7, 1}};
    for (int row = 0; row < 9; ++row)
        for (int run = 0; run < 4; run += 2)
            if (kRows[row][run + 1] > 0)
                gui.fill(
                    {x + size * kRows[row][run], y + size * row, size * kRows[row][run + 1], size},
                    colour);
}

void TrialPlay::layOut(ui::Gui &gui)
{
    if (run.active())
    {
        run.layOut(gui);
        return;
    }
    layOutBuild(gui);
    if (m_game.riding())
        layOutRide(gui);
    else if (!m_game.building())
        layOutResult(gui);
    if (!m_game.building())
        return;
    const bool refusal =
        !m_note.empty() && m_tw.trainView->animationTime() < static_cast<float>(m_noteUntil);
    // what to do first, until a trial is passed
    const bool lost = m_game.stars() == 0 && m_tw.trainView->editor.selectedCube < 0;
    const std::string text =
        refusal ? m_note : (lost ? "Click a yellow point, then drag its arrows" : "");
    if (text.empty())
        return;
    const int w = ui::PixelFont::textWidth(text) + 12, y = gui.height() - 50;
    gui.fill({(gui.width() - w) / 2, y - 4, w, 16}, kBack);
    gui.text(gui.width() / 2, y, text, refusal ? kBad : ui::kWhite, Align::Center);
}

// The trial's panel, top right: what it asks and how the track laid now
// stands against it.
void TrialPlay::layOutBuild(ui::Gui &gui)
{
    if (m_game.phase() == Phase::Lap || m_game.phase() == Phase::LapDone)
        return;
    const TrialGame::Trial &trial = TrialGame::trial(shown());
    const TrialGame::Record &record = m_game.record(shown());
    const bool building = m_game.building();
    constexpr int kLine = 10;
    const int x = gui.width() - kPanel - 4;
    const std::vector<std::string> goal = wrapped(trial.goal, kPanel - 10);
    std::vector<std::string> hint;
    if (building)
        hint = wrapped(trial.hint, kPanel - 10);
    const int rows = static_cast<int>(goal.size() + hint.size()) + (building ? 2 : 0);
    gui.fill({x, 4, kPanel, 19 + rows * kLine + (building ? 12 : 0)}, kBack);
    int y = 8;
    gui.text(x + 5, y + 1, std::to_string(shown() + 1) + ". " + trial.name, ui::kYellow);
    for (int i = 0; i < 3; ++i)
        star(gui, x + kPanel - 38 + i * 11, y, i < record.stars());
    y += 14;
    for (const std::string &line : goal)
    {
        gui.text(x + 5, y, line);
        y += kLine;
    }
    y += 2;
    for (const std::string &line : hint)
    {
        gui.text(x + 5, y, line, ui::kGrey);
        y += kLine;
    }
    if (!building)
        return;
    y += 3;
    const float length = m_game.length();
    gui.text(x + 5, y,
             formatted("Track %.0f, star at %.0f", ceil(static_cast<double>(length)),
                       static_cast<double>(trial.par)),
             length <= trial.par ? kGood : ui::kWhite);
    y += kLine;
    const int points = m_game.pointCount(m_tw.m_Track);
    gui.text(x + 5, y, formatted("Points %.0f of %.0f", points, trial.maxPoints),
             points < trial.maxPoints ? ui::kWhite : ui::kYellow);
    y += kLine + 6;
    if (m_game.blocked())
    {
        gui.fill({x, y - 2, kPanel, 13}, {120, 20, 10, 170});
        gui.text(x + 5, y + 1, "Red track runs into rock", {255, 190, 170, 255});
        y += 15;
    }
    if (gui.button({x, y, 92, 20}, "Test (Enter)"))
        next();
    if (gui.button({x + 94, y, kPanel - 94, 20}, "Start over"))
    {
        m_tw.recordHistory();
        m_tw.trainView->editor.selectedCube = -1;
        m_game.restart(m_tw.m_Track);
        m_game.rebuild(m_tw.m_Track);
        m_tw.damageMe();
    }
}

// The ride's numbers, large enough to read while it goes.
void TrialPlay::layOutRide(ui::Gui &gui) const
{
    const RidePhysics::Ride &ride = m_game.ride();
    const bool lap = m_game.phase() == Phase::Lap;
    const int cx = gui.width() / 2, y = gui.height() - 58;
    gui.fill({cx - 92, y - 4, 184, 26}, kBack);
    gui.text(cx - 86, y, formatted("Speed %.0f", static_cast<double>(ride.speed())),
             heat(ride.speed()));
    const float g = ride.vertical(), side = fabsf(ride.lateral());
    const bool hard = g < RidePhysics::kLightest + 0.5f || g > RidePhysics::kHeaviest - 1.0f;
    gui.text(cx, y, formatted("%.1f g", static_cast<double>(g)), hard ? kBad : ui::kWhite,
             Align::Center);
    gui.text(cx + 86, y, formatted("Side %.1f g", static_cast<double>(side)),
             side > RidePhysics::kSideways - 0.4f ? kBad : ui::kWhite, Align::Right);
    // how far it has come
    const float length = ride.course().length();
    const float part = length > 0.0f ? ride.distance() / length : 0.0f;
    const int bar = static_cast<int>(172.0f * (std::max)(0.0f, (std::min)(1.0f, part)));
    gui.fill({cx - 86, y + 13, 172, 4}, {255, 255, 255, 60});
    gui.fill({cx - 86, y + 13, bar, 4}, ui::kYellow);
    if (lap)
        gui.text(cx, y - 14, TrialGame::trial(m_game.section()).name, ui::kYellow, Align::Center);
}

void TrialPlay::layOutResult(ui::Gui &gui)
{
    if (m_game.phase() == Phase::LapDone)
    {
        constexpr int kWide = 236;
        const int cx = gui.width() / 2, y = gui.height() - 100;
        gui.fill({cx - kWide / 2, y, kWide, 64}, kBack);
        gui.text(cx, y + 7, "THE CANYON LINE IS OPEN", ui::kYellow, Align::Center);
        gui.text(cx, y + 21, formatted("Your track, all of it: %.0f of 18 stars", m_game.stars()),
                 ui::kWhite, Align::Center);
        if (gui.button({cx - kWide / 2 + 6, y + 38, 132, 20}, "Trials (Enter)"))
            next();
        else if (gui.button({cx + 26, y + 38, 86, 20}, "Ride again"))
            enterLap();
        return;
    }
    // Under the trial's panel, so what happened stays in sight.
    const int x = gui.width() - kPanel - 4;
    int y = 8 + 14 + 10 * goalRows(shown()) + 7;
    const auto choices = [&](const char *first, const char *second) {
        const bool pressed = gui.button({x, y, 92, 20}, first);
        const bool other = gui.button({x + 94, y, kPanel - 94, 20}, second);
        return pressed ? 1 : (other ? 2 : 0);
    };
    if (m_game.phase() == Phase::Failed)
    {
        const std::vector<std::string> advice = wrapped(m_game.advice(), kPanel - 10);
        const int tall = 20 + 10 * static_cast<int>(advice.size());
        gui.fill({x, y, kPanel, tall}, {90, 16, 10, 190});
        gui.text(x + 5, y + 5, m_game.reason(), {255, 190, 120, 255});
        y += 17;
        for (const std::string &line : advice)
        {
            gui.text(x + 5, y, line);
            y += 10;
        }
        y += 5;
        const int chosen = choices("Fix it (Enter)", "Again");
        if (chosen == 1)
            next();
        else if (chosen == 2)
            again();
        return;
    }
    const TrialGame::Trial &trial = TrialGame::trial(m_game.number());
    gui.fill({x, y, kPanel, 59}, {16, 70, 24, 190});
    gui.text(x + 5, y + 5, "THE TRAIN MADE IT", ui::kYellow);
    y += 19;
    const auto row = [&](bool earned, const std::string &text) {
        star(gui, x + 5, y - 1, earned);
        gui.text(x + 18, y, text, earned ? ui::kWhite : ui::kGrey);
        y += 13;
    };
    row(true, formatted("Arrived, top speed %.0f", static_cast<double>(m_game.ride().topSpeed())));
    row(m_game.earnedShort(),
        formatted("Track %.0f, star at %.0f", ceil(static_cast<double>(m_game.length())),
                  static_cast<double>(trial.par)));
    row(m_game.earnedCrystals(), formatted("Crystals %.0f of %.0f", m_game.crystalsTaken(),
                                           static_cast<double>(m_game.crystals().size())));
    y += 3;
    const bool lap = m_game.number() + 1 == TrialGame::kTrials && m_game.lapOpen();
    const int chosen = choices(lap ? "Ride it all" : "Next (Enter)", "Improve");
    if (chosen == 1)
        next();
    else if (chosen == 2)
        rebuild();
}

//************************************************************************
//
// * data/trials.txt
//========================================================================
void TrialPlay::load()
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

void TrialPlay::save()
{
    if (m_apart || m_tw.automated)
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
