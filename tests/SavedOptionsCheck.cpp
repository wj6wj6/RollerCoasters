// data/options.txt (SavedOptions.h): the renderer is read and written as "renderer:opengl" or
// "renderer:vulkan", a missing or unknown value leaves OpenGL, and lines another version wrote
// come back out unchanged.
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

    std::printf("%s\n", failures == 0 ? "SavedOptionsCheck passed" : "SavedOptionsCheck FAILED");
    return failures == 0 ? 0 : 1;
}
