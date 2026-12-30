/************************************************************************
     File:        AppControl.cpp

     Comment:     See AppControl.h.

*************************************************************************/

#include "AppControl.h"

#include "GraphicsSettings.h"
#include "JourneyTestMode.h"
#include "TexturePack.h"
#include "TrainModel.h"
#include "TourShow.h"
#include "Utilities/Utf8File.H"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <unordered_set>

namespace AppControl
{
namespace
{
bool readNumber(const char *text, float lo, float hi, float &value)
{
    char *end = nullptr;
    const double read = std::strtod(text, &end);
    if (end == text || *end != '\0' || !(read >= lo && read <= hi))
        return false;
    value = static_cast<float>(read);
    return true;
}

bool readSwitch(const char *text, Switch &value)
{
    if (std::strcmp(text, "on") == 0)
        value = Switch::On;
    else if (std::strcmp(text, "off") == 0)
        value = Switch::Off;
    else
        return false;
    return true;
}

bool readCamera(const char *text, Camera &value)
{
    static const struct
    {
        const char *name;
        Camera camera;
    } kCameras[] = {{"world", Camera::World},
                    {"train", Camera::Train},
                    {"chase", Camera::Chase},
                    {"top", Camera::Top},
                    {"fly", Camera::Fly}};
    for (const auto &c : kCameras)
        if (std::strcmp(text, c.name) == 0)
        {
            value = c.camera;
            return true;
        }
    return false;
}

bool readWaves(const char *text, int &value)
{
    static const char *const kWaves[] = {"gerstner", "heightmap", "equation", "blend"};
    for (int i = 0; i < 4; ++i)
        if (std::strcmp(text, kWaves[i]) == 0)
        {
            value = i;
            return true;
        }
    return false;
}

bool readStyle(const char *text, int &value)
{
    static const char *const kStyles[] = {"natural", "toon", "sketch", "painterly"};
    for (int i = 0; i < 4; ++i)
        if (std::strcmp(text, kStyles[i]) == 0)
        {
            value = i;
            return true;
        }
    return false;
}

// --materials: off, sky or screen (Materials::Reflections; off turns the
// materials off altogether).
bool readMaterials(const char *text, int &value)
{
    static const char *const kModes[] = {"off", "sky", "screen"};
    for (int i = 0; i < 3; ++i)
        if (std::strcmp(text, kModes[i]) == 0)
        {
            value = i;
            return true;
        }
    return false;
}

bool readMenu(const char *text, Menu &value)
{
    static const struct
    {
        const char *name;
        Menu menu;
    } kMenus[] = {{"pause", Menu::Pause},
                  {"ride", Menu::Ride},
                  {"camera", Menu::Camera},
                  {"track", Menu::Track},
                  {"video", Menu::Video},
                  {"lighting", Menu::Video},
                  {"world", Menu::World},
                  {"controls", Menu::Controls},
                  {"materials", Menu::Materials},
                  {"video-light", Menu::VideoLight},
                  {"video-water", Menu::VideoWater},
                  {"video-scaling", Menu::VideoScaling},
                  {"video-rays", Menu::VideoRays}};
    for (const auto &m : kMenus)
        if (std::strcmp(text, m.name) == 0)
        {
            value = m.menu;
            return true;
        }
    return false;
}

// Five numbers apart by commas: x, y, z (the Fly camera keeps itself within
// its bounds), yaw (-360 to 360 degrees) and pitch (-89 to 89 degrees).
bool readFly(const char *text, float fly[5])
{
    const float lo[5] = {-100000.0f, -100000.0f, -100000.0f, -360.0f, -89.0f};
    const float hi[5] = {100000.0f, 100000.0f, 100000.0f, 360.0f, 89.0f};
    const char *at = text;
    for (int i = 0; i < 5; ++i)
    {
        char *end = nullptr;
        const double read = std::strtod(at, &end);
        if (end == at || !(read >= lo[i] && read <= hi[i]))
            return false;
        fly[i] = static_cast<float>(read);
        if (*end != (i < 4 ? ',' : '\0'))
            return false;
        at = end + 1;
    }
    return true;
}

bool readSize(const char *text, int &width, int &height)
{
    char *end = nullptr;
    const long w = std::strtol(text, &end, 10);
    if (end == text || *end != 'x')
        return false;
    const char *rest = end + 1;
    const long h = std::strtol(rest, &end, 10);
    if (end == rest || *end != '\0' || w < 320 || h < 240 || w > 7680 || h > 4320)
        return false;
    width = static_cast<int>(w);
    height = static_cast<int>(h);
    return true;
}

bool readText(const char *text, std::string &value)
{
    value = text;
    return true;
}

bool readSmoothTrain(const char *text, int &value)
{
    const std::string level = text;
    value = level == "off" ? 0 : level[0] - '0';
    return level == "off" ||
           (level.size() == 1 && level[0] >= '1' && level[0] <= '0' + TrainModel::kMaxSubdivision);
}

bool readReflect(const char *text, int &value)
{
    const std::string name = text;
    value = name == "sky" ? 1 : 0;
    return name == "scene" || name == "sky";
}

// (each a button of the test mode, seconds, a key: w, a, s, d, e or m, or _ for
// the space bar and - for Shift; or where one stands and looks: at=x/y/z,
// turn=degrees, tilt=degrees; or the test mode open at a page of its: page=0)
bool readPlace(const std::string &word)
{
    const size_t is = word.find('=');
    const std::string what = word.substr(0, is);
    if (is == std::string::npos ||
        (what != "at" && what != "turn" && what != "tilt" && what != "page"))
        return false;
    int numbers = 0;
    std::istringstream all(word.substr(is + 1));
    for (std::string each; std::getline(all, each, '/'); ++numbers)
        if (float value = 0.0f; !readNumber(each.c_str(), -10000.0f, 10000.0f, value))
            return false;
    return numbers == (what == "at" ? 3 : 1);
}

bool readTestSteps(const char *text, std::string &value)
{
    value = text;
    std::istringstream words(value);
    for (std::string word; std::getline(words, word, ',');)
    {
        float seconds = 0.0f;
        if (word != "left-down" && word != "left-up" && !JourneyTestMode::find(word) &&
            !readNumber(word.c_str(), 0.0f, 600.0f, seconds) &&
            !(word.size() == 1 && std::strchr("wasdem_-", word[0])) && !readPlace(word))
            return false;
    }
    return !value.empty();
}

bool readGraphics(const char *text, int &value)
{
    GraphicsSettings::Preset preset = GraphicsSettings::Preset::High;
    const bool ok = GraphicsSettings::presetFromName(text, preset);
    value = static_cast<int>(preset);
    return ok;
}

bool readRenderer(const char *text, Options &options)
{
    const std::string name = text;
    options.renderer = name == "vulkan" ? Renderer::Vulkan : Renderer::OpenGL;
    options.rendererGiven = true;
    return name == "opengl" || name == "vulkan";
}

// --tour-at (an authored cue) or --tour-elapsed (seconds): one of them, once.
bool readTour(const char *text, bool elapsed, Options &options)
{
    options.tourElapsed = elapsed;
    return options.tourAt < 0 &&
           readNumber(text, 0.f, elapsed ? 3600.f : TourShow::duration, options.tourAt);
}

bool readFrames(const char *text, int &value)
{
    float frames = 0;
    const bool ok = readNumber(text, 1.0f, 600.0f, frames) &&
                    frames == static_cast<float>(static_cast<int>(frames));
    value = static_cast<int>(frames);
    return ok;
}

// What the program is run for: one of them at most.
struct ModeOption
{
    const char *name;
    Mode mode;
    bool writesFile; // the file's name follows
};
const ModeOption kModeOptions[] = {
    {"--version", Mode::Version, false},
    {"--help", Mode::Help, false},
    {"-h", Mode::Help, false},
    {"--doctor", Mode::Doctor, false},
    {"--screenshot", Mode::Screenshot, true},
    {"--benchmark", Mode::Benchmark, true},
};

// The options that set up the scene, each followed by its value. read()
// puts it in the options; false when it is a bad value.
struct ValueOption
{
    const char *name;
    bool (*read)(const char *value, Options &options);
};
const ValueOption kValueOptions[] = {
    {"--track", [](const char *v, Options &o) { return readText(v, o.track); }},
    {"--pack", [](const char *v, Options &o) { return readText(v, o.texturePack); }},
    {"--camera", [](const char *v, Options &o) { return readCamera(v, o.camera); }},
    {"--fly", [](const char *v, Options &o) { return o.flyPose = readFly(v, o.fly); }},
    {"--menu", [](const char *v, Options &o) { return readMenu(v, o.menu); }},
    {"--renderer", readRenderer},
    // World
    {"--scenery", [](const char *v, Options &o) { return readSwitch(v, o.scenery); }},
    {"--water", [](const char *v, Options &o) { return readSwitch(v, o.water); }},
    {"--waves", [](const char *v, Options &o) { return readWaves(v, o.waves); }},
    {"--reflect", [](const char *v, Options &o) { return readReflect(v, o.reflect); }},
    {"--rain", [](const char *v, Options &o) { return readSwitch(v, o.rain); }},
    {"--time", [](const char *v, Options &o) { return readNumber(v, 0.0f, 24.0f, o.time); }},
    // Video Settings (the details: GraphicsDetail::option)
    {"--graphics", [](const char *v, Options &o) { return readGraphics(v, o.graphics); }},
    {"--materials", [](const char *v, Options &o) { return readMaterials(v, o.materials); }},
    {"--style", [](const char *v, Options &o) { return readStyle(v, o.style); }},
    // Track and Ride
    {"--adaptive", [](const char *v, Options &o) { return readSwitch(v, o.adaptive); }},
    {"--samples", [](const char *v, Options &o) { return readSwitch(v, o.samples); }},
    {"--smooth-train", [](const char *v, Options &o) { return readSmoothTrain(v, o.smoothTrain); }},
    {"--cage", [](const char *v, Options &o) { return readSwitch(v, o.cage); }},
    {"--u", [](const char *v, Options &o) { return readNumber(v, 0.0f, 65535.0f, o.trainU); }},
    {"--tour-at", [](const char *v, Options &o) { return readTour(v, false, o); }},
    {"--tour-elapsed", [](const char *v, Options &o) { return readTour(v, true, o); }},
    {"--journey",
     [](const char *v, Options &o) {
         return !o.journeyRide && readNumber(v, 0.0f, 3600.0f, o.journeyAt);
     }},
    {"--journey-ride",
     [](const char *v, Options &o) {
         if (o.journeyAt >= 0 || !readNumber(v, 0.0f, 60.0f, o.journeyAt))
             return false;
         o.journeyRide = true;
         return true;
     }},
    {"--test-steps", [](const char *v, Options &o) { return readTestSteps(v, o.testSteps); }},
    // the run
    {"--frames", [](const char *v, Options &o) { return readFrames(v, o.frames); }},
    {"--size", [](const char *v, Options &o) { return readSize(v, o.width, o.height); }},
};

// The entry of kModeOptions or kValueOptions with this name, or null.
template <typename Option, size_t N>
const Option *findOption(const Option (&all)[N], const std::string &name)
{
    for (const Option &option : all)
        if (name == option.name)
            return &option;
    return nullptr;
}

// The same for an option of Video Settings' details (GraphicsDetail).
bool readDetail(const GraphicsDetail &detail, const char *text, Options &options)
{
    int value = 0;
    const bool ok = detail.readOption(text, value);
    options.video.set(detail, value);
    return ok;
}

// Options that are each right but do not go together. --fly implies
// --camera fly.
bool checkTogether(Options &options, std::string &error)
{
    if (options.flyPose)
    {
        if (options.camera != Camera::Keep && options.camera != Camera::Fly)
        {
            error = "--fly places the Fly camera: not with another --camera";
            return false;
        }
        options.camera = Camera::Fly;
    }
    if (options.director && (options.tourAt < 0 || options.camera != Camera::Keep))
    {
        error = "--director requires --tour-at or --tour-elapsed without --camera";
        return false;
    }
    if (options.tourAt >= 0 &&
        (options.menu != Menu::None ||
         (options.camera != Camera::Keep && options.camera != Camera::Train &&
          options.camera != Camera::Chase && !options.flyPose)))
    {
        error = "tour preview requires train, chase or explicit --fly pose and no menu";
        return false;
    }
    if (options.tourAt >= 0 && (!options.track.empty() || options.mode == Mode::Benchmark ||
                                options.trainU >= 0 || options.time >= 0))
    {
        error = "tour preview uses the Grand Tour clock and track";
        return false;
    }
    if ((options.journeyAt >= 0 || options.tests()) &&
        ((options.rendererGiven && options.renderer == Renderer::OpenGL) ||
         options.camera != Camera::Keep || options.menu != Menu::None || !options.track.empty() ||
         options.tourAt >= 0 || options.trainU >= 0 || options.time >= 0))
    {
        error = "--journey and --test-mode have their own track, train, camera and hour, on Vulkan";
        return false;
    }
    return true;
}

// Splits a line into words the way CTrack::readPoints() does.
int countWords(const char *line)
{
    int words = 0;
    bool inWord = false;
    for (const char *c = line; *c; ++c)
    {
        const bool space = *c == ' ' || *c == '\t' || *c == '\n' || *c == '\r';
        if (!space && !inWord)
            ++words;
        inWord = !space;
    }
    return words;
}

void put32(std::vector<unsigned char> &out, uint32_t v)
{
    out.push_back(static_cast<unsigned char>(v >> 24));
    out.push_back(static_cast<unsigned char>(v >> 16));
    out.push_back(static_cast<unsigned char>(v >> 8));
    out.push_back(static_cast<unsigned char>(v));
}

uint32_t crc32(const unsigned char *data, size_t size, uint32_t crc = 0)
{
    static uint32_t table[256];
    static bool made = false;
    if (!made)
    {
        for (uint32_t n = 0; n < 256; ++n)
        {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        made = true;
    }
    crc = ~crc;
    for (size_t i = 0; i < size; ++i)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

void putChunk(std::vector<unsigned char> &out, const char type[4],
              const std::vector<unsigned char> &data)
{
    put32(out, static_cast<uint32_t>(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    put32(out, crc32(&out[start], out.size() - start));
}

// The usage's lines for the options of Video Settings' details.
std::string detailsUsage()
{
    const std::string indent(22, ' ');
    std::string text, line;
    for (const GraphicsDetail &detail : GraphicsDetail::all())
    {
        if (!detail.option)
            continue;
        const std::string option =
            std::string("[") + detail.option + " " + detail.optionTakes() + "]";
        if (!line.empty() && indent.size() + line.size() + 1 + option.size() > 80)
        {
            text += indent + line + "\n";
            line.clear();
        }
        line += (line.empty() ? "" : " ") + option;
    }
    return text + indent + line + "\n";
}
} // namespace

const char *usage()
{
    static const std::string text =
        "Usage: RollerCoasters [--version | --help | --doctor | --screenshot <file.png>\n"
        "                       | --benchmark <report.txt>]\n"
        "                      [--renderer opengl|vulkan]\n"
        "                      [--track <file>] [--pack <zip or folder>]\n"
        "                      [--camera world|train|chase|top|fly]\n"
        "                      [--fly <x>,<y>,<z>,<yaw>,<pitch>]\n"
        "                      [--scenery on|off] [--water on|off] [--rain on|off]\n"
        "                      [--adaptive on|off] [--samples on|off]\n"
        "                      [--smooth-train off|1|2|3] [--cage on|off]\n"
        "                      [--waves gerstner|heightmap|equation|blend]\n"
        "                      [--style natural|toon|sketch|painterly]\n"
        "                      [--reflect scene|sky]\n"
        "                      [--materials off|sky|screen]\n"
        "                      [--graphics classic|low|medium|high|ultra]\n" +
        detailsUsage() +
        "                      [--menu pause|ride|camera|track|video|world|controls\n"
        "                              |materials|video-light|video-water\n"
        "                              |video-scaling|video-rays]\n"
        "                      [--time <0-24>] [--u <train position>] [--tour-at <0-124> | "
        "--tour-elapsed <seconds> "
        "[--director]]\n"
        "                      [--journey <seconds> | --journey-ride <0..60>] [--test-mode]\n"
        "                      [--test-steps <step>[,<step>...]]\n"
        "                      [--frames <1-600>] [--size <width>x<height>]\n"
        "Exit codes: 0 passed, 1 a check failed, 2 wrong command line.\n";
    return text.c_str();
}

bool parse(int argc, const char *const *argv, Options &options, std::string &error)
{
    options = Options();
    bool sceneOptions = false;
    bool framesGiven = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--test-mode")
        {
            options.testMode = true;
            sceneOptions = true;
            continue;
        }
        if (arg == "--director")
        {
            options.director = true;
            sceneOptions = true;
            continue;
        }
        const ModeOption *mode = findOption(kModeOptions, arg);
        const ValueOption *option = findOption(kValueOptions, arg);
        const GraphicsDetail *detail = GraphicsDetail::byOption(arg);
        if (!mode && !option && !detail)
        {
            error = (arg.rfind("--", 0) == 0 ? "unknown option: " : "unexpected argument: ") + arg;
            return false;
        }
        const char *value = nullptr;
        if (!mode || mode->writesFile)
        {
            if (i + 1 >= argc)
            {
                error = arg + " needs a value";
                return false;
            }
            value = argv[++i];
        }
        if (mode && options.mode != Mode::Gui)
        {
            error = "only one of --version, --help, --doctor, --screenshot and --benchmark";
            return false;
        }
        bool ok = true;
        if (mode)
        {
            options.mode = mode->mode;
            if (mode->writesFile)
            {
                options.output = value;
                ok = !options.output.empty();
            }
        }
        else
        {
            ok = option ? option->read(value, options) : readDetail(*detail, value, options);
            sceneOptions = true;
        }
        if (!ok)
        {
            error = "bad value for " + arg + ": " + value;
            return false;
        }
        framesGiven = framesGiven || arg == "--frames";
    }
    if (!checkTogether(options, error))
        return false;
    if (options.mode == Mode::Benchmark && !framesGiven)
        options.frames = kBenchmarkFrames;
    if (sceneOptions && (options.mode == Mode::Version || options.mode == Mode::Help))
    {
        error = "--version and --help take no other options";
        return false;
    }
    return true;
}

bool checkTrackFile(const std::string &path, std::string &error)
{
    FILE *fp = openUtf8(path.c_str(), "r");
    if (!fp)
    {
        error = "cannot open " + path;
        return false;
    }
    char buf[512];
    bool ok = false;
    if (!std::fgets(buf, sizeof buf, fp))
        error = "empty file, the first line must be the number of points";
    else
    {
        const long count = std::strtol(buf, nullptr, 10);
        if (count < 4 || count > 65535)
            error = "the point count must be 4 to 65535, not " + std::to_string(count);
        else
        {
            long lines = 0;
            ok = true;
            while (ok && lines < count && std::fgets(buf, sizeof buf, fp))
            {
                ++lines;
                const int words = countWords(buf);
                if (words < 3)
                {
                    error = "line " + std::to_string(lines + 1) + " needs x y z";
                    ok = false;
                }
            }
            if (ok && lines < count)
            {
                error = "the file says " + std::to_string(count) + " points but has " +
                        std::to_string(lines);
                ok = false;
            }
        }
    }
    std::fclose(fp);
    return ok;
}

std::vector<Check> environmentChecks()
{
    std::vector<Check> checks;

    // Load and Save start in TrackFiles beside the program (main() moves there).
    const std::string probe = "TrackFiles/.doctor-probe";
    FILE *fp = openUtf8(probe.c_str(), "w");
    const bool writable = fp && std::fputs("ok\n", fp) >= 0;
    if (fp)
        std::fclose(fp);
    std::remove(probe.c_str());
    checks.push_back({"track folder", writable,
                      writable ? "TrackFiles can be written" : "cannot write TrackFiles"});

    const std::vector<TexturePack::Found> packs = TexturePack::findAll();
    checks.push_back(
        {"texture pack folders", true,
         std::to_string(packs.size()) + " pack(s) in " + TexturePack::searchFolders().front()});
    for (const TexturePack::Found &found : packs)
    {
        TexturePack::Pack pack;
        const bool opened = pack.open(found.path);
        checks.push_back({"texture pack " + found.name, opened,
                          opened ? std::to_string(pack.coverage()) + " textures"
                                 : "no usable textures in " + found.path});
    }
    return checks;
}

int report(const std::vector<Check> &checks, FILE *out)
{
    int result = kPass;
    for (const Check &check : checks)
    {
        std::fprintf(out, "%s %s: %s\n", check.ok ? "PASS" : "FAIL", check.name.c_str(),
                     check.detail.c_str());
        if (!check.ok)
            result = kFail;
    }
    std::fflush(out);
    return result;
}

ImageStats measure(const std::vector<unsigned char> &rgb, int width, int height)
{
    ImageStats stats;
    stats.width = width;
    stats.height = height;
    const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (width <= 0 || height <= 0 || rgb.size() < pixels * 3)
        return stats;

    std::map<uint32_t, size_t> exact;
    std::unordered_set<uint32_t> quantised;
    double luma = 0;
    for (size_t i = 0; i < pixels; ++i)
    {
        const unsigned char r = rgb[i * 3], g = rgb[i * 3 + 1], b = rgb[i * 3 + 2];
        ++exact[(uint32_t(r) << 16) | (uint32_t(g) << 8) | b];
        quantised.insert((uint32_t(r >> 4) << 8) | (uint32_t(g >> 4) << 4) | uint32_t(b >> 4));
        luma += 0.299 * r + 0.587 * g + 0.114 * b;
    }
    uint32_t common = 0;
    size_t most = 0;
    for (const auto &entry : exact)
        if (entry.second > most)
        {
            most = entry.second;
            common = entry.first;
        }
    const int cr = static_cast<int>(common >> 16), cg = static_cast<int>((common >> 8) & 0xFF),
              cb = static_cast<int>(common & 0xFF);
    size_t unlike = 0;
    for (size_t i = 0; i < pixels; ++i)
        if (std::abs(rgb[i * 3] - cr) > 8 || std::abs(rgb[i * 3 + 1] - cg) > 8 ||
            std::abs(rgb[i * 3 + 2] - cb) > 8)
            ++unlike;
    stats.coverage = static_cast<double>(unlike) / static_cast<double>(pixels);
    stats.colours = static_cast<int>(quantised.size());
    stats.meanLuma = luma / static_cast<double>(pixels);
    return stats;
}

bool looksDrawn(const ImageStats &stats)
{
    return stats.width > 0 && stats.coverage >= 0.2 && stats.colours >= 16 &&
           stats.meanLuma > 4.0 && stats.meanLuma < 251.0;
}

std::string describe(const ImageStats &stats)
{
    char text[160];
    std::snprintf(text, sizeof text,
                  "%dx%d, %.0f%% unlike the background, %d colours, mean luma %.0f", stats.width,
                  stats.height, stats.coverage * 100.0, stats.colours, stats.meanLuma);
    return text;
}

bool writePng(const std::string &path, const std::vector<unsigned char> &rgb, int width, int height,
              std::string &error, int channels)
{
    const size_t row = static_cast<size_t>(width) * (channels == 4 ? 4 : 3);
    if (width <= 0 || height <= 0 || rgb.size() < row * static_cast<size_t>(height))
    {
        error = "no picture to write";
        return false;
    }

    // The rows, each after filter byte 0, in stored (uncompressed) deflate
    // blocks of at most 65535 bytes, with the zlib header and Adler-32.
    std::vector<unsigned char> raw;
    raw.reserve((row + 1) * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y)
    {
        raw.push_back(0);
        const unsigned char *start = &rgb[row * static_cast<size_t>(y)];
        raw.insert(raw.end(), start, start + row);
    }
    std::vector<unsigned char> zlib = {0x78, 0x01};
    size_t at = 0;
    do
    {
        const size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
        zlib.push_back(static_cast<unsigned char>(at + n == raw.size() ? 1 : 0));
        zlib.push_back(static_cast<unsigned char>(n & 0xFF));
        zlib.push_back(static_cast<unsigned char>(n >> 8));
        zlib.push_back(static_cast<unsigned char>(~n & 0xFF));
        zlib.push_back(static_cast<unsigned char>((~n >> 8) & 0xFF));
        zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(at),
                    raw.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
    } while (at < raw.size());
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw)
    {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    put32(zlib, (b << 16) | a);

    std::vector<unsigned char> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    std::vector<unsigned char> header;
    put32(header, static_cast<uint32_t>(width));
    put32(header, static_cast<uint32_t>(height));
    // 8 bits, RGB (2) or RGBA (6), deflate, no filter, no interlace
    header.insert(header.end(), {8, static_cast<unsigned char>(channels == 4 ? 6 : 2), 0, 0, 0});
    putChunk(png, "IHDR", header);
    putChunk(png, "IDAT", zlib);
    putChunk(png, "IEND", {});

    FILE *fp = openUtf8(path.c_str(), "wb");
    if (!fp)
    {
        error = "cannot write " + path;
        return false;
    }
    const bool written = std::fwrite(png.data(), 1, png.size(), fp) == png.size();
    const bool closed = std::fclose(fp) == 0;
    if (!written || !closed)
    {
        error = "cannot write " + path;
        return false;
    }
    return true;
}
} // namespace AppControl
