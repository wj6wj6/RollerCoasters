// Runs the Vulkan preview window (VulkanPreview.h) for real: on Linux CI that is lavapipe (Vulkan
// drawn by the processor) under Xvfb, with the validation layer when it is installed. It draws
// frames, makes the window smaller half way (so the swapchain is made again) and checks that
// every frame was shown, the swapchain followed the window, and the validation layer found no
// mistakes. --require-validation fails the run if the layer is not installed (Linux CI has it,
// tests/linux -DROLLERCOASTERS_REQUIRE_VALIDATION=ON); without it, the layer is used when
// installed and a computer with no Vulkan card (a Windows build machine) skips the check.
// Step 3 runs it again with one and three frames in flight and made-up work, with the layer's
// synchronisation checks on; --require-timestamps wants the card's time measured too.
// Step 4 draws the settings screen (VulkanGui) in every frame, reads frame 5 back and checks
// the screen is on it; --save <file.ppm> writes that frame, to look at.
// Step 5 builds the block island (VulkanTerrain) and draws it with three frames in flight and
// the interface hidden: chunks drawn, the island on the frame read back, no validation errors;
// --save-island <file.ppm> writes that frame.
// Step 6 rides the Grand Tour's train (VulkanRide) with the island off, from the Train camera:
// the track and every part of the train drawn, the track on the frame read back, no validation
// errors; --save-ride <file.ppm> writes that frame. RideParityCheck compares the ride with
// OpenGL's.
// Step 7: the island's run is lit by the sun (VulkanSun, the preview's default), with its
// shadow maps drawn before each frame; the ride's run is Lighting: Basic, with none drawn.
// SunParityCheck compares the sunlight with OpenGL's.
// Step 8a: the island's run has the sea too (VulkanSea, World > Water, the preview's default
// with the sun): drawn into its HDR pictures and tone mapped into the window, the sea on the
// frame read back round the island. SeaParityCheck compares it with OpenGL's.
// Step 8b: the sea's other waves (VulkanWaves), the island off: the height maps, then the wave
// equation with a stone dropped, its compute passes run with no validation errors (step 8e: and
// with the rain's drops).
// SeaParityCheck compares both with OpenGL's, the wave equation's grid number by number.
// Step 8c: the island's run has the sea floor (a second VulkanTerrain) and its life
// (VulkanSeaLife) too: built, drawn into the sea's pictures and the sun's maps, every box of the
// sea life in one instanced draw. SeaParityCheck compares them with OpenGL's.
#include "Ui/Gui.h"
#include "VulkanPreview.h"
#include "VulkanProbe.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

// A colour that changes with the hour, so every frame clears to a new one.
void testSky(float hour, float rgb[3])
{
    rgb[0] = hour / 24.0f;
    rgb[1] = 0.5f;
    rgb[2] = 1.0f - hour / 24.0f;
}
} // namespace

int main(int argc, char **argv)
{
    bool requireValidation = false, requireTimestamps = false;
    std::string save, saveIsland, saveRide;
    for (int i = 1; i < argc; ++i)
    {
        requireValidation = requireValidation || std::strcmp(argv[i], "--require-validation") == 0;
        requireTimestamps = requireTimestamps || std::strcmp(argv[i], "--require-timestamps") == 0;
        if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
        if (std::strcmp(argv[i], "--save-island") == 0 && i + 1 < argc)
            saveIsland = argv[++i];
        if (std::strcmp(argv[i], "--save-ride") == 0 && i + 1 < argc)
            saveRide = argv[++i];
    }

    if (!requireValidation && !requireTimestamps)
    {
        const VulkanProbe::Report probe = VulkanProbe::probe();
        if (probe.chosen < 0)
        {
            std::printf("skipped: %s\n", probe.error.c_str());
            return 0;
        }
    }

    // 1. Two frames in flight (the default), with a resize half way.
    VulkanPreview::Settings settings;
    settings.skyColor = testSky;
    settings.frames = 40;
    settings.captureFrame = 5;
    settings.island = false; // the interface alone: TerrainParityCheck checks the island
    settings.ride = false;   // ... and RideParityCheck the ride
    const VulkanPreview::Result result = VulkanPreview::run(settings);
    const VulkanRenderer::Info &info = result.info;
    std::printf("GPU %s, %s, %u images, last %ux%u (window %dx%d), %d swapchains, %s, "
                "validation %s\n",
                info.gpu.c_str(), info.format.c_str(), info.images, info.width, info.height,
                result.windowWidth, result.windowHeight, info.swapchainsMade,
                info.presentMode.c_str(),
                info.syncValidation ? "on, with synchronisation"
                : info.validation   ? "on"
                                    : "not installed");
    if (!result.error.empty())
        std::printf("error: %s\n", result.error.c_str());

    expect(result.end == VulkanPreview::End::Closed, "the preview ran its frames and ended");
    expect(info.frames >= 38, "(nearly) every frame was shown"); // a resize may skip one or two
    expect(info.framesInFlight == 2, "two frames in flight unless told");
    expect(info.swapchainsMade >= 2, "the swapchain was made again for the smaller window");
    // (the window manager may refuse the smaller size, as KWin does for a window
    // that filled a 2x-scaled screen: the swapchain follows the window either way)
    expect(info.width > 0 && static_cast<int>(info.width) == result.windowWidth &&
               static_cast<int>(info.height) == result.windowHeight,
           "the last swapchain has the window's size");
    expect(!requireTimestamps || info.gpuMs >= 0.0, "the card's time was measured (timestamps)");
    // Step 4: the settings screen. Six vertices a quad; the five buttons alone
    // are 9 quads each before their labels.
    std::printf("interface: %zu vertices in the last frame\n", result.interfaceVertices);
    expect(result.interfaceVertices >= 5 * 9 * 6, "the settings screen was drawn (VulkanGui)");
    if (!result.captured.empty())
    {
        const uint32_t w = result.capturedWidth, h = result.capturedHeight;
        expect(result.captured.size() == size_t(w) * h * 4, "frame 5 was read back whole");
        // The "Back to OpenGL" button's face is slate grey, not sky: the
        // pixel in its middle. VulkanPreview's layOut() puts it right of
        // the middle (2 GUI units, then 150 wide), 18 above the bottom (20
        // high, 8 from the edge), at the GUI scale the window's size picks.
        const int scale = ui::Gui::autoScale(static_cast<int>(w), static_cast<int>(h));
        const size_t row = size_t(int(h) / scale - 18) * size_t(scale);
        const size_t column = size_t(int(w) / scale / 2 + 2 + 75) * size_t(scale);
        const size_t middle = row * w + column;
        const unsigned char *p = &result.captured[middle * 4];
        std::printf("frame 5 is %ux%u; at the bottom button %d %d %d\n", w, h, p[0], p[1], p[2]);
        // grey (red, green and blue close), where the test's sky is clearly blue
        expect(std::abs(p[0] - p[1]) < 16 && std::abs(p[1] - p[2]) < 24,
               "the bottom button is on frame 5");
        if (!save.empty())
        {
            std::ofstream file(save, std::ios::binary);
            file << "P6\n" << w << " " << h << "\n255\n";
            for (size_t i = 0; i < result.captured.size(); i += 4)
                file.write(reinterpret_cast<const char *>(&result.captured[i]), 3);
        }
    }
    else
        std::printf("skipped: this swapchain cannot be read back\n");
    const bool checkValidation = requireValidation || info.validation;
    if (checkValidation)
    {
        expect(info.validation, "the validation layer was on");
        expect(!requireValidation || info.syncValidation, "synchronisation validation was on too");
        expect(info.validationErrors == 0, "the validation layer found no errors");
    }
    else
        std::printf("skipped: the validation layer is not installed\n");

    // 2. One and three frames in flight, with made-up work for the processor
    //    and the card and vsync off: still no mistake in the synchronisation.
    for (int inFlight : {1, 3})
    {
        VulkanPreview::Settings busy;
        busy.skyColor = testSky;
        busy.frames = 24;
        busy.framesInFlight = inFlight;
        busy.cpuWorkMs = 2.0;
        busy.gpuWorkMs = 2.0;
        busy.vsync = false;
        busy.island = false;
        busy.ride = false;
        const VulkanPreview::Result run = VulkanPreview::run(busy);
        std::printf("%d in flight, cpu work 2 ms, gpu work 2 ms, %s: gpu %.2f ms, waited for "
                    "the fence %.2f ms\n",
                    inFlight, run.info.presentMode.c_str(), run.info.gpuMs, run.info.fenceWaitMs);
        char what[128];
        std::snprintf(what, sizeof(what), "%d in flight with work: every frame shown%s", inFlight,
                      checkValidation ? ", no validation errors" : "");
        expect(run.end == VulkanPreview::End::Closed && run.info.frames >= 22 &&
                   run.info.framesInFlight == inFlight &&
                   (!checkValidation || run.info.validationErrors == 0) &&
                   (!requireTimestamps || run.info.gpuMs > 0.0),
               what);
    }
    // 4. Step 5: the island, from the preview's circling camera, with three
    //    frames in flight (the island's frame data is one buffer each).
    {
        VulkanPreview::Settings island;
        island.skyColor = testSky;
        island.frames = 12;   // counted once the island is on the card; after the 6th,
        island.resize = true; // smaller: the sea's pictures are made again
        // At noon, the day stopped: the frame read back must not depend on
        // how long the island took to build (a fast card is done by dawn,
        // when the sea is pink, not blue).
        island.startHour = 12.0f;
        island.timePasses = false;
        island.framesInFlight = 3;
        island.showInterface = false;
        island.captureFrame = 6;
        const VulkanPreview::Result run = VulkanPreview::run(island);
        std::printf("island: %d chunks in %d draw calls, after %.1f s%s%s\n", run.chunksDrawn,
                    run.terrainDraws, run.seconds,
                    run.error.empty() ? "" : ", error: ", run.error.c_str());
        expect(run.end == VulkanPreview::End::Closed && run.islandError.empty(),
               "the island was built and went onto the card");
        // (neighbouring chunks' ranges of a texture are one draw, ADR 0029:
        // fewer draws than chunks is fine)
        expect(run.chunksDrawn > 0 && run.terrainDraws > 0,
               "chunks of it were drawn (VulkanTerrain)");
        // with the sea, once into each of its pictures (the camera circles
        // above the water: the reflection and the scene), as --doctor counts
        expect(run.trainParts > 0 && run.rideDraws == 2 * (2 + run.trainParts),
               "the ride was drawn with it, into the reflection and the scene");
        // Step 10a: on its trestles, worked out from the island's grid
        std::printf("trestles: %d draw calls\n", run.trestleDraws);
        expect(run.trestleDraws > 0, "the track's trestles were drawn with it");
        // Step 10b: what moves on it, given again every frame
        std::printf("moving scenery: %d draw calls%s%s\n", run.movingDraws,
                    run.movingError.empty() ? "" : ", error: ", run.movingError.c_str());
        expect(run.movingDraws > 0 && run.movingError.empty(),
               "the windmill, the animals, the balloons and the petals were drawn with it");
        // Step 10c: the special materials tagged for the sun's shader (the
        // rails' steel and the carts' iron at least)
        std::printf("special materials: %d draw calls, %d traced reflection pass(es)\n",
                    run.materialDraws, run.materialPasses);
        expect(run.materialDraws > 0, "draws of special materials were tagged (steel, iron ...)");
        // Step 10d: their reflections traced on screen (Reflections Screen)
        // in the sea's pictures (the orbit stays above the water)
        expect(!run.postDrawn || run.materialPasses == 1,
               "the special materials' reflections were traced on screen");
        // Step 7: lit by the sun (the preview's default), its shadow maps
        // drawn before each frame, the coarse one at least once.
        std::printf("sun: %s, %d shadow maps in the last frame, %d draws in them, the coarse "
                    "one drawn %d times%s%s\n",
                    run.sunLit ? "on" : "off", run.shadowPasses, run.shadowDraws, run.farMapsDrawn,
                    run.sunError.empty() ? "" : ", ", run.sunError.c_str());
        expect(run.sunLit && run.sunError.empty() && run.shadowPasses >= 1 && run.shadowDraws > 0 &&
                   run.farMapsDrawn >= 1,
               "lit by the sun, with its shadow maps drawn first (VulkanSun)");
        // Step 8a: and the sea round it (with the sun, the preview's default).
        std::printf("sea: %s, %d quads, %d draws into its reflection and scene%s%s\n",
                    run.seaDrawn ? "on" : "off", run.seaQuads, run.seaDraws,
                    run.seaError.empty() ? "" : ", ", run.seaError.c_str());
        expect(run.seaDrawn && run.seaError.empty() && run.seaQuads > 0 &&
                   run.seaDraws > run.terrainDraws / 2,
               "the sea was drawn, the island in its pictures (VulkanSea)");
        expect(run.info.swapchainsMade >= 2 && run.seaDrawn,
               "after the window was made smaller, the sea drew into pictures made again");
        // Step 8c: the sea floor round the island, seen through the water,
        // and the sea life (all of it in one draw, wherever it swims).
        std::printf("sea floor: %d chunks, %d draws; sea life: %d boxes%s%s\n", run.seaFloorChunks,
                    run.seaFloorDraws, run.seaLifeBoxes, run.seaFloorError.empty() ? "" : ", ",
                    run.seaFloorError.c_str());
        expect(run.seaFloorError.empty() && run.seaFloorChunks > 0 && run.seaFloorDraws > 0,
               "the sea floor was built and drawn into the sea's pictures (VulkanTerrain)");
        expect(run.seaLifeBoxes > 1000, "the sea life's boxes were drawn (VulkanSeaLife)");
        if (checkValidation)
            expect(run.info.validationErrors == 0, "island: no validation errors");
        if (!run.captured.empty())
        {
            // The camera looks down at the island's middle, the sea all
            // round it: most of the lower half is the sea's deep blue, the
            // rest the island's blocks.
            const uint32_t w = run.capturedWidth, h = run.capturedHeight;
            size_t sea = 0, total = 0;
            for (uint32_t y = h / 2; y < h; ++y)
                for (uint32_t x = 0; x < w; ++x, ++total)
                {
                    const unsigned char *p = &run.captured[(size_t(y) * w + x) * 4];
                    sea += p[2] > p[0] + 40 && p[2] >= p[1];
                }
            const size_t land = total - sea;
            std::printf("island frame %ux%u: %.0f%% of the lower half is sea, %.0f%% island\n", w,
                        h, 100.0 * double(sea) / double(total),
                        100.0 * double(land) / double(total));
            expect(sea * 4 >= total, "the sea fills a quarter of the lower half or more");
            expect(land * 32 >= total, "the island a thirty-second or more");
            if (!saveIsland.empty())
            {
                std::ofstream file(saveIsland, std::ios::binary);
                file << "P6\n" << w << " " << h << "\n255\n";
                for (size_t i = 0; i < run.captured.size(); i += 4)
                    file.write(reinterpret_cast<const char *>(&run.captured[i]), 3);
            }
        }
    }
    // 5. Step 6: riding the train round the Grand Tour, the island off, two
    //    frames in flight (each part's matrix and colour are push constants,
    //    recorded into each frame's own command buffer).
    {
        VulkanPreview::Settings ride;
        ride.skyColor = testSky;
        ride.frames = 12;
        ride.resize = false;
        ride.island = false;
        ride.trainCamera = true;
        ride.sun = false; // Lighting: Basic, the fixed lights
        ride.showInterface = false;
        ride.captureFrame = 6;
        const VulkanPreview::Result run = VulkanPreview::run(ride);
        std::printf("ride: %d draw calls, %d train parts%s%s\n", run.rideDraws, run.trainParts,
                    run.error.empty() ? "" : ", error: ", run.error.c_str());
        expect(run.end == VulkanPreview::End::Closed && run.rideError.empty(),
               "the Grand Tour's track went onto the card");
        expect(run.trainParts > 0 && run.rideDraws == 2 + run.trainParts,
               "the track (wood, iron) and every part of the train were drawn (VulkanRide)");
        expect(!run.sunLit && run.shadowPasses == 0,
               "Lighting: Basic draws no shadow maps (the fixed lights, as step 6)");
        if (checkValidation)
            expect(run.info.validationErrors == 0, "ride: no validation errors");
        if (!run.captured.empty())
        {
            // From the front cart the track runs ahead down the middle of
            // the lower half; with no island the rest is sky.
            const uint32_t w = run.capturedWidth, h = run.capturedHeight;
            const unsigned char *sky = &run.captured[0];
            size_t track = 0, total = 0;
            for (uint32_t y = h / 2; y < h; ++y)
                for (uint32_t x = w / 4; x < 3 * w / 4; ++x, ++total)
                {
                    const unsigned char *p = &run.captured[(size_t(y) * w + x) * 4];
                    track += std::abs(p[0] - sky[0]) + std::abs(p[1] - sky[1]) +
                                 std::abs(p[2] - sky[2]) >
                             30;
                }
            std::printf("ride frame %ux%u: %.1f%% of the lower middle is not sky\n", w, h,
                        100.0 * double(track) / double(total));
            expect(track * 50 >= total, "the track ahead is on the frame read back");
            if (!saveRide.empty())
            {
                std::ofstream file(saveRide, std::ios::binary);
                file << "P6\n" << w << " " << h << "\n255\n";
                for (size_t i = 0; i < run.captured.size(); i += 4)
                    file.write(reinterpret_cast<const char *>(&run.captured[i]), 3);
            }
        }
    }
    // 6. Step 8b: World > Waves, the island off (the ride lets the sun, and
    //    so the sea, start): the height maps, then the wave equation with a
    //    stone in the first frame; three frames in flight, so the grid's
    //    barriers are tried with frames overlapping.
    for (WaveModel model : {WaveModel::HeightMap, WaveModel::Equation, WaveModel::Blend})
    {
        VulkanPreview::Settings waves;
        waves.skyColor = testSky;
        waves.frames = 12;
        waves.resize = false;
        waves.island = false;
        waves.seaFloor = false; // the sea alone
        waves.showInterface = false;
        waves.framesInFlight = 3;
        waves.waves = model;
        waves.stone = WaterWaves::usesGrid(model);
        // step 8e: the rain's drops into the wave equation too (WaterWaves::Stir;
        // Blend's grid wakes for them)
        waves.rain = WaterWaves::usesGrid(model);
        waves.frameSeconds = 1.0 / 30.0; // two steps a frame, however fast the card
        const VulkanPreview::Result run = VulkanPreview::run(waves);
        std::printf("%s: sea %s, drew model %d, %d steps, from %s%s%s\n", WaterWaves::name(model),
                    run.seaDrawn ? "on" : "off", run.waveModel, run.waveSteps,
                    run.heightSource.empty() ? "-" : run.heightSource.c_str(),
                    run.wavesError.empty() ? "" : ", error: ", run.wavesError.c_str());
        const std::string name = WaterWaves::name(model);
        expect(run.end == VulkanPreview::End::Closed && run.seaDrawn && run.wavesError.empty() &&
                   run.waveModel == static_cast<int>(model),
               (name + ": the sea drew it (VulkanWaves)").c_str());
        if (WaterWaves::usesGrid(model))
        {
            expect(run.waveSteps > 0,
                   (name + ": the wave equation stepped (compute shaders)").c_str());
            std::printf("rain: %d drops into the grid\n", run.drops);
            expect(run.drops > 0,
                   (name + ": the rain's drops went into the wave equation (Stir)").c_str());
        }
        if (checkValidation)
            expect(run.info.validationErrors == 0, (name + ": no validation errors").c_str());
    }
    // 3. G's clears, against a made-up card where one clear takes 6 µs and the
    //    time read back is that of the frame two frames ago (2 in flight):
    //    from 0 to a 4 ms target it must settle near 666 clears without
    //    running far past it (the first version, which divided by the clears
    //    now, jumped to 50 000 in two frames).
    {
        const double perClear = 0.006;
        int sent[64] = {};
        int clears = 0, most = 0;
        for (int f = 0; f < 64; ++f)
        {
            sent[f] = clears;
            const int measured = f >= 2 ? sent[f - 2] : 0;
            const double gpuMs = f >= 2 ? (measured + 1) * perClear : -1.0;
            clears = VulkanPreview::tuneClears(clears, 4.0, gpuMs, measured);
            most = clears > most ? clears : most;
        }
        std::printf("G at 4 ms, 6 us a clear: %d clears at the end, %d at most\n", clears, most);
        expect(clears > 600 && clears < 730 && most < 1000,
               "G's clears settle at the target without running past it");
        expect(VulkanPreview::tuneClears(500, 0.0, 3.0, 500) == 0, "G off: no extra clears");
    }
    expect(VulkanPreview::clockText(14.5f) == "14:30" &&
               VulkanPreview::clockText(24.25f) == "00:15",
           "the title's clock");

    std::printf("%s\n", failures == 0 ? "VulkanPreviewCheck passed" : "VulkanPreviewCheck FAILED");
    return failures == 0 ? 0 : 1;
}
