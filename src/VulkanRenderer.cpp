/************************************************************************
     File:        VulkanRenderer.cpp

     Comment:     See VulkanRenderer.h. Read start() from the top: each
                  step makes one object from the ones before it, and
                  stop() lets them go in the opposite order.

*************************************************************************/
#include "VulkanRenderer.h"

#include "VulkanProbe.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h> // after volk.h, so it declares glfwCreateWindowSurface

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace
{
const char kValidationLayer[] = "VK_LAYER_KHRONOS_validation";

// How long the processor waits for the card before it gives up (a frame
// takes milliseconds; a hung driver would otherwise hang the program).
const uint64_t kWaitNanoseconds = 5'000'000'000ull;

std::string failed(const char *call, VkResult result)
{
    return std::string(call) + " failed (VkResult " + std::to_string(result) + ")";
}

const char *formatName(VkFormat format)
{
    switch (format)
    {
    case VK_FORMAT_B8G8R8A8_UNORM:
        return "B8G8R8A8_UNORM";
    case VK_FORMAT_R8G8B8A8_UNORM:
        return "R8G8B8A8_UNORM";
    case VK_FORMAT_B8G8R8A8_SRGB:
        return "B8G8R8A8_SRGB";
    case VK_FORMAT_R8G8B8A8_SRGB:
        return "R8G8B8A8_SRGB";
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        return "A2B10G10R10_UNORM";
    default:
        return "another format";
    }
}

bool hasExtension(VkPhysicalDevice gpu, const char *name)
{
    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, extensions.data());
    for (const VkExtensionProperties &extension : extensions)
        if (std::strcmp(extension.extensionName, name) == 0)
            return true;
    return false;
}

// One image barrier, synchronization2 style: the image moves from one
// layout to another, and the card finishes `srcStage`'s `srcAccess` before
// any `dstStage` work does `dstAccess` on it.
void barrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to,
             VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
             VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    b.srcStageMask = srcStage;
    b.srcAccessMask = srcAccess;
    b.dstStageMask = dstStage;
    b.dstAccessMask = dstAccess;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(commands, &dependency);
}
} // namespace

VulkanRenderer::~VulkanRenderer()
{
    stop();
}

//************************************************************************
//
// * Setting up, in the order the objects need each other
//========================================================================
bool VulkanRenderer::start(GLFWwindow *window, std::string &error)
{
    m_window = window;
    m_info = Info();
    bool skipped = false;
    const bool ok = makeInstance(error) && chooseDevice(error) && makeDevice(error) &&
                    makeSwapchain(skipped, error);
    if (!ok)
        stop();
    return ok;
}

bool VulkanRenderer::makeInstance(std::string &error)
{
    if (volkGetInstanceVersion() < VK_API_VERSION_1_3)
    {
        error = "the Vulkan loader is older than 1.3; update the graphics driver";
        return false;
    }
    // GLFW knows which instance extensions show a window on this system
    // (VK_KHR_surface plus VK_KHR_win32_surface on Windows, the X11 or
    // Wayland one on Linux).
    uint32_t glfwCount = 0;
    const char **glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwCount);
    if (!glfwExtensions)
    {
        error = "GLFW found no way to show Vulkan in a window here";
        return false;
    }
    std::vector<const char *> extensions(glfwExtensions, glfwExtensions + glfwCount);

    // The validation layer sits between the program and the driver and
    // checks every call against the specification: Vulkan itself checks
    // almost nothing, so a mistake is otherwise a crash or a wrong picture
    // later. It is part of the Vulkan SDK, so on only where installed.
    m_info.validation = VulkanProbe::hasValidationLayer();
    std::vector<const char *> layers;
    VkDebugUtilsMessengerCreateInfoEXT messenger{};
    if (m_info.validation)
    {
        layers.push_back(kValidationLayer);
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        messenger.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        messenger.pfnUserCallback = onValidation;
        messenger.pUserData = this;
    }

    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "RollerCoasters";
    app.pEngineName = "RollerCoasters";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    // Chained here as well, the messenger also hears about vkCreateInstance
    // and vkDestroyInstance themselves.
    info.pNext = m_info.validation ? &messenger : nullptr;
    info.pApplicationInfo = &app;
    info.enabledLayerCount = static_cast<uint32_t>(layers.size());
    info.ppEnabledLayerNames = layers.data();
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    VkResult result = vkCreateInstance(&info, nullptr, &m_instance);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateInstance", result);
        return false;
    }
    volkLoadInstance(m_instance);
    if (m_info.validation)
        vkCreateDebugUtilsMessengerEXT(m_instance, &messenger, nullptr, &m_messenger);

    // The surface: the window as something Vulkan can draw into. GLFW makes
    // it with the right platform call (vkCreateWin32SurfaceKHR, ...).
    result = glfwCreateWindowSurface(m_instance, m_window, nullptr, &m_surface);
    if (result != VK_SUCCESS)
    {
        error = failed("glfwCreateWindowSurface", result);
        return false;
    }
    return true;
}

bool VulkanRenderer::chooseDevice(std::string &error)
{
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    if (count > 0)
        vkEnumeratePhysicalDevices(m_instance, &count, devices.data());
    devices.resize(count);

    // The same choice as VulkanProbe's, but a card only counts here if one
    // queue family can both draw and show in this window, and it can make
    // a swapchain at all.
    std::vector<VulkanProbe::Gpu> gpus;
    std::vector<uint32_t> families;
    for (VkPhysicalDevice device : devices)
    {
        VulkanProbe::Gpu gpu = VulkanProbe::describe(device);
        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> properties(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, properties.data());
        uint32_t family = UINT32_MAX;
        for (uint32_t i = 0; i < familyCount && family == UINT32_MAX; ++i)
        {
            VkBool32 presents = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(device, i, m_surface, &presents);
            if ((properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presents)
                family = i;
        }
        gpu.graphics =
            family != UINT32_MAX && hasExtension(device, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        gpus.push_back(gpu);
        families.push_back(family);
    }
    const int chosen = VulkanProbe::chooseGpu(gpus);
    if (chosen < 0)
    {
        error = gpus.empty() ? "Vulkan found no graphics card"
                             : "no graphics card here can draw with Vulkan 1.3 into this window";
        return false;
    }
    m_gpu = devices[static_cast<size_t>(chosen)];
    m_queueFamily = families[static_cast<size_t>(chosen)];
    m_info.gpu = gpus[static_cast<size_t>(chosen)].name;
    return true;
}

bool VulkanRenderer::makeDevice(std::string &error)
{
    // The logical device: the program's own use of the card, with the
    // features it switches on. Each Vulkan version's features are a
    // structure of their own, chained through pNext; dynamic rendering
    // (draw without render pass objects) and synchronization2 (the
    // clearer barriers above) are the two this renderer is written with.
    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features13.dynamicRendering = VK_TRUE;
    features13.synchronization2 = VK_TRUE;
    VkPhysicalDeviceFeatures2 features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features.pNext = &features13;

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue{};
    queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue.queueFamilyIndex = m_queueFamily;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;

    const char *const extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.pNext = &features;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = 1;
    info.ppEnabledExtensionNames = extensions;
    VkResult result = vkCreateDevice(m_gpu, &info, nullptr, &m_device);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDevice", result);
        return false;
    }
    // The device's functions straight from the driver, skipping the
    // loader's dispatch on every call.
    volkLoadDevice(m_device);
    vkGetDeviceQueue(m_device, m_queueFamily, 0, &m_queue);

    // Commands are recorded into a buffer from a pool; this pool lets the
    // one buffer be recorded again every frame.
    VkCommandPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = m_queueFamily;
    result = vkCreateCommandPool(m_device, &pool, nullptr, &m_pool);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateCommandPool", result);
        return false;
    }
    VkCommandBufferAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate.commandPool = m_pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    result = vkAllocateCommandBuffers(m_device, &allocate, &m_commands);
    if (result != VK_SUCCESS)
    {
        error = failed("vkAllocateCommandBuffers", result);
        return false;
    }

    // The fence starts signalled, so the first frame's wait returns at once.
    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    if ((result = vkCreateFence(m_device, &fence, nullptr, &m_frameDone)) != VK_SUCCESS ||
        (result = vkCreateSemaphore(m_device, &semaphore, nullptr, &m_acquired)) != VK_SUCCESS)
    {
        error = failed("vkCreateFence / vkCreateSemaphore", result);
        return false;
    }
    return true;
}

bool VulkanRenderer::makeSwapchain(bool &skipped, std::string &error)
{
    skipped = false;
    VkSurfaceCapabilitiesKHR caps{};
    VkResult result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_gpu, m_surface, &caps);
    if (result != VK_SUCCESS)
    {
        error = failed("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", result);
        return false;
    }
    // The pictures' size: the window's, unless the system says otherwise.
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX)
    {
        int width = 0, height = 0;
        glfwGetFramebufferSize(m_window, &width, &height);
        extent.width = std::clamp(static_cast<uint32_t>(width), caps.minImageExtent.width,
                                  caps.maxImageExtent.width);
        extent.height = std::clamp(static_cast<uint32_t>(height), caps.minImageExtent.height,
                                   caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0)
    {
        skipped = true; // minimised: nothing to draw into until it comes back
        return true;
    }

    // The pixel format: plain 8-bit BGRA or RGBA, as the OpenGL window has.
    // An _SRGB format would turn the colours the program writes from linear
    // light into the screen's curve, and every colour would come out paler
    // than OpenGL's until the shaders are written for it.
    uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu, m_surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu, m_surface, &count, formats.data());
    if (formats.empty())
    {
        error = "the window offers no pixel format";
        return false;
    }
    VkSurfaceFormatKHR format = formats[0];
    for (const VkSurfaceFormatKHR &f : formats)
        if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
            f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            format = f;
            break;
        }

    // One more picture than the least the system allows, so the card need
    // not wait for the screen to give one back.
    uint32_t images = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && images > caps.maxImageCount)
        images = caps.maxImageCount;

    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = m_surface;
    info.minImageCount = images;
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; // one queue uses them
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    // FIFO: each picture waits for the screen's refresh, as
    // glfwSwapInterval(1) does. Every Vulkan driver must offer it.
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    // The old swapchain, if this is a resize: the system may reuse its memory.
    const VkSwapchainKHR old = m_swapchain;
    info.oldSwapchain = old;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    result = vkCreateSwapchainKHR(m_device, &info, nullptr, &swapchain);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateSwapchainKHR", result);
        return false;
    }
    dropSwapchain(swapchain);
    m_swapchain = swapchain;
    m_format = format.format;
    m_extent = extent;

    // The swapchain made the pictures itself; the program gets their
    // handles, and a view of each one (which part, read as what format).
    count = 0;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, nullptr);
    m_images.resize(count);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, m_images.data());
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (VkImage image : m_images)
    {
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = m_format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageView made = VK_NULL_HANDLE;
        result = vkCreateImageView(m_device, &view, nullptr, &made);
        if (result != VK_SUCCESS)
        {
            error = failed("vkCreateImageView", result);
            return false;
        }
        m_views.push_back(made);
        // One "drawn" semaphore for each picture, not one for the frame:
        // the screen may still hold the last one when the next frame starts.
        VkSemaphore drawn = VK_NULL_HANDLE;
        result = vkCreateSemaphore(m_device, &semaphore, nullptr, &drawn);
        if (result != VK_SUCCESS)
        {
            error = failed("vkCreateSemaphore", result);
            return false;
        }
        m_drawn.push_back(drawn);
    }
    m_info.format = formatName(m_format);
    m_info.images = count;
    m_info.width = extent.width;
    m_info.height = extent.height;
    ++m_info.swapchainsMade;
    return true;
}

void VulkanRenderer::dropSwapchain(VkSwapchainKHR keep)
{
    for (VkImageView view : m_views)
        vkDestroyImageView(m_device, view, nullptr);
    for (VkSemaphore drawn : m_drawn)
        vkDestroySemaphore(m_device, drawn, nullptr);
    m_views.clear();
    m_drawn.clear();
    m_images.clear();
    if (m_swapchain != VK_NULL_HANDLE && m_swapchain != keep)
        vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
    m_swapchain = VK_NULL_HANDLE;
}

//************************************************************************
//
// * A frame
//========================================================================
void VulkanRenderer::record(uint32_t image, const float rgba[4])
{
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(m_commands, &begin);

    // The picture's layout is how its pixels are arranged in memory; each
    // use wants its own. Last frame's contents do not matter (they are
    // cleared), so from UNDEFINED, which lets the card throw them away.
    barrier(
        m_commands, m_images[image], VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

    // Dynamic rendering: draw into these attachments, clearing first
    // (glClearColor + glClear in one). Steps 4 to 9 draw between begin and end.
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = m_views[image];
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    for (int i = 0; i < 4; ++i)
        colour.clearValue.color.float32[i] = rgba[i];
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, m_extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    vkCmdBeginRendering(m_commands, &rendering);
    vkCmdEndRendering(m_commands);

    // Then the layout the screen reads. Nothing on the card waits for it:
    // presenting waits on the "drawn" semaphore instead.
    barrier(m_commands, m_images[image], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, 0);
    vkEndCommandBuffer(m_commands);
}

bool VulkanRenderer::drawFrame(const float rgba[4], std::string &error)
{
    if (m_device == VK_NULL_HANDLE)
    {
        error = "Vulkan is not started";
        return false;
    }
    // 1. Wait until the card has finished the last frame, so its command
    //    buffer and semaphores can be used again.
    VkResult result = vkWaitForFences(m_device, 1, &m_frameDone, VK_TRUE, kWaitNanoseconds);
    if (result != VK_SUCCESS)
    {
        error = failed("vkWaitForFences", result);
        return false;
    }

    // A resize (or a minimised window coming back): a swapchain of the new
    // size. Nothing may still use the old one, hence the wait for the card.
    if (m_resized || m_swapchain == VK_NULL_HANDLE)
    {
        m_resized = false;
        vkDeviceWaitIdle(m_device);
        bool skipped = false;
        if (!makeSwapchain(skipped, error))
            return false;
        if (skipped)
        {
            m_resized = true; // try again next frame
            return true;
        }
    }

    // 2. Ask the swapchain for a free picture. It answers at once with its
    //    number; m_acquired is signalled when the screen has really let go.
    uint32_t image = 0;
    result = vkAcquireNextImageKHR(m_device, m_swapchain, kWaitNanoseconds, m_acquired,
                                   VK_NULL_HANDLE, &image);
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
    {
        m_resized = true; // the window changed before we heard: no frame this time
        return true;
    }
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
    {
        error = failed("vkAcquireNextImageKHR", result);
        return false;
    }

    // 3. Record what to do, and hand it to the queue: wait for the picture
    //    before writing colour into it, signal "drawn" and the fence after.
    vkResetFences(m_device, 1, &m_frameDone);
    vkResetCommandBuffer(m_commands, 0);
    record(image, rgba);

    VkSemaphoreSubmitInfo wait{};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait.semaphore = m_acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphoreSubmitInfo signal{};
    signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signal.semaphore = m_drawn[image];
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = m_commands;
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.waitSemaphoreInfoCount = 1;
    submit.pWaitSemaphoreInfos = &wait;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    submit.signalSemaphoreInfoCount = 1;
    submit.pSignalSemaphoreInfos = &signal;
    result = vkQueueSubmit2(m_queue, 1, &submit, m_frameDone);
    if (result != VK_SUCCESS)
    {
        error = failed("vkQueueSubmit2", result);
        return false;
    }

    // 4. Show it once it is drawn (glfwSwapBuffers' half of the work).
    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &m_drawn[image];
    present.swapchainCount = 1;
    present.pSwapchains = &m_swapchain;
    present.pImageIndices = &image;
    result = vkQueuePresentKHR(m_queue, &present);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
        m_resized = true;
    else if (result != VK_SUCCESS)
    {
        error = failed("vkQueuePresentKHR", result);
        return false;
    }
    ++m_info.frames;
    return true;
}

//************************************************************************
//
// * Letting go, newest first
//========================================================================
void VulkanRenderer::stop()
{
    if (m_device != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(m_device); // nothing may be in use when it goes
        dropSwapchain();
        if (m_acquired != VK_NULL_HANDLE)
            vkDestroySemaphore(m_device, m_acquired, nullptr);
        if (m_frameDone != VK_NULL_HANDLE)
            vkDestroyFence(m_device, m_frameDone, nullptr);
        if (m_pool != VK_NULL_HANDLE)
            vkDestroyCommandPool(m_device, m_pool, nullptr); // and its buffer
        vkDestroyDevice(m_device, nullptr);
    }
    m_acquired = VK_NULL_HANDLE;
    m_frameDone = VK_NULL_HANDLE;
    m_pool = VK_NULL_HANDLE;
    m_commands = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_queue = VK_NULL_HANDLE;
    m_gpu = VK_NULL_HANDLE;
    if (m_instance != VK_NULL_HANDLE)
    {
        if (m_surface != VK_NULL_HANDLE)
            vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
        if (m_messenger != VK_NULL_HANDLE)
            vkDestroyDebugUtilsMessengerEXT(m_instance, m_messenger, nullptr);
        vkDestroyInstance(m_instance, nullptr);
    }
    m_surface = VK_NULL_HANDLE;
    m_messenger = VK_NULL_HANDLE;
    m_instance = VK_NULL_HANDLE;
}

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanRenderer::onValidation(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT *data, void *self)
{
    VulkanRenderer *renderer = static_cast<VulkanRenderer *>(self);
    const bool isError = (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0;
    if (isError)
        ++renderer->m_info.validationErrors;
    else
        ++renderer->m_info.validationWarnings;
    std::fprintf(stderr, "Vulkan validation %s: %s\n", isError ? "error" : "warning",
                 data && data->pMessage ? data->pMessage : "");
    return VK_FALSE; // the call goes on as if nothing was said
}
