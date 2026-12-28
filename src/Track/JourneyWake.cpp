/************************************************************************
     File:        JourneyWake.cpp

     Comment:     See JourneyWake.h.

*************************************************************************/

#include "JourneyWake.h"

#include <math.h>

#include <algorithm>

int JourneyWake::texelOf(float v, float middle)
{
    return static_cast<int>(floorf(((v - middle) / kSpan + 0.5f) * kSize));
}

void JourneyWake::start(const std::function<int(float x, float z)> &isle)
{
    constexpr size_t kAll = static_cast<size_t>(kSize) * kSize;
    m_texels.assign(kAll, 0);
    m_isles.assign(kAll, 0);
    for (int z = 0; z < kSize; ++z)
        for (int x = 0; x < kSize; ++x)
            m_isles[static_cast<size_t>(z) * kSize + static_cast<size_t>(x)] =
                static_cast<unsigned char>(isle(middleOf(x, kX), middleOf(z, kZ)) % kIsles);
    count();
    ++m_version;
}

void JourneyWake::set(std::vector<unsigned char> texels)
{
    if (texels.size() != m_texels.size())
        return;
    m_texels = std::move(texels);
    count();
    ++m_version;
}

void JourneyWake::count()
{
    std::fill(m_land, m_land + kIsles, 0L);
    std::fill(m_awake, m_awake + kIsles, 0L);
    for (size_t i = 0; i < m_texels.size(); ++i)
    {
        ++m_land[m_isles[i]];
        m_awake[m_isles[i]] += m_texels[i];
    }
}

void JourneyWake::paint(float x, float z, float radius, float soft)
{
    if (radius <= 0.0f || m_texels.empty())
        return;
    const int x0 = (std::max)(0, texelOf(x - radius, kX));
    const int x1 = (std::min)(kSize - 1, texelOf(x + radius, kX));
    const int z0 = (std::max)(0, texelOf(z - radius, kZ));
    const int z1 = (std::min)(kSize - 1, texelOf(z + radius, kZ));
    bool more = false;
    for (int tz = z0; tz <= z1; ++tz)
        for (int tx = x0; tx <= x1; ++tx)
        {
            const size_t i = static_cast<size_t>(tz) * kSize + static_cast<size_t>(tx);
            if (m_texels[i] == 255)
                continue;
            const float in = radius - hypotf(middleOf(tx, kX) - x, middleOf(tz, kZ) - z);
            if (in <= 0.0f)
                continue;
            const float t = (std::min)(1.0f, in / (std::max)(1.0f, soft));
            const auto light = static_cast<unsigned char>(255.0f * t * t * (3.0f - 2.0f * t));
            if (light <= m_texels[i])
                continue;
            m_awake[m_isles[i]] += light - m_texels[i];
            m_texels[i] = light;
            more = true;
        }
    if (more)
        ++m_version;
}

float JourneyWake::at(float x, float z) const
{
    const int tx = texelOf(x, kX), tz = texelOf(z, kZ);
    if (tx < 0 || tz < 0 || tx >= kSize || tz >= kSize || m_texels.empty())
        return 0.0f;
    return static_cast<float>(m_texels[static_cast<size_t>(tz) * kSize + static_cast<size_t>(tx)]) /
           255.0f;
}

int JourneyWake::isleAt(float x, float z) const
{
    const int tx = texelOf(x, kX), tz = texelOf(z, kZ);
    if (tx < 0 || tz < 0 || tx >= kSize || tz >= kSize || m_isles.empty())
        return 0;
    return m_isles[static_cast<size_t>(tz) * kSize + static_cast<size_t>(tx)];
}

float JourneyWake::share(int isle) const
{
    long land = 0, awake = 0;
    for (int i = 1; i < kIsles; ++i) // (0 is the sea)
        if (isle < 0 || isle == i)
        {
            land += m_land[i];
            awake += m_awake[i];
        }
    return land > 0 ? static_cast<float>(awake) / (255.0f * static_cast<float>(land)) : 0.0f;
}
