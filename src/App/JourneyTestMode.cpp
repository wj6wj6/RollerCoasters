/************************************************************************
     File:        JourneyTestMode.cpp

     Comment:     See JourneyTestMode.h.

*************************************************************************/

#include "JourneyTestMode.h"

#include <algorithm>
#include <iterator>

#include "RealmRails.h"
#include "Ui/PixelFont.h"
#include "WorkPlaces.h"
#include "Utilities/Input.H"

namespace
{
constexpr int kButton = 13, kStep = 14, kHeading = 10; // units high
constexpr int kLeft = 3, kTop = 14, kEdge = 4;

constexpr const char *kStations[] = {"Glimmer Central",  "Tide Harbour",   "Misty Springs",
                                     "Canyon Head",      "Tea Terraces",   "The Sea Station",
                                     "The Sunken Beach", "The Observatory"};

using Do = JourneyTestMode::Do;

int rowHeight(const JourneyTestMode::Row &row)
{
    return kStep + (row.heading ? kHeading : 0);
}
} // namespace

const char *JourneyTestMode::stationName(int which)
{
    return which >= 0 && which < static_cast<int>(std::size(kStations)) ? kStations[which]
                                                                        : nullptr;
}

Expedition::Weather JourneyTestMode::weather(int sky)
{
    switch (sky)
    {
    case RAIN:
        return {0.85f, 0.35f, 1.0f, 0.0f};
    case MIST:
        return {0.0f, 1.0f, 0.55f, 0.0f};
    case AURORA:
        return {0.0f, 0.0f, 0.05f, 1.0f};
    default:
        return {0.0f, 0.0f, 0.05f, 0.0f};
    }
}
const std::vector<JourneyTestMode::Page> &JourneyTestMode::pages()
{
    static const std::vector<Page> kPages = {
        {"World",
         {{"Age", {{"past", "The Past", Do::Past}, {"ruined", "The Ruined", Do::Ruined}}},
          {"Old crossings: yellow is whole",
           {{"crossing-brook", "Brook", Do::Crossing, RealmRails::BROOK_BRIDGE},
            {"crossing-harbour", "Harbour", Do::Crossing, RealmRails::HARBOUR_BRIDGE},
            {"crossing-falls", "Falls", Do::Crossing, RealmRails::FALLS_ARCH}}},
          {nullptr,
           {{"crossing-canyon", "Canyon", Do::Crossing, RealmRails::CANYON_TRESTLE},
            {"crossing-strait", "Strait", Do::Crossing, RealmRails::STRAIT_BRIDGE}}},
          {nullptr,
           {{"all-broken", "All broken", Do::AllBroken}, {"all-whole", "All whole", Do::AllWhole}}},
          {"Towns",
           {{"towns-awake", "Wake all", Do::Towns, 1}, {"towns-asleep", "Reset", Do::Towns, 0}}},
          {"Weather: again lets go of it",
           {{"clear", "Clear", Do::Sky, CLEAR},
            {"rain", "Rain", Do::Sky, RAIN},
            {"mist", "Mist", Do::Sky, MIST},
            {"aurora", "Aurora", Do::Sky, AURORA}}},
          {"Hour",
           {{"dawn", "Dawn", Do::Hour, 62},
            {"noon", "Noon", Do::Hour, 120},
            {"dusk", "Dusk", Do::Hour, 181},
            {"midnight", "Night", Do::Hour, 0}}},
          {nullptr, {{"rays", "Ray Tracing...", Do::Rays}}}}},
        {"Acts",
         {{"Opening ride: the journey anew", {{"opening", "Act 1: the old days", Do::Opening}}},
          {nullptr, {{"flip", "Act 2: the tunnel", Do::Flip}}},
          {nullptr, {{"arrival", "Act 3: the ruins", Do::Arrival}}},
          {"Events", {{"finale", "Aurora finale parade", Do::Finale}}},
          {nullptr, {{"echo", "Silhouette echo: the next", Do::Echo}}},
          {nullptr, {{"stop-scene", "Stop the scene", Do::StopScene}}}}},
        {"Go to",
         {{"Grand stations",
           {{"station-glimmer", "Glimmer C.", Do::Station, 0},
            {"station-harbour", "Tide Harbour", Do::Station, 1}}},
          {nullptr,
           {{"station-springs", "Misty Springs", Do::Station, 2},
            {"station-canyon", "Canyon Head", Do::Station, 3}}},
          {nullptr,
           {{"station-tea", "Tea Terraces", Do::Station, 4},
            {"station-sea", "Sea Station", Do::Station, 5}}},
          {nullptr,
           {{"station-sunken", "Sunken Beach", Do::Station, 6},
            {"station-peak", "Observatory", Do::Station, 7}}},
          {"The glass tunnel under the sea",
           {{"tunnel-mouth", "Entrance", Do::Tunnel, MOUTH},
            {"tunnel-inside", "Inside", Do::Tunnel, INSIDE},
            {"tunnel-outside", "Dive", Do::Tunnel, OUTSIDE}}},
          {"Broken crossings",
           {{"to-brook", "Brook", Do::ToBroken, RealmRails::BROOK_BRIDGE},
            {"to-harbour", "Harbour", Do::ToBroken, RealmRails::HARBOUR_BRIDGE},
            {"to-falls", "Falls", Do::ToBroken, RealmRails::FALLS_ARCH}}},
          {nullptr,
           {{"to-canyon", "Canyon", Do::ToBroken, RealmRails::CANYON_TRESTLE},
            {"to-strait", "Strait", Do::ToBroken, RealmRails::STRAIT_BRIDGE}}}}},
        {"Hands",
         {{"The Brook Signal: a lever",
           {{"to-signal", "Train", Do::ToShut, WorkPlaces::BROOK_SIGNAL},
            {"at-signal", "On foot", Do::ToHands, WorkPlaces::BROOK_SIGNAL},
            {"signal", "Done", Do::Worked, WorkPlaces::BROOK_SIGNAL}}},
          {"The Swing Bridge: a capstan",
           {{"to-swing", "Train", Do::ToShut, WorkPlaces::SWING_BRIDGE},
            {"at-swing", "On foot", Do::ToHands, WorkPlaces::SWING_BRIDGE},
            {"swing", "Done", Do::Worked, WorkPlaces::SWING_BRIDGE}}},
          {"The Sea Gate: a valve, by diving",
           {{"to-gate", "Train", Do::ToShut, WorkPlaces::SEA_GATE},
            {"at-gate", "On foot", Do::ToHands, WorkPlaces::SEA_GATE},
            {"gate", "Done", Do::Worked, WorkPlaces::SEA_GATE}}},
          {"The Harbour Box: high levers",
           {{"to-box", "Train", Do::ToShut, WorkPlaces::HARBOUR_BOX},
            {"at-box", "On foot", Do::ToHands, WorkPlaces::HARBOUR_BOX},
            {"box", "Done", Do::Worked, WorkPlaces::HARBOUR_BOX}}},
          {"The Beacon Gate: a fire, by gliding",
           {{"to-beacon", "Train", Do::ToShut, WorkPlaces::BEACON_GATE},
            {"at-beacon", "On foot", Do::ToHands, WorkPlaces::BEACON_GATE},
            {"beacon", "Done", Do::Worked, WorkPlaces::BEACON_GATE}}},
          {nullptr, {{"open-all", "Nothing is shut", Do::OpenAll}}}}},
        {"Finds",
         {{"By diving: go there, or have it",
           {{"to-helmet", "The Helmet", Do::ToRelic, Expedition::HELMET},
            {"helmet", "Found", Do::Relic, Expedition::HELMET}}},
          {nullptr,
           {{"to-gauge", "The Gauge", Do::ToRelic, Expedition::GAUGE},
            {"gauge", "Found", Do::Relic, Expedition::GAUGE}}},
          {nullptr,
           {{"to-lens", "The Lens", Do::ToRelic, Expedition::LENS},
            {"lens", "Found", Do::Relic, Expedition::LENS}}},
          {"By gliding",
           {{"to-sail", "The Sail", Do::ToRelic, Expedition::SAIL},
            {"sail", "Found", Do::Relic, Expedition::SAIL}}},
          {nullptr,
           {{"to-goggles", "The Goggles", Do::ToRelic, Expedition::GOGGLES},
            {"goggles", "Found", Do::Relic, Expedition::GOGGLES}}},
          {nullptr,
           {{"to-feather", "The Feather", Do::ToRelic, Expedition::FEATHER},
            {"feather", "Found", Do::Relic, Expedition::FEATHER}}},
          {"The great bell in the clock tower",
           {{"to-bell", "Its rope", Do::ToBell}, {"bell", "Remembered", Do::BellRung}}}}},
        {"Train",
         {{"Cars",
           {{"cars-1", "1", Do::Cars, 1},
            {"cars-2", "2", Do::Cars, 2},
            {"cars-3", "3", Do::Cars, 3},
            {"cars-4", "4", Do::Cars, 4},
            {"cars-5", "5", Do::Cars, 5},
            {"cars-6", "6", Do::Cars, 6}}},
          {"Cars that wait in a yard",
           {{"yard-works", "Works", Do::ToYard, WorkPlaces::GLIMMER_YARD},
            {"points-works", "Its points", Do::ToPoints, WorkPlaces::GLIMMER_YARD},
            {"car-works", "Coupled", Do::Coupled, WorkPlaces::GLIMMER_YARD}}},
          {nullptr,
           {{"yard-tender", "Tender", Do::ToYard, WorkPlaces::HARBOUR_YARD},
            {"points-tender", "Its points", Do::ToPoints, WorkPlaces::HARBOUR_YARD},
            {"car-tender", "Coupled", Do::Coupled, WorkPlaces::HARBOUR_YARD}}},
          {nullptr,
           {{"yard-view", "Glass car", Do::ToYard, WorkPlaces::SPRINGS_YARD},
            {"points-view", "Its points", Do::ToPoints, WorkPlaces::SPRINGS_YARD},
            {"car-view", "Coupled", Do::Coupled, WorkPlaces::SPRINGS_YARD}}},
          {nullptr, {{"summon", "Summon here", Do::Summon}, {"steam", "Refill steam", Do::Steam}}},
          {"You",
           {{"ride", "Ride", Do::Ride},
            {"foot", "On foot", Do::Foot},
            {"drone", "Drone", Do::Drone}}},
          {nullptr, {{"view", "Change the view", Do::View}}}}}};
    return kPages;
}

const JourneyTestMode::Item *JourneyTestMode::find(const std::string &name)
{
    for (const Page &page : pages())
        for (const Row &row : page.rows)
            for (const Item &item : row.items)
                if (name == item.name)
                    return &item;
    return nullptr;
}

void JourneyTestMode::open(bool opened)
{
    m_open = opened;
    m_pressed = m_byKeys = false;
    m_row = -1;
}

bool JourneyTestMode::key(int key)
{
    if (key == Key::F + 9)
    {
        open(!m_open);
        return true;
    }
    if (!m_open)
        return false;
    const int count = static_cast<int>(pages().size());
    const auto turn = [&](int by) {
        m_page = static_cast<size_t>((static_cast<int>(m_page) + by + count) % count);
        m_row = -1;
    };
    const std::vector<Row> &rows = pages()[m_page].rows;
    const int last = static_cast<int>(rows.size()) - 1;
    const auto across = [&] {
        return static_cast<int>(rows[static_cast<size_t>(m_row)].items.size());
    };
    switch (key)
    {
    case Key::PageUp:
        turn(-1);
        break;
    case Key::PageDown:
        turn(1);
        break;
    case Key::Left:
    case Key::Right: {
        const int by = key == Key::Left ? -1 : 1;
        if (m_row < 0)
            turn(by);
        else
            m_column = (m_column + by + across()) % across();
        break;
    }
    case Key::Up:
        m_row = m_row < 0 ? last : m_row - 1;
        break;
    case Key::Down:
        m_row = m_row >= last ? -1 : m_row + 1;
        break;
    case Key::Enter:
    case Key::KeypadEnter:
        m_pressed = m_row >= 0;
        break;
    default:
        return false;
    }
    if (m_row >= 0)
        m_column = (std::min)(m_column, across() - 1);
    m_byKeys = true;
    return true;
}

// (as high as the page shown, and higher up in a window too low for it)
ui::Rect JourneyTestMode::panel(const ui::Gui &gui) const
{
    int high = 12 + kStep + 2 + 2 * 9 + 2 * kEdge;
    for (const Row &row : pages()[m_page].rows)
        high += rowHeight(row);
    return {kLeft, (std::min)(kTop, (std::max)(0, gui.height() - high)), kWide, high};
}

const JourneyTestMode::Item *JourneyTestMode::layOut(ui::Gui &gui, const Shown &shown)
{
    if (!m_open)
        return nullptr;
    const ui::Rect all = panel(gui);
    gui.fill(all, {8, 12, 22, 170});
    gui.fill({all.x, all.y, all.w, 1}, {255, 214, 120, 200});
    const int left = all.x + kEdge, wide = all.w - 2 * kEdge;
    int y = all.y + kEdge;
    gui.text(left, y, "Event Test Mode", {255, 236, 190, 255});
    gui.text(left + wide, y, "F9 closes", ui::kGrey, ui::Align::Right);
    y += 12;
    // so many buttons beside each other
    const auto part = [&](size_t many, size_t which) {
        const int n = static_cast<int>(many), i = static_cast<int>(which);
        const int from = left + (wide + 1) * i / n, to = left + (wide + 1) * (i + 1) / n - 1;
        return ui::Rect{from, y, to - from, kButton};
    };
    const auto round = [&gui](const ui::Rect &r) {
        constexpr ui::Color kMark = {255, 255, 255, 255};
        gui.fill({r.x, r.y, r.w, 1}, kMark);
        gui.fill({r.x, r.y + r.h - 1, r.w, 1}, kMark);
        gui.fill({r.x, r.y, 1, r.h}, kMark);
        gui.fill({r.x + r.w - 1, r.y, 1, r.h}, kMark);
    };
    const Item *used = nullptr;
    // (each as wide as its name asks for)
    int names = 0, before = 0;
    for (const Page &page : pages())
        names += ui::PixelFont::textWidth(page.name);
    const int many = static_cast<int>(pages().size()), spare = wide + 1 - names;
    for (size_t i = 0; i < pages().size(); ++i)
    {
        const int n = static_cast<int>(i), own = ui::PixelFont::textWidth(pages()[i].name);
        const int from = left + before + spare * n / many;
        const ui::Rect r = {from, y, left + before + own + spare * (n + 1) / many - from - 1,
                            kButton};
        before += own;
        if (gui.button(r, pages()[i].name, true, i == m_page ? ui::kYellow : ui::kWhite))
        {
            m_page = i;
            m_row = -1;
            m_byKeys = false;
        }
        if (m_byKeys && m_row < 0 && i == m_page)
            round(r);
    }
    y += kStep + 2;
    const std::vector<Row> &rows = pages()[m_page].rows;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].heading)
        {
            gui.text(left, y + 1, rows[i].heading, ui::kGrey);
            y += kHeading;
        }
        for (size_t k = 0; k < rows[i].items.size(); ++k)
        {
            const Item &item = rows[i].items[k];
            const ui::Rect r = part(rows[i].items.size(), k);
            const bool can = !shown.can || shown.can(item), on = shown.on && shown.on(item);
            const bool here =
                m_byKeys && m_row == static_cast<int>(i) && m_column == static_cast<int>(k);
            const bool clicked =
                on ? gui.button(r, item.label, can, ui::kYellow) : gui.button(r, item.label, can);
            if (clicked || (here && m_pressed && can))
                used = &item;
            if (here)
                round(r);
        }
        y += kStep;
    }
    m_pressed = false;
    const int foot = all.y + all.h - kEdge - 18;
    gui.text(left, foot, "Arrows, Enter; PgUp PgDn: pages", ui::kGrey);
    gui.text(left, foot + 9,
             shown.kept ? "The first button stops the saving" : "This journey is not saved now",
             shown.kept ? ui::kGrey : ui::Color{255, 190, 120, 255});
    return used;
}
