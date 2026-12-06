// What the parity checks share (GuiParityCheck, TerrainParityCheck, RideParityCheck,
// SunParityCheck, SeaParityCheck): each draws the same 640x480 picture with OpenGL and with
// Vulkan and compares the two. Here: expect() and the failures it counts, reading OpenGL's
// picture back, writing one as a PPM (--save), and the two comparisons: how many pixels
// differ, and whether the differences crowd into one small square (something drawn by one
// renderer only).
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

// The second comparison. A share of differing pixels lets a small thing through: Vulkan
// leaving out the train in the distance (SeaParityCheck) or ten of the train's parts
// (RideParityCheck) changed under 0.4% of the picture, and both checks passed. But such a
// thing differs from what is behind it in nearly every pixel it covers, while the two APIs'
// rounding, edges a pixel apart and the reflections' speckles are spread out. So no kSquare x
// kSquare square, at any position (not only on a grid: a thing kSquare pixels across is found
// wherever it is), may hold more than kSquareLimit pixels that differ by more than
// kSquareTolerance. 16 and not 32: the fish seen through the water differ from it by less.
// On llvmpipe and lavapipe the densest square holds 13 (SeaParityCheck, clouds at the right
// edge); left out, the distant train gave 58 and 61, groups of fish 54 to 62, the parts 64.
// Other drivers are not measured here: the checks print the count, look at it on a new card.
const int kSquare = 8;
const int kSquareTolerance = 16;
const int kSquareLimit = 48; // of 64: three quarters

struct Square
{
    int count = 0;    // pixels in it that differ by more than kSquareTolerance
    int x = 0, y = 0; // its top left corner, top row 0
};

inline Square densestSquare(const std::vector<unsigned char> &a,
                            const std::vector<unsigned char> &b)
{
    const size_t width = static_cast<size_t>(kWidth), height = static_cast<size_t>(kHeight);
    const size_t side = static_cast<size_t>(kSquare);
    if (a.size() < width * height * 4 || b.size() < width * height * 4)
        return {kSquare * kSquare, 0, 0}; // a missing picture differs everywhere
    // A summed-area table of the pixels that differ, with a row and a column of zeros first:
    // sums[y][x] counts those above and left of (x, y).
    const size_t stride = width + 1;
    std::vector<int> sums(stride * (height + 1), 0);
    for (size_t y = 0; y < height; ++y)
        for (size_t x = 0; x < width; ++x)
        {
            const int differs = pixelDifference(a, b, (y * width + x) * 4) > kSquareTolerance;
            sums[(y + 1) * stride + x + 1] = differs + sums[y * stride + x + 1] +
                                             sums[(y + 1) * stride + x] - sums[y * stride + x];
        }
    Square densest;
    for (size_t y = 0; y + side <= height; ++y)
        for (size_t x = 0; x + side <= width; ++x)
        {
            const int count = sums[(y + side) * stride + x + side] - sums[y * stride + x + side] -
                              sums[(y + side) * stride + x] + sums[y * stride + x];
            if (count > densest.count)
                densest = {count, static_cast<int>(x), static_cast<int>(y)};
        }
    return densest;
}

// Prints the densest square of `what` and fails when it is over the limit.
inline void expectNoSquare(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
                           const std::string &what)
{
    const Square square = densestSquare(a, b);
    std::printf("%s: the densest %dx%d square has %d pixels differing by more than %d (at %d,%d)\n",
                what.c_str(), kSquare, kSquare, square.count, kSquareTolerance, square.x, square.y);
    expect(square.count <= kSquareLimit,
           (what + ": no small thing drawn by one renderer only").c_str());
}
} // namespace parity
