// Game-private explicit layer for the Streamline 2.14 Vulkan path.
// One instance, one device, one presenting queue, as in VulkanRenderer.
// All operations (including the added ones) go down the normal layer chain.
#include <vulkan/vk_layer.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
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
PFN_vkAcquireNextImageKHR acquire{};
PFN_vkLatencySleepNV latencySleep{};
PFN_vkSetLatencyMarkerNV marker{};
PFN_vkDestroySwapchainKHR destroySwapchain{};
PFN_vkDestroyDevice destroyDevice{};

PFN_vkSetDebugUtilsObjectNameEXT setName{};
PFN_vkCmdPipelineBarrier barrier{};
PFN_vkDestroyImage destroyImage{};
PFN_vkCmdFillBuffer fillBuffer{};
PFN_vkDestroyBuffer destroyBuffer{};

enum class ImageKind
{
    Output,
    Input,
    Internal
};
struct Image
{
    ImageKind kind;
    bool fresh = true;
};
std::mutex imageLock;
std::unordered_map<VkImage, Image> images;
std::unordered_set<VkBuffer> ngxBuffers;
unsigned layouts = 0, transfers = 0, fills = 0;

VKAPI_ATTR VkResult VKAPI_CALL nameObject(VkDevice d, const VkDebugUtilsObjectNameInfoEXT *info)
{
    const auto result = setName(d, info);
    if (result != VK_SUCCESS || !info->pObjectName)
        return result;
    const auto name = info->pObjectName;
    if (info->objectType == VK_OBJECT_TYPE_BUFFER &&
        std::strcmp(name, "nv.ngx.dlssg.resource") == 0)
    {
        std::lock_guard guard(imageLock);
        ngxBuffers.insert(reinterpret_cast<VkBuffer>(info->objectHandle));
    }
    if (info->objectType != VK_OBJECT_TYPE_IMAGE)
        return result;
    ImageKind kind;
    if (std::strstr(name, "nv.sl.dlss_g.clone.dlfg-output_") == name)
        kind = ImageKind::Output;
    else if (std::strcmp(name, "nv.sl.dlss_g.tex2d.fake-swapchain-buffer") == 0)
        kind = ImageKind::Input;
    else if (std::strcmp(name, "nv.ngx.dlssg.resource") == 0)
        kind = ImageKind::Internal;
    else
        return result;
    std::lock_guard guard(imageLock);
    images.try_emplace(reinterpret_cast<VkImage>(info->objectHandle), Image{kind});
    return result;
}

VKAPI_ATTR void VKAPI_CALL releaseImage(VkDevice d, VkImage image,
                                        const VkAllocationCallbacks *allocator)
{
    {
        std::lock_guard guard(imageLock);
        images.erase(image);
    }
    destroyImage(d, image, allocator);
}

VKAPI_ATTR void VKAPI_CALL releaseBuffer(VkDevice d, VkBuffer buffer,
                                         const VkAllocationCallbacks *allocator)
{
    {
        std::lock_guard guard(imageLock);
        ngxBuffers.erase(buffer);
    }
    destroyBuffer(d, buffer, allocator);
}

VKAPI_ATTR void VKAPI_CALL fill(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset,
                                VkDeviceSize size, uint32_t data)
{
    bool needsBarrier = false;
    {
        std::lock_guard guard(imageLock);
        needsBarrier = ngxBuffers.count(buffer) != 0;
        if (needsBarrier)
            ++fills;
    }
    if (needsBarrier)
    {
        VkBufferMemoryBarrier range{};
        range.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        range.srcAccessMask = range.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        range.srcQueueFamilyIndex = range.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        range.buffer = buffer;
        range.offset = offset;
        range.size = size;
        constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
        barrier(cmd, transfer, transfer, 0, 0, nullptr, 1, &range, 0, nullptr);
    }
    fillBuffer(cmd, buffer, offset, size, data);
}

// NGX switches images to GENERAL for compute, then clears or copies them
// using transfer commands. Include those accesses in the same dependency.
VKAPI_ATTR void VKAPI_CALL transition(VkCommandBuffer cmd, VkPipelineStageFlags src,
                                      VkPipelineStageFlags dst, VkDependencyFlags flags,
                                      uint32_t memoryCount, const VkMemoryBarrier *memory,
                                      uint32_t bufferCount, const VkBufferMemoryBarrier *buffers,
                                      uint32_t count, const VkImageMemoryBarrier *original)
{
    std::vector<VkImageMemoryBarrier> adjusted;
    if (count)
    {
        std::lock_guard guard(imageLock);
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto &b = original[i];
            const auto it = images.find(b.image);
            if (it == images.end())
                continue;
            auto &tracked = it->second;
            const bool first = tracked.fresh;
            tracked.fresh = false;
            const bool init = first && tracked.kind == ImageKind::Output &&
                              b.oldLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL &&
                              b.newLayout == VK_IMAGE_LAYOUT_GENERAL &&
                              (b.dstAccessMask & VK_ACCESS_SHADER_WRITE_BIT);
            const bool transfer = b.newLayout == VK_IMAGE_LAYOUT_GENERAL &&
                                  (dst & VK_PIPELINE_STAGE_ALL_COMMANDS_BIT) &&
                                  (b.dstAccessMask & VK_ACCESS_SHADER_WRITE_BIT) &&
                                  (init || b.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED);
            // UNDEFINED discards content, but the transition still writes
            // the image and must wait for a preceding transfer to finish.
            const bool afterCopy = !first && tracked.kind == ImageKind::Output &&
                                   (src & VK_PIPELINE_STAGE_ALL_COMMANDS_BIT) &&
                                   (b.srcAccessMask & VK_ACCESS_SHADER_WRITE_BIT);
            if (!init && !transfer && !afterCopy)
                continue;
            if (adjusted.empty())
                adjusted.assign(original, original + count);
            auto &fixed = adjusted[i];
            if (init)
            {
                ++layouts;
                fixed.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                fixed.srcAccessMask = 0;
            }
            if (afterCopy)
                fixed.srcAccessMask |= VK_ACCESS_TRANSFER_WRITE_BIT;
            if (transfer)
            {
                ++transfers;
                fixed.dstAccessMask |= tracked.kind == ImageKind::Input
                                           ? VK_ACCESS_TRANSFER_READ_BIT
                                           : VK_ACCESS_TRANSFER_WRITE_BIT;
            }
        }
    }
    barrier(cmd, src, dst, flags, memoryCount, memory, bufferCount, buffers, count,
            adjusted.empty() ? original : adjusted.data());
}

struct Chain
{
    std::vector<VkSemaphore> ready;
    unsigned presents = 0;
};
std::mutex swapchainLock;
std::unordered_map<VkSwapchainKHR, Chain> chains;

// The pacer can still be acquiring an image for the previous frame when
// Reflex starts the next one. Both calls need exclusive swapchain access.
VKAPI_ATTR VkResult VKAPI_CALL acquireImage(VkDevice d, VkSwapchainKHR swapchain, uint64_t timeout,
                                            VkSemaphore semaphore, VkFence fence, uint32_t *index)
{
    std::lock_guard guard(swapchainLock);
    return acquire(d, swapchain, timeout, semaphore, fence, index);
}

VKAPI_ATTR VkResult VKAPI_CALL sleepForFrame(VkDevice d, VkSwapchainKHR swapchain,
                                             const VkLatencySleepInfoNV *info)
{
    std::lock_guard guard(swapchainLock);
    return latencySleep(d, swapchain, info);
}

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
    // (an out-of-date or lost surface still waits on the semaphore, so it
    // is unsignalled again before this image's next present)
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
        std::lock_guard imageGuard(imageLock);
        std::fprintf(stderr,
                     "FG sync: %u initial layouts, %u transfer dependencies, %u buffer fills\n",
                     layouts, transfers, fills);
    }
}

// The handles tracked here are this device's: another one made later may be
// given the same values.
VKAPI_ATTR void VKAPI_CALL releaseDevice(VkDevice d, const VkAllocationCallbacks *allocator)
{
    if (!d)
        return;
    {
        std::lock_guard guard(swapchainLock);
        for (auto &entry : chains)
            for (auto semaphore : entry.second.ready)
                if (semaphore)
                    destroySemaphore(d, semaphore, nullptr);
        chains.clear();
        std::lock_guard imageGuard(imageLock);
        images.clear();
        ngxBuffers.clear();
        layouts = transfers = fills = 0;
        device = VK_NULL_HANDLE;
    }
    destroyDevice(d, allocator);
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
    load(fillBuffer, "vkCmdFillBuffer");
    load(destroyBuffer, "vkDestroyBuffer");
    load(barrier, "vkCmdPipelineBarrier");
    load(destroyImage, "vkDestroyImage");
    load(setName, "vkSetDebugUtilsObjectNameEXT");
    if (!setName)
        setName = reinterpret_cast<PFN_vkSetDebugUtilsObjectNameEXT>(
            instanceProc(instance, "vkSetDebugUtilsObjectNameEXT"));
    load(createSemaphore, "vkCreateSemaphore");
    load(destroySemaphore, "vkDestroySemaphore");
    load(submit, "vkQueueSubmit");
    load(present, "vkQueuePresentKHR");
    load(acquire, "vkAcquireNextImageKHR");
    load(latencySleep, "vkLatencySleepNV");
    load(marker, "vkSetLatencyMarkerNV");
    load(destroySwapchain, "vkDestroySwapchainKHR");
    load(destroyDevice, "vkDestroyDevice");
    return VK_SUCCESS;
}

PFN_vkVoidFunction entry(const char *name, PFN_vkVoidFunction next)
{
    if (!next)
        return nullptr;
    if (std::strcmp(name, "vkCmdFillBuffer") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(fill);
    if (std::strcmp(name, "vkDestroyBuffer") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(releaseBuffer);
    if (std::strcmp(name, "vkCmdPipelineBarrier") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(transition);
    if (std::strcmp(name, "vkDestroyImage") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(releaseImage);
    if (std::strcmp(name, "vkSetDebugUtilsObjectNameEXT") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(nameObject);
    if (std::strcmp(name, "vkQueuePresentKHR") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(queuePresent);
    if (std::strcmp(name, "vkAcquireNextImageKHR") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(acquireImage);
    if (std::strcmp(name, "vkLatencySleepNV") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(sleepForFrame);
    if (std::strcmp(name, "vkSetLatencyMarkerNV") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(setMarker);
    if (std::strcmp(name, "vkDestroySwapchainKHR") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(releaseSwapchain);
    if (std::strcmp(name, "vkDestroyDevice") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(releaseDevice);
    return next;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL getDeviceProc(VkDevice d, const char *name)
{
    if (std::strcmp(name, "vkGetDeviceProcAddr") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(getDeviceProc);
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
