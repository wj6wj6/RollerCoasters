/************************************************************************
     File:        JourneyEvents.cpp

     Comment:     JourneyPlay's test mode (JourneyTestMode.h): what each of its
                  buttons does. Everything goes through the same doors as in
                  play: the game's rules, the scenes, the two maps. From the
                  first button on that changes anything the journey is not
                  written to the disk any more, so a real one stays as it was;
                  it is there again the next time one plays.

*************************************************************************/

#include "JourneyPlay.h"

#include <math.h>

#include <algorithm>
#include <cstdlib>
#include <sstream>

#include "RelicShapes.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"
#include "VulkanGame.h"

namespace
{
using Do = JourneyTestMode::Do;

constexpr float kAnywhere = 1.0e5f;

Pnt3f flat(float heading)
{
    return Pnt3f(cosf(heading), 0.0f, sinf(heading));
}

// The tube's samples there are rails in.
std::vector<const RealmRails::Sample *> tube(bool past)
{
    std::vector<const RealmRails::Sample *> all;
    for (const RealmRails::Sample &sample : RealmRails::samples())
        if (sample.line == RealmRails::SUNKEN && sample.carrier == RealmRails::GLASS &&
            (past || RealmRails::gapAt(sample) < 0))
            all.push_back(&sample);
    return all;
}
} // namespace

void JourneyPlay::setTests(bool opened, const std::string &steps)
{
    m_tests.open(opened);
    m_steps = steps;
}

bool JourneyPlay::closeTests()
{
    if (!m_active || !m_tests.opened())
        return false;
    m_tests.open(false);
    m_tw.damageMe();
    return true;
}

// (What is pressed is done with the next frame: the picture of this one is
// half laid out.)
void JourneyPlay::layOutTests(ui::Gui &gui)
{
    if (!m_begun)
        return;
    JourneyTestMode::Shown shown;
    const bool past = m_game.era().intactOldBridges(), scene = m_cutscene.playing();
    shown.kept = !m_tested;
    shown.on = [&](const JourneyTestMode::Item &item) {
        switch (item.what)
        {
        case Do::Past:
            return past;
        case Do::Ruined:
            return !past;
        case Do::Crossing:
            return past || m_game.mended(item.argument);
        case Do::Sky:
            return m_sky == item.argument;
        case Do::Cars:
            return m_game.cars() == item.argument;
        case Do::Ride:
            return m_mode == Mode::Ride;
        case Do::Foot:
            return m_mode == Mode::Foot;
        case Do::Drone:
            return m_mode == Mode::Drone;
        case Do::Worked:
            return m_game.works().done(item.argument);
        case Do::Coupled:
            return m_game.works().with(item.argument);
        case Do::OpenAll:
            return m_game.works().openAll();
        case Do::Relic:
            return m_game.progress().album.took(item.argument);
        case Do::BellRung:
            return m_game.progress().echoes.rung() > 0.0f;
        default:
            return false;
        }
    };
    shown.can = [&](const JourneyTestMode::Item &item) {
        switch (item.what)
        {
        case Do::Crossing: // (in the old days nothing is broken)
        case Do::AllBroken:
        case Do::AllWhole:
            return !past;
        case Do::StopScene:
            return scene;
        case Do::Summon:
            return m_afoot && !scene;
        case Do::ToShut: // (in the old days nothing was)
        case Do::ToHands:
        case Do::Worked:
        case Do::ToYard:
        case Do::ToPoints:
        case Do::Coupled:
        case Do::OpenAll:
        case Do::ToRelic:
        case Do::Relic:
        case Do::ToBell:
        case Do::BellRung:
            return m_game.works().any();
        case Do::Past: // (a first journey has always been there)
        case Do::Ruined:
        case Do::Towns:
        case Do::Cars:
        case Do::Finale:
        case Do::Echo:
        case Do::Hour:
        case Do::Sky:
            return m_game.expedition() || scene;
        default:
            return true;
        }
    };
    if (const JourneyTestMode::Item *const used = m_tests.layOut(gui, shown))
    {
        m_asked.push_back(used);
        m_tw.damageMe();
    }
}

void JourneyPlay::doTests()
{
    const std::vector<const JourneyTestMode::Item *> asked = std::move(m_asked);
    m_asked.clear();
    for (const JourneyTestMode::Item *const item : asked)
        test(*item);
}

// --test-steps: names of buttons, seconds to play, and keys to hold from there
// on (again: to let go of them).
void JourneyPlay::playSteps()
{
    constexpr float kPiece = 1.0f / 30.0f;
    std::istringstream words(m_steps);
    m_steps.clear();
    for (std::string word; std::getline(words, word, ',');)
    {
        if (word == "left-down" || word == "left-up")
        {
            InputEvent event{};
            event.button = Mouse::Left;
            event.type = word == "left-down" ? InputType::Push : InputType::Release;
            mouse(event);
            continue;
        }
        if (const JourneyTestMode::Item *const item = JourneyTestMode::find(word))
        {
            test(*item);
            advance(0.0f);
            continue;
        }
        if (word.size() == 1 && (word[0] < '0' || word[0] > '9'))
        {
            if (word[0] == 'm')
                m_showsMap = !m_showsMap;
            else if (word[0] == 'e')
            {
                if (m_grips || m_stepHolds) // (it may have been done by itself)
                    m_grips = m_stepHolds = false;
                else if (m_mode == Mode::Ride)
                    stepOff();
                else if (m_mode == Mode::Foot)
                {
                    step('e');
                    m_stepHolds = m_grips;
                }
            }
            else if (m_mode == Mode::Ride && word[0] != '-') // (the lever, a notch; the fork)
                drive(word[0] == '_' ? ' ' : word[0]);
            else if (word[0] == '_' && m_mode == Mode::Foot && !m_held[Rise])
            {
                m_held[Rise] = true;
                step(' ');
            }
            else if (const int held = word[0] == '-'   ? static_cast<int>(Sink)
                                      : word[0] == '_' ? static_cast<int>(Rise)
                                                       : heldBy(word[0]);
                     held >= 0)
                m_held[held] = !m_held[held];
            continue;
        }
        if (const size_t is = word.find('='); is != std::string::npos)
        {
            float to[3] = {};
            std::istringstream all(word.substr(is + 1));
            std::string each;
            for (size_t i = 0; i < 3 && std::getline(all, each, '/'); ++i)
                to[i] = strtof(each.c_str(), nullptr);
            constexpr float kRadians = 0.01745329f;
            if (word[0] == 'p') // (page=2: of the test mode, opened)
            {
                m_tests.open(true);
                m_tests.turnTo(static_cast<size_t>((std::max)(0.0f, to[0])));
                continue;
            }
            tryOut();
            if (word[0] == 'a')
                standAt(Pnt3f(to[0], to[1], to[2]), m_gaze);
            else if (word[1] == 'u')
                m_gaze = m_faces = to[0] * kRadians;
            else
                m_gazeUp = to[0] * kRadians;
            advance(0.0f);
            continue;
        }
        for (float left = strtof(word.c_str(), nullptr); left > 0.0f; left -= kPiece)
            advance(kPiece);
    }
}

// What is tried out is not to be saved over a journey somebody plays.
void JourneyPlay::tryOut()
{
    if (m_tested)
        return;
    keep();
    m_tested = true;
}

// The game is another, or at another place: the picture with it.
void JourneyPlay::elsewhere()
{
    m_onExpedition = m_game.expedition();
    m_autoRide = false; // (it stays where it was put)
    m_cutscene.takeCut();
    openWorld();
    m_railsLaid = -1;
    m_call.stop();
    m_ledger.start(m_game.laidLength());
    if (!m_afoot)
        behindTrain();
    railsChanged();
}

void JourneyPlay::stopScene()
{
    if (!m_cutscene.playing())
        return;
    m_cutscene.skip(m_game);
    m_cutscene.hold(false);
    m_awake = -1.0f;
    m_music = ~0u;
    elsewhere();
}

// The whole railway of the old days; and back, to the journey as it was left.
void JourneyPlay::toAge(bool past)
{
    if (past == m_game.era().intactOldBridges() || !m_game.expedition())
        return;
    const Pnt3f at = m_game.front().at, way = m_game.front().forward;
    if (past)
    {
        tellBody();
        m_ruins = m_game.save();
        JourneyMap::toOldDays(m_game);
    }
    else
    {
        const RailNetwork::Land land = m_game.land();
        JourneyMap::begin(m_game, land, RealmRails::WEATHERED);
        if (!m_ruins.empty())
            m_game.load(m_ruins);
        m_ruins.clear();
        // (the train stays where it is, if there are rails)
        tellBody();
        if (const TrainCall::Stop stop = TrainCall::nearestRails(m_game.net(), at, 12.0f, false);
            !stop.none())
            TrainCall::put(m_game, stop, way);
    }
    m_awake = -1.0f;
    elsewhere();
}

// The train and who rides it; who is on foot goes alone.
void JourneyPlay::goTo(const Pnt3f &at, const Pnt3f &way)
{
    if (m_mode != home())
        change(home());
    const TrainCall::Stop stop = TrainCall::nearestRails(m_game.net(), at, kAnywhere, false);
    if (stop.none())
        return;
    if (!m_afoot)
    {
        TrainCall::put(m_game, stop, way);
        elsewhere();
        return;
    }
    Pnt3f feet = stop.place.at;
    if (!standBeside(stop.place.at, stop.place.forward, feet))
        feet.y += 1.0f;
    standAt(feet, atan2f(way.z, way.x));
}

void JourneyPlay::standAt(const Pnt3f &feet, float looks)
{
    if (!m_afoot)
    {
        m_game.stand();
        m_afoot = true;
    }
    if (m_mode != Mode::Foot)
        change(Mode::Foot);
    m_change = 1.0f;
    m_planted = -1;
    feelDeck(feet);
    equip();
    m_player.place(feet);
    m_gaze = m_faces = looks;
    m_gazeUp = -0.05f;
    tellBody();
    railsChanged(); // (those near there are drawn)
}

void JourneyPlay::toTunnel(int where)
{
    const bool past = m_game.era().intactOldBridges();
    const std::vector<const RealmRails::Sample *> all = tube(past);
    if (all.empty())
        return;
    const size_t last = all.size() - 1;
    // (of the old days' tube a good way in; of what is left the far end, past
    // the station's hall)
    const size_t which = where == JourneyTestMode::MOUTH    ? (std::min)(last, size_t{6})
                         : where == JourneyTestMode::INSIDE ? (past ? last * 2 / 5 : last - 6)
                                                            : (std::min)(last, size_t{4});
    const RealmRails::Sample &s = *all[which];
    if (where != JourneyTestMode::OUTSIDE)
    {
        goTo(Pnt3f(s.x, s.y, s.z), Pnt3f(s.wayX, 0.0f, s.wayZ));
        return;
    }
    // in the water at its side, looking at it
    constexpr float kAside = 34.0f;
    const RealmRails::Sample &deep = past ? *all[last * 2 / 5] : s;
    const Pnt3f feet(deep.x - deep.wayZ * kAside, deep.y + 9.0f, deep.z + deep.wayX * kAside);
    standAt(feet, atan2f(-deep.wayX, deep.wayZ));
}

void JourneyPlay::toEcho()
{
    const std::vector<Expedition::Echo> &all = Expedition::echoes();
    if (all.empty())
        return;
    m_game.progress().echoes.ring(); // (they come for the bell only)
    if (m_echo < 0)                  // (the nearest one first)
    {
        const Pnt3f at = m_game.whereabouts();
        m_echo = static_cast<int>(
            std::min_element(all.begin(), all.end(),
                             [&at](const Expedition::Echo &a, const Expedition::Echo &b) {
                                 return hypotf(a.x - at.x, a.z - at.z) <
                                        hypotf(b.x - at.x, b.z - at.z);
                             }) -
            all.begin());
    }
    else
        m_echo = (m_echo + 1) % static_cast<int>(all.size());
    const Expedition::Echo &echo = all[static_cast<size_t>(m_echo)];
    // before them, or to the side where that is over an edge
    const RailNetwork::Land &land = m_game.land();
    const auto floor = [&](float x, float z) {
        if (echo.platform)
            for (const RealmRails::Station &station : RealmRails::stations())
            {
                const RealmRails::Point p = RealmRails::at(
                    RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
                if (hypotf(p.x - echo.x, p.z - echo.z) < 60.0f)
                    return Realm::platformOver(p.y);
            }
        return land.ground ? land.ground(x, z) : 0.0f;
    };
    const float level = floor(echo.x, echo.z);
    float best = 1.0e9f, looks = 0.0f;
    Pnt3f feet;
    for (int i = 0; i < 8; ++i)
    {
        const float turn =
            echo.faces + 0.7853982f * static_cast<float>((i + 1) / 2) * (i % 2 == 0 ? 1.0f : -1.0f);
        const Pnt3f out = flat(turn);
        const Pnt3f at(echo.x + out.x * 13.0f, 0.0f, echo.z + out.z * 13.0f);
        const float high = floor(at.x, at.z), off = fabsf(high - level) + 0.5f * i;
        if (off < best)
        {
            best = off;
            feet = Pnt3f(at.x, high + 0.1f, at.z);
            looks = atan2f(-out.z, -out.x);
        }
    }
    standAt(feet, looks);
    m_hud.say(echo.name, 4.0f);
}

// What is worked by hand: the train before it, oneself at it, done or not.
void JourneyPlay::tryWork(const JourneyTestMode::Item &item)
{
    using namespace WorkPlaces;
    const int which = item.argument;
    // behind it as one works it, looking at it
    const auto standBefore = [this](const Control &control, float back) {
        const Pnt3f on = flat(control.way);
        standAt(Pnt3f(control.at.x - on.x * back, control.at.y + 0.1f, control.at.z - on.z * back),
                control.way);
        m_gazeUp = -0.3f;
    };
    switch (item.what)
    {
    case Do::ToShut: {
        if (m_afoot)
        {
            m_afoot = false;
            tellBody();
            change(Mode::Ride);
        }
        const Obstacle &shut = obstacle(which);
        const RealmRails::Line &ring = RealmRails::lines()[RealmRails::RING];
        int point = shut.point;
        for (float back = 0.0f; back < shut.before + 34.0f && point > 2; --point)
        {
            const Point a = RealmRails::at(ring, point), b = RealmRails::at(ring, point - 1);
            back += hypotf(a.x - b.x, a.z - b.z);
        }
        const Point p = RealmRails::at(ring, point), q = RealmRails::at(ring, point + 1);
        goTo(Pnt3f(p.x, p.y, p.z), Pnt3f(q.x - p.x, 0.0f, q.z - p.z));
        break;
    }
    case Do::ToHands:
        standBefore(control(which), 2.3f);
        break;
    case Do::ToYard:
        standBefore(control(OBSTACLES + which), 3.2f);
        break;
    case Do::ToPoints: {
        // the train just past them, to be backed on to what stands there; the
        // gate there has been opened then
        if (const int gate = gateBeyond(which); gate >= 0)
            m_game.setWork(gate, true);
        if (m_afoot)
        {
            m_afoot = false;
            tellBody();
            change(Mode::Ride);
        }
        const RealmRails::Line &ring = RealmRails::lines()[RealmRails::RING];
        int point = spur(which).to;
        for (float past = 0.0f; past < m_game.train() + 14.0f; ++point)
        {
            const Point a = RealmRails::at(ring, point), b = RealmRails::at(ring, point + 1);
            past += hypotf(a.x - b.x, a.z - b.z);
        }
        const Point p = RealmRails::at(ring, point), q = RealmRails::at(ring, point + 1);
        goTo(Pnt3f(p.x, p.y, p.z), Pnt3f(q.x - p.x, 0.0f, q.z - p.z));
        break;
    }
    case Do::Worked:
        if (!m_game.setWork(which, !m_game.works().done(which)))
            m_hud.say("The train is on it");
        elsewhere();
        break;
    case Do::Coupled:
        m_game.setSpecial(which, !m_game.works().with(which));
        elsewhere();
        break;
    default:
        m_game.openAll(!m_game.works().openAll());
        elsewhere();
        break;
    }
}

// What was left behind, and the great bell.
void JourneyPlay::tryFind(const JourneyTestMode::Item &item)
{
    Expedition::Progress &progress = m_game.progress();
    const int which = item.argument;
    switch (item.what)
    {
    case Do::ToRelic: {
        // Before it: a stroke or two away in the water, on the wing over the
        // rest, on the side the way leads to it from.
        const Expedition::RelicPlace &relic = Expedition::relicPlace(which);
        const float from[Expedition::RELICS] = {2.9f, 1.2f, 0.3f, 0.68f, -0.97f, 2.14f};
        const float back = relic.dive ? 17.0f : 78.0f, over = relic.dive ? 2.0f : 15.0f;
        const Pnt3f out = flat(from[which]);
        const Pnt3f feet = relic.at + out * back + Pnt3f(0.0f, over, 0.0f);
        const float looks = atan2f(-out.z, -out.x);
        standAt(feet, looks);
        if (!relic.dive)
            m_player.glideFrom(feet, looks);
        m_gazeUp = relic.dive ? -0.02f : -0.26f;
        tellBody();
        break;
    }
    case Do::Relic:
        if (progress.album.took(which))
            progress.album.put(which);
        else
            progress.album.take(which);
        break;
    case Do::ToBell: {
        const Pnt3f rope = RelicShapes::rope();
        standAt(rope + Pnt3f(1.6f, 0.1f, 2.6f), -2.1f);
        break;
    }
    default:
        if (progress.echoes.rung() > 0.0f)
            progress.echoes.forget();
        else
            progress.echoes.ring();
        break;
    }
}

void JourneyPlay::test(const JourneyTestMode::Item &item)
{
    const int which = item.argument;
    if (item.what == Do::Rays) // (nothing of the journey changes)
    {
        m_tw.menu.show(m_tw, GameMenu::Screen::VideoRays);
        return;
    }
    tryOut();
    m_showsMap = m_planting = m_watch = false;
    switch (item.what)
    {
    case Do::Opening:
    case Do::Flip:
    case Do::Arrival: {
        stopScene();
        enter(true);
        m_begun = m_tested = true;
        m_playsItself = false;
        if (item.what != Do::Opening)
            m_cutscene.seek(m_game, item.what == Do::Flip ? ExpeditionCutscene::kYears
                                                          : ExpeditionCutscene::kAlone);
        standRails();
        elsewhere();
        return;
    }
    case Do::StopScene:
        stopScene();
        return;
    default:
        break;
    }
    // (whatever else it is, a scene has the train no longer)
    stopScene();
    if (!m_game.expedition() && item.what != Do::Station && item.what != Do::Tunnel &&
        item.what != Do::ToBroken && item.what != Do::Summon && item.what != Do::Steam &&
        item.what != Do::Ride && item.what != Do::Foot && item.what != Do::Drone &&
        item.what != Do::View)
        return;
    switch (item.what)
    {
    case Do::Past:
        toAge(true);
        break;
    case Do::Ruined:
        toAge(false);
        break;
    case Do::Crossing:
        if (!JourneyMap::mend(m_game, which, !m_game.mended(which)))
            m_hud.say("The train is on it");
        elsewhere();
        break;
    case Do::AllBroken:
    case Do::AllWhole: {
        const bool whole = item.what == Do::AllWhole;
        for (int i = 0; i < RealmRails::CROSSINGS; ++i)
            if (m_game.mended(i) != whole && !JourneyMap::mend(m_game, i, whole) && !whole)
                m_hud.say("The train is on one of them");
        elsewhere();
        break;
    }
    case Do::Sky:
        m_sky = m_sky == which ? -1 : which;
        if (m_sky == JourneyTestMode::AURORA)
            m_game.progress().watch.set(0.0f); // (seen at night only)
        break;
    case Do::Hour:
        m_game.progress().watch.set(0.1f * static_cast<float>(which));
        break;
    case Do::Towns:
        if (m_game.era().intactOldBridges()) // (there they have always been awake)
            toAge(false);
        m_game.setTowns(which != 0);
        m_awake = -1.0f;
        break;
    case Do::Finale:
        if (m_game.era().intactOldBridges())
            toAge(false);
        replayFinale();
        break;
    case Do::Echo:
        toEcho();
        break;
    case Do::Station:
        for (const RealmRails::Station &station : RealmRails::stations())
            if (std::string(station.name) == JourneyTestMode::stationName(which))
            {
                const RealmRails::Line &line =
                    RealmRails::lines()[static_cast<size_t>(station.line)];
                const RealmRails::Point p = RealmRails::at(line, station.point),
                                        q = RealmRails::at(line, station.point + 1);
                const float length = (std::max)(0.1f, hypotf(q.x - p.x, q.z - p.z));
                const Pnt3f way((q.x - p.x) / length, 0.0f, (q.z - p.z) / length);
                // (the middle of the train at the middle of the platforms)
                const float on = m_afoot ? 0.0f : 0.5f * m_game.train();
                goTo(Pnt3f(p.x + way.x * on, p.y, p.z + way.z * on), way);
            }
        break;
    case Do::Tunnel:
        toTunnel(which);
        break;
    case Do::ToBroken: {
        const RealmRails::Gap &gap = RealmRails::crossings()[static_cast<size_t>(which)];
        const float before = gap.begins - (m_afoot ? 12.0f : 62.0f);
        for (const RealmRails::Sample &s : RealmRails::samples())
            if (s.line == gap.line && fabsf(s.along - before) < 1.3f)
            {
                goTo(Pnt3f(s.x, s.y, s.z), Pnt3f(s.wayX, 0.0f, s.wayZ));
                break;
            }
        break;
    }
    case Do::ToShut:
    case Do::ToHands:
    case Do::Worked:
    case Do::ToYard:
    case Do::ToPoints:
    case Do::Coupled:
    case Do::OpenAll:
        if (m_game.works().any())
            tryWork(item);
        break;
    case Do::ToRelic:
    case Do::Relic:
    case Do::ToBell:
    case Do::BellRung:
        if (m_game.works().any())
            tryFind(item);
        break;
    case Do::Cars:
        m_game.setCars(which);
        break;
    case Do::Summon:
        if (const TrainCall::Stop stop =
                TrainCall::nearestRails(m_game.net(), m_player.feet(), kAnywhere, false);
            m_afoot && !stop.none())
        {
            TrainCall::put(m_game, stop, flat(m_gaze));
            elsewhere();
            m_hud.say("The train is there");
        }
        break;
    case Do::Steam:
        m_game.fillSteam();
        break;
    case Do::Ride:
        if (m_mode != home())
            change(home());
        if (m_afoot)
        {
            m_afoot = false;
            tellBody();
            change(Mode::Ride);
            elsewhere();
        }
        break;
    case Do::Foot:
        if (m_mode != home())
            change(home());
        if (!m_afoot)
        {
            m_game.stand();
            stepOff();
        }
        break;
    case Do::Drone:
        if (m_mode != Mode::Drone)
            sendDrone();
        break;
    case Do::View:
        switchView();
        break;
    default:
        break;
    }
    m_tw.damageMe();
}
