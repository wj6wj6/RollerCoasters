// What the parity checks share (GuiParityCheck, TerrainParityCheck, RideParityCheck,
// SunParityCheck, SeaParityCheck): each draws the same 640x480 picture with OpenGL and with
// Vulkan and compares the two. Here: expect() and the failures it counts, reading OpenGL's
// picture back, writing one as a PPM (--save), and counting the pixels that differ.
#pragma once

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace parity
{
const int kWidth = 640, kHeight = 480;

inline int failures = 0;

inline void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

inline void savePpm(const std::string &path, const std::vector<unsigned char> &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

// The back buffer, top row first (as Vulkan's captureNext gives it).
inline std::vector<unsigned char> readBack()
{
    glFinish();
    std::vector<unsigned char> upsideDown(static_cast<size_t>(kWidth) * kHeight * 4), rgba;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, upsideDown.data());
    rgba.resize(upsideDown.size());
    const size_t row = static_cast<size_t>(kWidth) * 4;
    for (size_t y = 0; y < static_cast<size_t>(kHeight); ++y)
        std::memcpy(&rgba[y * row], &upsideDown[(kHeight - 1 - y) * row], row);
    return rgba;
}

// How much pixel i (RGBA) differs: the largest difference in a colour channel. Alpha is not
// compared: the window's alpha is not shown.
inline int pixelDifference(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
                           size_t i)
{
    int worst = 0;
    for (size_t c = 0; c < 3; ++c)
        worst = (std::max)(worst, std::abs(int(a[i + c]) - int(b[i + c])));
    return worst;
}

// How many pixels differ by more than `tolerance` in a colour channel, and the most any differs.
inline int differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
                     int tolerance, int &most)
{
    int count = 0;
    most = 0;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
    {
        const int worst = pixelDifference(a, b, i);
        most = (std::max)(most, worst);
        if (worst > tolerance)
            ++count;
    }
    return count;
}

} // namespace parity
