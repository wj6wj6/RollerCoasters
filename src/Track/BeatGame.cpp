/************************************************************************
     File:        BeatGame.cpp

     Comment:     See BeatGame.h.

*************************************************************************/

#include "BeatGame.h"

#include <math.h>

#include <algorithm>

#include "PixelArt.h"

using namespace GameProps;

namespace
{
constexpr float kEvery = 0.05f; // seconds between the distances kept
constexpr float kReach = 17.0f; // from the train to the frames
constexpr float kAside = 3.1f;  // of the notes from the middle
constexpr float kNoteUp = 2.0f; // over the rails
constexpr float kSeen = 190.0f; // units ahead
constexpr float kPiece = 4.0f;  // units of rail in one box
constexpr Colour kKeys[2] = {{255, 70, 130}, {60, 200, 255}};

float speedAt(float seconds)
{
    return 25.0f + 15.0f * BeatSong::loud(seconds);
}

float fraction(float v)
{
    return v - floorf(v);
}

Colour mixed(const Colour &a, const Colour &b, float part)
{
    const auto mix = [part](int from, int to) {
        return static_cast<unsigned char>(static_cast<float>(from) +
                                          static_cast<float>(to - from) * part);
    };
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
}

// The song's colour, a new one every four bars, eased.
Colour hue(float seconds)
{
    static const Colour all[] = {{70, 90, 255},  {150, 70, 255}, {255, 70, 190},
                                 {255, 120, 60}, {255, 210, 70}, {60, 230, 150}};
    const float at = (std::max)(0.0f, seconds) / (4.0f * BeatSong::kBar);
    const int which = static_cast<int>(at);
    const float eased = (std::max)(0.0f, (fraction(at) - 0.8f) / 0.2f);
    return mixed(all[which % 6], all[(which + 1) % 6], eased);
}
} // namespace

BeatGame::BeatGame()
{
    float along = 0.0f;
    for (float t = 0.0f; t < BeatSong::kLength + 8.0f; t += kEvery)
    {
        m_distances.push_back(along);
        along += speedAt(t) * kEvery;
    }
    // A ring over the sea, as long as the song and a bit:
    // higher where it is loud, a hill to every two bars.
    CTrack track;
    track.points.clear();
    const float around = along + 60.0f, radius = around / 6.2831853f;
    const int count = static_cast<int>(around / 16.0f);
    size_t now = 0;
    for (int i = 0; i < count; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(count);
        while (now + 1 < m_distances.size() && m_distances[now] < a * radius)
            ++now;
        const float t = static_cast<float>(now) * kEvery, loud = BeatSong::loud(t);
        const float high =
            14.0f + 16.0f * loud - (3.0f + 9.0f * loud) * cosf(3.1415927f * t / BeatSong::kBar);
        const float out = radius + (2.0f + 7.0f * loud) * sinf(1.5707963f * t / BeatSong::kBar);
        track.points.push_back(
            ControlPoint(Pnt3f(kRingX + out * cosf(a), high, kRingZ + out * sinf(a))));
    }
    m_path.build(track);
    start();
}

void BeatGame::start()
{
    m_states.assign(BeatSong::notes().size(), State());
    m_seconds = 0.0f;
    m_lastAt = -10.0f;
    m_pressedAt[0] = m_pressedAt[1] = -10.0f;
    m_score = m_row = m_longest = 0;
    m_last = Hit::None;
}

float BeatGame::distanceAt(float seconds) const
{
    const float at = (std::max)(0.0f, seconds) / kEvery;
    const size_t i = (std::min)(static_cast<size_t>(at), m_distances.size() - 2);
    const float part = (std::min)(1.0f, at - static_cast<float>(i));
    return m_distances[i] + (m_distances[i + 1] - m_distances[i]) * part;
}

int BeatGame::times() const
{
    return (std::min)(4, 1 + m_row / 10);
}

int BeatGame::count(Hit hit) const
{
    return static_cast<int>(std::count_if(m_states.begin(), m_states.end(), [hit](const State &s) {
        return s.hitAt >= 0.0f && s.hit == hit;
    }));
}

int BeatGame::missed() const
{
    return static_cast<int>(
        std::count_if(m_states.begin(), m_states.end(), [](const State &s) { return s.missed; }));
}

int BeatGame::stars() const
{
    const float good =
        static_cast<float>(count(Hit::Perfect)) + 0.7f * static_cast<float>(count(Hit::Good));
    const float part = good / static_cast<float>(m_states.size());
    return part > 0.85f ? 3 : (part > 0.6f ? 2 : (part > 0.3f ? 1 : 0));
}

void BeatGame::advance(float seconds)
{
    if (over())
        return;
    m_seconds += seconds;
    const std::vector<BeatSong::Note> &notes = BeatSong::notes();
    for (size_t i = 0; i < notes.size() && notes[i].at < m_seconds; ++i)
    {
        State &state = m_states[i];
        if (state.hitAt >= 0.0f || state.missed || notes[i].at + kGood >= m_seconds)
            continue;
        state.missed = true;
        m_row = 0;
        m_last = Hit::None;
        m_lastAt = m_seconds;
    }
}

BeatGame::Hit BeatGame::press(int key)
{
    if (over())
        return Hit::None;
    m_pressedAt[key] = m_seconds;
    const std::vector<BeatSong::Note> &notes = BeatSong::notes();
    size_t best = notes.size();
    float least = kGood;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const float off = fabsf(notes[i].at - m_seconds);
        if (notes[i].key != key || m_states[i].hitAt >= 0.0f || m_states[i].missed || off > least)
            continue;
        least = off;
        best = i;
    }
    if (best == notes.size())
        return Hit::None;
    const Hit hit = least <= kPerfect ? Hit::Perfect : Hit::Good;
    m_states[best].hit = hit;
    m_states[best].hitAt = m_seconds;
    m_score += (hit == Hit::Perfect ? 100 : 60) * times();
    ++m_row;
    m_longest = (std::max)(m_longest, m_row);
    m_last = hit;
    m_lastAt = m_seconds;
    return hit;
}

int BeatGame::wanted() const
{
    const std::vector<BeatSong::Note> &notes = BeatSong::notes();
    for (size_t i = 0; i < notes.size() && notes[i].at <= m_seconds; ++i)
        if (m_states[i].hitAt < 0.0f && !m_states[i].missed)
            return notes[i].key;
    return -1;
}

std::vector<Prop> BeatGame::boxes() const
{
    std::vector<Prop> out;
    const float here = distance(), loud = BeatSong::loud(m_seconds);
    const float beat = m_seconds / BeatSong::kBeat, pulse = expf(-4.0f * fraction(beat));
    const Colour colour = hue(m_seconds);
    const Prop sleeper = paint(mixed({26, 26, 40}, colour, 0.25f));
    const Prop rail = paint(colour, 0.5f + 0.5f * loud * pulse);
    // the rails, their pieces standing still as the train goes over them
    const float first = floorf(here / kPiece - 3.0f) * kPiece;
    Frame from = frameOf(m_path.place(first));
    for (float at = first; at < here + kSeen; at += kPiece)
    {
        const Frame to = frameOf(m_path.place(at + kPiece));
        rails(out, sleeper, rail, from, to);
        from = to;
    }
    // a gate to go through at every bar, and lights that jump beside the way
    const int bar = static_cast<int>(m_seconds / BeatSong::kBar);
    for (int i = bar; i < bar + 8; ++i)
    {
        const float at = distanceAt(static_cast<float>(i) * BeatSong::kBar) + 4.0f;
        if (at < here - 8.0f || at > here + kSeen)
            continue;
        const Frame gate = frameOf(m_path.place(at));
        const Prop neon = paint(hue(static_cast<float>(i) * BeatSong::kBar), 0.7f + 0.5f * pulse);
        for (const float x : {-7.5f, 7.5f})
            box(out, neon, gate, x, 4.5f, 0.0f, 0.5f, 11.0f, 0.5f);
        box(out, neon, gate, 0.0f, 10.0f, 0.0f, 15.5f, 0.5f, 0.5f);
    }
    constexpr float kLights = 11.0f;
    for (float at = floorf(here / kLights) * kLights; at < here + kSeen; at += kLights)
    {
        const int which = static_cast<int>(at / kLights + 0.5f);
        const Frame f = frameOf(m_path.place(at));
        for (int s = 0; s < 2; ++s)
        {
            const float level =
                static_cast<float>(PixelArt::hash(which, static_cast<int>(beat) + 50 * s, 81u) %
                                   100u) /
                100.0f;
            const float high = 1.0f + (3.0f + 13.0f * loud) * level * (0.35f + 0.65f * pulse);
            box(out, paint(mixed(colour, {255, 255, 255}, 0.3f * level), 0.35f + 0.5f * loud), f,
                s == 0 ? -17.0f : 17.0f, 0.5f * high - 4.0f, 0.0f, 1.6f, high, 1.6f);
        }
    }
    // the two frames the notes are pressed in
    const Frame front = frameOf(m_path.place(here + kReach));
    for (int key = 0; key < 2; ++key)
    {
        const float x = key == 0 ? kAside : -kAside; // (its side is the left)
        const float lit = (std::max)(0.0f, 1.0f - (m_seconds - m_pressedAt[key]) / 0.18f);
        const Prop edge = paint(mixed(kKeys[key], {255, 255, 255}, lit), 0.45f + 1.0f * lit);
        const float half = 1.55f + 0.25f * lit;
        for (const float e : {-half, half})
        {
            box(out, edge, front, x + e, kNoteUp, 0.0f, 0.24f, 2.0f * half + 0.24f, 0.24f);
            box(out, edge, front, x, kNoteUp + e, 0.0f, 2.0f * half, 0.24f, 0.24f);
        }
    }
    const std::vector<BeatSong::Note> &notes = BeatSong::notes();
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const BeatSong::Note &note = notes[i];
        const State &state = m_states[i];
        const float along = distanceAt(note.at) + kReach;
        if (along < here - 5.0f || along > here + kSeen)
            continue;
        const Frame f =
            frameOf(m_path.place(along)).moved(note.key == 0 ? kAside : -kAside, kNoteUp, 0.0f);
        if (state.hitAt >= 0.0f)
        {
            const Colour bits[] = {kKeys[note.key], {255, 255, 255}};
            burst(out, f.at, m_seconds - state.hitAt, 0.5f, state.hit == Hit::Perfect ? 16 : 8,
                  20.0f, 0.7f, static_cast<int>(i), bits, 2, 1.1f);
            continue;
        }
        const Frame gem = f.rolled(45.0f);
        const float size = 1.5f + 0.25f * pulse;
        box(out, paint(kKeys[note.key], state.missed ? 0.1f : 1.0f), gem, 0.0f, 0.0f, 0.0f, size,
            size, size);
        box(out, paint({255, 255, 255}, state.missed ? 0.1f : 1.2f), gem, 0.0f, 0.0f, 0.0f,
            0.55f * size, 0.55f * size, size + 0.12f);
    }
    // fireworks on the beat for a row of ten and more
    if (m_row >= 10)
        for (int back = 0; back < 3; ++back)
        {
            const int which = static_cast<int>(beat) - back;
            const float since = static_cast<float>(which) * BeatSong::kBeat;
            if (which < 0 || (which % 2 != 0 && m_row < 20))
                continue;
            const Frame f = frameOf(m_path.place(distanceAt(since) + 105.0f));
            const float aside = which % 4 < 2 ? 34.0f : -34.0f;
            const Colour bits[] = {hue(since), {255, 255, 255}, kKeys[which % 2]};
            burst(out, f.point(aside, 30.0f + 4.0f * static_cast<float>(which % 3), 0.0f),
                  m_seconds - since, 1.5f, 34, 30.0f, 1.5f, which * 31, bits, 3, 1.2f);
        }
    return out;
}
