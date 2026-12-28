// Game-private explicit layer for the Streamline 2.14 Vulkan path.
// One instance, one device, one presenting queue, as in VulkanRenderer.
// All operations (including the added ones) go down the normal layer chain.
#include <vulkan/vk_layer.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{
VkInstance instance{};
VkDevice device{};
PFN_vkGetInstanceProcAddr instanceProc{};
PFN_vkGetDeviceProcAddr deviceProc{};
PFN_vkCreateSemaphore createSemaphore{};
PFN_vkDestroySemaphore destroySemaphore{};
PFN_vkQueueSubmit submit{};
PFN_vkQueuePresentKHR present{};
PFN_vkSetLatencyMarkerNV marker{};
PFN_vkDestroySwapchainKHR destroySwapchain{};

struct Chain
{
    std::vector<VkSemaphore> ready;
    unsigned presents = 0;
};
std::mutex swapchainLock;
std::unordered_map<VkSwapchainKHR, Chain> chains;

VKAPI_ATTR void VKAPI_CALL setMarker(VkDevice d, VkSwapchainKHR swapchain,
                                     const VkSetLatencyMarkerInfoNV *info)
{
    // Reflex and the pacer access the same swapchain on different threads.
    std::lock_guard guard(swapchainLock);
    marker(d, swapchain, info);
}

VKAPI_ATTR VkResult VKAPI_CALL queuePresent(VkQueue queue, const VkPresentInfoKHR *info)
{
    std::lock_guard guard(swapchainLock);
    if (info->swapchainCount != 1 || info->waitSemaphoreCount != 1)
        return present(queue, info);

    // Streamline #112: the pacer signals the same binary semaphore again
    // before WSI is through with it. Consume that signal on the pacer queue,
    // handing presentation a distinct semaphore for each acquired image.
    auto &chain = chains[*info->pSwapchains];
    const auto index = *info->pImageIndices;
    if (chain.ready.size() <= index)
        chain.ready.resize(static_cast<size_t>(index) + 1);
    auto &ready = chain.ready[index];
    if (!ready)
    {
        VkSemaphoreCreateInfo create{};
        create.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        const auto result = createSemaphore(device, &create, nullptr, &ready);
        if (result != VK_SUCCESS)
            return result;
    }

    const VkPipelineStageFlags all = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo relay{};
    relay.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    relay.waitSemaphoreCount = 1;
    relay.pWaitSemaphores = info->pWaitSemaphores;
    relay.pWaitDstStageMask = &all;
    relay.signalSemaphoreCount = 1;
    relay.pSignalSemaphores = &ready;
    const auto result = submit(queue, 1, &relay, VK_NULL_HANDLE);
    if (result != VK_SUCCESS)
        return result;
    VkPresentInfoKHR perImage = *info;
    perImage.pWaitSemaphores = &ready;
    ++chain.presents;
    return present(queue, &perImage);
}

VKAPI_ATTR void VKAPI_CALL releaseSwapchain(VkDevice d, VkSwapchainKHR swapchain,
                                            const VkAllocationCallbacks *allocator)
{
    std::lock_guard guard(swapchainLock);
    destroySwapchain(d, swapchain, allocator);
    const auto it = chains.find(swapchain);
    if (it != chains.end())
    {
        for (auto semaphore : it->second.ready)
            if (semaphore)
                destroySemaphore(d, semaphore, nullptr);
        std::fprintf(stderr, "FG sync: %u presents via per-image semaphores\n",
                     it->second.presents);
        chains.erase(it);
    }
}

// Advance only our link. The loader supplies a separate link for every
// enabled layer, including the Khronos validation layer below this one.
template <class T> T *linkInfo(const void *next, VkStructureType type)
{
    while (next)
    {
        const auto *p = static_cast<const VkBaseInStructure *>(next);
        if (p->sType == type)
        {
            auto *link = static_cast<T *>(const_cast<void *>(next));
            if (link->function == VK_LAYER_LINK_INFO)
                return link;
        }
        next = p->pNext;
    }
    return nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL makeInstance(const VkInstanceCreateInfo *info,
                                            const VkAllocationCallbacks *allocator, VkInstance *out)
{
    auto *link = linkInfo<VkLayerInstanceCreateInfo>(info->pNext,
                                                     VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
    if (!link || !link->u.pLayerInfo)
        return VK_ERROR_INITIALIZATION_FAILED;
    instanceProc = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    const auto create =
        reinterpret_cast<PFN_vkCreateInstance>(instanceProc(nullptr, "vkCreateInstance"));
    if (!create)
        return VK_ERROR_INITIALIZATION_FAILED;
    const auto result = create(info, allocator, out);
    if (result == VK_SUCCESS)
        instance = *out;
    return result;
}

template <class T> void load(T &fn, const char *name)
{
    fn = reinterpret_cast<T>(deviceProc(device, name));
}

VKAPI_ATTR VkResult VKAPI_CALL makeDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info,
                                          const VkAllocationCallbacks *allocator, VkDevice *out)
{
    auto *link =
        linkInfo<VkLayerDeviceCreateInfo>(info->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
    if (!link || !link->u.pLayerInfo)
        return VK_ERROR_INITIALIZATION_FAILED;
    const auto next = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    deviceProc = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    const auto create = reinterpret_cast<PFN_vkCreateDevice>(next(instance, "vkCreateDevice"));
    if (!create)
        return VK_ERROR_INITIALIZATION_FAILED;
    const auto result = create(gpu, info, allocator, out);
    if (result != VK_SUCCESS)
        return result;
    device = *out;
    load(createSemaphore, "vkCreateSemaphore");
    load(destroySemaphore, "vkDestroySemaphore");
    load(submit, "vkQueueSubmit");
    load(present, "vkQueuePresentKHR");
    load(marker, "vkSetLatencyMarkerNV");
    load(destroySwapchain, "vkDestroySwapchainKHR");
    return VK_SUCCESS;
}

PFN_vkVoidFunction entry(const char *name, PFN_vkVoidFunction next)
{
    if (!next)
        return nullptr;
    if (std::strcmp(name, "vkQueuePresentKHR") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(queuePresent);
    if (std::strcmp(name, "vkSetLatencyMarkerNV") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(setMarker);
    if (std::strcmp(name, "vkDestroySwapchainKHR") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(releaseSwapchain);
    return next;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL getDeviceProc(VkDevice d, const char *name)
{
    return entry(name, deviceProc(d, name));
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL getInstanceProc(VkInstance i, const char *name)
{
    if (std::strcmp(name, "vkCreateInstance") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(makeInstance);
    if (std::strcmp(name, "vkCreateDevice") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(makeDevice);
    if (std::strcmp(name, "vkGetDeviceProcAddr") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(getDeviceProc);
    if (std::strcmp(name, "vkGetInstanceProcAddr") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(getInstanceProc);
    return instanceProc ? entry(name, instanceProc(i, name)) : nullptr;
}
} // namespace

VKAPI_ATTR VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *api)
{
    if (api->loaderLayerInterfaceVersion < 2)
        return VK_ERROR_INITIALIZATION_FAILED;
    api->loaderLayerInterfaceVersion = 2;
    api->pfnGetInstanceProcAddr = getInstanceProc;
    api->pfnGetDeviceProcAddr = getDeviceProc;
    api->pfnGetPhysicalDeviceProcAddr = nullptr;
    return VK_SUCCESS;
}
