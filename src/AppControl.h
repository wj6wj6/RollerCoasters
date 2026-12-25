/************************************************************************
     File:        AppControl.h

     Comment:     The command line for checking the program without
                  clicking through it (scripts/control-app.ps1 drives it):

                    --version            print the version
                    --doctor             check the folders, texture packs,
                                         OpenGL and the shader path
                    --screenshot <png>   draw a few frames, save the last
                                         one and say whether it looks drawn
                    --benchmark <txt>    draw frames back to back with the
                                         train running and no vsync, and
                                         write where their time went
                                         (PerfStats::report)

                    --renderer vulkan    draw the game with Vulkan
                                         (VulkanGame.h) instead of the
                                         saved choice (data/options.txt);
                                         with --doctor, the cards Vulkan
                                         offers and a check of the
                                         preview (VulkanPreview.h)

                  plus options that set up the scene first (--track,
                  --camera, --scenery, --time, ...; see usage()).

                  Parsing, the track file check, the picture check and the
                  PNG writer have no window or OpenGL, so
                  tests/AppControlCheck.cpp tests them. TrainWindow applies
                  the options; TrainView::finishAutomatedFrame() reads the
                  frame back and ends the run.

                  Exit codes: 0 every check passed, 1 a check failed,
                  2 the command line is wrong.

*************************************************************************/
#pragma once

#include <cstdio>
#include <string>
#include <vector>

namespace AppControl
{
enum class Mode
{
    Gui,
    Version,
    Help,
    Doctor,
    Screenshot,
    Benchmark
};

enum class Camera
{
    Keep,
    World,
    Train,
    Chase,
    Top,
    Fly
};

// A game menu screen open over the ride (--menu), to see it in a screenshot.
enum class Menu
{
    None,
    Pause,
    Ride,
    Camera,
    Track,
    Video, // Video Settings ("video", or "lighting" as before it)
    World,
    Controls,
    Materials // Video Settings > Materials...
};

// Which graphics API draws (--renderer, or Options > Video Settings > Renderer).
// OpenGL until Vulkan catches up (docs/adr/0022); Vulkan shows the preview.
enum class Renderer
{
    OpenGL,
    Vulkan
};

// An on/off switch in the menu: left as the program starts it, or set.
enum class Switch
{
    Keep,
    On,
    Off
};

struct Options
{
    Mode mode = Mode::Gui;
    Renderer renderer = Renderer::OpenGL;
    bool rendererGiven = false; // --renderer was given: it goes before the saved choice
    std::string output;         // --screenshot: the PNG to write; --benchmark: the report
    std::string track;          // --track: a track file to load instead of the Grand Tour
    std::string texturePack;    // --pack: a texture pack (.zip or folder)
    Camera camera = Camera::Keep;
    Switch scenery = Switch::Keep;
    // --graphics: Video Settings' preset (GraphicsSettings::Preset, not
    // Custom), set before the switches below; negative keeps it
    int graphics = -1;
    Switch light = Switch::Keep; // Video Settings > Lighting: shader (on) or classic (off)
    Switch water = Switch::Keep;
    Switch rain = Switch::Keep;
    // --shadows: Video Settings > Shadows (GraphicsSettings::Shadows: off,
    // low, medium, high, ultra; on is high), negative keeps it
    int shadows = -1;
    // --water-reflections: Video Settings > Water Reflections (a
    // GraphicsSettings::Level), negative keeps it
    int waterReflections = -1;
    int underwater =
        -1;        // --underwater: Video Settings > Underwater, 0 Fast, 1 Fancy, negative keeps it
    int ssao = -1; // --ssao: Video Settings > SSAO (a GraphicsSettings::Level), negative keeps it
    // --particles and --clouds: Video Settings > Particles and Clouds
    // (GraphicsSettings::Particles, ::Clouds), negative keeps them
    int particles = -1;
    int clouds = -1;
    // --render-scale: Video Settings > Render Scale, a percent of
    // GraphicsSettings::kRenderScales (50 to 100); negative keeps it
    int renderScale = -1;
    Switch headlight = Switch::Keep;      // Video Settings > Headlight (phase 3e: Classic's too)
    Switch rayShadows = Switch::Keep;     // --ray-shadows: Video Settings > RT Shadows (ADR 0037)
    Switch rayReflections = Switch::Keep; // --ray-reflections: ... > RT Reflections
    Switch rayLight = Switch::Keep;       // --ray-light: ... > RT Indirect Light
    Switch pathTracing = Switch::Keep;    // --path-tracing: ... > Path Tracing, and the time frozen
    Switch adaptive = Switch::Keep;       // Track > Adaptive
    Switch samples = Switch::Keep;        // Track > Samples
    // --smooth-train: Ride > Smooth Train, 0 off, else on and so many
    // subdivisions (Ride > Level); negative keeps it
    int smoothTrain = -1;
    Switch cage = Switch::Keep; // Ride > Cage
    Menu menu = Menu::None;     // --menu: a game menu screen left open
    int waves = -1;             // --waves: World > Waves (WaveModel), negative keeps it
    // --materials: the special materials off, or their reflections from the
    // sky only or traced on screen (Materials::Reflections); negative keeps it
    int materials = -1;
    int style = -1; // --style: Video Settings > Style (0 natural .. 3 painterly), negative keeps it
    int reflect = -1;   // --reflect: World > Reflect (0 scene, 1 sky), negative keeps it
    float time = -1.0f; // --time: hour of the day, 0..24; negative keeps it
    bool director = false;
    float tourAt = -1.0f; // authored cue, or elapsed seconds with --tour-elapsed
    bool tourElapsed = false;
    float trainU = -1.0f; // --u: where the train is; negative keeps it
    // --fly x,y,z,yaw,pitch: the Fly camera (it implies --camera fly) put
    // there, turned by yaw and pitch in degrees (FlyCam::setPose()), to see
    // the world from a given place, high over the sea for one
    bool flyPose = false;
    float fly[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    int frames = 5; // frames drawn before the screenshot is taken; --benchmark: measured (300)
    int width = 0;  // --size: the window, 0 keeps it
    int height = 0;
};

// --benchmark: frames drawn first and not measured (shaders compiling,
// textures arriving), and the frames measured unless --frames says.
const int kBenchmarkWarmUp = 30;
const int kBenchmarkFrames = 300;

// Exit codes.
const int kPass = 0;
const int kFail = 1;
const int kUsage = 2;

// Reads the command line. False, with a message for the user, if it is wrong.
bool parse(int argc, const char *const *argv, Options &options, std::string &error);
const char *usage();

// Does the file have the layout CTrack::readPoints() reads: a point count of
// 4 to 65535, then that many lines of at least three numbers? A second,
// independent reading of the format: AppControlCheck holds the two to the same
// answer, so a format change in one shows up.
bool checkTrackFile(const std::string &path, std::string &error);

struct Check
{
    std::string name;
    bool ok;
    std::string detail;
};

// The checks that need no window: the folder Load and Save use can be written
// and the texture packs that are found can be opened.
std::vector<Check> environmentChecks();

// Prints "PASS name: detail" or "FAIL name: detail" lines; kPass if all passed.
int report(const std::vector<Check> &checks, FILE *out);

// What a frame read back from the window looks like. rgb: 3 bytes a pixel,
// rows top first.
struct ImageStats
{
    int width = 0;
    int height = 0;
    double coverage = 0; // share of pixels unlike the most common colour
    int colours = 0;     // distinct colours at 4 bits a channel
    double meanLuma = 0; // 0..255
};
ImageStats measure(const std::vector<unsigned char> &rgb, int width, int height);
// A cleared but undrawn window is one colour; a drawn scene has many.
bool looksDrawn(const ImageStats &stats);
std::string describe(const ImageStats &stats);

// Writes rgb (3 bytes a pixel, rows top first) as an uncompressed PNG;
// channels 4: RGBA (the checks' made-up texture packs).
bool writePng(const std::string &path, const std::vector<unsigned char> &rgb, int width, int height,
              std::string &error, int channels = 3);
} // namespace AppControl
