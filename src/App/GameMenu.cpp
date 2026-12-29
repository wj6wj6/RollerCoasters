/************************************************************************
     File:        GameMenu.cpp

     Comment:     See GameMenu.h. Layouts follow a block game's screens:
                  GUI units (Gui.h), a title near the top, settings in two
                  columns of 150 wide buttons on rows 24 apart starting a
                  sixth of the way down, and "Done" below them.

*************************************************************************/

#include "GameMenu.h"
#include "GameMenuLayout.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "CallBacks.H"
#include "Folders.h"
#include "KeyBinds.h"
#include "PerfOverlay.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/PixelFont.h"
#include "VulkanGame.h"

namespace
{
using GameMenuLayout::fit;
using GameMenuLayout::kButtonH;
using GameMenuLayout::kRowStep;
using GameMenuLayout::left;
using GameMenuLayout::right;
using GameMenuLayout::top;
using ui::Rect;

constexpr double kSlotNameSeconds = 2.0;

struct Slot
{
    ui::UiAtlas::IconId icon;
    const char *name;
};

// The hotbar's keys for the hints: "1-9", or each slot's key when they were
// changed ("12C456789"), or just where to see them.
std::string hotbarKeys(const KeyBinds &keys)
{
    std::string text;
    bool changed = false;
    for (int i = 0; i < GameMenu::kSlots; ++i)
    {
        const auto action =
            static_cast<KeyBinds::Action>(static_cast<int>(KeyBinds::Action::Slot1) + i);
        changed |= !keys.isDefault(action);
        const std::string key = keys.keyText(action);
        if (key.size() != 1)
            return "Keys in Controls:";
        text += key;
    }
    return changed ? text : "1-9";
}
} // namespace

//************************************************************************
//
// * Opening, closing and going back
//========================================================================
void GameMenu::flush(TrainWindow &tw)
{
    if (!m_materialsDirty)
        return;
    m_materialsDirty = false;
    tw.materialsChanged();
}

void GameMenu::show(TrainWindow &tw, Screen screen)
{
    if (screen != Screen::None && m_screen == Screen::None)
    {
        // The mouse is for the menu now, and a held flying key stops.
        tw.trainView->setMouseCaptured(false);
        tw.trainView->cameras.flyCam.stop();
    }
    if (screen == Screen::World)
        tw.listTexturePacks(tw.texturePackPath); // packs put in the folder meanwhile show up
    if ((screen == Screen::LoadTrack || screen == Screen::SaveTrack) && screen != m_screen)
    {
        // read the folder again: files put there meanwhile show up
        m_tracks = Folders::list(trackFolder(), ".txt");
        m_trackScroll = 0;
        markSaveName();
    }
    if (screen == Screen::None && !m_riding)
    {
        // Leaving the title: the ride starts looking ahead, not where the
        // title's slow turn left the view.
        m_riding = true;
        tw.trainView->cameras.headLook.reset();
    }
    // "Added ..." belongs to the screen the files were dropped on, also
    // after a notice over it about the files that were not
    const auto overlay = [](Screen s) { return s == Screen::Notice || s == Screen::Confirm; };
    if (screen != m_screen && !overlay(screen) && !overlay(m_screen))
        m_dropNote.clear();
    if (screen != m_screen)
        m_pickAction = -1; // leaving Controls drops a key being set
    if (m_screen == Screen::Materials && screen != Screen::Materials)
        flush(tw); // kept for the next run once left, not at every drag
    m_enter = false;
    m_screen = screen;
    m_guiHasMouse = false;
    tw.trainView->damage(1);
}

void GameMenu::back(TrainWindow &tw)
{
    switch (m_screen)
    {
    case Screen::Title:
        break; // the title is where it starts; Quit is a button
    case Screen::Options:
    case Screen::SelectWorld:
        show(tw, Screen::Title);
        break;
    case Screen::None:
    case Screen::Pause:
        show(tw, Screen::None);
        break;
    case Screen::LoadTrack:
    case Screen::SaveTrack:
        show(tw, m_riding ? Screen::Track : Screen::Title);
        break;
    case Screen::Notice:
    case Screen::Confirm:
        m_yes = nullptr;
        show(tw, m_return);
        break;
    case Screen::VideoLight:
    case Screen::VideoWater:
    case Screen::VideoScaling:
    case Screen::VideoRays:
    case Screen::Materials:
        show(tw, Screen::Video);
        break;
    default:
        show(tw, m_riding ? Screen::Pause : Screen::Options);
        break;
    }
}

void GameMenu::notify(TrainWindow &tw, const std::string &title, const std::string &text)
{
    m_return = m_screen == Screen::Notice || m_screen == Screen::Confirm ? m_return : m_screen;
    m_title = title;
    m_lines.clear();
    size_t start = 0;
    for (size_t end; (end = text.find('\n', start)) != std::string::npos; start = end + 1)
        m_lines.push_back(text.substr(start, end - start));
    m_lines.push_back(text.substr(start));
    m_yes = nullptr;
    show(tw, Screen::Notice);
}

void GameMenu::confirm(TrainWindow &tw, const std::string &question,
                       std::function<void(TrainWindow &)> yes)
{
    m_return = m_screen == Screen::Notice || m_screen == Screen::Confirm ? m_return : m_screen;
    m_title = question;
    m_lines.clear();
    m_yes = std::move(yes);
    show(tw, Screen::Confirm);
}

void GameMenu::say(const std::string &text)
{
    m_slotName = text;
    m_slotNameUntil = m_now + kSlotNameSeconds;
}

//************************************************************************
//
// * Files dropped on the window, added as a block game adds the packs
//   dropped on its pack screen: copied into the folder the list shows
//========================================================================
void GameMenu::dropped(TrainWindow &tw, const std::vector<std::string> &paths)
{
    // a question waits for Yes or No first
    if (m_screen == Screen::Confirm || paths.empty())
        return;
    std::string track; // the last track added: picked in Load Track
    std::vector<std::string> tracks, packs, refused;
    for (const std::string &path : paths)
    {
        std::filesystem::path p = std::filesystem::u8path(path);
        if (!p.has_filename())
            p = p.parent_path();
        const std::string name = p.filename().u8string();
        std::string error;
        if (Folders::withExtension(name, ".txt") == name) // a track file, .txt in any case
        {
            const std::string copied = Folders::copyInto(path, trackFolder(), error);
            if (copied.empty())
                refused.push_back(name + ": " + error);
            else
            {
                track = copied;
                tracks.push_back(copied);
            }
            continue;
        }
        std::string pack;
        if (addTexturePack(&tw, path, pack, error))
            packs.push_back(pack);
        else
            refused.push_back(name + ": " + error);
    }

    auto added = [](const std::vector<std::string> &names) {
        std::string text = "Added " + names.front();
        if (names.size() > 1)
            text += " and " + std::to_string(names.size() - 1) + " more";
        return text;
    };
    if (!tracks.empty())
    {
        if (m_screen != Screen::LoadTrack)
            show(tw, Screen::LoadTrack);
        readTracks(track);
        m_dropNote = added(tracks);
    }
    else if (!packs.empty())
    {
        if (m_screen != Screen::World)
            show(tw, Screen::World);
        for (size_t i = 0; i < tw.texturePackNames.size(); ++i)
            if (tw.texturePackNames[i] == packs.back())
                m_packScroll = static_cast<int>(i);
        m_dropNote = added(packs);
    }
    if (!refused.empty())
    {
        std::string text;
        for (const std::string &line : refused)
            text += (text.empty() ? "" : "\n") + line;
        notify(tw,
               tracks.empty() && packs.empty() ? "Nothing was added" : "Not everything was added",
               text + "\nDrop track files (.txt) or texture packs (.zip or folders).");
    }
    tw.trainView->damage(1);
}

//************************************************************************
//
// * Events before the view: true when the interface took them
//========================================================================
bool GameMenu::input(TrainWindow &tw, const InputEvent &e)
{
    ui::Gui &gui = tw.trainView->m_gui;
    switch (e.type)
    {
    case InputType::KeyDown: {
        if (pickingKey())
            return pickKey(tw, e);
        if (e.key == Key::Escape)
        {
            if (open())
            {
                back(tw);
                return true;
            }
            // a move, tilt or new point in progress: Esc cancels that first
            if (tw.trainView->editor.editing())
                return false;
            show(tw, Screen::Pause);
            return true;
        }
        if (open())
        {
            // Backspace for the Save screen's name field, Enter for Load or
            // Save; nothing reaches the view (WASD would fly behind the menu).
            gui.feed(e);
            if (e.key == Key::Enter || e.key == Key::KeypadEnter)
                m_enter = true;
            tw.trainView->damage(1);
            return true;
        }
        using Action = KeyBinds::Action;
        const KeyBinds &keys = tw.keys;
        if (keys.matches(Action::HideHud, e))
        {
            hudHidden = !hudHidden;
            tw.trainView->damage(1);
            return true;
        }
        if (keys.matches(Action::PerfScreen, e))
        {
            perfShown = !perfShown;
            tw.trainView->damage(1);
            return true;
        }
        // a move, tilt or new point in progress keeps the keys until it ends
        if (tw.trainView->editor.editing())
            return false;
        for (int slot = 0; slot < kSlots; ++slot)
            if (keys.matches(static_cast<Action>(static_cast<int>(Action::Slot1) + slot), e))
            {
                useSlot(tw, slot, m_now);
                return true;
            }
        if (keys.matches(Action::Run, e))
        {
            tw.settings.run = !tw.settings.run;
            tw.damageMe();
            return true;
        }
        if (keys.matches(Action::FreezeTime, e))
        {
            tw.settings.frozen = !tw.settings.frozen;
            tw.damageMe();
            return true;
        }
        const bool faster = keys.matches(Action::Faster, e);
        if (faster || keys.matches(Action::Slower, e))
        {
            float &speed = tw.settings.speed;
            speed += faster ? 0.5f : -0.5f;
            speed = speed < 0.0f ? 0.0f : (speed > 10.0f ? 10.0f : speed);
            tw.damageMe();
            return true;
        }
        return false;
    }
    case InputType::KeyUp:
        // a modifier let go on its own, while Controls waits: it is the key
        if (pickingKey())
        {
            if (m_pickModifier != 0 && KeyBinds::normalize(e.key) == m_pickModifier)
                setPickedKey(tw, m_pickModifier, e.state);
            return true;
        }
        return false;
    case InputType::Push:
        // a click while Controls waits for a key: keep the key it had
        if (pickingKey())
        {
            m_pickAction = -1;
            tw.trainView->damage(1);
            return true;
        }
        [[fallthrough]];
    case InputType::Release:
    case InputType::Drag:
    case InputType::Move:
    case InputType::Wheel: {
        if (open())
        {
            gui.feed(e);
            tw.trainView->damage(1);
            return true;
        }
        // Riding: only a press on the hotbar is the interface's, and then
        // its drag and release too. Anything else, also a drag that started
        // in the view and crosses the hotbar, is the view's.
        if (e.type == InputType::Push && gui.covers(e.x, e.y))
        {
            m_guiHasMouse = true;
            gui.feed(e);
            tw.trainView->damage(1);
            return true;
        }
        if (m_guiHasMouse && (e.type == InputType::Drag || e.type == InputType::Release))
        {
            gui.feed(e);
            if (e.type == InputType::Release)
                m_guiHasMouse = false;
            return true;
        }
        if (e.type == InputType::Move && !hudHidden)
        {
            gui.feed(e); // the slot under the mouse lights up; the view still gets the move
            tw.trainView->damage(1);
        }
        return false;
    }
    case InputType::Text:
        if (!open())
            return false;
        if (pickingKey())
            return true;
        gui.feed(e);
        tw.trainView->damage(1);
        return true;
    case InputType::Unfocus:
    case InputType::Hide:
        gui.feed(e);
        m_guiHasMouse = false;
        m_pickAction = -1; // its keys' releases will not come
        return false;
    case InputType::Focus:
    case InputType::Enter:
        // back from the file manager: files put in the folder meanwhile show up
        readFolders(tw);
        return false;
    default:
        return false;
    }
}

//************************************************************************
//
// * The hotbar: 1-5 cameras, 6 Edit, 7 Add point, 8 Delete point, 9 Run
//========================================================================
void GameMenu::useSlot(TrainWindow &tw, int slot, double seconds)
{
    static const std::array<const char *, kSlots> names = {
        "World Camera", "Train Camera", "Chase Camera", "Top View",  "Fly Camera",
        "Edit Points",  "Add Point",    "Delete Point", "Run / Stop"};
    if (slot < 0 || slot >= kSlots)
        return;
    switch (slot)
    {
    case 0:
    case 1:
    case 2:
    case 3:
    case 4:
        tw.setCamera(static_cast<CameraView>(slot));
        break;
    case 5:
        tw.trainView->editor.finishEdits();
        tw.settings.edit = !tw.settings.edit;
        break;
    case 6:
        addPointCB(&tw);
        break;
    case 7:
        deletePointCB(&tw);
        break;
    case 8:
        tw.settings.run = !tw.settings.run;
        break;
    default:
        break;
    }
    m_slotName = names.at(static_cast<size_t>(slot));
    if (slot == 5)
        m_slotName += tw.settings.edit ? ": ON" : ": OFF";
    m_slotNameUntil = seconds + kSlotNameSeconds;
    tw.damageMe();
}

//************************************************************************
//
// * Every frame
//========================================================================
void GameMenu::draw(TrainWindow &tw, ui::Gui &gui, double seconds)
{
    m_now = seconds;
    if (open())
    {
        // the world stays visible, darkened, as behind a paused game's menu;
        // with no world the dirt behind is already dark
        if (inWorld())
            gui.fill({0, 0, gui.width(), gui.height()}, ui::kDim);
        switch (m_screen)
        {
        case Screen::Title:
            drawTitle(tw, gui);
            break;
        case Screen::Options:
            drawOptions(tw, gui);
            break;
        case Screen::SelectWorld:
            drawSelectWorld(tw, gui);
            break;
        case Screen::Pause:
            drawPause(tw, gui);
            break;
        case Screen::Ride:
            drawRide(tw, gui);
            break;
        case Screen::Camera:
            drawCamera(tw, gui);
            break;
        case Screen::Track:
            drawTrack(tw, gui);
            break;
        case Screen::Video:
        case Screen::VideoLight:
        case Screen::VideoWater:
        case Screen::VideoScaling:
        case Screen::VideoRays:
            drawVideo(tw, gui);
            break;
        case Screen::Materials:
            drawMaterials(tw, gui);
            break;
        case Screen::World:
            drawWorld(tw, gui);
            break;
        case Screen::Controls:
            drawControls(tw, gui);
            break;
        case Screen::LoadTrack:
            drawLoadTrack(tw, gui);
            break;
        case Screen::SaveTrack:
            drawSaveTrack(tw, gui);
            break;
        case Screen::Notice:
            drawNotice(tw, gui);
            break;
        case Screen::Confirm:
            drawConfirm(tw, gui);
            break;
        case Screen::None:
            break;
        }
        return;
    }
    if (!hudHidden && tw.showClock < 0)
        drawHud(tw, gui, seconds);
}

//************************************************************************
//
// * The performance screen (F3)
//========================================================================
void GameMenu::drawPerf(TrainWindow &tw, ui::Gui &gui)
{
    const TrainView &view = *tw.trainView;
    PerfInfo info;
    info.version = std::string("RollerCoasters ") + ROLLERCOASTERS_VERSION;
    info.renderer = view.glRenderer;
    info.glVersion = view.glVersionText;
    info.lines = PerfOverlay::sceneLines(tw.settings);
    info.lines.push_back(view.trackSamplesLine());
    // (Frame Generation shows its pictures without waiting for the screen)
    info.vsync = !tw.vulkan || tw.vulkan->info().presentMode == "FIFO";
    info.moving = tw.moving();
    info.picture = view.pictureLine();
    info.generation = view.generationLine();
    info.maxFps = tw.automated ? 0 : tw.savedOptions.maxFps; // as TrainWindow::run paces
    info.gpuTimer = view.perfGpuOn;
    info.memory = PerfStats::memoryLine(PerfStats::memory());
    // the driver is asked for the card's memory twice a second, not each frame
    const double now = PerfStats::clock();
    if (now - m_cardMemoryRead >= 0.5)
    {
        m_cardMemoryRead = now;
        m_cardMemory = view.cardMemoryLine();
    }
    info.cardMemory = m_cardMemory;
    PerfOverlay::draw(gui, view.perf, info, now);
}

void GameMenu::drawHud(TrainWindow &tw, ui::Gui &gui, double seconds)
{
    const SceneSettings &s = tw.settings;

    // Key hints, top left, each line on a faint dark strip.
    // the keys as set in Controls
    using Action = KeyBinds::Action;
    const KeyBinds &keys = tw.keys;
    char speed[64];
    std::snprintf(speed, sizeof(speed), "%s %s  Speed %.1f", keys.keyText(Action::Slower).c_str(),
                  keys.keyText(Action::Faster).c_str(), static_cast<double>(s.speed));
    const std::vector<std::string> hints = {
        "Esc  Menu",
        keys.keyText(Action::Run) + (s.run ? "  Stop the train" : "  Run the train"),
        keys.keyText(Action::FreezeTime) + (s.frozen ? "  Resume time" : "  Freeze time"),
        speed,
        hotbarKeys(keys) + "  Hotbar",
        keys.keyText(Action::HideHud) + "  Hide this"};
    // the performance screen takes the corner, as a block game's debug screen
    if (perfShown)
        drawPerf(tw, gui);
    for (size_t i = 0; i < hints.size() && !perfShown; ++i)
    {
        const int y = 2 + static_cast<int>(i) * 10;
        gui.fill({1, y, ui::PixelFont::textWidth(hints[i]) + 3, 10}, {0, 0, 0, 90});
        gui.text(2, y + 1, hints[i], i == 1 ? ui::kYellow : ui::kWhite);
    }

    // The hotbar: nine slots 20 units apart, like a block game's.
    const int barW = 182;
    const int x0 = gui.width() / 2 - barW / 2;
    const int y0 = gui.height() - 22;
    const Slot slots[kSlots] = {{ui::UiAtlas::ICON_WORLD, "World"},
                                {ui::UiAtlas::ICON_TRAIN, "Train"},
                                {ui::UiAtlas::ICON_CHASE, "Chase"},
                                {ui::UiAtlas::ICON_TOP, "Top"},
                                {ui::UiAtlas::ICON_FLY, "Fly"},
                                {ui::UiAtlas::ICON_EDIT, "Edit"},
                                {ui::UiAtlas::ICON_ADD, "Add"},
                                {ui::UiAtlas::ICON_DELETE, "Delete"},
                                {s.run ? ui::UiAtlas::ICON_STOP : ui::UiAtlas::ICON_RUN, "Run"}};
    const int chosen = static_cast<int>(s.camera);
    for (int i = 0; i < kSlots; ++i)
    {
        const Rect r = {x0 + i * 20, y0, 22, 22};
        if (gui.area(r))
            useSlot(tw, i, seconds);
        gui.skin(r, ui::UiAtlas::SLOT);
        // a switch that is on (Edit, Run) glows green under its icon
        const bool lit = (i == 5 && s.edit) || (i == 8 && s.run);
        if (lit)
            gui.fill({r.x + 2, r.y + 2, 18, 18}, {90, 200, 90, 110});
        if (gui.isHovered(r))
            gui.fill({r.x + 2, r.y + 2, 18, 18}, {255, 255, 255, 60});
        gui.icon(r.x + 3, r.y + 3, slots[i].icon);
        // the slot's key, small in the corner, as an item's count (if it fits)
        const std::string key =
            keys.keyText(static_cast<Action>(static_cast<int>(Action::Slot1) + i));
        if (ui::PixelFont::textWidth(key) <= 16)
            gui.text(r.x + 19, r.y + 12, key, ui::kWhite, ui::Align::Right);
    }
    gui.skin({x0 + chosen * 20 - 1, y0 - 1, 24, 24}, ui::UiAtlas::SLOT_SELECTED);

    // Above the hotbar: that the time is frozen (or the train would seem
    // broken), the slot just used, then what the view is doing.
    int lineY = y0 - 12;
    if (s.frozen)
    {
        gui.text(gui.width() / 2, lineY,
                 "Time is frozen (" + keys.keyText(Action::FreezeTime) + " to resume)", ui::kYellow,
                 ui::Align::Center);
        lineY -= 12;
        // (how far Path Tracing has got: a few hundred look clean)
        VulkanScene *const world = tw.vulkan ? tw.vulkan->world() : nullptr;
        if (world && world->averaged() > 0)
        {
            gui.text(gui.width() / 2, lineY,
                     "Path tracing: " + std::to_string(world->averaged()) + " samples", ui::kWhite,
                     ui::Align::Center);
            lineY -= 12;
        }
    }
    if (seconds < m_slotNameUntil && !m_slotName.empty())
    {
        gui.text(gui.width() / 2, lineY, m_slotName, ui::kWhite, ui::Align::Center);
        lineY -= 12;
        tw.trainView->damage(1); // draw again so it goes away on time
    }
    const std::string &status = tw.trainView->m_statusText;
    if (!status.empty())
        gui.text(gui.width() / 2, lineY, status, ui::kWhite, ui::Align::Center);
}

//************************************************************************
//
// * Shared screen chrome and modal dialogs
//========================================================================
void GameMenu::title(ui::Gui &gui, const std::string &text)
{
    gui.text(gui.width() / 2, top(gui) - 22, text, ui::kWhite, ui::Align::Center);
}

bool GameMenu::done(TrainWindow &tw, ui::Gui &gui, int row)
{
    const Rect r = {gui.width() / 2 - 100, top(gui) + row * kRowStep + 8, 200, kButtonH};
    if (!gui.button(r, "Done"))
        return false;
    back(tw);
    return true;
}

void GameMenu::drawNotice(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, m_title);
    for (size_t i = 0; i < m_lines.size(); ++i)
        gui.text(gui.width() / 2, top(gui) + 6 + static_cast<int>(i) * 11,
                 fit(m_lines[i], gui.width() - 20), ui::kWhite, ui::Align::Center);
    const int row = 1 + static_cast<int>(m_lines.size()) / 2;
    if (gui.button({gui.width() / 2 - 100, top(gui) + row * kRowStep + 8, 200, kButtonH}, "OK") ||
        m_enter)
    {
        m_enter = false;
        back(tw);
    }
}

void GameMenu::drawConfirm(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, m_title);
    if (gui.button(left(gui, 1), "Yes") || m_enter)
    {
        m_enter = false;
        std::function<void(TrainWindow &)> yes = std::move(m_yes);
        m_yes = nullptr;
        m_screen = m_return; // where Yes leads from, unless it shows something else
        if (yes)
            yes(tw);
        tw.trainView->damage(1);
        return;
    }
    if (gui.button(right(gui, 1), "No"))
        back(tw);
}
