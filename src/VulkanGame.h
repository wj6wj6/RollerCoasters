/************************************************************************
     File:        VulkanGame.h

     Comment:     The program's own window drawn with Vulkan (docs/adr/0022,
                  step 10f): Renderer: Vulkan now opens the game itself
                  (TrainWindow and TrainView, the title, the menus, the
                  track and the cameras), not the preview. This holds what
                  that window draws with: the renderer on the window, the
                  interface (VulkanGui) and, while a world is played, the
                  world (VulkanScene), started when the world is entered
                  and let go of when it is left or swapped for the other
                  island, as TrainView lets go of an island it has left.

                  TrainView fills a VulkanScene::Frame from its camera and
                  settings each frame and lays out the interface as for
                  OpenGL; draw() puts both into the window. No Windows
                  code, no OpenGL.

*************************************************************************/
#pragma once

#include "Ui/Gui.h"
#include "VulkanGui.h"
#include "VulkanRenderer.h"
#include "VulkanScene.h"

#include <memory>
#include <string>
#include <vector>

struct GLFWwindow;

class VulkanGame
{
  public:
    VulkanGame() = default;
    VulkanGame(const VulkanGame &) = delete;
    VulkanGame &operator=(const VulkanGame &) = delete;
    ~VulkanGame()
    {
        stop();
    }

    // Loads Vulkan (volk) and starts the renderer on `window` (made with
    // GLFW_NO_API) and the interface. False, with `error`, when Vulkan
    // cannot draw there: the program then opens with OpenGL.
    static bool load(std::string &error);
    // `validate`: the validation layer when installed (VulkanRenderer::start);
    // the game turns it off while being played and in --benchmark.
    bool start(GLFWwindow *window, std::string &error, bool validate = true);
    void stop();

    // The world: the flat island or the scenery, started the first time
    // and again when the other island is asked for; let go of with
    // leaveWorld() (the title, Quit to Title). Null when it could not
    // start: worldError() says why, and nothing of it is kept. Step 10i:
    // a new world starts with `pack`'s pictures (nullptr: the built-in
    // ones); VulkanScene::setTexturePack() changes them in a world that is
    // already there.
    VulkanScene *enterWorld(bool flat, std::shared_ptr<const TexturePack::Pack> pack = nullptr,
                            int shadowFineSize = 2048, int shadowFarSize = 4096);
    void leaveWorld();
    bool inWorld() const
    {
        return m_scene != nullptr;
    }
    VulkanScene *world()
    {
        return m_scene.get();
    } // null while none is played
    const std::string &worldError() const
    {
        return m_worldError;
    }
    // Counts the worlds started: a new number is a new world, which needs
    // the track again (a new one may well sit where the last one was, so
    // its address says nothing).
    uint64_t worldGeneration() const
    {
        return m_generation;
    }

    // One frame: cleared to `clear`, the world from `world`'s camera and
    // settings (none: the clear colour only, as on the title and the
    // loading screen), the interface over it. False, with `error`, when
    // Vulkan failed.
    bool draw(const float clear[4], const VulkanScene::Frame *world, const ui::Gui &gui,
              std::string &error);

    // Copies the next frame drawn, for a screenshot (--screenshot).
    void captureNext()
    {
        m_renderer.captureNext();
    }
    bool captured(std::vector<unsigned char> &rgba, uint32_t &width, uint32_t &height)
    {
        return m_renderer.captured(rgba, width, height);
    }
    void resized()
    {
        m_renderer.resized();
    }
    void setVsync(bool on)
    {
        m_renderer.setVsync(on);
    }
    const VulkanRenderer::Info &info() const
    {
        return m_renderer.info();
    }
    // Step 10j: F3's card times (VulkanRenderer::timeFrame, stageTimes).
    VulkanRenderer &renderer()
    {
        return m_renderer;
    }

  private:
    VulkanRenderer m_renderer;
    VulkanGui m_gui;
    // the interface timed for F3 as Interface (step 10j)
    VulkanRenderer::Mark m_guiBegin{PerfStage::Interface, true};
    VulkanRenderer::Mark m_guiEnd{PerfStage::Interface, false};
    std::unique_ptr<VulkanScene> m_scene; // while a world is played
    bool m_flat = false;                  // ... which island it has
    uint64_t m_generation = 0;
    std::string m_worldError;
};
