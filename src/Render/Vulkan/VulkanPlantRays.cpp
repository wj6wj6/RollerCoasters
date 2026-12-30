/************************************************************************
     File:        VulkanPlantRays.cpp

     Comment:     See VulkanPlantRays.h.
*************************************************************************/

#include "VulkanPlantRays.h"

#include "BlockMesh.h"
#include "VulkanResources.h"
#include "shaders/SpirV.h"

#include <algorithm>
#include <utility>

using namespace VulkanResources;

namespace
{
const uint32_t kGroup = 64; // plantSway.comp's local size
const VkDeviceSize kCornerBytes = 3 * sizeof(float);

static_assert(sizeof(BlockMesh::PackedVertex) == 11 * sizeof(float), "plantSway.comp's kStride");

// plantSway.comp's push constants
struct PatchConstants
{
    VkDeviceAddress vertices, quads, corners;
    uint32_t first, count;
    float seconds, amount;
};

void dispatchSway(VkCommandBuffer commands, VkPipelineLayout layout, const PatchConstants &patch)
{
    vkCmdPushConstants(commands, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(patch), &patch);
    vkCmdDispatch(commands, (patch.count * 4 + kGroup - 1) / kGroup, 1, 1);
}

void barrier(VkCommandBuffer commands, VkPipelineStageFlags2 from, VkAccessFlags2 wrote,
             VkPipelineStageFlags2 to, VkAccessFlags2 reads)
{
    VkMemoryBarrier2 memory{};
    memory.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    memory.srcStageMask = from;
    memory.srcAccessMask = wrote;
    memory.dstStageMask = to;
    memory.dstAccessMask = reads;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &memory;
    vkCmdPipelineBarrier2(commands, &dependency);
}
const VkPipelineStageFlags2 kBuild = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
const VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
const VkPipelineStageFlags2 kFragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
const VkAccessFlags2 kShapeRead = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
const VkAccessFlags2 kShapeWrite = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;

VkDeviceSize upTo(VkDeviceSize bytes, VkDeviceSize step)
{
    return (bytes + step - 1) / step * step;
}

// How far the eye is from the box round a patch, squared.
float awayFrom(const VulkanPlantRays::Patch &patch, const float eye[3])
{
    float away = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        const float off = (std::max)((std::max)(patch.lo[k] - eye[k], eye[k] - patch.hi[k]), 0.0f);
        away += off * off;
    }
    return away;
}

// A shape's build, or (with the same flags) its fitting.
VkAccelerationStructureBuildGeometryInfoKHR shapeBuild(
    const VkAccelerationStructureGeometryKHR &geometry)
{
    VkAccelerationStructureBuildGeometryInfoKHR build{};
    build.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR |
                  VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
    build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    build.geometryCount = 1;
    build.pGeometries = &geometry;
    return build;
}
} // namespace

VkAccelerationStructureGeometryKHR VulkanPlantRays::geometry(const Chunk &chunk) const
{
    const Patch &patch = chunk.patch;
    VkAccelerationStructureGeometryKHR geometry{};
    geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR; // (their holes are the shader's to see)
    VkAccelerationStructureGeometryTrianglesDataKHR &t = geometry.geometry.triangles;
    t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    t.vertexData.deviceAddress =
        chunk.corners + static_cast<VkDeviceSize>(patch.first) * 4 * kCornerBytes;
    t.vertexStride = kCornerBytes;
    t.maxVertex = patch.count * 4 - 1;
    t.indexType = VK_INDEX_TYPE_UINT32;
    t.indexData.deviceAddress = m_indexAddress;
    return geometry;
}

bool VulkanPlantRays::makePipeline(std::string &error)
{
    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PatchConstants)};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &range;
    VkResult result = vkCreatePipelineLayout(m_device, &layout, nullptr, &m_layout);
    const VkShaderModule module =
        makeModule(m_device, SpirV::plantSwayComp, sizeof(SpirV::plantSwayComp));
    if (result == VK_SUCCESS && module == VK_NULL_HANDLE)
        result = VK_ERROR_INITIALIZATION_FAILED;
    if (result == VK_SUCCESS)
    {
        VkComputePipelineCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        info.stage.module = module;
        info.stage.pName = "main";
        info.layout = m_layout;
        result = vkCreateComputePipelines(m_device, VK_NULL_HANDLE, 1, &info, nullptr, &m_pipeline);
    }
    if (module != VK_NULL_HANDLE)
        vkDestroyShaderModule(m_device, module, nullptr);
    if (result != VK_SUCCESS)
        error = failed("the swaying plants' compute pipeline", result);
    return result == VK_SUCCESS;
}

bool VulkanPlantRays::makeMoving(VulkanRenderer &renderer, std::string &error)
{
    drop();
    m_device = renderer.device();
    if (makePipeline(error))
        return true;
    drop();
    return false;
}

void VulkanPlantRays::bendMoving(VkCommandBuffer commands, VkDeviceAddress vertices,
                                 VkDeviceAddress quads, VkDeviceAddress corners, uint32_t count,
                                 float seconds) const
{
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipeline);
    dispatchSway(commands, m_layout, {vertices, quads, corners, 0, count, seconds, 1.0f});
    barrier(commands, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kBuild, VK_ACCESS_2_SHADER_READ_BIT);
}

bool VulkanPlantRays::make(VulkanRenderer &renderer, VkDeviceAddress vertices,
                           VkDeviceAddress quads, const std::vector<Patch> &patches,
                           std::string &error)
{
    drop();
    m_renderer = &renderer;
    m_device = renderer.device();
    m_vertices = vertices;
    m_quads = quads;
    uint32_t all = 0, longest = 0;
    for (const Patch &patch : patches)
    {
        if (patch.count == 0)
            continue;
        Chunk chunk;
        chunk.patch = patch;
        m_chunks.push_back(chunk);
        all = (std::max)(all, patch.first + patch.count);
        longest = (std::max)(longest, patch.count);
    }
    if (m_chunks.empty())
        return true;
    std::vector<uint32_t> indices;
    indices.reserve(static_cast<size_t>(longest) * 6);
    for (uint32_t quad = 0; quad < longest; ++quad)
        for (uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
            indices.push_back(quad * 4 + corner);
    bool ok = makePipeline(error) &&
              renderer.makeBuffer(static_cast<VkDeviceSize>(all) * 4 * kCornerBytes,
                                  VulkanRays::kInputUsage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                  VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_corners, m_cornerMemory,
                                  error) &&
              deviceBuffer(renderer, indices.data(), indices.size() * sizeof(uint32_t),
                           VulkanRays::kInputUsage, kBuild, VK_ACCESS_2_SHADER_READ_BIT, m_indices,
                           m_indexMemory, error);
    if (!ok)
    {
        drop();
        return false;
    }
    const auto addressOf = [&](VkBuffer buffer) {
        VkBufferDeviceAddressInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        info.buffer = buffer;
        return vkGetBufferDeviceAddress(m_device, &info);
    };
    for (Chunk &chunk : m_chunks)
        chunk.corners = addressOf(m_corners);
    m_indexAddress = addressOf(m_indices);

    // All the shapes in one buffer (a card allows only so many pieces of
    // memory), 256 bytes apart as Vulkan wants them; room to fit them all in
    // one frame, and to make the largest.
    const VkDeviceSize step = renderer.scratchAlignment();
    VkDeviceSize store = 0, fitting = 0, making = 0;
    std::vector<VkDeviceSize> places, sizes;
    for (Chunk &chunk : m_chunks)
    {
        const VkAccelerationStructureGeometryKHR triangles = geometry(chunk);
        const VkAccelerationStructureBuildGeometryInfoKHR build = shapeBuild(triangles);
        const uint32_t count = chunk.patch.count * 2;
        VkAccelerationStructureBuildSizesInfoKHR size{};
        size.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
        vkGetAccelerationStructureBuildSizesKHR(
            m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &count, &size);
        places.push_back(store);
        sizes.push_back(size.accelerationStructureSize);
        store += upTo(size.accelerationStructureSize, 256);
        chunk.scratch = upTo((std::max)(size.updateScratchSize, VkDeviceSize(1)), step);
        fitting += chunk.patch.sways ? chunk.scratch : 0;
        making = (std::max)(making, size.buildScratchSize);
    }
    const VkDeviceSize scratch = (std::max)(fitting, making);
    ok = renderer.makeBuffer(store,
                             VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                                 VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_store, m_storeMemory, error) &&
         renderer.makeBuffer(
             scratch + step,
             VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_scratch, m_scratchMemory, error);
    for (size_t i = 0; ok && i < m_chunks.size(); ++i)
    {
        VkAccelerationStructureCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
        info.buffer = m_store;
        info.offset = places[i];
        info.size = sizes[i];
        info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        VulkanRays::Shape &shape = m_chunks[i].shape;
        const VkResult result =
            vkCreateAccelerationStructureKHR(m_device, &info, nullptr, &shape.handle);
        if (result != VK_SUCCESS)
        {
            shape.handle = VK_NULL_HANDLE;
            error = failed("vkCreateAccelerationStructureKHR", result);
            ok = false;
            break;
        }
        shape.bytes = sizes[i];
        VkAccelerationStructureDeviceAddressInfoKHR where{};
        where.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
        where.accelerationStructure = shape.handle;
        shape.address = vkGetAccelerationStructureDeviceAddressKHR(m_device, &where);
    }
    if (ok)
    {
        m_scratchAddress = upTo(addressOf(m_scratch), step);
        m_scratchBytes = scratch;
        ok = renderer.runNow(
            [&](VkCommandBuffer commands) {
                vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipeline);
                for (const Chunk &chunk : m_chunks)
                    bend(commands, chunk, 0.0f, 0.0f);
                barrier(commands, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kBuild,
                        VK_ACCESS_2_SHADER_READ_BIT);
                for (const Chunk &chunk : m_chunks) // one after another: one place to scribble
                {
                    const VkAccelerationStructureGeometryKHR triangles = geometry(chunk);
                    VkAccelerationStructureBuildGeometryInfoKHR build = shapeBuild(triangles);
                    build.dstAccelerationStructure = chunk.shape.handle;
                    build.scratchData.deviceAddress = m_scratchAddress;
                    VkAccelerationStructureBuildRangeInfoKHR range{};
                    range.primitiveCount = chunk.patch.count * 2;
                    const VkAccelerationStructureBuildRangeInfoKHR *const ranges = &range;
                    vkCmdBuildAccelerationStructuresKHR(commands, 1, &build, &ranges);
                    barrier(commands, kBuild, kShapeWrite, kBuild | kFragment,
                            kShapeRead | kShapeWrite);
                }
            },
            error);
    }
    if (!ok)
        drop();
    return ok;
}

void VulkanPlantRays::drop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    for (Chunk &chunk : m_chunks)
        letGo(chunk);
    m_chunks.clear();
    for (std::vector<Chunk> &leaving : m_leaving)
    {
        for (Chunk &chunk : leaving)
            letGo(chunk);
        leaving.clear();
    }
    if (m_streaming)
    {
        m_cornerRoom.stop();
        m_shapeRoom.stop();
    }
    m_streaming = m_full = false;
    destroyBuffer(m_device, m_corners, m_cornerMemory);
    destroyBuffer(m_device, m_indices, m_indexMemory);
    destroyBuffer(m_device, m_store, m_storeMemory);
    destroyBuffer(m_device, m_scratch, m_scratchMemory);
    destroyPipeline(m_device, m_pipeline);
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    m_layout = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
    m_bent = 0;
}

//************************************************************************
//
// * ADR 0045: of a world in pieces, those round the camera
//========================================================================
bool VulkanPlantRays::beginStream(VulkanRenderer &renderer, VkDeviceAddress vertices,
                                  VkDeviceAddress quads, VkDeviceAddress indices,
                                  std::string &error)
{
    drop();
    m_renderer = &renderer;
    m_device = renderer.device();
    m_vertices = vertices;
    m_quads = quads;
    m_indexAddress = indices;
    m_streaming = true;
    m_cornerRoom.start(renderer, VulkanRays::kInputUsage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       8u << 20, 16);
    m_shapeRoom.start(renderer, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, 16u << 20,
                      256);
    const VkDeviceSize step = renderer.scratchAlignment();
    if (!makePipeline(error) || !renderer.makeBuffer(kStreamScratch + step,
                                                     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                                         VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                                                     VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_scratch,
                                                     m_scratchMemory, error))
    {
        drop();
        return false;
    }
    VkBufferDeviceAddressInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    info.buffer = m_scratch;
    m_scratchAddress = upTo(vkGetBufferDeviceAddress(m_device, &info), step);
    m_scratchBytes = kStreamScratch;
    return true;
}

void VulkanPlantRays::letGo(Chunk &chunk)
{
    if (chunk.shape.handle != VK_NULL_HANDLE)
        vkDestroyAccelerationStructureKHR(m_device, chunk.shape.handle, nullptr);
    chunk.shape = VulkanRays::Shape();
    if (m_streaming)
    {
        m_cornerRoom.give(chunk.cornerPlace);
        m_shapeRoom.give(chunk.shapePlace);
    }
}

// Room for a patch's corners and its shape; add() makes it.
bool VulkanPlantRays::makePatch(Chunk &chunk, std::string &error)
{
    if (!m_cornerRoom.take(static_cast<VkDeviceSize>(chunk.patch.count) * 4 * kCornerBytes,
                           chunk.cornerPlace, error))
        return false;
    // (plantSway.comp and geometry() count from the table's first quad)
    chunk.corners = m_cornerRoom.address(chunk.cornerPlace) -
                    static_cast<VkDeviceSize>(chunk.patch.first) * 4 * kCornerBytes;
    const VkAccelerationStructureGeometryKHR triangles = geometry(chunk);
    const VkAccelerationStructureBuildGeometryInfoKHR build = shapeBuild(triangles);
    const uint32_t count = chunk.patch.count * 2;
    VkAccelerationStructureBuildSizesInfoKHR size{};
    size.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    vkGetAccelerationStructureBuildSizesKHR(
        m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &count, &size);
    const VkDeviceSize step = m_renderer->scratchAlignment();
    chunk.scratch = upTo((std::max)(size.updateScratchSize, VkDeviceSize(1)), step);
    chunk.making = upTo((std::max)(size.buildScratchSize, VkDeviceSize(1)), step);
    if ((std::max)(chunk.scratch, chunk.making) > m_scratchBytes)
    {
        error = "too many plants in one piece for the rays";
        return false;
    }
    if (!m_shapeRoom.take(size.accelerationStructureSize, chunk.shapePlace, error))
        return false;
    VkAccelerationStructureCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
    info.buffer = m_shapeRoom.buffer(chunk.shapePlace);
    info.offset = chunk.shapePlace.at;
    info.size = size.accelerationStructureSize;
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    const VkResult result =
        vkCreateAccelerationStructureKHR(m_device, &info, nullptr, &chunk.shape.handle);
    if (result != VK_SUCCESS)
    {
        chunk.shape.handle = VK_NULL_HANDLE;
        error = failed("vkCreateAccelerationStructureKHR", result);
        return false;
    }
    chunk.shape.bytes = info.size;
    VkAccelerationStructureDeviceAddressInfoKHR where{};
    where.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
    where.accelerationStructure = chunk.shape.handle;
    chunk.shape.address = vkGetAccelerationStructureDeviceAddressKHR(m_device, &where);
    return true;
}

void VulkanPlantRays::follow(const std::vector<Piece> &pieces, const float eye[3])
{
    // what was let go of as many frames ago as can be in flight
    m_now = (m_now + 1) % kTicks;
    for (Chunk &chunk : m_leaving[m_now])
        letGo(chunk);
    m_leaving[m_now].clear();
    const auto there = [&](const Chunk &chunk) {
        return awayFrom(chunk.patch, eye) < kLeft * kLeft &&
               std::any_of(
                   pieces.begin(), pieces.end(),
                   [&](const Piece &piece) {
                       return piece.number == chunk.number && piece.stamp == chunk.stamp;
                   });
    };
    for (size_t i = 0; i < m_chunks.size();)
        if (there(m_chunks[i]))
            ++i;
        else
        {
            m_leaving[m_now].push_back(m_chunks[i]);
            m_chunks[i] = m_chunks.back();
            m_chunks.pop_back();
        }
    if (m_full)
        return; // (no room on the card for more: these do)
    std::vector<std::pair<float, const Piece *>> close;
    for (const Piece &piece : pieces)
    {
        const float away = awayFrom(piece.patch, eye);
        if (piece.patch.count > 0 && away < kMade * kMade &&
            std::none_of(
                m_chunks.begin(), m_chunks.end(),
                [&](const Chunk &chunk) { return chunk.number == piece.number; }))
            close.push_back({away, &piece});
    }
    std::sort(close.begin(), close.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    for (size_t i = 0; i < close.size() && i < static_cast<size_t>(kMadeAtOnce); ++i)
    {
        Chunk chunk;
        chunk.number = close[i].second->number;
        chunk.stamp = close[i].second->stamp;
        chunk.patch = close[i].second->patch;
        std::string why;
        if (!makePatch(chunk, why))
        {
            letGo(chunk); // (nothing was told to use it yet)
            m_full = true;
            return;
        }
        m_chunks.push_back(chunk);
    }
}

void VulkanPlantRays::bend(VkCommandBuffer commands, const Chunk &chunk, float seconds,
                           float amount) const
{
    dispatchSway(commands, m_layout,
                 {m_vertices, m_quads, chunk.corners, chunk.patch.first, chunk.patch.count, seconds,
                  amount});
}

void VulkanPlantRays::add(VulkanRays &rays, VkCommandBuffer commands, const float eye[3],
                          float seconds, VulkanRays::Object object)
{
    m_bent = 0;
    std::vector<Chunk *> round;
    for (Chunk &chunk : m_chunks)
    {
        // (time standing still: as they are)
        if (chunk.making > 0 || (chunk.patch.sways && chunk.seconds != seconds &&
                                 awayFrom(chunk.patch, eye) < kNear * kNear))
            round.push_back(&chunk);
        object.quads =
            m_quads + static_cast<VkDeviceSize>(chunk.patch.first) * 2 * sizeof(uint32_t);
        object.cutoutQuad = 0; // (all of them have holes: counted from its own first)
        rays.add(chunk.shape, VulkanRays::kPlants, object);
    }
    if (round.empty())
        return;
    // One set of shapes, not one for each frame in flight: the frame before
    // has to be done tracing them. (It is, but for the end of its last pass.)
    const auto settled = [&] {
        barrier(commands, kBuild | kFragment | kCompute, kShapeWrite, kBuild | kCompute,
                kShapeRead | kShapeWrite | VK_ACCESS_2_SHADER_READ_BIT |
                    VK_ACCESS_2_SHADER_WRITE_BIT);
    };
    settled();
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipeline);
    for (Chunk *chunk : round)
    {
        bend(commands, *chunk, seconds, 1.0f);
        chunk->seconds = seconds;
    }
    barrier(commands, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kBuild, VK_ACCESS_2_SHADER_READ_BIT);

    const size_t count = round.size();
    std::vector<VkAccelerationStructureGeometryKHR> geometries(count);
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> builds(count);
    std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(count);
    std::vector<const VkAccelerationStructureBuildRangeInfoKHR *> each(count);
    VkDeviceSize scratch = 0;
    size_t from = 0;
    const auto flush = [&](size_t to) {
        vkCmdBuildAccelerationStructuresKHR(commands, static_cast<uint32_t>(to - from),
                                            builds.data() + from, each.data() + from);
        from = to;
        scratch = 0;
    };
    for (size_t i = 0; i < count; ++i)
    {
        Chunk &chunk = *round[i];
        const bool made = chunk.making == 0;
        const VkDeviceSize wants = made ? chunk.scratch : chunk.making;
        if (scratch + wants > m_scratchBytes)
        {
            flush(i);
            settled(); // (the same place to scribble again)
        }
        geometries[i] = geometry(chunk);
        builds[i] = shapeBuild(geometries[i]);
        if (made)
        {
            builds[i].mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
            builds[i].srcAccelerationStructure = chunk.shape.handle;
        }
        builds[i].dstAccelerationStructure = chunk.shape.handle;
        builds[i].scratchData.deviceAddress = m_scratchAddress + scratch;
        scratch += wants;
        ranges[i].primitiveCount = chunk.patch.count * 2;
        each[i] = &ranges[i];
        chunk.making = 0;
    }
    flush(count);
    barrier(commands, kBuild, kShapeWrite, kBuild | kFragment | kCompute, kShapeRead);
    m_bent = static_cast<int>(count);
}
