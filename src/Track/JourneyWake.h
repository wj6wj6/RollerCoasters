/************************************************************************
     File:        JourneyWake.h

     Comment:     What of the archipelago is awake: a picture of the whole map
                  the train's light is painted on as it goes, and which stays
                  (Light the Archipelago, ADR 0045). The last pass of the frame
                  reads it to tell colour from grey (SeaPlan::Wake), and the
                  map on the screen shows it. No OpenGL here, nor Vulkan.

*************************************************************************/
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

class JourneyWake
{
  public:
    // The map's middle and its side, in kSize texels: about 6 units each.
    static constexpr int kSize = 512;
    static constexpr float kX = -940.0f, kZ = 990.0f, kSpan = 3280.0f;

    // Asleep, all of it. `isle` says which island lies at (x, z), 0 for none.
    void start(const std::function<int(float x, float z)> &isle);
    // Wakes what is within `radius` of (x, z), `soft` units of it only partly.
    void paint(float x, float z, float radius, float soft);

    const std::vector<unsigned char> &texels() const // row by row from -z
    {
        return m_texels;
    }
    uint32_t version() const // another one whenever more is awake
    {
        return m_version;
    }
    float at(float x, float z) const; // 0 to 1
    int isleAt(float x, float z) const;
    // How much of an island is awake, 0 to 1; of all of them for -1.
    float share(int isle) const;

    static float middleOf(int texel, float middle)
    {
        return middle + ((static_cast<float>(texel) + 0.5f) / kSize - 0.5f) * kSpan;
    }
    void set(std::vector<unsigned char> texels); // (as saved)

  private:
    static constexpr int kIsles = 8;
    static int texelOf(float v, float middle);
    void count();

    std::vector<unsigned char> m_texels, m_isles;
    long m_land[kIsles] = {}, m_awake[kIsles] = {}; // texels, and their light
    uint32_t m_version = 0;
};
