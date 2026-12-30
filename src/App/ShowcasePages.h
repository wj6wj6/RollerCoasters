/************************************************************************
     File:        ShowcasePages.h

     Comment:     What the Tech Showcase says and shows (Showcase.h): the
                  technical document as pages of the game, in Chinese as
                  the document is. Each page is one technique: a few lines
                  about it, its formula, where the code is, the place in
                  the world that shows it and the choices to compare
                  (off and on, or the kinds there are).

                  To add a page: one entry in ShowcasePages.cpp. The text
                  takes the characters HanFont has; ShowcaseCheck says
                  which one is not, and whether the page still fits its
                  panel in the smallest window.

                  No window or graphics API here.

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "SceneSettings.h"
#include "Ui/Gui.h"

namespace ShowcasePages
{
// What draws it, when not everything can; the page then says so.
enum class Needs
{
    Nothing,
    OpenGL,
    Vulkan,
    RayTracing // Vulkan, on a card that traces rays
};

// A number of the moment under the text.
enum class Live
{
    None,
    Speed,      // how fast the train is, in units a second
    Samples,    // how many points the rails are built from
    Triangles,  // the train's
    Averaged,   // Path Tracing's pictures so far
    Renderer,   // which one draws
    Performance // F3's screen, on the left
};

struct Choice
{
    const char *name; // on its button
    void (*apply)(SceneSettings &);
};

// Where to look from.
struct Place
{
    CameraView camera = CameraView::Chase;
    float hour = 15.0f;
    // Train and Chase: where the train is along the Grand Tour, and how far
    // to the right the camera turns (degrees), which moves the train out
    // from behind the panel
    float u = 44.0f;
    float turn = 0.0f;
    // more than u: the train rides from u to here, again and again
    float until = 0.0f;
    // Fly: x, y, z, yaw, pitch (FlyCam::setPose())
    float fly[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    // The Auto Ride's cues (TourShow) from here to there, again and again,
    // with its own cameras; negative: not of it
    float cue = -1.0f, cueEnd = -1.0f;
    bool stones = false; // one falls into the sea every few seconds
};

struct Page
{
    const char *chapter;
    const char *title;
    const char *text;
    const char *formula; // empty: none
    const char *source;  // files, and the ADR
    Place place;
    // set before the choice, on the settings every page starts from
    void (*prepare)(SceneSettings &);
    std::vector<Choice> choices;
    int chosen = 0; // the choice the page opens with
    Needs needs = Needs::Nothing;
    Live live = Live::None;
};

const std::vector<Page> &all();
Place contents(); // what is behind the list of them

// The settings every page starts from: the Grand Tour in daylight, the
// person's own Video Settings with the shader path on.
SceneSettings base(const SceneSettings &own);
// ... with the page's own and one of its choices
SceneSettings settings(const SceneSettings &own, const Page &page, int choice);

// The page's lines as laid out in a panel `width` font pixels wide.
struct Lines
{
    std::vector<std::string> title, text, formula, source;
    int height() const; // in font pixels, with the gaps between them
};
Lines layOut(const Page &page, int width);
constexpr int kGap = 7; // font pixels between the title, text, formula and source

// Where things go, in GUI units (Gui.h):
constexpr int kPadding = 6; // units round the text
constexpr int kButton = 18; // units high
constexpr int kStep = 20;   // from one row of buttons to the next

// The panel in a window this large.
ui::Rect panel(int width, int height);
// The room for a page's text in the panel.
ui::Rect textArea(const ui::Rect &panel, const Page &page);
// How many of a page's choices stand beside each other above that wide.
int choicesInRow(const Page &page, int width);
// Font pixels kept under a page's text for its numbers or what it lacks.
int statusHeight(const Page &page);
// How many window pixels a font pixel of the text can be for the page to
// fit its panel: at most one less than the interface's (finer text, more of
// it), at least one.
int dotFor(const Page &page, const ui::Rect &panel, int scale);

// The contents: a page's line, the keys under them, how many rows the
// longest column has (two chapters of six pages and the half row between
// them), and as large as every line fits a column this many pixels wide.
std::string contentsLine(int page);
extern const char *const kKeys[4];
constexpr float kContentsRows = 14.5f;
int contentsDot(int pixels, int scale);
} // namespace ShowcasePages
