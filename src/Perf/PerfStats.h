/************************************************************************
     File:        PerfStats.h

     Comment:     Where each frame's time goes, for the performance screen
                  (F3, as a block game's debug screen; PerfOverlay.h) and
                  for --benchmark (AppControl.h).

                  A frame is split into phases that follow one another
                  (Setup, Shadow maps, Ray tracing, Reflection, Scene, Post effects,
                  Overlay, Interface, then Swap, where the driver waits
                  for the screen), and into parts that are drawn in
                  several phases (the land is drawn into the shadow maps,
                  the reflection and the scene): a part's time is added
                  up over the whole frame. Update is the train's step and
                  the timers between frames.

                  Every phase and part is timed on the processor (a steady
                  clock) and, when an OpenGL timer is attached, on the
                  graphics card: a timestamp at each begin and end, read
                  back a few frames later so nothing waits for it
                  (PerfGpu.h). This file has no OpenGL; it gets the
                  timestamps back as numbers (gpuResults), so
                  tests/PerfStatsCheck.cpp checks it on its own.

                  Step 10j: Vulkan times its own command buffers
                  (VulkanRenderer): it keeps its marks with PerfMarks, works
                  the times out with gpuStageTimes(), the same rule, and
                  hands them over with gpuTimes().

                  PerfScope times one phase or part of the frame being
                  drawn, through PerfStats::active(). With no active
                  PerfStats, or one switched off, it does nothing.

*************************************************************************/
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

enum class PerfStage
{
    // between frames
    Update,
    // the phases of a frame, in order
    Setup,
    Shadows,
    Rays, // ADR 0037: putting the rays' scene together, and the light from all round
    Reflection,
    Scene,
    Post,
    Overlay,
    Interface,
    Swap,
    // parts, added up over the phases they are drawn in
    Land,
    Ocean,
    Track,
    Supports,
    Train,
    Water,
    Count
};

class PerfStats
{
  public:
    static constexpr int kStages = static_cast<int>(PerfStage::Count);
    static constexpr int kHistory = 600; // frames kept: the graph, --benchmark's 600 at most

    static const char *name(PerfStage stage);
    static bool isPart(PerfStage stage); // drawn in several phases
    static bool onGpu(PerfStage stage);  // has a time on the graphics card too
    static double clock();               // seconds, a steady clock
    static PerfStats *active();          // the one PerfScope reports to on this thread
    static void setActive(PerfStats *stats);

    struct Frame
    {
        uint64_t id = 0;
        double start = 0.0;                // clock() when it began
        std::array<double, kStages> cpu{}; // milliseconds
        std::array<double, kStages> gpu{}; // milliseconds, once read back
        bool gpuDone = false;              // the graphics card's times came back
        double cpuWork = 0.0;              // ms from the start to the swap
        double gpuWork = 0.0;              // ms, the phases added up
        // Pictures the screen got for it: more than one when Frame
        // Generation put its own between this frame and the last.
        int presented = 1;
        // It follows the frame before it straight away, both drawn while
        // something moved: the time from one start to the next is how often
        // frames come, not how long nothing had to be drawn.
        bool steady = false;
        // The time the frame costs: the processor or the graphics card,
        // whichever took longer, without waiting for the screen.
        double cost() const
        {
            return cpuWork > gpuWork ? cpuWork : gpuWork;
        }
    };

    // Averages over the last frames (at most kHistory, at most `seconds` old).
    struct Summary
    {
        int frames = 0;
        double fps = 0.0;          // frames drawn in the last second
        double presentedFps = 0.0; // pictures shown in it, Frame Generation's too
        int presented = 0;         // pictures shown for the `frames`
        double avgCost = 0.0, minCost = 0.0, maxCost = 0.0, p95Cost = 0.0; // ms
        double avgCpu = 0.0, avgGpu = 0.0;                                 // ms
        std::array<double, kStages> cpu{};                                 // ms per frame
        std::array<double, kStages> gpu{};                                 // ms per frame
        int gpuFrames = 0; // frames whose graphics card times came back
        // From one frame's start to the next's: how often a frame was really
        // shown (ms), with every wait in it. Longer than the cost when
        // something else holds the frames back: vsync, or a frame limit
        // in the driver (the Radeon 860M's Radeon Chill held Vulkan at
        // 60 fps); the frame then waits in Swap / wait.
        double avgShown = 0.0, medianShown = 0.0;
        // The frame rate over the slowest hundredth of those times (1% low):
        // what a stutter feels like, which the average hides. 0 with fewer
        // than kLowIntervals of them, when one slow frame would be it all.
        double low1Fps = 0.0;
        // The frames came clearly later than their work was done: the
        // screen, a frame limit or the driver held them back.
        bool heldBack() const;
        // The processor's ms a frame, with Update (between the frames)
        double processor() const
        {
            return avgCpu + cpu[static_cast<size_t>(PerfStage::Update)];
        }
    };
    static constexpr int kLowIntervals = 100;

    // Off: begin() and end() do nothing, and no frame is recorded.
    void setEnabled(bool on);
    bool enabled() const
    {
        return m_enabled;
    }

    // A function that puts a timestamp into the graphics card's command
    // stream (PerfGpu::stamp); nullptr for processor times only.
    void setGpuStamp(void (*stamp)(void *), void *data);

    // A frame: begin it before drawing, end it after the swap. Its number
    // is what gpuResults() is given back. `moving`: frames are drawn one
    // after another (Frame::steady), not only when something changed.
    uint64_t beginFrame(double now, bool moving = true);
    void endFrame(double now);
    bool inFrame() const
    {
        return m_inFrame;
    }
    uint64_t currentId() const // the frame being drawn, 0 outside one
    {
        return m_inFrame && m_current ? m_current->frame.id : 0;
    }

    // Frame Generation: the pictures the screen got since it was last asked,
    // counted for the frame being drawn.
    void presented(int pictures);

    // A phase or part starts or ends (now from clock()). Outside a frame
    // (Update) the time goes to the next frame. A stage begun again before
    // it ended is counted once.
    void begin(PerfStage stage, double now);
    void end(PerfStage stage, double now);

    // The graphics card's timestamps (nanoseconds) for frame `id`, one for
    // each stamp the frame made, in order. Too old a frame is ignored.
    void gpuResults(uint64_t id, const std::vector<uint64_t> &nanoseconds);

    // A stage's begin or end, in the order the frame's timestamps were made.
    struct Mark
    {
        int stage;
        bool begin;
    };
    // The card's milliseconds for each stage, from one timestamp
    // (nanoseconds) for each mark: from a stage's begin to its end, added
    // up over the frame (a part drawn in several phases). An end before
    // its begin's time, or with no begin, adds nothing.
    static std::array<double, kStages> gpuStageTimes(const std::vector<Mark> &marks,
                                                     const std::vector<uint64_t> &nanoseconds);
    // Step 10j: frame `id`'s card times, worked out by the renderer itself
    // (Vulkan: VulkanRenderer::stageTimes). Too old a frame, or one that
    // has its times already, is ignored.
    void gpuTimes(uint64_t id, const std::array<double, kStages> &milliseconds);

    // The recorded frames, oldest first.
    std::vector<const Frame *> frames() const;
    Summary summary(double now, double seconds = 1e9) const;
    void clear();

    // Text for --benchmark: the averages, the phases and parts with both
    // times, and the five biggest costs. `about` lines go at the top.
    static std::string report(const Summary &s, const std::vector<std::string> &about);

    // The program's memory, in megabytes, or -1 where it cannot be read.
    // workingSet: what the Task Manager shows (in RAM now); committed: all
    // the program has asked for (Windows' private bytes). On Linux both
    // are the resident size.
    struct Memory
    {
        double workingSet = -1.0;
        double committed = -1.0;
    };
    static Memory memory();
    // "Mem: 312 MB (committed 340 MB)", or "" when unknown.
    static std::string memoryLine(const Memory &m);
    // The graphics card's memory: what the program uses of what the system
    // lets it have, in megabytes (VulkanRenderer::cardMemory), or -1.
    struct CardMemory
    {
        double used = -1.0;
        double budget = -1.0;
    };
    // "GPU mem: 2100 of 11000 MB", or "" when unknown.
    static std::string memoryLine(const CardMemory &m);

  private:
    struct Record
    {
        Frame frame;
        std::vector<Mark> marks; // the order the stamps were made in
    };
    Record *find(uint64_t id);

    bool m_enabled = false;
    void (*m_stamp)(void *) = nullptr;
    void *m_stampData = nullptr;
    std::array<Record, kHistory> m_ring{};
    int m_count = 0; // records in use
    int m_next = 0;  // where the next frame goes
    uint64_t m_nextId = 1;
    bool m_inFrame = false;
    bool m_wasMoving = false; // the frame before was drawn while something moved
    Record *m_current = nullptr;
    std::array<int, kStages> m_depth{};
    std::array<double, kStages> m_began{};
    std::array<double, kStages> m_between{}; // ms timed outside a frame
};

// Step 10j: the marks of a frame timed outside PerfStats (Vulkan records
// its timestamps into command buffers itself), with PerfStats' rules: a
// stage begun again before it ended is counted once (no timestamp then),
// and only stages with a time on the card are marked. gpuStageTimes()
// turns the marks and their timestamps into times.
class PerfMarks
{
  public:
    void clear();
    // True when a timestamp is to be written now for this begin or end.
    bool begin(PerfStage stage);
    bool end(PerfStage stage);
    const std::vector<PerfStats::Mark> &marks() const
    {
        return m_marks;
    }

  private:
    std::vector<PerfStats::Mark> m_marks;
    std::array<int, PerfStats::kStages> m_depth{};
};

// Times one phase or part of a frame, while it is in scope.
class PerfScope
{
  public:
    explicit PerfScope(PerfStage stage) : m_stage(stage), m_stats(PerfStats::active())
    {
        if (m_stats && m_stats->enabled())
            m_stats->begin(m_stage, PerfStats::clock());
        else
            m_stats = nullptr;
    }
    ~PerfScope()
    {
        if (m_stats)
            m_stats->end(m_stage, PerfStats::clock());
    }
    PerfScope(const PerfScope &) = delete;
    PerfScope &operator=(const PerfScope &) = delete;

  private:
    PerfStage m_stage;
    PerfStats *m_stats;
};
