/************************************************************************
     File:        HanFont.cpp

     Comment:     See HanFont.h.

*************************************************************************/

#include "HanFont.h"
#include "HanFontData.h"

#include <algorithm>

namespace
{
using HanFontData::kHan;
using HanFontData::kHanCount;
using HanFontData::kLatin;
using HanFontData::kLatinCount;

// The cell of a character, or -1. Both tables are sorted by code.
int cellOf(char32_t c)
{
    const auto before = [](const auto &entry, char32_t code) {
        return static_cast<char32_t>(entry.code) < code;
    };
    const auto *latin = std::lower_bound(kLatin, kLatin + kLatinCount, c, before);
    if (latin != kLatin + kLatinCount && static_cast<char32_t>(latin->code) == c)
        return static_cast<int>(latin - kLatin);
    const auto *han = std::lower_bound(kHan, kHan + kHanCount, c, before);
    if (han != kHan + kHanCount && static_cast<char32_t>(han->code) == c)
        return kLatinCount + static_cast<int>(han - kHan);
    return -1;
}

// Never the first of a line: it belongs to what is before it.
bool closes(char32_t c)
{
    static const std::u32string kClosing = U"，。、；：？！」』）》…,.;:?!)]";
    return kClosing.find(c) != std::u32string::npos;
}

// Never the last of a line.
bool opens(char32_t c)
{
    static const std::u32string kOpening = U"「『（《([";
    return kOpening.find(c) != std::u32string::npos;
}
} // namespace

char32_t ui::HanFont::next(const std::string &text, size_t &at)
{
    constexpr char32_t kNone = 0xFFFD;
    if (at >= text.size())
        return kNone;
    const auto first = static_cast<unsigned char>(text[at++]);
    if (first < 0x80)
        return first;
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    if (more == 0)
        return kNone;
    char32_t c = first & (0x3Fu >> more);
    for (int i = 0; i < more; ++i)
    {
        if (at >= text.size() || (static_cast<unsigned char>(text[at]) & 0xC0) != 0x80)
            return kNone;
        c = (c << 6) | (static_cast<unsigned char>(text[at++]) & 0x3Fu);
    }
    return c;
}

bool ui::HanFont::has(char32_t c)
{
    return cellOf(c) >= 0;
}

int ui::HanFont::cells()
{
    return kLatinCount + kHanCount;
}

int ui::HanFont::latinCells()
{
    return kLatinCount;
}

ui::HanFont::Glyph ui::HanFont::glyphOfCell(int cell)
{
    if (cell < kLatinCount)
    {
        const HanFontData::Latin &g = kLatin[cell];
        return {cell, g.left, g.advance, HanFontData::kLatinRows, g.rows};
    }
    return {cell, 0, kColumns, HanFontData::kHanRows, kHan[cell - kLatinCount].rows};
}

ui::HanFont::Glyph ui::HanFont::glyph(char32_t c)
{
    const int cell = cellOf(c);
    return glyphOfCell(cell >= 0 ? cell : cellOf(U'?'));
}

int ui::HanFont::textWidth(const std::string &text)
{
    int width = 0;
    for (size_t at = 0; at < text.size();)
        width += glyph(next(text, at)).advance;
    return width;
}

std::vector<std::string> ui::HanFont::wrap(const std::string &text, int width)
{
    std::vector<std::string> lines(1);
    int used = 0;
    for (size_t at = 0; at < text.size();)
    {
        if (text[at] == '\n')
        {
            lines.emplace_back();
            used = 0;
            ++at;
            continue;
        }
        // the longest piece that stays together: a word, or a Chinese
        // character, with the marks that belong to it
        size_t end = at;
        char32_t c = next(text, end);
        while (end < text.size() && text[end] != '\n')
        {
            size_t after = end;
            const char32_t following = next(text, after);
            const bool word = c > ' ' && c < 0x3000 && following > ' ' && following < 0x3000;
            if (!word && !closes(following) && !opens(c))
                break;
            c = following;
            end = after;
        }
        const std::string piece = text.substr(at, end - at);
        const int wide = textWidth(piece);
        if (used > 0 && used + wide > width)
        {
            lines.emplace_back();
            used = 0;
        }
        at = end;
        if (piece == " " && used == 0 && lines.size() > 1 && !lines[lines.size() - 2].empty())
            continue; // the space a line was broken at
        if (wide > width)
        {
            // longer than a line: broken wherever it is full
            for (size_t i = 0; i < piece.size();)
            {
                const size_t from = i;
                const int one = glyph(next(piece, i)).advance;
                if (used > 0 && used + one > width)
                {
                    lines.emplace_back();
                    used = 0;
                }
                lines.back() += piece.substr(from, i - from);
                used += one;
            }
            continue;
        }
        lines.back() += piece;
        used += wide;
    }
    return lines;
}
