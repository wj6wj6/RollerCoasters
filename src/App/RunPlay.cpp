/************************************************************************
     File:        RunPlay.cpp

     Comment:     See RunPlay.h.

*************************************************************************/

#include "RunPlay.h"

#include <math.h>

#include <algorithm>
#include <string>

#include "CanyonShape.h"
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

// A heart, 9 by 8 pixels, full or empty.
void heart(ui::Gui &gui, int x, int y, bool full)
{
    const Color colour = full ? Color{255, 60, 60, 255} : Color{70, 70, 70, 255};
    constexpr int kFrom[] = {0, 0, 0, 1, 2, 3, 4}, kWide[] = {9, 9, 9, 7, 5, 3, 1};
    gui.fill({x + 1, y, 3, 1}, colour);
    gui.fill({x + 5, y, 3, 1}, colour);
    for (int row = 0; row < 7; ++row)
        gui.fill({x + kFrom[row], y + 1 + row, kWide[row], 1}, colour);
}

// The camera: sections behind the train and ahead of it to where it looks, and
// units over the way.
constexpr float kBehind = 0.21f, kLookAhead = 0.12f;
constexpr float kLowest = 8.0f, kHighest = 25.0f;
} // namespace

void RunPlay::start()
{
    m_active = true;
    m_tw.settings.run = true; // (also when it was stopped with P)
    m_run = TrackRun(m_seed++);
    letGo();
    m_record = false;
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
        // one press, one lane: a key held down repeats itself
        const bool pressed = down && !m_held[which];
        m_held[which] = down;
        if (pressed && m_tw.settings.run)
        {
            if (which < 2)
                m_run.turn(which == 0 ? -1 : 1);
            else
                m_run.climb(which == 2 ? 1 : -1);
        }
        return true;
    }
    // at once again, as soon as it is over
    if (down && m_run.over() && (e.key == ' ' || e.key == Key::Enter || e.key == Key::KeypadEnter))
    {
        start();
        return true;
    }
    return false;
}

void RunPlay::advance(float seconds)
{
    if (m_itself)
        m_run.pilot();
    m_run.advance(seconds);
    if (m_run.over() && m_run.score() > best)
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

// Behind the train on the middle lane's way, which no rock is in, and above it
// as high as the rock lets it: it is the train that changes lanes, not the
// picture.
void RunPlay::aim(float seconds)
{
    if (m_tw.settings.camera != CameraView::World)
        return;
    const float here = m_run.trainAlong();
    float clear = kLowest;
    const auto free = [here](float up) {
        for (float ahead = -0.02f; ahead < 0.1f; ahead += 0.02f)
        {
            const Pnt3f at = TrackRun::route(here - kBehind + ahead, 0.0f, up + 2.5f);
            if (CanyonShape::rockAt(at.x, at.y, at.z))
                return false;
        }
        return true;
    };
    while (clear < kHighest && free(clear + 1.0f))
        clear += 1.0f;
    m_high += (clear - m_high) *
              (seconds > 0.0f ? 1.0f - expf(-(clear < m_high ? 7.0f : 2.0f) * seconds) : 1.0f);
    const Pnt3f eye = TrackRun::route(here - kBehind, 0.0f, m_high);
    const Pnt3f to = TrackRun::route(here + kLookAhead, 0.0f, 3.0f);
    const float x = eye.x - to.x, y = eye.y - to.y, z = eye.z - to.z;
    const float flat = (std::max)(0.01f, sqrtf(x * x + z * z));
    const float target[3] = {to.x, to.y, to.z};
    m_tw.trainView->cameras.arcball.lookFrom(
        target, x / flat, z / flat, atan2f(y, flat) * 57.29578f, sqrtf(flat * flat + y * y));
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
    // the rows, and round the next one's place that is steered for a frame:
    // green when it is open, red when it is not
    bool framed = m_run.over();
    for (const TrackRun::Row &row : m_run.rows())
    {
        // (once the train is in it, it shrinks out of the camera's way)
        const float past = (m_run.trainAlong() - row.along) * 14.0f;
        const float left = (std::max)(0.0f, 1.0f - (std::max)(0.0f, past));
        const Pnt3f middle = TrackRun::route(row.along), right = TrackRun::route(row.along, 1.0f);
        const Pnt3f up(0.0f, 1.0f, 0.0f);
        const Pnt3f side(right.x - middle.x, 0.0f, right.z - middle.z);
        const Pnt3f way(side.z, 0.0f, -side.x);
        const auto put = [&](const Prop &p, const Pnt3f &at, float x, float y, float width,
                             float height, float depth) {
            out.push_back(along(p, at, side, up, way, x, y, width, height, depth));
        };
        for (int lane = 0; lane < TrackRun::kLanes; ++lane)
            for (int level = 0; level < TrackRun::kLevels; ++level)
            {
                if (!row.blocked[lane][level])
                    continue;
                const Pnt3f at = TrackRun::middleOf(row.along, {lane, level});
                const bool hit = row.hitAt >= 0.0f && row.hit.lane == lane;
                if (!hit && left <= 0.0f)
                    continue;
                if (!hit)
                {
                    for (int band = 0; band < 3; ++band)
                    {
                        const Prop p = band == 1 ? painted(244, 238, 224) : painted(214, 48, 40);
                        put(p, at, 0.0f, static_cast<float>(band - 1) * 1.9f * left, 6.2f * left,
                            1.9f * left, 3.0f * left);
                    }
                    continue;
                }
                // it flies to pieces
                const float age = time - row.hitAt;
                if (age > 0.7f || level != row.hit.level)
                    continue;
                for (int i = 0; i < 12; ++i)
                {
                    const float x = static_cast<float>(i % 3 - 1),
                                y = static_cast<float>(i / 3) - 1.0f;
                    const Prop p = i % 2 == 0 ? painted(244, 238, 224) : painted(214, 48, 40);
                    const float size = 1.5f * (1.0f - age / 0.7f);
                    const Pnt3f from(at.x + way.x * age * (26.0f + 5.0f * y), at.y,
                                     at.z + way.z * age * (26.0f + 5.0f * y));
                    put(p, from, x * (1.8f + age * 16.0f),
                        y * 1.6f + age * (12.0f + 6.0f * y) - 26.0f * age * age, size, size, size);
                }
            }
        if (framed || row.passed || row.along < m_run.headAlong()) // (the rails are there already)
            continue;
        framed = true;
        const TrackRun::Cell cell = m_run.cell();
        const Prop p = row.blocked[cell.lane][cell.level] ? painted(255, 70, 50, 0.9f)
                                                          : painted(110, 255, 120, 0.9f);
        const Pnt3f at = TrackRun::middleOf(row.along, cell);
        for (const float end : {-1.0f, 1.0f})
        {
            put(p, at, end * 3.3f, 0.0f, 0.4f, 6.2f, 3.4f);
            put(p, at, 0.0f, end * 3.0f, 6.6f, 0.4f, 3.4f);
        }
    }
    return out;
}

void RunPlay::layOut(ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const Color back = {0, 0, 0, 150};
    // a hit is seen all over the picture
    if (m_run.sinceHit() < 0.35f)
    {
        const float left = 1.0f - m_run.sinceHit() / 0.35f;
        gui.fill({0, 0, gui.width(), gui.height()},
                 {230, 30, 20, static_cast<unsigned char>(110.0f * left)});
    }
    gui.fill({cx - 90, 4, 180, 36}, back);
    gui.text(cx, 8, std::to_string(m_run.score()), ui::kYellow, Align::Center);
    gui.text(cx - 84, 18, "Speed " + std::to_string(static_cast<int>(m_run.speed())));
    gui.text(cx + 84, 18, "Best " + std::to_string((std::max)(best, m_run.score())), ui::kWhite,
             Align::Right);
    for (int i = 0; i < TrackRun::kHearts; ++i)
        heart(gui, cx - 16 + i * 12, 29, i < m_run.hearts());
    if (!m_run.over() && m_run.seconds() < 7.0f)
    {
        const std::string how = "A D lane   W S high or low   Keep the frame green";
        const int w = ui::PixelFont::textWidth(how) + 12, y = gui.height() - 50;
        gui.fill({cx - w / 2, y - 4, w, 16}, back);
        gui.text(cx, y, how, ui::kWhite, Align::Center);
    }
    if (!m_run.over() || m_run.since() < 0.6f)
        return;
    const int y = gui.height() / 2 + 20;
    gui.fill({cx - 100, y, 200, 62}, back);
    gui.text(cx, y + 6, "CRASH!", {255, 150, 110, 255}, Align::Center);
    gui.text(cx, y + 19,
             (m_record ? "New best: " : "Score ") + std::to_string(m_run.score()) + "   Crystals " +
                 std::to_string(m_run.crystalsTaken()),
             ui::kWhite, Align::Center);
    if (gui.button({cx - 66, y + 35, 132, 20}, "Again (Space)"))
        start();
}
