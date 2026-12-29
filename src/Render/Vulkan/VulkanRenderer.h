/************************************************************************
     File:        VulkanRenderer.h

     Comment:     Step 2 of the move to Vulkan (docs/adr/0022): the
                  smallest renderer that shows something. It fills a GLFW
                  window with one colour every frame, which already needs
                  most of Vulkan's set-up:

                    instance      the program's connection to Vulkan, with
                                  the validation layer when it is installed
                    surface       the window, as Vulkan sees it
                    device        the chosen card (VulkanProbe::chooseGpu)
                                  and one queue that both draws and shows
                    swapchain     the few pictures the card draws into and
                                  hands to the screen in turn
                    command       what to do this frame, recorded into a
                    buffer        command buffer and submitted to the queue
                    fence and     who waits for whom: the processor for
                    semaphores    the card, the drawing for the screen

                  OpenGL did all of this inside glfwCreateWindow,
                  glfwMakeContextCurrent and glfwSwapBuffers.

                  Step 3, frames in flight: the processor records frame
                  N+1 while the card still draws frame N. Each frame in
                  flight has its own command buffer, fence and "acquired"
                  semaphore (Frame), used again only once its fence says
                  the card is done with them. 1 to 3 at a time
                  (setFramesInFlight); 2 is the usual choice. Timestamps
                  measure how long the card took, and the time the
                  processor spent waiting is counted too, so the preview's
                  title shows where a frame's time goes.

                  Step 4, the interface: an Overlay (VulkanGui) draws over
                  the cleared picture, inside the same rendering. The
                  helpers below (memory types, buffers, one-off commands)
                  are what it needs to put the atlas and vertices on the
                  card; captureNext() reads a frame back for the checks.

                  Step 5, the block world: a depth buffer (made with the
                  swapchain, cleared each frame) so near blocks hide far
                  ones, and several overlays a frame: the terrain
                  (VulkanTerrain), then the interface over it.

                  Step 7, the sun: an overlay may also prepare() work
                  before the frame's rendering begins; VulkanSun draws the
                  two shadow maps there.

*************************************************************************/
#pragma once

#include <volk.h>

#include "PerfStats.h"
#include "VulkanFrameGeneration.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

struct GLFWwindow;

class VulkanRenderer
{
  public:
    // What the renderer ended up with, for the window title and --doctor.
    struct Info
    {
        std::string gpu;         // the card's name
        std::string format;      // the swapchain's pixel format, "B8G8R8A8_UNORM"
        uint32_t images = 0;     // pictures in the swapchain
        uint32_t width = 0;      // their size, in pixels
        uint32_t height = 0;     //
        bool validation = false; // the validation layer is on
        int validationErrors = 0;
        int validationWarnings = 0;
        bool syncValidation = false; // ... and checks the synchronisation too
        int swapchainsMade = 0;      // the first one, then once for each resize
        uint64_t frames = 0;         // frames shown
        int framesInFlight = 0;      // how many the processor may be ahead
        std::string presentMode;     // "FIFO" (vsync), "MAILBOX", "IMMEDIATE"
        // The last frame measured: the card's time on its commands (-1 when
        // the card cannot time them), and the processor's time waiting, for
        // the fence (the card is behind) plus for a free picture (the screen).
        double gpuMs = -1.0;
        // The part of gpuMs before the scene (Overlay::prepare: the shadow
        // maps, the sea's pictures), its own batch that waits for no picture.
        double prepareMs = 0.0;
        int gpuClears = 0; // the extra clears in that frame (Workload)
        double fenceWaitMs = 0.0;
        double acquireWaitMs = 0.0;
        double presentWaitMs = 0.0; // queue lock and vkQueuePresentKHR only
        // step 10j: the stage stamps the last timed frame wrote (timeFrame)
        uint32_t stageStamps = 0;
    };

    static constexpr int kMaxFramesInFlight = 3;
    static constexpr uint32_t kQueriesPerFrame = 4; // timestamps: round prepare(), round the scene
    static constexpr uint32_t kStageStamps = 160;   // step 10j: at most, a timed frame's stages

    VulkanRenderer() = default;
    ~VulkanRenderer();
    VulkanRenderer(const VulkanRenderer &) = delete;
    VulkanRenderer &operator=(const VulkanRenderer &) = delete;

    // Sets Vulkan up for a window made with GLFW_CLIENT_API = GLFW_NO_API
    // (no OpenGL context). volkInitialize() must have succeeded first.
    // False, with a message, if anything is missing; stop() is then done.
    // `validate`: the validation layer (with synchronisation checks) when it
    // is installed. The checks and --doctor want it; playing does not: it
    // checks every call on the processor, which made a frame on the Arch
    // test laptop (vulkan-validation-layers installed) about four times
    // slower than OpenGL's.
    bool start(GLFWwindow *window, std::string &error, bool validate = true);

    // Fills the window with rgba (0..1, as glClearColor) and shows it.
    // Returns false, with a message, only when Vulkan fails for good (the
    // device is lost); a window being resized or minimised is handled here.
    // Made-up work, to see what frames in flight change (the preview's
    // C and G keys, --doctor).
    struct Workload
    {
        // The processor kept busy after the frame's fence and before its
        // commands are recorded: the work that needs this frame's own
        // resources (filling its buffers, recording), which must wait for
        // the card to be done with them. A game's update, which needs none,
        // could run before the wait and overlap the card anyway.
        double recordMs = 0.0;
        // The whole picture cleared this many more times first.
        int extraClears = 0;
    };
    // Something drawn over the cleared picture each frame, between the
    // frame's vkCmdBeginRendering and vkCmdEndRendering (VulkanTerrain,
    // VulkanGui). The rendering has the swapchain's colour and the depth
    // buffer: a pipeline names both formats (colorFormat(), depthFormat()).
    class Overlay
    {
      public:
        // `frame` is the set in flight being recorded, 0 to
        // kMaxFramesInFlight - 1: its fence has been waited for, so
        // whatever this overlay gave that set last time is free again.
        virtual bool isInterface() const
        {
            return false;
        }
        virtual void record(VkCommandBuffer commands, int frame, VkExtent2D extent) = 0;
        // Step 7: work of its own before the frame's rendering begins
        // (VulkanSun draws the shadow maps here, renderings of their own
        // that the scene then reads; step 8a: VulkanSea the scene and the
        // sea into pictures of its own). Called for every overlay, in order,
        // before any record(), with a command buffer of its own: a batch
        // submitted before the frame's, which does not wait for the window's
        // picture to be free. True if it recorded any commands (then the
        // card's time for them is measured: Info::prepareMs).
        virtual bool prepare(VkCommandBuffer commands, int frame)
        {
            (void)commands;
            (void)frame;
            return false;
        }

      protected:
        ~Overlay() = default;
    };
    // The overlays are drawn in the order given (nullptr ones skipped).
    bool drawFrame(const float rgba[4], std::string &error, const Workload &work,
                   const std::vector<Overlay *> &overlays = {});
    bool drawFrame(const float rgba[4], std::string &error)
    {
        return drawFrame(rgba, error, Workload());
    }

    // Step 10j: the card's time on each phase and part of a frame, for F3
    // (PerfStats::gpuTimes), as OpenGL's are timed (PerfGpu). timeFrame(id)
    // before drawFrame() asks for that frame's (PerfStats' frame number; 0:
    // not timed, only the four timestamps above). While it is recorded, the
    // pieces mark their work with timeBegin() and timeEnd() (TimeScope),
    // a timestamp each, by PerfStats' rules (PerfMarks); once the card is
    // done with it (a few frames later), stageTimes() gives the times and
    // the id once. A frame with more marks than kStageStamps gives none.
    void timeFrame(uint64_t id)
    {
        m_timeFrame = id;
    }
    bool canTime() const // the queue writes timestamps
    {
        return m_timestamps != VK_NULL_HANDLE;
    }
    void timeBegin(VkCommandBuffer commands, PerfStage stage);
    void timeEnd(VkCommandBuffer commands, PerfStage stage);
    bool stageTimes(uint64_t &id, std::array<double, PerfStats::kStages> &milliseconds);
    // Marks a stage from here to the end of the scope (no renderer: nothing):
    // on the card, and on the processor the time spent recording it, as a
    // PerfScope round OpenGL's calls times them (F3's CPU column, 10k).
    class TimeScope
    {
      public:
        TimeScope(VulkanRenderer *renderer, VkCommandBuffer commands, PerfStage stage)
            : m_renderer(renderer), m_commands(commands), m_stage(stage),
              m_stats(renderer ? PerfStats::active() : nullptr)
        {
            if (m_stats && !m_stats->enabled())
                m_stats = nullptr;
            if (m_stats)
                m_stats->begin(m_stage, PerfStats::clock());
            if (m_renderer)
                m_renderer->timeBegin(m_commands, m_stage);
        }
        ~TimeScope()
        {
            if (m_renderer)
                m_renderer->timeEnd(m_commands, m_stage);
            if (m_stats)
                m_stats->end(m_stage, PerfStats::clock());
        }
        TimeScope(const TimeScope &) = delete;
        TimeScope &operator=(const TimeScope &) = delete;

      private:
        VulkanRenderer *m_renderer;
        VkCommandBuffer m_commands;
        PerfStage m_stage;
        PerfStats *m_stats; // the processor's side, when F3 counts
    };
    // An overlay that only marks where a stage begins or ends among the
    // others (VulkanScene: the scene drawn into the window, VulkanGame: the
    // interface); marks nothing until it is given the renderer.
    class Mark : public Overlay
    {
      public:
        Mark(PerfStage stage, bool begin) : m_stage(stage), m_begin(begin)
        {
        }
        void setRenderer(VulkanRenderer *renderer)
        {
            m_renderer = renderer;
        }
        void record(VkCommandBuffer commands, int frame, VkExtent2D extent) override
        {
            (void)frame;
            (void)extent;
            if (!m_renderer)
                return;
            // (the processor's side too, as TimeScope)
            PerfStats *const stats = PerfStats::active();
            const bool counted = stats && stats->enabled();
            if (m_begin)
            {
                if (counted)
                    stats->begin(m_stage, PerfStats::clock());
                m_renderer->timeBegin(commands, m_stage);
            }
            else
            {
                m_renderer->timeEnd(commands, m_stage);
                if (counted)
                    stats->end(m_stage, PerfStats::clock());
            }
        }

      private:
        VulkanRenderer *m_renderer = nullptr;
        PerfStage m_stage;
        bool m_begin;
    };

    // Reads the next frame back (the checks compare it with OpenGL's):
    // after that drawFrame, captured() has it as RGBA, row 0 at the top.
    // False when the swapchain's pictures cannot be copied from.
    bool captureNext();
    bool captured(std::vector<unsigned char> &rgba, uint32_t &width, uint32_t &height);

    // What an Overlay needs to make its own objects (after start()).
    VkInstance instance() const
    {
        return m_instance;
    }
    VkPhysicalDevice physicalDevice() const
    {
        return m_gpu;
    }
    VulkanFrameGeneration &generation()
    {
        return m_generation;
    }
    void setGenerationRequested(int extraFrames);
    void setGenerationScene(bool scene)
    {
        m_generationScene = scene;
    }
    // The card's own memory, in megabytes: what this program uses and what
    // the system lets it have now (VK_EXT_memory_budget); false where the
    // driver does not say.
    bool cardMemory(double &used, double &budget) const;
    bool dlssCapable() const
    {
        return m_dlssCapable;
    }
    VkDevice device() const
    {
        return m_device;
    }
    VkFormat colorFormat() const // the swapchain's, which the pipeline draws into
    {
        return m_format;
    }
    VkFormat depthFormat() const // the depth buffer's (chosen with the device)
    {
        return m_depthFormat;
    }
    // Step 10h: whether a format (the depth buffer's, by default) has a
    // stencil beside the depth. Every pipeline drawn in the window names
    // depthFormat() as its stencil's format too when it has
    // (VulkanResources::makePipeline does).
    static bool hasStencil(VkFormat format)
    {
        return format == VK_FORMAT_D32_SFLOAT_S8_UINT || format == VK_FORMAT_D24_UNORM_S8_UINT ||
               format == VK_FORMAT_D16_UNORM_S8_UINT || format == VK_FORMAT_S8_UINT;
    }
    bool hasStencil() const
    {
        return hasStencil(m_depthFormat);
    }
    // The swapchain's size (0 x 0 before it is made): what the next frame
    // is drawn at, for an overlay's own pictures (step 8a, VulkanSea).
    VkExtent2D extent() const
    {
        return m_extent;
    }
    void waitIdle() const;
    // Memory of a type in `typeBits` (from vkGet*MemoryRequirements) with
    // these properties, bound to a new buffer.
    bool makeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties,
                    VkBuffer &buffer, VkDeviceMemory &memory, std::string &error) const;
    // What the card can do with images of this format (optimal tiling):
    // VK_FORMAT_FEATURE_* bits.
    VkFormatFeatureFlags formatFeatures(VkFormat format) const;
    // The queue runs compute shaders too (vkCmdDispatch), as nearly every
    // card's that draws does (step 8b: the wave equation's grid).
    bool queueComputes() const
    {
        return m_queueComputes;
    }
    // Points wider than a pixel are on (VkPhysicalDeviceFeatures::
    // largePoints). Without it a shader may only write a gl_PointSize of 1.
    bool largePoints() const
    {
        return m_largePoints;
    }
    // Step 10l: a vertex shader may write gl_ClipDistance (VkPhysical
    // DeviceFeatures::shaderClipDistance), so a picture can be cut along a
    // plane by the card's clipping instead of a fragment shader's discard.
    bool clipDistance() const
    {
        return m_clipDistance;
    }
    // Ray tracing (docs/adr/0037): the card can build acceleration
    // structures and any shader can shoot rays into them (VK_KHR_ray_query),
    // with buffers read by their address. Asked for whenever it is there;
    // what uses it is a setting of its own (VulkanRays).
    bool rayTracing() const
    {
        return m_rayTracing;
    }
    // ... where the scratch memory of a build may start (a multiple of it)
    VkDeviceSize scratchAlignment() const
    {
        return m_scratchAlignment;
    }
    // Before start(): false draws as on a card without it (the checks).
    void allowRayTracing(bool allow)
    {
        m_allowRays = allow;
    }
    // Skip NGX discovery for automated runs that will never use it.
    void allowDlss(bool allow)
    {
        m_allowDlss = allow;
    }
    // The memory type for an image or buffer; UINT32_MAX if there is none.
    uint32_t memoryType(uint32_t typeBits, VkMemoryPropertyFlags properties) const;
    // Records commands with `fill`, submits them and waits until the card
    // is done: for one-off work such as copying a texture in. On any
    // thread, while drawFrame() draws on the window's.
    bool runNow(const std::function<void(VkCommandBuffer)> &fill, std::string &error);

    // How many frames may be in flight, 1 to kMaxFramesInFlight. Waits for
    // the card to finish everything first.
    void setFramesInFlight(int count);
    // Vsync on: FIFO, a picture for each refresh of the screen. Off:
    // IMMEDIATE (at once, tearing, as OpenGL's glfwSwapInterval(0)) or else
    // MAILBOX (the newest picture at each refresh), when the card offers
    // them. The swapchain is made again. (Step 10k: MAILBOX came first, but
    // on Windows it held the frames to the screen's refresh, ~6 ms a frame
    // on the laptop, so --benchmark was not the card's speed.)
    void setVsync(bool on);
    bool vsync() const
    {
        return m_vsync;
    }

    // The window's size changed (GLFW's framebuffer size callback): the
    // swapchain is made again before the next frame.
    void resized()
    {
        m_resized = true;
    }

    // Lets everything go, newest first. Safe to call twice.
    void stop();

    const Info &info() const
    {
        // (counted by whichever thread's call the layer checked)
        m_info.validationErrors = m_validationErrors;
        m_info.validationWarnings = m_validationWarnings;
        return m_info;
    }

  private:
    bool makeInstance(std::string &error);
    bool chooseDevice(std::string &error);
    bool makeDevice(std::string &error);
    // Makes the swapchain for the window's size now (again after a resize).
    // `skipped` is set when the window has no size (minimised).
    bool makeSwapchain(bool &skipped, std::string &error);
    void dropSwapchain(VkSwapchainKHR keep = VK_NULL_HANDLE);
    bool makeDepth(std::string &error);     // after the swapchain, its size
    VkImageAspectFlags depthAspects() const // the depth's, and the stencil's (step 10h)
    {
        return VK_IMAGE_ASPECT_DEPTH_BIT | (hasStencil() ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u);
    }
    void record(uint32_t image, const float rgba[4], int extraClears,
                const std::vector<Overlay *> &overlays, bool capture);
    void readCapture();                                // after the capturing frame's fence
    void readTimestamps(int frame);                    // the card's time for that frame, once done
    static uint32_t stageQuery(int frame, uint32_t n); // step 10j: frame's stage stamp n

    static VKAPI_ATTR VkBool32 VKAPI_CALL onValidation(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT types,
        const VkDebugUtilsMessengerCallbackDataEXT *data, void *self);

    // What one frame in flight uses; used again only once `done` is signalled.
    struct Frame
    {
        VkCommandBuffer before = VK_NULL_HANDLE;   // Overlay::prepare's: waits for no picture
        VkCommandBuffer commands = VK_NULL_HANDLE; // the scene into the window's picture
        VkSemaphore acquired = VK_NULL_HANDLE;     // signalled when its picture is free
        VkFence done = VK_NULL_HANDLE;             // signalled when the card has finished it
        bool timed = false;                        // its timestamps were written
        bool prepared = false;                     // ... and some overlay's prepare() drew
        int extraClears = 0;                       // the made-up work it was given
        // step 10j: its stage marks (timeFrame), and how many stamps
        uint64_t timedId = 0; // PerfStats' frame number, 0: not timed
        PerfMarks marks;
        uint32_t stamps = 0;
        bool overflow = false; // more marks than kStageStamps: no times
    };

    GLFWwindow *m_window = nullptr;
    mutable Info m_info; // (info() puts the two counts below in)
    std::atomic<int> m_validationErrors{0}, m_validationWarnings{0};
    bool m_validate = true; // start()'s `validate`
    bool m_resized = false;
    bool m_vsync = true;

    // Native NGX and Streamline share the Vulkan device. The last NGX
    // shutdown must follow release of all features, including DLSS-G.
    friend class VulkanDlss;
    void (*m_ngxShutdown)(VkDevice) = nullptr;
    VulkanFrameGeneration m_generation;
    int m_generationRequested = 0;
    bool m_generationScene = false;
    bool m_allowDlss = true;
    bool m_dlssCapable = false;
    bool m_memoryBudget = false; // the driver tells cardMemory()
    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_messenger = VK_NULL_HANDLE;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkPhysicalDevice m_gpu = VK_NULL_HANDLE;
    uint32_t m_queueFamily = 0;
    bool m_queueComputes = false;
    bool m_largePoints = false;
    bool m_clipDistance = false;
    bool m_rayTracing = false, m_allowRays = true;
    VkDeviceSize m_scratchAlignment = 256;
    VkDevice m_device = VK_NULL_HANDLE;
    VkQueue m_queue = VK_NULL_HANDLE;
    // Vulkan lets one thread at a time use a queue: held round each submit,
    // present and wait for the whole device (runNow() may be on another).
    mutable std::mutex m_queueLock;

    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    std::atomic<VkFormat> m_format{VK_FORMAT_UNDEFINED}; // (a world loading on a thread reads it)
    VkExtent2D m_extent{};
    VkFormat m_depthFormat = VK_FORMAT_UNDEFINED;
    VkImage m_depth = VK_NULL_HANDLE; // the depth buffer, made again with the swapchain
    VkDeviceMemory m_depthMemory = VK_NULL_HANDLE;
    VkImageView m_depthView = VK_NULL_HANDLE;
    std::vector<VkImage> m_images;    // owned by the swapchain
    std::vector<VkImageView> m_views; // one for each image: how to read it
    std::vector<VkSemaphore> m_drawn; // signalled when that image is drawn

    VkCommandPool m_pool = VK_NULL_HANDLE;
    Frame m_frames[kMaxFramesInFlight];
    int m_frameCount = 2; // frames in flight
    int m_frame = 0;      // the one recorded next

    // Two timestamps for each frame in flight (start, end), and how many
    // nanoseconds one tick is. No pool when the queue cannot write them.
    VkQueryPool m_timestamps = VK_NULL_HANDLE;
    double m_tickNanoseconds = 0.0;
    // Step 10j: after the frames' four each, kStageStamps for each frame's
    // stages; the frame being recorded asks for times (timeFrame), and the
    // last times read back, waiting for stageTimes().
    uint64_t m_timeFrame = 0;
    bool m_recording = false;
    std::array<double, PerfStats::kStages> m_stageTimes{};
    uint64_t m_stageTimesId = 0;

    // Reading a frame back: the pictures may be copied from (the swapchain
    // was asked for that), the next frame should be, and where it goes.
    bool m_canCapture = false;
    bool m_captureAsked = false;
    VkBuffer m_captureBuffer = VK_NULL_HANDLE;
    VkDeviceMemory m_captureMemory = VK_NULL_HANDLE;
    std::vector<unsigned char> m_captured;
    uint32_t m_capturedWidth = 0, m_capturedHeight = 0;
};
