/************************************************************************
     File:        VulkanRenderer.cpp

     Comment:     See VulkanRenderer.h. Read start() from the top: each
                  step makes one object from the ones before it, and
                  stop() lets them go in the opposite order.

*************************************************************************/
#include "VulkanRenderer.h"

#include "VulkanProbe.h"
#include "VulkanDlss.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h> // after volk.h, so it declares glfwCreateWindowSurface

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace
{
const char kValidationLayer[] = "VK_LAYER_KHRONOS_validation";

using Clock = std::chrono::steady_clock;

double millisecondsSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// Does a layer (or the loader, for nullptr) offer this instance extension?
bool hasInstanceExtension(const char *layer, const char *name)
{
    uint32_t count = 0;
    vkEnumerateInstanceExtensionProperties(layer, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateInstanceExtensionProperties(layer, &count, extensions.data());
    for (const VkExtensionProperties &extension : extensions)
        if (std::strcmp(extension.extensionName, name) == 0)
            return true;
    return false;
}

const char *presentModeName(VkPresentModeKHR mode)
{
    switch (mode)
    {
    case VK_PRESENT_MODE_FIFO_KHR:
        return "FIFO";
    case VK_PRESENT_MODE_MAILBOX_KHR:
        return "MAILBOX";
    case VK_PRESENT_MODE_IMMEDIATE_KHR:
        return "IMMEDIATE";
    default:
        return "another mode";
    }
}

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
             VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess,
             VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT)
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
    b.subresourceRange = {aspect, 0, 1, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(commands, &dependency);
}

// Step 5: the depth buffer's format. Every card must offer D16 and one of
// X8_D24 or D32_SFLOAT for depth; 32-bit float first, as precise as
// OpenGL's 24-bit depth buffer or more. Step 10h: with a stencil beside it
// first (8 bits, as OpenGL's window has with GLFW's default
// GLFW_STENCIL_BITS), for Lighting off's planar shadows; every card offers
// D32_SFLOAT_S8_UINT or D24_UNORM_S8_UINT. Without one, they are left out.
VkFormat chooseDepthFormat(VkPhysicalDevice gpu)
{
    for (VkFormat format :
         {VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT,
          VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D16_UNORM})
    {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(gpu, format, &properties);
        if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
            return format;
    }
    return VK_FORMAT_UNDEFINED;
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
bool VulkanRenderer::start(GLFWwindow *window, std::string &error, bool validate)
{
    m_window = window;
    m_info = Info();
    m_validationErrors = m_validationWarnings = 0;
    m_validate = validate;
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
    m_info.validation = m_validate && VulkanProbe::hasValidationLayer();
    std::vector<const char *> layers;
    if (m_generation.proxied())
    {
        layers.push_back("VK_LAYER_RollerCoasters_fg_sync");
        // Streamline identifies its private images via debug-utils names
        // even in a shipping build. No debug messenger is needed for this.
        if (!m_info.validation && hasInstanceExtension(nullptr, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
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
    // Synchronisation validation (step 3): the layer also follows every
    // picture and buffer from one command to the next and reports one
    // used before the work that writes it is done (a missing barrier or
    // semaphore). It is off by default, being slower.
    const VkValidationFeatureEnableEXT syncCheck =
        VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    VkValidationFeaturesEXT features{};
    m_info.syncValidation =
        // Streamline's proxy accepts only globally advertised instance
        // extensions. Enable synchronization checks via VK_LAYER_VALIDATE_SYNC instead.
        m_info.validation && !m_generation.proxied() &&
        hasInstanceExtension(kValidationLayer, VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
    if (m_info.syncValidation)
    {
        extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        features.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
        features.pNext = &messenger;
        features.enabledValidationFeatureCount = 1;
        features.pEnabledValidationFeatures = &syncCheck;
    }

    const auto baseExtensions = static_cast<uint32_t>(extensions.size());
    m_dlssCapable =
        m_allowDlss &&
        VulkanDlss::extensions(VK_NULL_HANDLE, VK_NULL_HANDLE, extensions, [](const char *name) {
            return hasInstanceExtension(nullptr, name);
        });
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "RollerCoasters";
    app.pEngineName = "RollerCoasters";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    // Chained here as well, the messenger also hears about vkCreateInstance
    // and vkDestroyInstance themselves.
    info.pNext = m_info.syncValidation ? static_cast<const void *>(&features)
                 : m_info.validation   ? static_cast<const void *>(&messenger)
                                       : nullptr;
    info.pApplicationInfo = &app;
    info.enabledLayerCount = static_cast<uint32_t>(layers.size());
    info.ppEnabledLayerNames = layers.data();
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    VkResult result = m_generation.createInstance(info, &m_instance);
    if (result != VK_SUCCESS && info.enabledExtensionCount > baseExtensions)
    {
        m_dlssCapable = false;
        info.enabledExtensionCount = baseExtensions;
        result = m_generation.createInstance(info, &m_instance);
    }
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
    std::vector<bool> computeFamilies;
    for (VkPhysicalDevice device : devices)
    {
        VulkanProbe::Gpu gpu = VulkanProbe::describe(device);
        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> properties(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, properties.data());
        // (one that runs compute shaders too, if there is one: the wave
        // equation's grid steps in them, step 8b)
        uint32_t family = UINT32_MAX;
        bool computes = false;
        for (uint32_t i = 0; i < familyCount && !computes; ++i)
        {
            VkBool32 presents = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(device, i, m_surface, &presents);
            if ((properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presents)
            {
                computes = (properties[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
                if (family == UINT32_MAX || computes)
                    family = i;
            }
        }
        computeFamilies.push_back(computes);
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
    m_queueComputes = computeFamilies[static_cast<size_t>(chosen)];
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
    // Points wider than a pixel (step 8d's specks and bubbles), where the
    // card can: without it they are drawn one pixel wide.
    VkPhysicalDeviceFeatures has{};
    vkGetPhysicalDeviceFeatures(m_gpu, &has);
    features.features.largePoints = has.largePoints;
    m_largePoints = has.largePoints == VK_TRUE;
    // Step 10l (ADR 0028): a vertex shader's gl_ClipDistance, the mirrored
    // picture's cut below the water without a discard, where it can
    features.features.shaderClipDistance = has.shaderClipDistance;
    m_clipDistance = has.shaderClipDistance == VK_TRUE;

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue{};
    queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue.queueFamilyIndex = m_queueFamily;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;

    std::vector<const char *> extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    // Ray tracing (ADR 0037), where the card has all of it: structures to
    // trace through, rays from any shader, and buffers read by address
    // (what a build reads, and what a ray hit); and a queue that computes,
    // which building them needs.
    VkPhysicalDeviceVulkan12Features features12{};
    features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR structures{};
    structures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    VkPhysicalDeviceRayQueryFeaturesKHR rays{};
    rays.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    m_rayTracing = false;
    if (m_allowRays && m_queueComputes &&
        hasExtension(m_gpu, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
        hasExtension(m_gpu, VK_KHR_RAY_QUERY_EXTENSION_NAME) &&
        hasExtension(m_gpu, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME))
    {
        VkPhysicalDeviceFeatures2 offered{};
        offered.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        offered.pNext = &features12;
        features12.pNext = &structures;
        structures.pNext = &rays;
        vkGetPhysicalDeviceFeatures2(m_gpu, &offered);
        // (and every picture in one array, for what a reflection's ray hits)
        VkPhysicalDeviceProperties card{};
        vkGetPhysicalDeviceProperties(m_gpu, &card);
        const uint32_t pictures = 2048; // VulkanRays::kPictures and what else a shader reads
        m_rayTracing = features12.bufferDeviceAddress && structures.accelerationStructure &&
                       rays.rayQuery && has.shaderSampledImageArrayDynamicIndexing &&
                       features12.shaderSampledImageArrayNonUniformIndexing &&
                       features12.descriptorBindingPartiallyBound &&
                       card.limits.maxPerStageDescriptorSamplers >= pictures &&
                       card.limits.maxPerStageDescriptorSampledImages >= pictures &&
                       card.limits.maxPerStageResources >= pictures;
    }
    if (m_rayTracing)
    {
        // (only what is used: the structures asked with had every feature on)
        features12 = {};
        features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        features12.bufferDeviceAddress = VK_TRUE;
        features12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
        features12.descriptorBindingPartiallyBound = VK_TRUE;
        features.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
        structures = {};
        structures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
        structures.accelerationStructure = VK_TRUE;
        rays.rayQuery = VK_TRUE;
        rays.pNext = nullptr;
        structures.pNext = &rays;
        features12.pNext = &structures;
        features13.pNext = &features12;
        for (const char *name :
             {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
              VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME})
            extensions.push_back(name);
        VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{};
        limits.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
        VkPhysicalDeviceProperties2 card{};
        card.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        card.pNext = &limits;
        vkGetPhysicalDeviceProperties2(m_gpu, &card);
        m_scratchAlignment = (std::max)(limits.minAccelerationStructureScratchOffsetAlignment, 1u);
    }
    // (asked of the card, not the device: nothing to switch on)
    m_memoryBudget = hasExtension(m_gpu, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    const auto baseExtensions = static_cast<uint32_t>(extensions.size());
    VkPhysicalDeviceProperties adapter{};
    vkGetPhysicalDeviceProperties(m_gpu, &adapter);
    m_dlssCapable = m_dlssCapable && m_queueComputes && adapter.vendorID == 0x10de &&
                    VulkanDlss::extensions(m_instance, m_gpu, extensions, [&](const char *name) {
                        return hasExtension(m_gpu, name);
                    });
    if (m_dlssCapable)
    {
        // Vulkan 1.3 SPIR-V uses OpDemoteToHelperInvocation for the train
        // velocity shader's discard of hidden pixels.
        VkPhysicalDeviceVulkan13Features supported{};
        supported.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        VkPhysicalDeviceFeatures2 available{};
        available.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        available.pNext = &supported;
        vkGetPhysicalDeviceFeatures2(m_gpu, &available);
        if (m_generation.proxied())
        {
            features13.privateData = supported.privateData;
            if (hasExtension(m_gpu, VK_KHR_PRESENT_ID_EXTENSION_NAME))
                extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        }
        features13.shaderDemoteToHelperInvocation = supported.shaderDemoteToHelperInvocation;
        m_dlssCapable = supported.shaderDemoteToHelperInvocation != 0;
    }
    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.pNext = &features;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    VkResult result = vkCreateDevice(m_gpu, &info, nullptr, &m_device);
    if (result != VK_SUCCESS && info.enabledExtensionCount > baseExtensions)
    {
        m_dlssCapable = false;
        info.enabledExtensionCount = baseExtensions;
        result = vkCreateDevice(m_gpu, &info, nullptr, &m_device);
    }
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDevice", result);
        return false;
    }
    // The device's functions straight from the driver, skipping the
    // loader's dispatch on every call.
    volkLoadDevice(m_device);
    m_generation.checkAdapter(*this);
    if (m_generation.proxied() && !m_generation.available())
    {
        error = m_generation.status();
        return false;
    }
    m_generationRequested = m_generation.available() ? 1 : 0;
    vkGetDeviceQueue(m_device, m_queueFamily, 0, &m_queue);
    m_depthFormat = chooseDepthFormat(m_gpu);
    if (m_depthFormat == VK_FORMAT_UNDEFINED)
    {
        error = "the card offers no depth buffer format";
        return false;
    }

    // Commands are recorded into buffers from a pool; this pool lets each
    // buffer be recorded again, once its frame is done.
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
    // Two command buffers, a fence and an "acquired" semaphore for every
    // frame that may be in flight: while the card works through one frame's,
    // the processor fills the next one's. (The first command buffer is the
    // work before the scene, Overlay::prepare.) The fences start signalled,
    // so the first wait on each returns at once.
    VkCommandBufferAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate.commandPool = m_pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (Frame &frame : m_frames)
        if ((result = vkAllocateCommandBuffers(m_device, &allocate, &frame.before)) != VK_SUCCESS ||
            (result = vkAllocateCommandBuffers(m_device, &allocate, &frame.commands)) !=
                VK_SUCCESS ||
            (result = vkCreateFence(m_device, &fence, nullptr, &frame.done)) != VK_SUCCESS ||
            (result = vkCreateSemaphore(m_device, &semaphore, nullptr, &frame.acquired)) !=
                VK_SUCCESS)
        {
            error = failed("vkAllocateCommandBuffers / vkCreateFence / vkCreateSemaphore", result);
            return false;
        }
    m_frame = 0;
    m_info.framesInFlight = m_frameCount;

    // Timestamps: the card writes its clock into a query pool at a point
    // in the commands; four of them give the card's time for the frame
    // (the work before the scene, then the scene).
    // Read only after the frame's fence, so reading never waits.
    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(m_gpu, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(m_gpu, &familyCount, families.data());
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(m_gpu, &properties);
    if (families[m_queueFamily].timestampValidBits > 0 && properties.limits.timestampPeriod > 0)
    {
        VkQueryPoolCreateInfo queries{};
        queries.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        queries.queryType = VK_QUERY_TYPE_TIMESTAMP;
        // (step 10j: and each frame's stage stamps after them)
        queries.queryCount = (kQueriesPerFrame + kStageStamps) * kMaxFramesInFlight;
        if (vkCreateQueryPool(m_device, &queries, nullptr, &m_timestamps) == VK_SUCCESS)
            m_tickNanoseconds = properties.limits.timestampPeriod;
    }
    return true;
}

bool VulkanRenderer::cardMemory(double &used, double &budget) const
{
    if (!m_memoryBudget)
        return false;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT now{};
    now.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 card{};
    card.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    card.pNext = &now;
    vkGetPhysicalDeviceMemoryProperties2(m_gpu, &card);
    used = budget = 0.0;
    for (uint32_t i = 0; i < card.memoryProperties.memoryHeapCount; ++i)
        if (card.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
        {
            used += static_cast<double>(now.heapUsage[i]) / (1024.0 * 1024.0);
            budget += static_cast<double>(now.heapBudget[i]) / (1024.0 * 1024.0);
        }
    return budget > 0.0;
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
    // ... and copied from, for captureNext(), when the window allows it and
    // the pixels are the 4 bytes of 8-bit colour readCapture() reads (not,
    // say, 10-bit A2B10G10R10 when no 8-bit format was offered)
    const bool eightBit =
        format.format == VK_FORMAT_B8G8R8A8_UNORM || format.format == VK_FORMAT_B8G8R8A8_SRGB ||
        format.format == VK_FORMAT_R8G8B8A8_UNORM || format.format == VK_FORMAT_R8G8B8A8_SRGB;
    m_canCapture = eightBit && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
    if (m_canCapture)
        info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (m_generation.proxied())
    {
        if (!m_canCapture || !(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        {
            error = "FG needs swapchain copies";
            return false;
        }
        info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    }
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; // one queue uses them
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    // FIFO: each picture waits for the screen's refresh, as
    // glfwSwapInterval(1) does. Every Vulkan driver must offer it. Without
    // vsync, IMMEDIATE (shown at once, tearing: glfwSwapInterval(0)) or
    // else MAILBOX (the newest finished picture at each refresh), if
    // offered: MAILBOX may still wait for the refresh (see setVsync).
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!m_vsync || m_generationRequested)
    {
        uint32_t modeCount = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(m_gpu, m_surface, &modeCount, nullptr);
        std::vector<VkPresentModeKHR> modes(modeCount);
        if (modeCount > 0)
            vkGetPhysicalDeviceSurfacePresentModesKHR(m_gpu, m_surface, &modeCount, modes.data());
        const auto offered = [&](VkPresentModeKHR m) {
            return std::find(modes.begin(), modes.end(), m) != modes.end();
        };
        if (offered(VK_PRESENT_MODE_IMMEDIATE_KHR))
            mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
        else if (offered(VK_PRESENT_MODE_MAILBOX_KHR))
            mode = VK_PRESENT_MODE_MAILBOX_KHR;
    }
    info.presentMode = mode;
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
    if (!makeDepth(error))
        return false;
    m_info.format = formatName(m_format);
    m_info.presentMode = presentModeName(mode);
    // (FIFO is what vsync asks for while no extra frames are wanted)
    m_generation.setImmediate(mode == VK_PRESENT_MODE_IMMEDIATE_KHR || m_generationRequested == 0);
    m_info.images = count;
    m_info.width = extent.width;
    m_info.height = extent.height;
    ++m_info.swapchainsMade;
    return true;
}

// Step 5: the depth buffer, the size of the swapchain's pictures. OpenGL's
// came with the window (GLFW_DEPTH_BITS); here it is an image like any
// other, in the card's own memory. One is enough for every frame in flight:
// the frames run on one queue, and record() puts a barrier before each
// frame's use, so frame N+1 does not clear it while frame N still tests
// against it.
bool VulkanRenderer::makeDepth(std::string &error)
{
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = m_depthFormat;
    image.extent = {m_extent.width, m_extent.height, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(m_device, &image, nullptr, &m_depth);
    if (result == VK_SUCCESS)
    {
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(m_device, m_depth, &needs);
        VkMemoryAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex =
            memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        result = allocate.memoryTypeIndex == UINT32_MAX
                     ? VK_ERROR_FEATURE_NOT_PRESENT
                     : vkAllocateMemory(m_device, &allocate, nullptr, &m_depthMemory);
        if (result == VK_SUCCESS)
            result = vkBindImageMemory(m_device, m_depth, m_depthMemory, 0);
    }
    if (result == VK_SUCCESS)
    {
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = m_depth;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = m_depthFormat;
        view.subresourceRange = {depthAspects(), 0, 1, 0, 1};
        result = vkCreateImageView(m_device, &view, nullptr, &m_depthView);
    }
    if (result != VK_SUCCESS)
    {
        error =
            failed("depth buffer (vkCreateImage / vkAllocateMemory / vkCreateImageView)", result);
        return false;
    }
    return true;
}

void VulkanRenderer::dropSwapchain(VkSwapchainKHR keep)
{
    if (m_depthView != VK_NULL_HANDLE)
        vkDestroyImageView(m_device, m_depthView, nullptr);
    if (m_depth != VK_NULL_HANDLE)
        vkDestroyImage(m_device, m_depth, nullptr);
    if (m_depthMemory != VK_NULL_HANDLE)
        vkFreeMemory(m_device, m_depthMemory, nullptr);
    m_depthView = VK_NULL_HANDLE;
    m_depth = VK_NULL_HANDLE;
    m_depthMemory = VK_NULL_HANDLE;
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
void VulkanRenderer::record(uint32_t image, const float rgba[4], int extraClears,
                            const std::vector<Overlay *> &overlays, bool capture)
{
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    // This frame's four timestamps, cleared before they are written again.
    // Two round prepare() (step 7: the shadow maps; step 8a: the sea's
    // pictures), in a command buffer of its own, submitted as a batch that
    // waits for nothing: it does not draw into the window's picture, so it
    // may run while that is still being shown. Both at ALL_COMMANDS: a
    // timestamp there is written once everything submitted before it is
    // done, at every stage. The end one waits for this batch's work,
    // whatever its last stage (depth for the shadow maps, colour for the
    // sea), and so for the frames before too: the start one waits for those
    // as well, so their time (and their wait for their pictures) is not
    // counted twice. (Where this batch overlaps the last frame's work, that
    // overlap is the last frame's time.) Then two round the scene,
    // both at the colour output stage: the first waits, as the clears do,
    // for the picture to be free, so the time does not include that wait.
    VkCommandBuffer before = m_frames[m_frame].before;
    vkBeginCommandBuffer(before, &begin);
    const uint32_t firstQuery = kQueriesPerFrame * static_cast<uint32_t>(m_frame);
    if (m_timestamps != VK_NULL_HANDLE)
    {
        vkCmdResetQueryPool(before, m_timestamps, firstQuery, kQueriesPerFrame);
        vkCmdWriteTimestamp2(before, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_timestamps,
                             firstQuery);
    }
    // Step 10j: the stages' stamps, when this frame is timed (timeFrame),
    // cleared in the batch that runs first.
    Frame &timed = m_frames[m_frame];
    timed.timedId = m_timestamps != VK_NULL_HANDLE ? m_timeFrame : 0;
    timed.marks.clear();
    timed.stamps = 0;
    timed.overflow = false;
    if (timed.timedId != 0)
        vkCmdResetQueryPool(before, m_timestamps, stageQuery(m_frame, 0), kStageStamps);
    m_recording = true;

    // Step 7: what the overlays draw before the scene (the shadow maps,
    // the sea's pictures), each in renderings of their own.
    bool prepared = false;
    for (Overlay *overlay : overlays)
        if (overlay && overlay->prepare(before, m_frame))
            prepared = true;
    m_frames[m_frame].prepared = prepared;

    if (m_timestamps != VK_NULL_HANDLE)
        vkCmdWriteTimestamp2(before, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_timestamps,
                             firstQuery + 1);
    vkEndCommandBuffer(before);

    VkCommandBuffer commands = m_frames[m_frame].commands;
    vkBeginCommandBuffer(commands, &begin);
    if (m_timestamps != VK_NULL_HANDLE)
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                             m_timestamps, firstQuery + 2);

    // The picture's layout is how its pixels are arranged in memory; each
    // use wants its own. Last frame's contents do not matter (they are
    // cleared), so from UNDEFINED, which lets the card throw them away.
    barrier(
        commands, m_images[image], VK_IMAGE_LAYOUT_UNDEFINED,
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
    // Made-up work for the card: the whole picture cleared again and again.
    // Each clear writes what the last one wrote, so a barrier between them
    // makes the card finish one before the next (write after write).
    for (int i = 0; i < extraClears; ++i)
    {
        vkCmdBeginRendering(commands, &rendering);
        vkCmdEndRendering(commands);
        barrier(commands, m_images[image], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    }
    // Step 5: the depth buffer, cleared to the far end (1, as glClearDepth)
    // with the colour. Its old contents do not matter either (UNDEFINED);
    // the barrier waits for the last frame's depth tests and writes
    // (write after write), so this frame's clear does not overtake them.
    // Step 10h: the stencil in the same image, cleared to 0 with it
    // (glClear's GL_STENCIL_BUFFER_BIT), the same barrier for both.
    const bool stencil = hasStencil();
    const VkImageLayout depthLayout = stencil ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                              : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    barrier(
        commands, m_depth, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout,
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        depthAspects());
    VkRenderingAttachmentInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depth.imageView = m_depthView;
    depth.imageLayout = depthLayout;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    // not needed after the frame (but by the renderings below that go on with it)
    depth.storeOp =
        m_generation.hasInputs() ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.clearValue.depthStencil.depth = 1.0f;
    depth.clearValue.depthStencil.stencil = 0;
    VkRenderingInfo scene = rendering;
    scene.pDepthAttachment = &depth;
    if (stencil)
        scene.pStencilAttachment = &depth; // (the same image and view, its other half)
    vkCmdBeginRendering(commands, &scene);
    // Steps 4 and 5: the terrain and the interface, drawn in this order
    // over the sky in the same rendering.
    for (Overlay *overlay : overlays)
    {
        if (!overlay)
            continue;
        if (m_generation.hasInputs() && overlay->isInterface())
        {
            // Keep a tone-mapped copy without the HUD and a premultiplied
            // transparent layer. Both use the actual swapchain format.
            vkCmdEndRendering(commands);
            const auto uiView = m_generation.beginInterface(commands, m_images[image]);
            auto ui = colour;
            ui.imageView = uiView;
            ui.clearValue = {};
            scene.pColorAttachments = &ui;
            depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; // the scene's, for the lights in it
            auto restart = [&]() {
                barrier(commands, m_depth, depthLayout, depthLayout,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, depthAspects());
                vkCmdBeginRendering(commands, &scene);
            };
            restart();
            overlay->record(commands, m_frame, m_extent);
            vkCmdEndRendering(commands);
            m_generation.endInterface(commands);
            colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            scene.pColorAttachments = &colour;
            restart();
        }
        overlay->record(commands, m_frame, m_extent);
    }
    vkCmdEndRendering(commands);

    if (m_timestamps != VK_NULL_HANDLE)
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                             m_timestamps, firstQuery + 3);
    m_recording = false;

    // Then the layout the screen reads. Presenting waits on the "drawn"
    // semaphore, signalled once all commands are done (ALL_COMMANDS, which
    // takes in the colour output stage), so the layout change must end in
    // a stage that signal waits for: colour output. (Step 2
    // ended the barrier at NONE: the change was then not ordered before
    // the semaphore, and the screen might have read the picture while it
    // was being rearranged. Only synchronisation validation saw it.)
    // Streamline gives the game offscreen proxy images even with FG
    // paused. Its pacer copies them to the real swapchain at present.
    const auto presentLayout = m_generation.proxied() ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                                      : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    if (!capture)
        barrier(commands, m_images[image], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, presentLayout,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                m_generation.proxied() ? VK_PIPELINE_STAGE_2_COPY_BIT
                                       : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                m_generation.proxied() ? VK_ACCESS_2_TRANSFER_READ_BIT : 0);
    else
    {
        // Read back: the picture into a buffer the processor can map, then
        // on to the screen. Each move has its own layout and barrier.
        barrier(commands, m_images[image], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {m_extent.width, m_extent.height, 1};
        vkCmdCopyImageToBuffer(commands, m_images[image], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               m_captureBuffer, 1, &region);
        if (!m_generation.proxied())
            barrier(commands, m_images[image], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, presentLayout,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0);
        // the copy's writes made visible to the processor's reads
        VkBufferMemoryBarrier2 host{};
        host.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
        host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        host.buffer = m_captureBuffer;
        host.size = VK_WHOLE_SIZE;
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.bufferMemoryBarrierCount = 1;
        dependency.pBufferMemoryBarriers = &host;
        vkCmdPipelineBarrier2(commands, &dependency);
    }
    vkEndCommandBuffer(commands);
}

void VulkanRenderer::readTimestamps(int frame)
{
    if (m_timestamps == VK_NULL_HANDLE || !m_frames[frame].timed)
        return;
    uint64_t ticks[kQueriesPerFrame] = {};
    // No VK_QUERY_RESULT_WAIT_BIT: the frame's fence is signalled, so the
    // card wrote them already and this returns at once.
    if (vkGetQueryPoolResults(m_device, m_timestamps,
                              kQueriesPerFrame * static_cast<uint32_t>(frame), kQueriesPerFrame,
                              sizeof(ticks), ticks, sizeof(uint64_t),
                              VK_QUERY_RESULT_64_BIT) == VK_SUCCESS &&
        ticks[1] >= ticks[0] && ticks[3] >= ticks[2])
    {
        const double toMs = m_tickNanoseconds / 1.0e6;
        m_info.prepareMs =
            m_frames[frame].prepared ? static_cast<double>(ticks[1] - ticks[0]) * toMs : 0.0;
        m_info.gpuMs = m_info.prepareMs + static_cast<double>(ticks[3] - ticks[2]) * toMs;
        // the time is that frame's, m_frameCount frames ago: say what it did
        m_info.gpuClears = m_frames[frame].extraClears;
    }
    // Step 10j: its stages, when it was timed (every stamp the marks asked
    // for written, as the fence says the card is done)
    Frame &timed = m_frames[frame];
    if (timed.timedId != 0 && !timed.overflow && timed.stamps > 0 &&
        timed.stamps == timed.marks.marks().size())
    {
        std::vector<uint64_t> stamps(timed.stamps);
        if (vkGetQueryPoolResults(m_device, m_timestamps, stageQuery(frame, 0), timed.stamps,
                                  stamps.size() * sizeof(uint64_t), stamps.data(), sizeof(uint64_t),
                                  VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
        {
            // (counted from the first, in ticks, before turned to
            // nanoseconds: a large counter loses its low bits as a double,
            // as the four above subtract first too)
            const uint64_t first = stamps.front();
            for (uint64_t &stamp : stamps)
                stamp = stamp >= first ? static_cast<uint64_t>(static_cast<double>(stamp - first) *
                                                               m_tickNanoseconds)
                                       : 0;
            m_stageTimes = PerfStats::gpuStageTimes(timed.marks.marks(), stamps);
            m_stageTimesId = timed.timedId;
            m_info.stageStamps = timed.stamps;
        }
    }
    timed.timedId = 0; // (read once)
}

// Step 10j: frame f's stamp n, after every frame's four.
uint32_t VulkanRenderer::stageQuery(int frame, uint32_t n)
{
    return kQueriesPerFrame * kMaxFramesInFlight + kStageStamps * static_cast<uint32_t>(frame) + n;
}

// A timestamp when everything before it is done, at every stage (as the
// four round prepare()), for a mark PerfMarks says is wanted; only while a
// timed frame is recorded.
void VulkanRenderer::timeBegin(VkCommandBuffer commands, PerfStage stage)
{
    Frame &frame = m_frames[m_frame];
    if (!m_recording || frame.timedId == 0 || !frame.marks.begin(stage))
        return;
    if (frame.stamps >= kStageStamps)
    {
        frame.overflow = true;
        return;
    }
    vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_timestamps,
                         stageQuery(m_frame, frame.stamps++));
}

void VulkanRenderer::timeEnd(VkCommandBuffer commands, PerfStage stage)
{
    Frame &frame = m_frames[m_frame];
    if (!m_recording || frame.timedId == 0 || !frame.marks.end(stage))
        return;
    if (frame.stamps >= kStageStamps)
    {
        frame.overflow = true;
        return;
    }
    vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_timestamps,
                         stageQuery(m_frame, frame.stamps++));
}

bool VulkanRenderer::stageTimes(uint64_t &id, std::array<double, PerfStats::kStages> &milliseconds)
{
    if (m_stageTimesId == 0)
        return false;
    id = m_stageTimesId;
    milliseconds = m_stageTimes;
    m_stageTimesId = 0;
    return true;
}

bool VulkanRenderer::drawFrame(const float rgba[4], std::string &error, const Workload &work,
                               const std::vector<Overlay *> &overlays)
{
    if (m_device == VK_NULL_HANDLE)
    {
        error = "Vulkan is not started";
        return false;
    }
    Frame &frame = m_frames[m_frame];

    // 1. Wait until the card has finished this frame's last use (the one
    //    m_frameCount frames ago), so its command buffer, semaphore and
    //    timestamps can be used again. With 2 in flight, the card may
    //    still be drawing the frame before this one: that is the point.
    //    (F3 counts the waits as Swap / wait, as glfwSwapBuffers' with
    //    OpenGL, not as the processor's work: step 10k)
    Clock::time_point waitStart = Clock::now();
    VkResult result;
    {
        const PerfScope wait(PerfStage::Swap);
        result = vkWaitForFences(m_device, 1, &frame.done, VK_TRUE, kWaitNanoseconds);
    }
    m_info.fenceWaitMs = millisecondsSince(waitStart);
    if (result != VK_SUCCESS)
    {
        error = failed("vkWaitForFences", result);
        return false;
    }
    readTimestamps(m_frame);

    // A resize, a minimised window coming back or vsync switched: a new
    // swapchain. Nothing may still use the old one, hence the wait for
    // every frame in flight to finish.
    if (m_resized || m_swapchain == VK_NULL_HANDLE)
    {
        m_resized = false;
        m_generation.pause();
        waitIdle();
        m_generation.releaseImages();
        bool skipped = false;
        if (!makeSwapchain(skipped, error))
            return false;
        if (skipped)
        {
            m_resized = true; // try again next frame
            return true;
        }
    }

    // A capture needs a buffer the size of this swapchain's pictures. Made
    // before a picture is acquired and the fence reset, so a failure here
    // leaves nothing half done.
    bool capture = false;
    if (m_captureAsked && m_canCapture)
    {
        if (m_captureBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(m_device, m_captureBuffer, nullptr);
            vkFreeMemory(m_device, m_captureMemory, nullptr);
            m_captureBuffer = VK_NULL_HANDLE;
            m_captureMemory = VK_NULL_HANDLE;
        }
        capture = makeBuffer(
            VkDeviceSize(m_extent.width) * m_extent.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            m_captureBuffer, m_captureMemory, error);
        if (!capture)
            return false;
    }

    m_generation.renderStart(m_generationScene && m_canCapture ? m_generationRequested : 0);
    // 2. Ask the swapchain for a free picture. It answers with its number
    //    (it may wait, when every picture is queued for the screen); the
    //    frame's "acquired" semaphore is signalled when the screen has
    //    really let go.
    uint32_t image = 0;
    waitStart = Clock::now();
    {
        const PerfScope wait(PerfStage::Swap);
        result = vkAcquireNextImageKHR(m_device, m_swapchain, kWaitNanoseconds, frame.acquired,
                                       VK_NULL_HANDLE, &image);
    }
    m_info.acquireWaitMs = millisecondsSince(waitStart);
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
    {
        m_generation.cancelFrame();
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
    //    (The fence is reset only now that a frame will surely be submitted:
    //    a reset fence nobody signals would make the next wait time out.)
    vkResetFences(m_device, 1, &frame.done);
    vkResetCommandBuffer(frame.before, 0);
    vkResetCommandBuffer(frame.commands, 0);
    if (capture)
        m_captureAsked = false; // this frame is the one read back
    // Made-up work on this frame's resources: here, between the fence and
    // the submit, it overlaps the card only if another frame is in flight.
    // (A loop, not a sleep, which on Windows may oversleep by 15 ms.)
    if (work.recordMs > 0.0)
    {
        const Clock::time_point busyStart = Clock::now();
        while (millisecondsSince(busyStart) < work.recordMs)
        {
        }
    }
    record(image, rgba, work.extraClears, overlays, capture);
    frame.timed = m_timestamps != VK_NULL_HANDLE;
    frame.extraClears = work.extraClears;

    VkSemaphoreSubmitInfo wait{};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait.semaphore = frame.acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphoreSubmitInfo signal{};
    signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signal.semaphore = m_drawn[image];
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo commands[2] = {};
    for (VkCommandBufferSubmitInfo &c : commands)
        c.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands[0].commandBuffer = frame.before;
    commands[1].commandBuffer = frame.commands;
    // Two batches in one submission (the fence is signalled when both are
    // done): the work before the scene waits for nothing, so the shadow
    // maps and the sea's pictures can be drawn while the window's picture
    // is still on the screen; only the scene waits for it. The scene's
    // barriers still come after the first batch's work: a barrier orders
    // everything submitted before it on the queue, not only its own
    // command buffer's.
    VkSubmitInfo2 submit[2] = {};
    submit[0].sType = submit[1].sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit[0].commandBufferInfoCount = 1;
    submit[0].pCommandBufferInfos = &commands[0];
    // Streamline's acquire semaphore also protects the previous frame's
    // tagged textures, including those reused by the first command buffer.
    // The proxy swapchain remains in use while interpolation is paused.
    // Its first frame after a menu transition must also wait for acquire.
    const int firstWait = m_generation.proxied() ? 0 : 1;
    if (firstWait == 0)
        wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    submit[firstWait].waitSemaphoreInfoCount = 1;
    submit[firstWait].pWaitSemaphoreInfos = &wait;
    submit[1].commandBufferInfoCount = 1;
    submit[1].pCommandBufferInfos = &commands[1];
    submit[1].signalSemaphoreInfoCount = 1;
    submit[1].pSignalSemaphoreInfos = &signal;
    {
        const std::lock_guard<std::mutex> hold(m_queueLock);
        result = vkQueueSubmit2(m_queue, 2, submit, frame.done);
    }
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
    m_generation.presentStart();
    waitStart = Clock::now();
    {
        const PerfScope waiting(PerfStage::Swap); // (the driver may wait here)
        const std::lock_guard<std::mutex> hold(m_queueLock);
        result = vkQueuePresentKHR(m_queue, &present);
    }
    m_info.presentWaitMs = millisecondsSince(waitStart);
    m_generation.presentEnd();
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
        m_resized = true;
    else if (result != VK_SUCCESS)
    {
        error = failed("vkQueuePresentKHR", result);
        return false;
    }

    // A capture is read once the card is done with this frame.
    if (capture)
    {
        if (vkWaitForFences(m_device, 1, &frame.done, VK_TRUE, kWaitNanoseconds) != VK_SUCCESS)
        {
            error = "the card did not finish the captured frame";
            return false;
        }
        readCapture();
    }

    // 5. The next frame uses the next set, round and round.
    m_frame = (m_frame + 1) % m_frameCount;
    ++m_info.frames;
    return true;
}

bool VulkanRenderer::captureNext()
{
    m_captureAsked = m_canCapture;
    return m_canCapture;
}

void VulkanRenderer::readCapture()
{
    void *mapped = nullptr;
    const VkDeviceSize size = VkDeviceSize(m_extent.width) * m_extent.height * 4;
    if (vkMapMemory(m_device, m_captureMemory, 0, size, 0, &mapped) != VK_SUCCESS)
        return;
    const unsigned char *bytes = static_cast<const unsigned char *>(mapped);
    m_captured.assign(bytes, bytes + size);
    vkUnmapMemory(m_device, m_captureMemory);
    // B8G8R8A8: blue first in memory; swap so the caller always gets RGBA
    if (m_format == VK_FORMAT_B8G8R8A8_UNORM || m_format == VK_FORMAT_B8G8R8A8_SRGB)
        for (size_t i = 0; i + 3 < m_captured.size(); i += 4)
            std::swap(m_captured[i], m_captured[i + 2]);
    m_capturedWidth = m_extent.width;
    m_capturedHeight = m_extent.height;
}

bool VulkanRenderer::captured(std::vector<unsigned char> &rgba, uint32_t &width, uint32_t &height)
{
    if (m_captured.empty())
        return false;
    rgba.swap(m_captured);
    m_captured.clear();
    width = m_capturedWidth;
    height = m_capturedHeight;
    return true;
}

void VulkanRenderer::waitIdle() const
{
    if (m_device == VK_NULL_HANDLE)
        return;
    // (it waits for the queue, so no other thread may hand it work meanwhile)
    const std::lock_guard<std::mutex> hold(m_queueLock);
    vkDeviceWaitIdle(m_device);
}

VkFormatFeatureFlags VulkanRenderer::formatFeatures(VkFormat format) const
{
    if (m_gpu == VK_NULL_HANDLE)
        return 0;
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(m_gpu, format, &properties);
    return properties.optimalTilingFeatures;
}

uint32_t VulkanRenderer::memoryType(uint32_t typeBits, VkMemoryPropertyFlags properties) const
{
    // The card lists its kinds of memory (on the card, shared with the
    // processor, cached or not); a resource says which kinds it can live in.
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(m_gpu, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i)
        if ((typeBits & (1u << i)) &&
            (memory.memoryTypes[i].propertyFlags & properties) == properties)
            return i;
    return UINT32_MAX;
}

bool VulkanRenderer::makeBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                VkMemoryPropertyFlags properties, VkBuffer &buffer,
                                VkDeviceMemory &memory, std::string &error) const
{
    buffer = VK_NULL_HANDLE;
    memory = VK_NULL_HANDLE;
    // A buffer is only a name and a size until memory is bound to it.
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(m_device, &info, nullptr, &buffer);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateBuffer", result);
        return false;
    }
    VkMemoryRequirements needs{};
    vkGetBufferMemoryRequirements(m_device, buffer, &needs);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = needs.size;
    allocate.memoryTypeIndex = memoryType(needs.memoryTypeBits, properties);
    // (memory whose address a shader or a build is given says so: ADR 0037)
    VkMemoryAllocateFlagsInfo flags{};
    flags.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
    flags.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
        allocate.pNext = &flags;
    if (allocate.memoryTypeIndex == UINT32_MAX)
        result = VK_ERROR_FEATURE_NOT_PRESENT;
    else
        result = vkAllocateMemory(m_device, &allocate, nullptr, &memory);
    if (result == VK_SUCCESS)
        result = vkBindBufferMemory(m_device, buffer, memory, 0);
    if (result != VK_SUCCESS)
    {
        error = failed("vkAllocateMemory / vkBindBufferMemory", result);
        vkDestroyBuffer(m_device, buffer, nullptr);
        if (memory != VK_NULL_HANDLE)
            vkFreeMemory(m_device, memory, nullptr);
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

// On any thread: a world loads on one of its own (VulkanGame::loadWorld)
// while the window's draws the loading screen. So the command buffer is of
// a pool of its own (a pool is for one thread at a time), the queue is held
// only to hand it over, and the wait is for this work's own fence, not for
// the whole queue, which has the window's frames on it too.
bool VulkanRenderer::runNow(const std::function<void(VkCommandBuffer)> &fill, std::string &error)
{
    VkCommandPoolCreateInfo own{};
    own.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    own.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    own.queueFamilyIndex = m_queueFamily;
    VkFenceCreateInfo unsignalled{};
    unsignalled.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkFence done = VK_NULL_HANDLE;
    VkResult result = vkCreateCommandPool(m_device, &own, nullptr, &pool);
    if (result == VK_SUCCESS)
        result = vkCreateFence(m_device, &unsignalled, nullptr, &done);
    VkCommandBufferAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate.commandPool = pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    if (result == VK_SUCCESS)
        result = vkAllocateCommandBuffers(m_device, &allocate, &commands);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateCommandPool / vkCreateFence / vkAllocateCommandBuffers", result);
        vkDestroyFence(m_device, done, nullptr); // (none: nothing done)
        vkDestroyCommandPool(m_device, pool, nullptr);
        return false;
    }
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(commands, &begin);
    fill(commands);
    vkEndCommandBuffer(commands);
    VkCommandBufferSubmitInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    buffer.commandBuffer = commands;
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &buffer;
    {
        const std::lock_guard<std::mutex> hold(m_queueLock);
        result = vkQueueSubmit2(m_queue, 1, &submit, done);
    }
    if (result == VK_SUCCESS)
        result = vkWaitForFences(m_device, 1, &done, VK_TRUE, UINT64_MAX);
    vkDestroyFence(m_device, done, nullptr);
    vkDestroyCommandPool(m_device, pool, nullptr); // and its command buffer
    if (result != VK_SUCCESS)
    {
        error = failed("vkQueueSubmit2 / vkWaitForFences", result);
        return false;
    }
    return true;
}

void VulkanRenderer::setFramesInFlight(int count)
{
    count = std::clamp(count, 1, kMaxFramesInFlight);
    if (m_device != VK_NULL_HANDLE)
        waitIdle(); // every fence signalled: any set can go next
    m_frameCount = count;
    m_frame = 0;
    // A set unused for a while still holds the timestamps of its last
    // frame, from before the change: not this frame's time, so not read.
    for (Frame &frame : m_frames)
        frame.timed = false;
    m_info.framesInFlight = count;
}

void VulkanRenderer::setGenerationRequested(int extraFrames)
{
    if (!m_generation.available())
        extraFrames = 0;
    if (m_vsync && (extraFrames > 0) != (m_generationRequested > 0))
        m_resized = true;
    m_generationRequested = extraFrames;
}

void VulkanRenderer::setVsync(bool on)
{
    if (on == m_vsync)
        return;
    m_vsync = on;
    m_resized = true; // the present mode is the swapchain's: a new one
}

//************************************************************************
//
// * Letting go, newest first
//========================================================================
void VulkanRenderer::stop()
{
    if (m_device != VK_NULL_HANDLE)
    {
        m_generation.pause();
        waitIdle(); // nothing may be in use when it goes
        dropSwapchain();
        if (m_captureBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(m_device, m_captureBuffer, nullptr);
            vkFreeMemory(m_device, m_captureMemory, nullptr);
        }
        if (m_timestamps != VK_NULL_HANDLE)
            vkDestroyQueryPool(m_device, m_timestamps, nullptr);
        for (Frame &frame : m_frames)
        {
            if (frame.acquired != VK_NULL_HANDLE)
                vkDestroySemaphore(m_device, frame.acquired, nullptr);
            if (frame.done != VK_NULL_HANDLE)
                vkDestroyFence(m_device, frame.done, nullptr);
        }
        if (m_pool != VK_NULL_HANDLE)
            vkDestroyCommandPool(m_device, m_pool, nullptr); // and its buffers
        if (m_surface)
        {
            vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
            m_surface = VK_NULL_HANDLE;
        }
        m_generation.shutdown();
        if (m_ngxShutdown)
        {
            m_ngxShutdown(m_device);
            m_ngxShutdown = nullptr;
        }
        vkDestroyDevice(m_device, nullptr);
    }
    for (Frame &frame : m_frames)
        frame = Frame();
    m_timestamps = VK_NULL_HANDLE;
    m_captureBuffer = VK_NULL_HANDLE;
    m_captureMemory = VK_NULL_HANDLE;
    m_pool = VK_NULL_HANDLE;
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
        if (m_validate && m_messenger != VK_NULL_HANDLE)
            std::fprintf(stderr, "Vulkan validation summary: %d errors, %d warnings\n",
                         m_validationErrors.load(), m_validationWarnings.load());
        else if (m_validate)
            std::fprintf(stderr, "Vulkan validation unavailable\n");
    }
    m_surface = VK_NULL_HANDLE;
    m_messenger = VK_NULL_HANDLE;
    m_instance = VK_NULL_HANDLE;
    m_generation.shutdown();
}

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanRenderer::onValidation(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT *data, void *self)
{
    VulkanRenderer *renderer = static_cast<VulkanRenderer *>(self);
    const bool isError = (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0;
    if (isError)
        ++renderer->m_validationErrors;
    else
        ++renderer->m_validationWarnings;
    std::fprintf(stderr, "Vulkan validation %s: %s\n", isError ? "error" : "warning",
                 data && data->pMessage ? data->pMessage : "");
    return VK_FALSE; // the call goes on as if nothing was said
}
