/************************************************************************
     File:        MiniGames.cpp

     Comment:     See MiniGames.h.

*************************************************************************/

#include "MiniGames.h"

#include <algorithm>

#include "BeatPlay.h"
#include "DispatchPlay.h"
#include "EscapePlay.h"
#include "MinePlay.h"
#include "SnakePlay.h"
#include "TwistPlay.h"
#include "GuardPlay.h"
#include "ParkPlay.h"
#include "PhotoPlay.h"
#include "QuestPlay.h"
#include "RacePlay.h"
#include "ShootPlay.h"
#include "SmashPlay.h"
#include "StopPlay.h"
#include "SurvivePlay.h"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"

MiniGames::MiniGames(TrainWindow &window) : m_tw(window)
{
}

MiniGames::~MiniGames() = default;

const char *MiniGames::name(Kind kind)
{
    static const char *const names[] = {
        "Ride and Shoot", "Photo Safari", "Coaster Race",   "My Theme Park",    "Beat Coaster",
        "Dragon Escape",  "On the Mark",  "Dragon Express", "Train Survivors",  "Castle Smash",
        "Night Guard",    "Snake Train",  "Rail Twist",     "Train Dispatcher", "Deep Miner"};
    return names[static_cast<int>(kind)];
}

const char *MiniGames::about(Kind kind)
{
    static const char *const lines[] = {"Aim with the mouse, click to shoot. A dragon comes last",
                                        "One ride, 24 pictures: animals, a whale, a dragon",
                                        "Five coasters, a cup, one key. For one or two players",
                                        "Build a coaster guests like, and spend what they pay",
                                        "Press A and D as the song's notes reach you",
                                        "Choose left or right, away from the dragon",
                                        "One key: stop at the mark, load up, grow",
                                        "Five rides after the dragon: shoot, photograph, steer",
                                        "The train fights by itself: pick upgrades, live till dawn",
                                        "Pick a height, let the train go, flatten the castle",
                                        "Towers by day, monsters by night: hold the station",
                                        "Turn, pick up wagons, keep off your own train",
                                        "Click the pieces round until the train can pass",
                                        "Set the switches: each train to its colour",
                                        "Dig down, sell what you find, build a better drill"};
    return lines[static_cast<int>(kind)];
}

void MiniGames::enter(Kind kind, int part)
{
    m_tw.trials.leave();
    m_tw.trainView->editor.finishEdits();
    if (m_game)
        m_game->stop();
    else
    {
        m_before = m_tw.settings;
        m_trackBefore = m_tw.m_Track;
        m_fieldOfView = m_tw.trainView->cameras.fieldOfView();
    }
    std::unique_ptr<MiniGame> &game = m_games[static_cast<size_t>(kind)];
    if (!game)
        switch (kind)
        {
        case Kind::Shoot:
            game = std::make_unique<ShootPlay>(m_tw);
            break;
        case Kind::Photo:
            game = std::make_unique<PhotoPlay>(m_tw);
            break;
        case Kind::Race:
            game = std::make_unique<RacePlay>(m_tw);
            break;
        case Kind::Beat:
            game = std::make_unique<BeatPlay>(m_tw);
            break;
        case Kind::Escape:
            game = std::make_unique<EscapePlay>(m_tw);
            break;
        case Kind::Stop:
            game = std::make_unique<StopPlay>(m_tw);
            break;
        case Kind::Quest:
            game = std::make_unique<QuestPlay>(m_tw);
            break;
        case Kind::Survive:
            game = std::make_unique<SurvivePlay>(m_tw);
            break;
        case Kind::Smash:
            game = std::make_unique<SmashPlay>(m_tw);
            break;
        case Kind::Guard:
            game = std::make_unique<GuardPlay>(m_tw);
            break;
        case Kind::Snake:
            game = std::make_unique<SnakePlay>(m_tw);
            break;
        case Kind::Twist:
            game = std::make_unique<TwistPlay>(m_tw);
            break;
        case Kind::Dispatch:
            game = std::make_unique<DispatchPlay>(m_tw);
            break;
        case Kind::Mine:
            game = std::make_unique<MinePlay>(m_tw);
            break;
        case Kind::Park:
        case Kind::Count:
            game = std::make_unique<ParkPlay>(m_tw);
            break;
        }
    // each game starts from what the player had, not from the last game's
    SceneSettings &s = m_tw.settings;
    s.world = m_before.world;
    s.spline = m_before.spline;
    s.arcLength = m_before.arcLength;
    s.timeOfDay = m_before.timeOfDay;
    m_tw.m_Track = m_trackBefore;
    m_tw.trainView->cameras.setFieldOfView(m_fieldOfView);
    m_tw.trainView->cameras.headLook.reset();
    m_tw.trainView->cameras.noSeat();
    m_tw.trainView->editor.selectedCube = -1;
    m_tw.m_history.clear();
    TrainModel::setDerailed({});
    TrainModel::setProps({});
    s.run = true;
    s.frozen = false;
    s.edit = false;
    s.laying = false;
    s.water = true;
    m_game = game.get();
    m_begun = false;
    m_preview = -1.0f;
    if (part > 0)
        m_game->part(part);
    m_game->prepare();
    // (what is on the screen now may be another world)
    m_tw.trainView->frameShowsScene = false;
    m_tw.damageMe();
}

void MiniGames::leave()
{
    if (!m_game)
        return;
    m_tw.trainView->editor.finishEdits();
    m_game->stop();
    m_game = nullptr;
    m_tw.trainView->setMouseCaptured(false);
    TrainModel::setDerailed({}); // (some games hide the train)
    TrainModel::setProps({});
    SceneSettings &s = m_tw.settings;
    s.world = m_before.world;
    s.spline = m_before.spline;
    s.arcLength = m_before.arcLength;
    s.water = m_before.water;
    s.timeOfDay = m_before.timeOfDay;
    s.edit = m_before.edit;
    s.laying = false;
    s.run = false;
    m_tw.trainView->editor.selectedCube = -1;
    m_tw.m_Track = m_trackBefore;
    m_tw.m_history.clear();
    m_tw.trainView->cameras.setFieldOfView(m_fieldOfView);
    m_tw.trainView->cameras.headLook.reset();
    m_tw.trainView->cameras.noSeat();
    m_tw.trainView->cameras.resetArcball();
    m_tw.setCamera(m_before.camera);
}

void MiniGames::beginOnce()
{
    if (m_begun)
        return;
    m_begun = true;
    m_game->begin();
    if (m_preview >= 0.0f)
        m_game->demo(m_preview);
}

void MiniGames::sync()
{
    if (!m_game)
        return;
    // (a picture is of that moment, however long it takes to draw)
    if (m_preview >= 0.0f && !m_begun && m_tw.trainView->frameShowsScene)
    {
        beginOnce();
        m_tw.settings.frozen = m_tw.automated;
        m_tw.damageMe();
    }
    const bool playing =
        m_begun && m_tw.settings.run && !m_tw.automated && !m_tw.menu.open() && !m_away;
    m_game->playing(playing);
    const bool wanted = playing && m_game->aims();
    if (wanted != m_tw.trainView->mouseIsCaptured() && !m_game->edits())
        m_tw.trainView->setMouseCaptured(wanted);
}

void MiniGames::advance(float seconds)
{
    if (!m_game || m_tw.menu.open())
        return;
    beginOnce();
    m_game->advance((std::min)(seconds, 0.1f));
}

bool MiniGames::key(const InputEvent &e)
{
    return m_game && m_begun && m_game->key(e);
}

bool MiniGames::mouse(const InputEvent &e)
{
    if (!m_game || !m_begun)
        return false;
    TrainView &view = *m_tw.trainView;
    switch (e.type)
    {
    case InputType::Unfocus:
    case InputType::Hide:
        m_away = true;
        view.setMouseCaptured(false);
        return false;
    case InputType::Focus:
        m_away = false;
        return false;
    case InputType::Move:
    case InputType::Drag:
        if (view.mouseIsCaptured() && !m_game->edits())
        {
            // the cursor is kept at the centre; its offset is the turn. As
            // fine as the picture: zoomed in, the same move turns less.
            const float fine = view.cameras.fieldOfView() / 70.0f * 0.13f;
            const float dx = static_cast<float>(e.x - view.w() / 2);
            const float dy = static_cast<float>(e.y - view.h() / 2);
            if (dx != 0.0f || dy != 0.0f)
            {
                view.cameras.headLook.turn(dx * fine, -dy * fine);
                view.centerCursor();
                view.damage(1);
            }
            return true;
        }
        break;
    case InputType::Push:
        if (m_away) // (the click that brings the window back only does that)
        {
            m_away = false;
            return true;
        }
        break;
    default:
        break;
    }
    if (m_game->mouse(e))
        return true;
    // while it aims, the cameras' drags and wheel are not wanted
    return m_game->aims() && (e.type == InputType::Push || e.type == InputType::Release ||
                              e.type == InputType::Wheel);
}

void MiniGames::letGo()
{
    if (m_game)
        m_game->letGo();
}

void MiniGames::layOut(ui::Gui &gui)
{
    if (m_game && m_begun)
        m_game->layOut(gui);
}

void MiniGames::preview(Kind kind, float seconds, int part)
{
    enter(kind, part);
    m_preview = (std::max)(0.0f, seconds);
}
