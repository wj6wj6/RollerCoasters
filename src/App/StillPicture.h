/************************************************************************
     File:        StillPicture.h

     Comment:     ADR 0037, stage 4: Video Settings > Path Tracing draws
                  the same picture again and again while nothing in it
                  changes (World > Freeze Time, and the camera at rest),
                  each time with other random numbers, and shows the
                  average of them all. This says when: next() is told each
                  frame's camera and everything else the picture depends on,
                  and answers which picture of the average this one is; 0
                  while something still moves.

                  Each of them looks through another point of every pixel
                  (shift()), so the average has smooth edges too.

                  Pure arithmetic, tested without a graphics card
                  (tests/StillPictureCheck.cpp).

*************************************************************************/
#pragma once

#include <cmath>
#include <cstring>
#include <vector>

class StillPicture
{
  public:
    // So many frames alike before the first counts: a camera that is moved
    // in steps, or eases to its place, does not begin again and again.
    static constexpr int kSettle = 6;
    // A camera that eases never quite arrives: this near (a number of its
    // matrices) it has.
    static constexpr float kNear = 1e-3f;

    // `rest`: the hour, the settings, the picture's size, ... in any order,
    // always the same one.
    int next(bool wanted, const float projection[16], const float view[16],
             const std::vector<float> &rest)
    {
        const bool alike = wanted && m_alike > 0 && closeTo(projection, m_projection) &&
                           closeTo(view, m_view) && rest == m_rest;
        if (!wanted)
        {
            m_alike = 0;
            return 0;
        }
        if (!alike)
        {
            std::memcpy(m_projection, projection, sizeof(m_projection));
            std::memcpy(m_view, view, sizeof(m_view));
            m_rest = rest;
            m_alike = 0;
        }
        ++m_alike;
        return samples();
    }
    // The world itself has changed: begin again.
    void forget()
    {
        m_alike = 0;
    }
    // What the last next() answered.
    int samples() const
    {
        return m_alike > kSettle ? m_alike - kSettle : 0;
    }
    // The camera all these pictures share.
    const float *projection() const
    {
        return m_projection;
    }
    const float *view() const
    {
        return m_view;
    }

    // Moves the picture by a part of a pixel, another one for each sample:
    // spread evenly over it (Halton's sequence in 2 and 3). For OpenGL's
    // and Vulkan's clip space alike.
    static void shift(int sample, int width, int height, float projection[16])
    {
        const float x = (halton(sample, 2) - 0.5f) * 2.0f / static_cast<float>(width);
        const float y = (halton(sample, 3) - 0.5f) * 2.0f / static_cast<float>(height);
        for (int column = 0; column < 4; ++column)
        {
            projection[column * 4] += x * projection[column * 4 + 3];
            projection[column * 4 + 1] += y * projection[column * 4 + 3];
        }
    }
    static float halton(int index, int base)
    {
        float result = 0.0f, share = 1.0f;
        for (int i = index; i > 0; i /= base)
        {
            share /= static_cast<float>(base);
            result += share * static_cast<float>(i % base);
        }
        return result;
    }

  private:
    static bool closeTo(const float a[16], const float b[16])
    {
        for (int i = 0; i < 16; ++i)
            if (std::fabs(a[i] - b[i]) > kNear)
                return false;
        return true;
    }

    float m_projection[16] = {}, m_view[16] = {};
    std::vector<float> m_rest;
    int m_alike = 0; // frames that showed the same
};
