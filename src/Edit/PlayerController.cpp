/************************************************************************
     File:        PlayerController.cpp

     Comment:     See PlayerController.h.

*************************************************************************/

#include "PlayerController.h"

#include <math.h>

#include <algorithm>

namespace
{
constexpr float kTick = 1.0f / 120.0f; // the longest step, seconds
constexpr float kStride = 0.5f;        // ... and way, before it looks for what is in between
constexpr float kProbe = 0.125f;       // how closely it looks for the top of a step
constexpr float kSkin = 0.02f;         // the feet over the ground, as it is asked
constexpr float kGrip = 10.0f;         // how soon it walks as fast as it wants to
constexpr float kAirPush = 45.0f;      // steering without a paraglider
constexpr float kSettles = 14.0f;      // the eye after a step
constexpr float kForgives = 0.12f;     // seconds: jumping a little late, or early
constexpr float kNearGround = 1.8f;    // a jump down there is for the next one, not to glide
constexpr float kTooFast = -45.0f;     // falling, no ledge can be held on to
constexpr float kWades = 2.6f;         // deeper than this it swims
constexpr float kShore = 3.8f;         // over the water, as high as a swimmer gets out
constexpr float kSurfaces = 0.35f;     // so near to where it floats a diver has come up
constexpr float kLeaps = 1.5f;         // ... and so far under that it can still leap out
constexpr float kLooksDown = 0.5f;     // radians: swimming on, one dives from the surface
constexpr float kLevel = 0.10f;        // radians: under water nobody looks that level
constexpr float kTurnsGliding = 1.5f;  // radians a second at the most
constexpr float kLeans = 0.9f;         // radians to the side of where one looks
constexpr float kKeepsSpeed = 0.35f;   // of more than its own, lost each second
constexpr float kRippleEvery = 0.45f;  // seconds, swimming
constexpr float kTurn = 6.2831853f;
constexpr float kStrideLong = 4.2f, kStrideFaster = 0.10f; // both steps: and more a unit a second
constexpr float kStrokeLong = 7.0f, kTreads = 0.5f; // a kick with each leg; at rest, a second
constexpr float kPaces = 10.0f;                     // how soon the stride is as wide as it goes
constexpr float kJumped = 12.0f; // a box further away than this is another one now
constexpr float kKnocks = 9.0f;  // to the side, by a car that comes

float eased(float seconds, float rate)
{
    return 1.0f - expf(-rate * seconds);
}

float kept(float v, float low, float high)
{
    return (std::min)(high, (std::max)(low, v));
}

float smooth(float a, float b, float v)
{
    const float t = kept((v - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float dot(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Pnt3f minus(const Pnt3f &a, const Pnt3f &b)
{
    return Pnt3f(a.x - b.x, a.y - b.y, a.z - b.z);
}

// How far a body with its middle there is into the box along `axis`, which has
// any length; 0 or less: there it is beside it.
float into(const Pnt3f &middle, const PlayerController::Box &box, const Pnt3f &axis)
{
    constexpr float kWide = PlayerController::kHalfWidth;
    constexpr float kTall = 0.5f * PlayerController::kHeight - kSkin;
    const float body = kWide * (fabsf(axis.x) + fabsf(axis.z)) + kTall * fabsf(axis.y);
    const float car = box.half.x * fabsf(dot(box.side, axis)) +
                      box.half.y * fabsf(dot(box.up, axis)) +
                      box.half.z * fabsf(dot(box.forward, axis));
    return body + car - fabsf(dot(minus(middle, box.at), axis));
}

// (two boxes that do not touch have a plane between them, square to a side of
// one of them or along an edge of each)
bool touches(const Pnt3f &feet, const PlayerController::Box &box)
{
    const Pnt3f middle(feet.x, feet.y + 0.5f * PlayerController::kHeight, feet.z);
    const Pnt3f mine[3] = {Pnt3f(1.0f, 0.0f, 0.0f), Pnt3f(0.0f, 1.0f, 0.0f),
                           Pnt3f(0.0f, 0.0f, 1.0f)};
    const Pnt3f its[3] = {box.side, box.up, box.forward};
    for (const Pnt3f &axis : mine)
        if (into(middle, box, axis) <= 0.0f)
            return false;
    for (const Pnt3f &axis : its)
        if (into(middle, box, axis) <= 0.0f)
            return false;
    for (const Pnt3f &a : mine)
        for (const Pnt3f &b : its)
        {
            const Pnt3f axis = a * b;
            if (dot(axis, axis) > 1.0e-4f && into(middle, box, axis) <= 0.0f)
                return false;
        }
    return true;
}

// Which way is wanted, over the ground: no longer than 1.
Pnt3f wanted(const PlayerController::Input &input)
{
    const float c = cosf(input.heading), s = sinf(input.heading);
    Pnt3f way(c * input.ahead - s * input.aside, 0.0f, s * input.ahead + c * input.aside);
    if (const float size = hypotf(way.x, way.z); size > 1.0f)
    {
        way.x /= size;
        way.z /= size;
    }
    return way;
}
} // namespace

//************************************************************************
//
// * What it asks of the world
//========================================================================
// (corners closer together than a block, and points as close up its height:
// no block fits between them)
bool PlayerController::fits(const Pnt3f &feet) const
{
    // (a rail is narrower than the body, so it is looked for in its middle too)
    if (m_world.rails)
        for (float x : {-kHalfWidth, 0.0f, kHalfWidth})
            for (float z : {-kHalfWidth, 0.0f, kHalfWidth})
                if (m_world.rails(feet.x + x, feet.y + kSkin, feet.y + kHeight - kSkin, feet.z + z))
                    return false;
    if (boxAt(feet) >= 0)
        return false;
    if (!m_world.solid)
        return true;
    constexpr int kUp = 5;
    for (int i = 0; i < kUp; ++i)
    {
        const float y =
            feet.y + kSkin + (kHeight - 2.0f * kSkin) * static_cast<float>(i) / (kUp - 1);
        for (float x : {-kHalfWidth, kHalfWidth})
            for (float z : {-kHalfWidth, kHalfWidth})
                if (m_world.solid(feet.x + x, y, feet.z + z))
                    return false;
    }
    return true;
}

int PlayerController::boxAt(const Pnt3f &feet) const
{
    for (size_t i = 0; i < m_boxes.size(); ++i)
        if (touches(feet, m_boxes[i]))
            return static_cast<int>(i);
    return -1;
}

int PlayerController::boxBelow() const
{
    return m_mode == Mode::Ground ? boxAt(Pnt3f(m_at.x, m_at.y - 0.12f, m_at.z)) : -1;
}

bool PlayerController::standsOn(float below) const
{
    return !fits(Pnt3f(m_at.x, m_at.y - below, m_at.z));
}

float PlayerController::drop(float most) const
{
    float free = 0.0f, hit = most;
    for (float d = kProbe;; d += kProbe)
    {
        d = (std::min)(d, most);
        if (standsOn(d))
        {
            hit = d;
            break;
        }
        free = d;
        if (d >= most)
            return most;
    }
    for (int i = 0; i < 8; ++i)
    {
        const float middle = 0.5f * (free + hit);
        (standsOn(middle) ? hit : free) = middle;
    }
    return free;
}

float PlayerController::waterAt(const Pnt3f &at) const
{
    if (m_world.water)
        return m_world.water(at.x, at.y, at.z);
    return at.y < kSea ? kSea : kDry;
}

float PlayerController::updraft(const Pnt3f &at) const
{
    float rises = 0.0f;
    if (!m_glider.thermals)
        return rises;
    for (const Thermal &thermal : m_thermals)
    {
        const float off =
            hypotf(at.x - thermal.x, at.z - thermal.z) / (std::max)(1.0f, thermal.radius);
        if (off < 1.0f && at.y < thermal.top)
            rises += thermal.strength * (1.0f - smooth(0.35f, 1.0f, off)) *
                     (1.0f - smooth(thermal.top - 50.0f, thermal.top, at.y));
    }
    return rises;
}

float PlayerController::speed() const
{
    return hypotf(m_velocity.x, m_velocity.z);
}

float PlayerController::altitude() const
{
    const float ground = m_world.ground ? m_world.ground(m_at.x, m_at.z) : kSea;
    return (std::max)(0.0f, m_at.y - (std::max)(ground, kSea));
}

float PlayerController::depth() const
{
    const float surface = waterAt(m_at);
    return surface > kDry ? (std::max)(0.0f, surface - m_at.y) : 0.0f;
}

bool PlayerController::nearSurface() const
{
    return depth() < kFloats + kLeaps;
}

// (deep down nothing of it is seen on the water)
void PlayerController::stir(float strength)
{
    m_stirred = 0.0f;
    if (m_world.ripple && depth() < kEyes + kStirs)
        m_world.ripple(m_at.x, m_at.z, kept(strength, 0.0f, 1.0f));
}

//************************************************************************
//
// * Where it is put
//========================================================================
void PlayerController::reset()
{
    World world = std::move(m_world);
    std::vector<Thermal> thermals = std::move(m_thermals);
    std::vector<Box> boxes = std::move(m_boxes);
    const Glider glider = m_glider;
    const float swims = m_swims, leaps = m_leaps;
    *this = PlayerController();
    m_glider = glider;
    m_swims = swims;
    m_leaps = leaps;
    m_world = std::move(world);
    m_thermals = std::move(thermals);
    m_boxes = std::move(boxes);
}

void PlayerController::setBoxes(std::vector<Box> boxes)
{
    const int on = boxBelow();
    std::vector<Box> before = std::move(m_boxes);
    m_boxes = std::move(boxes);
    if (on < 0 || m_boxes.size() != before.size())
        return;
    const Box &was = before[static_cast<size_t>(on)], &is = m_boxes[static_cast<size_t>(on)];
    const Pnt3f moved = minus(is.at, was.at);
    if (dot(moved, moved) > kJumped * kJumped)
        return;
    // the same place on it as before
    const Pnt3f off = minus(m_at, was.at);
    const Pnt3f to = is.at + is.side * dot(off, was.side) + is.up * dot(off, was.up) +
                     is.forward * dot(off, was.forward);
    // (over it by a hair: a slope that turns may take the feet into it)
    for (const float up : {0.0f, 0.05f, 0.2f})
        if (fits(Pnt3f(to.x, to.y + up, to.z)))
        {
            m_at = Pnt3f(to.x, to.y + up, to.z);
            return;
        }
}

void PlayerController::setGlider(float speed, float fall, bool thermals)
{
    m_glider = {(std::max)(0.1f, speed), (std::max)(0.1f, fall), thermals};
}

void PlayerController::setLimbs(float swims, float leaps)
{
    m_swims = kept(swims, 0.5f, 3.0f);
    m_leaps = kept(leaps, 0.5f, 2.0f);
}

void PlayerController::place(const Pnt3f &feet)
{
    reset();
    m_at = feet;
    getOut();
    if (const float down = drop(kStep); down < kStep)
    {
        m_at.y -= down;
        m_mode = Mode::Ground;
    }
    m_lag = 0.0f;
}

void PlayerController::eject(const Pnt3f &feet, const Pnt3f &forward, float speed)
{
    reset();
    m_at = feet;
    getOut();
    m_lag = 0.0f;
    // (all its speed goes on over the ground, uphill too; and some of its
    // climbing helps)
    const float flat = (std::max)(0.05f, hypotf(forward.x, forward.z));
    m_velocity =
        Pnt3f(forward.x / flat * speed, kThrow + 0.5f * (std::max)(0.0f, forward.y * speed),
              forward.z / flat * speed);
    m_mode = Mode::Air;
    m_thrown = true;
}

void PlayerController::glideFrom(const Pnt3f &feet, float heading)
{
    reset();
    m_at = feet;
    getOut();
    m_lag = 0.0f;
    const float fast = kGlide * m_glider.speed;
    m_velocity = Pnt3f(cosf(heading) * fast, -kSinks * m_glider.fall, sinf(heading) * fast);
    m_mode = Mode::Glide;
    m_opened = 1.0f;
}

// In a block (one was put there, or a hill was): up, to the first room.
void PlayerController::getOut()
{
    if (fits(m_at))
        return;
    pushedOut();
    if (fits(m_at))
        return;
    for (float up = kProbe; up < 40.0f; up += kProbe)
        if (fits(Pnt3f(m_at.x, m_at.y + up, m_at.z)))
        {
            m_at.y += up;
            m_lag += up;
            return;
        }
}

// A car has come to where it is: to the side of it, or in front of it, or
// behind; the shortest of these ways, but not to stay in front of one that goes.
void PlayerController::pushedOut()
{
    const int which = boxAt(m_at);
    if (which < 0)
        return;
    const Box &box = m_boxes[static_cast<size_t>(which)];
    const Pnt3f middle(m_at.x, m_at.y + 0.5f * kHeight, m_at.z);
    struct Way
    {
        float x, z, far, costs;
    };
    Way ways[4];
    const float goes = fabsf(dot(box.velocity, box.forward));
    for (int k = 0; k < 4; ++k)
    {
        const Pnt3f &face = k < 2 ? box.side : box.forward;
        const float flat = hypotf(face.x, face.z);
        if (flat < 0.1f)
        {
            ways[k] = {0.0f, 0.0f, 0.0f, 1.0e6f};
            continue;
        }
        // (over the ground: a little further than square to a side that leans)
        const float sign = k % 2 == 0 ? 1.0f : -1.0f;
        const float reaches = into(middle, box, face) + fabsf(dot(minus(middle, box.at), face));
        const float far = (reaches - sign * dot(minus(middle, box.at), face)) / flat + 2.0f * kSkin;
        ways[k] = {sign * face.x / flat, sign * face.z / flat, far,
                   far + (k < 2 ? 0.0f : 0.5f * goes)};
    }
    std::sort(ways, ways + 4, [](const Way &a, const Way &b) { return a.costs < b.costs; });
    for (const Way &way : ways)
    {
        if (way.costs > 1.0e5f)
            continue;
        // (and up a step, where there is one beside the track)
        for (const float up : {0.0f, 0.5f, 1.0f, kStep})
        {
            const Pnt3f to(m_at.x + way.x * way.far, m_at.y + up, m_at.z + way.z * way.far);
            if (!fits(to))
                continue;
            m_at = to;
            m_lag += up;
            if (goes > 1.0f)
            {
                m_velocity.x += way.x * (std::min)(kKnocks, goes);
                m_velocity.z += way.z * (std::min)(kKnocks, goes);
            }
            return;
        }
    }
}

// How far it has come in this step, for its legs.
void PlayerController::strides(const Pnt3f &from, float dt)
{
    // (a diver kicks on the way up and down as well)
    const float flat = hypotf(m_at.x - from.x, m_at.z - from.z);
    const float way = diving() ? hypotf(flat, m_at.y - from.y) : flat, goes = way / dt;
    float turns = 0.0f;
    if (m_mode == Mode::Swim)
        turns = (std::max)(way / kStrokeLong, kTreads * dt);
    else if (m_mode == Mode::Ground)
        turns = way / (kStrideLong + kStrideFaster * goes);
    m_stride += kTurn * turns;
    m_stride -= floorf(m_stride / kTurn) * kTurn;
    const float whole = m_mode == Mode::Swim ? kSwimFast : kRun;
    m_pace += (kept(goes / whole, 0.0f, 1.0f) - m_pace) * eased(dt, kPaces);
}

//************************************************************************
//
// * As time goes by
//========================================================================
PlayerController::Did PlayerController::jump()
{
    switch (m_mode)
    {
    case Mode::Swim:
        if (!nearSurface()) // (held down it swims up: swim())
            return Did::Nothing;
        m_velocity.y = 0.95f * kJump;
        m_mode = Mode::Air;
        m_dives = false;
        m_dry = 0.3f;
        stir(0.6f);
        return Did::Jumped;
    case Mode::Glide:
        m_mode = Mode::Air;
        return Did::Stowed;
    case Mode::Air:
        if (m_late <= 0.0f)
        {
            if (!m_thrown && m_velocity.y < 0.0f && drop(kNearGround) < kNearGround)
            {
                m_soon = kForgives;
                return Did::Nothing;
            }
            m_mode = Mode::Glide;
            m_thrown = false;
            return Did::Opened;
        }
        break;
    case Mode::Ground:
        break;
    }
    if (const int on = boxBelow(); on >= 0) // off a car, as fast as it goes
    {
        m_velocity.x += m_boxes[static_cast<size_t>(on)].velocity.x;
        m_velocity.z += m_boxes[static_cast<size_t>(on)].velocity.z;
    }
    m_velocity.y = kJump * m_leaps;
    m_mode = Mode::Air;
    m_late = m_soon = 0.0f;
    return Did::Jumped;
}

void PlayerController::advance(float seconds, const Input &input)
{
    if (!(seconds > 0.0f))
        return;
    const int steps = (std::max)(1, static_cast<int>(ceilf(seconds / kTick)));
    const float dt = seconds / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i)
        tick(dt, input);
}

void PlayerController::tick(float dt, const Input &input)
{
    m_late = (std::max)(0.0f, m_late - dt);
    m_soon = (std::max)(0.0f, m_soon - dt);
    m_dry = (std::max)(0.0f, m_dry - dt);
    m_stirred += dt;
    m_lag -= m_lag * eased(dt, kSettles);
    getOut();

    const float surface = waterAt(m_at);
    const float depth = surface > kDry ? surface - m_at.y : 0.0f;
    if (m_mode != Mode::Swim && m_dry <= 0.0f && depth > kWades)
    {
        // (how hard it hits the water is how much it stirs it)
        stir(0.25f + 0.02f * fabsf(m_velocity.y) + 0.004f * speed());
        m_velocity.y *= 0.35f;
        m_mode = Mode::Swim;
        m_thrown = false;
        // (put down there, or out of the tunnel's end; not whoever falls in)
        m_dives = depth > kFloats + kLeaps;
    }
    else if (m_mode == Mode::Swim && (depth < 0.5f || (depth < kWades - 0.4f && standsOn(0.2f))))
    {
        m_mode = Mode::Air; // (and at once onto the ground, where there is some)
        stir(0.2f);
    }

    if (m_thrown && input.rise && m_velocity.y <= 0.0f && m_mode == Mode::Air)
        jump();

    const Pnt3f from = m_at;
    switch (m_mode)
    {
    case Mode::Ground:
        walk(dt, input, depth);
        break;
    case Mode::Air:
        fall(dt, input);
        break;
    case Mode::Glide:
        glide(dt, input);
        break;
    case Mode::Swim:
        swim(dt, input, surface);
        break;
    }
    strides(from, dt);
    m_opened += ((gliding() ? 1.0f : 0.0f) - m_opened) * eased(dt, 9.0f);
    if (!gliding())
        m_lean -= m_lean * eased(dt, 6.0f);
    if (m_at.x != kept(m_at.x, -m_world.reach, m_world.reach) ||
        m_at.z != kept(m_at.z, -m_world.reach, m_world.reach))
    {
        m_at.x = kept(m_at.x, -m_world.reach, m_world.reach);
        m_at.z = kept(m_at.z, -m_world.reach, m_world.reach);
        m_velocity.x = m_velocity.z = 0.0f;
    }
}

void PlayerController::walk(float dt, const Input &input, float depth)
{
    const Pnt3f way = wanted(input);
    const float pace = (input.fast ? kRun : kWalk) * (1.0f - 0.35f * smooth(0.5f, kWades, depth));
    m_velocity.x += (way.x * pace - m_velocity.x) * eased(dt, kGrip);
    m_velocity.z += (way.z * pace - m_velocity.z) * eased(dt, kGrip);
    m_velocity.y = 0.0f;
    if (depth > 0.5f && speed() > 4.0f && m_stirred > kRippleEvery)
        stir(0.15f);
    across(m_velocity.x * dt, m_velocity.z * dt, true);
    if (m_soon > 0.0f)
    {
        jump();
        return;
    }
    if (standsOn(0.06f))
        return;
    // down a step, or else over the edge
    if (const float down = drop(kStep); down < kStep)
    {
        m_at.y -= down;
        m_lag -= down;
        return;
    }
    m_mode = Mode::Air;
    m_late = kForgives;
}

void PlayerController::fall(float dt, const Input &input)
{
    const Pnt3f way = wanted(input);
    // (steering turns and slows it, but makes it no faster than it runs)
    const float before = speed();
    m_velocity.x += way.x * kAirPush * dt;
    m_velocity.z += way.z * kAirPush * dt;
    const float most = (std::max)(before, input.fast ? kRun : kWalk);
    if (const float now = speed(); now > most)
    {
        m_velocity.x *= most / now;
        m_velocity.z *= most / now;
    }
    const float drag = 1.0f - 0.12f * dt;
    m_velocity.x *= drag;
    m_velocity.z *= drag;
    m_velocity.y = (std::max)(-kFastestFall, m_velocity.y - kGravity * dt);
    across(m_velocity.x * dt, m_velocity.z * dt, hypotf(way.x, way.z) > 0.1f);
    if (m_mode == Mode::Air)
        upDown(m_velocity.y * dt);
}

void PlayerController::glide(float dt, const Input &input)
{
    const float ahead = kept(input.ahead, -1.0f, 1.0f), aside = kept(input.aside, -1.0f, 1.0f);
    const float own = m_glider.speed * (ahead > 0.0f ? kGlide + (kDive - kGlide) * ahead
                                                     : kGlide + (kGlide - kSlowGlide) * ahead);
    const float sinks = m_glider.fall * (ahead > 0.0f ? kSinks + (kDiveSinks - kSinks) * ahead
                                                      : kSinks + (kSinks - kSlowSinks) * ahead);
    float fast = speed();
    // where it looks, and further to the side with A and D
    const float flies = fast > 0.5f ? atan2f(m_velocity.z, m_velocity.x) : input.heading;
    const float off = remainderf(input.heading + kLeans * aside - flies, 6.2831853f);
    const float turns = kept(2.4f * off, -kTurnsGliding, kTurnsGliding);
    m_lean += (turns / kTurnsGliding - m_lean) * eased(dt, 5.0f);
    if (fast > own)
        fast -= (fast - own) * eased(dt, ahead < 0.0f ? 1.4f : kKeepsSpeed);
    else
        fast = (std::min)(own, fast + 16.0f * dt);
    const float to = flies + turns * dt;
    m_velocity.x = cosf(to) * fast;
    m_velocity.z = sinf(to) * fast;
    // (faster than it flies by itself it hardly sinks)
    const float carried = kept((fast - own) / 80.0f, 0.0f, 1.0f);
    const float falls = -sinks * (1.0f - 0.7f * carried) + updraft(m_at);
    m_velocity.y += (falls - m_velocity.y) * eased(dt, m_velocity.y > falls ? 1.6f : 4.0f);
    across(m_velocity.x * dt, m_velocity.z * dt, true);
    if (m_mode == Mode::Glide)
        upDown(m_velocity.y * dt);
}

// At the surface it floats, and swims on level. Under it goes where it looks,
// up with `rise` and down with `sink`, and stays as deep as it is when nothing
// is held, until it comes up again.
void PlayerController::swim(float dt, const Input &input, float surface)
{
    Pnt3f way = wanted(input);
    const float pace = m_swims * (input.fast ? kSwimFast : kSwim);
    const float ahead = kept(input.ahead, -1.0f, 1.0f);
    const bool down = input.sink || (ahead > 0.1f && input.pitch < -kLooksDown);
    if (!m_dives && down && !input.rise && !standsOn(0.1f))
        m_dives = true;
    if (m_dives)
    {
        // (nearly level is level: nobody holds the mouse that still)
        const float looks =
            fabsf(input.pitch) < kLevel ? 0.0f : input.pitch - copysignf(kLevel, input.pitch);
        const float level = cosf(looks);
        way.x *= level;
        way.z *= level;
        way.y = ahead * sinf(looks) + (input.rise ? 1.0f : 0.0f) - (input.sink ? 1.0f : 0.0f);
        way.y = kept(way.y, -1.0f, 1.0f);
        // (no higher than where it floats)
        const float rises =
            (std::min)(way.y * pace, 4.0f * (std::max)(0.0f, surface - m_at.y - kFloats));
        m_velocity.y += (rises - m_velocity.y) * eased(dt, 4.0f);
        if (way.y > -0.05f && surface - m_at.y < kFloats + kSurfaces)
            m_dives = false;
    }
    else
    {
        const float rises = kept(2.5f * (surface - m_at.y - kFloats), -6.0f, 12.0f);
        m_velocity.y += (rises - m_velocity.y) * eased(dt, 5.0f);
    }
    m_velocity.x += (way.x * pace - m_velocity.x) * eased(dt, 4.0f);
    m_velocity.z += (way.z * pace - m_velocity.z) * eased(dt, 4.0f);
    if (speed() > 3.0f && m_stirred > kRippleEvery)
        stir(0.12f + 0.012f * speed());
    // (over the stones of the bed it goes as one who walks does; land() is for
    // who climbs out)
    const auto swimsOn = [&] {
        if (m_mode == Mode::Ground && waterAt(m_at) - m_at.y > kWades)
            m_mode = Mode::Swim;
        return m_mode == Mode::Swim;
    };
    const float sinks = m_velocity.y;
    across(m_velocity.x * dt, m_velocity.z * dt, hypotf(way.x, way.z) > 0.1f);
    if (!swimsOn())
        return;
    upDown(sinks * dt);
    if (m_mode == Mode::Ground) // (the bottom is no reason not to swim)
        m_mode = Mode::Swim;
}

//************************************************************************
//
// * Through the blocks
//========================================================================
void PlayerController::land()
{
    m_velocity.y = 0.0f;
    m_mode = Mode::Ground;
    m_thrown = false;
}

// One way after the other, so that it goes on along a wall. `wants`: it is
// steered there, so it may climb.
void PlayerController::across(float dx, float dz, bool wants)
{
    const int parts =
        (std::max)(1, static_cast<int>(ceilf((std::max)(fabsf(dx), fabsf(dz)) / kStride)));
    dx /= static_cast<float>(parts);
    dz /= static_cast<float>(parts);
    for (int i = 0; i < parts; ++i)
    {
        // along the side of a car, whichever way that is
        if (!m_boxes.empty())
            if (const int hit = boxAt(Pnt3f(m_at.x + dx, m_at.y, m_at.z + dz)); hit >= 0)
            {
                const Box &box = m_boxes[static_cast<size_t>(hit)];
                const Pnt3f middle(m_at.x, m_at.y + 0.5f * kHeight, m_at.z);
                const bool beside = into(middle, box, box.side) < into(middle, box, box.forward);
                const Pnt3f &on = beside ? box.forward : box.side;
                const float flat = (std::max)(0.1f, hypotf(on.x, on.z));
                const float ax = on.x / flat, az = on.z / flat, far = dx * ax + dz * az;
                const Pnt3f to(m_at.x + ax * far, m_at.y, m_at.z + az * far);
                if (fits(to))
                {
                    m_at = to;
                    const float goes = m_velocity.x * ax + m_velocity.z * az;
                    m_velocity.x = ax * goes;
                    m_velocity.z = az * goes;
                    dx = ax * far;
                    dz = az * far;
                    continue;
                }
                // (a corner of it against the flat of the body: off it sideways)
                const bool alongX = fabsf(dx) < fabsf(dz);
                const Pnt3f past(m_at.x + (alongX ? ax * far : 0.0f), m_at.y,
                                 m_at.z + (alongX ? 0.0f : az * far));
                if (fits(past))
                {
                    m_at = past;
                    continue;
                }
            }
        for (int k = 0; k < 2; ++k)
        {
            const float step = k == 0 ? dx : dz;
            if (step == 0.0f)
                continue;
            const Pnt3f to(m_at.x + (k == 0 ? step : 0.0f), m_at.y,
                           m_at.z + (k == 0 ? 0.0f : step));
            if (fits(to))
            {
                m_at = to;
                continue;
            }
            float most = m_mode == Mode::Ground ? kStep : 0.0f;
            if (m_mode == Mode::Swim && wants) // out of the water, onto the shore
                most = nearSurface() ? (std::max)(kStep, waterAt(m_at) - m_at.y + kShore) : kStep;
            else if (m_mode != Mode::Ground && wants && m_velocity.y > kTooFast)
                most = kStep;
            if (most > 0.0f && climb(to, most))
                continue;
            (k == 0 ? m_velocity.x : m_velocity.z) = 0.0f;
            (k == 0 ? dx : dz) = 0.0f;
        }
    }
}

// Onto what is in the way, when it is no higher than `most`.
bool PlayerController::climb(const Pnt3f &to, float most)
{
    float hit = 0.0f, free = -1.0f;
    for (float up = kProbe; up <= most; up += kProbe)
    {
        if (!fits(Pnt3f(m_at.x, m_at.y + up, m_at.z)))
            return false; // (the ceiling)
        if (fits(Pnt3f(to.x, to.y + up, to.z)))
        {
            free = up;
            break;
        }
        hit = up;
    }
    if (free < 0.0f)
        return false;
    for (int i = 0; i < 6; ++i)
    {
        const float middle = 0.5f * (free + hit);
        (fits(Pnt3f(to.x, to.y + middle, to.z)) ? free : hit) = middle;
    }
    if (m_mode == Mode::Swim)
        stir(0.3f);
    m_at = Pnt3f(to.x, to.y + free, to.z);
    m_lag += free;
    land();
    return true;
}

void PlayerController::upDown(float dy)
{
    const int parts = (std::max)(1, static_cast<int>(ceilf(fabsf(dy) / kStride)));
    dy /= static_cast<float>(parts);
    for (int i = 0; i < parts; ++i)
    {
        if (fits(Pnt3f(m_at.x, m_at.y + dy, m_at.z)))
        {
            m_at.y += dy;
            continue;
        }
        // as near as it gets
        float free = 0.0f, hit = 1.0f;
        for (int k = 0; k < 10; ++k)
        {
            const float middle = 0.5f * (free + hit);
            (fits(Pnt3f(m_at.x, m_at.y + dy * middle, m_at.z)) ? free : hit) = middle;
        }
        m_at.y += dy * free;
        if (dy < 0.0f)
            land();
        else
            m_velocity.y = 0.0f;
        return;
    }
}
