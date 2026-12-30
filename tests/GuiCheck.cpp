// Checks the block-game style interface without OpenGL: the pixel font's metrics, the atlas,
// the GUI scale, and that buttons, toggles, cycle buttons, sliders and lists react to fed mouse
// input the way the game's do (a button fires on the press, the interface takes events over
// what it drew and leaves the rest to the 3D view), that a text field takes typing, and that a
// list the caller draws gets the wheel.
#include "Expect.h"
#include "Ui/Gui.h"
#include "Ui/HanFont.h"
#include "Ui/PixelFont.h"
#include "Ui/UiAtlas.h"

#include <cmath>
#include <cstdio>

namespace
{
InputEvent mouse(InputType type, int x, int y, int button = Mouse::Left)
{
    InputEvent e;
    e.type = type;
    e.x = x;
    e.y = y;
    e.button = button;
    return e;
}

// Pixel position of GUI unit (x, y) at scale 2.
int px(int units)
{
    return units * 2;
}
} // namespace

int main()
{
    using namespace ui;

    // Font: proportional glyphs, the gap between them, '?' for unknown characters.
    expect(PixelFont::glyphWidth('i') == 1 && PixelFont::glyphWidth('m') == 5,
           "i is one column, m five");
    expect(PixelFont::textWidth("Hi") == 5 + 1 + 1, "\"Hi\" is H, a gap and i");
    expect(PixelFont::textWidth("") == 0, "empty text has no width");
    expect(PixelFont::glyphWidth(' ') == 3, "a space is three columns");
    expect(PixelFont::pixel('g', 0, 7) && !PixelFont::pixel('a', 0, 7),
           "g has a tail below the baseline, a does not");
    expect(PixelFont::glyphWidth('\x01') == PixelFont::glyphWidth('?'),
           "unknown characters draw as ?");
    bool everyGlyph = true;
    for (int c = '!'; c <= '~'; ++c)
    {
        bool lit = false;
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                lit = lit || PixelFont::pixel(static_cast<char>(c), x, y);
        everyGlyph = everyGlyph && lit && PixelFont::glyphWidth(static_cast<char>(c)) <= 5;
    }
    expect(everyGlyph, "every printable character has a glyph at most 5 wide");

    // Atlas: glyphs are white in their cells, skins do not overlap the font.
    const std::vector<unsigned char> atlas = UiAtlas::build();
    expect(atlas.size() == static_cast<size_t>(UiAtlas::kSize) * UiAtlas::kSize * 4,
           "the atlas is kSize x kSize RGBA");
    int cx = 0, cy = 0;
    UiAtlas::fontCell('A', cx, cy);
    const unsigned char *a = &atlas[(static_cast<size_t>(cy + 3) * UiAtlas::kSize + cx) * 4];
    expect(a[0] == 255 && a[3] == 255, "A's crossbar is lit white in the atlas");
    UiAtlas::fontCell('~', cx, cy);
    expect(cy + PixelFont::kCell <= UiAtlas::skin(UiAtlas::BUTTON).y, "skins sit below the font");

    // The font with Chinese: UTF-8 in, every glyph in the atlas in a cell of its own, and lines
    // broken between characters but not before a full stop.
    size_t at = 0;
    const std::string mixed = u8"水a";
    expect(HanFont::next(mixed, at) == U'水' && at == 3 && HanFont::next(mixed, at) == U'a' &&
               at == mixed.size(),
           "UTF-8 text is read a character at a time");
    at = 0;
    expect(HanFont::next("\xE6\xB0", at) == 0xFFFD && at > 0, "half a character is none");
    expect(HanFont::has(U'軌') && HanFont::has(U'∂') && HanFont::has(U'A') &&
               !HanFont::has(0x1F600),
           "the font has Chinese, signs and ASCII, no emoji");
    expect(HanFont::textWidth(u8"水面") == 2 * HanFont::glyph(U'水').advance,
           "Chinese is as wide as its characters");
    std::vector<bool> used(static_cast<size_t>(UiAtlas::kSize) * UiAtlas::kSize);
    bool apart = true, drawn = true;
    for (int cell = 0; cell < HanFont::cells(); ++cell)
    {
        const HanFont::Glyph glyph = HanFont::glyphOfCell(cell);
        int x0 = 0, y0 = 0;
        UiAtlas::hanCell(cell, x0, y0);
        apart = apart && x0 >= 0 && y0 >= 0 && x0 + HanFont::kColumns <= UiAtlas::kSize &&
                y0 + glyph.rows <= UiAtlas::kSize &&
                (x0 >= 256 || y0 >= UiAtlas::kDirtY + UiAtlas::kDirtSize); // clear of the skins
        for (int y = 0; apart && y < glyph.rows; ++y)
            for (int x = 0; x < HanFont::kColumns; ++x)
            {
                const size_t texel =
                    static_cast<size_t>(y0 + y) * UiAtlas::kSize + static_cast<size_t>(x0 + x);
                apart = apart && !used[texel];
                used[texel] = true;
                drawn = drawn && (atlas[texel * 4 + 3] != 0) == ((glyph.bits[y] >> x & 1) != 0);
            }
    }
    expect(apart, "every glyph has a place of its own in the atlas");
    expect(drawn, "and is drawn there");
    const std::vector<std::string> lines = HanFont::wrap(u8"軌道軌道。\nab cd", 48);
    expect(lines.size() == 3 && lines[0] == u8"軌道軌" && lines[1] == u8"道。" &&
               lines[2] == "ab cd",
           "a full stop does not begin a line, and a line break ends one");
    Gui page;
    page.beginFrame(640, 480, 2);
    page.hanText(10.0f, 20.0f, u8"水", 1);
    expect(page.quads().size() == 2 && page.quads()[1].x1 <= 20.0f + HanFont::kColumns &&
               page.quads()[1].y0 >= 40.0f,
           "a character is its shadow and itself, a window pixel to a font pixel when asked");

    // GUI scale like the game's Auto: the largest that leaves 320 x 240 units.
    expect(Gui::autoScale(640, 480) == 2 && Gui::autoScale(1920, 1080) == 4 &&
               Gui::autoScale(1366, 768) == 3 && Gui::autoScale(300, 200) == 1,
           "auto GUI scale");

    Gui gui;
    const Rect buttonRect = {10, 10, 100, 20};
    bool flag = false;
    int option = 0;
    float speed = 0.5f;
    const std::vector<std::string> options = {"Fast", "Fancy"};
    const std::vector<std::string> rows = {"a", "b", "c", "d", "e", "f", "g", "h"};
    int selected = -1, scroll = 0;
    const Rect toggleRect = {10, 40, 100, 20};
    const Rect cycleRect = {10, 70, 100, 20};
    const Rect sliderRect = {10, 100, 108, 20};
    const Rect listRect = {130, 10, 80, 4 + 3 * Gui::kRowHeight};

    struct Frame
    {
        bool button, toggle, cycle, slider, list;
    };
    auto frame = [&]() {
        gui.beginFrame(640, 480, 2);
        Frame f;
        f.button = gui.button(buttonRect, "Run");
        f.toggle = gui.toggle(toggleRect, "Shadows", flag);
        f.cycle = gui.cycle(cycleRect, "Graphics", options, option);
        f.slider = gui.slider(sliderRect, "Speed", speed, 0.0f, 1.0f, 2);
        f.list = gui.list(listRect, rows, selected, scroll);
        return f;
    };

    Frame f = frame();
    expect(!f.button && !f.toggle && !f.cycle && !f.slider && !f.list, "nothing fires by itself");
    expect(!gui.quads().empty(), "the widgets produce quads");
    expect(gui.width() == 320 && gui.height() == 240, "640 x 480 at scale 2 is 320 x 240 units");

    // A press over the button: the interface takes it and the next frame fires it once.
    const bool taken = gui.feed(mouse(InputType::Push, px(20), px(15)));
    gui.feed(mouse(InputType::Release, px(20), px(15)));
    f = frame();
    expect(taken && f.button, "a press on the button fires it");
    f = frame();
    expect(!f.button, "... only once");

    // Clicks on empty space go to the 3D view.
    expect(!gui.feed(mouse(InputType::Push, px(300), px(200))), "empty space is not taken");
    gui.feed(mouse(InputType::Release, px(300), px(200)));
    f = frame();
    expect(!f.button && !f.toggle, "and fires nothing");

    // A disabled button draws but does not fire.
    gui.feed(mouse(InputType::Push, px(20), px(15)));
    gui.feed(mouse(InputType::Release, px(20), px(15)));
    gui.beginFrame(640, 480, 2);
    expect(!gui.button(buttonRect, "Run", false), "a disabled button does not fire");

    // Toggle flips; cycle goes forward on left click and back on right click.
    frame();
    gui.feed(mouse(InputType::Push, px(20), px(45)));
    gui.feed(mouse(InputType::Release, px(20), px(45)));
    f = frame();
    expect(f.toggle && flag, "a toggle flips on");
    gui.feed(mouse(InputType::Push, px(20), px(75)));
    gui.feed(mouse(InputType::Release, px(20), px(75)));
    f = frame();
    expect(f.cycle && option == 1, "left click picks the next option");
    gui.feed(mouse(InputType::Push, px(20), px(75)));
    gui.feed(mouse(InputType::Release, px(20), px(75)));
    f = frame();
    expect(f.cycle && option == 0, "... and wraps round");
    gui.feed(mouse(InputType::Push, px(20), px(75), Mouse::Right));
    f = frame();
    expect(f.cycle && option == 1, "right click goes back");

    // Slider: a press sets the value, a drag follows the mouse even off the slider, release ends.
    gui.feed(mouse(InputType::Push, px(sliderRect.x + 4), px(105)));
    f = frame();
    expect(f.slider && std::fabs(speed - 0.0f) < 1e-4f, "pressing the left end sets the minimum");
    const bool dragTaken = gui.feed(mouse(InputType::Drag, px(300), px(200)));
    f = frame();
    expect(dragTaken && std::fabs(speed - 1.0f) < 1e-4f,
           "dragging past the right end clamps to the maximum, and the drag is taken");
    gui.feed(mouse(InputType::Drag, px(sliderRect.x + 4 + 50), px(105)));
    f = frame();
    expect(std::fabs(speed - 0.5f) < 1e-4f, "the middle of the track is halfway");
    gui.feed(mouse(InputType::Release, px(sliderRect.x + 4 + 50), px(105)));
    frame();
    expect(!gui.feed(mouse(InputType::Drag, px(300), px(200))), "after release the drag is free");
    frame();
    expect(std::fabs(speed - 0.5f) < 1e-4f, "... and the value stays");

    // List: wheel scrolls within its range, a click selects the row under the mouse.
    gui.feed(mouse(InputType::Move, px(140), px(15)));
    InputEvent wheel = mouse(InputType::Wheel, px(140), px(15));
    wheel.dy = 1;
    for (int i = 0; i < 10; ++i)
    {
        gui.feed(wheel);
        frame();
    }
    expect(scroll == static_cast<int>(rows.size()) - 3,
           "the wheel scrolls to the last rows and stops");
    gui.feed(mouse(InputType::Push, px(140), px(12 + Gui::kRowHeight)));
    gui.feed(mouse(InputType::Release, px(140), px(12 + Gui::kRowHeight)));
    f = frame();
    expect(f.list && selected == scroll + 1, "a click selects the row under the mouse");

    // A double click on the selected row reports it (Load Track loads that track).
    bool doubleClicked = false;
    InputEvent second = mouse(InputType::Push, px(140), px(12 + Gui::kRowHeight));
    second.clicks = 1;
    gui.feed(second);
    gui.feed(mouse(InputType::Release, px(140), px(12 + Gui::kRowHeight)));
    gui.beginFrame(640, 480, 2);
    gui.list(listRect, rows, selected, scroll, &doubleClicked);
    expect(doubleClicked && selected == scroll + 1, "a double click on the row is reported");
    doubleClicked = false;
    gui.beginFrame(640, 480, 2);
    gui.list(listRect, rows, selected, scroll, &doubleClicked);
    expect(!doubleClicked, "... once");

    // An area (the world list's rows) reports a double click too.
    const Rect areaRect = {10, 160, 100, 20};
    gui.beginFrame(640, 480, 2);
    gui.area(areaRect);
    InputEvent onArea = mouse(InputType::Push, px(20), px(165));
    onArea.clicks = 1;
    gui.feed(onArea);
    gui.feed(mouse(InputType::Release, px(20), px(165)));
    gui.beginFrame(640, 480, 2);
    bool areaTwice = false;
    expect(gui.area(areaRect, &areaTwice) && areaTwice, "a double click on an area is reported");
    gui.feed(mouse(InputType::Push, px(20), px(165)));
    gui.feed(mouse(InputType::Release, px(20), px(165)));
    gui.beginFrame(640, 480, 2);
    expect(gui.area(areaRect, &areaTwice) && !areaTwice, "a single click is not");

    // A coloured button (a key bind) fires once like any button, and the wheel over an area
    // the caller draws (the key bind list) reaches it, once, only while the mouse is over it.
    const Rect keyRect = {300, 10, 60, 18}, keyList = {290, 0, 100, 100};
    gui.beginFrame(640, 480, 2);
    gui.wheel(keyList);
    gui.button(keyRect, "W", true, ui::Color{255, 85, 85, 255});
    gui.feed(mouse(InputType::Push, px(310), px(15)));
    gui.feed(mouse(InputType::Release, px(310), px(15)));
    InputEvent keyWheel = mouse(InputType::Wheel, px(310), px(60));
    keyWheel.dy = 1;
    expect(gui.feed(keyWheel), "the wheel over the caller's list is taken");
    gui.beginFrame(640, 480, 2);
    expect(gui.wheel(keyList) > 0.0f && gui.wheel(keyList) == 0.0f, "the list gets the wheel once");
    expect(gui.button(keyRect, "W", true, ui::Color{255, 85, 85, 255}), "a coloured button fires");
    gui.beginFrame(640, 480, 2);
    expect(!gui.button(keyRect, "W", true, ui::Color{255, 85, 85, 255}), "... once");
    gui.feed(mouse(InputType::Move, px(500), px(300)));
    gui.feed(keyWheel);
    gui.feed(mouse(InputType::Move, px(500), px(300)));
    gui.beginFrame(640, 480, 2);
    expect(gui.wheel(keyList) == 0.0f, "no wheel for the list when the mouse is elsewhere");
    // Whole rows: three notches in one frame (a fast spin) scroll three rows; a touchpad's
    // half notches one row for every two; the other way back.
    gui.feed(mouse(InputType::Move, px(310), px(60)));
    InputEvent spin = keyWheel;
    spin.dy = 3;
    gui.feed(spin);
    gui.beginFrame(640, 480, 2);
    expect(gui.wheelRows(keyList) == 3, "three notches at once scroll three rows");
    InputEvent half = keyWheel;
    half.dy = 0.5;
    gui.feed(half);
    gui.beginFrame(640, 480, 2);
    const int firstHalf = gui.wheelRows(keyList);
    gui.feed(half);
    gui.beginFrame(640, 480, 2);
    const int secondHalf = gui.wheelRows(keyList);
    expect(firstHalf == 0 && secondHalf == 1, "two half notches make one row");
    InputEvent back = keyWheel;
    back.dy = -1;
    gui.feed(back);
    gui.beginFrame(640, 480, 2);
    expect(gui.wheelRows(keyList) == -1, "a notch the other way scrolls back a row");
    // half a notch kept, then a notch the other way: the half is dropped, not taken off it
    gui.feed(half);
    gui.beginFrame(640, 480, 2);
    const int kept = gui.wheelRows(keyList);
    gui.feed(back);
    gui.beginFrame(640, 480, 2);
    expect(kept == 0 && gui.wheelRows(keyList) == -1,
           "turning the other way drops the half notch kept, and scrolls back a row at once");

    // Text field: printable characters and Backspace typed since the last frame, up to the limit.
    std::string name = "ab";
    auto typed = [](unsigned int codepoint) {
        InputEvent e;
        e.type = InputType::Text;
        e.key = static_cast<int>(codepoint);
        return e;
    };
    InputEvent backspace;
    backspace.type = InputType::KeyDown;
    backspace.key = Key::BackSpace;
    expect(!gui.feed(typed('c')), "typing is not taken from the caller, who decides");
    gui.feed(backspace);
    gui.feed(backspace);
    gui.feed(typed('X'));
    gui.feed(typed(0x4e2d)); // a character the pixel font cannot draw is left out
    expect(gui.pending(), "typed input waits for the next frame");
    gui.beginFrame(640, 480, 2);
    expect(gui.textField({10, 130, 100, 20}, name, 4) && name == "aX", "c, two Backspaces, then X");
    gui.beginFrame(640, 480, 2);
    expect(!gui.textField({10, 130, 100, 20}, name, 4), "nothing typed, nothing changes");
    for (char c : std::string("12345"))
        gui.feed(typed(static_cast<unsigned char>(c)));
    gui.beginFrame(640, 480, 2);
    gui.textField({10, 130, 100, 20}, name, 4);
    expect(name == "aX12", "the text stops at its limit");
    for (int i = 0; i < 6; ++i)
        gui.feed(backspace);
    gui.beginFrame(640, 480, 2);
    gui.textField({10, 130, 100, 20}, name, 4);
    expect(name.empty(), "Backspace on empty text does nothing");

    std::printf("%s\n", failures == 0 ? "GuiCheck passed" : "GuiCheck FAILED");
    return failures == 0 ? 0 : 1;
}
