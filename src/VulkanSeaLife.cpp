/************************************************************************
     File:        VulkanSeaLife.cpp

     Comment:     See VulkanSeaLife.h. start() makes the objects in the
                  order each needs the ones before; stop() lets them go in
                  the opposite order.

*************************************************************************/
#include "VulkanSeaLife.h"

#include "shaders/SpirV.h"

#include <cstddef>
#include <cstring>

using namespace VulkanResources;

static_assert(sizeof(VulkanSeaLife::Instance) == 100, "seaLife.vert reads 100-byte instances");

namespace
{
// A corner of the cube, 0 or 1 on each axis (which of the box's lo and hi),
// and its face's normal.
struct CubeVertex
{
    float corner[3];
    float normal[3];
};

// The six faces in OceanWorld's fishBox() order and winding, 4 corners each.
const CubeVertex kCube[24] = {
    {{0, 0, 1}, {0, 0, 1}},  {{1, 0, 1}, {0, 0, 1}},  {{1, 1, 1}, {0, 0, 1}},
    {{0, 1, 1}, {0, 0, 1}},  {{1, 0, 0}, {0, 0, -1}}, {{0, 0, 0}, {0, 0, -1}},
    {{0, 1, 0}, {0, 0, -1}}, {{1, 1, 0}, {0, 0, -1}}, {{0, 1, 0}, {0, 1, 0}},
    {{0, 1, 1}, {0, 1, 0}},  {{1, 1, 1}, {0, 1, 0}},  {{1, 1, 0}, {0, 1, 0}},
    {{0, 0, 0}, {0, -1, 0}}, {{1, 0, 0}, {0, -1, 0}}, {{1, 0, 1}, {0, -1, 0}},
    {{0, 0, 1}, {0, -1, 0}}, {{1, 0, 0}, {1, 0, 0}},  {{1, 1, 0}, {1, 0, 0}},
    {{1, 1, 1}, {1, 0, 0}},  {{1, 0, 1}, {1, 0, 0}},  {{0, 0, 1}, {-1, 0, 0}},
    {{0, 1, 1}, {-1, 0, 0}}, {{0, 1, 0}, {-1, 0, 0}}, {{0, 0, 0}, {-1, 0, 0}}};
const uint32_t kCubeIndices = 36; // 6 quads, 2 triangles each
} // namespace

VulkanSeaLife::~VulkanSeaLife()
{
    stop();
}

VulkanSeaLife::Instance VulkanSeaLife::instance(const OceanWorld::Box &box)
{
    Instance i;
    std::memcpy(i.model, box.model, sizeof(i.model));
    for (int k = 0; k < 3; ++k)
    {
        i.lo[k] = box.lo[k];
        i.hi[k] = box.hi[k];
        i.colour[k] = box.colour[k];
    }
    i.lo[3] = box.glow;
    i.hi[3] = 0.0f;
    i.colour[3] = 255; // glColor3ub's alpha
    return i;
}

bool VulkanSeaLife::start(VulkanRenderer &renderer, VulkanSun &sun, std::string &error)
{
    stop();
    if (renderer.device() == VK_NULL_HANDLE || sun.layout() == VK_NULL_HANDLE)
    {
        error = "VulkanSeaLife::start: the renderer or the sun has not started";
        return false;
    }
    m_renderer = &renderer;
    m_device = renderer.device();
    m_sun = &sun;
    m_error.clear();
    if (!makeTexture(error) || !makeLayouts(error) || !makeCube(error))
    {
        stop();
        return false;
    }
    // room for every box from the start; more only if a later layout adds some
    OceanWorld::seaLife(0.0f, m_boxes);
    for (int frame = 0; frame < VulkanRenderer::kMaxFramesInFlight; ++frame)
        if (!makeInstances(frame, m_boxes.size() + 64, error))
        {
            stop();
            return false;
        }
    return true;
}

//************************************************************************
//
// * A white picture: the boxes have none (OpenGL's white texture)
//========================================================================
bool VulkanSeaLife::makeTexture(std::string &error)
{
    std::vector<Picture> pictures(1);
    pictures[0].width = pictures[0].height = 1;
    pictures[0].levels = {{255, 255, 255, 255}};
    std::vector<Image> images;
    const bool uploaded = uploadImages(*m_renderer, pictures, images, error);
    if (!images.empty())
        m_white = images[0];
    if (!uploaded)
        return false;
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = info.minFilter = VK_FILTER_NEAREST;
    info.addressModeU = info.addressModeV = info.addressModeW =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    const VkResult result = vkCreateSampler(m_device, &info, nullptr, &m_sampler);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateSampler", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * Descriptor sets, as VulkanRide's: the camera (set 0), the picture
//   (set 1), the sun's (set 2)
//========================================================================
bool VulkanSeaLife::makeLayouts(std::string &error)
{
    VkDescriptorSetLayoutBinding frame{};
    frame.binding = 0;
    frame.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    frame.descriptorCount = 1;
    frame.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    VkDescriptorSetLayoutBinding texture{};
    texture.binding = 0;
    texture.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    texture.descriptorCount = 1;
    texture.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = 1;
    layout.pBindings = &frame;
    VkResult result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_frameLayout);
    layout.pBindings = &texture;
    if (result == VK_SUCCESS)
        result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_textureLayout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorSetLayout", result);
        return false;
    }

    const uint32_t frames = VulkanRenderer::kMaxFramesInFlight * VulkanSun::kPasses;
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frames},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames + 1;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_descriptorPool);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorPool", result);
        return false;
    }

    // One uniform buffer for each frame in flight and pass, kept mapped.
    for (int i = 0; i < VulkanRenderer::kMaxFramesInFlight * VulkanSun::kPasses; ++i)
    {
        FrameBuffer &buffer = m_frames[i / VulkanSun::kPasses][i % VulkanSun::kPasses];
        if (!m_renderer->makeBuffer(sizeof(FrameData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                    buffer.buffer, buffer.memory, error))
            return false;
        result = vkMapMemory(m_device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped);
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_descriptorPool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &m_frameLayout;
        if (result == VK_SUCCESS)
            result = vkAllocateDescriptorSets(m_device, &allocate, &buffer.set);
        if (result != VK_SUCCESS)
        {
            error = failed("vkMapMemory / vkAllocateDescriptorSets", result);
            return false;
        }
        VkDescriptorBufferInfo info{buffer.buffer, 0, sizeof(FrameData)};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = buffer.set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &info;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }

    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = m_descriptorPool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &m_textureLayout;
    result = vkAllocateDescriptorSets(m_device, &allocate, &m_whiteSet);
    if (result != VK_SUCCESS)
    {
        error = failed("vkAllocateDescriptorSets", result);
        return false;
    }
    VkDescriptorImageInfo image{};
    image.sampler = m_sampler;
    image.imageView = m_white.view;
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_whiteSet;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);

    const VkDescriptorSetLayout sets[] = {m_frameLayout, m_textureLayout, m_sun->layout()};
    VkPipelineLayoutCreateInfo pipelineLayout{};
    pipelineLayout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayout.setLayoutCount = 3;
    pipelineLayout.pSetLayouts = sets;
    result = vkCreatePipelineLayout(m_device, &pipelineLayout, nullptr, &m_layout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreatePipelineLayout", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * The cube, once: 24 corners and 36 indices on the card
//========================================================================
bool VulkanSeaLife::makeCube(std::string &error)
{
    uint32_t indices[kCubeIndices];
    for (uint32_t quad = 0; quad < 6; ++quad)
    {
        const uint32_t corners[6] = {0, 1, 2, 0, 2, 3}; // as OpenGL splits GL_QUADS
        for (uint32_t k = 0; k < 6; ++k)
            indices[quad * 6 + k] = quad * 4 + corners[k];
    }
    return deviceBuffer(*m_renderer, kCube, sizeof(kCube), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                        VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
                        VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, m_cubeVertices, m_cubeVertexMemory,
                        error) &&
           deviceBuffer(*m_renderer, indices, sizeof(indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                        VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT,
                        m_cubeIndices, m_cubeIndexMemory, error);
}

// A frame in flight's boxes: the processor writes them, the card reads
// them straight from there (host visible), as the interface's vertices.
bool VulkanSeaLife::makeInstances(int frame, size_t boxes, std::string &error)
{
    InstanceBuffer &buffer = m_instances[frame];
    destroyBuffer(m_device, buffer.buffer, buffer.memory);
    buffer = InstanceBuffer();
    if (!m_renderer->makeBuffer(
            static_cast<VkDeviceSize>(boxes * sizeof(Instance)), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            buffer.buffer, buffer.memory, error))
        return false;
    const VkResult result =
        vkMapMemory(m_device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped);
    if (result != VK_SUCCESS)
    {
        error = failed("vkMapMemory", result);
        destroyBuffer(m_device, buffer.buffer, buffer.memory);
        return false;
    }
    buffer.capacity = boxes;
    return true;
}

//************************************************************************
//
// * The pipeline: two vertex buffers, the cube's and the boxes'
//========================================================================
bool VulkanSeaLife::makePipeline(VkFormat colorFormat, VkFormat depthFormat, std::string &error)
{
    m_pipelineFormat = colorFormat;
    PipelineSetup setup;
    // binding 0: the cube, a step for each vertex
    setup.binding = {0, sizeof(CubeVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    // binding 1: the boxes, a step for each instance
    setup.instances = {1, sizeof(Instance), VK_VERTEX_INPUT_RATE_INSTANCE};
    const uint32_t model = static_cast<uint32_t>(offsetof(Instance, model));
    setup.attributes = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(CubeVertex, corner))},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(CubeVertex, normal))},
        // a mat4 takes four locations, one column each
        {2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model},
        {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model + 16},
        {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model + 32},
        {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model + 48},
        {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(Instance, lo))},
        {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(Instance, hi))},
        {8, 1, VK_FORMAT_R8G8B8A8_UNORM, static_cast<uint32_t>(offsetof(Instance, colour))}};
    setup.vertexCode = SpirV::seaLifeVert;
    setup.vertexBytes = sizeof(SpirV::seaLifeVert);
    setup.fragmentCode = SpirV::sunFrag;
    setup.fragmentBytes = sizeof(SpirV::sunFrag);
    setup.layout = m_layout;
    setup.colorFormat = colorFormat;
    setup.depthFormat = depthFormat;
    // (step 10d: the sea's materials' picture too, sun.frag's second output)
    setup.secondFormat = VulkanSea::kMaterialFormat;
    return VulkanResources::makePipeline(m_device, setup, m_pipeline, error);
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanSeaLife::set(float seconds)
{
    m_seconds = seconds;
}

int VulkanSeaLife::recordScene(VkCommandBuffer commands, int frame,
                               const VulkanSea::ScenePass &pass)
{
    if (pass.first)
        m_boxesDrawn = 0;
    if (m_layout == VK_NULL_HANDLE || !m_sun->on())
        return 0;
    if (pass.colorFormat != m_pipelineFormat)
    {
        if (m_pipeline != VK_NULL_HANDLE)
            m_renderer->waitIdle();
        destroyPipeline(m_device, m_pipeline);
        m_error.clear();
        if (!makePipeline(pass.colorFormat, pass.depthFormat, m_error))
            m_error = "VulkanSeaLife: " + m_error; // error() says why nothing is drawn
    }
    if (m_pipeline == VK_NULL_HANDLE)
        return 0;

    // The frame's first picture: where everything is now, into this frame
    // in flight's buffer (its fence was waited for: the card is done with
    // what it held). Its other pictures draw the same boxes.
    InstanceBuffer &boxes = m_instances[frame];
    if (pass.first)
    {
        OceanWorld::seaLife(m_seconds, m_boxes);
        if (m_boxes.size() > boxes.capacity && !makeInstances(frame, m_boxes.size() * 2, m_error))
            return 0;
        Instance *out = static_cast<Instance *>(boxes.mapped);
        for (size_t i = 0; i < m_boxes.size(); ++i)
            out[i] = instance(m_boxes[i]);
        boxes.count = static_cast<uint32_t>(m_boxes.size());
    }
    if (boxes.count == 0 || boxes.buffer == VK_NULL_HANDLE)
        return 0;

    FrameData data = {};
    std::memcpy(data.viewProjection, pass.clip, sizeof(data.viewProjection));
    std::memcpy(m_frames[frame][pass.pass].mapped, &data, sizeof(data));

    // (F3, step 10j: OpenGL draws the sea life in drawUnderwater, Ocean)
    const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Ocean);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(pass.extent.width), static_cast<float>(pass.extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, pass.extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    const VkDescriptorSet sets[] = {m_frames[frame][pass.pass].set, m_whiteSet,
                                    m_sun->set(frame, pass.pass)};
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 3, sets, 0,
                            nullptr);
    const VkBuffer buffers[] = {m_cubeVertices, boxes.buffer};
    const VkDeviceSize offsets[] = {0, 0};
    vkCmdBindVertexBuffers(commands, 0, 2, buffers, offsets);
    vkCmdBindIndexBuffer(commands, m_cubeIndices, 0, VK_INDEX_TYPE_UINT32);
    // the cube's 36 indices, once for every box
    vkCmdDrawIndexed(commands, kCubeIndices, boxes.count, 0, 0, 0);
    m_boxesDrawn = static_cast<int>(boxes.count);
    return 1;
}

void VulkanSeaLife::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    destroyPipeline(m_device, m_pipeline);
    destroyBuffer(m_device, m_cubeVertices, m_cubeVertexMemory);
    destroyBuffer(m_device, m_cubeIndices, m_cubeIndexMemory);
    for (InstanceBuffer &buffer : m_instances)
    {
        destroyBuffer(m_device, buffer.buffer, buffer.memory);
        buffer = InstanceBuffer();
    }
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    for (int i = 0; i < VulkanRenderer::kMaxFramesInFlight * VulkanSun::kPasses; ++i)
    {
        FrameBuffer &buffer = m_frames[i / VulkanSun::kPasses][i % VulkanSun::kPasses];
        destroyBuffer(m_device, buffer.buffer, buffer.memory);
        buffer = FrameBuffer();
    }
    if (m_descriptorPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr); // and its sets
    if (m_textureLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_textureLayout, nullptr);
    if (m_frameLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_frameLayout, nullptr);
    if (m_sampler != VK_NULL_HANDLE)
        vkDestroySampler(m_device, m_sampler, nullptr);
    destroyImage(m_device, m_white);
    m_layout = VK_NULL_HANDLE;
    m_descriptorPool = VK_NULL_HANDLE;
    m_whiteSet = VK_NULL_HANDLE;
    m_textureLayout = m_frameLayout = VK_NULL_HANDLE;
    m_sampler = VK_NULL_HANDLE;
    m_pipelineFormat = VK_FORMAT_UNDEFINED;
    m_boxesDrawn = 0;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
    m_sun = nullptr;
}
