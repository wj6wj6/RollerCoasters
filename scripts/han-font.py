#!/usr/bin/env python3
"""Writes src/Ui/HanFontData.h: the glyphs of HanFont, as bit rows, from Cubic 11.

    pip install pillow fonttools
    python3 scripts/han-font.py Cubic_11.ttf

Cubic_11.ttf is https://github.com/ACh-K/Cubic-11 (fonts/ttf), under the SIL Open
Font License 1.1 (docs/licenses/Cubic-11-OFL.txt). The header is committed: the build needs
neither Python nor the font. Run it again only to add characters to SYMBOLS or
to take a newer version of the font.
"""
import sys

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

SIZE = 12  # the font's pixels are whole at this size
HAN_ROWS, LATIN_ROWS = 12, 14
MARGIN = 4
SYMBOLS = "，。、；：？！「」『』（）《》…·×÷±≠∞√∑∫∂∇ΔΣπθφλσωρηαβγ²³½→←↑↓°₀₁₂₃"
OUT = "src/Ui/HanFontData.h"


def big5_level_1():
    """The 5401 most used characters, as Big5 lists them first."""
    found = []
    for high in range(0xA4, 0xC7):
        for low in [*range(0x40, 0x7F), *range(0xA1, 0xFF)]:
            if (high, low) <= (0xC6, 0x7E):
                found.append(bytes([high, low]).decode("big5"))
    return sorted(found)


def rows_of(font, char, count, left):
    """The glyph's rows from the top of the line, bit x: column left + x is lit."""
    image = Image.new("1", (32, 32), 0)
    draw = ImageDraw.Draw(image)
    draw.fontmode = "1"
    draw.text((MARGIN, MARGIN), char, 1, font=font)
    box = image.getbbox()
    if box and (box[0] < MARGIN + left or box[2] > MARGIN + left + 12
                or box[1] < MARGIN or box[3] > MARGIN + count):
        sys.exit(f"{char}: does not fit its cell {box}")
    return [sum(1 << x for x in range(12) if image.getpixel((MARGIN + left + x, MARGIN + y)))
            for y in range(count)]


def left_of(font, char):
    image = Image.new("1", (32, 32), 0)
    draw = ImageDraw.Draw(image)
    draw.fontmode = "1"
    draw.text((MARGIN, MARGIN), char, 1, font=font)
    box = image.getbbox()
    return box[0] - MARGIN if box else 0


def main():
    path = sys.argv[1]
    ttf = TTFont(path)
    names, metrics = ttf.getBestCmap(), ttf["hmtx"]
    font = ImageFont.truetype(path, SIZE)
    han = big5_level_1()
    latin = sorted([chr(c) for c in range(32, 127)] + list(SYMBOLS))
    missing = [c for c in han + latin if ord(c) not in names]
    if missing:
        sys.exit("not in the font: " + "".join(missing))
    out = [
        "// Made by scripts/han-font.py from Cubic 11 (SIL Open Font License 1.1,",
        "// docs/licenses/Cubic-11-OFL.txt); do not edit. See HanFont.h.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "// clang-format off",
        "namespace HanFontData",
        "{",
        f"constexpr int kHanCount = {len(han)}, kHanRows = {HAN_ROWS};",
        f"constexpr int kLatinCount = {len(latin)}, kLatinRows = {LATIN_ROWS};",
        "struct Latin",
        "{",
        "    char16_t code;",
        "    signed char left, advance; // where its columns start, and how far the pen moves",
        "    std::uint16_t rows[kLatinRows];",
        "};",
        "const Latin kLatin[kLatinCount] = {",
    ]
    for c in latin:
        left = left_of(font, c)
        advance = round(metrics[names[ord(c)]][0] * SIZE / ttf["head"].unitsPerEm)
        advance = min(advance, 12)  # full width: as the Chinese characters
        rows = ",".join(map(str, rows_of(font, c, LATIN_ROWS, left)))
        out.append(f"{{{ord(c)},{left},{advance},{{{rows}}}}},")
    out += ["};", "struct Han", "{", "    char16_t code;", "    std::uint16_t rows[kHanRows];", "};",
            "const Han kHan[kHanCount] = {"]
    for c in han:
        rows = ",".join(map(str, rows_of(font, c, HAN_ROWS, 1)))
        out.append(f"{{{ord(c)},{{{rows}}}}},")
    out += ["};", "} // namespace HanFontData", "// clang-format on", ""]
    with open(OUT, "w", encoding="utf-8", newline="\n") as file:
        file.write("\n".join(out))


main()
