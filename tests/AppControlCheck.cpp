// Checks the command line the verification scripts drive: parsing and its
// errors, the track file check against the real CTrack reader, the PNG writer
// read back by the program's own PNG decoder, the drawn-frame test, and the
// doctor's folder checks in an isolated folder.
#include "AppControl.h"
#include "Expect.h"
#include "TexturePack.h"
#include "Track.H"
#include "Utilities/Utf8File.H"

#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
bool parses(std::vector<const char *> args, AppControl::Options &options, std::string &error)
{
    args.insert(args.begin(), "RollerCoasters");
    error.clear();
    return AppControl::parse(static_cast<int>(args.size()), args.data(), options, error);
}

bool refused(std::vector<const char *> args)
{
    AppControl::Options options;
    std::string error;
    return !parses(args, options, error) && !error.empty();
}

void writeText(const fs::path &path, const char *text)
{
    FILE *fp = openUtf8(path.u8string().c_str(), "w");
    if (fp)
    {
        std::fputs(text, fp);
        std::fclose(fp);
    }
}

std::vector<unsigned char> readFile(const fs::path &path)
{
    std::vector<unsigned char> bytes;
    FILE *fp = openUtf8(path.u8string().c_str(), "rb");
    if (!fp)
        return bytes;
    unsigned char buffer[4096];
    size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof buffer, fp)) > 0)
        bytes.insert(bytes.end(), buffer, buffer + n);
    std::fclose(fp);
    return bytes;
}

// A picture with something in it: a gradient with a few boxes.
std::vector<unsigned char> scene(int width, int height)
{
    std::vector<unsigned char> rgb(static_cast<size_t>(width * height * 3));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            unsigned char *p = &rgb[static_cast<size_t>((y * width + x) * 3)];
            const bool box = (x / 20 + y / 20) % 3 == 0;
            p[0] = static_cast<unsigned char>(box ? 200 : x * 255 / width);
            p[1] = static_cast<unsigned char>(box ? 60 : y * 255 / height);
            p[2] = static_cast<unsigned char>(box ? 30 : 120);
        }
    return rgb;
}
} // namespace

int main()
{
    using AppControl::Camera;
    using AppControl::Mode;
    using AppControl::Switch;

    AppControl::Options options;
    std::string error;

    expect(parses({}, options, error) && options.mode == Mode::Gui,
           "no arguments opens the window");
    expect(parses({"--version"}, options, error) && options.mode == Mode::Version, "--version");
    expect(parses({"--doctor"}, options, error) && options.mode == Mode::Doctor, "--doctor");
    expect(parses({"--screenshot", "out.png", "--camera", "fly",  "--scenery", "off",
                   "--light",      "on",      "--rain",   "on",   "--time",    "18.5",
                   "--u",          "3",       "--frames", "8",    "--size",    "800x600",
                   "--track",      "t.txt",   "--pack",   "p.zip"},
                  options, error) &&
               options.mode == Mode::Screenshot && options.output == "out.png" &&
               options.camera == Camera::Fly && options.scenery == Switch::Off &&
               options.video.get(&GraphicsSettings::lighting) == 1 && options.rain == Switch::On &&
               options.water == Switch::Keep && options.time == 18.5f && options.trainU == 3.0f &&
               options.frames == 8 && options.width == 800 && options.height == 600 &&
               options.track == "t.txt" && options.texturePack == "p.zip",
           "--screenshot with every scene option");
    expect(parses({"--benchmark", "perf.txt", "--camera", "train"}, options, error) &&
               options.mode == Mode::Benchmark && options.output == "perf.txt" &&
               options.frames == AppControl::kBenchmarkFrames && options.camera == Camera::Train,
           "--benchmark measures 300 frames unless told");
    expect(parses({"--frames", "50", "--benchmark", "perf.txt"}, options, error) &&
               options.mode == Mode::Benchmark && options.frames == 50,
           "--benchmark takes --frames");
    expect(parses({"--screenshot", "a.png"}, options, error) && options.frames == 5,
           "--screenshot still draws 5 frames");
    expect(parses({"--track", "t.txt"}, options, error) && options.mode == Mode::Gui &&
               options.track == "t.txt",
           "scene options also work when the window stays open");

    expect(
        parses({"--screenshot", "a.png", "--adaptive", "off", "--samples", "on"}, options, error) &&
            options.adaptive == Switch::Off && options.samples == Switch::On,
        "--adaptive and --samples switch the track's subdivision and its samples");
    expect(parses({"--smooth-train", "3", "--cage", "on"}, options, error) &&
               options.smoothTrain == 3 && options.cage == Switch::On &&
               parses({"--smooth-train", "off"}, options, error) && options.smoothTrain == 0 &&
               options.cage == Switch::Keep,
           "--smooth-train and --cage set the train's subdivision");
    expect(!parses({"--smooth-train", "4"}, options, error) &&
               !parses({"--smooth-train", "on"}, options, error),
           "--smooth-train takes off, 1, 2 or 3");
    expect(parses({"--track", "t.txt"}, options, error) && options.smoothTrain == -1 &&
               options.adaptive == Switch::Keep && options.samples == Switch::Keep,
           "the track's subdivision is left alone unless told");
    expect(parses({"--screenshot", "a.png", "--fly", "-120,450.5,80,270,-40"}, options, error) &&
               options.flyPose && options.camera == Camera::Fly && options.fly[0] == -120.0f &&
               options.fly[1] == 450.5f && options.fly[2] == 80.0f && options.fly[3] == 270.0f &&
               options.fly[4] == -40.0f,
           "--fly places the Fly camera and picks it");
    expect(parses({"--camera", "fly", "--fly", "0,100,0,0,0"}, options, error) && options.flyPose,
           "--fly goes with --camera fly");
    expect(parses({"--track", "t.txt"}, options, error) && !options.flyPose,
           "the Fly camera is left where it is unless told");
    expect(refused({"--camera", "world", "--fly", "0,100,0,0,0"}), "--fly with another camera");
    expect(refused({"--fly", "0,100,0,0"}), "--fly needs five numbers");
    expect(refused({"--fly", "0,100,0,0,0,1"}), "... no more");
    expect(refused({"--fly", "0,100,0,0,95"}), "... and a pitch within 89 degrees");
    expect(refused({"--fly", "0,100,0,400,0"}), "... and a yaw within a turn either way");
    expect(refused({"--fly", "0,,0,0,0"}), "... each one a number");
    expect(parses({"--screenshot", "a.png", "--menu", "track"}, options, error) &&
               options.menu == AppControl::Menu::Track,
           "--menu opens a game menu screen for the screenshot");
    expect(refused({"--menu", "inventory"}), "an unknown menu screen is refused");
    expect(parses({"--screenshot", "a.png", "--menu", "materials"}, options, error) &&
               options.menu == AppControl::Menu::Materials,
           "--menu materials opens Video Settings > Materials");
    const std::pair<const char *, AppControl::Menu> pages[] = {
        {"video-light", AppControl::Menu::VideoLight},
        {"video-water", AppControl::Menu::VideoWater},
        {"video-scaling", AppControl::Menu::VideoScaling},
        {"video-rays", AppControl::Menu::VideoRays}};
    for (const auto &page : pages)
        expect(parses({"--screenshot", "a.png", "--menu", page.first}, options, error) &&
                   options.menu == page.second,
               "--menu opens each page of Video Settings");
    expect(parses({"--screenshot", "a.png", "--headlight", "off"}, options, error) &&
               options.video.get(&GraphicsSettings::headlight) == 0,
           "--headlight off: Video Settings > Headlight");
    expect(refused({"--headlight", "bright"}), "... on or off only");
    // ADR 0037
    expect(parses({"--screenshot", "a.png", "--ray-shadows", "on"}, options, error) &&
               options.video.get(&GraphicsSettings::rayShadows) == 1,
           "--ray-shadows on: Video Settings > RT Shadows");
    expect(refused({"--ray-shadows", "high"}), "... on or off only");
    expect(parses({"--screenshot", "a.png", "--ray-reflections", "on"}, options, error) &&
               options.video.get(&GraphicsSettings::rayReflections) == 1 &&
               options.video.get(&GraphicsSettings::rayShadows) < 0,
           "--ray-reflections on: Video Settings > RT Reflections, that alone");
    expect(parses({"--screenshot", "a.png", "--ray-light", "on"}, options, error) &&
               options.video.get(&GraphicsSettings::rayLight) == 1 &&
               options.video.get(&GraphicsSettings::rayReflections) < 0,
           "--ray-light on: Video Settings > RT Indirect Light");
    expect(parses({"--screenshot", "a.png", "--frame-generation", "on"}, options, error) &&
               options.video.get(&GraphicsSettings::frameGeneration) == 1 &&
               options.video.get(&GraphicsSettings::dlss) < 0 &&
               refused({"--frame-generation", "1x"}) && refused({"--frame-generation", "7x"}),
           "legacy Frame Generation on requests 2x independently of DLSS");
    for (int count = 1; count <= 5; ++count)
        expect(parses({"--screenshot", "a.png", "--frame-generation",
                       (std::to_string(count + 1) + "x").c_str()},
                      options, error) &&
                   options.video.get(&GraphicsSettings::frameGeneration) == count,
               "fixed multiplier maps to the number of generated frames");
    expect(parses({"--screenshot", "a.png", "--dlss", "dlaa"}, options, error) &&
               options.video.get(&GraphicsSettings::dlss) == 1 &&
               options.video.get(&GraphicsSettings::renderScale) < 0 &&
               refused({"--dlss", "turbo"}),
           "DLAA leaves Render Scale alone, invalid mode rejected");
    expect(parses({"--screenshot", "a.png", "--path-tracing", "on"}, options, error) &&
               options.video.get(&GraphicsSettings::pathTracing) == 1 &&
               options.video.get(&GraphicsSettings::rayLight) < 0,
           "--path-tracing on: Video Settings > Path Tracing");
    expect(parses({"--screenshot", "a.png", "--materials", "sky"}, options, error) &&
               options.materials == 1,
           "--materials sky: reflections of the sky only");
    expect(parses({"--screenshot", "a.png", "--materials", "screen"}, options, error) &&
               options.materials == 2,
           "--materials screen: the sky and what is on screen traced");
    expect(parses({"--screenshot", "a.png", "--materials", "off"}, options, error) &&
               options.materials == 0,
           "--materials off: no special materials at all");
    expect(parses({"--screenshot", "a.png"}, options, error) && options.materials < 0,
           "no --materials keeps the setting");
    expect(refused({"--materials", "shiny"}), "an unknown --materials is refused");
    expect(parses({"--screenshot", "a.png", "--waves", "equation"}, options, error) &&
               options.waves == 2,
           "--waves picks World > Waves");
    expect(parses({"--screenshot", "a.png", "--waves", "blend"}, options, error) &&
               options.waves == 3,
           "--waves blend picks Blend");
    expect(parses({"--screenshot", "a.png"}, options, error) && options.waves < 0,
           "the waves are left alone unless told");
    expect(refused({"--waves", "tsunami"}), "an unknown wave model is refused");
    expect(parses({"--screenshot", "a.png", "--style", "sketch"}, options, error) &&
               options.style == 2,
           "--style picks Video Settings > Style");
    expect(parses({"--screenshot", "a.png", "--style", "painterly"}, options, error) &&
               options.style == 3,
           "--style painterly is the last style");
    expect(parses({"--screenshot", "a.png"}, options, error) && options.style < 0,
           "the style is left alone unless told");
    expect(refused({"--style", "cubist"}), "an unknown style is refused");
    expect(parses({"--screenshot", "a.png", "--reflect", "sky"}, options, error) &&
               options.reflect == 1,
           "--reflect sky picks the sky map alone (World > Reflect)");
    expect(parses({"--screenshot", "a.png", "--reflect", "scene"}, options, error) &&
               options.reflect == 0,
           "--reflect scene picks the scene drawn in passes");
    expect(parses({"--screenshot", "a.png"}, options, error) && options.reflect < 0,
           "the water's optics are left alone unless told");
    expect(refused({"--reflect", "mirror"}), "an unknown --reflect is refused");
    expect(parses({"--track", "t.txt"}, options, error) &&
               options.renderer == AppControl::Renderer::OpenGL,
           "OpenGL draws unless told");
    expect(parses({"--renderer", "vulkan"}, options, error) &&
               options.renderer == AppControl::Renderer::Vulkan &&
               parses({"--renderer", "opengl"}, options, error) &&
               options.renderer == AppControl::Renderer::OpenGL,
           "--renderer picks OpenGL or Vulkan");
    expect(refused({"--renderer", "directx"}), "an unknown renderer is refused");
    expect(parses({"--renderer", "opengl"}, options, error) && options.rendererGiven &&
               parses({"--doctor"}, options, error) && !options.rendererGiven,
           "--renderer is noted as given, so it goes before the saved choice");
    expect(parses({"--renderer", "vulkan", "--screenshot", "a.png"}, options, error) &&
               parses({"--renderer", "vulkan", "--benchmark", "b.txt"}, options, error) &&
               parses({"--renderer", "vulkan", "--doctor"}, options, error),
           "Vulkan draws the game, so it takes --screenshot and --benchmark as well as --doctor");
    expect(refused({"--frobnicate"}), "an unknown option is refused");
    expect(refused({"stray"}), "a stray argument is refused");
    expect(refused({"--screenshot"}), "an option without its value is refused");
    expect(parses({"--tour-at", "84.5"}, options, error) && options.tourAt == 84.5f,
           "cinematic preview");
    expect(parses({"--tour-elapsed", "133", "--director"}, options, error) && options.tourElapsed &&
               options.tourAt == 133 && options.director && refused({"--tour-elapsed", "-1"}) &&
               refused({"--tour-at", "5", "--tour-elapsed", "10"}) &&
               refused({"--tour-elapsed", "1", "--tour-at", "0"}),
           "elapsed ride time and cue are exclusive");
    expect(parses({"--director", "--tour-at", "0"}, options, error) && options.director,
           "auto camera");
    expect(refused({"--director"}) &&
               refused({"--director", "--tour-at", "0", "--camera", "train"}) &&
               refused({"--director", "--tour-at", "0", "--camera", "chase"}),
           "reject conflicting director options");
    expect(parses({"--tour-at", "81.8", "--camera", "chase"}, options, error) &&
               options.camera == Camera::Chase && options.tourAt == 81.8f,
           "cinematic chase preview");
    expect(parses({"--tour-at", "41.7", "--fly", "0,100,0,0,0"}, options, error) &&
               options.camera == Camera::Fly && options.flyPose &&
               refused({"--tour-at", "41.7", "--director", "--fly", "0,100,0,0,0"}),
           "tour spectator preview needs an explicit pose without director");
    expect(refused({"--tour-at", "0", "--camera", "world"}) &&
               refused({"--camera", "fly", "--tour-at", "0"}) &&
               refused({"--tour-at", "0", "--camera", "top"}),
           "cinematic mode rejects non-ride cameras");
    expect(parses({"--tour-at", "124"}, options, error) && refused({"--tour-at", "125"}) &&
               refused({"--tour-at", "4", "--u", "2"}),
           "reject unknown or conflicting tour positions");
    expect(parses({"--journey", "40"}, options, error) && options.journeyAt == 40.0f &&
               parses({"--benchmark", "b.txt", "--journey", "0"}, options, error),
           "the archipelago, played by itself");
    expect(parses({"--journey-ride", "3"}, options, error) && options.journeyRide &&
               options.journeyAt == 3 && refused({"--journey-ride", "3", "--journey", "2"}) &&
               refused({"--journey", "2", "--journey-ride", "3"}) &&
               refused({"--journey-ride", "61"}) && refused({"--journey-ride", "-1"}),
           "journey ride has a separate bounded preview");
    expect(refused({"--journey", "-1"}) && refused({"--journey", "4", "--camera", "chase"}) &&
               refused({"--journey", "4", "--time", "12"}) &&
               refused({"--renderer", "opengl", "--journey", "4"}) &&
               refused({"--journey", "4", "--tour-at", "4"}),
           "which has a track, a camera and an hour of its own");
    expect(parses({"--test-mode"}, options, error) && options.testMode && options.tests() &&
               parses({"--journey", "4", "--test-mode"}, options, error) &&
               parses({"--screenshot", "a.png", "--test-steps", "tunnel-outside,view,w,2.5,_"},
                      options, error) &&
               !options.testMode && options.tests(),
           "the test mode, and its buttons by name");
    expect(
        parses({"--journey-ride", "15", "--test-steps", "left-down,0.5,left-up,2"}, options, error),
        "the ride preview can exercise holding and releasing the left mouse button");
    expect(parses({"--screenshot", "a.png", "--test-steps",
                   "to-bell,at=1/-2.5/3,turn=-90,tilt=4,e,2,e,m,-,page=3"},
                  options, error) &&
               refused({"--test-steps", "at=1/2"}) && refused({"--test-steps", "turn=1/2"}) &&
               refused({"--test-steps", "turn=x"}) && refused({"--test-steps", "yaw=3"}) &&
               refused({"--test-steps", "x"}),
           "where one stands and looks, the hands, the map, and a page of it");
    expect(refused({"--test-steps", "tunnel-outsid"}) && refused({"--test-steps", ""}) &&
               refused({"--test-steps"}) && refused({"--test-mode", "--track", "t.txt"}) &&
               refused({"--renderer", "opengl", "--test-mode"}) &&
               refused({"--test-mode", "--tour-at", "4"}),
           "of the archipelago only, and only those there are");
    expect(refused({"--camera", "side"}), "an unknown camera is refused");
    expect(refused({"--scenery", "yes"}), "a switch takes on or off");
    expect(refused({"--time", "25"}) && refused({"--time", "noon"}), "the hour is 0 to 24");
    expect(refused({"--frames", "0"}) && refused({"--frames", "2.5"}), "frames are 1 to 600");
    expect(refused({"--size", "800"}) && refused({"--size", "10x10"}), "the size is WxH, not tiny");
    expect(refused({"--doctor", "--screenshot", "a.png"}), "one mode at a time");
    expect(refused({"--screenshot", "a.png", "--benchmark", "b.txt"}), "screenshot or benchmark");
    expect(refused({"--benchmark"}), "--benchmark needs a file");
    expect(refused({"--version", "--track", "t.txt"}), "--version takes nothing else");
    expect(std::string(AppControl::usage()).find("--doctor") != std::string::npos,
           "the usage lists --doctor");

    const fs::path folder = fs::temp_directory_path() / "rollercoasters-appcontrol-check";
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    fs::create_directories(folder);

    // track files: what the check accepts, the real reader loads
    const fs::path good = folder / "good.txt";
    writeText(good, "4\n0 5 0\n10 5 0 0 1 0\n10 5 10\n0 5 10\n");
    expect(AppControl::checkTrackFile(good.u8string(), error), "a well formed track passes");
    {
        CTrack track;
        std::string readError;
        expect(track.readPoints(good.u8string().c_str(), readError) && track.points.size() == 4,
               "and CTrack::readPoints() loads all of it");
    }
    struct Bad
    {
        const char *name;
        const char *text;
        const char *what;
    } bad[] = {
        {"empty.txt", "", "an empty file fails"},
        {"three.txt", "3\n0 0 0\n1 0 0\n2 0 0\n", "fewer than 4 points fails"},
        {"short.txt", "5\n0 0 0\n1 0 0\n2 0 0\n3 0 0\n", "fewer lines than the count fails"},
        {"words.txt", "4\n0 0 0\n1 0\n2 0 0\n3 0 0\n", "a line without x y z fails"},
    };
    for (const Bad &b : bad)
    {
        writeText(folder / b.name, b.text);
        expect(!AppControl::checkTrackFile((folder / b.name).u8string(), error) && !error.empty(),
               b.what);
        CTrack track;
        std::string readError;
        expect(!track.readPoints((folder / b.name).u8string().c_str(), readError) &&
                   !readError.empty(),
               "and CTrack::readPoints() refuses it too");
    }
    expect(!AppControl::checkTrackFile((folder / "missing.txt").u8string(), error),
           "a missing file fails");

    // the PNG writer, read back by the decoder texture packs use; 200x150 RGB
    // is more than one stored deflate block
    const int width = 200, height = 150;
    const std::vector<unsigned char> rgb = scene(width, height);
    const fs::path png = folder / "shot.png";
    expect(AppControl::writePng(png.u8string(), rgb, width, height, error), "the PNG is written");
    {
        int w = 0, h = 0;
        std::vector<unsigned char> rgba;
        const bool decoded = TexturePack::decodePng(readFile(png), w, h, rgba);
        bool same = decoded && w == width && h == height;
        for (size_t i = 0; same && i < static_cast<size_t>(width * height); ++i)
            same = rgba[i * 4] == rgb[i * 3] && rgba[i * 4 + 1] == rgb[i * 3 + 1] &&
                   rgba[i * 4 + 2] == rgb[i * 3 + 2] && rgba[i * 4 + 3] == 255;
        expect(same, "the PNG decodes to the same pixels, top row first");
    }
    expect(!AppControl::writePng((folder / "none" / "x.png").u8string(), rgb, width, height, error),
           "a PNG that cannot be written fails");
    {
        // RGBA (SeaParityCheck's made-up texture pack): the alpha kept
        std::vector<unsigned char> four(static_cast<size_t>(width * height * 4));
        for (size_t i = 0; i < four.size(); ++i)
            four[i] = static_cast<unsigned char>(i * 7 % 251);
        const fs::path alpha = folder / "alpha.png";
        int w = 0, h = 0;
        std::vector<unsigned char> rgba;
        const bool written = AppControl::writePng(alpha.u8string(), four, width, height, error, 4);
        expect(written && TexturePack::decodePng(readFile(alpha), w, h, rgba) && w == width &&
                   h == height && rgba == four,
               "an RGBA PNG decodes to the same pixels and alpha");
    }

    // the drawn-frame test
    const std::vector<unsigned char> cleared(static_cast<size_t>(width * height * 3), 77);
    expect(!AppControl::looksDrawn(AppControl::measure(cleared, width, height)),
           "a cleared window does not look drawn");
    std::vector<unsigned char> speck = cleared;
    for (size_t i = 0; i < 300; ++i)
        speck[i] = static_cast<unsigned char>(i);
    expect(!AppControl::looksDrawn(AppControl::measure(speck, width, height)),
           "a few odd pixels do not make a drawn frame");
    const AppControl::ImageStats drawn = AppControl::measure(rgb, width, height);
    expect(AppControl::looksDrawn(drawn) && drawn.width == width && drawn.colours >= 16,
           "a scene looks drawn");
    expect(AppControl::describe(drawn).find("200x150") == 0,
           "the description starts with the size");

    // the report and the doctor's folder checks
    expect(AppControl::report({{"a", true, "fine"}}, stdout) == AppControl::kPass &&
               AppControl::report({{"a", true, "fine"}, {"b", false, "broken"}}, stdout) ==
                   AppControl::kFail,
           "one failed check fails the report");
    const fs::path home = fs::current_path();
    fs::current_path(folder);
    std::vector<AppControl::Check> checks = AppControl::environmentChecks();
    expect(!checks.empty() && checks[0].name == "track folder" && !checks[0].ok,
           "without TrackFiles the doctor fails");
    fs::create_directories(folder / "TrackFiles");
    checks = AppControl::environmentChecks();
    expect(!checks.empty() && checks[0].ok && !fs::exists(folder / "TrackFiles" / ".doctor-probe"),
           "with TrackFiles it passes and leaves nothing behind");
    fs::current_path(home);

    fs::remove_all(folder, ignored);
    std::printf("%s\n", failures == 0 ? "all ok" : "some checks FAILED");
    return failures == 0 ? 0 : 1;
}
