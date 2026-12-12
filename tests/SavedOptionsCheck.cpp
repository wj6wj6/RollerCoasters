// data/options.txt (SavedOptions.h): the renderer is read and written as "renderer:opengl" or
// "renderer:vulkan", a missing or unknown value leaves OpenGL, and lines another version wrote
// come back out unchanged; the frame-rate cap is "maxFps:<n>" or "maxFps:display".
#include "SavedOptions.h"

#include <cstdio>

namespace
{
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}
} // namespace

int main()
{
    using AppControl::Renderer;
    SavedOptions options;
    expect(options.renderer == Renderer::OpenGL, "OpenGL until something else is chosen");

    options.renderer = Renderer::Vulkan;
    SavedOptions back;
    back.load(options.save());
    expect(back.renderer == Renderer::Vulkan, "Vulkan is saved and read back");
    expect(options.save().find("\nrenderer:vulkan\n") != std::string::npos,
           "as a block game's options.txt: renderer:vulkan");

    back.load("renderer : vulkan \r\n");
    expect(back.renderer == Renderer::Vulkan, "spaces and Windows line ends are allowed");
    back.load("renderer:directx\n");
    expect(back.renderer == Renderer::OpenGL, "an unknown renderer leaves OpenGL");
    back.load("");
    expect(back.renderer == Renderer::OpenGL, "an empty file leaves OpenGL");

    back.load("fov:90\nrenderer:vulkan\nguiScale:3\n");
    const std::string text = back.save();
    expect(text.find("fov:90\n") != std::string::npos &&
               text.find("guiScale:3\n") != std::string::npos,
           "lines this version does not know are kept");
    back.renderer = Renderer::OpenGL;
    SavedOptions again;
    again.load(back.save());
    expect(again.renderer == Renderer::OpenGL && again.save() == back.save(),
           "saving twice gives the same file");

    // Max FPS (FramePacer): 60 until chosen, a number or "display"
    SavedOptions fresh;
    expect(fresh.maxFps == FramePacer::kDefault &&
               fresh.save().find("\nmaxFps:60\n") != std::string::npos,
           "Max FPS is 60 until something else is chosen, saved as maxFps:60");
    fresh.maxFps = 144;
    back.load(fresh.save());
    expect(back.maxFps == 144, "a cap is saved and read back");
    fresh.maxFps = 0;
    expect(fresh.save().find("\nmaxFps:display\n") != std::string::npos,
           "no cap is saved as maxFps:display");
    back.load(fresh.save());
    expect(back.maxFps == 0, "and read back");
    back.load("maxFps:75\n");
    expect(back.maxFps == FramePacer::kDefault, "a cap the menu does not offer leaves 60");
    back.load("maxFps:fast\n");
    expect(back.maxFps == FramePacer::kDefault, "so does a word");
    back.load("maxFps:99999999999\n");
    expect(back.maxFps == FramePacer::kDefault, "and a number too long to read");
    back.load("renderer:vulkan\n");
    expect(back.maxFps == FramePacer::kDefault, "a file without the line leaves 60");

    std::printf("%s\n", failures == 0 ? "SavedOptionsCheck passed" : "SavedOptionsCheck FAILED");
    return failures == 0 ? 0 : 1;
}
