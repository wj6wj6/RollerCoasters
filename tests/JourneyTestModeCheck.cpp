// The Event Test Mode of Light the Archipelago (JourneyTestMode): its panel
// fits the smallest window, every button is reached by the mouse and by the
// keys and has a name of its own; and what the buttons ask of the game
// (JourneyGame, JourneyMap, ExpeditionCutscene): the two ages and back, the old
// crossings mended and broken, the towns, the cars, the acts of the opening
// ride. (On a flat sea instead of the islands: none of it asks for the land.)
#include "DroneBuilder.h"
#include "Expect.h"
#include "ExpeditionCutscene.h"
#include "JourneyMap.h"
#include "JourneyTestMode.h"
#include "Ui/PixelFont.h"
#include "Utilities/Input.H"

#include <cmath>
#include <cstdio>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace
{
using Item = JourneyTestMode::Item;

InputEvent click(int x, int y)
{
    InputEvent e;
    e.type = InputType::Push;
    e.x = x;
    e.y = y;
    e.button = Mouse::Left;
    return e;
}

void checkNames()
{
    std::set<std::string> names;
    int buttons = 0;
    for (const JourneyTestMode::Page &page : JourneyTestMode::pages())
        for (const JourneyTestMode::Row &row : page.rows)
            for (const Item &item : row.items)
            {
                ++buttons;
                names.insert(item.name);
                expect(JourneyTestMode::find(item.name) == &item, "found by its name");
            }
    expect(static_cast<int>(names.size()) == buttons, "every button has a name of its own");
    expect(!JourneyTestMode::find("nothing") && !JourneyTestMode::find(""), "no others");
    std::printf("the test mode: %d buttons\n", buttons);
    // what is written fits where it is written
    for (const JourneyTestMode::Page &page : JourneyTestMode::pages())
        for (const JourneyTestMode::Row &row : page.rows)
        {
            const int room = JourneyTestMode::kWide - 8;
            if (row.heading && ui::PixelFont::textWidth(row.heading) > room)
                expect(false, row.heading);
            for (const Item &item : row.items)
                if (ui::PixelFont::textWidth(item.label) >
                    room / static_cast<int>(row.items.size()) - 4)
                    expect(false, item.label);
        }
    int across = 0; // (the pages' own, beside each other)
    for (const JourneyTestMode::Page &page : JourneyTestMode::pages())
        across += ui::PixelFont::textWidth(page.name) + 4;
    expect(across <= JourneyTestMode::kWide - 8, "the names of the pages");
    // the grand stations are stations
    for (int i = 0; const char *const name = JourneyTestMode::stationName(i); ++i)
    {
        bool there = false;
        for (const RealmRails::Station &station : RealmRails::stations())
            there = there || std::string(name) == station.name;
        expect(there, "a station of that name");
    }
}

// Every button of every page, at the size its labels have to fit.
void checkPanel()
{
    constexpr int kSizes[][2] = {{320, 240}, {640, 480}, {1280, 720}, {1920, 1080}, {3840, 2160}};
    for (const auto &size : kSizes)
    {
        ui::Gui gui;
        JourneyTestMode mode;
        const JourneyTestMode::Shown all;
        const auto frame = [&] {
            gui.beginFrame(size[0], size[1]);
            return mode.layOut(gui, all);
        };
        expect(frame() == nullptr && gui.quads().empty(), "closed there is nothing of it");
        expect(mode.key(Key::F + 9) && mode.opened(), "F9 opens it");
        frame();
        const auto scale = static_cast<float>(gui.scale());
        bool inside = true;
        std::set<const Item *> clicked;
        for (size_t page = 0; page < JourneyTestMode::pages().size(); ++page)
        {
            frame();
            const ui::Rect panel = mode.panel(gui);
            expect(panel.x >= 0 && panel.y >= 0 && panel.x + panel.w <= gui.width() &&
                       panel.y + panel.h <= gui.height(),
                   "all of it is in the window");
            for (const ui::Quad &quad : gui.quads())
                inside = inside && quad.x0 >= static_cast<float>(panel.x) * scale - 0.5f &&
                         quad.x1 <= static_cast<float>(panel.x + panel.w) * scale + 1.5f &&
                         quad.y1 <= static_cast<float>(panel.y + panel.h) * scale + 1.5f;
            // everywhere on it, a few units apart
            for (int y = panel.y + 32; y < panel.y + panel.h; y += 5)
                for (int x = panel.x + 1; x < panel.x + panel.w; x += 7)
                {
                    gui.feed(click(x * gui.scale(), y * gui.scale()));
                    if (const Item *const used = frame())
                        clicked.insert(used);
                }
            mode.key(Key::PageDown);
        }
        expect(inside, "nothing is written past its edge");
        size_t buttons = 0;
        for (const JourneyTestMode::Page &page : JourneyTestMode::pages())
            for (const JourneyTestMode::Row &row : page.rows)
                buttons += row.items.size();
        expect(clicked.size() == buttons, "each button can be clicked");
        // and by the keys: down each page, and along each row
        std::set<const Item *> pressed;
        for (size_t page = 0; page < JourneyTestMode::pages().size(); ++page)
        {
            for (const JourneyTestMode::Row &row : JourneyTestMode::pages()[page].rows)
            {
                mode.key(Key::Down);
                for (size_t k = 0; k < row.items.size(); ++k)
                {
                    mode.key(Key::Enter);
                    if (const Item *const used = frame())
                        pressed.insert(used);
                    expect(frame() == nullptr, "once for each press");
                    mode.key(Key::Right);
                }
            }
            mode.key(Key::PageDown);
        }
        expect(pressed.size() == buttons, "each button can be reached with the keys");
        expect(!mode.key('w') && !mode.key(' '), "the game keeps its own keys");
        JourneyTestMode::Shown none;
        none.can = [](const Item &) { return false; };
        mode.key(Key::Down);
        mode.key(Key::Enter);
        gui.beginFrame(size[0], size[1]);
        expect(mode.layOut(gui, none) == nullptr, "what cannot be done is not");
        expect(mode.key(Key::F + 9) && !mode.opened() && !mode.key(Key::Down), "F9 closes it");
    }
}

RailNetwork::Land overSea()
{
    RailNetwork::Land land;
    land.ground = [](float, float) { return -40.0f; };
    return land;
}

void checkAges()
{
    JourneyGame game;
    JourneyMap::begin(game, overSea(), RealmRails::WEATHERED);
    game.setTravelersEnabled(false);
    game.setCars(3);
    game.go();
    for (int i = 0; i < 60; ++i)
        game.advance(0.05f);
    expect(game.cars() == 3 && game.train() > 0.0f, "as many cars as asked for");
    const std::string kept = game.save();
    const size_t ruins = game.net().edges().size();
    JourneyMap::toOldDays(game);
    expect(game.expedition() && game.era().intactOldBridges() &&
               game.net().edges().size() > ruins && game.cars() == 3,
           "the old days: the whole railway, and the train as it was");
    expect(!JourneyMap::mend(game, RealmRails::BROOK_BRIDGE, true), "nothing to mend there");
    // through a town of the old days: nobody wakes it, and nothing goes wrong
    game.go();
    for (int i = 0; i < 1200; ++i)
        game.advance(0.05f);
    expect(game.era().revived() == 0 && game.speed() > 0.0f, "nothing sleeps there");
    JourneyMap::begin(game, overSea(), RealmRails::WEATHERED);
    expect(game.load(kept) && game.save() == kept && !game.era().intactOldBridges(),
           "and back to the journey as it was left");
}

void checkCrossings()
{
    JourneyGame game;
    JourneyMap::begin(game, overSea(), RealmRails::WEATHERED);
    const auto joined = [&game](int i) {
        const std::vector<bool> connected = game.net().connected();
        const int far = JourneyMap::crossingEnd(game.net(), i, true);
        for (size_t k = 0; k < connected.size(); ++k)
            if (game.net().anchors()[k].id == far)
                return static_cast<bool>(connected[k]);
        return false;
    };
    const size_t before = game.net().edges().size();
    expect(!joined(RealmRails::BROOK_BRIDGE), "the brook is not crossed at first");
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
    {
        expect(JourneyMap::mend(game, i, true) && game.mended(i) && !game.era().broken(i),
               "whole again");
        expect(!JourneyMap::mend(game, i, true), "once");
    }
    expect(joined(RealmRails::BROOK_BRIDGE) && joined(RealmRails::CANYON_TRESTLE),
           "the train gets over them");
    expect(game.newCrossing() < 0 && game.pieces() == 0, "by nobody's work");
    // a train on one of them keeps it
    const RealmRails::Gap &gap = RealmRails::crossings()[RealmRails::FALLS_ARCH];
    for (const RealmRails::Sample &s : RealmRails::samples())
        if (s.line == gap.line && std::fabs(s.along - gap.begins - 0.5f * gap.length) < 1.3f)
        {
            const TrainCall::Stop stop =
                TrainCall::nearestRails(game.net(), Pnt3f(s.x, s.y, s.z), 5.0f, false);
            expect(!stop.none() && TrainCall::put(game, stop, Pnt3f(s.wayX, 0.0f, s.wayZ)),
                   "onto the bridge");
            break;
        }
    expect(!JourneyMap::mend(game, RealmRails::FALLS_ARCH, false) &&
               game.mended(RealmRails::FALLS_ARCH),
           "not under the train");
    for (int i = 0; i < RealmRails::CROSSINGS; ++i)
        if (i != RealmRails::FALLS_ARCH)
            expect(JourneyMap::mend(game, i, false) && !game.mended(i) && game.era().broken(i),
                   "broken again");
    expect(game.net().edges().size() == before + 1 && !joined(RealmRails::BROOK_BRIDGE),
           "as they were");
    game.advance(0.05f);
}

void checkTowns()
{
    JourneyGame game;
    JourneyMap::begin(game, overSea(), RealmRails::WEATHERED);
    game.setTravelersEnabled(false);
    game.setTowns(true);
    expect(game.cars() == 1 && game.era().revived() == EraLayer::kRegions,
           "every town awake, and the train as long as it was");
    game.setTowns(false);
    expect(game.cars() == 1 && game.era().revived() == 0 && game.beaconsLit() == 0,
           "and asleep again");
    for (int cars = 0; cars < 9; ++cars)
    {
        game.setCars(cars);
        expect(game.cars() == (cars < 1 ? 1 : cars > 6 ? 6 : cars), "one engine to six cars");
        game.advance(0.05f);
    }
    expect(game.newTraveler() < 0, "nobody is told of");
    // all of them are there already; a town wakes all the same as the train comes
    for (const JourneyGame::Station &stop : game.stations())
        if (stop.traveler == Expedition::DEPOT_MECHANIC)
        {
            const TrainCall::Stop at = TrainCall::nearestRails(game.net(), stop.rails, 5.0f, false);
            expect(TrainCall::put(game, at, at.place.forward), "at Canyon Head");
            game.faster();
            game.advance(0.05f);
            expect(game.era().era(stop.region) == RegionEra::Revived, "it wakes");
        }
}

void checkScenes()
{
    ExpeditionCutscene scene;
    JourneyGame game;
    expect(scene.intro(game, overSea()), "the opening ride");
    expect(scene.act() == ExpeditionCutscene::Act::Days, "in the old days");
    scene.seek(game, ExpeditionCutscene::kYears);
    expect(scene.playing() && scene.act() == ExpeditionCutscene::Act::Years && scene.takeCut(),
           "to the tunnel at once");
    scene.seek(game, ExpeditionCutscene::kAlone);
    expect(scene.playing() && scene.act() == ExpeditionCutscene::Act::Alone &&
               !game.era().intactOldBridges(),
           "and to the ruins behind it");
    scene.seek(game, 10.0f);
    expect(scene.time() >= ExpeditionCutscene::kAlone, "never back");
    scene.skip(game);
    expect(!scene.playing() && game.expedition() && game.standing(), "stopped: as after all of it");
    expect(scene.finale(game) && scene.playing(), "the parade, whoever has got on");
    scene.skip(game);
    expect(!scene.playing() && game.finaleSeen(), "and stopped");
}
} // namespace

int main()
{
    checkNames();
    checkPanel();
    checkAges();
    checkCrossings();
    checkTowns();
    checkScenes();
    if (failures)
        return 1;
    std::printf("JourneyTestModeCheck passed\n");
    return 0;
}
