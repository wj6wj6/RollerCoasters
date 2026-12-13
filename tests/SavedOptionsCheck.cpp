// data/options.txt (SavedOptions.h): the renderer is read and written as "renderer:opengl" or
// "renderer:vulkan", a missing or unknown value leaves Vulkan (the default), and lines another
// version wrote come back out unchanged.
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
    expect(options.renderer == Renderer::Vulkan, "Vulkan until something else is chosen");

    options.renderer = Renderer::OpenGL;
    SavedOptions back;
    back.load(options.save());
    expect(back.renderer == Renderer::OpenGL, "OpenGL is saved and read back");
    expect(options.save().find("\nrenderer:opengl\n") != std::string::npos,
           "as a block game's options.txt: renderer:opengl");
    options.renderer = Renderer::Vulkan;
    expect(options.save().find("\nrenderer:vulkan\n") != std::string::npos,
           "... and renderer:vulkan");
    // (Vulkan is the default too: read after an OpenGL line, so a
    // "vulkan" that load() did not read would leave OpenGL)
    back.load("renderer:opengl\nrenderer:vulkan\n");
    expect(back.renderer == Renderer::Vulkan, "renderer:vulkan is read back");

    // (the values that are not the default, so a line not read shows)
    back.load("renderer : opengl \r\n");
    expect(back.renderer == Renderer::OpenGL, "spaces and Windows line ends are allowed");
    SavedOptions unknown;
    unknown.renderer = Renderer::OpenGL;
    unknown.load("renderer:directx\n");
    expect(unknown.renderer == Renderer::Vulkan, "an unknown renderer leaves the default");
    SavedOptions empty;
    empty.renderer = Renderer::OpenGL;
    empty.load("");
    expect(empty.renderer == Renderer::Vulkan, "an empty file leaves the default");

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
