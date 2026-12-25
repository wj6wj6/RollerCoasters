/************************************************************************
     File:        VulkanSeaLife.cpp

     Comment:     See VulkanSeaLife.h. start() makes the objects in the
                  order each needs the ones before; stop() lets them go in
                  the opposite order.

*************************************************************************/
#include "VulkanSeaLife.h"

#include "PerfStats.h"
#include "shaders/SpirV.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

using namespace VulkanResources;

static_assert(sizeof(VulkanSeaLife::Instance) == 132, "seaLife.vert reads 132-byte instances");

namespace
{
// The cube's corners are SeaCreatures::kCube: 0 or 1 on each axis (which of
// the box's lo and hi), the face's normal and the corner's place in the
// box's net, the six faces in the order and winding OpenGL draws them.
using CubeVertex = SeaCreatures::Corner;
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
    std::memcpy(i.netU, box.netU, sizeof(i.netU));
    std::memcpy(i.netV, box.netV, sizeof(i.netV));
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
    // a set for every picture a creature may wear, each the white one
    // until setPictures()
    m_pictureSets.assign(OceanWorld::lifePictures(nullptr).size() + OceanWorld::builtInLifePictures,
                         VK_NULL_HANDLE);
    m_pictures.clear();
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
    const uint32_t pictures = 1 + static_cast<uint32_t>(m_pictureSets.size()); // and the white
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frames},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, pictures}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames + pictures;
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

    // the white picture's set, then one for each picture a creature wears
    std::vector<VkDescriptorSetLayout> textureLayouts(pictures, m_textureLayout);
    std::vector<VkDescriptorSet> textureSets(pictures, VK_NULL_HANDLE);
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = m_descriptorPool;
    allocate.descriptorSetCount = pictures;
    allocate.pSetLayouts = textureLayouts.data();
    result = vkAllocateDescriptorSets(m_device, &allocate, textureSets.data());
    if (result != VK_SUCCESS)
    {
        error = failed("vkAllocateDescriptorSets", result);
        return false;
    }
    m_whiteSet = textureSets[0];
    std::copy(textureSets.begin() + 1, textureSets.end(), m_pictureSets.begin());
    for (VkDescriptorSet set : textureSets)
        pointSet(set, m_white.view);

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

// A picture's set (set 1) to read `view`.
void VulkanSeaLife::pointSet(VkDescriptorSet set, VkImageView view)
{
    VkDescriptorImageInfo image{};
    image.sampler = m_sampler;
    image.imageView = view;
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
}

//************************************************************************
//
// * The texture pack's pictures of the creatures: each its own image
//   (nearest texel, no mip levels, as OpenGL's), its set pointed at it
//========================================================================
bool VulkanSeaLife::setPictures(const std::vector<SeaCreatures::Picture> &pictures,
                                std::string &error)
{
    if (m_device == VK_NULL_HANDLE)
    {
        error = "VulkanSeaLife::setPictures: not started";
        return false;
    }
    m_renderer->waitIdle(); // the sets and images may be in use
    m_placed = false;       // (a creature with a picture has other boxes)
    for (size_t i = 0; i < m_pictureSets.size(); ++i)
        pointSet(m_pictureSets[i], m_white.view);
    for (Image &image : m_pictureImages)
        destroyImage(m_device, image);
    m_pictureImages.clear();
    m_pictures.assign(m_pictureSets.size(), SeaCreatures::Picture());

    std::vector<Picture> upload;
    std::vector<size_t> which; // the picture each upload is
    for (size_t i = 0; i < pictures.size() && i < m_pictureSets.size(); ++i)
    {
        const SeaCreatures::Picture &picture = pictures[i];
        if (picture.width <= 0 || picture.height <= 0 ||
            picture.rgba.size() <
                static_cast<size_t>(picture.width) * static_cast<size_t>(picture.height) * 4)
            continue; // (a picture short of its pixels stays plain)
        Picture p;
        p.width = static_cast<uint32_t>(picture.width);
        p.height = static_cast<uint32_t>(picture.height);
        p.levels = {picture.rgba};
        upload.push_back(std::move(p));
        which.push_back(i);
    }
    if (upload.empty())
        return true;
    if (!uploadImages(*m_renderer, upload, m_pictureImages, error))
    {
        for (Image &image : m_pictureImages)
            destroyImage(m_device, image);
        m_pictureImages.clear();
        return false; // the creatures stay plain
    }
    for (size_t k = 0; k < which.size(); ++k)
    {
        // seaLife() needs only the size; the pixels are on the card
        m_pictures[which[k]].width = pictures[which[k]].width;
        m_pictures[which[k]].height = pictures[which[k]].height;
        pointSet(m_pictureSets[which[k]], m_pictureImages[k].view);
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
    return deviceBuffer(*m_renderer, SeaCreatures::kCube, sizeof(SeaCreatures::kCube),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                        VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT |
                            VulkanRays::inputStages(*m_renderer),
                        VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT |
                            VulkanRays::inputAccess(*m_renderer),
                        m_cubeVertices, m_cubeVertexMemory, error) &&
           deviceBuffer(*m_renderer, indices, sizeof(indices),
                        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VulkanRays::inputUsage(*m_renderer),
                        VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT | VulkanRays::inputStages(*m_renderer),
                        VK_ACCESS_2_INDEX_READ_BIT | VulkanRays::inputAccess(*m_renderer),
                        m_cubeIndices, m_cubeIndexMemory, error);
}

//************************************************************************
//
// * ADR 0037: the boxes for rays
//========================================================================
bool VulkanSeaLife::makeRays(VulkanRays &rays, std::string &error)
{
    if (m_cubeShape.made() || m_cubeVertices == VK_NULL_HANDLE)
        return true;
    m_rays = &rays;
    VulkanRays::Triangles cube;
    static_assert(offsetof(CubeVertex, corner) == 0, "a shape's vertices start with the position");
    cube.vertices = rays.addressOf(m_cubeVertices);
    cube.stride = sizeof(CubeVertex);
    cube.vertexCount = 24;
    cube.indices = rays.addressOf(m_cubeIndices);
    cube.triangles = kCubeIndices / 3;
    return rays.make({cube}, m_cubeShape, error);
}

void VulkanSeaLife::cubeMatrix(const OceanWorld::Box &box, float model[16])
{
    std::memcpy(model, box.model, 16 * sizeof(float));
    for (int row = 0; row < 3; ++row)
        for (int axis = 0; axis < 3; ++axis)
        {
            model[12 + row] += box.model[axis * 4 + row] * box.lo[axis];
            // (a flat fin a hair thick: a matrix that flattens has no inverse)
            const float size = box.hi[axis] - box.lo[axis];
            model[axis * 4 + row] *= std::fabs(size) < 1e-3f ? 1e-3f : size;
        }
}

void VulkanSeaLife::addRays(VulkanRays &rays, VkCommandBuffer, int)
{
    if (!m_cubeShape.made())
        return;
    placeBoxes();
    for (const OceanWorld::Box &box : m_boxes)
    {
        if (!OceanWorld::castsShadow(box))
            continue;
        float model[16];
        cubeMatrix(box, model);
        rays.add(m_cubeShape, model, VulkanRays::kSeaLife, VulkanRays::Object());
    }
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
        {9, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(CubeVertex, du))},
        {10, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(CubeVertex, dv))},
        // a mat4 takes four locations, one column each
        {2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model},
        {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model + 16},
        {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model + 32},
        {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, model + 48},
        {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(Instance, lo))},
        {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(Instance, hi))},
        {8, 1, VK_FORMAT_R8G8B8A8_UNORM, static_cast<uint32_t>(offsetof(Instance, colour))},
        {11, 1, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(Instance, netU))},
        {12, 1, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(Instance, netV))}};
    setup.vertexCode = SpirV::seaLifeVert;
    setup.vertexBytes = sizeof(SpirV::seaLifeVert);
    m_pipelineRays = m_sun->raysOn(); // (ADR 0037: the shadows on them traced)
    const VulkanSun::Shader light = VulkanSun::lightShader(false, false, m_pipelineRays);
    setup.fragmentCode = light.code;
    setup.fragmentBytes = light.bytes;
    setup.layout = m_layout;
    setup.colorFormat = colorFormat;
    setup.depthFormat = depthFormat;
    // (step 10d: the sea's materials' picture too, sun.frag's second output)
    setup.secondFormat = VulkanSea::kMaterialFormat;
    // Every face drawn, the creatures in their pictures too, as OpenGL
    // draws them: a fin shows its picture from either side, as in the game
    // (OceanWorld::drawSeaLife).
    return VulkanResources::makePipeline(m_device, setup, m_pipeline, error);
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanSeaLife::set(float seconds, float show)
{
    m_show = show;
    m_seconds = seconds;
    m_placed = false;
}

void VulkanSeaLife::placeBoxes()
{
    if (!m_placed)
        OceanWorld::seaLife(m_seconds, m_boxes, &m_pictures, m_show);
    m_placed = true;
}

void VulkanSeaLife::readyScene(VkFormat colorFormat, VkFormat depthFormat)
{
    if (m_layout == VK_NULL_HANDLE || !m_sun->on() ||
        (colorFormat == m_pipelineFormat && m_sun->raysOn() == m_pipelineRays))
        return;
    if (m_pipeline != VK_NULL_HANDLE)
        m_renderer->waitIdle();
    destroyPipeline(m_device, m_pipeline);
    m_error.clear();
    if (!makePipeline(colorFormat, depthFormat, m_error))
        m_error = "VulkanSeaLife: " + m_error; // error() says why nothing is drawn
}

int VulkanSeaLife::recordScene(VkCommandBuffer commands, int frame,
                               const VulkanSea::ScenePass &pass)
{
    if (pass.first)
        m_boxesDrawn = m_draws = 0;
    if (m_layout == VK_NULL_HANDLE || !m_sun->on())
        return 0;
    readyScene(pass.colorFormat, pass.depthFormat);
    if (m_pipeline == VK_NULL_HANDLE)
        return 0;

    // The frame's first picture: where everything is now, into this frame
    // in flight's buffer (its fence was waited for: the card is done with
    // what it held), and where each picture's boxes begin in it (seaLife()
    // puts them together). Its other pictures draw the same boxes.
    InstanceBuffer &boxes = m_instances[frame];
    if (pass.first)
    {
        // (the processor's part counted as OpenGL's, under Ocean; the
        // card's time is the TimeScope's below)
        const PerfScope cpu(PerfStage::Ocean);
        placeBoxes();
        boxes.count = 0;
        boxes.runs.clear();
        if (m_boxes.size() > boxes.capacity && !makeInstances(frame, m_boxes.size() * 2, m_error))
            return 0;
        Instance *out = static_cast<Instance *>(boxes.mapped);
        for (size_t i = 0; i < m_boxes.size(); ++i)
        {
            out[i] = instance(m_boxes[i]);
            const int picture = m_boxes[i].picture;
            if (boxes.runs.empty() || boxes.runs.back().picture != picture)
                boxes.runs.push_back({picture, static_cast<uint32_t>(i), 0});
            ++boxes.runs.back().count;
        }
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
    // the cube's 36 indices, once for every box of a picture
    int draws = 0;
    VkDescriptorSet bound = m_whiteSet;
    for (const Run &run : boxes.runs)
    {
        const VkDescriptorSet set =
            run.picture >= 0 && static_cast<size_t>(run.picture) < m_pictureSets.size()
                ? m_pictureSets[static_cast<size_t>(run.picture)]
                : m_whiteSet;
        if (set != bound)
        {
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 1, &set,
                                    0, nullptr);
            bound = set;
        }
        vkCmdDrawIndexed(commands, kCubeIndices, run.count, 0, 0, run.first);
        ++draws;
    }
    m_boxesDrawn = static_cast<int>(boxes.count);
    m_draws = draws;
    return draws;
}

void VulkanSeaLife::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    destroyPipeline(m_device, m_pipeline);
    if (m_rays)
        m_rays->drop(m_cubeShape);
    m_rays = nullptr;
    m_placed = false;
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
    for (Image &image : m_pictureImages)
        destroyImage(m_device, image);
    m_pictureImages.clear();
    m_pictureSets.clear();
    m_pictures.clear();
    m_layout = VK_NULL_HANDLE;
    m_descriptorPool = VK_NULL_HANDLE;
    m_whiteSet = VK_NULL_HANDLE;
    m_textureLayout = m_frameLayout = VK_NULL_HANDLE;
    m_sampler = VK_NULL_HANDLE;
    m_pipelineFormat = VK_FORMAT_UNDEFINED;
    m_boxesDrawn = m_draws = 0;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
    m_sun = nullptr;
}
