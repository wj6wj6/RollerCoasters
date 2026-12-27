/************************************************************************
     File:        ParkGame.cpp

     Comment:     See ParkGame.h.

*************************************************************************/

#include "ParkGame.h"

#include <math.h>

#include <algorithm>

#include "PixelArt.h"

using namespace GameProps;

namespace
{
constexpr float kPull = 28.0f;   // units a second a second
constexpr float kLift = 13.0f;   // the chain's speed, and the slowest it goes
constexpr float kDrag = 0.0016f; // of the speed squared, a unit
constexpr float kFastest = 75.0f;
constexpr float kStation = 26.0f; // units before it to brake in
constexpr float kBoarding = 3.5f; // seconds
constexpr float kPark = 96.0f;    // how far from the middle things may stand
constexpr float kFlat = 13.0f;    // a stretch no higher has room for a hill
constexpr float kTallest = 88.0f; // of a control point that may still go up
constexpr float kEdge = 88.0f;    // how far out the track is pushed
constexpr float kNear = 48.0f;    // from the track, to count as scenery

struct Star
{
    int guests;
    float excitement;
};
constexpr Star kNeeds[ParkGame::kStars] = {
    {0, 0.0f}, {15, 3.0f}, {40, 4.5f}, {80, 6.0f}, {130, 7.5f}};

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
} // namespace

const ParkGame::Offer &ParkGame::offer(Buy what)
{
    static const Offer all[] = {{"Add a hill", 60, 1},  {"Taller", 80, 1},     {"Longer", 50, 1},
                                {"More seats", 150, 2}, {"Tree", 12, 1},       {"Flowers", 10, 1},
                                {"Lamp", 15, 1},        {"Food stall", 90, 2}, {"Fountain", 120, 3},
                                {"Big wheel", 350, 4}};
    static_assert(sizeof(all) / sizeof(all[0]) == static_cast<size_t>(Buy::Count), "one for each");
    return all[static_cast<size_t>(what)];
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

void ParkGame::start(const CTrack &track)
{
    look(track);
    m_distance = 0.0f;
    m_speed = 0.0f;
    m_stop = kBoarding;
}

void ParkGame::look(const CTrack &track)
{
    bool same = track.points.size() == m_points.size() && !m_path.empty();
    for (size_t i = 0; same && i < m_points.size(); ++i)
    {
        const Pnt3f &a = track.points[i].pos, &b = m_points[i];
        same = a.x == b.x && a.y == b.y && a.z == b.z;
    }
    if (same)
        return;
    const float part = m_path.empty() ? 0.0f : m_distance / m_path.length();
    m_points.clear();
    for (const ControlPoint &point : track.points)
        m_points.push_back(point.pos);
    m_path.build(track);
    m_distance = part * m_path.length();
    rate();
}

float ParkGame::speedAt(float distance) const
{
    if (m_speeds.empty())
        return 0.0f;
    const size_t i = static_cast<size_t>(m_path.wrapped(distance));
    return m_speeds[(std::min)(i, m_speeds.size() - 1)];
}

// Runs the train round once, as fast as the hills make it.
void ParkGame::rate()
{
    m_speeds.clear();
    Rating r;
    r.length = m_path.length();
    float square = kLift * kLift, top = -1000.0f;
    RidePath::Place last = m_path.place(0.0f);
    for (float s = 0.0f; s < r.length; s += 1.0f)
    {
        const RidePath::Place here = m_path.place(s);
        square -= 2.0f * kPull * (here.at.y - last.at.y) + 2.0f * kDrag * square;
        square = (std::max)(kLift * kLift, (std::min)(kFastest * kFastest, square));
        const float v = sqrtf(square);
        m_speeds.push_back(v);
        r.topSpeed = (std::max)(r.topSpeed, v);
        // the highest place since it last went up again
        top = here.at.y > last.at.y ? here.at.y : (std::max)(top, here.at.y);
        r.drop = (std::max)(r.drop, top - here.at.y);
        const float bow = m_path.place(s + 2.0f).forward.y - m_path.place(s - 2.0f).forward.y;
        if (1.0f + square * bow * 0.25f / kPull < 0.3f)
            r.air += 1.0f / v;
        r.side = (std::max)(r.side, square * here.bend / kPull);
        last = here;
    }
    for (const Item &item : m_items)
    {
        float close = 1000.0f;
        for (float s = 0.0f; s < r.length; s += 6.0f)
            close = (std::min)(close, flatly(m_path.place(s).at, item.at));
        if (close < kNear)
            r.scenery += worthOf(item.thing);
    }
    r.excitement = 3.0f * clamped((r.topSpeed - 16.0f) / 38.0f) + 2.5f * clamped(r.drop / 42.0f) +
                   1.5f * clamped(r.air / 3.0f) + 1.5f * clamped((r.length - 320.0f) / 260.0f) +
                   1.5f * clamped(static_cast<float>(r.scenery) / 16.0f) -
                   2.0f * clamped((r.side - 3.2f) / 3.0f);
    r.excitement = (std::max)(0.5f, r.excitement);
    m_rating = r;
}

void ParkGame::nextStar(int &guests, float &excitement) const
{
    guests = m_stars < kStars ? kNeeds[m_stars].guests : 0;
    excitement = m_stars < kStars ? kNeeds[m_stars].excitement : 0.0f;
}

// Back in the station: they pay, and one of them says what was good or what
// was missing most.
void ParkGame::arrive()
{
    const Rating &r = m_rating;
    if (m_aboard > 0)
    {
        int stalls = 0;
        for (const Item &item : m_items)
            stalls += item.thing == Thing::Stall ? 1 : 0;
        m_paid = m_aboard * (2 + static_cast<int>(1.3f * r.excitement) + (std::min)(4, 2 * stalls));
        m_coins += m_paid;
        m_guests += m_aboard;
        ++m_talk;
        struct Wish
        {
            float missing;
            const char *text;
        };
        const Wish wishes[] = {
            {1.3f * clamped((r.side - 3.2f) / 3.0f) + (r.side > 4.0f ? 1.0f : 0.0f),
             "My neck! That bend is too tight for that speed."},
            {1.0f - clamped(r.drop / 42.0f), "I want a bigger drop!"},
            {0.95f - clamped((r.topSpeed - 16.0f) / 38.0f), "It could go a lot faster."},
            {0.8f - clamped((r.length - 320.0f) / 260.0f), "Over already? Make it longer!"},
            {0.85f - clamped(static_cast<float>(r.scenery) / 16.0f),
             "Not much to look at. Some trees, maybe?"},
            {0.7f - clamped(r.air / 3.0f), "I like it when I float over a hill."}};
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
           r.excitement >= kNeeds[m_stars].excitement)
    {
        ++m_stars;
        m_starAt = m_seconds;
    }
    m_distance = 0.0f;
    m_speed = 0.0f;
    m_stop = kBoarding;
}

void ParkGame::advance(float seconds)
{
    if (m_path.empty())
        return;
    m_seconds += seconds;
    m_waiting = (std::min)(16.0f, m_waiting + (0.12f + 0.07f * m_rating.excitement) * seconds);
    if (m_stop > 0.0f)
    {
        m_stop -= seconds;
        if (m_stop > 0.0f)
            return;
        m_aboard = (std::min)(m_seats, static_cast<int>(m_waiting));
        m_waiting -= static_cast<float>(m_aboard);
    }
    const float left = m_path.length() - m_distance;
    float wanted = speedAt(m_distance);
    // slowly out of the station, and braked before it
    wanted = (std::min)(wanted, 5.0f + 0.9f * m_distance);
    if (left < kStation)
        wanted = (std::min)(wanted, 3.0f + left * 1.2f);
    m_speed = wanted;
    m_distance += m_speed * seconds;
    if (m_distance >= m_path.length() - 0.2f)
        arrive();
}

bool ParkGame::canBuy(Buy what, std::string &why) const
{
    const Offer &o = offer(what);
    std::vector<ControlPoint> points;
    for (const Pnt3f &at : m_points)
        points.push_back(ControlPoint(at));
    if (m_stars < o.stars)
        why = "Needs " + std::to_string(o.stars) + " stars";
    else if (m_coins < o.price)
        why = "Needs " + std::to_string(o.price) + " coins";
    else if (what == Buy::Seats && m_seats >= 15)
        why = "The train is as long as it gets";
    else if (!placed(what) && what != Buy::Seats && !change(what, points))
        why = "No room left for that";
    else
        return true;
    return false;
}

// What a piece bought does to the track; false when there is no room for it.
// The first and last points stay: the station is between them.
bool ParkGame::change(Buy what, std::vector<ControlPoint> &points)
{
    const int count = static_cast<int>(points.size());
    const auto at = [&points](int i) -> Pnt3f & { return points[static_cast<size_t>(i)].pos; };
    if (count < 8)
        return false;
    if (what == Buy::Hill)
    {
        // where it is lowest for longest
        int best = -1;
        float least = 4.0f * kFlat;
        for (int i = 3; i < count - 3; ++i)
        {
            const float around = at(i - 1).y + 2.0f * at(i).y + at(i + 1).y;
            if (around < least)
            {
                least = around;
                best = i;
            }
        }
        if (best < 0)
            return false;
        at(best).y += 26.0f;
        return true;
    }
    if (what == Buy::Taller)
    {
        // the highest hill, and a little of what is beside it
        int best = 2;
        for (int i = 2; i < count - 2; ++i)
            if (at(i).y > at(best).y)
                best = i;
        if (at(best).y > kTallest)
            return false;
        at(best).y += 15.0f;
        at(best - 1).y += 5.0f;
        return true;
    }
    // Longer: the side nearest to the middle bulges out, softly, so that no
    // bend gets tight, with a point more in its widest gap
    int best = -1;
    float least = kEdge - 6.0f;
    for (int i = 4; i < count - 4; ++i)
    {
        const float out = hypotf(at(i).x, at(i).z);
        if (out < least)
        {
            least = out;
            best = i;
        }
    }
    if (best < 0)
        return false;
    constexpr int kSpread = 4;
    for (int i = (std::max)(2, best - kSpread); i <= (std::min)(count - 3, best + kSpread); ++i)
    {
        const float part =
            0.5f + 0.5f * cosf(3.1415927f * static_cast<float>(i - best) / (kSpread + 1));
        const float out = (std::max)(1.0f, hypotf(at(i).x, at(i).z));
        const float to = (std::min)((std::max)(out, kEdge), out + 24.0f * part);
        at(i).x *= to / out;
        at(i).z *= to / out;
    }
    int widest = 2;
    for (int i = 2; i < count - 3; ++i)
        if (flatly(at(i), at(i + 1)) > flatly(at(widest), at(widest + 1)))
            widest = i;
    // on the curve through its four neighbours, not on the straight line
    const Pnt3f a = at(widest - 1), b = at(widest), c = at(widest + 1), d = at(widest + 2);
    const auto between = [](float p, float q, float r, float t) {
        return 0.5625f * (q + r) - 0.0625f * (p + t);
    };
    points.insert(
        points.begin() + widest + 1,
        ControlPoint(Pnt3f(between(a.x, b.x, c.x, d.x), (std::max)(4.0f, (std::min)(b.y, c.y)),
                           between(a.z, b.z, c.z, d.z))));
    return true;
}

bool ParkGame::buy(Buy what, CTrack &track)
{
    std::string why;
    look(track);
    if (!canBuy(what, why) || placed(what))
        return false;
    if (what == Buy::Seats)
        m_seats += 5;
    else
        change(what, track.points);
    m_coins -= offer(what).price;
    look(track);
    return true;
}

bool ParkGame::fits(const Pnt3f &at) const
{
    if (hypotf(at.x, at.z) > kPark)
        return false;
    for (const Item &item : m_items)
        if (flatly(item.at, at) < 4.5f)
            return false;
    for (float s = 0.0f; s < m_path.length(); s += 3.0f)
    {
        const Pnt3f on = m_path.place(s).at;
        if (on.y < 13.0f && flatly(on, at) < 5.5f)
            return false;
    }
    return true;
}

bool ParkGame::place(Buy what, const Pnt3f &at)
{
    std::string why;
    if (!placed(what) || !canBuy(what, why) || !fits(at))
        return false;
    Item item;
    item.thing = static_cast<Thing>(static_cast<int>(what) - static_cast<int>(Buy::Tree));
    item.at = Pnt3f(at.x, 0.0f, at.z);
    // it faces the park's middle
    item.turn = atan2f(-at.x, -at.z) * 57.29578f;
    m_items.push_back(item);
    m_coins -= offer(what).price;
    rate();
    return true;
}

std::vector<Prop> ParkGame::boxes(const Item *ghost, float trainLength) const
{
    std::vector<Prop> out;
    if (m_path.empty())
        return out;
    const Prop post = paint({150, 112, 70}), plank = paint({176, 134, 84});
    const Prop roof = paint({206, 62, 52}), white = paint({246, 242, 232});
    // posts under the track
    const float every = 13.0f;
    for (float s = 0.0f; s < m_path.length(); s += every)
    {
        const RidePath::Place p = m_path.place(s);
        if (p.at.y > 1.5f)
            box(out, post, facing(p.at, p.forward.x, p.forward.z), 0.0f, -0.5f * p.at.y - 0.3f,
                0.0f, 1.0f, p.at.y - 0.6f, 1.0f);
    }
    // the station, on the outside of the track
    const RidePath::Place start = m_path.place(-6.0f);
    const float outward =
        start.side.x * start.at.x + start.side.z * start.at.z > 0.0f ? 1.0f : -1.0f;
    const Frame station = facing(start.at, start.forward.x, start.forward.z);
    box(out, plank, station, outward * 5.6f, -0.2f, 0.0f, 6.5f, 0.6f, 24.0f);
    box(out, post, station, outward * 5.6f, -0.5f * start.at.y - 0.3f, 0.0f, 5.6f,
        (std::max)(0.2f, start.at.y - 0.4f), 23.0f);
    for (const float z : {-11.0f, 11.0f})
        box(out, white, station, outward * 8.0f, 4.2f, z, 0.7f, 8.4f, 0.7f);
    box(out, roof, station, outward * 6.2f, 8.6f, 0.0f, 8.0f, 0.7f, 25.0f);
    box(out, white, station, outward * 6.2f, 9.2f, 0.0f, 4.0f, 0.6f, 25.0f);
    // the queue on it
    for (int i = 0; i < waiting() && i < 16; ++i)
    {
        const float row = static_cast<float>(i / 8), n = static_cast<float>(i % 8);
        const Frame at = station.moved(outward * (4.2f + 2.2f * row), 0.1f, 9.5f - 2.6f * n)
                             .turned(-outward * 90.0f);
        const float wave = m_stop > 0.0f ? 0.5f + 0.5f * sinf(7.0f * m_seconds + n) : 0.1f;
        person(out, at, shirt(m_guests + m_aboard + i), wave);
    }
    // more carts behind the train
    for (int i = 0; i < (m_seats - 5); ++i)
    {
        const RidePath::Place p =
            m_path.place(m_distance - trainLength - 5.2f * static_cast<float>(i + 1));
        Frame f;
        f.at = p.at;
        f.side = p.side;
        f.up = p.up;
        f.forward = p.forward;
        cart(out, f.moved(0.0f, 0.3f, 0.0f), {236, 176, 52}, shirt(40 + i));
    }
    for (const Item &item : m_items)
    {
        Frame f;
        f.at = item.at;
        thing(out, item.thing, f.turned(item.turn), m_seconds);
    }
    // people walking round what there is to see
    const int walking = (std::min)(14, 2 + 2 * m_stars + static_cast<int>(m_items.size()) / 3);
    for (int i = 0; i < walking; ++i)
    {
        const float n = static_cast<float>(i);
        const Pnt3f middle = m_items.empty()
                                 ? Pnt3f(0.0f, 0.0f, 0.0f)
                                 : m_items[static_cast<size_t>(i * 7) % m_items.size()].at;
        const float round = 6.5f + 1.3f * static_cast<float>(i % 5);
        const float way = 0.34f * m_seconds * (i % 2 == 0 ? 1.0f : -1.0f) + 1.9f * n;
        const float s = i % 2 == 0 ? 1.0f : -1.0f;
        Pnt3f at(middle.x + round * sinf(way), 0.12f * fabsf(sinf(6.0f * m_seconds + n)),
                 middle.z + round * cosf(way));
        person(out, facing(at, s * cosf(way), -s * sinf(way)), shirt(i), 0.12f);
    }
    if (ghost)
    {
        const bool fine = fits(ghost->at);
        std::vector<Prop> shown;
        Frame f;
        f.at = ghost->at;
        thing(shown, ghost->thing, f.turned(atan2f(-ghost->at.x, -ghost->at.z) * 57.29578f),
              m_seconds);
        for (Prop &p : shown)
        {
            const Colour tint = fine ? Colour{120, 255, 130} : Colour{255, 80, 60};
            p.colour[0] = static_cast<unsigned char>((p.colour[0] + 2 * tint.r) / 3);
            p.colour[1] = static_cast<unsigned char>((p.colour[1] + 2 * tint.g) / 3);
            p.colour[2] = static_cast<unsigned char>((p.colour[2] + 2 * tint.b) / 3);
            p.glow = 0.5f;
            out.push_back(p);
        }
    }
    if (sinceStar() < 5.0f)
    {
        const Colour fire[] = {{255, 214, 70}, {255, 110, 90}, {120, 220, 255}, {200, 130, 255}};
        for (int i = 0; i < 5; ++i)
        {
            const float n = static_cast<float>(i);
            burst(out, Pnt3f(50.0f * sinf(2.5f * n), 48.0f + 6.0f * n, 40.0f * cosf(2.5f * n)),
                  sinceStar() - 0.6f * n, 1.8f, 34, 60.0f, 2.4f, 700 + i, fire, 4, 1.4f);
        }
    }
    return out;
}
