/************************************************************************
     File:        PhotoGame.cpp

     Comment:     See PhotoGame.h.

*************************************************************************/

#include "PhotoGame.h"

#include <math.h>

#include <algorithm>

using namespace GameProps;

namespace
{
constexpr float kSpeed = 30.0f;     // units a second
constexpr float kFurthest = 240.0f; // a subject further off is not recognised
constexpr float kLeap = 5.0f;       // seconds a whale is out of the water
// The album's last pages, which the game itself brings along.
constexpr int kWhale = 12, kDragon = 13;

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
} // namespace

const std::vector<PhotoGame::Kind> &PhotoGame::kinds()
{
    // (as LandWorld::Sight numbers them)
    static const std::vector<Kind> all = {
        {"Sheep", 100},   {"Pig", 100},      {"Cow", 100},   {"Chicken", 150}, {"Bee", 250},
        {"Parrot", 250},  {"Panda", 200},    {"Goat", 200},  {"Frog", 200},    {"Strider", 250},
        {"Balloon", 150}, {"Windmill", 150}, {"Whale", 400}, {"Dragon", 500}};
    return all;
}

void PhotoGame::start(const RidePath &path, float from, float seaLevel, const Solid &solid)
{
    *this = PhotoGame();
    m_over = false;
    m_film = kFilm;
    m_distance = m_from = from;
    m_sea = seaLevel;
    // whales: beside the track where there is open water deep enough, not
    // too many of them
    float last = -400.0f;
    for (float along = 60.0f; along < path.length() - 60.0f; along += 12.0f)
    {
        if (along - last < 420.0f)
            continue;
        const RidePath::Place here = path.place(from + along);
        if (here.at.y < seaLevel + 3.0f || here.at.y > seaLevel + 60.0f)
            continue;
        const float flat = (std::max)(0.05f, hypotf(here.side.x, here.side.z));
        for (const float s : {-46.0f, 46.0f})
        {
            const Pnt3f at(here.at.x + here.side.x / flat * s, seaLevel,
                           here.at.z + here.side.z / flat * s);
            bool open = true;
            for (const float x : {-14.0f, 0.0f, 14.0f})
                for (const float z : {-14.0f, 0.0f, 14.0f})
                    for (const float y : {-7.0f, 1.0f, 12.0f})
                        open = open && !solid(Pnt3f(at.x + x, seaLevel + y, at.z + z));
            Pnt3f eye = path.place(from + along - 45.0f).at;
            eye.y += 4.0f;
            for (float t = 0.1f; open && t < 0.95f; t += 0.03f)
                open =
                    !solid(Pnt3f(eye.x + (at.x - eye.x) * t, eye.y + (seaLevel + 8.0f - eye.y) * t,
                                 eye.z + (at.z - eye.z) * t));
            if (!open)
                continue;
            Whale whale;
            whale.at = at;
            whale.along = from + along;
            whale.yaw = atan2f(here.forward.x, here.forward.z);
            m_whales.push_back(whale);
            last = along;
            break;
        }
    }
}

void PhotoGame::advance(float seconds, const RidePath &path, const Solid &solid)
{
    if (path.empty())
        return;
    m_seconds += seconds;
    if (!m_over)
        m_distance += kSpeed * seconds;
    m_part = (std::min)(1.0f, (m_distance - m_from) / path.length());
    if (m_part >= 1.0f || (m_film <= 0 && sinceLast() > 2.5f))
        m_over = true;
    for (Whale &whale : m_whales)
    {
        if (whale.since < 0.0f && whale.along - m_distance < 95.0f)
            whale.since = 0.0f;
        if (whale.since >= 0.0f)
            whale.since += seconds;
    }
    // the dragon circles over the middle third of the ride, and is seen now
    // on one side of the train and now on the other
    const RidePath::Place there = path.place(m_distance + 75.0f);
    const float t = m_seconds;
    const float flat = (std::max)(0.05f, hypotf(there.side.x, there.side.z));
    const float aside = 42.0f * sinf(0.4f * t);
    // (over the land and the sea, not where the track goes down into it)
    const bool here = m_part > 0.3f && m_part < 0.62f && there.at.y > m_sea + 6.0f;
    Pnt3f wanted(there.at.x + there.side.x / flat * aside,
                 there.at.y + (here ? 26.0f : 230.0f) + 5.0f * sinf(0.9f * t),
                 there.at.z + there.side.z / flat * aside);
    for (int i = 0; i < 12 && solid(Pnt3f(wanted.x, wanted.y - 6.0f, wanted.z)); ++i)
        wanted.y += 6.0f;
    const float close = m_seconds <= seconds ? 1.0f : 1.0f - expf(-0.9f * seconds);
    const Pnt3f before = m_dragon.at;
    const Pnt3f at(before.x + (wanted.x - before.x) * close,
                   before.y + (wanted.y - before.y) * close,
                   before.z + (wanted.z - before.z) * close);
    // (seen from the side, wings and all)
    m_dragon = facing(at, there.forward.x + there.side.x * 0.9f * cosf(0.4f * t),
                      there.forward.z + there.side.z * 0.9f * cosf(0.4f * t));
}

Frame PhotoGame::whaleFrame(const Whale &whale) const
{
    // up out of the sea, over, and down again nose first
    const float t = whale.since / kLeap;
    Frame f = facing(Pnt3f(whale.at.x, m_sea - 9.0f + 84.0f * t * (1.0f - t), whale.at.z),
                     sinf(whale.yaw), cosf(whale.yaw));
    f = f.moved(0.0f, 0.0f, 34.0f * (t - 0.5f));
    return f.pitched(48.0f - 96.0f * t);
}

std::vector<PhotoGame::Subject> PhotoGame::own() const
{
    std::vector<Subject> out;
    for (const Whale &whale : m_whales)
        if (whale.since >= 0.0f && whale.since < kLeap)
        {
            const Frame f = whaleFrame(whale);
            if (f.at.y > m_sea - 2.0f)
                out.push_back({kWhale, f.at, 10.0f});
        }
    if (m_part > 0.28f && m_part < 0.66f)
        out.push_back({kDragon, m_dragon.at, 9.0f});
    return out;
}

PhotoGame::Shot PhotoGame::judge(const Eye &eye, const std::vector<Subject> &subjects,
                                 const Solid &solid) const
{
    // (of several in it, what it is of is the one nearest to the middle)
    Shot best;
    float most = 0.0f;
    std::vector<Subject> all = own();
    all.insert(all.end(), subjects.begin(), subjects.end());
    const float half = eye.fieldOfView * 0.5f * 0.0174533f;
    for (const Subject &s : all)
    {
        Pnt3f to(s.at.x - eye.at.x, s.at.y - eye.at.y, s.at.z - eye.at.z);
        const float away = sqrtf(dot(to, to));
        if (away < 1.0f || away > kFurthest)
            continue;
        const float off = acosf((std::min)(1.0f, (std::max)(-1.0f, dot(to, eye.forward) / away)));
        Shot shot;
        shot.kind = s.kind;
        shot.size = (std::min)(1.0f, atanf(s.radius / away) / half / 0.4f);
        shot.middle = (std::max)(0.0f, 1.0f - off / half);
        // too small to tell what it is, or not in the picture
        if (shot.middle <= 0.0f || shot.size < 0.12f)
            continue;
        const float quality = 0.65f * shot.size + 0.35f * shot.middle;
        shot.points = static_cast<int>(
            quality * static_cast<float>(kinds()[static_cast<size_t>(s.kind)].worth));
        shot.stars = quality > 0.75f ? 3 : (quality > 0.45f ? 2 : 1);
        const float seen = shot.middle * (0.5f + 0.5f * shot.size);
        if (seen <= most)
            continue;
        bool hidden = false;
        for (float at = 3.0f; at < away - 0.4f * s.radius - 1.0f && !hidden; at += 1.5f)
            hidden = solid(Pnt3f(eye.at.x + to.x * at / away, eye.at.y + to.y * at / away,
                                 eye.at.z + to.z * at / away));
        if (hidden)
            continue;
        best = shot;
        most = seen;
    }
    return best;
}

PhotoGame::Shot PhotoGame::take(const Eye &eye, const std::vector<Subject> &subjects,
                                const Solid &solid)
{
    if (m_over || m_film <= 0)
        return Shot();
    --m_film;
    m_last = judge(eye, subjects, solid);
    m_lastAt = m_seconds;
    if (m_last.kind >= 0)
    {
        const size_t kind = static_cast<size_t>(m_last.kind);
        m_last.first = m_best[kind] == 0;
        m_last.better = m_last.points > m_best[kind];
        if (m_last.better)
        {
            m_best[kind] = m_last.points;
            m_stars[kind] = m_last.stars;
        }
    }
    return m_last;
}

int PhotoGame::found() const
{
    return static_cast<int>(
        std::count_if(m_best.begin(), m_best.end(), [](int points) { return points > 0; }));
}

int PhotoGame::score() const
{
    int sum = 0;
    for (const int points : m_best)
        sum += points;
    return sum;
}

std::vector<Prop> PhotoGame::boxes() const
{
    std::vector<Prop> out;
    const Colour drops[] = {{235, 246, 255}, {170, 214, 250}};
    for (size_t i = 0; i < m_whales.size(); ++i)
    {
        const Whale &whale = m_whales[i];
        if (whale.since < 0.0f || whale.since > kLeap + 1.5f)
            continue;
        if (whale.since < kLeap)
            GameProps::whale(out, whaleFrame(whale), m_seconds);
        const float dx = 17.0f * sinf(whale.yaw), dz = 17.0f * cosf(whale.yaw);
        const int seed = static_cast<int>(i) * 2;
        burst(out, Pnt3f(whale.at.x - dx * 0.7f, m_sea + 1.0f, whale.at.z - dz * 0.7f),
              whale.since - 0.5f, 1.6f, 40, 34.0f, 1.8f, 300 + seed, drops, 2, 0.3f);
        burst(out, Pnt3f(whale.at.x + dx, m_sea + 1.0f, whale.at.z + dz),
              whale.since - 0.86f * kLeap, 1.6f, 40, 34.0f, 1.8f, 301 + seed, drops, 2, 0.3f);
    }
    if (m_part > 0.2f && m_part < 0.75f)
        dragon(out, m_dragon, m_seconds, 0.0f);
    return out;
}
