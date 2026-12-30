// Checks the performance numbers without OpenGL: a frame's phases and parts add up on the
// processor, a part drawn in several passes is added up, a stage begun again inside itself
// counts once, Update timed between frames goes to the next frame, the graphics card's
// timestamps are matched to the stamps in the order they were made (and a wrong count or a
// frame too old is ignored), the summary's frames a second, averages, minimum, maximum and 95th
// percentile, how often frames were shown (start to start), nothing is recorded while
// switched off, PerfScope reports to the active PerfStats, the --benchmark report names the
// biggest cost and says when frames were held back (a driver frame limit), and the F3 screen
// lays out inside the window at the smallest GUI size. Frame Generation's pictures are counted
// next to the frames, the 1% low is the slowest hundredth of the intervals (none across a time
// when nothing moved), and "Limited by" names what holds the frame rate.
#include "Expect.h"
#include "PerfOverlay.h"
#include "PerfStats.h"
#include "Ui/Gui.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace
{
bool same(double a, double b)
{
    return std::fabs(a - b) < 1e-6;
}

// Counts the stamps, as PerfGpu would put queries in the card's stream.
int stamps = 0;
void countStamp(void *)
{
    ++stamps;
}

double ms(double milliseconds)
{
    return milliseconds / 1000.0;
}
} // namespace

int main()
{
    using S = PerfStage;
    // 600 frames of history: too big for the stack (/analyze C6262)
    const auto owned = std::make_unique<PerfStats>();
    PerfStats &perf = *owned;

    // Off: nothing at all.
    expect(perf.beginFrame(1.0) == 0, "switched off, no frame begins");
    perf.begin(S::Scene, 1.0);
    perf.end(S::Scene, 1.1);
    expect(perf.frames().empty(), "switched off, nothing is recorded");

    perf.setEnabled(true);
    perf.setGpuStamp(countStamp, nullptr);

    // Update between frames belongs to the next frame.
    perf.begin(S::Update, 0.0);
    perf.end(S::Update, ms(2));
    expect(!perf.inFrame() && stamps == 0, "Update outside a frame makes no stamps");

    // A frame: Setup 1 ms, Shadows 3 ms with the land in them for 2, Scene 5 ms with the land
    // again for 1, a nested Scene that must not count twice, then Swap 4 ms.
    const double t = 10.0;
    const uint64_t id = perf.beginFrame(t);
    expect(id != 0 && perf.inFrame() && perf.currentId() == id, "a frame begins");
    perf.begin(S::Setup, t);
    perf.end(S::Setup, t + ms(1));
    perf.begin(S::Shadows, t + ms(1));
    perf.begin(S::Land, t + ms(1));
    perf.end(S::Land, t + ms(3));
    perf.end(S::Shadows, t + ms(4));
    perf.begin(S::Scene, t + ms(4));
    perf.begin(S::Scene, t + ms(5)); // inside itself
    perf.begin(S::Land, t + ms(5));
    perf.end(S::Land, t + ms(6));
    perf.end(S::Scene, t + ms(8));
    perf.end(S::Scene, t + ms(9));
    perf.begin(S::Swap, t + ms(9));
    perf.end(S::Swap, t + ms(13));
    perf.endFrame(t + ms(13));

    std::vector<const PerfStats::Frame *> frames = perf.frames();
    expect(frames.size() == 1, "one frame recorded");
    const PerfStats::Frame &f = *frames.front();
    expect(same(f.cpu[static_cast<size_t>(S::Update)], 2.0), "Update goes to the next frame");
    expect(same(f.cpu[static_cast<size_t>(S::Shadows)], 3.0), "Shadows 3 ms");
    expect(same(f.cpu[static_cast<size_t>(S::Scene)], 5.0),
           "a stage begun inside itself counts once");
    expect(same(f.cpu[static_cast<size_t>(S::Land)], 3.0), "a part adds up over the passes");
    expect(same(f.cpuWork, 9.0), "the work is up to the swap, without it");
    expect(same(f.cost(), 9.0) && !f.gpuDone, "the cost is the processor's until the card answers");
    // Setup, Shadows, Land, Land, Scene: a begin and an end each; Swap has no card time.
    expect(stamps == 10, "a stamp at each begin and end of what the card draws");

    // The card's answers, in the order of the stamps (nanoseconds).
    std::vector<uint64_t> gpu = {0,          1'000'000,   // Setup 1 ms
                                 1'000'000,  2'000'000,   // Shadows begins, Land begins
                                 6'000'000,  12'000'000,  // Land 4 ms, Shadows 11 ms
                                 12'000'000, 13'000'000,  // Scene begins, Land begins
                                 14'000'000, 20'000'000}; // Land 1 ms, Scene 8 ms
    perf.gpuResults(id, std::vector<uint64_t>(gpu.begin(), gpu.end() - 1));
    expect(!perf.frames().front()->gpuDone, "a wrong number of answers is ignored");
    perf.gpuResults(id, gpu);
    const PerfStats::Frame &g = *perf.frames().front();
    expect(g.gpuDone && same(g.gpu[static_cast<size_t>(S::Shadows)], 11.0) &&
               same(g.gpu[static_cast<size_t>(S::Land)], 5.0) &&
               same(g.gpu[static_cast<size_t>(S::Scene)], 8.0),
           "the card's times are matched to the stamps");
    expect(same(g.gpuWork, 20.0) && same(g.cost(), 20.0),
           "the card's work is its phases, and the slower side is the cost");

    // Step 10j: a renderer that times the card itself (Vulkan) keeps its
    // marks with PerfMarks, by the same rules, and hands the times over.
    {
        PerfMarks marks;
        expect(marks.begin(S::Shadows) && marks.begin(S::Land) && marks.end(S::Land) &&
                   marks.end(S::Shadows),
               "PerfMarks: a timestamp at each begin and end");
        expect(marks.begin(S::Scene) && !marks.begin(S::Scene) && marks.begin(S::Land) &&
                   marks.end(S::Land) && !marks.end(S::Scene) && marks.end(S::Scene),
               "PerfMarks: a stage begun inside itself is marked once");
        expect(!marks.begin(S::Swap) && !marks.end(S::Swap) && !marks.end(S::Post),
               "PerfMarks: no mark for what the card does not draw, nor for an end alone");
        expect(marks.marks().size() == 8, "PerfMarks: eight marks");
        const std::vector<uint64_t> at = {0,         1'000'000,  // Shadows, Land begin
                                          3'000'000, 4'000'000,  // Land 2 ms, Shadows 4 ms
                                          4'000'000, 5'000'000,  // Scene, Land begin
                                          5'500'000, 9'000'000}; // Land 0.5 ms, Scene 5 ms
        const std::array<double, PerfStats::kStages> times =
            PerfStats::gpuStageTimes(marks.marks(), at);
        expect(same(times[static_cast<size_t>(S::Shadows)], 4.0) &&
                   same(times[static_cast<size_t>(S::Land)], 2.5) &&
                   same(times[static_cast<size_t>(S::Scene)], 5.0),
               "gpuStageTimes: a stage's begin to end, a part added up");
        const auto second = std::make_unique<PerfStats>(); // (big: its history)
        PerfStats &other = *second;
        other.setEnabled(true);
        const uint64_t frame = other.beginFrame(50.0);
        other.endFrame(50.01);
        other.gpuTimes(frame, times);
        const PerfStats::Frame &h = *other.frames().front();
        expect(h.gpuDone && same(h.gpuWork, 9.0) && same(h.gpu[static_cast<size_t>(S::Land)], 2.5),
               "gpuTimes: the frame's card times, its work the phases added up");
        std::array<double, PerfStats::kStages> again{};
        again[static_cast<size_t>(S::Scene)] = 1.0;
        other.gpuTimes(frame, again);
        expect(same(other.frames().front()->gpuWork, 9.0), "gpuTimes: a frame's times come once");
        marks.clear();
        expect(marks.marks().empty() && marks.begin(S::Scene), "PerfMarks: cleared for a frame");
    }

    // More frames for the summary: costs 10, 20, 30 ms, a frame every 0.25 s.
    perf.clear();
    for (int n = 0; n < 3; ++n)
    {
        const double start = 100.0 + 0.25 * n;
        perf.beginFrame(start);
        perf.begin(S::Scene, start);
        perf.end(S::Scene, start + ms(10.0 * (n + 1)));
        perf.endFrame(start + ms(10.0 * (n + 1)));
    }
    PerfStats::Summary s = perf.summary(100.6);
    expect(s.frames == 3 && same(s.fps, 3.0), "three frames in the last second");
    expect(same(s.avgCost, 20.0) && same(s.minCost, 10.0) && same(s.maxCost, 30.0) &&
               same(s.p95Cost, 30.0),
           "average, minimum, maximum and 95th percentile");
    expect(same(s.cpu[static_cast<size_t>(S::Scene)], 20.0), "a stage's average a frame");
    expect(same(s.avgShown, 250.0) && same(s.medianShown, 250.0),
           "shown: from one frame's start to the next's");
    s = perf.summary(101.2, 0.8); // the frames are 1.2, 0.95 and 0.7 s old
    expect(s.frames == 1 && same(s.fps, 2.0), "only the frames inside the time asked for");
    expect(same(s.avgShown, 0.0) && same(s.medianShown, 0.0), "one frame: no interval shown");

    // Fast at first, then held at 60 fps (a driver frame limit): intervals
    // 5, 5, 16.67, 16.67, 16.67 ms; the average is pulled down, the median
    // is what most frames got.
    {
        auto held = std::make_unique<PerfStats>(); // (too big for the stack)
        held->setEnabled(true);
        const double gaps[] = {5.0, 5.0, 1000.0 / 60.0, 1000.0 / 60.0, 1000.0 / 60.0};
        double start = 50.0;
        for (int n = 0; n < 6; ++n)
        {
            if (n > 0)
                start += ms(gaps[n - 1]);
            held->beginFrame(start);
            held->endFrame(start + ms(1.0));
        }
        const PerfStats::Summary h = held->summary(start + 0.1);
        expect(h.frames == 6 && same(h.avgShown, (10.0 + 50.0) / 5.0) &&
                   same(h.medianShown, 1000.0 / 60.0),
               "shown: the average and the median of uneven intervals");
    }

    // 200 frames: 5 ms apart, two of them 50 ms: the slowest hundredth.
    // Frame Generation shows four pictures for each.
    {
        auto run = std::make_unique<PerfStats>();
        run->setEnabled(true);
        double start = 70.0;
        for (int n = 0; n < 201; ++n)
        {
            if (n > 0)
                start += ms(n == 60 || n == 120 ? 50.0 : 5.0);
            run->beginFrame(start);
            run->presented(4);
            run->endFrame(start + ms(2.0));
        }
        PerfStats::Summary l = run->summary(start);
        expect(same(l.low1Fps, 20.0), "1% low: the slowest hundredth of the intervals");
        expect(l.presented == 201 * 4 && same(l.presentedFps, l.fps * 4.0),
               "Frame Generation's pictures are counted next to the frames");
        expect(PerfStats::report(l, {}).find("frame generation: 804 pictures for 201 frames "
                                             "(4.00x)") != std::string::npos,
               "the report says how many pictures were shown");
        expect(same(run->summary(start, 0.1).low1Fps, 0.0), "no 1% low from a few frames");
        // nothing moved for 3 s, then it did again: no interval of 3 s
        run->beginFrame(start + 3.0, false);
        run->endFrame(start + 3.0);
        run->beginFrame(start + 6.0);
        run->endFrame(start + 6.0);
        l = run->summary(start + 6.0);
        expect(same(l.low1Fps, 20.0) && l.avgShown < 6.0 && l.presented == 201 * 4 + 2,
               "the time when nothing moved is no interval, and a frame is one picture");
        run->presented(9); // outside a frame: nothing
        expect(run->summary(start + 6.0).presented == 201 * 4 + 2, "no pictures without a frame");
    }

    // What holds the frame rate.
    {
        PerfStats::Summary l;
        l.frames = l.presented = l.gpuFrames = 60;
        l.avgCpu = 3.0;
        l.avgGpu = l.avgCost = 8.0;
        PerfInfo on;
        on.gpuTimer = true;
        const auto limit = [&](double shown) {
            l.avgShown = l.medianShown = shown;
            return PerfOverlay::limitedBy(l, on);
        };
        expect(limit(0.0).empty(), "limited by: nothing to say before two frames");
        expect(limit(8.3) == "GPU", "limited by: the card, when it takes longest");
        expect(limit(16.67) == "the screen (vsync)", "limited by: the screen");
        on.maxFps = 60;
        expect(limit(16.67) == "Max FPS", "limited by: the cap");
        expect(limit(33.3) == "the screen (vsync)", "limited by: not the cap when far below it");
        on.vsync = false;
        expect(limit(33.3) == "the driver", "limited by: the driver, without vsync");
        l.presented = 240;
        expect(limit(33.3) == "Frame Generation or the driver", "limited by: Frame Generation");
        l.presented = 60;
        l.cpu[static_cast<size_t>(S::Update)] = 9.0; // 12 ms with it
        on.maxFps = 0;
        expect(limit(12.5) == "CPU", "limited by: the processor, Update with it");
        on.gpuTimer = false;
        expect(limit(40.0) == "the driver or the GPU", "limited by: the card may be it, untimed");
        on.moving = false;
        expect(limit(250.0) == "nothing moving", "limited by: nothing asks for frames");
    }

    // A frame long gone is not found any more.
    const uint64_t old = perf.frames().front()->id;
    for (int n = 0; n < PerfStats::kHistory; ++n)
    {
        perf.beginFrame(200.0 + n);
        perf.endFrame(200.0 + n);
    }
    stamps = 0;
    perf.gpuResults(old, {});
    expect(perf.frames().size() == static_cast<size_t>(PerfStats::kHistory),
           "the history keeps its last frames");

    // PerfScope goes through the active PerfStats.
    perf.clear();
    PerfStats::setActive(&perf);
    perf.beginFrame(PerfStats::clock());
    {
        PerfScope scope(S::Interface);
    }
    perf.endFrame(PerfStats::clock());
    expect(perf.frames().size() == 1 &&
               perf.frames().front()->cpu[static_cast<size_t>(S::Interface)] >= 0.0,
           "PerfScope reports to the active PerfStats");
    perf.setEnabled(false);
    {
        PerfScope scope(S::Interface); // does nothing
    }
    PerfStats::setActive(nullptr);
    {
        PerfScope scope(S::Interface); // nothing active: does nothing
    }

    // The --benchmark report.
    PerfStats::Summary r;
    r.frames = 10;
    r.gpuFrames = 10;
    r.avgCost = 8.0;
    r.cpu[static_cast<size_t>(S::Scene)] = 2.0;
    r.gpu[static_cast<size_t>(S::Shadows)] = 5.0;
    const std::string text = PerfStats::report(r, {"about this run"});
    expect(text.find("about this run") == 0, "the report starts with what was measured");
    expect(text.find("1. Shadow maps") != std::string::npos &&
               text.find("graphics card") != std::string::npos,
           "the report names the biggest cost and where it is");
    expect(text.find("could run at 125 fps") != std::string::npos, "8 ms is 125 fps");
    expect(text.find("shown:") == std::string::npos, "no shown line without two frames");
    // Held at 60 fps by a frame limit (the Radeon 860M's Radeon Chill):
    // the cost stays 8 ms, most frames come every 16.67, the report says
    // so. The first frames were not held yet, so the average is shorter.
    r.avgShown = 12.5;
    r.medianShown = 1000.0 / 60.0;
    const std::string held = PerfStats::report(r, {});
    expect(held.find("shown: a frame every 12.50 ms on average (80 fps), median 16.67 ms (60 fps), "
                     "held back") != std::string::npos,
           "the report says when frames are held back, each time with its own fps");
    // A short run (300 frames): the limit began late, so the median is
    // still fast, but the average shows it.
    r.avgShown = 12.2;
    r.medianShown = 9.7;
    expect(PerfStats::report(r, {}).find("held back") != std::string::npos,
           "held back also when only the average is clearly longer");
    r.avgShown = r.medianShown = 8.2;
    expect(PerfStats::report(r, {}).find("held back") == std::string::npos,
           "frames as fast as their cost are not held back");

    // The F3 screen at the smallest GUI (320 x 240 units) stays inside the window.
    perf.setEnabled(true);
    perf.clear();
    for (int n = 0; n < 300; ++n)
    {
        perf.beginFrame(n / 60.0);
        perf.begin(S::Scene, n / 60.0);
        perf.end(S::Scene, n / 60.0 + ms(n % 50));
        perf.endFrame(n / 60.0 + ms(n % 50));
    }
    PerfInfo info;
    info.version = "RollerCoasters test";
    info.renderer = "A graphics card with a very long name that will not fit on one line at all";
    info.glVersion = "4.6";
    SceneSettings settings;
    settings.water = true;
    settings.rain = true;
    info.lines = PerfOverlay::sceneLines(settings);
    expect(info.lines.size() == 3 && info.lines[0] == "Camera: World" &&
               info.lines[1] == settings.graphics.summary() &&
               info.lines[1].rfind("Graphics: ", 0) == 0 &&
               info.lines[1].find("shadows") != std::string::npos,
           "the scene's lines name the camera and Video Settings' preset");
    expect(info.lines[2].rfind("World: ", 0) == 0 &&
               info.lines[2].find(", sea") != std::string::npos &&
               info.lines[2].find(", rain") != std::string::npos,
           "the world's line names the sea and the rain");
    settings.water = false;
    settings.rain = false;
    expect(PerfOverlay::sceneLines(settings)[2].find(", sea") == std::string::npos &&
               PerfOverlay::sceneLines(settings)[2].find(", rain") == std::string::npos,
           "without the sea and the rain, the world's line leaves them out");
    expect(PerfOverlay::sceneLines(settings)[2].find("frozen") == std::string::npos,
           "the world's line says nothing of the time while it runs");
    settings.frozen = true;
    expect(PerfOverlay::sceneLines(settings)[2].find(", time frozen") != std::string::npos,
           "the world's line says when the time is frozen");
    settings.frozen = false;
    info.lines = PerfOverlay::sceneLines(settings);
    expect(PerfOverlay::trackLine(1665, 2977, 48, true) ==
                   "Rails: 1665 samples, adaptive (fixed: 2977)" &&
               PerfOverlay::trackLine(2977, 2977, 48, false) ==
                   "Rails: 2977 samples, fixed 48 a segment" &&
               PerfOverlay::trackLine(0, 0, 48, true).empty(),
           "the rails' line says how they were sampled");
    info.lines.push_back(PerfOverlay::trackLine(1665, 2977, 48, true));
    ui::Gui gui;
    gui.beginFrame(640, 480, 2);
    PerfOverlay::draw(gui, perf, info, 300 / 60.0);
    bool inside = !gui.quads().empty();
    for (const ui::Quad &q : gui.quads())
        inside = inside && q.x0 >= 0 && q.y0 >= 0 && q.x1 <= 640.0f && q.y1 <= 480.0f;
    expect(inside, "the F3 screen draws inside a 320 x 240 unit window");
    ui::Gui brief;
    brief.beginFrame(640, 480, 2);
    PerfOverlay::drawBrief(brief, perf, info, 300 / 60.0);
    bool atLeft = !brief.quads().empty();
    for (const ui::Quad &q : brief.quads())
        atLeft = atLeft && q.x0 >= 0 && q.y0 >= 0 && q.y1 <= 480.0f &&
                 q.x1 <= 2.0f * PerfOverlay::kBriefW + 2.0f;
    expect(atLeft, "the short F3 screen keeps to the left side of that window");
    const std::vector<std::string> left =
        PerfOverlay::leftLines(perf.summary(300 / 60.0, 1.0), info, 640, 480);
    expect(left.size() > 5 && left[1].find("fps") != std::string::npos &&
               left[2].find("Frame cost") == 0,
           "the left column starts with the frame rate and the frame cost");
    info.maxFps = 60;
    expect(PerfOverlay::leftLines(perf.summary(300 / 60.0, 1.0), info, 640, 480)[1].find(
               "(T: 60 max, vsync)") != std::string::npos,
           "the frame rate line says the cap (Max FPS)");
    info.maxFps = 0;

    // the program's memory: read on this system, and shown on the F3 screen
    const PerfStats::Memory memory = PerfStats::memory();
    // (a small test program may have committed less than a megabyte)
    std::printf("memory: working set %.2f MB, committed %.2f MB\n", memory.workingSet,
                memory.committed);
    expect(memory.workingSet > 0.0 && memory.committed > 0.0, "the program's memory is read");
    PerfStats::Memory known;
    known.workingSet = 312.4;
    known.committed = 340.0;
    expect(PerfStats::memoryLine(known) == "Mem: 312 MB (committed 340 MB)", "the memory line");
    expect(PerfStats::memoryLine(PerfStats::Memory()).empty(), "no line when unknown");
    info.memory = PerfStats::memoryLine(known);
    bool shown = false;
    for (const std::string &l :
         PerfOverlay::leftLines(perf.summary(300 / 60.0, 1.0), info, 640, 480))
        shown = shown || l == info.memory;
    expect(shown, "F3 shows the memory");

    // Everything at once, in the smallest window: Frame Generation's
    // pictures, the 1% low, DLSS and both memories, all above the graph
    // and none cut off by it.
    expect(PerfStats::memoryLine(PerfStats::CardMemory{2100.4, 11000.0}) ==
                   "GPU mem: 2100 of 11000 MB" &&
               PerfStats::memoryLine(PerfStats::CardMemory{}).empty(),
           "the card's memory line, none when unknown");
    info.cardMemory = "GPU mem: 2100 of 11000 MB";
    info.picture = "DLSS: 1280x720 -> 1920x1080";
    info.generation = "Warming up";
    info.glVersion.clear(); // (they are Vulkan's)
    const auto has = [&](const std::vector<std::string> &lines, const std::string &start) {
        for (const std::string &l : lines)
            if (l.rfind(start, 0) == 0)
                return true;
        return false;
    };
    PerfStats::Summary full = perf.summary(300 / 60.0, 1.0);
    expect(has(PerfOverlay::leftLines(full, info, 640, 480), "Frame Generation: Warming up"),
           "F3 says what Frame Generation is waiting for");
    full.presentedFps = full.fps * 4.0;
    full.low1Fps = 48.0;
    const std::vector<std::string> all = PerfOverlay::leftLines(full, info, 640, 480);
    expect(has(all, "240 fps shown (4.0x") && has(all, "1% low: 48 fps") &&
               has(all, "Limited by: ") && has(all, info.picture) && has(all, info.cardMemory) &&
               !has(all, "Frame Generation: "),
           "F3 shows the pictures a second, the 1% low, the limit, DLSS and the card's memory");
    expect(all.size() * 9 + 2 <= 240 - 61, "all of the left column fits above the graph");

    std::printf("%s\n", failures == 0 ? "PerfStatsCheck passed" : "PerfStatsCheck FAILED");
    return failures == 0 ? 0 : 1;
}
