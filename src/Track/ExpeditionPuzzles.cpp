/************************************************************************
     File:        ExpeditionPuzzles.cpp

     Comment:     See ExpeditionPuzzles.h.

*************************************************************************/

#include "ExpeditionPuzzles.h"

#include <math.h>

#include <algorithm>
#include <sstream>

#include "RealmRails.h"

namespace Expedition
{
namespace
{
float smooth(float a, float b, float v)
{
    const float t = (std::min)(1.0f, (std::max)(0.0f, (v - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

float mix(float a, float b, float t)
{
    return a + (b - a) * t;
}

int bits(unsigned int mask)
{
    int count = 0;
    for (; mask != 0; mask &= mask - 1)
        ++count;
    return count;
}

bool hasBit(unsigned int mask, int which, int count)
{
    return which >= 0 && which < count && (mask >> which & 1u) != 0;
}

float dayHour(float hour) // 0 to 24
{
    hour = fmodf(hour, 24.0f);
    return hour < 0.0f ? hour + 24.0f : hour;
}

constexpr const char *kTicketWords[] = {"ticket", "stamp", "part"};
} // namespace

//************************************************************************
//
// * The travelers, and what they bring
//========================================================================
const Blueprint &blueprint(int traveler)
{
    static constexpr Blueprint kAll[TRAVELERS] = {
        {"The Flower Grower", "Hub Expansion", Realm::GLIMMER, 1, 125.0f},
        {"The Lighthouse Keeper", "Watertight Subsea Rails", Realm::HARBOUR, 2, 135.0f},
        {"The Mountain Carpenter", "Reinforced Furnace and Cog Traction", Realm::RIDGE, 3, 160.0f},
        {"The Old Depot Mechanic", "Rock Drill and Long Suspension Cables", Realm::CANYON, 4,
         220.0f},
        {"The Tea Coast Traveler", "Cloud-Peak Cog Rail and Thermal Glider", Realm::TEA, 5,
         260.0f}};
    return kAll[(std::min)(static_cast<int>(TRAVELERS) - 1, (std::max)(0, traveler))];
}

bool Blueprints::reunite(int traveler)
{
    if (traveler < 0 || traveler >= TRAVELERS || aboard(traveler))
        return false;
    m_aboard |= 1u << traveler;
    return true;
}

bool Blueprints::aboard(int traveler) const
{
    return hasBit(m_aboard, traveler, TRAVELERS);
}

int Blueprints::reunited() const
{
    return bits(m_aboard);
}

Abilities abilities(const Blueprints &blueprints, const Album &album)
{
    Abilities can;
    for (int i = 0; i < TRAVELERS; ++i)
        if (blueprints.has(i))
            can.span = (std::max)(can.span, blueprint(i).span);
    if (blueprints.has(FLOWER_GROWER))
    {
        can.anchors += 100;
        can.droneRadius += 60.0f;
        can.cruise += 17.0f;
    }
    can.underSea = blueprints.has(LIGHTHOUSE_KEEPER);
    if (blueprints.has(MOUNTAIN_CARPENTER))
    {
        can.thrust = 1.4f;
        can.climbs = 0.62f;
    }
    can.throughRock = blueprints.has(DEPOT_MECHANIC);
    can.cloudRail = can.thermals = blueprints.has(TEA_TRAVELER);
    if (can.cloudRail) // (a cog holds on any slope rails may have)
        can.climbs = 1.0f;

    // a little for each of what was found: all of them take the drone from
    // 160 to the 280 units it can go at most
    const auto gifts = [&album](Gift gift) { return static_cast<float>(album.gifts(gift)); };
    can.anchors += 4 * album.gifts(Gift::Anchors);
    can.span += 1.5f * gifts(Gift::Span);
    can.droneRadius = (std::min)(280.0f, can.droneRadius + 5.5f * gifts(Gift::Drone));
    can.glideSpeed += 0.015f * gifts(Gift::Glide);
    can.glideFall -= 0.015f * gifts(Gift::Glide);
    can.cruise += 0.8f * gifts(Gift::Furnace);
    if (blueprints.sandbox())
    {
        can.anchors = Abilities::kUnlimited;
        can.droneRadius = 280.0f;
    }
    // the relics: each of them over whatever there is
    if (album.took(HELMET))
        can.swims = 1.6f;
    if (album.took(GAUGE))
        can.steam = 1.6f;
    if (album.took(LENS))
        can.droneRadius *= 1.25f;
    if (album.took(SAIL))
        can.glideFall *= 0.68f;
    if (album.took(GOGGLES))
        can.glideSpeed *= 1.25f;
    if (album.took(FEATHER))
        can.leaps = 1.35f; // (nearly twice as high)
    return can;
}

//************************************************************************
//
// * Old tickets, stamps and parts of blueprints
//========================================================================
const std::vector<Ticket> &tickets()
{
    static const std::vector<Ticket> all = [] {
        std::vector<Ticket> made;
        const auto gift = [&made] {
            return static_cast<Gift>(made.size() % static_cast<size_t>(Gift::Kinds));
        };
        for (int i = 0; i < Realm::SITES; ++i)
        {
            // (off the middle, each another way, but on the place's own ground)
            const Realm::Site &site = Realm::site(i);
            const float away = 0.45f * site.flat + 4.0f, angle = 2.39996f * static_cast<float>(i);
            made.push_back({site.beacon ? Ticket::Part : Ticket::OldTicket, gift(), site.region,
                            site.name, site.x + away * cosf(angle), site.z + away * sinf(angle)});
        }
        for (const RealmRails::Station &station : RealmRails::stations())
        {
            // on the platform, near its end
            const RealmRails::Point p = RealmRails::at(
                RealmRails::lines()[static_cast<size_t>(station.line)], station.point);
            const float along = made.size() % 2 == 0 ? 24.0f : -24.0f;
            made.push_back({Ticket::Stamp, gift(), station.region, station.name,
                            p.x + (station.alongX ? along : 9.0f),
                            p.z + (station.alongX ? 9.0f : along)});
        }
        return made;
    }();
    return all;
}

// (where nothing is built on the bed the ground there; HandReachCheck compares
// them with the blocks, and gets to each)
const RelicPlace &relicPlace(int relic)
{
    static const RelicPlace kPlaces[RELICS] = {
        {"The Diver's Helmet", "You swim much faster, for good", Realm::HARBOUR,
         Pnt3f(-1468.75f, -35.0f, 463.75f), true},
        {"The Brass Gauge", "The boiler's steam lasts much longer, for good", Realm::SUNKEN,
         Pnt3f(-1788.75f, -97.5f, 1401.25f), true},
        {"The Signal Lens", "The drone flies further from everywhere, for good", Realm::SUNKEN,
         Pnt3f(-1636.25f, -97.5f, 1491.25f), true},
        {"The Silk Sail", "The paraglider sinks a third slower, for good", Realm::RIDGE,
         Pnt3f(-1928.75f, 260.0f, -1848.75f), false},
        {"The Keeper's Goggles", "The paraglider flies faster, for good", Realm::HARBOUR,
         Pnt3f(-2423.75f, 112.5f, -508.75f), false},
        {"The Heron's Feather", "You jump nearly twice as high, for good", Realm::TEA,
         Pnt3f(2553.75f, 142.5f, 51.25f), false}};
    return kPlaces[(std::min)(static_cast<int>(RELICS) - 1, (std::max)(0, relic))];
}

int Album::touched(const Pnt3f &feet) const
{
    for (int i = 0; i < RELICS; ++i)
    {
        const Pnt3f &at = relicPlace(i).at;
        if (!took(i) && hypotf(at.x - feet.x, at.z - feet.z) < kTouches &&
            fabsf(at.y - feet.y) < kTouches)
            return i;
    }
    return -1;
}

bool Album::take(int relic)
{
    if (relic < 0 || relic >= RELICS || took(relic))
        return false;
    m_took[static_cast<size_t>(relic)] = true;
    return true;
}

void Album::put(int relic)
{
    if (relic >= 0 && relic < RELICS)
        m_took[static_cast<size_t>(relic)] = false;
}

int Album::relics() const
{
    return static_cast<int>(std::count(m_took.begin(), m_took.end(), true));
}

bool Album::collect(int ticket)
{
    if (ticket < 0 || ticket >= static_cast<int>(tickets().size()) || has(ticket))
        return false;
    m_has.resize(tickets().size(), false);
    m_has[static_cast<size_t>(ticket)] = true;
    ++m_gifts[static_cast<size_t>(tickets()[static_cast<size_t>(ticket)].gift)];
    return true;
}

bool Album::has(int ticket) const
{
    return ticket >= 0 && ticket < static_cast<int>(m_has.size()) &&
           m_has[static_cast<size_t>(ticket)];
}

int Album::count() const
{
    return static_cast<int>(std::count(m_has.begin(), m_has.end(), true));
}

int Album::countIn(int region) const
{
    int count = 0;
    for (size_t i = 0; i < m_has.size(); ++i)
        count += m_has[i] && tickets()[i].region == region ? 1 : 0;
    return count;
}

int Album::nearest(float x, float z, float reach) const
{
    int best = -1;
    float least = reach;
    const std::vector<Ticket> &all = tickets();
    for (size_t i = 0; i < all.size(); ++i)
        if (const float off = hypotf(all[i].x - x, all[i].z - z);
            off <= least && !has(static_cast<int>(i)))
        {
            least = off;
            best = static_cast<int>(i);
        }
    return best;
}

//************************************************************************
//
// * The tide gates
//========================================================================
const GatePlace &gatePlace(int gate)
{
    // (the harbour's: over its valve house, WorkPlaces::SEA_GATE)
    static constexpr GatePlace kPlaces[GATES] = {
        {"The Harbour Tide Gate", -1701.0f, 34.0f, true},
        {"The Gallery Tide Gate", -1489.0f, 1340.0f, false}};
    return kPlaces[(std::min)(static_cast<int>(GATES) - 1, (std::max)(0, gate))];
}

void TideGate::splash(const WaterWaves::Drop &drop)
{
    if (opening() || drop.radius <= 0.0f || drop.strength == 0.0f)
        return;
    // How high its ring still is there: measured on WaterWaves::WaveGrid,
    // whose waves the picture has (ExpeditionPuzzlesCheck compares them).
    const float off = (std::max)(drop.radius, hypotf(drop.x - m_x, drop.z - m_z));
    const float size = powf(drop.radius, 1.5f) / sqrtf(off) * 1.25f * expf(-off / 85.0f);
    const float height = (std::min)(3.0f, (std::max)(-3.0f, drop.strength * size));
    if (fabsf(height) < 0.2f * kSwing || m_rings.size() >= 256)
        return;
    m_rings.push_back({off / WaterWaves::kWaveSpeed, height,
                       (std::max)(0.15f, drop.radius / WaterWaves::kWaveSpeed)});
}

void TideGate::advance(float seconds)
{
    constexpr float kTick = 1.0f / 30.0f;
    static constexpr float kOver = 14.0f; // seconds after which a ring is no more
    const int ticks = (std::max)(1, static_cast<int>(ceilf(seconds / kTick)));
    const float tick = (std::max)(0.0f, seconds) / static_cast<float>(ticks);
    for (int i = 0; i < ticks && seconds > 0.0f; ++i)
    {
        float water = 0.0f;
        for (Ring &ring : m_rings)
        {
            ring.due -= tick;
            const float past = -ring.due / ring.width;
            // it comes quickly and lets go slowly
            water += ring.height * (past < 0.0f ? expf(-past * past) : 1.0f / (1.0f + past));
        }
        feel(water, tick);
    }
    m_rings.erase(std::remove_if(m_rings.begin(), m_rings.end(),
                                 [](const Ring &ring) { return ring.due < -kOver; }),
                  m_rings.end());
}

void TideGate::feel(float height, float seconds)
{
    m_height = height;
    m_quiet += seconds;
    if (opening())
    {
        m_lift = (std::min)(1.0f, m_lift + seconds / kLifts);
        return;
    }
    if (m_byHand)
        return;
    // A wave is a swing away from the still water that has turned back (the
    // water going back to rest is not another).
    const float back = 0.25f * kSwing;
    if (fabsf(height - m_turned) > fabsf(m_far - m_turned))
        m_far = height;
    else if (fabsf(height - m_far) > back)
    {
        const float swing = fabsf(m_far - m_turned);
        if (swing >= kSwing && fabsf(m_far) > fabsf(m_turned))
        {
            m_waves = m_quiet > kPatience ? 1 : m_waves + 1;
            m_quiet = 0.0f;
            m_wound = (std::min)(1.0f, m_wound + (std::min)(0.4f, 0.12f + 0.45f * swing));
        }
        m_turned = m_far;
        m_far = height;
    }
    if (m_quiet > kPatience && !opening())
        m_wound = (std::max)(0.0f, m_wound - 0.08f * seconds);
}

void TideGate::set(float wound, bool open)
{
    m_wound = open ? 1.0f : (std::min)(1.0f, (std::max)(0.0f, wound));
    m_lift = open ? 1.0f : 0.0f;
    m_rings.clear();
}

//************************************************************************
//
// * The hour, the weather, and what they show
//========================================================================
Weather weatherWith(float awake)
{
    struct Step
    {
        float awake;
        Weather weather;
    };
    static constexpr Step kSteps[] = {
        {0.0f, {0.75f, 0.60f, 1.00f, 0.0f}}, {1.0f, {0.30f, 0.40f, 0.80f, 0.0f}},
        {2.0f, {0.10f, 0.25f, 0.55f, 0.0f}}, {3.0f, {0.00f, 0.12f, 0.35f, 0.0f}},
        {4.0f, {0.00f, 0.08f, 0.20f, 0.0f}}, {5.0f, {0.00f, 0.03f, 0.08f, 0.3f}},
        {6.0f, {0.00f, 0.00f, 0.05f, 1.0f}}};
    const auto next = std::find_if(std::begin(kSteps) + 1, std::end(kSteps) - 1,
                                   [awake](const Step &step) { return awake <= step.awake; });
    const Weather &a = (next - 1)->weather, &b = next->weather;
    const float t = (std::min)(1.0f, (std::max)(0.0f, awake - (next - 1)->awake));
    return {mix(a.rain, b.rain, t), mix(a.fog, b.fog, t), mix(a.clouds, b.clouds, t),
            mix(a.aurora, b.aurora, t)};
}

void PocketWatch::turn(float hours)
{
    m_left = (std::min)(24.0f, (std::max)(-24.0f, m_left + hours));
}

void PocketWatch::set(float hour)
{
    m_hour = dayHour(hour);
    m_left = 0.0f;
}

void PocketWatch::advance(float seconds)
{
    if (m_left == 0.0f || seconds <= 0.0f)
        return;
    // most of the way at once, the last of it gently
    const float share = 1.0f - expf(-3.0f * seconds);
    float goes = m_left * share;
    if (fabsf(m_left - goes) < 0.01f)
        goes = m_left;
    m_hour = dayHour(m_hour + goes);
    m_left -= goes;
}

const Viewline &viewline(int secret)
{
    static const std::array<Viewline, SECRETS> all = [] {
        const auto site = [](int which) { return Realm::site(which); };
        const Realm::Site paddy = site(Realm::PADDY_FIELDS);
        const auto on = [](int line, int point) {
            return RealmRails::at(RealmRails::lines()[static_cast<size_t>(line)], point);
        };
        const RealmRails::Gap &arch =
            RealmRails::crossings()[static_cast<size_t>(RealmRails::FALLS_ARCH)];
        const RealmRails::Point falls = on(arch.line, (arch.from + arch.to) / 2);
        const auto sunken = std::find_if(
            RealmRails::stations().begin(), RealmRails::stations().end(),
            [](const RealmRails::Station &station) { return station.region == Realm::SUNKEN; });
        const RealmRails::Point beach = on(sunken->line, sunken->point);
        return std::array<Viewline, SECRETS>{{{"The Signpost in the Paddies", Realm::TEA, paddy.x,
                                               paddy.z, 120.0f, 5.6f, 8.2f, 0.7f, 0.2f, 0.35f},
                                              {"Sunset through the Arch", Realm::RIDGE, falls.x,
                                               falls.z, 170.0f, 16.8f, 19.0f, 0.7f, 0.2f, 0.45f},
                                              {"The Moonlit Station", Realm::SUNKEN, beach.x,
                                               beach.z, 150.0f, 21.0f, 3.5f, 0.8f, 0.1f, 0.3f}}};
    }();
    return all[static_cast<size_t>(
        (std::min)(static_cast<int>(SECRETS) - 1, (std::max)(0, secret)))];
}

float clarity(int secret, float hour, const Weather &weather)
{
    const Viewline &line = viewline(secret);
    // (over midnight too)
    const float length = dayHour(line.to - line.from), in = dayHour(hour - line.from);
    if (in > length)
        return 0.0f;
    const float light = smooth(0.0f, line.soft, in) * smooth(0.0f, line.soft, length - in);
    const auto clear = [](float much, float most) {
        return 1.0f - smooth(0.4f * most, most, much);
    };
    return light * clear(weather.rain, line.mostRain) * clear(weather.fog, line.mostFog);
}

int Viewlines::look(float x, float z, float hour, const Weather &weather, float seconds)
{
    int found = -1;
    for (int i = 0; i < SECRETS; ++i)
    {
        const Viewline &line = viewline(i);
        float &looked = m_looked[static_cast<size_t>(i)];
        if (this->found(i) || hypotf(line.x - x, line.z - z) > line.reach ||
            clarity(i, hour, weather) < kClear)
        {
            looked = 0.0f;
            continue;
        }
        looked += seconds;
        if (looked >= kLooks && found < 0)
        {
            set(i);
            found = i;
        }
    }
    return found;
}

bool Viewlines::found(int secret) const
{
    return hasBit(m_found, secret, SECRETS);
}

void Viewlines::set(int secret)
{
    if (secret >= 0 && secret < SECRETS)
        m_found |= 1u << secret;
}

//************************************************************************
//
// * The scrapbook
//========================================================================
int Scrapbook::see(const Moment &moment, float hour, const Weather &weather)
{
    const auto from = [&moment](float x, float z) {
        return hypotf(moment.at.x - x, moment.at.z - z);
    };
    const auto add = [this](int scrap) {
        if (has(scrap))
            return -1;
        set(scrap);
        return scrap;
    };
    const Realm::Site peak = Realm::site(Realm::OBSERVATORY);
    const Realm::Site bath = Realm::site(Realm::SPRINGS_TOWN);
    const bool atPeak = from(peak.x, peak.z) < 160.0f && moment.at.y > peak.level - 60.0f;
    const bool glided = m_fromPeak && !moment.gliding;
    if (moment.gliding)
        m_fromPeak = m_fromPeak || atPeak;
    else
        m_fromPeak = false; // (its glide is over, wherever that was)
    if (glided && !moment.riding && from(bath.x, bath.z) < 140.0f)
        return add(CLOUDS_TO_BATH);
    if (!moment.riding)
        return -1;
    if (moment.at.y < -20.0f && moment.whaleAway < 70.0f)
        return add(WHALE_BESIDE);
    const Viewline &arch = viewline(TWILIGHT_ARCH);
    if (from(arch.x, arch.z) < 60.0f && clarity(TWILIGHT_ARCH, hour, weather) >= Viewlines::kClear)
        return add(ARCH_AT_DUSK);
    return -1;
}

bool Scrapbook::has(int scrap) const
{
    return hasBit(m_has, scrap, SCRAPS);
}

void Scrapbook::set(int scrap)
{
    if (scrap >= 0 && scrap < SCRAPS)
        m_has |= 1u << scrap;
}

//************************************************************************
//
// * Echoes of the old days
//========================================================================
const std::vector<Echo> &echoes()
{
    static const std::vector<Echo> all = [] {
        // beside a place with a name, or on a station's platform
        const auto by = [](const char *name, int site, float dx, float dz, Echo::Doing doing,
                           int people, float faces) {
            const Realm::Site &at = Realm::site(site);
            return Echo{name, at.region, at.x + dx, at.z + dz, false, doing, people, faces};
        };
        const auto at = [](const char *name, const char *station, float along, Echo::Doing doing,
                           int people) {
            for (const RealmRails::Station &each : RealmRails::stations())
                if (std::string(each.name) == station)
                {
                    const RealmRails::Point p = RealmRails::at(
                        RealmRails::lines()[static_cast<size_t>(each.line)], each.point);
                    // (looking at the rails)
                    return Echo{name,
                                each.region,
                                p.x + (each.alongX ? along : 9.0f),
                                p.z + (each.alongX ? 9.0f : along),
                                true,
                                doing,
                                people,
                                each.alongX ? -1.5707963f : 3.1415927f};
                }
            return Echo{name, 0, 0.0f, 0.0f, false, doing, 0, 0.0f};
        };
        constexpr float kSouth = 1.5707963f;
        return std::vector<Echo>{
            by("Market day under the clock", Realm::CLOCK_TOWER, 16.0f, 12.0f, Echo::Standing, 3,
               kSouth),
            by("Blossoms on the water", Realm::CHERRY_CANAL, 12.0f, 8.0f, Echo::Sitting, 2, kSouth),
            at("The bench at the Sea Station", "The Sea Station", -14.0f, Echo::Sitting, 2),
            by("Nets to be mended", Realm::FISH_PIERS, 10.0f, 10.0f, Echo::Working, 2, 0.0f),
            by("Steam over the evening bath", Realm::SPRINGS_TOWN, 14.0f, 12.0f, Echo::Sitting, 3,
               kSouth),
            by("The wheelwright", Realm::WATER_WHEEL, 14.0f, 10.0f, Echo::Working, 1, 0.0f),
            by("Under the depot crane", Realm::RAIL_WORKS, 16.0f, 14.0f, Echo::Working, 2, kSouth),
            by("Tea for two", Realm::TEA_TOWN, 14.0f, 12.0f, Echo::Sitting, 2, 0.0f),
            at("The timetable under the sea", "The Sunken Beach", 12.0f, Echo::Standing, 2),
            at("The last train to the stars", "The Observatory", 10.0f, Echo::Waving, 2)};
    }();
    return all;
}

// The six stalls of the clock tower's square (RealmSites.cpp: clockTower()): at
// each one who sells, over the counter from who buys, and between them those
// who only walk about.
const std::vector<Echo> &market()
{
    static const std::vector<Echo> all = [] {
        constexpr float kStalls[6][2] = {{-9.0f, -6.0f}, {-10.0f, 4.0f},  {10.0f, -7.0f},
                                         {11.0f, 4.0f},  {-2.0f, -11.0f}, {5.0f, 11.0f}};
        const Realm::Site &tower = Realm::site(Realm::CLOCK_TOWER);
        std::vector<Echo> made;
        for (int i = 0; i < 6; ++i)
        {
            const float x = 2.5f * kStalls[i][0] + 1.25f, z = 2.5f * kStalls[i][1] + 1.25f;
            // (away from the tower along whichever axis it stands on)
            const bool along = fabsf(x) > fabsf(z);
            const float ox = along ? copysignf(1.0f, x) : 0.0f,
                        oz = along ? 0.0f : copysignf(1.0f, z);
            const float out = atan2f(oz, ox), in = atan2f(-oz, -ox);
            made.push_back({"", tower.region, tower.x + x + 5.6f * ox, tower.z + z + 5.6f * oz,
                            false, Echo::Working, 1, in});
            made.push_back({"", tower.region, tower.x + x - 6.6f * ox, tower.z + z - 6.6f * oz,
                            false, i % 2 == 0 ? Echo::Standing : Echo::Waving, 1 + i % 2, out});
        }
        for (int i = 0; i < 4; ++i)
        {
            const float a = 0.7853982f + 1.5707963f * static_cast<float>(i);
            made.push_back({"", tower.region, tower.x + 19.0f * cosf(a), tower.z + 19.0f * sinf(a),
                            false, Echo::Strolling, 1 + (i + 1) % 2, a + 1.5707963f});
        }
        return made;
    }();
    return all;
}

int Echoes::advance(float x, float z, float seconds)
{
    const std::vector<Echo> &all = Expedition::echoes();
    m_strength.resize(all.size(), 0.0f);
    m_rung = (std::max)(0.0f, m_rung - seconds);
    const float remembers = smooth(0.0f, kFades, m_rung);
    int nearest = -1;
    float least = kFar;
    for (size_t i = 0; i < all.size(); ++i)
    {
        const float away = hypotf(all[i].x - x, all[i].z - z);
        const float wants = remembers * (1.0f - smooth(kNear, kFar, away));
        float &now = m_strength[i];
        const float step = seconds / kComes;
        now = now < wants ? (std::min)(wants, now + step) : (std::max)(wants, now - step);
        if (away < least)
        {
            least = away;
            nearest = static_cast<int>(i);
        }
        if (static_cast<int>(i) == m_at && (away >= kFar || m_rung <= 0.0f))
            m_at = -1;
    }
    if (m_rung > 0.0f && nearest >= 0 && nearest != m_at && least < kNear)
    {
        m_at = nearest;
        set(nearest);
        return nearest;
    }
    return -1;
}

float Echoes::strength(int echo) const
{
    return echo >= 0 && echo < static_cast<int>(m_strength.size())
               ? m_strength[static_cast<size_t>(echo)]
               : 0.0f;
}

bool Echoes::met(int echo) const
{
    return hasBit(m_met, echo, static_cast<int>(Expedition::echoes().size()));
}

void Echoes::set(int echo)
{
    if (echo >= 0 && echo < static_cast<int>(Expedition::echoes().size()))
        m_met |= 1u << echo;
}

int Echoes::count() const
{
    return bits(m_met);
}

//************************************************************************
//
// * All of it
//========================================================================
Progress::Progress()
{
    for (int i = 0; i < GATES; ++i)
        gates[static_cast<size_t>(i)] =
            TideGate(gatePlace(i).x, gatePlace(i).z, gatePlace(i).byHand);
}

void Progress::splash(const WaterWaves::Drop &drop)
{
    for (TideGate &gate : gates)
        gate.splash(drop);
}

void Progress::advance(float seconds)
{
    for (TideGate &gate : gates)
        gate.advance(seconds);
    watch.advance(seconds);
}

Progress::Found Progress::explore(const Moment &moment, const Weather &weather, float seconds)
{
    Found found;
    // (tickets are for those on foot)
    if (!moment.riding && !moment.gliding)
        if (const int ticket = album.nearest(moment.at.x, moment.at.z); album.collect(ticket))
            found.ticket = ticket;
    if (!moment.riding)
        if (const int relic = album.touched(moment.at); album.take(relic))
            found.relic = relic;
    found.secret = viewlines.look(moment.at.x, moment.at.z, watch.hour(), weather, seconds);
    found.scrap = scrapbook.see(moment, watch.hour(), weather);
    found.echo = echoes.advance(moment.at.x, moment.at.z, seconds);
    return found;
}

std::string Progress::save() const
{
    std::ostringstream text;
    text.precision(6);
    text << "sandbox " << (blueprints.sandbox() ? 1 : 0) << '\n';
    text << "travelers " << blueprints.mask() << '\n';
    for (size_t i = 0; i < gates.size(); ++i)
        text << "gate " << i << ' ' << gates[i].wound() << ' ' << (gates[i].opening() ? 1 : 0)
             << '\n';
    text << "watch " << watch.hour() << '\n';
    text << "views " << viewlines.mask() << '\n';
    text << "scraps " << scrapbook.mask() << '\n';
    text << "echoes " << echoes.mask() << '\n';
    if (echoes.rung() > 0.0f)
        text << "bell " << echoes.rung() << '\n';
    for (int i = 0; i < RELICS; ++i)
        if (album.took(i))
            text << "relic " << relicPlace(i).name << '\n';
    for (size_t i = 0; i < tickets().size(); ++i)
        if (album.has(static_cast<int>(i)))
            text << kTicketWords[tickets()[i].kind] << ' ' << tickets()[i].place << '\n';
    return text.str();
}

bool Progress::read(const std::string &line)
{
    std::istringstream words(line);
    std::string what;
    words >> what;
    for (size_t kind = 0; kind < std::size(kTicketWords); ++kind)
        if (what == kTicketWords[kind])
        {
            std::string place;
            std::getline(words >> std::ws, place);
            while (!place.empty() && place.back() == '\r')
                place.pop_back();
            for (size_t i = 0; i < tickets().size(); ++i)
                if (tickets()[i].kind == static_cast<Ticket::Kind>(kind) &&
                    place == tickets()[i].place)
                    album.collect(static_cast<int>(i));
            return true;
        }
    if (what == "relic")
    {
        std::string name;
        std::getline(words >> std::ws, name);
        while (!name.empty() && name.back() == '\r')
            name.pop_back();
        for (int i = 0; i < RELICS; ++i)
            if (name == relicPlace(i).name)
                album.take(i);
        return true;
    }
    if (what == "bell")
    {
        float seconds = 0.0f;
        if (words >> seconds)
            echoes.remember(seconds);
        return true;
    }
    if (what == "gate")
    {
        size_t which = 0;
        float wound = 0.0f;
        int open = 0;
        if (words >> which >> wound >> open && which < gates.size())
            gates[which].set(wound, open != 0);
        return true;
    }
    if (what == "watch")
    {
        float hour = 0.0f;
        if (words >> hour && hour >= 0.0f && hour <= 24.0f)
            watch.set(hour);
        return true;
    }
    if (what != "sandbox" && what != "travelers" && what != "views" && what != "scraps" &&
        what != "echoes")
        return false;
    unsigned int mask = 0;
    if (!(words >> mask))
        return true;
    if (what == "sandbox")
        blueprints.setSandbox(mask != 0);
    for (int i = 0; i < 32; ++i)
        if ((mask >> i & 1u) != 0)
        {
            if (what == "travelers")
                blueprints.reunite(i);
            else if (what == "views")
                viewlines.set(i);
            else if (what == "scraps")
                scrapbook.set(i);
            else if (what == "echoes")
                echoes.set(i);
        }
    return true;
}
} // namespace Expedition
