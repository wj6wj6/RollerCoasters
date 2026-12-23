// Step 4 of the move to Vulkan (docs/adr/0022): the interface must look the same drawn by
// either renderer. Lays out one screen with every kind of widget (panel, text, buttons, a
// disabled one, toggle, slider, list, icons, slots, see-through fill), draws it over the same
// colour with OpenGL (GuiGl.h, read back with glReadPixels) and with Vulkan (VulkanGui.h, read
// back with VulkanRenderer::captureNext), and compares the two pictures pixel by pixel. Both
// draw the same vertices (ui::triangles) with the same matrix (Gui::projection), so the only
// difference allowed is rounding in the blend (at most 2 of 255 in a channel). Step 10h: a
// second screen, the loading screen's dark dirt (Gui::backdrop) with its words, drawn the same
// way by both; and OpenGL draws the dirt once more as it did before step 10h (a texture of its
// own, repeated, glColor3f(0.25)), which the interface's dirt must match within 1 of 255 (the
// interface's tint is a byte: 64 of 255, not a quarter).
//
// On Linux CI that is llvmpipe (OpenGL) and lavapipe (Vulkan) under Xvfb, with the validation
// layer when it is installed. A computer without a Vulkan card, or without a screen, skips it
// unless --require (tests/linux passes it); --require-validation also fails it when the
// validation layer is missing (CI). --save <prefix> writes both pictures as
// <prefix>-opengl.ppm and <prefix>-vulkan.ppm, to look at.
#include "LandTextures.h"
#include "PixelArt.h"
#include "Ui/Gui.h"
#include "Ui/GuiGl.h"
#include "VulkanGui.h"
#include "VulkanProbe.h"
#include "VulkanRenderer.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
const int kWidth = 640, kHeight = 480; // GUI scale 2
const float kSky[4] = {0.35f, 0.55f, 0.85f, 1.0f};
int failures = 0;

void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

const int kScreens = 2; // the widgets; the loading screen over the dirt

void layOut(ui::Gui &gui, int screen)
{
    gui.beginFrame(kWidth, kHeight);
    if (screen == 1)
    {
        gui.backdrop();
        gui.text(gui.width() / 2, gui.height() / 2 - 16, "Building terrain", ui::kWhite,
                 ui::Align::Center);
        gui.fill({gui.width() / 2 - 100, gui.height() / 2, 120, 3}, {128, 255, 128, 255});
        return;
    }
    gui.fill({0, 0, gui.width(), 14}, ui::kDim);
    gui.text(gui.width() / 2, 3, "Same picture, two renderers", ui::kWhite, ui::Align::Center);
    gui.panel({8, 20, 200, 150});
    gui.text(16, 28, "Video Settings");
    bool on = true, off = false;
    gui.toggle({16, 40, 184, 20}, "VSync", on);
    gui.toggle({16, 62, 184, 20}, "Clouds", off);
    float value = 0.37f;
    gui.slider({16, 84, 184, 20}, "Speed", value, 0.0f, 1.0f, 2);
    int option = 1;
    gui.cycle({16, 106, 184, 20}, "Frames in Flight", {"1", "2", "3"}, option);
    gui.button({16, 128, 90, 20}, "Done");
    gui.button({110, 128, 90, 20}, "Locked", false);
    int selected = 2, scroll = 0;
    gui.list({216, 20, 96, 80}, {"Coaster.txt", "Loop", "Helix", "Bunny hop", "Long"}, selected,
             scroll);
    std::string name = "Track 7";
    gui.textField({216, 104, 96, 18}, name, 20);
    for (int i = 0; i < 5; ++i)
    {
        const int x = 8 + i * 24;
        gui.skin({x, 180, 22, 22}, i == 1 ? ui::UiAtlas::SLOT_SELECTED : ui::UiAtlas::SLOT);
        gui.icon(x + 3, 183, static_cast<ui::UiAtlas::IconId>(i));
    }
    gui.fill({140, 180, 60, 22}, {255, 80, 40, 128}); // half see-through: the blend
    gui.text(gui.width() - 4, gui.height() - 12, "lowercase & symbols: {[(0.5)]}", ui::kYellow,
             ui::Align::Right);
}

void savePpm(const std::string &path, const std::vector<unsigned char> &rgba)
{
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    for (size_t i = 0; i < rgba.size(); i += 4)
        file.write(reinterpret_cast<const char *>(&rgba[i]), 3);
}

// The window's picture, top row first (glReadPixels reads from the bottom row up).
std::vector<unsigned char> readBack()
{
    glFinish();
    std::vector<unsigned char> upsideDown(static_cast<size_t>(kWidth) * kHeight * 4), rgba;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, upsideDown.data());
    rgba.resize(upsideDown.size());
    const size_t row = static_cast<size_t>(kWidth) * 4;
    for (int y = 0; y < kHeight; ++y)
        std::memcpy(&rgba[y * row], &upsideDown[(kHeight - 1 - y) * row], row);
    return rgba;
}

// The dirt as TrainView's loading screen drew it before step 10h: the dirt's own texture
// (PixelArt::upload), repeated every 64 pixels from the bottom left, a quarter as bright.
void oldDirt()
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    const float width = static_cast<float>(kWidth), height = static_cast<float>(kHeight);
    glOrtho(0.0, static_cast<double>(width), 0.0, static_cast<double>(height), -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    const unsigned int texture = PixelArt::upload(LandTextures::make(LandTextures::DIRT), true);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    const float tile = 64.0f;
    glColor3f(0.25f, 0.25f, 0.25f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(0.0f, 0.0f);
    glTexCoord2f(width / tile, 0.0f);
    glVertex2f(width, 0.0f);
    glTexCoord2f(width / tile, height / tile);
    glVertex2f(width, height);
    glTexCoord2f(0.0f, height / tile);
    glVertex2f(0.0f, height);
    glEnd();
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);
    GLuint name = texture;
    glDeleteTextures(1, &name);
}

// OpenGL: a window with a GL context, cleared and each screen drawn as TrainView draws the
// menu; then the dirt as it was drawn before (`before`).
bool drawOpenGL(std::vector<unsigned char> (&rgba)[kScreens], std::vector<unsigned char> &before,
                std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "GuiParityCheck OpenGL", nullptr, nullptr);
    if (!window)
    {
        error = "no OpenGL window";
        return false;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
    {
        error = "OpenGL functions not found";
        glfwDestroyWindow(window);
        return false;
    }
    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width != kWidth || height != kHeight)
    {
        error =
            "the OpenGL window is not " + std::to_string(kWidth) + "x" + std::to_string(kHeight);
        glfwDestroyWindow(window);
        return false;
    }
    ui::GuiRenderer renderer;
    glViewport(0, 0, kWidth, kHeight);
    for (int screen = 0; screen < kScreens; ++screen)
    {
        ui::Gui gui;
        layOut(gui, screen);
        glClearColor(kSky[0], kSky[1], kSky[2], kSky[3]);
        glClear(GL_COLOR_BUFFER_BIT);
        renderer.draw(gui);
        rgba[screen] = readBack();
    }
    glClear(GL_COLOR_BUFFER_BIT);
    oldDirt();
    before = readBack();
    const GLenum glError = glGetError();
    renderer.forget();
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (glError != GL_NO_ERROR)
    {
        error = "OpenGL error " + std::to_string(glError);
        return false;
    }
    return true;
}

// Vulkan: a window with no OpenGL, the renderer and VulkanGui, each screen read back.
bool drawVulkan(std::vector<unsigned char> (&rgba)[kScreens], VulkanRenderer::Info &info,
                std::string &error)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window =
        glfwCreateWindow(kWidth, kHeight, "GuiParityCheck Vulkan", nullptr, nullptr);
    if (!window)
    {
        error = "no Vulkan window";
        return false;
    }
    bool ok = false;
    {
        VulkanRenderer renderer;
        VulkanGui gui;
        if (renderer.start(window, error) && gui.start(renderer, error))
        {
            ok = true;
            for (int screen = 0; screen < kScreens && ok; ++screen)
            {
                ui::Gui layout;
                layOut(layout, screen);
                gui.set(layout);
                ok = false;
                if (!renderer.captureNext())
                {
                    error = "the swapchain's pictures cannot be copied from";
                    break;
                }
                uint32_t width = 0, height = 0;
                // a resize or an out-of-date swapchain may skip a frame: a few tries
                for (int i = 0; i < 5 && !ok; ++i)
                {
                    if (!renderer.drawFrame(kSky, error, VulkanRenderer::Workload(), {&gui}))
                        break;
                    ok = renderer.captured(rgba[screen], width, height);
                }
                if (ok && (width != static_cast<uint32_t>(kWidth) ||
                           height != static_cast<uint32_t>(kHeight)))
                {
                    error = "the Vulkan picture is " + std::to_string(width) + "x" +
                            std::to_string(height);
                    ok = false;
                }
                else if (!ok && error.empty())
                    error = "no frame was read back";
            }
        }
        gui.stop();
        renderer.stop();
        info = renderer.info();
    }
    glfwDestroyWindow(window);
    return ok;
}

// How many pixels differ by more than `tolerance` in a colour channel (alpha is not shown),
// the most any differs, and where the first is.
int differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b,
              int tolerance, int &worst, int &firstX, int &firstY)
{
    int different = 0;
    worst = 0;
    firstX = firstY = -1;
    for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
    {
        int most = 0;
        for (size_t c = 0; c < 3; ++c)
            most = (std::max)(most, std::abs(static_cast<int>(a[i + c]) - b[i + c]));
        worst = (std::max)(worst, most);
        if (most > tolerance && different++ == 0)
        {
            firstX = static_cast<int>(i / 4 % kWidth);
            firstY = static_cast<int>(i / 4 / kWidth);
        }
    }
    return different;
}
} // namespace

int main(int argc, char **argv)
{
    bool require = false, requireValidation = false;
    std::string save;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--require") == 0)
            require = true;
        else if (std::strcmp(argv[i], "--require-validation") == 0)
            requireValidation = true;
        else if (std::strcmp(argv[i], "--save") == 0 && i + 1 < argc)
            save = argv[++i];
    }
    auto skip = [&](const std::string &why) {
        std::printf("%s: %s\n", require ? "FAILED" : "skipped", why.c_str());
        return require ? 1 : 0;
    };

    // The vertices both renderers draw: two triangles for each quad.
    {
        ui::Gui gui;
        layOut(gui, 0);
        std::vector<ui::Vertex> vertices;
        ui::triangles(gui.quads(), vertices);
        expect(!gui.quads().empty() && vertices.size() == gui.quads().size() * 6,
               "six vertices for each quad");
        expect(sizeof(ui::Vertex) == 20, "a vertex is 20 bytes, as the pipeline reads it");
        float m[16];
        gui.projection(m);
        // pixel (0, 0) to the top left corner, (640, 480) to the bottom right, in OpenGL
        const float left = m[0] * 0.0f + m[12], top = m[5] * 0.0f + m[13];
        const float right = m[0] * kWidth + m[12], bottom = m[5] * kHeight + m[13];
        expect(left == -1.0f && top == 1.0f && right == 1.0f && bottom == -1.0f,
               "the projection puts the window's corners on OpenGL's");

        // Step 10h: the dirt covers the window once, in tiles from the bottom left, takes no
        // input, and the atlas holds the island's dirt.
        ui::Gui dirt;
        dirt.beginFrame(kWidth, kHeight);
        dirt.backdrop();
        double area = 0.0;
        bool bottomUp = !dirt.quads().empty();
        for (const ui::Quad &q : dirt.quads())
        {
            area += (q.x1 - q.x0) * (q.y1 - q.y0);
            const float rows = (q.y1 - q.y0) / ui::Gui::kBackdropTile * ui::UiAtlas::kDirtSize;
            bottomUp = bottomUp && q.v1 * ui::UiAtlas::kSize == ui::UiAtlas::kDirtY &&
                       (q.v0 - q.v1) * ui::UiAtlas::kSize == rows &&
                       static_cast<int>(q.y1) % ui::Gui::kBackdropTile == kHeight % 64;
        }
        expect(area == static_cast<double>(kWidth) * kHeight,
               "the dirt's tiles cover the window, none twice");
        expect(bottomUp, "each tile shows the dirt from its first row at the bottom, the tiles "
                         "counted from the window's bottom");
        dirt.feed(InputEvent{});
        expect(!dirt.covers(kWidth / 2, kHeight / 2), "the dirt takes no input");
        const std::vector<unsigned char> atlas = ui::UiAtlas::build();
        const PixelArt::Image island = LandTextures::make(LandTextures::DIRT);
        bool same = PixelArt::sizeOf(island) == ui::UiAtlas::kDirtSize;
        for (int y = 0; same && y < ui::UiAtlas::kDirtSize; ++y)
            for (int x = 0; x < ui::UiAtlas::kDirtSize; ++x)
                same =
                    same &&
                    std::memcmp(
                        &atlas[(static_cast<size_t>(ui::UiAtlas::kDirtY + y) * ui::UiAtlas::kSize +
                                ui::UiAtlas::kDirtX + x) *
                               4],
                        &island[(static_cast<size_t>(y) * ui::UiAtlas::kDirtSize + x) * 4], 4) == 0;
        expect(same, "the atlas holds the island's dirt");
    }

    if (volkInitialize() != VK_SUCCESS)
        return skip("no Vulkan loader");
    const VulkanProbe::Report probe = VulkanProbe::probe();
    if (probe.chosen < 0)
        return skip(probe.error);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (!glfwInit())
        return skip("no window system (GLFW)");

    std::string error;
    std::vector<unsigned char> gl[kScreens], vk[kScreens], before;
    VulkanRenderer::Info info;
    const bool glDrew = drawOpenGL(gl, before, error);
    if (!glDrew)
        std::printf("OpenGL: %s\n", error.c_str());
    error.clear();
    const bool vkDrew = drawVulkan(vk, info, error);
    if (!vkDrew)
        std::printf("Vulkan: %s\n", error.c_str());
    glfwTerminate();
    expect(glDrew, "OpenGL drew the screens");
    expect(vkDrew, "Vulkan drew the screens");
    std::printf("Vulkan on %s, %s, validation %s\n", info.gpu.c_str(), info.format.c_str(),
                info.validation ? "on" : "not installed");
    if (requireValidation)
        expect(info.validation, "the validation layer was on");
    if (info.validation)
        expect(info.validationErrors == 0, "the validation layer found no errors");

    for (int screen = 0; screen < kScreens; ++screen)
    {
        const std::string n = std::to_string(screen);
        if (!save.empty() && glDrew)
            savePpm(save + "-opengl-" + n + ".ppm", gl[screen]);
        if (!save.empty() && vkDrew)
            savePpm(save + "-vulkan-" + n + ".ppm", vk[screen]);
        if (!glDrew || !vkDrew || gl[screen].size() != vk[screen].size())
            continue;
        int worst = 0, firstX = -1, firstY = -1;
        const int different = differing(gl[screen], vk[screen], 2, worst, firstX, firstY);
        std::printf("screen %d: %d of %d pixels differ by more than 2 (the most %d)", screen,
                    different, kWidth * kHeight, worst);
        if (different > 0)
        {
            const size_t i = (static_cast<size_t>(firstY) * kWidth + firstX) * 4;
            const std::vector<unsigned char> &a = gl[screen], &b = vk[screen];
            std::printf(", first at %d,%d: OpenGL %d %d %d, Vulkan %d %d %d", firstX, firstY, a[i],
                        a[i + 1], a[i + 2], b[i], b[i + 1], b[i + 2]);
        }
        std::printf("\n");
        char what[80];
        std::snprintf(what, sizeof(what), "screen %d: OpenGL and Vulkan drew the same picture",
                      screen);
        expect(different == 0, what);
        // and something was drawn: the sky alone would match too
        int sky = 0;
        for (size_t i = 0; i < vk[screen].size(); i += 4)
            sky += std::abs(vk[screen][i + 2] - static_cast<int>(kSky[2] * 255.0f + 0.5f)) <= 1 &&
                   std::abs(vk[screen][i] - static_cast<int>(kSky[0] * 255.0f + 0.5f)) <= 1;
        std::snprintf(what, sizeof(what), "screen %d: the interface covers part of the sky",
                      screen);
        expect(sky < kWidth * kHeight * 9 / 10, what);
    }
    if (glDrew)
    {
        if (!save.empty())
            savePpm(save + "-opengl-before.ppm", before);
        // the dirt as OpenGL drew it before, against the interface's, away from the words
        const std::vector<unsigned char> &words = gl[1];
        int worst = 0, different = 0, compared = 0;
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
            {
                if (y > kHeight / 2 - 40 && y < kHeight / 2 + 20)
                    continue; // the stage and the bar
                const size_t i = (static_cast<size_t>(y) * kWidth + x) * 4;
                int most = 0;
                for (size_t c = 0; c < 3; ++c)
                    most =
                        (std::max)(most, std::abs(static_cast<int>(before[i + c]) - words[i + c]));
                worst = (std::max)(worst, most);
                different += most > 1;
                ++compared;
            }
        std::printf("dirt: %d of %d pixels differ from OpenGL's own by more than 1 (the most "
                    "%d)\n",
                    different, compared, worst);
        expect(different == 0, "the interface's dirt is OpenGL's old loading screen's");
    }

    std::printf("%s\n", failures == 0 ? "GuiParityCheck passed" : "GuiParityCheck FAILED");
    return failures == 0 ? 0 : 1;
}
