/************************************************************************
     File:        JourneyPlay.cpp

     Comment:     See JourneyPlay.h.

*************************************************************************/

#include "JourneyPlay.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "JourneyMap.h"
#include "JourneySound.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"
#include "VulkanGame.h"

namespace
{
constexpr float kDegrees = 57.2957795f;
constexpr float kFov = 70.0f;
constexpr float kLookDown = -0.24f; // the driving camera's, radians
constexpr float kBehind = 30.0f;
constexpr float kFlySpeed = 55.0f;
constexpr float kSight = 700.0f; // how far the crosshair reaches

constexpr const char *kCaptions[3] = {"One by one, the islands went dark.",
                                      "A broken line needs someone to go first.",
                                      "And far out at sea, a light answered."};
constexpr float kCaptionSeconds = 6.0f;
constexpr const char *kParts[] = {"Rails", "Hill"};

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
void JourneyPlay::enter()
{
    TrainView &view = *m_tw.trainView;
    view.editor.finishEdits();
    if (!m_active)
    {
        m_before = m_tw.settings;
        m_trackBefore = m_tw.m_Track;
    }
    else if (m_begun && scene() && scene()->archipelago())
    {
        // again from the start: the islands as they were
        for (size_t i = m_cleared.size(); i-- > 0;)
        {
            scene()->archipelago()->restore(m_cleared[i]);
            scene()->setExtraPiece(static_cast<int>(i), BlockMesh::PackedChunk());
        }
    }
    m_cleared.clear();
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

    JourneyLine::Land land;
    land.ground = [this](float x, float z) {
        VulkanScene *const world = scene();
        const Archipelago *const isles = world ? world->archipelago() : nullptr;
        return isles ? isles->ground(x, z) : Archipelago::seaBed(x, z);
    };
    land.builtUp = [this](float x, float y, float z) {
        VulkanScene *const world = scene();
        const Archipelago *const isles = world ? world->archipelago() : nullptr;
        return isles && isles->builtUp(x, y, z);
    };
    JourneyMap::begin(m_game, std::move(land));
    JourneySound::start();
    m_tw.m_Track.points = m_game.line().track().points;
    m_tw.m_Track.open = true;
    m_tw.m_Track.trainU = m_game.front().u;
    s.timeOfDay = m_game.hour();

    m_laying = false;
    m_part = 0;
    m_plan = JourneyLine::Plan();
    m_heading = JourneyMap::heading();
    m_turn = 0.0f;
    m_pitch = kLookDown;
    m_back = kBehind;
    m_lift = 0.0f;
    m_fov = kFov;
    m_change = 1.0f;
    m_glide = Pnt3f(0.0f, 0.0f, 0.0f);
    m_said.clear();
    m_saidLeft = 0.0f;
    m_caption = -1;
    m_told[0] = m_told[1] = m_told[2] = false;
    m_time = m_nextMove = 0.0f;
    m_wasPouring = m_wasLit = m_endClosed = false;
    m_down = 0;
    m_preview = -1.0f;
    m_playsItself = false;
    view.cameras.flyCam.setReach(2000.0f);
    view.cameras.flyCam.setSpeed(kFlySpeed);
    moveCamera(0.0f);
    m_tw.damageMe();
}

void JourneyPlay::leave()
{
    if (!m_active)
        return;
    m_active = m_begun = false;
    m_sound.update(-1.0);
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
    m_cleared.clear();
    m_tw.setCamera(m_before.camera);
}

void JourneyPlay::preview(float seconds)
{
    enter();
    m_preview = (std::max)(0.0f, seconds);
    m_playsItself = m_tw.automated; // (a person goes on from there)
}

// The islands are there: the first line gets its way and its trestles.
void JourneyPlay::begin()
{
    m_begun = true;
    scene()->showStormAnimals(false); // (they wake with the lighthouse)
    stand(0);
    if (m_preview > 0.0f)
        demo(m_preview);
}

//************************************************************************
//
// * Laying
//========================================================================
void JourneyPlay::stand(int piece)
{
    VulkanScene *const world = scene();
    Archipelago *const isles = world ? world->archipelago() : nullptr;
    if (!isles)
        return;
    const std::vector<float> path = m_game.line().lastPath();
    m_cleared.push_back(isles->carve(path));
    BlockMesh::PackedChunk trestles;
    if (isles->supports(path, trestles))
        world->setExtraPiece(piece, trestles);
}

void JourneyPlay::lay()
{
    if (!m_plan.ok() || m_game.line().pieces() + 2 > VulkanScene::kExtraPieces)
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        if (m_plan.why)
            say(m_plan.why);
        return;
    }
    const Pnt3f before = m_game.line().end();
    m_game.lay(m_plan);
    stand(m_game.line().pieces());
    m_tw.m_Track.points = m_game.line().track().points;
    const Pnt3f after = m_game.line().end();
    m_glide = Pnt3f(m_glide.x + after.x - before.x, 0.0f, m_glide.z + after.z - before.z);
    m_plan = JourneyLine::Plan();
    JourneySound::ring(JourneySound::Bell::Laid);
    choose(0); // (a Hill is one at a time)
    if (m_game.line().endStation() >= 0)
        say(m_game.line().stations()[static_cast<size_t>(m_game.line().endStation())].name.c_str());
    caption(1);
    m_tw.damageMe();
}

void JourneyPlay::takeAway()
{
    if (const char *const why = m_game.keeps())
    {
        JourneySound::ring(JourneySound::Bell::Refused);
        say(why);
        return;
    }
    const Pnt3f before = m_game.line().end();
    const int piece = m_game.line().pieces();
    m_game.takeAway();
    if (VulkanScene *const world = scene())
    {
        world->setExtraPiece(piece, BlockMesh::PackedChunk());
        if (world->archipelago() && !m_cleared.empty())
            world->archipelago()->restore(m_cleared.back());
    }
    if (!m_cleared.empty())
        m_cleared.pop_back();
    m_tw.m_Track.points = m_game.line().track().points;
    const Pnt3f after = m_game.line().end();
    m_glide = Pnt3f(m_glide.x + after.x - before.x, 0.0f, m_glide.z + after.z - before.z);
    m_plan = JourneyLine::Plan();
    JourneySound::ring(JourneySound::Bell::TakenAway);
    m_tw.damageMe();
}

void JourneyPlay::choose(int part)
{
    constexpr int kCount = static_cast<int>(JourneyLine::Part::Count);
    m_part = (part % kCount + kCount) % kCount;
    m_plan = JourneyLine::Plan();
}

void JourneyPlay::switchMode()
{
    m_laying = !m_laying;
    m_fromEye = m_eye;
    m_fromForward = m_forward;
    m_change = 0.0f;
    m_glide = Pnt3f(0.0f, 0.0f, 0.0f);
    FlyCam &fly = m_tw.trainView->cameras.flyCam;
    fly.stop();
    if (!m_laying)
    {
        m_turn = m_lift = 0.0f;
        m_pitch = kLookDown;
        return;
    }
    // behind the line's end, looking past it to where it should go
    const Pnt3f end = m_game.line().end(), on = m_game.line().endForward();
    const Pnt3f &goal = m_game.lamp();
    const float gx = goal.x - end.x, gz = goal.z - end.z;
    const float away = (std::max)(1.0f, sqrtf(gx * gx + gz * gz));
    const Pnt3f eye(end.x - on.x * 34.0f, end.y + 21.0f, end.z - on.z * 34.0f);
    const float reach = (std::min)(away, 170.0f);
    const float dx = end.x + gx / away * reach - eye.x, dz = end.z + gz / away * reach - eye.z;
    const float dy = (std::max)(0.0f, end.y - 8.0f) - eye.y;
    fly.setPose(eye.x, eye.y, eye.z, atan2f(dx, -dz) * kDegrees,
                atan2f(dy, sqrtf(dx * dx + dz * dz)) * kDegrees);
}

// Where the crosshair points: the first block or the sea along it, else as
// far as it reaches; and the piece that would go there.
void JourneyPlay::aim()
{
    VulkanScene *const world = scene();
    const Archipelago *const isles = world ? world->archipelago() : nullptr;
    float t = 6.0f;
    Pnt3f at = m_eye;
    for (; t < kSight; t += t < 120.0f ? 1.2f : 2.4f)
    {
        at = Pnt3f(m_eye.x + m_forward.x * t, m_eye.y + m_forward.y * t, m_eye.z + m_forward.z * t);
        if (at.y < OceanWorld::waterLevel() || (isles && isles->solidAt(at.x, at.y, at.z)))
            break;
    }
    const float moved = fabsf(at.x - m_target.x) + fabsf(at.z - m_target.z);
    if (moved < 0.5f && m_plan.length > 0.0f)
        return;
    m_target = at;
    m_plan = m_game.plan(static_cast<JourneyLine::Part>(m_part), at);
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
    JourneySound::set(state);
    m_sound.update(playing && !muted ? static_cast<double>(m_time) : -1.0);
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
    if (m_playsItself && seconds > 0.0f)
        demo(-seconds);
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
    if (m_game.lit() && !m_wasLit)
    {
        JourneySound::ring(JourneySound::Bell::Lit);
        if (scene())
            scene()->showStormAnimals(true);
        caption(2);
    }
    m_wasLit = m_game.lit();
    m_tw.m_Track.trainU = m_game.front().u;
    m_tw.settings.timeOfDay = m_game.hour();
    moveCamera(seconds);
    if (m_laying)
        aim();
}

void JourneyPlay::moveCamera(float seconds)
{
    VulkanScene *const world = scene();
    const Archipelago *const isles = m_begun && world ? world->archipelago() : nullptr;
    SceneCameras &cameras = m_tw.trainView->cameras;
    // The train's way, eased, so the camera swings after it.
    const JourneyLine::Place middle = m_game.line().place(m_game.distance() - 12.0f);
    const float heading = atan2f(middle.forward.z, middle.forward.x);
    m_heading += remainderf(heading - m_heading, 6.2831853f) * eased(seconds, 2.2f);
    if (m_laying)
    {
        const float part = eased(seconds, 5.0f);
        const Pnt3f step(m_glide.x * part, 0.0f, m_glide.z * part);
        m_glide = Pnt3f(m_glide.x - step.x, 0.0f, m_glide.z - step.z);
        FlyCam &fly = cameras.flyCam;
        float x, y, z;
        fly.position(x, y, z);
        x += step.x;
        z += step.z;
        // (not into a hill the line goes through, nor under the sea)
        float least = 2.0f;
        if (isles)
            least = (std::max)(least, isles->ground(x, z) + 2.0f);
        // (nor, on its way to the new end, among a Hill's trestles)
        if (hypotf(m_glide.x, m_glide.z) > 1.0f)
            for (float s = 0.0f; s < 220.0f; s += 5.0f)
            {
                const Pnt3f rail = m_game.line().place(m_game.line().length() - s).at;
                if (hypotf(rail.x - x, rail.z - z) < 9.0f)
                    least = (std::max)(least, rail.y + 9.0f);
            }
        if (y < least)
            y += (least - y) * eased(seconds, 8.0f);
        if (fabsf(step.x) + fabsf(step.z) > 1.0e-3f || y != 0.0f)
        {
            // (setPose() would let go of the keys that are held)
            fly.moveTo(x, y, z);
        }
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
        m_back = back < m_back ? back : m_back + (back - m_back) * eased(seconds, 2.0f);
        m_eye = Pnt3f(over.x - to.x * m_back, over.y - to.y * m_back, over.z - to.z * m_back);
        // At the foot of a hill the rails behind come down through there: over
        // them, and looking down at the train.
        float lift = 0.0f;
        for (float d = 4.0f; d <= m_back + 4.0f; d += 2.0f)
        {
            const Pnt3f rail = m_game.line().place(m_game.distance() - 12.0f - d).at;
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
        m_eye.y = (std::max)(m_eye.y + up, 1.0f);
        m_forward = Pnt3f(over.x - m_eye.x, over.y - m_eye.y, over.z - m_eye.z);
        m_forward.normalize();
        if (tilt > 0.0f)
            m_forward = along(m_heading + m_turn, asinf(m_forward.y) + tilt);
        const float fast = smooth(28.0f, 46.0f, fabsf(m_game.speed()));
        m_fov += (kFov + 14.0f * fast - m_fov) * eased(seconds, 2.5f);
    }
    // The lighthouse lights: a look at all of it, from above the train.
    const float since = m_game.sinceLit();
    const float show = smooth(0.4f, 2.6f, since) * (1.0f - smooth(9.5f, 12.0f, since));
    if (show > 0.0f && !m_laying)
    {
        const Pnt3f &lamp = m_game.lamp();
        float ax = middle.at.x - lamp.x, az = middle.at.z - lamp.z;
        const float away = (std::max)(1.0f, hypotf(ax, az));
        ax /= away;
        az /= away;
        const float back = (std::max)(150.0f, away + 60.0f) + 3.0f * since;
        const float swing = 0.03f * since;
        const Pnt3f eye(lamp.x + (ax * cosf(swing) - az * sinf(swing)) * back,
                        middle.at.y + 46.0f + 1.5f * since,
                        lamp.z + (az * cosf(swing) + ax * sinf(swing)) * back);
        Pnt3f to(lamp.x - eye.x, lamp.y - 26.0f - eye.y, lamp.z - eye.z);
        to.normalize();
        m_eye = mixed(m_eye, eye, show);
        m_forward = mixed(m_forward, to, show);
        m_forward.normalize();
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
    if (m_time < m_nextMove)
        return;
    using Step = JourneyGame::Step;
    switch (m_game.step(m_laying))
    {
    case Step::Start:
        if (m_time < 2.5f)
            return;
        m_game.go();
        caption(0);
        break;
    case Step::Lay:
        if (!m_game.standing())
            return;
        switchMode();
        break;
    case Step::Point:
    case Step::Hill: {
        const JourneyLine::Plan next = JourneyMap::nextPiece(m_game);
        choose(static_cast<int>(next.part));
        // turn to where it goes, then lay it
        if (!next.middle.empty())
        {
            FlyCam &fly = m_tw.trainView->cameras.flyCam;
            const Pnt3f to = next.middle.back();
            const float dx = to.x - m_eye.x, dz = to.z - m_eye.z;
            const float yaw = atan2f(dx, -dz) * kDegrees;
            const float pitch = atan2f(-1.0f - m_eye.y, sqrtf(dx * dx + dz * dz)) * kDegrees;
            const float turn = remainderf(yaw - fly.yaw(), 360.0f), tip = pitch - fly.pitch();
            fly.mouseLook(turn * 0.08f / FlyCam::mouseDegreesPerPixel,
                          -tip * 0.08f / FlyCam::mouseDegreesPerPixel);
            if (fabsf(turn) > 1.0f || fabsf(tip) > 1.0f || fabsf(m_glide.x) > 4.0f)
                return;
        }
        m_plan = next;
        lay();
        break;
    }
    case Step::Ride:
        if (m_laying)
            switchMode();
        else
            m_game.go();
        break;
    default:
        return;
    }
    m_nextMove = m_time + 1.0f;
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
    if (m_game.sinceLit() > 0.0f && (key == Key::Enter || key == Key::KeypadEnter))
    {
        m_endClosed = true;
        return true;
    }
    if (m_laying)
    {
        if (key == '1' || key == '2')
        {
            choose(key - '1');
            return true;
        }
        return fly.handle(e) != 0 || key == 'v';
    }
    if (again)
        return true;
    if (key == 'w' || key == Key::Up)
    {
        m_game.go();
        caption(0);
    }
    else if (key == 's' || key == Key::Down)
        m_game.brake();
    else if (key == 'r' || key == Key::Home)
    {
        m_turn = 0.0f;
        m_pitch = kLookDown;
    }
    else
        return key == 'v'; // (the sea stays as it is; F11 and the like go on)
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
        if (m_laying)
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
        else if (m_begun && m_laying && e.button == Mouse::Right)
            lay();
        else if (m_begun && m_laying && e.button == Mouse::Left)
            takeAway();
        return true;
    case InputType::Wheel:
        if (m_laying && fabsf(e.dy) > 0.01f)
            choose(m_part + (e.dy > 0.0f ? 1 : -1));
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
    const JourneyLine::Place front = m_game.front();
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

void JourneyPlay::paint(EditOverlay::Painter &painter) const
{
    if (!m_begun)
        return;
    const float height = static_cast<float>(m_tw.trainView->h());
    const auto sizeAt = [&](const Pnt3f &p, float units) {
        const float dx = p.x - m_eye.x, dy = p.y - m_eye.y, dz = p.z - m_eye.z;
        return height * units / (std::max)(4.0f, sqrtf(dx * dx + dy * dy + dz * dz));
    };
    // The small light on the train.
    const float burn = m_game.light();
    if (!m_laying)
        glow(painter, lampOnTrain(), sizeAt(lampOnTrain(), 6.0f + 16.0f * burn),
             0.45f + 0.55f * burn, 1.0f, 0.68f, 0.30f);

    // The sea lamps: hardly there while they are dark.
    for (const JourneyGame::SeaLamp &small : m_game.seaLamps())
    {
        const float since = small.since;
        if (since < 0.0f)
            glow(painter, small.at, sizeAt(small.at, 7.0f), 0.30f, 0.45f, 0.70f, 0.95f);
        else
            glow(painter, small.at,
                 (std::max)(height * 0.022f, sizeAt(small.at, 17.0f)) *
                     (1.0f + 2.2f * (1.0f - smooth(0.0f, 0.9f, since))),
                 0.95f, 1.0f, 0.76f, 0.36f);
    }

    // The one far away: it blinks until it is lit, then its beam goes round.
    const Pnt3f &lamp = m_game.lamp();
    if (!m_game.lit())
    {
        const float blink = powf(0.5f + 0.5f * sinf(m_time * 2.4f), 3.0f);
        const float size = (std::max)(height * 0.085f, sizeAt(lamp, 26.0f));
        glow(painter, lamp, size * (0.7f + 0.6f * blink),
             0.35f + 0.65f * blink + 0.3f * m_game.landmark(), 0.45f, 0.80f, 1.0f);
        // the light going over
        if (m_game.pouring())
        {
            const Pnt3f from = lampOnTrain();
            for (int i = 0; i < 9; ++i)
            {
                const float t = m_time * 0.9f + static_cast<float>(i) / 9.0f;
                const float u = t - floorf(t);
                Pnt3f at = mixed(from, lamp, u);
                at.y += 24.0f * u * (1.0f - u);
                glow(painter, at, sizeAt(at, 3.0f + 3.0f * burn), burn * (0.4f + 0.6f * u), 1.0f,
                     0.80f - 0.1f * u, 0.45f + 0.5f * u);
            }
        }
    }
    else
    {
        const float since = m_game.sinceLit();
        const float day = smooth(10.0f, 26.0f, since);
        const float strength = smooth(0.0f, 1.2f, since) * (1.0f - 0.55f * day);
        for (int side = 0; side < 2; ++side)
        {
            const float angle = m_time * 0.55f + 3.14159265f * static_cast<float>(side);
            const Pnt3f to(cosf(angle), -0.05f, sinf(angle));
            constexpr int kPieces = 40, kSoft = 7;
            for (int i = 0; i < kPieces; ++i)
            {
                const float a = 420.0f * static_cast<float>(i) / kPieces;
                const float b = 420.0f * static_cast<float>(i + 1) / kPieces;
                const float fade = 1.0f - static_cast<float>(i) / kPieces;
                // (narrower ones over each other: no hard edge)
                for (int soft = 1; soft <= kSoft; ++soft)
                {
                    const float part = static_cast<float>(soft) / kSoft;
                    const float wa = (2.0f + a * 0.06f) * part, wb = (2.0f + b * 0.06f) * part;
                    const float corners[4][3] = {
                        {lamp.x + to.x * a, lamp.y + to.y * a + wa, lamp.z + to.z * a},
                        {lamp.x + to.x * b, lamp.y + to.y * b + wb, lamp.z + to.z * b},
                        {lamp.x + to.x * b, lamp.y + to.y * b - wb, lamp.z + to.z * b},
                        {lamp.x + to.x * a, lamp.y + to.y * a - wa, lamp.z + to.z * a}};
                    painter.polygon(
                        corners, 4,
                        EditOverlay::colour(0.80f, 0.93f, 1.0f, 0.055f * fade * strength));
                }
            }
        }
        const float burst = 1.0f + 3.0f * (1.0f - smooth(0.0f, 1.6f, since));
        glow(painter, lamp, (std::max)(height * 0.05f, sizeAt(lamp, 42.0f)) * burst,
             0.6f + 0.4f * strength, 0.62f, 0.88f, 1.0f);
    }

    // The new piece as it would go.
    if (!m_laying || m_plan.middle.size() < 2 || (m_plan.why && finished()))
        return;
    const bool ok = m_plan.ok();
    const float r = ok ? 0.35f : 1.0f, g = ok ? 1.0f : 0.30f, b = ok ? 0.50f : 0.25f;
    const std::vector<Pnt3f> &way = m_plan.middle;
    for (size_t i = 1; i < way.size(); ++i)
    {
        const Pnt3f &p = way[i - 1], &q = way[i];
        const float dx = q.x - p.x, dz = q.z - p.z;
        const float across = 1.7f / (std::max)(0.01f, sqrtf(dx * dx + dz * dz));
        const float sx = -dz * across, sz = dx * across;
        const float corners[4][3] = {{p.x - sx, p.y + 0.4f, p.z - sz},
                                     {q.x - sx, q.y + 0.4f, q.z - sz},
                                     {q.x + sx, q.y + 0.4f, q.z + sz},
                                     {p.x + sx, p.y + 0.4f, p.z + sz}};
        painter.polygon(corners, 4, EditOverlay::colour(r, g, b, 0.42f));
        for (float side : {-1.0f, 1.0f})
        {
            const float from[3] = {p.x + sx * side, p.y + 0.4f, p.z + sz * side};
            const float to[3] = {q.x + sx * side, q.y + 0.4f, q.z + sz * side};
            painter.line(from, to, 2.0f, EditOverlay::colour(r, g, b, 0.9f));
        }
        if (i % 4 == 0) // down to the sea, to see how high it is
        {
            const float from[3] = {q.x, q.y, q.z};
            const float to[3] = {q.x, (std::min)(q.y, 0.0f), q.z};
            painter.line(from, to, 1.0f, EditOverlay::colour(r, g, b, 0.35f));
        }
    }
    const Pnt3f &end = way.back();
    const float e[3] = {end.x, end.y + 0.4f, end.z};
    painter.dot(e, (std::max)(6.0f, sizeAt(end, 3.0f)), EditOverlay::colour(r, g, b, 0.9f), true);
}

std::string JourneyPlay::help() const
{
    using Step = JourneyGame::Step;
    switch (m_game.step(m_laying))
    {
    case Step::Start:
        return "Someone out there is blinking.  [W]  Start the train";
    case Step::Lay:
        return "The line ends here.  [B]  Lay new track";
    case Step::Point:
        return "[Right click]  Lay track towards the blinking light";
    case Step::Hill:
        return m_part == 1 ? "[Right click]  A Hill: the drop makes the train fast and bright"
                           : "Nearly there.  [Mouse wheel]  Choose the Hill";
    case Step::Ride:
        return m_laying ? "The line is whole.  [B]  Back to the train" : "[W]  Bring it your light";
    case Step::Faster:
        return m_laying ? "[B]  Back to the train"
                        : "It wants more light.  [S] twice: back, then [W]: faster is brighter";
    default:
        return std::string();
    }
}

void JourneyPlay::layOutEnd(ui::Gui &gui) const
{
    const float since = m_game.sinceLit();
    const float strength = smooth(9.0f, 11.0f, since) * (1.0f - smooth(24.0f, 26.0f, since));
    if (strength <= 0.0f || m_endClosed)
        return;
    const int cx = gui.width() / 2, y = gui.height() / 4;
    char text[80];
    const int seconds = static_cast<int>(m_game.seconds());
    snprintf(text, sizeof(text), "%d:%02d    %d pieces of track    %d of %d sea lamps",
             seconds / 60, seconds % 60, m_game.line().pieces(), m_game.seaLampsLit(),
             static_cast<int>(m_game.seaLamps().size()));
    gui.fill({cx - 142, y - 8, 284, 54}, {0, 0, 0, alpha(0.5f * strength)});
    gui.text(cx, y, "The Storm Light is lit", {150, 220, 255, alpha(strength)}, ui::Align::Center);
    gui.text(cx, y + 14, text, {255, 255, 255, alpha(strength)}, ui::Align::Center);
    gui.text(cx, y + 32, "Drive on, or lay track wherever you like.   [Enter]",
             {200, 200, 200, alpha(strength)}, ui::Align::Center);
}

void JourneyPlay::layOut(ui::Gui &gui) const
{
    if (!m_begun)
        return;
    const int cx = gui.width() / 2, bottom = gui.height();
    // (nothing over the look at the lighthouse)
    const bool looking = m_game.sinceLit() > 1.0f && m_game.sinceLit() < 11.0f && !m_laying;
    // The one line of help, at the top.
    if (const std::string text = help(); !text.empty())
        strip(gui, 12, text, ui::kYellow);

    // How far the light still is, beside it (or at the edge towards it).
    if (!m_game.lit() && (m_laying || m_game.away() > JourneyGame::kPour))
    {
        const Pnt3f &lamp = m_game.lamp();
        const TransformGizmo::Camera *const camera = m_tw.trainView->cameras.lastCamera();
        // (laying, how far from the line's end)
        const Pnt3f from = m_game.line().end();
        const float away = m_laying ? hypotf(from.x - lamp.x, from.z - lamp.z) : m_game.away();
        char text[32];
        snprintf(text, sizeof(text), "%d m", static_cast<int>(away));
        if (camera)
        {
            std::vector<ui::Vertex> none;
            const EditOverlay::Painter eye(*camera, none);
            const float p[3] = {lamp.x, lamp.y, lamp.z};
            float x = 0.0f, y = 0.0f;
            const auto scale = static_cast<float>(gui.scale());
            if (eye.toScreen(p, x, y) && eye.inWindow(x, y))
                gui.text(static_cast<int>(x / scale), static_cast<int>(y / scale) - 20, text,
                         {190, 228, 255, 230}, ui::Align::Center);
            else if (m_laying || away > 220.0f) // (nearer it is only too high)
            {
                // left or right of where it looks
                const float side =
                    (lamp.z - m_eye.z) * m_forward.x - (lamp.x - m_eye.x) * m_forward.z;
                if (side < 0.0f)
                    gui.text(6, gui.height() / 2, std::string("< ") + text, {190, 228, 255, 230});
                else
                    gui.text(gui.width() - 6, gui.height() / 2, std::string(text) + " >",
                             {190, 228, 255, 230}, ui::Align::Right);
            }
        }
    }

    if (m_laying)
    {
        // The crosshair, the parts, and what is wrong.
        gui.fill({cx - 4, gui.height() / 2, 9, 1}, {255, 255, 255, 200});
        gui.fill({cx, gui.height() / 2 - 4, 1, 9}, {255, 255, 255, 200});
        constexpr int kCount = static_cast<int>(JourneyLine::Part::Count), kWide = 58;
        const int x0 = cx - kCount * kWide / 2;
        for (int i = 0; i < kCount; ++i)
        {
            const ui::Rect r = {x0 + i * kWide, bottom - 34, kWide - 4, 28};
            gui.fill(r, i == m_part ? ui::Color{255, 255, 255, 220} : ui::Color{0, 0, 0, 110});
            gui.fill({r.x + 1, r.y + 1, r.w - 2, r.h - 2},
                     i == m_part ? ui::Color{60, 74, 92, 235} : ui::Color{30, 34, 40, 170});
            // its picture: level, or up and steeply down
            for (int k = 0; k < 40; ++k)
            {
                const float t = static_cast<float>(k) / 39.0f;
                const float high = i == 0 ? 0.0f
                                          : 9.0f * (t < 0.55f ? smooth(0.0f, 0.55f, t)
                                                              : 1.0f - smooth(0.55f, 0.85f, t));
                gui.fill({r.x + 7 + k, r.y + 14 - static_cast<int>(high), 1, 2},
                         {255, 214, 120, 255});
            }
            gui.text(r.x + r.w / 2, r.y + 18, kParts[i], ui::kWhite, ui::Align::Center);
        }
        if (m_plan.why && !finished())
            gui.text(cx, gui.height() / 2 + 12, m_plan.why, {255, 130, 110, 255},
                     ui::Align::Center);
        gui.text(cx, bottom - 46, "Right click: lay    Left click: take back    B: train",
                 {220, 220, 220, 220}, ui::Align::Center);
    }
    else if (!looking)
    {
        // The train's light, as a block game's experience bar.
        const int wide = 182, x = cx - wide / 2, y = bottom - 14;
        gui.fill({x - 1, y - 1, wide + 2, 7}, {0, 0, 0, 150});
        gui.fill({x, y, wide, 5}, {60, 48, 34, 220});
        gui.fill({x, y, static_cast<int>(static_cast<float>(wide) * m_game.light()), 5},
                 {255, 190, 80, 255});
        char text[48];
        snprintf(text, sizeof(text), "Light    speed %d",
                 static_cast<int>(lroundf(fabsf(m_game.speed()))));
        gui.text(cx, y - 11, text, {255, 220, 150, 255}, ui::Align::Center);
    }
    // The lighthouse's lamp, once it has some.
    if (m_game.landmark() > 0.0f && (!m_game.lit() || m_game.sinceLit() < 4.0f))
    {
        const int wide = 120, x = cx - wide / 2, y = 34;
        gui.fill({x - 1, y - 1, wide + 2, 6}, {0, 0, 0, 150});
        gui.fill({x, y, static_cast<int>(static_cast<float>(wide) * m_game.landmark()), 4},
                 {130, 210, 255, 255});
        gui.text(cx, y + 7, "Storm Light", {170, 224, 255, 255}, ui::Align::Center);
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
    if (m_game.lit())
        layOutEnd(gui);
}
