/************************************************************************
     File:        SmashGame.cpp

     Comment:     See SmashGame.h.

*************************************************************************/

#include "SmashGame.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"
#include "PixelArt.h"

using namespace GameProps;

namespace
{
constexpr float kStep = 1.0f / 120.0f;
constexpr float kPull = 32.0f;    // units a second a second
constexpr float kCarLong = 6.6f;  // from one car to the next
constexpr float kLipX = -34.0f;   // where the rails end
constexpr float kFootX = -52.0f;  // where the slope comes down to the ground
constexpr float kBlock = 4.0f;    // edge length of a castle's block
constexpr float kCastleX = 30.0f; // its first column
constexpr float kWaits = 6.5f;    // seconds at most for things to fall
constexpr float kCarMass = 5.0f;
constexpr float kFirm = 8.0f;     // a blow that breaks a block out of the wall
constexpr float kStacked = 26.0f; // the same from above: walls bear weight
constexpr float kRound = 8.1f;    // the blocks this near share the weight
constexpr float kHolds = 0.7f;    // of them must stand for what is above
constexpr float kTough = 0.1f;    // of the speed that takes, for one as heavy

// A castle in layers from the ground up, each a plan of rows (along z) of
// columns (along x): S stone, W wood, T TNT, G gold, a dot for nothing.
struct Castle
{
    const char *name;
    int wide, deep;
    std::vector<const char *> plan; // layer by layer, `deep` rows each
};
const std::vector<Castle> &castles()
{
    static const std::vector<Castle> all = {
        {"The Watchtower",
         4,
         3,
         {"SWWS", "W..W", "SWWS", "SWWS", "W..W", "SWWS", "SSSS", "STTS", "SSSS", "S..S", ".WW.",
          "S..S", "S..S", ".GG.", "S..S"}},
        {"The Powder House", 6, 5, {"WWWWWW", "W....W", "W.TT.W", "W....W", "WWWWWW",
                                    "WWWWWW", "W....W", "W.TT.W", "W....W", "WWWWWW",
                                    "WWWWWW", "W....W", "W.TT.W", "W....W", "WWWWWW",
                                    "WWWWWW", "WWWWWW", "WWWWWW", "WWWWWW", "WWWWWW",
                                    "S.S.S.", "......", "..GG..", "......", "S.S.S."}},
        {"Two Towers",
         8,
         3,
         {"SSS..SSS", "S.SWWS.S", "SSS..SSS", "SSS..SSS", "S.SWWS.S", "SSS..SSS", "SSS..SSS",
          "STS..STS", "SSS..SSS", "WWWWWWWW", "WWWWWWWW", "WWWWWWWW", "S.S..S.S", ".G....G.",
          "S.S..S.S"}},
        {"The Long Hall",
         11,
         3,
         {"SSSSSSSSSSS", "W.........W", "SSSSSSSSSSS", "S.S.S.S.S.S", "..T..T..T..", "S.S.S.S.S.S",
          "WWWWWWWWWWW", "WWWWTWWWWWW", "WWWWWWWWWWW", "S....S....S", ".....G.....",
          "S....S....S"}},
        {"The King's Castle", 8, 5, {"SSS..SSS", "S......S", "S..SS..S", "S......S", "SSSSSSSS",
                                     "SSSWWSSS", "S......S", "S..ST..S", "S......S", "SSSSSSSS",
                                     "SSSSSSSS", "S......S", "S..TS..S", "S......S", "SSSSSSSS",
                                     "S.S..S.S", "........", "S..SS..S", "........", "S.S..S.S",
                                     "S......S", "........", "...ST...", "........", "S......S",
                                     "........", "........", "...SS...", "........", "........",
                                     "........", "........", "...GG...", "........", "........"}}};
    return all;
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}
} // namespace

const char *SmashGame::name(int castle)
{
    return castles()[static_cast<size_t>(castle)].name;
}

float SmashGame::neededFor(int stars)
{
    constexpr float kParts[] = {0.0f, 0.3f, 0.5f, 0.75f};
    return kParts[stars];
}

SmashGame::SmashGame()
{
    // straight down, a round foot and up to the lip
    const Pnt3f top(-94.0f, kHighest + 1.0f, 0.0f);
    const auto at = [&](float x) {
        const float slope = (x - kFootX) / (top.x - kFootX); // 1 at the top
        const float up = (std::max)(0.0f, (x - kFootX) / (kLipX - kFootX));
        const float down = (std::max)(0.0f, slope);
        return Pnt3f(x, 2.0f + (top.y - 2.0f) * down * down * (1.6f - 0.6f * down) + 6.0f * up * up,
                     0.0f);
    };
    Pnt3f last = at(top.x);
    m_rail.push_back(last);
    for (float x = top.x; x < kLipX; x += 0.02f)
        if (apart(at(x), last) >= 1.0f)
            m_rail.push_back(last = at(x));
    start(0);
}

void SmashGame::start(int castle)
{
    m_castle = castle;
    m_trains = kTrains;
    m_seconds = 0.0f;
    m_blasts.clear();
    m_blocks.clear();
    build();
    m_state = State::Aiming;
    m_inState = m_over = 0.0f;
    m_along = alongOf(m_height);
}

void SmashGame::build()
{
    const Castle &castle = castles()[static_cast<size_t>(m_castle)];
    for (size_t i = 0; i < castle.plan.size(); ++i)
        for (int x = 0; x < castle.wide; ++x)
        {
            const char what = castle.plan[i][x];
            if (what == '.')
                continue;
            const int row = static_cast<int>(i) % castle.deep;
            const int layer = static_cast<int>(i) / castle.deep;
            Block b;
            const int shade = static_cast<int>(PixelArt::hash(x + 16 * row, layer, 7u) % 26u) - 13;
            const auto toned = [shade](int r, int g, int blue) {
                return Colour{static_cast<unsigned char>(r + shade),
                              static_cast<unsigned char>(g + shade),
                              static_cast<unsigned char>(blue + shade)};
            };
            switch (what)
            {
            case 'W':
                b.stuff = Stuff::Wood;
                b.colour = toned(178, 134, 82);
                b.mass = 0.7f;
                break;
            case 'T':
                b.stuff = Stuff::Tnt;
                b.colour = {216, 48, 40};
                b.mass = 0.7f;
                break;
            case 'G':
                b.stuff = Stuff::Gold;
                b.colour = {255, 206, 60};
                b.mass = 0.8f;
                break;
            default:
                b.colour = toned(146, 148, 156);
                b.mass = 1.1f;
                break;
            }
            if (layer == 0) // (its foundation)
                b.mass *= 2.5f;
            b.half = 0.5f * kBlock;
            b.at = Pnt3f(
                kCastleX + kBlock * static_cast<float>(x),
                kBlock * (static_cast<float>(layer) + 0.5f),
                kBlock * (static_cast<float>(row) - 0.5f * static_cast<float>(castle.deep - 1)));
            b.home = b.at;
            m_blocks.push_back(b);
        }
}

float SmashGame::alongOf(float height) const
{
    size_t i = 0;
    while (i + 2 < m_rail.size() && m_rail[i].y > height)
        ++i;
    return static_cast<float>(i);
}

float SmashGame::speedAt(float along) const
{
    const size_t i = (std::min)(static_cast<size_t>((std::max)(0.0f, along)), m_rail.size() - 1);
    return sqrtf(2.0f * kPull * (std::max)(0.2f, m_height - m_rail[i].y));
}

void SmashGame::raise(float by)
{
    if (m_state != State::Aiming)
        return;
    m_height = (std::max)(kLowest, (std::min)(kHighest, m_height + by));
    m_along = alongOf(m_height);
}

std::vector<Pnt3f> SmashGame::preview() const
{
    std::vector<Pnt3f> out;
    const Pnt3f &lip = m_rail.back(), &before = m_rail[m_rail.size() - 4];
    const float long_ = apart(lip, before), fast = speedAt(static_cast<float>(m_rail.size()));
    float x = lip.x, y = lip.y + 1.8f;
    const float across = fast * (lip.x - before.x) / long_;
    float up = fast * (lip.y - before.y) / long_;
    for (int i = 0; y > 1.0f && x < 98.0f && i < 400; ++i)
    {
        if (i % 6 == 0)
            out.push_back(Pnt3f(x, y, 0.0f));
        x += across / 60.0f;
        y += up / 60.0f;
        up -= kPull / 60.0f;
    }
    return out;
}

float SmashGame::pilot() const
{
    // tries a few starts on a copy and takes the one that breaks the most
    float best = m_height, most = -1.0f;
    for (float height = kLowest; m_state == State::Aiming && height <= kHighest; height += 3.0f)
    {
        SmashGame trial = *this;
        trial.raise(height - m_height);
        trial.release();
        while (trial.m_state == State::Rolling || trial.m_state == State::Flying)
            trial.advance(0.1f);
        if (trial.broken() > most + 0.01f)
        {
            most = trial.broken();
            best = height;
        }
    }
    return best;
}

void SmashGame::release()
{
    if (m_state == State::Aiming)
    {
        m_state = State::Rolling;
        m_inState = 0.0f;
        m_blasted = false;
        --m_trains;
        return;
    }
    if (!canBlast())
        return;
    for (Block &b : m_blocks)
        if (b.car == kCars - 1 && !b.gone)
        {
            m_blasted = true;
            b.gone = true;
            blast(b.at, 15.0f, 42.0f);
            return;
        }
}

float SmashGame::broken() const
{
    int all = 0, down = 0;
    for (const Block &b : m_blocks)
        if (b.car < 0)
        {
            ++all;
            down += b.down ? 1 : 0;
        }
    return all == 0 ? 0.0f : static_cast<float>(down) / static_cast<float>(all);
}

int SmashGame::stars() const
{
    int stars = 0;
    while (stars < 3 && broken() >= neededFor(stars + 1))
        ++stars;
    return stars;
}

Pnt3f SmashGame::engineAt() const
{
    if (m_state == State::Flying || m_state == State::Done)
        for (const Block &b : m_blocks)
            if (b.car == 0)
                return b.at;
    const size_t i = (std::min)(static_cast<size_t>((std::max)(0.0f, m_along)), m_rail.size() - 1);
    return m_rail[i];
}

void SmashGame::loosen(Block &block)
{
    block.loose = true;
    block.still = 0.0f;
}

void SmashGame::blast(const Pnt3f &at, float radius, float force)
{
    Blast seen;
    seen.at = at;
    seen.since = m_seconds;
    seen.size = radius;
    m_blasts.push_back(seen);
    for (Block &b : m_blocks)
    {
        const float away = apart(b.at, at);
        if (b.gone || away > radius)
            continue;
        const float push = force * (1.2f - away / radius) / sqrtf(b.mass);
        const float by = 1.0f / (std::max)(0.5f, away);
        b.speed.x += (b.at.x - at.x) * by * push;
        b.speed.y += (b.at.y - at.y) * by * push + 0.45f * push;
        b.speed.z += (b.at.z - at.z) * by * push;
        const int seed = static_cast<int>(b.home.x + 31.0f * b.home.y + 77.0f * b.home.z);
        for (int k = 0; k < 3; ++k)
            b.spin[k] +=
                static_cast<float>(static_cast<int>(PixelArt::hash(seed, k, 5u) % 400u) - 200) *
                push / force;
        loosen(b);
    }
}

// The cars leave the rails one after the other, each at the lip's speed.
void SmashGame::fly(Block &block)
{
    const Pnt3f &lip = m_rail.back(), &before = m_rail[m_rail.size() - 4];
    const float by = m_speed / apart(lip, before);
    block.at = Pnt3f(lip.x, lip.y + 1.8f, 0.0f);
    block.speed = Pnt3f((lip.x - before.x) * by, (lip.y - before.y) * by, 0.0f);
}

void SmashGame::collide(size_t first, size_t second)
{
    Block &a = m_blocks[first], &b = m_blocks[second];
    const float room = a.half + b.half;
    const float x = b.at.x - a.at.x, y = b.at.y - a.at.y, z = b.at.z - a.at.z;
    const float inX = room - fabsf(x), inY = room - fabsf(y), inZ = room - fabsf(z);
    if (inX <= 0.0f || inY <= 0.0f || inZ <= 0.0f)
        return;
    // out along the shortest way
    Pnt3f way(0.0f, 0.0f, 0.0f);
    float in = inX;
    if (inX <= inY && inX <= inZ)
        way.x = x < 0.0f ? -1.0f : 1.0f;
    else if (inY <= inZ)
    {
        way.y = y < 0.0f ? -1.0f : 1.0f;
        in = inY;
    }
    else
    {
        way.z = z < 0.0f ? -1.0f : 1.0f;
        in = inZ;
    }
    const float closing = (a.speed.x - b.speed.x) * way.x + (a.speed.y - b.speed.y) * way.y +
                          (a.speed.z - b.speed.z) * way.z;
    // a block that stands is only knocked over by a real blow
    const float heavier = a.loose ? a.mass : b.mass;
    const bool knocks = closing * heavier > (way.y != 0.0f ? kStacked : kFirm);
    if (knocks)
    {
        for (Block *const hit : {&a, &b})
            if (!hit->loose)
            {
                // (it takes some of the blow to break it out of the wall)
                Block &other = hit == &a ? b : a;
                const float left = 1.0f - kTough * hit->mass / (hit->mass + other.mass);
                other.speed =
                    Pnt3f(other.speed.x * left, other.speed.y * left, other.speed.z * left);
                loosen(*hit);
            }
        for (Block *const hit : {&a, &b})
            if (hit->stuff == Stuff::Tnt && !hit->gone && closing > 12.0f)
            {
                hit->gone = hit->down = true;
                blast(hit->at, 14.0f, 40.0f);
                return;
            }
    }
    const float shareA = a.loose ? (b.loose ? b.mass / (a.mass + b.mass) : 1.0f) : 0.0f;
    const float shareB = b.loose ? 1.0f - shareA : 0.0f;
    const float out = 0.6f * in;
    a.at.x -= way.x * out * shareA;
    a.at.y -= way.y * out * shareA;
    a.at.z -= way.z * out * shareA;
    b.at.x += way.x * out * shareB;
    b.at.y += way.y * out * shareB;
    b.at.z += way.z * out * shareB;
    if (closing <= 0.0f)
        return;
    const float blow = 1.15f * closing;
    a.speed.x -= way.x * blow * shareA;
    a.speed.y -= way.y * blow * shareA;
    a.speed.z -= way.z * blow * shareA;
    b.speed.x += way.x * blow * shareB;
    b.speed.y += way.y * blow * shareB;
    b.speed.z += way.z * blow * shareB;
    // rubbing, and a spin from it
    for (Block *const hit : {&a, &b})
    {
        if (!hit->loose)
            continue;
        const float rub = way.y != 0.0f ? 0.97f : 0.995f;
        hit->speed.x *= rub;
        hit->speed.z *= rub;
        if (closing > 5.0f)
        {
            hit->spin[2] -= 2.2f * closing * way.x / hit->mass;
            hit->spin[0] += 2.2f * closing * way.z / hit->mass;
            hit->spin[1] += 0.6f * closing * (z > 0.0f ? 1.0f : -1.0f) / hit->mass;
        }
    }
}

void SmashGame::settle(size_t which)
{
    Block &b = m_blocks[which];
    b.speed.y -= kPull * kStep;
    b.at.x += b.speed.x * kStep;
    b.at.y += b.speed.y * kStep;
    b.at.z += b.speed.z * kStep;
    if (b.at.y < b.half)
    {
        b.at.y = b.half;
        b.speed.y = b.speed.y < -6.0f ? -0.25f * b.speed.y : 0.0f;
        const float rub = b.car >= 0 ? 0.975f : 0.965f;
        b.speed.x *= rub;
        b.speed.z *= rub;
        for (float &spin : b.spin)
            spin *= 0.93f;
    }
    b.turn = b.turn.turned(b.spin[1] * kStep).pitched(b.spin[0] * kStep).rolled(b.spin[2] * kStep);
    for (float &spin : b.spin)
        spin = 0.999f * (std::max)(-500.0f, (std::min)(500.0f, spin));
    if (!b.down && apart(b.at, b.home) > 2.5f)
        b.down = true;
    const float fast = fabsf(b.speed.x) + fabsf(b.speed.y) + fabsf(b.speed.z);
    b.still = fast < 1.6f ? b.still + kStep : 0.0f;
    // into the sea
    if (fabsf(b.at.x) > 100.0f || fabsf(b.at.z) > 100.0f)
        b.gone = b.down = true;
}

void SmashGame::step()
{
    for (size_t i = 0; i < m_blocks.size(); ++i)
        if (m_blocks[i].loose && !m_blocks[i].gone)
            settle(i);
    // (a blast in collide() adds no block, so the indices hold)
    for (size_t i = 0; i < m_blocks.size(); ++i)
        for (size_t j = i + 1; j < m_blocks.size(); ++j)
        {
            const Block &a = m_blocks[i], &b = m_blocks[j];
            if (a.gone || b.gone || (!a.loose && !b.loose) || fabsf(a.at.x - b.at.x) > 5.0f ||
                fabsf(a.at.y - b.at.y) > 5.0f || fabsf(a.at.z - b.at.z) > 5.0f)
                continue;
            if (a.car >= 0 && b.car >= 0) // (they are coupled)
                continue;
            collide(i, j);
        }
    // What has nothing under it any more comes down, and so does what has lost
    // too much of the wall round there: a tower with its foot cut away.
    for (Block &b : m_blocks)
    {
        if (b.loose || b.gone || b.at.y < b.half + 0.1f)
            continue;
        bool held = false;
        int were = 0, stand = 0;
        for (const Block &under : m_blocks)
        {
            if (under.car >= 0)
                continue;
            if (!under.gone && fabsf(under.at.x - b.at.x) < 2.6f &&
                fabsf(under.at.z - b.at.z) < 2.6f && fabsf(b.at.y - under.at.y - kBlock) < 0.6f &&
                (!under.loose || under.still > 0.3f))
                held = true;
            if (fabsf(under.home.x - b.home.x) > kRound ||
                fabsf(under.home.z - b.home.z) > kRound ||
                fabsf(b.home.y - under.home.y - kBlock) > 0.1f)
                continue;
            ++were;
            stand += !under.loose && !under.gone ? 1 : 0;
        }
        if (held && static_cast<float>(stand) >= kHolds * static_cast<float>(were))
            continue;
        loosen(b);
        b.speed.x += 2.5f;
        b.spin[2] -= 25.0f;
    }
}

void SmashGame::next()
{
    m_blocks.erase(
        std::remove_if(m_blocks.begin(), m_blocks.end(), [](const Block &b) { return b.car >= 0; }),
        m_blocks.end());
    // what lies there lies there; it may be hit again
    for (Block &b : m_blocks)
    {
        b.speed = Pnt3f(0.0f, 0.0f, 0.0f);
        for (float &spin : b.spin)
            spin = 0.0f;
    }
    m_state = State::Aiming;
    m_inState = 0.0f;
    m_along = alongOf(m_height);
}

void SmashGame::advance(float seconds)
{
    m_seconds += seconds;
    m_inState += seconds;
    if (m_state == State::Aiming || m_state == State::Done)
        return;
    m_over += seconds;
    const float lip = static_cast<float>(m_rail.size() - 1);
    for (; m_over >= kStep; m_over -= kStep)
    {
        const float before = m_along;
        m_speed = speedAt((std::min)(m_along, lip));
        m_along += m_speed * kStep;
        for (int car = 0; car < kCars; ++car)
        {
            const float offset = lip + kCarLong * static_cast<float>(car);
            if (before >= offset || m_along < offset)
                continue;
            Block b;
            b.stuff = Stuff::Car;
            b.car = car;
            b.half = 2.4f;
            b.mass = kCarMass;
            b.turn.forward = Pnt3f(1.0f, 0.0f, 0.0f);
            b.turn.side = Pnt3f(0.0f, 0.0f, -1.0f);
            b.loose = true;
            fly(b);
            m_blocks.push_back(b);
            if (car == 0)
            {
                m_state = State::Flying;
                m_inState = 0.0f;
            }
        }
        if (m_state == State::Flying)
            step();
    }
    if (m_state != State::Flying || m_inState < 2.5f)
        return;
    bool moving = false;
    for (const Block &b : m_blocks)
        moving = moving || (b.loose && !b.gone && b.still < 0.4f);
    if (moving && m_inState < kWaits)
        return;
    if (m_trains > 0 && broken() < 0.995f)
        next();
    else
    {
        m_state = State::Done;
        m_inState = 0.0f;
    }
}

std::vector<Prop> SmashGame::boxes() const
{
    std::vector<Prop> out;
    const Prop wood = paint({116, 82, 50}), post = paint({150, 112, 70});
    const Prop iron = paint({200, 204, 212}, 0.0f, Materials::Steel);
    const auto on = [this](size_t i) {
        Frame f;
        const Pnt3f &a = m_rail[i > 0 ? i - 1 : 0],
                    &b = m_rail[(std::min)(i + 1, m_rail.size() - 1)];
        f.at = m_rail[(std::min)(i, m_rail.size() - 1)];
        f.forward = Pnt3f(b.x - a.x, b.y - a.y, 0.0f);
        f.forward.normalize();
        f.up = Pnt3f(-f.forward.y, f.forward.x, 0.0f);
        f.side = Pnt3f(0.0f, 0.0f, -1.0f);
        return f;
    };
    for (size_t i = 0; i + 1 < m_rail.size(); i += 3)
    {
        const size_t to = (std::min)(i + 3, m_rail.size() - 1);
        rails(out, wood, iron, on(i), on(to));
        if (i % 9 == 0 && m_rail[i].y > 3.5f)
            for (const float z : {-1.8f, 1.8f})
                box(out, post, facing(m_rail[i], 1.0f, 0.0f), z, -0.5f * m_rail[i].y - 0.2f, 0.0f,
                    0.8f, m_rail[i].y, 0.8f);
    }
    // the train on the rails
    const Colour bodies[] = {{200, 46, 40}, {246, 184, 60}, {70, 140, 230}, {216, 48, 40}};
    const auto car = [&](int which, const Frame &f) {
        const size_t first = out.size();
        if (which == 0)
        {
            engine(out, f.moved(0.0f, -1.4f, 0.0f), bodies[0]);
            enlarge(out, first, f.at, 0.85f);
        }
        else if (which < kCars - 1)
        {
            cart(out, f.moved(0.0f, -1.4f, 0.0f), bodies[which], {110, 210, 130});
            enlarge(out, first, f.at, 1.15f);
        }
        else // the last one is all TNT
        {
            const bool blinks = sinf(12.0f * m_seconds) > 0.0f;
            box(out, paint({60, 62, 70}), f, 0.0f, -1.3f, 0.0f, 3.2f, 0.8f, 5.0f);
            box(out, paint(bodies[3], blinks ? 0.7f : 0.1f), f, 0.0f, 0.9f, 0.0f, 3.4f, 3.4f, 4.2f);
            box(out, paint({244, 240, 230}), f, 0.0f, 0.9f, 0.0f, 3.46f, 1.0f, 4.26f);
        }
    };
    const float lip = static_cast<float>(m_rail.size() - 1);
    if (m_state != State::Done)
        for (int i = 0; i < kCars; ++i)
        {
            // (waiting, the train hangs on the slope with its engine in front)
            const float along = m_along - kCarLong * static_cast<float>(i);
            if (along >= lip)
                continue;
            if (along < 0.0f)
            {
                // over the top's end: a platform holds them
                Frame f = on(0);
                car(i, f.moved(0.0f, 1.8f, along));
                continue;
            }
            car(i, on(static_cast<size_t>(along)).moved(0.0f, 1.8f, 0.0f));
        }
    for (const Block &b : m_blocks)
    {
        if (b.gone)
            continue;
        Frame f = b.turn;
        f.at = b.at;
        if (b.car >= 0)
        {
            car(b.car, f);
            continue;
        }
        const float s = 2.0f * b.half - 0.06f;
        if (b.stuff == Stuff::Tnt)
        {
            box(out, paint(b.colour, 0.25f), f, 0.0f, 0.0f, 0.0f, s, s, s);
            box(out, paint({244, 240, 230}, 0.1f), f, 0.0f, 0.0f, 0.0f, s + 0.06f, 0.3f * s,
                s + 0.06f);
        }
        else
            box(out,
                paint(b.colour, b.stuff == Stuff::Gold ? 0.25f : 0.0f,
                      b.stuff == Stuff::Gold ? Materials::Gold : 0),
                f, 0.0f, 0.0f, 0.0f, s, s, s);
    }
    if (m_state == State::Aiming)
    {
        const std::vector<Pnt3f> dots = preview();
        for (size_t i = 0; i < dots.size(); ++i)
        {
            const float size = 1.1f - 0.012f * static_cast<float>(i);
            box(out, paint({255, 255, 255}, 0.9f), facing(dots[i], 1.0f, 0.0f), 0.0f, 0.0f, 0.0f,
                size, size, size);
        }
    }
    for (const Blast &b : m_blasts)
    {
        const Colour bits[] = {{255, 214, 90}, {255, 120, 40}, {110, 110, 116}};
        burst(out, b.at, m_seconds - b.since, 1.0f, 26, 4.0f * b.size, 3.6f,
              static_cast<int>(b.since * 90.0f + b.at.x), bits, 3, 1.2f);
    }
    return out;
}
