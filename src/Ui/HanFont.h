/************************************************************************
     File:        HanFont.h

     Comment:     A pixel font with Chinese, for the text of the Tech
                  Showcase (App/Showcase.h): the 5401 characters Big5 lists
                  as the most used, printable ASCII and the signs formulas
                  want. PixelFont stays the interface's own (buttons,
                  hints), which are in English.

                  The glyphs are those of Cubic 11 (SIL Open Font License
                  1.1, docs/licenses/Cubic-11-OFL.txt), turned into bit rows by
                  scripts/han-font.py. Chinese is 12 font pixels wide, the
                  rest as wide as it is. Text is UTF-8; how large a font
                  pixel is on the screen is the caller's (Gui::hanText()).

*************************************************************************/
#pragma once

#include <string>
#include <vector>

namespace ui
{
namespace HanFont
{
constexpr int kColumns = 12;    // the widest glyph
constexpr int kRows = 14;       // from the top of a line to the longest tail
constexpr int kLineHeight = 15; // from one line of text to the next

// The next character of UTF-8 text, moving `at` past it (U+FFFD for bytes
// that are none).
char32_t next(const std::string &text, size_t &at);

// Has the font this character? One it has not is drawn as '?'.
bool has(char32_t c);

struct Glyph
{
    int cell;                   // its place in the atlas (UiAtlas::hanCell)
    int left, advance;          // where its columns start from the pen, and how far that moves
    int rows;                   // how many rows it has
    const unsigned short *bits; // each row's lit columns, bit 0 the leftmost
};
Glyph glyph(char32_t c);

// All of them, by cell: the ASCII and signs first (kLatinCells of them),
// then the Chinese.
int cells();
int latinCells();
Glyph glyphOfCell(int cell);

int textWidth(const std::string &text);

// The text in lines at most `width` font pixels wide. Chinese breaks between
// any two characters (a full stop or a closing bracket stays with the line
// before it), English words and formulas at spaces; '\n' always breaks.
std::vector<std::string> wrap(const std::string &text, int width);
} // namespace HanFont
} // namespace ui
