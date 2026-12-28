/************************************************************************
     File:        ParkGame.cpp

     Comment:     See ParkGame.h.

*************************************************************************/

#include "ParkGame.h"

#include <math.h>
#include <stdlib.h>

#include <algorithm>
#include <sstream>

#include "Materials.h"
#include "PixelArt.h"

using namespace GameProps;
using Part = CoasterLine::Part;

namespace
{
constexpr float kBoarding = 3.0f; // seconds
constexpr float kPark = 132.0f;   // how far from the middle things may stand
constexpr float kBeside = 40.0f;  // from the track, to count as scenery
constexpr float kCartLength = 5.4f;
constexpr int kMostCarts = 7;
constexpr int kStartCoins = 180;
constexpr float kGold = 12.0f * 60.0f, kSilver = 20.0f * 60.0f; // the medals

struct Star
{
    int guests;
    float excitement;
};
constexpr Star kNeeds[ParkGame::kStars] = {
    {0, 0.0f}, {15, 3.0f}, {50, 5.0f}, {110, 7.0f}, {200, 8.5f}};

constexpr int kLiftPrices[] = {100, 220, 420}, kPlotPrices[] = {260, 620};
constexpr int kCartPrices[] = {110, 180, 280, 400};

struct Scheme
{
    Colour rail, spine, post, cart;
};
constexpr Scheme kSchemes[ParkGame::kColours] = {
    {{226, 60, 52}, {150, 34, 34}, {240, 240, 244}, {250, 196, 60}},
    {{52, 126, 226}, {30, 70, 150}, {240, 240, 244}, {250, 130, 60}},
    {{250, 190, 52}, {190, 120, 30}, {92, 96, 116}, {226, 60, 52}},
    {{74, 178, 96}, {40, 110, 62}, {236, 226, 200}, {250, 214, 80}},
    {{176, 92, 214}, {104, 48, 140}, {240, 240, 244}, {90, 220, 220}},
    {{58, 62, 74}, {34, 36, 44}, {200, 60, 56}, {240, 240, 244}}};

float clamped(float v)
{
    return (std::max)(0.0f, (std::min)(1.0f, v));
}

float flatly(const Pnt3f &a, const Pnt3f &b)
{
    return hypotf(a.x - b.x, a.z - b.z);
}

int worthOf(Thing thing)
{
    switch (thing)
    {
    case Thing::Stall:
        return 2;
    case Thing::Fountain:
        return 3;
    case Thing::Wheel:
        return 5;
    default:
        return 1;
    }
}

Colour shirt(int who)
{
    static const Colour all[] = {{222, 72, 60},  {66, 130, 220}, {250, 196, 60},  {92, 180, 96},
                                 {170, 96, 210}, {250, 140, 70}, {240, 240, 240}, {70, 200, 200}};
    return all[PixelArt::hash(who, 3, 611u) % 8u];
}

Part partOf(ParkGame::Buy what)
{
    return static_cast<Part>(static_cast<int>(what) + 1);
}

Frame frameAt(const CoasterLine::Place &p)
{
    Frame f;
    f.at = p.at;
    f.side = p.side;
    f.up = p.up;
    f.forward = p.forward;
    return f;
}

// A cart with two riders side by side.
void coasterCart(std::vector<Prop> &out, const Frame &frame, const Colour &body, int who,
                 int riders, float arms, bool front)
{
    const Prop shell = GameProps::paint(body), dark = GameProps::paint({52, 54, 64});
    const Prop trim = GameProps::paint({250, 246, 232});
    box(out, dark, frame, 0.0f, 0.55f, 0.0f, 3.4f, 0.5f, 4.7f);
    box(out, shell, frame, 0.0f, 1.5f, -2.0f, 3.9f, 2.0f, 0.6f);
    for (const float s : {-1.0f, 1.0f})
    {
        box(out, shell, frame, s * 1.85f, 1.25f, 0.0f, 0.35f, 1.1f, 4.6f);
        box(out, dark, frame, s * 1.5f, 0.1f, 0.0f, 0.4f, 0.7f, 3.4f);
    }
    if (front)
    {
        box(out, shell, frame, 0.0f, 1.25f, 2.6f, 3.6f, 1.2f, 1.0f);
        box(out, trim, frame, 0.0f, 1.1f, 3.3f, 2.4f, 0.8f, 0.7f);
        for (const float s : {-1.0f, 1.0f})
            box(out, GameProps::paint({255, 246, 190}, 0.9f), frame, s * 1.2f, 1.35f, 3.2f, 0.6f,
                0.6f, 0.4f);
    }
    else
        box(out, trim, frame, 0.0f, 1.2f, 2.2f, 3.5f, 0.9f, 0.3f);
    for (int i = 0; i < riders; ++i)
        person(out, frame.moved(i == 0 ? 0.9f : -0.9f, 0.45f, -0.5f), shirt(who + i), arms);
}

void balloon(std::vector<Prop> &out, const Pnt3f &at, const Colour &colour, float glow, float sway)
{
    const Frame f = facing(Pnt3f(at.x, at.y + 0.5f * sinf(sway), at.z), sinf(0.3f * sway), 1.0f);
    const Prop skin = GameProps::paint(colour, glow);
    box(out, skin, f, 0.0f, 0.0f, 0.0f, 2.6f, 3.4f, 2.6f);
    box(out, skin, f, 0.0f, 0.0f, 0.0f, 3.4f, 2.4f, 1.9f);
    box(out, skin, f, 0.0f, 0.0f, 0.0f, 1.9f, 2.4f, 3.4f);
    box(out, GameProps::paint({250, 250, 250}, glow), f, 0.0f, -3.4f, 0.0f, 0.15f, 3.0f, 0.15f);
}
} // namespace

const ParkGame::Offer &ParkGame::offer(Buy what)
{
    static const Offer all[] = {{"Hill", "Everybody floats over the top", 60, 1},
                                {"Bunny hops", "Two short ones, up and down", 60, 1},
                                {"Splash", "Low through the water", 90, 1},
                                {"Loop", "Upside down! Needs a tall lift", 160, 2},
                                {"Helix", "Up, and twice round on its side", 190, 3},
                                {"Corkscrew", "Once round like a screw", 170, 2},
                                {"Launch", "Pushes the train: speed for more", 150, 2},
                                {"Giant loop", "Needs a very fast train", 340, 4},
                                {"Double screw", "Upside down twice", 300, 3},
                                {"Taller lift", "A higher start: faster everywhere", 0, 1},
                                {"Longer track", "Four more places for parts", 0, 2},
                                {"One more cart", "Two more guests on each train", 0, 1},
                                {"Tree", "Scenery beside the track thrills", 12, 1},
                                {"Flowers", "Scenery beside the track thrills", 10, 1},
                                {"Lamp", "Scenery that shines at night", 15, 1},
                                {"Food stall", "Each guest spends 2 more, up to 3 stalls", 90, 2},
                                {"Fountain", "Counts as three pieces of scenery", 120, 3},
                                {"Big wheel", "Counts as five, and is seen from afar", 350, 4}};
    static_assert(sizeof(all) / sizeof(all[0]) == static_cast<size_t>(Buy::Count), "one for each");
    return all[static_cast<size_t>(what)];
}

const ParkGame::Job &ParkGame::job(int which)
{
    static const Job all[kJobs] = {{"Put a hill on the track", 30, 1},
                                   {"Ride it yourself (Space)", 40, 1},
                                   {"Shoot 5 balloons in one ride", 40, 1},
                                   {"Plant 3 things beside the track", 30, 1},
                                   {"Have 3 different parts", 50, 1},
                                   {"Build the lift taller", 60, 1},
                                   {"Turn the guests upside down", 80, 2},
                                   {"Reach a speed of 35", 60, 2},
                                   {"Carry 50 guests", 60, 2},
                                   {"3 different parts in a row", 80, 2},
                                   {"Shoot 12 balloons in one ride", 100, 2},
                                   {"Float for 4 seconds", 100, 3},
                                   {"Upside down 3 times in one ride", 120, 3},
                                   {"12 points of scenery", 80, 3},
                                   {"Have 6 different parts", 150, 3},
                                   {"Reach a speed of 40", 150, 3},
                                   {"Build a giant loop", 200, 4},
                                   {"6 different parts in a row", 250, 4}};
    return all[static_cast<size_t>(which)];
}

std::vector<ControlPoint> ParkGame::firstTrack()
{
    // a plain oval with one small hill at its far side
    std::vector<ControlPoint> points;
    constexpr int kCount = 16;
    for (int i = 0; i < kCount; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / kCount;
        const float high = i == 7 || i == 8 ? 15.0f : (i == 6 || i == 9 ? 9.0f : 4.0f);
        points.push_back(ControlPoint(Pnt3f(62.0f * cosf(a), high, 44.0f * sinf(a))));
    }
    return points;
}

void ParkGame::start()
{
    *this = ParkGame();
    m_coins = kStartCoins;
    m_waiting = 6.0f;
    m_distance = CoasterLine::kStop;
    m_stop = kBoarding;
    rebuild();
}

//************************************************************************
//
// * The coaster
//========================================================================
void ParkGame::rebuild()
{
    m_triedFor = Buy::Count;
    const float part = m_line.length() > 0.0f ? m_distance / m_line.length() : 0.0f;
    m_parts.resize(static_cast<size_t>(CoasterLine::stretches(m_plot) - CoasterLine::kFirst),
                   Part::None);
    m_line.build(m_plot, m_lift, m_parts);
    if (m_stop <= 0.0f)
        m_distance = part * m_line.length();
    // what now stands in the track's way is taken back
    std::vector<Item> kept;
    kept.swap(m_items);
    for (const Item &item : kept)
        if (fits(item.at))
            m_items.push_back(item);
        else
            m_coins +=
                offer(static_cast<Buy>(static_cast<int>(item.thing) + static_cast<int>(Buy::Tree)))
                    .price;
    m_scenery = countScenery();
    m_excitement = excites(m_line, m_scenery);
    m_standing.clear();
    m_from.clear();
    for (int n = 0; n < CoasterLine::stretches(m_plot); ++n)
    {
        m_from.push_back(m_standing.size());
        rails(m_standing, m_line, n, 0.0f);
    }
    m_from.push_back(m_standing.size());
    // the station, on the outside of the track
    const Scheme &scheme = kSchemes[static_cast<size_t>(m_colour)];
    const CoasterLine::Place mid = m_line.place(CoasterLine::kStop - 14.0f);
    const float outward = mid.side.x * mid.at.x + mid.side.z * mid.at.z > 0.0f ? 1.0f : -1.0f;
    const Frame station = facing(mid.at, mid.forward.x, mid.forward.z);
    const Prop plank = GameProps::paint({176, 134, 84}), white = GameProps::paint({246, 242, 232});
    const Prop roof = GameProps::paint(scheme.rail);
    const float deep = mid.at.y;
    box(m_standing, plank, station, outward * 7.2f, 0.4f, 0.0f, 8.5f, 0.6f, 32.0f);
    box(m_standing, GameProps::paint({150, 112, 70}), station, outward * 7.2f, -0.5f * deep, 0.0f,
        7.6f, deep, 31.0f);
    for (const float z : {-14.0f, 0.0f, 14.0f})
        box(m_standing, white, station, outward * 10.6f, 5.0f, z, 0.7f, 9.0f, 0.7f);
    box(m_standing, roof, station, outward * 6.4f, 10.0f, 0.0f, 11.5f, 0.7f, 34.0f);
    box(m_standing, white, station, outward * 6.4f, 10.7f, 0.0f, 6.0f, 0.7f, 34.0f);
}

// The rails, the spine and the posts of one stretch.
void ParkGame::rails(std::vector<Prop> &out, const CoasterLine &line, int stretch, float glow) const
{
    const Scheme &scheme = kSchemes[static_cast<size_t>(m_colour)];
    const Prop rail = GameProps::paint(scheme.rail, glow),
               spine = GameProps::paint(scheme.spine, glow);
    const Prop post = GameProps::paint(scheme.post, glow);
    const float from = line.begins(stretch), to = line.begins(stretch + 1);
    const Part here = stretch >= CoasterLine::kFirst &&
                              static_cast<size_t>(stretch - CoasterLine::kFirst) < m_parts.size()
                          ? m_parts[static_cast<size_t>(stretch - CoasterLine::kFirst)]
                          : Part::None;
    // pieces as long as the track is straight enough for
    float at = from;
    while (at < to - 0.3f)
    {
        const Frame a = frameAt(line.place(at));
        float next = (std::min)(to, at + 2.2f);
        while (next < to && next < at + 7.0f)
        {
            const CoasterLine::Place p = line.place(next + 1.0f);
            const float ahead =
                p.forward.x * a.forward.x + p.forward.y * a.forward.y + p.forward.z * a.forward.z;
            const float over = p.up.x * a.up.x + p.up.y * a.up.y + p.up.z * a.up.z;
            if (ahead < 0.985f || over < 0.985f)
                break;
            next += 1.0f;
        }
        next = (std::min)(next, to);
        const Frame b = frameAt(line.place(next));
        for (const float x : {-1.5f, 1.5f})
            beam(out, rail, a, a.point(x, 0.0f, 0.0f), b.point(x, 0.0f, 0.0f), 0.42f, 0.42f);
        beam(out, spine, a, a.point(0.0f, -1.2f, 0.0f), b.point(0.0f, -1.2f, 0.0f), 0.8f, 0.8f);
        box(out, spine, a, 0.0f, -0.45f, 0.0f, 3.2f, 0.35f, 0.5f);
        at = next;
    }
    // posts to the ground where nothing is in their way
    for (float s = from + 4.0f; s < to; s += 9.5f)
    {
        const CoasterLine::Place p = line.place(s);
        if (p.up.y < 0.45f || p.at.y < 2.5f)
            continue;
        const Pnt3f foot(p.at.x - 1.2f * p.up.x, 0.0f, p.at.z - 1.2f * p.up.z);
        bool open = true;
        for (float k = from - 40.0f; k < to + 40.0f && open; k += 1.0f)
        {
            const Pnt3f q = line.place(k).at;
            open = q.y > p.at.y - 4.0f || flatly(q, foot) > 3.4f;
        }
        if (!open)
            continue;
        const float high = p.at.y - 1.2f;
        box(out, post, facing(foot, p.forward.x, p.forward.z), 0.0f, 0.5f * high, 0.0f, 0.9f, high,
            0.9f);
    }
    // an arch over what goes upside down
    if (CoasterLine::kind(here).over > 0)
    {
        CoasterLine::Place top = line.place(from);
        for (float s = from; s < to; s += 1.0f)
            if (line.place(s).at.y > top.at.y)
                top = line.place(s);
        const Frame f = facing(Pnt3f(top.at.x, 0.0f, top.at.z), top.forward.x, top.forward.z);
        const float high = top.at.y + 2.4f;
        for (const float x : {-10.0f, 10.0f})
            beam(out, post, f, f.point(1.15f * x, 0.0f, 0.0f), f.point(0.55f * x, high, 0.0f), 1.0f,
                 1.0f);
        box(out, post, f, 0.0f, high, 0.0f, 12.0f, 1.0f, 1.0f);
        box(out, post, f, 0.0f, high - 0.9f, 0.0f, 0.9f, 1.4f, 0.9f);
    }
    if (here == Part::Splash)
    {
        const CoasterLine::Place mid = line.place(0.5f * (from + to));
        const Frame f = facing(Pnt3f(mid.at.x, 0.0f, mid.at.z), mid.forward.x, mid.forward.z);
        box(out, GameProps::paint({214, 206, 180}), f, 0.0f, 0.1f, 0.0f, 13.0f, 0.5f, 24.0f);
        box(out, GameProps::paint({70, 160, 226}, 0.12f, Materials::Glass), f, 0.0f, 0.3f, 0.0f,
            11.6f, 0.5f, 22.6f);
    }
    if (here == Part::Launch)
        for (int i = 0; i < 6; ++i)
        {
            const Frame f =
                frameAt(line.place(from + (static_cast<float>(i) + 0.5f) * (to - from) / 6.0f));
            for (const float s : {-1.0f, 1.0f})
                box(out, GameProps::paint({90, 236, 255}, 0.9f), f, s * 2.5f, 0.2f, 0.0f, 0.5f,
                    0.7f, 3.4f);
        }
}

float ParkGame::excites(const CoasterLine &line, int scenery) const
{
    const float thrill = line.facts().thrill + 0.13f * static_cast<float>((std::min)(scenery, 20));
    return 10.0f * (1.0f - expf(-thrill / 8.0f));
}

int ParkGame::countScenery() const
{
    int all = 0;
    for (const Item &item : m_items)
    {
        float close = 1000.0f;
        for (float s = 0.0f; s < m_line.length(); s += 5.0f)
            close = (std::min)(close, flatly(m_line.place(s).at, item.at));
        all += close < kBeside ? worthOf(item.thing) : 0;
    }
    return all;
}

Part ParkGame::partAt(int stretch) const
{
    const int i = stretch - CoasterLine::kFirst;
    return i >= 0 && static_cast<size_t>(i) < m_parts.size() ? m_parts[static_cast<size_t>(i)]
                                                             : Part::None;
}

int ParkGame::price(Buy what) const
{
    if (what == Buy::Taller)
        return m_lift + 1 < CoasterLine::kLifts ? kLiftPrices[m_lift] : 0;
    if (what == Buy::Longer)
        return m_plot + 1 < CoasterLine::kPlots ? kPlotPrices[m_plot] : 0;
    if (what == Buy::Seats)
        return m_carts < kMostCarts ? kCartPrices[m_carts - 3] : 0;
    return offer(what).price;
}

bool ParkGame::canBuy(Buy what, std::string &why) const
{
    const Offer &o = offer(what);
    const int costs = price(what);
    if (costs == 0)
        why = "There is no more of that";
    else if (m_stars < o.stars)
        why = "Needs " + std::to_string(o.stars) + " stars";
    else if (what == Buy::Longer && m_plot == 1 && m_stars < 4)
        why = "Needs 4 stars";
    else if (m_coins < costs)
        why = std::to_string(costs - m_coins) + " coins short";
    else
        return true;
    return false;
}

bool ParkGame::buy(Buy what)
{
    std::string why;
    if (part(what) || placed(what) || !canBuy(what, why))
        return false;
    m_coins -= price(what);
    if (what == Buy::Taller)
        ++m_lift;
    else if (what == Buy::Longer)
        ++m_plot;
    else
        ++m_carts;
    rebuild();
    checkJobs();
    return true;
}

ParkGame::Trial ParkGame::tryPart(Buy what, int stretch) const
{
    Trial trial;
    const int i = stretch - CoasterLine::kFirst;
    if (!part(what) || i < 0 || static_cast<size_t>(i) >= m_parts.size())
    {
        trial.why = "Point at the track";
        return trial;
    }
    if (partAt(stretch) == partOf(what))
    {
        trial.why = "It is there already";
        return trial;
    }
    std::vector<Part> parts = m_parts;
    parts[static_cast<size_t>(i)] = partOf(what);
    CoasterLine line = m_line; // (it knows the way over the ground)
    line.build(m_plot, m_lift, parts, true);
    if (!line.runs())
    {
        const Part slow = parts[static_cast<size_t>(line.stuck() - CoasterLine::kFirst)];
        const std::string name = CoasterLine::kind(slow).name;
        trial.why = line.stuck() == stretch
                        ? "Too slow here. Nearer the lift, or a taller lift"
                        : "Then the train is too slow for the " + name + " behind it";
        return trial;
    }
    trial.fine = true;
    trial.excitement = excites(line, m_scenery);
    return trial;
}

bool ParkGame::couldGo(Buy what, int stretch) const
{
    if (m_triedFor != what)
    {
        m_triedFor = what;
        m_tried.clear();
        for (int n = 0; n < CoasterLine::stretches(m_plot); ++n)
            m_tried.push_back(tryPart(what, n).fine);
    }
    return stretch >= 0 && static_cast<size_t>(stretch) < m_tried.size() &&
           m_tried[static_cast<size_t>(stretch)];
}

bool ParkGame::build(Buy what, int stretch)
{
    std::string why;
    if (!canBuy(what, why) || !tryPart(what, stretch).fine)
        return false;
    sell(stretch); // (what stood there is paid back)
    m_coins -= price(what);
    m_parts[static_cast<size_t>(stretch - CoasterLine::kFirst)] = partOf(what);
    rebuild();
    checkJobs();
    return true;
}

bool ParkGame::sell(int stretch)
{
    const Part was = partAt(stretch);
    if (was == Part::None)
        return false;
    std::vector<Part> parts = m_parts;
    parts[static_cast<size_t>(stretch - CoasterLine::kFirst)] = Part::None;
    CoasterLine line = m_line; // (it knows the way over the ground)
    line.build(m_plot, m_lift, parts);
    m_coins += offer(static_cast<Buy>(static_cast<int>(was) - 1)).price;
    m_parts = parts;
    // (without a launch, what lived on its speed goes too)
    while (!line.runs())
    {
        Part &slow = m_parts[static_cast<size_t>(line.stuck() - CoasterLine::kFirst)];
        m_coins += offer(static_cast<Buy>(static_cast<int>(slow) - 1)).price;
        slow = Part::None;
        line.build(m_plot, m_lift, m_parts);
    }
    rebuild();
    return true;
}

bool ParkGame::fits(const Pnt3f &at) const
{
    if (hypotf(at.x, at.z) > kPark)
        return false;
    for (const Item &item : m_items)
        if (flatly(item.at, at) < 4.5f)
            return false;
    for (float s = 0.0f; s < m_line.length(); s += 2.0f)
    {
        const Pnt3f on = m_line.place(s).at;
        if (on.y < 14.0f && flatly(on, at) < 6.5f)
            return false;
    }
    return flatly(m_line.place(CoasterLine::kStop - 14.0f).at, at) > 20.0f;
}

bool ParkGame::place(Buy what, const Pnt3f &at)
{
    std::string why;
    if (!placed(what) || !canBuy(what, why) || !fits(at))
        return false;
    Item item;
    item.thing = static_cast<Thing>(static_cast<int>(what) - static_cast<int>(Buy::Tree));
    item.at = Pnt3f(0.1f * roundf(10.0f * at.x), 0.0f, 0.1f * roundf(10.0f * at.z)); // (as saved)
    // it faces the park's middle
    item.turn = atan2f(-at.x, -at.z) * 57.29578f;
    m_items.push_back(item);
    m_coins -= price(what);
    m_scenery = countScenery();
    m_excitement = excites(m_line, m_scenery);
    checkJobs();
    return true;
}

void ParkGame::paint(int colour)
{
    m_colour = (colour % kColours + kColours) % kColours;
    rebuild();
}

void ParkGame::demoBuy(int &spot)
{
    std::string why;
    // the part that adds most for its price where it adds most
    Buy best = Buy::Count;
    int where = -1;
    float most = 0.0016f;
    bool saving = false; // something good is nearly in reach
    for (int i = 0; i < static_cast<int>(Buy::Taller); ++i)
    {
        const Buy what = static_cast<Buy>(i);
        if (m_stars < offer(what).stars)
            continue;
        const bool can = canBuy(what, why);
        for (int n = CoasterLine::kFirst; n < CoasterLine::stretches(m_plot); ++n)
        {
            // (what stands there is paid back)
            const Part was = partAt(n);
            const int back =
                was == Part::None ? 0 : price(static_cast<Buy>(static_cast<int>(was) - 1));
            const Trial trial = tryPart(what, n);
            const float adds = (trial.excitement - m_excitement) /
                               static_cast<float>((std::max)(40, offer(what).price - back));
            if (!trial.fine || adds <= most)
                continue;
            if (can)
            {
                most = adds;
                best = what;
                where = n;
            }
            else
                saving = true;
        }
    }
    if (best != Buy::Count)
    {
        build(best, where);
        return;
    }
    if (saving)
        return;
    for (const Buy what : {Buy::Taller, Buy::Longer, Buy::Seats})
        if (canBuy(what, why))
        {
            buy(what);
            return;
        }
    const Buy item = m_scenery % 3 == 2 && m_stars > 1 ? Buy::Stall : Buy::Tree;
    if (m_scenery < 20 && canBuy(item, why))
        for (int tries = 0; tries < 20; ++tries)
        {
            const float k = static_cast<float>(++spot);
            if (place(item, Pnt3f((24.0f + fmodf(5.3f * k, 76.0f)) * cosf(2.4f * k), 0.0f,
                                  (20.0f + fmodf(4.1f * k, 62.0f)) * sinf(2.4f * k))))
                return;
        }
}

//************************************************************************
//
// * The guests
//========================================================================
void ParkGame::nextStar(int &guests, float &excitement) const
{
    guests = m_stars < kStars ? kNeeds[m_stars].guests : 0;
    excitement = m_stars < kStars ? kNeeds[m_stars].excitement : 0.0f;
}

int ParkGame::medal() const
{
    return !finished() ? 0 : m_finishedAt < kGold ? 3 : m_finishedAt < kSilver ? 2 : 1;
}

int ParkGame::step() const
{
    if (!m_done[0])
        return 1;
    if (!m_done[1])
        return 2;
    if (m_stars < 2)
        return 3;
    return m_done[6] || m_stars > 3 ? 0 : 4;
}

std::string ParkGame::stepText(Buy &about) const
{
    about = Buy::Count;
    std::string why;
    const auto wait = [&](Buy what) {
        return "Guests are paying: wait for " + std::to_string(price(what)) + " coins (F: faster)";
    };
    switch (step())
    {
    case 1:
        about = Buy::Hill;
        return "Click Hill in the shop";
    case 2:
        return "Press Space and ride your own coaster!";
    case 3: {
        if (m_excitement >= kNeeds[1].excitement)
            return "Thrilling! " + std::to_string(kNeeds[1].guests) +
                   " guests bring the next star (F: faster)";
        // (something new thrills more than the same again)
        const auto has = [&](Buy what) {
            return std::find(m_parts.begin(), m_parts.end(), partOf(what)) != m_parts.end();
        };
        const Buy what = !has(Buy::Hops)     ? Buy::Hops
                         : !has(Buy::Splash) ? Buy::Splash
                         : m_lift == 0       ? Buy::Taller
                                             : Buy::Hill;
        if (m_coins < price(what))
            return wait(what);
        about = what;
        return "More thrill, more money: " + std::string(what == Buy::Taller ? "buy " : "add ") +
               offer(what).name;
    }
    case 4:
        if (m_lift == 0)
        {
            about = Buy::Taller;
            return m_coins >= price(Buy::Taller) ? "A loop needs speed: buy Taller lift"
                                                 : wait(Buy::Taller);
        }
        about = Buy::Loop;
        return canBuy(Buy::Loop, why)       ? "Turn your guests upside down: build a Loop"
               : m_coins < price(Buy::Loop) ? wait(Buy::Loop)
                                            : why;
    default:
        return "";
    }
}

void ParkGame::checkJobs()
{
    const CoasterLine::Facts &f = m_line.facts();
    const auto has = [&](Part part) {
        return std::find(m_parts.begin(), m_parts.end(), part) != m_parts.end();
    };
    const bool now[kJobs] = {has(Part::Hill),     m_rides > 0,         m_mostPopped >= 5,
                             m_scenery >= 3,      f.kinds >= 3,        m_lift > 0,
                             f.over > 0,          f.topSpeed >= 35.0f, m_guests >= 50,
                             f.inARow >= 3,       m_mostPopped >= 12,  f.floating >= 4.0f,
                             f.over >= 3,         m_scenery >= 12,     f.kinds >= 6,
                             f.topSpeed >= 40.0f, has(Part::BigLoop),  f.inARow >= 6};
    for (int i = 0; i < kJobs; ++i)
        if (now[i] && !m_done[static_cast<size_t>(i)] && job(i).stars <= m_stars)
        {
            m_done[static_cast<size_t>(i)] = true;
            m_coins += job(i).coins;
            m_lastJob = i;
            m_jobAt = m_seconds;
        }
}

std::vector<int> ParkGame::jobs(size_t most) const
{
    std::vector<int> open;
    for (int i = 0; i < kJobs && open.size() < most; ++i)
        if (!m_done[static_cast<size_t>(i)] && job(i).stars <= m_stars)
            open.push_back(i);
    return open;
}

// Back in the station: they pay, and one of them says what was good or what
// was missing most.
void ParkGame::arrive()
{
    const CoasterLine::Facts &f = m_line.facts();
    if (m_aboard > 0)
    {
        int stalls = 0;
        for (const Item &item : m_items)
            stalls += item.thing == Thing::Stall ? 1 : 0;
        const float each =
            2.0f + 1.3f * m_excitement + 2.0f * static_cast<float>((std::min)(3, stalls));
        m_paid = static_cast<int>(static_cast<float>(m_aboard) * each);
        m_coins += m_paid;
        m_guests += m_aboard;
        ++m_talk;
        int empty = 0, twice = 0;
        for (size_t i = 0; i < m_parts.size(); ++i)
        {
            empty += m_parts[i] == Part::None ? 1 : 0;
            twice += i > 0 && m_parts[i] != Part::None && m_parts[i] == m_parts[i - 1] ? 1 : 0;
        }
        struct Wish
        {
            float missing;
            const char *text;
        };
        const Wish wishes[] = {
            {static_cast<float>(empty) / static_cast<float>(m_parts.size()),
             "So much plain track. Put something on it!"},
            {f.over == 0 && m_stars > 1 ? 0.8f : 0.0f, "I want to go upside down!"},
            {0.85f - 0.25f * static_cast<float>(m_lift), "That lift could be a lot higher."},
            {0.7f - clamped(static_cast<float>(m_scenery) / 12.0f),
             "Not much to look at. Some trees, maybe?"},
            {twice > 0 ? 0.6f : 0.0f, "The same thing twice in a row? Mix them!"},
            {0.65f - clamped(f.floating / 4.0f), "I like it when I float over a hill."},
            {m_waiting > 14.0f && m_carts < kMostCarts ? 0.62f : 0.0f,
             "What a queue! Add a cart to the train."}};
        // (the worst one, or now and then the next)
        const Wish *worst = &wishes[0], *next = nullptr;
        for (const Wish &wish : wishes)
            if (wish.missing > worst->missing)
            {
                next = worst;
                worst = &wish;
            }
            else if (&wish != worst && (!next || wish.missing > next->missing))
                next = &wish;
        const Wish *const said = m_talk % 3 == 0 && next ? next : worst;
        m_said = said->missing < 0.25f ? "Best coaster ever! Again!" : said->text;
        m_saidAt = m_seconds;
    }
    m_aboard = 0;
    while (m_stars < kStars && m_guests >= kNeeds[m_stars].guests &&
           m_excitement >= kNeeds[m_stars].excitement)
    {
        ++m_stars;
        m_starAt = m_seconds;
        if (finished())
            m_finishedAt = m_seconds;
    }
    if (m_riding)
    {
        ++m_rides;
        m_mostPopped = (std::max)(m_mostPopped, m_popped);
        m_rideEnded = m_seconds;
        m_riding = false;
        m_balloons.clear();
    }
    checkJobs();
    m_distance = CoasterLine::kStop;
    m_speed = 0.0f;
    m_stop = kBoarding;
}

void ParkGame::depart()
{
    m_aboard = (std::min)(seats(), static_cast<int>(m_waiting));
    m_waiting -= static_cast<float>(m_aboard);
    m_cryStretch = -1;
}

void ParkGame::advance(float seconds)
{
    if (m_line.empty())
        return;
    m_seconds += seconds;
    m_waiting = (std::min)(20.0f, m_waiting + (0.12f + 0.075f * m_excitement) * seconds);
    if (m_stop > 0.0f)
    {
        m_stop -= seconds;
        if (m_stop > 0.0f)
            return;
        depart();
    }
    const float before = m_line.wrapped(m_distance);
    m_speed = (std::max)(2.0f, m_line.place(before).speed);
    const float after = before + m_speed * seconds;
    m_distance = after;
    // (once round, from where it stood)
    if (before < CoasterLine::kStop && after >= CoasterLine::kStop - 0.1f)
        arrive();
    else if (m_riding)
        cryOut();
}

//************************************************************************
//
// * In the front seat
//========================================================================
void ParkGame::ride()
{
    if (m_riding)
        return;
    if (m_stop <= 0.0f)
        arrive(); // (those out there are back at once, and pay)
    m_riding = true;
    m_popped = m_rideCoins = 0;
    m_cry.clear();
    m_cryAt = -100.0f;
    m_stop = 1.2f;
    m_waiting = (std::max)(m_waiting, 4.0f);
    hangBalloons();
}

void ParkGame::leave()
{
    if (!m_riding)
        return;
    // (the train goes on; what was shot is kept, but it was no ride)
    m_mostPopped = (std::max)(m_mostPopped, m_popped);
    m_riding = false;
    m_balloons.clear();
    checkJobs();
}

void ParkGame::hangBalloons()
{
    m_balloons.clear();
    const int seed = m_rides + 7 * m_guests;
    int n = 0;
    for (float s = CoasterLine::kStop + 26.0f; s < m_line.length() - 12.0f; ++n)
    {
        const CoasterLine::Place p = m_line.place(s);
        const unsigned int h = PixelArt::hash(n, seed, 1201u);
        const float side = h % 2u == 0 ? 1.0f : -1.0f;
        const float out = 6.5f + 0.1f * static_cast<float>(h / 2u % 50u);
        const Pnt3f left(p.forward.z, 0.0f, -p.forward.x); // (level, also in a loop)
        const float flat = (std::max)(0.2f, hypotf(left.x, left.z));
        Balloon b;
        b.at = Pnt3f(p.at.x + left.x / flat * side * out,
                     (std::max)(4.0f, p.at.y + 2.0f + 0.05f * static_cast<float>(h / 128u % 80u)),
                     p.at.z + left.z / flat * side * out);
        b.gold = n % 6 == 4;
        bool clear = true; // of the track, wherever it comes by
        for (float k = 0.0f; k < m_line.length() && clear; k += 2.0f)
        {
            const Pnt3f q = m_line.place(k).at;
            const float x = q.x - b.at.x, y = q.y + 1.5f - b.at.y, z = q.z - b.at.z;
            clear = x * x + y * y + z * z > 5.2f * 5.2f;
        }
        if (clear)
            m_balloons.push_back(b);
        // so much time for each
        s += (std::max)(9.0f, 0.95f * p.speed);
    }
}

bool ParkGame::shoot(const Pnt3f &eye, const Pnt3f &way)
{
    if (!m_riding)
        return false;
    Balloon *best = nullptr;
    float least = 1.0f;
    for (Balloon &b : m_balloons)
    {
        if (b.popped >= 0.0f)
            continue;
        const Pnt3f to(b.at.x - eye.x, b.at.y - eye.y, b.at.z - eye.z);
        const float ahead = to.x * way.x + to.y * way.y + to.z * way.z;
        if (ahead < 1.0f || ahead > 120.0f)
            continue;
        const float x = to.x - way.x * ahead, y = to.y - way.y * ahead, z = to.z - way.z * ahead;
        // (a wide aim, a little wider far away: the seat shakes)
        const float off = sqrtf(x * x + y * y + z * z) / (3.0f + 0.035f * ahead);
        if (off < least)
        {
            least = off;
            best = &b;
        }
    }
    if (!best)
        return false;
    best->popped = m_seconds;
    ++m_popped;
    const int coins = (best->gold ? 12 : 3) + m_stars;
    m_rideCoins += coins;
    m_coins += coins;
    checkJobs();
    return true;
}

// The name of each part as the train comes to it.
void ParkGame::cryOut()
{
    const CoasterLine::Place p = m_line.place(m_distance);
    if (p.stretch == m_cryStretch)
        return;
    m_cryStretch = p.stretch;
    static const char *const cries[] = {
        "",       "Hold on!",  "Up! Down!",   "SPLASH!",          "LOOP!", "Round we go!",
        "Twist!", "GO GO GO!", "GIANT LOOP!", "Twist! And again!"};
    static_assert(sizeof(cries) / sizeof(cries[0]) == static_cast<size_t>(Part::Count), "each");
    const char *const cry = p.stretch == CoasterLine::kFirst - 1
                                ? "Here we go!"
                                : cries[static_cast<size_t>(partAt(p.stretch))];
    if (cry[0] == '\0')
        return;
    m_cry = cry;
    m_cryAt = m_seconds;
}

//************************************************************************
//
// * What is seen
//========================================================================
std::vector<Prop> ParkGame::boxes(const Pointed &pointed) const
{
    std::vector<Prop> out;
    if (m_line.empty())
        return out;
    const Scheme &scheme = kSchemes[static_cast<size_t>(m_colour)];
    const bool ghostPart = part(pointed.what) && pointed.stretch >= CoasterLine::kFirst &&
                           couldGo(pointed.what, pointed.stretch);
    if (ghostPart)
    {
        // that stretch as it would be, shining, in place of itself
        const size_t n = static_cast<size_t>(pointed.stretch);
        ParkGame after;
        after.m_colour = m_colour;
        after.m_parts = m_parts;
        after.m_parts[n - CoasterLine::kFirst] = partOf(pointed.what);
        after.m_line = m_line;
        after.m_line.build(m_plot, m_lift, after.m_parts);
        out.assign(m_standing.begin(), m_standing.begin() + static_cast<std::ptrdiff_t>(m_from[n]));
        const size_t first = out.size();
        after.rails(out, after.m_line, pointed.stretch, 0.75f);
        for (size_t i = first; i < out.size(); ++i)
        {
            out[i].colour[0] = static_cast<unsigned char>((out[i].colour[0] + 120) / 2);
            out[i].colour[1] = static_cast<unsigned char>((out[i].colour[1] + 2 * 255) / 3);
            out[i].colour[2] = static_cast<unsigned char>((out[i].colour[2] + 130) / 2);
        }
        out.insert(out.end(), m_standing.begin() + static_cast<std::ptrdiff_t>(m_from[n + 1]),
                   m_standing.end());
    }
    else
        out = m_standing;
    // where a part could go, or what is pointed at
    for (int n = CoasterLine::kFirst; n < CoasterLine::stretches(m_plot); ++n)
    {
        const bool here = n == pointed.stretch;
        if (!here && !pointed.open)
            continue;
        const bool fine = !part(pointed.what) || couldGo(pointed.what, n);
        // (yellow: something else is there and would go)
        const bool taken = part(pointed.what) && partAt(n) != Part::None;
        const Colour tint = !fine   ? Colour{240, 90, 70}
                            : taken ? Colour{250, 210, 70}
                                    : Colour{110, 240, 120};
        const Pnt3f mid = m_line.middle(n), last = m_line.middle(n - 1);
        const Pnt3f next = m_line.middle((n + 1) % CoasterLine::stretches(m_plot));
        const Frame f = facing(Pnt3f(mid.x, 0.0f, mid.z), next.x - last.x, next.z - last.z);
        for (int i = 0; i < 6; ++i)
            box(out, GameProps::paint(tint, here ? 0.9f : 0.45f), f, 0.0f, 0.25f,
                (static_cast<float>(i) - 2.5f) * 5.6f, here ? 9.0f : 5.0f, 0.3f, 3.0f);
    }
    // at night bulbs along both rails, their light running round with the train
    if (pointed.night)
    {
        static const Colour bulbs[] = {
            {255, 190, 60}, {255, 60, 50}, {60, 150, 255}, {255, 190, 60}, {240, 80, 220}};
        const int count = static_cast<int>(m_line.length() / 4.5f);
        const int run = static_cast<int>(m_seconds * 6.0f);
        for (int i = 0; i < count; ++i)
        {
            const Frame f = frameAt(m_line.place(4.5f * static_cast<float>(i)));
            const bool bright = (i + 5 * count - run % count) % 5 < 2;
            const Prop bulb =
                GameProps::paint(bulbs[static_cast<size_t>(i % 5)], bright ? 0.75f : 0.35f);
            for (const float x : {-1.95f, 1.95f})
                box(out, bulb, f, x, -0.1f, 0.0f, 0.45f, 0.45f, 0.9f);
        }
    }
    // the queue
    const CoasterLine::Place mid = m_line.place(CoasterLine::kStop - 14.0f);
    const float outward = mid.side.x * mid.at.x + mid.side.z * mid.at.z > 0.0f ? 1.0f : -1.0f;
    const Frame station = facing(mid.at, mid.forward.x, mid.forward.z);
    for (int i = 0; i < waiting() && i < 20; ++i)
    {
        const float row = static_cast<float>(i / 10), n = static_cast<float>(i % 10);
        const Frame at = station.moved(outward * (5.0f + 2.6f * row), 0.7f, 13.0f - 2.7f * n)
                             .turned(-outward * 90.0f);
        const float wave = m_stop > 0.0f ? 0.5f + 0.5f * sinf(7.0f * m_seconds + n) : 0.1f;
        person(out, at, shirt(m_guests + m_aboard + i), wave);
    }
    // the train; arms up where it falls
    for (int i = 0; i < m_carts; ++i)
    {
        const CoasterLine::Place p =
            m_line.place(m_distance - 2.6f - kCartLength * static_cast<float>(i));
        const int left = m_aboard - 2 * i;
        const float arms = m_stop <= 0.0f && p.forward.y < -0.2f ? 1.0f : 0.3f;
        // (from the front seat neither oneself nor who sits beside is seen)
        const int riders = m_riding && i == 0 ? 0 : (std::max)(0, (std::min)(2, left));
        coasterCart(out, frameAt(p).moved(0.0f, 0.2f, 0.0f), scheme.cart, m_guests + 2 * i, riders,
                    arms, i == 0);
        if (partAt(p.stretch) == Part::Splash && p.at.y < 2.2f && i < 4)
        {
            const Colour drops[] = {{235, 248, 255}, {150, 214, 250}};
            for (const float s : {-1.0f, 1.0f})
                burst(out, frameAt(p).point(2.4f * s, 0.0f, 0.0f),
                      0.18f + 0.1f * static_cast<float>(i), 0.8f, 9, 19.0f, 1.1f,
                      static_cast<int>(m_seconds * 9.0f) + 31 * i + (s > 0.0f ? 500 : 0), drops, 2,
                      0.25f);
        }
    }
    for (const Item &item : m_items)
    {
        Frame f;
        f.at = item.at;
        thing(out, item.thing, f.turned(item.turn), m_seconds);
    }
    // people walking round what there is to see
    const int walking =
        m_riding ? 6 : (std::min)(16, 2 + 2 * m_stars + static_cast<int>(m_items.size()) / 3);
    for (int i = 0; i < walking; ++i)
    {
        const float n = static_cast<float>(i);
        const Pnt3f middle = m_items.empty()
                                 ? Pnt3f(0.0f, 0.0f, 0.0f)
                                 : m_items[static_cast<size_t>(i * 7) % m_items.size()].at;
        const float round = 6.5f + 1.3f * static_cast<float>(i % 5);
        const float way = 0.34f * m_seconds * (i % 2 == 0 ? 1.0f : -1.0f) + 1.9f * n;
        const float s = i % 2 == 0 ? 1.0f : -1.0f;
        const Pnt3f at(middle.x + round * sinf(way), 0.12f * fabsf(sinf(6.0f * m_seconds + n)),
                       middle.z + round * cosf(way));
        person(out, facing(at, s * cosf(way), -s * sinf(way)), shirt(i), 0.12f);
    }
    int n = 0;
    for (const Balloon &b : m_balloons)
    {
        const Colour colour = b.gold ? Colour{255, 214, 70} : shirt(3 * ++n);
        if (b.popped >= 0.0f)
        {
            const Colour bits[] = {colour, {255, 255, 255}};
            burst(out, b.at, m_seconds - b.popped, 0.7f, 14, 16.0f, 0.8f, n, bits, 2, 0.7f);
        }
        else if (flatly(b.at, m_line.place(m_distance).at) < 130.0f)
            balloon(out, b.at, colour, b.gold ? 0.8f : 0.35f,
                    2.0f * m_seconds + static_cast<float>(n));
    }
    if (pointed.ghost)
    {
        const bool fine = fits(pointed.ghost->at);
        const size_t first = out.size();
        Frame f;
        f.at = pointed.ghost->at;
        thing(out, pointed.ghost->thing, f.turned(atan2f(-f.at.x, -f.at.z) * 57.29578f), m_seconds);
        const Colour tint = fine ? Colour{120, 255, 130} : Colour{255, 80, 60};
        for (size_t i = first; i < out.size(); ++i)
        {
            Prop &p = out[i];
            p.colour[0] = static_cast<unsigned char>((p.colour[0] + 2 * tint.r) / 3);
            p.colour[1] = static_cast<unsigned char>((p.colour[1] + 2 * tint.g) / 3);
            p.colour[2] = static_cast<unsigned char>((p.colour[2] + 2 * tint.b) / 3);
            p.glow = 0.5f;
        }
    }
    // a star, and at the last all night long
    const float since = finished() ? fmodf(sinceStar(), 7.0f) : sinceStar();
    if (since < 5.0f && (!finished() || sinceStar() < 60.0f))
    {
        const Colour fire[] = {{255, 214, 70}, {255, 110, 90}, {120, 220, 255}, {200, 130, 255}};
        const int round = static_cast<int>(sinceStar() / 7.0f);
        for (int i = 0; i < 5; ++i)
        {
            const float k = static_cast<float>(i + 5 * round);
            burst(out,
                  Pnt3f(80.0f * sinf(2.5f * k), 66.0f + 7.0f * fmodf(k, 5.0f),
                        70.0f * cosf(2.5f * k)),
                  since - 0.6f * static_cast<float>(i), 1.9f, 34, 66.0f, 2.6f, 700 + i + 5 * round,
                  fire, 4, 1.4f);
        }
    }
    return out;
}

//************************************************************************
//
// * data/park.txt
//========================================================================
std::string ParkGame::write() const
{
    std::ostringstream out;
    out << "park 1\n";
    out << "time " << static_cast<int>(m_seconds) << ' ' << static_cast<int>(m_finishedAt) << '\n';
    out << "coins " << m_coins << "\nguests " << m_guests << "\nstars " << m_stars << '\n';
    out << "coaster " << m_plot << ' ' << m_lift << ' ' << m_carts << ' ' << m_colour << '\n';
    out << "rides " << m_rides << ' ' << m_mostPopped << '\n';
    out << "parts";
    for (const Part part : m_parts)
        out << ' ' << static_cast<int>(part);
    out << "\njobs";
    for (int i = 0; i < kJobs; ++i)
        if (m_done[static_cast<size_t>(i)])
            out << ' ' << i;
    out << '\n';
    for (const Item &item : m_items)
        out << "item " << static_cast<int>(item.thing) << ' '
            << static_cast<int>(roundf(item.at.x * 10.0f)) << ' '
            << static_cast<int>(roundf(item.at.z * 10.0f)) << '\n';
    return out.str();
}

bool ParkGame::read(const std::string &text)
{
    std::istringstream all(text);
    std::string line;
    if (!std::getline(all, line) || line.rfind("park 1", 0) != 0)
        return false;
    ParkGame game;
    game.start();
    std::vector<Item> items;
    const auto kept = [](int v, int least, int most) {
        return (std::max)(least, (std::min)(most, v));
    };
    while (std::getline(all, line))
    {
        std::istringstream words(line);
        std::string what;
        std::vector<int> n;
        words >> what;
        for (int v = 0; n.size() < 64 && words >> v;)
            n.push_back(v);
        const auto at = [&n](size_t i) { return i < n.size() ? n[i] : 0; };
        if (what == "time")
        {
            game.m_seconds = static_cast<float>(kept(at(0), 0, 1000000));
            game.m_finishedAt = static_cast<float>(kept(at(1), 0, 1000000));
        }
        else if (what == "coins")
            game.m_coins = kept(at(0), 0, 1000000);
        else if (what == "guests")
            game.m_guests = kept(at(0), 0, 1000000);
        else if (what == "stars")
            game.m_stars = kept(at(0), 1, kStars);
        else if (what == "coaster")
        {
            game.m_plot = kept(at(0), 0, CoasterLine::kPlots - 1);
            game.m_lift = kept(at(1), 0, CoasterLine::kLifts - 1);
            game.m_carts = kept(at(2), 3, kMostCarts);
            game.m_colour = kept(at(3), 0, kColours - 1);
        }
        else if (what == "rides")
        {
            game.m_rides = kept(at(0), 0, 1000000);
            game.m_mostPopped = kept(at(1), 0, 1000);
        }
        else if (what == "parts")
        {
            game.m_parts.clear();
            for (const int v : n)
                game.m_parts.push_back(static_cast<Part>(kept(v, 0, CoasterLine::kParts - 1)));
        }
        else if (what == "jobs")
        {
            for (const int v : n)
                if (v >= 0 && v < kJobs)
                    game.m_done[static_cast<size_t>(v)] = true;
        }
        else if (what == "item" && n.size() == 3 && items.size() < 400)
        {
            Item item;
            item.thing = static_cast<Thing>(kept(n[0], 0, static_cast<int>(Thing::Count) - 1));
            item.at = Pnt3f(0.1f * static_cast<float>(kept(n[1], -2000, 2000)), 0.0f,
                            0.1f * static_cast<float>(kept(n[2], -2000, 2000)));
            item.turn = atan2f(-item.at.x, -item.at.z) * 57.29578f;
            items.push_back(item);
        }
    }
    game.rebuild();
    // (a file changed by hand may ask for what the train cannot pass)
    while (!game.m_line.runs())
    {
        game.m_parts[static_cast<size_t>(game.m_line.stuck() - CoasterLine::kFirst)] = Part::None;
        game.rebuild();
    }
    for (const Item &item : items)
        if (game.fits(item.at))
            game.m_items.push_back(item);
    game.m_scenery = game.countScenery();
    game.m_excitement = game.excites(game.m_line, game.m_scenery);
    game.m_distance = CoasterLine::kStop;
    game.m_stop = kBoarding;
    game.m_starAt = game.m_seconds - 100.0f;
    game.m_saidAt = game.m_jobAt = game.m_cryAt = game.m_rideEnded = game.m_seconds - 100.0f;
    *this = game;
    return true;
}
