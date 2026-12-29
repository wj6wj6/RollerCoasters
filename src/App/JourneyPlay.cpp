/************************************************************************
     File:        JourneyPlay.cpp

     Comment:     See JourneyPlay.h.

*************************************************************************/

#include "JourneyPlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <array>
#include <filesystem>

#include "JourneyMap.h"
#include "JourneySound.h"
#include "Realm.h"
#include "RealmRails.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"
#include "Utilities/Utf8File.H"
#include "VulkanGame.h"

namespace
{
constexpr float kDegrees = 57.2957795f;
constexpr float kFov = 70.0f;
constexpr float kLookDown = -0.24f; // the driving camera's, radians
constexpr float kBehind = 27.0f;
constexpr float kMiddle = 6.0f; // of the train, behind its front
constexpr float kFlySpeed = 110.0f, kLookSpeed = 220.0f, kFastest = 1200.0f;
constexpr float kHighest = 3000.0f;         // (the summit is at 620, its dome higher)
constexpr float kLantern = 14.0f;           // from a great lamp to outside its room
constexpr float kSeat = 4.6f, kEyes = 6.4f; // seen from the train: behind its front, over the rails

constexpr const char *kCaptions[5] = {
    "One by one, the islands went dark.", "Someone laid all this so that people could meet.",
    "And far out at sea, a light answered.", "Two can carry a light further than one.",
    "What a light has touched does not go dark again."};
constexpr float kCaptionSeconds = 6.0f;
constexpr float kSeesPlaces = 800.0f; // from how far off a place shows its mark
constexpr float kBannerSeconds = 4.6f;
constexpr const char *kFile = "data/expedition.txt";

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

// From the middle of the map on the screen, cell by cell (JourneyPlay's
// kMapCells of them along each side).
float mapPlace(int cell)
{
    return ((static_cast<float>(cell) + 0.5f) / 200.0f - 0.5f) * JourneyWake::kSpan;
}

float smooth(float a, float b, float v)
{
    const float t = (std::min)(1.0f, (std::max)(0.0f, (v - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

unsigned char alpha(float a)
{
    return static_cast<unsigned char>(255.0f * (std::min)(1.0f, (std::max)(0.0f, a)));
}

void strip(ui::Gui &gui, int y, const std::string &text, ui::Color colour, float strength = 1.0f)
{
    const int width = ui::PixelFont::textWidth(text) + 12;
    colour.a = alpha(strength);
    gui.fill({(gui.width() - width) / 2, y - 4, width, 16}, {0, 0, 0, alpha(0.45f * strength)});
    gui.text(gui.width() / 2, y, text, colour, ui::Align::Center);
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
void JourneyPlay::enter(bool again)
{
    TrainView &view = *m_tw.trainView;
    view.editor.finishEdits();
    m_kept = !again;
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
    JourneyMap::begin(m_game, land);
    look();
    JourneySound::start();
    m_near.clear();
    showRails(true);
    TrainModel::setVehicles(1);
    m_tw.m_Track = m_game.route().track();
    m_tw.m_Track.trainU = m_game.front().u;
    s.timeOfDay = m_game.hour();

    m_laying = m_flying = false;
    m_from = m_over = RailNetwork::Spot();
    m_raise = 0.0f;
    m_aimed = -1;
    m_points = false;
    m_spark.clear();
    m_plan = RailNetwork::Plan();
    const Pnt3f way = m_game.front().forward;
    m_heading = atan2f(way.z, way.x);
    sitBack(); // (in the view of last time)
    m_seat = m_inside ? 1.0f : 0.0f;
    m_puffed = 0.0f;
    m_back = kBehind;
    m_fov = kFov;
    m_change = 1.0f;
    m_said.clear();
    m_saidLeft = 0.0f;
    m_caption = -1;
    for (bool &told : m_told)
        told = false;
    m_wasAwake = m_wasAboard = m_wasSeated = false;
    m_since = 0.0f;
    m_time = 0.0f;
    m_wasPouring = false;
    m_wasLit = 0;
    m_follows = m_showsMap = false;
    m_byHand = 0;
    m_driven = 0.0f;
    m_looked = m_aimedAt = m_keptAt = 0.0f;
    m_titleAt = -100.0f;
    m_waiting.clear();
    m_down = 0;
    m_preview = -1.0f;
    m_playsItself = false;
    m_rider = JourneyMap::Rider();
    m_station = -1;
    view.cameras.flyCam.setReach(5000.0f, kFastest, kHighest);
    view.cameras.flyCam.setSpeed(kFlySpeed);
    moveCamera(0.0f);
    m_tw.damageMe();
}

void JourneyPlay::leave()
{
    if (!m_active)
        return;
    keep();
    m_active = m_begun = false;
    m_sound.update(-1.0, false);
    TrainModel::setVehicles(TrainModel::PlacementCache::kVehicleCount);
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

void JourneyPlay::preview(float seconds)
{
    enter();
    m_preview = (std::max)(0.0f, seconds);
    m_playsItself = m_tw.automated; // (a person goes on from there)
}

// The islands are there: the rails get their way and their trestles.
void JourneyPlay::begin()
{
    m_begun = true;
    // on from where it was left
    if (m_kept && m_preview < 0.0f && !m_tw.automated)
        if (const std::string text = readFile(kFile); !text.empty() && m_game.load(text))
        {
            m_byHand = m_game.pieces();
            m_wasLit = m_game.beaconsLit();
            m_wasAwake = m_game.haltAwake() >= 0.0f;
            m_wasAboard = m_wasSeated = m_game.aboard();
            m_since = m_game.aboard() ? 10.0f : 0.0f;
            for (bool &told : m_told)
                told = m_game.pieces() > 0;
            const Pnt3f on = m_game.front().forward;
            m_heading = atan2f(on.z, on.x);
            if (m_game.startsOver())
                announce("What you lit still burns",
                         "The old railway has changed: your own rails start over");
            else if (m_game.pieces() > 0)
                announce("Welcome back", "The train waited for you.  [W]");
        }
    standRails();
    showRails(true);
    if (m_preview > 0.0f)
        demo(m_preview);
}

// The fork: -1 left, 1 right.
void JourneyPlay::turn(int side)
{
    if (m_game.turn(side))
        JourneySound::ring(JourneySound::Bell::Points);
    else if (m_game.fork() < 0.0f && !m_game.meeting())
        say("No fork here.  [R]  Turn the train round      [M]  Map: orange dots are forks", 4.0f);
}

void JourneyPlay::switchMode()
{
    const bool flew = m_flying;
    m_laying = !m_laying;
    m_flying = false;
    leaveTrain();
    FlyCam &fly = m_tw.trainView->cameras.flyCam;
    fly.setSpeed(kFlySpeed);
    if (!m_laying)
    {
        sitBack();
        return;
    }
    if (flew) // (it builds where it is)
        return;
    // Behind where the rails end, on from there; or, when they do not, over
    // the train.
    Pnt3f end = m_game.front().at, on = m_game.front().forward;
    m_from.anchor = m_game.railsEnd();
    if (!m_from.none())
    {
        const RailRoute::Place last = m_game.route().place(m_game.route().length());
        end = last.at;
        on = last.forward;
    }
    const Pnt3f eye(end.x - on.x * 40.0f, end.y + 34.0f, end.z - on.z * 40.0f);
    const Pnt3f to(end.x + on.x * 60.0f - eye.x, end.y - 8.0f - eye.y,
                   end.z + on.z * 60.0f - eye.z);
    fly.setPose(eye.x, eye.y, eye.z, atan2f(to.x, -to.z) * kDegrees,
                atan2f(to.y, hypotf(to.x, to.z)) * kDegrees);
}

void JourneyPlay::leaveTrain()
{
    m_fromEye = m_eye;
    m_fromForward = m_forward;
    m_change = 0.0f;
    m_aimed = -1;
    m_plan = RailNetwork::Plan();
    m_from = m_over = RailNetwork::Spot();
    m_tw.trainView->cameras.flyCam.stop();
}

void JourneyPlay::sitBack()
{
    m_turn = m_lift = 0.0f;
    m_pitch = m_inside ? -0.10f : kLookDown;
}

void JourneyPlay::fly()
{
    const bool built = m_laying;
    m_flying = !m_flying;
    m_laying = false;
    leaveTrain();
    if (!m_flying)
    {
        sitBack();
        return;
    }
    FlyCam &fly = m_tw.trainView->cameras.flyCam;
    fly.setSpeed(kLookSpeed);
    if (!built) // (from right where it is)
        fly.setPose(m_eye.x, m_eye.y, m_eye.z, atan2f(m_forward.x, -m_forward.z) * kDegrees,
                    atan2f(m_forward.y, hypotf(m_forward.x, m_forward.z)) * kDegrees);
}

void JourneyPlay::switchView()
{
    m_inside = !m_inside;
    sitBack();
}

bool JourneyPlay::back()
{
    if (!deeper())
        return false;
    if (m_showsMap)
        m_showsMap = false;
    else if (m_flying)
        fly();
    else
        switchMode();
    m_tw.damageMe();
    return true;
}

//************************************************************************
//
// * As time goes by
//========================================================================
void JourneyPlay::say(const char *text, float seconds)
{
    m_said = text;
    m_saidLeft = seconds;
}

void JourneyPlay::announce(const std::string &title, const std::string &under)
{
    if (m_time - m_titleAt < kBannerSeconds - 1.4f)
    {
        m_waiting.emplace_back(title, under);
        return;
    }
    m_title = title;
    m_under = under;
    m_titleAt = m_time;
}

void JourneyPlay::caption(int which)
{
    if (m_told[which])
        return;
    m_told[which] = true;
    m_caption = which;
    m_captionAt = m_time;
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
    const bool wanted = playing && !m_tw.automated;
    if (wanted != view.mouseIsCaptured())
        view.setMouseCaptured(wanted);
    if (m_tw.automated)
        return;
    JourneySound::State state;
    state.speed = fabsf(m_game.speed());
    state.light = m_game.light();
    state.lit = m_game.lit();
    state.grinds = m_game.grinds();
    const int lever = m_game.lever();
    state.steam = m_game.coasts() || lever == JourneyGame::Stop ? 0.0f
                  : m_game.rushes()                             ? 1.0f
                  : lever == JourneyGame::Full                  ? 0.62f
                  : lever == JourneyGame::Cruise                ? 0.42f
                                                                : 0.28f;
    JourneySound::set(state);
    m_sound.update(playing && !muted ? static_cast<double>(m_time) : -1.0, false);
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
    seconds = (std::min)(seconds, 0.1f);
    m_time += seconds;
    m_saidLeft -= seconds;
    m_driven += m_game.standing() ? 0.0f : seconds;
    m_puffed += seconds / 1.1f;
    if (m_playsItself && seconds > 0.0f)
        demo(-seconds);
    if (!m_waiting.empty() && m_time - m_titleAt > kBannerSeconds - 1.4f)
    {
        const std::pair<std::string, std::string> next = m_waiting.front();
        m_waiting.erase(m_waiting.begin());
        announce(next.first, next.second);
    }
    const int lamps = m_game.seaLampsLit();
    m_game.advance(seconds);
    if (const int now = m_game.seaLampsLit(); now > lamps)
    {
        JourneySound::ring(JourneySound::Bell::SeaLamp);
        char text[80];
        snprintf(text, sizeof(text),
                 now == 1 ? "A sea lamp wakes!  A bright train reaches further.   %d / %d"
                          : "Sea lamp   %d / %d",
                 now, static_cast<int>(m_game.seaLamps().size()));
        say(text);
    }
    if (m_game.pouring() && !m_wasPouring && m_game.light() > 0.1f)
        JourneySound::ring(JourneySound::Bell::Poured);
    m_wasPouring = m_game.pouring();
    if (m_game.haltAwake() >= 0.0f && !m_wasAwake)
    {
        m_wasAwake = true;
        JourneySound::ring(JourneySound::Bell::SeaLamp);
        if (m_game.route().find(m_game.haltAnchor(), 0.0f) < 0.0f)
            say("Someone is waving over there!  The other way at the fork", 5.0f);
    }
    if (m_game.met() > JourneyGame::kCartComes && !m_wasAboard)
    {
        m_wasAboard = true;
        JourneySound::ring(JourneySound::Bell::Aboard);
        caption(3);
    }
    if (m_wasAboard && m_game.aboard() && !m_wasSeated)
    {
        m_wasSeated = true;
        say("They mind the lamp: your light fades half as fast", 5.0f);
    }
    notice();
    if (!m_spark.empty())
        m_sparked += 150.0f * seconds;
    if (m_railsLaid != m_game.route().laid())
    {
        m_railsLaid = m_game.route().laid();
        m_tw.m_Track.points = m_game.route().track().points;
        m_tw.m_Track.open = true;
    }
    m_tw.m_Track.trainU = m_game.front().u;
    m_tw.settings.timeOfDay = m_game.hour();
    if (m_game.met() >= JourneyGame::kMet) // (also while laying)
        m_since += seconds;
    moveCamera(seconds);
    showRails(false);
    showTrestles();
    if (!m_playsItself)
    {
        aim();
        const float ahead = m_game.route().length() - m_game.distance();
        if (m_follows && !m_laying && !m_flying && m_plan.ok() && !m_game.meeting() &&
            ahead < (std::max)(90.0f, 3.5f * m_game.speed()))
            lay();
    }
    if (m_time - m_keptAt > 15.0f)
        keep();
}

// What it found, came to and lit; and who is on the train.
void JourneyPlay::notice()
{
    char text[96];
    if (const int isle = m_game.newIsle(); isle > 0)
    {
        JourneySound::ring(JourneySound::Bell::Isle);
        announce(Realm::nameOf(isle - 1), "Asleep, until a light comes by");
    }
    if (const int station = JourneyMap::stationAt(m_game.front().at); station != m_station)
    {
        m_station = station;
        if (station >= 0 && m_time > 3.0f)
            say(RealmRails::stations()[static_cast<size_t>(station)].name, 4.0f);
    }
    if (const int which = m_game.newFind(); which >= 0)
    {
        const JourneyGame::Find &find = m_game.finds()[static_cast<size_t>(which)];
        JourneySound::ring(find.friendly ? JourneySound::Bell::Aboard : JourneySound::Bell::Found);
        snprintf(text, sizeof(text), "Place %d of %d%s", m_game.found(),
                 static_cast<int>(m_game.finds().size()),
                 find.friendly ? "      Someone gets on: your light lasts longer" : "");
        announce(find.name, text);
        caption(4);
    }
    if (const int lit = m_game.beaconsLit(); lit > m_wasLit)
    {
        m_wasLit = lit;
        JourneySound::ring(JourneySound::Bell::Lit);
        const JourneyGame::Beacon &now = m_game.beacon();
        if (m_game.allLit())
        {
            const int seconds = static_cast<int>(m_game.seconds());
            snprintf(text, sizeof(text), "%d:%02d:%02d    %d pieces of track    %d of %d places",
                     seconds / 3600, seconds / 60 % 60, seconds % 60, m_game.pieces(),
                     m_game.found(), static_cast<int>(m_game.finds().size()));
            announce("Every great lamp burns.  The islands are awake.", text);
        }
        else
        {
            snprintf(text, sizeof(text), "%d of %d great lamps      The train runs faster", lit,
                     static_cast<int>(m_game.beacons().size()));
            announce(now.name + " is lit", text);
            caption(2);
        }
        keep();
    }
    // a cart for each who got on, with a little too much as it lands
    const float met = m_game.met();
    const bool came = met >= JourneyGame::kCartComes;
    const bool halt = came && m_game.haltCart() == m_game.friends() + 1; // the last is theirs
    const float t = (halt ? met - JourneyGame::kCartComes : m_game.sinceFriend()) / 0.45f;
    const float size =
        t < 1.0f ? smooth(0.0f, 0.7f, t) * 1.12f - 0.12f * smooth(0.7f, 1.0f, t) : 1.0f;
    TrainModel::setVehicles(1 + m_game.friends() + (came ? 1 : 0), size, !halt || m_game.aboard());
}

void JourneyPlay::keep()
{
    m_keptAt = m_time;
    if (!m_begun || m_tw.automated || m_preview >= 0.0f)
        return;
    std::error_code ignored;
    std::filesystem::create_directories("data", ignored);
    // (whole or not at all: beside it first)
    const std::string beside = std::string(kFile) + ".new", text = m_game.save();
    FILE *const file = openUtf8(beside.c_str(), "wb");
    if (!file)
        return;
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    if (std::fclose(file) == 0 && written)
        std::filesystem::rename(beside, kFile, ignored);
}

// The land as the map shows it.
void JourneyPlay::look()
{
    if (!m_shape.empty())
        return;
    m_shape.resize(static_cast<size_t>(kMapCells) * kMapCells);
    for (int row = 0; row < kMapCells; ++row)
        for (int column = 0; column < kMapCells; ++column)
        {
            const float x = JourneyWake::kX + mapPlace(column), z = JourneyWake::kZ + mapPlace(row);
            Cell &cell = m_shape[static_cast<size_t>(row * kMapCells + column)];
            cell.isle = static_cast<unsigned char>(JourneyMap::regionAt(x, z));
            if (cell.isle == 0)
                continue;
            const float high = Archipelago::bareGround(x, z);
            cell.shade =
                static_cast<unsigned char>((std::min)(15.0f, (std::max)(0.0f, high / 30.0f)));
        }
}

void JourneyPlay::moveCamera(float seconds)
{
    VulkanScene *const world = scene();
    const Archipelago *const isles = m_begun && world ? world->archipelago() : nullptr;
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
    if (m_laying || m_flying)
    {
        FlyCam &fly = cameras.flyCam;
        float x, y, z;
        fly.position(x, y, z);
        // (not into the ground, nor under the sea)
        const float least = isles ? (std::max)(2.0f, isles->ground(x, z) + 2.0f) : 2.0f;
        if (y < least &&
            m_laying) // (only looking it goes anywhere; setPose() would let go of the keys that are held)
            fly.moveTo(x, y + (least - y) * eased(seconds, 8.0f), z);
        fly.position(m_eye.x, m_eye.y, m_eye.z);
        fly.forward(m_forward.x, m_forward.y, m_forward.z);
        m_fov += (kFov - m_fov) * eased(seconds, 4.0f);
    }
    else
    {
        // (looking up, it stays level behind the train and only tilts)
        const float level = (std::min)(m_pitch, 0.0f), tilt = m_pitch - level;
        const Pnt3f to = along(m_heading + m_turn, level);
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
            m_forward = along(m_heading + m_turn, asinf(m_forward.y) + tilt);
        // From the train's front: over the engine, tipping with the rails.
        m_seat += ((m_inside ? 1.0f : 0.0f) - m_seat) * eased(seconds, 7.0f);
        if (m_inside ? m_seat < 0.999f : m_seat > 0.001f)
            m_seat += (m_inside ? 1.0f : -1.0f) *
                      (std::min)(seconds, fabsf((m_inside ? 1.0f : 0.0f) - m_seat));
        if (m_seat > 0.001f)
        {
            const RailRoute::Place seat = m_game.route().place(m_game.distance() - kSeat);
            const float rises = asinf((std::min)(1.0f, (std::max)(-1.0f, seat.forward.y)));
            const float looks = atan2f(seat.forward.z, seat.forward.x);
            const Pnt3f eye(seat.at.x - seat.forward.y * cosf(looks) * kEyes,
                            seat.at.y + kEyes * cosf(rises),
                            seat.at.z - seat.forward.y * sinf(looks) * kEyes);
            m_eye = mixed(m_eye, eye, m_seat);
            m_forward =
                mixed(m_forward,
                      along(looks + m_turn, (std::min)(1.4f, (std::max)(-1.4f, rises + m_pitch))),
                      m_seat);
            m_forward.normalize();
        }
        const float fast = smooth(80.0f, 145.0f, fabsf(m_game.speed()));
        m_fov += (kFov + 14.0f * fast - m_fov) * eased(seconds, 2.5f);
    }
    // The lighthouse lights: a look at all of it, from above the train.
    const float since = m_game.sinceLit();
    const float show = smooth(0.4f, 2.6f, since) * (1.0f - smooth(9.5f, 12.0f, since));
    if (show > 0.0f && !m_laying && !m_flying)
    {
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
        if (isles) // (over the hills)
            eye.y = (std::max)(eye.y, isles->ground(eye.x, eye.z) + 20.0f);
        Pnt3f to(lamp.x - eye.x, lamp.y - 26.0f - eye.y, lamp.z - eye.z);
        to.normalize();
        m_eye = mixed(m_eye, eye, show);
        m_forward = mixed(m_forward, to, show);
        m_forward.normalize();
    }
    // Someone gets on: from the other side of the rails.
    if (const float met = m_game.met();
        met > 0.0f && !m_laying && !m_flying && (met < JourneyGame::kMet || m_since < 1.0f))
    {
        const float look = smooth(0.0f, 1.0f, met) * (1.0f - smooth(0.0f, 1.0f, m_since));
        const Pnt3f &halt = m_game.halt();
        const Pnt3f at = m_game.route().place(m_game.distance() - 4.0f).at;
        const Pnt3f on = middle.forward;
        float sx = at.x - halt.x, sz = at.z - halt.z;
        const float away = (std::max)(1.0f, hypotf(sx, sz));
        sx /= away;
        sz /= away;
        const Pnt3f eye(at.x + sx * 15.0f - on.x * 9.0f, at.y + 8.5f,
                        at.z + sz * 15.0f - on.z * 9.0f);
        Pnt3f to(at.x - sx * 4.0f - eye.x, at.y + 3.2f - eye.y, at.z - sz * 4.0f - eye.z);
        to.normalize();
        m_eye = mixed(m_eye, eye, look);
        m_forward = mixed(m_forward, to, look);
        m_forward.normalize();
        m_fov += (56.0f - m_fov) * look;
    }
    if (m_change < 1.0f)
    {
        m_change = (std::min)(1.0f, m_change + seconds / 0.7f);
        const float t = smooth(0.0f, 1.0f, m_change);
        m_eye = mixed(m_fromEye, m_eye, t);
        m_forward = mixed(m_fromForward, m_forward, t);
        m_forward.normalize();
    }
    cameras.hold(m_eye, m_forward, m_fov);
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
    if (m_game.step() == JourneyGame::Step::Start)
    {
        if (m_time < 2.5f)
            return;
        caption(0);
    }
    m_rider.play(m_game);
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
    if (e.type == InputType::KeyUp)
    {
        if (key == m_down)
            m_down = 0;
        fly.handle(e);
        return false;
    }
    if (e.type != InputType::KeyDown)
        return false;
    const bool again = key == m_down; // (it repeats while it is held)
    m_down = key;
    if (key == 'b')
    {
        if (!again)
            switchMode();
        return true;
    }
    if (key == 'm')
    {
        if (!again)
            m_showsMap = !m_showsMap;
        return true;
    }
    if (key == 'g')
    {
        if (!again)
            this->fly();
        return true;
    }
    if (key == Key::F + 5 || key == 'v') // (F5 as in Minecraft)
    {
        if (!again && !m_laying && !m_flying)
            switchView();
        return true;
    }
    if ((e.state & Mod::Ctrl) != 0 && (key == 'z' || key == 'y'))
    {
        step(key == 'z');
        return true;
    }
    if (m_laying || m_flying)
        return fly.handle(e) != 0;
    if (again)
        return true;
    if (drive(key))
        return true;
    if (key == 'f')
    {
        m_follows = !m_follows;
        m_aimed = -1;
        say(m_follows ? "The rails go where you look.  [F]  Lay them yourself"
                      : "You lay the rails: [Left click]",
            4.0f);
    }
    else if (key == 'r')
    {
        if (m_game.turnRound())
        {
            JourneySound::ring(JourneySound::Bell::Points);
            sitBack();
        }
    }
    else if (key == Key::Home)
        sitBack();
    else
        return false; // (F11 and the like go on)
    return true;
}

bool JourneyPlay::drive(int key)
{
    using Bell = JourneySound::Bell;
    const int before = m_game.lever();
    const bool coasted = m_game.coasts();
    switch (key)
    {
    case 'w':
    case Key::Up:
        m_game.faster();
        caption(0);
        break;
    case 's':
    case Key::Down:
        m_game.slower();
        break;
    case ' ':
        m_game.brake();
        break;
    case 'c':
        m_game.coast();
        if (m_game.coasts())
            say("Rolling free: the slopes decide.  [C] or [W]  Engine on");
        break;
    case 'e':
        if (!m_game.rush())
        {
            JourneySound::ring(Bell::Refused);
            say("Not enough steam: roll with [C], or drive slower");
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
        m_down = 0;
        view.cameras.flyCam.stop();
        view.setMouseCaptured(false);
        return true;
    case InputType::Focus:
        m_away = false;
        return true;
    case InputType::Move:
    case InputType::Drag: {
        if (!view.mouseIsCaptured())
            return true;
        // the cursor is kept at the centre; its offset is the turn
        const auto dx = static_cast<float>(e.x - view.w() / 2);
        const auto dy = static_cast<float>(e.y - view.h() / 2);
        if (dx == 0.0f && dy == 0.0f)
            return true;
        if (m_laying || m_flying)
            view.cameras.flyCam.mouseLook(dx, dy);
        else
        {
            const float fine = FlyCam::mouseDegreesPerPixel / kDegrees;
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
        else if (m_flying)
            return true;
        else if (m_begun && e.button == Mouse::Left)
            build();
        else if (m_begun && e.button == Mouse::Right)
            takeAway();
        else if (m_begun && e.button == Mouse::Middle)
            pick();
        return true;
    case InputType::Wheel:
        if (m_begun && m_flying && fabsf(e.dy) > 0.01f)
        {
            FlyCam &fly = view.cameras.flyCam;
            fly.setSpeed((std::min)(kFastest,
                                    (std::max)(20.0f, fly.speed() * (e.dy < 0.0f ? 1.25f : 0.8f))));
        }
        else if (m_begun && fabsf(e.dy) > 0.01f)
            raise(e.dy < 0.0f ? 1 : -1); // (away from you is -dy)
        return true;
    case InputType::Release:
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
Pnt3f JourneyPlay::lampOnTrain() const
{
    const RailRoute::Place front = m_game.front();
    return Pnt3f(front.at.x + front.forward.x * 3.4f, front.at.y + front.forward.y * 3.4f + 2.6f,
                 front.at.z + front.forward.z * 3.4f);
}

void JourneyPlay::light(LightingFrame &frame) const
{
    const Pnt3f at = lampOnTrain();
    frame.lampPosition[0] = at.x;
    frame.lampPosition[1] = at.y + 3.0f;
    frame.lampPosition[2] = at.z;
    const float power = 0.25f + 1.6f * m_game.light();
    constexpr float kTint[3] = {1.0f, 0.62f, 0.24f};
    for (int k = 0; k < 3; ++k)
        frame.lampColor[k] = power * kTint[k];
}

namespace
{
// A soft light: discs over each other.
void glow(EditOverlay::Painter &painter, const Pnt3f &at, float size, float strength, float r,
          float g, float b)
{
    const float p[3] = {at.x, at.y, at.z};
    constexpr int kRings = 24;
    for (int i = 0; i < kRings; ++i)
    {
        const float in = static_cast<float>(i) / (kRings - 1); // 0 outside, 1 the middle
        const float white = in * in;
        const float ring = (1.0f - in) * (1.0f - in);
        painter.dot(p, size * (0.07f + 0.93f * ring),
                    EditOverlay::colour(r + (1.0f - r) * white, g + (1.0f - g) * white,
                                        b + (1.0f - b) * white,
                                        (0.075f * in + 0.42f * white * white) * strength),
                    true);
    }
}
} // namespace

// The light over the one who waits.
void JourneyPlay::paintHalt(EditOverlay::Painter &painter) const
{
    if (!m_game.hasHalt())
        return;
    const float height = static_cast<float>(m_tw.trainView->h());
    const float beat = 0.5f + 0.5f * sinf(m_time * 3.0f);
    const Pnt3f lantern(m_game.halt().x, m_game.halt().y + 9.0f, m_game.halt().z);
    const float awake = m_game.haltAwake();
    if (awake < 0.0f)
        glow(painter, lantern, (std::max)(height * 0.02f, sizeAt(lantern, 8.0f)),
             0.35f + 0.35f * beat, 1.0f, 0.62f, 0.30f);
    else
        glow(painter, lantern,
             (std::max)(height * 0.022f, sizeAt(lantern, 15.0f)) *
                 (1.0f + 2.2f * (1.0f - smooth(0.0f, 0.9f, awake))),
             0.95f, 1.0f, 0.76f, 0.36f);
    // the cart that comes
    if (const float comes = m_game.met() - JourneyGame::kCartComes; comes > 0.0f && comes < 0.9f)
    {
        float seat[16];
        TrainModel::seat(m_game.haltCart(), seat);
        const Pnt3f at(seat[12], seat[13], seat[14]);
        glow(painter, at, sizeAt(at, 9.0f + 14.0f * comes), 1.0f - comes / 0.9f, 1.0f, 0.82f,
             0.45f);
    }
}

// Waiting at the halt, waving when its lantern wakes, and into the cart.
void JourneyPlay::people(std::vector<TrainModel::Part> &parts) const
{
    if (!m_begun || !m_game.hasHalt() || m_game.aboard())
        return;
    const Pnt3f &halt = m_game.halt();
    // on the edge towards the rails, looking at the train (or down the line)
    const Pnt3f &beside = m_game.haltRails();
    float sx = beside.x - halt.x, sz = beside.z - halt.z;
    const float away = (std::max)(1.0f, hypotf(sx, sz));
    sx /= away;
    sz /= away;
    const Pnt3f stood(halt.x + sx * 2.2f, halt.y + TrainModel::hipHeight(), halt.z + sz * 2.2f);
    const Pnt3f train = m_game.front().at;
    const float awake = m_game.haltAwake();
    const float looks =
        awake < 0.0f ? atan2f(sz, sx) : atan2f(train.z - stood.z, train.x - stood.x);
    // (a rider looks along their third axis, the first to their left)
    float hips[16] = {};
    const auto frame = [&hips](const Pnt3f &on, const Pnt3f &up, const Pnt3f &at) {
        const Pnt3f side(up.y * on.z - up.z * on.y, up.z * on.x - up.x * on.z,
                         up.x * on.y - up.y * on.x);
        const float all[16] = {side.x, side.y, side.z, 0.0f, up.x, up.y, up.z, 0.0f,
                               on.x,   on.y,   on.z,   0.0f, at.x, at.y, at.z, 1.0f};
        for (int k = 0; k < 16; ++k)
            hips[k] = all[k];
    };
    const float hop = smooth(JourneyGame::kHops, JourneyGame::kSits, m_game.met());
    float seat[16];
    TrainModel::seat(m_game.haltCart(), seat);
    float turned = looks;
    Pnt3f at = stood;
    if (hop > 0.0f)
    {
        const float sits = atan2f(seat[10], seat[8]);
        turned = looks + remainderf(sits - looks, 6.2831853f) * hop;
        at = mixed(stood, Pnt3f(seat[12], seat[13], seat[14]), hop);
        at.y += 11.0f * hop * (1.0f - hop);
    }
    frame(Pnt3f(cosf(turned), 0.0f, sinf(turned)), Pnt3f(0.0f, 1.0f, 0.0f), at);
    const float waves =
        awake < 0.0f ? 0.0f : smooth(0.4f, 1.0f, awake) * (1.0f - smooth(0.0f, 0.3f, hop));
    TrainModel::person(m_game.haltCart() - 1, hips, smooth(0.5f, 1.0f, hop), waves, m_time, parts);
}

void JourneyPlay::paint(EditOverlay::Painter &painter) const
{
    if (!m_begun)
        return;
    const float height = static_cast<float>(m_tw.trainView->h());
    const float dim = shines();
    paintNet(painter);
    // The lights in the world are hidden by what stands before them.
    painter.inWorld(2.0f);
    // Where rails were joined a light runs over them.
    float gone = m_sparked;
    for (size_t i = 1; i < m_spark.size(); ++i)
    {
        const Pnt3f &a = m_spark[i - 1], &b = m_spark[i];
        const float step = hypotf(hypotf(b.x - a.x, b.z - a.z), b.y - a.y);
        if (gone >= 0.0f && gone < 45.0f)
        {
            const Pnt3f at(a.x, a.y + 2.0f, a.z);
            glow(painter, at, sizeAt(at, 11.0f - 0.18f * gone), 0.95f - 0.018f * gone, 1.0f, 0.78f,
                 0.40f);
        }
        gone -= step;
    }
    // The small light on the train.
    const float burn = m_game.light();
    if (!m_laying) // (it would blind whoever sits right behind it)
        glow(painter, lampOnTrain(),
             sizeAt(lampOnTrain(), (6.0f + 16.0f * burn) * (1.0f - 0.75f * m_seat)),
             (0.45f + 0.55f * burn) * (1.0f - 0.5f * m_seat) * dim, 1.0f, 0.68f, 0.30f);

    painter.inWorld(0.0f);
    paintSteam(painter);
    painter.inWorld(3.0f);
    // The sea lamps: hardly there while they are dark.
    for (const JourneyGame::SeaLamp &small : m_game.seaLamps())
    {
        const float since = small.since;
        if (since < 0.0f)
            glow(painter, small.at, sizeAt(small.at, 7.0f), 0.30f * dim, 0.45f, 0.70f, 0.95f);
        else
            glow(painter, small.at,
                 (std::max)(height * 0.022f, sizeAt(small.at, 17.0f)) *
                     (1.0f + 2.2f * (1.0f - smooth(0.0f, 0.9f, since))),
                 0.95f * dim, 1.0f, 0.76f, 0.36f);
    }

    paintHalt(painter);
    painter.onTop();
    paintFork(painter);

    painter.inWorld(kLantern);
    for (const JourneyGame::Beacon &beacon : m_game.beacons())
        paintBeacon(painter, beacon);
    // the light going over
    if (m_game.pouring())
    {
        const Pnt3f from = lampOnTrain();
        for (int i = 0; i < 9; ++i)
        {
            const float t = m_time * 0.9f + static_cast<float>(i) / 9.0f;
            const float u = t - floorf(t);
            Pnt3f at = mixed(from, m_game.lamp(), u);
            at.y += 24.0f * u * (1.0f - u);
            glow(painter, at, sizeAt(at, 3.0f + 3.0f * burn), burn * (0.4f + 0.6f * u), 1.0f,
                 0.80f - 0.1f * u, 0.45f + 0.5f * u);
        }
    }
    // Something is there: a spark over each place not found yet, nearby.
    for (const JourneyGame::Find &find : m_game.finds())
    {
        const float there = hypotf(find.at.x - m_eye.x, find.at.z - m_eye.z);
        const float strength = find.since < 0.0f
                                   ? 1.0f - smooth(0.75f * kSeesPlaces, kSeesPlaces, there)
                                   : 1.0f - smooth(1.0f, 5.0f, find.since);
        if (strength <= 0.0f)
            continue;
        const float beat = 0.5f + 0.5f * sinf(m_time * 2.0f + find.at.x);
        const float burst = find.since < 0.0f ? 1.0f : 1.0f + 3.0f * smooth(0.0f, 1.2f, find.since);
        glow(painter, find.mark,
             (std::max)(height * 0.022f, sizeAt(find.mark, 9.0f + 3.0f * beat)) * burst,
             strength * (0.55f + 0.35f * beat), 1.0f, 0.86f, 0.55f);
    }
    painter.onTop();
    paintGhost(painter);
}

// How strong a light looks: by day much less than in the dark.
float JourneyPlay::shines() const
{
    return 1.0f - 0.6f * smooth(5.8f, 7.4f, m_game.hour());
}

// What the engine lets go, left behind over the rails; and sparks at the
// wheels when they grind.
void JourneyPlay::paintSteam(EditOverlay::Painter &painter) const
{
    if (m_laying)
        return;
    const RailRoute &route = m_game.route();
    const float speed = m_game.speed();
    const int lever = m_game.lever();
    const bool works = !m_game.coasts() && lever != JourneyGame::Stop;
    const float power = m_game.rushes() ? 1.0f : lever == JourneyGame::Full ? 0.55f : 0.32f;
    constexpr int kPuffs = 48;     // small ones, many: a few big ones are bubbles
    constexpr float kLasts = 1.1f; // seconds
    for (int i = 0; works && i < kPuffs; ++i)
    {
        const float turn = m_puffed + static_cast<float>(i) / kPuffs;
        const float age = turn - floorf(turn);
        const float seed = 12.9f * floorf(turn) + 7.7f * static_cast<float>(i);
        const float a = sinf(seed), b = sinf(1.9f * seed + 1.0f), c = sinf(2.7f * seed + 3.0f);
        const Pnt3f at = route.place(m_game.distance() - speed * age * kLasts).at;
        const float wide = 0.3f + 2.6f * age;
        const Pnt3f puff(at.x + wide * a, at.y + 5.4f + 9.0f * age + wide * 0.6f * b,
                         at.z + wide * c);
        const float p[3] = {puff.x, puff.y, puff.z};
        const float clear =
            smooth(5.0f, 13.0f, std::hypot(puff.x - m_eye.x, puff.y - m_eye.y, puff.z - m_eye.z));
        const float strength = power * clear * smooth(0.0f, 0.06f, age) * (1.0f - age);
        const float grey = 0.74f + 0.14f * b; // (square, as Minecraft's smoke is)
        painter.dot(p, sizeAt(puff, 0.3f + 0.5f * age),
                    EditOverlay::colour(grey, grey + 0.03f, grey + 0.07f, 0.8f * strength), false);
    }
    const float grinds = m_game.grinds();
    for (int i = 0; grinds > 0.05f && i < 22; ++i)
    {
        // (each somewhere else every time it comes)
        const float turn = m_time * 3.1f + static_cast<float>(i) * 0.37f;
        const float age = turn - floorf(turn);
        const float seed = 43.7f * floorf(turn) + 17.3f * static_cast<float>(i);
        const float a = sinf(seed), b = sinf(1.7f * seed + 2.0f), c = sinf(2.3f * seed + 4.0f);
        const RailRoute::Place wheel =
            route.place(m_game.distance() - 14.0f * (0.5f + 0.5f * a) - speed * 0.12f * age);
        const float side = b > 0.0f ? 1.3f : -1.3f;
        const Pnt3f at(wheel.at.x - wheel.forward.z * (side + 2.4f * b * age),
                       wheel.at.y + 0.5f + (3.0f + 2.0f * c) * age - 6.0f * age * age,
                       wheel.at.z + wheel.forward.x * (side + 2.4f * b * age));
        glow(painter, at, sizeAt(at, 1.1f), grinds * (1.0f - age), 1.0f, 0.62f, 0.22f);
    }
}

// It blinks until it is lit, then its beam goes round.
void JourneyPlay::paintBeacon(EditOverlay::Painter &painter,
                              const JourneyGame::Beacon &beacon) const
{
    const float height = static_cast<float>(m_tw.trainView->h());
    // (over the gallery's fence, in the middle of the glass)
    const Pnt3f lamp(beacon.lamp.x, beacon.lamp.y + 2.5f, beacon.lamp.z);
    const float there = hypotf(lamp.x - m_eye.x, lamp.z - m_eye.z);
    const auto sizeAt = [&](float units) { return height * units / (std::max)(4.0f, there); };
    if (!beacon.lit())
    {
        // (the nearest one the brightest)
        const bool next = &beacon == &m_game.beacon();
        const float blink = powf(0.5f + 0.5f * sinf(m_time * 2.4f + lamp.x), 3.0f);
        const float size = (std::max)(height * (next ? 0.085f : 0.045f), sizeAt(26.0f));
        glow(painter, lamp, size * (0.7f + 0.6f * blink),
             (next ? 1.0f : 0.75f) * (0.35f + 0.65f * blink) + 0.3f * beacon.full, 0.45f, 0.80f,
             1.0f);
        return;
    }
    const float since = beacon.since;
    const float day = smooth(10.0f, 26.0f, since);
    const float strength = smooth(0.0f, 1.2f, since) * (1.0f - 0.55f * day) * shines();
    const int pieces = there < 900.0f ? 40 : 12, softs = there < 900.0f ? 7 : 3;
    for (int side = 0; side < 2; ++side)
    {
        const float angle = m_time * 0.55f + 3.14159265f * static_cast<float>(side);
        const Pnt3f to(cosf(angle), -0.05f, sinf(angle));
        for (int i = 0; i < pieces; ++i)
        {
            const float a = 420.0f * static_cast<float>(i) / static_cast<float>(pieces);
            const float b = 420.0f * static_cast<float>(i + 1) / static_cast<float>(pieces);
            const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(pieces);
            // (narrower ones over each other: no hard edge)
            for (int soft = 1; soft <= softs; ++soft)
            {
                const float part = static_cast<float>(soft) / static_cast<float>(softs);
                const float wa = (2.0f + a * 0.06f) * part, wb = (2.0f + b * 0.06f) * part;
                const float corners[4][3] = {
                    {lamp.x + to.x * a, lamp.y + to.y * a + wa, lamp.z + to.z * a},
                    {lamp.x + to.x * b, lamp.y + to.y * b + wb, lamp.z + to.z * b},
                    {lamp.x + to.x * b, lamp.y + to.y * b - wb, lamp.z + to.z * b},
                    {lamp.x + to.x * a, lamp.y + to.y * a - wa, lamp.z + to.z * a}};
                painter.polygon(
                    corners, 4,
                    EditOverlay::colour(0.80f, 0.93f, 1.0f,
                                        0.385f / static_cast<float>(softs) * fade * strength));
            }
        }
    }
    const float burst = 1.0f + 3.0f * (1.0f - smooth(0.0f, 1.6f, since));
    glow(painter, lamp, (std::max)(height * 0.05f, sizeAt(42.0f)) * burst,
         (0.6f + 0.4f * strength) * shines(), 0.62f, 0.88f, 1.0f);
}

std::string JourneyPlay::help() const
{
    using Step = JourneyGame::Step;
    if (m_flying)
        return std::string();
    if (m_laying)
    {
        if (m_from.none())
            return m_over.none() ? "Point at rails and [Left click]: build on from there"
                                 : "[Left click]  Build on from here";
        if (m_byHand > 12)
            return std::string();
        if (!m_over.none() && !(m_over == m_from))
            return "[Left click]  Join the rails there";
        if (m_over == m_from)
            return "Point at where the rails should go      [Right click]  Take this away";
        return "[Left click]  Rails to right there      [Wheel]  Higher or lower";
    }
    switch (m_game.step())
    {
    case Step::Start:
        return "The great lamps have gone dark.  [W]  Start the train";
    case Step::Turn:
        return "The end of the line.  [R]  Turn the train round";
    case Step::Go:
        return m_game.route().length() - m_game.distance() > 5.0f ? "[W]  Drive on"
                                                                  : "[R]  Turn the train round";
    case Step::Fork:
        return "A fork:  [A]  Left      [D]  Right";
    case Step::Meet:
        return std::string();
    case Step::Lay:
        return m_follows ? std::string()
                         : "The rails end.  Point at where they should go, and [Left click]";
    case Step::Faster:
        return "It wants more light.  Faster is brighter: [Wheel] lay the rails high, then down";
    default:
        break;
    }
    if (m_follows)
        return std::string();
    if (m_byHand > 0 && m_byHand < 4)
        return tooFar() ? "[B]  Build from above: forks, loops"
                        : "[Left click]  Rails to where you point      [B]  Build from above: "
                          "forks, loops";
    if (m_byHand >= 4 && m_byHand < 7)
        return "[F]  Let the rails follow where you look      [M]  Map";
    return std::string();
}

// What it came to, across the upper middle.
void JourneyPlay::layOutBanner(ui::Gui &gui) const
{
    const float at = m_time - m_titleAt;
    const float strength =
        smooth(0.0f, 0.4f, at) * (1.0f - smooth(kBannerSeconds - 1.0f, kBannerSeconds, at));
    if (strength <= 0.0f)
        return;
    const int cx = gui.width() / 2, y = gui.height() / 4;
    const int wide =
        (std::max)(ui::PixelFont::textWidth(m_title) + 40, ui::PixelFont::textWidth(m_under) + 20);
    const int open = static_cast<int>(static_cast<float>(wide) * smooth(0.0f, 0.25f, at));
    gui.fill({cx - open / 2, y - 9, open, 38}, {0, 0, 0, alpha(0.5f * strength)});
    gui.fill({cx - open / 2, y - 9, open, 1}, {255, 214, 120, alpha(strength)});
    gui.fill({cx - open / 2, y + 28, open, 1}, {255, 214, 120, alpha(strength)});
    gui.text(cx, y, m_title, {255, 236, 190, alpha(strength)}, ui::Align::Center);
    gui.text(cx, y + 14, m_under, {220, 226, 235, alpha(strength)}, ui::Align::Center);
}

bool JourneyPlay::measures() const
{
    return m_tw.automated || m_tw.menu.perfShown;
}

// Where the great lamps are, and what may be found nearby: for a while after
// the train has whistled. How far off, only for tests and with F3.
void JourneyPlay::layOutMarks(ui::Gui &gui) const
{
    const TransformGizmo::Camera *const camera = m_tw.trainView->cameras.lastCamera();
    if (!camera)
        return;
    std::vector<ui::Vertex> none;
    const EditOverlay::Painter eye(*camera, none);
    const auto scale = static_cast<float>(gui.scale());
    const auto place = [&](const Pnt3f &at, int &x, int &y) {
        const float p[3] = {at.x, at.y, at.z};
        float px = 0.0f, py = 0.0f;
        if (!eye.toScreen(p, px, py) || !eye.inWindow(px, py))
            return false;
        x = static_cast<int>(px / scale);
        // (under the line of help and the great lamp's meter, and not where the
        // banner stands)
        const int aside = abs(x - gui.width() / 2);
        const bool meter = aside < 90 && m_game.landmark() > 0.0f && !m_game.lit();
        y = (std::max)(meter ? 86 : 62, static_cast<int>(py / scale));
        const int banner = gui.height() / 4;
        return !(m_time - m_titleAt < kBannerSeconds && aside < 110 && y > banner - 16 &&
                 y < banner + 64);
    };
    int x = 0, y = 0;
    const float whistled = m_game.sinceWhistle();
    const bool measured = measures();
    const float seen =
        measured || m_laying
            ? 1.0f
            : smooth(0.3f, 0.9f, whistled) *
                  (1.0f - smooth(JourneyGame::kEcho - 1.5f, JourneyGame::kEcho, whistled));
    const ui::Color blue{190, 228, 255, alpha(0.9f * seen)};
    char text[96];
    for (const JourneyGame::Beacon &beacon : m_game.beacons())
    {
        if (seen <= 0.0f)
            break;
        const Pnt3f &lamp = beacon.lamp;
        const bool next = &beacon == &m_game.beacon();
        const float away = hypotf(lamp.x - m_eye.x, lamp.z - m_eye.z);
        if (beacon.lit() || away < JourneyGame::kPour)
            continue;
        snprintf(text, sizeof(text), "%d m", static_cast<int>(away));
        if (place(lamp, x, y))
        {
            if (m_game.visited(beacon.isle) || next || !measured)
                gui.text(x, y - 30, m_game.visited(beacon.isle) ? beacon.name : "?", blue,
                         ui::Align::Center);
            if (measured)
                gui.text(x, y - 20, text, blue, ui::Align::Center);
        }
        else if (next && (m_laying || away > 220.0f)) // (nearer it is only too high)
        {
            // left or right of where it looks
            const float side = (lamp.z - m_eye.z) * m_forward.x - (lamp.x - m_eye.x) * m_forward.z;
            const std::string what = measured                      ? text
                                     : m_game.visited(beacon.isle) ? beacon.name
                                                                   : "?";
            if (side < 0.0f)
                gui.text(6, gui.height() / 2, "< " + what, blue);
            else
                gui.text(gui.width() - 6, gui.height() / 2, what + " >", blue, ui::Align::Right);
        }
    }
    for (const JourneyGame::Find &find : m_game.finds())
    {
        if (!place(find.mark, x, y))
            continue;
        const float away = hypotf(find.at.x - m_eye.x, find.at.z - m_eye.z);
        if (find.since < 0.0f && away < kSeesPlaces)
            gui.text(x, y - 16, "?",
                     {255, 228, 160, alpha(1.0f - smooth(0.75f * kSeesPlaces, kSeesPlaces, away))},
                     ui::Align::Center);
        else if (find.since > kBannerSeconds - 0.6f && find.since < 9.0f)
            gui.text(x, y - 16, find.name,
                     {255, 236, 190, alpha(1.0f - smooth(7.0f, 9.0f, find.since))},
                     ui::Align::Center);
    }
}

// The whole of it, as far as it is known: M.
void JourneyPlay::layOutMap(ui::Gui &gui) const
{
    const int unit = (std::max)(1, (gui.height() - 44) / kMapCells), side = kMapCells * unit;
    const int x0 = (gui.width() - side) / 2, y0 = (gui.height() - side) / 2 + 4;
    gui.fill({x0 - 4, y0 - 16, side + 8, side + 20}, {58, 46, 34, 240});
    gui.fill({x0 - 2, y0 - 2, side + 4, side + 4}, {24, 30, 40, 255});
    char text[96];
    snprintf(text, sizeof(text), "The Archipelago      %d%% awake",
             static_cast<int>(100.0f * m_game.map().share(-1)));
    gui.text(gui.width() / 2, y0 - 12, text, {255, 236, 190, 255}, ui::Align::Center);
    // the land, in its colours where it is awake
    static constexpr unsigned char kLand[Realm::REGIONS][3] = {
        {126, 184, 84},  {176, 170, 104}, {92, 140, 96},  {216, 128, 72},
        {104, 176, 104}, {70, 128, 148},  {206, 222, 236}};
    for (int row = 0; row < kMapCells; ++row)
    {
        const float z = JourneyWake::kZ + mapPlace(row);
        ui::Color last{0, 0, 0, 0};
        int from = 0;
        for (int column = 0; column <= kMapCells; ++column)
        {
            ui::Color now{0, 0, 0, 0};
            if (column < kMapCells)
            {
                const Cell &cell = m_shape[static_cast<size_t>(row * kMapCells + column)];
                const float awake =
                    floorf(m_game.map().at(JourneyWake::kX + mapPlace(column), z) * 4.0f + 0.5f) /
                    4.0f;
                if (cell.isle == 0)
                {
                    if (awake > 0.0f)
                        now = {static_cast<unsigned char>(24.0f + 26.0f * awake),
                               static_cast<unsigned char>(30.0f + 74.0f * awake),
                               static_cast<unsigned char>(40.0f + 100.0f * awake), 255};
                }
                else
                {
                    // (how high it is shows only once someone was there)
                    const bool known = m_game.visited(cell.isle);
                    const float light = 0.72f + 0.034f * static_cast<float>(cell.shade);
                    const float grey = known ? 74.0f * light : 50.0f;
                    unsigned char mixedWith[3];
                    for (int k = 0; k < 3; ++k)
                        mixedWith[k] = static_cast<unsigned char>(
                            (std::min)(255.0f,
                                       grey + (static_cast<float>(kLand[cell.isle - 1][k]) * light -
                                               grey) *
                                                  awake));
                    now = {mixedWith[0], mixedWith[1], mixedWith[2], 255};
                }
            }
            if (now.r == last.r && now.g == last.g && now.b == last.b && now.a == last.a &&
                column < kMapCells)
                continue;
            if (last.a > 0)
                gui.fill({x0 + from * unit, y0 + row * unit, (column - from) * unit, unit}, last);
            last = now;
            from = column;
        }
    }
    const auto across = [&](float v, float middle) {
        return static_cast<int>(((v - middle) / JourneyWake::kSpan + 0.5f) *
                                static_cast<float>(side));
    };
    const auto at = [&](const Pnt3f &p, int &x, int &y) {
        x = x0 + across(p.x, JourneyWake::kX);
        y = y0 + across(p.z, JourneyWake::kZ);
    };
    int x = 0, y = 0;
    // the rails: those the train cannot get to are grey
    const float step = JourneyWake::kSpan / static_cast<float>(side);
    const RailNetwork &net = m_game.net();
    const std::vector<bool> connected = net.connected();
    for (const RailNetwork::Edge &edge : net.edges())
    {
        bool there = false;
        for (size_t i = 0; i < connected.size(); ++i)
            there = there || (connected[i] && net.anchors()[i].id == edge.a);
        const float length = edge.length();
        for (float d = 0.0f; d < length; d += step)
        {
            at(edge.along(d).at, x, y);
            gui.fill({x, y, 1, 1},
                     there ? ui::Color{250, 214, 130, 255} : ui::Color{130, 136, 146, 255});
        }
    }
    // the old era's stations
    for (const RealmRails::Station &station : RealmRails::stations())
    {
        const RealmRails::Point p =
            RealmRails::at(RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
        at(Pnt3f(p.x, p.y, p.z), x, y);
        gui.fill({x - 1, y - 1, 3, 3}, {58, 40, 22, 255});
        gui.fill({x, y, 1, 1}, {255, 250, 230, 255});
    }
    for (const JourneyGame::Find &find : m_game.finds())
    {
        at(find.at, x, y);
        if (find.since >= 0.0f)
            gui.fill({x - 1, y - 1, 3, 3}, {255, 236, 150, 255});
        else if (m_game.visited(find.isle))
            gui.text(x + 1, y - 3, "?", {255, 228, 160, 220}, ui::Align::Center);
    }
    for (const JourneyGame::Beacon &beacon : m_game.beacons())
    {
        at(beacon.lamp, x, y);
        const bool on = beacon.lit() || sinf(m_time * 5.0f) > -0.3f;
        gui.fill({x - 2, y - 2, 5, 5}, {0, 0, 0, 160});
        if (on)
            gui.fill({x - 1, y - 1, 3, 3},
                     beacon.lit() ? ui::Color{255, 255, 255, 255} : ui::Color{120, 200, 255, 255});
    }
    for (int region = 0; region < Realm::REGIONS; ++region)
    {
        Pnt3f middle;
        Realm::middleOf(region, middle.x, middle.z);
        at(middle, x, y);
        const bool known = m_game.visited(region + 1);
        gui.text(x, y, known ? Realm::nameOf(region) : "???",
                 known ? ui::kWhite : ui::Color{170, 176, 186, 255}, ui::Align::Center);
    }
    // the way it goes from here, and the forks
    const RailRoute &route = m_game.route();
    for (float d = m_game.distance(); d < route.length(); d += step)
    {
        at(route.place(d).at, x, y);
        gui.fill({x, y, 2, 2}, {255, 120, 50, 255});
    }
    for (const RailNetwork::Anchor &anchor : net.anchors())
        if (net.ports(anchor.id).size() > 2)
        {
            at(anchor.at, x, y);
            gui.fill({x - 1, y - 1, 3, 3}, {60, 30, 10, 255});
            gui.fill({x, y, 1, 1}, {255, 150, 60, 255});
        }
    if (m_flying || m_laying) // where one looks from
    {
        at(m_eye, x, y);
        gui.fill({x - 2, y - 2, 5, 5}, {0, 30, 40, 255});
        gui.fill({x - 1, y - 1, 3, 3}, {120, 230, 255, 255});
    }
    // the train
    at(m_game.front().at, x, y);
    gui.fill({x - 2, y - 2, 5, 5}, {40, 0, 0, 255});
    gui.fill({x - 1, y - 1, 3, 3}, {255, 90, 60, 255});
}

// How long and how high the new rails are, and what is wrong with them.
void JourneyPlay::layOutParts(ui::Gui &gui) const
{
    const int cx = gui.width() / 2, bottom = gui.height();
    const unsigned char seen = m_laying ? 220 : 150;
    gui.fill({cx - 4, bottom / 2, 9, 1}, {255, 255, 255, seen});
    gui.fill({cx, bottom / 2 - 4, 1, 9}, {255, 255, 255, seen});
    if (m_game.begun() || m_laying)
    {
        char text[96];
        if (m_plan.why && !nowhereYet() && !quiet())
            gui.text(cx, bottom / 2 + 12, m_plan.why, {255, 130, 110, 255}, ui::Align::Center);
        else if (m_plan.ok() && !tooFar())
        {
            // (how long only while building, where it matters)
            snprintf(text, sizeof(text), "%s%s", m_plan.steep() ? "steep   " : "",
                     !m_plan.to.none() ? "joins" : "");
            if (m_laying || measures())
                snprintf(text, sizeof(text), "%d m%s%s", static_cast<int>(lroundf(m_plan.length)),
                         m_plan.steep() ? "   steep" : "", !m_plan.to.none() ? "   joins" : "");
            gui.text(cx, bottom / 2 + 12, text,
                     m_plan.steep() ? ui::Color{255, 214, 90, 255} : ui::Color{150, 255, 170, 255},
                     ui::Align::Center);
        }
        // (above the lever, and only where it is of use)
        const int low = m_laying ? bottom : bottom - 42;
        if (m_laying || m_raise > 0.0f || m_game.step() == JourneyGame::Step::Lay)
        {
            snprintf(text, sizeof(text), "Height +%d", static_cast<int>(m_raise));
            gui.text(gui.width() - 6, low - 23, text,
                     m_raise > 0.0f ? ui::Color{255, 214, 120, 255} : ui::Color{200, 206, 214, 200},
                     ui::Align::Right);
            gui.text(gui.width() - 6, low - 12, "[Wheel]", {200, 206, 214, 160}, ui::Align::Right);
        }
    }
    if (m_laying)
        gui.text(cx, bottom - 47,
                 m_from.none() ? "Left: choose    Ctrl+Z: undo    B: train"
                               : "Left: lay    Right: let go, or take away    Ctrl+Z: undo    "
                                 "B: train",
                 {220, 220, 220, 220}, ui::Align::Center);
    else if (m_driven < 40.0f)
        gui.text(cx, bottom - 47,
                 "W S: speed   Space: brake   C: roll   E: steam   H: whistle   R: turn",
                 {220, 220, 220, 210}, ui::Align::Center);
    else if (m_driven < 70.0f)
        gui.text(cx, bottom - 47,
                 "V: view   G: fly   M: map   B: build   F: rails follow   A D: forks",
                 {220, 220, 220, 210}, ui::Align::Center);
    else if (m_byHand > 0 && m_byHand < 7)
        gui.text(cx, bottom - 47, "Right: undo    R: turn round    F: follow    M: map    B: build",
                 {220, 220, 220, 200}, ui::Align::Center);
}

// The lever, and the steam there is, beside the train's light.
void JourneyPlay::layOutLever(ui::Gui &gui) const
{
    constexpr const char *kNames[] = {"R", "0", "1", "2", "3"};
    constexpr int kWide = 14;
    const int x0 = gui.width() / 2 + 88, y = gui.height() - 28;
    const bool rolls = m_game.coasts();
    for (int i = 0; i < 5; ++i)
    {
        const int x = x0 + i * (kWide + 2);
        const bool here = m_game.lever() == i - 1;
        const ui::Color dark{0, 0, 0, 130};
        const ui::Color on = i == 0   ? ui::Color{120, 170, 255, 235}
                             : i == 1 ? ui::Color{235, 96, 80, 235}
                                      : ui::Color{255, 190, 80, 235};
        gui.fill({x, y, kWide, 12}, here && !rolls ? on : dark);
        if (!rolls)
            gui.text(x + kWide / 2, y + 2, kNames[i],
                     here ? ui::kWhite : ui::Color{200, 206, 214, 170}, ui::Align::Center);
    }
    const int wide = 5 * kWide + 8;
    if (rolls)
    {
        gui.fill({x0, y, wide, 12}, {60, 150, 110, 235});
        gui.text(x0 + wide / 2, y + 2, "rolling", ui::kWhite, ui::Align::Center);
    }
    const float steam = m_game.steam();
    const bool rushes = m_game.rushes();
    gui.fill({x0 - 1, y + 14, wide + 2, 7}, {0, 0, 0, 150});
    gui.fill({x0, y + 15, static_cast<int>(static_cast<float>(wide) * steam), 5},
             rushes          ? ui::Color{255, 255, 255, 255}
             : steam < 0.15f ? ui::Color{235, 96, 80, 255}
                             : ui::Color{186, 214, 226, 255});
}

void JourneyPlay::layOut(ui::Gui &gui) const
{
    if (!m_begun)
        return;
    const int cx = gui.width() / 2, bottom = gui.height();
    // (nothing over the look at the lighthouse)
    const bool looking =
        !m_laying && !m_flying &&
        (m_game.meeting() || (m_game.sinceLit() > 1.0f && m_game.sinceLit() < 11.0f));
    if (m_showsMap)
    {
        layOutMap(gui);
        return;
    }
    // The one line of help, at the top.
    if (const std::string text = looking ? std::string() : help(); !text.empty())
        strip(gui, 12, text, ui::kYellow);

    // The keys over the fork's arrows.
    if (const TransformGizmo::Camera *const camera = m_tw.trainView->cameras.lastCamera();
        camera && !m_laying && !m_flying && m_game.fork() >= 0.0f)
    {
        std::vector<ui::Vertex> none;
        const EditOverlay::Painter eye(*camera, none);
        const RailRoute::Fork &fork = m_game.route().fork();
        const auto scale = static_cast<float>(gui.scale());
        const int last = static_cast<int>(fork.ways.size()) - 1;
        for (int way = 0; way <= last; way += (std::max)(1, last))
        {
            const RailNetwork::Port &port = fork.ways[static_cast<size_t>(way)];
            const RailNetwork::Edge *const edge = m_game.net().edge(port.edge);
            if (!edge)
                continue;
            const float s = (std::min)(55.0f, edge->length());
            const Pnt3f over = edge->along(port.atB ? edge->length() - s : s).at;
            const float p[3] = {over.x, over.y + 9.0f, over.z};
            float x = 0.0f, y = 0.0f;
            if (!eye.toScreen(p, x, y))
                continue;
            // (apart, however far off they still are)
            const int side = static_cast<int>(x / scale) + (way == 0 ? -14 : 14);
            const int top = static_cast<int>(y / scale) - 8;
            gui.fill({side - 9, top - 4, 18, 16}, {0, 0, 0, 130});
            gui.text(side, top, way == 0 ? "A" : "D", fork.chosen == way ? ui::kYellow : ui::kWhite,
                     ui::Align::Center);
        }
    }

    if (!looking)
    {
        layOutMarks(gui);
        if (!m_flying)
            layOutParts(gui);
        // how much of it there is still to do
        char text[48];
        snprintf(text, sizeof(text), "Lamps %d / %d", m_game.beaconsLit(),
                 static_cast<int>(m_game.beacons().size()));
        gui.text(6, bottom - 34, text, {190, 228, 255, 230});
        snprintf(text, sizeof(text), "Places %d / %d", m_game.found(),
                 static_cast<int>(m_game.finds().size()));
        gui.text(6, bottom - 23, text, {255, 228, 160, 230});
        snprintf(text, sizeof(text), "Awake %d%%",
                 static_cast<int>(100.0f * m_game.map().share(-1)));
        gui.text(6, bottom - 12, text, {210, 236, 200, 230});
    }
    if (m_flying)
    {
        const FlyCam &fly = m_tw.trainView->cameras.flyCam;
        char text[128];
        snprintf(text, sizeof(text), "Flying    speed %d    at %d %d %d",
                 static_cast<int>(lroundf(fly.speed())), static_cast<int>(lroundf(m_eye.x)),
                 static_cast<int>(lroundf(m_eye.y)), static_cast<int>(lroundf(m_eye.z)));
        gui.text(cx, bottom - 24, text, {255, 220, 150, 255}, ui::Align::Center);
        gui.text(cx, bottom - 47,
                 "W A S D   E Q: up, down   Wheel: speed   M: map   G: back to the train",
                 {220, 220, 220, 210}, ui::Align::Center);
    }
    if (!m_laying && !m_flying && !looking)
    {
        // The train's light, as a block game's experience bar.
        const int wide = 150, x = cx - wide / 2, y = bottom - 14;
        gui.fill({x - 1, y - 1, wide + 2, 7}, {0, 0, 0, 150});
        gui.fill({x, y, wide, 5}, {60, 48, 34, 220});
        gui.fill({x, y, static_cast<int>(static_cast<float>(wide) * m_game.light()), 5},
                 {255, 190, 80, 255});
        char text[48];
        snprintf(text, sizeof(text), "Light    speed %d",
                 static_cast<int>(lroundf(fabsf(m_game.speed()))));
        gui.text(cx, y - 11, text, {255, 220, 150, 255}, ui::Align::Center);
        layOutLever(gui);
    }
    // The great lamp's, once it has some.
    if (m_game.landmark() > 0.0f && !m_game.lit())
    {
        const int wide = 120, x = cx - wide / 2, y = 34;
        gui.fill({x - 1, y - 1, wide + 2, 6}, {0, 0, 0, 150});
        gui.fill({x, y, static_cast<int>(static_cast<float>(wide) * m_game.landmark()), 4},
                 {130, 210, 255, 255});
        gui.text(cx, y + 7, m_game.beacon().name, {170, 224, 255, 255}, ui::Align::Center);
    }

    if (m_saidLeft > 0.0f)
        gui.text(cx, bottom - 60, m_said, {255, 255, 255, alpha(m_saidLeft * 2.0f)},
                 ui::Align::Center);
    if (m_caption >= 0)
    {
        const float at = m_time - m_captionAt;
        const float strength =
            smooth(0.0f, 0.8f, at) * (1.0f - smooth(kCaptionSeconds - 1.0f, kCaptionSeconds, at));
        if (strength > 0.0f)
            strip(gui, bottom - 82, kCaptions[m_caption], {255, 255, 255, 255}, strength);
    }
    layOutBanner(gui);
}
