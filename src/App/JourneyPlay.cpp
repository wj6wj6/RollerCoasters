/************************************************************************
     File:        JourneyPlay.cpp

     Comment:     See JourneyPlay.h.

*************************************************************************/

#include "JourneyPlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <filesystem>

#include "Archipelago.h"
#include "JourneyMap.h"
#include "JourneySound.h"
#include "LandGrid.h"
#include "Realm.h"
#include "RealmRails.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Utilities/Input.H"
#include "Utilities/Utf8File.H"
#include "VulkanGame.h"

namespace
{
constexpr float kDegrees = 57.2957795f;
constexpr float kFov = 70.0f;
constexpr float kCabPitch = -0.10f;
constexpr float kLookDown = -0.24f; // the driving camera's, radians
constexpr float kBehind = 27.0f;
constexpr float kMiddle = 6.0f; // of the train, behind its front
constexpr float kLookSpeed = 220.0f, kFastest = 1200.0f;
constexpr float kHighest = 3000.0f;         // (the summit is at 620, its dome higher)
constexpr float kGlassEyes = 5.4f;          // ... from the seat in the observation car
constexpr float kSeat = 4.6f, kEyes = 6.4f; // seen from the train: behind its front, over the rails

constexpr float kDeck = 0.7f;         // under the middle of rails: the ground beside them
constexpr float kSlowEnough = 14.0f;  // to step off
constexpr float kBoards = 16.0f;      // how far off the train or its rails are for that
constexpr float kCallSeconds = 0.45f; // R held
constexpr float kFollowed = 360.0f;   // from how far off rails go on on foot

// Where the expedition is kept; and where the first journeys were, on the old
// railway while it was whole: one of those goes on until it is started again.
constexpr const char *kFolder = "data/saves", *kFile = "data/saves/expedition_slot1.txt",
                     *kSetAside = "data/saves/expedition_slot1.unread.txt",
                     *kFirstFile = "data/expedition.txt";
constexpr float kStoneReach = 200.0f; // how far one throws it
constexpr float kHandStep = 0.5f;     // hours, the watch's hand for a click of the wheel
constexpr float kRains = 0.2f;        // of Expedition::Weather::rain: from there on it is seen
constexpr float kDawns = 0.12f;       // towns a second, for the weather to follow
constexpr float kWarmsUp = 1.5f;      // seconds of swimming on, to the faster stroke
constexpr float kTap = 0.35f;         // seconds: Esc no longer than that is the menu's

std::string readFile(const char *path)
{
    std::string text;
    FILE *const file = openUtf8(path, "rb");
    if (!file)
        return text;
    char buffer[4096];
    size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, got);
    std::fclose(file);
    return text;
}

float eased(float seconds, float rate)
{
    return 1.0f - expf(-rate * seconds);
}

Pnt3f mixed(const Pnt3f &a, const Pnt3f &b, float t)
{
    return Pnt3f(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

Pnt3f along(float heading, float pitch)
{
    return Pnt3f(cosf(heading) * cosf(pitch), sinf(pitch), sinf(heading) * cosf(pitch));
}

float smooth(float a, float b, float v)
{
    const float t = (std::min)(1.0f, (std::max)(0.0f, (v - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

VulkanScene *JourneyPlay::scene() const
{
    return m_tw.vulkan ? m_tw.vulkan->world() : nullptr;
}

//************************************************************************
//
// * In and out
//========================================================================
// A new expedition begins with its opening ride; one that is kept goes on where
// it was.
void JourneyPlay::enter(bool again)
{
    TrainView &view = *m_tw.trainView;
    view.editor.finishEdits();
    if (!m_active)
    {
        m_before = m_tw.settings;
        m_trackBefore = m_tw.m_Track;
    }
    else // again from the start: the islands as they were
        clearLand();
    m_stood.clear();
    m_railsLaid = -1;
    m_active = true;
    m_begun = false;
    SceneSettings &s = m_tw.settings;
    s.archipelago = true;
    s.scenery = true;
    s.water = true;
    s.rain = false;
    s.reflect = 0;
    s.graphics.lighting = true; // (what sleeps is grey only with it)
    s.spline = TRACK_SPLINE_BSPLINE;
    s.edit = false;
    s.run = false; // (the train goes by the game's rules)
    s.frozen = false;
    s.showSamples = s.showCage = false;
    view.editor.selectedCube = -1;
    m_tw.m_history.clear();
    m_tw.setCamera(CameraView::World); // (held: see moveCamera())

    RailNetwork::Land land;
    land.ground = [this](float x, float z) {
        VulkanScene *const world = scene();
        const Archipelago *const isles = world ? world->archipelago() : nullptr;
        return isles ? isles->ground(x, z) : Archipelago::bareGround(x, z);
    };
    land.builtUp = [this](float x, float y, float z) {
        VulkanScene *const world = scene();
        const Archipelago *const isles = world ? world->archipelago() : nullptr;
        return isles && isles->builtUp(x, y, z);
    };
    m_file = kFile;
    m_saved.clear();
    if (!again && !m_tw.automated)
    {
        m_saved = readFile(kFile);
        if (m_saved.empty())
        {
            m_saved = readFile(kFirstFile);
            if (!m_saved.empty() && !JourneyGame::isExpedition(m_saved))
                m_file = kFirstFile;
        }
    }
    JourneySound::start();
    if (m_saved.empty())
        m_cutscene.intro(m_game, land);
    else
    {
        m_cutscene.stop();
        JourneyMap::begin(m_game, land, JourneyMap::networkOf(m_saved));
    }
    m_onExpedition = m_game.expedition();
    m_game.setTravelersEnabled(kTravelers);
    m_near.clear();
    showRails(true);
    TrainModel::setVehicles(m_game.cars());
    TrainModel::setSeated(TrainModel::kAllSeated);
    m_tw.m_Track = m_game.route().track();
    m_tw.m_Track.trainU = m_game.front().u;

    m_mode = Mode::Ride;
    m_afoot = m_behind = m_byRails = m_planting = m_watch = m_escaping = false;
    std::fill(std::begin(m_held), std::end(m_held), false);
    m_player.reset();
    meetWorld();
    m_deck.clear();
    m_drone = DroneBuilder();
    m_edge.clear();
    m_edgeOf = -1;
    m_ledger.start(m_game.laidLength());
    m_call.stop();
    m_gaze = m_gazeUp = m_faces = m_tips = m_behindBy = m_onFootFor = m_strokes = 0.0f;
    m_calling = -1.0f;
    m_planted = -1;
    m_from = m_over = RailNetwork::Spot();
    m_raise = 0.0f;
    m_aimed = -1;
    m_points = false;
    m_unfit = nullptr;
    m_spark.clear();
    m_plan = RailNetwork::Plan();
    m_hud.reset();
    m_lesson = JourneyTutorial();
    m_bars = 0.0f;
    m_crowd.clear();
    m_chimneys.clear();
    m_time = 0.0f;
    m_wasPouring = false;
    m_wasLit = 0;
    m_laying = false;
    m_showsMap = false;
    m_byHand = 0;
    m_driven = 0.0f;
    m_keptAt = 0.0f;
    m_awake = -1.0f;
    m_music = ~0u;
    m_down = 0;
    m_preview = -1.0f;
    m_playsItself = false;
    m_autoRide = m_autoView = m_previewRide = false;
    m_openFor = 0;
    m_rider = JourneyMap::Rider();
    m_station = -1;
    m_tested = false;
    m_ruins.clear();
    m_asked.clear();
    m_sky = m_echo = -1;
    behindTrain();
    view.cameras.flyCam.setReach(5000.0f, kFastest, kHighest);
    view.cameras.flyCam.setSpeed(kLookSpeed);
    moveCamera(0.0f);
    showWorld();
    m_tw.damageMe();
}

// The driving camera at its place at once.
void JourneyPlay::behindTrain()
{
    const Pnt3f way = m_game.front().forward;
    m_heading = atan2f(way.z, way.x);
    m_inside = false;
    sitBack();
    m_seat = 0.0f;
    m_back = kBehind;
    m_fov = kFov;
    m_change = 1.0f;
}

void JourneyPlay::leave()
{
    if (!m_active)
        return;
    keep();
    if (m_keeping.valid()) // (who comes back at once reads it)
        m_keeping.wait();
    m_tests.open(false); // (or the next ride begins behind its panel)
    m_active = m_begun = false;
    m_sound.update(-1.0, false);
    m_cutscene.stop();
    TrainModel::setVehicles(TrainModel::PlacementCache::kVehicleCount);
    TrainModel::setSeated(TrainModel::kAllSeated);
    if (VulkanScene *const world = scene())
    {
        world->setEraLook(EraLayer::Look(), 0.0f, 0.0f, 0.0f, 0.0f, false);
        if (Archipelago *const isles = world->archipelago())
            isles->setBridgeBreaks(0);
    }
    TrainView &view = *m_tw.trainView;
    view.setMouseCaptured(false);
    view.cameras.noHold();
    view.cameras.flyCam.stop();
    view.cameras.flyCam.setReach(FlyCam::maxDistance);
    // the player's settings back, but for the picture's they changed here
    const bool lighting = m_before.graphics.lighting;
    m_before.graphics = m_tw.settings.graphics;
    m_before.graphics.lighting = lighting;
    m_before.graphics.detailChanged();
    m_tw.settings = m_before;
    m_tw.settings.run = false;
    m_tw.m_Track = m_trackBefore;
    m_tw.m_history.clear();
    m_stood.clear();
    m_near.clear();
    m_tw.setCamera(m_before.camera);
}

void JourneyPlay::preview(float seconds, bool ride)
{
    enter(ride);
    m_previewRide = ride;
    m_preview = (std::max)(0.0f, seconds);
    m_playsItself = m_tw.automated && !ride; // (a person goes on from there)
}

// The islands are there: the rails get their way and their trestles, and the
// player is where they left.
void JourneyPlay::begin()
{
    m_begun = true;
    if (!m_saved.empty() && m_preview < 0.0f)
    {
        if (m_game.load(m_saved))
            goOnWith();
        else // (nothing that can be read: it is not written over, but begun anew)
        {
            std::error_code ignored;
            std::filesystem::rename(m_file, kSetAside, ignored);
            m_file = kFile;
            const RailNetwork::Land land = m_game.land();
            m_cutscene.intro(m_game, land);
            m_onExpedition = m_game.expedition();
        }
    }
    m_saved.clear();
    if (!m_cutscene.playing())
        openWorld();
    standRails();
    showRails(true);
    moveCamera(0.0f);
    if (m_previewRide)
    {
        // Exercise the same skip, handover and key handling as the player.
        InputEvent event{};
        event.key = ' ';
        event.type = InputType::KeyDown;
        key(event);
        for (int frame = 0; frame < 60 && m_cutscene.playing(); ++frame)
            advance(1.f / 30);
        event.type = InputType::KeyUp;
        key(event);
        event.key = 'p';
        event.type = InputType::KeyDown;
        key(event);
        event.type = InputType::KeyUp;
        key(event);
        for (float t = 0; t < m_preview; t += 1.f / 30)
            advance(1.f / 30);
    }
    else if (m_preview > 0.0f)
        demo(m_preview);
    if (!m_steps.empty())
    {
        m_playsItself = false;
        playSteps();
    }
}

void JourneyPlay::goOnWith()
{
    m_byHand = m_game.pieces();
    m_ledger.start(m_game.laidLength());
    m_wasLit = m_game.beaconsLit();
    if (m_game.pieces() > 0)
        m_hud.told();
    // (who has built already in a journey from before the first steps knows them)
    m_lesson.start(m_game.taught() >= 0  ? m_game.taught()
                   : m_game.pieces() > 0 ? JourneyTutorial::Done
                                         : JourneyTutorial::Drive);
    behindTrain();
    // off the train: there on foot again, or under the paraglider
    if (const JourneyGame::Body body = m_game.body(); !m_game.manned())
    {
        feelDeck(body.feet);
        equip();
        if (body.state == JourneyGame::Body::Gliding)
            m_player.glideFrom(body.feet, body.heading);
        else
            m_player.place(body.feet);
        m_afoot = true;
        m_mode = Mode::Foot;
        m_gaze = m_faces = body.heading;
        m_gazeUp = body.pitch;
    }
    if (m_game.startsOver())
        m_hud.announce("What you lit still burns",
                       "The old railway has changed: your own rails start over");
    else if (m_afoot)
        m_hud.announce("Welcome back", "The train waits for you.  Hold [R]: it comes");
    else if (m_game.pieces() > 0)
        m_hud.announce("Welcome back", "The train waited for you.  [W]");
}

// The fork: -1 left, 1 right.
void JourneyPlay::turn(int side)
{
    if (m_game.turn(side))
        JourneySound::ring(JourneySound::Bell::Points);
    else if (m_game.fork() < 0.0f && !m_game.meeting())
        m_hud.say("No fork here.  [R]  Turn the train round      [M]  Map: orange dots are forks",
                  4.0f);
}

// From here to there, the camera with it. What was chosen is let go of; an
// anchor from the drone is remembered on foot.
void JourneyPlay::change(Mode to)
{
    if (m_mode == Mode::Drone)
    {
        m_drone.recall();
        m_planted = m_from.anchor;
    }
    m_fromEye = m_eye;
    m_fromForward = m_forward;
    m_change = 0.0f;
    m_aimed = -1;
    m_plan = RailNetwork::Plan();
    m_from = m_over = RailNetwork::Spot();
    m_planting = false;
    m_calling = -1.0f;
    m_tw.trainView->cameras.flyCam.stop();
    if (to != Mode::Ride)
        m_autoRide = false;
    m_laying = false;
    m_mode = to;
    if (to == Mode::Ride)
        sitBack();
    m_tw.damageMe();
}

void JourneyPlay::sendDrone()
{
    if (m_mode == Mode::Drone)
    {
        change(home());
        return;
    }
    if (m_afoot && m_player.mode() != PlayerController::Mode::Ground &&
        m_player.mode() != PlayerController::Mode::Swim)
    {
        m_hud.say("Land first");
        return;
    }
    // Over the shoulder, as far back as there is room (not in one's own head);
    // from the train behind where the rails end, on from there, or, when they
    // do not, over it.
    const Pnt3f head = m_player.eye(), back = along(m_gaze, 0.0f);
    Pnt3f eye(head.x, head.y + 2.5f, head.z), to = along(m_gaze, (std::min)(m_gazeUp, -0.2f));
    const Archipelago *const isles = scene() ? scene()->archipelago() : nullptr;
    for (float d = 0.5f; d <= 9.0f; d += 0.5f)
    {
        const Pnt3f at(head.x - back.x * d, head.y + 2.5f + 0.25f * d, head.z - back.z * d);
        if (isles && isles->solidAt(at.x - back.x, at.y, at.z - back.z))
            break;
        eye = at;
    }
    RailNetwork::Spot from;
    from.anchor = m_afoot ? m_planted : m_game.railsEnd();
    if (!m_afoot)
    {
        Pnt3f end = m_game.front().at, on = m_game.front().forward;
        if (!from.none())
        {
            const RailRoute::Place last = m_game.route().place(m_game.route().length());
            end = last.at;
            on = last.forward;
        }
        eye = Pnt3f(end.x - on.x * 40.0f, end.y + 34.0f, end.z - on.z * 40.0f);
        to =
            Pnt3f(end.x + on.x * 60.0f - eye.x, end.y - 8.0f - eye.y, end.z + on.z * 60.0f - eye.z);
    }
    if (!m_afoot)
    {
        m_game.brake();
        m_hud.say("Train held   [Tab] Return to drive", 2.5f);
    }
    change(Mode::Drone);
    m_gaze = atan2f(to.z, to.x);
    m_gazeUp = atan2f(to.y, hypotf(to.x, to.z));
    if (m_game.net().there(from))
        m_from = from;
    m_drone.launch(eye);
    m_edgeOf = -1;
}

void JourneyPlay::sitBack()
{
    m_turn = m_lift = 0.0f;
    m_pitch = m_inside ? kCabPitch : kLookDown;
}

// Anywhere, by itself; from right where it is.
void JourneyPlay::lookRound()
{
    if (m_mode == Mode::Look)
    {
        change(home());
        return;
    }
    change(Mode::Look);
    FlyCam &fly = m_tw.trainView->cameras.flyCam;
    fly.setSpeed(kLookSpeed);
    fly.setPose(m_eye.x, m_eye.y, m_eye.z, atan2f(m_forward.x, -m_forward.z) * kDegrees,
                atan2f(m_forward.y, hypotf(m_forward.x, m_forward.z)) * kDegrees);
}

void JourneyPlay::switchView()
{
    if (m_mode == Mode::Foot)
        m_behind = !m_behind;
    else if (m_mode == Mode::Ride)
    {
        // from behind, from its front, and from the seat under the glass
        const bool glass = m_game.works().with(HandWorks::VIEW_CAR);
        m_autoView = false;
        if (m_autoRide)
            m_hud.say("Manual view   [Home] Auto camera", 3.0f);
        if (m_inside && glass && !m_dome)
            m_dome = true;
        else
        {
            m_inside = !m_inside;
            m_dome = false;
        }
        sitBack();
    }
}

bool JourneyPlay::back()
{
    if (!deeper())
        return false;
    if (m_showsMap)
        m_showsMap = false;
    else if (m_planting)
    {
        m_planting = false;
        m_from = RailNetwork::Spot();
    }
    else
        change(home());
    m_tw.damageMe();
    return true;
}

//************************************************************************
//
// * As time goes by
//========================================================================
JourneyHud::View JourneyPlay::view() const
{
    JourneyHud::View v{m_game, m_player, m_drone, m_ledger, m_cutscene, m_plan};
    v.camera = m_tw.trainView->cameras.lastCamera();
    v.mode = m_mode;
    v.eye = m_eye;
    v.forward = m_forward;
    v.height = static_cast<float>(m_tw.trainView->h());
    v.hour = hour();
    v.afoot = m_afoot;
    v.gaze = m_gaze;
    v.seat = m_seat;
    v.flies = m_tw.trainView->cameras.flyCam.speed();
    v.measured = m_tw.automated || m_tw.menu.perfShown;
    v.map = m_showsMap;
    v.planting = m_planting;
    v.byRails = m_byRails;
    v.autoRide = m_autoRide;
    v.builds = v.chooses = chooses();
    v.nowhere = nowhereYet();
    v.byHand = m_byHand;
    v.from = m_from;
    v.over = m_over;
    v.unfit = m_unfit;
    v.raise = m_raise;
    v.driven = m_driven;
    v.onFootFor = m_onFootFor;
    v.calling = m_calling < 0.0f ? -1.0f : m_calling / kCallSeconds;
    v.watch = m_watch;
    v.guide = guides();
    v.aurora = m_game.expedition() || m_cutscene.playing() ? weather().aurora : 0.0f;
    v.thermals = &m_thermals;
    v.spark = &m_spark;
    v.sparked = m_sparked;
    v.edge = &m_edge;
    v.lesson = lessons() && !m_showsMap && !m_tests.opened() ? &m_lesson : nullptr;
    v.bars = smooth(0.0f, 1.0f, m_bars);
    v.chimneys = &m_chimneys;
    v.hands = m_game.works().any() ? handsLine() : std::string();
    v.grips = gripped();
    v.puffs = &m_puffs;
    v.domed = m_mode == Mode::Ride && !m_afoot && m_dome && m_seat > 0.5f;
    if (const Archipelago *const isles = scene() ? scene()->archipelago() : nullptr)
        v.bridgeBreaks = isles->bridgeBreaks();
    return v;
}

// The light at the first bridge waits until there are rails over it.
bool JourneyPlay::guides() const
{
    return !m_cutscene.playing() && !m_tested && m_game.era().broken(RealmRails::BROOK_BRIDGE) &&
           m_game.progress().blueprints.reunited() == 0;
}

// Nobody waits at the stations, and nothing waits for them: all of the rails
// there are, as far as the drone flies. Each town wakes as the train comes by,
// while that stays as long as it is. (Told each frame: a scene may have begun the game
// anew.)
void JourneyPlay::openWorld()
{
    if (kTravelers || !m_game.expedition())
        return;
    m_game.progress().blueprints.setSandbox(true);
    m_game.setTravelersEnabled(false);
}

unsigned int JourneyPlay::townsAwake() const
{
    unsigned int towns = 0;
    for (int i = 0; i < Expedition::TRAVELERS; ++i)
        if (m_game.era().era(Expedition::blueprint(i).region) == RegionEra::Revived)
            towns |= 1u << i;
    return towns;
}

float JourneyPlay::awake() const
{
    float many = m_game.era().era(Realm::PEAK) == RegionEra::Revived ? 1.0f : 0.0f;
    for (unsigned int towns = townsAwake(); towns != 0; towns >>= 1)
        many += static_cast<float>(towns & 1u);
    return many;
}

// Every town is awake, and the train is at the observatory. (landmarksDone()
// alone only asks for rails to the towns, not that anybody has been there.)
bool JourneyPlay::finaleDue() const
{
    return m_game.finaleDue() || (!m_game.travelersEnabled() &&
                                  awake() > static_cast<float>(Expedition::TRAVELERS) + 0.5f &&
                                  ExpeditionCutscene::landmarksDone(m_game));
}

Expedition::Weather JourneyPlay::weather() const
{
    if (m_cutscene.playing())
        return m_cutscene.weather(m_game);
    if (m_sky >= 0)
        return JourneyTestMode::weather(m_sky);
    // (the old days are fair ones, as in the opening ride)
    if (m_game.expedition() && m_game.era().worldEra() == Realm::WorldEra::Past)
        return JourneyTestMode::weather(JourneyTestMode::CLEAR);
    return Expedition::weatherWith((std::max)(0.0f, m_awake));
}

float JourneyPlay::hour() const
{
    return m_cutscene.playing() ? m_cutscene.hour() : m_game.hour();
}

void JourneyPlay::sync(bool muted)
{
    if (!m_active)
        return;
    if (GraphicsSettings &g = m_tw.settings.graphics; !g.lighting)
    {
        g.lighting = true; // (Classic chosen meanwhile: what sleeps is grey only with it)
        g.detailChanged();
    }
    TrainView &view = *m_tw.trainView;
    const bool playing = m_begun && !m_tw.menu.open() && !m_away && !m_tw.settings.frozen;
    const bool wanted = playing && !m_tw.automated && !m_tests.opened();
    if (!playing)
    {
        m_laying = false;
        m_cutscene.hold(false);
    }
    if (wanted != view.mouseIsCaptured())
        view.setMouseCaptured(wanted);
    if (m_tw.automated)
        return;
    JourneySound::State state;
    // from the camera to the engine, however one got there
    const Pnt3f train = m_game.front().at;
    const float dx = train.x - m_eye.x, dy = train.y - m_eye.y, dz = train.z - m_eye.z;
    state.distance = sqrtf(dx * dx + dy * dy + dz * dz);
    // (right beside one it is on neither side)
    state.pan = (dz * m_forward.x - dx * m_forward.z) / (std::max)(25.0f, state.distance);
    state.riding = m_mode == Mode::Ride || m_cutscene.playing();
    // (only rain that is seen: not in the dark of a scene, nor under the sea)
    const float falls = m_game.expedition() || m_cutscene.playing() ? weather().rain : 0.0f;
    state.rain = falls > kRains && m_eye.y > PlayerController::kSea
                     ? falls * (1.0f - m_cutscene.shade())
                     : 0.0f;
    state.inside = m_mode == Mode::Ride && !m_cutscene.playing() && m_seat > 0.5f;
    state.speed = fabsf(m_game.speed());
    state.light = m_game.light();
    state.lit = m_game.lit() && !m_game.expedition();
    state.grinds = m_game.grinds();
    const int lever = m_game.lever();
    state.steam = m_cutscene.playing() ? 0.36f * smooth(4.0f, 60.0f, fabsf(m_game.speed()))
                  : m_game.coasts() || lever == JourneyGame::Stop ? 0.0f
                  : m_game.rushes()                               ? 1.0f
                  : lever == JourneyGame::Full                    ? 0.62f
                  : lever == JourneyGame::Cruise                  ? 0.42f
                  : lever == JourneyGame::Leisure                 ? 0.34f
                                                                  : 0.28f;
    JourneySound::set(state);
    m_sound.update(playing && !muted ? static_cast<double>(m_time) : -1.0, false);
}

// What the blueprints and the tickets are good for off the rails.
void JourneyPlay::equip()
{
    if (!m_game.expedition())
    {
        m_player.setGlider(1.0f, 1.0f, true);
        m_player.setLimbs(1.0f, 1.0f);
        return;
    }
    const Expedition::Abilities can = m_game.abilities();
    m_player.setGlider(can.glideSpeed, can.glideFall, can.thermals);
    m_player.setLimbs(can.swims, can.leaps);
}

// Where the player is, as the game has to know it.
void JourneyPlay::tellBody()
{
    using Body = JourneyGame::Body;
    using Walks = PlayerController::Mode;
    Body body;
    if (m_afoot)
    {
        const Walks mode = m_player.mode();
        body.state = mode == Walks::Glide  ? Body::Gliding
                     : mode == Walks::Swim ? Body::Swimming
                                           : Body::Walking;
        body.feet = m_player.feet();
        body.heading = m_gaze;
        body.pitch = m_gazeUp;
    }
    m_game.setBody(body);
}

// The train as far as the game goes on by itself, or as a scene has it.
void JourneyPlay::play(float seconds)
{
    tellBody();
    if (!m_cutscene.playing())
        openWorld();
    if (!m_cutscene.playing() && finaleDue())
        replayFinale();
    if (m_cutscene.playing())
    {
        m_awake = -1.0f;
        m_music = ~0u;
        const bool over = m_cutscene.advance(m_game, seconds);
        const bool cut = m_cutscene.takeCut();
        // (other rails, or somewhere else)
        if (cut || m_game.expedition() != m_onExpedition)
        {
            m_onExpedition = m_game.expedition();
            m_railsLaid = -1;
            if (over || !m_cutscene.playing())
                behindTrain();
            else
                m_change = 1.0f;
            railsChanged();
        }
        if (over)
        {
            if (!cut) // (on from right where the scene's camera is)
            {
                behindTrain();
                m_fromEye = m_eye;
                m_fromForward = m_forward;
                m_change = 0.0f;
            }
            m_ledger.start(m_game.laidLength());
            if (m_game.finaleSeen())
                m_hud.announce("The whole archipelago is connected again",
                               "Everything is yours to build with.  The train stays");
            keep();
        }
        return;
    }
    const int lamps = m_game.seaLampsLit();
    m_game.advance(seconds);
    // Leave cruise armed at a break, but yield at a closed obstacle.
    if (m_autoRide && seconds > 0.0f && !m_game.autoRide() && !endsHere())
        m_autoRide = false;
    m_cutscene.watch(m_game, seconds);
    if (m_game.expedition())
    {
        // each town that wakes clears the sky, and brings an instrument
        const float now = awake();
        m_awake = m_awake < 0.0f ? now : (std::min)(now, m_awake + kDawns * seconds);
        if (const unsigned int towns = townsAwake(); towns != m_music)
        {
            m_music = towns;
            JourneySound::setAboard(towns, 5.0f);
        }
    }
    if (m_call.coming() && m_call.advance(m_game, seconds))
        JourneySound::ring(JourneySound::Bell::Lever);
    if (const int now = m_game.seaLampsLit(); now > lamps)
    {
        JourneySound::ring(JourneySound::Bell::SeaLamp);
        char text[80];
        snprintf(text, sizeof(text),
                 now == 1 ? "A sea lamp wakes!  A bright train reaches further.   %d / %d"
                          : "Sea lamp   %d / %d",
                 now, m_game.seaLampsStanding());
        m_hud.say(text);
    }
    if (m_game.pouring() && !m_wasPouring && m_game.light() > 0.1f)
        JourneySound::ring(JourneySound::Bell::Poured);
    m_wasPouring = m_game.pouring();
    notice();
    if (m_game.expedition())
        comeUpon(seconds);
}

// The end of it; again whenever one likes, once it has been seen.
void JourneyPlay::replayFinale()
{
    if (m_cutscene.playing() || !m_begun)
        return;
    keep();      // (nothing is kept while it lasts)
    if (m_afoot) // (they all go together)
    {
        m_afoot = false;
        tellBody();
    }
    m_call.stop();
    m_showsMap = m_watch = false;
    if (m_mode != Mode::Ride)
        change(Mode::Ride);
    m_fromEye = m_eye;
    m_fromForward = m_forward;
    m_change = 0.0f;
    m_autoRide = false;
    m_cutscene.finale(m_game);
}

void JourneyPlay::advance(float seconds)
{
    if (!m_active)
        return;
    if (!m_begun)
    {
        if (!scene() || !scene()->archipelago())
            return;
        begin();
    }
    doTests();
    seconds = (std::min)(seconds, 0.1f);
    m_time += seconds;
    m_hud.advance(seconds);
    m_driven += m_game.standing() || m_cutscene.playing() ? 0.0f : seconds;
    if (m_playsItself && seconds > 0.0f)
        demo(-seconds);
    play(seconds);
    if (!m_spark.empty())
        m_sparked += 150.0f * seconds;
    if (m_railsLaid != m_game.route().laid())
    {
        m_railsLaid = m_game.route().laid();
        m_tw.m_Track.points = m_game.route().track().points;
        m_tw.m_Track.open = true;
    }
    m_tw.m_Track.trainU = m_game.front().u;
    hands(m_afoot ? seconds : 0.0f);
    worksGoOn(seconds);
    bellSwings(seconds);
    equip();
    showTrain(); // (its cars, before anybody walks into them)
    meetTrain();
    oldDays();
    teach(seconds);
    // (in with a scene; and out as the player takes the train)
    const bool films = m_cutscene.playing() && !m_cutscene.handsOver();
    m_bars = (std::min)(1.0f, (std::max)(0.0f, m_bars + (films ? seconds : -seconds) / 1.2f));
    if (m_afoot && seconds > 0.0f)
        walk(seconds);
    if (m_mode == Mode::Drone)
        fly(seconds);
    moveCamera(seconds);
    showWorld();
    showRails(false);
    showTrestles();
    if (m_cutscene.playing() || m_game.meeting() || m_tests.opened() || m_showsMap)
        m_laying = false;
    if (!m_playsItself && !m_cutscene.playing())
    {
        aim();
        if (m_laying && seconds > 0.0f && m_mode == Mode::Ride)
            extendFromCab(false);
    }
    if (m_time - m_keptAt > 15.0f)
        keep();
}

bool JourneyPlay::lessons() const
{
    return !m_cutscene.playing() && !m_tw.automated && m_preview < 0.0f;
}

// What the player has done of the first steps.
void JourneyPlay::teach(float seconds)
{
    if (!lessons())
        return;
    if (m_mode == Mode::Ride && m_game.speed() > 2.0f)
        m_lesson.did(JourneyTutorial::Drive);
    if (m_afoot)
        m_lesson.did(JourneyTutorial::Explore);
    if (m_game.pieces() > 0)
        m_lesson.did(JourneyTutorial::Build);
    if (m_showsMap || m_tests.opened())
        m_lesson.did(JourneyTutorial::World);
    for (int work = 0; work < WorkPlaces::WORKS; ++work)
        if (!m_game.works().any() || m_game.works().done(work))
            m_lesson.did(JourneyTutorial::Hands);
    m_lesson.advance(seconds);
    m_game.setTaught(m_lesson.step());
}

void JourneyPlay::setTeaches(bool on)
{
    m_lesson.start(on ? JourneyTutorial::Drive : JourneyTutorial::Done);
    m_game.setTaught(m_lesson.step());
    m_tw.damageMe();
}

// What it found, came to and lit; and what the rails reach.
void JourneyPlay::notice()
{
    using Bell = JourneySound::Bell;
    char text[128];
    if (const int isle = m_game.newIsle(); isle > 0)
    {
        JourneySound::ring(Bell::Isle);
        m_hud.announce(Realm::nameOf(isle - 1),
                       m_game.expedition() && m_game.era().intactOldBridges() ? "In the old days"
                       : m_game.expedition() && m_game.era().era(isle - 1) == RegionEra::Revived
                           ? "Awake again"
                           : "Asleep, until a light comes by");
    }
    if (const int station = JourneyMap::stationAt(m_game.whereabouts()); station != m_station)
    {
        m_station = station;
        if (station >= 0 && m_time > 3.0f)
            m_hud.say(RealmRails::stations()[static_cast<size_t>(station)].name, 4.0f);
    }
    if (const int which = m_game.newFind(); which >= 0)
    {
        const JourneyGame::Find &find = m_game.finds()[static_cast<size_t>(which)];
        JourneySound::ring(Bell::Found);
        snprintf(text, sizeof(text), "Place %d of %d", m_game.found(),
                 static_cast<int>(m_game.finds().size()));
        m_hud.announce(find.name, text);
        m_hud.caption(JourneyHud::TOUCHED);
    }
    if (const int lit = m_game.beaconsLit(); lit > m_wasLit)
    {
        m_wasLit = lit;
        JourneySound::ring(Bell::Lit);
        const JourneyGame::Beacon &now = m_game.beacon();
        if (m_game.expedition()) // (its town has a scene of its own)
            m_hud.caption(JourneyHud::ANSWERED);
        else if (m_game.allLit())
        {
            const int seconds = static_cast<int>(m_game.seconds());
            snprintf(text, sizeof(text), "%d:%02d:%02d    %d pieces of track    %d of %d places",
                     seconds / 3600, seconds / 60 % 60, seconds % 60, m_game.pieces(),
                     m_game.found(), static_cast<int>(m_game.finds().size()));
            m_hud.announce("Every great lamp burns.  The islands are awake.", text);
        }
        else
        {
            snprintf(text, sizeof(text), "%d of %d great lamps      The train runs faster", lit,
                     static_cast<int>(m_game.beacons().size()));
            m_hud.announce(now.name + " is lit", text);
            m_hud.caption(JourneyHud::ANSWERED);
        }
        keep();
    }
    if (const int crossing = m_game.newCrossing(); crossing >= 0)
    {
        JourneySound::ring(Bell::Clock);
        const auto &gaps = RealmRails::crossings();
        const auto &bridge = gaps[static_cast<size_t>(crossing)];
        int restored = 0;
        for (size_t i = 0; i < gaps.size(); ++i)
            if (m_game.era().repaired(static_cast<int>(i)))
                ++restored;
        snprintf(text, sizeof(text), "Route restored   %d / %d crossings", restored,
                 static_cast<int>(gaps.size()));
        m_hud.announce(bridge.name, text);
        m_hud.caption(JourneyHud::PEOPLE);
    }
    if (const int stop = m_game.newJoined(); stop >= 0)
        if (const JourneyGame::Station &there = m_game.stations()[static_cast<size_t>(stop)];
            m_game.travelersEnabled() && there.traveler >= 0 &&
            !m_game.progress().blueprints.aboard(there.traveler))
        {
            snprintf(text, sizeof(text), "%s is waiting in %s",
                     Expedition::blueprint(there.traveler).who, Realm::nameOf(there.region));
            m_hud.say(text, 5.0f);
        }
    if (const int traveler = m_game.newTraveler(); traveler >= 0)
    {
        const Expedition::Blueprint &brings = Expedition::blueprint(traveler);
        JourneySound::ring(Bell::Aboard);
        if (m_game.travelersEnabled())
        {
            snprintf(text, sizeof(text), "Lv.%d  %s", brings.level, brings.brings);
            m_hud.announce(brings.who, text);
            m_hud.caption(JourneyHud::TOGETHER);
        }
        else // (a small card at the side, no more)
            m_hud.card("Its lamps burn again", Realm::nameOf(brings.region));
        keep();
    }
    if (m_game.newSlip())
    {
        JourneySound::ring(Bell::Refused);
        m_hud.say("Too steep for this furnace: a run-up, or a gentler way", 5.0f);
    }
}

// What lies about where the player is: into the album, without a word more
// than its name.
void JourneyPlay::comeUpon(float seconds)
{
    using Bell = JourneySound::Bell;
    const Expedition::Progress::Found found =
        m_game.progress().explore(m_game.moment(), weather(), seconds);
    if (!found.any())
        return;
    char text[96];
    if (found.ticket >= 0)
    {
        constexpr const char *kKinds[] = {"Old ticket", "Station stamp", "Blueprint part"};
        constexpr const char *kGives[] = {"4 more anchors", "a little more span",
                                          "the drone flies further", "a better glider",
                                          "a warmer furnace"};
        const Expedition::Ticket &ticket = Expedition::tickets()[static_cast<size_t>(found.ticket)];
        snprintf(text, sizeof(text), "%s: %s", kKinds[ticket.kind], ticket.place);
        m_hud.card(text, kGives[static_cast<size_t>(ticket.gift)]);
        JourneySound::ring(Bell::Ticket);
    }
    if (found.secret >= 0)
    {
        m_hud.card(Expedition::viewline(found.secret).name, "Only at this hour, in this light");
        JourneySound::ring(Bell::Found);
    }
    if (found.scrap >= 0)
    {
        constexpr const char *kScraps[Expedition::SCRAPS] = {
            "Beside a whale", "Over the arch at dusk", "From the clouds into the bath"};
        m_hud.card(kScraps[found.scrap], "A page for the scrapbook");
        JourneySound::ring(Bell::Found);
    }
    if (found.relic >= 0)
    {
        const Expedition::RelicPlace &relic = Expedition::relicPlace(found.relic);
        m_hud.announceNow(relic.name, relic.gives);
        JourneySound::ring(Bell::Found);
        JourneySound::ring(Bell::Joined);
        m_keptAt = -1.0e3f;
    }
    if (found.echo >= 0) // (they are seen and heard: no card)
        JourneySound::ring(Bell::Echo);
}

// How long the train is, and who sits in it.
void JourneyPlay::showTrain()
{
    if (m_cutscene.playing())
    {
        // (the finale's train is the player's own, with nobody in its seats)
        const bool own =
            !m_game.travelersEnabled() && m_cutscene.kind() == ExpeditionCutscene::Kind::Finale;
        TrainModel::setVehicles(own ? m_game.cars() : m_cutscene.cars());
        TrainModel::setSeated(own ? 0u : m_cutscene.seated());
        TrainModel::setKinds(own ? m_game.kinds() : std::vector<int>());
        return;
    }
    // (the car of the one who gets on lands with a little too much)
    const float comes = m_game.meeting() ? m_game.reunitingFor() - JourneyGame::kCartComes : -1.0f;
    const bool seated = !m_game.meeting() || m_game.reunitingFor() >= JourneyGame::kSits;
    const float t = comes / 0.45f;
    const float size = comes >= 0.0f && t < 1.0f
                           ? smooth(0.0f, 0.7f, t) * 1.12f - 0.12f * smooth(0.7f, 1.0f, t)
                           : 1.0f;
    TrainModel::setVehicles(m_game.cars() + (comes >= 0.0f && !seated ? 1 : 0), size,
                            seated || comes < 0.0f);
    TrainModel::setSeated(m_game.travelersEnabled() ? TrainModel::kAllSeated : 0u);
    TrainModel::setKinds(m_game.kinds());
}

// The train's cars, for who is on foot: solid, and they move.
void JourneyPlay::meetTrain()
{
    std::vector<PlayerController::Box> boxes;
    if (m_afoot)
    {
        std::vector<TrainModel::CarBox> cars;
        machineBoxes(cars);
        for (const TrainModel::CarBox &box : cars) // (first: they are always as many)
            boxes.push_back({box.at, box.side, box.up, box.forward, box.half});
        TrainModel::carBoxes(m_tw.m_Track, static_cast<TrackSplineType>(m_tw.settings.spline),
                             cars);
        for (const TrainModel::CarBox &car : cars)
            boxes.push_back(
                {car.at, car.side, car.up, car.forward, car.half, car.forward * m_game.speed()});
    }
    m_player.setBoxes(std::move(boxes));
}

// The hour, the weather, how much of each town is awake, and which of the old
// bridges stand.
void JourneyPlay::showWorld()
{
    SceneSettings &s = m_tw.settings;
    s.timeOfDay = hour();
    const bool old = !m_game.expedition() && !m_cutscene.playing();
    s.rain = !old && weather().rain > kRains;
    VulkanScene *const world = scene();
    Archipelago *const isles = world ? world->archipelago() : nullptr;
    if (!isles)
        return;
    if (old) // (the first journeys know no ages)
    {
        world->setEraLook(EraLayer::Look(), 0.0f, 0.0f, 0.0f, 0.0f, false);
        isles->setBridgeBreaks(0);
        return;
    }
    const Expedition::Weather sky = weather();
    world->setEraLook(m_game.era().look(), sky.rain, sky.fog, sky.clouds, sky.aurora, true);
    // (by day a lit pane is hardly brighter than the sky in it)
    const float night =
        1.0f - smooth(5.6f, 8.0f, s.timeOfDay) * (1.0f - smooth(16.6f, 19.0f, s.timeOfDay));
    isles->lighting.windowEmission *= 0.12f + 0.78f * night;
    // A mended crossing stays open: the player's rails bring a trestle of their
    // own, by a way of their own, and the old piers would stand in it. (Not one
    // that has its old rails back: JourneyGame::mend().)
    uint32_t broken = m_game.era().intactOldBridges() ? 0 : Archipelago::kWeathered;
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
        if (m_game.mended(i))
            broken &= ~(1u << i);
    isles->setBridgeBreaks(broken);
}

// (Making the text takes longer than a frame may: from a copy of the game, whose
// rails are shared and never change, beside the window's thread.)
void JourneyPlay::keep()
{
    m_keptAt = m_time;
    if (!m_begun || m_tw.automated || m_preview >= 0.0f || m_tested || m_cutscene.playing())
        return;
    if (m_keeping.valid())
        m_keeping.wait();
    tellBody();
    m_keeping = std::async(std::launch::async, [game = m_game, to = m_file] {
        std::error_code ignored;
        std::filesystem::create_directories(kFolder, ignored);
        // (whole or not at all: beside it first)
        const std::string beside = to + ".new", text = game.save();
        FILE *const file = openUtf8(beside.c_str(), "wb");
        if (!file)
            return;
        const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
        if (std::fclose(file) == 0 && written)
            std::filesystem::rename(beside, to, ignored);
    });
}

// Behind the train as it goes, or in its front.
void JourneyPlay::rideCamera(float seconds, const RailRoute::Place &middle)
{
    VulkanScene *const world = scene();
    const Archipelago *const isles = m_begun && world ? world->archipelago() : nullptr;
    // Stopped by something shut, the eyes go for a moment to where it is
    // worked; a turn of the mouse, or the lever, and they are back.
    if (fabsf(m_game.speed()) > 1.0f)
        m_glanceFor = 0.0f;
    m_glanceFor = (std::max)(0.0f, m_glanceFor - seconds);
    m_glances += ((m_glanceFor > 0.0f ? 1.0f : 0.0f) - m_glances) * eased(seconds, 2.6f);
    float turn = m_turn, pitch = m_pitch;
    if (m_glance >= 0 && m_glances > 0.002f)
    {
        const WorkPlaces::Point &at = WorkPlaces::control(m_glance).at;
        const float x = at.x - middle.at.x, z = at.z - middle.at.z;
        const float rises = atan2f(at.y + 2.0f - middle.at.y - 6.0f, hypotf(x, z));
        turn += remainderf(atan2f(z, x) - m_heading - m_turn, 6.2831853f) * m_glances;
        pitch += ((std::min)(0.45f, (std::max)(-0.6f, rises)) - pitch) * m_glances;
    }
    // (looking up, it stays level behind the train and only tilts)
    // (and backing on to something one looks down at what is behind it)
    const float backs = m_game.speed() < -0.5f ? 1.0f : 0.0f;
    m_backs += (backs - m_backs) * eased(seconds, 1.6f);
    const float level = (std::min)(pitch, 0.0f) - 0.34f * m_backs, tilt = (std::max)(pitch, 0.0f);
    const Pnt3f to = along(m_heading + turn, level);
    const Pnt3f over(middle.at.x, middle.at.y + 6.0f, middle.at.z);
    // as far back as nothing is in between
    float back = kBehind;
    if (isles)
        for (float d = 4.0f; d <= kBehind + 2.0f; d += 1.2f)
            if (isles->solidAt(over.x - to.x * d, over.y - to.y * d, over.z - to.z * d))
            {
                back = (std::max)(4.0f, d - 2.5f);
                break;
            }
    // Close quarters and submerged tracks favour the front seat.
    // Wait for open space to persist before pulling back past a tunnel mouth.
    if (m_autoRide && m_autoView)
    {
        const bool tight =
            back < kBehind * 0.7f || middle.at.y < 0 || m_game.fork() >= 0 ||
            (m_game.railsEnd() >= 0 && m_game.route().length() - m_game.distance() < 100.f);
        m_openFor = tight ? 0.f : m_openFor + seconds;
        if (tight || m_openFor >= 2.5f)
            m_inside = tight;
    }
    m_back += (back - m_back) * eased(seconds, back < m_back ? 14.0f : 2.0f);
    m_eye = Pnt3f(over.x - to.x * m_back, over.y - to.y * m_back, over.z - to.z * m_back);
    // At the foot of a hill the rails behind come down through there: over
    // them, and looking down at the train.
    float lift = 0.0f;
    for (float d = 4.0f; d <= m_back + 4.0f; d += 2.0f)
    {
        const Pnt3f rail = m_game.route().place(m_game.distance() - kMiddle - d).at;
        const float part = (std::min)(1.0f, d / m_back);
        const float x = over.x - to.x * d, z = over.z - to.z * d;
        if (hypotf(rail.x - x, rail.z - z) < 7.0f)
            lift = (std::max)(lift, (rail.y + 5.0f - (over.y - to.y * d)) / part);
    }
    m_lift += (lift - m_lift) * eased(seconds, lift > m_lift ? 6.0f : 1.5f);
    // (no higher than the roof of a tunnel)
    float up = m_lift;
    if (isles)
        for (float d = 0.6f; d <= m_lift + 1.2f; d += 0.6f)
            if (isles->solidAt(m_eye.x, m_eye.y + d, m_eye.z))
            {
                up = (std::min)(up, (std::max)(0.0f, d - 1.8f));
                break;
            }
    // (over the waves, but down with the train where its tube goes under)
    m_eye.y = (std::max)(m_eye.y + up, (std::min)(1.0f, middle.at.y + 3.0f));
    m_forward = Pnt3f(over.x - m_eye.x, over.y - m_eye.y, over.z - m_eye.z);
    m_forward.normalize();
    if (tilt > 0.0f)
        m_forward = along(m_heading + turn, asinf(m_forward.y) + tilt);
    // From the train's front: over the engine, tipping with the rails.
    const bool cinematic = m_autoRide && m_autoView;
    const float previousSeat = m_seat;
    m_seat += ((m_inside ? 1.0f : 0.0f) - m_seat) * eased(seconds, cinematic ? 3.f : 7.f);
    if (m_inside ? m_seat < 0.999f : m_seat > 0.001f)
        m_seat += (m_inside ? 1.0f : -1.0f) * (std::min)(cinematic ? seconds * 0.18f : seconds,
                                                         fabsf((m_inside ? 1.0f : 0.0f) - m_seat));
    // Move the neutral pitch with the seat, preserving the player's mouse offset.
    if (cinematic)
        m_pitch =
            (std::clamp)(m_pitch + (m_seat - previousSeat) * (kCabPitch - kLookDown), -1.2f, 0.5f);
    if (m_seat > 0.001f)
    {
        float behind = kSeat, eyes = kEyes;
        if (const std::vector<int> &cars = m_game.works().coupled(); m_dome)
            if (const auto car = std::find(cars.begin(), cars.end(), HandWorks::VIEW_CAR);
                car != cars.end())
            {
                behind = TrainModel::kGrandEngine +
                         TrainModel::kGrandCoach * (static_cast<float>(car - cars.begin()) + 0.5f);
                eyes = kGlassEyes;
            }
        const RailRoute::Place seat = m_game.route().place(m_game.distance() - behind);
        const float rises = asinf((std::min)(1.0f, (std::max)(-1.0f, seat.forward.y)));
        const float looks = atan2f(seat.forward.z, seat.forward.x);
        const Pnt3f eye(seat.at.x - seat.forward.y * cosf(looks) * eyes,
                        seat.at.y + eyes * cosf(rises),
                        seat.at.z - seat.forward.y * sinf(looks) * eyes);
        m_eye = mixed(m_eye, eye, m_seat);
        m_forward =
            mixed(m_forward,
                  along(looks + turn, (std::min)(1.4f, (std::max)(-1.4f, rises + pitch))), m_seat);
        m_forward.normalize();
    }
    if (m_jolt > 0.0f) // (a car has come up against it: through the whole train)
    {
        const Pnt3f on = middle.forward;
        const float shakes = 0.9f * m_jolt * m_jolt * sinf(34.0f * m_jolt);
        m_eye = m_eye + on * shakes;
        m_eye.y += 0.25f * m_jolt * sinf(57.0f * m_jolt);
    }
    const float fast = smooth(80.0f, 145.0f, fabsf(m_game.speed()));
    m_fov += (kFov + 14.0f * fast - m_fov) * eased(seconds, 2.5f);
}

void JourneyPlay::lookBy(float dx, float dy)
{
    const float fine = FlyCam::mouseDegreesPerPixel / kDegrees;
    m_gaze = remainderf(m_gaze + dx * fine, 6.2831853f);
    m_gazeUp = (std::min)(1.45f, (std::max)(-1.45f, m_gazeUp - dy * fine));
}

// Out of one's own eyes, or from behind.
void JourneyPlay::walkCamera(float seconds)
{
    m_forward = along(m_gaze, m_gazeUp);
    m_eye = m_player.eye();
    const float fast = m_player.gliding() ? smooth(25.0f, 110.0f, m_player.speed()) : 0.0f;
    m_fov += (kFov + 14.0f * fast - m_fov) * eased(seconds, 2.5f);
    if (!m_behind)
    {
        m_behindBy = 0.0f;
        return;
    }
    VulkanScene *const world = scene();
    const Archipelago *const isles = world ? world->archipelago() : nullptr;
    const float wants = m_player.gliding() ? 24.0f : 13.0f;
    m_eye.y += 1.6f;
    float back = wants;
    for (float d = 1.0f; isles && d <= wants + 1.0f; d += 0.8f)
        if (isles->solidAt(m_eye.x - m_forward.x * d, m_eye.y - m_forward.y * d,
                           m_eye.z - m_forward.z * d))
        {
            back = (std::max)(0.6f, d - 1.4f);
            break;
        }
    // (at once out of a wall, slowly away again)
    m_behindBy = back < m_behindBy ? back : m_behindBy + (back - m_behindBy) * eased(seconds, 4.0f);
    m_eye = Pnt3f(m_eye.x - m_forward.x * m_behindBy, m_eye.y - m_forward.y * m_behindBy,
                  m_eye.z - m_forward.z * m_behindBy);
    // (over the waves, unless one is far enough below them: then under them)
    const bool below = m_player.eye().y < PlayerController::kSea;
    if (below && m_player.diving())
        m_eye.y = (std::min)(m_eye.y, PlayerController::kSea - 0.8f);
    else if (!below)
        m_eye.y = (std::max)(m_eye.y, 0.4f);
}

void JourneyPlay::moveCamera(float seconds)
{
    SceneCameras &cameras = m_tw.trainView->cameras;
    if (m_cutscene.playing())
    {
        const ExpeditionCutscene::Camera &camera = m_cutscene.camera();
        m_eye = camera.eye;
        m_forward = camera.forward;
        m_fov = camera.fov;
    }
    else
        ownCamera(seconds);
    // Someone gets on: from the other side of the rails.
    if (const float look = m_cutscene.watching(); look > 0.0f && m_mode == Mode::Ride)
    {
        const ExpeditionCutscene::Camera &camera = m_cutscene.camera();
        m_eye = mixed(m_eye, camera.eye, look);
        m_forward = mixed(m_forward, camera.forward, look);
        m_forward.normalize();
    }
    if (m_change < 1.0f)
    {
        // (a scene takes its time)
        m_change = (std::min)(1.0f, m_change + seconds / (m_cutscene.playing() ? 2.5f : 0.7f));
        const float t = smooth(0.0f, 1.0f, m_change);
        m_eye = mixed(m_fromEye, m_eye, t);
        m_forward = mixed(m_fromForward, m_forward, t);
        m_forward.normalize();
    }
    cameras.hold(m_eye, m_forward,
                 m_mode == Mode::Ride && !m_cutscene.playing()
                     ? m_fov + (m_cutscene.camera().fov - m_fov) * m_cutscene.watching()
                     : m_fov);
}

// As the player looks, wherever they are.
void JourneyPlay::ownCamera(float seconds)
{
    SceneCameras &cameras = m_tw.trainView->cameras;
    // The train's way, eased, so the camera swings after it.
    const RailRoute::Place middle = m_game.route().place(m_game.distance() - kMiddle);
    const float heading = atan2f(middle.forward.z, middle.forward.x);
    const float swing = remainderf(heading - m_heading, 6.2831853f) * eased(seconds, 2.2f);
    m_heading += swing;
    // Looking to the side the train then turns to, it goes on looking there
    // until the train goes that way too: what one steers for stays in sight.
    if (swing * m_turn > 0.0f)
        m_turn -= fabsf(swing) < fabsf(m_turn) ? swing : m_turn;
    switch (m_mode)
    {
    case Mode::Ride:
        rideCamera(seconds, middle);
        break;
    case Mode::Foot:
        walkCamera(seconds);
        break;
    case Mode::Drone:
        m_eye = m_drone.at();
        m_forward = along(m_gaze, m_gazeUp);
        m_fov += (kFov - m_fov) * eased(seconds, 4.0f);
        break;
    case Mode::Look:
        cameras.flyCam.position(m_eye.x, m_eye.y, m_eye.z);
        cameras.flyCam.forward(m_forward.x, m_forward.y, m_forward.z);
        m_fov += (kFov - m_fov) * eased(seconds, 4.0f);
        break;
    }
    // A great lamp lights: a look at all of it, from above the train. (On the
    // expedition that is part of a reunion.)
    const float since = m_game.sinceLit();
    const float show = smooth(0.4f, 2.6f, since) * (1.0f - smooth(9.5f, 12.0f, since));
    if (show <= 0.0f || m_mode != Mode::Ride || m_game.expedition())
        return;
    const Pnt3f &lamp = m_game.lamp();
    float ax = middle.at.x - lamp.x, az = middle.at.z - lamp.z;
    const float away = (std::max)(1.0f, hypotf(ax, az));
    ax /= away;
    az /= away;
    const float back = (std::max)(150.0f, away + 60.0f) + 3.0f * since;
    const float round = 0.03f * since;
    Pnt3f eye(lamp.x + (ax * cosf(round) - az * sinf(round)) * back,
              middle.at.y + 46.0f + 1.5f * since,
              lamp.z + (az * cosf(round) + ax * sinf(round)) * back);
    if (const Archipelago *const isles = m_begun && scene() ? scene()->archipelago() : nullptr)
        eye.y = (std::max)(eye.y, isles->ground(eye.x, eye.z) + 20.0f); // (over the hills)
    Pnt3f to(lamp.x - eye.x, lamp.y - 26.0f - eye.y, lamp.z - eye.z);
    to.normalize();
    m_eye = mixed(m_eye, eye, show);
    m_forward = mixed(m_forward, to, show);
    m_forward.normalize();
}

//************************************************************************
//
// * --journey: a simple player. demo(seconds) plays that long at once,
//   demo(-seconds) only does what it does next
//========================================================================
void JourneyPlay::demo(float seconds)
{
    if (seconds > 0.0f)
    {
        constexpr float kPiece = 1.0f / 30.0f;
        const bool itself = m_playsItself;
        m_playsItself = true;
        for (float at = 0.0f; at < seconds; at += kPiece)
            advance(kPiece);
        m_playsItself = itself;
        return;
    }
    if (!m_cutscene.playing())
        m_rider.play(m_game);
}

//************************************************************************
//
// * On foot
//========================================================================
// What is there for who walks: the blocks but not the leaves, the decks of the
// player's own rails, the sea and the lakes.
void JourneyPlay::meetWorld()
{
    const auto isles = [this]() -> const Archipelago * {
        VulkanScene *const world = scene();
        return world ? world->archipelago() : nullptr;
    };
    PlayerController::World world;
    world.reach = RailNetwork::kEast;
    world.solid = [isles](float x, float y, float z) {
        const Archipelago *const land = isles();
        if (!land)
            return y < Archipelago::bareGround(x, z);
        const int block = land->blockAt(x, y, z);
        return block != Land::AIR && block != Land::WATER && !Land::isLeafBlock(block);
    };
    world.ground = [isles](float x, float z) {
        const Archipelago *const land = isles();
        return land ? land->ground(x, z) : Archipelago::bareGround(x, z);
    };
    world.water = [isles](float x, float y, float z) {
        constexpr float kBlock = PlayerController::kBlock, kSea = PlayerController::kSea;
        const Archipelago *const land = isles();
        if (land && land->blockAt(x, y, z) == Land::WATER)
        {
            float top = (floorf(y / kBlock) + 1.0f) * kBlock;
            for (int i = 0; i < 8 && land->blockAt(x, top + 0.1f, z) == Land::WATER; ++i)
                top += kBlock;
            return top - 0.3f;
        }
        if (y >= kSea)
            return PlayerController::kDry;
        if (!land)
            return kSea;
        // dry: in the tube on its bed, and under the ground of the islands (not
        // under a reef or a wreck)
        if (RealmRails::keepsSeaOut(x, y, z,
                                    land->bridgeBreaks() & Archipelago::kOvergrown
                                        ? RealmRails::WEATHERED
                                        : RealmRails::INTACT))
            return PlayerController::kDry;
        for (float up = y + kBlock; land->ground(x, z) > kSea && up < kSea + kBlock; up += kBlock)
            if (land->solidAt(x, (std::min)(up, kSea), z))
                return PlayerController::kDry;
        return kSea;
    };
    world.ripple = [this](float x, float z, float strength) { ripple(x, z, strength); };
    world.rails = [this](float x, float low, float high, float z) {
        return !offSpan(x, z) && m_game.net().railBlocks(x, low, high, z);
    };
    ExpeditionCutscene::World seen;
    seen.solid = [isles](float x, float y, float z) {
        const Archipelago *const land = isles();
        return land && land->solidAt(x, y, z);
    };
    seen.ground = world.ground;
    m_cutscene.setWorld(std::move(seen));
    m_player.setWorld(std::move(world));

    warmAir();
}

// Warm air: over the springs, the balloons' burners, the volcano.
void JourneyPlay::warmAir()
{
    struct Warm
    {
        Realm::SiteName where;
        float radius, high, strength;
    };
    static constexpr Warm kPlaces[] = {{Realm::SPRINGS_TOWN, 85.0f, 210.0f, 15.0f},
                                       {Realm::BALLOON_VALLEY, 100.0f, 230.0f, 16.0f},
                                       {Realm::PAINTED_SPRINGS, 70.0f, 190.0f, 14.0f},
                                       {Realm::FIRE_MOUNTAIN, 80.0f, 280.0f, 20.0f}};
    m_thermals.clear();
    for (const Warm &warm : kPlaces)
    {
        const Realm::Site &site = Realm::site(warm.where);
        m_thermals.push_back({site.x, site.z, warm.radius, site.level + warm.high, warm.strength});
    }
    // The fire on the crag, for good: from over it one gets to the tips of the
    // pagoda and of the Harbour Light.
    m_fireWarms = m_game.works().any() && m_game.works().done(WorkPlaces::BEACON_GATE);
    if (m_fireWarms)
    {
        const WorkPlaces::Point fire = WorkPlaces::control(WorkPlaces::BEACON_GATE).at;
        m_thermals.push_back({fire.x, fire.z, 46.0f, 420.0f, 17.0f});
    }
    m_player.setThermals(m_thermals);
}

// The player's own rails round there: what they lie on is not among the blocks.
void JourneyPlay::feelDeck(const Pnt3f &at)
{
    constexpr float kNear = 16.0f;
    m_deck.clear();
    for (const Stood &stood : m_stood)
    {
        const RailNetwork::Rails &rails = *stood.rails;
        if (at.x < rails.low[0] - kNear || at.x > rails.high[0] + kNear ||
            at.z < rails.low[1] - kNear || at.z > rails.high[1] + kNear)
            continue;
        for (const RailNetwork::Rails::Sample &sample : rails.samples)
            if (fabsf(sample.at.x - at.x) < kNear && fabsf(sample.at.z - at.z) < kNear &&
                fabsf(sample.at.y - at.y) < 2.0f * kNear)
                m_deck.push_back(sample.at);
    }
}

// Room to stand beside the rails there, about as high as they are.
bool JourneyPlay::standBeside(const Pnt3f &rails, const Pnt3f &forward, Pnt3f &feet)
{
    feelDeck(rails);
    const float flat = (std::max)(0.05f, hypotf(forward.x, forward.z));
    float best = 1.0e9f;
    for (const float side : {5.0f, -5.0f, 6.5f, -6.5f, 8.5f, -8.5f, 0.0f})
        for (float up = 4.0f; up > -9.0f; up -= 0.25f)
        {
            const Pnt3f at(rails.x - forward.z / flat * side, rails.y + up,
                           rails.z + forward.x / flat * side);
            if (at.y < PlayerController::kSea - 1.0f || !m_player.fits(at) ||
                m_player.fits(Pnt3f(at.x, at.y - 0.3f, at.z)))
                continue;
            // (on the rails themselves only where there is nothing beside them)
            const float worse =
                fabsf(up + kDeck) + 0.2f * fabsf(side) + (side == 0.0f ? 20.0f : 0.0f);
            if (worse < best)
            {
                best = worse;
                feet = at;
            }
        }
    return best < 1.0e8f;
}

void JourneyPlay::afoot()
{
    m_call.stop();
    m_gaze = m_faces = atan2f(m_forward.z, m_forward.x);
    m_gazeUp = (std::max)(-0.6f, (std::min)(0.4f, asinf(m_forward.y) + 0.1f));
    m_afoot = true;
    tellBody(); // (and the train brakes)
    change(Mode::Foot);
    m_planted = -1;
}

// E on the train: beside it, once it is slow; at an anchor in any case.
void JourneyPlay::stepOff()
{
    if (m_game.meeting())
        return;
    const float speed = fabsf(m_game.speed());
    bool anchor = false;
    for (float back : {0.0f, 20.0f, 40.0f, -20.0f})
    {
        const Pnt3f at = m_game.route().place(m_game.distance() - back).at;
        for (const RailNetwork::Anchor &each : m_game.net().anchors())
            anchor = anchor || hypotf(each.at.x - at.x, each.at.z - at.z) < 24.0f;
    }
    if (speed > kSlowEnough && !anchor)
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        m_hud.say("Too fast to step off: [X] brakes, [Space] jumps");
        return;
    }
    Pnt3f feet;
    bool room = false;
    // Require a spot beside the track. A route sample past the end can clamp to the engine.
    for (float back : {6.0f, 14.0f, 22.0f, 30.0f, -7.0f, 42.0f})
    {
        const RailRoute::Place place = m_game.route().place(m_game.distance() - back);
        if (standBeside(place.at, place.forward, feet) &&
            hypotf(feet.x - place.at.x, feet.z - place.at.z) > 3.0f)
        {
            room = true;
            break;
        }
    }
    if (!room) // (over the sea, on a bridge as narrow as the rails: a hop)
    {
        const RailRoute::Place front = m_game.front();
        feet = Pnt3f(front.at.x + front.forward.x * 3.4f, front.at.y + 2.6f,
                     front.at.z + front.forward.z * 3.4f);
    }
    m_player.place(feet);
    afoot();
    JourneySound::ring(JourneySound::Bell::Aboard);
}

// Space on a train under way: up and off it, on as fast as it went.
void JourneyPlay::jumpOff()
{
    if (m_game.meeting())
        return;
    const float speed = m_game.speed();
    if (fabsf(speed) < kSlowEnough)
    {
        m_hud.say("[E]  Step off");
        return;
    }
    const RailRoute::Place place = m_game.route().place(m_game.distance() - kSeat);
    feelDeck(place.at);
    m_player.eject(Pnt3f(place.at.x, place.at.y + TrainModel::kGrandTop + 0.3f, place.at.z),
                   speed < 0.0f ? place.forward * -1.0f : place.forward, fabsf(speed));
    afoot();
    JourneySound::ring(JourneySound::Bell::Rush);
}

bool JourneyPlay::besideTrain() const
{
    const Pnt3f feet = m_player.feet();
    for (float back = 0.0f; back <= m_game.train() + 6.0f; back += 5.0f)
    {
        const Pnt3f at = m_game.route().place(m_game.distance() - back).at;
        if (hypotf(at.x - feet.x, at.z - feet.z) < kBoards && fabsf(at.y - feet.y) < kBoards)
            return true;
    }
    return false;
}

// E at rails: the train is there, whatever else it did (but not where something
// shut is in its way: JourneyGame::trainReach()).
void JourneyPlay::board()
{
    const Pnt3f feet = m_player.feet();
    if (!besideTrain())
    {
        const TrainCall::Stop stop =
            TrainCall::nearestRails(m_game.net(), feet, kBoards, true, m_game.trainReach());
        if (stop.none() || m_game.meeting() || !TrainCall::put(m_game, stop, along(m_gaze, 0.0f)))
        {
            JourneySound::ring(JourneySound::Bell::Refused);
            m_hud.say(!stop.none()     ? "Someone gets on: a moment"
                      : m_deck.empty() ? "No rails here.  Hold [R]: the train comes to the nearest"
                                       : "The train cannot get to these rails yet");
            return;
        }
    }
    m_call.stop();
    m_afoot = false;
    tellBody();
    const Pnt3f on = m_game.front().forward;
    m_heading = atan2f(on.z, on.x);
    change(Mode::Ride);
    JourneySound::ring(JourneySound::Bell::Aboard);
}

// R held: out of the water to the rails; or the train comes.
void JourneyPlay::call()
{
    const int anchor = TrainCall::nearestAnchor(m_game.net(), m_player.feet(), m_game.trainReach());
    const RailNetwork::Anchor *const at = m_game.net().anchor(anchor);
    if (!at || m_game.meeting())
        return;
    if (m_player.mode() == PlayerController::Mode::Swim)
    {
        Pnt3f feet;
        if (!standBeside(at->at, at->way, feet))
            feet = Pnt3f(at->at.x, at->at.y + 0.5f, at->at.z);
        m_player.place(feet);
        change(Mode::Foot);
        JourneySound::ring(JourneySound::Bell::Points);
        return;
    }
    const Pnt3f feet = m_player.feet(), train = m_game.front().at;
    const int away = static_cast<int>(hypotf(at->at.x - feet.x, at->at.z - feet.z));
    char text[96];
    if (m_call.coming() || hypotf(train.x - at->at.x, train.z - at->at.z) < 50.0f)
        snprintf(text, sizeof(text), "The train is there already, %d m from here", away);
    else if (m_call.start(m_game, anchor))
    {
        JourneySound::ring(JourneySound::Bell::Whistle);
        snprintf(text, sizeof(text), "The train comes to the nearest rails, %d m from here", away);
    }
    else
        return;
    m_hud.say(text, 4.0f);
}

// Into the sea before one: its rings run out, and wind the spring of a tide
// gate they come to.
void JourneyPlay::throwStone()
{
    Pnt3f at;
    const float away = sight(at);
    if (!scene() || away < 0.0f || away > kStoneReach || at.y >= 0.0f)
        return;
    scene()->dropStoneAt(at.x, at.z, 1.0f);
    if (m_game.expedition())
        m_game.progress().splash(WaterWaves::stone(at.x, at.z));
}

// Whoever swims stirs the sea, a stroke about a quarter as much as a stone.
void JourneyPlay::ripple(float x, float z, float strength)
{
    if (scene())
        scene()->dropStoneAt(x, z, strength);
}

int JourneyPlay::heldBy(int key)
{
    switch (key)
    {
    case 'w':
    case Key::Up:
        return Ahead;
    case 's':
    case Key::Down:
        return Back;
    case 'a':
    case Key::Left:
        return ToLeft;
    case 'd':
    case Key::Right:
        return ToRight;
    case ' ':
        return Rise;
    case Key::ShiftL:
    case Key::ShiftR:
        return Sink;
    case Key::ControlL:
    case Key::ControlR:
        return Fast;
    default:
        return -1;
    }
}

void JourneyPlay::walk(float seconds)
{
    const auto way = [this](Held on, Held back) {
        return (m_held[on] ? 1.0f : 0.0f) - (m_held[back] ? 1.0f : 0.0f);
    };
    PlayerController::Input input;
    input.heading = m_gaze;
    if (m_mode == Mode::Foot)
    {
        input.ahead = way(Ahead, Back);
        input.aside = way(ToRight, ToLeft);
        input.rise = m_held[Rise];
        input.pitch = m_gazeUp;
        const bool lower = m_held[Sink] || m_held[Fast];
        const bool swims = m_player.mode() == PlayerController::Mode::Swim;
        // (in the water both of the keys to run with go down; who swims on for
        // a while gets into a faster stroke by themselves)
        m_strokes =
            swims && (input.ahead != 0.0f || input.aside != 0.0f) ? m_strokes + seconds : 0.0f;
        input.sink = swims && lower;
        input.fast = swims ? m_strokes > kWarmsUp : lower;
        m_onFootFor += seconds;
    }
    else
        m_strokes = 0.0f;
    feelDeck(m_player.feet());
    const bool glided = m_player.gliding();
    m_player.advance(seconds, input);
    if (m_player.gliding() && !glided)
        JourneySound::ring(JourneySound::Bell::Lever);
    const Pnt3f &velocity = m_player.velocity();
    if (m_player.speed() > 2.0f)
        m_faces += remainderf(atan2f(velocity.z, velocity.x) - m_faces, 6.2831853f) *
                   eased(seconds, 10.0f);
    // (a diver lies along the way they go)
    const float tips = m_player.diving() ? atan2f(velocity.y, m_player.speed() + 3.0f) : 0.0f;
    m_tips += (tips - m_tips) * eased(seconds, 4.0f);
    m_byRails = besideTrain() || !TrainCall::nearestRails(m_game.net(), m_player.feet(), kBoards,
                                                          true, m_game.trainReach())
                                      .none();
    if (m_calling >= 0.0f)
    {
        const bool shortOf = m_calling < kCallSeconds;
        m_calling += seconds;
        if (shortOf && m_calling >= kCallSeconds)
            call();
    }
}

void JourneyPlay::fly(float seconds)
{
    const auto way = [this](Held on, Held back) {
        return (m_held[on] ? 1.0f : 0.0f) - (m_held[back] ? 1.0f : 0.0f);
    };
    const int lamps = static_cast<int>(m_game.beacons().size());
    if (m_game.expedition())
        m_drone.setRadius(m_game.abilities().droneRadius, JourneyGame::kFurthestSignal);
    else // (each great lamp takes the signal further, the last ones no more)
        m_drone.setUpgrades((m_game.beaconsLit() * DroneBuilder::kUpgrades + lamps - 1) /
                            (std::max)(1, lamps));
    m_drone.setBody(m_afoot ? m_player.feet() : m_game.front().at);
    m_drone.survey(m_game.net());
    DroneBuilder::Input input;
    input.heading = m_gaze;
    input.ahead = way(Ahead, Back);
    input.aside = way(ToRight, ToLeft);
    input.up = way(Rise, Sink);
    input.fast = m_held[Fast];
    VulkanScene *const world = scene();
    const Archipelago *const isles = world ? world->archipelago() : nullptr;
    const auto ground = [isles](float x, float z) {
        return isles ? isles->ground(x, z) : Archipelago::bareGround(x, z);
    };
    m_drone.advance(seconds, input, ground);
    // The edge on the ground, worked out again only when it is another or seen
    // from somewhere else.
    const auto moved = [](const Pnt3f &a, const Pnt3f &b) { return hypotf(a.x - b.x, a.z - b.z); };
    const Pnt3f &at = m_drone.at(), body = m_drone.circle(0).at;
    if (m_edgeOf == m_game.net().version() && m_edgeWide == m_drone.radius() &&
        moved(at, m_edgeAt) < 30.0f && moved(body, m_edgeBody) < 8.0f)
        return;
    m_edgeOf = m_game.net().version();
    m_edgeWide = m_drone.radius();
    m_edgeAt = at;
    m_edgeBody = body;
    m_edge = m_drone.outline(at, 260.0f);
    for (DroneBuilder::Stroke &stroke : m_edge)
        for (Pnt3f *const end : {&stroke.a, &stroke.b})
            end->y = (std::max)(0.0f, ground(end->x, end->z)) + 1.0f;
}

//************************************************************************
//
// * Keys and mouse
//========================================================================
bool JourneyPlay::key(const InputEvent &e)
{
    if (!m_active || !m_begun)
        return false;
    FlyCam &fly = m_tw.trainView->cameras.flyCam;
    const int key = e.key >= 'A' && e.key <= 'Z' ? e.key - 'A' + 'a' : e.key;
    const int held = heldBy(key);
    // (at any time, in a scene too; once, however long it is held)
    if (e.type == InputType::KeyDown && ((key == Key::F + 9 && key == m_down) || m_tests.key(key)))
    {
        m_laying = false;
        m_down = key == Key::F + 9 ? key : m_down;
        m_tw.damageMe();
        return true;
    }
    // A scene has the train: Space held skips it.
    if (key == ' ' && e.type == InputType::KeyDown &&
        (m_cutscene.playing() || (m_game.meeting() && !m_afoot)))
    {
        m_cutscene.hold(true);
        m_down = key;
        return true;
    }
    if (key == ' ' && e.type == InputType::KeyUp)
        m_cutscene.hold(false);
    if (m_cutscene.playing() && e.type == InputType::KeyDown)
    {
        m_down = key;
        return held >= 0 || (key >= 'a' && key <= 'z') || key == Key::Tab;
    }
    if (e.type == InputType::KeyUp)
    {
        if (key == m_down)
            m_down = 0;
        if (held >= 0)
            m_held[held] = false;
        if (key == 'f')
            plant();
        else if (key == 'r')
            m_calling = -1.0f;
        else if (key == 'e')
            m_grips = false;
        else if (key == 't')
            m_watch = false;
        fly.handle(e);
        return false;
    }
    if (e.type != InputType::KeyDown)
        return false;
    const bool again = key == m_down; // (it repeats while it is held)
    m_down = key;
    if (held >= 0) // (whatever it does now: it may be held into another mode)
        m_held[held] = true;
    if ((e.state & Mod::Ctrl) != 0 && (key == 'z' || key == 'y'))
    {
        this->again(key == 'z');
        return true;
    }
    if (m_mode == Mode::Look && key != 'g' && key != 'm' && key != 't' && key != Key::Tab)
        return fly.handle(e) != 0;
    if (again)
        return true;
    switch (key)
    {
    case Key::Tab:
        sendDrone();
        return true;
    case 'm':
        m_laying = false;
        m_showsMap = !m_showsMap;
        return true;
    case 't': // (an ordinary journey has no watch: there it stops the time)
        m_watch = m_game.expedition();
        return m_watch;
    case 'g':
        lookRound();
        return true;
    case 'v':
    case Key::F + 5: // (as in Minecraft)
        switchView();
        return true;
    case Key::Enter:
        if (!lessons() || !m_lesson.on())
            return false;
        m_lesson.dismiss();
        return true;
    default:
        break;
    }
    if (m_mode == Mode::Drone)
        return held >= 0;
    if (m_mode == Mode::Foot)
        return step(key);
    if (drive(key))
        return true;
    switch (key)
    {
    case 'b':
        sendDrone();
        return true;
    case 'r':
        m_autoRide = false;
        if (m_game.turnRound())
        {
            JourneySound::ring(JourneySound::Bell::Points);
            sitBack();
        }
        return true;
    case Key::Home:
        if (m_autoRide && !m_autoView)
        {
            m_autoView = true;
            m_dome = false;
            m_openFor = 0.0f;
            m_hud.say("Auto camera on", 1.5f);
        }
        sitBack();
        return true;
    default:
        return false; // (F11 and the like go on)
    }
}

// Esc while a scene plays: held it skips it, and only a tap is the menu's.
bool JourneyPlay::escape(bool down)
{
    if (down)
    {
        if (m_escaping) // (it repeats; and it may still be down after the scene)
            return true;
        if (!m_active || !m_begun ||
            !(m_cutscene.playing() || (m_game.meeting() && !m_afoot && !deeper())))
            return false;
        m_escaping = true;
        m_cutscene.hold(true);
        return true;
    }
    if (!m_escaping)
        return false;
    m_escaping = false;
    const bool tap = m_cutscene.held() * ExpeditionCutscene::kHold < kTap;
    const bool still = m_cutscene.playing() || m_game.meeting();
    m_cutscene.hold(false);
    return tap && still;
}

// The keys on foot; those that are held are walk()'s.
bool JourneyPlay::step(int key)
{
    using Did = PlayerController::Did;
    switch (key)
    {
    case ' ':
        if (const Did did = m_player.jump(); did == Did::Opened || did == Did::Stowed)
            JourneySound::ring(JourneySound::Bell::Lever);
        return true;
    case 'e':
        if (!grip())
            board();
        return true;
    case 'r':
        m_calling = 0.0f;
        return true;
    case 'f': {
        // on from the anchor set last, unless one has walked on since
        const auto near = [this](int id) {
            const RailNetwork::Anchor *const anchor = m_game.net().anchor(id);
            const Pnt3f &feet = m_player.feet();
            return anchor && hypotf(anchor->at.x - feet.x, anchor->at.z - feet.z) < kFollowed;
        };
        if (m_from.none())
            m_from.anchor = m_planted;
        if (m_from.anchor >= 0 && !near(m_from.anchor))
            m_from = RailNetwork::Spot();
        m_planting = true;
        m_aimed = -1;
        return true;
    }
    case 'b':
        throwStone();
        return true;
    default:
        return heldBy(key) >= 0;
    }
}

// The train stands where the rails end.
bool JourneyPlay::endsHere() const
{
    return m_game.standing() && m_game.railsEnd() >= 0 &&
           m_game.route().length() - m_game.distance() <= 1.2f;
}

bool JourneyPlay::drive(int key)
{
    using Bell = JourneySound::Bell;
    if (key == 'p')
    {
        if (m_autoRide)
        {
            m_autoRide = false;
            m_hud.say("Manual control   [W/S] Speed   [X] Brake");
        }
        else if (m_game.meeting() || !m_game.autoRide())
        {
            m_hud.say(endsHere() ? "[Left click] Build and ride   [Tab] Drone"
                      : m_game.stoppedBy() >= 0
                          ? "The way is shut.  [E] Step off and open it by hand"
                          : "Wait until the train is ready to move forward");
        }
        else
        {
            m_autoRide = m_autoView = true;
            m_dome = false;
            m_openFor = 0.0f;
            sitBack();
            m_hud.say("Auto Ride on", 1.5f);
        }
        return true;
    }
    if (key == 'w' || key == 's' || key == 'x' || key == 'c' || key == Key::Up ||
        key == Key::Down || key == Key::ShiftL || key == Key::ShiftR)
        m_autoRide = false;
    const int before = m_game.lever();
    const bool coasted = m_game.coasts();
    switch (key)
    {
    case 'w':
    case Key::Up:
        m_game.faster();
        m_hud.caption(JourneyHud::DARK);
        break;
    case 's':
    case Key::Down:
        m_game.slower();
        break;
    case 'x':
        m_laying = false;
        m_game.brake();
        break;
    case ' ':
        jumpOff();
        return true;
    case 'e':
        stepOff();
        return true;
    case 'c':
        m_game.coast();
        if (m_game.coasts())
            m_hud.say("Rolling free: the slopes decide.  [C] or [W]  Engine on");
        break;
    case Key::ShiftL:
    case Key::ShiftR:
        if (!m_game.rush())
        {
            JourneySound::ring(Bell::Refused);
            m_hud.say("Not enough steam: roll with [C], or drive slower");
        }
        else if (m_game.rushes())
            JourneySound::ring(Bell::Rush);
        return true;
    case 'h':
        if (m_game.whistle())
            JourneySound::ring(Bell::Whistle);
        return true;
    case 'a':
    case Key::Left:
        turn(-1);
        return true;
    case 'd':
    case Key::Right:
        turn(1);
        return true;
    default:
        return false;
    }
    if (m_game.lever() != before || m_game.coasts() != coasted)
        JourneySound::ring(Bell::Lever);
    return true;
}

bool JourneyPlay::mouse(const InputEvent &e)
{
    if (!m_active)
        return false;
    TrainView &view = *m_tw.trainView;
    switch (e.type)
    {
    case InputType::Unfocus:
    case InputType::Hide:
        m_away = true;
        m_laying = false;
        // (the keys that are held never come up here)
        m_down = 0;
        std::fill(std::begin(m_held), std::end(m_held), false);
        m_planting = false;
        m_calling = -1.0f;
        m_watch = m_escaping = false;
        m_cutscene.hold(false);
        view.cameras.flyCam.stop();
        view.setMouseCaptured(false);
        return true;
    case InputType::Focus:
        m_away = false;
        return true;
    case InputType::Move:
    case InputType::Drag: {
        if (m_tests.opened() && e.type == InputType::Drag && !m_cutscene.playing())
        {
            // (the cursor is free for the panel: dragging turns the view)
            const auto x = static_cast<float>(m_dragX - e.x), y = static_cast<float>(m_dragY - e.y);
            m_dragX = e.x;
            m_dragY = e.y;
            if (m_mode == Mode::Look)
                view.cameras.flyCam.mouseLook(x, y);
            else if (m_mode != Mode::Ride)
                lookBy(x, y);
            else
            {
                m_glanceFor = 0.0f;
                m_turn =
                    remainderf(m_turn + x * FlyCam::mouseDegreesPerPixel / kDegrees, 6.2831853f);
            }
            view.damage(1);
            return true;
        }
        if (!view.mouseIsCaptured())
            return true;
        // the cursor is kept at the centre; its offset is the turn
        const auto dx = static_cast<float>(e.x - view.w() / 2);
        const auto dy = static_cast<float>(e.y - view.h() / 2);
        if (dx == 0.0f && dy == 0.0f)
            return true;
        if (m_cutscene.playing())
            m_cutscene.lookBy(0.6f * dx * FlyCam::mouseDegreesPerPixel / kDegrees,
                              -0.6f * dy * FlyCam::mouseDegreesPerPixel / kDegrees);
        else if (m_mode == Mode::Look)
            view.cameras.flyCam.mouseLook(dx, dy);
        else if (m_mode != Mode::Ride)
            lookBy(dx, dy);
        else
        {
            const float fine = FlyCam::mouseDegreesPerPixel / kDegrees;
            m_glanceFor = 0.0f;
            m_turn = remainderf(m_turn + dx * fine, 6.2831853f);
            m_pitch = (std::min)(0.5f, (std::max)(-1.2f, m_pitch - dy * fine));
        }
        view.centerCursor();
        view.damage(1);
        return true;
    }
    case InputType::Push:
        if (m_away) // (the click that brings the window back only does that)
            m_away = false;
        else if (m_tests.opened()) // (nothing is built beside its panel)
        {
            m_dragX = e.x;
            m_dragY = e.y;
        }
        else if (m_mode == Mode::Look || m_showsMap || m_cutscene.playing())
            return true; // (nothing to be seen there to click at)
        else if (m_begun && m_mode == Mode::Ride && e.button == Mouse::Left)
        {
            m_laying = true;
            extendFromCab(true);
        }
        else if (!chooses() && !(m_mode == Mode::Foot && e.button == Mouse::Right))
            return true; // (nor is anything built by who only rides or walks)
        else if (m_begun && e.button == Mouse::Left)
            build();
        else if (m_begun && e.button == Mouse::Right)
            takeAway();
        else if (m_begun && e.button == Mouse::Middle)
            pick();
        return true;
    case InputType::Wheel:
        if (m_cutscene.playing())
            return true;
        if (m_begun && m_watch && fabsf(e.dy) > 0.01f)
        {
            m_game.progress().watch.turn(e.dy < 0.0f ? kHandStep : -kHandStep);
            JourneySound::ring(JourneySound::Bell::Lever);
        }
        else if (m_begun && m_mode == Mode::Look && fabsf(e.dy) > 0.01f)
        {
            FlyCam &fly = view.cameras.flyCam;
            fly.setSpeed((std::min)(kFastest,
                                    (std::max)(20.0f, fly.speed() * (e.dy < 0.0f ? 1.25f : 0.8f))));
        }
        else if (m_begun && chooses() && fabsf(e.dy) > 0.01f)
            raise(e.dy < 0.0f ? 1 : -1); // (away from you is -dy)
        return true;
    case InputType::Release:
        if (e.button == Mouse::Left)
            m_laying = false;
        return true;
    case InputType::KeyDown:
        // (what key() has no use for is not for the editor or the waves)
        return true;
    default:
        return false;
    }
}

//************************************************************************
//
// * The picture
//========================================================================
void JourneyPlay::light(LightingFrame &frame) const
{
    // (over the rails before the engine, or its boiler would be in the light)
    const RailRoute::Place front = m_game.front();
    Pnt3f at(front.at.x + front.forward.x * 3.4f, front.at.y + front.forward.y * 3.4f + 2.6f,
             front.at.z + front.forward.z * 3.4f);
    float power = 0.25f + 1.6f * m_game.light();
    // (there is only one: far from the train it is the lantern in one's hand)
    const Pnt3f feet = m_player.shown();
    if (m_afoot && hypotf(at.x - feet.x, at.z - feet.z) > 60.0f)
    {
        at = feet;
        power = 0.6f;
    }
    frame.lampPosition[0] = at.x;
    frame.lampPosition[1] = at.y + 3.0f;
    frame.lampPosition[2] = at.z;
    constexpr float kTint[3] = {1.0f, 0.62f, 0.24f};
    for (int k = 0; k < 3; ++k)
        frame.lampColor[k] = power * kTint[k];
}

SeaPlan::Wake JourneyPlay::wake() const
{
    // (the old days are awake all over)
    return m_cutscene.playing() && !m_game.expedition() ? SeaPlan::Wake() : m_game.wake();
}

namespace
{
// Someone standing there, looking that way: their hips (TrainModel::person()).
// `tips`: with their front so far up (radians).
void standing(const Pnt3f &hips, float looks, float out[16], float tips = 0.0f)
{
    // (a rider looks along their third axis, the first to their left)
    const float c = cosf(looks), s = sinf(looks), ct = cosf(tips), st = sinf(tips);
    const float all[16] = {s,      0.0f, -c,     0.0f, -c * st, ct,     -s * st, 0.0f,
                           c * ct, st,   s * ct, 0.0f, hips.x,  hips.y, hips.z,  1.0f};
    std::copy(std::begin(all), std::end(all), out);
}

constexpr float kPeopleSeen = 520.0f;
} // namespace

// Who is on the platforms while the opening is there, and which roofs smoke:
// where there is room for them, as soon as the land there is built.
void JourneyPlay::oldDays()
{
    const bool there =
        m_cutscene.kind() == ExpeditionCutscene::Kind::Intro && m_game.era().intactOldBridges();
    if (!there)
    {
        m_crowd.clear();
        m_chimneys.clear();
        return;
    }
    const Archipelago *const isles = scene() ? scene()->archipelago() : nullptr;
    if (!isles || !m_crowd.empty())
        return;
    int home = 0;
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].region == Realm::GLIMMER)
            home = static_cast<int>(i);
    const float floor = Realm::platformOver(RealmRails::placeBeside(home, 0.0f, 0.0f).y);
    const auto at = [&](float along, float side) {
        const RealmRails::Point p = RealmRails::placeBeside(home, along, side);
        return Pnt3f(p.x, floor, p.z);
    };
    // room to stand, and something to stand on
    const auto fits = [&](const Pnt3f &p) {
        for (const float dx : {-0.7f, 0.7f})
            for (const float dz : {-0.7f, 0.7f})
                if (!isles->solidAt(p.x + dx, p.y - 1.0f, p.z + dz) ||
                    isles->solidAt(p.x + dx, p.y + 0.6f, p.z + dz) ||
                    isles->solidAt(p.x + dx, p.y + 3.4f, p.z + dz))
                    return false;
        return true;
    };
    // (the same ones each time)
    unsigned int seed = 4099u;
    const auto some = [&seed](float low, float high) {
        seed = seed * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<float>(seed >> 8 & 0xffffu) / 65535.0f;
    };
    constexpr int kMany = 64;
    std::vector<Commuter> crowd;
    for (int tries = 0; tries < 900 && static_cast<int>(crowd.size()) < kMany; ++tries)
    {
        Commuter one;
        one.waves = tries % 5 < 2;
        const float side =
            (tries % 2 == 0 ? 1.0f : -1.0f) * (one.waves ? some(7.6f, 9.0f) : some(9.6f, 14.6f));
        const float along = some(-68.0f, 66.0f);
        one.from = one.to = at(along, side);
        bool room = fits(one.from);
        for (const Commuter &other : crowd)
            room = room && hypotf(other.from.x - one.from.x, other.from.z - one.from.z) > 2.6f;
        if (!room)
            continue;
        if (!one.waves)
        {
            // as far as there is nothing in the way
            const float way = tries % 4 < 2 ? 1.0f : -1.0f, most = some(14.0f, 36.0f);
            for (float d = 1.0f; d <= most; d += 1.0f)
            {
                const Pnt3f next = at(along + way * d, side);
                if (!fits(next) || fabsf(along + way * d) > 69.0f)
                    break;
                one.to = next;
            }
            one.pace = some(2.4f, 4.2f);
        }
        one.phase = some(0.0f, 40.0f);
        one.who = static_cast<int>(crowd.size()) % TrainModel::kSkinPictures;
        for (unsigned char &tint : one.tint)
            tint = static_cast<unsigned char>(some(150.0f, 255.0f));
        crowd.push_back(one);
    }
    if (crowd.size() < 8) // (it is not built yet)
        return;
    m_crowd = std::move(crowd);
    // the ridges of the roofs round there: each higher than all beside it
    for (float x = -190.0f; x < 330.0f; x += 24.0f)
        for (float z = 30.0f; z < 330.0f; z += 24.0f)
        {
            Pnt3f top(x, 0.0f, z);
            for (float dx = -10.0f; dx <= 10.0f; dx += 2.5f)
                for (float dz = -10.0f; dz <= 10.0f; dz += 2.5f)
                    if (const float high = isles->ground(x + dx, z + dz); high > top.y)
                        top = Pnt3f(x + dx, high, z + dz);
            const bool roof = isles->builtUp(top.x, top.y - 1.0f, top.z);
            const bool hall = fabsf(top.z - 170.0f) < 52.0f && fabsf(top.x - 60.0f) < 76.0f;
            if (roof && !hall && top.y > 42.0f && some(0.0f, 1.0f) < 0.4f)
                m_chimneys.push_back(top);
        }
}

// They walk to and fro, stand a moment at each end and turn round; or wave
// after the train.
void JourneyPlay::crowd(std::vector<TrainModel::Part> &parts) const
{
    constexpr float kRests = 1.6f;  // seconds at each end
    constexpr float kStride = 4.4f; // units, two steps
    const Pnt3f train = m_game.route().place(m_game.distance() - 20.0f).at;
    float hips[16];
    for (const Commuter &one : m_crowd)
    {
        if (hypotf(one.from.x - m_eye.x, one.from.z - m_eye.z) > kPeopleSeen * 0.6f)
            continue;
        const float time = m_time + one.phase;
        const size_t first = parts.size();
        const float dx = one.to.x - one.from.x, dz = one.to.z - one.from.z;
        const float far = hypotf(dx, dz);
        Pnt3f at(one.from.x, one.from.y + TrainModel::hipHeight(), one.from.z);
        if (one.waves || far < 3.0f)
        {
            const float looks = atan2f(train.z - at.z, train.x - at.x);
            standing(at, looks, hips);
            if (one.waves)
                TrainModel::person(one.who, hips, 0.0f, 0.5f + 0.5f * sinf(0.35f * time), time,
                                   parts);
            else
                TrainModel::personPose(one.who, hips, TrainModel::Pose::Idle, 0.0f, 0.0f, time,
                                       parts);
        }
        else
        {
            const float walks = far / one.pace, all = 2.0f * (walks + kRests);
            const float in = fmodf(time, all);
            const bool back = in >= 0.5f * all;
            const float leg = back ? in - 0.5f * all : in;
            const float gone = (std::min)(1.0f, leg / walks);
            const float turns = smooth(0.3f, 1.3f, leg - walks); // (round, before it goes back)
            const float part = back ? 1.0f - gone : gone;
            at.x += dx * part;
            at.z += dz * part;
            const float way = atan2f(dz, dx) + (back ? 3.1415927f : 0.0f) + 3.1415927f * turns;
            standing(at, way, hips);
            const float pace = gone < 1.0f ? 0.42f * smooth(0.0f, 0.4f, leg) : 0.0f;
            TrainModel::personPose(
                one.who, hips, pace > 0.0f ? TrainModel::Pose::Walk : TrainModel::Pose::Idle,
                6.2831853f * fmodf(far * gone / kStride, 1.0f), pace, time, parts);
        }
        // (five skins for all of them: each has clothes of a colour of its own)
        constexpr size_t kHead = 6, kArms = 8, kParts = 12; // as addRider() has them
        if (parts.size() - first == kParts)
            for (size_t i = 0; i < kParts; ++i)
                if (i < kHead || i >= kArms)
                    std::copy(std::begin(one.tint), std::end(one.tint), parts[first + i].colour);
    }
}

// The other train of the opening, as the player's own is drawn.
void JourneyPlay::companion(std::vector<TrainModel::Part> &parts) const
{
    const ExpeditionCutscene::Companion other = m_cutscene.companion();
    if (!other.way || other.way->size() < 4)
        return;
    CTrack track;
    track.points.clear();
    for (const Pnt3f &p : *other.way)
        track.points.push_back(ControlPoint(p));
    track.open = true;
    track.trainU =
        (std::min)(track.lastU(),
                   (std::max)(track.firstU(), other.along / ExpeditionCutscene::Companion::kStep));
    TrainModel::setVehicles(other.cars);
    TrainModel::setSeated(TrainModel::kAllSeated);
    std::vector<TrainModel::Part> all;
    TrainModel::parts(track, TRACK_SPLINE_BSPLINE, m_time, all);
    parts.insert(parts.end(), all.begin(), all.end());
    TrainModel::setVehicles(m_cutscene.cars());
    TrainModel::setSeated(m_cutscene.seated());
}

// People of the old days, while the great bell is remembered: whole and solid as
// any other, but in the light of a day that is long gone. They grow out of the
// ground as they come.
void JourneyPlay::echoes(std::vector<TrainModel::Part> &parts) const
{
    using Expedition::Echo;
    for (const JourneyHud::Figure &one : JourneyHud::figures(m_game, m_hud.time()))
    {
        const size_t from = parts.size();
        const float time = m_time + 1.3f * static_cast<float>(one.who);
        const bool sits = one.doing == Echo::Sitting;
        const float high = TrainModel::hipHeight() * (sits ? 0.62f : 1.0f);
        float hips[16];
        standing(one.feet + Pnt3f(0.0f, high, 0.0f), one.faces, hips);
        if (one.doing == Echo::Strolling)
            TrainModel::personPose(one.who % 5, hips, TrainModel::Pose::Walk, one.stride,
                                   0.45f * one.pace, time, parts);
        else
            TrainModel::person(one.who % 5, hips, sits ? 1.0f : 0.0f,
                               one.doing == Echo::Waving    ? 1.0f
                               : one.doing == Echo::Working ? 0.35f + 0.35f * sinf(2.3f * time)
                                                            : 0.0f,
                               time, parts);
        for (size_t i = from; i < parts.size(); ++i)
        {
            TrainModel::Part &part = parts[i];
            part.glow = (std::max)(part.glow, 0.30f);
            part.colour[1] = static_cast<unsigned char>(part.colour[1] * 0.95f);
            part.colour[2] = static_cast<unsigned char>(part.colour[2] * 0.82f);
            // (every height over the ground, so much of it)
            for (int column = 0; column < 4; ++column)
            {
                float &y = part.model[4 * column + 1];
                y = column < 3 ? y * one.strength : one.feet.y + (y - one.feet.y) * one.strength;
            }
        }
    }
}

// The player, when one is not looking out of their eyes; the travelers, if they
// are there (kTravelers), who wait, wave when someone comes, and get into their
// car; and in a scene those on the platforms of the towns that are awake.
void JourneyPlay::people(std::vector<TrainModel::Part> &parts) const
{
    if (!m_begun)
        return;
    machines(parts);
    if (m_game.expedition() && !m_cutscene.playing())
        echoes(parts);
    float hips[16];
    if (m_afoot && (m_mode != Mode::Foot || m_behindBy > 2.5f))
    {
        constexpr int kLooks = 4; // (as the last of those who may get on)
        const Pnt3f feet = m_player.shown();
        const PlayerController::Mode mode = m_player.mode();
        const float pace = m_player.poseSpeed();
        const TrainModel::Pose pose =
            mode == PlayerController::Mode::Glide  ? TrainModel::Pose::Glide
            : mode == PlayerController::Mode::Swim ? TrainModel::Pose::Swim
            : mode == PlayerController::Mode::Air  ? TrainModel::Pose::Jump
            : pace > 0.8f                          ? TrainModel::Pose::Run
            : pace > 0.02f                         ? TrainModel::Pose::Walk
                                                   : TrainModel::Pose::Idle;
        standing(Pnt3f(feet.x, feet.y + TrainModel::hipHeight(), feet.z), m_faces, hips, m_tips);
        TrainModel::personPose(kLooks, hips, pose, m_player.stridePhase(), pace, m_time, parts);
    }
    const Pnt3f train = m_game.front().at;
    for (size_t i = 0; i < m_game.stations().size(); ++i)
    {
        const JourneyGame::Station &stop = m_game.stations()[i];
        if (stop.traveler < 0 || m_cutscene.playing() || !m_game.travelersEnabled() ||
            m_game.progress().blueprints.aboard(stop.traveler) ||
            hypotf(stop.at.x - m_eye.x, stop.at.z - m_eye.z) > kPeopleSeen)
            continue;
        // on the edge towards the rails, looking at whoever comes (or down the
        // line)
        float sx = stop.rails.x - stop.at.x, sz = stop.rails.z - stop.at.z;
        const float away = (std::max)(1.0f, hypotf(sx, sz));
        sx /= away;
        sz /= away;
        const Pnt3f stood(stop.at.x + sx * 2.2f, stop.at.y + TrainModel::hipHeight(),
                          stop.at.z + sz * 2.2f);
        const auto off = [&stood](const Pnt3f &p) { return hypotf(p.x - stood.x, p.z - stood.z); };
        const Pnt3f comes = m_afoot && off(m_player.feet()) < off(train) ? m_player.feet() : train;
        const float near = 1.0f - smooth(110.0f, 170.0f, off(comes));
        const float idle = atan2f(sz, sx);
        const float looks =
            idle +
            remainderf(atan2f(comes.z - stood.z, comes.x - stood.x) - idle, 6.2831853f) * near;
        const bool gets = m_game.reuniting() == static_cast<int>(i);
        const float hop =
            gets ? smooth(JourneyGame::kHops, JourneyGame::kSits, m_game.reunitingFor()) : 0.0f;
        const int car = m_game.cars(); // (the one that is new)
        float turned = looks;
        Pnt3f at = stood;
        if (hop > 0.0f)
        {
            float seat[16];
            TrainModel::seat(car, seat);
            turned = looks + remainderf(atan2f(seat[10], seat[8]) - looks, 6.2831853f) * hop;
            at = mixed(stood, Pnt3f(seat[12], seat[13], seat[14]), hop);
            at.y += 11.0f * hop * (1.0f - hop);
        }
        standing(at, turned, hips);
        TrainModel::person(car - 1, hips, smooth(0.5f, 1.0f, hop),
                           near * (1.0f - smooth(0.0f, 0.3f, hop)), m_time, parts);
    }
    if (!m_cutscene.playing())
        return;
    companion(parts);
    crowd(parts);
    const std::vector<RealmRails::Station> &all = RealmRails::stations();
    for (size_t i = 0; i < all.size(); ++i)
    {
        const RealmRails::Station &station = all[i];
        const RegionEra era = m_game.era().era(station.region);
        if (era != RegionEra::Revived || station.region == Realm::SUNKEN)
            continue;
        const RealmRails::Point p =
            RealmRails::at(RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
        if (hypotf(p.x - m_eye.x, p.z - m_eye.z) > kPeopleSeen)
            continue;
        for (int who = 0; who < 2; ++who)
        {
            const float along = -34.0f + 21.0f * static_cast<float>(who) +
                                4.0f * sinf(static_cast<float>(3 * i) + static_cast<float>(who));
            const float across = who % 2 == 0 ? 9.0f : -9.0f;
            const Pnt3f at(p.x + (station.alongX ? along : across),
                           Realm::platformOver(p.y) + TrainModel::hipHeight(),
                           p.z + (station.alongX ? across : along));
            // (not right before a scene's camera)
            if (m_cutscene.watching() > 0.0f && hypotf(at.x - m_eye.x, at.z - m_eye.z) < 14.0f)
                continue;
            const float near = 1.0f - smooth(90.0f, 200.0f, hypotf(train.x - at.x, train.z - at.z));
            const float rails = station.alongX ? (across > 0.0f ? -1.5707963f : 1.5707963f)
                                               : (across > 0.0f ? 3.1415927f : 0.0f);
            const float looks =
                rails +
                near * remainderf(atan2f(train.z - at.z, train.x - at.x) - rails, 6.2831853f);
            standing(at, looks, hips);
            TrainModel::person((static_cast<int>(i) + who) % 5, hips, 0.0f,
                               who % 3 == 2 ? 0.0f : near, m_time + 0.7f * static_cast<float>(who),
                               parts);
        }
    }
}

void JourneyPlay::paint(EditOverlay::Painter &painter) const
{
    if (!m_begun)
        return;
    const bool scene = m_cutscene.playing();
    if (!scene)
        paintNet(painter);
    m_hud.paint(painter, view());
    if (scene)
        return;
    painter.onTop();
    paintFork(painter);
    paintGhost(painter);
}

void JourneyPlay::layOut(ui::Gui &gui) const
{
    if (m_begun)
        m_hud.layOut(gui, view());
}
