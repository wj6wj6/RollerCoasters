/************************************************************************
     File:        GameMenuLayout.h

     Comment:     Shared grid layout and text-fitting helpers for the
                  GameMenu screen translation units.

*************************************************************************/
#pragma once

#include <string>

#include "Ui/Gui.h"
#include "Ui/PixelFont.h"

namespace GameMenuLayout
{
constexpr int kRowStep = 24;
constexpr int kButtonH = 20;

// The settings screens' grid.
inline int top(const ui::Gui &gui)
{
    return gui.height() / 6;
}

inline ui::Rect left(const ui::Gui &gui, int row)
{
    return {gui.width() / 2 - 155, top(gui) + row * kRowStep, 150, kButtonH};
}

inline ui::Rect right(const ui::Gui &gui, int row)
{
    return {gui.width() / 2 + 5, top(gui) + row * kRowStep, 150, kButtonH};
}

inline ui::Rect wide(const ui::Gui &gui, int row)
{
    return {gui.width() / 2 - 155, top(gui) + row * kRowStep, 310, kButtonH};
}

// The row split into n equal buttons with 2 units between them; column i.
inline ui::Rect part(const ui::Gui &gui, int row, int n, int i)
{
    const ui::Rect r = wide(gui, row);
    const int gap = 2;
    const int each = (r.w - gap * (n - 1)) / n;
    const int x = r.x + i * (each + gap);
    const int w = (i == n - 1) ? r.x + r.w - x : each;
    return {x, r.y, w, r.h};
}

// The text, shortened from the front with "..." when it is wider than `width`
// units: the end of a path or file name is the part that tells them apart.
inline std::string fit(const std::string &text, int width)
{
    if (ui::PixelFont::textWidth(text) <= width)
        return text;
    std::string tail = text;
    while (!tail.empty() && ui::PixelFont::textWidth("..." + tail) > width)
        tail.erase(0, 1);
    return "..." + tail;
}
} // namespace GameMenuLayout
