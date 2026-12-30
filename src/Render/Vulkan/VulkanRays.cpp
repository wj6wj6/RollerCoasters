/************************************************************************
     File:        VulkanRays.cpp

     Comment:     See VulkanRays.h.

*************************************************************************/
#include "VulkanRays.h"

#include "PixelArt.h"
#include "VulkanResources.h"

#include <algorithm>
#include <cstring>

using namespace VulkanResources;

namespace
{
// Written once a frame by the processor, where the card reads it.
const VkMemoryPropertyFlags kWritten =
    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
const uint32_t kFirstCapacity = 256; // instances: a train of six carts is about a hundred

static_assert(sizeof(VulkanRays::Object) == 64, "rayTracing.glsl's RayObject, std430");

// What a build (or a copy) wrote, before `stages` read it.
void builtBarrier(VkCommandBuffer commands, VkPipelineStageFlags2 stages)
{
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    // (copies of structures belong to the build stage too)
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
    barrier.srcAccessMask = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    barrier.dstStageMask = stages;
    barrier.dstAccessMask = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}
// Whoever reads a shape: the scene's build, and the shaders through it.
const VkPipelineStageFlags2 kReaders = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR |
                                       VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
} // namespace

bool VulkanRays::start(VulkanRenderer &renderer, std::string &error)
{
    stop();
    if (!renderer.rayTracing())
    {
        error = "this graphics card has no ray tracing (VK_KHR_ray_query)";
        return false;
    }
    m_renderer = &renderer;
    m_device = renderer.device();
    if (!makePictureSets(error))
    {
        stop();
        return false;
    }
    for (Frame &frame : m_frames)
        if (!grow(frame, kFirstCapacity, error))
        {
            stop();
            return false;
        }
    return true;
}

void VulkanRays::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    for (Frame &frame : m_frames)
    {
        dropFrame(frame);
        frame = Frame();
    }
    if (m_picturePool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_picturePool, nullptr);
    if (m_pictureLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_pictureLayout, nullptr);
    m_picturePool = VK_NULL_HANDLE;
    m_pictureLayout = VK_NULL_HANDLE;
    clear();
    m_renderer = nullptr;
    m_device = VK_NULL_HANDLE;
}

VkDeviceAddress VulkanRays::addressOf(VkBuffer buffer) const
{
    VkBufferDeviceAddressInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    info.buffer = buffer;
    return vkGetBufferDeviceAddress(m_device, &info);
}

bool VulkanRays::table(const void *data, VkDeviceSize bytes, VkBuffer &buffer,
                       VkDeviceMemory &memory, std::string &error) const
{
    return deviceBuffer(*m_renderer, data, bytes, VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT, buffer, memory, error);
}

// A structure lies in a buffer of its own.
bool VulkanRays::makeStructure(VkAccelerationStructureTypeKHR type, VkDeviceSize bytes,
                               VkBuffer &buffer, VkDeviceMemory &memory,
                               VkAccelerationStructureKHR &handle, std::string &error) const
{
    if (!m_renderer->makeBuffer(bytes,
                                VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                                    VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, buffer, memory, error))
        return false;
    VkAccelerationStructureCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
    info.buffer = buffer;
    info.size = bytes;
    info.type = type;
    const VkResult result = vkCreateAccelerationStructureKHR(m_device, &info, nullptr, &handle);
    if (result == VK_SUCCESS)
        return true;
    handle = VK_NULL_HANDLE;
    destroyBuffer(m_device, buffer, memory);
    error = failed("vkCreateAccelerationStructureKHR", result);
    return false;
}

// Where a build may scribble: the buffer is made one alignment longer than
// it needs, as its own start may not lie on the card's multiple.
VkDeviceAddress VulkanRays::scratchAddress(VkBuffer buffer) const
{
    const VkDeviceSize step = m_renderer->scratchAlignment();
    return (addressOf(buffer) + step - 1) / step * step;
}

namespace
{
// Triangles as Vulkan wants to be told of them.
struct Pieces
{
    std::vector<VkAccelerationStructureGeometryKHR> geometries;
    std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges;
    std::vector<uint32_t> counts;
    explicit Pieces(const std::vector<VulkanRays::Triangles> &pieces)
    {
        for (const VulkanRays::Triangles &piece : pieces)
        {
            VkAccelerationStructureGeometryKHR geometry{};
            geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
            geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
            // opaque: the card takes the hit by itself, without asking the shader
            geometry.flags = piece.holes ? 0u : static_cast<uint32_t>(VK_GEOMETRY_OPAQUE_BIT_KHR);
            VkAccelerationStructureGeometryTrianglesDataKHR &t = geometry.geometry.triangles;
            t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
            t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
            t.vertexData.deviceAddress = piece.vertices;
            t.vertexStride = piece.stride;
            t.maxVertex = piece.vertexCount > 0 ? piece.vertexCount - 1 : 0;
            t.indexType = VK_INDEX_TYPE_UINT32;
            t.indexData.deviceAddress = piece.indices;
            geometries.push_back(geometry);
            VkAccelerationStructureBuildRangeInfoKHR range{};
            range.primitiveCount = piece.triangles;
            ranges.push_back(range);
            counts.push_back(piece.triangles);
        }
    }
};
} // namespace

//************************************************************************
//
// * A shape, once
//========================================================================
namespace
{
// A smaller shape stays as it was built: it would wait for the card once more
// to save a MB or two (the track changes while one rides).
constexpr VkDeviceSize kWorthShrinking = 4u << 20;
} // namespace

bool VulkanRays::make(const std::vector<Triangles> &pieces, Shape &shape, std::string &error)
{
    if (!started())
    {
        error = "VulkanRays is not started";
        return false;
    }
    const Pieces list(pieces);
    VkAccelerationStructureBuildGeometryInfoKHR build{};
    build.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    // built once and traced every frame: take the time to sort it well
    build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR |
                  VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
    build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    build.geometryCount = static_cast<uint32_t>(list.geometries.size());
    build.pGeometries = list.geometries.data();
    VkAccelerationStructureBuildSizesInfoKHR sizes{};
    sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    vkGetAccelerationStructureBuildSizesKHR(m_device,
                                            VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build,
                                            list.counts.data(), &sizes);

    Shape loose; // as large as it may have to be
    VkBuffer scratch = VK_NULL_HANDLE;
    VkDeviceMemory scratchMemory = VK_NULL_HANDLE;
    VkQueryPool query = VK_NULL_HANDLE;
    VkQueryPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    pool.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
    pool.queryCount = 1;
    bool ok = makeStructure(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
                            sizes.accelerationStructureSize, loose.buffer, loose.memory,
                            loose.handle, error) &&
              m_renderer->makeBuffer(
                  sizes.buildScratchSize + m_renderer->scratchAlignment(),
                  VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                  VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, scratch, scratchMemory, error);
    if (ok)
    {
        const VkResult result = vkCreateQueryPool(m_device, &pool, nullptr, &query);
        ok = result == VK_SUCCESS;
        if (!ok)
            error = failed("vkCreateQueryPool", result);
    }
    if (ok)
    {
        build.dstAccelerationStructure = loose.handle;
        build.scratchData.deviceAddress = scratchAddress(scratch);
        const VkAccelerationStructureBuildRangeInfoKHR *const range = list.ranges.data();
        ok = m_renderer->runNow(
            [&](VkCommandBuffer commands) {
                vkCmdResetQueryPool(commands, query, 0, 1);
                vkCmdBuildAccelerationStructuresKHR(commands, 1, &build, &range);
                builtBarrier(commands, kReaders);
                // its real size
                vkCmdWriteAccelerationStructuresPropertiesKHR(
                    commands, 1, &loose.handle,
                    VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, query, 0);
            },
            error);
    }
    // Moved into one just as large as it needs, about half (the first is
    // let go of). If there is no room for both, the first one stays.
    VkDeviceSize compact = 0;
    if (ok &&
        vkGetQueryPoolResults(m_device, query, 0, 1, sizeof(compact), &compact, sizeof(compact),
                              VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) == VK_SUCCESS &&
        compact > 0 && compact < sizes.accelerationStructureSize &&
        sizes.accelerationStructureSize >= kWorthShrinking)
    {
        Shape tight;
        std::string why;
        if (makeStructure(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, compact, tight.buffer,
                          tight.memory, tight.handle, why))
        {
            const bool copied = m_renderer->runNow(
                [&](VkCommandBuffer commands) {
                    VkCopyAccelerationStructureInfoKHR copy{};
                    copy.sType = VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR;
                    copy.src = loose.handle;
                    copy.dst = tight.handle;
                    copy.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
                    vkCmdCopyAccelerationStructureKHR(commands, &copy);
                    builtBarrier(commands, kReaders);
                },
                error);
            if (copied)
            {
                std::swap(loose, tight);
                loose.bytes = compact;
            }
            else
                ok = false;
            drop(tight);
        }
    }
    if (query != VK_NULL_HANDLE)
        vkDestroyQueryPool(m_device, query, nullptr);
    destroyBuffer(m_device, scratch, scratchMemory);
    if (!ok)
    {
        drop(loose);
        return false;
    }
    if (loose.bytes == 0)
        loose.bytes = sizes.accelerationStructureSize;
    VkAccelerationStructureDeviceAddressInfoKHR where{};
    where.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
    where.accelerationStructure = loose.handle;
    loose.address = vkGetAccelerationStructureDeviceAddressKHR(m_device, &where);
    drop(shape);
    shape = loose;
    return true;
}

void VulkanRays::drop(Shape &shape) const
{
    if (m_device == VK_NULL_HANDLE)
        return;
    if (shape.handle != VK_NULL_HANDLE)
        vkDestroyAccelerationStructureKHR(m_device, shape.handle, nullptr);
    destroyBuffer(m_device, shape.buffer, shape.memory);
    shape = Shape();
}

//************************************************************************
//
// * A shape, every frame
//========================================================================
bool VulkanRays::makeNow(VkCommandBuffer commands, int frame, const std::vector<Triangles> &pieces,
                         Moving &moving, std::string &error)
{
    if (!started())
        return false;
    const Pieces list(pieces);
    VkAccelerationStructureBuildGeometryInfoKHR build{};
    build.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
    build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    build.geometryCount = static_cast<uint32_t>(list.geometries.size());
    build.pGeometries = list.geometries.data();
    VkAccelerationStructureBuildSizesInfoKHR sizes{};
    sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    vkGetAccelerationStructureBuildSizesKHR(m_device,
                                            VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build,
                                            list.counts.data(), &sizes);
    Shape &shape = moving.shapes[frame];
    if (!shape.made() || shape.bytes < sizes.accelerationStructureSize)
    {
        // (this frame in flight's fence was waited for: its shape is free;
        // with room for a few more, so not every frame makes one)
        drop(shape);
        shape.bytes = sizes.accelerationStructureSize * 3 / 2;
        if (!makeStructure(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, shape.bytes,
                           shape.buffer, shape.memory, shape.handle, error))
        {
            shape = Shape();
            return false;
        }
        VkAccelerationStructureDeviceAddressInfoKHR where{};
        where.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
        where.accelerationStructure = shape.handle;
        shape.address = vkGetAccelerationStructureDeviceAddressKHR(m_device, &where);
    }
    if (moving.scratch[frame] == VK_NULL_HANDLE ||
        moving.scratchBytes[frame] < sizes.buildScratchSize)
    {
        destroyBuffer(m_device, moving.scratch[frame], moving.scratchMemory[frame]);
        moving.scratchBytes[frame] = 0;
        const VkDeviceSize bytes = sizes.buildScratchSize * 3 / 2;
        if (!m_renderer->makeBuffer(bytes + m_renderer->scratchAlignment(),
                                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, moving.scratch[frame],
                                    moving.scratchMemory[frame], error))
            return false;
        moving.scratchBytes[frame] = bytes;
    }
    build.dstAccelerationStructure = shape.handle;
    build.scratchData.deviceAddress = scratchAddress(moving.scratch[frame]);
    const VkAccelerationStructureBuildRangeInfoKHR *const range = list.ranges.data();
    vkCmdBuildAccelerationStructuresKHR(commands, 1, &build, &range);
    builtBarrier(commands, kReaders);
    return true;
}

void VulkanRays::drop(Moving &moving) const
{
    if (m_device == VK_NULL_HANDLE)
        return;
    for (int f = 0; f < VulkanRenderer::kMaxFramesInFlight; ++f)
    {
        drop(moving.shapes[f]);
        destroyBuffer(m_device, moving.scratch[f], moving.scratchMemory[f]);
        moving.scratchBytes[f] = 0;
    }
}

//************************************************************************
//
// * ADR 0045: room for shapes that come and go
//========================================================================
void VulkanRays::Room::start(VulkanRenderer &renderer, VkBufferUsageFlags usage, VkDeviceSize block,
                             VkDeviceSize step)
{
    stop();
    m_renderer = &renderer;
    m_usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    m_block = block;
    m_step = step;
}

void VulkanRays::Room::stop()
{
    for (Block &block : m_blocks)
        destroyBuffer(m_renderer->device(), block.buffer, block.memory);
    m_blocks.clear();
    m_renderer = nullptr;
}

VkDeviceSize VulkanRays::Room::bytes() const
{
    VkDeviceSize sum = 0;
    for (const Block &block : m_blocks)
        sum += block.bytes;
    return sum;
}

bool VulkanRays::Room::take(VkDeviceSize bytes, Place &place, std::string &error)
{
    bytes = ((std::max)(bytes, VkDeviceSize(1)) + m_step - 1) / m_step * m_step;
    // the closest fit, so the large holes stay for what is large
    size_t in = m_blocks.size(), best = 0;
    for (size_t b = 0; b < m_blocks.size(); ++b)
        for (size_t f = 0; f < m_blocks[b].free.size(); ++f)
        {
            const VkDeviceSize has = m_blocks[b].free[f].bytes;
            if (has >= bytes && (in == m_blocks.size() || has < m_blocks[in].free[best].bytes))
            {
                in = b;
                best = f;
            }
        }
    if (in == m_blocks.size())
    {
        Block block;
        block.bytes = (std::max)(bytes, m_block);
        if (!m_renderer->makeBuffer(block.bytes, m_usage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                    block.buffer, block.memory, error))
            return false;
        VkBufferDeviceAddressInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        info.buffer = block.buffer;
        block.address = vkGetBufferDeviceAddress(m_renderer->device(), &info);
        block.free.push_back({0, block.bytes});
        in = 0;
        while (in < m_blocks.size() && m_blocks[in].buffer != VK_NULL_HANDLE)
            ++in;
        if (in == m_blocks.size())
            m_blocks.emplace_back();
        m_blocks[in] = std::move(block);
        best = 0;
    }
    std::vector<Free> &free = m_blocks[in].free;
    place = {in, free[best].at, bytes};
    free[best].at += bytes;
    free[best].bytes -= bytes;
    if (free[best].bytes == 0)
        free.erase(free.begin() + static_cast<std::ptrdiff_t>(best));
    return true;
}

void VulkanRays::Room::give(const Place &place)
{
    if (place.bytes == 0)
        return;
    Block &block = m_blocks[place.block];
    std::vector<Free> &free = block.free;
    auto next = std::lower_bound(free.begin(), free.end(), place.at,
                                 [](const Free &a, VkDeviceSize at) { return a.at < at; });
    next = free.insert(next, {place.at, place.bytes});
    // joined with the free ones it touches
    if (next + 1 != free.end() && next->at + next->bytes == (next + 1)->at)
    {
        next->bytes += (next + 1)->bytes;
        free.erase(next + 1);
    }
    if (next != free.begin() && (next - 1)->at + (next - 1)->bytes == next->at)
    {
        (next - 1)->bytes += next->bytes;
        next = free.erase(next) - 1;
    }
    if (next->bytes < block.bytes)
        return;
    // Empty. One is kept: a piece on its way out is often followed by another.
    const auto holds = [](const Block &other) { return other.buffer != VK_NULL_HANDLE; };
    if (std::count_if(m_blocks.begin(), m_blocks.end(), holds) < 2)
        return;
    destroyBuffer(m_renderer->device(), block.buffer, block.memory);
    block = Block();
}

bool VulkanRays::Store::start(VulkanRenderer &renderer, int shapes, std::string &error,
                              VkDeviceSize block, VkDeviceSize scratch)
{
    stop();
    m_renderer = &renderer;
    m_device = renderer.device();
    // (a structure's place is a multiple of 256, as Vulkan wants it)
    m_room.start(renderer, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, block, 256);
    m_shapes.assign(static_cast<size_t>(shapes), Kept());
    m_now = 0;
    m_scratchBytes = scratch;
    const VkDeviceSize step = renderer.scratchAlignment();
    bool ok = renderer.makeBuffer(
        scratch + step,
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_scratch, m_scratchMemory, error);
    if (ok)
    {
        VkBufferDeviceAddressInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        info.buffer = m_scratch;
        m_scratchAddress = (vkGetBufferDeviceAddress(m_device, &info) + step - 1) / step * step;
    }
    VkQueryPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    pool.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
    pool.queryCount = kQueries;
    for (VkQueryPool &queries : m_queries)
        if (ok)
        {
            const VkResult result = vkCreateQueryPool(m_device, &pool, nullptr, &queries);
            ok = result == VK_SUCCESS;
            if (!ok)
                error = failed("vkCreateQueryPool", result);
        }
    if (!ok)
        stop();
    return ok;
}

void VulkanRays::Store::stop()
{
    if (!m_renderer)
        return;
    const auto destroy = [this](Kept &kept) {
        if (kept.shape.handle != VK_NULL_HANDLE)
            vkDestroyAccelerationStructureKHR(m_device, kept.shape.handle, nullptr);
    };
    for (Kept &kept : m_shapes)
        destroy(kept);
    m_shapes.clear();
    for (int tick = 0; tick < kTicks; ++tick)
    {
        for (Kept &kept : m_leaving[tick])
            destroy(kept);
        m_leaving[tick].clear();
        m_asked[tick].clear();
        if (m_queries[tick] != VK_NULL_HANDLE)
            vkDestroyQueryPool(m_device, m_queries[tick], nullptr);
        m_queries[tick] = VK_NULL_HANDLE;
    }
    m_known.clear();
    m_room.stop();
    destroyBuffer(m_device, m_scratch, m_scratchMemory);
    m_renderer = nullptr;
    m_device = VK_NULL_HANDLE;
}

bool VulkanRays::Store::create(VkDeviceSize bytes, Kept &kept, std::string &error)
{
    if (!m_room.take(bytes, kept.place, error))
        return false;
    VkAccelerationStructureCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
    info.buffer = m_room.buffer(kept.place);
    info.offset = kept.place.at;
    info.size = bytes;
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    const VkResult result =
        vkCreateAccelerationStructureKHR(m_device, &info, nullptr, &kept.shape.handle);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateAccelerationStructureKHR", result);
        m_room.give(kept.place);
        kept = Kept();
        return false;
    }
    kept.shape.bytes = bytes;
    VkAccelerationStructureDeviceAddressInfoKHR where{};
    where.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
    where.accelerationStructure = kept.shape.handle;
    kept.shape.address = vkGetAccelerationStructureDeviceAddressKHR(m_device, &where);
    return true;
}

void VulkanRays::Store::leave(Kept &kept)
{
    if (kept.shape.made())
        m_leaving[m_now].push_back(kept);
    kept = Kept();
}

void VulkanRays::Store::drop(int number)
{
    if (m_renderer)
        leave(m_shapes[static_cast<size_t>(number)]);
}

void VulkanRays::Store::frame(VkCommandBuffer commands)
{
    m_now = (m_now + 1) % kTicks;
    for (Kept &kept : m_leaving[m_now])
    {
        // (the next one may well get the same handle, and is not as large)
        m_known.erase(std::remove_if(
                          m_known.begin(), m_known.end(),
                          [&](const Measured &known) { return known.handle == kept.shape.handle; }),
                      m_known.end());
        vkDestroyAccelerationStructureKHR(m_device, kept.shape.handle, nullptr);
        m_room.give(kept.place);
    }
    m_leaving[m_now].clear();
    // that frame is over, so its answers are there
    std::vector<Measured> &asked = m_asked[m_now];
    if (!asked.empty())
    {
        std::vector<VkDeviceSize> sizes(asked.size());
        if (vkGetQueryPoolResults(m_device, m_queries[m_now], 0,
                                  static_cast<uint32_t>(asked.size()),
                                  sizes.size() * sizeof(sizes[0]), sizes.data(), sizeof(sizes[0]),
                                  VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
            for (size_t i = 0; i < asked.size(); ++i)
            {
                // (let go of in the very frame it was made in: destroyed just
                // above, and its handle is free for another)
                if (m_shapes[static_cast<size_t>(asked[i].number)].shape.handle != asked[i].handle)
                    continue;
                asked[i].bytes = sizes[i];
                m_known.push_back(asked[i]);
            }
        asked.clear();
    }
    // Into places just as large as they need, about half. (No room for both:
    // it stays as it is.)
    int copied = 0;
    while (!m_known.empty() && copied < kShrunk)
    {
        const Measured known = m_known.back();
        m_known.pop_back();
        Kept &loose = m_shapes[static_cast<size_t>(known.number)];
        // (dropped or made again meanwhile: nothing to shrink)
        if (loose.shape.handle != known.handle || known.bytes == 0 ||
            known.bytes >= loose.shape.bytes)
            continue;
        Kept tight;
        std::string why;
        if (!create(known.bytes, tight, why))
            continue;
        VkCopyAccelerationStructureInfoKHR copy{};
        copy.sType = VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR;
        copy.src = loose.shape.handle;
        copy.dst = tight.shape.handle;
        copy.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
        vkCmdCopyAccelerationStructureKHR(commands, &copy);
        leave(loose);
        loose = tight;
        ++copied;
    }
    if (copied > 0)
        builtBarrier(commands, kReaders);
}

bool VulkanRays::Store::make(VkCommandBuffer commands, const std::vector<Order> &orders,
                             std::string &error)
{
    struct Build
    {
        Pieces list;
        VkAccelerationStructureBuildGeometryInfoKHR info{};
        VkDeviceSize scratch = 0;
        int number = 0;
    };
    const VkDeviceSize step = m_renderer->scratchAlignment();
    std::vector<Build> builds;
    builds.reserve(orders.size());
    bool ok = true;
    for (const Order &order : orders)
    {
        drop(order.number);
        if (order.pieces.empty())
            continue;
        builds.push_back({Pieces(order.pieces), {}, 0, order.number});
        Build &build = builds.back();
        VkAccelerationStructureBuildGeometryInfoKHR &info = build.info;
        info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR |
                     VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
        info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        info.geometryCount = static_cast<uint32_t>(build.list.geometries.size());
        info.pGeometries = build.list.geometries.data();
        VkAccelerationStructureBuildSizesInfoKHR sizes{};
        sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
        vkGetAccelerationStructureBuildSizesKHR(m_device,
                                                VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                                &info, build.list.counts.data(), &sizes);
        build.scratch = (sizes.buildScratchSize + step - 1) / step * step;
        Kept &kept = m_shapes[static_cast<size_t>(order.number)];
        if (build.scratch > m_scratchBytes)
        {
            error = "a piece of the world is too large for the rays";
            ok = false;
        }
        else
            ok = create(sizes.accelerationStructureSize, kept, error);
        if (!ok)
        {
            builds.pop_back();
            break;
        }
        info.dstAccelerationStructure = kept.shape.handle;
    }
    if (builds.empty())
        return ok;
    // As many side by side as there is room to scribble. That room is shared
    // with the frames before, which have to be done with it.
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> infos;
    std::vector<const VkAccelerationStructureBuildRangeInfoKHR *> ranges;
    VkDeviceSize used = 0;
    const auto flush = [&] {
        VkMemoryBarrier2 barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        barrier.srcStageMask = barrier.dstStageMask =
            VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
        barrier.srcAccessMask = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        barrier.dstAccessMask = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR |
                                VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(commands, &dependency);
        vkCmdBuildAccelerationStructuresKHR(commands, static_cast<uint32_t>(infos.size()),
                                            infos.data(), ranges.data());
        infos.clear();
        ranges.clear();
        used = 0;
    };
    for (Build &build : builds)
    {
        if (used + build.scratch > m_scratchBytes)
            flush();
        build.info.scratchData.deviceAddress = m_scratchAddress + used;
        used += build.scratch;
        infos.push_back(build.info);
        ranges.push_back(build.list.ranges.data());
    }
    flush();
    builtBarrier(commands, kReaders);
    // their real sizes, for frame() when this one is over
    std::vector<Measured> &asked = m_asked[m_now];
    std::vector<VkAccelerationStructureKHR> handles;
    const uint32_t first = static_cast<uint32_t>(asked.size());
    for (const Build &build : builds)
        if (first + handles.size() < kQueries)
        {
            handles.push_back(build.info.dstAccelerationStructure);
            asked.push_back({build.number, handles.back(), 0});
        }
    if (!handles.empty())
    {
        const uint32_t count = static_cast<uint32_t>(handles.size());
        vkCmdResetQueryPool(commands, m_queries[m_now], first, count);
        vkCmdWriteAccelerationStructuresPropertiesKHR(
            commands, count, handles.data(),
            VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, m_queries[m_now], first);
    }
    return ok;
}

std::vector<uint32_t> VulkanRays::holes(const std::vector<Picture> &pictures)
{
    std::vector<uint32_t> words(pictures.size() * 2, 0u);
    for (size_t t = 0; t < pictures.size(); ++t)
    {
        const std::vector<unsigned char> &rgba = *pictures[t].rgba;
        const uint32_t side = static_cast<uint32_t>(PixelArt::sizeOf(rgba));
        const size_t texels = static_cast<size_t>(side) * side;
        const size_t start = words.size();
        words[t * 2] = static_cast<uint32_t>(start);
        words[t * 2 + 1] = side | (pictures[t].repeat ? kWraps : 0u);
        words.resize(start + (texels + 31) / 32, 0u);
        for (size_t i = 0; i < texels && i * 4 + 3 < rgba.size(); ++i)
            if (rgba[i * 4 + 3] >= 128)
                words[start + i / 32] |= 1u << (i % 32);
    }
    return words;
}

//************************************************************************
//
// * The pictures of everything a ray can hit, all in one array: the shader
//   picks one by its number, where drawing binds one at a time
//========================================================================
bool VulkanRays::makePictureSets(std::string &error)
{
    VkDescriptorSetLayoutBinding binding{};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = kPictures;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    // (those past the last one are never written, nor read)
    const VkDescriptorBindingFlags partly = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    VkDescriptorSetLayoutBindingFlagsCreateInfo flags{};
    flags.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    flags.bindingCount = 1;
    flags.pBindingFlags = &partly;
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.pNext = &flags;
    layout.bindingCount = 1;
    layout.pBindings = &binding;
    VkResult result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_pictureLayout);
    const uint32_t frames = VulkanRenderer::kMaxFramesInFlight;
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, frames * kPictures};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_picturePool);
    for (Frame &frame : m_frames)
    {
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_picturePool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &m_pictureLayout;
        if (result == VK_SUCCESS)
            result = vkAllocateDescriptorSets(m_device, &allocate, &frame.pictures);
    }
    if (result != VK_SUCCESS)
        error = failed("the reflections' pictures' descriptor sets", result);
    return result == VK_SUCCESS;
}

uint32_t VulkanRays::pictures(const std::vector<VkDescriptorImageInfo> &images)
{
    const uint32_t first = static_cast<uint32_t>(m_pictures.size());
    if (first + images.size() > kPictures)
    {
        m_overfull = true;
        return 0;
    }
    m_pictures.insert(m_pictures.end(), images.begin(), images.end());
    return first;
}

// Into this frame in flight's set (its fence waited for), when they are not
// what it holds: after the first frames, never.
void VulkanRays::writePictures(Frame &frame)
{
    const auto same = [](const VkDescriptorImageInfo &a, const VkDescriptorImageInfo &b) {
        return a.sampler == b.sampler && a.imageView == b.imageView &&
               a.imageLayout == b.imageLayout;
    };
    if (m_pictures.empty() ||
        (frame.writtenMade == m_picturesMade && frame.written.size() == m_pictures.size() &&
         std::equal(m_pictures.begin(), m_pictures.end(), frame.written.begin(), same)))
        return;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = frame.pictures;
    write.descriptorCount = static_cast<uint32_t>(m_pictures.size());
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = m_pictures.data();
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    frame.written = m_pictures;
    frame.writtenMade = m_picturesMade;
}

//************************************************************************
//
// * The scene, every frame
//========================================================================
void VulkanRays::dropFrame(Frame &frame)
{
    if (frame.handle != VK_NULL_HANDLE)
        vkDestroyAccelerationStructureKHR(m_device, frame.handle, nullptr);
    destroyBuffer(m_device, frame.buffer, frame.memory);
    destroyBuffer(m_device, frame.instances, frame.instanceMemory);
    destroyBuffer(m_device, frame.objects, frame.objectMemory);
    destroyBuffer(m_device, frame.scratch, frame.scratchMemory);
    // (its pictures' set stays: it is written, not made again)
    Frame none;
    none.pictures = frame.pictures;
    none.written.swap(frame.written);
    none.writtenMade = frame.writtenMade;
    frame = std::move(none);
}

namespace
{
// The scene's one geometry: the instances in the buffer at `address`.
VkAccelerationStructureGeometryKHR instanceGeometry(VkDeviceAddress address)
{
    VkAccelerationStructureGeometryKHR geometry{};
    geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geometry.geometry.instances.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    geometry.geometry.instances.data.deviceAddress = address;
    return geometry;
}

VkAccelerationStructureBuildGeometryInfoKHR sceneBuild(
    const VkAccelerationStructureGeometryKHR &geometry)
{
    VkAccelerationStructureBuildGeometryInfoKHR build{};
    build.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    build.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    build.geometryCount = 1;
    build.pGeometries = &geometry;
    return build;
}
} // namespace

bool VulkanRays::grow(Frame &frame, uint32_t capacity, std::string &error)
{
    dropFrame(frame);
    const VkAccelerationStructureGeometryKHR geometry = instanceGeometry(0);
    const VkAccelerationStructureBuildGeometryInfoKHR build = sceneBuild(geometry);
    VkAccelerationStructureBuildSizesInfoKHR sizes{};
    sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    vkGetAccelerationStructureBuildSizesKHR(
        m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &capacity, &sizes);
    const bool made =
        makeStructure(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, sizes.accelerationStructureSize,
                      frame.buffer, frame.memory, frame.handle, error) &&
        m_renderer->makeBuffer(
            sizes.buildScratchSize + m_renderer->scratchAlignment(),
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, frame.scratch, frame.scratchMemory, error) &&
        // (an instance's place in the buffer is a multiple of 16: a buffer
        // made for this use starts on one)
        m_renderer->makeBuffer(sizeof(VkAccelerationStructureInstanceKHR) * capacity, kInputUsage,
                               kWritten, frame.instances, frame.instanceMemory, error) &&
        m_renderer->makeBuffer(sizeof(Object) * capacity, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                               kWritten, frame.objects, frame.objectMemory, error);
    if (made)
    {
        VkResult result = vkMapMemory(m_device, frame.instanceMemory, 0, VK_WHOLE_SIZE, 0,
                                      &frame.mappedInstances);
        if (result == VK_SUCCESS)
            result = vkMapMemory(m_device, frame.objectMemory, 0, VK_WHOLE_SIZE, 0,
                                 &frame.mappedObjects);
        if (result == VK_SUCCESS)
        {
            frame.capacity = capacity;
            return true;
        }
        error = failed("vkMapMemory", result);
    }
    dropFrame(frame);
    return false;
}

void VulkanRays::clear()
{
    m_instances.clear();
    m_objects.clear();
    m_pictures.clear();
    m_overfull = false;
}

void VulkanRays::add(const Shape &shape, uint32_t mask, const Object &object, bool solid)
{
    static const float still[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const size_t before = m_instances.size();
    add(shape, still, mask, object);
    if (solid && m_instances.size() > before)
        m_instances.back().flags |= VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
}

void VulkanRays::add(const Shape &shape, const float model[16], uint32_t mask, const Object &object)
{
    if (!shape.made())
        return;
    VkAccelerationStructureInstanceKHR instance{};
    // three rows of four, where OpenGL's matrix is four columns of four
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 4; ++column)
            instance.transform.matrix[row][column] = model[column * 4 + row];
    // The sea creatures' thousands of opaque boxes are shadow-only. No shader
    // reads a surface for them, so don't upload an empty Object for every box.
    if (mask != kSeaLife)
    {
        instance.instanceCustomIndex = static_cast<uint32_t>(m_objects.size()) & 0xffffffu;
        m_objects.push_back(object);
    }
    instance.mask = mask & 0xffu;
    // both sides of a face stop a ray, as both are drawn into a shadow map
    instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
    instance.accelerationStructureReference = shape.address;
    m_instances.push_back(instance);
}

bool VulkanRays::build(VkCommandBuffer commands, int index, bool &moved)
{
    moved = false;
    if (!started())
        return false;
    if (m_overfull)
    {
        m_error = "too many pictures for the reflections' rays";
        return false;
    }
    Frame &frame = m_frames[index];
    const uint32_t count = static_cast<uint32_t>(m_instances.size());
    if (count > frame.capacity || frame.capacity == 0)
    {
        // (this frame in flight's fence was waited for: its scene is free)
        moved = true;
        if (!grow(frame, (std::max)(count * 2, kFirstCapacity), m_error))
            return false;
    }
    if (count > 0)
        std::memcpy(frame.mappedInstances, m_instances.data(), count * sizeof(m_instances[0]));
    if (!m_objects.empty())
        std::memcpy(frame.mappedObjects, m_objects.data(), m_objects.size() * sizeof(m_objects[0]));
    writePictures(frame);
    const VkAccelerationStructureGeometryKHR geometry =
        instanceGeometry(addressOf(frame.instances));
    VkAccelerationStructureBuildGeometryInfoKHR build = sceneBuild(geometry);
    build.dstAccelerationStructure = frame.handle;
    build.scratchData.deviceAddress = scratchAddress(frame.scratch);
    VkAccelerationStructureBuildRangeInfoKHR range{};
    range.primitiveCount = count;
    const VkAccelerationStructureBuildRangeInfoKHR *const ranges = &range;
    vkCmdBuildAccelerationStructuresKHR(commands, 1, &build, &ranges);
    // built, then traced by the frame's shaders
    builtBarrier(commands,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    return true;
}
