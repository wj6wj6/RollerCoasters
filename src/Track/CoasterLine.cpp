/************************************************************************
     File:        CoasterLine.cpp

     Comment:     See CoasterLine.h.

*************************************************************************/

#include "CoasterLine.h"

#include <math.h>

#include <algorithm>

namespace
{
constexpr float kTurn = 6.2831853f;
constexpr float kPull = 14.0f;   // units a second a second
constexpr float kBase = 5.0f;    // the rails' height between the parts
constexpr float kChain = 11.0f;  // the lift's speed
constexpr float kRub = 0.022f;   // height lost on each unit of track
constexpr float kAir = 0.00045f; // ... and this much of the height left
constexpr float kLaunch = 18.0f; // height a launch gives
constexpr float kMostHeight = 66.0f;
constexpr float kSlowest = 5.0f;

float eased(float t)
{
    t = (std::max)(0.0f, (std::min)(1.0f, t));
    return t * t * (3.0f - 2.0f * t);
}

Pnt3f sum(const Pnt3f &a, float x, const Pnt3f &b, float y, const Pnt3f &c, float z)
{
    return Pnt3f(a.x * x + b.x * y + c.x * z, a.y * x + b.y * y + c.y * z,
                 a.z * x + b.z * y + c.z * z);
}

Pnt3f operator-(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

// How far out the way over the ground is, all round; to be scaled.
float outline(int plot, float a)
{
    if (plot == 0) // an oval
        return 1.0f / sqrtf(0.55f * cosf(a) * cosf(a) + sinf(a) * sinf(a));
    if (plot == 1) // a bean
        return 1.0f + 0.13f * cosf(2.0f * a) + 0.07f * sinf(3.0f * a);
    return 1.0f + 0.2f * cosf(3.0f * a + 1.5707963f) + 0.04f * cosf(2.0f * a); // a clover leaf
}
} // namespace

const CoasterLine::Kind &CoasterLine::kind(Part part)
{
    static const Kind all[] = {{"Nothing", 0.0f, 0.0f, 0},     {"Hill", 9.0f, 1.0f, 0},
                               {"Bunny hops", 9.0f, 0.9f, 0},  {"Splash", 7.0f, 1.0f, 0},
                               {"Loop", 28.0f, 1.8f, 1},       {"Helix", 20.0f, 1.6f, 0},
                               {"Corkscrew", 17.0f, 1.9f, 1},  {"Launch", 1.0f, 0.9f, 0},
                               {"Giant loop", 41.0f, 2.7f, 1}, {"Double screw", 19.0f, 2.6f, 2}};
    static_assert(sizeof(all) / sizeof(all[0]) == static_cast<size_t>(Part::Count), "one for each");
    return all[static_cast<size_t>(part)];
}

int CoasterLine::stretches(int plot)
{
    return plot <= 0 ? 10 : plot == 1 ? 14 : 18;
}

float CoasterLine::liftHeight(int lift)
{
    return 26.0f + 10.0f * static_cast<float>((std::max)(0, (std::min)(kLifts - 1, lift)));
}

//************************************************************************
//
// * The way over the ground
//========================================================================
void CoasterLine::layGround(int plot)
{
    if (plot == m_plot)
        return;
    m_plot = plot;
    constexpr int kFine = 2880;
    std::vector<Pnt3f> round;
    std::vector<float> away{0.0f};
    // (the station on the side toward the viewer)
    for (int i = 0; i <= kFine; ++i)
    {
        const float a = 1.05f + kTurn * static_cast<float>(i) / kFine;
        const float r = outline(plot, a);
        round.push_back(Pnt3f(r * cosf(a), 0.0f, r * sinf(a)));
        if (i > 0)
            away.push_back(away.back() + apart(round.back(), round[round.size() - 2]));
    }
    const int length = stretches(plot) * static_cast<int>(kStretch);
    const float scale = static_cast<float>(length) / away.back();
    m_ground.assign(static_cast<size_t>(length), Ground());
    size_t i = 0;
    for (int n = 0; n < length; ++n)
    {
        const float wanted = static_cast<float>(n) / scale;
        while (i + 2 < away.size() && away[i + 1] < wanted)
            ++i;
        const float t = (wanted - away[i]) / (std::max)(1e-6f, away[i + 1] - away[i]);
        m_ground[static_cast<size_t>(n)].at =
            sum(round[i], scale * (1.0f - t), round[i + 1], scale * t, Pnt3f(), 0.0f);
    }
    const auto at = [&](int n) -> Ground & {
        return m_ground[static_cast<size_t>((n + length) % length)];
    };
    for (int n = 0; n < length; ++n)
    {
        Ground &g = at(n);
        g.forward = at(n + 1).at - at(n - 1).at;
        g.forward.normalize();
        g.left = Pnt3f(g.forward.z, 0.0f, -g.forward.x);
    }
    for (int n = 0; n < length; ++n)
        at(n).bend = dot(at(n + 4).forward - at(n - 4).forward, at(n).left) / 8.0f;
}

CoasterLine::Ground CoasterLine::ground(float along) const
{
    const auto count = static_cast<float>(m_ground.size());
    const float at = along - count * floorf(along / count);
    const size_t i = static_cast<size_t>(at) % m_ground.size();
    const float t = at - floorf(at);
    const Ground &a = m_ground[i], &b = m_ground[(i + 1) % m_ground.size()];
    Ground g;
    g.at = sum(a.at, 1.0f - t, b.at, t, Pnt3f(), 0.0f);
    g.forward = sum(a.forward, 1.0f - t, b.forward, t, Pnt3f(), 0.0f);
    g.forward.normalize();
    g.left = Pnt3f(g.forward.z, 0.0f, -g.forward.x);
    g.bend = a.bend + (b.bend - a.bend) * t;
    return g;
}

Pnt3f CoasterLine::middle(int stretch) const
{
    return ground((static_cast<float>(stretch) + 0.5f) * kStretch).at;
}

int CoasterLine::nearest(const Pnt3f &on, float most) const
{
    int best = -1;
    for (size_t i = kFirst * static_cast<size_t>(kStretch); i < m_ground.size(); ++i)
    {
        const float away = hypotf(m_ground[i].at.x - on.x, m_ground[i].at.z - on.z);
        if (away < most)
        {
            most = away;
            best = static_cast<int>(static_cast<float>(i) / kStretch);
        }
    }
    return best;
}

//************************************************************************
//
// * The parts' shapes
//========================================================================
void CoasterLine::shape(int stretch, Part part, int lift, float height,
                        std::vector<Spot> &out) const
{
    const float start = static_cast<float>(stretch) * kStretch;
    // the side with the most room: toward the middle of the park
    const Ground half = ground(start + 0.5f * kStretch);
    const float in = dot(half.left, half.at) < 0.0f ? 1.0f : -1.0f;
    // so far along the stretch, to the inside, and up from the base; the way
    // up for the riders in the same three
    const auto put = [&](float ahead, float inward, float up, bool upright, float hintAhead,
                         float hintIn, float hintUp) {
        const Ground g = ground(start + ahead);
        const Pnt3f high(0.0f, 1.0f, 0.0f);
        Spot s;
        s.at = g.at + g.left * (in * inward) + high * (kBase + up);
        s.hint = sum(g.forward, hintAhead, g.left, in * hintIn, high, hintUp);
        s.bend = g.bend;
        s.upright = upright;
        s.stretch = stretch;
        out.push_back(s);
    };
    const auto plain = [&](float ahead, float up) { put(ahead, 0.0f, up, true, 0.0f, 0.0f, 1.0f); };
    if (stretch >= 1 && stretch < kFirst) // the lift hill, three stretches long
    {
        const float high = liftHeight(lift);
        const float before = static_cast<float>(stretch - 1) * kStretch;
        for (int i = 0; i < 76; ++i)
        {
            const float ahead = kStretch * static_cast<float>(i) / 76.0f, a = before + ahead;
            // up in 44 units; down steeply first, then long and softly out
            const float t = (std::max)(0.0f, (a - 52.0f) / (3.0f * kStretch - 52.0f)), u = 1.0f - t;
            const float left = u * u * u * u * (1.0f + 4.0f * t);
            plain(ahead, high * (a < 52.0f ? eased((a - 3.0f) / 44.0f) : left));
        }
        return;
    }
    switch (part)
    {
    case Part::Hill: {
        const float high = (std::min)(17.0f, 0.55f * height);
        for (int i = 0; i < 60; ++i)
        {
            const float t = static_cast<float>(i) / 60.0f;
            plain(kStretch * t, high * 0.5f * (1.0f - cosf(kTurn * t)));
        }
        break;
    }
    case Part::Hops: {
        const float high = (std::min)(6.0f, 0.4f * height);
        for (int i = 0; i < 72; ++i)
        {
            const float t = static_cast<float>(i) / 72.0f;
            plain(kStretch * t, high * 0.5f * (1.0f - cosf(2.0f * kTurn * t)));
        }
        break;
    }
    case Part::Splash:
        for (int i = 0; i < 60; ++i)
        {
            const float a = kStretch * static_cast<float>(i) / 60.0f;
            plain(a, -3.7f * eased(a / 11.0f) * eased((kStretch - a) / 11.0f));
        }
        break;
    case Part::Loop:
    case Part::BigLoop: {
        // round with a wide foot and a narrow head; as it goes round it
        // moves over, to miss itself
        const float r = part == Part::Loop ? 9.0f : 13.2f;
        constexpr int kSteps = 180;
        const float lead = 0.5f * (kStretch - 0.65f * 0.5f * kTurn * r);
        const float whole = 2.0f * lead + 1.35f * kTurn * r;
        const auto aside = [&](float gone) { return -2.7f * sinf(kTurn * gone / whole); };
        for (int i = 0; i < 8; ++i)
        {
            const float a = lead * static_cast<float>(i) / 8.0f;
            put(a, aside(a), 0.0f, false, 0.0f, 0.0f, 1.0f);
        }
        float a = lead, y = 0.0f, gone = lead;
        for (int i = 0; i < kSteps; ++i)
        {
            const float turn = kTurn * (static_cast<float>(i) + 0.5f) / kSteps;
            const float piece = r * (1.35f + 0.65f * cosf(turn)) * kTurn / kSteps;
            put(a, aside(gone), y, false, -sinf(turn), 0.0f, cosf(turn));
            a += piece * cosf(turn);
            y += piece * sinf(turn);
            gone += piece;
        }
        for (int i = 0; i < 8; ++i)
        {
            const float on = lead * static_cast<float>(i) / 8.0f;
            put(kStretch - lead + on, aside(gone + on), 0.0f, false, 0.0f, 0.0f, 1.0f);
        }
        break;
    }
    case Part::Helix: {
        // up, twice round to the inside and down, and out under itself
        constexpr float kRadius = 11.0f, kUp = 13.0f, kFrom = 20.0f;
        for (int i = 0; i < 40; ++i)
        {
            const float a = kFrom * static_cast<float>(i) / 40.0f;
            put(a, 0.0f, 16.0f * eased(a / kUp), true, 0.0f, 0.55f * eased((a - 12.0f) / 8.0f),
                1.0f);
        }
        for (int i = 0; i < 200; ++i)
        {
            const float t = static_cast<float>(i) / 200.0f, turn = 2.0f * kTurn * t;
            put(kFrom + kRadius * sinf(turn), kRadius * (1.0f - cosf(turn)), 16.0f - 12.0f * t,
                false, -0.55f * sinf(turn), 0.55f * cosf(turn), 1.0f);
        }
        for (int i = 0; i < 40; ++i)
        {
            const float t = static_cast<float>(i) / 40.0f;
            put(kFrom + (kStretch - kFrom) * t, 0.0f, 4.0f * (1.0f - eased(t)), true, 0.0f,
                0.55f * (1.0f - eased(3.0f * t)), 1.0f);
        }
        break;
    }
    case Part::Screw:
    case Part::DoubleScrew: {
        const float turns = part == Part::Screw ? 1.0f : 2.0f;
        const float r = part == Part::Screw ? 6.5f : 5.6f;
        const int steps = part == Part::Screw ? 120 : 200;
        for (int i = 0; i < steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            // (it starts and ends turning softly)
            const float soft = t - 0.6f * sinf(kTurn * t) / kTurn;
            const float turn = kTurn * turns * soft;
            put(kStretch * t, r * sinf(turn), r * (1.0f - cosf(turn)), false, 0.0f, -sinf(turn),
                cosf(turn));
        }
        break;
    }
    case Part::None:
    case Part::Launch:
    case Part::Count:
        for (int i = 0; i < 38; ++i)
            plain(static_cast<float>(i), 0.0f);
        break;
    }
}

//************************************************************************
//
// * Putting it together
//========================================================================
void CoasterLine::build(int plot, int lift, const std::vector<Part> &parts, bool judge)
{
    layGround(plot);
    const int count = stretches(plot);
    std::vector<Part> all(static_cast<size_t>(count), Part::None);
    for (size_t i = 0; i < parts.size() && i + kFirst < all.size(); ++i)
        all[i + kFirst] = parts[i];
    m_stuck = -1;
    m_energy.assign(static_cast<size_t>(count), 0.0f);
    std::vector<Spot> spots;
    // The height left where each stretch begins says how high its hill is,
    // so they are shaped one after the other.
    float height = 0.0f;
    for (int n = 0; n < count; ++n)
    {
        const Part part = all[static_cast<size_t>(n)];
        if (n == kFirst)
            height = liftHeight(lift) - 1.5f;
        m_energy[static_cast<size_t>(n)] = height;
        if (n >= kFirst && part != Part::None && height < kind(part).needs && m_stuck < 0)
        {
            m_stuck = n;
            m_stuckWith = height;
        }
        const size_t from = spots.size();
        shape(n, part, lift, height, spots);
        float gone = 0.0f;
        for (size_t i = from + 1; i < spots.size(); ++i)
            gone += apart(spots[i].at, spots[i - 1].at);
        if (n >= kFirst)
        {
            height = (std::max)(1.0f, height * (1.0f - kAir * gone) - kRub * gone);
            if (part == Part::Launch)
                height = (std::min)(kMostHeight, height + kLaunch);
        }
    }
    m_facts = Facts();
    thrills(all, lift);
    if (judge)
        return;
    // measured, and put a unit apart
    std::vector<float> away{0.0f};
    for (size_t i = 1; i <= spots.size(); ++i)
        away.push_back(away.back() + apart(spots[i % spots.size()].at, spots[i - 1].at));
    m_facts.length = away.back();
    const size_t places = static_cast<size_t>(floorf(m_facts.length));
    const float step = m_facts.length / static_cast<float>(places);
    m_places.assign(places, Place());
    std::vector<Pnt3f> hints(places);
    std::vector<float> bends(places);
    m_begins.assign(static_cast<size_t>(count), 0.0f);
    size_t i = 0;
    int last = 0;
    for (size_t n = 0; n < places; ++n)
    {
        const float wanted = static_cast<float>(n) * step;
        while (i + 1 < spots.size() && away[i + 1] < wanted)
            ++i;
        const float t = (wanted - away[i]) / (std::max)(1e-6f, away[i + 1] - away[i]);
        const Spot &a = spots[i], &b = spots[(i + 1) % spots.size()];
        Place &p = m_places[n];
        p.at = sum(a.at, 1.0f - t, b.at, t, Pnt3f(), 0.0f);
        p.stretch = a.stretch;
        hints[n] = sum(a.hint, 1.0f - t, b.hint, t, Pnt3f(), 0.0f);
        bends[n] = a.upright ? a.bend : 0.0f;
        for (; last < p.stretch; ++last)
            m_begins[static_cast<size_t>(last + 1)] = wanted;
    }
    for (size_t n = 0; n < places; ++n)
    {
        m_places[n].forward =
            m_places[(n + 1) % places].at - m_places[(n + places - 1) % places].at;
        m_places[n].forward.normalize();
    }
    run(lift, all);
    // the rails lean into the bends, as much as the speed there asks for
    for (size_t n = 0; n < places; ++n)
    {
        const Pnt3f &f = m_places[n].forward;
        const float v = m_places[n].speed;
        const float lean = (std::max)(-0.8f, (std::min)(0.8f, 0.7f * v * v * bends[n] / kPull));
        hints[n] = hints[n] + Pnt3f(f.z, 0.0f, -f.x) * lean;
    }
    constexpr int kSoft = 5;
    const int whole = static_cast<int>(places);
    for (int n = 0; n < whole; ++n)
    {
        Pnt3f up(0.0f, 0.0f, 0.0f);
        for (int k = -kSoft; k <= kSoft; ++k)
            up = up + hints[static_cast<size_t>((n + k + whole) % whole)];
        Place &p = m_places[static_cast<size_t>(n)];
        up = up - p.forward * dot(up, p.forward);
        up.normalize();
        p.up = up;
        // (left is up x forward)
        p.side =
            Pnt3f(up.y * p.forward.z - up.z * p.forward.y, up.z * p.forward.x - up.x * p.forward.z,
                  up.x * p.forward.y - up.y * p.forward.x);
    }
    measure();
}

// How fast the train is everywhere, once round from the station.
void CoasterLine::run(int lift, const std::vector<Part> &parts)
{
    const size_t places = m_places.size();
    const float step = m_facts.length / static_cast<float>(places);
    const float top = kBase + liftHeight(lift);
    float square = 0.0f;
    bool lifted = false;
    const size_t from = static_cast<size_t>(kStop / step);
    for (size_t k = 0; k < places; ++k)
    {
        const size_t n = (from + k) % places;
        Place &p = m_places[n];
        const Place &before = m_places[(n + places - 1) % places];
        const float gone = static_cast<float>(k) * step, left = m_facts.length - gone;
        if (!lifted)
        {
            // out of the station, and up the chain
            square = (std::min)(kChain * kChain, 4.0f + 2.0f * 4.0f * gone);
            lifted = p.at.y > top - 0.4f;
        }
        else
        {
            const float height = square / (2.0f * kPull);
            square += 2.0f * kPull * (before.at.y - p.at.y - step * (kRub + kAir * height));
            if (parts[static_cast<size_t>(p.stretch)] == Part::Launch)
                square += 2.0f * kPull * kLaunch * step / kStretch;
            square = (std::min)(square, 2.0f * kPull * kMostHeight);
        }
        float v = sqrtf((std::max)(kSlowest * kSlowest, square));
        if (!lifted)
            v = sqrtf(square);
        if (left < kStop) // the brakes are all in the station's stretch
        {
            v = (std::min)(v, 2.0f + sqrtf(2.0f * 27.0f * left));
            square = (std::min)(square, v * v);
        }
        p.speed = v;
    }
}

void CoasterLine::measure()
{
    Facts &f = m_facts;
    const size_t places = m_places.size();
    const float step = f.length / static_cast<float>(places);
    for (size_t n = 0; n < places; ++n)
    {
        const Place &p = m_places[n];
        f.seconds += step / p.speed;
        f.topSpeed = (std::max)(f.topSpeed, p.speed);
        f.high = (std::max)(f.high, p.at.y);
        // what the seat pushes with: the rest of the pull once the track
        // has had what it needs to bend
        const Pnt3f turn =
            m_places[(n + 2) % places].forward - m_places[(n + places - 2) % places].forward;
        const float push = p.up.y * kPull + p.speed * p.speed * dot(turn, p.up) / (4.0f * step);
        if (push < 0.25f * kPull)
            f.floating += step / p.speed;
    }
}

void CoasterLine::thrills(const std::vector<Part> &parts, int lift)
{
    Facts &f = m_facts;
    // a part seen before thrills less, and least right after itself
    int seen[kParts] = {}, row = 0;
    f.thrill = 0.9f + 0.55f * static_cast<float>(lift);
    for (size_t n = kFirst; n < parts.size(); ++n)
    {
        const Part part = parts[n];
        if (part == Part::None)
        {
            row = 0;
            continue;
        }
        int &times = seen[static_cast<size_t>(part)];
        const float again[] = {1.0f, 0.55f, 0.3f};
        float thrill = kind(part).thrill * again[(std::min)(times, 2)];
        const bool same = n > kFirst && parts[n - 1] == part;
        if (same)
            thrill *= 0.6f;
        // (fast through it is better)
        const float height = m_energy[n];
        thrill *= 0.8f + 0.4f * (std::min)(1.0f, height / 50.0f);
        // different parts without a rest between carry each other
        row = same ? 1 : row + 1;
        thrill *= 1.0f + 0.04f * static_cast<float>((std::min)(5, row - 1));
        f.inARow = (std::max)(f.inARow, row);
        f.thrill += thrill;
        f.kinds += times == 0 ? 1 : 0;
        f.over += kind(part).over;
        ++times;
    }
}

float CoasterLine::energy(int stretch) const
{
    return stretch >= 0 && static_cast<size_t>(stretch) < m_energy.size()
               ? m_energy[static_cast<size_t>(stretch)]
               : 0.0f;
}

float CoasterLine::begins(int stretch) const
{
    return stretch >= 0 && static_cast<size_t>(stretch) < m_begins.size()
               ? m_begins[static_cast<size_t>(stretch)]
               : m_facts.length;
}

float CoasterLine::wrapped(float distance) const
{
    return m_facts.length <= 0.0f ? 0.0f
                                  : distance - m_facts.length * floorf(distance / m_facts.length);
}

CoasterLine::Place CoasterLine::place(float distance) const
{
    if (m_places.empty())
        return Place();
    const size_t count = m_places.size();
    const float at = wrapped(distance) / m_facts.length * static_cast<float>(count);
    const size_t i = static_cast<size_t>(at) % count;
    const float t = at - floorf(at);
    const Place &a = m_places[i], &b = m_places[(i + 1) % count];
    Place p;
    p.at = sum(a.at, 1.0f - t, b.at, t, Pnt3f(), 0.0f);
    p.forward = sum(a.forward, 1.0f - t, b.forward, t, Pnt3f(), 0.0f);
    p.forward.normalize();
    p.up = sum(a.up, 1.0f - t, b.up, t, Pnt3f(), 0.0f);
    p.up = p.up - p.forward * dot(p.up, p.forward);
    p.up.normalize();
    p.side = Pnt3f(p.up.y * p.forward.z - p.up.z * p.forward.y,
                   p.up.z * p.forward.x - p.up.x * p.forward.z,
                   p.up.x * p.forward.y - p.up.y * p.forward.x);
    p.speed = a.speed + (b.speed - a.speed) * t;
    p.stretch = a.stretch;
    return p;
}
