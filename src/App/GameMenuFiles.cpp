/************************************************************************
     File:        GameMenuFiles.cpp

     Comment:     Controls (key binds) and Load/Save Track file screens
                  of GameMenu (see GameMenu.h).

*************************************************************************/

#include "GameMenu.h"
#include "GameMenuLayout.h"

#include <cctype>
#include <string>
#include <vector>

#include "CallBacks.H"
#include "Folders.h"
#include "KeyBinds.h"
#include "TrainView.H"
#include "TrainWindow.H"

namespace
{
using GameMenuLayout::fit;
using GameMenuLayout::kButtonH;
using GameMenuLayout::kRowStep;
using GameMenuLayout::left;
using GameMenuLayout::right;
using GameMenuLayout::top;
using GameMenuLayout::wide;
using ui::Rect;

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

//************************************************************************
//
// * Controls: the key binds, as a block game's Key Binds screen
//========================================================================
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
    gui.text(cx, 6, "Key Binds", ui::kWhite, ui::Align::Center);
    gui.text(cx, 17,
             pickingKey() ? "Press the new key (with Ctrl, Shift or Alt if wanted); Esc: no key"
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
    else if (m_screen == Screen::World)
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
