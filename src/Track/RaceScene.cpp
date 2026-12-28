/************************************************************************
     File:        RaceScene.cpp

     Comment:     See RaceScene.h.

*************************************************************************/

#include "RaceScene.h"

#include <math.h>

#include <algorithm>

#include "Materials.h"
#include "PixelArt.h"

using namespace GameProps;

namespace
{
constexpr float kPiece = 6.0f, kLong = 18.0f; // units of rail, near and far
constexpr float kFine = 135.0f;               // so near the eye it is drawn finely
constexpr float kPress = 16.0f;               // green, after the orange
constexpr Colour kBodies[RaceGame::kCarts] = {
    {222, 48, 42}, {42, 104, 226}, {56, 176, 84}, {246, 196, 52}};
constexpr Colour kShirts[RaceGame::kCarts] = {
    {255, 214, 70}, {120, 240, 170}, {250, 130, 200}, {120, 90, 220}};
constexpr Colour kPaper[] = {{255, 90, 90}, {255, 214, 70}, {110, 220, 130}, {110, 170, 255}};

struct Palette
{
    Colour sleeper, rail, post;
    float glow; // of the rails
};
Palette paletteOf(RaceTrack::Look look)
{
    switch (look)
    {
    case RaceTrack::Look::Hills:
        return {{150, 106, 62}, {206, 210, 218}, {240, 238, 230}, 0.0f};
    case RaceTrack::Look::Sea:
        return {{236, 238, 242}, {70, 150, 236}, {58, 118, 210}, 0.0f};
    case RaceTrack::Look::Canyon:
        return {{98, 62, 40}, {214, 216, 222}, {128, 84, 52}, 0.0f};
    case RaceTrack::Look::Neon:
        return {{58, 42, 104}, {86, 226, 255}, {126, 70, 214}, 0.75f};
    default:
        return {{122, 88, 54}, {206, 210, 218}, {132, 96, 58}, 0.0f};
    }
}

float apart(const Pnt3f &a, const Pnt3f &b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

float roll(int a, int b)
{
    return static_cast<float>(PixelArt::hash(a, b, 4243u) % 1000u) / 1000.0f;
}

Frame frameAt(const RaceTrack &track, float distance)
{
    const RaceTrack::Place p = track.place(distance);
    Frame f;
    f.at = p.at;
    f.side = p.side;
    f.up = p.up;
    f.forward = p.forward;
    return f;
}

void balloon(std::vector<Prop> &out, const Pnt3f &at, float turn, const Colour &one,
             const Colour &two)
{
    const Frame f = facing(at, sinf(turn), cosf(turn));
    box(out, paint(one), f, 0.0f, 9.0f, 0.0f, 9.0f, 9.0f, 9.0f);
    box(out, paint(two), f, 0.0f, 9.0f, 0.0f, 10.0f, 5.0f, 10.0f);
    box(out, paint(two), f, 0.0f, 14.0f, 0.0f, 5.5f, 1.6f, 5.5f);
    box(out, paint(one), f, 0.0f, 3.9f, 0.0f, 5.0f, 1.8f, 5.0f);
    box(out, paint({130, 88, 48}), f, 0.0f, -0.5f, 0.0f, 3.0f, 2.2f, 3.0f);
    for (const float x : {-1.3f, 1.3f})
        for (const float z : {-1.3f, 1.3f})
            box(out, paint({90, 70, 50}), f, x, 1.8f, z, 0.2f, 3.0f, 0.2f);
}
} // namespace

Colour RaceScene::body(int cart)
{
    return kBodies[cart];
}

void RaceScene::build(const RaceTrack &track, int carts, const Solid &solid)
{
    m_near.clear();
    m_far.clear();
    m_things.clear();
    m_half = carts == 1 ? 2.2f : 1.5f * track.is().laneGap + 1.8f;
    if (track.empty())
        return;
    lay(track);
    raise(track, solid);
    furnish(track, solid);
}

void RaceScene::lay(const RaceTrack &track)
{
    const Palette look = paletteOf(track.is().look);
    const Prop wood = paint(look.sleeper, 0.15f * look.glow);
    const Prop iron = paint(look.rail, look.glow, look.glow > 0.0f ? 0 : Materials::Steel);
    const Prop hot = paint({255, 112, 32}, 0.75f), go = paint({70, 255, 110}, 0.95f);
    const float gap = track.is().laneGap;
    const bool alone = m_half < 3.0f;
    const auto railOf = [&](float at) -> const Prop & {
        if (track.zoneAt(at) >= 0)
            return hot;
        return track.sinceEnd(at) < kPress ? go : iron;
    };
    // a race over part of the way only: nothing is laid far past its end
    const bool part = track.raceLength() < track.length();
    const float last = part ? track.raceLength() + 240.0f : track.length();
    for (float at = part ? -90.0f : 0.0f; at < last - 0.5f * kPiece; at += kPiece)
    {
        const Frame from = frameAt(track, at), to = frameAt(track, at + kPiece);
        Group group;
        group.at = from.at;
        for (const float z : {0.0f, 0.5f})
            box(group.boxes, wood, z == 0.0f ? from : frameAt(track, at + z * kPiece), 0.0f, 0.0f,
                0.0f, 2.0f * m_half, 0.4f, 1.1f);
        const Prop &rail = railOf(at + 0.5f * kPiece);
        for (int lane = alone ? 1 : 0; lane < (alone ? 2 : RaceGame::kCarts); ++lane)
            for (const float s : {-1.0f, 1.0f})
            {
                const float x = (alone ? 0.0f : (1.5f - static_cast<float>(lane)) * gap) + s * 1.1f;
                beam(group.boxes, rail, from, from.point(x, 0.35f, 0.0f), to.point(x, 0.35f, 0.0f),
                     0.35f, 0.35f);
            }
        m_near.push_back(std::move(group));
    }
    const int brief = static_cast<int>((last - (part ? -90.0f : 0.0f)) / kLong);
    for (int i = 0; i < brief; ++i)
    {
        const float at = (part ? -90.0f : 0.0f) + kLong * static_cast<float>(i);
        const Frame from = frameAt(track, at),
                    to = frameAt(track, i + 1 == brief && !part ? 0.0f : at + kLong);
        Group group;
        group.at = from.at;
        beam(group.boxes, wood, from, from.at, to.at, 2.0f * m_half, 0.35f);
        const Prop &rail = railOf(at + 0.5f * kLong);
        for (const float s : {-1.0f, 1.0f})
            beam(group.boxes, rail, from, from.point(s * (m_half - 1.2f), 0.4f, 0.0f),
                 to.point(s * (m_half - 1.2f), 0.4f, 0.0f), rail.glow > 0.0f ? 1.6f : 0.9f, 0.5f);
        m_far.push_back(std::move(group));
    }
}

// Posts to the ground or the sea bed, but not through rails further down.
void RaceScene::raise(const RaceTrack &track, const Solid &solid)
{
    const Palette look = paletteOf(track.is().look);
    const Prop post = paint(look.post, 0.12f * look.glow);
    const bool part = track.raceLength() < track.length();
    const float last = part ? track.raceLength() + 220.0f : track.length();
    for (float at = 9.0f; at < last; at += 27.0f)
    {
        const RaceTrack::Place p = track.place(at);
        if (p.up.y < 0.55f || (p.loop > 0.3f && p.at.y - p.calm.y > 3.0f))
            continue;
        float low = p.at.y - 1.0f;
        while (low > p.at.y - 175.0f && low > -48.0f && !solid(Pnt3f(p.at.x, low, p.at.z)))
            low -= 2.0f;
        if (low <= p.at.y - 175.0f)
            continue;
        bool free = true;
        for (float other = 0.0f; other < last && free; other += 6.0f)
        {
            const Pnt3f q = track.place(other).at;
            free = q.y > p.at.y - 6.0f || q.y < low || hypotf(q.x - p.at.x, q.z - p.at.z) > 9.0f;
        }
        if (!free)
            continue;
        const float tall = p.at.y - low;
        Group group;
        group.at = p.at;
        group.reach = 480.0f;
        const Frame f = facing(Pnt3f(p.at.x, low, p.at.z), p.forward.x, p.forward.z);
        box(group.boxes, post, f, 0.0f, 0.5f * tall - 0.3f, 0.0f, 1.5f, tall, 1.5f);
        if (tall > 34.0f)
            for (const float s : {-1.0f, 1.0f}) // braced
                box(group.boxes, post,
                    f.moved(s * 5.0f, 0.45f * tall, 0.0f).rolled(s * 580.0f / tall), 0.0f, 0.0f,
                    0.0f, 1.0f, 0.92f * tall, 1.0f);
        m_things.push_back(std::move(group));
    }
}

void RaceScene::furnish(const RaceTrack &track, const Solid &solid)
{
    const RaceTrack::Look look = track.is().look;
    const auto gate = [&](float at, const Prop &pillar, float high) {
        const Frame f = frameAt(track, at);
        Group group;
        group.at = f.at;
        group.reach = 420.0f;
        for (const float s : {-1.0f, 1.0f})
            box(group.boxes, pillar, f, s * (m_half + 0.7f), 0.5f * high, 0.0f, 0.8f, high, 0.8f);
        box(group.boxes, pillar, f, 0.0f, high, 0.0f, 2.0f * m_half + 2.2f, 0.8f, 0.8f);
        return group;
    };
    // where the orange ends: the key goes down under it
    for (const RaceTrack::Zone &zone : track.zones())
        if (track.wrapped(zone.to) < track.raceLength())
            m_things.push_back(gate(zone.to, paint({70, 255, 110}, 0.95f), 9.6f));
    // the line they start from; a race over part of the way ends at another
    for (int i = 0; i < 2; ++i)
    {
        const bool finish = i == 1;
        if (finish && track.raceLength() >= track.length())
            break;
        const float at = finish ? track.raceLength() : 3.0f;
        Group group = gate(at, paint({232, 234, 240}), 9.6f);
        const Frame f = frameAt(track, at);
        const int wide = static_cast<int>(2.0f * m_half);
        for (int k = 0; k < wide; ++k)
        {
            const float x = -m_half + 0.5f + static_cast<float>(k);
            for (int row = 0; row < 2; ++row)
                box(group.boxes,
                    paint((k + row) % 2 == 0 ? Colour{250, 250, 250} : Colour{24, 24, 28}, 0.1f), f,
                    x, 10.4f + static_cast<float>(row), 0.0f, 1.0f, 1.0f, 0.5f);
        }
        m_things.push_back(std::move(group));
        // two stands full of people beside it
        if (look == RaceTrack::Look::Canyon || look == RaceTrack::Look::Tour)
            continue;
        for (const float s : {-1.0f, 1.0f})
        {
            const Frame side = frameAt(track, 26.0f).moved(s * (m_half + 5.0f), 0.0f, 0.0f);
            Group stand;
            stand.at = side.at;
            stand.reach = 170.0f;
            const Frame in = facing(side.at, -s * side.side.x, -s * side.side.z);
            for (int row = 0; row < 2; ++row)
            {
                const float up = 1.6f * static_cast<float>(row),
                            back = -3.0f * static_cast<float>(row);
                box(stand.boxes, paint({176, 180, 190}), in, 0.0f, up - 1.2f, back, 26.0f, 2.0f,
                    3.0f);
                for (int k = 0; k < 7; ++k)
                {
                    const int who = k + 7 * row + (s > 0.0f ? 14 : 0);
                    person(stand.boxes,
                           in.moved(-10.5f + 3.5f * static_cast<float>(k), up - 0.2f, back),
                           kPaper[who % 4], roll(who, 1) > 0.5f ? 1.0f : 0.5f);
                }
            }
            m_things.push_back(std::move(stand));
        }
    }
    if (look == RaceTrack::Look::Neon)
    {
        // gates of light, and towers with lit windows out on the sea
        const Colour lights[] = {{255, 80, 200}, {90, 220, 255}, {255, 220, 90}, {150, 110, 255}};
        int which = 0;
        for (float at = 60.0f; at < track.length(); at += 66.0f, ++which)
            if (track.zoneAt(at) < 0 && track.sinceEnd(at) > 30.0f && track.untilEnd(at) > 30.0f)
                m_things.push_back(gate(at, paint(lights[which % 4], 0.95f), 10.5f));
        for (int i = 0; i < 26; ++i)
        {
            const float way = 6.2831853f * static_cast<float>(i) / 26.0f;
            const float away = 235.0f + 60.0f * roll(i, 2), tall = 40.0f + 90.0f * roll(i, 3);
            const float wide = 16.0f + 12.0f * roll(i, 4);
            Group tower;
            tower.at = Pnt3f(kRingX + away * sinf(way), 0.0f, kRingZ + away * cosf(way));
            tower.reach = 900.0f;
            const Frame f = facing(tower.at, sinf(way), cosf(way));
            box(tower.boxes, paint({34, 32, 58}, 0.05f), f, 0.0f, 0.5f * tall - 6.0f, 0.0f, wide,
                tall + 12.0f, wide);
            for (int row = 0; row < static_cast<int>(tall / 13.0f); ++row)
                if (roll(i, 10 + row) > 0.3f)
                    box(tower.boxes, paint(lights[(i + row) % 4], 0.8f), f, 0.0f,
                        8.0f + 12.0f * static_cast<float>(row), 0.0f, wide * 0.8f, 2.6f,
                        wide + 0.6f);
            box(tower.boxes, paint({255, 70, 70}, 1.2f), f, 0.0f, tall + 1.5f, 0.0f, 1.6f, 3.0f,
                1.6f);
            m_things.push_back(std::move(tower));
        }
    }
    if (look == RaceTrack::Look::Hills)
    {
        // a small fair in the middle of the island
        const struct
        {
            Thing which;
            float x, z;
        } fair[] = {{Thing::Fountain, 0.0f, 30.0f},  {Thing::Stall, -26.0f, 52.0f},
                    {Thing::Stall, 26.0f, 56.0f},    {Thing::Tree, 44.0f, -14.0f},
                    {Thing::Tree, -44.0f, -6.0f},    {Thing::Flowers, 14.0f, 14.0f},
                    {Thing::Flowers, -14.0f, 14.0f}, {Thing::Lamp, 18.0f, 40.0f},
                    {Thing::Lamp, -18.0f, 40.0f}};
        for (const auto &f : fair)
        {
            Group group;
            group.at = Pnt3f(f.x, 0.0f, f.z);
            group.reach = 260.0f;
            thing(group.boxes, f.which, facing(group.at, 0.0f, -1.0f), 0.0f);
            m_things.push_back(std::move(group));
        }
    }
    if (look == RaceTrack::Look::Canyon)
        for (float at = 40.0f; at < track.length(); at += 76.0f)
            for (const float s : {-1.0f, 1.0f}) // flags on the ground's side
            {
                const Frame f = frameAt(track, at).moved(s * (m_half + 0.4f), 0.0f, 0.0f);
                if (solid(f.point(0.0f, 4.0f, 0.0f)))
                    continue;
                Group flag;
                flag.at = f.at;
                flag.reach = 240.0f;
                box(flag.boxes, paint({90, 62, 40}), f, 0.0f, 2.6f, 0.0f, 0.3f, 5.2f, 0.3f);
                box(flag.boxes, paint(kPaper[static_cast<int>(at) % 4], 0.15f), f, 0.0f, 4.4f,
                    -1.2f, 0.15f, 1.5f, 2.2f);
                m_things.push_back(std::move(flag));
            }
}

void RaceScene::moving(std::vector<Prop> &out, const RaceTrack &track, const View &view) const
{
    const RaceTrack::Look look = track.is().look;
    const float t = view.time;
    if (look == RaceTrack::Look::Hills)
        thing(out, Thing::Wheel, facing(Pnt3f(0.0f, 0.0f, 74.0f), 0.0f, -1.0f), t);
    if (look == RaceTrack::Look::Hills || look == RaceTrack::Look::Sea)
    {
        const bool sea = look == RaceTrack::Look::Sea;
        for (int i = 0; i < 5; ++i)
        {
            const float n = static_cast<float>(i), way = 1.2566f * n + 0.01f * t;
            const float away = (sea ? 90.0f : 210.0f) + 14.0f * n;
            const Pnt3f at((sea ? kRingX : 0.0f) + away * sinf(way),
                           56.0f + 9.0f * n + 3.0f * sinf(0.4f * t + n),
                           (sea ? kRingZ : 0.0f) + away * cosf(way));
            balloon(out, at, way, kPaper[i % 4], {250, 246, 236});
        }
    }
    if (look == RaceTrack::Look::Sea)
    {
        // a whale leaps beside the long hill, every nine seconds
        const float n = floorf(t / 9.0f), age = t - 9.0f * n, fly = age / 3.4f;
        if (fly < 1.0f)
        {
            const float up = 4.0f * fly * (1.0f - fly);
            const float x = kRingX - 40.0f + 90.0f * fly - 50.0f * roll(static_cast<int>(n), 7);
            whale(out,
                  facing(Pnt3f(x, -12.0f + 34.0f * up, kRingZ - 156.0f), 1.0f, 0.0f)
                      .pitched(50.0f * (1.0f - 2.0f * fly)),
                  t);
        }
    }
    if (look == RaceTrack::Look::Neon)
        for (int i = 0; i < 2; ++i) // fireworks
        {
            const float every = 2.3f, at = t / every + 0.5f * static_cast<float>(i);
            const int which = static_cast<int>(at) * 2 + i;
            const Colour bits[] = {kPaper[which % 4], {255, 255, 255}};
            const float way = 6.2831853f * roll(which, 1);
            burst(out,
                  Pnt3f(kRingX + 150.0f * sinf(way), 95.0f + 30.0f * roll(which, 2),
                        kRingZ + 150.0f * cosf(way)),
                  every * (at - floorf(at)), 1.9f, 30, 42.0f, 2.4f, which, bits, 2, 1.2f);
        }
}

void RaceScene::cart(std::vector<Prop> &out, const RaceGame &game, int which, float time,
                     bool rider) const
{
    const RaceGame::Cart &c = game.cart(which);
    // (put back, it blinks for a moment)
    if (c.safe > 0.0f && c.crashes > 0 && sinf(c.safe * 34.0f) > 0.4f)
        return;
    const Frame f = game.frame(which);
    const size_t first = out.size();
    GameProps::cart(out, f, kBodies[which], kShirts[which]);
    // arms up on the way down, and in the loops
    constexpr size_t kPerson = 6; // boxes, the last ones of a cart
    out.resize(out.size() - kPerson);
    const RaceTrack::Place here = game.track().place(c.distance);
    const float brave = (std::max)((std::max)(here.loop, here.twist),
                                   (std::min)(1.0f, -2.6f * here.forward.y - 0.5f));
    if (!rider) // the eye is in it
        return;
    person(out, f.moved(0.0f, 0.55f, -0.2f), kShirts[which],
           0.35f + 0.65f * (std::max)(0.0f, brave));
    if (game.track().is().laneGap < 3.0f)
        enlarge(out, first, f.at, 0.94f);
    if (c.out >= 0.0f)
    {
        const Colour dust[] = {{226, 210, 170}, {255, 160, 70}, {120, 120, 120}};
        burst(out, game.track().place(c.distance).at, c.out, 1.0f, 20, 24.0f, 1.4f, 80 + which,
              dust, 3, 0.4f);
        return;
    }
    const float flicker = 0.5f + 0.5f * sinf(time * 61.0f + static_cast<float>(which));
    if (c.turbo > 0.0f && c.held)
        for (const float x : {-0.75f, 0.75f})
        {
            const float longer = 2.2f + 2.6f * flicker;
            box(out, paint({255, 150, 40}, 1.4f), f, x, 1.1f, -2.5f - 0.5f * longer, 0.9f, 0.9f,
                longer);
            box(out, paint({255, 250, 190}, 1.6f), f, x, 1.1f, -2.5f - 0.25f * longer, 0.5f, 0.5f,
                0.5f * longer);
        }
    // the turbo gathering at the wheels: blue, then gold when it is full
    if (!c.held && c.charge > 0.12f)
    {
        const bool full = c.charge >= 0.97f;
        const Prop spark = paint(full ? Colour{255, 214, 70} : Colour{90, 190, 255}, 1.4f);
        for (int i = 0; i < 6; ++i)
        {
            const float n = static_cast<float>(i), age = time * 5.0f + n * 0.37f;
            const float t = age - floorf(age), s = (0.25f + 0.35f * c.charge) * (1.0f - 0.6f * t);
            box(out, spark, f, (i % 2 == 0 ? 1.3f : -1.3f) * (1.0f + 0.25f * t),
                0.3f + 1.5f * t * roll(i, 5), -1.8f - 3.4f * t, s, s, s);
        }
    }
    if (c.strain > 1.0f && c.held && c.speed > 12.0f) // screeching
    {
        const Colour sparks[] = {{255, 230, 140}, {255, 120, 40}};
        const float t = time * 6.0f + static_cast<float>(which);
        burst(out, f.point(0.0f, 0.3f, -1.8f), 0.28f * (t - floorf(t)), 0.32f, 9,
              14.0f * (std::min)(1.6f, c.strain), 0.6f, 40 + which * 7 + static_cast<int>(t) % 5,
              sparks, 2, 1.2f);
    }
}

std::vector<RaceScene::Prop> RaceScene::boxes(const RaceGame &game, const View &view) const
{
    std::vector<Prop> out;
    const RaceTrack &track = game.track();
    const auto seen = [&view](const Pnt3f &at, float reach) {
        const float away = apart(at, view.eye);
        if (away > reach)
            return false;
        const Pnt3f to(at.x - view.eye.x, at.y - view.eye.y, at.z - view.eye.z);
        const float ahead = to.x * view.forward.x + to.y * view.forward.y + to.z * view.forward.z;
        return away < 55.0f || ahead > -0.1f * away; // (what is behind throws no shadow that shows)
    };
    const auto add = [&out](const Group &group) {
        out.insert(out.end(), group.boxes.begin(), group.boxes.end());
    };
    for (const Group &group : m_near)
        if (seen(group.at, kFine))
            add(group);
    for (const Group &group : m_far)
        if (apart(group.at, view.eye) > kFine - 0.4f * kLong && seen(group.at, 1400.0f))
            add(group);
    for (const Group &group : m_things)
        if (seen(group.at, group.reach))
            add(group);
    moving(out, track, view);
    for (int i = 0; i < game.carts(); ++i)
        cart(out, game, i, view.time, i != view.hide);
    if (view.ghost)
    {
        // a cart of light, where that ride was by now
        const float along = RaceGame::along(*view.ghost, game.clock());
        if (along >= 0.0f && game.clock() >= 0.0f && fabsf(along - game.cart(0).distance) > 6.0f)
        {
            const Frame f = frameAt(track, along).moved(game.lane(0), 0.35f, 0.0f);
            const Prop light = paint({205, 240, 255}, 1.0f);
            for (const float x : {-1.35f, 1.35f})
            {
                box(out, light, f, x, 0.5f, 0.0f, 0.22f, 0.22f, 4.8f);
                box(out, light, f, x, 2.1f, 0.0f, 0.22f, 0.22f, 4.8f);
                for (const float z : {-2.3f, 2.3f})
                    box(out, light, f, x, 1.3f, z, 0.22f, 1.8f, 0.22f);
            }
            for (const float z : {-2.3f, 2.3f})
                box(out, light, f, 0.0f, 2.1f, z, 2.7f, 0.22f, 0.22f);
            box(out, light, f, 0.0f, 3.4f, -0.2f, 0.9f, 0.9f, 0.9f);
        }
    }
    // paper in the air for whoever wins
    for (int i = 0; i < game.rules().players; ++i)
    {
        const float since = game.clock() - game.cart(i).finish;
        if (game.cart(i).finish < 0.0f || since > 9.0f || game.place(i) != 1)
            continue;
        const Pnt3f at = game.frame(i).point(0.0f, 9.0f, 12.0f);
        for (int k = 0; k < 2; ++k)
        {
            const float t = since / 1.6f + 0.5f * static_cast<float>(k);
            burst(out, at, 1.6f * (t - floorf(t)), 1.6f, 22, 26.0f, 0.9f, 120 + k, kPaper, 4, 0.6f);
        }
    }
    return out;
}

void RaceScene::podium(std::vector<Prop> &out, const RaceTrack &track, const int (&carts)[3],
                       float time) const
{
    const float at = track.raceLength() < track.length() ? track.raceLength() : 0.0f;
    const Frame rails = frameAt(track, at + 24.0f);
    const Frame f = facing(rails.point(0.0f, 0.3f, 0.0f), -rails.forward.x, -rails.forward.z);
    const Colour metals[] = {{255, 204, 60}, {214, 220, 230}, {206, 128, 66}};
    box(out, paint({236, 236, 242}), f, 0.0f, 0.0f, 0.0f, 16.0f, 0.8f, 7.0f);
    for (int i = 0; i < 3; ++i)
    {
        if (carts[i] < 0)
            continue;
        const float high = 4.2f - 1.2f * static_cast<float>(i);
        const float x = i == 0 ? 0.0f : (i == 1 ? 4.8f : -4.8f);
        box(out, paint(kBodies[carts[i]]), f, x, 0.5f * high, 0.0f, 4.4f, high, 4.4f);
        box(out, paint(metals[i], 0.25f, Materials::Gold), f, x, 0.55f * high, 2.25f, 2.0f, 1.4f,
            0.3f);
        const float hop = i == 0 ? fabsf(sinf(time * 5.0f)) : 0.3f * fabsf(sinf(time * 4.0f + x));
        const Frame who = f.moved(x, high + 0.9f * hop, 0.0f);
        person(out, who, kShirts[carts[i]], i == 0 ? 1.0f : 0.8f);
        if (i == 0)
        {
            // the cup, held up
            const Prop gold = paint({255, 204, 60}, 0.45f, Materials::Gold);
            box(out, gold, who, 0.0f, 5.6f, 0.3f, 1.7f, 1.5f, 1.7f);
            box(out, gold, who, 0.0f, 4.6f, 0.3f, 0.5f, 0.8f, 0.5f);
            box(out, gold, who, 0.0f, 5.8f, 0.3f, 2.6f, 0.7f, 0.4f);
        }
    }
    for (int k = 0; k < 4; ++k)
    {
        const float n = static_cast<float>(k), t = time / 1.9f + 0.25f * n;
        burst(out, f.point(7.0f * (n - 1.5f), 15.0f, 0.0f), 1.9f * (t - floorf(t)), 1.9f, 22, 24.0f,
              0.9f, 300 + k, kPaper, 4, 0.7f);
    }
}
