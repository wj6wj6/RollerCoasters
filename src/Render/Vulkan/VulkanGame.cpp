/************************************************************************
     File:        VulkanGame.cpp

     Comment:     See VulkanGame.h.

*************************************************************************/
#include "VulkanGame.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <exception>
#include <utility>

namespace
{
const char *const kNoWorld = "The world could not go onto the card: ";
}

bool VulkanGame::load(std::string &error, VulkanFrameGeneration *generation)
{
    // volk finds the Vulkan loader; GLFW is told (before glfwInit) to use
    // the same one rather than opening it a second time on its own.
    if (volkInitialize() != VK_SUCCESS)
    {
        error = "the Vulkan loader (vulkan-1.dll / libvulkan.so.1) was not found";
        return false;
    }
    if (generation)
        generation->load();
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    return true;
}

bool VulkanGame::start(GLFWwindow *window, std::string &error, bool validate)
{
    if (!glfwVulkanSupported())
    {
        error = "GLFW cannot show Vulkan in a window here";
        return false;
    }
    if (m_renderer.start(window, error, validate) && m_gui.start(m_renderer, error))
        return true;
    stop();
    return false;
}

void VulkanGame::stop()
{
    leaveWorld(); // before the renderer: the world's objects belong to its device
    m_gui.stop();
    m_renderer.stop();
}

VulkanScene *VulkanGame::enterWorld(bool flat, std::shared_ptr<const TexturePack::Pack> pack,
                                    int shadowFineSize, int shadowFarSize)
{
    finishLoading();
    if (m_scene && m_flat == flat && !m_archipelago)
        return m_scene.get();
    // the other island: the one left is let go of first, as TrainView's
    leaveWorld();
    m_flat = flat;
    m_archipelago = false;
    m_worldError.clear();
    m_scene = std::make_unique<VulkanScene>();
    ++m_generation;
    VulkanScene::Setup setup;
    setup.flat = flat;
    // a new track stands on the scenery's trestles, and the Chase camera
    // asks where the blocks are (VulkanScene::solidAt)
    setup.keepWorld = true;
    setup.pack = std::move(pack);
    setup.shadowFineSize = shadowFineSize;
    setup.shadowFarSize = shadowFarSize;
    std::string error;
    if (!m_scene->start(m_renderer, setup, error))
    {
        m_worldError = kNoWorld + error;
        m_scene.reset(); // (start() let go of what did start)
    }
    return m_scene.get();
}

void VulkanGame::loadWorld(const VulkanScene::Order &order)
{
    m_renderer.generation().pause();
    if (m_loader.joinable())
        leaveWorld(); // (the other island asked for while this one loads)
    std::unique_ptr<VulkanScene> left = std::move(m_scene);
    m_flat = order.setup.flat;
    m_archipelago = order.setup.archipelago;
    m_worldError.clear();
    ++m_generation;
    m_scene = std::make_unique<VulkanScene>();
    m_scene->beginLoad(order);
    m_loadOk = false;
    m_loadError.clear();
    m_loadDone = false;
    m_loader = std::thread([this, order, old = std::move(left)]() mutable {
        // (an exception may not leave a thread: told as any other failure)
        try
        {
            if (old)
                m_renderer.waitIdle(); // its last frames may still read it
            old.reset();
            m_loadOk = m_scene->load(m_renderer, order, m_loadError);
        }
        catch (const std::exception &e)
        {
            m_loadError = e.what();
        }
        m_loadDone = true;
    });
}

bool VulkanGame::worldLoading()
{
    if (m_loader.joinable() && m_loadDone)
        finishLoading();
    return m_loader.joinable();
}

void VulkanGame::finishLoading()
{
    if (!m_loader.joinable())
        return;
    m_loader.join();
    if (m_loadOk)
    {
        m_scene->finishLoad();
        return;
    }
    m_worldError = kNoWorld + m_loadError;
    m_scene.reset(); // (load() let go of what did start)
}

void VulkanGame::leaveWorld()
{
    m_renderer.generation().pause();
    if (m_loader.joinable())
    {
        m_scene->cancelLoad();
        finishLoading();
        m_worldError.clear(); // (left, not failed)
    }
    if (!m_scene)
        return;
    m_renderer.waitIdle(); // its last frames may still read it
    m_scene.reset();       // (its pieces stop with it)
}

bool VulkanGame::draw(const float clear[4], const VulkanScene::Frame *world, const ui::Gui &gui,
                      std::string &error)
{
    m_renderer.setGenerationScene(world && world->frameGeneration && world->sun && !world->frozen);
    m_gui.set(gui);
    m_guiBegin.setRenderer(&m_renderer);
    m_guiEnd.setRenderer(&m_renderer);
    if (!world || !this->world()) // (a world that loads is its thread's)
        return m_renderer.drawFrame(clear, error, VulkanRenderer::Workload(),
                                    {&m_guiBegin, &m_gui, &m_guiEnd});
    std::vector<VulkanRenderer::Overlay *> overlays;
    {
        // (F3: the frame's numbers into every piece, the processor's setup)
        const PerfScope setup(PerfStage::Setup);
        overlays = m_scene->frame(*world, &m_gui);
    }
    // (the interface is the scene's last overlay: F3's Interface round it)
    if (!overlays.empty() && overlays.back() == &m_gui)
    {
        overlays.insert(overlays.end() - 1, &m_guiBegin);
        overlays.push_back(&m_guiEnd);
    }
    return m_renderer.drawFrame(clear, error, VulkanRenderer::Workload(), overlays);
}
