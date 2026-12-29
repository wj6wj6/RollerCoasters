/************************************************************************
     File:        GameMenuVideo.cpp

     Comment:     Video Settings (and its detail sub-pages) and Materials
                  screens of GameMenu (see GameMenu.h).

*************************************************************************/

#include "GameMenu.h"
#include "GameMenuLayout.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "FramePacer.h"
#include "GraphicsSettings.h"
#include "KeyBinds.h"
#include "Materials.h"
#include "TrainWindow.H"
#include "VulkanFrameGeneration.h"
#include "VulkanGame.h"

namespace
{
using GameMenuLayout::kButtonH;
using GameMenuLayout::kRowStep;
using GameMenuLayout::left;
using GameMenuLayout::right;
using GameMenuLayout::top;
using GameMenuLayout::wide;
using ui::Rect;

// Video Settings, as a block game's: the preset (Graphics) and what is about
// the window on the first page, the details on pages of their own by what
// they are about (lights, sea and sky, DLSS, ray tracing). The preset sets
// the details; one changed afterwards shows Custom (GraphicsSettings.h).
// What the mouse is over is explained under the buttons, as a block game's
// tooltips; what needs Lighting: Shader is grey with Classic. Each detail's
// name, choices and whether Classic has it are its row in the table
// (GraphicsDetail); here are where its button is and the hint. Made anew
// every frame; each page is a function, its buttons in the order shown.
class VideoScreen
{
    using Lines = std::vector<std::string>;

  public:
    using Screen = GameMenu::Screen;
    VideoScreen(GameMenu &menu, TrainWindow &tw, ui::Gui &gui)
        : m_menu(menu), m_tw(tw), m_gui(gui), m_g(tw.settings.graphics)
    {
    }
    // page: Video, or one of the pages it opens
    void draw(Screen page);

  private:
    // the pages
    void firstPage();
    void lightPage();
    void waterPage();
    void scalingPage();
    void raysPage();
    // their buttons that are more than a detail
    void pageButton(const Rect &r, const char *label, Screen page, const Lines &about);
    void presetButton();
    void maxFpsButton();
    void shadowsButton(const Rect &r);
    void fullscreenButton(const Rect &r);
    void rendererButton(const Rect &r);
    void styleButton(const Rect &r);
    void dlssRow(int row);
    void generationRow(int row);
    void bottom(int rows);

    // Under the buttons, while the mouse is over r: what it does.
    void explain(const Rect &r, Lines lines);
    // ... of what only the shader path draws: with Classic, that it needs it
    void explainShader(const Rect &r, Lines lines);
    // A detail's button, kept when used, with what it does (about): a
    // switch, or its choices (Off to Ultra, Minimal to All, ...). Grey with
    // Classic when only the shader path draws it.
    void detail(const Rect &r, GraphicsField field, Lines about);
    void rayToggle(const Rect &r, GraphicsField field, bool works, const Lines &about);
    // The detail was used: Graphics may show Custom, if the presets set it.
    void keep(const GraphicsDetail &used);

    bool shader() const
    {
        return m_g.lighting;
    }
    // Vulkan draws this run
    bool drawnByVulkan() const
    {
        return m_tw.vulkan != nullptr;
    }
    // ... and will from the next start
    bool vulkanSaved() const
    {
        return m_tw.savedOptions.renderer == AppControl::Renderer::Vulkan;
    }
    // Vulkan draws, on a graphics card that can trace rays (ADR 0037)
    bool canTrace() const
    {
        return drawnByVulkan() && m_tw.vulkan->renderer().rayTracing();
    }

    Rect leftOf(int row) const
    {
        return left(m_gui, row);
    }
    Rect rightOf(int row) const
    {
        return right(m_gui, row);
    }

    GameMenu &m_menu;
    TrainWindow &m_tw;
    ui::Gui &m_gui;
    GraphicsSettings &m_g;

    Lines m_hint;
    bool m_hovered = false;  // a button explained: its lines, not the default ones
    bool m_changed = false;  // a detail: Graphics shows Custom
    bool m_repicked = false; // Graphics: every detail
};

const char *const kRendererNames[] = {"OpenGL", "Vulkan"};

void VideoScreen::draw(Screen page)
{
    int rows = 0;
    switch (page)
    {
    case Screen::VideoLight:
        lightPage();
        rows = 3;
        break;
    case Screen::VideoWater:
        waterPage();
        rows = 2;
        break;
    case Screen::VideoScaling:
        scalingPage();
        rows = 3;
        break;
    case Screen::VideoRays:
        raysPage();
        rows = 2;
        break;
    default:
        firstPage();
        rows = 6;
        break;
    }
    if (m_changed)
        m_g.detailChanged();
    if (m_changed || m_repicked)
        m_tw.graphicsChanged();
    bottom(rows);
}

void VideoScreen::firstPage()
{
    m_hint = {"Graphics sets the light, shadows, water and sky",
              "at once; change one and it says Custom."};
    presetButton();
    maxFpsButton();
    // Lighting: the shader path, or the course's fixed-function lights
    detail(leftOf(1), &GraphicsSettings::lighting,
           {"Shader: per-pixel light, the sky, fog and the effects.",
            "Classic: the course's fixed-function lights."});
    fullscreenButton(rightOf(1));
    rendererButton(leftOf(2));
    styleButton(rightOf(2));
    pageButton(leftOf(3), "Light & Shadows...", Screen::VideoLight,
               {"Shadows, SSAO, Bloom, God Rays,", "Block Reflections and the Headlight."});
    pageButton(rightOf(3), "Water & Sky...", Screen::VideoWater,
               {"Water Reflections, Underwater,", "Particles and Clouds."});
    pageButton(leftOf(4), "DLSS & Scaling...", Screen::VideoScaling,
               {"DLSS, Frame Generation and Render Scale:", "more frames, or a finer picture."});
    pageButton(
        rightOf(4), "Ray Tracing...", Screen::VideoRays,
        {"RT Shadows, Reflections and Indirect Light,", "and Path Tracing for screenshots."});
    // as a shader pack's settings: a screen of their own
    if (m_gui.button(wide(m_gui, 5), "Materials...", shader()))
        m_menu.show(m_tw, Screen::Materials);
    explainShader(wide(m_gui, 5),
                  {"How each special material is lit:", "its roughness, metalness and more."});
    // with nothing explained: a renderer picked for the next start says so
    // (as picked this frame, the click's too)
    if (!m_hovered && vulkanSaved() != drawnByVulkan())
        m_hint = {std::string("Renderer: ") + kRendererNames[vulkanSaved() ? 1 : 0] +
                  " from the next start."};
}

void VideoScreen::lightPage()
{
    m_hint = {"Graphics sets all of these but the Headlight."};
    shadowsButton(leftOf(0));
    detail(rightOf(0), &GraphicsSettings::ssao,
           {"Corners and creases are darker, as the", "sky reaches them less: finer each level."});
    detail(leftOf(1), &GraphicsSettings::bloom,
           {"Bright light glows: the sun, its", "glints on the water, lamps at night."});
    detail(rightOf(1), &GraphicsSettings::godRays,
           {"The sun shines in rays through", "the leaves and round the hills."});
    detail(leftOf(2), &GraphicsSettings::blockReflections,
           {"What gold, glass and the other special",
            "blocks mirror: nothing, the sky, or the scene."});
    // not set by the presets, as a block game's Bells & Whistles
    // (phase 3e: Classic's too, one more fixed light, ClassicFrame.h)
    detail(rightOf(2), &GraphicsSettings::headlight,
           shader() ? Lines{"A spotlight on the train's nose.", "Graphics leaves it as it is."}
                    : Lines{"A lamp on the train's nose: warm light",
                            "on the ground and the blocks ahead."});
}

// Water Reflections (RenderPlan::waterReflections) and Underwater
// (RenderPlan::underwater): the sea's, so the shader path's; Particles
// (RenderPlan::particles) and Clouds (RenderPlan::clouds), as a block game's
void VideoScreen::waterPage()
{
    m_hint = {"Graphics sets all of these.", "Rain, waves and the time of day are in World."};
    detail(leftOf(0), &GraphicsSettings::waterReflections,
           {"What the sea mirrors: Off the sky alone,", "Low to Ultra the world, sharper each."});
    detail(rightOf(0), &GraphicsSettings::underwaterFancy,
           {"Beams of light under the sea: Fancy", "sharp, Fast softer and cheaper."});
    // (phase 3e: Classic's rain too, ClassicFrame.h)
    detail(leftOf(1), &GraphicsSettings::particles,
           shader() ? Lines{"How much rain falls past the camera,",
                            "and the specks and bubbles in the sea."}
                    : Lines{"How much rain falls past the camera."});
    detail(rightOf(1), &GraphicsSettings::clouds,
           {"The clouds and their shadows: Off none,", "Fast plainer, Fancy the finest."});
}

void VideoScreen::scalingPage()
{
    m_hint = {"Graphics leaves these as they are.", "On the right: what is running now."};
    dlssRow(0);
    generationRow(1);
    // Render Scale (phase 3d), not set by the presets: the 3D picture
    // drawn smaller and stretched, the interface sharp
    detail(wide(m_gui, 2), &GraphicsSettings::renderScale,
           {"The world drawn smaller and stretched:", "used when DLSS is inactive."});
}

void VideoScreen::pageButton(const Rect &r, const char *label, Screen page, const Lines &about)
{
    if (m_gui.button(r, label))
        m_menu.show(m_tw, page);
    explain(r, about);
}

void VideoScreen::generationRow(int row)
{
    static const bool installed = VulkanFrameGeneration::installed();
    auto *fg = drawnByVulkan() ? &m_tw.vulkan->renderer().generation() : nullptr;
    const bool ready = fg && m_tw.vulkan->renderer().dlssCapable() && installed;
    const bool wasOn = m_g.frameGeneration > 0;
    if (fg && fg->requestedAtStartup() && shader())
    {
        const auto &setting = GraphicsDetail::of(&GraphicsSettings::frameGeneration);
        if (fg->available())
        {
            // Keep a saved preference from a faster GPU until the user edits it.
            const int limit = fg->maxExtraFrames();
            const Lines choices(setting.choices.begin(), setting.choices.begin() + limit + 1);
            int choice = (std::min)(setting.choice(m_g), limit);
            if (m_gui.cycle(leftOf(row), setting.label, choices, choice))
            {
                setting.choose(m_g, choice);
                keep(setting);
            }
        }
        else if (m_gui.button(leftOf(row),
                              wasOn ? "Frame Generation: Disable" : "Frame Generation: N/A", wasOn))
        {
            setting.choose(m_g, 0);
            keep(setting);
        }
        explain(leftOf(row), {"Left/right click to change multiplier.",
                              "Includes Reflex. VSync pauses in play."});
    }
    else if (ready || (fg && wasOn))
        detail(leftOf(row), &GraphicsSettings::frameGeneration,
               {"Extra frames with NVIDIA Reflex.", "First use needs a restart."});
    else
        m_gui.button(leftOf(row), "Frame Generation: N/A", false);
    std::string status = "Off";
    if (!fg)
        status = "Requires Vulkan";
    else if (!shader())
        status = "Requires Shader";
    else if (fg->available() && m_g.frameGeneration > fg->maxExtraFrames())
        status = "Limited to " + std::to_string(fg->maxExtraFrames() + 1) + "x";
    else if (m_g.frameGeneration && fg->requestedAtStartup())
        status = fg->status();
    else if (!ready)
        status = installed ? "Needs RTX + NGX" : "Needs Streamline";
    else if (m_g.frameGeneration)
    {
        status = "Restart required";
        if (!wasOn)
            m_menu.confirm(m_tw, "Restart now for Frame Generation?", [](TrainWindow &w) {
                w.restartAsked = true;
                w.close();
            });
    }
    m_gui.button(rightOf(row), status, false);
    explain(rightOf(row),
            {"Paused shows the last measured rate.", "Menus and frozen time pause generation."});
}

void VideoScreen::dlssRow(int row)
{
    const bool supported = drawnByVulkan() && m_tw.vulkan->renderer().dlssCapable();
    if (supported)
        detail(leftOf(row), &GraphicsSettings::dlss,
               {"DLAA keeps native resolution. DLSS", "overrides Render Scale while active."});
    else
        m_gui.button(leftOf(row), "DLSS: Unavailable", false);

    const auto *world = drawnByVulkan() ? m_tw.vulkan->world() : nullptr;
    std::string status = "Off";
    if (!drawnByVulkan())
        status = "Requires Vulkan";
    else if (!shader())
        status = "Requires Shader";
    else if (!supported)
        status = "Needs NGX + RTX";
    else if (m_g.dlss)
    {
        if (world && world->averaged() > 0)
            status = "Path tracing";
        else if (world && !world->sea().dlssStatus().empty())
            status = world->sea().dlssStatus();
        else
            status = "Pending";
    }
    m_gui.button(rightOf(row), status, false);
    explain(rightOf(row), {"Actual DLSS status in the world.", "Fallback uses Render Scale."});
}

void VideoScreen::explain(const Rect &r, Lines lines)
{
    if (m_gui.isHovered(r))
    {
        m_hint = std::move(lines);
        m_hovered = true;
    }
}

void VideoScreen::explainShader(const Rect &r, Lines lines)
{
    explain(r, shader() ? std::move(lines) : Lines{"Needs Lighting: Shader."});
}

void VideoScreen::keep(const GraphicsDetail &used)
{
    if (used.setByPresets())
        m_changed = true;
    else
        m_tw.graphicsChanged();
}

void VideoScreen::detail(const Rect &r, GraphicsField field, Lines about)
{
    const GraphicsDetail &d = GraphicsDetail::of(field);
    int choice = d.choice(m_g);
    if (!shader() && !d.classicToo())
    {
        const std::string now =
            d.isSwitch() ? (choice == 1 ? "ON" : "OFF") : d.choices[static_cast<size_t>(choice)];
        m_gui.button(r, std::string(d.label) + ": " + now, false);
    }
    else if (d.isSwitch())
    {
        bool on = choice == 1;
        if (m_gui.toggle(r, d.label, on))
        {
            d.choose(m_g, on ? 1 : 0);
            keep(d);
        }
    }
    else if (m_gui.cycle(r, d.label, d.choices, choice))
    {
        d.choose(m_g, choice);
        keep(d);
    }
    if (d.classicToo())
        explain(r, std::move(about));
    else
        explainShader(r, std::move(about));
}

// Graphics: Classic, Low, Medium, High, Ultra (and Custom while the details
// are none of them, left by the next click)
void VideoScreen::presetButton()
{
    Lines presets;
    for (int i = 0; i < GraphicsSettings::kPresets; ++i)
        presets.push_back(GraphicsSettings::name(static_cast<GraphicsSettings::Preset>(i)));
    int preset = static_cast<int>(m_g.preset);
    // Custom is listed only while the details are custom: a click steps
    // off it to a preset (Classic or Ultra), never onto it
    if (m_g.preset == GraphicsSettings::Preset::Custom)
        presets.push_back(GraphicsSettings::name(GraphicsSettings::Preset::Custom));
    if (m_gui.cycle(left(m_gui, 0), "Graphics", presets, preset))
    {
        m_g.apply(static_cast<GraphicsSettings::Preset>(preset));
        m_repicked = true;
    }
    explain(left(m_gui, 0), {"Classic: the course's fixed lights. Low: per-pixel light;",
                             "Medium: shadows, bloom. High: everything. Ultra: finest."});
}

// as a block game's Max Framerate, beside Graphics and not set by it:
// while the train runs or Lighting: Shader keeps the scene moving,
// frames no more often than this (Display: as often as the screen
// shows them); saved at once
void VideoScreen::maxFpsButton()
{
    const std::vector<int> &choices = FramePacer::choices();
    Lines caps;
    for (int fps : choices)
        caps.push_back(FramePacer::label(fps));
    int cap = static_cast<int>(std::find(choices.begin(), choices.end(), m_tw.savedOptions.maxFps) -
                               choices.begin());
    if (cap >= static_cast<int>(choices.size()))
        cap = 0;
    if (m_gui.cycle(right(m_gui, 0), "Max FPS", caps, cap))
        m_tw.setMaxFps(choices[static_cast<size_t>(cap)]);
    explain(right(m_gui, 0), {"Frames a second at most while things move;",
                              "Display: as often as the screen shows them."});
}

// Shadows: levels with Shader (the sun's maps' sizes, RenderPlan::
// shadows); Classic's planar shadows are only on or off (any level is on)
void VideoScreen::shadowsButton(const Rect &r)
{
    if (shader())
    {
        detail(r, &GraphicsSettings::shadows,
               {"The sun's shadows: Low only near the camera, Medium",
                "far too, High sharper near and far, Ultra sharper near."});
        return;
    }
    bool on = m_g.shadowsOn();
    if (m_gui.toggle(r, "Shadows", on))
    {
        m_g.shadows = on ? GraphicsSettings::ShadowsHigh : GraphicsSettings::ShadowsOff;
        m_changed = true;
    }
    explain(r, {"The track's and the train's shadows", "on the flat island."});
}

// as a block game's Video Settings: Fullscreen sits with the picture's settings (F11 too)
void VideoScreen::fullscreenButton(const Rect &r)
{
    bool fullscreen = m_tw.fullscreen();
    if (m_gui.toggle(r, "Fullscreen", fullscreen))
        m_tw.setFullscreen(fullscreen);
    explain(r, {m_tw.keys.keyText(KeyBinds::Action::Fullscreen) + " switches it anywhere."});
}

void VideoScreen::rendererButton(const Rect &r)
{
    // Renderer, as a block game's graphics mode: saved at once and drawn
    // with from the next start (step 10f: Vulkan draws the game itself;
    // step 10g: the editing aids too; the default since step 10's end).
    static const Lines kRenderers(std::begin(kRendererNames), std::end(kRendererNames));
    int renderer = vulkanSaved() ? 1 : 0;
    if (m_gui.cycle(r, "Renderer", kRenderers, renderer))
    {
        const bool vulkan = renderer == 1;
        m_tw.setRenderer(vulkan ? AppControl::Renderer::Vulkan : AppControl::Renderer::OpenGL);
        if (vulkan != drawnByVulkan())
            m_menu.confirm(m_tw,
                           vulkan ? "Restart now to draw with Vulkan?"
                                  : "Restart now to draw with OpenGL?",
                           [](TrainWindow &w) {
                               w.restartAsked = true;
                               w.close();
                           });
    }
    explain(r, {"Vulkan (the default) or OpenGL: both draw",
                "the same picture. Changed at the next start."});
}

// the picture's style, beside Renderer and not set by it: as it is, or
// non-photorealistic (drawn in the post pass: a toon's cel bands and
// ink, pencil sketch, oil paint); Vulkan has no style pass yet and
// Classic no post pass: shown greyed out
void VideoScreen::styleButton(const Rect &r)
{
    static const Lines kStyles = {"Natural", "Toon", "Sketch", "Painterly"};
    if (drawnByVulkan())
    {
        m_gui.button(r, "Style: OpenGL only", false);
        explain(r, {"Toon, Sketch and Painterly:", "OpenGL only for now (Renderer)."});
        return;
    }
    int &style = m_tw.settings.style;
    if (!shader())
        m_gui.button(r,
                     "Style: " + kStyles[static_cast<size_t>((std::min)((std::max)(style, 0), 3))],
                     false);
    else if (m_gui.cycle(r, "Style", kStyles, style))
        m_tw.damageMe();
    explainShader(r, {"Natural, or drawn as a toon,", "a pencil sketch or oil paint."});
}

// ADR 0037: ray tracing, each part a switch of its own, not set by
// the presets. Grey, with why, where it cannot be: OpenGL has none,
// and not every graphics card can (the choice is kept)
void VideoScreen::rayToggle(const Rect &r, GraphicsField field, bool works, const Lines &about)
{
    const GraphicsDetail &d = GraphicsDetail::of(field);
    bool on = d.choice(m_g) == 1;
    if (!works)
        m_gui.button(r, std::string(d.label) + (on && canTrace() ? ": ON" : ": OFF"), false);
    else if (m_gui.toggle(r, d.label, on))
    {
        d.choose(m_g, on ? 1 : 0);
        keep(d);
    }
    if (works)
        explain(r, about);
    else if (!drawnByVulkan())
        explain(r, {"Ray tracing: Vulkan only", "(Video Settings > Renderer)."});
    else if (!canTrace())
        explain(r, {"This graphics card has no ray tracing;", "the picture is drawn without it."});
    else
        explainShader(r, {"Needs Shadows (Light & Shadows)."});
}

void VideoScreen::raysPage()
{
    m_hint = {"Graphics leaves these as they are.",
              "Vulkan, on a graphics card that can trace rays."};
    const bool can = canTrace() && shader();
    rayToggle(leftOf(0), &GraphicsSettings::rayShadows, can && m_g.shadowsOn(),
              {"Ray-traced sun shadows: exact at any distance,",
               "softer further off. Not for integrated graphics."});
    rayToggle(rightOf(0), &GraphicsSettings::rayReflections, can,
              {"Water, rain-wet ground and metal mirror the",
               "whole world, also what is off screen. Heavy."});
    rayToggle(
        leftOf(1), &GraphicsSettings::rayLight, can,
        {"The sky's light as far as each spot sees it,", "and sunlight off what is near. Heavy."});
    rayToggle(rightOf(1), &GraphicsSettings::pathTracing, can,
              {"For screenshots: freeze the time (" +
                   m_tw.keys.keyText(KeyBinds::Action::FreezeTime) + ") and keep still,",
               "and the picture gets better and better."});
}

// The hints and Done, under the page's rows (all of it fits a window 240
// units high, the smallest the scale leaves).
void VideoScreen::bottom(int rows)
{
    const int hintY = top(m_gui) + rows * kRowStep + 2;
    for (size_t i = 0; i < m_hint.size() && i < 2; ++i)
        m_gui.text(m_gui.width() / 2, hintY + static_cast<int>(i) * 11, m_hint[i], ui::kGrey,
                   ui::Align::Center);
    if (m_gui.button({m_gui.width() / 2 - 100, hintY + 24, 200, kButtonH}, "Done"))
        m_menu.back(m_tw);
}
} // namespace

void GameMenu::drawVideo(TrainWindow &tw, ui::Gui &gui)
{
    title(gui, m_screen == Screen::VideoLight     ? "Light & Shadows"
               : m_screen == Screen::VideoWater   ? "Water & Sky"
               : m_screen == Screen::VideoScaling ? "DLSS & Scaling"
               : m_screen == Screen::VideoRays    ? "Ray Tracing"
                                                  : "Video Settings");
    VideoScreen(*this, tw, gui).draw(m_screen);
}

// The special materials (Materials.h), as a shader pack's settings screen:
// pick a material, move its sliders and see it change in the world behind.
void GameMenu::drawMaterials(TrainWindow &tw, ui::Gui &gui)
{
    GraphicsSettings &g = tw.settings.graphics;
    title(gui, "Materials");
    bool changed = false;
    // (both kept with Video Settings; Reflections is its Block Reflections)
    if (gui.toggle(left(gui, 0), "Materials", g.materials))
    {
        tw.graphicsChanged();
        changed = true;
    }
    const std::vector<std::string> &reflections =
        GraphicsDetail::of(&GraphicsSettings::blockReflections).choices;
    if (gui.cycle(right(gui, 0), "Reflections", reflections, g.blockReflections))
    {
        g.detailChanged();
        tw.graphicsChanged();
        changed = true;
    }

    std::vector<std::string> names;
    for (int i = 1; i < Materials::Count; ++i)
        names.push_back(Materials::name(static_cast<Materials::Id>(i)));
    if (m_material < 1 || m_material >= Materials::Count)
        m_material = 1;
    int picked = m_material - 1;
    if (gui.cycle(wide(gui, 1), "Material", names, picked))
        m_material = picked + 1;
    const Materials::Id id = static_cast<Materials::Id>(m_material);
    gui.text(gui.width() / 2, top(gui) + 2 * kRowStep + 4,
             g.lighting ? std::string("On ") + Materials::usedOn(id)
                        : std::string("Lighting is Classic: set it to Shader to see them"),
             ui::kGrey, ui::Align::Center);

    Materials::Params &p = tw.materials[id];
    bool moved = false;
    for (int f = 0; f < static_cast<int>(Materials::Field::Count); ++f)
    {
        const Materials::Field field = static_cast<Materials::Field>(f);
        const Rect r = f % 2 == 0 ? left(gui, 3 + f / 2) : right(gui, 3 + f / 2);
        moved |= gui.slider(r, Materials::fieldName(field), Materials::field(p, field), 0.0f,
                            Materials::fieldMax(field), 2);
    }
    if (gui.button(right(gui, 6), "Reset"))
    {
        tw.materials.reset(id);
        moved = true;
    }
    if (moved)
    {
        tw.materials.changed();
        m_materialsDirty = true;
        changed = true;
    }
    if (changed)
        tw.damageMe();
    done(tw, gui, 7);
}
