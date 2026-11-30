/************************************************************************
     File:        VulkanProbe.cpp

     Comment:     See VulkanProbe.h. The calls go through volk
                  (include/volk-1.4.341): it opens the Vulkan loader at
                  run time and looks up each function, as glad does for
                  OpenGL, so the program starts on a computer without
                  Vulkan and only this report says it is missing.

*************************************************************************/
#include "VulkanProbe.h"

#include <volk.h>

#include <cstring>

namespace VulkanProbe
{
namespace
{
int kindRank(Kind kind)
{
    switch (kind)
    {
    case Kind::Discrete:
        return 0;
    case Kind::Integrated:
        return 1;
    default:
        return 2;
    }
}

Kind kindOf(VkPhysicalDeviceType type)
{
    switch (type)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return Kind::Discrete;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return Kind::Integrated;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        return Kind::Virtual;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        return Kind::Cpu;
    default:
        return Kind::Other;
    }
}

bool hasValidationLayer()
{
    uint32_t count = 0;
    if (vkEnumerateInstanceLayerProperties(&count, nullptr) != VK_SUCCESS)
        return false;
    std::vector<VkLayerProperties> layers(count);
    if (vkEnumerateInstanceLayerProperties(&count, layers.data()) != VK_SUCCESS)
        return false;
    for (const VkLayerProperties &layer : layers)
        if (std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0)
            return true;
    return false;
}

Gpu describe(VkPhysicalDevice device)
{
    Gpu gpu;
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(device, &properties);
    gpu.name = properties.deviceName;
    gpu.kind = kindOf(properties.deviceType);
    gpu.apiVersion = properties.apiVersion;

    // The driver's own name and version come in a second structure, chained
    // to the first through pNext: Vulkan's way of growing a call without
    // changing it. Only cards of Vulkan 1.2 and later fill it.
    if (VK_API_VERSION_MAJOR(gpu.apiVersion) > 1 || VK_API_VERSION_MINOR(gpu.apiVersion) >= 2)
    {
        VkPhysicalDeviceDriverProperties driver{};
        driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
        VkPhysicalDeviceProperties2 properties2{};
        properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        properties2.pNext = &driver;
        vkGetPhysicalDeviceProperties2(device, &properties2);
        gpu.driver = std::string(driver.driverName) + " " + driver.driverInfo;
        while (!gpu.driver.empty() && gpu.driver.back() == ' ')
            gpu.driver.pop_back();
    }

    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(device, &memory);
    for (uint32_t i = 0; i < memory.memoryHeapCount; ++i)
        if ((memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) &&
            memory.memoryHeaps[i].size > gpu.memory)
            gpu.memory = memory.memoryHeaps[i].size;

    // A card does its work through queues, grouped in families by what they
    // can do; the renderer needs one that draws.
    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, families.data());
    for (const VkQueueFamilyProperties &family : families)
        if (family.queueCount > 0 && (family.queueFlags & VK_QUEUE_GRAPHICS_BIT))
            gpu.graphics = true;
    return gpu;
}
} // namespace

bool usable(const Gpu &gpu)
{
    const uint32_t major = VK_API_VERSION_MAJOR(gpu.apiVersion);
    const uint32_t minor = VK_API_VERSION_MINOR(gpu.apiVersion);
    return gpu.graphics &&
           (major > kNeededMajor || (major == kNeededMajor && minor >= kNeededMinor));
}

int chooseGpu(const std::vector<Gpu> &gpus)
{
    int best = -1;
    for (int i = 0; i < static_cast<int>(gpus.size()); ++i)
    {
        const Gpu &gpu = gpus[i];
        if (!usable(gpu))
            continue;
        if (best < 0)
        {
            best = i;
            continue;
        }
        const Gpu &chosen = gpus[best];
        const int rank = kindRank(gpu.kind), chosenRank = kindRank(chosen.kind);
        if (rank < chosenRank || (rank == chosenRank && gpu.memory > chosen.memory))
            best = i;
    }
    return best;
}

Report probe()
{
    Report report;
    // 1. The loader: vulkan-1.dll on Windows (installed with the graphics
    //    driver), libvulkan.so.1 on Linux. volk opens it and finds the few
    //    functions that work before there is an instance.
    if (volkInitialize() != VK_SUCCESS)
    {
        report.error = "the Vulkan loader (vulkan-1.dll / libvulkan.so.1) was not found; "
                       "update the graphics driver";
        return report;
    }
    report.loaderFound = true;
    report.loaderVersion = volkGetInstanceVersion();
    report.validationLayer = hasValidationLayer();

    // 2. The instance: the program's connection to Vulkan. It says which
    //    Vulkan version the program is written for; a 1.0 loader refuses
    //    anything newer, so it is asked for 1.0 there (and its cards are
    //    then too old anyway).
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "RollerCoasters";
    app.pEngineName = "RollerCoasters";
    app.apiVersion = report.loaderVersion >= VK_API_VERSION_1_1
                         ? VK_MAKE_API_VERSION(0, kNeededMajor, kNeededMinor, 0)
                         : VK_API_VERSION_1_0;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    VkInstance instance = VK_NULL_HANDLE;
    const VkResult created = vkCreateInstance(&info, nullptr, &instance);
    if (created != VK_SUCCESS)
    {
        report.error = "vkCreateInstance failed (VkResult " + std::to_string(created) + ")";
        return report;
    }
    // The instance's own functions are looked up through the instance.
    volkLoadInstanceOnly(instance);

    // 3. The physical devices: every card this instance can see. Vulkan's
    //    usual two calls: ask how many, make room, ask again for them.
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    if (count > 0)
        vkEnumeratePhysicalDevices(instance, &count, devices.data());
    devices.resize(count);
    for (VkPhysicalDevice device : devices)
        report.gpus.push_back(describe(device));
    report.chosen = chooseGpu(report.gpus);

    // Everything made is let go, newest first.
    vkDestroyInstance(instance, nullptr);
    if (report.gpus.empty())
        report.error = "Vulkan found no graphics card";
    else if (report.chosen < 0)
        report.error = "no graphics card here offers Vulkan " + std::to_string(kNeededMajor) + "." +
                       std::to_string(kNeededMinor) + " with drawing";
    return report;
}

const char *kindName(Kind kind)
{
    switch (kind)
    {
    case Kind::Discrete:
        return "discrete";
    case Kind::Integrated:
        return "integrated";
    case Kind::Virtual:
        return "virtual";
    case Kind::Cpu:
        return "cpu";
    default:
        return "other";
    }
}

std::string versionText(uint32_t apiVersion)
{
    return std::to_string(VK_API_VERSION_MAJOR(apiVersion)) + "." +
           std::to_string(VK_API_VERSION_MINOR(apiVersion)) + "." +
           std::to_string(VK_API_VERSION_PATCH(apiVersion));
}

void print(const Report &report, FILE *out)
{
    if (!report.loaderFound)
    {
        fprintf(out, "Vulkan: %s\n", report.error.c_str());
        return;
    }
    fprintf(out, "Vulkan loader: %s\n", versionText(report.loaderVersion).c_str());
    fprintf(out, "Validation layer: %s\n",
            report.validationLayer ? "installed"
                                   : "not installed (the Vulkan SDK adds it; it explains "
                                     "mistakes in Vulkan calls)");
    for (size_t i = 0; i < report.gpus.size(); ++i)
    {
        const Gpu &gpu = report.gpus[i];
        fprintf(out, "GPU %d: %s (%s, Vulkan %s, %llu MB%s%s)%s\n", static_cast<int>(i),
                gpu.name.c_str(), kindName(gpu.kind), versionText(gpu.apiVersion).c_str(),
                static_cast<unsigned long long>(gpu.memory >> 20), gpu.driver.empty() ? "" : ", ",
                gpu.driver.c_str(),
                static_cast<int>(i) == report.chosen ? "  <- chosen"
                : usable(gpu)                        ? ""
                                                     : "  (cannot run the renderer)");
    }
    if (!report.error.empty())
        fprintf(out, "Vulkan: %s\n", report.error.c_str());
}
} // namespace VulkanProbe
