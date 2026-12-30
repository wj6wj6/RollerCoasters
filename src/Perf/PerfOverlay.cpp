/************************************************************************
     File:        PerfOverlay.cpp

     Comment:     See PerfOverlay.h.

*************************************************************************/

#include "PerfOverlay.h"

#include <algorithm>
#include <cstdio>

#include "Ui/PixelFont.h"

namespace
{
using ui::Color;
using ui::Rect;

const Color kStrip = {80, 80, 80, 144}; // a block game's debug text background
const Color kGreen = {90, 220, 90, 255};
const Color kAmber = {240, 200, 60, 255};
const Color kRed = {235, 80, 70, 255};
const int kLine = 9;             // units from one line to the next
const double kLowSeconds = 10.0; // the 1% low looks back this far
// The table's columns: name, processor ms, graphics card ms, share bar.
const int kNameW = 74, kNumW = 28, kBarW = 28;
const int kTableW = kNameW + kNumW * 2 + kBarW + 6;

// Each stage's colour in the table's bars, as a profiler's pie.
const Color kStageColor[PerfStats::kStages] = {
    {150, 150, 150, 255}, // Update
    {120, 160, 220, 255}, // Setup
    {150, 90, 200, 255},  // Shadow maps
    {240, 200, 80, 255},  // Ray tracing
    {80, 190, 220, 255},  // Reflection
    {90, 200, 110, 255},  // Scene
    {230, 150, 60, 255},  // Post effects
    {220, 220, 100, 255}, // Overlay
    {230, 110, 160, 255}, // Interface
    {110, 110, 110, 255}, // Swap / wait
    {120, 190, 80, 255},  // Land
    {60, 120, 210, 255},  // Ocean
    {190, 150, 110, 255}, // Track
    {160, 120, 80, 255},  // Supports
    {220, 80, 70, 255},   // Train
    {120, 200, 230, 255}, // Water & glass
};

std::string format(const char *pattern, double a)
{
    char buf[96];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}

std::string ms(double value)
{
    return format(value >= 100.0 ? "%.0f" : "%.1f", value);
}

void line(ui::Gui &gui, int x, int y, const std::string &text, Color c, bool right)
{
    const int w = ui::PixelFont::textWidth(text);
    const int left = right ? x - w - 1 : x;
    gui.fill({left, y - 1, w + 2, kLine}, kStrip);
    gui.text(left + 1, y, text, c, ui::Align::Left, true);
}

Color costColor(double cost)
{
    if (cost <= 1000.0 / 60.0 + 0.05)
        return kGreen;
    if (cost <= 1000.0 / 30.0 + 0.05)
        return kAmber;
    return kRed;
}

// Cuts text to fit `width` units, with ".." at the end.
std::string fit(std::string text, int width)
{
    if (ui::PixelFont::textWidth(text) <= width)
        return text;
    while (!text.empty() && ui::PixelFont::textWidth(text + "..") > width)
        text.pop_back();
    return text + "..";
}

// ... from this line down, its right side here
void drawTable(ui::Gui &gui, const PerfStats::Summary &s, bool gpuTimer, int right, int y)
{
    const int nameW = kNameW, numW = kNumW, barW = kBarW;
    const int width = kTableW;
    const int x = right - width;
    const double frame = std::max(0.001, s.avgCost);

    gui.fill({x, y - 1, width + 1, kLine}, kStrip);
    gui.text(x + 1, y, "Stage", ui::kWhite);
    gui.text(x + nameW + numW, y, "CPU", ui::kGrey, ui::Align::Right);
    gui.text(x + nameW + numW * 2, y, "GPU", ui::kGrey, ui::Align::Right);
    gui.text(right, y, "share", ui::kGrey, ui::Align::Right);
    y += kLine;
    for (int i = 0; i < PerfStats::kStages; ++i)
    {
        const PerfStage stage = static_cast<PerfStage>(i);
        if (stage == PerfStage::Land)
        {
            gui.fill({x, y - 1, width + 1, kLine}, kStrip);
            gui.text(x + 1, y, "Parts, every pass", ui::kGrey);
            y += kLine;
        }
        const size_t k = static_cast<size_t>(i);
        const bool gpu = gpuTimer && PerfStats::onGpu(stage) && s.gpuFrames > 0;
        const double biggest = std::max(s.cpu[k], gpu ? s.gpu[k] : 0.0);
        gui.fill({x, y - 1, width + 1, kLine}, kStrip);
        gui.fill({x + 1, y + 1, 5, 5}, kStageColor[k]);
        gui.text(x + 8, y, PerfStats::name(stage), ui::kWhite);
        gui.text(x + nameW + numW, y, ms(s.cpu[k]), ui::kWhite, ui::Align::Right);
        gui.text(x + nameW + numW * 2, y, gpu ? ms(s.gpu[k]) : "-", gpu ? ui::kWhite : ui::kGrey,
                 ui::Align::Right);
        // the share of the frame's cost, at most the whole bar
        const int bar = static_cast<int>(std::min(1.0, biggest / frame) * (barW - 2) + 0.5);
        gui.fill({right - barW + 1, y + 1, barW - 2, 5}, {0, 0, 0, 90});
        if (bar > 0 && stage != PerfStage::Swap)
            gui.fill({right - barW + 1, y + 1, bar, 5}, kStageColor[k]);
        y += kLine;
    }
}

// The graph's height, its title above it, and how far its foot is from the
// window's.
const int kGraphH = 50, kGraphTitle = 9, kGraphFoot = 2;

void drawGraph(ui::Gui &gui, const PerfStats &stats)
{
    const std::vector<const PerfStats::Frame *> frames = stats.frames();
    // as wide as fits left of the hotbar (182 units in the middle)
    const int room = (gui.width() - 182) / 2 - 6;
    const int width = std::min(PerfStats::kHistory, room);
    const int height = kGraphH;
    if (width < 40 || gui.height() < height + 80)
        return;
    const int x = 2;
    const int bottom = gui.height() - kGraphFoot;
    const int count = std::min(width, static_cast<int>(frames.size()));
    // the last `count` frames: what each cost, and the time until the next
    // one came (0 where nothing had to be drawn, or none came yet)
    const size_t first = frames.size() - static_cast<size_t>(count);
    auto gapOf = [&](size_t n) {
        return n + 1 < frames.size() && frames[n + 1]->steady
                   ? std::max(0.0, (frames[n + 1]->start - frames[n]->start) * 1000.0)
                   : 0.0;
    };
    // the top of the graph: 12.5 ms, or twice, four times, ... up to 400
    // when frames take longer
    double slowest = 0.0;
    for (size_t n = first; n < frames.size(); ++n)
        slowest = std::max({slowest, frames[n]->cost(), gapOf(n)});
    double top = 12.5;
    while (top < slowest && top < 400.0)
        top *= 2.0;
    auto heightOf = [&](double cost) {
        return std::max(1, std::min(height, static_cast<int>(cost * height / top + 0.5)));
    };
    gui.fill({x, bottom - height, width, height}, {0, 0, 0, 100});
    for (size_t n = first; n < frames.size(); ++n)
    {
        const double cost = frames[n]->cost(), gap = gapOf(n);
        const int at = x + width - count + static_cast<int>(n - first);
        const int h = heightOf(cost);
        const int waited = gap > cost ? heightOf(gap) : h;
        if (waited > h)
            gui.fill({at, bottom - waited, 1, waited - h}, {200, 200, 200, 90});
        gui.fill({at, bottom - h, 1, h}, costColor(cost));
    }
    // 30, 60 and 120 frames a second, where the graph reaches them; a name
    // only where it does not run into the one above
    int above = bottom - height;
    for (const int fps : {30, 60, 120})
    {
        if (1000.0 / fps > top)
            continue;
        const int at = bottom - heightOf(1000.0 / fps);
        gui.fill({x, at, width, 1}, {255, 255, 255, 110});
        if (at - above >= 9)
            gui.text(x + 1, at - 8, format("%.0f FPS", fps), ui::kWhite);
        above = at;
    }
    gui.text(
        x + 1, bottom - height - kGraphTitle,
        format(top < 20.0 ? "Cost, grey: wait (top %.1f ms)" : "Cost, grey: wait (top %.0f ms)",
               top),
        ui::kWhite);
}
} // namespace

std::vector<std::string> PerfOverlay::sceneLines(const SceneSettings &s)
{
    static const char *const kCameras[] = {"World", "Train", "Chase", "Top", "Fly"};
    const int camera = static_cast<int>(s.camera);
    std::vector<std::string> out;
    out.push_back(std::string("Camera: ") + (camera >= 0 && camera < 5 ? kCameras[camera] : "?"));
    // Video Settings' preset (its details when Custom), then what the
    // world has
    out.push_back(s.graphics.summary());
    std::string world = std::string("World: ") + (s.scenery ? "island" : "flat grass");
    if (s.water)
        world += ", sea";
    if (s.rain)
        world += ", rain";
    world += s.run ? ", train running" : ", train stopped";
    out.push_back(world + (s.frozen ? ", time frozen" : ""));
    return out;
}

std::string PerfOverlay::trackLine(int samples, int uniformSamples, int uniformPerSegment,
                                   bool adaptive)
{
    if (samples <= 0)
        return "";
    char text[96];
    if (adaptive)
        std::snprintf(text, sizeof text, "Rails: %d samples, adaptive (fixed: %d)", samples,
                      uniformSamples);
    else
        std::snprintf(text, sizeof text, "Rails: %d samples, fixed %d a segment", samples,
                      uniformPerSegment);
    return text;
}

std::string PerfOverlay::limitedBy(const PerfStats::Summary &s, const PerfInfo &info)
{
    if (!info.moving)
        return "nothing moving";
    if (s.avgShown <= 0.0)
        return "";
    const bool gpu = info.gpuTimer && s.gpuFrames > 0;
    const double cost = std::max(s.processor(), s.avgGpu);
    // Max FPS: as often as it lets, with time to spare
    if (info.maxFps > 0)
    {
        const double period = 1000.0 / info.maxFps;
        if (s.avgShown >= period * 0.95 && s.avgShown <= period * 1.1 && cost < period * 0.95)
            return "Max FPS";
    }
    if (s.heldBack())
    {
        if (s.presented > s.frames)
            return "Frame Generation or the driver";
        // (without its times the card may be what the frames wait for)
        if (!gpu)
            return info.vsync ? "the screen or the GPU" : "the driver or the GPU";
        return info.vsync ? "the screen (vsync)" : "the driver";
    }
    return gpu && s.avgGpu > s.processor() ? "GPU" : "CPU";
}

std::vector<std::string> PerfOverlay::leftLines(const PerfStats::Summary &s, const PerfInfo &info,
                                                int pixelW, int pixelH)
{
    std::vector<std::string> out;
    out.push_back(info.version);
    char buf[160];
    const char *sync = info.vsync ? "vsync" : "no vsync";
    if (info.maxFps > 0)
        std::snprintf(buf, sizeof buf, "%.0f fps (T: %d max, %s)", s.fps, info.maxFps, sync);
    else
        std::snprintf(buf, sizeof buf, "%.0f fps (T: %s)", s.fps, sync);
    out.push_back(buf);
    if (s.frames > 0 && s.fps > 0.0 && s.presentedFps > s.fps * 1.05)
    {
        std::snprintf(buf, sizeof buf, "%.0f fps shown (%.1fx Frame Generation)", s.presentedFps,
                      s.presentedFps / s.fps);
        out.push_back(buf);
    }
    else if (!info.generation.empty())
        out.push_back("Frame Generation: " + info.generation);
    if (s.frames > 0)
    {
        const double possible = s.avgCost > 0.0 ? 1000.0 / s.avgCost : 0.0;
        std::snprintf(buf, sizeof buf, "Frame cost %.1f ms (could run %.0f fps)", s.avgCost,
                      possible);
        out.push_back(buf);
        if (info.gpuTimer && s.gpuFrames > 0)
            std::snprintf(buf, sizeof buf, "CPU %.1f ms  GPU %.1f ms", s.avgCpu, s.avgGpu);
        else
            std::snprintf(buf, sizeof buf, "CPU %.1f ms  GPU: no timer", s.avgCpu);
        out.push_back(buf);
        std::snprintf(buf, sizeof buf, "min %.1f  avg %.1f  max %.1f ms (%d frames)", s.minCost,
                      s.avgCost, s.maxCost, s.frames);
        out.push_back(buf);
        const std::string limit = limitedBy(s, info);
        if (!limit.empty())
            out.push_back("Limited by: " + limit);
        if (s.low1Fps > 0.0)
        {
            std::snprintf(buf, sizeof buf, "1%% low: %.0f fps", s.low1Fps);
            out.push_back(buf);
        }
    }
    else
        out.push_back("Measuring...");
    out.push_back("");
    std::snprintf(buf, sizeof buf, "Window %dx%d", pixelW, pixelH);
    out.push_back(buf);
    if (!info.picture.empty())
        out.push_back(info.picture);
    if (!info.memory.empty())
        out.push_back(info.memory);
    if (!info.cardMemory.empty())
        out.push_back(info.cardMemory);
    for (const std::string &l : info.lines)
        out.push_back(l);
    out.push_back("");
    if (!info.renderer.empty())
        out.push_back(info.renderer);
    if (!info.glVersion.empty())
        out.push_back("OpenGL " + info.glVersion);
    return out;
}

void PerfOverlay::draw(ui::Gui &gui, const PerfStats &stats, const PerfInfo &info, double now)
{
    // the last second's frames; when the view stood still, whatever there is
    PerfStats::Summary s = stats.summary(now, 1.0);
    if (s.frames == 0)
        s = stats.summary(now);
    // a second holds too few frames for its slowest hundredth
    s.low1Fps = stats.summary(now, kLowSeconds).low1Fps;

    const int leftW = std::max(80, gui.width() - kTableW - 12);
    const std::vector<std::string> lines = leftLines(s, info, gui.pixelWidth(), gui.pixelHeight());
    int y = 2;
    const int graph = gui.height() - kGraphFoot - kGraphH - kGraphTitle;
    for (size_t i = 0; i < lines.size() && y + kLine <= graph; ++i, y += kLine)
    {
        if (lines[i].empty())
            continue;
        Color c = ui::kWhite;
        if (lines[i].rfind("Frame cost", 0) == 0)
            c = costColor(s.avgCost);
        line(gui, 2, y, fit(lines[i], leftW), c, false);
    }
    drawTable(gui, s, info.gpuTimer, gui.width() - 2, 2);
    drawGraph(gui, stats);
}

void PerfOverlay::drawBrief(ui::Gui &gui, const PerfStats &stats, const PerfInfo &info, double now)
{
    PerfStats::Summary s = stats.summary(now, 1.0);
    if (s.frames == 0)
        s = stats.summary(now);
    static_assert(kBriefW == kTableW + 4, "as wide as the table");
    // (after the version: how fast, what it costs, on which side)
    const std::vector<std::string> lines = leftLines(s, info, gui.pixelWidth(), gui.pixelHeight());
    int y = 2;
    for (size_t i = 1; i < lines.size() && !lines[i].empty() && i <= 5; ++i, y += kLine)
        line(gui, 2, y, fit(lines[i], kBriefW - 6), ui::kWhite, false);
    drawTable(gui, s, info.gpuTimer, kBriefW, y + 3);
}
