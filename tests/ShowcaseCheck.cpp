// Checks the Tech Showcase's pages without a window: every character is in the font, every page
// and the contents fit from the smallest window to a 4K one, in readable letters at the usual
// sizes; the choices change something and never the person's own settings underneath; and the
// files and decisions the pages name are in the repository (run from its root).
#include "Expect.h"
#include "ShowcasePages.h"
#include "Ui/HanFont.h"
#include "Ui/PixelFont.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace ShowcasePages;
namespace fs = std::filesystem;

bool inFont(const std::string &text)
{
    bool all = true;
    for (size_t at = 0; at < text.size();)
    {
        const char32_t c = ui::HanFont::next(text, at);
        if (c == U'\n' || ui::HanFont::has(c))
            continue;
        std::printf("not in the font: U+%04X\n", static_cast<unsigned>(c));
        all = false;
    }
    return all;
}

// What of a page's settings a picture could show, as text to compare.
std::string lookOf(const SceneSettings &s)
{
    std::string text;
    const auto add = [&text](auto value) { text += std::to_string(value) + " "; };
    add(s.spline);
    add(s.arcLength);
    add(s.smoothTrain);
    add(s.smoothLevel);
    add(s.showCage);
    add(s.adaptiveTrack);
    add(s.showSamples);
    add(s.edit);
    add(s.style);
    add(s.waves);
    add(s.reflect);
    add(s.rain);
    add(s.timeOfDay);
    for (const std::string &line : s.graphics.lines())
        text += line + " ";
    return text;
}

void checkFits(int width, int height, int leastDot)
{
    const int scale = ui::Gui::autoScale(width, height);
    const int w = width / scale, h = height / scale;
    const ui::Rect box = panel(w, h);
    bool fits = box.x >= w / 2 && box.x + box.w <= w && box.y >= 0 && box.y + box.h <= h;
    int smallest = scale;
    for (const Page &page : all())
    {
        const int dot = dotFor(page, box, scale);
        const ui::Rect area = textArea(box, page);
        smallest = (std::min)(smallest, dot);
        const Lines lines = layOut(page, area.w * scale / dot);
        bool inside = lines.height() + statusHeight(page) <= area.h * scale / dot;
        for (const auto *part : {&lines.title, &lines.text, &lines.formula, &lines.source})
            for (const std::string &line : *part)
                inside = inside && ui::HanFont::textWidth(line) * dot <= area.w * scale;
        const int across = choicesInRow(page, area.w);
        for (const Choice &choice : page.choices)
            inside = inside && ui::PixelFont::textWidth(choice.name) <= (area.w + 2) / across - 2;
        if (!inside)
            std::printf("%s does not fit %d x %d\n", page.title, width, height);
        fits = fits && inside;
    }
    // the contents: three columns
    const int column = (w - 16 - 2 * kPadding) / 3 * scale;
    const int dot = contentsDot(column, scale);
    for (int i = 0; i < static_cast<int>(all().size()); ++i)
        fits = fits && ui::HanFont::textWidth(contentsLine(i)) * dot <= column;
    char what[128];
    std::snprintf(what, sizeof(what), "every page and the contents fit a %d x %d window (%d px)",
                  width, height, smallest);
    expect(fits && smallest >= leastDot, what);
}

// The files and ADRs in a page's source line that are not in the repository.
bool sourcesExist(const Page &page, const std::set<std::string> &files, const std::string &adrs)
{
    const std::string text = page.source;
    bool exist = true;
    std::string word;
    for (size_t i = 0; i <= text.size(); ++i)
    {
        const char c = i < text.size() ? text[i] : ' ';
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.')
        {
            word += c;
            continue;
        }
        const bool number = word.size() == 4 && word.find_first_not_of("0123456789") == word.npos;
        const bool missing = number ? adrs.find("/" + word + "-") == adrs.npos
                                    : word.find('.') != word.npos && files.count(word) == 0;
        if (missing)
            std::printf("%s names %s, which is not there\n", page.title, word.c_str());
        exist = exist && !missing;
        word.clear();
    }
    return exist;
}
} // namespace

int main()
{
    const std::vector<Page> &pages = all();
    expect(pages.size() >= 20, "there are pages");

    bool letters = true, titles = true, chosen = true, places = true;
    std::set<std::string> names;
    for (const Page &page : pages)
    {
        for (const char *text : {page.chapter, page.title, page.text, page.formula, page.source})
            letters = inFont(text) && letters;
        titles = names.insert(page.title).second && page.text[0] != '\0' && titles;
        chosen = chosen &&
                 (page.choices.empty()
                      ? page.chosen == 0
                      : page.chosen >= 0 && page.chosen < static_cast<int>(page.choices.size()));
        // (the number keys pick them)
        chosen = chosen && page.choices.size() <= 9;
        places = places && (page.place.cue < 0.0f || page.place.cueEnd > page.place.cue);
    }
    for (const char *text : kKeys)
        letters = inFont(text) && letters;
    expect(letters, "the font has every character of the pages");
    expect(titles, "each page has a title of its own and a text");
    expect(chosen, "each page opens with one of its choices, at most nine");
    expect(places, "a part of the Auto Ride ends after it begins");

    // chapters are together, and the contents' columns hold two of them
    int rows = 0, most = 0, chapters = 0;
    for (size_t i = 0; i < pages.size(); ++i)
    {
        if (i == 0 || std::string(pages[i].chapter) != pages[i - 1].chapter)
            rows = chapters++ % 2 == 0 ? 1 : rows + 1;
        most = (std::max)(most, ++rows);
    }
    expect(chapters == 5 && static_cast<float>(most) + 0.5f <= kContentsRows,
           "the contents' columns hold their chapters");

    checkFits(640, 480, 1);
    checkFits(960, 720, 1);
    checkFits(1180, 720, 2); // as the window starts
    checkFits(1366, 768, 2);
    checkFits(1920, 1080, 3);
    checkFits(3840, 2160, 3);

    // the settings: the person's own graphics stay, but for what a page is about
    SceneSettings own;
    own.graphics.apply(GraphicsSettings::Preset::Low);
    own.graphics.rayShadows = own.graphics.pathTracing = true;
    own.rain = true;
    own.scenery = false;
    const SceneSettings start = base(own);
    expect(start.graphics.ssao == own.graphics.ssao && start.graphics.lighting &&
               !start.graphics.rayShadows && !start.graphics.pathTracing && !start.rain &&
               start.scenery && start.water,
           "pages start from the person's Video Settings, in a dry world with its island");
    bool differ = true, cameras = true;
    for (const Page &page : pages)
    {
        std::set<std::string> looks;
        for (int i = 0; i < static_cast<int>(page.choices.size()); ++i)
        {
            const SceneSettings s = settings(own, page, i);
            looks.insert(lookOf(s));
            cameras = cameras && s.camera == page.place.camera && !s.archipelago;
        }
        if (looks.size() != page.choices.size())
        {
            std::printf("%s: two choices look the same\n", page.title);
            differ = false;
        }
    }
    expect(differ, "the choices of a page differ from each other");
    expect(cameras, "a choice leaves the camera where the page put it");

    // what the pages name is there
    std::set<std::string> files;
    std::string adrs;
    for (const char *folder : {"src", "assets", "tests"})
        for (const auto &entry : fs::recursive_directory_iterator(folder))
            files.insert(entry.path().filename().u8string());
    for (const auto &entry : fs::directory_iterator("docs/adr"))
        adrs += "/" + entry.path().filename().u8string();
    bool exist = true;
    for (const Page &page : pages)
        exist = sourcesExist(page, files, adrs) && exist;
    expect(exist, "the files and decisions the pages name are in the repository");

    std::printf("%s\n", failures == 0 ? "ShowcaseCheck passed" : "ShowcaseCheck FAILED");
    return failures == 0 ? 0 : 1;
}
