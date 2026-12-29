/************************************************************************
     File:        VulkanSun.cpp

     Comment:     See VulkanSun.h. start() makes the objects in the order
                  each needs the ones before; stop() lets them go in the
                  opposite order.

*************************************************************************/
#include "VulkanSun.h"

#include "Materials.h"
#include "MatrixMath.h"
#include "SeaPlan.h"
#include "shaders/SpirV.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace VulkanResources;

namespace
{
// the maps' sizes until setShadowSizes (Shadows High), as AdvancedLighting's
const int kFineSize = 2048;
const int kFarSize = 4096;
// The clouds' shadow map (step 10n), as AdvancedLighting's: 512 x 512
// texels of 4 units, 2048 units across round the focus
const int kCloudMapSize = 512;
const float kCloudTexel = 4.0f;
const VkFormat kCloudFormat = VK_FORMAT_R16_SFLOAT; // GL_R16F

void copy3(const float from[3], float to[4], float w)
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
    to[3] = w;
}
} // namespace

VulkanSun::~VulkanSun()
{
    stop();
}

bool VulkanSun::start(VulkanRenderer &renderer, std::string &error)
{
    stop();
    if (renderer.device() == VK_NULL_HANDLE)
    {
        error = "VulkanSun::start: the renderer has not started";
        return false;
    }
    m_renderer = &renderer;
    m_device = renderer.device();
    // (ADR 0037: without it, or without room for it, no traced shadows)
    if (renderer.rayTracing() && !m_rays.start(renderer, m_rayError))
        m_raysReady = false;
    if (m_rays.started() && !m_tiles.start(renderer, m_rayError))
        m_rays.stop();
    if (!chooseFormat(error) || !makeMapsOrHigh(error) || !makeCloudMap(error) || !makeSets(error))
    {
        stop();
        return false;
    }
    return true;
}

//************************************************************************
//
// * The maps' depth format
//========================================================================
// One the card can draw depth into and sample from, best with the four
// texels blended (FILTER_LINEAR; without it each tap is a plain yes or
// no). 24-bit first: OpenGL's maps are GL_DEPTH_COMPONENT24, and the
// depth bias's constant counts steps of the format, so the same constant
// moves the depth the same way.
bool VulkanSun::chooseFormat(std::string &error)
{
    const VkFormat candidates[] = {VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D32_SFLOAT,
                                   VK_FORMAT_D16_UNORM};
    const VkFormatFeatureFlags needed =
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    for (int linear = 1; linear >= 0 && m_format == VK_FORMAT_UNDEFINED; --linear)
        for (VkFormat format : candidates)
        {
            const VkFormatFeatureFlags has = m_renderer->formatFeatures(format);
            if ((has & needed) == needed &&
                (!linear || (has & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)))
            {
                m_format = format;
                m_linear = linear == 1;
                break;
            }
        }
    if (m_format == VK_FORMAT_UNDEFINED)
    {
        error = "no depth format the card can both draw and sample";
        return false;
    }
    return true;
}

//************************************************************************
//
// * The two maps and the sampler that compares with them
//========================================================================
bool VulkanSun::makeMaps(int fineSize, int farSize, std::string &error)
{
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    m_fineSize = fineSize;
    m_farSize = farSize;
    const uint32_t fine = static_cast<uint32_t>(m_fineSize);
    const uint32_t far = static_cast<uint32_t>(m_farSize);
    if (!makeImage(*m_renderer, m_format, fine, fine, 1, usage, VK_IMAGE_ASPECT_DEPTH_BIT, m_fine,
                   error))
        return false;
    // Without the coarse one (a card short of memory, or a Shadows level
    // without it: RenderPlan::shadows) the shadows fade out past the fine
    // one, as OpenGL's do.
    std::string farError;
    if (m_farSize > 0 && !makeImage(*m_renderer, m_format, far, far, 1, usage,
                                    VK_IMAGE_ASPECT_DEPTH_BIT, m_far, farError))
        m_farSize = 0;
    // Step 10m: the coarse map kept without the train, copied into the one
    // the shaders read (where the card copies this depth format; else, or
    // without the memory, the train is drawn into the coarse map itself).
    const VkFormatFeatureFlags copies =
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if (m_farSize > 0 && (m_renderer->formatFeatures(m_format) & copies) == copies &&
        !makeImage(*m_renderer, m_format, far, far, 1,
                   VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   VK_IMAGE_ASPECT_DEPTH_BIT, m_farBase, farError))
        destroyImage(m_device, m_farBase); // (none: no stamping)

    // Both cleared to the far end (nothing casts a shadow yet) and left as
    // the fragment shader reads them: between their passes they stay so.
    const bool cleared = m_renderer->runNow(
        [&](VkCommandBuffer commands) {
            for (Image *map : {&m_fine, &m_far})
            {
                if (map->image == VK_NULL_HANDLE)
                    continue;
                imageBarrier(commands, map->image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                             VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_IMAGE_ASPECT_DEPTH_BIT);
                VkClearDepthStencilValue farEnd{1.0f, 0};
                VkImageSubresourceRange range{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
                vkCmdClearDepthStencilImage(
                    commands, map->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &farEnd, 1, &range);
                imageBarrier(commands, map->image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                             VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
            }
        },
        error);
    if (!cleared)
        return false;

    // OpenGL's GL_TEXTURE_COMPARE_MODE with GL_LEQUAL: a lookup gives 1
    // where the depth asked about is at or before the map's (lit), else 0;
    // past the map's edge the border, the far end, counts as lit.
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = m_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.minFilter = info.magFilter;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    info.compareEnable = VK_TRUE;
    info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    info.maxLod = 0.0f;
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
// * Set 2: the frame's sun data and the two maps
//========================================================================
bool VulkanSun::makeSets(std::string &error)
{
    // (step 10n: binding 3, the clouds' shadow map)
    // (ADR 0037: bindings 4 and 5, where the card can trace rays: the scene
    // they are shot into, and the table of what stands in it; 6 and 7 on
    // every card, for sun.frag names them: VulkanRayLight's pictures, or the
    // clouds' map in their place, never read there; 8 and 9, with the rays
    // again, the shadow maps' tiles, ADR 0041)
    VkDescriptorSetLayoutBinding bindings[10]{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[0].descriptorCount = 1;
    // (the vertex shaders read the time, to sway the plants)
    bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const uint32_t pictures[] = {1, 2, 3, 6, 7};
    for (uint32_t b = 1; b < 6; ++b)
    {
        bindings[b].binding = pictures[b - 1];
        bindings[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[b].descriptorCount = 1;
        bindings[b].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    const bool rays = m_rays.started();
    bindings[6].binding = 4;
    bindings[6].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    bindings[7].binding = 5;
    bindings[7].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    for (int b : {6, 7})
    {
        bindings[b].descriptorCount = 1;
        bindings[b].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    for (uint32_t b : {8u, 9u})
    {
        bindings[b] = bindings[1];
        bindings[b].binding = b;
    }
    layout.bindingCount = rays ? 10 : 6;
    layout.pBindings = bindings;
    VkResult result = vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_layout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorSetLayout", result);
        return false;
    }

    const uint32_t frames = VulkanRenderer::kMaxFramesInFlight * kPasses;
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frames},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 7 * frames},
                                          {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, frames},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, frames}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames;
    pool.poolSizeCount = rays ? 4 : 2;
    pool.pPoolSizes = sizes;
    result = vkCreateDescriptorPool(m_device, &pool, nullptr, &m_pool);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateDescriptorPool", result);
        return false;
    }

    // One uniform buffer for each frame in flight and pass, kept mapped,
    // as the terrain's; both maps in every set (one image each serves
    // every frame in flight: the barriers in prepare() keep their uses in
    // order).
    for (int i = 0; i < VulkanRenderer::kMaxFramesInFlight * kPasses; ++i)
    {
        FrameBuffer &buffer = m_frames[i / kPasses][i % kPasses];
        if (!m_renderer->makeBuffer(sizeof(SunData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                    buffer.buffer, buffer.memory, error))
            return false;
        result = vkMapMemory(m_device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped);
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool = m_pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &m_layout;
        if (result == VK_SUCCESS)
            result = vkAllocateDescriptorSets(m_device, &allocate, &buffer.set);
        if (result != VK_SUCCESS)
        {
            error = failed("vkMapMemory / vkAllocateDescriptorSets", result);
            return false;
        }
        std::memset(buffer.mapped, 0, sizeof(SunData));
        VkDescriptorBufferInfo data{buffer.buffer, 0, sizeof(SunData)};
        VkDescriptorImageInfo cloud{m_cloudSampler, m_cloud.view,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet writes[4]{};
        for (VkWriteDescriptorSet &write : writes)
        {
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = buffer.set;
            write.descriptorCount = 1;
        }
        writes[0].dstBinding = 0;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo = &data;
        writes[1].dstBinding = 3;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &cloud;
        for (uint32_t b : {2u, 3u})
        {
            writes[b] = writes[1];
            writes[b].dstBinding = b + 4;
        }
        vkUpdateDescriptorSets(m_device, 4, writes, 0, nullptr);
    }
    writeMapSets();
    for (int frame = 0; frame < VulkanRenderer::kMaxFramesInFlight; ++frame)
        writeRaySets(frame);
    return true;
}

// Bindings 4 and 5 of a frame in flight's sets (its fence waited for):
// its scene for rays and the table of what is in it. And 8 and 9, which stay
// the same: the shadow maps' tiles.
void VulkanSun::writeRaySets(int frame)
{
    if (!m_rays.started())
        return;
    const VkAccelerationStructureKHR scene = m_rays.scene(frame);
    VkWriteDescriptorSetAccelerationStructureKHR structure{};
    structure.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
    structure.accelerationStructureCount = 1;
    structure.pAccelerationStructures = &scene;
    VkDescriptorBufferInfo objects{m_rays.objects(frame), 0, VK_WHOLE_SIZE};
    const VkDescriptorImageInfo tiles[2] = {m_tiles.picture(VulkanShadowTiles::kFine),
                                            m_tiles.picture(VulkanShadowTiles::kCoarse)};
    for (int pass = 0; pass < kPasses; ++pass)
    {
        VkWriteDescriptorSet writes[4]{};
        for (uint32_t b = 0; b < 4; ++b)
        {
            writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[b].dstSet = m_frames[frame][pass].set;
            writes[b].dstBinding = b < 2 ? b + 4 : b + 6;
            writes[b].descriptorCount = 1;
        }
        for (uint32_t b : {2u, 3u})
        {
            writes[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[b].pImageInfo = &tiles[b - 2];
        }
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        writes[0].pNext = &structure;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[1].pBufferInfo = &objects;
        vkUpdateDescriptorSets(m_device, 4, writes, 0, nullptr);
    }
}

// Bindings 1 and 2 of every set: the two maps as they now are (after
// setShadowSizes made them again).
void VulkanSun::writeMapSets()
{
    VkDescriptorImageInfo maps[2]{};
    maps[0] = {m_sampler, m_fine.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    // (no coarse map: the fine one stands in, and is never read there)
    maps[1] = {m_sampler, m_farSize > 0 ? m_far.view : m_fine.view,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    for (int i = 0; i < VulkanRenderer::kMaxFramesInFlight * kPasses; ++i)
    {
        VkWriteDescriptorSet writes[2]{};
        for (uint32_t b = 0; b < 2; ++b)
        {
            writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[b].dstSet = m_frames[i / kPasses][i % kPasses].set;
            writes[b].dstBinding = b + 1;
            writes[b].descriptorCount = 1;
            writes[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[b].pImageInfo = &maps[b];
        }
        vkUpdateDescriptorSets(m_device, 2, writes, 0, nullptr);
    }
    const VkImageView views[] = {m_fine.view, m_far.view};
    const int sizes[] = {m_fineSize, m_farSize};
    m_tiles.setMaps(views, sizes);
    m_farTiled = false;
}

// Video Settings > Shadows: the maps made again at their new sizes, once
// the card is done with every frame that reads the old ones.
bool VulkanSun::setShadowSizes(int fineSize, int farSize)
{
    // no size: the maps stay (Shadows Off asks for Low's small ones,
    // RenderPlan::shadows, and draws no passes: the frame's shadows)
    if (fineSize <= 0)
        return false;
    farSize = farSize > 0 ? farSize : 0;
    // asked for before: made, or fallen back to High (not tried again
    // every frame; only another size tries again)
    if (fineSize == m_wantFineSize && farSize == m_wantFarSize)
        return false;
    m_wantFineSize = fineSize;
    m_wantFarSize = farSize;
    // (before start(): made at these sizes then; already these sizes: kept)
    if (m_renderer == nullptr || m_device == VK_NULL_HANDLE ||
        (!m_lost && fineSize == m_fineSize && farSize == m_farSize))
        return false;
    m_renderer->waitIdle();
    dropMaps();
    std::string error;
    if (!makeMapsOrHigh(error))
    {
        // nothing to read: off until another size can be made
        dropMaps();
        m_lost = true;
        ++m_mapsMade;
        return true;
    }
    m_lost = false;
    writeMapSets();
    // nothing is in them until their next passes
    m_farState = FarShadowState();
    m_stamp = SunLight::TrainStamp();
    ++m_mapsMade;
    return true;
}

// The maps at the sizes asked for, or if the card cannot (memory), at
// High's, which it started with before the levels.
bool VulkanSun::makeMapsOrHigh(std::string &error)
{
    if (makeMaps(m_wantFineSize, m_wantFarSize, error))
        return true;
    dropMaps();
    return makeMaps(kFineSize, kFarSize, error);
}

void VulkanSun::dropMaps()
{
    if (m_sampler != VK_NULL_HANDLE)
        vkDestroySampler(m_device, m_sampler, nullptr);
    m_sampler = VK_NULL_HANDLE;
    destroyImage(m_device, m_far);
    destroyImage(m_device, m_farBase);
    destroyImage(m_device, m_fine);
}

//************************************************************************
//
// * Each frame
//========================================================================
void VulkanSun::set(const LightingFrame &frame, const float camera[3])
{
    m_input = frame;
    // straight into the window: nothing cut away (the water's height is
    // the frame's, very low unless the sea is drawn)
    setPass(kMainPass, camera, -1e9f);
    SunLight::plan(frame, m_fineSize, m_farSize, m_farState, m_plan, stamping());
}

void VulkanSun::setStampFarTrain(bool on)
{
    if (on == m_stampTrain)
        return;
    // the coarse map is drawn into the other image now: draw it again
    m_stampTrain = on;
    m_farState.valid = false;
    m_stamp = SunLight::TrainStamp();
}

void VulkanSun::setPass(int pass, const float camera[3], float clipBelowY, bool traceable)
{
    if (pass < 0 || pass >= kPasses)
        return;
    PassInput &input = m_passInput[pass];
    for (int k = 0; k < 3; ++k)
        input.camera[k] = camera[k];
    input.clipBelowY = clipBelowY;
    input.traceable = traceable;
}

bool VulkanSun::materialsTraced() const
{
    // (under the water the sea says it is not traceable: its own passes)
    // (ADR 0037: with ray-traced reflections those that mirror the sky alone
    // are traced too; Reflections Off stays off)
    const bool byRays = mirrorsOn() && materialsMirror() && !m_input.orthographic;
    return m_passInput[kScenePass].traceable &&
           (byRays || SeaPlan::materialsTraced(m_input, false));
}

void VulkanSun::readyRays(bool wait)
{
    m_raysReady = false;
    if (!(m_wantRays || m_wantMirrored || m_wantLight) || !m_rays.started() || !m_rayError.empty())
        return; // (a failure is not tried again every frame: setRayShadows)
    for (const std::vector<Caster *> *casters : {&m_casters, &m_movers})
        for (Caster *caster : *casters)
            if (caster &&
                (!caster->makeRays(m_rays, m_rayError) || !caster->raysReady(wait, m_rayError)))
                return;
    m_raysReady = true;
}

VulkanSun::Shader VulkanSun::lightShader(bool window, bool opaque, bool rays)
{
    static const Shader kShaders[2][2][2] = {
        {{{SpirV::sunFrag, sizeof(SpirV::sunFrag)},
          {SpirV::sunRaysFrag, sizeof(SpirV::sunRaysFrag)}},
         {{SpirV::sunOpaqueFrag, sizeof(SpirV::sunOpaqueFrag)},
          {SpirV::sunOpaqueRaysFrag, sizeof(SpirV::sunOpaqueRaysFrag)}}},
        {{{SpirV::sunWindowFrag, sizeof(SpirV::sunWindowFrag)},
          {SpirV::sunWindowRaysFrag, sizeof(SpirV::sunWindowRaysFrag)}},
         {{SpirV::sunWindowOpaqueFrag, sizeof(SpirV::sunWindowOpaqueFrag)},
          {SpirV::sunWindowOpaqueRaysFrag, sizeof(SpirV::sunWindowOpaqueRaysFrag)}}}};
    return kShaders[window ? 1 : 0][opaque ? 1 : 0][rays ? 1 : 0];
}

bool VulkanSun::prepare(VkCommandBuffer commands, int frame)
{
    m_passes = 0;
    m_shadowDraws = 0;
    m_beyondRays = false;
    m_cloudArea[3] = m_cloudShadows ? 0.0f : -1.0f; // (-1: Clouds Off, none)
    if (!on())
        return false;
    // The fine map every frame; the coarse one when SunLight says it moved
    // (the camera drifted far, the sun turned, the scenery changed). Step
    // 10n: before them the clouds' shadow, once for every pass (shadows on
    // or off: the clouds shade the sun either way). (F3, step 10j: the
    // card's time on them, as OpenGL's cascades: one span for both)
    const bool shadows = m_input.shadows;
    const bool clouds = m_bakeClouds && m_cloudShadows && m_cloudPipeline != VK_NULL_HANDLE;
    if (shadows || clouds)
    {
        const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Shadows);
        if (clouds)
            bakeClouds(commands);
        if (shadows)
        {
            // Only readyRays(), after set(), tells us if the trestle plants
            // belong in the map. Refresh the train's copy and tiles with it.
            if (m_plan.farUsed && m_farTraced != raysOn())
                m_plan.farNeedsUpdate = true;
            if (stamping())
                m_stamp.update(m_plan, m_input, m_farSize);
            drawMap(commands, frame, 0);
            if (m_plan.farUsed && m_plan.farNeedsUpdate && m_farSize > 0)
            {
                drawMap(commands, frame, 1);
                m_farState.valid = true; // drawn before any later frame reads it
                m_farTraced = raysOn();
                m_plan.farNeedsUpdate = false;
                m_farTiled = false;
                ++m_farDrawn;
            }
            // step 10m: the train on a copy of it (the copy all of it after
            // it was drawn again)
            if (stamping() && m_plan.farUsed && m_stamp.needed && m_farState.valid && m_farSize > 0)
                stampTrain(commands, frame);
        }
    }

    // ADR 0037: where everything stands now, for this frame's rays
    const bool traced = raysOn() || mirrorsOn() || lightOn();
    if (traced)
    {
        const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Rays);
        // ADR 0041: the maps in brief, for the shadows' rays: the coarse one's
        // when that was drawn again. (Not each time the train is stamped on it:
        // rayMaps.glsl asks by ray where the map shows a caster the tiles do
        // not know.)
        if (raysOn())
        {
            m_tiles.draw(commands, VulkanShadowTiles::kFine);
            if (!m_farTiled && m_plan.farUsed && m_farState.valid && m_farSize > 0)
            {
                m_tiles.draw(commands, VulkanShadowTiles::kCoarse);
                m_farTiled = true;
            }
        }
        m_rays.clear();
        for (const std::vector<Caster *> *casters : {&m_casters, &m_movers})
            for (Caster *caster : *casters)
                if (caster)
                    caster->addRays(m_rays, commands, frame);
        bool moved = false;
        if (!m_rays.build(commands, frame, moved))
        {
            m_rayError = m_rays.error(); // the maps from here on
            m_raysReady = false;
        }
        else if (moved)
            writeRaySets(frame);
    }

    // This frame in flight's uniform buffer: its fence was waited for.
    const SunLight::Plan &p = m_plan;
    SunData data{};
    // Keep the original lighting when diving outside the tube.
    if (m_input.tunnel && (!m_input.cameraUnderwater || m_input.dryEye))
        data.tunnel = *m_input.tunnel;
    std::memcpy(data.fineMatrix, p.fine.matrix, sizeof(data.fineMatrix));
    std::memcpy(data.farMatrix, p.coarse.matrix, sizeof(data.farMatrix));
    copy3(p.sky.lightDir, data.lightDirection, m_input.waterLevel);
    copy3(p.sky.lightColor, data.lightColour, p.sky.overcast);
    copy3(p.skyAmbient, data.skyAmbient, 0.0f);
    copy3(p.groundAmbient, data.groundAmbient, 0.0f);
    copy3(p.fogColor, data.fogColour, p.fogDensity);
    copy3(p.sky.sunDir, data.sunDirection, p.sky.dusk);
    copy3(p.sunColor, data.sunColour, p.daylight);
    const float fine[4] = {p.fine.normalOffset, p.fine.depthBias, p.fine.texel,
                           shadows ? (raysOn() ? (m_beyondRays ? 3.0f : 2.0f) : 1.0f) : 0.0f};
    const bool farOn = shadows && p.farUsed && m_farState.valid && m_farSize > 0;
    m_fineOn = shadows;
    m_coarseOn = farOn;
    const float coarse[4] = {p.coarse.normalOffset, p.coarse.depthBias, p.coarse.texel,
                             farOn ? 1.0f : 0.0f};
    copy3(p.headPos, data.headPosition, p.headlightOn ? 1.0f : 0.0f);
    copy3(p.headDir, data.headDirection, 0.0f);
    copy3(p.guidePos, data.guidePos, 0.f);
    copy3(p.guideColor, data.guideColor, 0.f);
    copy3(p.headColor, data.headColour, static_cast<float>(m_sample));
    // The special materials' numbers, and how they mirror: the sky, in the
    // light shader; Screen's traced on screen by the sea after its scene
    // (step 10d), only in the pass it traces (each pass's horizon.w below),
    // the sky in the others (as AdvancedLighting does: materialsInPost).
    const bool materials = m_input.materials != nullptr;
    int reflect = m_input.materialReflections;
    if (reflect > static_cast<int>(Materials::Reflections::Sky))
        reflect = static_cast<int>(Materials::Reflections::Sky);
    const bool mirrored = materialsTraced();
    static_assert(Materials::Count == 10, "sun.frag's Sun block holds 10 materials");
    copy3(p.sky.zenith, data.zenith, materials ? 1.0f : 0.0f);
    if (materials)
        m_input.materials->uniforms(&data.materialA[0][0], &data.materialB[0][0]);
    std::memcpy(data.fine, fine, sizeof(fine));
    std::memcpy(data.coarse, coarse, sizeof(coarse));
    std::memcpy(data.cloudArea, m_cloudArea, sizeof(m_cloudArea));
    const float crystal[3] = {0.12f, 0.55f, 0.75f}; // as AdvancedLighting::begin
    // then each pass's own. blockLight.w: the picture's height, for the
    // main pass, which draws into the window: sun.frag turns gl_FragCoord,
    // which counts rows from the top in Vulkan, round to count them from
    // the bottom as OpenGL does, so the shadows' per-pixel dither falls the
    // same way. The sea's pictures keep OpenGL's rows already (VulkanSea):
    // 0 there, nothing to turn.
    for (int pass = 0; pass < kPasses; ++pass)
    {
        const PassInput &input = m_passInput[pass];
        copy3(input.camera, data.camera, m_input.time);
        copy3(crystal, data.blockLight,
              pass == kMainPass ? static_cast<float>(m_renderer->extent().height) : 0.0f);
        const float scene[4] = {input.clipBelowY, pass == kMainPass ? 0.0f : 1.0f, p.sky.night,
                                m_input.wetness};
        const int passReflect = mirrored && pass == kScenePass
                                    ? static_cast<int>(Materials::Reflections::Screen)
                                    : reflect;
        copy3(p.sky.horizon, data.horizon, static_cast<float>(passReflect));
        std::memcpy(data.scene, scene, sizeof(scene));
        // (no rays for the shadows mirrored in the sea: the maps' will do, ADR 0041)
        data.fine[3] = pass == kReflectionPass ? std::min(fine[3], 1.0f) : fine[3];
        std::memcpy(m_frames[frame][pass].mapped, &data, sizeof(data));
    }
    // (the clouds' map alone, Shadows off, is recorded commands too)
    return m_passes > 0 || m_cloudArea[3] > 0.0f || traced;
}

// Bindings 6 and 7 of the sea's scene, every frame before anything binds this
// frame in flight's set: the pictures are made anew with the scene's size, and
// the set of a frame that traces nothing must not name one that is gone.
void VulkanSun::writeLightSet(int frame, VkImageView depth, VkImageView light)
{
    if (m_frames[frame][kScenePass].set == VK_NULL_HANDLE)
        return;
    const VkDescriptorImageInfo pictures[2] = {
        {m_cloudSampler, depth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {m_cloudSampler, light, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet writes[2]{};
    for (uint32_t b = 0; b < 2; ++b)
    {
        writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[b].dstSet = m_frames[frame][kScenePass].set;
        writes[b].dstBinding = b + 6;
        writes[b].descriptorCount = 1;
        writes[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[b].pImageInfo = &pictures[b];
    }
    vkUpdateDescriptorSets(m_device, 2, writes, 0, nullptr);
}

void VulkanSun::readyLight(VkExtent2D size)
{
    if (!m_lightError.empty() || (!lightOn() && !raysOn()))
        return;
    if (!m_light.started())
        m_light.start(*m_renderer, m_format, m_layout, m_rays.pictureLayout());
    m_light.ready(size, lightOn(), m_sample > 0, m_lightError);
}

// The sea's, before it draws the scene: its depth, for the traced shadows of
// what will be covered, and the light from all round. This frame's own data
// for that pass (filling it is prepare()'s, done) says which are there.
bool VulkanSun::traceLight(VkCommandBuffer commands, int frame, const float glProjection[16],
                           const float glView[16], VkExtent2D size, bool light)
{
    light = light && lightOn();
    if (!light)
        m_light.forget(); // (what it was may be long gone when it is back)
    if (!on() || !m_lightError.empty() || (!light && !raysOn()))
    {
        writeLightSet(frame, m_cloud.view, m_cloud.view);
        return false;
    }
    const VulkanRenderer::TimeScope timed(m_renderer, commands, PerfStage::Rays);
    FrameBuffer &scene = m_frames[frame][kScenePass];
    VulkanRayLight::Scene in;
    std::memcpy(in.projection, glProjection, sizeof(in.projection));
    std::memcpy(in.view, glView, sizeof(in.view));
    in.size = size;
    in.light = light;
    in.sample = m_sample;
    in.sun = scene.set;
    in.pictures = m_rays.pictureSet(frame);
    if (!m_light.started())
        m_light.start(*m_renderer, m_format, m_layout, m_rays.pictureLayout());
    if (!m_light.ready(size, light, m_sample > 0, m_lightError))
    {
        writeLightSet(frame, m_cloud.view, m_cloud.view);
        return false;
    }
    writeLightSet(frame, m_light.depthView(), light ? m_light.lightView() : m_cloud.view);
    const auto drawDepth = [&](const float clip[16], const float glClip[16]) {
        ShadowPass pass;
        pass.camera = true;
        std::memcpy(pass.clip, clip, sizeof(pass.clip));
        std::memcpy(pass.glClip, glClip, sizeof(pass.glClip));
        for (const std::vector<Caster *> *casters : {&m_casters, &m_movers})
            for (Caster *caster : *casters)
                if (caster)
                    caster->recordShadow(commands, frame, pass);
    };
    if (!m_light.draw(commands, frame, in, drawDepth, m_lightError))
        return false;
    SunData &data = *static_cast<SunData *>(scene.mapped);
    data.groundAmbient[3] = 1.0f;
    data.skyAmbient[3] = light ? 1.0f : 0.0f;
    return light;
}

// One map: from what the fragment shader read last to a depth attachment,
// the casters' depth drawn, then back for this frame's scene to read.
void VulkanSun::drawMap(VkCommandBuffer commands, int frame, int cascade)
{
    // (step 10m: while stamping, the coarse map without the train goes
    // into its own image, which only copies read)
    const bool base = cascade == 1 && stamping();
    Image &map = base ? m_farBase : (cascade == 1 ? m_far : m_fine);
    const SunLight::Cascade &camera = cascade == 1 ? m_plan.coarse : m_plan.fine;
    const uint32_t size = static_cast<uint32_t>(cascade == 1 ? m_farSize : m_fineSize);

    // Write after read: an earlier frame's scene may still be reading the
    // map (or a copy, the base). Its old contents do not matter (cleared),
    // so from UNDEFINED.
    imageBarrier(
        commands, map.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
        base ? VK_PIPELINE_STAGE_2_COPY_BIT : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_IMAGE_ASPECT_DEPTH_BIT);

    // A rendering with depth alone: OpenGL's shadow framebuffer, with
    // glDrawBuffer(GL_NONE) and glClear(GL_DEPTH_BUFFER_BIT).
    VkRenderingAttachmentInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depth.imageView = map.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE; // kept: the scene reads it
    depth.clearValue.depthStencil.depth = 1.0f;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, {size, size}};
    rendering.layerCount = 1;
    rendering.pDepthAttachment = &depth;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size),
                              0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, {size, size}};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdSetDepthBias(commands, kBiasConstant, 0.0f, kBiasSlope);

    ShadowPass pass;
    pass.cascade = cascade;
    pass.train = cascade == 0 || (m_plan.farTrain && !base);
    multiply(camera.projection, camera.view, pass.glClip);
    depthZeroToOne(pass.glClip, pass.clip);
    for (Caster *caster : m_casters)
        if (caster)
            m_shadowDraws += caster->recordShadow(commands, frame, pass);
    if (cascade == 0 && m_fineOnly)
    {
        const int draws = m_fineOnly->recordShadow(commands, frame, pass);
        m_beyondRays = draws > 0;
        m_shadowDraws += draws;
    }
    vkCmdEndRendering(commands);
    ++m_passes;

    if (base)
    {
        // Read after write: the depth written, then copied (stampTrain)
        imageBarrier(commands, map.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                         VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                     VK_ACCESS_2_TRANSFER_READ_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
        return;
    }
    // Read after write: the depth written, then sampled by the scene.
    imageBarrier(
        commands, map.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
}

// Step 10m (ADR 0030): the coarse map the shaders read made again from the
// one kept without the train (all of it, or only where the train was),
// then the train drawn on where it is now, under a scissor: so it leaves
// nothing outside its rectangle that the next copy would not wipe off.
// The map's rows are the matrix's texture rows in both renderers (drawn
// without being turned over), so SunLight::sphereRect's rectangle is the
// image's own.
void VulkanSun::stampTrain(VkCommandBuffer commands, int frame)
{
    const uint32_t size = static_cast<uint32_t>(m_farSize);
    // What to copy back (all of it after it was drawn again, else where the
    // train was), and where to draw the train now; each may be nothing.
    VkImageCopy region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
    region.dstSubresource = region.srcSubresource;
    region.extent = {size, size, 1};
    const int *old = m_stamp.rect;
    bool copy = m_stamp.whole;
    if (!copy && m_stamp.hasTrain && old[2] > old[0] && old[3] > old[1])
    {
        region.srcOffset = {old[0], old[1], 0};
        region.dstOffset = region.srcOffset;
        region.extent = {static_cast<uint32_t>(old[2] - old[0]),
                         static_cast<uint32_t>(old[3] - old[1]), 1};
        copy = true;
    }
    const int *r = m_stamp.trainRect;
    const bool drawTrain = m_plan.farTrain && r[2] > r[0] && r[3] > r[1];
    if (!copy && !drawTrain)
    {
        m_stamp.drawn(m_plan.farTrain); // (both rectangles off the map: nothing to do)
        return;
    }

    // Only the changes of use the work needs: copied then read, drawn on
    // then read, or both. Write after read first: earlier frames' scenes
    // may still read it. Kept as it is (not UNDEFINED): only a rectangle
    // may be copied, or the train drawn over it.
    const VkPipelineStageFlags2 depthTests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags2 depthUse = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if (copy)
    {
        imageBarrier(commands, m_far.image, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                     0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_ASPECT_DEPTH_BIT);
        vkCmdCopyImage(commands, m_farBase.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_far.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        if (drawTrain)
            imageBarrier(commands, m_far.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                         VK_ACCESS_2_TRANSFER_WRITE_BIT, depthTests, depthUse,
                         VK_IMAGE_ASPECT_DEPTH_BIT);
        else
            imageBarrier(commands, m_far.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                         VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                         VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    else
        imageBarrier(commands, m_far.image, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, depthTests, depthUse,
                     VK_IMAGE_ASPECT_DEPTH_BIT);

    if (drawTrain)
    {
        // the depth there kept (LOAD): the train drawn over the copy
        VkRenderingAttachmentInfo depth{};
        depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depth.imageView = m_far.view;
        depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        const VkRect2D scissor{
            {r[0], r[1]}, {static_cast<uint32_t>(r[2] - r[0]), static_cast<uint32_t>(r[3] - r[1])}};
        VkRenderingInfo rendering{};
        rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        rendering.renderArea = scissor;
        rendering.layerCount = 1;
        rendering.pDepthAttachment = &depth;
        vkCmdBeginRendering(commands, &rendering);
        const VkViewport viewport{0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size),
                                  0.0f, 1.0f};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        vkCmdSetScissor(commands, 0, 1, &scissor);
        vkCmdSetDepthBias(commands, kBiasConstant, 0.0f, kBiasSlope);
        ShadowPass pass;
        pass.cascade = 1;
        pass.train = true;
        pass.onlyTrain = true;
        multiply(m_plan.coarse.projection, m_plan.coarse.view, pass.glClip);
        depthZeroToOne(pass.glClip, pass.clip);
        for (Caster *caster : m_casters)
            if (caster)
                m_shadowDraws += caster->recordShadow(commands, frame, pass);
        vkCmdEndRendering(commands);
        imageBarrier(commands, m_far.image, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, depthTests,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                     VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    m_stamp.drawn(m_plan.farTrain);
    ++m_stampsDrawn;
    ++m_passes;
}

//************************************************************************
//
// * Step 10n: the clouds' shadow map (ADR 0030)
//========================================================================
// The image (cleared to 1: no cloud, until the first bake), its sampler
// (blended, clamped), and the pass that bakes it: cloudMap.frag over one
// triangle, its numbers in push constants.
bool VulkanSun::makeCloudMap(std::string &error)
{
    const uint32_t size = static_cast<uint32_t>(kCloudMapSize);
    if (!makeImage(*m_renderer, kCloudFormat, size, size, 1,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                       VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, m_cloud, error))
        return false;
    const bool cleared = m_renderer->runNow(
        [&](VkCommandBuffer commands) {
            imageBarrier(commands, m_cloud.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                         VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            const VkClearColorValue clear{{1.0f, 1.0f, 1.0f, 1.0f}};
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(commands, m_cloud.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &clear, 1, &range);
            imageBarrier(commands, m_cloud.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                         VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                         VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        },
        error);
    if (!cleared)
        return false;

    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR; // GL_LINEAR, as OpenGL's
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = 0.0f;
    VkResult result = vkCreateSampler(m_device, &sampler, nullptr, &m_cloudSampler);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreateSampler", result);
        return false;
    }

    VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8 * sizeof(float)};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    result = vkCreatePipelineLayout(m_device, &layout, nullptr, &m_cloudLayout);
    if (result != VK_SUCCESS)
    {
        error = failed("vkCreatePipelineLayout", result);
        return false;
    }
    PipelineSetup setup;
    setup.vertexCode = SpirV::cloudMapVert;
    setup.vertexBytes = sizeof(SpirV::cloudMapVert);
    setup.fragmentCode = SpirV::cloudMapFrag;
    setup.fragmentBytes = sizeof(SpirV::cloudMapFrag);
    setup.layout = m_cloudLayout;
    setup.colorFormat = kCloudFormat;
    setup.depthTest = false;
    setup.depthWrite = false;
    return VulkanResources::makePipeline(m_device, setup, m_cloudPipeline, error);
}

// As AdvancedLighting::bakeCloudShadows: round the focus (or the shadow
// casters' middle), its corner on the texel grid, so a texel stays on the
// same ground as the camera moves.
void VulkanSun::bakeClouds(VkCommandBuffer commands)
{
    float middle[3];
    for (int i = 0; i < 3; ++i)
        middle[i] = m_input.hasFocus ? m_input.focus[i]
                                     : 0.5f * (m_input.casterMin[i] + m_input.casterMax[i]);
    const float reach = kCloudTexel * static_cast<float>(kCloudMapSize);
    const float x0 = std::floor((middle[0] - reach * 0.5f) / kCloudTexel) * kCloudTexel;
    const float z0 = std::floor((middle[2] - reach * 0.5f) / kCloudTexel) * kCloudTexel;
    const uint32_t size = static_cast<uint32_t>(kCloudMapSize);

    // Write after read (earlier frames' passes); all of it written, so
    // from UNDEFINED.
    imageBarrier(commands, m_cloud.image, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = m_cloud.view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, {size, size}};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size),
                              0.0f, 1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, {size, size}};
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipeline);
    const SkyState &sky = m_plan.sky;
    const float numbers[8] = {
        x0,          z0, kCloudTexel, m_input.time, sky.sunDir[0], sky.sunDir[1], sky.sunDir[2],
        sky.overcast};
    vkCmdPushConstants(commands, m_cloudLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(numbers),
                       numbers);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);
    imageBarrier(commands, m_cloud.image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    m_cloudArea[0] = x0;
    m_cloudArea[1] = z0;
    m_cloudArea[2] = 1.0f / reach;
    m_cloudArea[3] = 1.0f;
    ++m_cloudsDrawn;
}

void VulkanSun::stop()
{
    if (m_device == VK_NULL_HANDLE)
        return;
    m_renderer->waitIdle();
    for (int i = 0; i < VulkanRenderer::kMaxFramesInFlight * kPasses; ++i)
    {
        FrameBuffer &buffer = m_frames[i / kPasses][i % kPasses];
        destroyBuffer(m_device, buffer.buffer, buffer.memory);
        buffer = FrameBuffer();
    }
    if (m_pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(m_device, m_pool, nullptr); // and its sets
    if (m_layout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(m_device, m_layout, nullptr);
    dropMaps();
    destroyImage(m_device, m_cloud);
    destroyPipeline(m_device, m_cloudPipeline);
    if (m_cloudLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(m_device, m_cloudLayout, nullptr);
    if (m_cloudSampler != VK_NULL_HANDLE)
        vkDestroySampler(m_device, m_cloudSampler, nullptr);
    m_cloudLayout = VK_NULL_HANDLE;
    m_cloudSampler = VK_NULL_HANDLE;
    m_cloudArea[3] = 0.0f;
    m_cloudsDrawn = 0;
    m_light.stop();
    m_rays.stop();
    m_tiles.stop();
    m_raysReady = false;
    m_rayError.clear();
    m_lightError.clear();
    m_pool = VK_NULL_HANDLE;
    m_layout = VK_NULL_HANDLE;
    m_format = VK_FORMAT_UNDEFINED;
    m_lost = false;
    m_farState = FarShadowState();
    m_plan = SunLight::Plan();
    m_passes = m_shadowDraws = m_farDrawn = m_stampsDrawn = 0;
    m_stamp = SunLight::TrainStamp();
    m_device = VK_NULL_HANDLE;
    m_renderer = nullptr;
}
