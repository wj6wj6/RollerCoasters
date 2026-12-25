#include "VulkanRayLight.h"

#include "MatrixMath.h"
#include "shaders/SpirV.h"

#include <cstring>
#include <vector>

using VulkanResources::destroyImage;
using VulkanResources::failed;
using VulkanResources::Image;
using VulkanResources::imageBarrier;
using VulkanResources::PipelineSetup;

namespace
{
// Light, directions and distances alike: every card draws into and reads it.
const VkFormat kFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

void fullView(VkCommandBuffer commands, VkExtent2D size)
{
    const VkViewport viewport{
        0.0f, 0.0f, static_cast<float>(size.width), static_cast<float>(size.height), 0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, size};
    vkCmdSetScissor(commands, 0, 1, &scissor);
}

void sizeOf(VkExtent2D size, float out[4])
{
    out[0] = static_cast<float>(size.width);
    out[1] = static_cast<float>(size.height);
    out[2] = 1.0f / out[0];
    out[3] = 1.0f / out[1];
}
} // namespace

void VulkanRayLight::start(VulkanRenderer &renderer, VkFormat depthFormat,
                           VkDescriptorSetLayout sun, VkDescriptorSetLayout pictures)
{
    m_renderer = &renderer;
    m_device = renderer.device();
    m_depthFormat = depthFormat;
    m_sunLayout = sun;
    m_pictureLayout = pictures;
}

void VulkanRayLight::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    dropPictures();
    for (VkPipeline *pipeline :
         {&m_tracePipeline, &m_blurPipeline, &m_spreadPipeline, &m_pathPipeline})
        VulkanResources::destroyPipeline(m_device, *pipeline);
    for (Frame &frame : m_frames)
    {
        VulkanResources::destroyBuffer(m_device, frame.buffer, frame.memory);
        frame = Frame();
    }
    vkDestroyPipelineLayout(m_device, m_layout, nullptr);
    vkDestroyDescriptorPool(m_device, m_pool, nullptr);
    vkDestroyDescriptorSetLayout(m_device, m_setLayout, nullptr);
    vkDestroySampler(m_device, m_sampler, nullptr);
    m_layout = VK_NULL_HANDLE;
    m_pool = VK_NULL_HANDLE;
    m_setLayout = VK_NULL_HANDLE;
    m_sampler = VK_NULL_HANDLE;
    m_device = VK_NULL_HANDLE;
}

void VulkanRayLight::dropPictures()
{
    for (Image *image : {&m_depth, &m_light[0], &m_light[1], &m_where[0], &m_where[1], &m_blur[0],
                         &m_blur[1], &m_full})
        destroyImage(m_device, *image);
    m_remembers = false;
    m_size = {};
}

// The sampler, the sets and the three passes' pipelines, once.
bool VulkanRayLight::makePasses(std::string &error)
{
    if (m_spreadPipeline != VK_NULL_HANDLE)
        return true;
    VkResult result = VK_SUCCESS;
    if (m_sampler == VK_NULL_HANDLE)
    {
        VkSamplerCreateInfo sampler{}; // (nearest: the shaders blend by themselves)
        sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
            VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        result = vkCreateSampler(m_device, &sampler, nullptr, &m_sampler);
    }
    if (result == VK_SUCCESS && m_setLayout == VK_NULL_HANDLE)
    {
        VkDescriptorSetLayoutBinding bindings[4]{};
        for (uint32_t b = 0; b < 4; ++b)
        {
            bindings[b].binding = b;
            bindings[b].descriptorType = b == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                                : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bindings[b].descriptorCount = 1;
            bindings[b].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout.bindingCount = 4;
        layout.pBindings = bindings;
        result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_setLayout);
    }
    if (result == VK_SUCCESS && m_layout == VK_NULL_HANDLE)
    {
        const VkDescriptorSetLayout sets[3] = {m_setLayout, m_sunLayout, m_pictureLayout};
        VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int32_t)};
        VkPipelineLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout.setLayoutCount = 3;
        layout.pSetLayouts = sets;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &push;
        result = vkCreatePipelineLayout(m_device, &layout, nullptr, &m_layout);
    }
    if (result == VK_SUCCESS && m_pool == VK_NULL_HANDLE)
    {
        const uint32_t sets = VulkanRenderer::kMaxFramesInFlight * kSets;
        const VkDescriptorPoolSize sizes[2] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sets},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 * sets}};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets = sets;
        pool.poolSizeCount = 2;
        pool.pPoolSizes = sizes;
        result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_pool);
    }
    if (result != VK_SUCCESS)
    {
        error = failed("making the indirect light's passes", result);
        return false;
    }
    for (Frame &frame : m_frames)
    {
        if (frame.mapped)
            continue;
        if (!m_renderer->makeBuffer(sizeof(View), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                    frame.buffer, frame.memory, error))
            return false;
        const std::vector<VkDescriptorSetLayout> layouts(kSets, m_setLayout);
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_pool;
        allocate.descriptorSetCount = kSets;
        allocate.pSetLayouts = layouts.data();
        if (frame.sets[0] == VK_NULL_HANDLE) // (not those of a try that failed later)
            result = vkAllocateDescriptorSets(m_device, &allocate, frame.sets);
        if (result == VK_SUCCESS)
            result = vkMapMemory(m_device, frame.memory, 0, VK_WHOLE_SIZE, 0, &frame.mapped);
        if (result != VK_SUCCESS)
        {
            VulkanResources::destroyBuffer(m_device, frame.buffer, frame.memory);
            error = failed("vkAllocateDescriptorSets / vkMapMemory", result);
            return false;
        }
    }
    PipelineSetup setup;
    setup.vertexCode = SpirV::cloudMapVert; // (one triangle over all of the picture)
    setup.vertexBytes = sizeof(SpirV::cloudMapVert);
    setup.layout = m_layout;
    setup.colorFormat = kFormat;
    setup.depthTest = false;
    setup.depthWrite = false;
    setup.fragmentCode = SpirV::rayLightBlurFrag;
    setup.fragmentBytes = sizeof(SpirV::rayLightBlurFrag);
    if (m_blurPipeline == VK_NULL_HANDLE &&
        !VulkanResources::makePipeline(m_device, setup, m_blurPipeline, error))
        return false;
    PipelineSetup trace = setup;
    trace.secondFormat = kFormat;
    trace.fragmentCode = SpirV::rayLightFrag;
    trace.fragmentBytes = sizeof(SpirV::rayLightFrag);
    if (m_tracePipeline == VK_NULL_HANDLE &&
        !VulkanResources::makePipeline(m_device, trace, m_tracePipeline, error))
        return false;
    setup.fragmentCode = SpirV::rayLightSpreadFrag;
    setup.fragmentBytes = sizeof(SpirV::rayLightSpreadFrag);
    return VulkanResources::makePipeline(m_device, setup, m_spreadPipeline, error);
}

bool VulkanRayLight::makePath(std::string &error)
{
    if (m_pathPipeline != VK_NULL_HANDLE)
        return true;
    PipelineSetup setup;
    setup.vertexCode = SpirV::cloudMapVert;
    setup.vertexBytes = sizeof(SpirV::cloudMapVert);
    setup.fragmentCode = SpirV::rayPathFrag;
    setup.fragmentBytes = sizeof(SpirV::rayPathFrag);
    setup.layout = m_layout;
    setup.colorFormat = kFormat;
    setup.depthTest = false;
    setup.depthWrite = false;
    return VulkanResources::makePipeline(m_device, setup, m_pathPipeline, error);
}

bool VulkanRayLight::makeDepth(VkExtent2D size, std::string &error)
{
    if (m_depth.view != VK_NULL_HANDLE && size.width == m_size.width &&
        size.height == m_size.height)
        return true;
    m_renderer->waitIdle(); // (frames in flight may still read the old ones)
    dropPictures();
    if (!VulkanResources::makeImage(*m_renderer, m_depthFormat, size.width, size.height, 1,
                                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                        VK_IMAGE_USAGE_SAMPLED_BIT,
                                    VK_IMAGE_ASPECT_DEPTH_BIT, m_depth, error))
        return false;
    m_size = size;
    m_half = {(size.width + 1) / 2, (size.height + 1) / 2};
    return true;
}

bool VulkanRayLight::makeLight(VkExtent2D size, std::string &error)
{
    if (m_full.view != VK_NULL_HANDLE)
        return true; // (dropped with the depth when the size changes)
    m_remembers = false;
    const VkImageUsageFlags usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    for (Image *image :
         {&m_light[0], &m_light[1], &m_where[0], &m_where[1], &m_blur[0], &m_blur[1], &m_full})
    {
        const VkExtent2D own = image == &m_full ? size : m_half;
        destroyImage(m_device, *image); // (left by a try that failed half way)
        if (!VulkanResources::makeImage(*m_renderer, kFormat, own.width, own.height, 1, usage,
                                        VK_IMAGE_ASPECT_COLOR_BIT, *image, error))
        {
            destroyImage(m_device, m_full);
            return false;
        }
    }
    // The last frame's two, named by the first frame's set though not read
    // (View::lastCamera), and the light, named by the sun's before it is
    // drawn: readable, whatever is in them.
    return m_renderer->runNow(
        [&](VkCommandBuffer commands) {
            for (const Image *image : {&m_light[0], &m_light[1], &m_where[0], &m_where[1], &m_full})
                imageBarrier(commands, image->image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        },
        error);
}

// This frame's sets (its fence waited for): which pictures each pass reads
// goes round with the turns.
void VulkanRayLight::writeSets(int frame, int now)
{
    Frame &f = m_frames[frame];
    // each pass's bindings 1 to 3
    VkImageView views[kSets][3];
    const VkImageView where = m_where[now].view;
    const VkImageView lastBlur = m_blur[(kBlurs - 1) % 2].view;
    views[kTrace][0] = m_depth.view;
    views[kTrace][1] = m_light[1 - now].view;
    views[kTrace][2] = m_where[1 - now].view;
    for (int b = 0; b < kBlurs; ++b)
    {
        views[kBlur + b][0] = b == 0 ? m_light[now].view : m_blur[(b - 1) % 2].view;
        views[kBlur + b][1] = where;
        views[kBlur + b][2] = m_depth.view;
    }
    views[kSpread][0] = lastBlur;
    views[kSpread][1] = where;
    views[kSpread][2] = m_depth.view;
    VkDescriptorBufferInfo buffer{f.buffer, 0, sizeof(View)};
    for (int s = 0; s < kSets; ++s)
    {
        VkDescriptorImageInfo images[3];
        VkWriteDescriptorSet writes[4]{};
        for (uint32_t b = 0; b < 4; ++b)
        {
            writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[b].dstSet = f.sets[s];
            writes[b].dstBinding = b;
            writes[b].descriptorCount = 1;
            if (b == 0)
            {
                writes[b].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                writes[b].pBufferInfo = &buffer;
                continue;
            }
            images[b - 1] = {m_sampler, views[s][b - 1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            writes[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[b].pImageInfo = &images[b - 1];
        }
        vkUpdateDescriptorSets(m_device, 4, writes, 0, nullptr);
    }
}

void VulkanRayLight::begin(VkCommandBuffer commands, VkExtent2D size,
                           std::initializer_list<const Image *> into) const
{
    VkRenderingAttachmentInfo colours[2]{};
    uint32_t count = 0;
    for (const Image *image : into)
    {
        imageBarrier(commands, image->image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                     VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        VkRenderingAttachmentInfo &colour = colours[count++];
        colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        colour.imageView = image->view;
        colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, size};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = count;
    rendering.pColorAttachments = colours;
    vkCmdBeginRendering(commands, &rendering);
    fullView(commands, size);
}

void VulkanRayLight::end(VkCommandBuffer commands, std::initializer_list<const Image *> into) const
{
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);
    for (const Image *image : into)
        imageBarrier(commands, image->image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                     VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

bool VulkanRayLight::ready(const Scene &scene, std::string &error)
{
    return started() && makeDepth(scene.size, error) &&
           (!scene.light || (makePasses(error) && makeLight(scene.size, error) &&
                             (scene.sample == 0 || makePath(error))));
}

bool VulkanRayLight::draw(VkCommandBuffer commands, int frame, const Scene &scene,
                          const DrawDepth &drawDepth, std::string &error)
{
    // The depth, as the shadow maps' are drawn (VulkanSun::drawMap()).
    float glClip[16], clip[16];
    multiply(scene.projection, scene.view, glClip);
    depthZeroToOne(glClip, clip);
    const VkPipelineStageFlags2 depthStages =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(commands, m_depth.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 0, depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT);
    VkRenderingAttachmentInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depth.imageView = m_depth.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.clearValue.depthStencil.depth = 1.0f;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, scene.size};
    rendering.layerCount = 1;
    rendering.pDepthAttachment = &depth;
    vkCmdBeginRendering(commands, &rendering);
    fullView(commands, scene.size);
    vkCmdSetDepthBias(commands, 0.0f, 0.0f, 0.0f); // (a shadow map's push: not here)
    drawDepth(clip, glClip);
    vkCmdEndRendering(commands);
    imageBarrier(commands, m_depth.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT);
    if (!scene.light)
    {
        m_remembers = false;
        return true;
    }

    View view{};
    float fromView[16], fromProjection[16]; // (one by one: closer than both at once)
    if (!invert(scene.projection, fromProjection) || !invert(scene.view, fromView))
    {
        error = "the camera's matrix cannot be turned round";
        return false;
    }
    multiply(fromView, fromProjection, view.fromClip);
    std::memcpy(view.lastClip, m_lastClip, sizeof(view.lastClip));
    for (int k = 0; k < 3; ++k)
    {
        view.camera[k] = fromView[12 + k];
        view.lastCamera[k] = m_lastCamera[k];
    }
    view.camera[3] =
        scene.sample > 0 ? static_cast<float>(scene.sample) : static_cast<float>(m_count++ % 1024u);
    view.lastCamera[3] = m_remembers ? 1.0f : 0.0f;
    sizeOf(m_size, view.size);
    sizeOf(m_half, view.half);
    std::memcpy(m_frames[frame].mapped, &view, sizeof(view));
    const int now = 1 - m_turn;
    writeSets(frame, now);

    const VkDescriptorSet *sets = m_frames[frame].sets;
    const auto bind = [&](VkPipeline pipeline, int set) {
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1,
                                &sets[set], 0, nullptr);
    };
    const VkDescriptorSet world[2] = {scene.sun, scene.pictures};
    if (scene.sample > 0)
    {
        begin(commands, m_size, {&m_full});
        bind(m_pathPipeline, kTrace);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 2, world, 0,
                                nullptr);
        end(commands, {&m_full});
        m_remembers = false;
        return true;
    }
    begin(commands, m_half, {&m_light[now], &m_where[now]});
    bind(m_tracePipeline, kTrace);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 2, world, 0,
                            nullptr);
    end(commands, {&m_light[now], &m_where[now]});
    for (int b = 0; b < kBlurs; ++b)
    {
        const Image *into = &m_blur[b % 2];
        const int32_t stride = 1 << b;
        begin(commands, m_half, {into});
        bind(m_blurPipeline, kBlur + b);
        vkCmdPushConstants(commands, m_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(stride),
                           &stride);
        end(commands, {into});
    }
    begin(commands, m_size, {&m_full});
    bind(m_spreadPipeline, kSpread);
    end(commands, {&m_full});

    m_turn = now;
    std::memcpy(m_lastClip, glClip, sizeof(m_lastClip));
    for (int k = 0; k < 3; ++k)
        m_lastCamera[k] = view.camera[k];
    m_remembers = true;
    return true;
}
