/************************************************************************
     File:        VulkanRide.cpp

     Comment:     See VulkanRide.h. start() makes the objects in the order
                  each needs the ones before; stop() lets them go in the
                  opposite order.

*************************************************************************/
#include "VulkanRide.h"

#include "PixelArt.h"
#include "shaders/SpirV.h"

#include <cstddef>
#include <cstring>

using namespace VulkanResources;

// One vertex layout for both: position, normal, texture coordinates.
static_assert(sizeof(TrackVertex) == 32 && sizeof(TrainModel::Vertex) == 32,
              "models.vert reads 32-byte vertices");
static_assert(offsetof(TrackVertex, normal) == offsetof(TrainModel::Vertex, normal) &&
                  offsetof(TrackVertex, texCoord) == offsetof(TrainModel::Vertex, texCoord),
              "the track's and the train's vertices are laid out alike");

VulkanRide::~VulkanRide()
{
    stop();
}

bool VulkanRide::start(VulkanRenderer &renderer, std::string &error)
{
    stop();
    if (renderer.device() == VK_NULL_HANDLE)
    {
        error = "VulkanRide::start: the renderer has not started";
        return false; // and nothing kept: setTrack() still refuses
    }
    m_renderer = &renderer;
    m_device = renderer.device();
    // A window that starts minimised has no swapchain yet, so no format:
    // record() makes the pipeline once there is one (as VulkanTerrain).
    const VkFormat format = renderer.colorFormat();
    if (!makeTextures(error) || !makeLayouts(error) ||
        (format != VK_FORMAT_UNDEFINED && !makePipeline(format, error)) || !makeTrain(error))
    {
        stop(); // nothing half made left behind
        return false;
    }
    return true;
}

//************************************************************************
//
// * The pictures: white, the track's two, the train's
//========================================================================
bool VulkanRide::makeTextures(std::string &error)
{
    std::vector<Picture> pictures(kTrainPictures);
    pictures[kWhite].width = pictures[kWhite].height = 1;
    pictures[kWhite].levels = {{255, 255, 255, 255}};
    // TrackRenderer's: square, with PixelArt::mipmaps' levels (the same box
    // filter its own upload uses)
    const std::vector<unsigned char> wood = trackWoodPixels(), iron = trackIronPixels();
    for (int k : {kWood, kIron})
    {
        Picture &picture = pictures[static_cast<size_t>(k)];
        picture.levels = PixelArt::mipmaps(k == kWood ? wood : iron);
        picture.width = picture.height = static_cast<uint32_t>(PixelArt::sizeOf(picture.levels[0]));
    }
    // TrainModel's: one level each (GL_TEXTURE_MAX_LEVEL 0), any shape
    for (const TrainModel::Picture &p : TrainModel::pictures())
    {
        Picture picture;
        picture.width = static_cast<uint32_t>(p.width);
        picture.height = static_cast<uint32_t>(p.height);
        picture.levels = {p.rgba};
        pictures.push_back(std::move(picture));
    }
    std::vector<Image> images;
    const bool uploaded = uploadImages(*m_renderer, pictures, images, error);
    m_textures.resize(images.size());
    for (size_t t = 0; t < images.size(); ++t)
        m_textures[t].image = images[t];
    if (!uploaded)
        return false;

    // TrackRenderer: nearest up close, nearest within a level but blended
    // between two levels far away, wrapping. TrainModel: nearest, one
    // level, clamped to the edge.
    for (VkSampler *sampler : {&m_repeat, &m_clamp})
    {
        const bool repeat = sampler == &m_repeat;
        VkSamplerCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = VK_FILTER_NEAREST;
        info.minFilter = VK_FILTER_NEAREST;
        info.mipmapMode = repeat ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        const VkSamplerAddressMode mode =
            repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeU = info.addressModeV = info.addressModeW = mode;
        info.maxLod = repeat ? VK_LOD_CLAMP_NONE : 0.0f;
        const VkResult result = vkCreateSampler(m_device, &info, nullptr, sampler);
        if (result != VK_SUCCESS)
        {
            error = failed("vkCreateSampler", result);
            return false;
        }
    }
    return true;
}

//************************************************************************
//
// * Descriptor sets (as VulkanTerrain's) and the push constants
//========================================================================
bool VulkanRide::makeLayouts(std::string &error)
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

    const uint32_t textures = static_cast<uint32_t>(m_textures.size());
    const uint32_t frames = VulkanRenderer::kMaxFramesInFlight;
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frames},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, textures}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames + textures;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_descriptorPool);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorPool", result);
        return false;
    }

    // One uniform buffer for each frame in flight, kept mapped.
    for (FrameBuffer &buffer : m_frames)
    {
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

    for (size_t t = 0; t < m_textures.size(); ++t)
    {
        Texture &picture = m_textures[t];
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_descriptorPool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &m_textureLayout;
        result = vkAllocateDescriptorSets(m_device, &allocate, &picture.set);
        if (result != VK_SUCCESS)
        {
            error = failed("vkAllocateDescriptorSets", result);
            return false;
        }
        VkDescriptorImageInfo image{};
        const int k = static_cast<int>(t);
        image.sampler = k == kWood || k == kIron ? m_repeat : m_clamp;
        image.imageView = picture.image.view;
        image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = picture.set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }

    // The push constants: both shaders read them (the vertex shader the
    // matrix and colour, the fragment shader whether to cut out), so the
    // range names both stages.
    VkPushConstantRange constants{};
    constants.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    constants.offset = 0;
    constants.size = sizeof(PartConstants);
    const VkDescriptorSetLayout sets[] = {m_frameLayout, m_textureLayout};
    VkPipelineLayoutCreateInfo pipelineLayout{};
    pipelineLayout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayout.setLayoutCount = 2;
    pipelineLayout.pSetLayouts = sets;
    pipelineLayout.pushConstantRangeCount = 1;
    pipelineLayout.pPushConstantRanges = &constants;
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
// * The pipeline: as the terrain's, with the 32-byte vertices
//========================================================================
bool VulkanRide::makePipeline(VkFormat colorFormat, std::string &error)
{
    m_pipelineFormat = colorFormat;
    VkShaderModule vertexShader =
        makeModule(m_device, SpirV::modelsVert, sizeof(SpirV::modelsVert));
    VkShaderModule fragmentShader =
        makeModule(m_device, SpirV::modelsFrag, sizeof(SpirV::modelsFrag));
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    // TrackVertex / TrainModel::Vertex as their bindMesh() hand them to
    // OpenGL (glVertexPointer, glNormalPointer, glTexCoordPointer, floats).
    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(TrackVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT,
                     static_cast<uint32_t>(offsetof(TrackVertex, position))};
    attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT,
                     static_cast<uint32_t>(offsetof(TrackVertex, normal))};
    attributes[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT,
                     static_cast<uint32_t>(offsetof(TrackVertex, texCoord))};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 3;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE; // OpenGL draws them without culling too
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS;

    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1;
    blending.pAttachments = &blend;

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat;
    rendering.depthAttachmentFormat = m_renderer->depthFormat();

    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.pNext = &rendering;
    pipeline.stageCount = 2;
    pipeline.pStages = stages;
    pipeline.pVertexInputState = &vertexInput;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState = &viewport;
    pipeline.pRasterizationState = &raster;
    pipeline.pMultisampleState = &multisample;
    pipeline.pDepthStencilState = &depth;
    pipeline.pColorBlendState = &blending;
    pipeline.pDynamicState = &dynamic;
    pipeline.layout = m_layout;
    const VkResult result = vertexShader && fragmentShader
                                ? vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipeline,
                                                            nullptr, &m_pipeline)
                                : VK_ERROR_UNKNOWN;
    if (vertexShader)
        vkDestroyShaderModule(m_device, vertexShader, nullptr);
    if (fragmentShader)
        vkDestroyShaderModule(m_device, fragmentShader, nullptr);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateShaderModule / vkCreateGraphicsPipelines", result);
        return false;
    }
    return true;
}

//************************************************************************
//
// * The train's shapes, once; the track's, when it changes
//========================================================================
bool VulkanRide::makeTrain(std::string &error)
{
    const std::vector<TrainModel::Vertex> &vertices = TrainModel::vertices();
    if (vertices.empty())
        return true;
    // Quads to triangles, the terrain's way: the same numbers for every
    // part, each draw adding its own first vertex (vertexOffset).
    std::vector<uint32_t> indices;
    for (uint32_t quad = 0; quad < static_cast<uint32_t>(vertices.size() / 4); ++quad)
        for (uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
            indices.push_back(quad * 4 + corner);
    m_longestPart = static_cast<int>(vertices.size());
    return deviceBuffer(*m_renderer, vertices.data(), vertices.size() * sizeof(vertices[0]),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                        VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
                        VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, m_trainVertices, m_trainVertexMemory,
                        error) &&
           deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                        VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                        VK_ACCESS_2_INDEX_READ_BIT, m_trainIndexBuffer, m_trainIndexMemory, error);
}

bool VulkanRide::setTrack(const TrackMesh &mesh, std::string &error)
{
    if (m_renderer == nullptr)
    {
        error = "VulkanRide::setTrack before start";
        return false;
    }
    // The card may still be drawing frames in flight with the old buffers.
    m_renderer->waitIdle();
    dropTrack();
    const std::vector<TrackVertex> &vertices = mesh.vertices();
    std::vector<uint32_t> indices;
    int wood = 0;
    mesh.triangles(indices, wood);
    if (vertices.empty() || indices.empty())
        return true; // no track
    if (!deviceBuffer(
            *m_renderer, vertices.data(), vertices.size() * sizeof(TrackVertex),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
            VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, m_trackVertices, m_trackVertexMemory, error) ||
        !deviceBuffer(*m_renderer, indices.data(), indices.size() * sizeof(uint32_t),
                      VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                      VK_ACCESS_2_INDEX_READ_BIT, m_trackIndexBuffer, m_trackIndexMemory, error))
    {
        dropTrack();
        return false;
    }
    m_trackIndices = static_cast<uint32_t>(indices.size());
    m_woodIndices = static_cast<uint32_t>(wood);
    return true;
}

void VulkanRide::dropTrack()
{
    destroyBuffer(m_device, m_trackVertices, m_trackVertexMemory);
    destroyBuffer(m_device, m_trackIndexBuffer, m_trackIndexMemory);
    m_trackIndices = m_woodIndices = 0;
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanRide::setTrain(const std::vector<TrainModel::Part> &parts)
{
    m_parts = parts;
}

void VulkanRide::set(const float glViewProjection[16], const BlockMesh::Lights &lights)
{
    m_next = frameData(glViewProjection, lights);
}

void VulkanRide::record(VkCommandBuffer commands, int frame, VkExtent2D extent)
{
    m_drawCalls = 0;
    const VkFormat format = m_renderer ? m_renderer->colorFormat() : VK_FORMAT_UNDEFINED;
    if (format != VK_FORMAT_UNDEFINED && format != m_pipelineFormat && m_layout != VK_NULL_HANDLE)
    {
        if (m_pipeline != VK_NULL_HANDLE)
        {
            m_renderer->waitIdle();
            vkDestroyPipeline(m_device, m_pipeline, nullptr);
            m_pipeline = VK_NULL_HANDLE;
        }
        std::string error;
        makePipeline(format, error); // none: nothing drawn until the format changes again
    }
    if (m_pipeline == VK_NULL_HANDLE || (!hasTrack() && m_parts.empty()))
        return;

    // This frame in flight's uniform buffer: its fence was waited for.
    FrameBuffer &data = m_frames[frame];
    std::memcpy(data.mapped, &m_next, sizeof(m_next));

    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
    VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &data.set, 0,
                            nullptr);
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDeviceSize offset = 0;
    auto texture = [&](int t) {
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 1,
                                &m_textures[static_cast<size_t>(t)].set, 0, nullptr);
    };

    // The track: already in world coordinates, white, two draws (the
    // sleepers' wood, then the iron), as TrackRenderer::draw.
    if (hasTrack())
    {
        PartConstants still{};
        for (int k = 0; k < 16; ++k)
            still.model[k] = k % 5 == 0 ? 1.0f : 0.0f;
        still.colour[0] = still.colour[1] = still.colour[2] = still.colour[3] = 1.0f;
        vkCmdPushConstants(commands, m_layout, stages, 0, sizeof(still), &still);
        vkCmdBindVertexBuffers(commands, 0, 1, &m_trackVertices, &offset);
        vkCmdBindIndexBuffer(commands, m_trackIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        texture(kWood);
        vkCmdDrawIndexed(commands, m_woodIndices, 1, 0, 0, 0);
        texture(kIron);
        vkCmdDrawIndexed(commands, m_trackIndices - m_woodIndices, 1, m_woodIndices, 0, 0);
        m_drawCalls += 2;
    }

    // The train: each part its own matrix and colour, pushed just before
    // its draw (vkCmdPushConstants records them into the command buffer,
    // so the next part's do not change this one's).
    if (!m_parts.empty() && m_trainVertices != VK_NULL_HANDLE)
    {
        vkCmdBindVertexBuffers(commands, 0, 1, &m_trainVertices, &offset);
        vkCmdBindIndexBuffer(commands, m_trainIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        int bound = -2;
        for (const TrainModel::Part &part : m_parts)
        {
            if (part.first < 0 || part.count < 4 || part.first > m_longestPart - part.count)
                continue;
            const int picture = part.picture < 0 ? kWhite : kTrainPictures + part.picture;
            if (picture >= static_cast<int>(m_textures.size()))
                continue;
            if (picture != bound)
            {
                texture(picture);
                bound = picture;
            }
            PartConstants constants{};
            std::memcpy(constants.model, part.model, sizeof(constants.model));
            for (int k = 0; k < 3; ++k)
                constants.colour[k] = part.colour[k] / 255.0f;
            constants.colour[3] = 1.0f;
            constants.options[0] = part.cutout ? 1.0f : 0.0f;
            vkCmdPushConstants(commands, m_layout, stages, 0, sizeof(constants), &constants);
            vkCmdDrawIndexed(commands, static_cast<uint32_t>(part.count / 4 * 6), 1, 0, part.first,
                             0);
            ++m_drawCalls;
        }
    }
}

void VulkanRide::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    dropTrack();
    destroyBuffer(m_device, m_trainVertices, m_trainVertexMemory);
    destroyBuffer(m_device, m_trainIndexBuffer, m_trainIndexMemory);
    if (m_pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(m_device, m_pipeline, nullptr);
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    for (FrameBuffer &buffer : m_frames)
    {
        destroyBuffer(m_device, buffer.buffer, buffer.memory);
        buffer = FrameBuffer();
    }
    if (m_descriptorPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr); // and its sets
    if (m_textureLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_textureLayout, nullptr);
    if (m_frameLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_frameLayout, nullptr);
    for (VkSampler sampler : {m_repeat, m_clamp})
        if (sampler != VK_NULL_HANDLE)
            vkDestroySampler(m_device, sampler, nullptr);
    for (Texture &texture : m_textures)
        destroyImage(m_device, texture.image);
    m_textures.clear();
    m_parts.clear();
    m_longestPart = 0;
    m_pipeline = VK_NULL_HANDLE;
    m_pipelineFormat = VK_FORMAT_UNDEFINED;
    m_layout = VK_NULL_HANDLE;
    m_descriptorPool = VK_NULL_HANDLE;
    m_textureLayout = m_frameLayout = VK_NULL_HANDLE;
    m_repeat = m_clamp = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
}
