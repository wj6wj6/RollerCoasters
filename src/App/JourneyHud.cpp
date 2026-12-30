/************************************************************************
     File:        JourneyHud.cpp

     Comment:     See JourneyHud.h.

*************************************************************************/

#include "JourneyHud.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <cmath>

#include "JourneyMap.h"
#include "Realm.h"
#include "RealmRails.h"
#include "TrainModel.h"
#include "WorkPlaces.h"
#include "Ui/PixelFont.h"

namespace
{
constexpr const char *kCaptions[JourneyHud::CAPTIONS] = {
    "One by one, the islands went dark.", "Someone laid all this so that people could meet.",
    "And far out at sea, a light answered.", "Two can carry a light further than one.",
    "What a light has touched does not go dark again."};
constexpr float kCaptionSeconds = 6.0f, kBannerSeconds = 4.6f, kCardSeconds = 3.6f;
constexpr float kSeesPlaces = 800.0f; // from how far off a place shows its mark
constexpr float kLantern = 14.0f;     // from a great lamp to outside its room
constexpr int kLine = 11;             // units, from one line of text to the next

Pnt3f mixed(const Pnt3f &a, const Pnt3f &b, float t)
{
    return Pnt3f(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

// From the middle of the map on the screen, cell by cell (JourneyHud's
// kMapCells of them along each side).
float mapPlace(int cell)
{
    return ((static_cast<float>(cell) + 0.5f) / 200.0f - 0.5f) * JourneyWake::kSpan;
}

float smooth(float a, float b, float v)
{
    const float t = (std::min)(1.0f, (std::max)(0.0f, (v - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

float kept(float v, float low, float high)
{
    return (std::min)(high, (std::max)(low, v));
}

unsigned char alpha(float a)
{
    return static_cast<unsigned char>(255.0f * (std::min)(1.0f, (std::max)(0.0f, a)));
}

// Lines in the middle, the first at `y` or (`up`) the last. How high it is.
int block(ui::Gui &gui, int y, const std::string &text, ui::Color colour, bool up = false)
{
    const std::vector<std::string> lines = JourneyHud::wrapped(text, gui.width() - 12);
    const int count = static_cast<int>(lines.size());
    for (int i = 0; i < count; ++i)
        gui.text(gui.width() / 2, y + kLine * (up ? i + 1 - count : i),
                 lines[static_cast<size_t>(i)], colour, ui::Align::Center);
    return kLine * count;
}

// The same on something dark; from the top down, or up from the bottom.
int strip(ui::Gui &gui, int y, const std::string &text, ui::Color colour, float strength = 1.0f,
          bool up = false)
{
    colour.a = alpha(strength);
    const std::vector<std::string> lines = JourneyHud::wrapped(text, gui.width() - 16);
    int wide = 0;
    for (const std::string &line : lines)
        wide = (std::max)(wide, ui::PixelFont::textWidth(line) + 12);
    const int high = kLine * static_cast<int>(lines.size());
    const int top = up ? y - high + kLine : y;
    gui.fill({(gui.width() - wide) / 2, top - 4, wide, high + 5},
             {0, 0, 0, alpha(0.45f * strength)});
    block(gui, top, text, colour);
    return high;
}

std::string clockOf(float hour)
{
    const int minutes = static_cast<int>(lroundf(hour * 60.0f)) % (24 * 60);
    char text[16];
    snprintf(text, sizeof(text), "%d:%02d", minutes / 60, minutes % 60);
    return text;
}
} // namespace

//************************************************************************
//
// * The first steps
//========================================================================
void JourneyTutorial::start(int step)
{
    *this = JourneyTutorial();
    m_step = m_shown = (std::min)(static_cast<int>(Done), (std::max)(0, step));
}

void JourneyTutorial::did(Step step)
{
    if (step < Done)
        m_did[step] = true;
}

void JourneyTutorial::advance(float seconds)
{
    if (m_shown == m_step)
    {
        m_there = (std::min)(1.0f, m_there + seconds / kFades);
        m_since += seconds;
        // (long enough to see what it was that is done)
        if (m_step < Done && m_since > 2.0f &&
            (m_did[m_step] || (m_step == World && m_since > kReads) ||
             (m_step == Hands && m_since > 4.0f * kReads)))
            ++m_step;
        return;
    }
    m_there -= seconds / kFades;
    if (m_there > 0.0f)
        return;
    m_there = m_since = 0.0f;
    m_shown = m_step;
}

float JourneyTutorial::strength() const
{
    return m_shown < Done ? smooth(0.0f, 1.0f, m_there) : 0.0f;
}

//************************************************************************
//
// * What is said
//========================================================================
void JourneyHud::reset()
{
    std::vector<Cell> shape = std::move(m_shape);
    *this = JourneyHud();
    m_shape = std::move(shape);
    look();
}

void JourneyHud::advance(float seconds)
{
    m_time += seconds;
    m_saidLeft -= seconds;
    if (!m_waiting.empty() && m_time - m_titleAt > kBannerSeconds - 1.4f)
    {
        const std::pair<std::string, std::string> next = m_waiting.front();
        m_waiting.erase(m_waiting.begin());
        announce(next.first, next.second);
    }
    if (!m_cards.empty() && m_time - m_cardAt > kCardSeconds)
    {
        m_cards.erase(m_cards.begin());
        m_cardAt = m_time;
    }
}

void JourneyHud::say(const std::string &text, float seconds)
{
    m_said = text;
    m_saidLeft = seconds;
}

void JourneyHud::announce(const std::string &title, const std::string &under)
{
    if (m_time - m_titleAt < kBannerSeconds - 1.4f)
    {
        m_waiting.emplace_back(title, under);
        return;
    }
    m_title = title;
    m_under = under;
    m_titleAt = m_time;
}

void JourneyHud::announceNow(const std::string &title, const std::string &under)
{
    constexpr float kRead = 2.0f; // seconds
    if (m_time - m_titleAt < kRead)
        m_waiting.emplace(m_waiting.begin(), m_title, m_under);
    m_title = title;
    m_under = under;
    m_titleAt = m_time;
}

void JourneyHud::caption(Caption which)
{
    if (m_told[which])
        return;
    m_told[which] = true;
    m_caption = which;
    m_captionAt = m_time;
}

void JourneyHud::told()
{
    for (bool &told : m_told)
        told = true;
}

void JourneyHud::card(const std::string &title, const std::string &under)
{
    if (m_cards.empty())
        m_cardAt = m_time;
    m_cards.emplace_back(title, under);
}

std::vector<std::string> JourneyHud::wrapped(const std::string &text, int width)
{
    std::vector<std::string> lines;
    std::string rest = text;
    while (ui::PixelFont::textWidth(rest) > width)
    {
        // the last gap there is room before; a wide one if that is not much
        // shorter
        size_t best = std::string::npos, wide = std::string::npos;
        for (size_t at = rest.find(' '); at != std::string::npos; at = rest.find(' ', at + 1))
        {
            if (ui::PixelFont::textWidth(rest.substr(0, at)) > width)
                break;
            if (at > 0 && rest[at - 1] == ' ')
                continue;
            best = at;
            if (rest.compare(at, 3, "   ") == 0)
                wide = at;
        }
        if (wide != std::string::npos && 3 * wide > best)
            best = wide;
        if (best == std::string::npos || best == 0)
            break; // (one long word)
        lines.push_back(rest.substr(0, best));
        const size_t next = rest.find_first_not_of(' ', best);
        rest = next == std::string::npos ? std::string() : rest.substr(next);
    }
    if (!rest.empty() || lines.empty())
        lines.push_back(rest);
    return lines;
}

// The land as the map shows it.
void JourneyHud::look()
{
    if (!m_shape.empty())
        return;
    m_shape.resize(static_cast<size_t>(kMapCells) * kMapCells);
    for (int row = 0; row < kMapCells; ++row)
        for (int column = 0; column < kMapCells; ++column)
        {
            const float x = JourneyWake::kX + mapPlace(column), z = JourneyWake::kZ + mapPlace(row);
            Cell &cell = m_shape[static_cast<size_t>(row * kMapCells + column)];
            cell.isle = static_cast<unsigned char>(JourneyMap::regionAt(x, z));
            if (cell.isle == 0)
                continue;
            const float high = Archipelago::bareGround(x, z);
            cell.shade =
                static_cast<unsigned char>((std::min)(15.0f, (std::max)(0.0f, high / 30.0f)));
        }
}

//************************************************************************
//
// * What the view knows
//========================================================================
float JourneyHud::View::sizeAt(const Pnt3f &p, float units) const
{
    const float dx = p.x - eye.x, dy = p.y - eye.y, dz = p.z - eye.z;
    return height * units / (std::max)(4.0f, sqrtf(dx * dx + dy * dy + dz * dz));
}

float JourneyHud::View::shines() const
{
    // (the day has an evening too, once a watch can turn it)
    return 1.0f - 0.6f * smooth(5.8f, 7.4f, hour) * (1.0f - smooth(17.8f, 19.4f, hour));
}

Pnt3f JourneyHud::View::lamp() const
{
    const RailRoute::Place front = game.front();
    // (the lantern on the smokebox's door)
    return Pnt3f(front.at.x - front.forward.x * 1.7f, front.at.y - front.forward.y * 1.7f + 4.78f,
                 front.at.z - front.forward.z * 1.7f);
}

//************************************************************************
//
// * In the world
//========================================================================
void JourneyHud::glow(EditOverlay::Painter &painter, const Pnt3f &at, float size, float strength,
                      float r, float g, float b)
{
    const float p[3] = {at.x, at.y, at.z};
    // Cap the final projected diameter, including the flash when a lamp lights.
    size = (std::min)(size, 0.32f * static_cast<float>(painter.viewportHeight()));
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

// The lights of the train, over the sea, on the towers and where there is
// something to find.
void JourneyHud::paintLamps(EditOverlay::Painter &painter, const View &v) const
{
    const float dim = v.shines();
    // The lights in the world are hidden by what stands before them.
    painter.inWorld(2.0f);
    // Where rails were joined a light runs over them.
    if (v.spark)
    {
        const std::vector<Pnt3f> &spark = *v.spark;
        float gone = v.sparked;
        for (size_t i = 1; i < spark.size(); ++i)
        {
            const Pnt3f &a = spark[i - 1], &b = spark[i];
            const float step = hypotf(hypotf(b.x - a.x, b.z - a.z), b.y - a.y);
            if (gone >= 0.0f && gone < 45.0f)
            {
                const Pnt3f at(a.x, a.y + 2.0f, a.z);
                glow(painter, at, v.sizeAt(at, 11.0f - 0.18f * gone), 0.95f - 0.018f * gone, 1.0f,
                     0.78f, 0.40f);
            }
            gone -= step;
        }
    }
    // Those of a cutscene, and the one that shows the way at first.
    const auto runs = [&](const ExpeditionCutscene::Light &light) {
        glow(painter, light.at,
             (std::max)(0.012f * v.height, v.sizeAt(light.at, 13.0f * light.size)),
             0.95f * light.strength, 1.0f, 0.80f, 0.42f);
    };
    for (const ExpeditionCutscene::Light &light : v.cutscene.lights())
        runs(light);
    if (v.guide)
    {
        ExpeditionCutscene::Light light{ExpeditionCutscene::guide(1.0f)};
        light.at.y += 0.7f * sinf(2.2f * m_time);
        light.strength = 0.8f + 0.2f * sinf(3.1f * m_time);
        runs(light);
    }
    // The small light on the train.
    const float burn = v.game.light();
    // (it would blind whoever sits right behind it)
    const float seat = v.mode == JourneyMode::Ride ? v.seat : 0.0f;
    // (nor a scene's camera, that comes close to every lamp)
    const float most = v.height * (v.cutscene.playing() ? 0.16f : 1.0e3f);
    glow(painter, v.lamp(),
         (std::min)(most, v.sizeAt(v.lamp(), (6.0f + 16.0f * burn) * (1.0f - 0.75f * seat))),
         (0.45f + 0.55f * burn) * (1.0f - 0.5f * seat) * dim, 1.0f, 0.68f, 0.30f);

    painter.inWorld(3.0f);
    // The sea lamps: hardly there while they are dark; all lit in the old days.
    const bool past = v.game.era().intactOldBridges() && v.cutscene.playing();
    for (const JourneyGame::SeaLamp &small : v.game.seaLamps())
    {
        if ((small.gap & v.bridgeBreaks) != 0) // (gone with its bridge)
            continue;
        const float since = past ? 100.0f : small.since;
        if (since < 0.0f)
            glow(painter, small.at, v.sizeAt(small.at, 7.0f), 0.30f * dim, 0.45f, 0.70f, 0.95f);
        else
            glow(painter, small.at,
                 (std::min)(most, (std::max)(v.height * 0.022f, v.sizeAt(small.at, 17.0f))) *
                     (1.0f + 2.2f * (1.0f - smooth(0.0f, 0.9f, since))),
                 0.95f * dim, 1.0f, 0.76f, 0.36f);
    }

    painter.inWorld(kLantern);
    for (const JourneyGame::Beacon &beacon : v.game.beacons())
        paintBeacon(painter, v, beacon);
    // the light going over
    if (v.game.pouring() && !v.cutscene.playing())
    {
        const Pnt3f from = v.lamp();
        for (int i = 0; i < 9; ++i)
        {
            const float t = m_time * 0.9f + static_cast<float>(i) / 9.0f;
            const float u = t - floorf(t);
            Pnt3f at = mixed(from, v.game.lamp(), u);
            at.y += 24.0f * u * (1.0f - u);
            glow(painter, at, v.sizeAt(at, 3.0f + 3.0f * burn), burn * (0.4f + 0.6f * u), 1.0f,
                 0.80f - 0.1f * u, 0.45f + 0.5f * u);
        }
    }
    // Something is there: a spark over each place not found yet, nearby.
    for (const JourneyGame::Find &find : v.game.finds())
    {
        if (v.cutscene.playing())
            break;
        const float there = hypotf(find.at.x - v.eye.x, find.at.z - v.eye.z);
        const float strength = find.since < 0.0f
                                   ? 1.0f - smooth(0.75f * kSeesPlaces, kSeesPlaces, there)
                                   : 1.0f - smooth(1.0f, 5.0f, find.since);
        if (strength <= 0.0f)
            continue;
        const float beat = 0.5f + 0.5f * sinf(m_time * 2.0f + find.at.x);
        const float burst = find.since < 0.0f ? 1.0f : 1.0f + 3.0f * smooth(0.0f, 1.2f, find.since);
        glow(painter, find.mark,
             (std::max)(v.height * 0.022f, v.sizeAt(find.mark, 9.0f + 3.0f * beat)) * burst,
             strength * (0.55f + 0.35f * beat), 1.0f, 0.86f, 0.55f);
    }
}

// The lantern of each who still waits, brighter as someone comes; and the car
// that comes with them.
void JourneyHud::paintTravelers(EditOverlay::Painter &painter, const View &v) const
{
    if (v.cutscene.playing())
        return;
    painter.inWorld(3.0f);
    const Pnt3f here = v.game.whereabouts();
    const float beat = 0.5f + 0.5f * sinf(m_time * 3.0f);
    for (const JourneyGame::Station &stop : v.game.stations())
    {
        if (stop.traveler < 0 || !v.game.travelersEnabled() ||
            v.game.progress().blueprints.aboard(stop.traveler))
            continue;
        const Pnt3f lantern(stop.at.x, stop.at.y + 9.0f, stop.at.z);
        const float near =
            1.0f - smooth(120.0f, 320.0f, hypotf(stop.at.x - here.x, stop.at.z - here.z));
        glow(painter, lantern, (std::max)(v.height * 0.022f, v.sizeAt(lantern, 8.0f + 7.0f * near)),
             (0.45f + 0.30f * beat) * (1.0f - near) + 0.95f * near, 1.0f, 0.62f + 0.14f * near,
             0.30f + 0.06f * near);
    }
    if (const float comes = v.game.reunitingFor() - JourneyGame::kCartComes;
        v.game.meeting() && comes >= 0.0f && comes < 0.9f)
    {
        const Pnt3f at =
            v.game.route()
                .place(v.game.distance() - v.game.train() - 0.5f * TrainModel::kGrandCoach)
                .at;
        const Pnt3f over(at.x, at.y + 3.0f, at.z);
        glow(painter, over, v.sizeAt(over, 9.0f + 14.0f * comes), 1.0f - comes / 0.9f, 1.0f, 0.82f,
             0.45f);
    }
}

// The float on the water over each tide gate that is still shut: it rides the
// waves, and its lamp is the brighter the further its spring is wound. Once it
// opens a ring runs out from it.
void JourneyHud::paintGates(EditOverlay::Painter &painter, const View &v) const
{
    if (!v.game.expedition() || v.cutscene.playing())
        return;
    for (const Expedition::TideGate &gate : v.game.progress().gates)
    {
        const float there = hypotf(gate.x() - v.eye.x, gate.z() - v.eye.z);
        if (there > 700.0f)
            continue;
        const float fade = 1.0f - smooth(500.0f, 700.0f, there);
        const float water = PlayerController::kSea + kept(gate.height(), -2.0f, 2.0f);
        const auto part = [&](float low, float high, float wide, ui::Color colour) {
            const float a[3] = {gate.x(), water + low, gate.z()};
            const float b[3] = {gate.x(), water + high, gate.z()};
            painter.line(a, b, (std::max)(2.0f, v.sizeAt(Pnt3f(a[0], a[1], a[2]), wide)), colour);
        };
        painter.inWorld(0.5f);
        part(-0.6f, 1.6f, 3.4f, EditOverlay::colour(0.72f, 0.20f, 0.14f, 0.95f * fade));
        part(1.6f, 2.3f, 3.4f, EditOverlay::colour(0.93f, 0.90f, 0.82f, 0.95f * fade));
        part(2.3f, 5.6f, 0.5f, EditOverlay::colour(0.24f, 0.20f, 0.18f, 0.95f * fade));
        const Pnt3f lamp(gate.x(), water + 6.2f, gate.z());
        const float wound = gate.wound(), beat = 0.5f + 0.5f * sinf(m_time * (2.0f + 5.0f * wound));
        painter.inWorld(2.0f);
        // (cold while it is shut, green for go)
        if (gate.open())
            glow(painter, lamp, v.sizeAt(lamp, 9.0f), 0.8f * fade, 0.45f, 1.0f, 0.62f);
        else
            glow(painter, lamp, v.sizeAt(lamp, 6.0f + 8.0f * wound),
                 (0.35f + 0.6f * wound * (0.5f + 0.5f * beat)) * fade, 1.0f, 0.72f - 0.1f * wound,
                 0.40f);
        if (gate.lift() <= 0.0f || gate.open())
            continue;
        constexpr int kSides = 28;
        const float round = 6.0f + 34.0f * gate.lift();
        for (int i = 0; i < kSides; ++i)
        {
            const float p = 6.2831853f * static_cast<float>(i) / kSides;
            const float q = 6.2831853f * static_cast<float>(i + 1) / kSides;
            const float a[3] = {gate.x() + round * cosf(p), water + 0.4f,
                                gate.z() + round * sinf(p)};
            const float b[3] = {gate.x() + round * cosf(q), water + 0.4f,
                                gate.z() + round * sinf(q)};
            painter.line(a, b, 2.0f,
                         EditOverlay::colour(0.55f, 1.0f, 0.70f, 0.8f * (1.0f - gate.lift())));
        }
    }
}

// Who is there while the great bell is remembered, where they stand this moment:
// who strolls goes to and fro, and turns at each end.
std::vector<JourneyHud::Figure> JourneyHud::figures(const JourneyGame &game, float time)
{
    using Expedition::Echo;
    std::vector<Figure> out;
    const std::vector<Echo> &all = Expedition::echoes(), &market = Expedition::market();
    for (size_t i = 0; i < all.size() + market.size(); ++i)
    {
        const bool chief = i < all.size();
        const float strength =
            game.progress().echoes.strength(chief ? static_cast<int>(i) : Expedition::MARKET);
        if (strength <= 0.01f)
            continue;
        const Echo &echo = chief ? all[i] : market[i - all.size()];
        const bool strolls = echo.doing == Echo::Strolling;
        const float pace = 0.3f * time + 1.9f * static_cast<float>(i);
        const float gone = strolls ? 11.0f * sinf(pace) : 0.0f;
        const float on = strolls && cosf(pace) < 0.0f ? -1.0f : 1.0f;
        const float ax = cosf(echo.faces), az = sinf(echo.faces);
        for (int who = 0; who < echo.people; ++who)
        {
            const float aside =
                3.4f * (static_cast<float>(who) - 0.5f * static_cast<float>(echo.people - 1));
            Figure figure;
            figure.feet =
                Pnt3f(echo.x + ax * gone - az * aside, 0.0f, echo.z + az * gone + ax * aside);
            figure.feet.y =
                game.land().ground ? game.land().ground(figure.feet.x, figure.feet.z) : 0.0f;
            if (echo.platform)
                for (const RealmRails::Station &station : RealmRails::stations())
                {
                    const RealmRails::Point p = RealmRails::at(
                        RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
                    if (hypotf(p.x - figure.feet.x, p.z - figure.feet.z) < 40.0f)
                        figure.feet.y = Realm::platformOver(p.y);
                }
            figure.faces = echo.faces + (on < 0.0f ? 3.1415927f : 0.0f);
            figure.doing = echo.doing;
            // (they walk slower where they turn)
            figure.pace = strolls ? fabsf(cosf(pace)) : 0.0f;
            figure.stride = strolls ? 1.15f * fabsf(gone) : 0.0f;
            figure.strength = strength;
            figure.who = static_cast<int>(3 * i) + who;
            out.push_back(figure);
        }
    }
    return out;
}

// The people themselves are drawn as those of the train are (JourneyPlay::
// echoes()); round them hangs the light they came with.
void JourneyHud::paintEchoes(EditOverlay::Painter &painter, const View &v) const
{
    if (!v.game.expedition() || v.cutscene.playing())
        return;
    painter.inWorld(0.6f);
    for (const Figure &figure : figures(v.game, m_time))
    {
        // (the most while they come and go)
        const float comes = 4.0f * figure.strength * (1.0f - figure.strength);
        const Pnt3f middle = figure.feet + Pnt3f(0.0f, 2.4f, 0.0f);
        glow(painter, middle, v.sizeAt(middle, 7.0f), 0.16f * figure.strength + 0.5f * comes, 1.0f,
             0.80f, 0.46f);
        for (int k = 0; k < 10; ++k)
        {
            const float turn = 0.22f * m_time + 0.618034f * static_cast<float>(k + 3 * figure.who);
            const float up = turn - floorf(turn), round = 2.4f * static_cast<float>(k);
            const Pnt3f at(figure.feet.x + 1.6f * cosf(round + up),
                           figure.feet.y + 0.3f + 6.5f * up,
                           figure.feet.z + 1.6f * sinf(round + up));
            const float p[3] = {at.x, at.y, at.z};
            painter.dot(p, (std::max)(2.0f, v.sizeAt(at, 0.2f)),
                        EditOverlay::colour(1.0f, 0.86f, 0.56f,
                                            0.8f * figure.strength * sinf(3.1415927f * up)),
                        true);
        }
    }
}

// A gleam over what nobody has taken yet: a star that comes and goes, and motes
// that rise from it. From the seat under the glass it is seen from further away.
void JourneyHud::paintRelics(EditOverlay::Painter &painter, const View &v) const
{
    if (!v.game.expedition() || !v.game.works().any() || v.cutscene.playing())
        return;
    painter.inWorld(0.8f);
    const float far = v.domed ? 1600.0f : 750.0f;
    for (int i = 0; i < Expedition::RELICS; ++i)
    {
        const Expedition::RelicPlace &relic = Expedition::relicPlace(i);
        const float away = hypotf(relic.at.x - v.eye.x, relic.at.z - v.eye.z);
        if (away > far || v.game.progress().album.took(i))
            continue;
        const float strength =
            (1.0f - smooth(0.8f * far, far, away)) * (0.55f + 0.45f * smooth(8.0f, 40.0f, away));
        const float beat = 0.5f + 0.5f * sinf(2.1f * m_time + 1.3f * static_cast<float>(i));
        const Pnt3f over = relic.at + Pnt3f(0.0f, 5.6f, 0.0f);
        glow(painter, over, (std::max)(v.height * 0.020f, v.sizeAt(over, 1.4f + 0.9f * beat)),
             strength * (0.7f + 0.5f * beat), 1.0f, 0.84f, 0.42f);
        for (int k = 0; k < 14; ++k)
        {
            const float turn = 0.17f * m_time + 0.618034f * static_cast<float>(k);
            const float up = turn - floorf(turn), round = 2.4f * static_cast<float>(k) + 2.0f * up;
            const Pnt3f at(relic.at.x + 2.3f * cosf(round), relic.at.y + 0.4f + 8.0f * up,
                           relic.at.z + 2.3f * sinf(round));
            const float p[3] = {at.x, at.y, at.z};
            painter.dot(
                p, (std::max)(2.0f, v.sizeAt(at, 0.2f)),
                EditOverlay::colour(1.0f, 0.90f, 0.60f, 0.8f * strength * sinf(3.1415927f * up)),
                true);
        }
    }
}

void JourneyHud::paint(EditOverlay::Painter &painter, const View &v) const
{
    paintSky(painter, v);
    paintLamps(painter, v);
    painter.inWorld(0.0f);
    paintSteam(painter, v);
    paintPuffs(painter, v);
    paintScene(painter, v);
    paintTravelers(painter, v);
    paintGates(painter, v);
    paintEchoes(painter, v);
    paintRelics(painter, v);
    painter.onTop();
    paintThermals(painter, v);
    paintGlider(painter, v);
    paintSignal(painter, v);
    // a tunnel's dark, over all of it
    if (const float shade = v.cutscene.shade(); shade > 0.0f && v.camera)
    {
        const auto wide = static_cast<float>(v.camera->viewport[2]);
        const auto high = static_cast<float>(v.camera->viewport[3]);
        painter.flatLine(-4.0f, 0.5f * high, wide + 4.0f, 0.5f * high, high + 8.0f,
                         EditOverlay::colour(0.0f, 0.0f, 0.0f, shade));
    }
}

// The northern lights over a sky that has cleared, at night: curtains far off
// that whatever stands before them hides. (VulkanScene::setEraLook() only tints
// the picture for them, and the sky's own come by the clock, not by the story.)
// And the observatory's light, turning.
void JourneyHud::paintSky(EditOverlay::Painter &painter, const View &v) const
{
    painter.inWorld(0.0f);
    const float night = smooth(18.8f, 20.6f, v.hour) + 1.0f - smooth(4.0f, 5.4f, v.hour);
    const float aurora = night * v.aurora;
    if (aurora > 0.01f && v.eye.y > PlayerController::kSea)
    {
        constexpr int kCurtains = 3, kFolds = 72, kSteps = 5;
        constexpr float kAway = 4200.0f;
        for (int c = 0; c < kCurtains; ++c)
        {
            const auto curtain = static_cast<float>(c);
            const float away = kAway - 350.0f * curtain;
            const auto foot = [&](int i, float &x, float &z, float &low, float &shines) {
                // (each over a good half of the sky, the next further round)
                const float t = static_cast<float>(i) / kFolds;
                const float turns = -1.5708f + (t - 0.5f) * 3.8f + 2.0944f * curtain +
                                    0.045f * sinf(9.0f * t + 0.21f * m_time + 2.0f * curtain) +
                                    0.018f * sinf(31.0f * t - 0.34f * m_time);
                x = v.eye.x + away * cosf(turns);
                z = v.eye.z + away * sinf(turns);
                low = v.eye.y + 620.0f + 160.0f * curtain +
                      170.0f * sinf(5.0f * t + 0.12f * m_time + curtain);
                shines = smooth(0.0f, 0.18f, t) * smooth(1.0f, 0.82f, t) *
                         (0.55f + 0.45f * sinf(23.0f * t + 0.5f * m_time + 4.0f * curtain));
            };
            float ax = 0.0f, az = 0.0f, alow = 0.0f, as = 0.0f;
            foot(0, ax, az, alow, as);
            for (int i = 1; i <= kFolds; ++i)
            {
                float bx = 0.0f, bz = 0.0f, blow = 0.0f, bs = 0.0f;
                foot(i, bx, bz, blow, bs);
                for (int k = 0; k < kSteps; ++k)
                {
                    // green at the hem, violet and gone at the top
                    const float in = static_cast<float>(k) / kSteps;
                    const float low = 900.0f * in * in, high = 900.0f * (in + 0.2f) * (in + 0.2f);
                    const float corners[4][3] = {{ax, alow + low, az},
                                                 {bx, blow + low, bz},
                                                 {bx, blow + high, bz},
                                                 {ax, alow + high, az}};
                    painter.polygon(corners, 4,
                                    EditOverlay::colour(0.25f + 0.40f * in, 1.0f - 0.55f * in,
                                                        0.62f + 0.33f * in,
                                                        0.46f * (1.0f - in) * (1.0f - in) * 0.5f *
                                                            (as + bs) * aurora));
                }
                ax = bx;
                az = bz;
                alow = blow;
                as = bs;
            }
        }
    }
    const ExpeditionCutscene::Beam &beam = v.cutscene.beam();
    if (beam.strength <= 0.0f)
        return;
    painter.inWorld(4.0f);
    glow(painter, beam.at, v.sizeAt(beam.at, 90.0f), beam.strength, 1.0f, 0.84f, 0.50f);
    constexpr int kPieces = 14;
    constexpr float kLong = 1500.0f;
    for (const float way : {0.0f, 3.1415927f})
    {
        const float dx = cosf(beam.heading + way), dz = sinf(beam.heading + way);
        for (int i = 0; i < kPieces; ++i)
            for (const float full : {1.0f, 0.45f}) // (brighter along its middle)
            {
                const auto end = [&](int k, float &d, float &w) {
                    d = kLong * static_cast<float>(k) / kPieces;
                    w = (3.0f + 0.055f * d) * full;
                };
                float a = 0.0f, wa = 0.0f, b = 0.0f, wb = 0.0f;
                end(i, a, wa);
                end(i + 1, b, wb);
                const float fades = 1.0f - static_cast<float>(i) / kPieces;
                const ui::Color light =
                    EditOverlay::colour(1.0f, 0.86f, 0.55f, 0.13f * fades * fades * beam.strength);
                const float down = 0.10f; // (over the clouds, a little down)
                const auto p = [&](float d, float side, float up, float (&out)[3]) {
                    out[0] = beam.at.x + dx * d - dz * side;
                    out[1] = beam.at.y - down * d + up;
                    out[2] = beam.at.z + dz * d + dx * side;
                };
                float flat[4][3], tall[4][3];
                p(a, -wa, 0.0f, flat[0]);
                p(b, -wb, 0.0f, flat[1]);
                p(b, wb, 0.0f, flat[2]);
                p(a, wa, 0.0f, flat[3]);
                p(a, 0.0f, -wa, tall[0]);
                p(b, 0.0f, -wb, tall[1]);
                p(b, 0.0f, wb, tall[2]);
                p(a, 0.0f, wa, tall[3]);
                painter.polygon(flat, 4, light);
                painter.polygon(tall, 4, light);
            }
    }
}

// What the engine lets go, left behind over the rails; and sparks at the
// wheels when they grind.
void JourneyHud::paintSteam(EditOverlay::Painter &painter, const View &v) const
{
    const RailRoute &route = v.game.route();
    const float speed = v.game.speed();
    const int lever = v.game.lever();
    // (in a scene nobody has a hand on the lever: paintScene())
    const bool works = !v.cutscene.playing() && !v.game.coasts() && lever != JourneyGame::Stop;
    const float power = v.game.rushes() ? 1.0f : lever == JourneyGame::Full ? 0.55f : 0.32f;
    constexpr int kPuffs = 48;     // small ones, many: a few big ones are bubbles
    constexpr float kLasts = 1.1f; // seconds
    for (int i = 0; works && i < kPuffs; ++i)
    {
        const float turn = (m_time / 1.1f) + static_cast<float>(i) / kPuffs;
        const float age = turn - floorf(turn);
        const float seed = 12.9f * floorf(turn) + 7.7f * static_cast<float>(i);
        const float a = sinf(seed), b = sinf(1.9f * seed + 1.0f), c = sinf(2.7f * seed + 3.0f);
        const Pnt3f at = route.place(v.game.distance() - speed * age * kLasts).at;
        const float wide = 0.3f + 2.6f * age;
        const Pnt3f puff(at.x + wide * a, at.y + 5.4f + 9.0f * age + wide * 0.6f * b,
                         at.z + wide * c);
        const float p[3] = {puff.x, puff.y, puff.z};
        const float clear =
            smooth(5.0f, 13.0f, std::hypot(puff.x - v.eye.x, puff.y - v.eye.y, puff.z - v.eye.z));
        const float strength = power * clear * smooth(0.0f, 0.06f, age) * (1.0f - age);
        const float grey = 0.74f + 0.14f * b; // (square, as Minecraft's smoke is)
        painter.dot(p, v.sizeAt(puff, 0.3f + 0.5f * age),
                    EditOverlay::colour(grey, grey + 0.03f, grey + 0.07f, 0.8f * strength), false);
    }
    const float grinds = v.game.grinds();
    for (int i = 0; grinds > 0.05f && i < 22; ++i)
    {
        // (each somewhere else every time it comes)
        const float turn = m_time * 3.1f + static_cast<float>(i) * 0.37f;
        const float age = turn - floorf(turn);
        const float seed = 43.7f * floorf(turn) + 17.3f * static_cast<float>(i);
        const float a = sinf(seed), b = sinf(1.7f * seed + 2.0f), c = sinf(2.3f * seed + 4.0f);
        const RailRoute::Place wheel =
            route.place(v.game.distance() - 14.0f * (0.5f + 0.5f * a) - speed * 0.12f * age);
        const float side = b > 0.0f ? 1.3f : -1.3f;
        const Pnt3f at(wheel.at.x - wheel.forward.z * (side + 2.4f * b * age),
                       wheel.at.y + 0.5f + (3.0f + 2.0f * c) * age - 6.0f * age * age,
                       wheel.at.z + wheel.forward.x * (side + 2.4f * b * age));
        glow(painter, at, v.sizeAt(at, 1.1f), grinds * (1.0f - age), 1.0f, 0.62f, 0.22f);
    }
}

namespace
{
// How bright what floats in the air is: by day white, in the evening as the sky.
ui::Color vapour(float hour, float strength)
{
    const float day = smooth(5.4f, 7.6f, hour) * (1.0f - smooth(16.8f, 19.4f, hour));
    const float warm = smooth(16.0f, 17.4f, hour) * (1.0f - smooth(18.6f, 19.6f, hour));
    const float light = 0.34f + 0.62f * day;
    return EditOverlay::colour(light + 0.10f * warm, light, light + 0.03f - 0.08f * warm, strength);
}

// One cloudlet: soft at its edge, as much as two rounds can be.
void cloudlet(EditOverlay::Painter &painter, const JourneyHud::View &v, const Pnt3f &at, float wide,
              float strength)
{
    // (not right before the camera: that would be fog)
    const float off = std::hypot(at.x - v.eye.x, at.y - v.eye.y, at.z - v.eye.z);
    strength *= smooth(3.0f + wide, 9.0f + 2.0f * wide, off);
    if (strength <= 0.004f)
        return;
    const float p[3] = {at.x, at.y, at.z};
    painter.dot(p, v.sizeAt(at, wide), vapour(v.hour, 0.45f * strength), true);
    painter.dot(p, v.sizeAt(at, 0.62f * wide), vapour(v.hour, 0.55f * strength), true);
}

// What an engine lets go: out of its chimney in great white billows that stay
// where they were; while it draws away, low jets at both sides of its wheels.
// `behind`: where its rails are so far behind its front.
template <class Behind>
void billows(EditOverlay::Painter &painter, const JourneyHud::View &v, const Behind &behind,
             float speed, float time)
{
    constexpr int kPuffs = 130;
    const float kLasts = 3.4f - 1.5f * smooth(20.0f, 50.0f, speed);
    constexpr float kChimney = 3.6f, kTop = 7.2f;
    const float works = 0.40f + 0.60f * smooth(2.0f, 14.0f, speed);
    for (int i = 0; i < kPuffs; ++i)
    {
        const float turn = time / kLasts + static_cast<float>(i) / kPuffs;
        const float age = turn - floorf(turn);
        const float seed = 12.9f * floorf(turn) + 7.7f * static_cast<float>(i);
        const float a = sinf(seed), b = sinf(1.9f * seed + 1.0f), c = sinf(2.7f * seed + 3.0f);
        const RailRoute::Place from = behind(kChimney + speed * age * kLasts);
        // (it shoots up, is held by the air, and drifts off with it)
        const float up = 13.0f * (1.0f - (1.0f - age) * (1.0f - age)) * (0.75f + 0.25f * b);
        const float wide = 0.25f + 3.4f * age;
        const Pnt3f at(from.at.x + wide * 0.8f * a + 5.0f * age * age, from.at.y + kTop + up,
                       from.at.z + wide * 0.8f * c + 3.0f * age * age);
        cloudlet(painter, v, at, (0.9f + 3.6f * age) * (1.0f + 0.5f * smooth(20.0f, 50.0f, speed)),
                 works * 0.62f * smooth(0.0f, 0.05f, age) * (1.0f - age) * (1.0f - age));
    }
    const float draws = 1.0f - smooth(16.0f, 34.0f, speed);
    for (int i = 0; draws > 0.01f && i < 44; ++i)
    {
        const float turn = 0.62f * time + static_cast<float>(i) / 44.0f;
        const float age = turn - floorf(turn);
        const float seed = 31.3f * floorf(turn) + 5.3f * static_cast<float>(i);
        const float a = sinf(seed), c = sinf(2.3f * seed + 1.0f);
        const RailRoute::Place wheel = behind(4.0f + 1.5f * a);
        const float side = (i % 2 == 0 ? 1.0f : -1.0f) * (2.1f + 5.0f * age);
        const Pnt3f at(wheel.at.x - wheel.forward.z * side + wheel.forward.x * 2.0f * c * age,
                       wheel.at.y + 1.3f + 1.8f * age + 0.5f * c * age,
                       wheel.at.z + wheel.forward.x * side + wheel.forward.z * 2.0f * c * age);
        cloudlet(painter, v, at, 0.5f + 2.0f * age,
                 0.42f * draws * smooth(0.0f, 0.08f, age) * (1.0f - age));
    }
}
} // namespace

void JourneyHud::paintPuffs(EditOverlay::Painter &painter, const View &v) const
{
    painter.inWorld(1.0f);
    if (v.puffs)
        for (const Puff &puff : *v.puffs)
            if (puff.age > 0.0f)
                cloudlet(painter, v, puff.at, puff.wide * (0.8f + 2.6f * puff.age),
                         0.9f * smooth(0.0f, 0.06f, puff.age) * (1.0f - puff.age));
}

// What makes the pictures of a scene live: the steam of every train there is,
// the smoke over the roofs of the old days, and the dust in the light of the
// great hall.
void JourneyHud::paintScene(EditOverlay::Painter &painter, const View &v) const
{
    if (!v.cutscene.playing())
        return;
    // (in a tunnel it would only be fog)
    const RailRoute &route = v.game.route();
    if (v.cutscene.kind() != ExpeditionCutscene::Kind::Intro || !v.cutscene.underRock())
        billows(
            painter, v,
            [&](float d) { return route.place((std::max)(0.0f, v.game.distance() - d)); },
            v.game.speed(), m_time);
    if (const ExpeditionCutscene::Companion other = v.cutscene.companion(); other.way)
    {
        const std::vector<Pnt3f> &way = *other.way;
        const auto behind = [&](float d) {
            const float at = kept((other.along - d) / ExpeditionCutscene::Companion::kStep, 0.0f,
                                  static_cast<float>(way.size()) - 1.01f);
            const size_t i = static_cast<size_t>(at);
            RailRoute::Place place;
            place.at = mixed(way[i], way[i + 1], at - static_cast<float>(i));
            place.forward =
                Pnt3f(way[i + 1].x - way[i].x, way[i + 1].y - way[i].y, way[i + 1].z - way[i].z);
            place.forward.normalize();
            return place;
        };
        billows(painter, v, behind, other.speed, m_time + 0.7f);
        painter.inWorld(2.0f);
        const Pnt3f lamp = behind(1.7f).at;
        const Pnt3f shines(lamp.x, lamp.y + 4.8f, lamp.z);
        glow(painter, shines,
             (std::max)(0.010f * v.height, (std::min)(0.10f * v.height, v.sizeAt(shines, 9.0f))),
             0.8f * v.shines(), 1.0f, 0.72f, 0.34f);
        painter.inWorld(0.0f);
    }
    if (v.cutscene.kind() != ExpeditionCutscene::Kind::Intro || !v.game.era().intactOldBridges())
        return;
    for (size_t k = 0; v.chimneys && k < v.chimneys->size(); ++k)
    {
        const Pnt3f &top = (*v.chimneys)[k];
        constexpr int kPuffs = 26;
        for (int i = 0; i < kPuffs; ++i)
        {
            const float turn =
                0.11f * m_time + static_cast<float>(i) / kPuffs + 0.37f * static_cast<float>(k);
            const float age = turn - floorf(turn);
            const float seed = 9.7f * floorf(turn) + 3.1f * static_cast<float>(i);
            const Pnt3f at(top.x + 15.0f * age * age + 1.2f * age * sinf(seed), top.y + 24.0f * age,
                           top.z + 9.0f * age * age + 1.2f * age * sinf(1.7f * seed));
            cloudlet(painter, v, at, 1.1f + 4.6f * age,
                     0.40f * smooth(0.0f, 0.08f, age) * (1.0f - age));
        }
    }
    // the dust in the hall, warm where the lamps are
    const RailRoute::Place middle = route.place(v.game.distance());
    if (v.cutscene.time() > 20.0f)
        return;
    for (int i = 0; i < 110; ++i)
    {
        const auto n = static_cast<float>(i);
        const float x = 43.0f * sinf(12.9f * n) + 2.0f * sinf(0.21f * m_time + n);
        const float z = 30.0f * sinf(7.3f * n + 1.0f) + 2.0f * sinf(0.17f * m_time + 2.0f * n);
        const float y = 15.0f + 12.0f * sinf(3.7f * n) + 1.5f * sinf(0.3f * m_time + 3.0f * n);
        const Pnt3f at(middle.at.x + x, middle.at.y + y, middle.at.z + z);
        const float beat = 0.55f + 0.45f * sinf(0.9f * m_time + 5.0f * n);
        const float off = std::hypot(at.x - v.eye.x, at.y - v.eye.y, at.z - v.eye.z);
        const float p[3] = {at.x, at.y, at.z};
        painter.dot(p, (std::min)(0.012f * v.height, v.sizeAt(at, 0.22f)),
                    EditOverlay::colour(1.0f, 0.86f, 0.56f,
                                        0.55f * beat * smooth(4.0f, 14.0f, off) *
                                            (1.0f - smooth(70.0f, 120.0f, off))),
                    true);
    }
}

// It blinks until it is lit, then its beam goes round.
void JourneyHud::paintBeacon(EditOverlay::Painter &painter, const View &v,
                             const JourneyGame::Beacon &beacon) const
{
    const float height = v.height;
    // (over the gallery's fence, in the middle of the glass)
    const Pnt3f lamp(beacon.lamp.x, beacon.lamp.y + 2.5f, beacon.lamp.z);
    const float there = hypotf(lamp.x - v.eye.x, lamp.z - v.eye.z);
    const auto sizeAt = [&](float units) { return height * units / (std::max)(4.0f, there); };
    if (!beacon.lit())
    {
        // (the nearest one the brightest)
        const bool next = &beacon == &v.game.beacon();
        const float blink = powf(0.5f + 0.5f * sinf(m_time * 2.4f + lamp.x), 3.0f);
        const float size = (std::max)(height * (next ? 0.085f : 0.045f), sizeAt(26.0f));
        glow(painter, lamp, size * (0.7f + 0.6f * blink),
             (next ? 1.0f : 0.75f) * (0.35f + 0.65f * blink) + 0.3f * beacon.full, 0.45f, 0.80f,
             1.0f);
        return;
    }
    const float since = beacon.since;
    const float day = smooth(10.0f, 26.0f, since);
    const float strength = smooth(0.0f, 1.2f, since) * (1.0f - 0.55f * day) * v.shines();
    const int pieces = there < 900.0f ? 40 : 12, softs = there < 900.0f ? 7 : 3;
    for (int side = 0; side < 2; ++side)
    {
        const float angle = m_time * 0.55f + 3.14159265f * static_cast<float>(side);
        const Pnt3f to(cosf(angle), -0.05f, sinf(angle));
        for (int i = 0; i < pieces; ++i)
        {
            const float a = 420.0f * static_cast<float>(i) / static_cast<float>(pieces);
            const float b = 420.0f * static_cast<float>(i + 1) / static_cast<float>(pieces);
            const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(pieces);
            // (narrower ones over each other: no hard edge)
            for (int soft = 1; soft <= softs; ++soft)
            {
                const float part = static_cast<float>(soft) / static_cast<float>(softs);
                const float wa = (2.0f + a * 0.06f) * part, wb = (2.0f + b * 0.06f) * part;
                const float corners[4][3] = {
                    {lamp.x + to.x * a, lamp.y + to.y * a + wa, lamp.z + to.z * a},
                    {lamp.x + to.x * b, lamp.y + to.y * b + wb, lamp.z + to.z * b},
                    {lamp.x + to.x * b, lamp.y + to.y * b - wb, lamp.z + to.z * b},
                    {lamp.x + to.x * a, lamp.y + to.y * a - wa, lamp.z + to.z * a}};
                painter.polygon(
                    corners, 4,
                    EditOverlay::colour(0.80f, 0.93f, 1.0f,
                                        0.385f / static_cast<float>(softs) * fade * strength));
            }
        }
    }
    const float burst = 1.0f + 3.0f * (1.0f - smooth(0.0f, 1.6f, since));
    glow(painter, lamp, (std::max)(height * 0.05f, sizeAt(42.0f)) * burst,
         (0.6f + 0.4f * strength) * v.shines(), 0.62f, 0.88f, 1.0f);
}

// The canopy, seven cells across, and its lines down to the shoulders.
void JourneyHud::paintGlider(EditOverlay::Painter &painter, const View &v) const
{
    const float open = v.player.opened();
    if (!v.afoot || open < 0.03f)
        return;
    const Pnt3f feet = v.player.shown(), &velocity = v.player.velocity();
    const float heading = v.player.speed() > 1.0f ? atan2f(velocity.z, velocity.x) : v.gaze;
    const float cx = cosf(heading), cz = sinf(heading), lean = 0.5f * v.player.lean();
    // ahead, to the right, and up from the shoulders, leaning into the turn
    const auto at = [&](float ahead, float right, float up) {
        const float r = right * cosf(lean) + up * sinf(lean);
        const float u = up * cosf(lean) - right * sinf(lean);
        return Pnt3f(feet.x + cx * ahead - cz * r, feet.y + 3.2f + u, feet.z + cz * ahead + cx * r);
    };
    constexpr int kCells = 7;
    const float day = 0.45f + 0.5f * smooth(5.4f, 7.4f, v.game.hour());
    const auto rib = [&](int i, float ahead) {
        const float a = (static_cast<float>(i) / kCells - 0.5f) * 2.0f; // -1 to 1
        return at(ahead * (1.0f - 0.25f * a * a), 8.2f * a * open, 7.2f - 2.6f * a * a);
    };
    painter.inWorld(0.0f);
    for (int i = 0; i < kCells; ++i)
    {
        const Pnt3f all[4] = {rib(i, 2.6f), rib(i + 1, 2.6f), rib(i + 1, -2.2f), rib(i, -2.2f)};
        float corners[4][3];
        for (int k = 0; k < 4; ++k)
        {
            corners[k][0] = all[k].x;
            corners[k][1] = all[k].y;
            corners[k][2] = all[k].z;
        }
        const bool warm = i % 2 == 0;
        painter.polygon(corners, 4,
                        EditOverlay::colour((warm ? 0.93f : 0.97f) * day,
                                            (warm ? 0.42f : 0.90f) * day,
                                            (warm ? 0.22f : 0.76f) * day, 0.97f));
    }
    for (int i = 0; i <= kCells; i += i == 0 || i == 5 ? 2 : 3)
        for (float ahead : {2.6f, -2.2f})
        {
            const Pnt3f top = rib(i, ahead), hand = at(0.3f, i * 2 < kCells ? -1.1f : 1.1f, 2.9f);
            const float a[3] = {top.x, top.y, top.z}, b[3] = {hand.x, hand.y, hand.z};
            painter.line(a, b, 1.0f, EditOverlay::colour(0.16f, 0.14f, 0.13f, 0.7f));
        }
    painter.onTop();
}

// Motes that go up where the air does.
void JourneyHud::paintThermals(EditOverlay::Painter &painter, const View &v) const
{
    // (without the gear for it they do not lift)
    if (v.mode != JourneyMode::Foot || !v.thermals ||
        (v.game.expedition() && !v.game.abilities().thermals))
        return;
    constexpr float kSeen = 700.0f;
    constexpr int kMotes = 70;
    painter.inWorld(0.0f);
    for (const PlayerController::Thermal &warm : *v.thermals)
    {
        const float there = hypotf(warm.x - v.eye.x, warm.z - v.eye.z);
        if (there > kSeen)
            continue;
        const float foot = Archipelago::bareGround(warm.x, warm.z);
        for (int i = 0; i < kMotes; ++i)
        {
            const float seed = 2.399963f * static_cast<float>(i);
            const float turn = m_time * warm.strength / (warm.top - foot) + 0.618034f * i;
            const float up = turn - floorf(turn);
            const float round = seed + 0.5f * m_time * (i % 2 == 0 ? 0.3f : 0.2f);
            const float off = warm.radius * 0.8f * sqrtf((static_cast<float>(i) + 0.5f) / kMotes);
            const Pnt3f at(warm.x + off * cosf(round), foot + up * (warm.top - foot),
                           warm.z + off * sinf(round));
            const float p[3] = {at.x, at.y, at.z};
            painter.dot(p, (std::max)(2.0f, v.sizeAt(at, 0.55f)),
                        EditOverlay::colour(1.0f, 0.93f, 0.80f,
                                            0.5f * sinf(3.1415927f * up) *
                                                (1.0f - smooth(0.6f * kSeen, kSeen, there))),
                        false);
        }
    }
    painter.onTop();
}

// Where the drone's signal ends: a faint line on the ground, and near it a
// curtain that shows more the closer the drone is.
void JourneyHud::paintSignal(EditOverlay::Painter &painter, const View &v) const
{
    if (v.mode != JourneyMode::Drone || !v.edge)
        return;
    const Pnt3f &at = v.drone.at();
    painter.inWorld(1.0f);
    for (const DroneBuilder::Stroke &stroke : *v.edge)
    {
        const float there = hypotf(0.5f * (stroke.a.x + stroke.b.x) - at.x,
                                   0.5f * (stroke.a.z + stroke.b.z) - at.z);
        const float line = 0.55f * (1.0f - smooth(120.0f, 260.0f, there));
        const float a[3] = {stroke.a.x, stroke.a.y, stroke.a.z};
        const float b[3] = {stroke.b.x, stroke.b.y, stroke.b.z};
        painter.line(a, b, 2.0f, EditOverlay::colour(0.50f, 0.86f, 1.0f, line));
        const float near = 1.0f - smooth(20.0f, 75.0f, there);
        if (near <= 0.0f)
            continue;
        constexpr int kRows = 5;
        for (int row = 0; row < kRows; ++row)
        {
            const float high = (std::max)(24.0f, at.y - stroke.a.y + 26.0f);
            const float low = high * static_cast<float>(row) / kRows;
            const float top = high * static_cast<float>(row + 1) / kRows;
            const float corners[4][3] = {{a[0], a[1] + low, a[2]},
                                         {b[0], b[1] + low, b[2]},
                                         {b[0], b[1] + top, b[2]},
                                         {a[0], a[1] + top, a[2]}};
            const float fades = 1.0f - static_cast<float>(row) / kRows;
            painter.polygon(corners, 4,
                            EditOverlay::colour(0.50f, 0.86f, 1.0f, 0.16f * near * fades));
        }
    }
    painter.onTop();
}

//************************************************************************
//
// * What is written
//========================================================================
std::string JourneyHud::help(const View &v)
{
    using Step = JourneyGame::Step;
    if (v.mode == JourneyMode::Look)
        return std::string();
    if (v.watch)
        return "[Wheel]  Turn the watch's hand";
    if (v.mode == JourneyMode::Foot)
    {
        if (v.planting)
            return !v.over.none() && !(v.over == v.from)
                       ? (v.from.none() ? "Rails go on from here" : "Joins the rails there")
                   : v.from.none() ? (v.unfit ? v.unfit : "An anchor there")
                                   : "Rails to there";
        if (!v.hands.empty())
            return v.hands;
        if (v.player.mode() == PlayerController::Mode::Swim)
            return v.player.diving()
                       ? "[Space]  Up      [Shift]  Down      Hold [R]  Back to the rails"
                       : "[Shift]  Dive      Hold [R]  Back to the nearest rails";
        if (v.player.mode() == PlayerController::Mode::Air && v.player.altitude() > 5.0f)
            return "[Space]  Open the paraglider";
        if (v.byRails && !v.player.gliding())
            return "[E]  Board the train";
        if (v.guide && v.onFootFor < 90.0f && v.player.mode() == PlayerController::Mode::Ground)
            return "Follow the light: run, [Space] and [Space] again to glide";
        return std::string();
    }
    if (v.mode == JourneyMode::Drone)
    {
        if (v.from.none())
            return v.over.none() ? "Point at rails and [Left click]: build on from there"
                                 : "[Left click]  Build on from here";
        if (v.byHand > 12)
            return std::string();
        if (!v.over.none() && !(v.over == v.from))
            return "[Left click]  Join the rails there";
        if (v.over == v.from)
            return "Point at where the rails should go";
        return "[Left click]  Rails to right there";
    }
    switch (v.game.step())
    {
    case Step::Start:
        if (v.game.expedition())
            return v.guide ? "[W]  Drive on      [P]  Auto Ride      [E]  Step off"
                           : "[W]  Start the train      [P]  Auto Ride";
        return "The great lamps have gone dark.  [W]  Start the train";
    case Step::Lay:
        return "[Left click] Build and ride   Hold to keep building   [Tab] Drone";
    case Step::Turn:
        return "The end of the line.  [R]  Turn the train round";
    case Step::Faster: // (on an expedition a great lamp wakes with its town)
        return v.game.expedition() ? std::string() : "It wants more light.  Faster is brighter";
    default: // (a fork has its own arrows; where the rails end the train just stands)
        return std::string();
    }
}

// What the keys do while one builds or looks round. Those of the train and of
// who walks are in the pause menu, and not over the picture.
std::string JourneyHud::keysLine(const View &v)
{
    switch (v.mode)
    {
    case JourneyMode::Drone:
        return v.from.none() ? "Ctrl+Z: undo   Space Shift: up, down   Tab: back"
                             : "Right: let go of it, take it away   Ctrl+Z: undo   Tab: back";
    case JourneyMode::Look:
        return "W A S D   E Q: up, down   Wheel: speed   M: map   G: back";
    case JourneyMode::Foot:
        if (v.planting)
            return "Let go of F: set it    Right: rather not    Wheel: height";
        break;
    case JourneyMode::Ride:
        break;
    }
    return std::string();
}

// What it came to, across the upper middle.
void JourneyHud::layOutBanner(ui::Gui &gui) const
{
    const float at = m_time - m_titleAt;
    const float strength =
        smooth(0.0f, 0.4f, at) * (1.0f - smooth(kBannerSeconds - 1.0f, kBannerSeconds, at));
    if (strength <= 0.0f)
        return;
    const int cx = gui.width() / 2, y = gui.height() / 4;
    const std::vector<std::string> title = wrapped(m_title, gui.width() - 24),
                                   under = wrapped(m_under, gui.width() - 24);
    int wide = 0;
    for (const std::string &line : title)
        wide = (std::max)(wide, ui::PixelFont::textWidth(line) + 40);
    for (const std::string &line : under)
        wide = (std::max)(wide, ui::PixelFont::textWidth(line) + 20);
    wide = (std::min)(wide, gui.width());
    const int high = 16 + kLine * static_cast<int>(title.size() + under.size());
    const int open = static_cast<int>(static_cast<float>(wide) * smooth(0.0f, 0.25f, at));
    gui.fill({cx - open / 2, y - 9, open, high}, {0, 0, 0, alpha(0.5f * strength)});
    gui.fill({cx - open / 2, y - 9, open, 1}, {255, 214, 120, alpha(strength)});
    gui.fill({cx - open / 2, y - 10 + high, open, 1}, {255, 214, 120, alpha(strength)});
    int row = y;
    for (const std::string &line : title)
    {
        gui.text(cx, row, line, {255, 236, 190, alpha(strength)}, ui::Align::Center);
        row += kLine;
    }
    row += 3;
    for (const std::string &line : under)
    {
        gui.text(cx, row, line, {220, 226, 235, alpha(strength)}, ui::Align::Center);
        row += kLine;
    }
}

// Something for the album: it slides in at the right.
void JourneyHud::layOutCard(ui::Gui &gui) const
{
    if (m_cards.empty())
        return;
    const float at = m_time - m_cardAt;
    const float in =
        smooth(0.0f, 0.35f, at) * (1.0f - smooth(kCardSeconds - 0.5f, kCardSeconds, at));
    const auto &[title, under] = m_cards.front();
    const int most = gui.width() - 24;
    const std::string one = wrapped(title, most).front(), two = wrapped(under, most).front();
    const int wide = (std::max)(ui::PixelFont::textWidth(one), ui::PixelFont::textWidth(two)) + 16;
    const int x = gui.width() - static_cast<int>(static_cast<float>(wide + 4) * in);
    const int y = gui.height() / 2 + 30;
    gui.fill({x, y, wide, 30}, {238, 224, 192, alpha(0.92f * in)});
    gui.fill({x, y, 3, 30}, {196, 96, 62, alpha(in)});
    for (int k = 0; k < 5; ++k) // (its punched edge)
        gui.fill({x + 4, y + 2 + 6 * k, 1, 3}, {150, 128, 96, alpha(0.6f * in)});
    gui.text(x + 10, y + 5, one, {84, 58, 38, alpha(in)});
    gui.text(x + 10, y + 17, two, {140, 104, 74, alpha(in)});
}

// Dark edges, as a film has them; the game's name and now and then a line; and
// how far a key that is held has skipped it.
void JourneyHud::layOutCutscene(ui::Gui &gui, const View &v) const
{
    const int cx = gui.width() / 2;
    const int bar = gui.height() * 11 / 100;
    if (const int high = static_cast<int>(lroundf(static_cast<float>(bar) * v.bars)); high > 0)
    {
        gui.fill({0, 0, gui.width(), high}, {0, 0, 0, 255});
        gui.fill({0, gui.height() - high, gui.width(), high}, {0, 0, 0, 255});
    }
    float strength = 0.0f;
    if (const char *const line = v.cutscene.subtitle(strength); line && strength > 0.0f)
        gui.text(cx, gui.height() - bar - 18, line, {244, 238, 224, alpha(0.92f * strength)},
                 ui::Align::Center);
    if (const float title = v.cutscene.title(); title > 0.0f)
    {
        const int y = gui.height() / 3;
        const std::string name = "S T A R F I R E   R A I L W A Y";
        const int wide = ui::PixelFont::textWidth(name) + 24;
        gui.text(cx, y, name, {255, 240, 208, alpha(title)}, ui::Align::Center);
        gui.fill({cx - wide / 2, y + 14, wide, 1}, {255, 190, 100, alpha(0.7f * title)});
        gui.text(cx, y + 20, "a world that was once connected",
                 {214, 220, 230, alpha(0.85f * title)}, ui::Align::Center);
    }
    const bool can = v.cutscene.playing() || v.cutscene.watching() > 0.0f;
    const float held = (std::min)(1.0f, v.cutscene.held());
    const bool first = v.cutscene.kind() == ExpeditionCutscene::Kind::Intro &&
                       v.cutscene.time() > 1.0f && v.cutscene.time() < 9.0f;
    const bool boarding = v.game.meeting() && !v.cutscene.playing() && v.mode == JourneyMode::Ride;
    if ((!can && !boarding) || (held <= 0.0f && !first && !boarding))
        return;
    constexpr int kWide = 60;
    const int y = gui.height() - 14;
    if (boarding)
    {
        char text[80];
        snprintf(text, sizeof(text), "Boarding  %ds   Hold [Space] to skip",
                 static_cast<int>(ceilf(JourneyGame::kMet - v.game.reunitingFor())));
        strip(gui, y - 10, text, ui::kYellow);
    }
    else
        gui.text(gui.width() - 6, y - 10, "Hold [Space]  Skip",
                 {230, 230, 230, held > 0.0f ? alpha(0.9f) : alpha(0.45f)}, ui::Align::Right);
    if (held > 0.0f)
    {
        gui.fill({gui.width() - 7 - kWide, y + 1, kWide + 2, 5}, {0, 0, 0, 150});
        gui.fill({gui.width() - 6 - kWide, y + 2, static_cast<int>(kWide * held), 3},
                 {255, 214, 120, 255});
    }
}

// Where the great lamps are, and what may be found nearby: for a while after
// the train has whistled. How far off, only for tests and with F3.
void JourneyHud::layOutMarks(ui::Gui &gui, const View &v, const ui::Rect &card) const
{
    if (!v.camera)
        return;
    std::vector<ui::Vertex> none;
    const EditOverlay::Painter eye(*v.camera, none);
    const auto scale = static_cast<float>(gui.scale());
    const auto place = [&](const Pnt3f &at, int &x, int &y) {
        const float p[3] = {at.x, at.y, at.z};
        float px = 0.0f, py = 0.0f;
        if (!eye.toScreen(p, px, py) || !eye.inWindow(px, py))
            return false;
        x = static_cast<int>(px / scale);
        // (under the line of help and the great lamp's meter, and not where the
        // banner stands)
        const int aside = abs(x - gui.width() / 2);
        const bool meter = aside < 90 && v.game.landmark() > 0.0f && !v.game.lit();
        y = (std::max)(meter ? 86 : 62, static_cast<int>(py / scale));
        // (nor under the card of the first steps, however long its name)
        if (card.w > 0 && (meter || x < card.x + card.w + 50))
            y = (std::max)(y, card.y + card.h + (meter ? 60 : 34));
        const int banner = gui.height() / 4;
        return !(m_time - m_titleAt < kBannerSeconds && aside < 110 && y > banner - 16 &&
                 y < banner + 64);
    };
    int x = 0, y = 0;
    const float whistled = v.game.sinceWhistle();
    const bool measured = v.measured;
    const float seen =
        measured || v.mode == JourneyMode::Drone
            ? 1.0f
            : smooth(0.3f, 0.9f, whistled) *
                  (1.0f - smooth(JourneyGame::kEcho - 1.5f, JourneyGame::kEcho, whistled));
    const ui::Color blue{190, 228, 255, alpha(0.9f * seen)};
    char text[96];
    // over its place, but whole, however near the edge that is
    const auto label = [&gui](int at, int top, const std::string &words, const ui::Color &color) {
        const int half = ui::PixelFont::textWidth(words) / 2 + 3;
        gui.text((std::min)(gui.width() - half, (std::max)(half, at)), top, words, color,
                 ui::Align::Center);
    };
    for (const JourneyGame::Beacon &beacon : v.game.beacons())
    {
        if (seen <= 0.0f)
            break;
        const Pnt3f &lamp = beacon.lamp;
        const bool next = &beacon == &v.game.beacon();
        const float away = hypotf(lamp.x - v.eye.x, lamp.z - v.eye.z);
        if (beacon.lit() || away < JourneyGame::kPour)
            continue;
        snprintf(text, sizeof(text), "%d m", static_cast<int>(away));
        if (place(lamp, x, y))
        {
            if (v.game.visited(beacon.isle) || next || !measured)
                label(x, y - 30, v.game.visited(beacon.isle) ? beacon.name : "?", blue);
            if (measured)
                label(x, y - 20, text, blue);
        }
        else if (next &&
                 (v.mode == JourneyMode::Drone || away > 220.0f)) // (nearer it is only too high)
        {
            // left or right of where it looks
            const float side = (lamp.z - v.eye.z) * v.forward.x - (lamp.x - v.eye.x) * v.forward.z;
            const std::string what = measured                      ? text
                                     : v.game.visited(beacon.isle) ? beacon.name
                                                                   : "?";
            if (side < 0.0f)
                gui.text(6, gui.height() / 2, "< " + what, blue);
            else
                gui.text(gui.width() - 6, gui.height() / 2, what + " >", blue, ui::Align::Right);
        }
    }
    // (under the glass one sees twice as far, and what lies hidden as well)
    const float sees = v.domed ? 2.0f * kSeesPlaces : kSeesPlaces;
    if (v.domed && v.game.works().any())
        for (int i = 0; i < Expedition::RELICS; ++i)
        {
            const Pnt3f at = Expedition::relicPlace(i).at;
            const float away = hypotf(at.x - v.eye.x, at.z - v.eye.z);
            if (away > sees || v.game.progress().album.took(i) ||
                !place(at + Pnt3f(0.0f, 6.0f, 0.0f), x, y))
                continue;
            const ui::Color gold{255, 206, 96, alpha(1.0f - smooth(0.75f * sees, sees, away))};
            snprintf(text, sizeof(text), "%d m", static_cast<int>(away));
            label(x, y - 26, "Something hidden", gold);
            label(x, y - 16, text, gold);
        }
    for (const JourneyGame::Find &find : v.game.finds())
    {
        if (!place(find.mark, x, y))
            continue;
        const float away = hypotf(find.at.x - v.eye.x, find.at.z - v.eye.z);
        if (find.since < 0.0f && away < sees)
            gui.text(x, y - 16, "?",
                     {255, 228, 160, alpha(1.0f - smooth(0.75f * sees, sees, away))},
                     ui::Align::Center);
        else if (find.since > kBannerSeconds - 0.6f && find.since < 9.0f)
            label(x, y - 16, find.name,
                  {255, 236, 190, alpha(1.0f - smooth(7.0f, 9.0f, find.since))});
    }
}

// The keys over the fork's arrows.
void JourneyHud::layOutForks(ui::Gui &gui, const View &v) const
{
    if (!v.camera || v.mode != JourneyMode::Ride || v.game.fork() < 0.0f)
        return;
    std::vector<ui::Vertex> none;
    const EditOverlay::Painter eye(*v.camera, none);
    const RailRoute::Fork &fork = v.game.route().fork();
    const auto scale = static_cast<float>(gui.scale());
    const int last = static_cast<int>(fork.ways.size()) - 1;
    for (int way = 0; way <= last; way += (std::max)(1, last))
    {
        const RailNetwork::Port &port = fork.ways[static_cast<size_t>(way)];
        const RailNetwork::Edge *const edge = v.game.net().edge(port.edge);
        if (!edge)
            continue;
        const float s = (std::min)(55.0f, edge->length());
        const Pnt3f over = edge->along(port.atB ? edge->length() - s : s).at;
        const float p[3] = {over.x, over.y + 9.0f, over.z};
        float x = 0.0f, y = 0.0f;
        if (!eye.toScreen(p, x, y))
            continue;
        // (apart, however far off they still are)
        const int side = static_cast<int>(x / scale) + (way == 0 ? -14 : 14);
        const int top = static_cast<int>(y / scale) - 8;
        gui.fill({side - 9, top - 4, 18, 16}, {0, 0, 0, 130});
        gui.text(side, top, way == 0 ? "A" : "D", fork.chosen == way ? ui::kYellow : ui::kWhite,
                 ui::Align::Center);
    }
}

// The whole of it, as far as it is known: M.
void JourneyHud::layOutMap(ui::Gui &gui, const View &v) const
{
    const int unit = (std::max)(1, (gui.height() - 44) / kMapCells), side = kMapCells * unit;
    const int x0 = (gui.width() - side) / 2, y0 = (gui.height() - side) / 2 + 4;
    gui.fill({x0 - 4, y0 - 16, side + 8, side + 20}, {58, 46, 34, 240});
    gui.fill({x0 - 2, y0 - 2, side + 4, side + 4}, {24, 30, 40, 255});
    char text[96];
    snprintf(text, sizeof(text), "The Archipelago      %d%% awake",
             static_cast<int>(100.0f * v.game.map().share(-1)));
    gui.text(gui.width() / 2, y0 - 12, text, {255, 236, 190, 255}, ui::Align::Center);
    // the land, in its colours where it is awake
    static constexpr unsigned char kLand[Realm::REGIONS][3] = {
        {126, 184, 84},  {176, 170, 104}, {92, 140, 96},  {216, 128, 72},
        {104, 176, 104}, {70, 128, 148},  {206, 222, 236}};
    for (int row = 0; row < kMapCells; ++row)
    {
        const float z = JourneyWake::kZ + mapPlace(row);
        ui::Color last{0, 0, 0, 0};
        int from = 0;
        for (int column = 0; column <= kMapCells; ++column)
        {
            ui::Color now{0, 0, 0, 0};
            if (column < kMapCells)
            {
                const Cell &cell = m_shape[static_cast<size_t>(row * kMapCells + column)];
                const float awake =
                    floorf(v.game.map().at(JourneyWake::kX + mapPlace(column), z) * 4.0f + 0.5f) /
                    4.0f;
                if (cell.isle == 0)
                {
                    if (awake > 0.0f)
                        now = {static_cast<unsigned char>(24.0f + 26.0f * awake),
                               static_cast<unsigned char>(30.0f + 74.0f * awake),
                               static_cast<unsigned char>(40.0f + 100.0f * awake), 255};
                }
                else
                {
                    // (how high it is shows only once someone was there)
                    const bool known = v.game.visited(cell.isle);
                    const float light = 0.72f + 0.034f * static_cast<float>(cell.shade);
                    const float grey = known ? 74.0f * light : 50.0f;
                    unsigned char mixedWith[3];
                    for (int k = 0; k < 3; ++k)
                        mixedWith[k] = static_cast<unsigned char>(
                            (std::min)(255.0f,
                                       grey + (static_cast<float>(kLand[cell.isle - 1][k]) * light -
                                               grey) *
                                                  awake));
                    now = {mixedWith[0], mixedWith[1], mixedWith[2], 255};
                }
            }
            if (now.r == last.r && now.g == last.g && now.b == last.b && now.a == last.a &&
                column < kMapCells)
                continue;
            if (last.a > 0)
                gui.fill({x0 + from * unit, y0 + row * unit, (column - from) * unit, unit}, last);
            last = now;
            from = column;
        }
    }
    const auto across = [&](float place, float middle) {
        return static_cast<int>(((place - middle) / JourneyWake::kSpan + 0.5f) *
                                static_cast<float>(side));
    };
    const auto at = [&](const Pnt3f &p, int &x, int &y) {
        x = x0 + across(p.x, JourneyWake::kX);
        y = y0 + across(p.z, JourneyWake::kZ);
    };
    int x = 0, y = 0;
    // the rails: those the train cannot get to are grey
    const float step = JourneyWake::kSpan / static_cast<float>(side);
    const RailNetwork &net = v.game.net();
    const std::vector<bool> connected = net.connected();
    for (const RailNetwork::Edge &edge : net.edges())
    {
        bool there = false;
        for (size_t i = 0; i < connected.size(); ++i)
            there = there || (connected[i] && net.anchors()[i].id == edge.a);
        const float length = edge.length();
        for (float d = 0.0f; d < length; d += step)
        {
            at(edge.along(d).at, x, y);
            gui.fill({x, y, 1, 1},
                     there ? ui::Color{250, 214, 130, 255} : ui::Color{130, 136, 146, 255});
        }
    }
    // the old era's stations
    for (const RealmRails::Station &station : RealmRails::stations())
    {
        const RealmRails::Point p =
            RealmRails::at(RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
        at(Pnt3f(p.x, p.y, p.z), x, y);
        gui.fill({x - 1, y - 1, 3, 3}, {58, 40, 22, 255});
        gui.fill({x, y, 1, 1}, {255, 250, 230, 255});
    }
    for (const JourneyGame::Find &find : v.game.finds())
    {
        at(find.at, x, y);
        if (find.since >= 0.0f)
            gui.fill({x - 1, y - 1, 3, 3}, {255, 236, 150, 255});
        else if (v.game.visited(find.isle))
            gui.text(x + 1, y - 3, "?", {255, 228, 160, 220}, ui::Align::Center);
    }
    for (const JourneyGame::Beacon &beacon : v.game.beacons())
    {
        at(beacon.lamp, x, y);
        const bool on = beacon.lit() || sinf(m_time * 5.0f) > -0.3f;
        gui.fill({x - 2, y - 2, 5, 5}, {0, 0, 0, 160});
        if (on)
            gui.fill({x - 1, y - 1, 3, 3},
                     beacon.lit() ? ui::Color{255, 255, 255, 255} : ui::Color{120, 200, 255, 255});
    }
    // the way it goes from here, and the forks
    const RailRoute &route = v.game.route();
    for (float d = v.game.distance(); d < route.length(); d += step)
    {
        at(route.place(d).at, x, y);
        gui.fill({x, y, 2, 2}, {255, 120, 50, 255});
    }
    for (const RailNetwork::Anchor &anchor : net.anchors())
        if (net.ports(anchor.id).size() > 2)
        {
            at(anchor.at, x, y);
            gui.fill({x - 1, y - 1, 3, 3}, {60, 30, 10, 255});
            gui.fill({x, y, 1, 1}, {255, 150, 60, 255});
        }
    // who waits, and what is awake again
    for (const JourneyGame::Station &stop : v.game.stations())
        if (v.game.travelersEnabled() && stop.traveler >= 0 &&
            !v.game.progress().blueprints.aboard(stop.traveler) && v.game.visited(stop.region + 1))
        {
            at(stop.at, x, y);
            gui.fill({x - 1, y - 1, 3, 3}, sinf(m_time * 3.0f) > -0.3f
                                               ? ui::Color{255, 190, 80, 255}
                                               : ui::Color{120, 84, 40, 255});
        }
    // Route strokes used to cross the names. Reserve a row for each overlapping label.
    ui::Rect labels[Realm::REGIONS]{};
    for (int region = 0; region < Realm::REGIONS; ++region)
    {
        Pnt3f middle;
        Realm::middleOf(region, middle.x, middle.z);
        at(middle, x, y);
        const bool known = v.game.visited(region + 1);
        const char *name = known ? Realm::nameOf(region) : "???";
        const int width = ui::PixelFont::textWidth(name) + 6;
        x = std::clamp(x - width / 2, x0, x0 + side - width);
        for (int row = 0; row <= region; ++row)
        {
            const int top = y - 2 + row * 13;
            const auto overlaps = [&](const ui::Rect &r) {
                return x < r.x + r.w && x + width > r.x && top < r.y + r.h && top + 12 > r.y;
            };
            if (std::none_of(labels, labels + region, overlaps))
            {
                labels[region] = {x, top, width, 12};
                gui.fill(labels[region], {12, 18, 26, 175});
                gui.text(x + 3, top + 2, name, known ? ui::kWhite : ui::Color{170, 176, 186, 255});
                break;
            }
        }
    }
    if (v.mode != JourneyMode::Ride) // where one is, or looks from
    {
        at(v.eye, x, y);
        gui.fill({x - 2, y - 2, 5, 5}, {0, 30, 40, 255});
        gui.fill({x - 1, y - 1, 3, 3}, {120, 230, 255, 255});
    }
    // What is worked by hand, once it was seen: red while it keeps the train
    // from going on. And the cars that wait.
    const HandWorks &works = v.game.works();
    for (int work = 0; work < WorkPlaces::OBSTACLES && works.any(); ++work)
        if (works.seen(work))
        {
            const WorkPlaces::Point &p = WorkPlaces::control(work).at;
            at(Pnt3f(p.x, p.y, p.z), x, y);
            const bool open = works.open(work);
            gui.fill({x - 3, y - 3, 7, 7}, {20, 14, 12, 255});
            gui.fill({x - 2, y - 2, 5, 5},
                     open ? ui::Color{96, 214, 120, 255} : ui::Color{236, 74, 56, 255});
            gui.fill({x, y - 1, 1, open ? 3 : 2}, ui::kWhite);
        }
    for (int yard = 0; yard < WorkPlaces::YARDS; ++yard)
        if (const int kind = works.standing(yard);
            kind >= 0 && works.seen(WorkPlaces::GLIMMER_CAR + kind))
        {
            const WorkPlaces::Point p = WorkPlaces::onSpur(yard, works.car(kind).along);
            at(Pnt3f(p.x, p.y, p.z), x, y);
            gui.fill({x - 4, y - 2, 9, 5}, {20, 14, 12, 255});
            gui.fill({x - 3, y - 1, 7, 2}, {92, 150, 255, 255});
            gui.fill({x - 2, y + 1, 2, 1}, ui::kWhite);
            gui.fill({x + 1, y + 1, 2, 1}, ui::kWhite);
        }
    // the train
    at(v.game.front().at, x, y);
    gui.fill({x - 2, y - 2, 5, 5}, {40, 0, 0, 255});
    gui.fill({x - 1, y - 1, 3, 3}, {255, 90, 60, 255});
    // how much there is still to find: here, not over the picture
    const int lamps = v.game.beaconsLit(), allLamps = static_cast<int>(v.game.beacons().size());
    const int places = v.game.found(), allPlaces = static_cast<int>(v.game.finds().size());
    if (v.game.expedition())
        snprintf(text, sizeof(text), "Places %d / %d      Tickets %d / %d", places, allPlaces,
                 v.game.progress().album.count(), static_cast<int>(Expedition::tickets().size()));
    else
        snprintf(text, sizeof(text), "Lamps %d / %d      Places %d / %d", lamps, allLamps, places,
                 allPlaces);
    gui.text(gui.width() / 2, y0 + side + 5, text, {236, 230, 214, 230}, ui::Align::Center);
    if (gui.height() - 12 >= y0 + side + 15) // (where there is a line left)
        gui.text(gui.width() / 2, gui.height() - 12, "[M] Close   Red: train   Orange: route",
                 ui::kWhite, ui::Align::Center);
}

// How to build, small in the corner, while one does.
// The card of the first steps, in the corner under what Esc does: dark, small
// and see-through, over nothing one looks at.
ui::Rect JourneyHud::layOutLesson(ui::Gui &gui, const View &v) const
{
    constexpr int kTop = 14;
    const float strength = v.lesson ? v.lesson->strength() : 0.0f;
    if (strength <= 0.0f)
        return {};
    struct Card
    {
        const char *title;
        const char *lines[2];
    };
    constexpr Card kCards[JourneyTutorial::Done] = {
        {"Drive the Train", {"[W] [S]  Throttle: R, 0, 1 to 4", "[X]  Brake      [V]  Camera"}},
        {"Explore & Glide",
         {"[E]  Step off      [W A S D]  Walk", "[Space]  Jump, in the air: paraglider"}},
        {"Build & Repair",
         {"[Tab] or [B]  Engineering Drone", "[Left click]  Lay   [Right click]  Remove"}},
        {"World & Dive",
         {"[M]  Map      [F9]  Event Test Mode", "In water: [Shift] Dive   [Space] Rise"}},
        {"Work by Hand",
         {"A red signal: walk to the lantern", "[E]  Hold: levers, wheels, points"}}};
    const int step = v.lesson->shown();
    const Card &card = kCards[step];
    // (on foot B throws a stone)
    const char *const first = step == JourneyTutorial::Build && v.afoot
                                  ? "[Tab]  Engineering Drone, or hold [F]"
                                  : card.lines[0];
    constexpr const char *kHide = "[Enter] hide";
    const int wide =
        (std::max)({ui::PixelFont::textWidth(first), ui::PixelFont::textWidth(card.lines[1]),
                    ui::PixelFont::textWidth(card.title) + 24 + ui::PixelFont::textWidth(kHide)}) +
        18;
    constexpr int kHigh = 42;
    const ui::Color dark{10, 14, 20, alpha(0.62f * strength)};
    // (its corners rounded, as far as square pixels can be)
    gui.fill({4, kTop, wide - 4, 1}, dark);
    gui.fill({3, kTop + 1, wide - 2, 1}, dark);
    gui.fill({2, kTop + 2, wide, kHigh - 4}, dark);
    gui.fill({3, kTop + kHigh - 2, wide - 2, 1}, dark);
    gui.fill({4, kTop + kHigh - 1, wide - 4, 1}, dark);
    gui.fill({2, kTop + 3, 2, kHigh - 6}, {255, 196, 92, alpha(0.9f * strength)});
    gui.text(10, kTop + 5, card.title, {255, 226, 160, alpha(strength)});
    gui.text(wide - 4, kTop + 5, kHide, {200, 206, 214, alpha(0.55f * strength)}, ui::Align::Right);
    gui.text(10, kTop + 17, first, {236, 240, 246, alpha(0.95f * strength)});
    gui.text(10, kTop + 28, card.lines[1], {236, 240, 246, alpha(0.95f * strength)});
    // how far one is
    for (int i = 0; i < JourneyTutorial::Done; ++i)
        gui.fill({10 + 9 * i, kTop + kHigh - 3, 7, 1},
                 i <= step ? ui::Color{255, 196, 92, alpha(0.9f * strength)}
                           : ui::Color{200, 206, 214, alpha(0.3f * strength)});
    return {2, kTop, wide, kHigh};
}

void JourneyHud::layOutBuilding(ui::Gui &gui, const View &v, int y) const
{
    for (const std::string &text : {help(v), keysLine(v)})
        for (const std::string &line : wrapped(text, gui.width() - 12))
        {
            if (line.empty())
                continue;
            gui.text(2, y, line, {225, 232, 240, 170});
            y += kLine;
        }
}

// How long and how high the new rails are, and what is wrong with them: only
// while one builds. On foot a faint cross, to throw at.
void JourneyHud::layOutParts(ui::Gui &gui, const View &v) const
{
    const int cx = gui.width() / 2, bottom = gui.height();
    if (!v.chooses && v.mode != JourneyMode::Foot)
        return;
    const unsigned char seen = v.chooses ? 200 : 80;
    gui.fill({cx - 3, bottom / 2, 7, 1}, {255, 255, 255, seen});
    gui.fill({cx, bottom / 2 - 3, 1, 7}, {255, 255, 255, seen});
    if (!v.chooses)
        return;
    char text[96];
    if (v.plan.why && !v.nowhere)
        block(gui, bottom / 2 + 12, v.plan.why, {240, 150, 135, 255});
    else if (v.plan.ok())
    {
        const ui::Color warm{250, 214, 140, 230};
        snprintf(text, sizeof(text), "%d m%s%s", static_cast<int>(lroundf(v.plan.length)),
                 v.plan.steep() ? "   steep" : "", !v.plan.to.none() ? "   joins" : "");
        gui.text(cx, bottom / 2 + 12, text, v.plan.steep() ? warm : ui::Color{222, 234, 248, 220},
                 ui::Align::Center);
        // (it may be laid, but the furnace is not made for it yet)
        if (v.game.expedition() && v.plan.steepest > v.game.abilities().climbs + 0.02f)
            block(gui, bottom / 2 + 24,
                  v.game.progress().blueprints.has(Expedition::MOUNTAIN_CARPENTER)
                      ? "Too steep from a stand: take a run-up"
                      : "Take a run-up, or Lv.3 Reinforced Furnace",
                  warm);
    }
    if (v.game.expedition() && !v.game.progress().blueprints.sandbox())
    {
        const int used = v.game.anchorsUsed(), all = v.game.abilities().anchors;
        snprintf(text, sizeof(text), "Anchors %d / %d", used, all);
        gui.text(gui.width() - 6, bottom - 34, text,
                 used < all ? ui::Color{200, 206, 214, 200} : ui::Color{240, 150, 135, 255},
                 ui::Align::Right);
    }
    snprintf(text, sizeof(text), "Height +%d", static_cast<int>(v.raise));
    gui.text(gui.width() - 6, bottom - 23, text,
             v.raise > 0.0f ? ui::Color{250, 214, 140, 230} : ui::Color{200, 206, 214, 200},
             ui::Align::Right);
    gui.text(gui.width() - 6, bottom - 12, "[Wheel]", {200, 206, 214, 160}, ui::Align::Right);
}

void JourneyHud::layOutFoot(ui::Gui &gui, const View &v) const
{
    const int cx = gui.width() / 2, bottom = gui.height();
    char text[96];
    if (v.player.gliding())
    {
        // how high, as the train's light is shown; warm while the air carries
        constexpr int kWide = 150;
        const float high = v.player.altitude(), rises = v.player.velocity().y;
        const bool lifted = rises > 0.5f;
        const int x = cx - kWide / 2, y = bottom - 14;
        gui.fill({x - 1, y - 1, kWide + 2, 7}, {0, 0, 0, 150});
        gui.fill({x, y, static_cast<int>(kWide * (std::min)(1.0f, high / 200.0f)), 5},
                 lifted ? ui::Color{255, 190, 80, 255} : ui::Color{130, 210, 255, 255});
        snprintf(text, sizeof(text), "%s    %d m up    speed %d", lifted ? "Rising" : "Gliding",
                 static_cast<int>(lroundf(high)), static_cast<int>(lroundf(v.player.speed())));
        gui.text(cx, y - 11, text,
                 lifted ? ui::Color{255, 220, 150, 255} : ui::Color{190, 228, 255, 255},
                 ui::Align::Center);
    }
    if (const float held = v.grips >= 0.0f ? v.grips : v.calling; held >= 0.0f && held < 1.0f)
    {
        constexpr int kWide = 60;
        const int x = cx - kWide / 2, y = bottom / 2 + 14;
        gui.fill({x - 1, y - 1, kWide + 2, 5}, {0, 0, 0, 150});
        gui.fill({x, y, static_cast<int>(kWide * held), 3}, {255, 214, 120, 255});
    }
}

void JourneyHud::layOutDrone(ui::Gui &gui, const View &v) const
{
    constexpr int kWide = 150;
    const int cx = gui.width() / 2, x = cx - kWide / 2, y = gui.height() - 14;
    const float edge = v.drone.atEdge();
    const ui::Color colour = edge > 0.85f  ? ui::Color{255, 214, 90, 255}
                             : edge > 0.0f ? ui::Color{200, 230, 220, 255}
                                           : ui::Color{130, 210, 255, 255};
    gui.fill({x - 1, y - 1, kWide + 2, 7}, {0, 0, 0, 150});
    gui.fill({x, y, static_cast<int>(kWide * (1.0f - 0.94f * edge)), 5}, colour);
    char text[96];
    snprintf(text, sizeof(text), "Drone    signal %d m",
             static_cast<int>(lroundf(v.drone.radius())));
    gui.text(cx, y - 11, edge > 0.85f ? "The signal ends here" : text, colour, ui::Align::Center);
    if (v.ledger.spent() > 0.0f)
    {
        snprintf(text, sizeof(text), "Rails %d m", static_cast<int>(lroundf(v.ledger.standing())));
        gui.text(gui.width() - 6, 6, text, {220, 220, 220, 220}, ui::Align::Right);
        if (v.ledger.returned() > 0.5f)
        {
            snprintf(text, sizeof(text), "%d m came back",
                     static_cast<int>(lroundf(v.ledger.returned())));
            gui.text(gui.width() - 6, 17, text, {150, 255, 170, 200}, ui::Align::Right);
        }
    }
}

// The lever, and the steam there is, beside the train's light.
void JourneyHud::layOutLever(ui::Gui &gui, const View &v) const
{
    constexpr const char *kNames[] = {"R", "0", "1", "2", "3", "4"};
    constexpr int kWide = 14, kNotches = 6;
    // (beside the light, but inside the smallest window)
    const int x0 = (std::min)(gui.width() / 2 + 88, gui.width() - kNotches * (kWide + 2) - 2);
    const int y = gui.height() - 28;
    const bool rolls = v.game.coasts();
    for (int i = 0; i < kNotches; ++i)
    {
        const int x = x0 + i * (kWide + 2);
        const bool here = v.game.lever() == i - 1;
        const ui::Color dark{0, 0, 0, 130};
        const ui::Color on = i == 0   ? ui::Color{120, 170, 255, 235}
                             : i == 1 ? ui::Color{235, 96, 80, 235}
                                      : ui::Color{255, 190, 80, 235};
        gui.fill({x, y, kWide, 12}, here && !rolls && !v.autoRide ? on : dark);
        if (!rolls && !v.autoRide)
            gui.text(x + kWide / 2, y + 2, kNames[i],
                     here ? ui::kWhite : ui::Color{200, 206, 214, 170}, ui::Align::Center);
    }
    const int wide = kNotches * (kWide + 2) - 2;
    if (v.autoRide)
    {
        gui.fill({x0, y, wide, 12}, {24, 84, 83, 235});
        gui.text(x0 + wide / 2, y + 2, "AUTO [P]", ui::kYellow, ui::Align::Center);
    }
    else if (rolls)
    {
        gui.fill({x0, y, wide, 12}, {60, 150, 110, 235});
        gui.text(x0 + wide / 2, y + 2, "rolling", ui::kWhite, ui::Align::Center);
    }
    const float steam = v.game.steam();
    const bool rushes = v.game.rushes();
    gui.fill({x0 - 1, y + 14, wide + 2, 7}, {0, 0, 0, 150});
    gui.fill({x0, y + 15, static_cast<int>(static_cast<float>(wide) * steam), 5},
             rushes          ? ui::Color{255, 255, 255, 255}
             : steam < 0.15f ? ui::Color{235, 96, 80, 255}
                             : ui::Color{186, 214, 226, 255});
}

// The train's light, as a block game's experience bar.
void JourneyHud::layOutTrain(ui::Gui &gui, const View &v) const
{
    constexpr int kWide = 150;
    const int cx = gui.width() / 2, x = cx - kWide / 2, y = gui.height() - 14;
    gui.fill({x - 1, y - 1, kWide + 2, 7}, {0, 0, 0, 150});
    gui.fill({x, y, kWide, 5}, {60, 48, 34, 220});
    gui.fill({x, y, static_cast<int>(kWide * v.game.light()), 5}, {255, 190, 80, 255});
    char text[48];
    snprintf(text, sizeof(text), "Light    speed %d",
             static_cast<int>(lroundf(fabsf(v.game.speed()))));
    gui.text(cx, y - 11, text, {255, 220, 150, 255}, ui::Align::Center);
    layOutLever(gui, v);
}

// The watch while it is in hand: the day as a strip, dark at both ends, and
// where its hand is.
void JourneyHud::layOutWatch(ui::Gui &gui, const View &v) const
{
    if (!v.watch)
        return;
    constexpr int kWide = 96;
    const int cx = gui.width() / 2, x = cx - kWide / 2, y = gui.height() / 2 + 40;
    gui.fill({x - 8, y - 16, kWide + 16, 34}, {40, 30, 22, 190});
    gui.fill({x - 8, y - 16, kWide + 16, 1}, {214, 170, 96, 230});
    gui.fill({x - 8, y + 17, kWide + 16, 1}, {214, 170, 96, 230});
    gui.text(cx, y - 11, clockOf(v.game.progress().watch.hour()), {255, 236, 190, 255},
             ui::Align::Center);
    for (int i = 0; i < 24; ++i)
    {
        const float light = smooth(4.5f, 8.0f, static_cast<float>(i)) *
                            (1.0f - smooth(17.0f, 20.5f, static_cast<float>(i)));
        const auto tone = [light](float night, float day) {
            return static_cast<unsigned char>(night + (day - night) * light);
        };
        gui.fill({x + 4 * i, y + 3, 4, 6}, {tone(44, 250), tone(52, 214), tone(92, 132), 255});
        if (i % 6 == 0)
            gui.fill({x + 4 * i, y + 11, 1, 3}, {214, 170, 96, 230});
    }
    const int hand = x + static_cast<int>(4.0f * v.game.progress().watch.hour());
    gui.fill({hand - 1, y, 3, 12}, {30, 16, 8, 255});
    gui.fill({hand, y + 1, 1, 10}, {255, 255, 255, 255});
}

void JourneyHud::layOut(ui::Gui &gui, const View &v) const
{
    const int cx = gui.width() / 2, bottom = gui.height();
    layOutCutscene(gui, v);
    if (v.cutscene.playing())
        return;
    // (nothing over the look at a lamp that lights, or at who gets on)
    const bool looking = v.mode == JourneyMode::Ride &&
                         (v.game.meeting() || (!v.game.expedition() && v.game.sinceLit() > 1.0f &&
                                               v.game.sinceLit() < 11.0f));
    if (v.map)
    {
        layOutMap(gui, v);
        return;
    }
    if (looking)
    {
        layOutBanner(gui);
        return;
    }
    // How to build in the corner; any other help is one quiet line at the foot,
    // and over it what is said.
    const bool builds = v.chooses && !v.watch;
    const ui::Rect card = layOutLesson(gui, v);
    if (builds)
        layOutBuilding(gui, v, card.w > 0 ? card.y + card.h + 4 : 14); // (under what Esc does)
    layOutForks(gui, v);
    layOutMarks(gui, v, card);
    layOutParts(gui, v);
    if (v.mode == JourneyMode::Look)
    {
        char text[96];
        snprintf(text, sizeof(text), "Flying    speed %d    at %d %d %d",
                 static_cast<int>(lroundf(v.flies)), static_cast<int>(lroundf(v.eye.x)),
                 static_cast<int>(lroundf(v.eye.y)), static_cast<int>(lroundf(v.eye.z)));
        gui.text(cx, bottom - 24, text, {255, 220, 150, 255}, ui::Align::Center);
    }
    else if (v.mode == JourneyMode::Foot)
        layOutFoot(gui, v);
    else if (v.mode == JourneyMode::Drone)
        layOutDrone(gui, v);
    else
        layOutTrain(gui, v);
    // The great lamp's, once it has some.
    if (v.game.landmark() > 0.0f && !v.game.lit())
    {
        const int wide = 120, x = cx - wide / 2, y = card.w > 0 ? card.y + card.h + 6 : 34;
        gui.fill({x - 1, y - 1, wide + 2, 6}, {0, 0, 0, 150});
        gui.fill({x, y, static_cast<int>(static_cast<float>(wide) * v.game.landmark()), 4},
                 {130, 210, 255, 255});
        gui.text(cx, y + 7, v.game.beacon().name, {170, 224, 255, 255}, ui::Align::Center);
    }
    layOutWatch(gui, v);

    int foot = bottom - 47;
    const std::string quiet = builds                        ? std::string()
                              : v.mode == JourneyMode::Look ? keysLine(v)
                              // (the card says it already)
                              : v.mode == JourneyMode::Ride && v.lesson && v.lesson->on() &&
                                      v.game.step() == JourneyGame::Step::Start
                                  ? std::string()
                                  : help(v);
    if (!quiet.empty())
        foot -= block(gui, foot, quiet, {220, 220, 220, 210}, true);
    else
        foot -= kLine;
    if (m_saidLeft > 0.0f)
        foot -= block(gui, foot - 2, m_said, {255, 255, 255, alpha(m_saidLeft * 2.0f)}, true);
    if (m_caption >= 0 && m_saidLeft <= 0.0f)
    {
        const float at = m_time - m_captionAt;
        const float strength =
            smooth(0.0f, 0.8f, at) * (1.0f - smooth(kCaptionSeconds - 1.0f, kCaptionSeconds, at));
        if (strength > 0.0f)
            strip(gui, (std::min)(foot - 8, bottom - 82), kCaptions[m_caption],
                  {255, 255, 255, 255}, strength, true);
    }
    layOutCard(gui);
    layOutBanner(gui);
}
