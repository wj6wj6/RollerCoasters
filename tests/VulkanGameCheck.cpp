// Vulkan migration step 10f: the game's own window drawn with Vulkan (VulkanGame), the way
// TrainWindow and TrainView use it (TrainViewVulkan.cpp), on a window made with GLFW_NO_API.
// TrainView itself is Windows code, so this check drives the same calls without it:
// * the title: no world, the clear colour and the interface over it;
// * Play: the flat island entered (the level editor's island, Scenery off), a small loop of
//   track given, the loading screen drawn until the world is built;
// * Lighting off (Basic): the island, the track and the train; the same without the train;
//   ADR 0032: with Water on, the flat sea and the sea floor under it (ClassicFrame::seaWanted);
// * Lighting on with TrainView's sun frame (fillLightingFrame: the casters' box, the train for
//   the headlight, the materials), Water, Bloom and SSAO on: drawn through the sea's pictures;
//   then the sun alone (Water, Bloom, SSAO off): through the sea's pictures still (the sky and
//   the tone map always run, ADR 0032), without the sea;
// * step 10g, Edit on: the control points with the ride (ControlPointShape::parts) and the
//   selected one's handles in the interface (EditOverlay, Gui::shapes), over everything;
// * the Scenery switch while playing: straight to the other island and back, each a new
//   world (VulkanGame::worldGeneration, which TrainView gives the track again); the flat
//   island's blocks kept for the Chase camera (VulkanScene::solidAt);
// * step 10i, a texture pack chosen while playing (VulkanScene::setTexturePack, as TrainView
//   gives it): every piece's pictures again, the sea floor's too; then none again; a new
//   world started with a pack (VulkanGame::enterWorld) has it;
// * the world loaded on a thread of its own (VulkanGame::loadWorld, as TrainView plays every
//   world): the loading screen drawn meanwhile, its bar only ever going on; then the same
//   picture as the world loaded step by step, and the first frame of it makes no pipeline and
//   no picture of its own (they were what held up the window after Play Selected World); the
//   scenery the same way, and left while it still loads;
// * Quit to Title lets the world go.
// Each picture is read back (VulkanGame::captureNext, as --screenshot does) and checked to
// differ from the others where it should, and the validation layer finds no mistakes.
// --require fails the run when no Vulkan card or window is there (tests/linux), else it is
// skipped; --require-validation wants the layer; --save <prefix> writes the pictures as PPM.
#include "ControlPointShape.h"
#include "EditOverlay.h"
#include "LandWorld.h"
#include "Materials.h"
#include "MatrixMath.h"
#include "PerfStats.h"
#include "PictureCheck.h"
#include "ReefFish.h"
#include "SunLight.h"
#include "TestPack.h"
#include "TestTrack.h"
#include "Track.H"
#include "TrainModel.h"
#include "TransformGizmo.h"
#include "Ui/Gui.h"
#include "VulkanGame.h"
#include "VulkanResources.h"
#include "RenderPlan.h"
#include "VulkanProbe.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <filesystem>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480;
const TrackSplineType kSpline = TRACK_SPLINE_BSPLINE;
const int kSelected = 1; // the control point selected with Edit on (step 10g)
const float kDirt[4] = {0.35f, 0.25f, 0.17f, 1.0f};   // the title's clear colour
const float kBasicBlue[4] = {0.0f, 0.0f, 0.3f, 1.0f}; // TrainView's clear with Lighting off
// TrainView's frame: the camera beside the train, looking at it, and Lighting off.
VulkanScene::Frame worldFrame(const CTrack &track, const std::vector<TrainModel::Part> &train)
{
    std::vector<float> at;
    TrainModel::vehiclePositions(track, kSpline, at);
    const float centre[3] = {at[3], at[4] - 4.0f, at[5]};
    VulkanScene::Frame frame;
    frame.eye[0] = centre[0] * 1.6f + 6.0f;
    frame.eye[1] = centre[1] + 22.0f;
    frame.eye[2] = (centre[2] + 10.0f) * 1.6f - 10.0f;
    for (int k = 0; k < 3; ++k)
        frame.look[k] = centre[k] - frame.eye[k];
    const float up[3] = {0.0f, 1.0f, 0.0f};
    perspective(60.0f, static_cast<float>(kWidth) / kHeight, 0.5f, 2000.0f, frame.projection);
    lookAt(frame.eye, centre, up, frame.view);
    frame.pixelWidth = kWidth;
    frame.pixelHeight = kHeight;
    frame.hour = 10.0f;
    frame.seconds = 3.0f;
    frame.sun = false;
    frame.water = false;
    frame.bloom = false;
    frame.ssao = false;
    frame.track = &track;
    frame.train = &train;
    frame.trestles = false; // the flat island has none
    return frame;
}

// The sun's frame as TrainView::fillLightingFrame() fills it on the flat island.
LightingFrame sunFrame(const CTrack &track, const VulkanScene::Frame &frame,
                       const Materials::Table &materials)
{
    LightingFrame sun;
    sun.timeOfDay = frame.hour;
    sun.time = frame.seconds;
    sun.materials = &materials;
    sun.materialReflections = static_cast<int>(Materials::Reflections::Screen);
    const float lo[3] = {-102.0f, 0.0f, -102.0f}, hi[3] = {102.0f, 24.0f, 102.0f};
    for (int k = 0; k < 3; ++k)
    {
        sun.casterMin[k] = lo[k];
        sun.casterMax[k] = hi[k];
    }
    sun.staticSceneKey = 11;
    sun.hasTrain =
        TrainModel::shadowSphere(track, kSpline, sun.trainCenter, sun.trainRadius, sun.trainKey) &&
        TrainModel::pose(track, kSpline, sun.trainPosition, sun.trainForward, sun.trainUp);
    return sun;
}

// The interface: the title's buttons, or the loading screen's bar.
void layOut(ui::Gui &gui, bool title)
{
    gui.beginFrame(kWidth, kHeight); // (in the interface's pixels, gui.width() wide)
    const int middle = gui.width() / 2;
    if (title)
    {
        gui.text(middle, 30, "ROLLERCOASTERS", ui::kWhite, ui::Align::Center);
        gui.button({middle - 100, 100, 200, 20}, "Play");
        gui.button({middle - 100, 124, 200, 20}, "Quit");
    }
    else
    {
        gui.text(middle, gui.height() / 2 - 20, "Building terrain", ui::kWhite, ui::Align::Center);
        gui.fill({middle - 100, gui.height() / 2, 200, 4}, ui::kGrey);
    }
}

bool shoot(VulkanGame &game, const float clear[4], const VulkanScene::Frame *world,
           const ui::Gui &gui, std::vector<unsigned char> &rgba, std::string &error)
{
    game.captureNext();
    if (!game.draw(clear, world, gui, error))
        return false;
    uint32_t width = 0, height = 0;
    if (!game.captured(rgba, width, height))
    {
        error = "the frame was not read back";
        return false;
    }
    if (width != static_cast<uint32_t>(kWidth) || height != static_cast<uint32_t>(kHeight))
    {
        error = "the frame read back is " + std::to_string(width) + "x" + std::to_string(height);
        return false;
    }
    return true;
}

// Pixels that differ by more than 8 in any of red, green, blue.
int differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b)
{
    if (a.size() != b.size())
        return -1;
    int count = 0;
    for (size_t i = 0; i < a.size(); i += 4)
        for (size_t c = 0; c < 3; ++c)
            if (std::abs(static_cast<int>(a[i + c]) - b[i + c]) > 8)
            {
                ++count;
                break;
            }
    return count;
}

// Pixels that are not the clear colour (to within 3).
int unlike(const std::vector<unsigned char> &rgba, const float clear[4])
{
    int count = 0;
    for (size_t i = 0; i < rgba.size(); i += 4)
        for (size_t c = 0; c < 3; ++c)
            if (std::abs(static_cast<int>(rgba[i + c]) -
                         static_cast<int>(clear[c] * 255.0f + 0.5f)) > 3)
            {
                ++count;
                break;
            }
    return count;
}

// Draws loading screens until the world is built (or a minute has gone).
bool buildWorld(VulkanGame &game, VulkanScene &scene, const VulkanScene::Frame &frame,
                std::string &error)
{
    ui::Gui loading;
    layOut(loading, false);
    const auto start = std::chrono::steady_clock::now();
    while (!scene.build(frame))
    {
        if (!game.draw(kDirt, nullptr, loading, error))
            return false;
        glfwPollEvents();
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(60))
        {
            error = "the world was not built within a minute: " + scene.buildStatus();
            return false;
        }
    }
    return true;
}

// What the driver takes long over, counted: pipelines (their shaders are
// compiled) and pictures. volk's pointers are swapped for these, once the
// renderer has started.
std::atomic<int> madePipelines{0}, madeImages{0};
PFN_vkCreateGraphicsPipelines realGraphicsPipelines = nullptr;
PFN_vkCreateComputePipelines realComputePipelines = nullptr;
PFN_vkCreateImage realCreateImage = nullptr;

VKAPI_ATTR VkResult VKAPI_CALL countGraphics(VkDevice device, VkPipelineCache cache, uint32_t count,
                                             const VkGraphicsPipelineCreateInfo *infos,
                                             const VkAllocationCallbacks *allocator,
                                             VkPipeline *pipelines)
{
    ++madePipelines;
    return realGraphicsPipelines(device, cache, count, infos, allocator, pipelines);
}

VKAPI_ATTR VkResult VKAPI_CALL countCompute(VkDevice device, VkPipelineCache cache, uint32_t count,
                                            const VkComputePipelineCreateInfo *infos,
                                            const VkAllocationCallbacks *allocator,
                                            VkPipeline *pipelines)
{
    ++madePipelines;
    return realComputePipelines(device, cache, count, infos, allocator, pipelines);
}

VKAPI_ATTR VkResult VKAPI_CALL countImage(VkDevice device, const VkImageCreateInfo *info,
                                          const VkAllocationCallbacks *allocator, VkImage *image)
{
    ++madeImages;
    return realCreateImage(device, info, allocator, image);
}

void countCreations()
{
    realGraphicsPipelines = vkCreateGraphicsPipelines;
    realComputePipelines = vkCreateComputePipelines;
    realCreateImage = vkCreateImage;
    vkCreateGraphicsPipelines = countGraphics;
    vkCreateComputePipelines = countCompute;
    vkCreateImage = countImage;
}

// Read actual GPU velocities. A still camera removes camera motion as an
// explanation for a moving pixel. Compare half-float magnitudes directly.
int movingPixels(VulkanGame &game, std::string &error)
{
    auto &renderer = game.renderer();
    const auto &sea = game.world()->sea();
    const auto image = sea.motionImage();
    const auto extent = sea.sceneExtent();
    if (!image)
        return -1;
    const size_t pixels = static_cast<size_t>(extent.width) * extent.height;
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    if (!renderer.makeBuffer(pixels * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             buffer, memory, error))
        return -1;
    const auto copy = [&](VkCommandBuffer cmd) {
        using VulkanResources::imageBarrier;
        constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        constexpr auto src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        constexpr auto all = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        constexpr auto transfer = VK_PIPELINE_STAGE_2_COPY_BIT;
        constexpr auto access = VK_ACCESS_2_TRANSFER_READ_BIT;
        imageBarrier(cmd, image, 1, read, src, all, VK_ACCESS_2_MEMORY_WRITE_BIT, transfer, access);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {extent.width, extent.height, 1};
        vkCmdCopyImageToBuffer(cmd, image, src, buffer, 1, &region);
        imageBarrier(cmd, image, 1, src, read, transfer, access, all, VK_ACCESS_2_MEMORY_READ_BIT);
        VkMemoryBarrier2 host{};
        host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        host.srcStageMask = transfer;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo dep{};
        dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &host;
        vkCmdPipelineBarrier2(cmd, &dep);
    };
    void *data = nullptr;
    int count = -1;
    if (renderer.runNow(copy, error) &&
        vkMapMemory(renderer.device(), memory, 0, VK_WHOLE_SIZE, 0, &data) == VK_SUCCESS)
    {
        count = 0;
        const auto *xy = static_cast<const uint16_t *>(data);
        for (size_t i = 0; i < pixels; ++i)
        {
            const int speed = (std::max)(xy[i * 2] & 0x7fff, xy[i * 2 + 1] & 0x7fff);
            if (speed >= 0x7c00) // NaN or infinity
            {
                count = -1;
                break;
            }
            if (speed >= 0x3000) // 1/8 of an input pixel
                ++count;
        }
        vkUnmapMemory(renderer.device(), memory);
    }
    VulkanResources::destroyBuffer(renderer.device(), buffer, memory);
    return count;
}

// Plays `world` as TrainView does: loaded on a thread of its own, the
// loading screen drawn until it is there. Then its first frame, into `rgba`,
// which is to find everything made.
bool loadAndShoot(VulkanGame &game, const char *name, bool flat, const VulkanScene::Frame &world,
                  const float clear[4], std::vector<unsigned char> &rgba, std::string &error)
{
    using Clock = std::chrono::steady_clock;
    VulkanScene::Order order;
    order.setup.flat = flat;
    order.setup.keepWorld = flat; // (the scenery's blocks are let go of once loaded)
    order.track = *world.track;
    order.spline = kSpline;
    order.frame = world;
    order.frame.track = nullptr; // (none of its pointers is followed)
    order.frame.train = nullptr;
    order.frame.lighting = nullptr;
    order.window = game.renderer().extent();
    const Clock::time_point start = Clock::now();
    const int pipelines = madePipelines;
    game.loadWorld(order);
    expect(game.inWorld() && game.hasWorld(flat) && !game.hasWorld(!flat) && !game.world(),
           "a world that loads is entered, but not given yet");
    int frames = 0;
    float done = 0.0f;
    bool onward = true, named = true;
    double longest = 0.0;
    Clock::time_point last = start;
    while (game.worldLoading())
    {
        const float now = game.loadProgress();
        onward = onward && now >= done && now <= 1.0f;
        done = now;
        named = named && game.loadStage()[0] != '\0';
        ui::Gui loading;
        layOut(loading, false);
        if (!game.draw(kDirt, nullptr, loading, error))
            return false;
        glfwPollEvents();
        ++frames;
        const Clock::time_point drawn = Clock::now();
        longest =
            (std::max)(longest, std::chrono::duration<double, std::milli>(drawn - last).count());
        last = drawn;
        if (drawn - start > std::chrono::seconds(120))
        {
            error = "the world was not loaded within two minutes";
            return false;
        }
    }
    const double total = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    VulkanScene *const scene = game.world();
    if (!scene)
    {
        error = game.worldError();
        return false;
    }
    const int loaded = madePipelines, pictures = madeImages;
    std::printf("%s, loaded in %.0f ms on its thread: %d loading frames meanwhile, the longest "
                "%.0f ms; %d pipelines\n",
                name, total, frames, longest, loaded - pipelines);
    expect(frames >= 5 && loaded - pipelines > 20,
           "the loading screen is drawn while the pipelines are made");
    expect(onward && named, "its bar only goes on, and it says what it does");
    expect(scene->build(world) && scene->islandProgress() >= 1.0f, "nothing is left to build");
    ui::Gui empty;
    empty.beginFrame(kWidth, kHeight);
    if (!shoot(game, clear, &world, empty, rgba, error))
        return false;
    std::printf("... its first frame made %d pipelines and %d pictures\n", madePipelines - loaded,
                madeImages - pictures);
    expect(madePipelines == loaded && madeImages == pictures,
           "the first frame of the world makes no pipeline and no picture");
    return true;
}

// Step 10j: F3's card times for a few frames of `world`, asked for as
// TrainView asks (timeFrame before each, stageTimes after); the last that
// came back, false when none did.
// (numbered from `first`: an earlier call's last frames still come back)
bool timeFrames(VulkanGame &game, const float clear[4], const VulkanScene::Frame &world,
                uint64_t first, std::array<double, PerfStats::kStages> &times, std::string &error)
{
    VulkanRenderer &renderer = game.renderer();
    // (an interface with something in it: an empty one draws nothing, and
    // a fast card stamps both ends of it in the same tick)
    ui::Gui menu;
    layOut(menu, true);
    bool got = false;
    for (uint64_t id = first; id < first + 3 * VulkanRenderer::kMaxFramesInFlight; ++id)
    {
        renderer.timeFrame(id);
        if (!game.draw(clear, &world, menu, error))
            return false;
        uint64_t back = 0;
        std::array<double, PerfStats::kStages> came{};
        if (renderer.stageTimes(back, came))
        {
            expect(back <= id, "the times come back with their frame's number");
            if (back >= first) // (this call's)
            {
                times = came;
                got = true;
            }
        }
    }
    renderer.timeFrame(0);
    return got;
}

// Step 10k: F3's processor times for one frame of `world`, with a
// PerfStats active as TrainWindow makes it (the pieces time themselves
// as they record, the waits go to Swap / wait).
bool cpuTimes(VulkanGame &game, const float clear[4], const VulkanScene::Frame &world,
              std::array<double, PerfStats::kStages> &cpu, double &work, std::string &error)
{
    const auto stats = std::make_unique<PerfStats>();
    PerfStats *const before = PerfStats::active();
    PerfStats::setActive(stats.get());
    stats->setEnabled(true);
    ui::Gui menu;
    layOut(menu, true);
    stats->beginFrame(PerfStats::clock());
    const bool drew = game.draw(clear, &world, menu, error);
    stats->endFrame(PerfStats::clock());
    PerfStats::setActive(before);
    const std::vector<const PerfStats::Frame *> frames = stats->frames();
    if (!drew || frames.empty())
        return false;
    cpu = frames.back()->cpu;
    work = frames.back()->cpuWork;
    return true;
}

void printTimes(const char *what, const std::array<double, PerfStats::kStages> &times,
                uint32_t stamps)
{
    std::printf("%s (%u stamps):", what, stamps);
    for (int stage = 0; stage < PerfStats::kStages; ++stage)
        if (times[static_cast<size_t>(stage)] > 0.0)
            std::printf(" %s %.3f", PerfStats::name(static_cast<PerfStage>(stage)),
                        times[static_cast<size_t>(stage)]);
    std::printf("\n");
}

struct Pictures
{
    std::vector<unsigned char> title, loading, loaded, basic, classicDry, classicSea, noTrain,
        hidden, pointsOnly, post, edit, sun, again, packed, unpacked;
    float gizmo[2] = {}; // where the selected point's handles are centred, in pixels
};

bool run(GLFWwindow *window, const std::shared_ptr<const TexturePack::Pack> &pack, Pictures &shots,
         VulkanRenderer::Info &info, std::string &error)
{
    VulkanGame game;
    if (!game.start(window, error))
        return false;
    bool ok = false;
    do
    {
        // The title: no world yet.
        ui::Gui title, none;
        layOut(title, true);
        none.beginFrame(kWidth, kHeight);
        if (!shoot(game, kDirt, nullptr, title, shots.title, error))
            break;
        expect(!game.inWorld(), "the title has no world");

        // Play on the flat island, the track given as TrainView gives it.
        const CTrack track = loopTrack();
        std::vector<TrainModel::Part> train, noTrain;
        TrainModel::parts(track, kSpline, 3.0f, train);
        VulkanScene *const played = game.enterWorld(true);
        expect(played && game.inWorld() && game.worldError().empty(), "the flat island started");
        if (!played)
        {
            error = game.worldError();
            break;
        }
        VulkanScene &scene = *played;
        const uint64_t first = game.worldGeneration();
        expect(game.enterWorld(true) == &scene && game.worldGeneration() == first,
               "the same island is kept from frame to frame");
        scene.setTrack(track, kSpline);
        ui::Gui loading;
        layOut(loading, false);
        if (!shoot(game, kDirt, nullptr, loading, shots.loading, error))
            break;
        VulkanScene::Frame frame = worldFrame(track, train);
        if (!buildWorld(game, scene, frame, error))
            break;
        expect(scene.islandProgress() >= 1.0f, "the island was built");
        // the Chase camera's question (TrainView::chaseBlocked): the grass
        // under the loop is solid, the air over it is not
        bool ground = false;
        for (float y = -8.0f; y <= 8.0f && !ground; y += 0.5f)
            ground = scene.solidAt(10.0f, y, -10.0f);
        expect(ground && !scene.solidAt(10.0f, 40.0f, -10.0f),
               "the island's blocks are kept for the Chase camera");
        expect(!scene.trestles().uploaded() && !scene.movers().uploaded(),
               "the flat island has no trestles and nothing that moves");

        // Lighting off: the island, the track and the train, straight into the window.
        if (!shoot(game, kBasicBlue, &frame, none, shots.basic, error))
            break;
        expect(!scene.post() && scene.rideShown(), "Lighting off: no post, the ride shown");
        expect(scene.ride().classicSeaDraws() == 0, "Lighting off, Water off: no flat sea");
        // ADR 0032: Water on with Lighting off, the flat sea over the sea
        // floor, from above the island's south edge out over the sea (dry
        // first, from the same place)
        VulkanScene::Frame dry = frame;
        {
            const float eye[3] = {20.0f, 40.0f, 150.0f}, out[3] = {30.0f, 0.0f, 400.0f},
                        up[3] = {0.0f, 1.0f, 0.0f};
            for (int k = 0; k < 3; ++k)
            {
                dry.eye[k] = eye[k];
                dry.look[k] = out[k] - eye[k];
            }
            lookAt(dry.eye, out, up, dry.view);
        }
        if (!shoot(game, kBasicBlue, &dry, none, shots.classicDry, error))
            break;
        VulkanScene::Frame wet = dry;
        wet.water = true;
        if (!buildWorld(game, scene, wet, error)) // (the sea floor, now the sea is shown)
            break;
        if (!shoot(game, kBasicBlue, &wet, none, shots.classicSea, error))
            break;
        expect(!scene.post() && scene.ride().classicSeaDraws() == 1 && scene.seaFloor().uploaded(),
               "Lighting off, Water on: the flat sea and the sea floor, no post");
        VulkanScene::Frame bare = frame;
        bare.train = &noTrain;
        if (!shoot(game, kBasicBlue, &bare, none, shots.noTrain, error))
            break;
        // the ride hidden; then the same with the control points (step 10g):
        // the points without the track and the train
        std::vector<TrainModel::Part> shown;
        ControlPointShape::parts(track, kSelected, shown);
        VulkanScene::Frame hidden = frame;
        hidden.showRide = false;
        if (!shoot(game, kBasicBlue, &hidden, none, shots.hidden, error))
            break;
        hidden.points = &shown;
        if (!shoot(game, kBasicBlue, &hidden, none, shots.pointsOnly, error))
            break;

        // Lighting on, as TrainView fills it, with the sea and the post effects.
        const Materials::Table materials;
        VulkanScene::Frame lit = frame;
        const LightingFrame sun = sunFrame(track, lit, materials);
        lit.sun = true;
        lit.water = lit.bloom = lit.ssao = true;
        lit.lighting = &sun;
        lit.materials = &materials;
        if (!buildWorld(game, scene, lit, error)) // (the sea floor, now the sea is shown)
            break;
        float sky[4] = {0.5f, 0.7f, 0.9f, 1.0f};
        for (int i = 0; i < 3; ++i) // the shadow maps and the sea's pictures settle
            if (!shoot(game, sky, &lit, none, shots.post, error))
                break;
        if (!error.empty())
            break;
        expect(scene.post() && scene.seaShown(), "Lighting, Water, Bloom, SSAO: through the sea");

        // Cycle at runtime, including changing the input size and returning to
        // native scale. The test must also run without the optional SDK.
        VulkanScene::Frame temporal = lit;
        temporal.renderScale = 70;
        for (int mode : {2, 1, 0})
        {
            temporal.dlss = mode;
            std::vector<unsigned char> pixels;
            for (int i = 0; i < 4 && error.empty(); ++i)
                shoot(game, sky, &temporal, none, pixels, error);
            if (!error.empty())
                break;
            const auto size = scene.sea().sceneExtent();
            const auto &status = scene.sea().dlssStatus();
            const bool fallback = status.find("Fallback:") == 0;
            expect(mode ? !status.empty() : status.empty(), "DLSS reports evaluation or fallback");
            if (mode && game.renderer().dlssCapable())
                expect(!fallback, "capable RTX adapter evaluates DLSS");
            if (!mode || fallback)
                expect(size.width == static_cast<uint32_t>(RenderPlan::renderSize(kWidth, 70)),
                       "unavailable DLSS or Off uses saved Render Scale");
            else
                expect(mode == 1 ? size.width == kWidth : size.width < kWidth,
                       "DLAA renders at native size and Quality below native");
        }
        if (!error.empty())
            break;
        // Step 10k: the processor's side of F3, timed as the pieces record
        {
            std::array<double, PerfStats::kStages> cpu{};
            double work = 0.0;
            const bool counted = cpuTimes(game, sky, lit, cpu, work, error);
            if (!error.empty())
                break;
            printTimes("F3 processor", cpu, 0);
            auto at = [&cpu](PerfStage stage) { return cpu[static_cast<size_t>(stage)]; };
            expect(counted && at(PerfStage::Shadows) > 0.0 && at(PerfStage::Reflection) > 0.0 &&
                       at(PerfStage::Scene) > 0.0 && at(PerfStage::Post) > 0.0 &&
                       at(PerfStage::Setup) > 0.0 && at(PerfStage::Interface) > 0.0 &&
                       at(PerfStage::Land) > 0.0 && at(PerfStage::Train) > 0.0,
                   "F3's processor times: each phase and part as it is recorded");
            expect(at(PerfStage::Swap) > 0.0 && work > 0.0,
                   "the waits for the card and the screen are Swap / wait, not work");
        }

        // Step 10j: F3's card times, each phase and part as OpenGL's are
        // listed: through the sea's pictures, then Lighting off.
        if (game.renderer().canTime())
        {
            using Stage = PerfStage;
            auto at = [](const std::array<double, PerfStats::kStages> &times, Stage stage) {
                return times[static_cast<size_t>(stage)];
            };
            std::array<double, PerfStats::kStages> times{};
            const bool timed = timeFrames(game, sky, lit, 1, times, error);
            if (!error.empty())
                break;
            printTimes("F3 with the sea", times, game.info().stageStamps);
            expect(timed, "a timed frame's card times come back");
            for (Stage stage :
                 {Stage::Shadows, Stage::Reflection, Stage::Scene, Stage::Post, Stage::Interface,
                  Stage::Land, Stage::Ocean, Stage::Track, Stage::Train, Stage::Water})
                expect(at(times, stage) > 0.0,
                       (std::string("with the sea: ") + PerfStats::name(stage) + " timed").c_str());
            expect(at(times, Stage::Setup) == 0.0 && at(times, Stage::Swap) == 0.0 &&
                       at(times, Stage::Supports) == 0.0,
                   "with the sea: nothing the card does not draw (no trestles on the flat island)");
            expect(at(times, Stage::Land) < at(times, Stage::Shadows) +
                                                at(times, Stage::Reflection) +
                                                at(times, Stage::Scene),
                   "the island's part within the phases it is drawn in");
            const bool basicTimed = timeFrames(game, kBasicBlue, frame, 100, times, error);
            if (!error.empty())
                break;
            printTimes("F3 with Lighting off", times, game.info().stageStamps);
            expect(basicTimed && at(times, Stage::Scene) > 0.0 && at(times, Stage::Land) > 0.0 &&
                       at(times, Stage::Train) > 0.0 && at(times, Stage::Interface) > 0.0,
                   "Lighting off: the scene, the island, the train and the interface timed");
            expect(at(times, Stage::Reflection) == 0.0 && at(times, Stage::Post) == 0.0 &&
                       at(times, Stage::Ocean) == 0.0,
                   "Lighting off: no reflection, no post effects, no sea floor");
            // frames not asked for stamp nothing (the timed ones still on
            // the card come back first, read and let go of)
            std::vector<unsigned char> untimed;
            uint64_t late = 0;
            for (int round = 0; round < 2 && error.empty(); ++round)
            {
                for (int i = 0; i < VulkanRenderer::kMaxFramesInFlight + 1; ++i)
                    if (!shoot(game, sky, &lit, none, untimed, error))
                        break;
                const bool came = game.renderer().stageTimes(late, times);
                if (round == 1)
                    expect(!came, "frames not asked for give no times");
            }
            if (!error.empty())
                break;
        }
        else
            std::printf("F3: this card's queue writes no timestamps, its times not checked\n");

        // Step 10g, Edit on: the control points in the sea's pictures with
        // the ride, the selected one's handles in the interface over all.
        std::vector<TrainModel::Part> points;
        ControlPointShape::parts(track, kSelected, points);
        VulkanScene::Frame editing = lit;
        editing.points = &points;
        TransformGizmo::Camera camera = {};
        for (int i = 0; i < 16; ++i)
        {
            camera.view[i] = lit.view[i];
            camera.projection[i] = lit.projection[i];
        }
        camera.viewport[2] = kWidth;
        camera.viewport[3] = kHeight;
        std::vector<ui::Vertex> aids;
        EditOverlay::Painter painter(camera, aids);
        const Pnt3f &p = track.points[kSelected].pos;
        const float position[3] = {p.x, p.y, p.z};
        TransformGizmo::draw(painter, position, TransformGizmo::worldSize(camera, position, 90.0f),
                             TransformGizmo::NONE, false);
        painter.toScreen(position, shots.gizmo[0], shots.gizmo[1]);
        ui::Gui handles;
        handles.beginFrame(kWidth, kHeight);
        handles.shapes(aids);
        if (!shoot(game, sky, &editing, handles, shots.edit, error))
            break;
        VulkanScene::Frame sunOnly = lit;
        sunOnly.water = sunOnly.bloom = sunOnly.ssao = false;
        if (!shoot(game, sky, &sunOnly, none, shots.sun, error))
            break;
        expect(scene.post() && !scene.seaShown() && scene.rideShown(),
               "the sun alone: the sky and the tone map, no sea");

        // Step 10i: a texture pack chosen while playing, as TrainView gives
        // it (the train's pictures through TrainModel first), with the sea
        // shown, so the sea floor's pictures change too; then none again.
        if (pack)
        {
            TrainModel::setTexturePack(pack);
            expect(scene.setTexturePack(pack, error) && scene.texturePack() == pack,
                   "a texture pack goes onto the card while playing");
            expect(scene.setTexturePack(pack, error), "the same pack again: nothing to do");
            if (!error.empty())
                break;
            for (int i = 0; i < 2; ++i) // (the cached shadow map: the leaves' cut-outs)
                if (!shoot(game, sky, &lit, none, shots.packed, error))
                    break;
            std::printf("the sea life's pictures from the pack: %d\n", scene.lifePicturesWorn());
            expect(scene.lifePicturesWorn() > 0, "the sea life wears the pack's cod too");
            TrainModel::setTexturePack(nullptr);
            expect(scene.setTexturePack(nullptr, error) && !scene.texturePack(),
                   "back to the built-in pictures");
            expect(scene.lifePicturesWorn() == 0, "... and the sea life its own colours again");
            for (int i = 0; i < 2; ++i)
                if (!shoot(game, sky, &lit, none, shots.unpacked, error))
                    break;
            if (!error.empty())
                break;
        }

        // The Scenery switch while playing: straight to the other island and
        // back, each a new world (a new number, whatever its address), which
        // TrainView gives the track again.
        const uint64_t flatOne = game.worldGeneration();
        VulkanScene *const scenery = game.enterWorld(false, pack);
        expect(scenery != nullptr && game.worldGeneration() == flatOne + 1,
               "the scenery island started, as a new world");
        expect(scenery && scenery->texturePack() == pack,
               "a new world starts with the texture pack it is given (step 10i)");
        expect(game.enterWorld(true) != nullptr && game.worldGeneration() == flatOne + 2,
               "back to the flat island: a new world again");

        // Loaded on a thread of its own: the flat island first, whose picture
        // is known; then the scenery, with everything that moves on it (and
        // the shadows, reflections and light traced, where the card can); then left half way.
        // (without vsync: the loading frames counted below are to wait for
        // the loading, not for a screen, which may be off)
        countCreations();
        game.setVsync(false);
        VulkanScene::Frame still = lit; // (Path Tracing, for when the time is frozen)
        still.pathTracing = true;
        if (!loadAndShoot(game, "the flat island", true, still, sky, shots.loaded, error))
            break;
        still.frozen = true;
        const int before = madeImages;
        for (int i = 0; i < StillPicture::kSettle + 3 && error.empty(); ++i)
            shoot(game, sky, &still, none, shots.loaded, error);
        if (!error.empty())
            break;
        std::printf("the time frozen: %d pictures averaged, %d made for it\n",
                    game.world()->averaged(), madeImages - before);
        expect(game.renderer().rayTracing() == (game.world()->averaged() > 0) &&
                   madeImages == before,
               "Path Tracing was made ready while the world loaded");
        // A setting that changes the picture begins the average again.
        still.particles.share = 0.5f;
        shoot(game, sky, &still, none, shots.loaded, error);
        const int fewerSpecks = game.world()->averaged();
        for (int i = 0; i < StillPicture::kSettle + 1 && error.empty(); ++i)
            shoot(game, sky, &still, none, shots.loaded, error);
        const int again = game.world()->averaged();
        still.reflections.mirror = !still.reflections.mirror;
        if (error.empty())
            shoot(game, sky, &still, none, shots.loaded, error);
        if (!error.empty())
            break;
        expect(fewerSpecks == 0 && game.renderer().rayTracing() == (again > 0) &&
                   game.world()->averaged() == 0,
               "Particles or Water Reflections changed: the average begins again");
        for (int i = 0; i < 2; ++i) // (settled, as above)
            if (!shoot(game, sky, &lit, none, shots.loaded, error))
                break;
        if (!error.empty())
            break;
        VulkanScene::Frame wild = lit;
        wild.trestles = true;
        wild.rayShadows = true;
        wild.rayReflections = true;
        wild.rayLight = true;
        std::vector<unsigned char> scenic;
        if (!loadAndShoot(game, "the scenery", false, wild, sky, scenic, error))
            break;
        expect(game.world()->trestles().uploaded() && game.world()->movers().uploaded(),
               "the scenery has its trestles and what moves");
        if (game.renderer().dlssCapable())
        {
            // Look at the first balloon, away from the train. With no change
            // in camera, only the balloon itself can supply this motion.
            auto subject = lit;
            subject.dlss = 2;
            subject.showRide = false;
            subject.water = false;
            const float eye[3] = {-22, 161, 256}, centre[3] = {-22, 161, 219}, up[3] = {0, 1, 0};
            auto aim = [&](const float *from, const float *to) {
                for (int i = 0; i < 3; ++i)
                {
                    subject.eye[i] = from[i];
                    subject.look[i] = to[i] - from[i];
                }
                lookAt(from, to, up, subject.view);
            };
            aim(eye, centre);
            auto capture = [&]() {
                return shoot(game, sky, &subject, none, scenic, error) ? movingPixels(game, error)
                                                                       : -1;
            };
            const int firstMotion = capture();
            const int stationaryPixels = capture();
            subject.seconds += 0.1f;
            const int moved = capture();
            ++subject.cameraId;
            subject.seconds += 0.1f;
            const int cut = capture();
            std::printf("motion pixels: first %d, still %d, moving %d, camera cut %d\n",
                        firstMotion, stationaryPixels, moved, cut);
            expect(firstMotion == 0 && stationaryPixels == 0 && moved > 100 && cut == 0,
                   "GPU motion follows the balloon, excludes jitter and resets on cuts");
            // Aim at a reef fish without following it. Its instance transforms
            // should move the silhouette even when the camera is stationary.
            const auto &reef = Sea::theReef();
            if (!reef.fish.empty() && error.empty())
            {
                float fish[3]{};
                Sea::fishAt(reef, reef.fish.front(), subject.seconds, fish);
                const float nearby[] = {fish[0], fish[1] + 2, fish[2] + 5};
                aim(nearby, fish);
                subject.water = true;
                ++subject.cameraId;
                const int reefCut = capture();
                const int reefStill = capture();
                subject.seconds += 0.1f;
                const int swimming = capture();
                std::printf("reef motion pixels: cut %d, still %d, swimming %d\n", reefCut,
                            reefStill, swimming);
                expect(reefCut == 0 && reefStill == 0 && swimming > 100,
                       "GPU motion follows swimming fish with a fixed camera");
            }
            if (!error.empty())
                break;
        }
        VulkanScene::Order other;
        other.setup.flat = true;
        other.track = track;
        other.window = game.renderer().extent();
        game.loadWorld(other);
        if (!shoot(game, kDirt, nullptr, title, shots.again, error))
            break;
        game.leaveWorld();
        expect(!game.inWorld() && !game.worldLoading() && game.worldError().empty(),
               "a world left while it loads is let go of");

        // Quit to Title.
        expect(game.enterWorld(true) != nullptr, "... and one can be entered again");
        game.leaveWorld();
        expect(!game.inWorld() && game.world() == nullptr, "Quit to Title lets the world go");
        if (!shoot(game, kDirt, nullptr, title, shots.again, error))
            break;
        ok = true;
    } while (false);
    info = game.info();
    game.stop();
    return ok;
}
} // namespace

int main(int argc, char **argv)
{
    const CheckOptions options(argc, argv);

    std::string error;
    if (!VulkanGame::load(error))
        return options.skip(error);
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return options.skip(probe.error);
    if (!glfwInit())
        return options.skip("no window system (GLFW)");
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window = glfwCreateWindow(kWidth, kHeight, "VulkanGameCheck", nullptr, nullptr);
    if (!window)
    {
        glfwTerminate();
        return options.skip("no Vulkan window");
    }

    Pictures shots;
    VulkanRenderer::Info info;
    // step 10i: the texture pack, written into a temporary folder
    const std::filesystem::path packFolder =
        std::filesystem::temp_directory_path() / "rollercoasters-vulkan-game-pack";
    auto opened = std::make_shared<TexturePack::Pack>();
    const bool packMade = TestPack::make(packFolder, *opened);
    expect(packMade, "the test texture pack is written and opened");
    const bool drew = run(window, packMade ? opened : nullptr, shots, info, error);
    std::error_code removed;
    std::filesystem::remove_all(packFolder, removed);
    glfwDestroyWindow(window);
    glfwTerminate();
    if (!drew)
        std::printf("Vulkan: %s\n", error.c_str());
    expect(drew, "Vulkan drew the title, the loading screen and the world");
    std::printf("Vulkan on %s, %llu frames, validation %s\n", info.gpu.c_str(),
                static_cast<unsigned long long>(info.frames),
                info.validation ? "on" : "not installed");
    options.checkValidation(info);

    if (drew)
    {
        const int all = kWidth * kHeight;
        const int titleUnlike = unlike(shots.title, kDirt);
        std::printf("title: %d pixels not the clear colour\n", titleUnlike);
        expect(titleUnlike > 500 && titleUnlike < all / 4,
               "the title: the clear colour with the buttons over it");
        expect(differing(shots.title, shots.loading) > 200, "the loading screen is not the title");
        expect(differing(shots.title, shots.again) == 0,
               "back on the title, the same picture as before Play");
        const int basicUnlike = unlike(shots.basic, kBasicBlue);
        std::printf("Lighting off: %d pixels not the clear colour\n", basicUnlike);
        expect(basicUnlike > all / 3, "Lighting off: the island fills much of the picture");
        const int sea = differing(shots.classicDry, shots.classicSea);
        std::printf("Lighting off, Water on: %d pixels changed (the flat sea)\n", sea);
        expect(sea > all / 50, "Lighting off, Water on: the sea shows past the island");
        const int train = differing(shots.basic, shots.noTrain);
        std::printf("the train: %d pixels\n", train);
        expect(train > all / 400, "the train is drawn when it is given");
        const int points = differing(shots.hidden, shots.pointsOnly);
        const int rideGone = differing(shots.basic, shots.hidden);
        std::printf("the ride hidden: %d pixels; then the control points: %d\n", rideGone, points);
        expect(rideGone > train && points > all / 400,
               "the ride hidden: no track nor train, the control points still drawn");
        // (where the ride was and no point is, the hidden picture stays)
        int keptHidden = 0;
        for (size_t i = 0; i < shots.hidden.size(); i += 4)
            keptHidden +=
                shots.basic[i] != shots.hidden[i] && shots.pointsOnly[i] == shots.hidden[i];
        expect(keptHidden > rideGone / 2, "... without drawing the hidden track with them");
        const int lit = differing(shots.basic, shots.sun);
        const int post = differing(shots.sun, shots.post);
        std::printf("the sun changed %d pixels; the sea and the post effects %d more\n", lit, post);
        expect(lit > all / 5, "the sun lights the island otherwise than Lighting off");
        expect(post > all / 20, "the sea and the post effects change the sunlit picture");
        const int loaded = differing(shots.post, shots.loaded);
        std::printf("loaded on a thread: %d pixels differ\n", loaded);
        expect(loaded * 100 <= all, "a world loaded on a thread is the same picture (1%)");
        const int edit = differing(shots.post, shots.edit);
        std::printf("Edit on: %d pixels (the control points and the handles)\n", edit);
        expect(edit > all / 200, "Edit on: the control points and the handles show");
        if (!shots.packed.empty() && !shots.unpacked.empty())
        {
            const int packed = differing(shots.post, shots.packed);
            const int back = differing(shots.post, shots.unpacked);
            std::printf("the texture pack: %d pixels changed; none again: %d differ from before\n",
                        packed, back);
            expect(packed > all / 4, "the texture pack shows (a quarter of the picture or more)");
            expect(back * 100 <= all, "without it again, the picture as before (1%)");
        }
        // the handles' dot: white in the middle, over everything
        const size_t middle =
            (static_cast<size_t>(shots.gizmo[1]) * kWidth + static_cast<size_t>(shots.gizmo[0])) *
            4;
        expect(middle + 2 < shots.edit.size() && shots.edit[middle] > 230 &&
                   shots.edit[middle + 1] > 230 && shots.edit[middle + 2] > 230,
               "the selected point's handles are drawn over it (the white dot)");
    }
    if (!options.save.empty())
    {
        savePpm(options.save + "-title.ppm", shots.title, kWidth, kHeight);
        savePpm(options.save + "-loading.ppm", shots.loading, kWidth, kHeight);
        savePpm(options.save + "-basic.ppm", shots.basic, kWidth, kHeight);
        savePpm(options.save + "-classic-dry.ppm", shots.classicDry, kWidth, kHeight);
        savePpm(options.save + "-classic-sea.ppm", shots.classicSea, kWidth, kHeight);
        savePpm(options.save + "-post.ppm", shots.post, kWidth, kHeight);
        savePpm(options.save + "-edit.ppm", shots.edit, kWidth, kHeight);
        savePpm(options.save + "-sun.ppm", shots.sun, kWidth, kHeight);
        if (!shots.packed.empty())
            savePpm(options.save + "-packed.ppm", shots.packed, kWidth, kHeight);
    }
    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
