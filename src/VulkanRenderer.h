/************************************************************************
     File:        VulkanRenderer.h

     Comment:     Step 2 of the move to Vulkan (docs/adr/0022): the
                  smallest renderer that shows something. It fills a GLFW
                  window with one colour every frame, which already needs
                  most of Vulkan's set-up:

                    instance      the program's connection to Vulkan, with
                                  the validation layer when it is installed
                    surface       the window, as Vulkan sees it
                    device        the chosen card (VulkanProbe::chooseGpu)
                                  and one queue that both draws and shows
                    swapchain     the few pictures the card draws into and
                                  hands to the screen in turn
                    command       what to do this frame, recorded into a
                    buffer        command buffer and submitted to the queue
                    fence and     who waits for whom: the processor for
                    semaphores    the card, the drawing for the screen

                  OpenGL did all of this inside glfwCreateWindow,
                  glfwMakeContextCurrent and glfwSwapBuffers.

                  One frame at a time: drawFrame() waits for the last one
                  to finish before it starts the next. Step 3 lets the
                  processor run a frame ahead.

*************************************************************************/
#pragma once

#include <volk.h>

#include <cstdint>
#include <string>
#include <vector>

struct GLFWwindow;

class VulkanRenderer
{
  public:
    // What the renderer ended up with, for the window title and --doctor.
    struct Info
    {
        std::string gpu;         // the card's name
        std::string format;      // the swapchain's pixel format, "B8G8R8A8_UNORM"
        uint32_t images = 0;     // pictures in the swapchain
        uint32_t width = 0;      // their size, in pixels
        uint32_t height = 0;     //
        bool validation = false; // the validation layer is on
        int validationErrors = 0;
        int validationWarnings = 0;
        int swapchainsMade = 0; // the first one, then once for each resize
        uint64_t frames = 0;    // frames shown
    };

    VulkanRenderer() = default;
    ~VulkanRenderer();
    VulkanRenderer(const VulkanRenderer &) = delete;
    VulkanRenderer &operator=(const VulkanRenderer &) = delete;

    // Sets Vulkan up for a window made with GLFW_CLIENT_API = GLFW_NO_API
    // (no OpenGL context). volkInitialize() must have succeeded first.
    // False, with a message, if anything is missing; stop() is then done.
    bool start(GLFWwindow *window, std::string &error);

    // Fills the window with rgba (0..1, as glClearColor) and shows it.
    // Returns false, with a message, only when Vulkan fails for good (the
    // device is lost); a window being resized or minimised is handled here.
    bool drawFrame(const float rgba[4], std::string &error);

    // The window's size changed (GLFW's framebuffer size callback): the
    // swapchain is made again before the next frame.
    void resized()
    {
        m_resized = true;
    }

    // Lets everything go, newest first. Safe to call twice.
    void stop();

    const Info &info() const
    {
        return m_info;
    }

  private:
    bool makeInstance(std::string &error);
    bool chooseDevice(std::string &error);
    bool makeDevice(std::string &error);
    // Makes the swapchain for the window's size now (again after a resize).
    // `skipped` is set when the window has no size (minimised).
    bool makeSwapchain(bool &skipped, std::string &error);
    void dropSwapchain(VkSwapchainKHR keep = VK_NULL_HANDLE);
    void record(uint32_t image, const float rgba[4]);

    static VKAPI_ATTR VkBool32 VKAPI_CALL onValidation(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT types,
        const VkDebugUtilsMessengerCallbackDataEXT *data, void *self);

    GLFWwindow *m_window = nullptr;
    Info m_info;
    bool m_resized = false;

    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_messenger = VK_NULL_HANDLE;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkPhysicalDevice m_gpu = VK_NULL_HANDLE;
    uint32_t m_queueFamily = 0;
    VkDevice m_device = VK_NULL_HANDLE;
    VkQueue m_queue = VK_NULL_HANDLE;

    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_format = VK_FORMAT_UNDEFINED;
    VkExtent2D m_extent{};
    std::vector<VkImage> m_images;           // owned by the swapchain
    std::vector<VkImageView> m_views;        // one for each image: how to read it
    std::vector<VkSemaphore> m_drawn;        // signalled when that image is drawn
    VkSemaphore m_acquired = VK_NULL_HANDLE; // signalled when an image is free
    VkFence m_frameDone = VK_NULL_HANDLE;    // signalled when the card is done

    VkCommandPool m_pool = VK_NULL_HANDLE;
    VkCommandBuffer m_commands = VK_NULL_HANDLE;
};
