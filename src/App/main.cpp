/************************************************************************
     File:        CallBacks.H

     Author:     
                  Michael Gleicher, gleicher@cs.wisc.edu
     Modifier
                  Yu-Chi Lai, yu-chi@cs.wisc.edu
     
     Comment:     The entry point: reads the command line, picks the
                  renderer (--renderer, else Options > Video Settings > Renderer
                  as saved in data/options.txt), opens the window
                  (TrainWindow, drawn with OpenGL or Vulkan; the Vulkan
                  doctor still opens VulkanPreview) and
                  runs it.

     Platform:    Visio Studio.Net 2003/2005

*************************************************************************/

#include "stdio.h"
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>
#include "AdvancedLighting.h"
#include "AppControl.h"
#include "SavedOptions.h"
#include "SeaPlan.h"
#include "TrainView.H"
#include "TrainWindow.H"
#include "VulkanPreview.h"
#include "VulkanProbe.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>       // _fileno
#include <shellapi.h> // CommandLineToArgvW

// On a laptop with two graphics cards, ask for the faster one, as games do:
// the NVIDIA and AMD drivers look for these exported names in the exe.
// Measured on an AMD 860M + RTX 5060 laptop: about twice the frame rate.
// (Linux has no such names: Vulkan picks the discrete card itself, and
// OpenGL follows the PRIME variables the program is started with.)
extern "C"
{
    __declspec(dllexport) unsigned long NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#else
#include <spawn.h>

extern char **environ;
#endif

// Load and Save default to TrackFiles\ beside the exe, however it was started
// (Visual Studio, a double click, a terminal elsewhere). The build creates the
// folder; it is made again here in case it was deleted.
#ifdef _WIN32
static void useExeFolderForTrackFiles()
{
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash)
        return;
    *slash = L'\0';
    if (SetCurrentDirectoryW(path))
        CreateDirectoryW(L"TrackFiles", nullptr);
}
#else
// The program's own file, as the kernel knows it (a symlink to it is followed).
static std::filesystem::path exePath()
{
    std::error_code error;
    const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
    return error ? std::filesystem::path() : self;
}

// Linux keeps the same layout: TrackFiles/, data/ and assets/ beside the
// program, wherever it is started from.
static void useExeFolderForTrackFiles()
{
    const std::filesystem::path self = exePath();
    if (self.empty())
        return;
    std::error_code error;
    std::filesystem::current_path(self.parent_path(), error);
    if (!error)
        std::filesystem::create_directories("TrackFiles", error);
}
#endif

// Paths on the command line are relative to where the program was started,
// not to the exe's folder it moves to.
static void makeAbsolute(std::string &path)
{
    if (path.empty())
        return;
    std::error_code error;
    const std::filesystem::path full =
        std::filesystem::absolute(std::filesystem::u8path(path), error);
    if (!error)
        path = full.u8string();
}

// The command line in UTF-8, as every path in the program is (Utf8File.H):
// main()'s argv is in the ANSI code page, which cannot hold every name.
static std::vector<std::string> utf8Arguments(int argc, char **argv)
{
#ifndef _WIN32
    // Linux hands the bytes as they were typed, UTF-8 in any current locale.
    return std::vector<std::string>(argv, argv + argc);
#else
    std::vector<std::string> args;
    int count = 0;
    LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide && count == argc)
        for (int i = 0; i < count; ++i)
            args.push_back(std::filesystem::path(wide[i]).u8string());
    else
        args.assign(argv, argv + argc); // not expected; the ANSI words as they are
    if (wide)
        LocalFree(wide);
    return args;
#endif
}

// Starts the program again (Renderer changed, Restart Now): a new copy of
// the exe, which reads the new choice from data/options.txt, while this one
// ends. As a block game asks to be restarted for a new graphics mode.
static bool restartProgram()
{
#ifndef _WIN32
    const std::string path = exePath().string();
    if (path.empty())
        return false;
    char *const args[] = {const_cast<char *>(path.c_str()), nullptr};
    pid_t child = 0;
    return posix_spawn(&child, path.c_str(), nullptr, nullptr, args, environ) == 0;
#else
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return false;
    std::wstring commandLine = L"\"" + std::wstring(path) + L"\"";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(path, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                        &startup, &process))
        return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#endif
}

// Whether the environment variable `name` is set to exactly `value`.
// (MSVC deprecates getenv, C4996, for _dupenv_s.)
static bool environmentSays(const char *name, const char *value)
{
#ifdef _WIN32
    char *text = nullptr;
    size_t length = 0;
    const bool same = _dupenv_s(&text, &length, name) == 0 && text && std::strcmp(text, value) == 0;
    std::free(text);
    return same;
#else
    const char *text = std::getenv(name);
    return text && std::strcmp(text, value) == 0;
#endif
}

// A message for the person when there is no window to show it in: a
// message box on Windows, the terminal (stderr) elsewhere.
static void tellPerson(const std::string &text, bool warning)
{
#ifdef _WIN32
    MessageBoxA(nullptr, text.c_str(), "Train and Roller Coaster",
                warning ? MB_ICONWARNING : MB_ICONERROR);
#else
    std::fprintf(stderr, "Train and Roller Coaster: %s%s\n",
                 warning ? "" : "error: ", text.c_str());
#endif
}

// Step 3 of the move to Vulkan, measured: the processor and the card each
// get about 6 ms of made-up work a frame, vsync off. With one frame in
// flight a frame takes about their sum; with two, they overlap.
static AppControl::Check framesInFlightCheck(VulkanPreview::Settings settings, int &errors,
                                             int &warnings)
{
    // 6 ms for the processor after the fence and about 6 ms for the card:
    // one frame in flight takes them one after the other (~12 ms), two
    // overlap them (~6 ms). Vsync off, so the screen does not hide it.
    const double kWorkMs = 6.0;
    settings.resize = false;
    settings.island = false; // the made-up work alone
    settings.ride = false;
    settings.vsync = false;
    settings.cpuWorkMs = kWorkMs;
    settings.gpuWorkMs = kWorkMs;
    settings.frames = 120; // measured over the second half, once the clears settle
    double fps[2] = {0.0, 0.0};
    double gpuMs = 0.0;
    for (int inFlight = 1; inFlight <= 2; ++inFlight)
    {
        settings.framesInFlight = inFlight;
        const VulkanPreview::Result run = VulkanPreview::run(settings);
        errors += run.info.validationErrors;
        warnings += run.info.validationWarnings;
        if (run.end != VulkanPreview::End::Closed)
            return {"vulkan frames in flight", false, run.error};
        if (run.info.gpuMs <= 0.0)
            return {"vulkan frames in flight", true, "not measured: the card cannot time its work"};
        fps[inFlight - 1] = run.laterFps;
        gpuMs = run.info.gpuMs;
    }
    char detail[160];
    std::snprintf(detail, sizeof(detail),
                  "cpu %.0f ms + gpu %.1f ms a frame: 1 in flight %.0f fps, 2 in flight %.0f fps",
                  kWorkMs, gpuMs, fps[0], fps[1]);
    return {"vulkan frames in flight", true, detail};
}

// Step 8b: the sea's other waves (VulkanWaves), each for a few frames: the
// height maps on the card, then the wave equation's compute passes with a
// stone dropped in the first frame (step 8e: and the rain's drops, and the
// train's splash where it runs through the sea; 9c: the rain's streaks
// drawn too). Without the island (the
// ride is enough for the sun, which the sea needs).
static AppControl::Check wavesCheck(VulkanPreview::Settings settings, int &errors, int &warnings)
{
    settings.resize = false;
    settings.island = false;
    settings.seaFloor = false; // the sea alone
    settings.frames = 30;
    settings.frameSeconds = 1.0 / 30.0; // two steps a frame, however fast the card
    std::string detail;
    for (WaveModel model : {WaveModel::HeightMap, WaveModel::Equation, WaveModel::Blend})
    {
        settings.waves = model;
        settings.stone = settings.rain = WaterWaves::usesGrid(model);
        const VulkanPreview::Result run = VulkanPreview::run(settings);
        errors += run.info.validationErrors;
        warnings += run.info.validationWarnings;
        if (run.end != VulkanPreview::End::Closed)
            return {"vulkan waves", false, run.error};
        if (!run.wavesError.empty() || !run.seaError.empty())
            return {"vulkan waves", false, !run.wavesError.empty() ? run.wavesError : run.seaError};
        if (!run.seaDrawn || run.waveModel != static_cast<int>(model))
            return {"vulkan waves", false, std::string(WaterWaves::name(model)) + " was not drawn"};
        if (model == WaveModel::HeightMap)
            detail = "height maps from " + run.heightSource;
        else if (run.waveSteps <= 0)
            return {"vulkan waves", false,
                    std::string(WaterWaves::name(model)) + ": the wave equation took no steps"};
        else if (run.drops <= 0)
            return {"vulkan waves", false,
                    std::string(WaterWaves::name(model)) +
                        ": no drops from the rain went into the wave equation"};
        else if (run.rainStreaks <= 0)
            return {"vulkan waves", false,
                    std::string(WaterWaves::name(model)) + ": the rain's streaks were not drawn"};
        else
            detail += "; " + std::string(WaterWaves::name(model)) + ": the wave equation " +
                      std::to_string(run.waveSteps) + " steps (compute shaders), " +
                      std::to_string(run.drops) + " drops (the rain, the train), " +
                      std::to_string(run.rainStreaks) + " rain streaks";
    }
    return {"vulkan waves", true, detail};
}

// --renderer vulkan --doctor: the cards Vulkan offers, then the preview
// window for a few frames (one resize) with what it found as checks.
static int vulkanDoctor(std::vector<AppControl::Check> checks)
{
    const VulkanProbe::Report probe = VulkanProbe::probe();
    VulkanProbe::print(probe, stdout);
    checks.push_back(
        {"vulkan", probe.chosen >= 0,
         probe.chosen >= 0 ? probe.gpus[static_cast<size_t>(probe.chosen)].name : probe.error});
    if (probe.chosen >= 0)
    {
        VulkanPreview::Settings settings;
        settings.skyColor = AdvancedLighting::skyColor;
        settings.frames = 60;
        const VulkanPreview::Result run = VulkanPreview::run(settings);
        const VulkanRenderer::Info &info = run.info;
        const bool drew = run.end == VulkanPreview::End::Closed && info.frames > 0;
        checks.push_back({"vulkan window", drew,
                          drew ? std::to_string(info.frames) + " frames on " + info.gpu + ", " +
                                     info.format + ", " + std::to_string(info.images) + " images"
                               : run.error});
        checks.push_back({"vulkan resize", info.swapchainsMade >= 2,
                          "swapchain made " + std::to_string(info.swapchainsMade) + " times, now " +
                              std::to_string(info.width) + "x" + std::to_string(info.height)});
        if (drew)
            checks.push_back({"vulkan island", run.chunksDrawn > 0,
                              run.chunksDrawn > 0
                                  ? std::to_string(run.chunksDrawn) + " chunks in " +
                                        std::to_string(run.terrainDraws) + " draw calls"
                              : run.islandError.empty() ? "no chunk of it in view"
                                                        : run.islandError});
        if (drew)
        {
            // Each picture still draws every train part once.
            const int trainDraws = run.rideDraws - run.trackDraws;
            const bool rode = run.trainParts > 0 && run.trackDraws > 0 &&
                              (trainDraws == run.trainParts ||
                               (run.seaDrawn && trainDraws == 2 * run.trainParts));
            checks.push_back({"vulkan ride", rode && run.rideError.empty(),
                              !run.rideError.empty()
                                  ? run.rideError
                                  : std::to_string(run.rideDraws) + " draw calls: track in " +
                                        std::to_string(run.trackDraws) + ", " +
                                        std::to_string(run.trainParts) + " train parts" +
                                        (run.seaDrawn ? ", in each of the sea's pictures" : "")});
            // step 10a: the track stands on its trestles, worked out from
            // the island's grid
            checks.push_back({"vulkan trestles", run.trestleDraws > 0,
                              run.trestleDraws > 0      ? std::to_string(run.trestleDraws) +
                                                              " draw calls for the track's trestles"
                              : run.islandError.empty() ? "none drawn"
                                                        : run.islandError});
        }
        if (drew)
            // ADR 0037: not every card can, and the game needs it for the RT
            // options alone: either is as it should be
            checks.push_back({"vulkan ray tracing", true,
                              run.rayTracing ? "this graphics card can (the RT options)"
                                             : "not on this graphics card: drawn without"});
        if (drew)
            // step 10b: the windmill's sails, the animals, the balloons and
            // the petals, given again every frame
            checks.push_back({"vulkan moving scenery",
                              run.movingDraws > 0 && run.movingError.empty(),
                              !run.movingError.empty() ? run.movingError
                              : run.movingDraws > 0
                                  ? std::to_string(run.movingDraws) +
                                        " draw calls for the windmill, animals, balloons and petals"
                                  : "none drawn"});
        if (drew)
            // step 10c: the special materials (the rails' steel, the carts'
            // iron, the island's gold, gems, ice ...) tagged for sun.frag;
            // step 10d: with the sea's pictures their reflections traced
            // on screen (Reflections Screen)
            checks.push_back(
                {"vulkan materials",
                 run.sunLit && run.materialDraws > 0 && (!run.postDrawn || run.materialPasses > 0),
                 !run.sunLit              ? "not lit by the sun"
                 : run.materialDraws <= 0 ? "none drawn"
                 : !run.postDrawn
                     ? std::to_string(run.materialDraws) + " draw calls of special materials"
                 : run.materialPasses <= 0 ? "their reflections were not traced on screen"
                                           : std::to_string(run.materialDraws) +
                                                 " draw calls of special materials, their "
                                                 "reflections traced on screen"});
        if (drew)
            checks.push_back(
                {"vulkan sun",
                 run.sunLit && run.sunError.empty() && run.shadowPasses >= 1 &&
                     (run.farMapsDrawn >= 1 || !run.coarseMap),
                 !run.sunError.empty()
                     ? run.sunError
                     : std::to_string(run.shadowPasses) + " shadow maps a frame (" +
                           std::to_string(run.shadowDraws) + " draws), " +
                           (run.coarseMap
                                ? "the far one drawn " + std::to_string(run.farMapsDrawn) + " times"
                                : std::string("no far one (out of memory)"))});
        if (drew)
            checks.push_back({"vulkan sea", run.seaDrawn && run.seaError.empty(),
                              !run.seaError.empty() ? run.seaError
                              : run.seaDrawn ? std::to_string(run.seaQuads) + " quads, " +
                                                   std::to_string(run.seaDraws) +
                                                   " draws into its reflection and scene (HDR)"
                                             : std::string("not drawn (it needs the sun)")});
        // step 8c: with the sea, the sea floor (a second VulkanTerrain) and
        // its life (VulkanSeaLife), drawn into the sea's pictures
        if (drew && run.seaDrawn)
            checks.push_back(
                {"vulkan sea floor",
                 run.seaFloorError.empty() && run.seaFloorChunks > 0 && run.seaLifeBoxes > 0,
                 !run.seaFloorError.empty()
                     ? run.seaFloorError
                     : std::to_string(run.seaFloorChunks) + " chunks in " +
                           std::to_string(run.seaFloorDraws) + " draws; sea life " +
                           std::to_string(run.seaLifeBoxes) + " boxes in one instanced draw"});
        // step 8e: the island's ponds, streams and falls, drawn as the sea is
        if (drew && run.seaDrawn)
            checks.push_back(
                {"vulkan land water", run.landWaterDraws > 0,
                 (run.landWaterDraws > 0 ? std::to_string(run.landWaterDraws) +
                                               " draws with the sea's shaders, after the sea"
                                         : std::string("none in view")) +
                     "; glass " + std::to_string(run.seeThroughDraws) + " draws (step 9c)"});
        // step 9a: the bloom (its bright part and three blurs), the god rays
        // when the sun is in the picture, the night glow at night
        if (drew && run.seaDrawn)
            checks.push_back({"vulkan bloom", run.bloomPasses == 1 + 2 * SeaPlan::kBloomBlurs,
                              std::to_string(run.bloomPasses) + " full screen passes" +
                                  (run.godRays ? ", the god rays" : ", no god rays in view") +
                                  ", night glow " + std::to_string(run.murkPasses) + " passes"});
        // step 9b: the ambient occlusion (its picture, the blur across and
        // down, the multiply into the scene); the wet ground only in the rain
        if (drew && run.seaDrawn)
            checks.push_back({"vulkan ssao", run.aoPasses == 4,
                              std::to_string(run.aoPasses) + " full screen passes" +
                                  (run.wetDrawn ? ", the wet ground" : ", the ground dry")});
        // the runs that measure frames in flight count towards validation too
        int errors = info.validationErrors, warnings = info.validationWarnings;
        if (drew && run.seaDrawn)
            checks.push_back(wavesCheck(settings, errors, warnings));
        if (drew)
            checks.push_back(framesInFlightCheck(settings, errors, warnings));
        checks.push_back({"vulkan validation", errors == 0,
                          info.validation
                              ? std::to_string(errors) + " errors, " + std::to_string(warnings) +
                                    " warnings" +
                                    (info.syncValidation ? " (synchronisation checked too)" : "")
                              : "the validation layer is not installed (Vulkan SDK); not checked"});
    }
    return AppControl::report(checks, stdout);
}

// The program is a windowed one on Windows (CMakeLists.txt), which has no
// console of its own. Started from a terminal, it writes there; output sent to
// a file or a pipe goes on as it is, and a double click has neither.
static void useTerminal()
{
#ifdef _WIN32
    const bool noOutput = _fileno(stdout) < 0;
    const bool noErrors = _fileno(stderr) < 0;
    if ((!noOutput && !noErrors) || !AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    FILE *stream = nullptr;
    if (noOutput)
        freopen_s(&stream, "CONOUT$", "w", stdout);
    if (noErrors && freopen_s(&stream, "CONOUT$", "w", stderr) == 0)
        setvbuf(stderr, nullptr, _IONBF, 0);
#endif
}

int main(int argc, char **argv)
{
    useTerminal();
    AppControl::Options options;
    std::string error;
    std::vector<std::string> args = utf8Arguments(argc, argv);
    std::vector<char *> argPointers;
    for (std::string &arg : args)
        argPointers.push_back(arg.data());
    if (!AppControl::parse(static_cast<int>(argPointers.size()), argPointers.data(), options,
                           error))
    {
        fprintf(stderr, "%s\n%s", error.c_str(), AppControl::usage());
        return AppControl::kUsage;
    }
    if (options.mode == AppControl::Mode::Version)
    {
        printf("RollerCoasters %s\n", ROLLERCOASTERS_VERSION);
        return AppControl::kPass;
    }
    if (options.mode == AppControl::Mode::Help)
    {
        printf("%s", AppControl::usage());
        return AppControl::kPass;
    }
    const bool automated = options.mode != AppControl::Mode::Gui;
    makeAbsolute(options.output);
    makeAbsolute(options.track);
    makeAbsolute(options.texturePack);
    if (!automated)
        printf("CS559 Train Assignment\n");
    useExeFolderForTrackFiles();

    // The renderer: --renderer if given, else the one chosen in Options
    // (data/options.txt); the automated runs draw with OpenGL unless told.
    SavedOptions saved;
    saved.loadFile();
    // (--journey is only there with Vulkan)
    AppControl::Renderer renderer = options.rendererGiven ? options.renderer
                                    : options.journeyAt >= 0 || options.tests()
                                        ? AppControl::Renderer::Vulkan
                                    : automated ? AppControl::Renderer::OpenGL
                                                : saved.renderer;
    if (renderer == AppControl::Renderer::Vulkan && options.mode == AppControl::Mode::Doctor)
        return vulkanDoctor(AppControl::environmentChecks());
    std::string rendererNote; // shown once the window is up
    // A renderer that fails should not greet every start: OpenGL from the
    // next run on too (unless --renderer chose it for this run only).
    const auto backToOpenGL = [&]() {
        if (!options.rendererGiven)
        {
            saved.loadFile(); // with what this run changed in Options
            saved.renderer = AppControl::Renderer::OpenGL;
            saved.saveFile();
        }
    };

    int result = AppControl::kPass;
    if (options.mode == AppControl::Mode::Doctor)
        result = AppControl::report(AppControl::environmentChecks(), stdout);

    TrainWindow tw;
    tw.automated = automated;
    tw.visibleBenchmark = options.mode == AppControl::Mode::Benchmark &&
                          environmentSays("ROLLERCOASTERS_VISIBLE_BENCHMARK", "1");
    tw.vulkanValidation = options.mode == AppControl::Mode::Doctor ||
                          options.mode == AppControl::Mode::Screenshot ||
                          environmentSays("ROLLERCOASTERS_VULKAN_VALIDATION", "1");
    if (automated)
        tw.materials = Materials::Table(); // the defaults, not a slider moved on this computer
    else
    {
        // Video Settings as saved; the first time, Medium on a processor's
        // own graphics (the card Vulkan would choose: a discrete one when
        // there is one, as the driver hands OpenGL)
        bool integrated = false;
        if (!tw.savedOptions.graphicsSaved)
        {
            const VulkanProbe::Report cards = VulkanProbe::probe();
            integrated = cards.chosen >= 0 && cards.gpus[static_cast<size_t>(cards.chosen)].kind ==
                                                  VulkanProbe::Kind::Integrated;
        }
        tw.useSavedGraphics(integrated);
    }
    // NGX and Streamline must be selected before GLFW creates the Vulkan surface.
    const int dlss = options.video.get(&GraphicsSettings::dlss);
    if (dlss >= 0)
        tw.settings.graphics.dlss = dlss;
    const int generation = options.video.get(&GraphicsSettings::frameGeneration);
    if (generation >= 0)
        tw.settings.graphics.frameGeneration = generation;
    bool opened = tw.open(error, renderer == AppControl::Renderer::Vulkan);
    if (!opened && renderer == AppControl::Renderer::Vulkan && !automated)
    {
        rendererNote = "Vulkan could not start:\n" + error + "\n\nRenderer is set back to OpenGL.";
        backToOpenGL();
        // (the window read the choice when it was made: Options > Video Settings
        // shows OpenGL too)
        if (!options.rendererGiven)
            tw.savedOptions.renderer = AppControl::Renderer::OpenGL;
        opened = tw.open(error);
    }
    if (!opened)
    {
        if (automated)
            AppControl::report({{"window", false, error}}, stdout);
        else
            tellPerson(error, false);
        return AppControl::kFail;
    }
    if (!tw.applyOptions(options, error))
    {
        AppControl::report({{"options", false, error}}, stdout);
        return AppControl::kFail;
    }
    tw.trainView->startAutomation(automated ? &options : nullptr);
    // A person starts on the title screen; a check goes straight to the ride,
    // with a game menu screen open over it when --menu asks for one.
    if (!automated && options.tourAt < 0 && options.journeyAt < 0 && !options.tests())
    {
        tw.menu.show(tw, GameMenu::Screen::Title);
        if (!rendererNote.empty())
            tw.menu.notify(tw, "Renderer", rendererNote);
    }
    else if (options.menu != AppControl::Menu::None)
    {
        static const GameMenu::Screen kScreens[] = {
            GameMenu::Screen::None,       GameMenu::Screen::Pause,
            GameMenu::Screen::Ride,       GameMenu::Screen::Camera,
            GameMenu::Screen::Track,      GameMenu::Screen::Video,
            GameMenu::Screen::World,      GameMenu::Screen::Controls,
            GameMenu::Screen::Materials,  GameMenu::Screen::VideoLight,
            GameMenu::Screen::VideoWater, GameMenu::Screen::VideoScaling,
            GameMenu::Screen::VideoRays};
        tw.menu.show(tw, GameMenu::Screen::None); // riding: Back leads to the game menu
        tw.menu.show(tw, kScreens[static_cast<int>(options.menu)]);
    }
    tw.run();
    if (!tw.vulkanError.empty()) // Vulkan failed while drawing: said once, then OpenGL
    {
        backToOpenGL();
        if (automated)
            AppControl::report({{"vulkan", false, tw.vulkanError}}, stdout);
        else
            tellPerson("Vulkan stopped drawing:\n" + tw.vulkanError +
                           "\n\nRenderer is set back to OpenGL.",
                       true);
        return AppControl::kFail;
    }
    if (!automated)
    {
        if (tw.restartAsked && !restartProgram())
            tellPerson("Could not start the program again; start it yourself.", true);
        return AppControl::kPass;
    }
    if (tw.trainView->automationResult < 0)
        return AppControl::kFail; // the window was closed before the check finished
    // a doctor's folder failure still fails the run
    return result != AppControl::kPass ? result : tw.trainView->automationResult;
}
