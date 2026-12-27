/************************************************************************
     File:        RunPlay.cpp

     Comment:     See RunPlay.h.

*************************************************************************/

#include "RunPlay.h"

#include <math.h>

#include <algorithm>
#include <string>

#include "Materials.h"
#include "MatrixMath.h"
#include "PixelArt.h"
#include "TrackRenderer.H"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"

namespace
{
using TrainModel::Prop;
using ui::Align;
using ui::Color;

Prop painted(unsigned char r, unsigned char g, unsigned char b, float glow = 0.0f,
             int material = Materials::Plain)
{
    Prop p;
    p.colour[0] = r;
    p.colour[1] = g;
    p.colour[2] = b;
    p.glow = glow;
    p.material = material;
    return p;
}

// `p` as a box of that size in a frame along the rails.
Prop along(Prop p, const Pnt3f &at, const Pnt3f &side, const Pnt3f &up, const Pnt3f &forward,
           float x, float y, float width, float height, float depth)
{
    const float at3[3] = {at.x + side.x * x + up.x * y, at.y + side.y * x + up.y * y,
                          at.z + side.z * x + up.z * y};
    const Pnt3f *const axes[3] = {&side, &up, &forward};
    const float sizes[3] = {width, height, depth};
    for (int k = 0; k < 3; ++k)
    {
        p.model[k * 4] = axes[k]->x * sizes[k];
        p.model[k * 4 + 1] = axes[k]->y * sizes[k];
        p.model[k * 4 + 2] = axes[k]->z * sizes[k];
    }
    for (int k = 0; k < 3; ++k)
        p.model[12 + k] = at3[k];
    p.model[15] = 1.0f;
    return p;
}
} // namespace

void RunPlay::start()
{
    m_active = true;
    m_tw.settings.run = true; // (also when it was stopped with P)
    m_run = TrackRun(m_seed++);
    letGo();
    m_record = false;
    const Pnt3f way = m_run.heading();
    m_yaw = atan2f(way.z, way.x);
    m_target = m_run.head();
    m_distance = 60.0f;
    TrainModel::setDerailed({});
    m_tw.setCamera(CameraView::World);
    show();
    aim(0.0f);
}

void RunPlay::stop()
{
    m_active = false;
    letGo();
}

void RunPlay::letGo()
{
    for (bool &held : m_held)
        held = false;
}

bool RunPlay::key(const InputEvent &e)
{
    const bool down = e.type == InputType::KeyDown;
    int which = -1;
    if (e.key == 'a' || e.key == 'A' || e.key == Key::Left)
        which = 0;
    else if (e.key == 'd' || e.key == 'D' || e.key == Key::Right)
        which = 1;
    else if (e.key == 'w' || e.key == 'W' || e.key == Key::Up)
        which = 2;
    else if (e.key == 's' || e.key == 'S' || e.key == Key::Down)
        which = 3;
    if (which >= 0)
    {
        m_held[which] = down;
        return true;
    }
    // at once again, as soon as it is over
    if (down && m_run.end() != TrackRun::End::Running &&
        (e.key == ' ' || e.key == Key::Enter || e.key == Key::KeypadEnter))
    {
        start();
        return true;
    }
    return false;
}

void RunPlay::advance(float seconds)
{
    TrackRun::Steering steering;
    if (m_itself)
        steering = m_run.pilot();
    else
    {
        steering.turn = (m_held[1] ? 1.0f : 0.0f) - (m_held[0] ? 1.0f : 0.0f);
        steering.climb = (m_held[2] ? 1.0f : 0.0f) - (m_held[3] ? 1.0f : 0.0f);
    }
    m_run.advance(seconds, steering);
    if (m_run.end() != TrackRun::End::Running && m_run.score() > best)
    {
        best = m_run.score();
        m_record = true;
    }
    show();
    aim(seconds);
}

void RunPlay::preview(float seconds)
{
    m_itself = true;
    for (float at = 0.0f; at < seconds; at += 1.0f / 60.0f)
        advance(1.0f / 60.0f);
    m_itself = false;
}

void RunPlay::show()
{
    m_run.window(m_tw.m_Track);
    TrainModel::setDerailed(m_run.wreck());
    TrainModel::setProps(boxes());
}

void RunPlay::aim(float seconds)
{
    if (m_tw.settings.camera != CameraView::World)
        return;
    const auto toward = [seconds](float rate) { return 1.0f - expf(-rate * seconds); };
    const bool over = m_run.end() != TrackRun::End::Running;
    const Pnt3f way = m_run.heading(), head = m_run.head();
    float off = atan2f(way.z, way.x) - m_yaw;
    off -= 6.2831853f * floorf(off / 6.2831853f + 0.5f);
    m_yaw += off * toward(over ? 0.5f : 3.5f);
    // a little ahead of the open end; at the end, where the train is
    const Pnt3f wanted =
        over ? m_run.at(m_run.trainPlace())
             : Pnt3f(head.x + way.x * 3.0f, head.y + way.y * 3.0f + 2.0f, head.z + way.z * 3.0f);
    const float close = seconds > 0.0f ? toward(over ? 3.0f : 9.0f) : 1.0f;
    m_target = Pnt3f(m_target.x + (wanted.x - m_target.x) * close,
                     m_target.y + (wanted.y - m_target.y) * close,
                     m_target.z + (wanted.z - m_target.z) * close);
    // as far back as the rock lets it see
    constexpr float kPitch = 27.0f;
    const float x = -cosf(m_yaw), z = -sinf(m_yaw);
    const float flat = cosf(kPitch * 0.0174533f), high = sinf(kPitch * 0.0174533f);
    const float most = over ? 45.0f : 76.0f;
    float clear = 12.0f;
    while (clear < most &&
           !m_run.solid(m_target.x + x * flat * (clear + 2.0f), m_target.y + high * (clear + 2.0f),
                        m_target.z + z * flat * (clear + 2.0f)))
        clear += 2.0f;
    m_distance += (clear - m_distance) * toward(clear < m_distance ? 14.0f : 2.5f);
    const float target[3] = {m_target.x, m_target.y, m_target.z};
    m_tw.trainView->cameras.arcball.lookFrom(target, x, z, kPitch, m_distance);
}

std::vector<Prop> RunPlay::boxes() const
{
    std::vector<Prop> out;
    const float time = m_run.seconds();
    // the rails: from behind the train to their open end
    constexpr float kEach = 0.4f; // of a point: 2 units
    const float last = m_run.lastPlace() - 0.05f;
    const float first = (std::max)(1.0f, floorf((m_run.trainPlace() - 9.0f) / kEach) * kEach);
    for (float place = first; place < last; place += kEach)
    {
        const Pnt3f at = m_run.at(place), next = m_run.at((std::min)(last, place + kEach));
        Pnt3f way(next.x - at.x, next.y - at.y, next.z - at.z);
        const float length = sqrtf(way.x * way.x + way.y * way.y + way.z * way.z);
        if (length < 0.05f)
            continue;
        way.normalize();
        Pnt3f side, up;
        makeTrackFrame(way, side, up);
        // new rails glow for a moment, as if just forged
        const float fresh = (std::max)(0.0f, 1.0f - (last - place) / 5.0f);
        const auto warm = [fresh](float cold, float hot) {
            return static_cast<unsigned char>(cold + (hot - cold) * fresh);
        };
        const Prop wood = painted(warm(122, 255), warm(86, 190), warm(52, 90), fresh * 0.8f);
        const Prop iron =
            painted(warm(190, 255), warm(194, 220), warm(200, 140), fresh, Materials::Steel);
        out.push_back(along(wood, at, side, up, way, 0.0f, 0.0f, 3.7f, 0.3f, 0.9f));
        const Pnt3f middle((at.x + next.x) * 0.5f, (at.y + next.y) * 0.5f, (at.z + next.z) * 0.5f);
        for (const float x : {-1.1f, 1.1f})
            out.push_back(
                along(iron, middle, side, up, way, x, 0.3f, 0.28f, 0.32f, length + 0.06f));
    }
    // under the open end, a line down to the ground: how high it is
    if (m_run.end() == TrackRun::End::Running)
    {
        const Pnt3f head = m_run.head();
        float ground = head.y - 1.0f;
        while (ground > 0.0f && !m_run.solid(head.x, ground, head.z))
            ground -= 1.0f;
        for (float y = ground + 1.0f; y < head.y - 2.0f; y += 3.0f)
        {
            Prop dot = painted(255, 240, 170, 0.8f);
            translation(head.x, y, head.z, dot.model);
            scale(dot.model, 0.35f, 1.2f, 0.35f);
            out.push_back(dot);
        }
        Prop mark = painted(255, 240, 170, 0.8f);
        translation(head.x, ground + 0.7f, head.z, mark.model);
        scale(mark.model, 3.0f, 0.2f, 3.0f);
        out.push_back(mark);
    }
    for (const TrackRun::Crystal &c : m_run.crystals())
    {
        const float age = c.takenAt < 0.0f ? -1.0f : time - c.takenAt;
        if (age > 0.35f)
            continue;
        const float size = age < 0.0f ? 1.9f : 1.9f + age * 12.0f;
        Prop p = painted(120, 240, 255, 0.85f, Materials::Gem);
        translation(c.position.x, c.position.y, c.position.z, p.model);
        rotate(p.model, time * 90.0f + c.position.x, 0.0f, 1.0f, 0.0f);
        rotate(p.model, 54.7f, 1.0f, 0.0f, -1.0f);
        scale(p.model, size, size, age < 0.0f ? size : 0.2f);
        out.push_back(p);
    }
    for (const TrackRun::Pillar &pillar : m_run.pillars())
        for (float y = 0.0f; y < pillar.height; y += 5.0f)
        {
            const float tall = (std::min)(5.0f, pillar.height - y);
            const bool light = static_cast<int>(y / 5.0f) % 2 == 0;
            Prop p = light ? painted(232, 226, 210) : painted(196, 52, 44);
            translation(pillar.foot.x, y + 0.5f * tall, pillar.foot.z, p.model);
            scale(p.model, pillar.half * 2.0f, tall, pillar.half * 2.0f);
            out.push_back(p);
        }
    return out;
}

void RunPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const Color back = {0, 0, 0, 150};
    const bool over = m_run.end() != TrackRun::End::Running;
    gui.fill({cx - 90, 4, 180, 24}, back);
    gui.text(cx, 8, std::to_string(m_run.score()), ui::kYellow, Align::Center);
    gui.text(cx - 84, 18, "Speed " + std::to_string(static_cast<int>(m_run.speed())));
    gui.text(cx + 84, 18, "Best " + std::to_string((std::max)(best, m_run.score())), ui::kWhite,
             Align::Right);
    if (!over && m_run.seconds() < 6.0f)
    {
        const std::string how = "A D turn   W up   S down   Follow the crystals";
        const int w = ui::PixelFont::textWidth(how) + 12, y = gui.height() - 50;
        gui.fill({cx - w / 2, y - 4, w, 16}, back);
        gui.text(cx, y, how, ui::kWhite, Align::Center);
    }
    if (!over || m_run.since() < 0.6f)
        return;
    const int y = gui.height() / 2 + 20;
    gui.fill({cx - 100, y, 200, 62}, back);
    gui.text(cx, y + 6, m_run.end() == TrackRun::End::HitRock ? "CRASH!" : "OUT OF SPEED",
             {255, 150, 110, 255}, Align::Center);
    gui.text(cx, y + 19,
             (m_record ? "New best: " : "Score ") + std::to_string(m_run.score()) + "   Crystals " +
                 std::to_string(m_run.crystalsTaken()),
             ui::kWhite, Align::Center);
    if (gui.button({cx - 66, y + 35, 132, 20}, "Again (Space)"))
        start();
}
