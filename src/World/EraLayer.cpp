/************************************************************************
     File:        EraLayer.cpp

     Comment:     See EraLayer.h.

*************************************************************************/

#include "EraLayer.h"

#include <algorithm>
#include <sstream>

namespace
{
constexpr int kFormat = 1;

float smooth(float a, float b, float v)
{
    const float t = (std::min)(1.0f, (std::max)(0.0f, (v - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

float mix(float a, float b, float t)
{
    return t >= 1.0f ? b : a + (b - a) * t;
}

bool isRegion(int region)
{
    return region >= 0 && region < EraLayer::kRegions;
}

bool isCrossing(int crossing)
{
    return crossing >= 0 && crossing < RealmRails::CROSSINGS;
}
} // namespace

EraLayer::Look EraLayer::first()
{
    Look look;
    std::fill(std::begin(look.windowGlow), std::end(look.windowGlow), 1.0f);
    std::fill(std::begin(look.smokeIntensity), std::end(look.smokeIntensity), 1.0f);
    std::fill(std::begin(look.mechanismSpeed), std::end(look.mechanismSpeed), 1.0f);
    return look;
}

EraLayer::Values EraLayer::target(RegionEra era)
{
    switch (era)
    {
    case RegionEra::Reclaimed:
        return {0.0f, 0.0f, 0.0f, 1.0f};
    case RegionEra::Revived:
        return {1.0f, 1.0f, 1.0f, kKept};
    default:
        return {};
    }
}

EraLayer::Values EraLayer::now(const Region &region)
{
    const Values to = target(region.era);
    if (region.since >= region.seconds)
        return to;
    const float t = region.since / region.seconds;
    Values values;
    values.glow = mix(region.from.glow, to.glow, smooth(0.0f, 0.55f, t));
    values.grown = mix(region.from.grown, to.grown, smooth(0.1f, 0.7f, t));
    values.smoke = mix(region.from.smoke, to.smoke, smooth(0.3f, 0.85f, t));
    values.turns = mix(region.from.turns, to.turns, smooth(0.4f, 1.0f, t));
    return values;
}

void EraLayer::show()
{
    for (int i = 0; i < kRegions; ++i)
    {
        const Values values = now(m_regions[i]);
        m_look.windowGlow[i] = values.glow;
        m_look.smokeIntensity[i] = values.smoke;
        m_look.mechanismSpeed[i] = values.turns;
        m_look.foliageAmount[i] = values.grown;
        m_look.foliageOverlay[i] = values.grown > 0.0f;
    }
    m_look.intactOldBridges = m_intact;
    m_look.world = worldEra();
    m_look.shade = m_tunnel == Tunnel::Darkening    ? smooth(0.0f, kDarkens, m_tunnelFor)
                   : m_tunnel == Tunnel::Dark       ? 1.0f
                   : m_tunnel == Tunnel::Lightening ? 1.0f - smooth(0.0f, kLightens, m_tunnelFor)
                                                    : 0.0f;
}

void EraLayer::begin(RegionEra era)
{
    *this = EraLayer();
    for (Region &region : m_regions)
        region.era = era;
    m_intact = era == RegionEra::Past;
    show();
}

RegionEra EraLayer::era(int region) const
{
    return isRegion(region) ? m_regions[region].era : RegionEra::Past;
}

void EraLayer::set(int which, RegionEra era, float seconds)
{
    if (!isRegion(which) || m_regions[which].era == era)
        return;
    Region &region = m_regions[which];
    region.from = now(region);
    region.era = era;
    region.since = 0.0f;
    region.seconds = (std::max)(0.0f, seconds);
    show();
}

bool EraLayer::revive(int region, float seconds)
{
    if (!isRegion(region) || era(region) == RegionEra::Revived)
        return false;
    set(region, RegionEra::Revived, seconds);
    return true;
}

int EraLayer::revived() const
{
    return static_cast<int>(
        std::count_if(std::begin(m_regions), std::end(m_regions),
                      [](const Region &region) { return region.era == RegionEra::Revived; }));
}

bool EraLayer::changing() const
{
    return m_tunnel != Tunnel::Open ||
           std::any_of(std::begin(m_regions), std::end(m_regions),
                       [](const Region &region) { return region.since < region.seconds; });
}

bool EraLayer::beginTunnelTransition(float dark)
{
    if (m_tunnel != Tunnel::Open || !m_intact)
        return false;
    m_tunnel = Tunnel::Darkening;
    m_tunnelFor = 0.0f;
    m_dark = (std::max)(0.0f, dark);
    show();
    return true;
}

bool EraLayer::takeFlip()
{
    const bool flipped = m_flipped;
    m_flipped = false;
    return flipped;
}

void EraLayer::flip()
{
    for (Region &region : m_regions)
        if (region.era == RegionEra::Past)
        {
            region.era = RegionEra::Reclaimed;
            region.since = region.seconds = 0.0f;
        }
    m_intact = false;
    m_flipped = true;
}

void EraLayer::skipTunnel()
{
    if (m_intact)
        flip();
    m_tunnel = Tunnel::Open;
    m_tunnelFor = 0.0f;
    show();
}

void EraLayer::advance(float seconds)
{
    seconds = (std::max)(0.0f, seconds);
    for (Region &region : m_regions)
        region.since = (std::min)(region.seconds, region.since + seconds);
    // (a long frame goes through more than one part of the tunnel, but
    // through each of them)
    m_tunnelFor += m_tunnel == Tunnel::Open ? 0.0f : seconds;
    if (m_tunnel == Tunnel::Darkening && m_tunnelFor >= kDarkens)
    {
        m_tunnelFor -= kDarkens;
        m_tunnel = Tunnel::Dark;
        flip();
    }
    if (m_tunnel == Tunnel::Dark && m_tunnelFor >= m_dark)
    {
        m_tunnelFor -= m_dark;
        m_tunnel = Tunnel::Lightening;
    }
    if (m_tunnel == Tunnel::Lightening && m_tunnelFor >= kLightens)
    {
        m_tunnelFor = 0.0f;
        m_tunnel = Tunnel::Open;
    }
    show();
}

void EraLayer::setRepaired(int crossing, bool repaired)
{
    if (!isCrossing(crossing))
        return;
    const unsigned int bit = 1u << crossing;
    m_repaired = repaired ? m_repaired | bit : m_repaired & ~bit;
}

bool EraLayer::repaired(int crossing) const
{
    return isCrossing(crossing) && (m_repaired >> crossing & 1u) != 0;
}

bool EraLayer::broken(int crossing) const
{
    return isCrossing(crossing) && !m_intact && !repaired(crossing);
}

std::string EraLayer::save() const
{
    std::ostringstream text;
    text << "era " << kFormat << ' ' << (m_intact ? 1 : 0) << ' ' << m_repaired;
    for (const Region &region : m_regions)
        text << ' ' << static_cast<int>(region.era);
    text << '\n';
    return text.str();
}

bool EraLayer::load(const std::string &line)
{
    std::istringstream words(line);
    std::string what;
    int format = 0, intact = 0, eras[kRegions] = {};
    unsigned int repaired = 0;
    words >> what >> format >> intact >> repaired;
    for (int &era : eras)
        words >> era;
    if (!words || what != "era" || format < 1 ||
        std::any_of(
            std::begin(eras), std::end(eras),
            [](int era) { return era < 0 || era > static_cast<int>(RegionEra::Revived); }))
        return false;
    begin(RegionEra::Past);
    for (int i = 0; i < kRegions; ++i)
        m_regions[i].era = static_cast<RegionEra>(eras[i]);
    m_intact = intact != 0;
    m_repaired = repaired & ((1u << RealmRails::CROSSINGS) - 1u);
    show();
    return true;
}
