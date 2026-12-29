/************************************************************************
     File:        GameMenuScreens.cpp

     Comment:     Title, world selection, pause, ride, camera, track, and
                  world settings screens of GameMenu (see GameMenu.h).

*************************************************************************/

#include "GameMenu.h"
#include "GameMenuLayout.h"

#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include "CallBacks.H"
#include "Folders.h"
#include "KeyBinds.h"
#include "TrainModel.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "Ui/PixelFont.h"
#include "WaterWaves.h"
#include "WorldSave.h"

namespace
{
using GameMenuLayout::fit;
using GameMenuLayout::kButtonH;
using GameMenuLayout::kRowStep;
using GameMenuLayout::left;
using GameMenuLayout::part;
using GameMenuLayout::right;
using GameMenuLayout::top;
using GameMenuLayout::wide;
using ui::Rect;

const char *const kCameraNames[] = {"World", "Train", "Chase", "Top", "Fly"};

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

struct WorldEntry
{
    const char *name;
    const char *about;
    const char *save; // WorldSave name
    bool flat;
};
const WorldEntry kWorlds[] = {
    {"Grand Tour Island", "The island, the sea and the ride round them", "island", false},
    {"Flat Island", "Level grass to build a track of your own", "flat", true},
};

// A small picture of the world: sky, then the island over the sea or the
// flat grass on dirt.
void worldPicture(ui::Gui &gui, int x, int y, bool flat)
{
    gui.fill({x, y, 32, 32}, {120, 170, 255, 255});
    if (flat)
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

//************************************************************************
//
// * The title screen
//========================================================================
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
    if (gui.button({cx - 100, y, 200, kButtonH}, "Play") || m_enter)
    {
        m_enter = false;
        m_worldSelected = tw.settings.scenery ? 0 : 1; // the world it was last in
        show(tw, Screen::SelectWorld);
        return;
    }
    if (gui.button({cx - 100, y + 24, 200, kButtonH}, "Auto Ride", onGrandTour(tw), ui::kYellow))
    {
        tw.beginShow();
        return;
    }
    if (gui.button({cx - 100, y + 48, 200, kButtonH}, "Load Track..."))
        show(tw, Screen::LoadTrack);
    if (gui.button({cx - 100, y + 76, 98, kButtonH}, "Options..."))
        show(tw, Screen::Options);
    if (gui.button({cx + 2, y + 76, 98, kButtonH}, "Quit"))
        tw.close();

    gui.text(2, gui.height() - 10, std::string("RollerCoasters ") + ROLLERCOASTERS_VERSION,
             ui::kWhite);
}

//************************************************************************
//
// * Select World, as a block game lists its worlds: a picture, the name and
//   a line about each; a click selects, a double click or Enter plays
//========================================================================
void GameMenu::playWorld(TrainWindow &tw, int world)
{
    if (world == 1)
        playFlat(&tw);
    else
        playIsland(&tw);
    show(tw, Screen::None); // the loading screen shows while that world is built
}

void GameMenu::drawSelectWorld(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, "Select World");
    const int cx = gui.width() / 2;
    int i = 0;
    for (const WorldEntry &world : kWorlds)
    {
        const Rect row = {cx - 135, top(gui) + i * 40, 270, 36};
        bool twice = false;
        if (gui.area(row, &twice))
        {
            if (twice && m_worldSelected == i)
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
        worldPicture(gui, row.x + 2, row.y + 2, world.flat);
        gui.text(row.x + 38, row.y + 3, world.name, ui::kWhite);
        gui.text(row.x + 38, row.y + 14, world.about, ui::kGrey);
        const bool saved = Folders::exists(WorldSave::path(world.save));
        gui.text(row.x + 38, row.y + 25,
                 saved ? "Saved: opens quickly" : "New: made the first time you play", ui::kGrey);
        ++i;
    }
    if (gui.button(left(gui, 4), "Play Selected World") || m_enter)
    {
        m_enter = false;
        playWorld(tw, m_worldSelected);
        return;
    }
    if (gui.button(right(gui, 4), "Cancel"))
        back(tw);
    gui.text(cx, top(gui) + 5 * kRowStep + 6, "A track of your own goes with you to either world",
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
    // as a block game's "Quit to Title": the program ends from the title
    if (gui.button({cx - 102, y + 132, 204, kButtonH}, "Quit to Title"))
    {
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
    gui.text(gui.width() / 2, top(gui) + 7 * kRowStep - 2, view.trackSamplesLine(), ui::kGrey,
             ui::Align::Center);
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
    int selected = 0;
    for (size_t i = 0; i < tw.texturePackPaths.size(); ++i)
        if (tw.texturePackPaths[i] == tw.texturePackPath)
            selected = static_cast<int>(i);
    const Rect list = {wide(gui, 3).x, wide(gui, 3).y + 12, 310, 2 * kRowStep - 14};
    if (gui.list(list, tw.texturePackNames, selected, m_packScroll))
        useTexturePack(&tw, static_cast<size_t>(selected));
    if (gui.button(wide(gui, 5), "Open Pack Folder"))
        openTexturePackFolder(&tw);
    gui.text(gui.width() / 2, top(gui) + 6 * kRowStep + 1,
             fit(m_dropNote.empty() ? hint : m_dropNote, gui.width() - 20),
             m_dropNote.empty() ? ui::kGrey : ui::kWhite, ui::Align::Center);
    done(tw, gui, 7);
}
