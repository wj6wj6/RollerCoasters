/************************************************************************
     File:        UiAtlas.cpp

     Comment:     See UiAtlas.h. Layout: the font's 95 cells fill the top
                  left (16 per row, 6 rows of 8 texels); the skins sit in a
                  row of 16 x 16 tiles below it, starting at y = 64; the
                  icons in a row of 16 x 16 cells at y = 96; the dirt
                  (32 x 32) at y = 128.

*************************************************************************/

#include "UiAtlas.h"
#include "PixelFont.h"
#include "HanFont.h"

#include "../World/LandTextures.h"
#include "../World/PixelArt.h"

namespace
{
using ui::UiAtlas::kSize;

struct Rgba
{
    int r, g, b, a;
};

void put(std::vector<unsigned char> &image, int x, int y, Rgba c)
{
    if (x < 0 || y < 0 || x >= kSize || y >= kSize)
        return;
    unsigned char *p = &image[(static_cast<size_t>(y) * kSize + static_cast<size_t>(x)) * 4];
    p[0] = static_cast<unsigned char>(c.r);
    p[1] = static_cast<unsigned char>(c.g);
    p[2] = static_cast<unsigned char>(c.b);
    p[3] = static_cast<unsigned char>(c.a);
}

void fillRect(std::vector<unsigned char> &image, int x, int y, int w, int h, Rgba c)
{
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            put(image, x + i, y + j, c);
}

// A bevelled box: outline, fill, a light top-left edge and a darker
// bottom-right edge two texels deep, like a raised stone slab.
void bevel(std::vector<unsigned char> &image, const ui::UiAtlas::Skin &s, Rgba outline, Rgba fill,
           Rgba light, Rgba dark)
{
    fillRect(image, s.x, s.y, s.w, s.h, outline);
    fillRect(image, s.x + 1, s.y + 1, s.w - 2, s.h - 2, fill);
    fillRect(image, s.x + 1, s.y + 1, s.w - 2, 1, light);      // top
    fillRect(image, s.x + 1, s.y + 1, 1, s.h - 2, light);      // left
    fillRect(image, s.x + 1, s.y + s.h - 3, s.w - 2, 2, dark); // bottom
    fillRect(image, s.x + s.w - 2, s.y + 2, 1, s.h - 3, dark); // right
    put(image, s.x + 1, s.y + s.h - 3, light);                 // keep the left edge whole
}

const ui::UiAtlas::Skin kSkins[ui::UiAtlas::SKIN_COUNT] = {
    {0, 64, 16, 16, 3},   // BUTTON
    {16, 64, 16, 16, 3},  // BUTTON_HOVER
    {32, 64, 16, 16, 3},  // BUTTON_DISABLED
    {48, 64, 16, 16, 2},  // SLIDER_TRACK
    {64, 64, 16, 16, 2},  // PANEL
    {80, 64, 4, 4, 0},    // WHITE
    {96, 64, 22, 22, 3},  // SLOT
    {120, 64, 24, 24, 4}, // SLOT_SELECTED
};
// The icons, one character per texel: '.' clear, the rest from colourOf().
// clang-format off
const char *const kIcons[ui::UiAtlas::ICON_COUNT][ui::UiAtlas::kIconSize] = {
    // ICON_WORLD
    {
        "................",
        ".....kkkkkk.....",
        "...kkbbbbGGkk...",
        "..kbbbbbGGGGbk..",
        "..kbGGbbbGGbbk..",
        ".kbGGGGbbbbbbbk.",
        ".kbGGGGGbbbbbbk.",
        ".kbbGGGbbbbGGbk.",
        ".kbbbGbbbbGGGbk.",
        ".kbbbbbbbbGGGbk.",
        ".kbbbbbbbbbGbbk.",
        "..kbbbGGbbbbbk..",
        "..kbbGGGGbbbbk..",
        "...kkbGGbbbkk...",
        ".....kkkkkk.....",
        "................",
    },
    // ICON_TRAIN
    {
        "................",
        "................",
        "................",
        ".kkkkkkkkkkkkkk.",
        ".kggggggggggggk.",
        ".kgddddddddddgk.",
        ".kgddddddddddgk.",
        ".kgddddddddddgk.",
        ".kggggggggggggk.",
        "..kggggggggggk..",
        "..kkkkkkkkkkkk..",
        "...kNNk..kNNk...",
        "...kNNk..kNNk...",
        "....kk....kk....",
        "................",
        "................",
    },
    // ICON_CHASE
    {
        "................",
        ".kkkkk..........",
        "kwwwwwk.........",
        "kwwbbwk.........",
        "kwwbbwk.........",
        ".kkkkk..........",
        "......kkkkkkkkk.",
        "......kgggggggk.",
        "......kgdddddgk.",
        "......kgdddddgk.",
        "......kgggggggk.",
        ".......kkkkkkk..",
        ".......kNk.kNk..",
        "........k...k...",
        "................",
        "................",
    },
    // ICON_TOP
    {
        "................",
        ".kkkkkkkkkkkkkk.",
        ".kGGGGGGGGGGGGk.",
        ".kGGDGGGGGGDGGk.",
        ".kGGGGnnnnnGGGk.",
        ".kGGGnGGGGGnGGk.",
        ".kGGnGGGGGGGnGk.",
        ".kGGnGGGDGGGnGk.",
        ".kGGnGGGGGGGnGk.",
        ".kGGGnGGGGGnGGk.",
        ".kGGGGnnnnnGGGk.",
        ".kGDGGGGGGGGGGk.",
        ".kGGGGGGGGGDGGk.",
        ".kkkkkkkkkkkkkk.",
        "................",
        "................",
    },
    // ICON_FLY
    {
        "................",
        "...........kkk..",
        ".........kkwwwk.",
        "........kwwwwgk.",
        ".......kwwwwgk..",
        "......kwwwwgk...",
        ".....kwwwwgk....",
        "....kwwwwgk.....",
        "...kwwwwgk......",
        "...kwwwgk.......",
        "..kwwggk........",
        "..kwgkk.........",
        ".kgkk...........",
        ".kk.............",
        "k...............",
        "................",
    },
    // ICON_EDIT
    {
        "................",
        "............kk..",
        "...........krrk.",
        "..........kyrrk.",
        ".........kyyyk..",
        "........kyyyk...",
        ".......kyyyk....",
        "......kyyyk.....",
        ".....kyyyk......",
        "....kyyyk.......",
        "...kpyyk........",
        "...kppk.........",
        "..kdpk..........",
        "..kkk...........",
        "................",
        "................",
    },
    // ICON_ADD
    {
        "................",
        "................",
        "......kkkk......",
        "......kGGk......",
        "......kGGk......",
        "......kGGk......",
        "..kkkkkGGkkkkk..",
        "..kGGGGGGGGGGk..",
        "..kGGGGGGGGGGk..",
        "..kkkkkGGkkkkk..",
        "......kGGk......",
        "......kGGk......",
        "......kGGk......",
        "......kkkk......",
        "................",
        "................",
    },
    // ICON_DELETE
    {
        "................",
        "................",
        "..kk........kk..",
        ".krrk......krrk.",
        ".krrrk....krrrk.",
        "..krrrk..krrrk..",
        "...krrrkkrrrk...",
        "....krrrrrrk....",
        "....krrrrrrk....",
        "...krrrkkrrrk...",
        "..krrrk..krrrk..",
        ".krrrk....krrrk.",
        ".krrk......krrk.",
        "..kk........kk..",
        "................",
        "................",
    },
    // ICON_RUN
    {
        "................",
        "................",
        "....kk..........",
        "....kGkk........",
        "....kGGGkk......",
        "....kGGGGGkk....",
        "....kGGGGGGGkk..",
        "....kGGGGGGGGGk.",
        "....kGGGGGGGGGk.",
        "....kGGGGGGGkk..",
        "....kGGGGGkk....",
        "....kGGGkk......",
        "....kGkk........",
        "....kk..........",
        "................",
        "................",
    },
    // ICON_STOP
    {
        "................",
        "................",
        "...kkkk..kkkk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kwwk..kwwk...",
        "...kkkk..kkkk...",
        "................",
        "................",
    },
};
// clang-format on

struct PaletteEntry
{
    char key;
    Rgba colour;
};

const PaletteEntry kPalette[] = {
    {'k', {24, 24, 28, 255}},    // outline
    {'w', {236, 236, 236, 255}}, // white
    {'g', {150, 150, 158, 255}}, // grey
    {'d', {90, 90, 98, 255}},    // dark grey
    {'b', {70, 130, 220, 255}},  // blue
    {'G', {90, 180, 70, 255}},   // green
    {'D', {50, 120, 40, 255}},   // dark green
    {'y', {250, 210, 60, 255}},  // yellow
    {'r', {220, 60, 50, 255}},   // red
    {'n', {130, 90, 50, 255}},   // brown
    {'N', {90, 60, 30, 255}},    // dark brown
    {'p', {250, 190, 160, 255}}, // pale wood
};

bool colourOf(char c, Rgba &out)
{
    for (const PaletteEntry &entry : kPalette)
        if (entry.key == c)
        {
            out = entry.colour;
            return true;
        }
    return false;
}
} // namespace

void ui::UiAtlas::iconCell(IconId id, int &x, int &y)
{
    x = static_cast<int>(id) * kIconSize;
    y = 96;
}

void ui::UiAtlas::fontCell(char c, int &x, int &y)
{
    int code = static_cast<unsigned char>(c);
    if (code < PixelFont::kFirst || code > PixelFont::kLast)
        code = '?';
    const int index = code - PixelFont::kFirst;
    x = (index % 16) * PixelFont::kCell;
    y = (index / 16) * PixelFont::kCell;
}

const ui::UiAtlas::Skin &ui::UiAtlas::skin(SkinId id)
{
    return kSkins[id];
}

void ui::UiAtlas::hanCell(int cell, int &x, int &y)
{
    constexpr int kLeft = 256;                 // right of the font, skins and icons
    constexpr int kBelow = kDirtY + kDirtSize; // the last of what was there before
    constexpr int kWide = HanFont::kColumns, kTall = HanFont::kRows - 2; // a Chinese cell
    const int latin = HanFont::latinCells();
    if (cell < latin)
    {
        constexpr int kAcross = (kSize - kLeft) / kWide;
        x = kLeft + (cell % kAcross) * kWide;
        y = (cell / kAcross) * HanFont::kRows;
        return;
    }
    constexpr int kAcross = kSize / kWide;
    x = ((cell - latin) % kAcross) * kWide;
    y = kBelow + ((cell - latin) / kAcross) * kTall;
}

std::vector<unsigned char> ui::UiAtlas::build()
{
    std::vector<unsigned char> image(static_cast<size_t>(kSize) * kSize * 4, 0);

    // The font in white, so a tint colours it.
    for (int code = PixelFont::kFirst; code <= PixelFont::kLast; ++code)
    {
        const char c = static_cast<char>(code);
        int cx = 0, cy = 0;
        fontCell(c, cx, cy);
        for (int y = 0; y < PixelFont::kCell; ++y)
            for (int x = 0; x < PixelFont::kCell; ++x)
                if (PixelFont::pixel(c, x, y))
                    put(image, cx + x, cy + y, {255, 255, 255, 255});
    }

    const Rgba black = {16, 16, 20, 255};
    bevel(image, skin(BUTTON), black, {112, 114, 124, 255}, {168, 170, 182, 255},
          {72, 73, 82, 255});
    // Hovered: a cool blue slab with a white outline, so it stands out.
    bevel(image, skin(BUTTON_HOVER), {236, 240, 255, 255}, {96, 112, 168, 255},
          {150, 166, 222, 255}, {58, 68, 116, 255});
    // Disabled: flat and dark, no bevel.
    const Skin &off = skin(BUTTON_DISABLED);
    fillRect(image, off.x, off.y, off.w, off.h, black);
    fillRect(image, off.x + 1, off.y + 1, off.w - 2, off.h - 2, {52, 52, 56, 255});

    // The slider groove: sunken, so the light edge is at the bottom right.
    const Skin &track = skin(SLIDER_TRACK);
    fillRect(image, track.x, track.y, track.w, track.h, black);
    fillRect(image, track.x + 1, track.y + 1, track.w - 2, track.h - 2, {40, 40, 46, 255});
    fillRect(image, track.x + 1, track.y + track.h - 2, track.w - 2, 1, {84, 84, 94, 255});
    fillRect(image, track.x + track.w - 2, track.y + 1, 1, track.h - 2, {84, 84, 94, 255});

    // The panel: a see-through dark sheet with a thin light frame.
    const Skin &panel = skin(PANEL);
    fillRect(image, panel.x, panel.y, panel.w, panel.h, {150, 152, 164, 230});
    fillRect(image, panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2, {10, 10, 14, 190});

    const Skin &white = skin(WHITE);
    fillRect(image, white.x, white.y, white.w, white.h, {255, 255, 255, 255});

    // Hotbar slots: a dark see-through square in a grey frame; the chosen
    // one has a thick bright frame drawn around the slot.
    const Skin &slot = skin(SLOT);
    fillRect(image, slot.x, slot.y, slot.w, slot.h, {120, 122, 132, 255});
    fillRect(image, slot.x + 1, slot.y + 1, slot.w - 2, slot.h - 2, {40, 40, 46, 255});
    fillRect(image, slot.x + 2, slot.y + 2, slot.w - 4, slot.h - 4, {0, 0, 0, 110});
    const Skin &chosen = skin(SLOT_SELECTED);
    fillRect(image, chosen.x, chosen.y, chosen.w, chosen.h, black);
    fillRect(image, chosen.x + 1, chosen.y + 1, chosen.w - 2, chosen.h - 2, {250, 250, 250, 255});
    fillRect(image, chosen.x + 3, chosen.y + 3, chosen.w - 6, chosen.h - 6, black);
    fillRect(image, chosen.x + 4, chosen.y + 4, chosen.w - 8, chosen.h - 8, {0, 0, 0, 0});

    for (int id = 0; id < ICON_COUNT; ++id)
    {
        int ix = 0, iy = 0;
        iconCell(static_cast<IconId>(id), ix, iy);
        for (int y = 0; y < kIconSize; ++y)
            for (int x = 0; x < kIconSize; ++x)
            {
                Rgba c = {0, 0, 0, 0};
                if (colourOf(kIcons[id][y][x], c))
                    put(image, ix + x, iy + y, c);
            }
    }

    // HanFont, white too
    for (int cell = 0; cell < HanFont::cells(); ++cell)
    {
        const HanFont::Glyph glyph = HanFont::glyphOfCell(cell);
        int left = 0, top = 0;
        hanCell(cell, left, top);
        for (int y = 0; y < glyph.rows; ++y)
            for (int x = 0; x < HanFont::kColumns; ++x)
                if ((glyph.bits[y] >> x) & 1u)
                    put(image, left + x, top + y, {255, 255, 255, 255});
    }

    // The dirt as the island's blocks have it (only if it has the size
    // kept for it).
    const PixelArt::Image dirt = LandTextures::make(LandTextures::DIRT);
    if (PixelArt::sizeOf(dirt) == kDirtSize)
        for (int y = 0; y < kDirtSize; ++y)
            for (int x = 0; x < kDirtSize; ++x)
            {
                const size_t i = static_cast<size_t>(y * kDirtSize + x) * 4;
                put(image, kDirtX + x, kDirtY + y,
                    {dirt[i], dirt[i + 1], dirt[i + 2], dirt[i + 3]});
            }
    return image;
}
