/************************************************************************
     File:        GameMenu.cpp

     Comment:     See GameMenu.h. Layouts follow a block game's screens:
                  GUI units (Gui.h), a title near the top, settings in two
                  columns of 150 wide buttons on rows 24 apart starting a
                  sixth of the way down, and "Done" below them.

*************************************************************************/

#include "GameMenu.h"
#include "Materials.h"

#include <cctype>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "CallBacks.H"
#include "Folders.h"
#include "PerfOverlay.h"
#include "KeyBinds.h"
#include "Ui/PixelFont.h"
#include "Utilities/Platform.H"
#include "WaterWaves.h"
#include "WorldSave.h"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "VulkanDlss.h"
#include "VulkanGame.h"

namespace
{
using ui::Rect;

constexpr int kRowStep = 24;
constexpr int kButtonH = 20;
constexpr double kSlotNameSeconds = 2.0, kToastSeconds = 3.5;

// The settings screens' grid.
int top(const ui::Gui &gui)
{
    return gui.height() / 6;
}
Rect left(const ui::Gui &gui, int row)
{
    return {gui.width() / 2 - 155, top(gui) + row * kRowStep, 150, kButtonH};
}
Rect right(const ui::Gui &gui, int row)
{
    return {gui.width() / 2 + 5, top(gui) + row * kRowStep, 150, kButtonH};
}
Rect wide(const ui::Gui &gui, int row)
{
    return {gui.width() / 2 - 155, top(gui) + row * kRowStep, 310, kButtonH};
}
// The row split into n equal buttons with 2 units between them; column i.
Rect part(const ui::Gui &gui, int row, int n, int i)
{
    const Rect r = wide(gui, row);
    const int gap = 2;
    const int each = (r.w - gap * (n - 1)) / n;
    const int x = r.x + i * (each + gap);
    const int w = (i == n - 1) ? r.x + r.w - x : each;
    return {x, r.y, w, r.h};
}

struct Slot
{
    ui::UiAtlas::IconId icon;
    const char *name;
};

const char *const kCameraNames[] = {"World", "Train", "Chase", "Top", "Fly"};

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

// The text, shortened from the front with "..." when it is wider than `width`
// units: the end of a path or file name is the part that tells them apart.
std::string fit(const std::string &text, int width)
{
    if (ui::PixelFont::textWidth(text) <= width)
        return text;
    std::string tail = text;
    while (!tail.empty() && ui::PixelFont::textWidth("..." + tail) > width)
        tail.erase(0, 1);
    return "..." + tail;
}

// How many points the rails are built from (PerfOverlay::trackLine()).
std::string trackSamplesText(const TrainWindow &tw)
{
    return tw.trainView->trackSamplesLine();
}

// "Train: 12345 triangles, subdivided 2 times" under Ride > Smooth Train.
std::string trainText(const SceneSettings &s)
{
    const int triangles = TrainModel::triangles(s.smoothTrain ? s.smoothLevel : 0);
    std::string text = "Train: " + std::to_string(triangles) + " triangles";
    if (s.smoothTrain)
        text += ", Catmull-Clark subdivided " + std::to_string(s.smoothLevel) +
                (s.smoothLevel == 1 ? " time" : " times");
    return text;
}

std::string hoursText(float hours)
{
    const int minutes = static_cast<int>(hours * 60.0f + 0.5f);
    char text[16];
    std::snprintf(text, sizeof(text), "%02d:%02d", (minutes / 60) % 25, minutes % 60);
    return text;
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
    if (screen == Screen::Pause)
        m_riding = true; // (also in a ride the command line went straight to)
    if (screen != Screen::None && m_screen == Screen::None)
    {
        // The mouse is for the menu now, and a held flying key stops.
        tw.trainView->setMouseCaptured(false);
        tw.trainView->cameras.flyCam.stop();
    }
    if (screen == Screen::TexturePacks && (m_screen == Screen::Video || m_screen == Screen::Pause))
        m_packsFrom = m_screen;
    if (screen == Screen::World || screen == Screen::TexturePacks)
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
    case Screen::TexturePacks:
        show(tw, m_packsFrom);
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

// (over the picture and the menus: what was dropped may come at any time)
void GameMenu::toast(const std::string &text)
{
    m_toast = text;
    m_toastUntil = m_now + kToastSeconds;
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
    // the list goes to the pack added last
    const auto newest = [&] {
        size_t at = 0;
        for (size_t i = 0; i < tw.texturePackNames.size(); ++i)
            if (tw.texturePackNames[i] == packs.back())
                at = i;
        m_packScroll = static_cast<int>(at);
        return at;
    };
    if (tw.journey.active() && !(tracks.empty() && packs.empty()))
    {
        if (!packs.empty()) // on at once, and the ride goes on
        {
            useTexturePack(&tw, newest());
            if (m_screen == Screen::TexturePacks)
                m_dropNote = "Added and applied " + packs.back();
            else
                toast("Texture pack applied: " + packs.back());
        }
        if (!tracks.empty()) // (its own track stays: picked from the title or a ride)
            notify(tw, "Files added",
                   added(tracks) + "\nChoose it in Play, once this journey is over.");
    }
    else if (!tracks.empty())
    {
        if (m_screen != Screen::LoadTrack)
            show(tw, Screen::LoadTrack);
        readTracks(track);
        m_dropNote = added(tracks);
    }
    else if (!packs.empty())
    {
        if (m_screen != Screen::World && m_screen != Screen::TexturePacks)
            show(tw, Screen::World);
        newest();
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
            // held it skips the journey's scene; else off its map, or back on
            // its train
            if (tw.journey.closeTests() || tw.journey.escape(true))
                return true;
            if (tw.journey.active() && tw.journey.back())
                return true;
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
        if (tw.journey.key(e))
            return true;
        // a move, tilt or new point in progress keeps the keys until it ends
        if (tw.trainView->editor.editing())
            return false;
        if (tw.journey.active()) // (its keys are its own; T stops the time where it is no watch)
        {
            if (!keys.matches(Action::FreezeTime, e))
                return false; // (JourneyPlay::mouse() keeps the rest)
            tw.settings.frozen = !tw.settings.frozen;
            return true;
        }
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
        if (e.key == Key::Escape && tw.journey.escape(false) && !open())
        {
            show(tw, Screen::Pause);
            return true;
        }
        tw.journey.key(e);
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
        if (e.type == InputType::Move && (!hudHidden || tw.journey.testing()))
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
        case Screen::TexturePacks:
            drawTexturePacks(tw, gui);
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
        drawToast(tw, gui);
        return;
    }
    drawToast(tw, gui);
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
    info.lines.push_back(trackSamplesText(tw));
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
    if (tw.journey.active()) // (JourneyPlay says what its keys do)
    {
        if (perfShown)
            drawPerf(tw, gui);
        else if (!tw.journey.watches()) // (a scene says itself how to skip it)
            gui.text(2, 2, tw.journey.deeper() ? "Esc  Back" : "Esc  Menu", {255, 255, 255, 170});
        if (s.frozen)
            gui.text(gui.width() / 2, gui.height() / 2 - 20,
                     "Time is frozen (" + tw.keys.keyText(KeyBinds::Action::FreezeTime) +
                         " to resume)",
                     ui::kYellow, ui::Align::Center);
        return;
    }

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

// A line on something dark at the top, gone again by itself.
void GameMenu::drawToast(TrainWindow &tw, ui::Gui &gui)
{
    const double left = m_toastUntil - m_now;
    if (left <= 0.0 || m_toast.empty())
        return;
    const double in = (std::min)(1.0, (std::min)(left / 0.4, (kToastSeconds - left) / 0.2 + 0.1));
    const auto alpha = [in](double a) { return static_cast<unsigned char>(255.0 * a * in); };
    const std::string text = fit(m_toast, gui.width() - 40);
    const int wide = ui::PixelFont::textWidth(text) + 20;
    const int x = (gui.width() - wide) / 2, y = 26;
    gui.fill({x, y, wide, 17}, {10, 14, 20, alpha(0.78)});
    gui.fill({x, y + 16, wide, 1}, {120, 220, 140, alpha(0.95)});
    gui.text(gui.width() / 2, y + 5, text, {255, 255, 255, alpha(1.0)}, ui::Align::Center);
    tw.trainView->damage(1); // draw again so it goes away on time
}

//************************************************************************
//
// * The screens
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

//************************************************************************
//
// * The title screen
//========================================================================
namespace
{
// Text in blocks: every lit pixel of the font is a block `size` units
// square, its face lighter at the top and speckled like stone, over a darker
// side and bottom, so the letters stand out of the screen.
void blockText(ui::Gui &gui, int centerX, int y, const std::string &text, int size)
{
    const int width = ui::PixelFont::textWidth(text) * size;
    const int depth = size / 2 > 0 ? size / 2 : 1;
    for (int pass = 0; pass < 2; ++pass)
    {
        int pen = centerX - width / 2;
        for (char c : text)
        {
            const int glyph = ui::PixelFont::glyphWidth(c);
            for (int row = 0; row < ui::PixelFont::kCell; ++row)
                for (int column = 0; column < glyph; ++column)
                {
                    if (!ui::PixelFont::pixel(c, column, row))
                        continue;
                    const int x = pen + column * size, rowY = y + row * size;
                    if (pass == 0)
                    {
                        gui.fill({x + depth, rowY + depth, size, size}, {40, 40, 46, 255});
                        continue;
                    }
                    // a few shades, picked by position, as stone has
                    const unsigned hash = (static_cast<unsigned>(x) * 73856093u) ^
                                          (static_cast<unsigned>(rowY) * 19349663u);
                    const int light = 228 - row * 12 - static_cast<int>(hash % 3) * 10;
                    const auto shade = static_cast<unsigned char>(light);
                    gui.fill({x, rowY, size, size},
                             {shade, shade, static_cast<unsigned char>(light + 8), 255});
                }
            pen += (glyph + 1) * size;
        }
    }
}
} // namespace

void GameMenu::drawTitle(TrainWindow &tw, ui::Gui &gui)
{
    // No world is loaded behind the title (TrainView::worldReady()): it is
    // drawn over the dirt.
    const int cx = gui.width() / 2;
    const std::string name = "RollerCoasters";
    const int size = (gui.width() - 40) / ui::PixelFont::textWidth(name) < 4
                         ? (gui.width() - 40) / ui::PixelFont::textWidth(name)
                         : 4;
    const int logoY = gui.height() / 4 - 4 * size - 6;
    blockText(gui, cx, logoY, name, size);
    gui.text(cx, logoY + 8 * size + 6, "Train and Roller Coaster", ui::kYellow, ui::Align::Center);

    const int y = gui.height() / 4 + 40;
    // (its islands come and go in pieces, which only the Vulkan renderer does)
    if (gui.button({cx - 100, y, 200, kButtonH},
                   tw.vulkan ? "Light the Archipelago" : "Light the Archipelago (Vulkan only)",
                   tw.vulkan != nullptr, ui::kYellow))
    {
        playWorld(tw, kJourney);
        return;
    }
    if (gui.button({cx - 100, y + 24, 200, kButtonH}, "Play") || m_enter)
    {
        m_enter = false;
        if (m_worldSelected != kJourney || !tw.vulkan)
            m_worldSelected = tw.settings.scenery ? 0 : 1; // the world it was last in
        show(tw, Screen::SelectWorld);
        return;
    }
    if (gui.button({cx - 100, y + 48, 200, kButtonH}, "Auto Ride", onGrandTour(tw), ui::kYellow))
    {
        tw.beginShow();
        return;
    }
    if (gui.button({cx - 100, y + 72, 200, kButtonH}, "Load Track..."))
        show(tw, Screen::LoadTrack);
    if (gui.button({cx - 100, y + 100, 98, kButtonH}, "Options..."))
        show(tw, Screen::Options);
    if (gui.button({cx + 2, y + 100, 98, kButtonH}, "Quit"))
        tw.close();

    gui.text(2, gui.height() - 10, std::string("RollerCoasters ") + ROLLERCOASTERS_VERSION,
             ui::kWhite);
}

//************************************************************************
//
// * Select World, as a block game lists its worlds: a picture, the name and
//   a line about each; a click selects, a double click or Enter plays
//========================================================================
namespace
{
struct WorldEntry
{
    const char *name;
    const char *about;
    const char *save; // WorldSave name
};
const WorldEntry kWorlds[] = {
    {"Grand Tour Island", "The island, the sea and the ride round them", "island"},
    {"Flat Island", "Level grass to build a track of your own", "flat"},
    {"Light the Archipelago", "Ride the old railway, wake the world", "storm"},
};

// A small picture of the world: sky, then the island over the sea or the
// flat grass on dirt, or the lighthouse at night.
void worldPicture(ui::Gui &gui, int x, int y, int world)
{
    if (world == GameMenu::kJourney)
    {
        gui.fill({x, y, 32, 32}, {44, 42, 66, 255});
        gui.fill({x, y + 22, 32, 10}, {22, 30, 58, 255});
        gui.fill({x + 14, y + 20, 16, 4}, {62, 84, 66, 255});
        gui.fill({x + 20, y + 8, 5, 12}, {196, 200, 214, 255});
        gui.fill({x + 2, y + 5, 17, 3}, {150, 210, 255, 90});
        gui.fill({x + 19, y + 4, 7, 5}, {200, 236, 255, 255});
        gui.fill({x, y + 25, 18, 1}, {186, 142, 84, 255});
        return;
    }
    gui.fill({x, y, 32, 32}, {120, 170, 255, 255});
    if (world == 1)
    {
        gui.fill({x, y + 18, 32, 4}, {96, 168, 64, 255});
        gui.fill({x, y + 22, 32, 10}, {134, 96, 67, 255});
        return;
    }
    gui.fill({x, y + 20, 32, 12}, {48, 96, 200, 255});
    gui.fill({x + 6, y + 16, 20, 6}, {96, 168, 64, 255});
    gui.fill({x + 11, y + 11, 10, 5}, {96, 168, 64, 255});
    gui.fill({x + 4, y + 21, 24, 2}, {218, 206, 150, 255});
}
} // namespace

void GameMenu::playWorld(TrainWindow &tw, int world)
{
    m_worldSelected = world; // (from the title's own button too)
    if (world == kJourney)
        tw.journey.enter();
    else if (world == 1)
        playFlat(&tw);
    else
        playIsland(&tw);
    show(tw, Screen::None); // the loading screen shows while that world is built
}

void GameMenu::drawSelectWorld(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, "Select World");
    const int cx = gui.width() / 2;
    // (its islands come and go in pieces, which only the Vulkan renderer does)
    const auto canPlay = [&tw](int world) { return world != kJourney || tw.vulkan; };
    int i = 0;
    for (const WorldEntry &world : kWorlds)
    {
        const Rect row = {cx - 135, top(gui) + i * 40, 270, 36};
        bool twice = false;
        if (gui.area(row, &twice))
        {
            if (twice && m_worldSelected == i && canPlay(i))
            {
                playWorld(tw, i);
                return;
            }
            m_worldSelected = i;
        }
        if (m_worldSelected == i)
        {
            // the selected world has a white frame, as in the game
            gui.fill(row, {255, 255, 255, 255});
            gui.fill({row.x + 1, row.y + 1, row.w - 2, row.h - 2}, {0, 0, 0, 255});
        }
        else if (gui.isHovered(row))
            gui.fill(row, {255, 255, 255, 40});
        worldPicture(gui, row.x + 2, row.y + 2, i);
        gui.text(row.x + 38, row.y + 3, world.name, ui::kWhite);
        gui.text(row.x + 38, row.y + 14, world.about, ui::kGrey);
        const bool saved = Folders::exists(WorldSave::path(world.save));
        gui.text(row.x + 38, row.y + 25,
                 !canPlay(i) ? "Needs the Vulkan renderer (Options)"
                 : saved     ? "Saved: opens quickly"
                             : "New: made the first time you play",
                 ui::kGrey);
        ++i;
    }
    const bool can = canPlay(m_worldSelected);
    const bool entered = m_enter && can;
    m_enter = false;
    if (gui.button(left(gui, 5), "Play Selected World", can) || entered)
    {
        playWorld(tw, m_worldSelected);
        return;
    }
    if (gui.button(right(gui, 5), "Cancel"))
        back(tw);
    gui.text(cx, top(gui) + 6 * kRowStep + 6, "A track of your own goes with you to the first two",
             ui::kGrey, ui::Align::Center);
}

void GameMenu::drawOptions(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, "Options");
    if (gui.button(left(gui, 0), "Ride..."))
        show(tw, Screen::Ride);
    if (gui.button(right(gui, 0), "Camera..."))
        show(tw, Screen::Camera);
    if (gui.button(left(gui, 1), "Video Settings..."))
        show(tw, Screen::Video);
    if (gui.button(right(gui, 1), "World..."))
        show(tw, Screen::World);
    if (gui.button(wide(gui, 2), "Controls..."))
        show(tw, Screen::Controls);
    done(tw, gui, 3);
}

void GameMenu::drawPause(TrainWindow &tw, ui::Gui &gui)
{
    const int cx = gui.width() / 2;
    const int y = gui.height() / 4 + 8;
    gui.text(cx, y - 24, "Game Menu", ui::kWhite, ui::Align::Center);
    if (gui.button({cx - 102, y, 204, kButtonH}, "Back to Ride"))
        show(tw, Screen::None);
    if (tw.journey.active())
    {
        // (the rest is for a track of your own)
        constexpr int kStep = 22;
        if (gui.button({cx - 102, y + kStep, 98, kButtonH}, "Video Settings..."))
            show(tw, Screen::Video);
        if (gui.button({cx + 4, y + kStep, 98, kButtonH}, "Texture Packs..."))
            show(tw, Screen::TexturePacks);
        if (gui.button({cx - 102, y + 2 * kStep, 98, kButtonH}, "Controls..."))
            show(tw, Screen::Controls);
        if (gui.button({cx + 4, y + 2 * kStep, 98, kButtonH}, "Test Mode (F9)"))
        {
            show(tw, Screen::None);
            tw.journey.setTests(true, std::string());
        }
        // (the northern lights, for who has seen them once)
        const bool again = tw.journey.canReplay();
        if (again && gui.button({cx + 4, y + 4 * kStep, 98, kButtonH}, "Aurora Again"))
        {
            tw.journey.replayFinale();
            show(tw, Screen::None);
        }
        // the cards of the first steps, from the first one or away
        bool teaches = tw.journey.teaches();
        if (gui.toggle({cx - 102, y + 3 * kStep, 204, kButtonH}, "Show Tutorial", teaches))
            tw.journey.setTeaches(teaches);
        if (gui.button({cx - 102, y + 4 * kStep, again ? 98 : 204, kButtonH}, "Start Again"))
            confirm(tw, "Take all your track away and start again?", [](TrainWindow &window) {
                window.journey.closeTests(); // (the test mode's own restarts leave it open)
                window.journey.enter(true);
                window.menu.show(window, Screen::None);
            });
        // what its keys do stands here, and not over the picture
        constexpr const char *kHints[3][3] = {
            {"P: Auto Ride   W S: speed   X: brake   C: roll   Shift: steam",
             "A D: forks   R: turn round   H: whistle   E: step off",
             "Tab: build with the drone   M: map   V: view   G: look round"},
            {"Shift: run   Space: jump, again: glide   E: board",
             "Hold F: anchor   Hold R: call the train   B: throw a stone",
             "Tab: build with the drone   M: map   Hold T: pocket watch"},
            {"W: swim where you look   Shift or Ctrl: dive   Space: up",
             "Space at the surface: leap out   Hold R: back to the rails",
             "Tab: build with the drone   M: map   V: view"}};
        const int keys = tw.journey.swims() ? 2 : tw.journey.onFoot() ? 1 : 0;
        for (int i = 0; i < 3; ++i)
            gui.text(cx, y + 137 + 11 * i, kHints[keys][i], ui::kGrey, ui::Align::Center);
        quitToTitle(tw, gui, y + 5 * kStep + 2);
        return;
    }
    if (gui.button({cx - 102, y + 24, 98, kButtonH}, "Ride..."))
        show(tw, Screen::Ride);
    if (gui.button({cx + 4, y + 24, 98, kButtonH}, "Camera..."))
        show(tw, Screen::Camera);
    if (gui.button({cx - 102, y + 48, 98, kButtonH}, "Track..."))
        show(tw, Screen::Track);
    if (gui.button({cx + 4, y + 48, 98, kButtonH}, "Video Settings..."))
        show(tw, Screen::Video);
    if (gui.button({cx - 102, y + 72, 98, kButtonH}, "World..."))
        show(tw, Screen::World);
    if (gui.button({cx + 4, y + 72, 98, kButtonH}, "Controls..."))
        show(tw, Screen::Controls);
    if (gui.button({cx - 102, y + 96, 98, kButtonH}, "Cinematic", onGrandTour(tw)))
    {
        tw.beginShow();
        return;
    }
    if (gui.button({cx + 4, y + 96, 98, kButtonH}, "Grand Tour"))
    {
        grandTourCB(&tw);
        show(tw, Screen::None);
    }
    quitToTitle(tw, gui, y + 132);
}

// As a block game's: the program ends from the title.
void GameMenu::quitToTitle(TrainWindow &tw, ui::Gui &gui, int y)
{
    if (gui.button({gui.width() / 2 - 102, y, 204, kButtonH}, "Quit to Title"))
    {
        tw.journey.leave();
        m_riding = false;
        tw.settings.frozen = false; // the next world starts moving
        show(tw, Screen::Title);
    }
}

void GameMenu::drawRide(TrainWindow &tw, ui::Gui &gui)
{
    SceneSettings &s = tw.settings;
    title(gui, "Ride");
    if (gui.toggle(left(gui, 0), "Run", s.run))
        tw.damageMe();
    if (gui.toggle(right(gui, 0), "Arc Length", s.arcLength))
        tw.damageMe();
    if (gui.slider(wide(gui, 1), "Speed", s.speed, 0.0f, 10.0f, 1))
        tw.damageMe();
    if (gui.button(left(gui, 2), "<< Step Back"))
        backCB(&tw);
    if (gui.button(right(gui, 2), "Step Forward >>"))
        forwCB(&tw);
    // the train's boxes made round (Catmull-Clark subdivision), how many
    // times, and what they are made from drawn over the scene
    if (gui.toggle(left(gui, 3), "Smooth Train", s.smoothTrain))
        tw.damageMe();
    const Rect subdivision = right(gui, 3);
    const Rect level = {subdivision.x, subdivision.y, subdivision.w / 2 - 1, subdivision.h};
    const Rect cage = {level.x + level.w + 2, subdivision.y, subdivision.w - level.w - 2,
                       subdivision.h};
    static const std::vector<std::string> levels = {"1", "2", "3"};
    static_assert(TrainModel::kMaxSubdivision == 3, "a name for each level");
    int step = s.smoothLevel - 1;
    if (gui.cycle(level, "Level", levels, step))
    {
        s.smoothLevel = step + 1;
        s.smoothTrain = true; // (choosing a level, or its cage, is asking to see it)
        tw.damageMe();
    }
    // the plain train has no cage: the switch says what is to be seen, and
    // the choice comes back with the smooth train
    bool cageShown = s.smoothTrain && s.showCage;
    if (gui.toggle(cage, "Cage", cageShown))
    {
        s.showCage = cageShown;
        s.smoothTrain = s.smoothTrain || cageShown;
        tw.damageMe();
    }
    gui.text(gui.width() / 2, top(gui) + 4 * kRowStep - 2, trainText(s), ui::kGrey,
             ui::Align::Center);
    const KeyBinds &keys = tw.keys;
    gui.text(gui.width() / 2, top(gui) + 4 * kRowStep + 10,
             "While riding: " + keys.keyText(KeyBinds::Action::Run) + " runs and stops, " +
                 keys.keyText(KeyBinds::Action::Slower) + " and " +
                 keys.keyText(KeyBinds::Action::Faster) + " change the speed",
             ui::kGrey, ui::Align::Center);
    done(tw, gui, 5);
}

void GameMenu::drawCamera(TrainWindow &tw, ui::Gui &gui)
{
    TrainView &view = *tw.trainView;
    title(gui, "Camera");
    const std::vector<std::string> cameras(std::begin(kCameraNames), std::end(kCameraNames));
    int camera = static_cast<int>(tw.settings.camera);
    if (gui.cycle(left(gui, 0), "Camera", cameras, camera))
        tw.setCamera(static_cast<CameraView>(camera));
    float fov = view.cameras.fieldOfView();
    if (gui.slider(right(gui, 0), "FOV", fov, FlyCam::minFieldOfView, FlyCam::maxFieldOfView))
        view.cameras.setFieldOfView(fov);
    float flySpeed = view.cameras.flyCam.speed();
    if (gui.slider(left(gui, 1), "Fly Speed", flySpeed, FlyCam::minSpeed, FlyCam::maxSpeed))
    {
        view.cameras.flyCam.setSpeed(flySpeed);
        view.damage(1);
    }

    // How the chosen camera is steered, in place of the old buttons' tooltips,
    // with the keys as set in Controls.
    using Action = KeyBinds::Action;
    const auto key = [&tw](Action action) { return tw.keys.keyText(action); };
    std::vector<std::string> help;
    switch (tw.settings.camera)
    {
    case CameraView::World:
        help = {"Rotate: right drag, Shift + left drag or two-finger scroll",
                "Pan: Alt + right drag   Zoom: Ctrl + scroll or pinch",
                "Reset: double right click"};
        break;
    case CameraView::Train:
        help = {"Look around: drag the view or two fingers",
                "Look ahead again: double click or " + key(Action::LookAhead)};
        break;
    case CameraView::Chase:
        help = {"Follows behind the train, looking over it"};
        break;
    case CameraView::Top:
        help = {"Straight down, without perspective (FOV does not apply)"};
        break;
    case CameraView::Fly:
        help = {"Click the view to steer with the mouse; Esc frees it",
                key(Action::FlyForward) + " " + key(Action::FlyLeft) + " " + key(Action::FlyBack) +
                    " " + key(Action::FlyRight) + " move, " + key(Action::FlyUp) + " up, " +
                    key(Action::FlyDown) + " down, " + key(Action::FlyFast) + " faster",
                "Wheel or " + key(Action::FlySpeedUp) + " / " + key(Action::FlySpeedDown) +
                    " set the speed   " + key(Action::FlyFaceTrain) + ": face the train   " +
                    key(Action::FlyToWorld) + ": World view",
                "With Edit on: left removes a point, right places one, " + key(Action::Grab) +
                    " carries"};
        break;
    }
    for (size_t i = 0; i < help.size(); ++i)
        gui.text(gui.width() / 2, top(gui) + 2 * kRowStep + 6 + static_cast<int>(i) * 11, help[i],
                 ui::kGrey, ui::Align::Center);
    done(tw, gui, 4);
}

void GameMenu::drawTrack(TrainWindow &tw, ui::Gui &gui)
{
    TrainView &view = *tw.trainView;
    SceneSettings &s = tw.settings;
    title(gui, "Track");
    static const std::vector<std::string> splines = {"Linear", "Cardinal Cubic", "Cubic B-Spline"};
    int spline = s.spline - 1;
    if (gui.cycle(left(gui, 0), "Spline", splines, spline))
    {
        s.spline = spline + 1;
        tw.damageMe();
    }
    bool edit = s.edit;
    if (gui.toggle(right(gui, 0), "Edit Points", edit))
    {
        view.editor.finishEdits();
        s.edit = edit;
        tw.damageMe();
    }
    if (gui.button(left(gui, 1), "Add Point"))
    {
        show(tw, Screen::None); // the next click on the track puts it there
        addPointCB(&tw);
    }
    if (gui.button(right(gui, 1), "Delete Point"))
        deletePointCB(&tw);
    if (gui.button(left(gui, 2), "Undo", tw.m_history.canUndo()))
        tw.undoEdit();
    if (gui.button(right(gui, 2), "Redo", tw.m_history.canRedo()))
        tw.redoEdit();
    if (gui.button(left(gui, 3), "Load..."))
        show(tw, Screen::LoadTrack);
    if (gui.button(right(gui, 3), "Save..."))
        show(tw, Screen::SaveTrack);

    // The selected point: roll it, or nudge it a unit along an axis.
    const bool selected = view.editor.hasSelection();
    if (gui.button(part(gui, 4, 4, 0), "Roll +X", selected))
        rpxCB(&tw);
    if (gui.button(part(gui, 4, 4, 1), "Roll -X", selected))
        rmxCB(&tw);
    if (gui.button(part(gui, 4, 4, 2), "Roll +Z", selected))
        rpzCB(&tw);
    if (gui.button(part(gui, 4, 4, 3), "Roll -Z", selected))
        rmzCB(&tw);
    static const char *const nudges[6] = {"X-", "X+", "Y-", "Y+", "Z-", "Z+"};
    for (int i = 0; i < 6; ++i)
        if (gui.button(part(gui, 5, 6, i), nudges[i], selected))
            tw.nudgeSelected(i / 2, (i % 2 != 0) ? 1.0f : -1.0f);
    if (gui.button(left(gui, 6), "Reset Track"))
        resetCB(&tw);
    // how the rails follow the curve: adaptive subdivision, and its samples
    // drawn over the scene to see where it put them
    const Rect subdivision = right(gui, 6);
    const Rect adaptive = {subdivision.x, subdivision.y, subdivision.w / 2 - 1, subdivision.h};
    const Rect samples = {adaptive.x + adaptive.w + 2, subdivision.y,
                          subdivision.w - adaptive.w - 2, subdivision.h};
    if (gui.toggle(adaptive, "Adaptive", s.adaptiveTrack))
        tw.damageMe();
    if (gui.toggle(samples, "Samples", s.showSamples))
        tw.damageMe();
    std::string where = "No point selected";
    if (selected)
    {
        const Pnt3f &p = tw.m_Track.points[static_cast<size_t>(view.editor.selectedCube)].pos;
        char text[64];
        std::snprintf(text, sizeof(text), "Point %d: %.1f  %.1f  %.1f", view.editor.selectedCube,
                      static_cast<double>(p.x), static_cast<double>(p.y), static_cast<double>(p.z));
        where = text;
    }
    // above the buttons, on the right of the title
    gui.text(right(gui, 0).x + right(gui, 0).w, top(gui) - 22, where, ui::kGrey, ui::Align::Right);
    gui.text(gui.width() / 2, top(gui) + 7 * kRowStep - 2, trackSamplesText(tw), ui::kGrey,
             ui::Align::Center);
    done(tw, gui, 7);
}

namespace
{
// Video Settings, as a block game's: the preset (Graphics) and what is about
// the window on the first page, the details on pages of their own by what
// they are about (lights, sea and sky, DLSS, ray tracing). The preset sets
// the details; one changed afterwards shows Custom (GraphicsSettings.h).
// What the mouse is over is explained under the buttons, as a block game's
// tooltips; what needs Lighting: Shader is grey with Classic. Each detail's
// name, choices and whether Classic has it are its row in the table
// (GraphicsDetail); here are where its button is and the hint. Made anew
// every frame; each page is a function, its buttons in the order shown.
class VideoScreen
{
    using Lines = std::vector<std::string>;

  public:
    using Screen = GameMenu::Screen;
    VideoScreen(GameMenu &menu, TrainWindow &tw, ui::Gui &gui)
        : m_menu(menu), m_tw(tw), m_gui(gui), m_g(tw.settings.graphics)
    {
    }
    // page: Video, or one of the pages it opens
    void draw(Screen page);

  private:
    // the pages
    void firstPage();
    void lightPage();
    void waterPage();
    void scalingPage();
    void raysPage();
    // their buttons that are more than a detail
    void pageButton(const Rect &r, const char *label, Screen page, const Lines &about);
    void presetButton();
    void maxFpsButton();
    void shadowsButton(const Rect &r);
    void fullscreenButton(const Rect &r);
    void rendererButton(const Rect &r);
    void styleButton(const Rect &r);
    void dlssRow(int row);
    void generationRow(int row);
    void bottom(int rows);

    // Under the buttons, while the mouse is over r: what it does.
    void explain(const Rect &r, Lines lines);
    // ... of what only the shader path draws: with Classic, that it needs it
    void explainShader(const Rect &r, Lines lines);
    // A detail's button, kept when used, with what it does (about): a
    // switch, or its choices (Off to Ultra, Minimal to All, ...). Grey with
    // Classic when only the shader path draws it.
    void detail(const Rect &r, GraphicsField field, Lines about);
    void rayToggle(const Rect &r, GraphicsField field, bool works, const Lines &about);
    // The detail was used: Graphics may show Custom, if the presets set it.
    void keep(const GraphicsDetail &used);

    bool shader() const
    {
        return m_g.lighting;
    }
    // Vulkan draws this run
    bool drawnByVulkan() const
    {
        return m_tw.vulkan != nullptr;
    }
    // ... and will from the next start
    bool vulkanSaved() const
    {
        return m_tw.savedOptions.renderer == AppControl::Renderer::Vulkan;
    }
    // Vulkan draws, on a graphics card that can trace rays (ADR 0037)
    bool canTrace() const
    {
        return drawnByVulkan() && m_tw.vulkan->renderer().rayTracing();
    }

    Rect leftOf(int row) const
    {
        return left(m_gui, row);
    }
    Rect rightOf(int row) const
    {
        return right(m_gui, row);
    }

    GameMenu &m_menu;
    TrainWindow &m_tw;
    ui::Gui &m_gui;
    GraphicsSettings &m_g;

    Lines m_hint;
    bool m_hovered = false;  // a button explained: its lines, not the default ones
    bool m_changed = false;  // a detail: Graphics shows Custom
    bool m_repicked = false; // Graphics: every detail
};

const char *const kRendererNames[] = {"OpenGL", "Vulkan"};

void VideoScreen::draw(Screen page)
{
    int rows = 0;
    switch (page)
    {
    case Screen::VideoLight:
        lightPage();
        rows = 3;
        break;
    case Screen::VideoWater:
        waterPage();
        rows = 2;
        break;
    case Screen::VideoScaling:
        scalingPage();
        rows = 3;
        break;
    case Screen::VideoRays:
        raysPage();
        rows = 2;
        break;
    default:
        firstPage();
        rows = 6;
        break;
    }
    if (m_changed)
        m_g.detailChanged();
    if (m_changed || m_repicked)
        m_tw.graphicsChanged();
    bottom(rows);
}

void VideoScreen::firstPage()
{
    m_hint = {"Graphics sets the light, shadows, water and sky",
              "at once; change one and it says Custom."};
    presetButton();
    maxFpsButton();
    // Lighting: the shader path, or the course's fixed-function lights
    detail(leftOf(1), &GraphicsSettings::lighting,
           {"Shader: per-pixel light, the sky, fog and the effects.",
            "Classic: the course's fixed-function lights."});
    fullscreenButton(rightOf(1));
    rendererButton(leftOf(2));
    styleButton(rightOf(2));
    pageButton(leftOf(3), "Light & Shadows...", Screen::VideoLight,
               {"Shadows, SSAO, Bloom, God Rays,", "Block Reflections and the Headlight."});
    pageButton(rightOf(3), "Water & Sky...", Screen::VideoWater,
               {"Water Reflections, Underwater,", "Particles and Clouds."});
    pageButton(leftOf(4), "DLSS & Scaling...", Screen::VideoScaling,
               {"DLSS, Frame Generation and Render Scale:", "more frames, or a finer picture."});
    pageButton(
        rightOf(4), "Ray Tracing...", Screen::VideoRays,
        {"RT Shadows, Reflections and Indirect Light,", "and Path Tracing for screenshots."});
    // as a shader pack's settings: a screen of their own
    if (m_gui.button(leftOf(5), "Materials...", shader()))
        m_menu.show(m_tw, Screen::Materials);
    pageButton(rightOf(5), "Texture Packs...", Screen::TexturePacks,
               {"The pictures on all the blocks: pick a pack,", "or drop one onto the window."});
    explainShader(leftOf(5),
                  {"How each special material is lit:", "its roughness, metalness and more."});
    // with nothing explained: a renderer picked for the next start says so
    // (as picked this frame, the click's too)
    if (!m_hovered && vulkanSaved() != drawnByVulkan())
        m_hint = {std::string("Renderer: ") + kRendererNames[vulkanSaved() ? 1 : 0] +
                  " from the next start."};
}

void VideoScreen::lightPage()
{
    m_hint = {"Graphics sets all of these but the Headlight."};
    shadowsButton(leftOf(0));
    detail(rightOf(0), &GraphicsSettings::ssao,
           {"Corners and creases are darker, as the", "sky reaches them less: finer each level."});
    detail(leftOf(1), &GraphicsSettings::bloom,
           {"Bright light glows: the sun, its", "glints on the water, lamps at night."});
    detail(rightOf(1), &GraphicsSettings::godRays,
           {"The sun shines in rays through", "the leaves and round the hills."});
    detail(leftOf(2), &GraphicsSettings::blockReflections,
           {"What gold, glass and the other special",
            "blocks mirror: nothing, the sky, or the scene."});
    // not set by the presets, as a block game's Bells & Whistles
    // (phase 3e: Classic's too, one more fixed light, ClassicFrame.h)
    detail(rightOf(2), &GraphicsSettings::headlight,
           shader() ? Lines{"A spotlight on the train's nose.", "Graphics leaves it as it is."}
                    : Lines{"A lamp on the train's nose: warm light",
                            "on the ground and the blocks ahead."});
}

// Water Reflections (RenderPlan::waterReflections) and Underwater
// (RenderPlan::underwater): the sea's, so the shader path's; Particles
// (RenderPlan::particles) and Clouds (RenderPlan::clouds), as a block game's
void VideoScreen::waterPage()
{
    m_hint = {"Graphics sets all of these.", "Rain, waves and the time of day are in World."};
    detail(leftOf(0), &GraphicsSettings::waterReflections,
           {"What the sea mirrors: Off the sky alone,", "Low to Ultra the world, sharper each."});
    detail(rightOf(0), &GraphicsSettings::underwaterFancy,
           {"Beams of light under the sea: Fancy", "sharp, Fast softer and cheaper."});
    // (phase 3e: Classic's rain too, ClassicFrame.h)
    detail(leftOf(1), &GraphicsSettings::particles,
           shader() ? Lines{"How much rain falls past the camera,",
                            "and the specks and bubbles in the sea."}
                    : Lines{"How much rain falls past the camera."});
    detail(rightOf(1), &GraphicsSettings::clouds,
           {"The clouds and their shadows: Off none,", "Fast plainer, Fancy the finest."});
}

void VideoScreen::scalingPage()
{
    m_hint = {"Graphics leaves these as they are.", "On the right: what is running now."};
    dlssRow(0);
    generationRow(1);
    // Render Scale (phase 3d), not set by the presets: the 3D picture
    // drawn smaller and stretched, the interface sharp
    detail(wide(m_gui, 2), &GraphicsSettings::renderScale,
           {"The world drawn smaller and stretched:", "used when DLSS is inactive."});
}

void VideoScreen::pageButton(const Rect &r, const char *label, Screen page, const Lines &about)
{
    if (m_gui.button(r, label))
        m_menu.show(m_tw, page);
    explain(r, about);
}

void VideoScreen::generationRow(int row)
{
    static const bool installed = VulkanFrameGeneration::installed();
    auto *fg = drawnByVulkan() ? &m_tw.vulkan->renderer().generation() : nullptr;
    const bool ready = fg && m_tw.vulkan->renderer().dlssCapable() && installed;
    const bool wasOn = m_g.frameGeneration > 0;
    if (fg && fg->requestedAtStartup() && shader())
    {
        const auto &setting = GraphicsDetail::of(&GraphicsSettings::frameGeneration);
        if (fg->available())
        {
            // Keep a saved preference from a faster GPU until the user edits it.
            const int limit = fg->maxExtraFrames();
            const Lines choices(setting.choices.begin(), setting.choices.begin() + limit + 1);
            int choice = (std::min)(setting.choice(m_g), limit);
            if (m_gui.cycle(leftOf(row), setting.label, choices, choice))
            {
                setting.choose(m_g, choice);
                keep(setting);
            }
        }
        else if (m_gui.button(leftOf(row),
                              wasOn ? "Frame Generation: Disable" : "Frame Generation: N/A", wasOn))
        {
            setting.choose(m_g, 0);
            keep(setting);
        }
        explain(leftOf(row), {"Left/right click to change multiplier.",
                              "Includes Reflex. VSync pauses in play."});
    }
    else if (ready || (fg && wasOn))
        detail(leftOf(row), &GraphicsSettings::frameGeneration,
               {"Extra frames with NVIDIA Reflex.", "First use needs a restart."});
    else
        m_gui.button(leftOf(row), "Frame Generation: N/A", false);
    std::string status = "Off";
    if (!fg)
        status = "Requires Vulkan";
    else if (!shader())
        status = "Requires Shader";
    else if (fg->available() && m_g.frameGeneration > fg->maxExtraFrames())
        status = "Limited to " + std::to_string(fg->maxExtraFrames() + 1) + "x";
    else if (m_g.frameGeneration && fg->requestedAtStartup())
        status = fg->status();
    else if (!ready)
        status = installed ? "Needs RTX + NGX" : "Needs Streamline";
    else if (m_g.frameGeneration)
    {
        status = "Restart required";
        if (!wasOn)
            m_menu.confirm(m_tw, "Restart now for Frame Generation?", [](TrainWindow &w) {
                w.restartAsked = true;
                w.close();
            });
    }
    m_gui.button(rightOf(row), status, false);
    explain(rightOf(row),
            {"Paused shows the last measured rate.", "Menus and frozen time pause generation."});
}

void VideoScreen::dlssRow(int row)
{
    const bool supported = drawnByVulkan() && m_tw.vulkan->renderer().dlssCapable();
    if (supported)
        detail(leftOf(row), &GraphicsSettings::dlss,
               {"DLAA keeps native resolution. DLSS", "overrides Render Scale while active."});
    else
        m_gui.button(leftOf(row), "DLSS: Unavailable", false);

    const auto *world = drawnByVulkan() ? m_tw.vulkan->world() : nullptr;
    std::string status = "Off";
    if (!drawnByVulkan())
        status = "Requires Vulkan";
    else if (!shader())
        status = "Requires Shader";
    else if (!supported)
    {
        const char *lacks = VulkanDlss::missing();
        status = lacks ? lacks : "Needs RTX + driver";
    }
    else if (m_g.dlss)
    {
        if (world && world->averaged() > 0)
            status = "Path tracing";
        else if (world && !world->sea().dlssStatus().empty())
            status = world->sea().dlssStatus();
        else
            status = "Pending";
    }
    m_gui.button(rightOf(row), status, false);
    explain(rightOf(row), {"Actual DLSS status in the world.", "Fallback uses Render Scale."});
}

void VideoScreen::explain(const Rect &r, Lines lines)
{
    if (m_gui.isHovered(r))
    {
        m_hint = std::move(lines);
        m_hovered = true;
    }
}

void VideoScreen::explainShader(const Rect &r, Lines lines)
{
    explain(r, shader() ? std::move(lines) : Lines{"Needs Lighting: Shader."});
}

void VideoScreen::keep(const GraphicsDetail &used)
{
    if (used.setByPresets())
        m_changed = true;
    else
        m_tw.graphicsChanged();
}

void VideoScreen::detail(const Rect &r, GraphicsField field, Lines about)
{
    const GraphicsDetail &d = GraphicsDetail::of(field);
    int choice = d.choice(m_g);
    if (!shader() && !d.classicToo())
    {
        const std::string now =
            d.isSwitch() ? (choice == 1 ? "ON" : "OFF") : d.choices[static_cast<size_t>(choice)];
        m_gui.button(r, std::string(d.label) + ": " + now, false);
    }
    else if (d.isSwitch())
    {
        bool on = choice == 1;
        if (m_gui.toggle(r, d.label, on))
        {
            d.choose(m_g, on ? 1 : 0);
            keep(d);
        }
    }
    else if (m_gui.cycle(r, d.label, d.choices, choice))
    {
        d.choose(m_g, choice);
        keep(d);
    }
    if (d.classicToo())
        explain(r, std::move(about));
    else
        explainShader(r, std::move(about));
}

// Graphics: Classic, Low, Medium, High, Ultra (and Custom while the details
// are none of them, left by the next click)
void VideoScreen::presetButton()
{
    Lines presets;
    for (int i = 0; i < GraphicsSettings::kPresets; ++i)
        presets.push_back(GraphicsSettings::name(static_cast<GraphicsSettings::Preset>(i)));
    int preset = static_cast<int>(m_g.preset);
    // Custom is listed only while the details are custom: a click steps
    // off it to a preset (Classic or Ultra), never onto it
    if (m_g.preset == GraphicsSettings::Preset::Custom)
        presets.push_back(GraphicsSettings::name(GraphicsSettings::Preset::Custom));
    if (m_gui.cycle(left(m_gui, 0), "Graphics", presets, preset))
    {
        m_g.apply(static_cast<GraphicsSettings::Preset>(preset));
        m_repicked = true;
    }
    explain(left(m_gui, 0), {"Classic: the course's fixed lights. Low: per-pixel light;",
                             "Medium: shadows, bloom. High: everything. Ultra: finest."});
}

// as a block game's Max Framerate, beside Graphics and not set by it:
// while the train runs or Lighting: Shader keeps the scene moving,
// frames no more often than this (Display: as often as the screen
// shows them); saved at once
void VideoScreen::maxFpsButton()
{
    const std::vector<int> &choices = FramePacer::choices();
    Lines caps;
    for (int fps : choices)
        caps.push_back(FramePacer::label(fps));
    int cap = static_cast<int>(std::find(choices.begin(), choices.end(), m_tw.savedOptions.maxFps) -
                               choices.begin());
    if (cap >= static_cast<int>(choices.size()))
        cap = 0;
    if (m_gui.cycle(right(m_gui, 0), "Max FPS", caps, cap))
        m_tw.setMaxFps(choices[static_cast<size_t>(cap)]);
    explain(right(m_gui, 0), {"Frames a second at most while things move;",
                              "Display: as often as the screen shows them."});
}

// Shadows: levels with Shader (the sun's maps' sizes, RenderPlan::
// shadows); Classic's planar shadows are only on or off (any level is on)
void VideoScreen::shadowsButton(const Rect &r)
{
    if (shader())
    {
        detail(r, &GraphicsSettings::shadows,
               {"The sun's shadows: Low only near the camera, Medium",
                "far too, High sharper near and far, Ultra sharper near."});
        return;
    }
    bool on = m_g.shadowsOn();
    if (m_gui.toggle(r, "Shadows", on))
    {
        m_g.shadows = on ? GraphicsSettings::ShadowsHigh : GraphicsSettings::ShadowsOff;
        m_changed = true;
    }
    explain(r, {"The track's and the train's shadows", "on the flat island."});
}

// as a block game's Video Settings: Fullscreen sits with the picture's settings (F11 too)
void VideoScreen::fullscreenButton(const Rect &r)
{
    bool fullscreen = m_tw.fullscreen();
    if (m_gui.toggle(r, "Fullscreen", fullscreen))
        m_tw.setFullscreen(fullscreen);
    explain(r, {m_tw.keys.keyText(KeyBinds::Action::Fullscreen) + " switches it anywhere."});
}

void VideoScreen::rendererButton(const Rect &r)
{
    // Renderer, as a block game's graphics mode: saved at once and drawn
    // with from the next start (step 10f: Vulkan draws the game itself;
    // step 10g: the editing aids too; the default since step 10's end).
    static const Lines kRenderers(std::begin(kRendererNames), std::end(kRendererNames));
    int renderer = vulkanSaved() ? 1 : 0;
    if (m_gui.cycle(r, "Renderer", kRenderers, renderer))
    {
        const bool vulkan = renderer == 1;
        m_tw.setRenderer(vulkan ? AppControl::Renderer::Vulkan : AppControl::Renderer::OpenGL);
        if (vulkan != drawnByVulkan())
            m_menu.confirm(m_tw,
                           vulkan ? "Restart now to draw with Vulkan?"
                                  : "Restart now to draw with OpenGL?",
                           [](TrainWindow &w) {
                               w.restartAsked = true;
                               w.close();
                           });
    }
    explain(r, {"Vulkan (the default) or OpenGL: both draw",
                "the same picture. Changed at the next start."});
}

// the picture's style, beside Renderer and not set by it: as it is, or
// non-photorealistic (drawn in the post pass: a toon's cel bands and
// ink, pencil sketch, oil paint); Vulkan has no style pass yet and
// Classic no post pass: shown greyed out
void VideoScreen::styleButton(const Rect &r)
{
    static const Lines kStyles = {"Natural", "Toon", "Sketch", "Painterly"};
    if (drawnByVulkan())
    {
        m_gui.button(r, "Style: OpenGL only", false);
        explain(r, {"Toon, Sketch and Painterly:", "OpenGL only for now (Renderer)."});
        return;
    }
    int &style = m_tw.settings.style;
    if (!shader())
        m_gui.button(r,
                     "Style: " + kStyles[static_cast<size_t>((std::min)((std::max)(style, 0), 3))],
                     false);
    else if (m_gui.cycle(r, "Style", kStyles, style))
        m_tw.damageMe();
    explainShader(r, {"Natural, or drawn as a toon,", "a pencil sketch or oil paint."});
}

// ADR 0037: ray tracing, each part a switch of its own, not set by
// the presets. Grey, with why, where it cannot be: OpenGL has none,
// and not every graphics card can (the choice is kept)
void VideoScreen::rayToggle(const Rect &r, GraphicsField field, bool works, const Lines &about)
{
    const GraphicsDetail &d = GraphicsDetail::of(field);
    bool on = d.choice(m_g) == 1;
    if (!works)
        m_gui.button(r, std::string(d.label) + (on && canTrace() ? ": ON" : ": OFF"), false);
    else if (m_gui.toggle(r, d.label, on))
    {
        d.choose(m_g, on ? 1 : 0);
        keep(d);
    }
    if (works)
        explain(r, about);
    else if (!drawnByVulkan())
        explain(r, {"Ray tracing: Vulkan only", "(Video Settings > Renderer)."});
    else if (!canTrace())
        explain(r, {"This graphics card has no ray tracing;", "the picture is drawn without it."});
    else
        explainShader(r, {"Needs Shadows (Light & Shadows)."});
}

void VideoScreen::raysPage()
{
    m_hint = {"Graphics leaves these as they are.",
              "Vulkan, on a graphics card that can trace rays."};
    const bool can = canTrace() && shader();
    rayToggle(leftOf(0), &GraphicsSettings::rayShadows, can && m_g.shadowsOn(),
              {"Ray-traced sun shadows: exact at any distance,",
               "softer further off. Not for integrated graphics."});
    rayToggle(rightOf(0), &GraphicsSettings::rayReflections, can,
              {"Water, rain-wet ground and metal mirror the",
               "whole world, also what is off screen. Heavy."});
    rayToggle(
        leftOf(1), &GraphicsSettings::rayLight, can,
        {"The sky's light as far as each spot sees it,", "and sunlight off what is near. Heavy."});
    rayToggle(rightOf(1), &GraphicsSettings::pathTracing, can,
              {"For screenshots: freeze the time (" +
                   m_tw.keys.keyText(KeyBinds::Action::FreezeTime) + ") and keep still,",
               "and the picture gets better and better."});
}

// The hints and Done, under the page's rows (all of it fits a window 240
// units high, the smallest the scale leaves).
void VideoScreen::bottom(int rows)
{
    const int hintY = top(m_gui) + rows * kRowStep + 2;
    for (size_t i = 0; i < m_hint.size() && i < 2; ++i)
        m_gui.text(m_gui.width() / 2, hintY + static_cast<int>(i) * 11, m_hint[i], ui::kGrey,
                   ui::Align::Center);
    if (m_gui.button({m_gui.width() / 2 - 100, hintY + 24, 200, kButtonH}, "Done"))
        m_menu.back(m_tw);
}
} // namespace

void GameMenu::drawVideo(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, m_screen == Screen::VideoLight     ? "Light & Shadows"
               : m_screen == Screen::VideoWater   ? "Water & Sky"
               : m_screen == Screen::VideoScaling ? "DLSS & Scaling"
               : m_screen == Screen::VideoRays    ? "Ray Tracing"
                                                  : "Video Settings");
    VideoScreen(*this, tw, gui).draw(m_screen);
}

// The special materials (Materials.h), as a shader pack's settings screen:
// pick a material, move its sliders and see it change in the world behind.
void GameMenu::drawMaterials(TrainWindow &tw, ui::Gui &gui)
{
    GraphicsSettings &g = tw.settings.graphics;
    title(gui, "Materials");
    bool changed = false;
    // (both kept with Video Settings; Reflections is its Block Reflections)
    if (gui.toggle(left(gui, 0), "Materials", g.materials))
    {
        tw.graphicsChanged();
        changed = true;
    }
    const std::vector<std::string> &reflections =
        GraphicsDetail::of(&GraphicsSettings::blockReflections).choices;
    if (gui.cycle(right(gui, 0), "Reflections", reflections, g.blockReflections))
    {
        g.detailChanged();
        tw.graphicsChanged();
        changed = true;
    }

    std::vector<std::string> names;
    for (int i = 1; i < Materials::Count; ++i)
        names.push_back(Materials::name(static_cast<Materials::Id>(i)));
    if (m_material < 1 || m_material >= Materials::Count)
        m_material = 1;
    int picked = m_material - 1;
    if (gui.cycle(wide(gui, 1), "Material", names, picked))
        m_material = picked + 1;
    const Materials::Id id = static_cast<Materials::Id>(m_material);
    gui.text(gui.width() / 2, top(gui) + 2 * kRowStep + 4,
             g.lighting ? std::string("On ") + Materials::usedOn(id)
                        : std::string("Lighting is Classic: set it to Shader to see them"),
             ui::kGrey, ui::Align::Center);

    Materials::Params &p = tw.materials[id];
    bool moved = false;
    for (int f = 0; f < static_cast<int>(Materials::Field::Count); ++f)
    {
        const Materials::Field field = static_cast<Materials::Field>(f);
        const Rect r = f % 2 == 0 ? left(gui, 3 + f / 2) : right(gui, 3 + f / 2);
        moved |= gui.slider(r, Materials::fieldName(field), Materials::field(p, field), 0.0f,
                            Materials::fieldMax(field), 2);
    }
    if (gui.button(right(gui, 6), "Reset"))
    {
        tw.materials.reset(id);
        moved = true;
    }
    if (moved)
    {
        tw.materials.changed();
        m_materialsDirty = true;
        changed = true;
    }
    if (changed)
        tw.damageMe();
    done(tw, gui, 7);
}

void GameMenu::drawWorld(TrainWindow &tw, ui::Gui &gui)
{
    SceneSettings &s = tw.settings;
    title(gui, "World");
    // (Reflect between Water and Rain: what the water mirrors and shows
    // through itself, the scene drawn in passes (reflection pass,
    // screen-space reflections, the scene behind it), or only the sky as
    // an environment map, as the course's water)
    static const std::vector<std::string> reflects = {"Scene", "Sky"};
    bool changed = gui.toggle(part(gui, 0, 3, 0), "Water", s.water);
    changed |= gui.cycle(part(gui, 0, 3, 1), "Reflect", reflects, s.reflect);
    changed |= gui.toggle(part(gui, 0, 3, 2), "Rain", s.rain);
    changed |= gui.toggle(part(gui, 1, 3, 0), "Scenery", s.scenery);
    // everything stands still but the cameras (as a block game's /tick freeze)
    changed |= gui.toggle(part(gui, 1, 3, 2), "Freeze Time", s.frozen);
    if (changed)
        tw.damageMe();
    // the time of day is the world's, not the picture's (Video Settings)
    float hours = s.timeOfDay;
    if (gui.slider(right(gui, 2), "Time: " + hoursText(hours), hours, 0.0f, 24.0f, -1))
    {
        s.timeOfDay = static_cast<float>(static_cast<int>(hours * 4.0f + 0.5f)) / 4.0f;
        tw.damageMe();
    }
    if (gui.button(part(gui, 1, 3, 1), "Grand Tour"))
    {
        grandTourCB(&tw);
        show(tw, Screen::None);
        return;
    }
    // how the sea's surface moves: the Gerstner waves, the course's height
    // maps, the wave equation that stones, the train and the rain stir, or
    // the three blended
    static const std::vector<std::string> waves = {
        WaterWaves::name(WaveModel::Gerstner), WaterWaves::name(WaveModel::HeightMap),
        WaterWaves::name(WaveModel::Equation), WaterWaves::name(WaveModel::Blend)};
    if (gui.cycle(left(gui, 2), "Waves", waves, s.waves))
        tw.damageMe();
    // (its keys in the line at the bottom)
    const std::string hint =
        tw.keys.keyText(KeyBinds::Action::CycleWaves) + " changes the waves" +
        (WaterWaves::usesGrid(WaterWaves::fromIndex(s.waves))
             ? ", " + tw.keys.keyText(KeyBinds::Action::DropStone) + " drops a stone"
             : std::string()) +
        "; drop texture packs here";

    gui.text(wide(gui, 3).x, wide(gui, 3).y + 2, "Texture Pack", ui::kWhite);
    gui.text(wide(gui, 3).x + wide(gui, 3).w, wide(gui, 3).y + 2, tw.texturePackNote, ui::kGrey,
             ui::Align::Right);
    drawPackList(tw, gui, {wide(gui, 3).x, wide(gui, 3).y + 12, 310, 2 * kRowStep - 14});
    if (gui.button(wide(gui, 5), "Open Pack Folder"))
        openTexturePackFolder(&tw);
    gui.text(gui.width() / 2, top(gui) + 6 * kRowStep + 1,
             fit(m_dropNote.empty() ? hint : m_dropNote, gui.width() - 20),
             m_dropNote.empty() ? ui::kGrey : ui::kWhite, ui::Align::Center);
    done(tw, gui, 7);
}

// All the packs there are, the one in use picked; another is put on by a click.
void GameMenu::drawPackList(TrainWindow &tw, ui::Gui &gui, const Rect &list)
{
    int selected = 0;
    for (size_t i = 0; i < tw.texturePackPaths.size(); ++i)
        if (tw.texturePackPaths[i] == tw.texturePackPath)
            selected = static_cast<int>(i);
    if (gui.list(list, tw.texturePackNames, selected, m_packScroll))
        useTexturePack(&tw, static_cast<size_t>(selected));
}

// The same list as in World, with room, wherever one plays.
void GameMenu::drawTexturePacks(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, "Texture Packs");
    const Rect first = wide(gui, 0);
    drawPackList(tw, gui, {first.x, first.y, first.w, 5 * kRowStep - 8});
    const int cx = gui.width() / 2, under = top(gui) + 5 * kRowStep - 4;
    gui.text(cx, under,
             fit(!m_dropNote.empty()          ? m_dropNote
                 : tw.texturePackNote.empty() ? "Click a pack to put it on"
                                              : tw.texturePackNote,
                 gui.width() - 20),
             m_dropNote.empty() ? ui::kGrey : ui::kWhite, ui::Align::Center);
    if (gui.button({cx - 100, under + 13, 200, kButtonH}, "Open Pack Folder"))
        openTexturePackFolder(&tw);
    gui.text(cx, under + 38, "Add Pack (.zip) - drag & drop onto window", ui::kWhite,
             ui::Align::Center);
    done(tw, gui, 7);
}

//************************************************************************
//
// * Controls: the key binds, as a block game's Key Binds screen
//========================================================================
namespace
{
// A row of the list: a group's heading, or a command.
struct KeyRow
{
    bool heading;
    KeyBinds::Group group;
    KeyBinds::Action action;
};

std::vector<KeyRow> keyRows()
{
    std::vector<KeyRow> rows;
    for (int i = 0; i < KeyBinds::kActions; ++i)
    {
        const auto action = static_cast<KeyBinds::Action>(i);
        const KeyBinds::Group group = KeyBinds::group(action);
        if (rows.empty() || rows.back().group != group)
            rows.push_back({true, group, action});
        rows.push_back({false, group, action});
    }
    return rows;
}

constexpr int kKeyRowStep = 20;
constexpr ui::Color kClash = {255, 85, 85, 255};
} // namespace

bool GameMenu::pickKey(TrainWindow &tw, const InputEvent &e)
{
    const auto action = static_cast<KeyBinds::Action>(m_pickAction);
    if (e.key == Key::Escape)
    {
        setPickedKey(tw, 0, 0); // Esc: no key, as in the game
        return true;
    }
    const int key = KeyBinds::normalize(e.key);
    // Ctrl, Shift or Alt may start a combination: wait for the next key, or
    // for it to be let go alone (input()'s KeyUp). The Fly camera's own keys
    // take no modifiers, so there a modifier is the key at once.
    if (KeyBinds::modifierBit(key) != 0 && !KeyBinds::held(action))
    {
        m_pickModifier = key;
        tw.trainView->damage(1);
        return true;
    }
    setPickedKey(tw, key, e.state);
    return true;
}

void GameMenu::setPickedKey(TrainWindow &tw, int key, int mods)
{
    if (m_pickAction < 0)
        return;
    tw.keys.set(static_cast<KeyBinds::Action>(m_pickAction), m_pickSlot, {key, mods});
    tw.keysChanged();
    m_pickAction = -1;
    m_pickModifier = 0;
    tw.trainView->damage(1);
}

void GameMenu::drawControls(TrainWindow &tw, ui::Gui &gui)
{
    KeyBinds &keys = tw.keys;
    const int cx = gui.width() / 2;
    const bool journey = tw.journey.active();
    gui.text(cx, 6, journey ? "Key Binds - other modes" : "Key Binds", ui::kWhite,
             ui::Align::Center);
    gui.text(cx, 17,
             pickingKey() ? "Press the new key (with Ctrl, Shift or Alt if wanted); Esc: no key"
             : journey    ? "Journey: P Auto Ride   R Turn   V View   Home Reset"
                          : "Click a key, then press the new one. Red keys clash.",
             ui::kGrey, ui::Align::Center);

    // The list: name, key, second key, Reset; rows that fit, scrolled by the wheel.
    const int x0 = cx - 157;
    const int listTop = 30;
#ifdef _WIN32
    const int listBottom = gui.height() - 52; // Lock Windows Key goes below it
#else
    const int listBottom = gui.height() - 30;
#endif
    const ui::Rect area = {x0 - 2, listTop - 1, 320, listBottom - listTop + 2};
    const std::vector<KeyRow> rows = keyRows();
    const int count = static_cast<int>(rows.size());
    const int visible =
        (listBottom - listTop) / kKeyRowStep > 0 ? (listBottom - listTop) / kKeyRowStep : 1;
    m_keyScroll += gui.wheelRows(area); // (a notch a row)
    const int most = count > visible ? count - visible : 0;
    m_keyScroll = m_keyScroll < 0 ? 0 : (m_keyScroll > most ? most : m_keyScroll);
    gui.fill(area, {0, 0, 0, 90});

    for (int i = 0; i < visible && m_keyScroll + i < count; ++i)
    {
        const KeyRow &row = rows[static_cast<size_t>(m_keyScroll + i)];
        const int y = listTop + i * kKeyRowStep;
        if (row.heading)
        {
            gui.text(cx, y + 7, KeyBinds::groupName(row.group), ui::kYellow, ui::Align::Center);
            continue;
        }
        const int index = static_cast<int>(row.action);
        gui.text(x0, y + 6, fit(KeyBinds::name(row.action), 136), ui::kWhite);
        for (int slot = 0; slot < KeyBinds::kSlots; ++slot)
        {
            const ui::Rect r = {x0 + 140 + slot * 64, y + 1, 62, kKeyRowStep - 2};
            const bool waiting = m_pickAction == index && m_pickSlot == slot;
            std::string label = KeyBinds::bindName(keys.get(row.action, slot));
            const bool none = keys.get(row.action, slot).none();
            ui::Color color =
                keys.clashes(row.action, slot) ? kClash : (none ? ui::kGrey : ui::kWhite);
            if (waiting)
            {
                label = m_pickModifier != 0 ? KeyBinds::keyName(m_pickModifier) + "+..." : label;
                label = "> " + label + " <";
                color = ui::kYellow;
            }
            if (gui.button(r, fit(label, r.w - 4), true, color))
            {
                m_pickAction = index;
                m_pickSlot = slot;
                m_pickModifier = 0;
            }
        }
        if (gui.button({x0 + 270, y + 1, 42, kKeyRowStep - 2}, "Reset",
                       !keys.isDefault(row.action)))
        {
            keys.reset(row.action);
            tw.keysChanged();
        }
    }
    if (count > visible)
    {
        // a thin bar showing which part of the list is in view
        const int trackH = listBottom - listTop;
        const int thumbH = trackH * visible / count > 6 ? trackH * visible / count : 6;
        const int thumbY = listTop + (trackH - thumbH) * m_keyScroll / most;
        gui.fill({x0 + 314, listTop, 3, trackH}, {0, 0, 0, 120});
        gui.fill({x0 + 314, thumbY, 3, thumbH}, {200, 200, 210, 255});
    }

    // Not a key, but where a block game's players look for keyboard
    // settings: the Windows key does nothing while playing (WindowsKey.h).
    // Windows only: on Linux the desktop takes the key before any window.
#ifdef _WIN32
    if (gui.toggle({cx - 155, gui.height() - 47, 310, kButtonH}, "Lock Windows Key",
                   keys.lockWindowsKey))
        tw.keysChanged();
#endif
    const int buttonsY = gui.height() - 25;
    if (gui.button({cx - 155, buttonsY, 150, kButtonH}, "Reset All", !keys.allDefault()))
    {
        keys.resetAll();
        tw.keysChanged();
    }
    if (gui.button({cx + 5, buttonsY, 150, kButtonH}, "Done"))
        back(tw);
}

//************************************************************************
//
// * Load Track and Save Track: the tracks in TrackFiles\, as a block game
//   lists its worlds
//========================================================================
void GameMenu::readTracks(const std::string &pick)
{
    std::string keep = pick;
    if (keep.empty() && m_trackSelected >= 0 && m_trackSelected < static_cast<int>(m_tracks.size()))
        keep = m_tracks[static_cast<size_t>(m_trackSelected)];
    m_tracks = Folders::list(trackFolder(), ".txt");
    m_trackSelected = -1;
    for (size_t i = 0; i < m_tracks.size(); ++i)
        if (m_tracks[i] == keep)
            m_trackSelected = static_cast<int>(i);
    // a track just added scrolls into view (Gui::list keeps the list full)
    if (!pick.empty() && m_trackSelected >= 0)
        m_trackScroll = m_trackSelected;
}

void GameMenu::readFolders(TrainWindow &tw)
{
    if (m_screen == Screen::LoadTrack || m_screen == Screen::SaveTrack)
        readTracks();
    else if (m_screen == Screen::World || m_screen == Screen::TexturePacks)
        tw.listTexturePacks(tw.texturePackPath);
    else
        return;
    tw.trainView->damage(1);
}

void GameMenu::markSaveName()
{
    // file names on Windows ignore case, so "Track" is the same file as "track.txt"
    auto lower = [](std::string text) {
        for (char &c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    };
    const std::string name = lower(Folders::withExtension(m_saveName, ".txt"));
    m_trackSelected = -1;
    for (size_t i = 0; i < m_tracks.size(); ++i)
        if (lower(m_tracks[i]) == name)
            m_trackSelected = static_cast<int>(i);
}

void GameMenu::loadSelected(TrainWindow &tw)
{
    if (m_trackSelected < 0 || m_trackSelected >= static_cast<int>(m_tracks.size()))
        return;
    const std::string name = m_tracks[static_cast<size_t>(m_trackSelected)];
    std::string error;
    if (!loadTrack(&tw, trackFolder() + "/" + name, error))
    {
        notify(tw, "Could not load " + name, error + "\nThe track was not changed.");
        return;
    }
    m_saveName = name.substr(0, name.size() - 4); // Save offers the same name
    show(tw, Screen::None);
    say("Loaded " + name);
}

void GameMenu::drawLoadTrack(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, "Load Track");
    const Rect list = {wide(gui, 0).x, wide(gui, 0).y, 310, 4 * kRowStep - 4};
    bool doubleClicked = false;
    gui.list(list, m_tracks, m_trackSelected, m_trackScroll, &doubleClicked);
    if (m_tracks.empty())
    {
        gui.text(gui.width() / 2, list.y + 20, "No tracks yet. Save one, or drop", ui::kGrey,
                 ui::Align::Center);
        gui.text(gui.width() / 2, list.y + 31, "track files (.txt) on this window.", ui::kGrey,
                 ui::Align::Center);
    }
    const bool picked = m_trackSelected >= 0;
    if ((gui.button(left(gui, 4), "Load", picked) || doubleClicked || (m_enter && picked)))
    {
        m_enter = false;
        loadSelected(tw);
        return;
    }
    m_enter = false;
    if (gui.button(right(gui, 4), "Open Folder"))
        Folders::show(trackFolder());
    // what a drop did, or that dropping is how files get here
    gui.text(gui.width() / 2, top(gui) + 5 * kRowStep + 1,
             fit(m_dropNote.empty() ? "Drop track files on this window to add them" : m_dropNote,
                 gui.width() - 20),
             m_dropNote.empty() ? ui::kGrey : ui::kWhite, ui::Align::Center);
    gui.text(gui.width() / 2, top(gui) + 5 * kRowStep + 12, fit(trackFolder(), gui.width() - 20),
             ui::kGrey, ui::Align::Center);
    if (gui.button({gui.width() / 2 - 100, top(gui) + 6 * kRowStep + 8, 200, kButtonH}, "Cancel"))
        back(tw);
}

void GameMenu::save(TrainWindow &tw)
{
    const std::string name = Folders::withExtension(m_saveName, ".txt");
    const std::string path = trackFolder() + "/" + name;
    auto write = [this, name, path](TrainWindow &window) {
        std::string error;
        if (!saveTrack(&window, path, error))
        {
            notify(window, "Could not save " + name, error);
            return;
        }
        show(window, Screen::None);
        say("Saved " + name);
    };
    if (Folders::exists(path))
        confirm(tw, "Replace " + name + "?", write);
    else
        write(tw);
}

void GameMenu::drawSaveTrack(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, "Save Track");
    const Rect field = wide(gui, 0);
    gui.text(field.x, field.y - 10, "Name", ui::kGrey);
    if (gui.textField(field, m_saveName, 60))
        markSaveName();
    const bool valid = Folders::validName(m_saveName);
    const std::string name = Folders::withExtension(m_saveName, ".txt");
    std::string note;
    if (m_saveName.empty())
        note = "Type a name for the track";
    else if (!valid)
        note = "A name cannot have \\ / : * ? \" < > | or end in a dot";
    else if (Folders::exists(trackFolder() + "/" + name))
        note = "Saves over " + name;
    else
        note = "Saves as " + name;
    gui.text(field.x, field.y + kButtonH + 4, fit(note, field.w), valid ? ui::kGrey : ui::kYellow);

    // a click on a saved track takes its name, to save over it
    const Rect list = {field.x, top(gui) + 2 * kRowStep - 4, 310, 3 * kRowStep - 4};
    if (gui.list(list, m_tracks, m_trackSelected, m_trackScroll) && m_trackSelected >= 0)
    {
        const std::string &picked = m_tracks[static_cast<size_t>(m_trackSelected)];
        m_saveName = picked.substr(0, picked.size() - 4);
    }
    if (gui.button(left(gui, 5), "Save", valid) || (m_enter && valid))
    {
        m_enter = false;
        save(tw);
        return;
    }
    m_enter = false;
    if (gui.button(right(gui, 5), "Cancel"))
        back(tw);
}

//************************************************************************
//
// * A notice and a question, in place of message boxes
//========================================================================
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
