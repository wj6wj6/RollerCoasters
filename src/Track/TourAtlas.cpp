/************************************************************************
     File:        TourAtlas.cpp

     Comment:     The show's pictures, drawn here texel by texel: the dragon's
                  skin, the TNT, the gallery's glass. See TourScenes.h.

*************************************************************************/

#include <algorithm>
#include <cmath>
#include <cstring>
#include <math.h>
#include <stdlib.h>

#include "TourScenes.h"
#include "PixelArt.h"
#include "SeaCreatures.h"
#include "SeaLife.h"
#include "TexturePack.h"

namespace TourShow
{

using Sea::tourWidth;

SeaCreatures::Picture tntPicture(const TexturePack::Pack *pack)
{
    PixelArt::Image side = PixelArt::blank(16), top = PixelArt::blank(16),
                    bottom = PixelArt::blank(16);
    constexpr const char *label[] = {"1110100010111", "0100110010010", "0100101010010",
                                     "0100100110010", "0100100010010"};
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
        {
            int red = x % 4 == 0 ? 145 : 212 + (y * 11 + x * 7) % 34;
            PixelArt::set(side, x, y, red, 38, 24);
            if (y >= 4 && y <= 10)
            {
                const int ink =
                    y >= 5 && y <= 9 && x >= 1 && x <= 13 && label[y - 5][x - 1] == '1' ? 26 : 235;
                PixelArt::set(side, x, y, ink, ink, ink);
            }
            PixelArt::set(bottom, x, y, y % 4 == 0 ? 142 : red, 32, 21);
        }
    top = bottom;
    for (int y = 6; y < 10; ++y)
        for (int x = 6; x < 10; ++x)
            PixelArt::set(top, x, y, 48, 42, 39);
    if (pack)
    {
        pack->standIn("tnt_side", TexturePack::Pack::Use::SOLID, side);
        pack->standIn("tnt_top", TexturePack::Pack::Use::SOLID, top);
        pack->standIn("tnt_bottom", TexturePack::Pack::Use::SOLID, bottom);
    }
    const int n = (std::min)(256, (std::max)({PixelArt::sizeOf(side), PixelArt::sizeOf(top),
                                              PixelArt::sizeOf(bottom)}));
    SeaCreatures::Picture net;
    net.width = 4 * n;
    net.height = 2 * n;
    net.rgba.resize(static_cast<size_t>(net.width * net.height * 4));
    const auto tile = [&](const PixelArt::Image &image, int col, int row) {
        const int size = PixelArt::sizeOf(image);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                const int u = (n - 1 - x) * size / n, v = (row == 1 ? n - 1 - y : y) * size / n;
                const int dst = ((row * n + y) * net.width + col * n + x) * 4;
                std::memcpy(&net.rgba[dst], &image[(v * size + u) * 4], 4);
            }
    };
    tile(bottom, 1, 0);
    tile(top, 2, 0);
    for (int col = 0; col < 4; ++col)
        tile(side, col, 1);
    return net;
}

namespace
{
// Keep the existing three cube nets in the first 64 columns. The rest
// holds cutout art for the two sides of the wings, jaws and feet.
void dragonArt(SeaCreatures::Picture &pic)
{
    const auto put = [&](int x, int y, int r, int g, int b) {
        const size_t at = static_cast<size_t>((y * tourWidth + x) * 4);
        pic.rgba[at] = static_cast<unsigned char>(r);
        pic.rgba[at + 1] = static_cast<unsigned char>(g);
        pic.rgba[at + 2] = static_cast<unsigned char>(b);
        pic.rgba[at + 3] = 255;
    };
    // One scalloped silhouette. The ribs radiate from the wrist, and
    // fade from charcoal to slate along the translucent-looking web.
    constexpr float depth[] = {50, 45, 47, 34, 0};
    for (int x = 0; x < 80; ++x)
    {
        constexpr int ends[] = {0, 44, 69, 75, 79};
        const int panel = x < ends[1] ? 0 : x < ends[2] ? 1 : x < ends[3] ? 2 : 3;
        const float t =
            static_cast<float>(x - ends[panel]) / static_cast<float>(ends[panel + 1] - ends[panel]);
        const float edge =
            depth[panel] * (1 - t) + depth[panel + 1] * t - (panel == 0 ? 6.f : 16.f) * t * (1 - t);
        for (int z = 0; z < 64; ++z)
        {
            float d = static_cast<float>(z);
            bool spur = false;
            for (int i = 1; i < 4; ++i)
            {
                const float tip = static_cast<float>(ends[i]);
                const float length = std::hypot(tip, depth[i]);
                const float distance = fabsf(z * tip - x * depth[i]) / length;
                d = fminf(d, distance);
                // Three fingers extend past the scallops, on the same cutout.
                if (distance < 2.05f && x * x + z * z < (length + 6) * (length + 6))
                    spur = true;
            }
            if (z > edge && !spur)
                continue;
            // Quantise both light and mottling on a four-texel grid.
            const int bx = x / 4, bz = z / 4;
            const int shade = (d < 3   ? 0
                               : d < 7 ? 15
                                       : 30) +
                              ((bx * 11 + bz * 7 + bx * bz * 3) % 5) * 7;
            const bool rib = d < 1.9f - 0.009f * (x + z);
            // Guard columns prevent the opposite face from bleeding into
            // the tip even when a sampler rounds a boundary coordinate.
            if (x == 0 || x >= 79)
                continue;
            const int grey = z < 5 ? 27 : (rib || spur) ? 36 : 57 + shade / 2;
            for (int u : {64 + x, 144 + x})
                put(u, 63 - z, grey, grey + 2, grey + 8);
        }
    }
    // Teeth are inked into two transparent strips. The canine pair and
    // gaps are symmetric so a mirrored side reads the same from either side.
    for (int row = 0; row < 2; ++row)
    {
        const int n = row ? 5 : 6;
        for (int i = 0; i < n; ++i)
        {
            const int centre = (2 * i + 1) * 32 / n;
            const bool fang = i == 1 || i == n - 2;
            const int length = fang ? 13 : 10;
            for (int v = 0; v < length; ++v)
            {
                const int width = fang ? 3 : 2;
                for (int u = centre - width; u < centre + width; ++u)
                    for (int x : {64 + u, 191 - u})
                        put(x, 64 + row * 16 + 15 - v, u == centre - width ? 172 : 254,
                            u == centre - width ? 142 : 245, u == centre - width ? 132 : 222);
            }
        }
    }
    // The two cheek faces of the head net have opposite U directions.
    // A dark vertical slit divides two stepped amber highlights.
    constexpr const char *eye[] = {"...g", "..ay", ".#yy", "g#yy", "y#ya",
                                   "y#yg", "y#g.", "a#..", "g..."};
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x)
        {
            const int cheek = x < 16 ? 15 - x : x - 32;
            const int u = cheek - 7;
            const int v = 30 - y;
            const char pixel = (u >= 0 && u < 4 && v >= 0 && v < 9) ? eye[v][u] : '.';
            const int scale = (x / 3 + y / 2) % 4 * 6;
            if (cheek >= 1 && cheek <= 2 && y >= 22 && y <= 26)
                put(128 + x, 96 + y, 14, 13, 14);
            else if (y >= 16 && y < 18)
                put(128 + x, 96 + y, 21, 15, 17);
            else if (pixel == 'a')
                put(128 + x, 96 + y, 241, 179, 23);
            else if (pixel == 'g')
                put(128 + x, 96 + y, 177, 108, 10);
            else if (pixel == 'y')
                put(128 + x, 96 + y, 255, 222, 41);
            else if (pixel == '#')
                put(128 + x, 96 + y, 13, 9, 9);
            else
                put(128 + x, 96 + y, 40 + scale, 42 + scale, 49 + scale);
        }
    // Broad colour blocks wrap from the flanks onto the plated underside.
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x)
        {
            const bool belly = (y < 16 && x >= 16 && x < 32) || (y >= 16 && y < 19);
            const int band = (y < 16 ? y : x) / 4;
            const int light = ((x / 4 + y / 4 * 3) % 4) * 4;
            if (belly)
                put(192 + x, 64 + y, 77 + 9 * (band % 2), 78 + 9 * (band % 2), 84 + 9 * (band % 2));
            else
                put(192 + x, 64 + y, 38 + light, 40 + light, 46 + light);
        }
    // The mandible has its own dark lip, without the nostrils of the snout.
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x)
            put(192 + x, 96 + y, (y >= 16 && y < 20) ? 28 : 48, 45, 52);
    // Heel scales and a mirrored throat cutout in the last free columns.
    for (int y = 0; y < 32; ++y)
    {
        for (int x = 0; x < 64; ++x)
            put(64 + x, 96 + y, 43 + (x / 4 + y / 4) % 3 * 4, 44, 50);
        for (int u = 0; u < 16; ++u)
            if (std::abs(2 * y - 31) <= 2 * u + 1)
                for (int x : {224 + u, 255 - u})
                    put(x, y, 42 + 3 * u, 4, 14);
    }
}
} // namespace

SeaCreatures::Picture tourAtlas()
{
    SeaCreatures::Picture pic;
    pic.width = tourWidth;
    pic.height = 128;
    pic.rgba.resize(tourWidth * 128 * 4);
    for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 64; ++x)
        {
            int row = y % 32;
            int noise = (x * 47 + y * 73 + x * y * 17) % 29;
            int value = 255 - noise;
            if (y < 32)
            {
                int stagger = (x + ((row / 4) % 2) * 2) % 4;
                if (row % 4 == (stagger == 0 ? 2 : 3))
                    value -= 44;
            }
            else if (y < 64)
            {
                value -= ((x / 3 + y / 3 * 5) % 4) * 12;
            }
            else if (y < 96)
            {
                value = 255 - noise / 2 - ((x / 4 + y / 3) % 3) * 9;
            }
            int r = value, g = value, b = value;
            size_t at = static_cast<size_t>((y * tourWidth + x) * 4);
            for (int channel : {r, g, b, 255})
                pic.rgba[at++] = static_cast<unsigned char>(channel);
        }
    dragonArt(pic);
    return pic;
}

} // namespace TourShow
