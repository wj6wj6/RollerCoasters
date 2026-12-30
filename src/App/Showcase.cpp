/************************************************************************
     File:        Showcase.cpp

     Comment:     See Showcase.h.

*************************************************************************/

#include "Showcase.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "CallBacks.H"
#include "GameMenu.h"
#include "TourShow.h"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/HanFont.h"
#include "Ui/PixelFont.h"
#include "VulkanGame.h"

namespace
{
using ShowcasePages::kButton;
using ShowcasePages::kPadding;
using ShowcasePages::kStep;
using ShowcasePages::Live;
using ShowcasePages::Needs;
using ShowcasePages::Page;
using ShowcasePages::Place;
using ui::Rect;

constexpr ui::Color kPanel = {12, 14, 22, 205};
constexpr ui::Color kTitle = {255, 224, 130, 255};
constexpr ui::Color kChapter = {150, 205, 255, 255};
constexpr ui::Color kFormula = {190, 240, 190, 255};
constexpr ui::Color kNote = {255, 170, 120, 255};
constexpr ui::Color kChosen = {120, 240, 120, 255};

constexpr double kStoneSeconds = 2.6;

int count()
{
    return static_cast<int>(ShowcasePages::all().size());
}

const Page &at(int page)
{
    return ShowcasePages::all()[static_cast<size_t>(page)];
}

float units(int fontPixels, int dot, int scale)
{
    return static_cast<float>(fontPixels * dot) / static_cast<float>(scale);
}
} // namespace

//************************************************************************
//
// * Borrowing the world, and giving it back
//========================================================================
void Showcase::enter()
{
    if (m_active)
        return;
    TrainView &view = *tw.trainView;
    m_fromTitle = !tw.menu.inWorld();
    tw.journey.leave();
    tw.stopShow();
    view.editor.finishEdits();
    m_settings = tw.settings;
    m_track = tw.m_Track;
    m_history = tw.m_history;
    m_selected = view.editor.selectedCube;
    view.cameras.flyCam.position(m_fly[0], m_fly[1], m_fly[2]);
    m_fly[3] = view.cameras.flyCam.yaw();
    m_fly[4] = view.cameras.flyCam.pitch();
    m_hudHidden = tw.menu.hudHidden;
    m_perfShown = tw.menu.perfShown;
    m_active = true;

    tw.menu.hudHidden = false;
    tw.menu.perfShown = false;
    layGrandTour(&tw);
    tw.menu.show(tw, GameMenu::Screen::None); // in the world: its menus from here on
    tw.menu.show(tw, GameMenu::Screen::Showcase);
    go(kContents);
}

void Showcase::leave()
{
    if (!m_active)
        return;
    m_active = false;
    TrainView &view = *tw.trainView;
    tw.endShowPart();
    view.editor.finishEdits();
    view.setMouseCaptured(false);
    view.cameras.flyCam.stop();
    tw.settings = m_settings;
    tw.m_Track = m_track;
    tw.m_history = m_history;
    view.editor.selectedCube = m_selected;
    tw.menu.hudHidden = m_hudHidden;
    tw.menu.perfShown = m_perfShown;
    tw.setCamera(tw.settings.camera);
    if (tw.settings.camera == CameraView::Fly) // (else it stays where the last page looked from)
        view.cameras.flyCam.setPose(m_fly[0], m_fly[1], m_fly[2], m_fly[3], m_fly[4]);
    if (m_fromTitle)
        tw.menu.toTitle(tw);
    else
        tw.menu.show(tw, GameMenu::Screen::Pause);
}

bool Showcase::presenting() const
{
    return m_active && tw.menu.screen() == GameMenu::Screen::Showcase;
}

float Showcase::covers() const
{
    if (!presenting() || m_page == kContents || tw.menu.hudHidden)
        return 0.0f;
    const int scale = ui::Gui::autoScale(tw.trainView->w(), tw.trainView->h());
    const int width = tw.trainView->w() / scale;
    return static_cast<float>(width - ShowcasePages::panel(width, tw.trainView->h() / scale).x) /
           static_cast<float>(width);
}

//************************************************************************
//
// * A page and its choices
//========================================================================
void Showcase::go(int page)
{
    m_page = (std::max)(kContents, (std::min)(page, count() - 1));
    const bool list = m_page == kContents;
    tw.endShowPart();
    tw.trainView->cameras.flyCam.stop();
    m_choice = list ? -1 : at(m_page).chosen;
    if (list)
    {
        const Place behind = ShowcasePages::contents();
        tw.settings = ShowcasePages::base(m_settings);
        tw.settings.timeOfDay = behind.hour;
        place(behind);
    }
    else
    {
        tw.settings = ShowcasePages::settings(m_settings, at(m_page), m_choice);
        place(at(m_page).place);
    }
    tw.menu.perfShown = !list && at(m_page).live == Live::Performance;
    m_nextStone = 0.0;
    m_lastTime = -1.0;
    m_speed = 0.0f;
    m_viewHasMouse = false;
    tw.damageMe();
}

void Showcase::resume()
{
    const int choice = m_choice;
    tw.trainView->setMouseCaptured(false);
    tw.trainView->editor.finishEdits();
    layGrandTour(&tw); // (its points may have been moved)
    tw.menu.hudHidden = false;
    tw.menu.show(tw, GameMenu::Screen::Showcase);
    go(m_page);
    choose(choice);
}

void Showcase::choose(int choice)
{
    if (m_page == kContents)
        return;
    const Page &page = at(m_page);
    const int choices = static_cast<int>(page.choices.size());
    if (choices == 0)
        return;
    m_choice = (choice % choices + choices) % choices;
    const bool frozen = tw.settings.frozen;
    tw.settings = ShowcasePages::settings(m_settings, page, m_choice);
    tw.settings.frozen |= frozen; // (T: to compare one moment)
    tw.damageMe();
}

void Showcase::place(const Place &place)
{
    if (place.cue >= 0.0f)
    {
        tw.playShowPart(place.cue);
        return;
    }
    tw.m_Track.trainU = place.u;
    tw.setCamera(place.camera);
    SceneCameras &cameras = tw.trainView->cameras;
    if (place.camera == CameraView::Fly)
        cameras.flyCam.setPose(place.fly[0], place.fly[1], place.fly[2], place.fly[3],
                               place.fly[4]);
    else if (HeadLook *look = cameras.turningLook())
        look->turn(place.turn, 0.0f);
}

void Showcase::tryIt()
{
    // (the Auto Ride has keys of its own: the train goes on by itself instead)
    if (tw.showClock >= 0)
    {
        tw.endShowPart();
        tw.setCamera(CameraView::Chase);
    }
    tw.menu.show(tw, GameMenu::Screen::None);
}

//************************************************************************
//
// * Keys, and a look round while a page is up
//========================================================================
bool Showcase::input(const InputEvent &e)
{
    TrainView &view = *tw.trainView;
    const bool fly = tw.settings.camera == CameraView::Fly && m_page != kContents;
    if (e.type == InputType::KeyDown)
    {
        using Action = KeyBinds::Action;
        const KeyBinds &keys = tw.keys;
        if (e.key == Key::Escape)
            leave();
        else if (keys.matches(Action::HideHud, e))
            tw.menu.hudHidden = !tw.menu.hudHidden;
        else if (keys.matches(Action::PerfScreen, e))
            tw.menu.perfShown = !tw.menu.perfShown;
        else if (e.key == Key::Right || e.key == Key::PageDown)
            go(m_page + 1);
        else if (e.key == Key::Left || e.key == Key::PageUp)
            go(m_page - 1);
        else if (e.key == Key::Home)
            go(kContents);
        else if (e.key == Key::Down)
            choose(m_choice + 1);
        else if (e.key == Key::Up)
            choose(m_choice - 1);
        else if (e.key == Key::Enter || e.key == Key::KeypadEnter)
        {
            if (m_page == kContents)
                go(0);
            else
                tryIt();
        }
        else if (m_page != kContents && e.key >= '1' &&
                 e.key < '1' + static_cast<int>(at(m_page).choices.size()))
            choose(e.key - '1');
        else if (keys.matches(Action::FreezeTime, e))
            tw.settings.frozen = !tw.settings.frozen;
        else if (keys.matches(Action::DropStone, e))
            view.dropStone(e.x, e.y);
        else if (fly)
            view.cameras.flyCam.handle(e);
        else
            view.cameras.handleTrainLook(e); // (its key to look ahead)
        view.damage(1);
        return true;
    }
    if (e.type == InputType::KeyUp)
    {
        view.cameras.flyCam.handle(e);
        return true;
    }
    const bool press = e.type == InputType::Push, drag = e.type == InputType::Drag,
               release = e.type == InputType::Release;
    if (!press && !drag && !release && e.type != InputType::Move && e.type != InputType::Wheel)
        return false;
    // the mouse: the panel's first, else it looks round
    const bool taken = view.m_gui.feed(e);
    if (press)
        m_viewHasMouse = !taken && m_page != kContents && tw.showClock < 0;
    if (m_viewHasMouse && (press || drag || release))
    {
        InputEvent look = e;
        if (look.button == Mouse::Left)
            look.button = Mouse::Right; // (either button looks round with Fly here)
        if (fly)
            view.cameras.flyCam.handle(look);
        else
            view.cameras.handleTrainLook(e);
    }
    if (release)
        m_viewHasMouse = false;
    view.damage(1);
    return true;
}

//************************************************************************
//
// * Every frame
//========================================================================
void Showcase::advance(double now)
{
    if (!presenting() || m_page == kContents || !tw.trainView->frameShowsScene)
        return;
    const Page &page = at(m_page);
    const Place &place = page.place;
    if (place.cue >= 0.0f)
    {
        if (tw.showClock > place.cueEnd)
            tw.playShowPart(place.cue);
        return;
    }
    float &u = tw.m_Track.trainU;
    if (page.live == Live::Speed && m_lastTime >= 0.0 && now > m_lastTime)
    {
        const auto spline = static_cast<TrackSplineType>(tw.settings.spline);
        const Pnt3f gone = tw.m_Track.evaluatePosition(u, spline) +
                           tw.m_Track.evaluatePosition(m_lastU, spline) * -1.0f;
        const float speed = std::sqrt(gone.x * gone.x + gone.y * gone.y + gone.z * gone.z) /
                            static_cast<float>(now - m_lastTime);
        // eased over a third of a second: the last digit can be read
        const float share = (std::min)(1.0f, static_cast<float>(now - m_lastTime) * 3.0f);
        m_speed = m_speed <= 0.0f ? speed : m_speed + (speed - m_speed) * share;
    }
    if (place.until > place.u && u > place.until)
        u = place.u;
    m_lastU = u;
    m_lastTime = now;
    if (place.stones && !tw.settings.frozen && now >= m_nextStone)
    {
        // left of the panel, on the sea before the train: another place each time
        if (m_nextStone > 0.0)
        {
            const int turn = static_cast<int>(now / kStoneSeconds) % 3;
            tw.trainView->dropStone(tw.trainView->w() * (12 + 9 * turn) / 100,
                                    tw.trainView->h() * (72 - 7 * turn) / 100);
        }
        m_nextStone = now + kStoneSeconds;
    }
}

std::string Showcase::lacks(const Page &page) const
{
    switch (page.needs)
    {
    case Needs::OpenGL:
        return tw.vulkan ? "目前是 Vulkan，這頁的效果要改用 OpenGL 才看得到" : "";
    case Needs::Vulkan:
        return tw.vulkan ? "" : "目前是 OpenGL，這頁的效果要改用 Vulkan 才看得到";
    case Needs::RayTracing:
        if (!tw.vulkan)
            return "目前是 OpenGL，這頁的效果要改用 Vulkan 才看得到";
        return tw.vulkan->renderer().rayTracing() ? "" : "這張顯卡不支援光線追蹤，畫面維持原樣";
    case Needs::Nothing:
        break;
    }
    return "";
}

std::string Showcase::live(Live what) const
{
    char text[96];
    switch (what)
    {
    case Live::Speed:
        std::snprintf(text, sizeof(text), "目前車速：每秒 %.0f 單位", static_cast<double>(m_speed));
        return text;
    case Live::Samples:
        return tw.trainView->trackSamplesLine();
    case Live::Triangles:
        std::snprintf(text, sizeof(text), "整列車：%d 個三角形",
                      TrainModel::triangles(tw.settings.smoothTrain ? tw.settings.smoothLevel : 0));
        return text;
    case Live::Averaged: {
        const VulkanScene *world = tw.vulkan ? tw.vulkan->world() : nullptr;
        std::snprintf(text, sizeof(text), "已累積 %d 個樣本", world ? world->averaged() : 0);
        return text;
    }
    case Live::Renderer:
        return std::string("現在使用：") + (tw.vulkan ? "Vulkan" : "OpenGL");
    case Live::Performance:
    case Live::None:
        break;
    }
    return "";
}

//************************************************************************
//
// * The panel
//========================================================================
void Showcase::draw(ui::Gui &gui)
{
    if (tw.menu.hudHidden) // F1: the world alone
        return;
    if (m_page == kContents)
        drawContents(gui);
    else
        drawPage(gui);
}

void Showcase::drawPage(ui::Gui &gui)
{
    const Page &page = at(m_page);
    const Rect box = ShowcasePages::panel(gui.width(), gui.height());
    gui.fill(box, kPanel);
    const int scale = gui.scale();
    const int dot = ShowcasePages::dotFor(page, box, scale);
    const float line = units(ui::HanFont::kLineHeight, dot, scale);
    const Rect area = ShowcasePages::textArea(box, page);

    char number[24];
    std::snprintf(number, sizeof(number), "%d / %d", m_page + 1, count());
    const float left = static_cast<float>(area.x);
    gui.hanText(left, static_cast<float>(box.y + 5), page.chapter, dot, kChapter);
    gui.text(box.x + box.w - kPadding, box.y + 6, number, ui::kGrey, ui::Align::Right);

    const ShowcasePages::Lines lines = ShowcasePages::layOut(page, area.w * scale / dot);
    float y = static_cast<float>(area.y);
    const auto print = [&](const std::vector<std::string> &part, ui::Color colour) {
        if (part.empty())
            return;
        for (const std::string &text : part)
        {
            gui.hanText(left, y, text, dot, colour);
            y += line;
        }
        y += units(ShowcasePages::kGap, dot, scale);
    };
    print(lines.title, kTitle);
    print(lines.text, ui::kWhite);
    print(lines.formula, kFormula);
    print(lines.source, ui::kGrey);
    const std::string missing = lacks(page);
    print(ui::HanFont::wrap(missing.empty() ? live(page.live) : missing, area.w * scale / dot),
          missing.empty() ? kTitle : kNote);

    // the choices, then the pages, then out of here
    const int choices = static_cast<int>(page.choices.size());
    const int across = ShowcasePages::choicesInRow(page, area.w);
    const auto cell = [&area](int row, int n, int i) {
        const int each = (area.w + 2) / n;
        const int x = area.x + i * each;
        return Rect{x, row, i == n - 1 ? area.x + area.w - x : each - 2, kButton};
    };
    int row = area.y + area.h + 2;
    for (int i = 0; i < choices; ++i)
    {
        const Rect r = cell(row + i / across * kStep, across, i % across);
        const bool chosen = i == m_choice;
        if (gui.button(r, page.choices[static_cast<size_t>(i)].name, true,
                       chosen ? kChosen : ui::kWhite))
            choose(i);
        if (chosen)
            gui.fill({r.x + 1, r.y + r.h - 3, r.w - 2, 2}, kChosen);
    }
    row = box.y + box.h - kStep - 2;
    if (gui.button(cell(row, 5, 0), "<", m_page > 0))
        return go(m_page - 1);
    if (gui.button(cell(row, 5, 1), ">", m_page + 1 < count()))
        return go(m_page + 1);
    if (gui.button(cell(row, 5, 2), "List"))
        return go(kContents);
    if (gui.button(cell(row, 5, 3), "Try", true, ui::kYellow))
        return tryIt();
    if (gui.button(cell(row, 5, 4), "Exit"))
        return leave();
    gui.area(box); // the rest of it takes clicks too, so that they are not the view's
}

void Showcase::drawContents(ui::Gui &gui)
{
    const int scale = gui.scale();
    const Rect box = {8, 6, gui.width() - 16, gui.height() - 12};
    gui.fill(box, kPanel);
    constexpr int kColumns = 3;
    const int wide = (box.w - 2 * kPadding) / kColumns;
    const int dot = ShowcasePages::contentsDot(wide * scale, scale);
    const float line = units(ui::HanFont::kLineHeight, dot, scale);

    gui.hanText(static_cast<float>(box.x + kPadding), static_cast<float>(box.y + 6), "技術展示",
                (std::max)(1, scale - 1), kTitle);
    // two chapters down each column (the last one leaves room for the keys);
    // the rows as far apart as fit
    const int first = box.y + 26, foot = box.y + box.h - kStep - 4;
    int column = -1, chapters = 0;
    float y = 0.0f;
    const float step =
        (std::min)(line + 4.0f, static_cast<float>(foot - first) / ShowcasePages::kContentsRows);
    for (int i = 0; i < count(); ++i)
    {
        const Page &page = at(i);
        if (i == 0 || page.chapter != at(i - 1).chapter)
        {
            if (chapters++ % 2 == 0)
            {
                ++column;
                y = static_cast<float>(first);
            }
            else
                y += step * 0.5f;
            gui.hanText(static_cast<float>(box.x + kPadding + column * wide), y, page.chapter, dot,
                        kChapter);
            y += step;
        }
        const Rect r = {box.x + kPadding + column * wide, static_cast<int>(y), wide - 4,
                        static_cast<int>(step)};
        if (gui.area(r))
            return go(i);
        const bool hot = gui.isHovered(r);
        if (hot)
            gui.fill(r, {255, 255, 255, 40});
        gui.hanText(static_cast<float>(r.x), y, ShowcasePages::contentsLine(i), dot,
                    hot ? ui::kYellow : ui::kWhite);
        y += step;
    }
    y += step * 0.5f;
    for (const char *text : ShowcasePages::kKeys)
    {
        gui.hanText(static_cast<float>(box.x + kPadding + column * wide), y, text, dot, ui::kGrey);
        y += step;
    }
    const int buttons = box.y + box.h - kStep - 2;
    if (gui.button({box.x + box.w / 2 - 102, buttons, 100, kButton}, "Start", true, ui::kYellow))
        return go(0);
    if (gui.button({box.x + box.w / 2 + 2, buttons, 100, kButton}, "Exit"))
        return leave();
    gui.area(box);
}
