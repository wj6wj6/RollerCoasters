// Step 10i: a texture pack for the parity checks, written into a folder as a
// user's would be: every island texture in this program's own layout
// (textures/<name>.png), its built-in picture with its colours turned round
// (red to green, green to blue, blue to red; the see-through texels kept),
// so every block looks plainly other than without a pack; and, in the
// block game's layout, the spruce planks and the iron block the track takes
// and the furnace's faces the engine takes, the built-in track's and engine's
// colours turned round too, and a cod for the sea life. No pack's files are part of this program: the
// PNG files are made here, uncompressed (stored DEFLATE blocks).
#pragma once

#include "LandTextures.h"
#include "PixelArt.h"
#include "TexturePack.h"
#include "TrackRenderer.H"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace TestPack
{
inline uint32_t crc32(const unsigned char *data, size_t size, uint32_t crc = 0)
{
    crc = ~crc;
    for (size_t i = 0; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

inline void put32(std::vector<unsigned char> &out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<unsigned char>(value >> shift));
}

// A square RGBA picture as a PNG file: 8 bits a channel, no filter, its rows
// in stored DEFLATE blocks inside a zlib stream.
inline std::vector<unsigned char> png(const PixelArt::Image &rgba)
{
    const int side = PixelArt::sizeOf(rgba);
    std::vector<unsigned char> raw;
    for (int y = 0; y < side; ++y)
    {
        raw.push_back(0); // no filter
        raw.insert(raw.end(), rgba.begin() + y * side * 4, rgba.begin() + (y + 1) * side * 4);
    }
    std::vector<unsigned char> zlib = {0x78, 0x01};
    for (size_t at = 0; at < raw.size() || at == 0;)
    {
        const size_t size = raw.size() - at < 65535 ? raw.size() - at : 65535;
        zlib.push_back(at + size == raw.size() ? 1 : 0); // the last block?
        zlib.push_back(static_cast<unsigned char>(size));
        zlib.push_back(static_cast<unsigned char>(size >> 8));
        zlib.push_back(static_cast<unsigned char>(~size));
        zlib.push_back(static_cast<unsigned char>(~size >> 8));
        zlib.insert(zlib.end(), raw.begin() + static_cast<long>(at),
                    raw.begin() + static_cast<long>(at + size));
        at += size;
        if (size == 0)
            break;
    }
    uint32_t a = 1, b = 0; // Adler-32
    for (unsigned char byte : raw)
    {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    put32(zlib, (b << 16) | a);

    std::vector<unsigned char> file = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    auto chunk = [&file](const char *type, const std::vector<unsigned char> &data) {
        put32(file, static_cast<uint32_t>(data.size()));
        std::vector<unsigned char> typed(type, type + 4);
        typed.insert(typed.end(), data.begin(), data.end());
        file.insert(file.end(), typed.begin(), typed.end());
        put32(file, crc32(typed.data(), typed.size()));
    };
    std::vector<unsigned char> header;
    put32(header, static_cast<uint32_t>(side));
    put32(header, static_cast<uint32_t>(side));
    header.insert(header.end(), {8, 6, 0, 0, 0}); // 8 bits, RGBA, no interlace
    chunk("IHDR", header);
    chunk("IDAT", zlib);
    chunk("IEND", {});
    return file;
}

// Red to green, green to blue, blue to red; alpha kept.
inline PixelArt::Image turned(PixelArt::Image rgba)
{
    for (size_t i = 0; i + 3 < rgba.size(); i += 4)
    {
        const unsigned char r = rgba[i], g = rgba[i + 1], b = rgba[i + 2];
        rgba[i] = b;
        rgba[i + 1] = r;
        rgba[i + 2] = g;
    }
    return rgba;
}

inline bool writeFile(const std::filesystem::path &path, const std::vector<unsigned char> &bytes)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    file.close();
    return !file.fail();
}

// Writes the pack into `folder` (made afresh) and opens it; false if it
// could not be written or read back.
inline bool make(const std::filesystem::path &folder, TexturePack::Pack &pack)
{
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    bool ok = true;
    for (int t = 0; t < LandTextures::TEXTURE_COUNT; ++t)
    {
        const char *name = TexturePack::nativeName(t);
        if (name && *name)
            ok = ok && writeFile(folder / "textures" / (std::string(name) + ".png"),
                                 png(turned(LandTextures::make(t))));
    }
    const std::filesystem::path blocks = folder / "assets" / "minecraft" / "textures" / "block";
    ok = ok && writeFile(blocks / "spruce_planks.png", png(turned(trackWoodPixels())));
    ok = ok && writeFile(blocks / "iron_block.png", png(turned(trackIronPixels())));
    // the engine's furnace: the built-in stone of the island, turned the
    // other way round, so it is not the island's own stone
    const PixelArt::Image stone = turned(turned(LandTextures::make(LandTextures::STONE)));
    for (const char *face : {"furnace_front.png", "furnace_side.png", "furnace_top.png"})
        ok = ok && writeFile(blocks / face, png(stone));
    // a cod in the block game's layout (32 x 32, its own folder under
    // entity/), so the sea life's pictures change with the pack too
    PixelArt::Image cod(32 * 32 * 4, 255);
    for (size_t i = 0; i + 3 < cod.size(); i += 4)
    {
        cod[i] = static_cast<unsigned char>(40 + (i / 4) % 32 * 6);
        cod[i + 1] = 90;
        cod[i + 2] = 200;
    }
    ok = ok &&
         writeFile(folder / "assets" / "minecraft" / "textures" / "entity" / "fish" / "cod.png",
                   png(cod));
    return ok && pack.open(folder.string());
}
} // namespace TestPack
